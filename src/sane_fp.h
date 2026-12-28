#pragma once

#include "m68k.h"
#include "memory.h"
#include <cstdint>

namespace mac {

// Apple SANE (Standard Apple Numerics Environment) 68000 IEEE 754 Engine
// Implements _Pack4 (0xA9EB, FP68K) and _Pack5 (0xA9EC, Elems68K).
class SaneFP {
public:
    // Raw 80-bit big-endian SANE extended value (10 bytes in Mac RAM)
    struct Ext80 {
        uint16_t signExp = 0; // bit 15: sign, bits 14..0: biased exponent (bias 16383)
        uint64_t sig = 0;     // bit 63: explicit integer bit, bits 62..0: fraction
    };

    // SANE format codes encoded in opword bits 13..11 ((opword >> 11) & 7)
    enum Format : uint16_t {
        FFEXT  = 0, // 80-bit extended (10 bytes)
        FFDBL  = 1, // 64-bit IEEE double (8 bytes)
        FFSGL  = 2, // 32-bit IEEE single (4 bytes)
        FFINT  = 4, // 16-bit signed integer (2 bytes)
        FFLNG  = 5, // 32-bit signed integer (4 bytes)
        FFCOMP = 6  // 64-bit signed comp integer (8 bytes; INT64_MIN = NaN)
    };

    // SANE environment exception bits (accrued in bits 12..8, halt enables in bits 4..0)
    static constexpr uint16_t EXC_INVALID   = 0x0001;
    static constexpr uint16_t EXC_UNDERFLOW = 0x0002;
    static constexpr uint16_t EXC_OVERFLOW  = 0x0004;
    static constexpr uint16_t EXC_DIVBYZERO = 0x0008;
    static constexpr uint16_t EXC_INEXACT   = 0x0010;

    // SANE FCLASS result magnitudes (negated when operand sign bit is 1)
    static constexpr int16_t FC_SNAN   = 1;
    static constexpr int16_t FC_QNAN   = 2;
    static constexpr int16_t FC_INF    = 3;
    static constexpr int16_t FC_ZERO   = 4;
    static constexpr int16_t FC_NORM   = 5;
    static constexpr int16_t FC_DENORM = 6;

    SaneFP() = default;

    void reset();

    // _Pack4 (0xA9EB) — FP68K core arithmetic, conversions, comparisons, environment
    bool handleFP68K(M68kCPU& cpu, Memory& mem);

    // _Pack5 (0xA9EC) — Elems68K transcendentals, financial functions, PRNG
    bool handleElems68K(M68kCPU& cpu, Memory& mem);

    // Direct 80-bit SANE extended conversion helpers (also useful for testing/inspection)
    static Ext80 readExt80(const Memory& mem, uint32_t addr);
    static void writeExt80(Memory& mem, uint32_t addr, const Ext80& x);
    static long double ext80ToLongDouble(const Ext80& x);
    static Ext80 longDoubleToExt80(long double v);

    uint16_t environment() const { return env_; }
    void setEnvironment(uint16_t env) { env_ = env; }
    uint32_t haltVector() const { return haltVector_; }

private:
    uint16_t env_ = 0;        // Default: round-to-nearest, extended precision, no exceptions/halts
    uint32_t haltVector_ = 0; // Address of optional 68k halt handler

    // Rounding direction from env_ bits 14..13: 0=nearest-even, 1=up(+Inf), 2=down(-Inf), 3=zero
    int roundingMode() const { return (env_ >> 13) & 0x03; }
    void raiseException(uint16_t mask) { env_ |= static_cast<uint16_t>((mask & 0x1Fu) << 8); }

    long double roundIntegral(long double v) const;
    long double readOperand(const Memory& mem, uint32_t addr, uint16_t fmt);
    void writeOperand(Memory& mem, uint32_t addr, uint16_t fmt, long double v);
    int16_t classifyOperand(const Memory& mem, uint32_t addr, uint16_t fmt) const;
    void setCompareCCR(M68kCPU& cpu, long double dst, long double src, bool signalOnQuietNaN);

    static Ext80 nextAfterExt80(const Ext80& x, const Ext80& y);
    void execDec2X(const Memory& mem, Memory& memOut, uint32_t srcPtr, uint32_t dstPtr);
    void execX2Dec(Memory& mem, uint16_t fmt, uint32_t fmtPtr, uint32_t srcPtr, uint32_t dstPtr);
};

// Toolbox FixMath: Fixed (16.16), Fract (2.30) and 64-bit Wide arithmetic with the Toolbox rounding
// (sign-magnitude, half away from zero) and saturation rules (0x7FFFFFFF / 0x80000000 on overflow).
// The Fixed/Fract routines back the 68k traps (_FixMul 0xA868 ... _FixATan2 0xA818); the Wide routines are
// linked glue on 68k and InterfaceLib exports on PowerPC, so they are exposed here for both runtimes.
namespace fixmath {
struct Wide {
    int32_t hi = 0;
    uint32_t lo = 0;
};
int64_t wideToInt64(const Wide& w);
Wide int64ToWide(int64_t v);
int32_t saturate32(int64_t v);
int32_t fixMul(int32_t a, int32_t b);
int32_t fixDiv(int32_t a, int32_t b);
int32_t fixRatio(int16_t numer, int16_t denom);
int16_t fixRound(int32_t x);
int32_t long2Fix(int32_t x);
int32_t fix2Long(int32_t x);
int32_t fix2Frac(int32_t x);
int32_t frac2Fix(int32_t x);
int32_t fracMul(int32_t a, int32_t b);
int32_t fracDiv(int32_t a, int32_t b);
int32_t fracSqrt(int32_t x);
int32_t fracSin(int32_t fixedRadians);
int32_t fracCos(int32_t fixedRadians);
int32_t fixATan2(int32_t x, int32_t y);
long double fix2X(int32_t x);
long double frac2X(int32_t x);
int32_t x2Fix(long double x);
int32_t x2Frac(long double x);
void wideAdd(Wide& target, const Wide& source);
void wideSubtract(Wide& target, const Wide& source);
void wideNegate(Wide& target);
int16_t wideCompare(const Wide& a, const Wide& b);
Wide wideMultiply(int32_t a, int32_t b);
int32_t wideDivide(const Wide& dividend, int32_t divisor, int32_t* remainder);
Wide wideWideDivide(const Wide& dividend, int32_t divisor, int32_t* remainder);
void wideShift(Wide& target, int32_t shift);
void wideBitShift(Wide& target, int32_t shift);
uint32_t wideSquareRoot(const Wide& source);
} // namespace fixmath

} // namespace mac
