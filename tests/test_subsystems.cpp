#include "sane_fp.h"
#include "toolbox.h"
#include "quickdraw.h"
#include "m68k_asm.h"
#include "resource_mgr.h"
#include "mac_vfs.h"
#include "mac_audio.h"
#include "disk_loader.h"
#include "archive_extractor.h"
#include "memory.h"
#include "m68k.h"

#include <gtest/gtest.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <limits>
#include <string>
#include <vector>

namespace mac {
namespace {

// =========================================================================
// Apple SANE (_Pack4 FP68K & _Pack5 Elems68K) Tests
// =========================================================================

class SaneFPFixture : public ::testing::Test {
protected:
    Memory mem;
    M68kCPU cpu{mem};
    SaneFP sane;

    static constexpr uint32_t kSP0   = 0x050000;
    static constexpr uint32_t kAddrA = 0x030000;
    static constexpr uint32_t kAddrB = 0x030020;
    static constexpr uint32_t kAddrC = 0x030040;
    static constexpr uint32_t kAddrD = 0x030060;

    void SetUp() override {
        cpu.a[7] = kSP0;
        sane.reset();
    }

    void putExt(uint32_t addr, long double v) {
        SaneFP::writeExt80(mem, addr, SaneFP::longDoubleToExt80(v));
    }

    long double getExt(uint32_t addr) const {
        return SaneFP::ext80ToLongDouble(SaneFP::readExt80(mem, addr));
    }

    void callFP1(uint16_t opw, uint32_t dst) {
        uint32_t before = cpu.a[7];
        cpu.push32(dst);
        cpu.push16(opw);
        ASSERT_TRUE(sane.handleFP68K(cpu, mem));
        EXPECT_EQ(cpu.a[7], before);
    }

    void callFP2(uint16_t opw, uint32_t src, uint32_t dst) {
        uint32_t before = cpu.a[7];
        cpu.push32(src);
        cpu.push32(dst);
        cpu.push16(opw);
        ASSERT_TRUE(sane.handleFP68K(cpu, mem));
        EXPECT_EQ(cpu.a[7], before);
    }

    void callFP3(uint16_t opw, uint32_t p1, uint32_t p2, uint32_t p3) {
        uint32_t before = cpu.a[7];
        cpu.push32(p1);
        cpu.push32(p2);
        cpu.push32(p3);
        cpu.push16(opw);
        ASSERT_TRUE(sane.handleFP68K(cpu, mem));
        EXPECT_EQ(cpu.a[7], before);
    }

    void callEl1(uint16_t opw, uint32_t dst) {
        uint32_t before = cpu.a[7];
        cpu.push32(dst);
        cpu.push16(opw);
        ASSERT_TRUE(sane.handleElems68K(cpu, mem));
        EXPECT_EQ(cpu.a[7], before);
    }

    void callEl2(uint16_t opw, uint32_t src, uint32_t dst) {
        uint32_t before = cpu.a[7];
        cpu.push32(src);
        cpu.push32(dst);
        cpu.push16(opw);
        ASSERT_TRUE(sane.handleElems68K(cpu, mem));
        EXPECT_EQ(cpu.a[7], before);
    }

    void callEl3(uint16_t opw, uint32_t r, uint32_t n, uint32_t dst) {
        uint32_t before = cpu.a[7];
        cpu.push32(r);
        cpu.push32(n);
        cpu.push32(dst);
        cpu.push16(opw);
        ASSERT_TRUE(sane.handleElems68K(cpu, mem));
        EXPECT_EQ(cpu.a[7], before);
    }
};

TEST_F(SaneFPFixture, Ext80RoundTripAndSpecialValues) {
    auto e1 = SaneFP::longDoubleToExt80(1.0L);
    EXPECT_EQ(e1.signExp, 0x3FFFu);
    EXPECT_EQ(e1.sig, 0x8000000000000000ULL);
    EXPECT_EQ(SaneFP::ext80ToLongDouble(e1), 1.0L);

    auto eNegZero = SaneFP::longDoubleToExt80(-0.0L);
    EXPECT_EQ(eNegZero.signExp, 0x8000u);
    EXPECT_EQ(eNegZero.sig, 0ULL);
    EXPECT_TRUE(std::signbit(SaneFP::ext80ToLongDouble(eNegZero)));

    // 68k SANE Infinity accepts both integer bit 0 and integer bit 1
    SaneFP::Ext80 infBit0{0x7FFF, 0x0000000000000000ULL};
    EXPECT_TRUE(std::isinf(SaneFP::ext80ToLongDouble(infBit0)));
    EXPECT_GT(SaneFP::ext80ToLongDouble(infBit0), 0.0L);

    SaneFP::Ext80 negInf{0xFFFF, 0x8000000000000000ULL};
    EXPECT_TRUE(std::isinf(SaneFP::ext80ToLongDouble(negInf)));
    EXPECT_LT(SaneFP::ext80ToLongDouble(negInf), 0.0L);

    SaneFP::Ext80 qnan{0x7FFF, 0xC000000000000001ULL};
    EXPECT_TRUE(std::isnan(SaneFP::ext80ToLongDouble(qnan)));

    // Subnormal preservation on 80-bit long double hosts
    SaneFP::Ext80 sub{0x0000, 1ULL};
    long double subV = SaneFP::ext80ToLongDouble(sub);
    EXPECT_FALSE(std::isnan(subV));
    if (std::numeric_limits<long double>::digits == 64) {
        EXPECT_GT(subV, 0.0L);
        auto rt = SaneFP::longDoubleToExt80(subV);
        EXPECT_EQ(rt.signExp, 0u);
        EXPECT_EQ(rt.sig, 1ULL);
    }

    const long double pi = 3.14159265358979323846L;
    putExt(kAddrA, pi);
    EXPECT_NEAR(static_cast<double>(getExt(kAddrA)), static_cast<double>(pi), 1e-15);
}

TEST_F(SaneFPFixture, CoreArithmeticAndAllOperandFormats) {
    putExt(kAddrA, 10.5L);
    putExt(kAddrB, 2.5L);
    callFP2(0x0000, kAddrB, kAddrA); // FADD: 10.5 + 2.5 = 13.0
    EXPECT_DOUBLE_EQ(static_cast<double>(getExt(kAddrA)), 13.0);

    callFP2(0x0002, kAddrB, kAddrA); // FSUB: dst - src = 10.5
    EXPECT_DOUBLE_EQ(static_cast<double>(getExt(kAddrA)), 10.5);

    callFP2(0x0004, kAddrB, kAddrA); // FMUL: 26.25
    EXPECT_DOUBLE_EQ(static_cast<double>(getExt(kAddrA)), 26.25);

    callFP2(0x0006, kAddrB, kAddrA); // FDIV: dst / src = 10.5
    EXPECT_DOUBLE_EQ(static_cast<double>(getExt(kAddrA)), 10.5);

    // int16 (0x2000) and int32 (0x2800) conversions & mixed arithmetic
    mem.write16(kAddrB, static_cast<uint16_t>(-1234));
    callFP2(0x200E, kAddrB, kAddrA); // FZ2X int16 -> ext80
    EXPECT_DOUBLE_EQ(static_cast<double>(getExt(kAddrA)), -1234.0);

    mem.write32(kAddrB, 1000000u);
    callFP2(0x2800, kAddrB, kAddrA); // FADD int32
    EXPECT_DOUBLE_EQ(static_cast<double>(getExt(kAddrA)), 998766.0);

    callFP2(0x2810, kAddrA, kAddrC); // FX2Z -> int32
    EXPECT_EQ(static_cast<int32_t>(mem.read32(kAddrC)), 998766);

    // THINK C integer cast idiom: FTINT then FX2I
    putExt(kAddrA, -3.75L);
    callFP1(0x0016, kAddrA); // FTINT
    EXPECT_DOUBLE_EQ(static_cast<double>(getExt(kAddrA)), -3.0);
    callFP2(0x2010, kAddrA, kAddrC); // FX2Z -> int16
    EXPECT_EQ(static_cast<int16_t>(mem.read16(kAddrC)), -3);

    // Out-of-range int16 saturation sets Invalid exception and writes -32768 (0x8000)
    putExt(kAddrA, 99999.0L);
    callFP2(0x2010, kAddrA, kAddrC);
    EXPECT_EQ(mem.read16(kAddrC), 0x8000u);
    EXPECT_NE(sane.environment() & (SaneFP::EXC_INVALID << 8), 0);

    // Single (0x1000) & Double (0x0800) round-trip
    putExt(kAddrA, 42.125L);
    callFP2(0x1010, kAddrA, kAddrB);
    callFP2(0x100E, kAddrB, kAddrC);
    EXPECT_NEAR(static_cast<double>(getExt(kAddrC)), 42.125, 1e-6);

    callFP2(0x0810, kAddrA, kAddrB);
    callFP2(0x080E, kAddrB, kAddrC);
    EXPECT_NEAR(static_cast<double>(getExt(kAddrC)), 42.125, 1e-14);

    // Comp (0x3000): 64-bit signed integer with INT64_MIN sentinel for NaN
    mem.write32(kAddrB, 0x80000000u);
    mem.write32(kAddrB + 4, 0x00000000u);
    callFP2(0x300E, kAddrB, kAddrA);
    EXPECT_TRUE(std::isnan(getExt(kAddrA)));
    callFP2(0x3010, kAddrA, kAddrC);
    EXPECT_EQ(mem.read32(kAddrC), 0x80000000u);
    EXPECT_EQ(mem.read32(kAddrC + 4), 0x00000000u);

    putExt(kAddrA, 123456789012345.0L);
    callFP2(0x3010, kAddrA, kAddrC);
    callFP2(0x300E, kAddrC, kAddrD);
    EXPECT_DOUBLE_EQ(static_cast<double>(getExt(kAddrD)), 123456789012345.0);
}

TEST_F(SaneFPFixture, CompareCCRFlagsAnd68kBranches) {
    // Less: dst=5 < src=10 -> N=1, X=1, Z=0, V=0, C=0
    putExt(kAddrA, 5.0L);
    putExt(kAddrB, 10.0L);
    callFP2(0x0008, kAddrB, kAddrA);
    EXPECT_TRUE(cpu.flagN());
    EXPECT_TRUE(cpu.flagX());
    EXPECT_FALSE(cpu.flagZ());
    EXPECT_FALSE(cpu.flagV());
    EXPECT_FALSE(cpu.flagC());
    EXPECT_TRUE(cpu.evalCond(13));  // BLT
    EXPECT_TRUE(cpu.evalCond(15));  // BLE
    EXPECT_TRUE(cpu.evalCond(11));  // BMI
    EXPECT_FALSE(cpu.evalCond(14)); // BGT
    EXPECT_FALSE(cpu.evalCond(12)); // BGE

    // Equal: -0.0 == +0.0 -> Z=1, others 0
    putExt(kAddrA, -0.0L);
    putExt(kAddrB, +0.0L);
    callFP2(0x0008, kAddrB, kAddrA);
    EXPECT_TRUE(cpu.flagZ());
    EXPECT_FALSE(cpu.flagN());
    EXPECT_FALSE(cpu.flagV());
    EXPECT_FALSE(cpu.flagC());
    EXPECT_FALSE(cpu.flagX());
    EXPECT_TRUE(cpu.evalCond(7));   // BEQ
    EXPECT_TRUE(cpu.evalCond(12));  // BGE
    EXPECT_TRUE(cpu.evalCond(15));  // BLE

    // Greater: dst=20 > src=10 -> all 5 CCR flags 0
    putExt(kAddrA, 20.0L);
    putExt(kAddrB, 10.0L);
    callFP2(0x0008, kAddrB, kAddrA);
    EXPECT_FALSE(cpu.flagZ());
    EXPECT_FALSE(cpu.flagN());
    EXPECT_FALSE(cpu.flagV());
    EXPECT_FALSE(cpu.flagC());
    EXPECT_FALSE(cpu.flagX());
    EXPECT_TRUE(cpu.evalCond(14));  // BGT
    EXPECT_TRUE(cpu.evalCond(12));  // BGE
    EXPECT_FALSE(cpu.evalCond(13)); // BLT

    // Unordered: FCMP quiet vs FCPX invalid signal -> V=1, others 0
    putExt(kAddrA, std::numeric_limits<long double>::quiet_NaN());
    putExt(kAddrB, 1.0L);
    sane.reset();
    callFP2(0x0008, kAddrB, kAddrA); // FCMP does not signal on qNaN
    EXPECT_TRUE(cpu.flagV());
    EXPECT_TRUE(cpu.evalCond(9));    // BVS
    EXPECT_EQ(sane.environment() & (SaneFP::EXC_INVALID << 8), 0);

    callFP2(0x000A, kAddrB, kAddrA); // FCPX signals Invalid on NaN
    EXPECT_TRUE(cpu.flagV());
    EXPECT_NE(sane.environment() & (SaneFP::EXC_INVALID << 8), 0);
}

TEST_F(SaneFPFixture, RemainderRoundingUnaryAndClass) {
    // FREM: positive & negative quotient in D0.W (preserving upper 16 bits of D0)
    putExt(kAddrA, 17.0L);
    putExt(kAddrB, 5.0L);
    cpu.d[0] = 0xCAFE0000u;
    callFP2(0x000C, kAddrB, kAddrA);
    EXPECT_DOUBLE_EQ(static_cast<double>(getExt(kAddrA)), 2.0);
    EXPECT_EQ(static_cast<int16_t>(cpu.d[0] & 0xFFFFu), 3);
    EXPECT_EQ(cpu.d[0] >> 16, 0xCAFEu);

    putExt(kAddrA, -17.0L);
    putExt(kAddrB, 5.0L);
    callFP2(0x000C, kAddrB, kAddrA);
    EXPECT_DOUBLE_EQ(static_cast<double>(getExt(kAddrA)), -2.0);
    EXPECT_EQ(static_cast<int16_t>(cpu.d[0] & 0xFFFFu), -3);

    // FSQRT
    putExt(kAddrA, 81.0L);
    callFP1(0x0012, kAddrA);
    EXPECT_DOUBLE_EQ(static_cast<double>(getExt(kAddrA)), 9.0);

    // FRINT across rounding modes (nearest-even, upward, downward, toward-zero)
    sane.setEnvironment(0);
    putExt(kAddrA, 2.5L);
    callFP1(0x0014, kAddrA);
    EXPECT_DOUBLE_EQ(static_cast<double>(getExt(kAddrA)), 2.0);
    putExt(kAddrA, 3.5L);
    callFP1(0x0014, kAddrA);
    EXPECT_DOUBLE_EQ(static_cast<double>(getExt(kAddrA)), 4.0);

    sane.setEnvironment(1u << 13); // upward
    putExt(kAddrA, 2.1L);
    callFP1(0x0014, kAddrA);
    EXPECT_DOUBLE_EQ(static_cast<double>(getExt(kAddrA)), 3.0);

    sane.setEnvironment(2u << 13); // downward
    putExt(kAddrA, -2.1L);
    callFP1(0x0014, kAddrA);
    EXPECT_DOUBLE_EQ(static_cast<double>(getExt(kAddrA)), -3.0);

    sane.setEnvironment(3u << 13); // toward zero
    putExt(kAddrA, -2.9L);
    callFP1(0x0014, kAddrA);
    EXPECT_DOUBLE_EQ(static_cast<double>(getExt(kAddrA)), -2.0);
    sane.setEnvironment(0);

    // FSCALB, FLOGB, FNEG, FABS, FCPYSGN
    putExt(kAddrA, 3.0L);
    mem.write16(kAddrB, 4);
    callFP2(0x0018, kAddrB, kAddrA); // 3 * 2^4 = 48
    EXPECT_DOUBLE_EQ(static_cast<double>(getExt(kAddrA)), 48.0);
    callFP1(0x001A, kAddrA); // FLOGB(48) = 5
    EXPECT_DOUBLE_EQ(static_cast<double>(getExt(kAddrA)), 5.0);
    callFP1(0x000D, kAddrA); // FNEG -> -5
    EXPECT_DOUBLE_EQ(static_cast<double>(getExt(kAddrA)), -5.0);
    callFP1(0x000F, kAddrA); // FABS -> +5
    EXPECT_DOUBLE_EQ(static_cast<double>(getExt(kAddrA)), 5.0);
    putExt(kAddrB, -1.0L);
    callFP2(0x0011, kAddrB, kAddrA); // FCPYSGN -> -5
    EXPECT_DOUBLE_EQ(static_cast<double>(getExt(kAddrA)), -5.0);

    // FNEXT ext80
    putExt(kAddrA, 1.0L);
    putExt(kAddrB, 2.0L);
    callFP2(0x0013, kAddrB, kAddrA);
    auto next1 = SaneFP::readExt80(mem, kAddrA);
    EXPECT_EQ(next1.signExp, 0x3FFFu);
    EXPECT_EQ(next1.sig, 0x8000000000000001ULL);

    // FCLASS
    putExt(kAddrA, -0.0L);
    callFP2(0x001C, kAddrA, kAddrB);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(kAddrB)), -SaneFP::FC_ZERO);
    putExt(kAddrA, std::numeric_limits<long double>::infinity());
    callFP2(0x001C, kAddrA, kAddrB);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(kAddrB)), SaneFP::FC_INF);
}

TEST_F(SaneFPFixture, EnvironmentProcEntryExitAndDecimalConversion) {
    // FSETHV / FGETHV
    mem.write32(kAddrA, 0x00123456u);
    callFP1(0x0005, kAddrA);
    callFP1(0x0007, kAddrB);
    EXPECT_EQ(mem.read32(kAddrB), 0x00123456u);

    // FSETXCP / FTESTXCP / FPROCENTRY / FPROCEXIT
    mem.write16(kAddrA, SaneFP::EXC_OVERFLOW);
    callFP1(0x0015, kAddrA);
    mem.write16(kAddrB, SaneFP::EXC_OVERFLOW);
    callFP1(0x001B, kAddrB);
    EXPECT_EQ(mem.read8(kAddrB), 1u);

    callFP1(0x0017, kAddrC); // FPROCENTRY
    EXPECT_EQ(sane.environment(), 0u);
    mem.write16(kAddrA, SaneFP::EXC_INEXACT);
    callFP1(0x0015, kAddrA);
    callFP1(0x0019, kAddrC); // FPROCEXIT merges accrued exceptions
    uint16_t expectedExc = static_cast<uint16_t>((SaneFP::EXC_OVERFLOW | SaneFP::EXC_INEXACT) << 8);
    EXPECT_EQ(static_cast<uint16_t>(sane.environment() & expectedExc), expectedExc);

    // FDEC2X (-12345 * 10^-2 = -123.45) and FX2DEC FIXEDDECIMAL
    mem.write8(kAddrA + 0, 1);
    mem.write8(kAddrA + 1, 0);
    mem.write16(kAddrA + 2, static_cast<uint16_t>(-2));
    mem.write8(kAddrA + 4, 5);
    mem.writeBytes(kAddrA + 5, "12345", 5);
    callFP2(0x0009, kAddrA, kAddrB);
    EXPECT_NEAR(static_cast<double>(getExt(kAddrB)), -123.45, 1e-12);

    mem.write16(kAddrC + 0, 1); // FIXEDDECIMAL
    mem.write16(kAddrC + 2, 2); // 2 fractional digits
    callFP3(0x000B, kAddrC, kAddrB, kAddrD);
    EXPECT_EQ(mem.read8(kAddrD), 1u);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(kAddrD + 2)), -2);
    EXPECT_EQ(mem.read8(kAddrD + 4), 5u);
    char sigOut[6] = {};
    mem.readBytes(kAddrD + 5, sigOut, 5);
    EXPECT_EQ(std::string(sigOut), "12345");
}

TEST_F(SaneFPFixture, Elems68KTranscendentalsFinancialAndPRNG) {
    putExt(kAddrA, 1.0L);
    callEl1(0x0008, kAddrA); // FEXPX(1) = e
    EXPECT_NEAR(static_cast<double>(getExt(kAddrA)), std::exp(1.0), 1e-14);
    callEl1(0x0000, kAddrA); // FLNX(e) = 1
    EXPECT_NEAR(static_cast<double>(getExt(kAddrA)), 1.0, 1e-14);

    putExt(kAddrA, 8.0L);
    callEl1(0x0002, kAddrA); // FLOG2X(8) = 3
    EXPECT_NEAR(static_cast<double>(getExt(kAddrA)), 3.0, 1e-14);
    callEl1(0x000A, kAddrA); // FEXP2X(3) = 8
    EXPECT_NEAR(static_cast<double>(getExt(kAddrA)), 8.0, 1e-14);

    // FXPWRI: 3^-2 = 1/9 and NaN^0 = 1
    putExt(kAddrA, 3.0L);
    mem.write16(kAddrB, static_cast<uint16_t>(-2));
    callEl2(0x8010, kAddrB, kAddrA);
    EXPECT_NEAR(static_cast<double>(getExt(kAddrA)), 1.0 / 9.0, 1e-14);

    putExt(kAddrA, std::numeric_limits<long double>::quiet_NaN());
    mem.write16(kAddrB, 0);
    callEl2(0x8010, kAddrB, kAddrA);
    EXPECT_DOUBLE_EQ(static_cast<double>(getExt(kAddrA)), 1.0);

    // FXPWRY (both 0x0012 and DinoPark's 0x8012 opword)
    putExt(kAddrA, 2.0L);
    putExt(kAddrB, 10.0L);
    callEl2(0x8012, kAddrB, kAddrA);
    EXPECT_NEAR(static_cast<double>(getExt(kAddrA)), 1024.0, 1e-11);

    // FCOMPOUND (0xC014) and FANNUITY (0xC016)
    putExt(kAddrA, 0.05L);
    putExt(kAddrB, 10.0L);
    callEl3(0xC014, kAddrA, kAddrB, kAddrC);
    EXPECT_NEAR(static_cast<double>(getExt(kAddrC)), std::pow(1.05, 10.0), 1e-13);

    callEl3(0xC016, kAddrA, kAddrB, kAddrC);
    EXPECT_NEAR(static_cast<double>(getExt(kAddrC)), (1.0 - std::pow(1.05, -10.0)) / 0.05, 1e-13);

    // Trig: sin, cos, tan, atan
    const long double kPi = 3.14159265358979323846L;
    putExt(kAddrA, kPi / 6.0L);
    callEl1(0x0018, kAddrA);
    EXPECT_NEAR(static_cast<double>(getExt(kAddrA)), 0.5, 1e-14);
    putExt(kAddrA, 0.0L);
    callEl1(0x001A, kAddrA);
    EXPECT_NEAR(static_cast<double>(getExt(kAddrA)), 1.0, 1e-14);
    putExt(kAddrA, kPi / 4.0L);
    callEl1(0x001C, kAddrA);
    EXPECT_NEAR(static_cast<double>(getExt(kAddrA)), 1.0, 1e-13);
    callEl1(0x001E, kAddrA);
    EXPECT_NEAR(static_cast<double>(getExt(kAddrA)), static_cast<double>(kPi / 4.0L), 1e-14);

    // FRANDX: Park-Miller LCG (1 -> 16807 -> 282475249)
    putExt(kAddrA, 1.0L);
    callEl1(0x0020, kAddrA);
    EXPECT_DOUBLE_EQ(static_cast<double>(getExt(kAddrA)), 16807.0);
    callEl1(0x0020, kAddrA);
    EXPECT_DOUBLE_EQ(static_cast<double>(getExt(kAddrA)), 282475249.0);
}

// =========================================================================
// O(1) Mutable ResourceFork Tests
// =========================================================================

TEST(ResourceForkSubsysTest, EmptyForkO1LookupAndMutations) {
    ResourceFork emptyRf = ResourceFork::createEmpty();
    EXPECT_TRUE(emptyRf.empty());
    EXPECT_TRUE(emptyRf.parse({}));

    auto emptyBin = emptyRf.serialize();
    ASSERT_GE(emptyBin.size(), 256u);
    ResourceFork parsedEmpty;
    ASSERT_TRUE(parsedEmpty.parse(emptyBin));
    EXPECT_TRUE(parsedEmpty.empty());
    EXPECT_EQ(parsedEmpty.countTypes(), 0u);

    // Populate 1,000 resources across multiple types, mutate, remove, and round-trip
    ResourceFork rf;
    for (int16_t id = 128; id < 628; ++id) {
        rf.addResource(fourCC("XMap"), id, {static_cast<uint8_t>(id & 0xFF), 0x42}, "Map" + std::to_string(id));
    }
    rf.addResource(fourCC("PREF"), 128, {1, 2, 3}, "UserSettings");
    rf.addResource(fourCC("PREF"), 129, {4, 5}, "Scores");

    EXPECT_EQ(rf.countTypes(), 2u);
    EXPECT_EQ(rf.countResources(fourCC("XMap")), 500u);
    EXPECT_EQ(rf.countResources(fourCC("PREF")), 2u);
    EXPECT_NE(rf.find(fourCC("XMap"), 500), nullptr);
    EXPECT_NE(rf.findNamedIgnoreCase(fourCC("PREF"), "usersettings"), nullptr);
    EXPECT_EQ(rf.uniqueID(fourCC("PREF")), 130);

    rf.addOrReplaceResource(fourCC("PREF"), 128, {9, 8, 7, 6}, "UserSettings", 0x04);
    ASSERT_NE(rf.find(fourCC("PREF"), 128), nullptr);
    EXPECT_EQ(rf.find(fourCC("PREF"), 128)->data, (std::vector<uint8_t>{9, 8, 7, 6}));
    EXPECT_TRUE(rf.removeResource(fourCC("PREF"), 129));
    EXPECT_EQ(rf.find(fourCC("PREF"), 129), nullptr);
    EXPECT_EQ(rf.countResources(fourCC("PREF")), 1u);

    auto raw = rf.serialize();
    ResourceFork rf2;
    ASSERT_TRUE(rf2.parse(raw));
    EXPECT_EQ(rf2.countResources(fourCC("XMap")), 500u);
    ASSERT_NE(rf2.find(fourCC("PREF"), 128), nullptr);
    EXPECT_EQ(rf2.find(fourCC("PREF"), 128)->data, (std::vector<uint8_t>{9, 8, 7, 6}));
}

// =========================================================================
// Virtual HFS (MacVFS) & Multi-File Resource Manager Tests
// =========================================================================

TEST(MacVFSTest, FindFolderWorkingDirsAndCatInfo) {
    Memory mem;
    M68kCPU cpu(mem);
    MacVFS vfs;

    ResourceFork appRf;
    appRf.addResource(fourCC("STR "), 128, {4, 'D', 'i', 'n', 'o'}, "Title");
    vfs.initApplication("DinoPark-Tycoon-01/DinoPark Tycoon", appRf, {}, fourCC("DiNo"));

    // FindFolder('pref') and FindFolder('macs')
    int16_t fVol = 0;
    int32_t fDir = 0;
    EXPECT_EQ(vfs.findFolder(-32767, fourCC("pref"), true, fVol, fDir), MacVFS::noErr);
    EXPECT_EQ(fVol, MacVFS::DEFAULT_VREFNUM);
    EXPECT_EQ(fDir, MacVFS::PREFS_DIR_ID);

    EXPECT_EQ(vfs.findFolder(-32767, fourCC("macs"), false, fVol, fDir), MacVFS::noErr);
    EXPECT_EQ(fDir, MacVFS::SYS_DIR_ID);

    // _HFSDispatch(0xA260, D0=0x0007 = PBGetWDInfo) with SysEnvirons sysVRefNum (-32767)
    uint32_t pb = 0x030000;
    uint32_t nameBuf = 0x030200;
    mem.zeroBytes(pb, 128);
    mem.write32(pb + 18, nameBuf);
    mem.write16(pb + 22, static_cast<uint16_t>(MacVFS::SYS_WD_REFNUM));
    cpu.a[0] = pb;
    cpu.d[0] = 0x0007;
    ASSERT_TRUE(vfs.handleOSTrap(0xA260, cpu, mem));
    EXPECT_EQ(static_cast<int16_t>(cpu.d[0] & 0xFFFFu), MacVFS::noErr);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(pb + 16)), MacVFS::noErr);
    EXPECT_EQ(static_cast<int16_t>(mem.read16(pb + 32)), MacVFS::DEFAULT_VREFNUM);
    EXPECT_EQ(static_cast<int32_t>(mem.read32(pb + 48)), MacVFS::SYS_DIR_ID);
    EXPECT_EQ(mem.readPString(nameBuf), "Macintosh HD");

    // PBGetFCBInfo on app CurResFile (2)
    mem.zeroBytes(pb, 128);
    mem.write32(pb + 18, nameBuf);
    mem.write16(pb + 24, MacVFS::APP_RES_REFNUM);
    cpu.a[0] = pb;
    cpu.d[0] = 0x0008;
    ASSERT_TRUE(vfs.handleOSTrap(0xA260, cpu, mem));
    EXPECT_EQ(static_cast<int16_t>(cpu.d[0] & 0xFFFFu), MacVFS::noErr);
    EXPECT_EQ(mem.readPString(nameBuf), "DinoPark Tycoon");
    EXPECT_EQ(static_cast<int32_t>(mem.read32(pb + 58)), vfs.appDirID());

    // PBDirCreate + PBOpenWD + PBGetCatInfo (case-insensitive colon path) + PBHGetVolParms
    mem.zeroBytes(pb, 128);
    mem.writePString(nameBuf, "Saves");
    mem.write32(pb + 18, nameBuf);
    mem.write16(pb + 22, static_cast<uint16_t>(MacVFS::DEFAULT_VREFNUM));
    mem.write32(pb + 48, static_cast<uint32_t>(MacVFS::PREFS_DIR_ID));
    cpu.a[0] = pb;
    cpu.d[0] = 0x0006; // PBDirCreate
    ASSERT_TRUE(vfs.handleOSTrap(0xA260, cpu, mem));
    EXPECT_EQ(static_cast<int16_t>(cpu.d[0] & 0xFFFFu), MacVFS::noErr);
    int32_t savesDirID = static_cast<int32_t>(mem.read32(pb + 48));
    EXPECT_GE(savesDirID, 100);

    mem.zeroBytes(pb, 128);
    mem.writePString(nameBuf, "macintosh hd:system folder:preferences:saves");
    mem.write32(pb + 18, nameBuf);
    cpu.a[0] = pb;
    cpu.d[0] = 0x0009; // PBGetCatInfo
    ASSERT_TRUE(vfs.handleOSTrap(0xA260, cpu, mem));
    EXPECT_EQ(static_cast<int16_t>(cpu.d[0] & 0xFFFFu), MacVFS::noErr);
    EXPECT_NE(mem.read8(pb + 30) & 0x10u, 0u);
    EXPECT_EQ(static_cast<int32_t>(mem.read32(pb + 48)), savesDirID);

    // PBHGetVolParms
    uint32_t vpBuf = 0x030300;
    mem.zeroBytes(pb, 128);
    mem.write32(pb + 32, vpBuf);
    mem.write32(pb + 36, 20);
    cpu.a[0] = pb;
    cpu.d[0] = 0x0030;
    ASSERT_TRUE(vfs.handleOSTrap(0xA260, cpu, mem));
    EXPECT_EQ(static_cast<int16_t>(cpu.d[0] & 0xFFFFu), MacVFS::noErr);
    EXPECT_EQ(mem.read32(pb + 40), 20u);
    EXPECT_EQ(mem.read16(vpBuf), 2u);
}

TEST(MacVFSTest, FileForkIOAndMultiFileResourceManager) {
    Memory mem;
    M68kCPU cpu(mem);
    MacVFS vfs;

    ResourceFork appRf;
    appRf.addResource(fourCC("STR "), 128, {3, 'A', 'p', 'p'}, "AppStr");
    appRf.addResource(fourCC("PREF"), 128, {0xAA, 0xBB}, "DefaultPref");
    vfs.initApplication("DinoPark Tycoon", appRf, {}, fourCC("DiNo"));

    // Data fork create, open, write, getEOF, seek, read, close, rename, delete
    uint32_t pb = 0x030000;
    uint32_t nameBuf = 0x030200;
    uint32_t dataBuf = 0x030400;
    uint32_t readBuf = 0x030500;

    mem.zeroBytes(pb, 128);
    mem.writePString(nameBuf, "Park.dat");
    mem.write32(pb + 18, nameBuf);
    mem.write16(pb + 22, static_cast<uint16_t>(MacVFS::DEFAULT_VREFNUM));
    mem.write32(pb + 48, static_cast<uint32_t>(MacVFS::PREFS_DIR_ID));
    cpu.a[0] = pb;
    ASSERT_TRUE(vfs.handleOSTrap(0xA208, cpu, mem)); // _HCreate
    EXPECT_EQ(static_cast<int16_t>(cpu.d[0] & 0xFFFFu), MacVFS::noErr);

    cpu.d[0] = 0x001A; // OpenDF
    ASSERT_TRUE(vfs.handleOSTrap(0xA260, cpu, mem));
    EXPECT_EQ(static_cast<int16_t>(cpu.d[0] & 0xFFFFu), MacVFS::noErr);
    int16_t fref = static_cast<int16_t>(mem.read16(pb + 24));
    EXPECT_GE(fref, 10);

    const std::string payload = "Triceratops $25000";
    mem.writeBytes(dataBuf, payload.data(), static_cast<uint32_t>(payload.size()));
    mem.zeroBytes(pb, 128);
    mem.write16(pb + 24, static_cast<uint16_t>(fref));
    mem.write32(pb + 32, dataBuf);
    mem.write32(pb + 36, static_cast<uint32_t>(payload.size()));
    ASSERT_TRUE(vfs.handleOSTrap(0xA003, cpu, mem)); // _Write
    EXPECT_EQ(mem.read32(pb + 40), payload.size());

    ASSERT_TRUE(vfs.handleOSTrap(0xA011, cpu, mem)); // _GetEOF
    EXPECT_EQ(mem.read32(pb + 28), payload.size());

    mem.zeroBytes(readBuf, 64);
    mem.write32(pb + 32, readBuf);
    mem.write32(pb + 36, static_cast<uint32_t>(payload.size()));
    mem.write16(pb + 44, 1); // fsFromStart
    mem.write32(pb + 46, 0);
    ASSERT_TRUE(vfs.handleOSTrap(0xA002, cpu, mem)); // _Read
    EXPECT_EQ(static_cast<int16_t>(cpu.d[0] & 0xFFFFu), MacVFS::noErr);
    std::string got(payload.size(), '\0');
    mem.readBytes(readBuf, got.data(), static_cast<uint32_t>(got.size()));
    EXPECT_EQ(got, payload);
    ASSERT_TRUE(vfs.handleOSTrap(0xA001, cpu, mem)); // _Close

    // Multi-file Resource Manager: HCreateResFile -> HOpenResFile -> Add/Write -> Close -> Reopen
    bool resLoad = true;
    vfs.hCreateResFile(MacVFS::DEFAULT_VREFNUM, MacVFS::PREFS_DIR_ID, "DinoPark Prefs", &mem);
    EXPECT_EQ(vfs.resError(), MacVFS::noErr);

    int16_t prefRef = vfs.hOpenResFile(MacVFS::DEFAULT_VREFNUM, MacVFS::PREFS_DIR_ID, "DinoPark Prefs", 3, &mem);
    ASSERT_GT(prefRef, 2);
    EXPECT_EQ(vfs.curResFile(), prefRef);

    uint32_t hNew = mem.newHandle(4, false);
    mem.write32(mem.derefHandle(hNew), 0x11223344u);
    vfs.addResource(mem, hNew, fourCC("PREF"), 128, "UserPrefs");
    EXPECT_EQ(vfs.homeResFile(hNew, &mem), prefRef);
    vfs.writeResource(mem, hNew);
    EXPECT_EQ(vfs.resError(), MacVFS::noErr);

    // Get1Resource searches curResFile only; GetResource falls through chain to app
    EXPECT_EQ(vfs.loadResourceHandle(mem, fourCC("STR "), 128, true, resLoad), 0u);
    uint32_t hApp = vfs.loadResourceHandle(mem, fourCC("STR "), 128, false, resLoad);
    ASSERT_NE(hApp, 0u);
    EXPECT_EQ(vfs.homeResFile(hApp, &mem), MacVFS::APP_RES_REFNUM);

    // Override from prefs file wins over app's PREF 128
    uint32_t hPref = vfs.loadResourceHandle(mem, fourCC("PREF"), 128, false, resLoad);
    EXPECT_EQ(hPref, hNew);

    // Close & reopen verifies serialization into VFS resFork
    vfs.closeResFile(prefRef, &mem);
    EXPECT_EQ(vfs.curResFile(), MacVFS::APP_RES_REFNUM);

    int16_t prefRef2 = vfs.hOpenResFile(MacVFS::DEFAULT_VREFNUM, MacVFS::PREFS_DIR_ID, "dinopark prefs", 3, &mem);
    ASSERT_GT(prefRef2, 2);
    uint32_t hReloaded = vfs.loadResourceHandle(mem, fourCC("PREF"), 128, true, resLoad);
    ASSERT_NE(hReloaded, 0u);
    EXPECT_EQ(mem.read32(mem.derefHandle(hReloaded)), 0x11223344u);

    // RmveResource removes prefs override so GetResource falls back to app's PREF 128
    vfs.rmveResource(mem, hReloaded);
    EXPECT_EQ(vfs.resError(), MacVFS::noErr);
    EXPECT_EQ(vfs.loadResourceHandle(mem, fourCC("PREF"), 128, true, resLoad), 0u);
    uint32_t hFallback = vfs.loadResourceHandle(mem, fourCC("PREF"), 128, false, resLoad);
    ASSERT_NE(hFallback, 0u);
    EXPECT_EQ(mem.read16(mem.derefHandle(hFallback)), 0xAABBu);
}

TEST(MacVFSTest, OpenWDByRelativeColonPathAndIndexedCatInfoPreservesWD) {
    // Regression test for Wolfenstein 3D's :Levels: scenario scanner (#48/#50):
    // 1) PBOpenWD with ioVRefNum=0, ioWDDirID=0, ioNamePtr=":Levels:" opens a WD to Levels/
    // 2) Repeated indexed PBGetCatInfo(ioFDirIndex=1..N) reusing the same PB preserves ioVRefNum (< -1)!
    Memory mem;
    M68kCPU cpu(mem);
    MacVFS vfs;

    ResourceFork appRf;
    appRf.addResource(fourCC("CODE"), 0, {0, 0, 0, 0});
    vfs.initApplication("Wolfenstein 3D", appRf, {}, fourCC("WOLF"));

    MountedVolume vol;
    vol.name = "Wolf3D";
    for (const char* lvl : {"Levels/1 Escape", "Levels/2 Eisenfaust", "Levels/3 Die"}) {
        MacFileRecord f;
        f.name = lvl;
        f.fileType = fourCC("MAPS");
        f.creator = fourCC("WOLF");
        f.resourceFork = ResourceFork::createEmpty().serialize();
        vol.files.push_back(std::move(f));
    }
    vfs.mountVolume(vol, vfs.appDirID());

    uint32_t pb = 0x030000;
    uint32_t nameBuf = 0x030200;
    mem.zeroBytes(pb, 128);
    mem.writePString(nameBuf, ":Levels:");
    mem.write32(pb + 18, nameBuf);
    mem.write16(pb + 22, 0); // ioVRefNum = 0
    mem.write32(pb + 48, 0); // ioWDDirID = 0
    cpu.a[0] = pb;
    cpu.d[0] = 0x0001; // PBOpenWD
    ASSERT_TRUE(vfs.handleOSTrap(0xA260, cpu, mem));
    ASSERT_EQ(static_cast<int16_t>(cpu.d[0] & 0xFFFFu), MacVFS::noErr);
    int16_t levelsWD = static_cast<int16_t>(mem.read16(pb + 22));
    ASSERT_LT(levelsWD, -1);

    // Scan all 3 files reusing the same PB without rewriting ioVRefNum!
    mem.zeroBytes(pb, 128);
    mem.write32(pb + 18, nameBuf);
    mem.write16(pb + 22, static_cast<uint16_t>(levelsWD));
    std::vector<std::string> found;
    for (int16_t idx = 1; idx <= 5; ++idx) {
        mem.write16(pb + 28, static_cast<uint16_t>(idx)); // ioFDirIndex
        mem.write32(pb + 48, 0);                          // ioDirID = 0 (use WD)
        cpu.a[0] = pb;
        cpu.d[0] = 0x0009; // PBGetCatInfo
        ASSERT_TRUE(vfs.handleOSTrap(0xA260, cpu, mem));
        int16_t err = static_cast<int16_t>(cpu.d[0] & 0xFFFFu);
        if (err == MacVFS::fnfErr) break;
        ASSERT_EQ(err, MacVFS::noErr);
        // ioVRefNum MUST still hold levelsWD (< -1), NOT overwritten with -1!
        EXPECT_EQ(static_cast<int16_t>(mem.read16(pb + 22)), levelsWD);
        found.push_back(mem.readPString(nameBuf));
    }
    ASSERT_EQ(found.size(), 3u);
    EXPECT_EQ(found[0], "1 Escape");
    EXPECT_EQ(found[1], "2 Eisenfaust");
    EXPECT_EQ(found[2], "3 Die");
}

TEST(MacVFSTest, DeviceDriverRefNumsPassThrough) {
    Memory mem;
    M68kCPU cpu(mem);
    MacVFS vfs;
    ResourceFork appRf;
    vfs.initApplication("Shufflepuck Cafe", appRf, {}, fourCC("SHUF"));

    uint32_t pb = 0x030000;
    uint32_t nameBuf = 0x030200;

    // 1. _Open (0xA000) on ".Sound" must pass through (return false) to Toolbox Device Manager
    mem.zeroBytes(pb, 128);
    mem.writePString(nameBuf, ".Sound");
    mem.write32(pb + 18, nameBuf);
    cpu.a[0] = pb;
    EXPECT_FALSE(vfs.handleOSTrap(0xA000, cpu, mem));

    // 2. _Write (0xA003 & async 0xA403), _Read (0xA002), _Close (0xA001) on ioRefNum = -4 (.Sound) pass through
    mem.zeroBytes(pb, 128);
    mem.write16(pb + 24, static_cast<uint16_t>(-4)); // ioRefNum = -4 (.Sound)
    mem.write32(pb + 32, 0x031000);
    mem.write32(pb + 36, 128);
    cpu.a[0] = pb;
    EXPECT_FALSE(vfs.handleOSTrap(0xA003, cpu, mem)); // _Write sync
    EXPECT_FALSE(vfs.handleOSTrap(0xA403, cpu, mem)); // _Write async (StartSound)
    EXPECT_FALSE(vfs.handleOSTrap(0xA002, cpu, mem)); // _Read
    EXPECT_FALSE(vfs.handleOSTrap(0xA001, cpu, mem)); // _Close

    // 3. Regular positive HFS file refNum still handled cleanly by MacVFS
    ASSERT_EQ(vfs.createFile(MacVFS::DEFAULT_VREFNUM, vfs.appDirID(), "Score.dat"), MacVFS::noErr);
    int16_t fref = 0;
    ASSERT_EQ(vfs.openFork(MacVFS::DEFAULT_VREFNUM, vfs.appDirID(), "Score.dat", false, 3, fref), MacVFS::noErr);
    ASSERT_GT(fref, 0);
    mem.zeroBytes(pb, 128);
    mem.write16(pb + 24, static_cast<uint16_t>(fref));
    mem.write32(pb + 32, 0x031000);
    mem.write32(pb + 36, 4);
    cpu.a[0] = pb;
    EXPECT_TRUE(vfs.handleOSTrap(0xA003, cpu, mem));
    EXPECT_EQ(static_cast<int16_t>(cpu.d[0] & 0xFFFFu), MacVFS::noErr);
    EXPECT_TRUE(vfs.handleOSTrap(0xA001, cpu, mem));
    EXPECT_EQ(static_cast<int16_t>(cpu.d[0] & 0xFFFFu), MacVFS::noErr);
}

TEST(MacVFSTest, FullTreeHostPersistenceWithMetadataRenameAndDelete) {
    namespace fs = std::filesystem;
    fs::path tmpDir = fs::temp_directory_path() / "classicmac_vfs_persist_test";
    std::error_code ec;
    fs::remove_all(tmpDir, ec);

    ResourceFork appRf;
    appRf.addResource(fourCC("CODE"), 0, {0, 0, 0, 0});

    // Session 1: Save a game in app folder (with custom Finder type/creator) + prefs in Preferences folder
    {
        Memory mem;
        MacVFS vfs;
        vfs.setHostPersistDir(tmpDir.string());
        vfs.initApplication("DinoPark-Tycoon-01/DinoPark Tycoon", appRf, {}, fourCC("DiNo"));

        // Save game data fork + resource fork + custom Finder metadata in app directory
        ASSERT_EQ(vfs.createFile(MacVFS::DEFAULT_VREFNUM, vfs.appDirID(), "My Jurassic Park",
                                 fourCC("DPTS"), fourCC("DiNo")), MacVFS::noErr);
        int16_t fref = 0;
        ASSERT_EQ(vfs.openFork(MacVFS::DEFAULT_VREFNUM, vfs.appDirID(), "My Jurassic Park", false, 3, fref),
                  MacVFS::noErr);
        const std::string saveData = "CASH=50000;DINOS=T-Rex";
        uint32_t act = 0, pos = 0;
        ASSERT_EQ(vfs.writeFork(fref, reinterpret_cast<const uint8_t*>(saveData.data()),
                                static_cast<uint32_t>(saveData.size()), 0, 0, act, pos), MacVFS::noErr);
        ASSERT_EQ(vfs.closeFork(fref), MacVFS::noErr);

        // Save prefs resource file in Preferences folder
        vfs.hCreateResFile(MacVFS::DEFAULT_VREFNUM, MacVFS::PREFS_DIR_ID, "DinoPark Prefs", &mem);
        int16_t prefRef = vfs.hOpenResFile(MacVFS::DEFAULT_VREFNUM, MacVFS::PREFS_DIR_ID, "DinoPark Prefs", 3, &mem);
        ASSERT_GT(prefRef, 2);
        uint32_t h = mem.newHandle(4, false);
        mem.write32(mem.derefHandle(h), 0xDEADBEEFu);
        vfs.addResource(mem, h, fourCC("PREF"), 128, "Opts");
        vfs.closeResFile(prefRef, &mem);

        // Create a temporary file, rename it, and create + delete another file
        ASSERT_EQ(vfs.createFile(MacVFS::DEFAULT_VREFNUM, vfs.appDirID(), "OldName", fourCC("PNTG"), fourCC("MPNT")),
                  MacVFS::noErr);
        ASSERT_EQ(vfs.renameItem(MacVFS::DEFAULT_VREFNUM, vfs.appDirID(), "OldName", "Painting 1"), MacVFS::noErr);
        ASSERT_EQ(vfs.createFile(MacVFS::DEFAULT_VREFNUM, vfs.appDirID(), "TempFile", fourCC("TEMP"), fourCC("TEST")),
                  MacVFS::noErr);
        ASSERT_EQ(vfs.deleteItem(MacVFS::DEFAULT_VREFNUM, vfs.appDirID(), "TempFile"), MacVFS::noErr);
    }

    // Session 2: Fresh MacVFS instance (simulating emulator restart; setHostPersistDir AFTER initApplication!)
    {
        Memory mem;
        MacVFS vfs;
        vfs.initApplication("DinoPark-Tycoon-01/DinoPark Tycoon", appRf, {}, fourCC("DiNo"));
        vfs.setHostPersistDir(tmpDir.string());

        // App-folder save game reloads with exact data AND Finder fileType/creator (critical for SFGetFile filtering!)
        const auto* saveNode = vfs.resolveNode(MacVFS::DEFAULT_VREFNUM, vfs.appDirID(), "My Jurassic Park");
        ASSERT_NE(saveNode, nullptr);
        EXPECT_EQ(saveNode->fileType, fourCC("DPTS"));
        EXPECT_EQ(saveNode->creator, fourCC("DiNo"));
        EXPECT_EQ(std::string(saveNode->dataFork.begin(), saveNode->dataFork.end()), "CASH=50000;DINOS=T-Rex");

        // Preferences resource file reloads cleanly
        int16_t prefRef = vfs.hOpenResFile(MacVFS::DEFAULT_VREFNUM, MacVFS::PREFS_DIR_ID, "DinoPark Prefs", 1, &mem);
        ASSERT_GT(prefRef, 2);
        uint32_t h = vfs.loadResourceHandle(mem, fourCC("PREF"), 128, true, true);
        ASSERT_NE(h, 0u);
        EXPECT_EQ(mem.read32(mem.derefHandle(h)), 0xDEADBEEFu);

        // Renamed file survived under new name; old name and deleted file are gone
        EXPECT_EQ(vfs.resolveNode(MacVFS::DEFAULT_VREFNUM, vfs.appDirID(), "OldName"), nullptr);
        EXPECT_EQ(vfs.resolveNode(MacVFS::DEFAULT_VREFNUM, vfs.appDirID(), "TempFile"), nullptr);
        const auto* paintNode = vfs.resolveNode(MacVFS::DEFAULT_VREFNUM, vfs.appDirID(), "Painting 1");
        ASSERT_NE(paintNode, nullptr);
        EXPECT_EQ(paintNode->fileType, fourCC("PNTG"));
        EXPECT_EQ(paintNode->creator, fourCC("MPNT"));
    }

    fs::remove_all(tmpDir, ec);
}

TEST(MacVFSTest, FlushDirtyOpenWritesAndRootDirRoundTrip) {
    namespace fs = std::filesystem;
    fs::path tmpDir = fs::temp_directory_path() / "classicmac_test_flush_dirty_root";
    std::error_code ec;
    fs::remove_all(tmpDir, ec);
    fs::create_directories(tmpDir, ec);

    ResourceFork appRf;
    appRf.addResource(fourCC("CODE"), 0, {0, 0, 0, 8, 0, 0, 0, 8, 0, 0, 0, 0, 0, 0, 0, 0});

    // Session 1: Write to an open file in ROOT_DIR_ID WITHOUT calling closeFork(), then flushDirtyNodes()
    {
        Memory mem;
        MacVFS vfs;
        vfs.initApplication("RootSaver", appRf, {}, fourCC("RSAV"));
        vfs.setHostPersistDir(tmpDir.string());
        uint32_t seq0 = vfs.persistSeq();

        ASSERT_EQ(vfs.createFile(MacVFS::DEFAULT_VREFNUM, MacVFS::ROOT_DIR_ID, "RootSave.dat",
                                 fourCC("SAVE"), fourCC("RSAV")), MacVFS::noErr);
        int16_t ref = 0;
        ASSERT_EQ(vfs.openFork(MacVFS::DEFAULT_VREFNUM, MacVFS::ROOT_DIR_ID, "RootSave.dat", false, 3, ref),
                  MacVFS::noErr);
        const std::string payload = "SCORE=99999";
        uint32_t act = 0, newPos = 0;
        ASSERT_EQ(vfs.writeFork(ref, reinterpret_cast<const uint8_t*>(payload.data()),
                                static_cast<uint32_t>(payload.size()), 0, 0, act, newPos), MacVFS::noErr);
        // Deliberately do NOT call closeFork() — simulate tab close or Stop App!
        vfs.flushDirtyNodes(&mem);
        EXPECT_GT(vfs.persistSeq(), seq0);
    }

    // Session 2: Fresh MacVFS reloads RootSave.dat into ROOT_DIR_ID (not PREFS_DIR_ID!)
    {
        MacVFS vfs;
        vfs.initApplication("RootSaver", appRf, {}, fourCC("RSAV"));
        vfs.setHostPersistDir(tmpDir.string());

        const auto* rootNode = vfs.resolveNode(MacVFS::DEFAULT_VREFNUM, MacVFS::ROOT_DIR_ID, "RootSave.dat");
        ASSERT_NE(rootNode, nullptr);
        EXPECT_EQ(rootNode->parentId, MacVFS::ROOT_DIR_ID);
        EXPECT_EQ(rootNode->fileType, fourCC("SAVE"));
        EXPECT_EQ(rootNode->creator, fourCC("RSAV"));
        EXPECT_EQ(std::string(rootNode->dataFork.begin(), rootNode->dataFork.end()), "SCORE=99999");
        EXPECT_EQ(vfs.resolveNode(MacVFS::DEFAULT_VREFNUM, MacVFS::PREFS_DIR_ID, "RootSave.dat"), nullptr);
    }

    fs::remove_all(tmpDir, ec);
}

TEST(MacVFSTest, SystemResourceFileRefNum1FallbackAndReadOnly) {
    // Verifies the built-in Mac OS 7.5.5 System Resource File (refNum = 1):
    // CURS 1..4, PAT# 0 (38 patterns), ICON 0/1/2 (Stop/Note/Caution), STR# -16395, clut 8/4/1,
    // GetResource fallback vs Get1Resource isolation, UseResFile(0/1), CloseResFile(1) guard,
    // and app resource override precedence.
    Memory mem;
    MacVFS vfs;

    ResourceFork appRf;
    appRf.addResource(fourCC("CURS"), 1, std::vector<uint8_t>(68, 0xA5), "AppIBeamOverride");
    vfs.initApplication("SysResTest", appRf, {}, fourCC("TEST"));
    EXPECT_EQ(vfs.curResFile(), MacVFS::APP_RES_REFNUM);

    // 1. App override wins for CURS 1, while CURS 2..4 fall back to System (refNum = 1)
    uint32_t hCurs1 = vfs.loadResourceHandle(mem, fourCC("CURS"), 1, false, true);
    ASSERT_NE(hCurs1, 0u);
    EXPECT_EQ(vfs.homeResFile(hCurs1, &mem), MacVFS::APP_RES_REFNUM);
    EXPECT_EQ(mem.read8(mem.derefHandle(hCurs1)), 0xA5u);

    for (int16_t cid = 2; cid <= 4; ++cid) {
        uint32_t hc = vfs.loadResourceHandle(mem, fourCC("CURS"), cid, false, true);
        ASSERT_NE(hc, 0u) << "CURS " << cid;
        EXPECT_EQ(vfs.homeResFile(hc, &mem), MacVFS::SYS_RES_REFNUM);
        EXPECT_EQ(mem.getHandleSize(hc), 68u);
    }

    // 2. Get1Resource on APP_RES_REFNUM does NOT leak System resources
    EXPECT_EQ(vfs.loadResourceHandle(mem, fourCC("CURS"), 4, true, true), 0u);
    EXPECT_EQ(vfs.loadResourceHandle(mem, fourCC("PAT#"), 0, true, true), 0u);

    // 3. PAT# 0 has 38 patterns (2 + 38*8 = 306 bytes)
    uint32_t hPat = vfs.loadResourceHandle(mem, fourCC("PAT#"), 0, false, true);
    ASSERT_NE(hPat, 0u);
    EXPECT_EQ(vfs.homeResFile(hPat, &mem), MacVFS::SYS_RES_REFNUM);
    EXPECT_EQ(mem.getHandleSize(hPat), 306u);
    EXPECT_EQ(mem.read16(mem.derefHandle(hPat)), 38u);

    // 4. ICON 0/1/2 (Stop/Note/Caution) are 128-byte non-zero 32x32 bitmaps
    for (int16_t iid = 0; iid <= 2; ++iid) {
        uint32_t hi = vfs.loadResourceHandle(mem, fourCC("ICON"), iid, false, true);
        ASSERT_NE(hi, 0u) << "ICON " << iid;
        EXPECT_EQ(vfs.homeResFile(hi, &mem), MacVFS::SYS_RES_REFNUM);
        EXPECT_EQ(mem.getHandleSize(hi), 128u);
        uint32_t p = mem.derefHandle(hi);
        int nonZero = 0;
        for (uint32_t b = 0; b < 128; ++b) if (mem.read8(p + b) != 0) ++nonZero;
        EXPECT_GT(nonZero, 20);
    }

    // 5. STR# -16395 & clut 1/4/8
    uint32_t hStr = vfs.loadResourceHandle(mem, fourCC("STR#"), static_cast<int16_t>(-16395), false, true);
    ASSERT_NE(hStr, 0u);
    EXPECT_EQ(vfs.homeResFile(hStr, &mem), MacVFS::SYS_RES_REFNUM);
    EXPECT_GE(mem.read16(mem.derefHandle(hStr)), 6u);

    uint32_t hClut8 = vfs.loadResourceHandle(mem, fourCC("clut"), 8, false, true);
    ASSERT_NE(hClut8, 0u);
    EXPECT_EQ(mem.getHandleSize(hClut8), 8u + 256u * 8u);
    EXPECT_EQ(mem.read16(mem.derefHandle(hClut8) + 6), 255u);

    uint32_t hClut4 = vfs.loadResourceHandle(mem, fourCC("clut"), 4, false, true);
    ASSERT_NE(hClut4, 0u);
    EXPECT_EQ(mem.getHandleSize(hClut4), 8u + 16u * 8u);
    EXPECT_EQ(mem.read16(mem.derefHandle(hClut4) + 6), 15u);

    uint32_t hClut1 = vfs.loadResourceHandle(mem, fourCC("clut"), 1, false, true);
    ASSERT_NE(hClut1, 0u);
    EXPECT_EQ(mem.getHandleSize(hClut1), 8u + 2u * 8u);
    EXPECT_EQ(mem.read16(mem.derefHandle(hClut1) + 6), 1u);

    // 6. UseResFile(0) selects System file (refNum = 1) and CloseResFile(1) is safely ignored
    vfs.useResFile(0, &mem);
    EXPECT_EQ(vfs.curResFile(), MacVFS::SYS_RES_REFNUM);
    uint32_t hSysCurs1 = vfs.loadResourceHandle(mem, fourCC("CURS"), 1, true, true);
    ASSERT_NE(hSysCurs1, 0u);
    EXPECT_EQ(vfs.homeResFile(hSysCurs1, &mem), MacVFS::SYS_RES_REFNUM);
    EXPECT_NE(mem.read8(mem.derefHandle(hSysCurs1)), 0xA5u);

    vfs.closeResFile(MacVFS::SYS_RES_REFNUM, &mem);
    EXPECT_NE(vfs.loadResourceHandle(mem, fourCC("CURS"), 4, true, true), 0u);
}

TEST(MacVFSTest, RelativeColonPathsWithAndWithoutLeadingColonAnd32BitAddresses) {
    Memory mem;
    MemoryProfile prof;
    prof.addressing32Bit = true;
    prof.extHeapMB = 64;
    mem.configureMemoryProfile(prof);
    M68kCPU cpu{mem};
    MacVFS vfs;

    ResourceFork appRf;
    appRf.addResource(fourCC("CODE"), 0, {0, 0, 0, 0});
    vfs.initApplication("StrategyGame/GameApp", appRf, {}, fourCC("GAME"));

    // Create nested subdirectories inside appDirID: "Demo Data/Rules"
    int32_t demoDirID = 0;
    int32_t rulesDirID = 0;
    ASSERT_EQ(vfs.createDir(MacVFS::DEFAULT_VREFNUM, vfs.appDirID(), "Demo Data", demoDirID), MacVFS::noErr);
    ASSERT_EQ(vfs.createDir(MacVFS::DEFAULT_VREFNUM, demoDirID, "Rules", rulesDirID), MacVFS::noErr);
    ASSERT_EQ(vfs.createFile(MacVFS::DEFAULT_VREFNUM, rulesDirID, "RULES.TXT", fourCC("TEXT"), fourCC("ttxt")),
              MacVFS::noErr);
    ASSERT_EQ(vfs.createFile(MacVFS::DEFAULT_VREFNUM, demoDirID, "data.bin", fourCC("DATA"), fourCC("GAME")),
              MacVFS::noErr);

    // 1. Both ":sub:file" and "sub:file" (no leading colon) resolve relative to appDirID
    int16_t err = MacVFS::noErr;
    const auto* n1 = vfs.resolveNode(MacVFS::APP_WD_REFNUM, 0, ":Demo Data:Rules:RULES.TXT", &err);
    ASSERT_NE(n1, nullptr);
    EXPECT_EQ(err, MacVFS::noErr);
    EXPECT_EQ(n1->name, "RULES.TXT");

    const auto* n2 = vfs.resolveNode(MacVFS::APP_WD_REFNUM, 0, "Demo Data:Rules:RULES.TXT", &err);
    ASSERT_NE(n2, nullptr);
    EXPECT_EQ(err, MacVFS::noErr);
    EXPECT_EQ(n2->id, n1->id);

    const auto* n3 = vfs.resolveNode(MacVFS::DEFAULT_VREFNUM, vfs.appDirID(), "Demo Data:data.bin", &err);
    ASSERT_NE(n3, nullptr);
    EXPECT_EQ(n3->name, "data.bin");

    // 2. Trailing colon on relative directory path without leading colon resolves the directory
    const auto* d1 = vfs.resolveNode(MacVFS::DEFAULT_VREFNUM, vfs.appDirID(), "Demo Data:Rules:", &err);
    ASSERT_NE(d1, nullptr);
    EXPECT_TRUE(d1->isDir);
    EXPECT_EQ(d1->id, rulesDirID);

    // 3. Full volume path starting with volumeName_ still resolves from ROOT_DIR_ID
    const auto* prefs = vfs.resolveNode(MacVFS::APP_WD_REFNUM, 0, "Macintosh HD:System Folder:Preferences", &err);
    ASSERT_NE(prefs, nullptr);
    EXPECT_EQ(prefs->id, MacVFS::PREFS_DIR_ID);

    // 4. Relative path under ROOT_DIR_ID without volumeName_ also resolves from root
    const auto* prefs2 = vfs.resolveNode(MacVFS::DEFAULT_VREFNUM, MacVFS::ROOT_DIR_ID, "System Folder:Preferences", &err);
    ASSERT_NE(prefs2, nullptr);
    EXPECT_EQ(prefs2->id, MacVFS::PREFS_DIR_ID);

    // 5. Missing subdirectory without leading colon returns dirNFErr instead of leaking into root
    int32_t badParent = 0;
    std::string badLeaf;
    EXPECT_EQ(vfs.resolveParentAndName(MacVFS::DEFAULT_VREFNUM, vfs.appDirID(), "MissingSub:file.txt", badParent, badLeaf),
              MacVFS::dirNFErr);

    // 6. Traversing through a non-directory file returns dirNFErr
    EXPECT_EQ(vfs.resolveParentAndName(MacVFS::DEFAULT_VREFNUM, vfs.appDirID(), "Demo Data:data.bin:child", badParent, badLeaf),
              MacVFS::dirNFErr);

    // 7. Ascending parent with "::" from inside Demo Data works
    const auto* up = vfs.resolveNode(MacVFS::DEFAULT_VREFNUM, rulesDirID, "::data.bin", &err);
    ASSERT_NE(up, nullptr);
    EXPECT_EQ(up->name, "data.bin");

    // 8. 32-bit EXT_RAM ParamBlock and string pointers work through handleOSTrap / handleHFSDispatch
    uint32_t pb = EXT_RAM_BASE + 0x1000u;
    uint32_t nm = EXT_RAM_BASE + 0x1200u;
    uint32_t sp = EXT_RAM_BASE + 0x1300u;
    ASSERT_NE(mem.rawWritableSlice(pb, 256), nullptr);
    mem.zeroBytes(pb, 128);
    mem.writePString(nm, "Demo Data:Rules:RULES.TXT");
    mem.write32(pb + 18, nm);
    mem.write16(pb + 22, static_cast<uint16_t>(MacVFS::DEFAULT_VREFNUM));
    mem.write32(pb + 28, sp);
    mem.write32(pb + 48, static_cast<uint32_t>(vfs.appDirID()));
    cpu.a[0] = pb;
    cpu.d[0] = 0x001B; // FSMakeFSSpec
    ASSERT_TRUE(vfs.handleOSTrap(0xA260, cpu, mem));
    EXPECT_EQ(static_cast<int16_t>(cpu.d[0] & 0xFFFFu), MacVFS::noErr);
    EXPECT_EQ(static_cast<int32_t>(mem.read32(sp + 2)), rulesDirID);
    EXPECT_EQ(mem.readPString(sp + 6), "RULES.TXT");

    // Open data fork via PBHOpenDF using EXT_RAM ParamBlock
    mem.zeroBytes(pb, 128);
    mem.write32(pb + 18, nm);
    mem.write16(pb + 22, static_cast<uint16_t>(MacVFS::DEFAULT_VREFNUM));
    mem.write8(pb + 27, 1);
    mem.write32(pb + 48, static_cast<uint32_t>(vfs.appDirID()));
    cpu.a[0] = pb;
    cpu.d[0] = 0x001A;
    ASSERT_TRUE(vfs.handleOSTrap(0xA260, cpu, mem));
    EXPECT_EQ(static_cast<int16_t>(cpu.d[0] & 0xFFFFu), MacVFS::noErr);
    EXPECT_GT(static_cast<int16_t>(mem.read16(pb + 24)), 0);
}

// =========================================================================
// MacAudio Multi-Channel PCM 'snd ' Mixer Tests
// =========================================================================

TEST(MacAudioPCMTest, Format1And2StdExtCmpDecodersAndMixer) {
    auto push16 = [](std::vector<uint8_t>& b, uint16_t v) {
        b.push_back(static_cast<uint8_t>(v >> 8));
        b.push_back(static_cast<uint8_t>(v & 0xFF));
    };
    auto push32 = [&](std::vector<uint8_t>& b, uint32_t v) {
        push16(b, static_cast<uint16_t>(v >> 16));
        push16(b, static_cast<uint16_t>(v & 0xFFFF));
    };

    // 1. Format 1 'snd ' (stdSH, 22254.5 Hz 8-bit unsigned PCM)
    std::vector<uint8_t> snd1;
    push16(snd1, 1);           // Format 1
    push16(snd1, 1);           // 1 synth
    push16(snd1, 5);           // sampledSynth
    push32(snd1, 0);           // init
    push16(snd1, 1);           // 1 command
    push16(snd1, 0x8051);      // bufferCmd | dataOffsetFlag
    push16(snd1, 0);
    push32(snd1, 20);          // offset to SoundHeader
    push32(snd1, 0);           // samplePtr = inline
    push32(snd1, 200);         // 200 samples (~9 ms)
    push32(snd1, 0x56EE8BA3u); // 22254.545 Hz
    push32(snd1, 0);
    push32(snd1, 0);
    snd1.push_back(0x00);      // stdSH
    snd1.push_back(60);        // baseFrequency
    for (int i = 0; i < 200; ++i) {
        snd1.push_back(((i / 8) & 1) ? 224 : 32);
    }

    MacAudio audio;
    audio.setVolume(0.8f);
    audio.setMuted(false);
    ASSERT_TRUE(audio.playSndResource(snd1.data(), snd1.size(), 1));
    EXPECT_TRUE(audio.isChannelBusy(1));

    float buf[512] = {};
    audio.mixSamples(buf, 256); // ~5.8 ms
    float peak = 0.0f;
    for (int i = 0; i < 256; ++i) peak = std::max(peak, std::fabs(buf[i]));
    EXPECT_GT(peak, 0.1f);
    EXPECT_LE(peak, 1.0f);
    EXPECT_TRUE(audio.isChannelBusy(1));

    audio.mixSamples(buf, 256); // finishes remaining ~3.2 ms
    EXPECT_FALSE(audio.isChannelBusy(1));

    // 2. Format 2 'snd ' (extSH, 16-bit big-endian stereo PCM)
    std::vector<uint8_t> snd2;
    push16(snd2, 2);           // Format 2
    push16(snd2, 0);           // refCount
    push16(snd2, 1);           // 1 command
    push16(snd2, 0x8051);      // bufferCmd | dataOffsetFlag
    push16(snd2, 0);
    push32(snd2, 14);          // offset to extSH
    // 64-byte extSH header
    size_t hdrStart = snd2.size();
    snd2.resize(hdrStart + 64, 0);
    auto wr16At = [&](size_t off, uint16_t v) {
        snd2[off] = static_cast<uint8_t>(v >> 8);
        snd2[off + 1] = static_cast<uint8_t>(v & 0xFF);
    };
    auto wr32At = [&](size_t off, uint32_t v) {
        wr16At(off, static_cast<uint16_t>(v >> 16));
        wr16At(off + 2, static_cast<uint16_t>(v & 0xFFFF));
    };
    wr32At(hdrStart + 4, 2);           // numChannels = 2
    wr32At(hdrStart + 8, 0x2B7745D1u); // 11127.27 Hz
    snd2[hdrStart + 20] = 0xFF;        // extSH
    wr32At(hdrStart + 22, 64);         // 64 stereo frames
    wr16At(hdrStart + 48, 16);         // 16-bit samples
    for (int i = 0; i < 64; ++i) {
        int16_t s = (i & 1) ? 16384 : -16384;
        push16(snd2, static_cast<uint16_t>(s)); // L
        push16(snd2, static_cast<uint16_t>(s)); // R
    }

    std::vector<float> decoded;
    double rate = 0.0;
    ASSERT_TRUE(MacAudio::decodeSndResource(snd2.data(), snd2.size(), decoded, rate));
    EXPECT_EQ(decoded.size(), 64u);
    EXPECT_NEAR(rate, 11127.27, 1.0);
    EXPECT_NEAR(decoded[1], 0.5f, 1e-3f);

    // 3. Headless advancePlayback & stopChannel never hang
    audio.setChannelVolume(2, 0.5f);
    EXPECT_FLOAT_EQ(audio.channelVolume(2), 0.5f);
    ASSERT_TRUE(audio.playSndResource(snd1.data(), snd1.size(), 2));
    EXPECT_TRUE(audio.isChannelBusy(2));
    audio.advancePlayback(0.05f);
    EXPECT_FALSE(audio.isChannelBusy(2));

    ASSERT_TRUE(audio.playSndResource(snd1.data(), snd1.size(), 3));
    audio.stopChannel(3);
    EXPECT_FALSE(audio.isChannelBusy(3));
}

TEST(MacAudioPCMTest, PhaseContinuousDoubleBufferStreaming) {
    MacAudio audio;
    audio.setVolume(0.8f);
    audio.setMuted(false);

    // Feed a continuous 440 Hz sine wave split across 4 double-buffer chunks at 22254.545 Hz (8-bit unsigned)
    constexpr double kRate = 22254.54545;
    constexpr size_t kChunkFrames = 256;
    constexpr double kTwoPi = 6.28318530717958647692;
    auto genChunk8 = [&](size_t startIdx) {
        std::vector<uint8_t> pcm(kChunkFrames);
        for (size_t i = 0; i < kChunkFrames; ++i) {
            double s = std::sin(kTwoPi * 440.0 * static_cast<double>(startIdx + i) / kRate);
            int val = static_cast<int>(std::lround(128.0 + s * 100.0));
            pcm[i] = static_cast<uint8_t>(std::clamp(val, 0, 255));
        }
        return pcm;
    };

    auto c0 = genChunk8(0);
    auto c1 = genChunk8(kChunkFrames);
    audio.enqueueStreamPcm(7, c0.data(), kChunkFrames, 1, 8, kRate);
    audio.enqueueStreamPcm(7, c1.data(), kChunkFrames, 1, 8, kRate);
    EXPECT_TRUE(audio.isChannelBusy(7));
    EXPECT_GT(audio.queuedStreamFrames(7), 900u);

    // Render 512 output samples (crosses cleanly from c0 into c1!) and verify smooth waveform + strong RMS
    std::vector<float> out(512, 0.0f);
    audio.renderSamples(out.data(), 512);
    double sumSq = 0.0;
    float maxJump = 0.0f;
    for (size_t i = 0; i < out.size(); ++i) {
        sumSq += static_cast<double>(out[i]) * static_cast<double>(out[i]);
        if (i > 0) maxJump = std::max(maxJump, std::fabs(out[i] - out[i - 1]));
    }
    double rms = std::sqrt(sumSq / static_cast<double>(out.size()));
    EXPECT_GT(rms, 0.15);
    // Smooth 440 Hz sine at 44.1 kHz has tiny sample-to-sample delta (no boundary click/pop!)
    EXPECT_LT(maxJump, 0.12f);

    // Enqueue 16-bit big-endian stereo chunk on channel 8 and verify stereo downmix + stopStream
    std::vector<uint8_t> pcm16(128 * 4, 0);
    for (size_t i = 0; i < 128; ++i) {
        int16_t s = static_cast<int16_t>(std::sin(kTwoPi * 880.0 * static_cast<double>(i) / 44100.0) * 20000.0);
        uint16_t u = static_cast<uint16_t>(s);
        pcm16[i * 4 + 0] = static_cast<uint8_t>(u >> 8);
        pcm16[i * 4 + 1] = static_cast<uint8_t>(u & 0xFF);
        pcm16[i * 4 + 2] = static_cast<uint8_t>(u >> 8);
        pcm16[i * 4 + 3] = static_cast<uint8_t>(u & 0xFF);
    }
    audio.enqueueStreamPcm(8, pcm16.data(), 128, 2, 16, 44100.0);
    EXPECT_EQ(audio.queuedStreamFrames(8), 128u);
    audio.stopStream(8);
    EXPECT_EQ(audio.queuedStreamFrames(8), 0u);
    EXPECT_FALSE(audio.isChannelBusy(8));

    // Headless advancePlayback drains stream 7 cleanly
    audio.advancePlayback(0.1f);
    EXPECT_EQ(audio.queuedStreamFrames(7), 0u);
    EXPECT_FALSE(audio.isChannelBusy(7));
}

TEST(MacAudioPCMTest, Mace3AndMace6ExpansionAndCmpSHDecode) {
    // 1. MACE 3:1 (Exp1to3): single-shot vs multi-chunk StateBlock continuity (including inState==outState aliasing)
    const std::vector<uint8_t> mac3In = {
        0x6B, 0x6B, 0x6B, 0x94, 0x94, 0x6B, 0x29, 0xD6,
        0x49, 0xB6, 0x6B, 0x94, 0x00, 0xFF, 0x55, 0xAA
    }; // 8 mono packets = 48 output samples
    std::vector<uint8_t> mac3Full(8 * 6, 0);
    MacAudio::exp1to3(mac3In.data(), mac3Full.data(), 8);

    std::vector<uint8_t> mac3Split(8 * 6, 0);
    uint8_t state3[MacAudio::MACE_STATE_BLOCK_SIZE] = {};
    MacAudio::exp1to3(mac3In.data(), mac3Split.data(), 3, state3, state3);
    MacAudio::exp1to3(mac3In.data() + 3 * 2, mac3Split.data() + 3 * 6, 5, state3, state3);
    EXPECT_EQ(mac3Full, mac3Split);

    // Verify dynamic non-silent waveform (must swing both above and below 0x80)
    int min3 = 255, max3 = 0;
    for (uint8_t s : mac3Full) {
        min3 = std::min(min3, static_cast<int>(s));
        max3 = std::max(max3, static_cast<int>(s));
    }
    EXPECT_LT(min3, 96);
    EXPECT_GT(max3, 160);

    // 2. MACE 3:1 stereo packet-per-channel layout ([L0, L1, R0, R1]): ch 1 & ch 2 decode independently
    std::vector<uint8_t> mac3Stereo;
    const std::vector<uint8_t> mac3Right = {0x94, 0x94, 0x6B, 0x6B, 0x00, 0x00, 0xFF, 0xFF}; // 4 packets
    for (size_t p = 0; p < 4; ++p) {
        mac3Stereo.push_back(mac3In[p * 2]);
        mac3Stereo.push_back(mac3In[p * 2 + 1]);
        mac3Stereo.push_back(mac3Right[p * 2]);
        mac3Stereo.push_back(mac3Right[p * 2 + 1]);
    }
    std::vector<uint8_t> stL(24), stR(24), refR(24);
    MacAudio::exp1to3(mac3Stereo.data(), stL.data(), 4, nullptr, nullptr, 2, 1);
    MacAudio::exp1to3(mac3Stereo.data(), stR.data(), 4, nullptr, nullptr, 2, 2);
    MacAudio::exp1to3(mac3Right.data(), refR.data(), 4);
    EXPECT_EQ(stL, std::vector<uint8_t>(mac3Full.begin(), mac3Full.begin() + 24));
    EXPECT_EQ(stR, refR);

    // 3. MACE 6:1 (Exp1to6): single-shot vs multi-chunk StateBlock continuity + stereo channel extraction
    const std::vector<uint8_t> mac6In = {0x6B, 0x6B, 0x6B, 0x94, 0x94, 0x6B, 0x49, 0xB6}; // 8 mono packets = 48 samples
    std::vector<uint8_t> mac6Full(8 * 6, 0);
    MacAudio::exp1to6(mac6In.data(), mac6Full.data(), 8);

    std::vector<uint8_t> mac6Split(8 * 6, 0);
    uint8_t state6[MacAudio::MACE_STATE_BLOCK_SIZE] = {};
    MacAudio::exp1to6(mac6In.data(), mac6Split.data(), 3, state6, state6);
    MacAudio::exp1to6(mac6In.data() + 3, mac6Split.data() + 3 * 6, 5, state6, state6);
    EXPECT_EQ(mac6Full, mac6Split);

    int min6 = 255, max6 = 0;
    for (uint8_t s : mac6Full) {
        min6 = std::min(min6, static_cast<int>(s));
        max6 = std::max(max6, static_cast<int>(s));
    }
    EXPECT_LT(min6, 100);
    EXPECT_GT(max6, 156);

    std::vector<uint8_t> mac6Stereo;
    for (size_t p = 0; p < 8; ++p) {
        mac6Stereo.push_back(mac6In[p]);
        mac6Stereo.push_back(0x00); // quiet right channel
    }
    std::vector<uint8_t> st6L(48);
    MacAudio::exp1to6(mac6Stereo.data(), st6L.data(), 8, nullptr, nullptr, 2, 1);
    EXPECT_EQ(st6L, mac6Full);

    // 4. Compressed SoundHeader (cmpSH, encode=0xFE) decodes real MAC3 & MAC6 PCM (no silent stub!)
    auto makeCmpSH = [](uint32_t numCh, uint32_t numPkts, uint32_t fmt, int16_t compID,
                        const std::vector<uint8_t>& payload) {
        std::vector<uint8_t> hdr(64, 0);
        auto wr16 = [&](size_t o, uint16_t v) { hdr[o] = static_cast<uint8_t>(v >> 8); hdr[o + 1] = static_cast<uint8_t>(v & 0xFF); };
        auto wr32 = [&](size_t o, uint32_t v) { wr16(o, static_cast<uint16_t>(v >> 16)); wr16(o + 2, static_cast<uint16_t>(v & 0xFFFF)); };
        wr32(4, numCh);
        wr32(8, 0x56EE8BA3u); // 22254.545 Hz
        hdr[20] = 0xFE;       // cmpSH
        wr32(22, numPkts);
        wr32(40, fmt);
        wr16(56, static_cast<uint16_t>(compID));
        wr16(62, 8);
        hdr.insert(hdr.end(), payload.begin(), payload.end());
        return hdr;
    };

    auto cmp3 = makeCmpSH(1, 8, fourCC("MAC3"), 3, mac3In);
    std::vector<float> dec3;
    double rate3 = 0.0;
    ASSERT_TRUE(MacAudio::decodeSoundHeader(cmp3.data(), cmp3.size(), dec3, rate3));
    ASSERT_EQ(dec3.size(), 48u);
    float peak3 = 0.0f;
    for (float v : dec3) peak3 = std::max(peak3, std::fabs(v));
    EXPECT_GT(peak3, 0.3f);

    auto cmp6 = makeCmpSH(2, 8, fourCC("MAC6"), 4, mac6Stereo);
    std::vector<float> dec6;
    double rate6 = 0.0;
    ASSERT_TRUE(MacAudio::decodeSoundHeader(cmp6.data(), cmp6.size(), dec6, rate6));
    ASSERT_EQ(dec6.size(), 48u);
    float peak6 = 0.0f;
    for (float v : dec6) peak6 = std::max(peak6, std::fabs(v));
    EXPECT_GT(peak6, 0.15f);
}

TEST(MacAudioPCMTest, ClassicSoundDriverFFSynthAndSWSynth) {
    MacAudio audio;
    audio.setVolume(0.8f);
    audio.setMuted(false);

    // 1. Free-Form Synthesizer (FFSynthRec, mode=0, count=0x00008000 = 11127.27 Hz like Shufflepuck ASND)
    std::vector<uint8_t> ffRec(6 + 200, 0);
    ffRec[0] = 0x00; ffRec[1] = 0x00; // mode = 0 (ffMode)
    ffRec[2] = 0x00; ffRec[3] = 0x00; ffRec[4] = 0x80; ffRec[5] = 0x00; // FixRatio(1, 2) -> 11127.27 Hz
    for (size_t i = 0; i < 200; ++i) {
        ffRec[6 + i] = ((i / 6) & 1) ? 230 : 26;
    }
    ASSERT_TRUE(audio.playSoundDriverBuffer(ffRec.data(), ffRec.size()));
    EXPECT_TRUE(audio.isChannelBusy(MacAudio::SOUND_DRIVER_CHANNEL));

    std::vector<float> out(512, 0.0f);
    audio.renderSamples(out.data(), 512);
    float peak = 0.0f;
    for (float v : out) peak = std::max(peak, std::fabs(v));
    EXPECT_GT(peak, 0.15f);

    // Starting a new .Sound buffer replaces the previous one without clobbering Sound Manager channel 1
    std::vector<uint8_t> pcmCh1(2000, 220); // ~90 ms so it stays busy past a 512-sample (11.6 ms) render
    ASSERT_TRUE(audio.playPcm8(pcmCh1.data(), pcmCh1.size(), 22254.545, 1));
    EXPECT_TRUE(audio.isChannelBusy(1));

    // 2. Square-Wave Synthesizer (SWSynthRec, mode=-1, 440 Hz tone for 6 ticks = 0.1s)
    std::vector<uint8_t> swRec = {
        0xFF, 0xFF,             // mode = -1 (swMode)
        0x06, 0xF4,             // count = 1780 -> 783360 / 1780 ≈ 440.1 Hz
        0x00, 0xC8,             // amplitude = 200
        0x00, 0x06,             // duration = 6 ticks (0.1 s)
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00 // terminator
    };
    ASSERT_TRUE(audio.playSoundDriverBuffer(swRec.data(), swRec.size()));
    EXPECT_TRUE(audio.isChannelBusy(MacAudio::SOUND_DRIVER_CHANNEL));
    EXPECT_TRUE(audio.isChannelBusy(1)); // Sound Manager channel 1 untouched!

    std::fill(out.begin(), out.end(), 0.0f);
    audio.renderSamples(out.data(), 512);
    float swPeak = 0.0f;
    for (float v : out) swPeak = std::max(swPeak, std::fabs(v));
    EXPECT_GT(swPeak, 0.1f);

    audio.stopChannel(MacAudio::SOUND_DRIVER_CHANNEL);
    EXPECT_FALSE(audio.isChannelBusy(MacAudio::SOUND_DRIVER_CHANNEL));
    EXPECT_TRUE(audio.isChannelBusy(1));
}

// =========================================================================
// DiskLoader HFS (Extents Overflow + Folders + APM + DC42) & MFS Tests
// =========================================================================

TEST(DiskLoaderSubsysTest, HFSMultiExtentOverflowSubfoldersDC42AndAPM) {
    // Build a minimal valid HFS disk image (64 KB = 128 sectors, alBlkSiz = 512, alBlSt = 4)
    constexpr size_t kBlkSize = 512;
    constexpr uint16_t kAlBlSt = 4; // allocation block 0 starts at byte 2048
    std::vector<uint8_t> img(64 * 1024, 0);

    auto wr16 = [&](size_t off, uint16_t v) {
        img[off] = static_cast<uint8_t>(v >> 8);
        img[off + 1] = static_cast<uint8_t>(v & 0xFF);
    };
    auto wr32 = [&](size_t off, uint32_t v) {
        wr16(off, static_cast<uint16_t>(v >> 16));
        wr16(off + 2, static_cast<uint16_t>(v & 0xFFFF));
    };
    auto blkOff = [&](uint16_t blk) -> size_t {
        return static_cast<size_t>(kAlBlSt) * 512u + static_cast<size_t>(blk) * kBlkSize;
    };

    // MDB at offset 1024
    wr16(1024 + 0, 0x4244u); // 'BD' HFS signature
    wr16(1024 + 18, 120);    // drNmAlBlks
    wr32(1024 + 20, kBlkSize);
    wr16(1024 + 28, kAlBlSt);
    wr16(1024 + 34, 80);     // drFreeBks
    const std::string volName = "MacPaint Disk";
    img[1024 + 36] = static_cast<uint8_t>(volName.size());
    std::memcpy(&img[1024 + 37], volName.data(), volName.size());

    // Extents Overflow B-Tree: 2 blocks at alloc blocks 0..1 (header node 0, leaf node 1)
    wr32(1024 + 130, 1024); // drXTFlSize
    wr16(1024 + 134, 0);    // startBlk = 0
    wr16(1024 + 136, 2);    // blkCnt = 2

    // Catalog B-Tree: 2 blocks at alloc blocks 2..3 (header node 0, leaf node 1)
    wr32(1024 + 146, 1024); // drCTFlSize
    wr16(1024 + 150, 2);    // startBlk = 2
    wr16(1024 + 152, 2);    // blkCnt = 2

    // Populate Extents Overflow Header Node (blk 0) & Leaf Node (blk 1)
    size_t xt0 = blkOff(0);
    wr32(xt0 + 14 + 10, 1);   // firstLeaf = 1
    wr16(xt0 + 14 + 18, 512); // nodeSize = 512

    size_t xt1 = blkOff(1);
    img[xt1 + 8] = 0xFF;      // leaf node
    wr16(xt1 + 10, 1);        // 1 overflow record
    size_t xtRec = xt1 + 14;
    img[xtRec + 0] = 7;       // keyLen = 7
    img[xtRec + 1] = 0xFF;    // resource fork overflow
    wr32(xtRec + 2, 42);      // fileID = 42
    wr16(xtRec + 6, 3);       // startFABN = 3 (after first 3 single-block extents!)
    // Overflow extent #4 lives at alloc block 20 (1 block)
    wr16(xtRec + 8, 20);
    wr16(xtRec + 10, 1);
    wr16(xt1 + 510, 14);      // record 0 offset

    // Populate Catalog Header Node (blk 2) & Leaf Node (blk 3)
    size_t ct0 = blkOff(2);
    img[ct0 + 8] = 0x01;      // header node (ndHdrNode)
    wr32(ct0 + 14 + 10, 1);   // firstLeaf = 1
    wr16(ct0 + 14 + 18, 512); // nodeSize = 512

    size_t ct1 = blkOff(3);
    img[ct1 + 8] = 0xFF;      // leaf node
    wr16(ct1 + 10, 2);        // 2 records: directory "MacPaint 2.0" (ID 16) + file "MacPaint" (ID 42)

    // Record 0: Directory "MacPaint 2.0" (parentId=2, dirId=16)
    size_t r0 = ct1 + 14;
    const std::string dirName = "MacPaint 2.0";
    img[r0 + 0] = static_cast<uint8_t>(6 + dirName.size());
    wr32(r0 + 2, 2); // parentId = root (2)
    img[r0 + 6] = static_cast<uint8_t>(dirName.size());
    std::memcpy(&img[r0 + 7], dirName.data(), dirName.size());
    size_t r0Data = r0 + 1 + img[r0];
    if (r0Data & 1u) r0Data++;
    img[r0Data + 0] = 1; // cdrType = Directory
    wr32(r0Data + 6, 16); // dirDirID = 16
    wr16(ct1 + 510, static_cast<uint16_t>(r0 - ct1));

    // Record 1: File "MacPaint" (parentId=16, fileId=42, APPL/MPNT)
    // Data fork: 100 bytes at block 10
    // Resource fork: 1800 bytes fragmented across 4 NON-CONTIGUOUS blocks: 12, 14, 16 (inline) + 20 (overflow!)
    size_t r1 = r0Data + 70;
    const std::string appName = "MacPaint";
    img[r1 + 0] = static_cast<uint8_t>(6 + appName.size());
    wr32(r1 + 2, 16); // parentId = 16 ("MacPaint 2.0")
    img[r1 + 6] = static_cast<uint8_t>(appName.size());
    std::memcpy(&img[r1 + 7], appName.data(), appName.size());
    size_t r1Data = r1 + 1 + img[r1];
    if (r1Data & 1u) r1Data++;
    img[r1Data + 0] = 2; // cdrType = File
    wr32(r1Data + 4, fourCC("APPL"));
    wr32(r1Data + 8, fourCC("MPNT"));
    wr32(r1Data + 20, 42);   // fileID
    wr32(r1Data + 26, 100);  // data fork logical len
    wr32(r1Data + 36, 1800); // resource fork logical len (3.5 blocks -> requires 4th overflow extent!)
    // Data fork extent: block 10, count 1
    wr16(r1Data + 74, 10); wr16(r1Data + 76, 1);
    // Resource fork inline 3 extents: blocks 12(1), 14(1), 16(1)
    wr16(r1Data + 86, 12); wr16(r1Data + 88, 1);
    wr16(r1Data + 90, 14); wr16(r1Data + 92, 1);
    wr16(r1Data + 94, 16); wr16(r1Data + 96, 1);
    wr16(ct1 + 508, static_cast<uint16_t>(r1 - ct1));

    // Fill fork payload bytes with distinctive markers per fragment
    std::memset(&img[blkOff(10)], 0x5A, 100);
    std::memset(&img[blkOff(12)], 0x11, 512);
    std::memset(&img[blkOff(14)], 0x22, 512);
    std::memset(&img[blkOff(16)], 0x33, 512);
    std::memset(&img[blkOff(20)], 0x44, 512);

    // 1. Parse raw HFS image
    MountedVolume vol;
    ASSERT_TRUE(DiskLoader::parseHFS(img, vol));
    EXPECT_EQ(vol.format, "HFS");
    EXPECT_EQ(vol.name, "MacPaint Disk");
    ASSERT_EQ(vol.files.size(), 1u);
    const auto& f = vol.files[0];
    EXPECT_EQ(f.name, "MacPaint 2.0/MacPaint");
    EXPECT_EQ(f.fileType, fourCC("APPL"));
    EXPECT_EQ(f.creator, fourCC("MPNT"));
    EXPECT_TRUE(f.executable);
    ASSERT_EQ(f.dataFork.size(), 100u);
    EXPECT_EQ(f.dataFork[0], 0x5Au);
    ASSERT_EQ(f.resourceFork.size(), 1800u);
    EXPECT_EQ(f.resourceFork[0], 0x11u);
    EXPECT_EQ(f.resourceFork[512], 0x22u);
    EXPECT_EQ(f.resourceFork[1024], 0x33u);
    EXPECT_EQ(f.resourceFork[1536], 0x44u); // Came from Extents Overflow B-Tree!
    EXPECT_EQ(f.resourceFork[1799], 0x44u);

    // 2. Wrap the exact same HFS image inside an 84-byte Disk Copy 4.2 header
    std::vector<uint8_t> dc42(84 + img.size(), 0);
    dc42[0] = 4;
    std::memcpy(&dc42[1], "Test", 4);
    uint32_t dsz = static_cast<uint32_t>(img.size());
    dc42[64] = static_cast<uint8_t>(dsz >> 24);
    dc42[65] = static_cast<uint8_t>(dsz >> 16);
    dc42[66] = static_cast<uint8_t>(dsz >> 8);
    dc42[67] = static_cast<uint8_t>(dsz & 0xFF);
    dc42[82] = 0x01;
    dc42[83] = 0x00;
    std::memcpy(&dc42[84], img.data(), img.size());

    MountedVolume dcVol;
    ASSERT_TRUE(DiskLoader::parseHFS(dc42, dcVol));
    EXPECT_EQ(dcVol.name, "MacPaint Disk");
    ASSERT_EQ(dcVol.files.size(), 1u);
    EXPECT_EQ(dcVol.files[0].resourceFork.size(), 1800u);

    // 3. Wrap the HFS image inside an Apple Partition Map (APM: 'ER' + 'PM' Apple_HFS at sector 4)
    std::vector<uint8_t> apm(4 * 512 + img.size(), 0);
    apm[0] = 'E'; apm[1] = 'R';
    apm[2] = 0x02; apm[3] = 0x00; // 512-byte sectors
    size_t pm = 512;
    apm[pm + 0] = 'P'; apm[pm + 1] = 'M';
    apm[pm + 7] = 1;  // mapBlkCnt = 1
    apm[pm + 11] = 4; // partStart = sector 4
    uint32_t partSectors = static_cast<uint32_t>(img.size() / 512u);
    apm[pm + 12] = static_cast<uint8_t>(partSectors >> 24);
    apm[pm + 13] = static_cast<uint8_t>(partSectors >> 16);
    apm[pm + 14] = static_cast<uint8_t>(partSectors >> 8);
    apm[pm + 15] = static_cast<uint8_t>(partSectors & 0xFF);
    std::memcpy(&apm[pm + 48], "Apple_HFS", 10);
    std::memcpy(&apm[4 * 512], img.data(), img.size());

    MountedVolume apmVol;
    ASSERT_TRUE(DiskLoader::parseHFS(apm, apmVol));
    EXPECT_EQ(apmVol.name, "MacPaint Disk");
    ASSERT_EQ(apmVol.files.size(), 1u);
    EXPECT_EQ(apmVol.files[0].resourceFork[1799], 0x44u);
}

TEST(DiskLoaderSubsysTest, MFS12BitFATMultiBlockForks) {
    // Build a synthetic 400K-style MFS disk image (alBlkSiz = 1024, dirStart = 4, dirBlocks = 2, alBlSt = 6)
    std::vector<uint8_t> img(32 * 1024, 0);
    auto wr16 = [&](size_t off, uint16_t v) {
        img[off] = static_cast<uint8_t>(v >> 8);
        img[off + 1] = static_cast<uint8_t>(v & 0xFF);
    };
    auto wr32 = [&](size_t off, uint32_t v) {
        wr16(off, static_cast<uint16_t>(v >> 16));
        wr16(off + 2, static_cast<uint16_t>(v & 0xFFFF));
    };
    auto setFat12 = [&](uint16_t blk, uint16_t val) {
        size_t idx = static_cast<size_t>(blk - 2);
        size_t bo = 1024 + 64 + (idx * 3) / 2;
        if ((idx & 1u) == 0) {
            img[bo] = static_cast<uint8_t>((val >> 4) & 0xFF);
            img[bo + 1] = static_cast<uint8_t>((img[bo + 1] & 0x0F) | ((val & 0x0F) << 4));
        } else {
            img[bo] = static_cast<uint8_t>((img[bo] & 0xF0) | ((val >> 8) & 0x0F));
            img[bo + 1] = static_cast<uint8_t>(val & 0xFF);
        }
    };
    auto mfsBlkOff = [&](uint16_t blk) -> size_t {
        return 6u * 512u + static_cast<size_t>(blk - 2u) * 1024u;
    };

    wr16(1024 + 0, 0xD2D7u); // MFS signature
    wr16(1024 + 14, 4);      // dirStart = sector 4
    wr16(1024 + 16, 2);      // dirBlocks = 2
    wr16(1024 + 18, 24);     // numAllocBlocks
    wr32(1024 + 20, 1024);   // allocBlockSize
    wr16(1024 + 28, 6);      // firstAllocBlock = sector 6
    wr16(1024 + 34, 19);     // freeBlocks
    const std::string vn = "MacPaint 1.0";
    img[1024 + 36] = static_cast<uint8_t>(vn.size());
    std::memcpy(&img[1024 + 37], vn.data(), vn.size());

    // Chain data fork: blk 2 -> blk 4 -> 0x001 (EOF) (1500 bytes)
    setFat12(2, 4);
    setFat12(4, 1);
    // Chain resource fork: blk 3 -> blk 5 -> 0x001 (EOF) (1200 bytes)
    setFat12(3, 5);
    setFat12(5, 1);

    std::memset(&img[mfsBlkOff(2)], 0xA1, 1024);
    std::memset(&img[mfsBlkOff(4)], 0xA2, 1024);
    std::memset(&img[mfsBlkOff(3)], 0xB1, 1024);
    std::memset(&img[mfsBlkOff(5)], 0xB2, 1024);

    // Directory entry at sector 4 (byte 2048)
    size_t d = 4 * 512;
    img[d + 0] = 0x80; // in use
    wr32(d + 2, fourCC("APPL"));
    wr32(d + 6, fourCC("MPNT"));
    wr32(d + 18, 7);    // nodeId
    wr16(d + 22, 2);    // data start blk = 2
    wr32(d + 24, 1500); // data len
    wr16(d + 32, 3);    // rsrc start blk = 3
    wr32(d + 34, 1200); // rsrc len
    const std::string fn = "MacPaint";
    img[d + 50] = static_cast<uint8_t>(fn.size());
    std::memcpy(&img[d + 51], fn.data(), fn.size());

    MountedVolume vol;
    ASSERT_TRUE(DiskLoader::parseMFS(img, vol));
    EXPECT_EQ(vol.format, "MFS");
    EXPECT_EQ(vol.name, "MacPaint 1.0");
    EXPECT_EQ(vol.freeBytes, 19u * 1024u);
    ASSERT_EQ(vol.files.size(), 1u);
    const auto& f = vol.files[0];
    EXPECT_EQ(f.name, "MacPaint");
    EXPECT_TRUE(f.executable);
    EXPECT_EQ(f.nodeId, 7u);
    ASSERT_EQ(f.dataFork.size(), 1500u);
    EXPECT_EQ(f.dataFork[0], 0xA1u);
    EXPECT_EQ(f.dataFork[1024], 0xA2u);
    ASSERT_EQ(f.resourceFork.size(), 1200u);
    EXPECT_EQ(f.resourceFork[0], 0xB1u);
    EXPECT_EQ(f.resourceFork[1024], 0xB2u);
}

TEST(DiskLoaderSubsysTest, NDIFbcemADCAndCorruptHFSCatalogGuard) {
    // 1. Direct ADC decompression round-trip: literal run + 2-byte match + 3-byte match
    std::vector<uint8_t> adcStream;
    // Literal 4 bytes: 'A', 'B', 'C', 'D' (0x83 = 3+1 literals)
    adcStream.push_back(0x83u);
    adcStream.insert(adcStream.end(), {'A', 'B', 'C', 'D'});
    // 2-byte match: count = 4 ( ((0x04 & 0x3C)>>2) + 3 ), offset = 4 ( ((0x00)<<8 | 0x03) + 1 )
    adcStream.push_back(0x04u);
    adcStream.push_back(0x03u);
    // 3-byte match: count = 6 ( (0x02) + 4 ), offset = 8 ( 0x0007 + 1 )
    adcStream.push_back(0x42u);
    adcStream.push_back(0x00u);
    adcStream.push_back(0x07u);

    std::vector<uint8_t> dec;
    ASSERT_TRUE(DiskLoader::decompressADC(adcStream.data(), adcStream.size(), dec, 1024));
    EXPECT_EQ(std::string(dec.begin(), dec.end()), "ABCDABCDABCDAB");

    // Truncated / out-of-range back-reference cleanly fails
    std::vector<uint8_t> badAdc = {0x00u, 0x05u};
    EXPECT_FALSE(DiskLoader::decompressADC(badAdc.data(), badAdc.size(), dec, 1024));

    // 2. Build a minimal 8-sector (4096 B) valid HFS image, wrap it in NDIF 'bcem' v11 + MacBinary II
    std::vector<uint8_t> disk(4096, 0);
    auto wr16 = [&](std::vector<uint8_t>& buf, size_t off, uint16_t v) {
        buf[off] = static_cast<uint8_t>(v >> 8);
        buf[off + 1] = static_cast<uint8_t>(v & 0xFF);
    };
    auto wr32 = [&](std::vector<uint8_t>& buf, size_t off, uint32_t v) {
        wr16(buf, off, static_cast<uint16_t>(v >> 16));
        wr16(buf, off + 2, static_cast<uint16_t>(v & 0xFFFF));
    };
    wr16(disk, 1024 + 0, 0x4244u);          // 'BD'
    wr16(disk, 1024 + 18, 4);               // numAlBlks
    wr32(disk, 1024 + 20, 512);             // alBlkSiz
    wr16(disk, 1024 + 28, 4);               // alBlSt = sector 4 (byte 2048)
    disk[1024 + 36] = 8;
    std::memcpy(&disk[1024 + 37], "NDIFTest", 8);
    wr32(disk, 1024 + 146, 512);            // catLen = 512
    wr16(disk, 1024 + 150, 0);              // cat start blk = 0
    wr16(disk, 1024 + 152, 1);              // cat blk cnt = 1
    // Valid B-Tree header node at byte 2048 (kind = 1, nodeSize = 512)
    disk[2048 + 8] = 0x01u;
    wr16(disk, 2048 + 14 + 18, 512);

    // Stripped/corrupt catalog header (kind != 1) must be rejected instead of mounting 0-item HFS
    {
        std::vector<uint8_t> corrupt = disk;
        corrupt[2048 + 8] = 0x55u;
        MountedVolume badVol;
        EXPECT_FALSE(DiskLoader::parseHFS(corrupt, badVol));
    }

    // Build NDIF dataFork: chunk 0 = raw first 2048 B, chunk 1 = ADC literal runs for 512 B (sector 4),
    // chunk 2 = zero sectors 5..8 (3 sectors)
    std::vector<uint8_t> dataFork(disk.begin(), disk.begin() + 2048);
    uint32_t adcOff = static_cast<uint32_t>(dataFork.size());
    for (size_t off = 0; off < 512; off += 128) {
        dataFork.push_back(0xFFu); // 128 literal bytes
        dataFork.insert(dataFork.end(), disk.begin() + 2048 + static_cast<ptrdiff_t>(off),
                        disk.begin() + 2048 + static_cast<ptrdiff_t>(off + 128));
    }
    uint32_t adcLen = static_cast<uint32_t>(dataFork.size()) - adcOff;

    std::vector<uint8_t> bcem(128 + 4 * 12, 0);
    wr32(bcem, 0, 0x000B0000u);
    wr32(bcem, 68, 8u);                     // totalSectors = 8
    wr32(bcem, 124, 4u);                    // 4 chunk entries
    wr32(bcem, 128 + 0,  (0u << 8) | 0x02u); wr32(bcem, 128 + 4, 0u);      wr32(bcem, 128 + 8, 2048u);
    wr32(bcem, 128 + 12, (4u << 8) | 0x83u); wr32(bcem, 128 + 16, adcOff); wr32(bcem, 128 + 20, adcLen);
    wr32(bcem, 128 + 24, (5u << 8) | 0x00u); wr32(bcem, 128 + 28, 0u);     wr32(bcem, 128 + 32, 0u);
    wr32(bcem, 128 + 36, (8u << 8) | 0xFFu);

    ResourceFork rf;
    rf.addResource(fourCC("bcem"), 128, bcem, "NDIFMap");
    std::vector<uint8_t> rsrcFork = rf.serialize();

    // Wrap into MacBinary II and load through DiskLoader::loadBuffer
    std::vector<uint8_t> mb(128 + ((dataFork.size() + 127u) & ~127u) + rsrcFork.size(), 0);
    mb[1] = 12;
    std::memcpy(&mb[2], "NDIFTest.img", 12);
    wr32(mb, 65, fourCC("rohd"));
    wr32(mb, 69, fourCC("ddsk"));
    wr32(mb, 83, static_cast<uint32_t>(dataFork.size()));
    wr32(mb, 87, static_cast<uint32_t>(rsrcFork.size()));
    std::memcpy(&mb[128], dataFork.data(), dataFork.size());
    std::memcpy(&mb[128 + ((dataFork.size() + 127u) & ~127u)], rsrcFork.data(), rsrcFork.size());

    MountedVolume vol;
    std::string err;
    ASSERT_TRUE(DiskLoader::loadBuffer(mb, "NDIFTest.img.bin", vol, err)) << err;
    EXPECT_EQ(vol.format, "HFS");
    EXPECT_EQ(vol.name, "NDIFTest");
}

TEST(DiskLoaderSubsysTest, MoofGCR6And2UnwrapToMFS) {
    static const uint8_t kGcrOrder[64] = {
        0x96,0x97,0x9A,0x9B,0x9D,0x9E,0x9F,0xA6,0xA7,0xAB,0xAC,0xAD,0xAE,0xAF,0xB2,0xB3,
        0xB4,0xB5,0xB6,0xB7,0xB9,0xBA,0xBB,0xBC,0xBD,0xBE,0xBF,0xCB,0xCD,0xCE,0xCF,0xD3,
        0xD6,0xD7,0xD9,0xDA,0xDB,0xDC,0xDD,0xDE,0xDF,0xE5,0xE6,0xE7,0xE9,0xEA,0xEB,0xEC,
        0xED,0xEE,0xEF,0xF2,0xF3,0xF4,0xF5,0xF6,0xF7,0xF9,0xFA,0xFB,0xFC,0xFD,0xFE,0xFF,
    };
    auto encodeSectorNibbles = [&](uint8_t trk, uint8_t sec, const std::array<uint8_t, 512>& data) {
        std::vector<uint8_t> nibs;
        auto pushAddr = [&]() {
            uint8_t tLo = trk & 0x3Fu;
            uint8_t side = (trk >> 6) & 1u;
            uint8_t fmt = 0x12u;
            uint8_t csum = static_cast<uint8_t>((tLo ^ sec ^ side ^ fmt) & 0x3Fu);
            nibs.insert(nibs.end(), {0xD5, 0xAA, 0x96, kGcrOrder[tLo], kGcrOrder[sec],
                                     kGcrOrder[side], kGcrOrder[fmt], kGcrOrder[csum], 0xDE, 0xAA});
        };
        pushAddr();
        nibs.insert(nibs.end(), {0xFF, 0xFF, 0xD5, 0xAA, 0xAD, kGcrOrder[sec]});
        std::array<uint8_t, 524> raw{};
        std::memcpy(raw.data() + 12, data.data(), 512);
        uint8_t c0 = 0, c1 = 0, c2 = 0;
        for (size_t g = 0; g < 175; ++g) {
            uint8_t v0 = raw[g * 3 + 0];
            uint8_t v1 = raw[g * 3 + 1];
            uint8_t v2 = (g < 174) ? raw[g * 3 + 2] : 0;
            uint16_t cr = static_cast<uint16_t>((c0 >> 7) & 1u);
            c0 = static_cast<uint8_t>((c0 << 1) | cr);
            uint8_t b0 = static_cast<uint8_t>(v0 ^ c0);
            uint16_t s = static_cast<uint16_t>(c1 + v0 + cr); c1 = static_cast<uint8_t>(s & 0xFFu); cr = s >> 8;
            uint8_t b1 = static_cast<uint8_t>(v1 ^ c1);
            s = static_cast<uint16_t>(c2 + v1 + cr); c2 = static_cast<uint8_t>(s & 0xFFu); cr = s >> 8;
            uint8_t b2 = static_cast<uint8_t>(v2 ^ c2);
            if (g < 174) { s = static_cast<uint16_t>(c0 + v2 + cr); c0 = static_cast<uint8_t>(s & 0xFFu); }
            uint8_t w = static_cast<uint8_t>(((b0 >> 2) & 0x30u) | ((b1 >> 4) & 0x0Cu) | ((b2 >> 6) & 0x03u));
            nibs.push_back(kGcrOrder[w]);
            nibs.push_back(kGcrOrder[b0 & 0x3Fu]);
            nibs.push_back(kGcrOrder[b1 & 0x3Fu]);
            if (g < 174) nibs.push_back(kGcrOrder[b2 & 0x3Fu]);
        }
        uint8_t cw = static_cast<uint8_t>(((c1 >> 2) & 0x30u) | ((c2 >> 4) & 0x0Cu) | ((c0 >> 6) & 0x03u));
        nibs.insert(nibs.end(), {kGcrOrder[cw], kGcrOrder[c1 & 0x3Fu], kGcrOrder[c2 & 0x3Fu], kGcrOrder[c0 & 0x3Fu], 0xDE, 0xAA, 0xFF});
        return nibs;
    };

    // Build sector 2 (offset 1024 = MFS MDB) on track 0
    std::array<uint8_t, 512> mdb{};
    mdb[0] = 0xD2u; mdb[1] = 0xD7u;
    mdb[15] = 4; mdb[17] = 1; // dirStart=4, dirBlocks=1
    mdb[22] = 0x04;           // allocBlockSize = 1024
    mdb[36] = 8;
    std::memcpy(&mdb[37], "MoofDisk", 8);
    std::vector<uint8_t> trkBytes = encodeSectorNibbles(0, 2, mdb);
    uint32_t bitCnt = static_cast<uint32_t>(trkBytes.size() * 8u);
    size_t trkBlkCnt = (trkBytes.size() + 511u) / 512u;
    trkBytes.resize(trkBlkCnt * 512u, 0xFFu);

    // Assemble MOOF v1 container: header(12) + INFO(68) + TMAP(168) + TRKS(648 + track)
    auto push32LE = [](std::vector<uint8_t>& v, uint32_t x) {
        v.push_back(static_cast<uint8_t>(x & 0xFFu));
        v.push_back(static_cast<uint8_t>((x >> 8) & 0xFFu));
        v.push_back(static_cast<uint8_t>((x >> 16) & 0xFFu));
        v.push_back(static_cast<uint8_t>((x >> 24) & 0xFFu));
    };
    auto push16LE = [](std::vector<uint8_t>& v, uint16_t x) {
        v.push_back(static_cast<uint8_t>(x & 0xFFu));
        v.push_back(static_cast<uint8_t>((x >> 8) & 0xFFu));
    };

    std::vector<uint8_t> moof = {'M', 'O', 'O', 'F', 0xFF, 0x0A, 0x0D, 0x0A, 0, 0, 0, 0};
    moof.insert(moof.end(), {'I', 'N', 'F', 'O'}); push32LE(moof, 60);
    size_t infoPos = moof.size(); moof.resize(infoPos + 60, 0);
    moof[infoPos] = 1; moof[infoPos + 1] = 1; // v1, 400K SSDD
    moof.insert(moof.end(), {'T', 'M', 'A', 'P'}); push32LE(moof, 160);
    size_t tmapPos = moof.size(); moof.resize(tmapPos + 160, 0xFFu);
    moof[tmapPos] = 0; // track 0 side 0 -> TRKS[0]
    moof.insert(moof.end(), {'T', 'R', 'K', 'S'}); push32LE(moof, static_cast<uint32_t>(1280u + trkBytes.size()));
    size_t trksPos = moof.size();
    moof.resize(trksPos + 1280u, 0);
    // Track 0 starts at absolute 512-byte block 3 (1536)
    size_t pad = 1536u - moof.size();
    moof.resize(1536u, 0);
    // Patch TRKS chunk size if pad shifted it
    push16LE(moof, 0); // dummy placeholder replaced below
    moof.resize(1536u);
    uint32_t trksPayload = static_cast<uint32_t>(1536u - trksPos + trkBytes.size());
    moof[trksPos - 4] = static_cast<uint8_t>(trksPayload & 0xFFu);
    moof[trksPos - 3] = static_cast<uint8_t>((trksPayload >> 8) & 0xFFu);
    moof[trksPos - 2] = static_cast<uint8_t>((trksPayload >> 16) & 0xFFu);
    moof[trksPos - 1] = static_cast<uint8_t>((trksPayload >> 24) & 0xFFu);
    (void)pad;
    moof[trksPos + 0] = 3; moof[trksPos + 1] = 0;
    moof[trksPos + 2] = static_cast<uint8_t>(trkBlkCnt & 0xFFu);
    moof[trksPos + 3] = static_cast<uint8_t>((trkBlkCnt >> 8) & 0xFFu);
    moof[trksPos + 4] = static_cast<uint8_t>(bitCnt & 0xFFu);
    moof[trksPos + 5] = static_cast<uint8_t>((bitCnt >> 8) & 0xFFu);
    moof[trksPos + 6] = static_cast<uint8_t>((bitCnt >> 16) & 0xFFu);
    moof[trksPos + 7] = static_cast<uint8_t>((bitCnt >> 24) & 0xFFu);
    moof.insert(moof.end(), trkBytes.begin(), trkBytes.end());

    MountedVolume vol;
    std::string err;
    ASSERT_TRUE(DiskLoader::loadBuffer(moof, "MoofDisk.moof", vol, err)) << err;
    EXPECT_EQ(vol.format, "MFS");
    EXPECT_EQ(vol.name, "MoofDisk");
}

TEST(DiskLoaderSubsysTest, AladdinInstallerMakerMultiSegmentStitch) {
    // Helper to build a minimal valid uncompressed StuffIt Classic ('SIT!'/'rLau') archive
    auto makeSitClassic = [](const std::vector<std::tuple<std::string, uint32_t, uint32_t, std::vector<uint8_t>>>& entries) {
        std::vector<uint8_t> body;
        auto push16 = [](std::vector<uint8_t>& b, uint16_t v) {
            b.push_back(static_cast<uint8_t>(v >> 8));
            b.push_back(static_cast<uint8_t>(v & 0xFF));
        };
        auto push32 = [&](std::vector<uint8_t>& b, uint32_t v) {
            push16(b, static_cast<uint16_t>(v >> 16));
            push16(b, static_cast<uint16_t>(v & 0xFFFF));
        };
        for (const auto& [name, ftype, creator, data] : entries) {
            std::vector<uint8_t> hdr(112, 0);
            hdr[0] = 0; // rsrcMethod = stored
            hdr[1] = 0; // dataMethod = stored
            uint8_t nlen = static_cast<uint8_t>(std::min<size_t>(name.size(), 63));
            hdr[2] = nlen;
            std::memcpy(&hdr[3], name.data(), nlen);
            auto wr32h = [&](size_t o, uint32_t v) {
                hdr[o] = static_cast<uint8_t>(v >> 24);
                hdr[o + 1] = static_cast<uint8_t>(v >> 16);
                hdr[o + 2] = static_cast<uint8_t>(v >> 8);
                hdr[o + 3] = static_cast<uint8_t>(v & 0xFF);
            };
            auto wr16h = [&](size_t o, uint16_t v) {
                hdr[o] = static_cast<uint8_t>(v >> 8);
                hdr[o + 1] = static_cast<uint8_t>(v & 0xFF);
            };
            wr32h(66, ftype);
            wr32h(70, creator);
            uint32_t dlen = static_cast<uint32_t>(data.size());
            wr32h(88, dlen); // dataLen
            wr32h(96, dlen); // dataCompLen
            wr16h(102, ArchiveExtractor::crc16Arc(data.data(), data.size()));
            wr16h(110, ArchiveExtractor::crc16Arc(hdr.data(), 110));
            body.insert(body.end(), hdr.begin(), hdr.end());
            body.insert(body.end(), data.begin(), data.end());
        }
        std::vector<uint8_t> sit;
        sit.insert(sit.end(), {'S', 'I', 'T', '!'});
        push16(sit, static_cast<uint16_t>(entries.size()));
        push32(sit, static_cast<uint32_t>(22 + body.size()));
        sit.insert(sit.end(), {'r', 'L', 'a', 'u'});
        sit.push_back(1);
        sit.resize(22, 0);
        sit.insert(sit.end(), body.begin(), body.end());
        return sit;
    };

    // Inner payload archive containing the actual game file
    const std::string gameBytes = "Wolf3D-Payload-Data-1234567890";
    auto innerSit = makeSitClassic({
        {"Wolfenstein 3D", fourCC("APPL"), fourCC("WOLF"),
         std::vector<uint8_t>(gameBytes.begin(), gameBytes.end())}
    });

    // Split innerSit into 2 Aladdin InstallerMaker 0x41A7/"STinSTin" segments (put seg 2 before seg 1 to test sorting!)
    size_t mid = innerSit.size() / 2;
    auto makeSeg = [&](uint16_t segNum, const uint8_t* ptr, size_t len) {
        std::vector<uint8_t> seg(100 + len, 0);
        seg[0] = 0x41; seg[1] = 0xA7;
        seg[2] = static_cast<uint8_t>(segNum >> 8);
        seg[3] = static_cast<uint8_t>(segNum & 0xFF);
        const std::string bn = "Wolf3D Installer";
        seg[4] = static_cast<uint8_t>(bn.size());
        std::memcpy(&seg[5], bn.data(), bn.size());
        std::memcpy(&seg[68], "STinSTin", 8);
        uint32_t tot = static_cast<uint32_t>(innerSit.size());
        seg[90] = static_cast<uint8_t>(tot >> 24);
        seg[91] = static_cast<uint8_t>(tot >> 16);
        seg[92] = static_cast<uint8_t>(tot >> 8);
        seg[93] = static_cast<uint8_t>(tot & 0xFF);
        std::memcpy(&seg[100], ptr, len);
        return seg;
    };

    auto seg2 = makeSeg(2, innerSit.data() + mid, innerSit.size() - mid);
    auto seg1 = makeSeg(1, innerSit.data(), mid);
    auto outerSit = makeSitClassic({
        {"Installer.2", fourCC("Seg2"), fourCC("STi1"), seg2},
        {"Installer",   fourCC("APPL"), fourCC("STi1"), seg1}
    });

    MountedVolume vol;
    std::string err;
    ASSERT_TRUE(ArchiveExtractor::extract(outerSit, "Wolf3D.sit", vol, err)) << err;
    ASSERT_EQ(vol.files.size(), 1u);
    EXPECT_EQ(vol.files[0].name, "Wolfenstein 3D");
    EXPECT_EQ(vol.files[0].fileType, fourCC("APPL"));
    EXPECT_EQ(vol.files[0].creator, fourCC("WOLF"));
    EXPECT_EQ(std::string(vol.files[0].dataFork.begin(), vol.files[0].dataFork.end()), gameBytes);
}

TEST(MacVFSTest, ResourceManagerWriteBackPersistenceAndReadOnlyGuards) {
    // Verifies ChangedResource, UpdateResFile, WriteResource, SetResInfo, GetResInfo,
    // Unique1ID, UniqueID (across ALL open files), HomeResFile, GetResAttrs, SetResAttrs,
    // mapReadOnly / resProtected guards, and full host .rsrc persistence across fresh MacVFS reload!
    namespace fs = std::filesystem;
    fs::path tmpDir = fs::temp_directory_path() / "classicmac_sprint4_res_writeback_test";
    std::error_code ec;
    fs::remove_all(tmpDir, ec);

    {
        Memory mem;
        MacVFS vfs;
        vfs.setHostPersistDir(tmpDir.string());
        ResourceFork appRf;
        appRf.addResource(fourCC("STR "), 128, {3, 'A', 'p', 'p'}, "AppStr");
        vfs.initApplication("ResTestApp", appRf, {}, fourCC("RTST"));

        // Create & open a writable preferences resource file in Preferences folder
        int16_t prefVRef = 0;
        int32_t prefDir = 0;
        ASSERT_EQ(vfs.findFolder(MacVFS::DEFAULT_VREFNUM, fourCC("pref"), true, prefVRef, prefDir), MacVFS::noErr);
        vfs.hCreateResFile(prefVRef, prefDir, "UserPrefs.rsrc", &mem);
        ASSERT_EQ(vfs.resError(), MacVFS::noErr);
        int16_t prefRef = vfs.hOpenResFile(prefVRef, prefDir, "UserPrefs.rsrc", 3, &mem);
        ASSERT_GT(prefRef, 2);
        vfs.useResFile(prefRef, &mem);

        // Unique1ID (pref file only -> 128) vs UniqueID (all open files, app has 128 -> 129!)
        EXPECT_EQ(vfs.uniqueID(fourCC("STR "), true), 128);
        EXPECT_EQ(vfs.uniqueID(fourCC("STR "), false), 129);

        // AddResource + HomeResFile + GetResInfo + SetResInfo + GetResAttrs/SetResAttrs
        uint32_t h1 = mem.newHandle(6, true);
        mem.writeBytes(mem.derefHandle(h1), reinterpret_cast<const uint8_t*>("\x05Hello"), 6);
        vfs.addResource(mem, h1, fourCC("STR "), 128, "InitialName");
        ASSERT_EQ(vfs.resError(), MacVFS::noErr);
        EXPECT_EQ(vfs.homeResFile(h1, &mem), prefRef);

        // SetResInfo renames ID 128 -> 200 and name -> "UpdatedName"
        vfs.setResInfo(h1, 200, "UpdatedName", &mem);
        ASSERT_EQ(vfs.resError(), MacVFS::noErr);
        int16_t outId = 0;
        uint32_t outType = 0;
        std::string outName;
        ASSERT_TRUE(vfs.getResInfo(h1, outId, outType, outName, &mem));
        EXPECT_EQ(outId, 200);
        EXPECT_EQ(outType, fourCC("STR "));
        EXPECT_EQ(outName, "UpdatedName");

        // Mutate handle contents in RAM + ChangedResource + WriteResource!
        ASSERT_TRUE(mem.setHandleSize(h1, 10));
        mem.writeBytes(mem.derefHandle(h1), reinterpret_cast<const uint8_t*>("\x09Persisted"), 10);
        vfs.changedResource(mem, h1);
        ASSERT_EQ(vfs.resError(), MacVFS::noErr);
        EXPECT_NE(vfs.getResAttrs(h1, &mem) & 0x02u, 0u); // resChanged set
        vfs.writeResource(mem, h1);
        ASSERT_EQ(vfs.resError(), MacVFS::noErr);
        EXPECT_EQ(vfs.getResAttrs(h1, &mem) & 0x02u, 0u); // resChanged cleared after write

        // SetResAttrs must NOT spoof resChanged (0x02), and resProtected (0x08) blocks ChangedResource/SetResInfo!
        vfs.setResAttrs(h1, 0x0Au /* resProtected | resChanged */, &mem); // 0x02 must be ignored
        ASSERT_EQ(vfs.resError(), MacVFS::noErr);
        EXPECT_EQ(vfs.getResAttrs(h1, &mem), 0x08u);
        vfs.changedResource(mem, h1);
        EXPECT_EQ(vfs.resError(), MacVFS::resAttrErr);
        vfs.setResInfo(h1, 201, "Blocked", &mem);
        EXPECT_EQ(vfs.resError(), MacVFS::resAttrErr);
        // Clear resProtected and add a second resource persisted via UpdateResFile
        vfs.setResAttrs(h1, 0x04u /* resPreload */, &mem);
        ASSERT_EQ(vfs.resError(), MacVFS::noErr);

        uint32_t h2 = mem.newHandle(4, true);
        mem.writeBytes(mem.derefHandle(h2), reinterpret_cast<const uint8_t*>("DATA"), 4);
        vfs.addResource(mem, h2, fourCC("PREF"), 129, "Settings");
        ASSERT_EQ(vfs.resError(), MacVFS::noErr);
        vfs.updateResFile(prefRef, &mem);
        ASSERT_EQ(vfs.resError(), MacVFS::noErr);

        // Verify System Resource File (refNum=1) enforces mapReadOnly (-199) on write-back!
        uint32_t sysCurs = vfs.loadResourceHandle(mem, fourCC("CURS"), 1, false);
        ASSERT_NE(sysCurs, 0u);
        EXPECT_EQ(vfs.homeResFile(sysCurs, &mem), MacVFS::SYS_RES_REFNUM);
        vfs.changedResource(mem, sysCurs);
        EXPECT_EQ(vfs.resError(), MacVFS::mapReadOnly);
        vfs.setResInfo(sysCurs, 99, "Hack", &mem);
        EXPECT_EQ(vfs.resError(), MacVFS::mapReadOnly);
        vfs.updateResFile(0, &mem); // UpdateResFile(0) -> System file no-op noErr
        EXPECT_EQ(vfs.resError(), MacVFS::noErr);

        vfs.closeResFile(prefRef, &mem);
    }

    // Reload from hostPersistDir on a brand-new MacVFS and confirm full .rsrc persistence!
    {
        Memory mem2;
        MacVFS vfs2;
        vfs2.setHostPersistDir(tmpDir.string());
        vfs2.initApplication("ResTestApp", ResourceFork::createEmpty(), {}, fourCC("RTST"));

        int16_t prefVRef = 0;
        int32_t prefDir = 0;
        ASSERT_EQ(vfs2.findFolder(MacVFS::DEFAULT_VREFNUM, fourCC("pref"), false, prefVRef, prefDir), MacVFS::noErr);
        int16_t ref2 = vfs2.hOpenResFile(prefVRef, prefDir, "UserPrefs.rsrc", 3, &mem2);
        ASSERT_GT(ref2, 2);
        vfs2.useResFile(ref2, &mem2);

        uint32_t rh1 = vfs2.loadResourceHandle(mem2, fourCC("STR "), 200, true);
        ASSERT_NE(rh1, 0u);
        EXPECT_EQ(mem2.readPString(mem2.derefHandle(rh1)), "Persisted");
        int16_t rid = 0;
        uint32_t rtype = 0;
        std::string rname;
        ASSERT_TRUE(vfs2.getResInfo(rh1, rid, rtype, rname, &mem2));
        EXPECT_EQ(rid, 200);
        EXPECT_EQ(rname, "UpdatedName");
        EXPECT_EQ(vfs2.getResAttrs(rh1, &mem2), 0x04u); // resPreload persisted, transient resChanged stripped!

        uint32_t rh2 = vfs2.loadResourceHandle(mem2, fourCC("PREF"), 129, true);
        ASSERT_NE(rh2, 0u);
        std::string prefBytes(4, '\0');
        mem2.readBytes(mem2.derefHandle(rh2), prefBytes.data(), 4);
        EXPECT_EQ(prefBytes, "DATA");
    }

    fs::remove_all(tmpDir, ec);
}

TEST(MacVFSTest, VirtualHFSCatalogAndForkHardening) {
    // Verifies Sprint 9 Virtual HFS hardening:
    // PBHGetVInfo (real file/dir/free-block counts, blessed System Folder, nsvErr checks),
    // PBGetCatInfo (indexed iteration ioFDirIndex>0, ioFlAttrib 0x10 for dirs & open-fork bits 0x88 for files,
    // ioDrNmFls, fork lengths, live timestamps, dirNFErr on non-dir), PBDirCreate (name bounds),
    // PBCatMove (cycle detection badMovErr, same-parent no-op, root protection), PBHRename (trailing colon,
    // lock protection), PBHDelete (open-file & non-empty dir fBsyErr protection)!
    Memory mem;
    M68kCPU cpu(mem);
    MacVFS vfs;
    vfs.initApplication("CatalogApp", ResourceFork::createEmpty(), {}, fourCC("CATA"));

    uint32_t pb = mem.newPtr(128, true);
    uint32_t nameBuf = mem.newPtr(64, true);
    uint32_t nameBuf2 = mem.newPtr(64, true);
    ASSERT_NE(pb, 0u);

    auto callHFS = [&](uint16_t op, uint16_t sel = 0) -> int16_t {
        cpu.a[0] = pb;
        cpu.d[0] = sel;
        EXPECT_TRUE(vfs.handleOSTrap(op, cpu, mem));
        return static_cast<int16_t>(cpu.d[0] & 0xFFFFu);
    };

    // 1. PBHGetVInfo (0xA207) on valid volume + invalid vRefNum / volIndex
    mem.zeroBytes(pb, 128);
    mem.write32(pb + 18, nameBuf);
    mem.write16(pb + 22, static_cast<uint16_t>(MacVFS::DEFAULT_VREFNUM));
    mem.write16(pb + 28, 1); // ioVolIndex = 1
    ASSERT_EQ(callHFS(0xA207), MacVFS::noErr);
    EXPECT_EQ(mem.readPString(nameBuf), "Macintosh HD");
    EXPECT_EQ(mem.read16(pb + 64), 0x4244u); // HFS signature 'BD'
    EXPECT_GT(mem.read32(pb + 82), 0u);      // ioVFilCnt > 0
    EXPECT_GT(mem.read32(pb + 86), 4u);      // ioVDirCnt > 4 (standard Mac OS folders)
    EXPECT_EQ(mem.read32(pb + 90), static_cast<uint32_t>(MacVFS::SYS_DIR_ID)); // blessed System Folder

    mem.write16(pb + 28, 2); // volIdx 2 -> nsvErr
    EXPECT_EQ(callHFS(0xA207), MacVFS::nsvErr);
    mem.write16(pb + 28, 0);
    mem.write16(pb + 22, static_cast<uint16_t>(-99)); // bogus vRefNum -> nsvErr
    EXPECT_EQ(callHFS(0xA207), MacVFS::nsvErr);

    // 2. PBDirCreate (parent "Work" + child "Sub") + reject >31-char name (bdNamErr)
    mem.zeroBytes(pb, 128);
    mem.writePString(nameBuf, "Work");
    mem.write32(pb + 18, nameBuf);
    mem.write16(pb + 22, static_cast<uint16_t>(MacVFS::DEFAULT_VREFNUM));
    mem.write32(pb + 48, static_cast<uint32_t>(vfs.appDirID()));
    ASSERT_EQ(callHFS(0xA260, 0x0006), MacVFS::noErr);
    int32_t workDirId = static_cast<int32_t>(mem.read32(pb + 48));
    EXPECT_GT(workDirId, 0);

    mem.writePString(nameBuf, "Sub");
    mem.write32(pb + 48, static_cast<uint32_t>(workDirId));
    ASSERT_EQ(callHFS(0xA260, 0x0006), MacVFS::noErr);
    int32_t subDirId = static_cast<int32_t>(mem.read32(pb + 48));

    mem.writePString(nameBuf, "ThisDirectoryNameExceedsThirtyOneChars");
    mem.write32(pb + 48, static_cast<uint32_t>(workDirId));
    EXPECT_EQ(callHFS(0xA260, 0x0006), MacVFS::bdNamErr);

    // Create a file inside Work, write data & resource forks, and keep data fork open during PBGetCatInfo
    int32_t fileId = 0;
    ASSERT_EQ(vfs.createFile(MacVFS::DEFAULT_VREFNUM, workDirId, "Notes.txt", fourCC("TEXT"), fourCC("ttxt"), &fileId),
              MacVFS::noErr);
    int16_t dRef = 0, rRef = 0;
    uint32_t act = 0, newPos = 0;
    ASSERT_EQ(vfs.openFork(MacVFS::DEFAULT_VREFNUM, workDirId, "Notes.txt", false, 3, dRef), MacVFS::noErr);
    ASSERT_EQ(vfs.writeFork(dRef, reinterpret_cast<const uint8_t*>("HelloHFS!"), 9, 0, 0, act, newPos), MacVFS::noErr);
    ASSERT_EQ(vfs.openFork(MacVFS::DEFAULT_VREFNUM, workDirId, "Notes.txt", true, 3, rRef), MacVFS::noErr);
    ASSERT_EQ(vfs.writeFork(rRef, reinterpret_cast<const uint8_t*>("RSRC"), 4, 0, 0, act, newPos), MacVFS::noErr);
    ASSERT_EQ(vfs.closeFork(rRef), MacVFS::noErr);

    // 3. PBGetCatInfo indexed loop over Work (2 items: Sub dir + Notes.txt file)
    bool sawSub = false, sawNotes = false;
    for (int16_t idx = 1; ; ++idx) {
        mem.zeroBytes(pb, 128);
        mem.write32(pb + 18, nameBuf);
        mem.write16(pb + 22, static_cast<uint16_t>(MacVFS::DEFAULT_VREFNUM));
        mem.write16(pb + 28, static_cast<uint16_t>(idx));
        mem.write32(pb + 48, static_cast<uint32_t>(workDirId));
        int16_t err = callHFS(0xA260, 0x0009);
        if (err == MacVFS::fnfErr) break;
        ASSERT_EQ(err, MacVFS::noErr);
        std::string nm = mem.readPString(nameBuf);
        uint8_t attr = mem.read8(pb + 30);
        if (nm == "Sub") {
            sawSub = true;
            EXPECT_NE(attr & 0x10u, 0u); // directory bit
            EXPECT_EQ(mem.read16(pb + 52), 0u); // ioDrNmFls == 0
            EXPECT_GT(mem.read32(pb + 72), 0xA8B00000u); // live Mac timestamp
        } else if (nm == "Notes.txt") {
            sawNotes = true;
            EXPECT_EQ(attr & 0x10u, 0u);
            EXPECT_EQ(attr & 0x88u, 0x88u); // data fork open (0x08) + file open (0x80)!
            EXPECT_EQ(mem.read32(pb + 54), 9u); // data fork len
            EXPECT_EQ(mem.read32(pb + 64), 4u); // res fork len
            EXPECT_GT(mem.read32(pb + 72), 0xA8B00000u);
        }
    }
    EXPECT_TRUE(sawSub);
    EXPECT_TRUE(sawNotes);

    // Indexing into a file (not a directory) must return dirNFErr
    mem.zeroBytes(pb, 128);
    mem.write16(pb + 22, static_cast<uint16_t>(MacVFS::DEFAULT_VREFNUM));
    mem.write16(pb + 28, 1);
    mem.write32(pb + 48, static_cast<uint32_t>(fileId));
    EXPECT_EQ(callHFS(0xA260, 0x0009), MacVFS::dirNFErr);

    // 4. PBHDelete rejects busy open file & non-empty directory with fBsyErr (-47)!
    mem.zeroBytes(pb, 128);
    mem.writePString(nameBuf, "Notes.txt");
    mem.write32(pb + 18, nameBuf);
    mem.write16(pb + 22, static_cast<uint16_t>(MacVFS::DEFAULT_VREFNUM));
    mem.write32(pb + 48, static_cast<uint32_t>(workDirId));
    EXPECT_EQ(callHFS(0xA209), MacVFS::fBsyErr);
    ASSERT_EQ(vfs.closeFork(dRef), MacVFS::noErr);

    mem.writePString(nameBuf, "Work");
    mem.write32(pb + 48, static_cast<uint32_t>(vfs.appDirID()));
    EXPECT_EQ(callHFS(0xA209), MacVFS::fBsyErr); // non-empty dir

    // 5. PBCatMove: cycle prevention (Work -> Sub == badMovErr), same-parent no-op, move Notes.txt -> Sub
    mem.zeroBytes(pb, 128);
    mem.writePString(nameBuf, "Work");
    mem.write32(pb + 18, nameBuf);
    mem.write16(pb + 22, static_cast<uint16_t>(MacVFS::DEFAULT_VREFNUM));
    mem.write32(pb + 36, static_cast<uint32_t>(subDirId)); // ioNewDirID = child!
    mem.write32(pb + 48, static_cast<uint32_t>(vfs.appDirID()));
    EXPECT_EQ(callHFS(0xA260, 0x0005), MacVFS::badMovErr);

    // Move Notes.txt into its own current parent (Work) -> noErr no-op!
    mem.zeroBytes(pb, 128);
    mem.writePString(nameBuf, "Notes.txt");
    mem.write32(pb + 18, nameBuf);
    mem.write16(pb + 22, static_cast<uint16_t>(MacVFS::DEFAULT_VREFNUM));
    mem.write32(pb + 36, static_cast<uint32_t>(workDirId));
    mem.write32(pb + 48, static_cast<uint32_t>(workDirId));
    EXPECT_EQ(callHFS(0xA260, 0x0005), MacVFS::noErr);

    // Move Notes.txt into Sub -> noErr!
    mem.write32(pb + 36, static_cast<uint32_t>(subDirId));
    ASSERT_EQ(callHFS(0xA260, 0x0005), MacVFS::noErr);

    // 6. PBHRename: rename folder with trailing colon ("Sub:" -> "Archive:") and rename file
    mem.zeroBytes(pb, 128);
    mem.writePString(nameBuf, "Sub:");
    mem.writePString(nameBuf2, "Archive:");
    mem.write32(pb + 18, nameBuf);
    mem.write16(pb + 22, static_cast<uint16_t>(MacVFS::DEFAULT_VREFNUM));
    mem.write32(pb + 28, nameBuf2);
    mem.write32(pb + 48, static_cast<uint32_t>(workDirId));
    ASSERT_EQ(callHFS(0xA20B), MacVFS::noErr);
    EXPECT_NE(vfs.resolveNode(MacVFS::DEFAULT_VREFNUM, workDirId, ":Archive:Notes.txt"), nullptr);

    // Delete file then empty directories cleanly!
    mem.zeroBytes(pb, 128);
    mem.writePString(nameBuf, "Notes.txt");
    mem.write32(pb + 18, nameBuf);
    mem.write16(pb + 22, static_cast<uint16_t>(MacVFS::DEFAULT_VREFNUM));
    mem.write32(pb + 48, static_cast<uint32_t>(subDirId));
    ASSERT_EQ(callHFS(0xA209), MacVFS::noErr);
    mem.writePString(nameBuf, "Archive");
    mem.write32(pb + 48, static_cast<uint32_t>(workDirId));
    ASSERT_EQ(callHFS(0xA209), MacVFS::noErr);
    mem.writePString(nameBuf, "Work");
    mem.write32(pb + 48, static_cast<uint32_t>(vfs.appDirID()));
    ASSERT_EQ(callHFS(0xA209), MacVFS::noErr);
}

TEST_F(SaneFPFixture, TranscendentalsFinancialNextAfterCopySignAndParkMillerGolden) {
    // Verifies Sprint 10 SANE 80-bit completeness & edge-case precision:
    // FEXP1X, FLN1X, FEXP2X, FLOG2X, FEXP21X, FLOG21X, FCOMPOUND, FANNUITY,
    // FRANDOMX (10,000-step Park-Miller golden value == 1043618065), FCOPYSIGN, FNEXTAFTER!
    // 1. High-accuracy small-argument FEXP1X (e^x - 1) and FLN1X (ln(1+x))
    putExt(kAddrA, 1.0e-8L);
    callEl1(0x000C, kAddrA); // FEXP1X(1e-8)
    EXPECT_NEAR(static_cast<double>(getExt(kAddrA)), std::expm1(1.0e-8), 1e-20);

    putExt(kAddrA, 1.0e-8L);
    callEl1(0x0004, kAddrA); // FLN1X(1e-8)
    EXPECT_NEAR(static_cast<double>(getExt(kAddrA)), std::log1p(1.0e-8), 1e-20);

    // 2. Exact power-of-2 FEXP21X (2^10 - 1 == 1023) & FLOG21X (log2(1+7) == 3)
    putExt(kAddrA, 10.0L);
    callEl1(0x000E, kAddrA); // FEXP21X(10) == 1023
    EXPECT_DOUBLE_EQ(static_cast<double>(getExt(kAddrA)), 1023.0);

    putExt(kAddrA, 7.0L);
    callEl1(0x0006, kAddrA); // FLOG21X(7) == 3
    EXPECT_DOUBLE_EQ(static_cast<double>(getExt(kAddrA)), 3.0);

    // 3. FCOMPOUND & FANNUITY boundary cases (r=-1 div-by-zero, r=+Inf n<0 -> -Inf)
    sane.reset();
    putExt(kAddrA, -1.0L);
    putExt(kAddrB, -2.0L);
    callEl3(0xC014, kAddrA, kAddrB, kAddrC); // compound(-1, -2) = +Inf + DIVBYZERO
    EXPECT_TRUE(std::isinf(getExt(kAddrC)) && getExt(kAddrC) > 0.0L);
    EXPECT_NE(sane.environment() & (SaneFP::EXC_DIVBYZERO << 8), 0);

    sane.reset();
    putExt(kAddrA, -1.0L);
    putExt(kAddrB, 2.0L);
    callEl3(0xC016, kAddrA, kAddrB, kAddrC); // annuity(-1, 2) = +Inf + DIVBYZERO
    EXPECT_TRUE(std::isinf(getExt(kAddrC)) && getExt(kAddrC) > 0.0L);
    EXPECT_NE(sane.environment() & (SaneFP::EXC_DIVBYZERO << 8), 0);

    putExt(kAddrA, std::numeric_limits<long double>::infinity());
    putExt(kAddrB, -5.0L);
    callEl3(0xC016, kAddrA, kAddrB, kAddrC); // annuity(+Inf, -5) = -Inf per Apple SANE spec!
    EXPECT_TRUE(std::isinf(getExt(kAddrC)) && getExt(kAddrC) < 0.0L);

    // 4. FRANDOMX: authentic Apple Park-Miller LCG 10,000-step golden check (seed=1 -> 1043618065!)
    putExt(kAddrA, 1.0L);
    for (int i = 0; i < 10000; ++i) {
        callEl1(0x0020, kAddrA);
    }
    EXPECT_DOUBLE_EQ(static_cast<double>(getExt(kAddrA)), 1043618065.0);

    // 5. FCOPYSIGN (0x0011) & FNEXTAFTER (0x0013) underflow/overflow exceptions!
    putExt(kAddrA, -42.5L);
    putExt(kAddrB, 3.25L);
    callFP2(0x0011, kAddrA, kAddrB); // dst(B) gets sign of src(A) -> -3.25
    EXPECT_DOUBLE_EQ(static_cast<double>(getExt(kAddrB)), -3.25);

    sane.reset();
    putExt(kAddrA, 0.0L);
    putExt(kAddrB, 1.0L);
    callFP2(0x0013, kAddrB, kAddrA); // FNEXTAFTER(0.0 toward 1.0) -> smallest subnormal + UNDERFLOW|INEXACT!
    SaneFP::Ext80 sub = SaneFP::readExt80(mem, kAddrA);
    EXPECT_EQ(sub.signExp, 0u);
    EXPECT_EQ(sub.sig, 1ULL);
    EXPECT_NE(sane.environment() & (SaneFP::EXC_UNDERFLOW << 8), 0);
    EXPECT_NE(sane.environment() & (SaneFP::EXC_INEXACT << 8), 0);

    sane.reset();
    SaneFP::Ext80 maxFin{0x7FFEu, 0xFFFFFFFFFFFFFFFFULL};
    SaneFP::writeExt80(mem, kAddrA, maxFin);
    putExt(kAddrB, std::numeric_limits<long double>::infinity());
    callFP2(0x0013, kAddrB, kAddrA); // FNEXTAFTER(maxFin toward +Inf) -> +Inf + OVERFLOW|INEXACT!
    EXPECT_TRUE(std::isinf(getExt(kAddrA)) && getExt(kAddrA) > 0.0L);
    EXPECT_NE(sane.environment() & (SaneFP::EXC_OVERFLOW << 8), 0);
    EXPECT_NE(sane.environment() & (SaneFP::EXC_INEXACT << 8), 0);
}

TEST(MacAudioPCMTest, MacinTalkSpeechSynthesisVoicesCadenceAndDeterminism) {
    // Verifies Sprint 11 retro MacinTalk-style speech synthesis used by the 68k Speech Manager:
    // rate-dependent cadence, bounded non-silent output, distinct voices, determinism, and channel playback!
    const std::string phrase = "Hello, Macintosh!";
    double secs180 = MacAudio::estimateSpeechSeconds(phrase, 180.0);
    double secs90  = MacAudio::estimateSpeechSeconds(phrase, 90.0);
    double secs360 = MacAudio::estimateSpeechSeconds(phrase, 360.0);
    EXPECT_GT(secs180, 0.2);
    EXPECT_GT(secs90, secs180);   // slower rate -> longer utterance
    EXPECT_LT(secs360, secs180);  // faster rate -> shorter utterance
    EXPECT_DOUBLE_EQ(MacAudio::estimateSpeechSeconds("", 180.0), 0.0);

    std::vector<float> fred = MacAudio::synthesizeSpeech(phrase, 0, 180.0, 46.0);
    ASSERT_FALSE(fred.empty());
    double expectedSamples = secs180 * MacAudio::SPEECH_SAMPLE_RATE;
    EXPECT_NEAR(static_cast<double>(fred.size()), expectedSamples, expectedSamples * 0.02 + 32.0);
    double energy = 0.0;
    float peak = 0.0f;
    for (float s : fred) {
        energy += static_cast<double>(s) * s;
        peak = std::max(peak, std::fabs(s));
    }
    double rms = std::sqrt(energy / static_cast<double>(fred.size()));
    EXPECT_GT(rms, 0.005);
    EXPECT_LE(peak, 1.0f);

    // Deterministic synthesis (identical buffers for identical input)
    EXPECT_EQ(MacAudio::synthesizeSpeech(phrase, 0, 180.0, 46.0), fred);
    // Distinct voices: Victoria, Zarvox, Trinoids differ from Fred
    for (int v = 1; v <= 3; ++v) {
        std::vector<float> other = MacAudio::synthesizeSpeech(phrase, v, 180.0, 46.0);
        ASSERT_EQ(other.size(), fred.size());
        EXPECT_NE(other, fred) << "voice " << v;
    }
    EXPECT_TRUE(MacAudio::synthesizeSpeech("", 0, 180.0, 46.0).empty());

    // Channel playback through the mixer (headless)
    MacAudio audio;
    double played = audio.playSpeech("Hi there", 1, 200.0, 56.0);
    EXPECT_GT(played, 0.0);
    EXPECT_TRUE(audio.isChannelBusy(MacAudio::SPEECH_CHANNEL));
    std::vector<float> mix(2048, 0.0f);
    audio.mixSamples(mix.data(), static_cast<int>(mix.size()));
    audio.stopChannel(MacAudio::SPEECH_CHANNEL);
    EXPECT_FALSE(audio.isChannelBusy(MacAudio::SPEECH_CHANNEL));
}

TEST(MacVFSTest, ResourceRmveDetachUpdateRoundTripAndCorruptMapHardening) {
    // Verifies Sprint 11 Resource Manager write-back round-trip: AddResource, RmveResource (incl. protected,
    // read-only System file & double-remove guards), DetachResource, ChangedResource/WriteResource,
    // re-adding a removed ID, UpdateResFile + CloseResFile host persistence, and corrupt resource map hardening!
    namespace fs = std::filesystem;
    fs::path tmpDir = fs::temp_directory_path() / "classicmac_sprint11_res_rmve_test";
    std::error_code ec;
    fs::remove_all(tmpDir, ec);
    int16_t prefVRef = 0;
    int32_t prefDir = 0;

    {
        Memory mem;
        MacVFS vfs;
        vfs.setHostPersistDir(tmpDir.string());
        vfs.initApplication("RmveApp", ResourceFork::createEmpty(), {}, fourCC("RMVE"));
        ASSERT_EQ(vfs.findFolder(MacVFS::DEFAULT_VREFNUM, fourCC("pref"), true, prefVRef, prefDir), MacVFS::noErr);
        vfs.hCreateResFile(prefVRef, prefDir, "Rmve.rsrc", &mem);
        ASSERT_EQ(vfs.resError(), MacVFS::noErr);
        int16_t ref = vfs.hOpenResFile(prefVRef, prefDir, "Rmve.rsrc", 3, &mem);
        ASSERT_GT(ref, 2);
        vfs.useResFile(ref, &mem);

        auto mk = [&](const std::string& s) {
            uint32_t h = mem.newHandle(static_cast<uint32_t>(s.size()), true);
            mem.writeBytes(mem.derefHandle(h), reinterpret_cast<const uint8_t*>(s.data()), static_cast<uint32_t>(s.size()));
            return h;
        };
        uint32_t h1 = mk(std::string("\x05" "Alpha"));
        uint32_t h2 = mk(std::string("\x04" "Beta"));
        uint32_t h3 = mk("ICONDATA");
        vfs.addResource(mem, h1, fourCC("STR "), 128, "First");
        vfs.addResource(mem, h2, fourCC("STR "), 129, "Second");
        vfs.addResource(mem, h3, fourCC("ICN#"), 200, "");
        ASSERT_EQ(vfs.resError(), MacVFS::noErr);
        vfs.updateResFile(ref, &mem);
        ASSERT_EQ(vfs.resError(), MacVFS::noErr);
        EXPECT_EQ(vfs.countResources(fourCC("STR "), true), 2);

        // RmveResource + guards
        vfs.rmveResource(mem, h2);
        EXPECT_EQ(vfs.resError(), MacVFS::noErr);
        EXPECT_EQ(vfs.countResources(fourCC("STR "), true), 1);
        EXPECT_EQ(vfs.loadResourceHandle(mem, fourCC("STR "), 129, true), 0u);
        vfs.rmveResource(mem, h2);
        EXPECT_EQ(vfs.resError(), MacVFS::rmvResFailed);
        vfs.rmveResource(mem, 0);
        EXPECT_EQ(vfs.resError(), MacVFS::rmvResFailed);
        vfs.setResAttrs(h1, 0x08u /* resProtected */, &mem);
        vfs.rmveResource(mem, h1);
        EXPECT_EQ(vfs.resError(), MacVFS::rmvResFailed);
        vfs.setResAttrs(h1, 0x00u, &mem);
        uint32_t sysCurs = vfs.loadResourceHandle(mem, fourCC("CURS"), 1, false);
        ASSERT_NE(sysCurs, 0u);
        vfs.rmveResource(mem, sysCurs);
        EXPECT_EQ(vfs.resError(), MacVFS::mapReadOnly);

        // DetachResource: handle stays valid; resource remains in file (fresh handle on next load)
        vfs.detachResource(mem, h1);
        EXPECT_EQ(vfs.resError(), MacVFS::noErr);
        EXPECT_EQ(mem.readPString(mem.derefHandle(h1)), "Alpha");
        uint32_t h1b = vfs.loadResourceHandle(mem, fourCC("STR "), 128, true);
        ASSERT_NE(h1b, 0u);
        EXPECT_NE(h1b, h1);

        // ChangedResource + WriteResource on ICN#
        ASSERT_TRUE(mem.setHandleSize(h3, 4));
        mem.writeBytes(mem.derefHandle(h3), reinterpret_cast<const uint8_t*>("NEW!"), 4);
        vfs.changedResource(mem, h3);
        EXPECT_EQ(vfs.resError(), MacVFS::noErr);
        vfs.writeResource(mem, h3);
        EXPECT_EQ(vfs.resError(), MacVFS::noErr);

        // Re-add a resource reusing the removed ID 129
        uint32_t h4 = mk(std::string("\x05" "Gamma"));
        vfs.addResource(mem, h4, fourCC("STR "), 129, "Third");
        EXPECT_EQ(vfs.resError(), MacVFS::noErr);
        vfs.updateResFile(ref, &mem);
        EXPECT_EQ(vfs.resError(), MacVFS::noErr);
        vfs.closeResFile(ref, &mem);
        EXPECT_EQ(vfs.resError(), MacVFS::noErr);
    }

    {
        Memory mem2;
        MacVFS vfs2;
        vfs2.setHostPersistDir(tmpDir.string());
        vfs2.initApplication("RmveApp", ResourceFork::createEmpty(), {}, fourCC("RMVE"));
        int16_t ref2 = vfs2.hOpenResFile(prefVRef, prefDir, "Rmve.rsrc", 3, &mem2);
        ASSERT_GT(ref2, 2);
        vfs2.useResFile(ref2, &mem2);
        EXPECT_EQ(vfs2.countResources(fourCC("STR "), true), 2);

        uint32_t r128 = vfs2.loadResourceHandle(mem2, fourCC("STR "), 128, true);
        ASSERT_NE(r128, 0u);
        EXPECT_EQ(mem2.readPString(mem2.derefHandle(r128)), "Alpha");
        uint32_t r129 = vfs2.loadResourceHandle(mem2, fourCC("STR "), 129, true);
        ASSERT_NE(r129, 0u);
        EXPECT_EQ(mem2.readPString(mem2.derefHandle(r129)), "Gamma");
        int16_t rid = 0;
        uint32_t rtype = 0;
        std::string rname;
        ASSERT_TRUE(vfs2.getResInfo(r129, rid, rtype, rname, &mem2));
        EXPECT_EQ(rname, "Third");
        uint32_t ricn = vfs2.loadResourceHandle(mem2, fourCC("ICN#"), 200, true);
        ASSERT_NE(ricn, 0u);
        ASSERT_EQ(mem2.getHandleSize(ricn), 4u);
        std::string icn(4, '\0');
        mem2.readBytes(mem2.derefHandle(ricn), icn.data(), 4);
        EXPECT_EQ(icn, "NEW!");
        vfs2.closeResFile(ref2, &mem2);
    }
    fs::remove_all(tmpDir, ec);

    // Corrupt resource map hardening
    ResourceFork rf;
    rf.addResource(fourCC("TEXT"), 1, {1, 2, 3}, "Hi");
    std::vector<uint8_t> raw = rf.serialize();
    ResourceFork parsed;
    ASSERT_TRUE(parsed.parse(raw));
    ASSERT_EQ(parsed.countResources(fourCC("TEXT")), 1u);

    std::vector<uint8_t> trunc(raw.begin(), raw.begin() + 100);
    EXPECT_FALSE(parsed.parse(trunc));

    std::vector<uint8_t> badMapOff = raw;
    badMapOff[4] = 0x7F; badMapOff[5] = 0xFF; badMapOff[6] = 0xFF; badMapOff[7] = 0x00;
    EXPECT_FALSE(parsed.parse(badMapOff));

    auto rd16 = [](const std::vector<uint8_t>& b, size_t off) -> uint16_t {
        return static_cast<uint16_t>((b[off] << 8) | b[off + 1]);
    };
    uint32_t mapOff = (static_cast<uint32_t>(rd16(raw, 4)) << 16) | rd16(raw, 6);
    size_t typeListOff = mapOff + rd16(raw, mapOff + 24);
    size_t refRelPos = typeListOff + 2 + 6;
    size_t refBase = typeListOff + rd16(raw, refRelPos);

    // Name offset pointing outside the map -> resource survives with an empty name
    std::vector<uint8_t> badName = raw;
    badName[refBase + 2] = 0x7F; badName[refBase + 3] = 0xF0;
    ASSERT_TRUE(parsed.parse(badName));
    ASSERT_NE(parsed.find(fourCC("TEXT"), 1), nullptr);
    EXPECT_TRUE(parsed.find(fourCC("TEXT"), 1)->name.empty());
    EXPECT_EQ(parsed.find(fourCC("TEXT"), 1)->data, (std::vector<uint8_t>{1, 2, 3}));

    // Reference list offset beyond the map end (into trailing padding) -> entry skipped, no garbage resources
    std::vector<uint8_t> badRef = raw;
    badRef.resize(raw.size() + 0x8000, 0);
    badRef[refRelPos] = 0x7F; badRef[refRelPos + 1] = 0x00;
    ASSERT_TRUE(parsed.parse(badRef));
    EXPECT_EQ(parsed.countResources(fourCC("TEXT")), 0u);
}

TEST(SubsystemsTest, FixMathWide64BitArithmeticGoldenVectors) {
    // Sprint 13: FixMath Wide (64-bit) routines shared by 68k glue & PowerPC InterfaceLib + Fixed/Fract edge cases.
    using namespace fixmath;
    Wide w = wideMultiply(0x7FFFFFFF, 0x7FFFFFFF);
    EXPECT_EQ(w.hi, 0x3FFFFFFF);
    EXPECT_EQ(w.lo, 0x00000001u);
    Wide n = wideMultiply(-2, 3);
    EXPECT_EQ(wideToInt64(n), -6);
    Wide a = int64ToWide(0x00000000FFFFFFFFLL), one = int64ToWide(1);
    wideAdd(a, one);                                    // carry into the high word
    EXPECT_EQ(a.hi, 1);
    EXPECT_EQ(a.lo, 0u);
    wideSubtract(a, one);
    EXPECT_EQ(wideToInt64(a), 0xFFFFFFFFLL);
    wideNegate(a);
    EXPECT_EQ(wideToInt64(a), -0xFFFFFFFFLL);
    EXPECT_EQ(wideCompare(a, one), -1);
    EXPECT_EQ(wideCompare(one, a), 1);
    EXPECT_EQ(wideCompare(one, int64ToWide(1)), 0);
    int32_t rem = 0;
    EXPECT_EQ(wideDivide(int64ToWide(1000000000007LL), 1000, &rem), 1000000000);
    EXPECT_EQ(rem, 7);
    EXPECT_EQ(wideDivide(int64ToWide(-7), 2, &rem), -3);  // truncates toward zero
    EXPECT_EQ(rem, -1);
    EXPECT_EQ(wideDivide(int64ToWide(1LL << 40), 2, &rem), 0x7FFFFFFF); // quotient overflow saturates
    EXPECT_EQ(rem, static_cast<int32_t>(0x80000000u));
    EXPECT_EQ(wideDivide(int64ToWide(5), 0, nullptr), 0x7FFFFFFF);
    Wide q = wideWideDivide(int64ToWide(1LL << 40), 3, &rem);
    EXPECT_EQ(wideToInt64(q), (1LL << 40) / 3);
    EXPECT_EQ(rem, static_cast<int32_t>((1LL << 40) % 3));
    Wide s = int64ToWide(5);
    wideShift(s, 1);                                    // 2.5 rounds to 3
    EXPECT_EQ(wideToInt64(s), 3);
    s = int64ToWide(5);
    wideBitShift(s, 1);                                 // plain shift: 2
    EXPECT_EQ(wideToInt64(s), 2);
    s = int64ToWide(3);
    wideShift(s, -4);                                   // negative = left shift
    EXPECT_EQ(wideToInt64(s), 48);
    s = int64ToWide(-8);
    wideBitShift(s, 70);
    EXPECT_EQ(wideToInt64(s), -1);
    EXPECT_EQ(wideSquareRoot(int64ToWide(1LL << 62)), 0x80000000u);
    EXPECT_EQ(wideSquareRoot(int64ToWide(15)), 4u);     // sqrt(15) = 3.87 rounds to 4
    EXPECT_EQ(wideSquareRoot(int64ToWide(-1)), 0xFFFFFFFFu); // treated as unsigned 2^64-1
    // Fixed / Fract edge cases
    EXPECT_EQ(fixMul(0x00008000, 0x00008000), 0x00004000);  // 0.5 * 0.5
    EXPECT_EQ(fixMul(static_cast<int32_t>(0x80000000u), static_cast<int32_t>(0x80000000u)), 0x7FFFFFFF);
    EXPECT_EQ(fixDiv(0, 0), 0x7FFFFFFF);
    EXPECT_EQ(fixRatio(-1, 0), static_cast<int32_t>(0x80000000u));
    EXPECT_EQ(fix2Long(0x00018000), 2);
    EXPECT_EQ(fix2Long(static_cast<int32_t>(0xFFFE8000u)), -2);  // -1.5 rounds away from zero
    EXPECT_EQ(fix2Frac(0x00020000), 0x7FFFFFFF);              // 2.0 is outside the Fract range
    EXPECT_EQ(fracSqrt(0), 0);
    EXPECT_EQ(fracCos(0), 0x40000000);
    EXPECT_EQ(fixATan2(0, 0), 0);
    EXPECT_EQ(fixATan2(-1, 0), 0x0003243F);                   // pi
    EXPECT_EQ(x2Fix(fix2X(0x12345678)), 0x12345678);
    EXPECT_EQ(x2Frac(1e9L), 0x7FFFFFFF);
}

TEST(SubsystemsTest, AppleIMA4AdpcmDecoderAndSoundConverter68k) {
    // Sprint 14: clean-room Apple IMA4 (4:1 ADPCM) decoding (mono + interleaved stereo packets), 'snd ' cmpSH 'ima4'
    // playback decode, the host SoundConverter engine (ima4/MAC3/raw -> twos with channel & rate mapping) and the
    // 68k Sound Manager 3.x SoundConverter traps (_SoundDispatch 0xA800, selector 0x0018).
    // Independent reference IMA ADPCM step (IMA/DVI spec) to check the decoder against.
    static const int kSteps[89] = {7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55,
        60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494,
        544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024,
        3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289,
        16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
    static const int kIdx[16] = {-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8};
    auto refDecode = [&](const uint8_t* pkt, std::vector<int16_t>& out) {
        int pred = static_cast<int16_t>(((pkt[0] << 8) | pkt[1]) & 0xFF80);
        int idx = pkt[1] & 0x7F;
        for (int i = 0; i < 64; ++i) {
            int nib = (i & 1) ? (pkt[2 + i / 2] >> 4) : (pkt[2 + i / 2] & 15);
            int step = kSteps[idx];
            int diff = step >> 3;
            if (nib & 4) diff += step;
            if (nib & 2) diff += step >> 1;
            if (nib & 1) diff += step >> 2;
            pred = std::clamp(pred + ((nib & 8) ? -diff : diff), -32768, 32767);
            idx = std::clamp(idx + kIdx[nib], 0, 88);
            out.push_back(static_cast<int16_t>(pred));
        }
    };
    std::vector<uint8_t> pk(34 * 2);
    pk[0] = 0x01; pk[1] = 0x0A;                                   // predictor 256, step index 10
    for (int i = 0; i < 32; ++i) pk[2 + i] = static_cast<uint8_t>((i * 37 + 11) & 0xFF);
    pk[34] = 0xF0; pk[35] = 0x05;                                 // channel 2: predictor -4096, index 5
    for (int i = 0; i < 32; ++i) pk[36 + i] = static_cast<uint8_t>((i * 91 + 3) & 0xFF);
    std::vector<int16_t> mono, refL, refR, stereo;
    EXPECT_EQ(MacAudio::decodeIMA4(pk.data(), 34, 1, 1, mono), 1u);
    refDecode(pk.data(), refL);
    ASSERT_EQ(mono.size(), 64u);
    for (size_t i = 0; i < 64; ++i) EXPECT_EQ(mono[i], refL[i]) << i;
    EXPECT_EQ(MacAudio::decodeIMA4(pk.data(), pk.size(), 1, 2, stereo), 1u);
    ASSERT_EQ(stereo.size(), 128u);
    refDecode(pk.data() + 34, refR);
    for (size_t i = 0; i < 64; ++i) {
        EXPECT_EQ(stereo[i * 2], mono[i]);                       // left channel = first packet
        EXPECT_EQ(stereo[i * 2 + 1], refR[i]);                    // right channel = second packet
    }
    EXPECT_EQ(MacAudio::decodeIMA4(pk.data(), 20, 5, 1, mono), 0u); // truncated input -> nothing

    // 'snd ' cmpSH with format 'ima4' -> 64 samples per packet
    std::vector<uint8_t> hdr(64 + 34 * 3, 0);
    hdr[7] = 1;                                                   // numChannels
    hdr[8] = 0x56; hdr[9] = 0x22;                                 // 22050 Hz (Fixed)
    hdr[20] = 0xFE;                                               // encode = cmpSH
    hdr[25] = 3;                                                  // numFrames (packets)
    hdr[40] = 'i'; hdr[41] = 'm'; hdr[42] = 'a'; hdr[43] = '4';
    hdr[56] = 0xFF; hdr[57] = 0xFE;                               // compressionID = variableCompression
    hdr[63] = 16;
    for (int p = 0; p < 3; ++p) std::copy(pk.begin(), pk.begin() + 34, hdr.begin() + 64 + 34 * p);
    std::vector<float> samples;
    double rate = 0.0;
    ASSERT_TRUE(MacAudio::decodeSoundHeader(hdr.data(), hdr.size(), samples, rate));
    EXPECT_EQ(samples.size(), 192u);
    EXPECT_NEAR(samples[0], mono.empty() ? 0.0f : refL[0] / 32768.0f, 0.01f);

    // Host SoundConverter: ima4 mono -> 16-bit twos stereo
    MacAudio::SoundConverterState st;
    st.in.format = fourCC("ima4"); st.in.numChannels = 1; st.in.sampleSize = 16; st.in.sampleRate = 22050u << 16;
    st.out.format = fourCC("twos"); st.out.numChannels = 2; st.out.sampleSize = 16; st.out.sampleRate = 22050u << 16;
    ASSERT_TRUE(MacAudio::soundConverterSupports(st.in, st.out));
    std::vector<uint8_t> out;
    size_t outFrames = 0;
    ASSERT_TRUE(MacAudio::soundConvertBuffer(st, pk.data(), 1, out, outFrames));
    EXPECT_EQ(outFrames, 64u);
    ASSERT_EQ(out.size(), 256u);
    EXPECT_EQ(static_cast<int16_t>((out[4] << 8) | out[5]), static_cast<int16_t>((out[6] << 8) | out[7])); // L == R
    // 8-bit raw 11025 Hz -> 16-bit twos 22050 Hz doubles the frame count
    MacAudio::SoundConverterState up;
    up.in.format = fourCC("raw "); up.in.sampleSize = 8; up.in.sampleRate = 11025u << 16;
    up.out.format = fourCC("twos"); up.out.sampleSize = 16; up.out.sampleRate = 22050u << 16;
    std::vector<uint8_t> ramp(100);
    for (int i = 0; i < 100; ++i) ramp[i] = static_cast<uint8_t>(128 + i);
    ASSERT_TRUE(MacAudio::soundConvertBuffer(up, ramp.data(), 100, out, outFrames));
    EXPECT_NEAR(static_cast<double>(outFrames), 200.0, 2.0);
    EXPECT_EQ(static_cast<int16_t>((out[0] << 8) | out[1]), 0);  // 0x80 unsigned -> 0 signed
    // MAC3 packet -> 6 frames; unsupported output format rejected
    MacAudio::SoundConverterState mace;
    mace.in.format = fourCC("MAC3"); mace.out.format = fourCC("raw ");
    uint8_t macePkt[2] = {0x12, 0x34};
    ASSERT_TRUE(MacAudio::soundConvertBuffer(mace, macePkt, 1, out, outFrames));
    EXPECT_EQ(outFrames, 6u);
    MacAudio::SoundFormat bad;
    bad.format = fourCC("ima4");
    EXPECT_FALSE(MacAudio::soundConverterSupports(mace.in, bad));

    // 68k SoundConverter traps: raw 8-bit mono -> twos 16-bit mono
    Memory mem;
    M68kCPU cpu(mem);
    QuickDraw qd(mem);
    Toolbox tb(mem, cpu, qd);
    M68kAsm a;
    auto sc = [&](uint32_t d0) { a.moveL_imm_d(d0, 0); a.trap(0xA800); };
    auto res = [&](int16_t off) { a.moveW_from_sp(0); a.moveW_d_a5(0, off); };
    auto fmt = [&](int16_t base, uint32_t f, int16_t size) {
        for (int16_t k = 0; k < 28; k += 2) a.moveW_imm_a5(0, static_cast<int16_t>(base + k));
        a.moveL_imm_d(f, 0); a.moveL_d_a5(0, static_cast<int16_t>(base + 4));
        a.moveW_imm_a5(1, static_cast<int16_t>(base + 8)); a.moveW_imm_a5(size, static_cast<int16_t>(base + 10));
        a.moveL_imm_d(22050u << 16, 0); a.moveL_d_a5(0, static_cast<int16_t>(base + 12));
    };
    a.pea_a5(-4); a.trap(0xA86E);
    fmt(-300, fourCC("raw "), 8);
    fmt(-340, fourCC("twos"), 16);
    for (int16_t k = 0; k < 8; k += 2) a.moveW_imm_a5(static_cast<int16_t>(0x80C0), static_cast<int16_t>(-400 + k)); // 8 input bytes
    a.clrW_to_sp(); a.pea_a5(-300); a.pea_a5(-340); a.pea_a5(-350); sc(0x06500018u); res(-500);        // Open
    a.clrW_to_sp(); a.moveL_a5_to_sp(-350); a.moveL_imm_to_sp(8); a.pea_a5(-360); a.pea_a5(-364); a.pea_a5(-368);
    sc(0x0A580018u); res(-502);                                                                         // GetBufferSizes
    a.clrW_to_sp(); a.moveL_a5_to_sp(-350); sc(0x025C0018u); res(-504);                                 // BeginConversion
    a.clrW_to_sp(); a.moveL_a5_to_sp(-350); a.pea_a5(-400); a.moveL_imm_to_sp(8); a.pea_a5(-450);
    a.pea_a5(-372); a.pea_a5(-376); sc(0x0C600018u); res(-506);                                         // ConvertBuffer
    a.clrW_to_sp(); a.moveL_a5_to_sp(-350); a.pea_a5(-450); a.pea_a5(-380); a.pea_a5(-384); sc(0x08640018u); res(-508); // End
    a.clrW_to_sp(); a.moveL_a5_to_sp(-350); sc(0x02540018u); res(-510);                                 // Close
    a.clrW_to_sp(); a.moveL_a5_to_sp(-350); sc(0x02540018u); res(-512);                                 // Close again
    a.clrW_to_sp(); a.pea_a5(-340); a.pea_a5(-340); a.pea_a5(-388); sc(0x06500018u); res(-514);        // twos->twos ok
    a.label("wait");
    a.clrW_to_sp(); a.moveW_imm_to_sp(static_cast<int16_t>(1 << keyDown)); a.pea_a5(-1100);
    a.trap(0xA970); a.tstW_from_sp(); a.beq("wait");
    a.trap(0xA9F4);
    ResourceFork rf = a.buildMacApp(1200);
    std::string err;
    ASSERT_TRUE(tb.launchApplication("SoundConv", rf, err)) << err;
    tb.tickFrame(50000);
    ASSERT_FALSE(cpu.halted) << cpu.lastError;
    uint32_t a5 = cpu.a[5] & 0x00FFFFFFu;
    auto e16 = [&](int off) { return static_cast<int16_t>(mem.read16(a5 + static_cast<uint32_t>(off))); };
    auto r32 = [&](int off) { return mem.read32(a5 + static_cast<uint32_t>(off)); };
    for (int off : {-500, -502, -504, -506, -508, -510, -514}) EXPECT_EQ(e16(off), 0) << off;
    EXPECT_EQ(e16(-512), -3000);                                  // closing a closed converter
    EXPECT_NE(r32(-350), 0u);
    EXPECT_EQ(r32(-360), 8u);                                     // inputFrames for 8 target bytes
    EXPECT_GE(r32(-368), 16u);                                    // outputBytes estimate
    EXPECT_EQ(r32(-372), 8u);                                     // outputFrames
    EXPECT_EQ(r32(-376), 16u);                                    // outputBytes (16-bit)
    EXPECT_EQ(mem.read16(a5 - 450), 0x0000u);                     // 0x80 -> 0
    EXPECT_EQ(mem.read16(a5 - 448), 0x4000u);                     // 0xC0 -> +64 << 8
    EXPECT_EQ(tb.soundConverterCount(), 1u);                      // the twos->twos converter stays open
    tb.postKeyDown('q', 12, 0);
    for (int f = 0; f < 4 && tb.isAppRunning(); ++f) tb.tickFrame(50000);
    EXPECT_FALSE(tb.isAppRunning());
}

} // namespace
} // namespace mac
