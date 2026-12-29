#include "ppc.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <sstream>

#if defined(_MSC_VER)
#include <cstdlib>
#include <intrin.h>
#endif

#if defined(__GNUC__) || defined(__clang__)
#define PPC_LIKELY(x)   __builtin_expect(!!(x), 1)
#define PPC_UNLIKELY(x) __builtin_expect(!!(x), 0)
#else
#define PPC_LIKELY(x)   (x)
#define PPC_UNLIKELY(x) (x)
#endif

namespace mac {

namespace {

inline uint16_t be16ToHost(uint16_t v) {
#if defined(__BYTE_ORDER__) && (__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
    return v;
#elif defined(_MSC_VER)
    return _byteswap_ushort(v);
#else
    return __builtin_bswap16(v);
#endif
}

inline uint32_t be32ToHost(uint32_t v) {
#if defined(__BYTE_ORDER__) && (__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
    return v;
#elif defined(_MSC_VER)
    return _byteswap_ulong(v);
#else
    return __builtin_bswap32(v);
#endif
}

inline uint64_t be64ToHost(uint64_t v) {
#if defined(__BYTE_ORDER__) && (__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
    return v;
#elif defined(_MSC_VER)
    return _byteswap_uint64(v);
#else
    return __builtin_bswap64(v);
#endif
}

inline uint32_t rotl32(uint32_t v, uint32_t sh) {
    sh &= 31u;
    return sh ? ((v << sh) | (v >> (32u - sh))) : v;
}

inline uint32_t countLeadingZeros32(uint32_t v) {
    if (v == 0) return 32u;
#if defined(_MSC_VER)
    unsigned long idx = 0;
    _BitScanReverse(&idx, v);
    return 31u - static_cast<uint32_t>(idx);
#else
    return static_cast<uint32_t>(__builtin_clz(v));
#endif
}

inline int32_t signExtend26(uint32_t v) {
    return static_cast<int32_t>(v << 6) >> 6;
}

inline uint32_t makeCR0(int32_t res, uint32_t xer) {
    uint32_t c = (res < 0) ? 0x8u : ((res > 0) ? 0x4u : 0x2u);
    return c | (xer >> 31);
}

inline void updateCR0(uint32_t& cr, uint32_t res, uint32_t xer) {
    cr = (cr & 0x0FFFFFFFu) | (makeCR0(static_cast<int32_t>(res), xer) << 28);
}

inline void setCRFieldLocal(uint32_t& cr, uint32_t crf, uint32_t val4) {
    uint32_t shift = (7u - crf) * 4u;
    cr = (cr & ~(0xFu << shift)) | ((val4 & 0xFu) << shift);
}

inline void setXerCarry(uint32_t& xer, bool ca) {
    if (ca) xer |= ppc_xer::CA;
    else    xer &= ~ppc_xer::CA;
}

inline void setXerOverflow(uint32_t& xer, bool ov) {
    if (ov) xer |= (ppc_xer::OV | ppc_xer::SO);
    else    xer &= ~ppc_xer::OV;
}

inline uint32_t floatToBits(float f) {
    uint32_t b;
    std::memcpy(&b, &f, 4);
    return b;
}

inline float bitsToFloat(uint32_t b) {
    float f;
    std::memcpy(&f, &b, 4);
    return f;
}

inline uint64_t doubleToBits(double d) {
    uint64_t b;
    std::memcpy(&b, &d, 8);
    return b;
}

inline double bitsToDouble(uint64_t b) {
    double d;
    std::memcpy(&d, &b, 8);
    return d;
}

// PowerPC FPSCR FPRF result class (C|FL|FG|FE|FU at FPSCR bits 15..19 -> mask 0x0001F000)
inline uint32_t fprfClassBits(double v) {
    uint32_t c;
    if (std::isnan(v))          c = 0x11u;                          // Quiet NaN
    else if (std::isinf(v))     c = std::signbit(v) ? 0x09u : 0x05u; // -Inf / +Inf
    else if (v == 0.0)          c = std::signbit(v) ? 0x12u : 0x02u; // -0 / +0
    else if (std::fpclassify(v) == FP_SUBNORMAL) c = (v < 0.0) ? 0x18u : 0x14u;
    else                        c = (v < 0.0) ? 0x08u : 0x04u;       // -Normal / +Normal
    return c << 12;
}

// Genuine PowerPC fsqrt / fsqrts semantics (PPC 603e/604e/750 G3 User ISA):
//   - SNaN operand  -> VXSNAN, result = quieted NaN
//   - QNaN operand  -> propagated unchanged
//   - -0            -> -0 (no exception)
//   - negative < 0  -> VXSQRT, result = default QNaN (0x7FF8000000000000)
// FX is raised only when a new exception bit transitions 0 -> 1, and VX summarises all VX* bits.
// FPRF is updated to classify the delivered result.
inline double ppcFsqrt(double b, uint32_t& fpscr, bool singlePrecision) {
    constexpr uint32_t kFprfMask = 0x0001F000u;
    double res;
    if (std::isnan(b)) {
        uint64_t bits = doubleToBits(b);
        if ((bits & 0x0008000000000000ULL) == 0u) { // Signaling NaN
            if ((fpscr & ppc_fpscr::VXSNAN) == 0u) fpscr |= ppc_fpscr::FX;
            fpscr |= ppc_fpscr::VXSNAN | ppc_fpscr::VX;
            bits |= 0x0008000000000000ULL;
        }
        res = bitsToDouble(bits);
    } else if (b < 0.0) {
        if ((fpscr & ppc_fpscr::VXSQRT) == 0u) fpscr |= ppc_fpscr::FX;
        fpscr |= ppc_fpscr::VXSQRT | ppc_fpscr::VX;
        res = bitsToDouble(0x7FF8000000000000ULL);
    } else {
        res = std::sqrt(b); // sqrt(-0) == -0, sqrt(+Inf) == +Inf (IEEE-754 exact)
        if (singlePrecision) res = static_cast<double>(static_cast<float>(res));
    }
    fpscr = (fpscr & ~kFprfMask) | fprfClassBits(res);
    return res;
}

inline double roundNearestEven(double v) {
    double fl = std::floor(v);
    double diff = v - fl;
    if (diff > 0.5) return fl + 1.0;
    if (diff < 0.5) return fl;
    return (std::fmod(fl, 2.0) == 0.0) ? fl : (fl + 1.0);
}

inline uint64_t readMem64(const Memory& mem, const uint8_t* ram, uint32_t ea) {
    uint32_t a = mem.maskAddr(ea);
    if (PPC_LIKELY(a < RAM_SIZE + ROM_SIZE - 7u)) {
        uint64_t raw;
        std::memcpy(&raw, ram + a, 8);
        return be64ToHost(raw);
    }
    if (const uint8_t* ext = mem.extRamData()) {
        uint32_t extSz = mem.extRamSize();
        if (a >= EXT_RAM_BASE && extSz >= 8u && a - EXT_RAM_BASE <= extSz - 8u) {
            uint64_t raw;
            std::memcpy(&raw, ext + (a - EXT_RAM_BASE), 8);
            return be64ToHost(raw);
        }
    }
    uint64_t hi = mem.read32(ea);
    uint64_t lo = mem.read32(ea + 4u);
    return (hi << 32) | lo;
}

inline void writeMem64(Memory& mem, uint8_t* ram, uint32_t ea, uint64_t val) {
    uint32_t a = mem.maskAddr(ea);
    if (PPC_LIKELY(a < RAM_SIZE - 7u)) {
        uint64_t raw = be64ToHost(val);
        std::memcpy(ram + a, &raw, 8);
        return;
    }
    if (uint8_t* ext = mem.extRamData()) {
        uint32_t extSz = mem.extRamSize();
        if (a >= EXT_RAM_BASE && extSz >= 8u && a - EXT_RAM_BASE <= extSz - 8u) {
            uint64_t raw = be64ToHost(val);
            std::memcpy(ext + (a - EXT_RAM_BASE), &raw, 8);
            return;
        }
    }
    mem.write32(ea, static_cast<uint32_t>(val >> 32));
    mem.write32(ea + 4u, static_cast<uint32_t>(val & 0xFFFFFFFFu));
}

constexpr std::array<std::array<uint32_t, 32>, 32> buildMaskTable() {
    std::array<std::array<uint32_t, 32>, 32> tbl{};
    for (uint32_t mb = 0; mb < 32; ++mb) {
        uint32_t mStart = 0xFFFFFFFFu >> mb;
        for (uint32_t me = 0; me < 32; ++me) {
            uint32_t mEnd = 0xFFFFFFFFu << (31u - me);
            tbl[mb][me] = (mb <= me) ? (mStart & mEnd) : (mStart | mEnd);
        }
    }
    return tbl;
}

inline bool evalBranchCond(uint32_t bo, uint32_t bi, uint32_t cr, uint32_t& ctr) {
    bool ctrOk = true;
    if ((bo & 0x04u) == 0u) {
        --ctr;
        ctrOk = ((ctr != 0u) ^ ((bo & 0x02u) != 0u));
    }
    bool condOk = true;
    if ((bo & 0x10u) == 0u) {
        uint32_t crBit = (cr >> (31u - bi)) & 1u;
        condOk = (crBit == ((bo >> 3) & 1u));
    }
    return ctrOk && condOk;
}

    constexpr std::array<uint8_t, 1024> makeOp31SlotTable() {
        std::array<uint8_t, 1024> t{};
        t[266] = 1;  t[10]  = 2;  t[138] = 3;  t[40]  = 4;  t[8]   = 5;  t[136] = 6;
        t[202] = 7;  t[104] = 8;  t[235] = 9;  t[75]  = 10; t[11]  = 11; t[444] = 12;
        t[28]  = 13; t[316] = 14; t[922] = 15; t[954] = 16; t[0]   = 17; t[32]  = 18;
        t[24]  = 19; t[536] = 20; t[824] = 21; t[792] = 22; t[23]  = 23; t[151] = 24;
        t[87]  = 25; t[215] = 26; t[279] = 27; t[343] = 28; t[407] = 29; t[339] = 30;
        t[467] = 31;
        return t;
    }
    constexpr std::array<uint8_t, 1024> kOp31Slot = makeOp31SlotTable();
} // namespace

const std::array<std::array<uint32_t, 32>, 32> PPCCPU::kMaskTable = buildMaskTable();

PPCCPU::PPCCPU(Memory& mem) : mem_(mem) {
    reset();
}

void PPCCPU::reset() {
    std::memset(gpr, 0, sizeof(gpr));
    std::memset(fpr, 0, sizeof(fpr));
    cr = 0;
    lr = 0;
    ctr = 0;
    xer = 0;
    fpscr = 0;
    msr = 0x0000D032u;
    pc = 0;
    tbr = 0;
    pvr = 0x00080200u; // PowerPC 750 (G3)
    mq = 0;
    vrsave = 0;
    reserveAddr = 0;
    reserveValid = false;
    totalInstructions = 0;
    halted = false;
    yieldRequested = false;
    hitBreakpoint = false;
    lastBreakpointPc = 0;
    tempBreakpoint_ = 0u;
    lastError.clear();
    for (auto& e : traceBuf) e = {};
    tracePos = 0;
    profileSamples_.clear();
    profileTotalSamples_ = 0;
    gpr[1] = STACK_TOP - 64u; // Default 16-byte aligned stack pointer with linkage area
}

void PPCCPU::raiseFault(const char* reason, uint32_t faultPc, uint32_t insn) {
    char buf[256];
    std::snprintf(buf, sizeof(buf), "%s at PC=0x%08X insn=0x%08X (%s)",
                  reason, faultPc, insn, disassemble(insn, faultPc).c_str());
    lastError = buf;
    halted = true;
}

void PPCCPU::execSyscall(uint32_t insn, uint32_t insnPc) {
    // Determine stubId:
    // 1. Inline stubId in sc bits 6..29 if non-zero (0x44000002 | (id << 2))
    // 2. Else if PEFLoader stub tag 'STUB' sits at insnPc + 8, read stubId at insnPc + 12
    // 3. Else fall back to r2 (CFM TVector second word)
    uint32_t stubId = 0;
    uint32_t inlineField = (insn & 0x03FFFFFCu) >> 2;
    if (inlineField != 0u) {
        stubId = inlineField;
    } else if (mem_.read32(insnPc + 8u) == STUB_MAGIC) {
        stubId = mem_.read32(insnPc + 12u);
    } else {
        stubId = gpr[2];
    }

    if (importHandler_) {
        importHandler_(*this, stubId);
    } else {
        raiseFault("Unhandled PowerPC sc (no ImportHandler)", insnPc, insn);
    }
}

void PPCCPU::execTrap(uint32_t to, uint32_t a, uint32_t b, uint32_t insnPc) {
    int32_t sa = static_cast<int32_t>(a);
    int32_t sb = static_cast<int32_t>(b);
    bool trap = ((to & 0x10u) && (sa < sb))  ||
                ((to & 0x08u) && (sa > sb))  ||
                ((to & 0x04u) && (sa == sb)) ||
                ((to & 0x02u) && (a < b))    ||
                ((to & 0x01u) && (a > b));
    if (trap) {
        raiseFault("PowerPC trap instruction (tw/twi)", insnPc, mem_.read32(insnPc));
    }
}

void PPCCPU::execOp19Cold(uint32_t insn, uint32_t& curPc, uint32_t& curCr,
                          uint32_t& curLr, uint32_t& curCtr) {
    uint32_t xo = (insn >> 1) & 0x3FFu;
    switch (xo) {
        case 0: { // mcrf crfD, crfS
            uint32_t crfD = (insn >> 23) & 7u;
            uint32_t crfS = (insn >> 18) & 7u;
            uint32_t val4 = (curCr >> ((7u - crfS) * 4u)) & 0xFu;
            setCRFieldLocal(curCr, crfD, val4);
            break;
        }
        case 16: { // bclr / bclrl
            uint32_t bo = (insn >> 21) & 31u;
            uint32_t bi = (insn >> 16) & 31u;
            uint32_t target = curLr & ~3u;
            if (insn & 1u) curLr = curPc;
            if (evalBranchCond(bo, bi, curCr, curCtr)) {
                curPc = target;
            }
            break;
        }
        case 33:  // crnor
        case 129: // crandc
        case 193: // crxor
        case 225: // crnand
        case 257: // crand
        case 289: // creqv
        case 417: // crorc
        case 449: // cror
        {
            uint32_t crbD = (insn >> 21) & 31u;
            uint32_t crbA = (insn >> 16) & 31u;
            uint32_t crbB = (insn >> 11) & 31u;
            uint32_t a = (curCr >> (31u - crbA)) & 1u;
            uint32_t b = (curCr >> (31u - crbB)) & 1u;
            uint32_t r = 0;
            switch (xo) {
                case 33:  r = ~(a | b) & 1u; break;
                case 129: r = (a & ~b) & 1u; break;
                case 193: r = (a ^ b) & 1u; break;
                case 225: r = ~(a & b) & 1u; break;
                case 257: r = (a & b) & 1u; break;
                case 289: r = ~(a ^ b) & 1u; break;
                case 417: r = (a | ~b) & 1u; break;
                case 449: r = (a | b) & 1u; break;
            }
            uint32_t mask = 1u << (31u - crbD);
            if (r) curCr |= mask;
            else   curCr &= ~mask;
            break;
        }
        case 150: // isync
            break;
        case 528: { // bcctr / bcctrl
            uint32_t bo = (insn >> 21) & 31u;
            uint32_t bi = (insn >> 16) & 31u;
            uint32_t target = curCtr & ~3u;
            if (insn & 1u) curLr = curPc;
            bool condOk = ((bo & 0x10u) != 0u) ||
                          (((curCr >> (31u - bi)) & 1u) == ((bo >> 3) & 1u));
            if (condOk) {
                curPc = target;
            }
            break;
        }
        default:
            raiseFault("Illegal opcode 19 sub-op", curPc - 4u, insn);
            break;
    }
}

void PPCCPU::execOp31Cold(uint32_t insn, uint32_t& curPc, uint32_t& curCr,
                          uint32_t& curLr, uint32_t& curCtr, uint32_t& curXer,
                          uint32_t executedSoFar) {
    uint32_t xo = (insn >> 1) & 0x3FFu;
    uint32_t rD = (insn >> 21) & 31u; // Also rS / TO / frD
    uint32_t rA = (insn >> 16) & 31u;
    uint32_t rB = (insn >> 11) & 31u;
    uint32_t rc = insn & 1u;
    uint32_t* g = gpr;
    uint8_t* ram = mem_.rawRam();

    auto eaX = [&]() -> uint32_t { return (rA ? g[rA] : 0u) + g[rB]; };

    switch (xo) {
        // ---- Trap ----
        case 4: // tw
            execTrap(rD, g[rA], g[rB], curPc - 4u);
            break;

        // ---- OE=0 and OE=1 Arithmetic ----
        case 8:   // subfc
        case 520: // subfco
        {
            uint32_t a = g[rA], b = g[rB];
            uint64_t sum = uint64_t(~a) + uint64_t(b) + 1ULL;
            uint32_t res = static_cast<uint32_t>(sum);
            g[rD] = res;
            setXerCarry(curXer, sum > 0xFFFFFFFFULL);
            if (xo & 512u) {
                int64_t s = int64_t(int32_t(b)) - int64_t(int32_t(a));
                setXerOverflow(curXer, s < INT32_MIN || s > INT32_MAX);
            }
            if (rc) updateCR0(curCr, res, curXer);
            break;
        }
        case 10:  // addc
        case 522: // addco
        {
            uint32_t a = g[rA], b = g[rB];
            uint64_t sum = uint64_t(a) + uint64_t(b);
            uint32_t res = static_cast<uint32_t>(sum);
            g[rD] = res;
            setXerCarry(curXer, sum > 0xFFFFFFFFULL);
            if (xo & 512u) {
                int64_t s = int64_t(int32_t(a)) + int64_t(int32_t(b));
                setXerOverflow(curXer, s < INT32_MIN || s > INT32_MAX);
            }
            if (rc) updateCR0(curCr, res, curXer);
            break;
        }
        case 11: { // mulhwu
            uint64_t p = uint64_t(g[rA]) * uint64_t(g[rB]);
            uint32_t res = static_cast<uint32_t>(p >> 32);
            g[rD] = res;
            if (rc) updateCR0(curCr, res, curXer);
            break;
        }
        case 75: { // mulhw
            int64_t p = int64_t(int32_t(g[rA])) * int64_t(int32_t(g[rB]));
            uint32_t res = static_cast<uint32_t>(static_cast<uint64_t>(p) >> 32);
            g[rD] = res;
            if (rc) updateCR0(curCr, res, curXer);
            break;
        }
        case 552: { // subfo
            uint32_t a = g[rA], b = g[rB];
            int64_t s = int64_t(int32_t(b)) - int64_t(int32_t(a));
            uint32_t res = b - a;
            g[rD] = res;
            setXerOverflow(curXer, s < INT32_MIN || s > INT32_MAX);
            if (rc) updateCR0(curCr, res, curXer);
            break;
        }
        case 104: // neg
        case 616: // nego
        {
            uint32_t a = g[rA];
            uint32_t res = 0u - a;
            g[rD] = res;
            if (xo & 512u) {
                setXerOverflow(curXer, a == 0x80000000u);
            }
            if (rc) updateCR0(curCr, res, curXer);
            break;
        }
        case 136: // subfe
        case 648: // subfeo
        {
            uint32_t a = g[rA], b = g[rB];
            uint32_t ca = (curXer >> 29) & 1u;
            uint64_t sum = uint64_t(~a) + uint64_t(b) + uint64_t(ca);
            uint32_t res = static_cast<uint32_t>(sum);
            g[rD] = res;
            setXerCarry(curXer, sum > 0xFFFFFFFFULL);
            if (xo & 512u) {
                int64_t s = (-1LL - int64_t(int32_t(a))) + int64_t(int32_t(b)) + int64_t(ca);
                setXerOverflow(curXer, s < INT32_MIN || s > INT32_MAX);
            }
            if (rc) updateCR0(curCr, res, curXer);
            break;
        }
        case 138: // adde
        case 650: // addeo
        {
            uint32_t a = g[rA], b = g[rB];
            uint32_t ca = (curXer >> 29) & 1u;
            uint64_t sum = uint64_t(a) + uint64_t(b) + uint64_t(ca);
            uint32_t res = static_cast<uint32_t>(sum);
            g[rD] = res;
            setXerCarry(curXer, sum > 0xFFFFFFFFULL);
            if (xo & 512u) {
                int64_t s = int64_t(int32_t(a)) + int64_t(int32_t(b)) + int64_t(ca);
                setXerOverflow(curXer, s < INT32_MIN || s > INT32_MAX);
            }
            if (rc) updateCR0(curCr, res, curXer);
            break;
        }
        case 200: // subfze
        case 712: // subfzeo
        {
            uint32_t a = g[rA];
            uint32_t ca = (curXer >> 29) & 1u;
            uint64_t sum = uint64_t(~a) + uint64_t(ca);
            uint32_t res = static_cast<uint32_t>(sum);
            g[rD] = res;
            setXerCarry(curXer, sum > 0xFFFFFFFFULL);
            if (xo & 512u) {
                int64_t s = (-1LL - int64_t(int32_t(a))) + int64_t(ca);
                setXerOverflow(curXer, s < INT32_MIN || s > INT32_MAX);
            }
            if (rc) updateCR0(curCr, res, curXer);
            break;
        }
        case 202: // addze
        case 714: // addzeo
        {
            uint32_t a = g[rA];
            uint32_t ca = (curXer >> 29) & 1u;
            uint64_t sum = uint64_t(a) + uint64_t(ca);
            uint32_t res = static_cast<uint32_t>(sum);
            g[rD] = res;
            setXerCarry(curXer, sum > 0xFFFFFFFFULL);
            if (xo & 512u) {
                int64_t s = int64_t(int32_t(a)) + int64_t(ca);
                setXerOverflow(curXer, s < INT32_MIN || s > INT32_MAX);
            }
            if (rc) updateCR0(curCr, res, curXer);
            break;
        }
        case 232: // subfme
        case 744: // subfmeo
        {
            uint32_t a = g[rA];
            uint32_t ca = (curXer >> 29) & 1u;
            uint64_t sum = uint64_t(~a) + 0xFFFFFFFFULL + uint64_t(ca);
            uint32_t res = static_cast<uint32_t>(sum);
            g[rD] = res;
            setXerCarry(curXer, sum > 0xFFFFFFFFULL);
            if (xo & 512u) {
                int64_t s = (-1LL - int64_t(int32_t(a))) - 1LL + int64_t(ca);
                setXerOverflow(curXer, s < INT32_MIN || s > INT32_MAX);
            }
            if (rc) updateCR0(curCr, res, curXer);
            break;
        }
        case 234: // addme
        case 746: // addmeo
        {
            uint32_t a = g[rA];
            uint32_t ca = (curXer >> 29) & 1u;
            uint64_t sum = uint64_t(a) + 0xFFFFFFFFULL + uint64_t(ca);
            uint32_t res = static_cast<uint32_t>(sum);
            g[rD] = res;
            setXerCarry(curXer, sum > 0xFFFFFFFFULL);
            if (xo & 512u) {
                int64_t s = int64_t(int32_t(a)) - 1LL + int64_t(ca);
                setXerOverflow(curXer, s < INT32_MIN || s > INT32_MAX);
            }
            if (rc) updateCR0(curCr, res, curXer);
            break;
        }
        case 235: // mullw
        case 747: // mullwo
        {
            int64_t p = int64_t(int32_t(g[rA])) * int64_t(int32_t(g[rB]));
            uint32_t res = static_cast<uint32_t>(p);
            g[rD] = res;
            if (xo & 512u) {
                setXerOverflow(curXer, p < INT32_MIN || p > INT32_MAX);
            }
            if (rc) updateCR0(curCr, res, curXer);
            break;
        }
        case 778: { // addo
            uint32_t a = g[rA], b = g[rB];
            int64_t s = int64_t(int32_t(a)) + int64_t(int32_t(b));
            uint32_t res = a + b;
            g[rD] = res;
            setXerOverflow(curXer, s < INT32_MIN || s > INT32_MAX);
            if (rc) updateCR0(curCr, res, curXer);
            break;
        }
        case 107: // mul (POWER/MPC601: 32x32->64 signed, rD=hi, MQ=lo)
        case 619: // mulo
        {
            int64_t p = int64_t(int32_t(g[rA])) * int64_t(int32_t(g[rB]));
            uint32_t hi = static_cast<uint32_t>(static_cast<uint64_t>(p) >> 32);
            uint32_t lo = static_cast<uint32_t>(p);
            g[rD] = hi;
            mq = lo;
            if (xo & 512u) {
                setXerOverflow(curXer, p < INT32_MIN || p > INT32_MAX);
            }
            if (rc) updateCR0(curCr, lo, curXer);
            break;
        }
        case 331: // div (POWER/MPC601: 64(rA:MQ)/32(rB) signed, rD=quot, MQ=rem)
        case 843: // divo
        {
            int64_t dividend = (static_cast<int64_t>(static_cast<int32_t>(g[rA])) << 32) |
                               static_cast<uint64_t>(mq);
            int32_t divisor = static_cast<int32_t>(g[rB]);
            bool ov = (divisor == 0) || (dividend == INT64_MIN && divisor == -1);
            int64_t q = 0, r = 0;
            if (!ov) {
                q = dividend / divisor;
                r = dividend % divisor;
                if (q < INT32_MIN || q > INT32_MAX) ov = true;
            }
            uint32_t res = ov ? 0u : static_cast<uint32_t>(static_cast<int32_t>(q));
            g[rD] = res;
            mq = ov ? 0u : static_cast<uint32_t>(static_cast<int32_t>(r));
            if (xo & 512u) setXerOverflow(curXer, ov);
            if (rc) updateCR0(curCr, res, curXer);
            break;
        }
        case 363: // divs (POWER/MPC601: 32/32 signed, rD=quot, MQ=rem)
        case 875: // divso
        {
            int32_t a = static_cast<int32_t>(g[rA]);
            int32_t b = static_cast<int32_t>(g[rB]);
            bool ov = (b == 0) || (a == INT32_MIN && b == -1);
            uint32_t res = ov ? 0u : static_cast<uint32_t>(a / b);
            g[rD] = res;
            mq = ov ? 0u : static_cast<uint32_t>(a % b);
            if (xo & 512u) setXerOverflow(curXer, ov);
            if (rc) updateCR0(curCr, res, curXer);
            break;
        }
        case 459: // divwu
        case 971: // divwuo
        {
            uint32_t a = g[rA], b = g[rB];
            bool ov = (b == 0u);
            uint32_t res = ov ? 0u : (a / b);
            g[rD] = res;
            if (xo & 512u) setXerOverflow(curXer, ov);
            if (rc) updateCR0(curCr, res, curXer);
            break;
        }
        case 491: // divw
        case 1003: // divwo
        {
            int32_t a = static_cast<int32_t>(g[rA]);
            int32_t b = static_cast<int32_t>(g[rB]);
            bool ov = (b == 0) || (a == INT32_MIN && b == -1);
            uint32_t res = ov ? 0u : static_cast<uint32_t>(a / b);
            g[rD] = res;
            if (xo & 512u) setXerOverflow(curXer, ov);
            if (rc) updateCR0(curCr, res, curXer);
            break;
        }

        // ---- CR / SPR / TB ----
        case 19: // mfcr
            g[rD] = curCr;
            break;
        case 144: { // mtcrf
            uint32_t crm = (insn >> 12) & 0xFFu;
            uint32_t src = g[rD];
            if (crm == 0xFFu) {
                curCr = src;
            } else {
                uint32_t mask = 0;
                for (int i = 0; i < 8; ++i) {
                    if (crm & (0x80u >> i)) mask |= (0xFu << ((7 - i) * 4));
                }
                curCr = (curCr & ~mask) | (src & mask);
            }
            break;
        }
        case 512: { // mcrxr
            uint32_t crfD = (insn >> 23) & 7u;
            setCRFieldLocal(curCr, crfD, curXer >> 28);
            curXer &= 0x0FFFFFFFu;
            break;
        }
        case 339: { // mfspr
            uint32_t spr = ((insn >> 16) & 0x1Fu) | (((insn >> 11) & 0x1Fu) << 5);
            uint64_t curTb = tbr + executedSoFar;
            switch (spr) {
                case 0:   g[rD] = mq; break;
                case 1:   g[rD] = curXer; break;
                case 4:   g[rD] = static_cast<uint32_t>(curTb >> 32); break;         // 601 RTCU
                case 5:   g[rD] = static_cast<uint32_t>(curTb & 0xFFFFFFFFu); break; // 601 RTCL
                case 8:   g[rD] = curLr; break;
                case 9:   g[rD] = curCtr; break;
                case 256: g[rD] = vrsave; break;
                case 268: g[rD] = static_cast<uint32_t>(curTb & 0xFFFFFFFFu); break; // TBL
                case 269: g[rD] = static_cast<uint32_t>(curTb >> 32); break;         // TBU
                case 287: g[rD] = pvr; break;
                default:  g[rD] = 0; break;
            }
            break;
        }
        case 467: { // mtspr
            uint32_t spr = ((insn >> 16) & 0x1Fu) | (((insn >> 11) & 0x1Fu) << 5);
            switch (spr) {
                case 0:   mq = g[rD]; break;
                case 1:   curXer = g[rD]; break;
                case 8:   curLr = g[rD]; break;
                case 9:   curCtr = g[rD]; break;
                case 256: vrsave = g[rD]; break;
                case 284: { // mttbl (write lower 32 bits of 64-bit timebase)
                    uint64_t curTb = tbr + executedSoFar;
                    uint64_t nextTb = (curTb & 0xFFFFFFFF00000000ULL) | static_cast<uint64_t>(g[rD]);
                    tbr = nextTb - executedSoFar;
                    break;
                }
                case 285: { // mttbu (write upper 32 bits of 64-bit timebase)
                    uint64_t curTb = tbr + executedSoFar;
                    uint64_t nextTb = (curTb & 0x00000000FFFFFFFFULL) | (static_cast<uint64_t>(g[rD]) << 32);
                    tbr = nextTb - executedSoFar;
                    break;
                }
                default:  break;
            }
            break;
        }
        case 371: { // mftb / mftbu
            uint32_t tb = ((insn >> 16) & 0x1Fu) | (((insn >> 11) & 0x1Fu) << 5);
            uint64_t curTb = tbr + executedSoFar;
            if (tb == 268u)      g[rD] = static_cast<uint32_t>(curTb & 0xFFFFFFFFu);
            else if (tb == 269u) g[rD] = static_cast<uint32_t>(curTb >> 32);
            else                 g[rD] = 0u;
            break;
        }

        // ---- Logical / Sign-Extend / Bit-Count / Shift ----
        case 26: { // cntlzw rA, rS
            uint32_t res = countLeadingZeros32(g[rD]);
            g[rA] = res;
            if (rc) updateCR0(curCr, res, curXer);
            break;
        }
        case 60: { // andc rA, rS, rB
            uint32_t res = g[rD] & ~g[rB];
            g[rA] = res;
            if (rc) updateCR0(curCr, res, curXer);
            break;
        }
        case 124: { // nor rA, rS, rB
            uint32_t res = ~(g[rD] | g[rB]);
            g[rA] = res;
            if (rc) updateCR0(curCr, res, curXer);
            break;
        }
        case 284: { // eqv rA, rS, rB
            uint32_t res = ~(g[rD] ^ g[rB]);
            g[rA] = res;
            if (rc) updateCR0(curCr, res, curXer);
            break;
        }
        case 412: { // orc rA, rS, rB
            uint32_t res = g[rD] | ~g[rB];
            g[rA] = res;
            if (rc) updateCR0(curCr, res, curXer);
            break;
        }
        case 476: { // nand rA, rS, rB
            uint32_t res = ~(g[rD] & g[rB]);
            g[rA] = res;
            if (rc) updateCR0(curCr, res, curXer);
            break;
        }
        case 922: { // extsh rA, rS
            uint32_t res = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(g[rD])));
            g[rA] = res;
            if (rc) updateCR0(curCr, res, curXer);
            break;
        }
        case 954: { // extsb rA, rS
            uint32_t res = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(g[rD])));
            g[rA] = res;
            if (rc) updateCR0(curCr, res, curXer);
            break;
        }
        case 792: { // sraw rA, rS, rB
            uint32_t sh = g[rB] & 0x3Fu;
            int32_t s = static_cast<int32_t>(g[rD]);
            uint32_t res;
            bool ca = false;
            if (sh == 0u) {
                res = static_cast<uint32_t>(s);
            } else if (sh >= 32u) {
                res = (s < 0) ? 0xFFFFFFFFu : 0u;
                ca = (s < 0);
            } else {
                res = static_cast<uint32_t>(s >> sh);
                ca = (s < 0) && ((static_cast<uint32_t>(s) & ((1u << sh) - 1u)) != 0u);
            }
            g[rA] = res;
            setXerCarry(curXer, ca);
            if (rc) updateCR0(curCr, res, curXer);
            break;
        }
        case 824: { // srawi rA, rS, SH
            uint32_t sh = rB;
            int32_t s = static_cast<int32_t>(g[rD]);
            uint32_t res;
            bool ca = false;
            if (sh == 0u) {
                res = static_cast<uint32_t>(s);
            } else {
                res = static_cast<uint32_t>(s >> sh);
                ca = (s < 0) && ((static_cast<uint32_t>(s) & ((1u << sh) - 1u)) != 0u);
            }
            g[rA] = res;
            setXerCarry(curXer, ca);
            if (rc) updateCR0(curCr, res, curXer);
            break;
        }

        // ---- Indexed / Update / Byte-Reversed / Atomic / String Loads & Stores ----
        case 20: { // lwarx
            uint32_t ea = eaX();
            g[rD] = mem_.read32(ea);
            reserveAddr = ea & ~3u;
            reserveValid = true;
            break;
        }
        case 150: { // stwcx.
            uint32_t ea = eaX();
            uint32_t so = curXer >> 31;
            if (reserveValid && reserveAddr == (ea & ~3u)) {
                mem_.write32(ea, g[rD]);
                setCRFieldLocal(curCr, 0, 0x2u | so);
            } else {
                setCRFieldLocal(curCr, 0, so);
            }
            reserveValid = false;
            break;
        }
        case 55: { // lwzux
            uint32_t ea = g[rA] + g[rB];
            g[rD] = mem_.read32(ea);
            g[rA] = ea;
            break;
        }
        case 119: { // lbzux
            uint32_t ea = g[rA] + g[rB];
            g[rD] = mem_.read8(ea);
            g[rA] = ea;
            break;
        }
        case 183: { // stwux
            uint32_t ea = g[rA] + g[rB];
            mem_.write32(ea, g[rD]);
            g[rA] = ea;
            break;
        }
        case 247: { // stbux
            uint32_t ea = g[rA] + g[rB];
            mem_.write8(ea, static_cast<uint8_t>(g[rD]));
            g[rA] = ea;
            break;
        }
        case 279: // lhzx
            g[rD] = mem_.read16(eaX());
            break;
        case 311: { // lhzux
            uint32_t ea = g[rA] + g[rB];
            g[rD] = mem_.read16(ea);
            g[rA] = ea;
            break;
        }
        case 343: // lhax
            g[rD] = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(mem_.read16(eaX()))));
            break;
        case 375: { // lhaux
            uint32_t ea = g[rA] + g[rB];
            g[rD] = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(mem_.read16(ea))));
            g[rA] = ea;
            break;
        }
        case 407: // sthx
            mem_.write16(eaX(), static_cast<uint16_t>(g[rD]));
            break;
        case 439: { // sthux
            uint32_t ea = g[rA] + g[rB];
            mem_.write16(ea, static_cast<uint16_t>(g[rD]));
            g[rA] = ea;
            break;
        }
        case 534: { // lwbrx (little-endian word load)
            uint32_t v = mem_.read32(eaX());
            g[rD] = ((v & 0x000000FFu) << 24) | ((v & 0x0000FF00u) << 8) |
                    ((v & 0x00FF0000u) >> 8)  | ((v & 0xFF000000u) >> 24);
            break;
        }
        case 662: { // stwbrx (little-endian word store)
            uint32_t v = g[rD];
            uint32_t le = ((v & 0x000000FFu) << 24) | ((v & 0x0000FF00u) << 8) |
                          ((v & 0x00FF0000u) >> 8)  | ((v & 0xFF000000u) >> 24);
            mem_.write32(eaX(), le);
            break;
        }
        case 790: { // lhbrx (little-endian halfword load)
            uint16_t v = mem_.read16(eaX());
            g[rD] = static_cast<uint32_t>(((v & 0x00FFu) << 8) | ((v & 0xFF00u) >> 8));
            break;
        }
        case 918: { // sthbrx (little-endian halfword store)
            uint16_t v = static_cast<uint16_t>(g[rD]);
            uint16_t le = static_cast<uint16_t>(((v & 0x00FFu) << 8) | ((v & 0xFF00u) >> 8));
            mem_.write16(eaX(), le);
            break;
        }

        // ---- String Load/Store (lswi/stswi/lswx/stswx) ----
        case 533: // lswx
        case 597: // lswi
        {
            uint32_t ea = (xo == 533u) ? eaX() : (rA ? g[rA] : 0u);
            uint32_t nb = (xo == 533u) ? (curXer & ppc_xer::BYTE_COUNT_MASK) : (rB ? rB : 32u);
            uint32_t r = rD;
            int shift = 24;
            for (uint32_t i = 0; i < nb; ++i) {
                if (shift == 24) g[r] = 0;
                g[r] |= static_cast<uint32_t>(mem_.read8(ea + i)) << shift;
                shift -= 8;
                if (shift < 0) {
                    shift = 24;
                    r = (r + 1u) & 31u;
                }
            }
            break;
        }
        case 661: // stswx
        case 725: // stswi
        {
            uint32_t ea = (xo == 661u) ? eaX() : (rA ? g[rA] : 0u);
            uint32_t nb = (xo == 661u) ? (curXer & ppc_xer::BYTE_COUNT_MASK) : (rB ? rB : 32u);
            uint32_t r = rD;
            int shift = 24;
            for (uint32_t i = 0; i < nb; ++i) {
                mem_.write8(ea + i, static_cast<uint8_t>((g[r] >> shift) & 0xFFu));
                shift -= 8;
                if (shift < 0) {
                    shift = 24;
                    r = (r + 1u) & 31u;
                }
            }
            break;
        }

        // ---- Indexed Floating-Point Loads & Stores ----
        case 535: { // lfsx
            uint32_t bits = mem_.read32(eaX());
            fpr[rD] = static_cast<double>(bitsToFloat(bits));
            break;
        }
        case 567: { // lfsux
            uint32_t ea = g[rA] + g[rB];
            fpr[rD] = static_cast<double>(bitsToFloat(mem_.read32(ea)));
            g[rA] = ea;
            break;
        }
        case 599: { // lfdx
            setFprBits(rD, readMem64(mem_, ram, eaX()));
            break;
        }
        case 631: { // lfdux
            uint32_t ea = g[rA] + g[rB];
            setFprBits(rD, readMem64(mem_, ram, ea));
            g[rA] = ea;
            break;
        }
        case 663: { // stfsx
            float f = static_cast<float>(fpr[rD]);
            mem_.write32(eaX(), floatToBits(f));
            break;
        }
        case 695: { // stfsux
            uint32_t ea = g[rA] + g[rB];
            float f = static_cast<float>(fpr[rD]);
            mem_.write32(ea, floatToBits(f));
            g[rA] = ea;
            break;
        }
        case 727: { // stfdx
            writeMem64(mem_, ram, eaX(), fprBits(rD));
            break;
        }
        case 759: { // stfdux
            uint32_t ea = g[rA] + g[rB];
            writeMem64(mem_, ram, ea, fprBits(rD));
            g[rA] = ea;
            break;
        }
        case 983: { // stfiwx (Store Floating-Point as Integer Word Indexed)
            uint64_t bits = fprBits(rD);
            mem_.write32(eaX(), static_cast<uint32_t>(bits & 0xFFFFFFFFu));
            break;
        }

        // ---- Cache & Synchronization ----
        case 1014: { // dcbz (zero 32-byte cache block)
            uint32_t ea = eaX() & ~31u;
            mem_.zeroBytes(ea, 32u);
            if (reserveValid && (reserveAddr & ~31u) == ea) reserveValid = false;
            break;
        }
        case 86: { // dcbf (flush 32-byte cache block; clears reservation on same line)
            uint32_t ea = eaX() & ~31u;
            if (reserveValid && (reserveAddr & ~31u) == ea) reserveValid = false;
            break;
        }
        case 54:  // dcbst
        case 246: // dcbtst
        case 278: // dcbt
        case 342: // dst / dstt (AltiVec Data Stream Touch)
        case 374: // dstst / dststt (AltiVec Data Stream Touch for Store)
        case 598: // sync
        case 822: // dss / dssall (AltiVec Data Stream Stop / Stop All)
        case 854: // eieio
        case 982: // icbi
            break;

        default:
            raiseFault("Illegal opcode 31 sub-op", curPc - 4u, insn);
            break;
    }
}

void PPCCPU::execFloatLoadStore(uint32_t op, uint32_t insn) {
    uint32_t fr = (insn >> 21) & 31u;
    uint32_t rA = (insn >> 16) & 31u;
    int32_t  d  = static_cast<int16_t>(insn & 0xFFFFu);
    uint8_t* ram = mem_.rawRam();

    switch (op) {
        case 48: { // lfs
            uint32_t ea = (rA ? gpr[rA] : 0u) + static_cast<uint32_t>(d);
            fpr[fr] = static_cast<double>(bitsToFloat(mem_.read32(ea)));
            break;
        }
        case 49: { // lfsu
            uint32_t ea = gpr[rA] + static_cast<uint32_t>(d);
            fpr[fr] = static_cast<double>(bitsToFloat(mem_.read32(ea)));
            gpr[rA] = ea;
            break;
        }
        case 50: { // lfd
            uint32_t ea = (rA ? gpr[rA] : 0u) + static_cast<uint32_t>(d);
            setFprBits(fr, readMem64(mem_, ram, ea));
            break;
        }
        case 51: { // lfdu
            uint32_t ea = gpr[rA] + static_cast<uint32_t>(d);
            setFprBits(fr, readMem64(mem_, ram, ea));
            gpr[rA] = ea;
            break;
        }
        case 52: { // stfs
            uint32_t ea = (rA ? gpr[rA] : 0u) + static_cast<uint32_t>(d);
            float f = static_cast<float>(fpr[fr]);
            mem_.write32(ea, floatToBits(f));
            break;
        }
        case 53: { // stfsu
            uint32_t ea = gpr[rA] + static_cast<uint32_t>(d);
            float f = static_cast<float>(fpr[fr]);
            mem_.write32(ea, floatToBits(f));
            gpr[rA] = ea;
            break;
        }
        case 54: { // stfd
            uint32_t ea = (rA ? gpr[rA] : 0u) + static_cast<uint32_t>(d);
            writeMem64(mem_, ram, ea, fprBits(fr));
            break;
        }
        case 55: { // stfdu
            uint32_t ea = gpr[rA] + static_cast<uint32_t>(d);
            writeMem64(mem_, ram, ea, fprBits(fr));
            gpr[rA] = ea;
            break;
        }
        default:
            break;
    }
}

void PPCCPU::execFloatSingle(uint32_t insn, uint32_t& curCr) {
    uint32_t frD = (insn >> 21) & 31u;
    uint32_t frA = (insn >> 16) & 31u;
    uint32_t frB = (insn >> 11) & 31u;
    uint32_t frC = (insn >> 6)  & 31u;
    uint32_t xo5 = (insn >> 1)  & 31u;
    double res = 0.0;

    switch (xo5) {
        case 18: res = static_cast<double>(static_cast<float>(fpr[frA] / fpr[frB])); break; // fdivs
        case 20: res = static_cast<double>(static_cast<float>(fpr[frA] - fpr[frB])); break; // fsubs
        case 21: res = static_cast<double>(static_cast<float>(fpr[frA] + fpr[frB])); break; // fadds
        case 22: res = ppcFsqrt(fpr[frB], fpscr, true); break; // fsqrts (VXSQRT/VXSNAN + FPRF)
        case 24: { // fres (single-precision reciprocal estimate)
            if (fpr[frB] == 0.0) fpscr |= (ppc_fpscr::FX | ppc_fpscr::ZX);
            res = static_cast<double>(static_cast<float>(1.0 / fpr[frB]));
            break;
        }
        case 25: res = static_cast<double>(static_cast<float>(fpr[frA] * fpr[frC])); break; // fmuls
        case 28: res = static_cast<double>(static_cast<float>(fpr[frA] * fpr[frC] - fpr[frB])); break; // fmsubs
        case 29: res = static_cast<double>(static_cast<float>(fpr[frA] * fpr[frC] + fpr[frB])); break; // fmadds
        case 30: res = static_cast<double>(static_cast<float>(-(fpr[frA] * fpr[frC] - fpr[frB]))); break; // fnmsubs
        case 31: res = static_cast<double>(static_cast<float>(-(fpr[frA] * fpr[frC] + fpr[frB]))); break; // fnmadds
        default:
            raiseFault("Illegal opcode 59 float single op", pc, insn);
            return;
    }
    fpr[frD] = res;
    if (insn & 1u) {
        setCRFieldLocal(curCr, 1, (fpscr >> 28) & 0xFu);
    }
}

void PPCCPU::execFloatDouble(uint32_t insn, uint32_t& curCr) {
    uint32_t frD = (insn >> 21) & 31u;
    uint32_t frA = (insn >> 16) & 31u;
    uint32_t frB = (insn >> 11) & 31u;
    uint32_t frC = (insn >> 6)  & 31u;
    uint32_t xo5 = (insn >> 1)  & 31u;
    uint32_t xo10 = (insn >> 1) & 0x3FFu;

    // A-form double-precision arithmetic (identified by 5-bit xo5 in 18..31)
    switch (xo5) {
        case 18: fpr[frD] = fpr[frA] / fpr[frB]; goto check_rc; // fdiv
        case 20: fpr[frD] = fpr[frA] - fpr[frB]; goto check_rc; // fsub
        case 21: fpr[frD] = fpr[frA] + fpr[frB]; goto check_rc; // fadd
        case 22: fpr[frD] = ppcFsqrt(fpr[frB], fpscr, false); goto check_rc; // fsqrt (VXSQRT/VXSNAN + FPRF)
        case 23: fpr[frD] = (fpr[frA] >= 0.0) ? fpr[frC] : fpr[frB]; goto check_rc; // fsel (NaN -> frB!)
        case 25: fpr[frD] = fpr[frA] * fpr[frC]; goto check_rc; // fmul
        case 26: { // frsqrte (double-precision reciprocal sqrt estimate)
            if (fpr[frB] == 0.0) fpscr |= (ppc_fpscr::FX | ppc_fpscr::ZX);
            else if (fpr[frB] < 0.0) fpscr |= (ppc_fpscr::FX | ppc_fpscr::VX);
            fpr[frD] = 1.0 / std::sqrt(fpr[frB]);
            goto check_rc;
        }
        case 28: fpr[frD] = fpr[frA] * fpr[frC] - fpr[frB]; goto check_rc; // fmsub
        case 29: fpr[frD] = fpr[frA] * fpr[frC] + fpr[frB]; goto check_rc; // fmadd
        case 30: fpr[frD] = -(fpr[frA] * fpr[frC] - fpr[frB]); goto check_rc; // fnmsub
        case 31: fpr[frD] = -(fpr[frA] * fpr[frC] + fpr[frB]); goto check_rc; // fnmadd
        default: break;
    }

    // X-form double-precision / FPSCR / compare instructions (10-bit xo10)
    switch (xo10) {
        case 0:  // fcmpu
        case 32: // fcmpo
        {
            uint32_t crfD = (insn >> 23) & 7u;
            double a = fpr[frA], b = fpr[frB];
            uint32_t c;
            if (std::isnan(a) || std::isnan(b)) {
                c = 0x1u; // FU
                if (xo10 == 32u) fpscr |= (ppc_fpscr::FX | ppc_fpscr::VX);
            } else if (a < b) {
                c = 0x8u; // FL
            } else if (a > b) {
                c = 0x4u; // FG
            } else {
                c = 0x2u; // FE
            }
            fpscr = (fpscr & ~ppc_fpscr::FPCC_MASK) | (c << 12);
            setCRFieldLocal(curCr, crfD, c);
            return;
        }
        case 12: // frsp
            fpr[frD] = static_cast<double>(static_cast<float>(fpr[frB]));
            goto check_rc;
        case 14: // fctiw
        case 15: // fctiwz
        {
            double v = fpr[frB];
            int32_t iv = 0;
            if (std::isnan(v)) {
                iv = INT32_MIN;
            } else {
                double rv = v;
                if (xo10 == 15u) {
                    rv = std::trunc(v);
                } else {
                    switch (fpscr & ppc_fpscr::RN_MASK) {
                        case 0: rv = roundNearestEven(v); break;
                        case 1: rv = std::trunc(v); break;
                        case 2: rv = std::ceil(v); break;
                        case 3: rv = std::floor(v); break;
                    }
                }
                if (rv >= 2147483647.0)       iv = INT32_MAX;
                else if (rv <= -2147483648.0) iv = INT32_MIN;
                else                          iv = static_cast<int32_t>(rv);
            }
            setFprBits(frD, 0xFFF8000000000000ULL | static_cast<uint32_t>(iv));
            goto check_rc;
        }
        case 38: { // mtfsb1 crbD
            uint32_t bit = 31u - frD;
            fpscr |= (1u << bit);
            goto check_rc;
        }
        case 40: // fneg
            setFprBits(frD, fprBits(frB) ^ 0x8000000000000000ULL);
            goto check_rc;
        case 64: { // mcrfs crfD, crfS
            uint32_t crfD = (insn >> 23) & 7u;
            uint32_t crfS = (insn >> 18) & 7u;
            uint32_t shift = (7u - crfS) * 4u;
            uint32_t val4 = (fpscr >> shift) & 0xFu;
            setCRFieldLocal(curCr, crfD, val4);
            static constexpr uint32_t kClearMask = 0x9FF80700u;
            fpscr &= ~((0xFu << shift) & kClearMask);
            return;
        }
        case 70: { // mtfsb0 crbD
            uint32_t bit = 31u - frD;
            fpscr &= ~(1u << bit);
            goto check_rc;
        }
        case 72: // fmr
            setFprBits(frD, fprBits(frB));
            goto check_rc;
        case 134: { // mtfsfi crfD, IMM
            uint32_t crfD = (insn >> 23) & 7u;
            uint32_t imm = (insn >> 12) & 0xFu;
            uint32_t shift = (7u - crfD) * 4u;
            fpscr = (fpscr & ~(0xFu << shift)) | (imm << shift);
            goto check_rc;
        }
        case 136: // fnabs
            setFprBits(frD, fprBits(frB) | 0x8000000000000000ULL);
            goto check_rc;
        case 264: // fabs
            setFprBits(frD, fprBits(frB) & ~0x8000000000000000ULL);
            goto check_rc;
        case 583: // mffs
            setFprBits(frD, 0xFFF8000000000000ULL | static_cast<uint64_t>(fpscr));
            goto check_rc;
        case 711: { // mtfsf FM, frB
            uint32_t fm = (insn >> 17) & 0xFFu;
            uint32_t src = static_cast<uint32_t>(fprBits(frB) & 0xFFFFFFFFu);
            uint32_t mask = 0;
            for (int i = 0; i < 8; ++i) {
                if (fm & (0x80u >> i)) mask |= (0xFu << ((7 - i) * 4));
            }
            fpscr = (fpscr & ~mask) | (src & mask);
            goto check_rc;
        }
        default:
            raiseFault("Illegal opcode 63 float double op", pc, insn);
            return;
    }

check_rc:
    if (insn & 1u) {
        setCRFieldLocal(curCr, 1, (fpscr >> 28) & 0xFu);
    }
}

template <bool CheckStopPc, bool RecordTrace, bool CheckBreakpoints>
#if defined(__GNUC__) && !defined(__clang__)
__attribute__((optimize("no-crossjumping")))
#endif
uint32_t PPCCPU::runLoop(uint32_t maxCycles, uint32_t stopPc) {
    if (halted || maxCycles == 0u) return 0u;

    uint32_t curPc  = this->pc;
    uint32_t curCr  = this->cr;
    uint32_t curLr  = this->lr;
    uint32_t curCtr = this->ctr;
    uint32_t curXer = this->xer;
    uint32_t* const g = this->gpr;
    double*   const f = this->fpr;
    uint8_t*  const ram = mem_.rawRam();
    uint8_t*  const extRam = mem_.extRamData();
    const uint32_t  extRamSz = mem_.extRamSize();
    const uint32_t (*const maskTbl)[32] = reinterpret_cast<const uint32_t (*)[32]>(kMaskTable.data());

    uint32_t batchStart = maxCycles;
    uint32_t executedTotal = 0;
    uint32_t remaining = maxCycles;
    uint32_t insn = 0;
    uint32_t tPos = this->tracePos;
    const uint32_t startPcForBp = curPc;
    bool firstInsn = true;
    (void)startPcForBp;
    (void)firstInsn;

    if (PPC_UNLIKELY((curPc & 3u) != 0u)) {
        raiseFault("PowerPC unaligned PC", curPc, 0);
        return 0u;
    }

    // Fast inline RAM + 32-bit Extended RAM read/write helpers inside runLoop
    auto fastRead8 = [&](uint32_t ea) -> uint8_t {
        if (PPC_LIKELY(ea < RAM_SIZE + ROM_SIZE)) return ram[ea];
        if (PPC_LIKELY(extRam && ea >= EXT_RAM_BASE && ea - EXT_RAM_BASE < extRamSz)) {
            return extRam[ea - EXT_RAM_BASE];
        }
        return mem_.read8(ea);
    };
    auto fastRead16 = [&](uint32_t ea) -> uint16_t {
        if (PPC_LIKELY(ea < RAM_SIZE + ROM_SIZE - 1u)) {
            uint16_t v;
            std::memcpy(&v, ram + ea, 2);
            return be16ToHost(v);
        }
        if (PPC_LIKELY(extRam && ea >= EXT_RAM_BASE && extRamSz >= 2u && ea - EXT_RAM_BASE <= extRamSz - 2u)) {
            uint16_t v;
            std::memcpy(&v, extRam + (ea - EXT_RAM_BASE), 2);
            return be16ToHost(v);
        }
        return mem_.read16(ea);
    };
    auto fastRead32 = [&](uint32_t ea) -> uint32_t {
        if (PPC_LIKELY(ea < RAM_SIZE + ROM_SIZE - 3u)) {
            uint32_t v;
            std::memcpy(&v, ram + ea, 4);
            return be32ToHost(v);
        }
        if (PPC_LIKELY(extRam && ea >= EXT_RAM_BASE && extRamSz >= 4u && ea - EXT_RAM_BASE <= extRamSz - 4u)) {
            uint32_t v;
            std::memcpy(&v, extRam + (ea - EXT_RAM_BASE), 4);
            return be32ToHost(v);
        }
        return mem_.read32(ea);
    };
    auto fastWrite8 = [&](uint32_t ea, uint8_t val) {
        if (PPC_LIKELY(ea < RAM_SIZE)) { ram[ea] = val; return; }
        if (PPC_LIKELY(extRam && ea >= EXT_RAM_BASE && ea - EXT_RAM_BASE < extRamSz)) {
            extRam[ea - EXT_RAM_BASE] = val;
            return;
        }
        mem_.write8(ea, val);
    };
    auto fastWrite16 = [&](uint32_t ea, uint16_t val) {
        if (PPC_LIKELY(ea < RAM_SIZE - 1u)) {
            uint16_t be = be16ToHost(val);
            std::memcpy(ram + ea, &be, 2);
            return;
        }
        if (PPC_LIKELY(extRam && ea >= EXT_RAM_BASE && extRamSz >= 2u && ea - EXT_RAM_BASE <= extRamSz - 2u)) {
            uint16_t be = be16ToHost(val);
            std::memcpy(extRam + (ea - EXT_RAM_BASE), &be, 2);
            return;
        }
        mem_.write16(ea, val);
    };
    auto fastWrite32 = [&](uint32_t ea, uint32_t val) {
        if (PPC_LIKELY(ea < RAM_SIZE - 3u)) {
            uint32_t be = be32ToHost(val);
            std::memcpy(ram + ea, &be, 4);
            return;
        }
        if (PPC_LIKELY(extRam && ea >= EXT_RAM_BASE && extRamSz >= 4u && ea - EXT_RAM_BASE <= extRamSz - 4u)) {
            uint32_t be = be32ToHost(val);
            std::memcpy(extRam + (ea - EXT_RAM_BASE), &be, 4);
            return;
        }
        mem_.write32(ea, val);
    };
    auto fastRead64 = [&](uint32_t ea) -> uint64_t {
        if (PPC_LIKELY(ea < RAM_SIZE + ROM_SIZE - 7u)) {
            uint64_t v;
            std::memcpy(&v, ram + ea, 8);
            return be64ToHost(v);
        }
        if (PPC_LIKELY(extRam && ea >= EXT_RAM_BASE && extRamSz >= 8u && ea - EXT_RAM_BASE <= extRamSz - 8u)) {
            uint64_t v;
            std::memcpy(&v, extRam + (ea - EXT_RAM_BASE), 8);
            return be64ToHost(v);
        }
        return readMem64(mem_, ram, ea);
    };
    auto fastWrite64 = [&](uint32_t ea, uint64_t val) {
        if (PPC_LIKELY(ea < RAM_SIZE - 7u)) {
            uint64_t be = be64ToHost(val);
            std::memcpy(ram + ea, &be, 8);
            return;
        }
        if (PPC_LIKELY(extRam && ea >= EXT_RAM_BASE && extRamSz >= 8u && ea - EXT_RAM_BASE <= extRamSz - 8u)) {
            uint64_t be = be64ToHost(val);
            std::memcpy(extRam + (ea - EXT_RAM_BASE), &be, 8);
            return;
        }
        writeMem64(mem_, ram, ea, val);
    };

#if (defined(__GNUC__) || defined(__clang__)) && !defined(PPC_FORCE_SWITCH_LOOP) && !defined(__EMSCRIPTEN__)
#define PPC_THREADED 1
    __extension__ static const void* const kOpTable[64] = {
        &&op_ill, &&op_ill, &&op_ill, &&op_3,   &&op_ill, &&op_ill, &&op_ill, &&op_7,
        &&op_8,   &&op_ill, &&op_10,  &&op_11,  &&op_12,  &&op_13,  &&op_14,  &&op_15,
        &&op_16,  &&op_17,  &&op_18,  &&op_19,  &&op_20,  &&op_21,  &&op_ill, &&op_23,
        &&op_24,  &&op_25,  &&op_26,  &&op_27,  &&op_28,  &&op_29,  &&op_ill, &&op_31,
        &&op_32,  &&op_33,  &&op_34,  &&op_35,  &&op_36,  &&op_37,  &&op_38,  &&op_39,
        &&op_40,  &&op_41,  &&op_42,  &&op_43,  &&op_44,  &&op_45,  &&op_46,  &&op_47,
        &&op_48,  &&op_49,  &&op_50,  &&op_51,  &&op_52,  &&op_53,  &&op_54,  &&op_55,
        &&op_ill, &&op_ill, &&op_ill, &&op_59,  &&op_ill, &&op_ill, &&op_ill, &&op_63
    };
#define PPC_DISPATCH_NEXT()                                                   \
    do {                                                                      \
        if constexpr (CheckBreakpoints) {                                     \
            if (PPC_UNLIKELY(!firstInsn && !watchpoints_.empty())) {          \
                for (auto& wp_ : watchpoints_) {                              \
                    uint32_t curV_ = mem_.read32(wp_.addr);                   \
                    if (PPC_UNLIKELY(curV_ != wp_.lastVal)) {                 \
                        hitWatchpoint        = true;                          \
                        lastWatchpointAddr   = wp_.addr;                      \
                        lastWatchpointOldVal = wp_.lastVal;                   \
                        lastWatchpointNewVal = curV_;                         \
                        wp_.lastVal          = curV_;                         \
                        goto loop_done;                                       \
                    }                                                         \
                }                                                             \
            }                                                                 \
        }                                                                     \
        if (PPC_UNLIKELY(remaining == 0u)) goto loop_done;                    \
        if constexpr (CheckStopPc) {                                          \
            if (PPC_UNLIKELY(curPc == stopPc)) goto loop_done;                \
        }                                                                     \
        if constexpr (CheckBreakpoints) {                                     \
            if (PPC_UNLIKELY(!firstInsn || curPc != startPcForBp)) {          \
                if (PPC_UNLIKELY((tempBreakpoint_ != 0u && curPc == tempBreakpoint_) || \
                                 (!breakpoints_.empty() && breakpoints_.count(curPc) != 0u))) { \
                    hitBreakpoint = true;                                     \
                    lastBreakpointPc = curPc;                                 \
                    if (curPc == tempBreakpoint_) { tempBreakpoint_ = 0u; hitTempBreakpoint = true; } \
                    goto loop_done;                                           \
                }                                                             \
            }                                                                 \
            firstInsn = false;                                                \
            if (PPC_UNLIKELY(profilerEnabled_)) {                             \
                ++profileSamples_[curPc];                                     \
                ++profileTotalSamples_;                                       \
            }                                                                 \
        }                                                                     \
        if (PPC_LIKELY(curPc < RAM_SIZE + ROM_SIZE - 3u)) {                   \
            std::memcpy(&insn, ram + curPc, 4);                               \
        } else if (extRam && curPc >= EXT_RAM_BASE && extRamSz >= 4u &&       \
                   curPc - EXT_RAM_BASE <= extRamSz - 4u) {                   \
            std::memcpy(&insn, extRam + (curPc - EXT_RAM_BASE), 4);           \
        } else {                                                              \
            uint32_t _maskedPc = mem_.maskAddr(curPc);                        \
            if (_maskedPc < RAM_SIZE + ROM_SIZE - 3u) {                       \
                curPc = _maskedPc;                                            \
                std::memcpy(&insn, ram + curPc, 4);                           \
            } else {                                                          \
                goto fetch_fault;                                             \
            }                                                                 \
        }                                                                     \
        insn = be32ToHost(insn);                                              \
        if constexpr (RecordTrace) {                                          \
            traceBuf[tPos & (TRACE_SIZE - 1u)] = {curPc, insn};               \
            ++tPos;                                                           \
        }                                                                     \
        curPc += 4u;                                                          \
        --remaining;                                                          \
        goto *kOpTable[insn >> 26];                                           \
    } while (0)
#define PPC_CASE(n) op_##n
#define PPC_BREAK() PPC_DISPATCH_NEXT()
#else
#define PPC_THREADED 0
#define PPC_CASE(n) case n
#define PPC_BREAK() break
#endif

#if PPC_THREADED
    PPC_DISPATCH_NEXT();
#else
    while (!halted && !yieldRequested) {
        if constexpr (CheckBreakpoints) {
            if (!firstInsn && !watchpoints_.empty()) {
                for (auto& wp_ : watchpoints_) {
                    uint32_t curV_ = mem_.read32(wp_.addr);
                    if (curV_ != wp_.lastVal) {
                        hitWatchpoint        = true;
                        lastWatchpointAddr   = wp_.addr;
                        lastWatchpointOldVal = wp_.lastVal;
                        lastWatchpointNewVal = curV_;
                        wp_.lastVal          = curV_;
                        goto loop_done;
                    }
                }
            }
        }
        if (remaining == 0u) break;
        if constexpr (CheckStopPc) {
            if (curPc == stopPc) break;
        }
        if constexpr (CheckBreakpoints) {
            if (!firstInsn || curPc != startPcForBp) {
                if ((tempBreakpoint_ != 0u && curPc == tempBreakpoint_) ||
                    (!breakpoints_.empty() && breakpoints_.count(curPc) != 0u)) {
                    hitBreakpoint = true;
                    lastBreakpointPc = curPc;
                    if (curPc == tempBreakpoint_) { tempBreakpoint_ = 0u; hitTempBreakpoint = true; }
                    break;
                }
            }
            firstInsn = false;
            if (profilerEnabled_) {
                ++profileSamples_[curPc];
                ++profileTotalSamples_;
            }
        }
        if (PPC_LIKELY(curPc < RAM_SIZE + ROM_SIZE - 3u)) {
            std::memcpy(&insn, ram + curPc, 4);
        } else if (extRam && curPc >= EXT_RAM_BASE && extRamSz >= 4u &&
                   curPc - EXT_RAM_BASE <= extRamSz - 4u) {
            std::memcpy(&insn, extRam + (curPc - EXT_RAM_BASE), 4);
        } else {
            uint32_t _fetchAddr = mem_.maskAddr(curPc);
            if (_fetchAddr < RAM_SIZE + ROM_SIZE - 3u) {
                curPc = _fetchAddr;
                std::memcpy(&insn, ram + curPc, 4);
            } else {
                goto fetch_fault;
            }
        }
        insn = be32ToHost(insn);
        if constexpr (RecordTrace) {
            traceBuf[tPos & (TRACE_SIZE - 1u)] = {curPc, insn};
            ++tPos;
        }
        curPc += 4u;
        --remaining;
        switch (insn >> 26) {
#endif

    // ---- Op 3: twi ----
    PPC_CASE(3): {
        uint32_t to = (insn >> 21) & 31u;
        uint32_t rA = (insn >> 16) & 31u;
        uint32_t simm = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(insn)));
        execTrap(to, g[rA], simm, curPc - 4u);
        if (PPC_UNLIKELY(halted)) goto loop_done;
        PPC_BREAK();
    }

    // ---- Op 7: mulli ----
    PPC_CASE(7): {
        uint32_t rD = (insn >> 21) & 31u;
        uint32_t rA = (insn >> 16) & 31u;
        int32_t simm = static_cast<int16_t>(insn);
        g[rD] = static_cast<uint32_t>(static_cast<int32_t>(g[rA]) * simm);
        PPC_BREAK();
    }

    // ---- Op 8: subfic ----
    PPC_CASE(8): {
        uint32_t rD = (insn >> 21) & 31u;
        uint32_t rA = (insn >> 16) & 31u;
        uint32_t simm = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(insn)));
        uint64_t sum = uint64_t(~g[rA]) + uint64_t(simm) + 1ULL;
        g[rD] = static_cast<uint32_t>(sum);
        setXerCarry(curXer, sum > 0xFFFFFFFFULL);
        PPC_BREAK();
    }

    // ---- Op 10: cmpli ----
    PPC_CASE(10): {
        uint32_t crfD = (insn >> 23) & 7u;
        uint32_t rA   = (insn >> 16) & 31u;
        uint32_t uimm = insn & 0xFFFFu;
        uint32_t a = g[rA];
        uint32_t c = (a < uimm) ? 0x8u : ((a > uimm) ? 0x4u : 0x2u);
        setCRFieldLocal(curCr, crfD, c | (curXer >> 31));
        PPC_BREAK();
    }

    // ---- Op 11: cmpi ----
    PPC_CASE(11): {
        uint32_t crfD = (insn >> 23) & 7u;
        uint32_t rA   = (insn >> 16) & 31u;
        int32_t  simm = static_cast<int16_t>(insn);
        int32_t  a    = static_cast<int32_t>(g[rA]);
        uint32_t c = (a < simm) ? 0x8u : ((a > simm) ? 0x4u : 0x2u);
        setCRFieldLocal(curCr, crfD, c | (curXer >> 31));
        PPC_BREAK();
    }

    // ---- Op 12: addic ----
    PPC_CASE(12): {
        uint32_t rD = (insn >> 21) & 31u;
        uint32_t rA = (insn >> 16) & 31u;
        uint32_t simm = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(insn)));
        uint64_t sum = uint64_t(g[rA]) + uint64_t(simm);
        g[rD] = static_cast<uint32_t>(sum);
        setXerCarry(curXer, sum > 0xFFFFFFFFULL);
        PPC_BREAK();
    }

    // ---- Op 13: addic. ----
    PPC_CASE(13): {
        uint32_t rD = (insn >> 21) & 31u;
        uint32_t rA = (insn >> 16) & 31u;
        uint32_t simm = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(insn)));
        uint64_t sum = uint64_t(g[rA]) + uint64_t(simm);
        uint32_t res = static_cast<uint32_t>(sum);
        g[rD] = res;
        setXerCarry(curXer, sum > 0xFFFFFFFFULL);
        updateCR0(curCr, res, curXer);
        PPC_BREAK();
    }

    // ---- Op 14: addi (li when rA==0) ----
    PPC_CASE(14): {
        uint32_t rD = (insn >> 21) & 31u;
        uint32_t rA = (insn >> 16) & 31u;
        uint32_t simm = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(insn)));
        g[rD] = (rA ? g[rA] : 0u) + simm;
        PPC_BREAK();
    }

    // ---- Op 15: addis (lis when rA==0) ----
    PPC_CASE(15): {
        uint32_t rD = (insn >> 21) & 31u;
        uint32_t rA = (insn >> 16) & 31u;
        uint32_t imm = (insn & 0xFFFFu) << 16;
        g[rD] = (rA ? g[rA] : 0u) + imm;
        PPC_BREAK();
    }

    // ---- Op 16: bc / bcl / bca / bcla ----
    PPC_CASE(16): {
        uint32_t bo = (insn >> 21) & 31u;
        uint32_t bi = (insn >> 16) & 31u;
        if (insn & 1u) curLr = curPc;
        if (evalBranchCond(bo, bi, curCr, curCtr)) {
            int32_t bd = static_cast<int16_t>(insn & 0xFFFCu);
            curPc = (insn & 2u) ? static_cast<uint32_t>(bd)
                                : static_cast<uint32_t>(static_cast<int32_t>(curPc - 4u) + bd);
        }
        PPC_BREAK();
    }

    // ---- Op 17: sc (System Call / CFM Import Stub) ----
    PPC_CASE(17): {
        // Flush cached registers so ImportHandler sees exact state (and can re-enter!)
        uint32_t delta = batchStart - remaining;
        batchStart = remaining;
        executedTotal += delta;
        this->pc  = curPc;
        this->cr  = curCr;
        this->lr  = curLr;
        this->ctr = curCtr;
        this->xer = curXer;
        this->tracePos = tPos;
        this->totalInstructions += delta;
        this->tbr += delta;
        execSyscall(insn, curPc - 4u);
        curPc  = this->pc;
        curCr  = this->cr;
        curLr  = this->lr;
        curCtr = this->ctr;
        curXer = this->xer;
        tPos   = this->tracePos;
        // If a CFM import stub [sc; blr; 'STUB'; id] requested a cooperative frame yield
        // (e.g. WaitNextEvent), complete the synthetic `blr` immediately so PC always returns
        // cleanly to the real PowerPC application code instead of parking on the stub's `blr`!
        if (PPC_UNLIKELY(yieldRequested && !halted &&
                         mem_.rawReadableSlice(curPc, 8u) != nullptr &&
                         mem_.read32(curPc) == 0x4E800020u &&
                         mem_.read32(curPc + 4u) == STUB_MAGIC)) {
            curPc = curLr & ~3u;
        }
        if (PPC_UNLIKELY(halted || yieldRequested)) goto loop_done;
        PPC_BREAK();
    }

    // ---- Op 18: b / bl / ba / bla ----
    PPC_CASE(18): {
        if (insn & 1u) curLr = curPc;
        int32_t li = signExtend26(insn & 0x03FFFFFCu);
        curPc = (insn & 2u) ? static_cast<uint32_t>(li)
                            : static_cast<uint32_t>(static_cast<int32_t>(curPc - 4u) + li);
        PPC_BREAK();
    }

    // ---- Op 19: bclr / bcctr / CR logical ----
    PPC_CASE(19): {
        uint32_t xo = (insn >> 1) & 0x3FFu;
        if (PPC_LIKELY(xo == 16u)) { // bclr / blr
            uint32_t bo = (insn >> 21) & 31u;
            uint32_t bi = (insn >> 16) & 31u;
            uint32_t target = curLr & ~3u;
            if (insn & 1u) curLr = curPc;
            if (evalBranchCond(bo, bi, curCr, curCtr)) curPc = target;
            PPC_BREAK();
        } else if (xo == 528u) { // bcctr / bctr / bctrl
            uint32_t bo = (insn >> 21) & 31u;
            uint32_t bi = (insn >> 16) & 31u;
            uint32_t target = curCtr & ~3u;
            if (insn & 1u) curLr = curPc;
            if (((bo & 0x10u) != 0u) || (((curCr >> (31u - bi)) & 1u) == ((bo >> 3) & 1u))) {
                curPc = target;
            }
            PPC_BREAK();
        } else {
            execOp19Cold(insn, curPc, curCr, curLr, curCtr);
            if (PPC_UNLIKELY(halted)) goto loop_done;
        }
        PPC_BREAK();
    }

    // ---- Op 20: rlwimi ----
    PPC_CASE(20): {
        uint32_t rS = (insn >> 21) & 31u;
        uint32_t rA = (insn >> 16) & 31u;
        uint32_t sh = (insn >> 11) & 31u;
        uint32_t mb = (insn >> 6)  & 31u;
        uint32_t me = (insn >> 1)  & 31u;
        uint32_t m  = maskTbl[mb][me];
        uint32_t res = (rotl32(g[rS], sh) & m) | (g[rA] & ~m);
        g[rA] = res;
        if (insn & 1u) updateCR0(curCr, res, curXer);
        PPC_BREAK();
    }

    // ---- Op 21: rlwinm ----
    PPC_CASE(21): {
        uint32_t rS = (insn >> 21) & 31u;
        uint32_t rA = (insn >> 16) & 31u;
        uint32_t sh = (insn >> 11) & 31u;
        uint32_t mb = (insn >> 6)  & 31u;
        uint32_t me = (insn >> 1)  & 31u;
        uint32_t res = rotl32(g[rS], sh) & maskTbl[mb][me];
        g[rA] = res;
        if (insn & 1u) updateCR0(curCr, res, curXer);
        PPC_BREAK();
    }

    // ---- Op 23: rlwnm ----
    PPC_CASE(23): {
        uint32_t rS = (insn >> 21) & 31u;
        uint32_t rA = (insn >> 16) & 31u;
        uint32_t rB = (insn >> 11) & 31u;
        uint32_t mb = (insn >> 6)  & 31u;
        uint32_t me = (insn >> 1)  & 31u;
        uint32_t res = rotl32(g[rS], g[rB] & 31u) & maskTbl[mb][me];
        g[rA] = res;
        if (insn & 1u) updateCR0(curCr, res, curXer);
        PPC_BREAK();
    }

    // ---- Op 24: ori (nop when 0x60000000) ----
    PPC_CASE(24): {
        uint32_t rS = (insn >> 21) & 31u;
        uint32_t rA = (insn >> 16) & 31u;
        g[rA] = g[rS] | (insn & 0xFFFFu);
        PPC_BREAK();
    }

    // ---- Op 25: oris ----
    PPC_CASE(25): {
        uint32_t rS = (insn >> 21) & 31u;
        uint32_t rA = (insn >> 16) & 31u;
        g[rA] = g[rS] | ((insn & 0xFFFFu) << 16);
        PPC_BREAK();
    }

    // ---- Op 26: xori ----
    PPC_CASE(26): {
        uint32_t rS = (insn >> 21) & 31u;
        uint32_t rA = (insn >> 16) & 31u;
        g[rA] = g[rS] ^ (insn & 0xFFFFu);
        PPC_BREAK();
    }

    // ---- Op 27: xoris ----
    PPC_CASE(27): {
        uint32_t rS = (insn >> 21) & 31u;
        uint32_t rA = (insn >> 16) & 31u;
        g[rA] = g[rS] ^ ((insn & 0xFFFFu) << 16);
        PPC_BREAK();
    }

    // ---- Op 28: andi. ----
    PPC_CASE(28): {
        uint32_t rS = (insn >> 21) & 31u;
        uint32_t rA = (insn >> 16) & 31u;
        uint32_t res = g[rS] & (insn & 0xFFFFu);
        g[rA] = res;
        updateCR0(curCr, res, curXer);
        PPC_BREAK();
    }

    // ---- Op 29: andis. ----
    PPC_CASE(29): {
        uint32_t rS = (insn >> 21) & 31u;
        uint32_t rA = (insn >> 16) & 31u;
        uint32_t res = g[rS] & ((insn & 0xFFFFu) << 16);
        g[rA] = res;
        updateCR0(curCr, res, curXer);
        PPC_BREAK();
    }

    // ---- Op 31: Extended Integer / Indexed Load-Store / SPR ----
    // Dense O(1) 1 KB slot table -> single contiguous jump table (0..31) with zero binary search!
    PPC_CASE(31): {
        uint32_t xo = (insn >> 1) & 0x3FFu;
        uint32_t rD = (insn >> 21) & 31u;
        uint32_t rA = (insn >> 16) & 31u;
        uint32_t rB = (insn >> 11) & 31u;
        switch (kOp31Slot[xo]) {
            case 1: { // 266: add
                uint32_t res = g[rA] + g[rB];
                g[rD] = res;
                if (insn & 1u) updateCR0(curCr, res, curXer);
                PPC_BREAK();
            }
            case 2: { // 10: addc (11.4% of Wolf3D 3D wall-scaler!)
                uint64_t sum = uint64_t(g[rA]) + uint64_t(g[rB]);
                uint32_t res = static_cast<uint32_t>(sum);
                g[rD] = res;
                setXerCarry(curXer, sum > 0xFFFFFFFFULL);
                if (insn & 1u) updateCR0(curCr, res, curXer);
                PPC_BREAK();
            }
            case 3: { // 138: adde (11.4% of Wolf3D 3D wall-scaler!)
                uint64_t sum = uint64_t(g[rA]) + uint64_t(g[rB]) + uint64_t((curXer >> 29) & 1u);
                uint32_t res = static_cast<uint32_t>(sum);
                g[rD] = res;
                setXerCarry(curXer, sum > 0xFFFFFFFFULL);
                if (insn & 1u) updateCR0(curCr, res, curXer);
                PPC_BREAK();
            }
            case 4: { // 40: subf (rB - rA)
                uint32_t res = g[rB] - g[rA];
                g[rD] = res;
                if (insn & 1u) updateCR0(curCr, res, curXer);
                PPC_BREAK();
            }
            case 5: { // 8: subfc
                uint64_t sum = uint64_t(~g[rA]) + uint64_t(g[rB]) + 1ULL;
                uint32_t res = static_cast<uint32_t>(sum);
                g[rD] = res;
                setXerCarry(curXer, sum > 0xFFFFFFFFULL);
                if (insn & 1u) updateCR0(curCr, res, curXer);
                PPC_BREAK();
            }
            case 6: { // 136: subfe
                uint64_t sum = uint64_t(~g[rA]) + uint64_t(g[rB]) + uint64_t((curXer >> 29) & 1u);
                uint32_t res = static_cast<uint32_t>(sum);
                g[rD] = res;
                setXerCarry(curXer, sum > 0xFFFFFFFFULL);
                if (insn & 1u) updateCR0(curCr, res, curXer);
                PPC_BREAK();
            }
            case 7: { // 202: addze
                uint64_t sum = uint64_t(g[rA]) + uint64_t((curXer >> 29) & 1u);
                uint32_t res = static_cast<uint32_t>(sum);
                g[rD] = res;
                setXerCarry(curXer, sum > 0xFFFFFFFFULL);
                if (insn & 1u) updateCR0(curCr, res, curXer);
                PPC_BREAK();
            }
            case 8: { // 104: neg
                uint32_t res = 0u - g[rA];
                g[rD] = res;
                if (insn & 1u) updateCR0(curCr, res, curXer);
                PPC_BREAK();
            }
            case 9: { // 235: mullw
                uint32_t res = static_cast<uint32_t>(static_cast<int32_t>(g[rA]) * static_cast<int32_t>(g[rB]));
                g[rD] = res;
                if (insn & 1u) updateCR0(curCr, res, curXer);
                PPC_BREAK();
            }
            case 10: { // 75: mulhw
                int64_t p = int64_t(int32_t(g[rA])) * int64_t(int32_t(g[rB]));
                uint32_t res = static_cast<uint32_t>(static_cast<uint64_t>(p) >> 32);
                g[rD] = res;
                if (insn & 1u) updateCR0(curCr, res, curXer);
                PPC_BREAK();
            }
            case 11: { // 11: mulhwu
                uint64_t p = uint64_t(g[rA]) * uint64_t(g[rB]);
                uint32_t res = static_cast<uint32_t>(p >> 32);
                g[rD] = res;
                if (insn & 1u) updateCR0(curCr, res, curXer);
                PPC_BREAK();
            }
            case 12: { // 444: or (mr when rS == rB)
                uint32_t res = g[rD] | g[rB];
                g[rA] = res;
                if (insn & 1u) updateCR0(curCr, res, curXer);
                PPC_BREAK();
            }
            case 13: { // 28: and
                uint32_t res = g[rD] & g[rB];
                g[rA] = res;
                if (insn & 1u) updateCR0(curCr, res, curXer);
                PPC_BREAK();
            }
            case 14: { // 316: xor
                uint32_t res = g[rD] ^ g[rB];
                g[rA] = res;
                if (insn & 1u) updateCR0(curCr, res, curXer);
                PPC_BREAK();
            }
            case 15: { // 922: extsh
                uint32_t res = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(g[rD])));
                g[rA] = res;
                if (insn & 1u) updateCR0(curCr, res, curXer);
                PPC_BREAK();
            }
            case 16: { // 954: extsb
                uint32_t res = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(g[rD])));
                g[rA] = res;
                if (insn & 1u) updateCR0(curCr, res, curXer);
                PPC_BREAK();
            }
            case 17: { // 0: cmp
                uint32_t crfD = (insn >> 23) & 7u;
                int32_t a = static_cast<int32_t>(g[rA]);
                int32_t b = static_cast<int32_t>(g[rB]);
                uint32_t c = (a < b) ? 0x8u : ((a > b) ? 0x4u : 0x2u);
                setCRFieldLocal(curCr, crfD, c | (curXer >> 31));
                PPC_BREAK();
            }
            case 18: { // 32: cmpl
                uint32_t crfD = (insn >> 23) & 7u;
                uint32_t a = g[rA], b = g[rB];
                uint32_t c = (a < b) ? 0x8u : ((a > b) ? 0x4u : 0x2u);
                setCRFieldLocal(curCr, crfD, c | (curXer >> 31));
                PPC_BREAK();
            }
            case 19: { // 24: slw
                uint32_t sh = g[rB] & 0x3Fu;
                uint32_t res = (sh < 32u) ? (g[rD] << sh) : 0u;
                g[rA] = res;
                if (insn & 1u) updateCR0(curCr, res, curXer);
                PPC_BREAK();
            }
            case 20: { // 536: srw
                uint32_t sh = g[rB] & 0x3Fu;
                uint32_t res = (sh < 32u) ? (g[rD] >> sh) : 0u;
                g[rA] = res;
                if (insn & 1u) updateCR0(curCr, res, curXer);
                PPC_BREAK();
            }
            case 21: { // 824: srawi (branchless!)
                int32_t s = static_cast<int32_t>(g[rD]);
                uint32_t res = static_cast<uint32_t>(s >> rB);
                uint32_t mask = (1u << rB) - 1u;
                g[rA] = res;
                setXerCarry(curXer, (s < 0) && ((g[rD] & mask) != 0u));
                if (insn & 1u) updateCR0(curCr, res, curXer);
                PPC_BREAK();
            }
            case 22: { // 792: sraw
                int32_t s = static_cast<int32_t>(g[rD]);
                uint32_t sh = g[rB] & 0x3Fu;
                uint32_t res;
                bool ca = false;
                if (sh == 0u) {
                    res = g[rD];
                } else if (sh < 32u) {
                    res = static_cast<uint32_t>(s >> sh);
                    if (s < 0 && (g[rD] & ((1u << sh) - 1u)) != 0u) ca = true;
                } else {
                    res = (s < 0) ? 0xFFFFFFFFu : 0u;
                    ca = (s < 0);
                }
                g[rA] = res;
                setXerCarry(curXer, ca);
                if (insn & 1u) updateCR0(curCr, res, curXer);
                PPC_BREAK();
            }
            case 23: { // 23: lwzx
                uint32_t ea = (rA ? g[rA] : 0u) + g[rB];
                g[rD] = fastRead32(ea);
                PPC_BREAK();
            }
            case 24: { // 151: stwx
                uint32_t ea = (rA ? g[rA] : 0u) + g[rB];
                fastWrite32(ea, g[rD]);
                PPC_BREAK();
            }
            case 25: { // 87: lbzx
                uint32_t ea = (rA ? g[rA] : 0u) + g[rB];
                g[rD] = fastRead8(ea);
                PPC_BREAK();
            }
            case 26: { // 215: stbx
                uint32_t ea = (rA ? g[rA] : 0u) + g[rB];
                fastWrite8(ea, static_cast<uint8_t>(g[rD]));
                PPC_BREAK();
            }
            case 27: { // 279: lhzx
                uint32_t ea = (rA ? g[rA] : 0u) + g[rB];
                g[rD] = fastRead16(ea);
                PPC_BREAK();
            }
            case 28: { // 343: lhax
                uint32_t ea = (rA ? g[rA] : 0u) + g[rB];
                g[rD] = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(fastRead16(ea))));
                PPC_BREAK();
            }
            case 29: { // 407: sthx
                uint32_t ea = (rA ? g[rA] : 0u) + g[rB];
                fastWrite16(ea, static_cast<uint16_t>(g[rD]));
                PPC_BREAK();
            }
            case 30: { // 339: mfspr (fast path for LR/CTR/XER)
                uint32_t spr = rA | (rB << 5);
                if (spr == 8u)      g[rD] = curLr;
                else if (spr == 9u) g[rD] = curCtr;
                else if (spr == 1u) g[rD] = curXer;
                else {
                    execOp31Cold(insn, curPc, curCr, curLr, curCtr, curXer, batchStart - remaining);
                    if (PPC_UNLIKELY(halted)) goto loop_done;
                }
                PPC_BREAK();
            }
            case 31: { // 467: mtspr (fast path for LR/CTR/XER)
                uint32_t spr = rA | (rB << 5);
                if (spr == 8u)      curLr  = g[rD];
                else if (spr == 9u) curCtr = g[rD];
                else if (spr == 1u) curXer = g[rD];
                else {
                    execOp31Cold(insn, curPc, curCr, curLr, curCtr, curXer, batchStart - remaining);
                    if (PPC_UNLIKELY(halted)) goto loop_done;
                }
                PPC_BREAK();
            }
            default:
                execOp31Cold(insn, curPc, curCr, curLr, curCtr, curXer, batchStart - remaining);
                if (PPC_UNLIKELY(halted)) goto loop_done;
                break;
        }
        PPC_BREAK();
    }

    // ---- Op 32: lwz ----
    PPC_CASE(32): {
        uint32_t rD = (insn >> 21) & 31u;
        uint32_t rA = (insn >> 16) & 31u;
        uint32_t ea = (rA ? g[rA] : 0u) + static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(insn)));
        g[rD] = fastRead32(ea);
        PPC_BREAK();
    }

    // ---- Op 33: lwzu ----
    PPC_CASE(33): {
        uint32_t rD = (insn >> 21) & 31u;
        uint32_t rA = (insn >> 16) & 31u;
        uint32_t ea = g[rA] + static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(insn)));
        g[rD] = fastRead32(ea);
        g[rA] = ea;
        PPC_BREAK();
    }

    // ---- Op 34: lbz ----
    PPC_CASE(34): {
        uint32_t rD = (insn >> 21) & 31u;
        uint32_t rA = (insn >> 16) & 31u;
        uint32_t ea = (rA ? g[rA] : 0u) + static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(insn)));
        g[rD] = fastRead8(ea);
        PPC_BREAK();
    }

    // ---- Op 35: lbzu ----
    PPC_CASE(35): {
        uint32_t rD = (insn >> 21) & 31u;
        uint32_t rA = (insn >> 16) & 31u;
        uint32_t ea = g[rA] + static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(insn)));
        g[rD] = fastRead8(ea);
        g[rA] = ea;
        PPC_BREAK();
    }

    // ---- Op 36: stw ----
    PPC_CASE(36): {
        uint32_t rS = (insn >> 21) & 31u;
        uint32_t rA = (insn >> 16) & 31u;
        uint32_t ea = (rA ? g[rA] : 0u) + static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(insn)));
        fastWrite32(ea, g[rS]);
        PPC_BREAK();
    }

    // ---- Op 37: stwu ----
    PPC_CASE(37): {
        uint32_t rS = (insn >> 21) & 31u;
        uint32_t rA = (insn >> 16) & 31u;
        uint32_t ea = g[rA] + static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(insn)));
        fastWrite32(ea, g[rS]);
        g[rA] = ea;
        PPC_BREAK();
    }

    // ---- Op 38: stb ----
    PPC_CASE(38): {
        uint32_t rS = (insn >> 21) & 31u;
        uint32_t rA = (insn >> 16) & 31u;
        uint32_t ea = (rA ? g[rA] : 0u) + static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(insn)));
        fastWrite8(ea, static_cast<uint8_t>(g[rS]));
        PPC_BREAK();
    }

    // ---- Op 39: stbu ----
    PPC_CASE(39): {
        uint32_t rS = (insn >> 21) & 31u;
        uint32_t rA = (insn >> 16) & 31u;
        uint32_t ea = g[rA] + static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(insn)));
        fastWrite8(ea, static_cast<uint8_t>(g[rS]));
        g[rA] = ea;
        PPC_BREAK();
    }

    // ---- Op 40: lhz ----
    PPC_CASE(40): {
        uint32_t rD = (insn >> 21) & 31u;
        uint32_t rA = (insn >> 16) & 31u;
        uint32_t ea = (rA ? g[rA] : 0u) + static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(insn)));
        g[rD] = fastRead16(ea);
        PPC_BREAK();
    }

    // ---- Op 41: lhzu ----
    PPC_CASE(41): {
        uint32_t rD = (insn >> 21) & 31u;
        uint32_t rA = (insn >> 16) & 31u;
        uint32_t ea = g[rA] + static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(insn)));
        g[rD] = fastRead16(ea);
        g[rA] = ea;
        PPC_BREAK();
    }

    // ---- Op 42: lha ----
    PPC_CASE(42): {
        uint32_t rD = (insn >> 21) & 31u;
        uint32_t rA = (insn >> 16) & 31u;
        uint32_t ea = (rA ? g[rA] : 0u) + static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(insn)));
        g[rD] = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(fastRead16(ea))));
        PPC_BREAK();
    }

    // ---- Op 43: lhau ----
    PPC_CASE(43): {
        uint32_t rD = (insn >> 21) & 31u;
        uint32_t rA = (insn >> 16) & 31u;
        uint32_t ea = g[rA] + static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(insn)));
        g[rD] = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(fastRead16(ea))));
        g[rA] = ea;
        PPC_BREAK();
    }

    // ---- Op 44: sth ----
    PPC_CASE(44): {
        uint32_t rS = (insn >> 21) & 31u;
        uint32_t rA = (insn >> 16) & 31u;
        uint32_t ea = (rA ? g[rA] : 0u) + static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(insn)));
        fastWrite16(ea, static_cast<uint16_t>(g[rS]));
        PPC_BREAK();
    }

    // ---- Op 45: sthu ----
    PPC_CASE(45): {
        uint32_t rS = (insn >> 21) & 31u;
        uint32_t rA = (insn >> 16) & 31u;
        uint32_t ea = g[rA] + static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(insn)));
        fastWrite16(ea, static_cast<uint16_t>(g[rS]));
        g[rA] = ea;
        PPC_BREAK();
    }

    // ---- Op 46: lmw ----
    PPC_CASE(46): {
        uint32_t rD = (insn >> 21) & 31u;
        uint32_t rA = (insn >> 16) & 31u;
        uint32_t ea = (rA ? g[rA] : 0u) + static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(insn)));
        for (uint32_t r = rD; r < 32u; ++r, ea += 4u) {
            g[r] = fastRead32(ea);
        }
        PPC_BREAK();
    }

    // ---- Op 47: stmw ----
    PPC_CASE(47): {
        uint32_t rS = (insn >> 21) & 31u;
        uint32_t rA = (insn >> 16) & 31u;
        uint32_t ea = (rA ? g[rA] : 0u) + static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(insn)));
        for (uint32_t r = rS; r < 32u; ++r, ea += 4u) {
            fastWrite32(ea, g[r]);
        }
        PPC_BREAK();
    }

    // ---- Ops 48..55: Floating-Point Loads & Stores (all inlined for max FP MIPS!) ----
    PPC_CASE(48): { // lfs
        uint32_t frD = (insn >> 21) & 31u;
        uint32_t rA  = (insn >> 16) & 31u;
        uint32_t ea  = (rA ? g[rA] : 0u) + static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(insn)));
        f[frD] = static_cast<double>(bitsToFloat(fastRead32(ea)));
        PPC_BREAK();
    }
    PPC_CASE(49): { // lfsu
        uint32_t frD = (insn >> 21) & 31u;
        uint32_t rA  = (insn >> 16) & 31u;
        uint32_t ea  = g[rA] + static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(insn)));
        f[frD] = static_cast<double>(bitsToFloat(fastRead32(ea)));
        g[rA] = ea;
        PPC_BREAK();
    }
    PPC_CASE(50): { // lfd
        uint32_t frD = (insn >> 21) & 31u;
        uint32_t rA  = (insn >> 16) & 31u;
        uint32_t ea  = (rA ? g[rA] : 0u) + static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(insn)));
        f[frD] = bitsToDouble(fastRead64(ea));
        PPC_BREAK();
    }
    PPC_CASE(51): { // lfdu
        uint32_t frD = (insn >> 21) & 31u;
        uint32_t rA  = (insn >> 16) & 31u;
        uint32_t ea  = g[rA] + static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(insn)));
        f[frD] = bitsToDouble(fastRead64(ea));
        g[rA] = ea;
        PPC_BREAK();
    }
    PPC_CASE(52): { // stfs
        uint32_t frS = (insn >> 21) & 31u;
        uint32_t rA  = (insn >> 16) & 31u;
        uint32_t ea  = (rA ? g[rA] : 0u) + static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(insn)));
        fastWrite32(ea, floatToBits(static_cast<float>(f[frS])));
        PPC_BREAK();
    }
    PPC_CASE(53): { // stfsu
        uint32_t frS = (insn >> 21) & 31u;
        uint32_t rA  = (insn >> 16) & 31u;
        uint32_t ea  = g[rA] + static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(insn)));
        fastWrite32(ea, floatToBits(static_cast<float>(f[frS])));
        g[rA] = ea;
        PPC_BREAK();
    }
    PPC_CASE(54): { // stfd
        uint32_t frS = (insn >> 21) & 31u;
        uint32_t rA  = (insn >> 16) & 31u;
        uint32_t ea  = (rA ? g[rA] : 0u) + static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(insn)));
        fastWrite64(ea, doubleToBits(f[frS]));
        PPC_BREAK();
    }
    PPC_CASE(55): { // stfdu
        uint32_t frS = (insn >> 21) & 31u;
        uint32_t rA  = (insn >> 16) & 31u;
        uint32_t ea  = g[rA] + static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(insn)));
        fastWrite64(ea, doubleToBits(f[frS]));
        g[rA] = ea;
        PPC_BREAK();
    }

    // ---- Op 59: Single-Precision FP Arithmetic (inline all hot FMA/ALU ops) ----
    PPC_CASE(59): {
        if (PPC_LIKELY((insn & 1u) == 0u)) {
            uint32_t xo5 = (insn >> 1) & 31u;
            uint32_t frD = (insn >> 21) & 31u;
            uint32_t frA = (insn >> 16) & 31u;
            uint32_t frB = (insn >> 11) & 31u;
            uint32_t frC = (insn >> 6)  & 31u;
            if (xo5 == 29u)      { f[frD] = static_cast<double>(static_cast<float>(f[frA] * f[frC] + f[frB])); PPC_BREAK(); }
            else if (xo5 == 28u) { f[frD] = static_cast<double>(static_cast<float>(f[frA] * f[frC] - f[frB])); PPC_BREAK(); }
            else if (xo5 == 21u) { f[frD] = static_cast<double>(static_cast<float>(f[frA] + f[frB])); PPC_BREAK(); }
            else if (xo5 == 20u) { f[frD] = static_cast<double>(static_cast<float>(f[frA] - f[frB])); PPC_BREAK(); }
            else if (xo5 == 25u) { f[frD] = static_cast<double>(static_cast<float>(f[frA] * f[frC])); PPC_BREAK(); }
            else if (xo5 == 18u) { f[frD] = static_cast<double>(static_cast<float>(f[frA] / f[frB])); PPC_BREAK(); }
            else if (xo5 == 31u) { f[frD] = static_cast<double>(static_cast<float>(-(f[frA] * f[frC] + f[frB]))); PPC_BREAK(); }
            else if (xo5 == 30u) { f[frD] = static_cast<double>(static_cast<float>(-(f[frA] * f[frC] - f[frB]))); PPC_BREAK(); }
            else if (xo5 == 24u) {
                if (PPC_UNLIKELY(f[frB] == 0.0)) fpscr |= (ppc_fpscr::FX | ppc_fpscr::ZX);
                f[frD] = static_cast<double>(static_cast<float>(1.0 / f[frB]));
                PPC_BREAK();
            }
            else if (xo5 == 22u) { f[frD] = ppcFsqrt(f[frB], fpscr, true); PPC_BREAK(); } // fsqrts (hot!)
        }
        this->pc = curPc - 4u;
        execFloatSingle(insn, curCr);
        if (PPC_UNLIKELY(halted)) goto loop_done;
        PPC_BREAK();
    }

    // ---- Op 63: Double-Precision FP Arithmetic & Compare (inline hot Mandelbrot/3D ops!) ----
    PPC_CASE(63): {
        if (PPC_LIKELY((insn & 1u) == 0u)) {
            uint32_t xo10 = (insn >> 1) & 0x3FFu;
            uint32_t xo5  = xo10 & 31u;
            uint32_t frD  = (insn >> 21) & 31u;
            uint32_t frA  = (insn >> 16) & 31u;
            uint32_t frB  = (insn >> 11) & 31u;
            uint32_t frC  = (insn >> 6)  & 31u;
            if (xo5 == 29u)       { f[frD] = f[frA] * f[frC] + f[frB]; PPC_BREAK(); }
            else if (xo5 == 28u)  { f[frD] = f[frA] * f[frC] - f[frB]; PPC_BREAK(); }
            else if (xo5 == 21u)  { f[frD] = f[frA] + f[frB]; PPC_BREAK(); }
            else if (xo5 == 20u)  { f[frD] = f[frA] - f[frB]; PPC_BREAK(); }
            else if (xo5 == 25u)  { f[frD] = f[frA] * f[frC]; PPC_BREAK(); }
            else if (xo5 == 18u)  { f[frD] = f[frA] / f[frB]; PPC_BREAK(); }
            else if (xo5 == 31u)  { f[frD] = -(f[frA] * f[frC] + f[frB]); PPC_BREAK(); }
            else if (xo5 == 30u)  { f[frD] = -(f[frA] * f[frC] - f[frB]); PPC_BREAK(); }
            else if (xo5 == 23u)  { f[frD] = (f[frA] >= 0.0) ? f[frC] : f[frB]; PPC_BREAK(); }
            else if (xo5 == 22u)  { f[frD] = ppcFsqrt(f[frB], fpscr, false); PPC_BREAK(); } // fsqrt (hot raytracer!)
            else if (xo5 == 26u)  {
                if (PPC_UNLIKELY(f[frB] == 0.0)) fpscr |= (ppc_fpscr::FX | ppc_fpscr::ZX);
                else if (PPC_UNLIKELY(f[frB] < 0.0)) fpscr |= (ppc_fpscr::FX | ppc_fpscr::VX);
                f[frD] = 1.0 / std::sqrt(f[frB]);
                PPC_BREAK();
            }
            else if (xo10 == 0u || xo10 == 32u) { // fcmpu / fcmpo (hot Mandelbrot & 3D branch compare!)
                double a = f[frA], b = f[frB];
                uint32_t c;
                if (PPC_UNLIKELY(std::isnan(a) || std::isnan(b))) c = 1u;
                else if (a < b) c = 8u;
                else if (a > b) c = 4u;
                else c = 2u;
                uint32_t crfD = (insn >> 23) & 7u;
                setCRFieldLocal(curCr, crfD, c);
                fpscr = (fpscr & ~ppc_fpscr::FPCC_MASK) | (c << 12);
                PPC_BREAK();
            }
            else if (xo10 == 72u) { f[frD] = f[frB]; PPC_BREAK(); }
            else if (xo10 == 12u) { f[frD] = static_cast<double>(static_cast<float>(f[frB])); PPC_BREAK(); }
            else if (xo10 == 15u) { // fctiwz
                double v = f[frB];
                int32_t iv;
                if (PPC_UNLIKELY(std::isnan(v) || v <= -2147483648.0)) iv = INT32_MIN;
                else if (PPC_UNLIKELY(v >= 2147483647.0)) iv = INT32_MAX;
                else iv = static_cast<int32_t>(std::trunc(v));
                f[frD] = bitsToDouble(0xFFF8000000000000ULL | static_cast<uint32_t>(iv));
                PPC_BREAK();
            }
            else if (xo10 == 40u) { f[frD] = bitsToDouble(doubleToBits(f[frB]) ^ 0x8000000000000000ULL); PPC_BREAK(); }
            else if (xo10 == 264u){ f[frD] = bitsToDouble(doubleToBits(f[frB]) & 0x7FFFFFFFFFFFFFFFULL); PPC_BREAK(); }
        }
        this->pc = curPc - 4u;
        execFloatDouble(insn, curCr);
        if (PPC_UNLIKELY(halted)) goto loop_done;
        PPC_BREAK();
    }

#if PPC_THREADED
    op_ill:
#else
    default:
#endif
        raiseFault("Illegal PowerPC primary opcode", curPc - 4u, insn);
        goto loop_done;

#if !PPC_THREADED
        }
    }
    goto loop_done;
#endif

fetch_fault:
    raiseFault("PowerPC instruction fetch out of bounds or unaligned", curPc, 0);

loop_done:
    uint32_t tailDelta = batchStart - remaining;
    executedTotal += tailDelta;
    this->pc  = curPc;
    this->cr  = curCr;
    this->lr  = curLr;
    this->ctr = curCtr;
    this->xer = curXer;
    this->tracePos = tPos;
    this->totalInstructions += tailDelta;
    this->tbr += tailDelta;
    return executedTotal;
}

bool PPCCPU::isCallInstruction(uint32_t insn) {
    uint32_t op = insn >> 26;
    if (op == 18u && (insn & 1u)) return true; // bl / bla
    if (op == 16u && (insn & 1u)) return true; // bcl / bcla
    if (op == 19u && (insn & 1u)) {
        uint32_t xo = (insn >> 1) & 0x3FFu;
        if (xo == 16u || xo == 528u) return true; // blrl / bctrl
    }
    return false;
}

uint32_t PPCCPU::step() {
    if (halted) return 0u;
    yieldRequested = false;
    hitBreakpoint = false;
    hitWatchpoint = false;
    if (!watchpoints_.empty() || profilerEnabled_) {
        return runLoop<false, true, true>(1u, 0u);
    }
    return runLoop<false, true, false>(1u, 0u);
}

uint32_t PPCCPU::stepOver(uint32_t maxCycles) {
    if (halted) return 0u;
    uint32_t curInsn = mem_.read32(pc);
    if (!isCallInstruction(curInsn)) {
        return step();
    }
    uint32_t target = (pc + 4u) & 0x00FFFFFCu;
    yieldRequested = false;
    hitBreakpoint = false;
    hitWatchpoint = false;
    tempBreakpoint_ = target;
    uint32_t totalExec = 0u;
    uint32_t budget = maxCycles;
    while (budget > 0u && !halted) {
        yieldRequested = false;
        uint32_t ran = traceEnabled ? runLoop<false, true, true>(budget, 0u)
                                    : runLoop<false, false, true>(budget, 0u);
        totalExec += ran;
        budget = (ran < budget) ? (budget - ran) : 0u;
        if ((pc & 0x00FFFFFCu) == target || hitBreakpoint || hitWatchpoint || halted) break;
        if (!yieldRequested && ran == 0u) break;
    }
    tempBreakpoint_ = 0u;
    hitTempBreakpoint = false; // internal step target, not a user Run-to-Cursor stop
    if ((pc & 0x00FFFFFCu) == target && hitBreakpoint &&
        lastBreakpointPc == target && !hasBreakpoint(target)) {
        hitBreakpoint = false;
    }
    return totalExec;
}

uint32_t PPCCPU::stepOut(uint32_t maxCycles) {
    if (halted) return 0u;
    uint32_t target = mem_.maskAddr(lr) & ~3u;
    if (target < 0x100u || mem_.rawReadableSlice(target, 4u) == nullptr ||
        target == (mem_.maskAddr(pc) & ~3u)) {
        return step();
    }
    yieldRequested = false;
    hitBreakpoint = false;
    hitWatchpoint = false;
    tempBreakpoint_ = target;
    uint32_t totalExec = 0u;
    uint32_t budget = maxCycles;
    while (budget > 0u && !halted) {
        yieldRequested = false;
        uint32_t ran = traceEnabled ? runLoop<false, true, true>(budget, 0u)
                                    : runLoop<false, false, true>(budget, 0u);
        totalExec += ran;
        budget = (ran < budget) ? (budget - ran) : 0u;
        if ((pc & 0x00FFFFFCu) == target || hitBreakpoint || hitWatchpoint || halted) break;
        if (!yieldRequested && ran == 0u) break;
    }
    tempBreakpoint_ = 0u;
    hitTempBreakpoint = false; // internal step target, not a user Run-to-Cursor stop
    if ((pc & 0x00FFFFFCu) == target && hitBreakpoint &&
        lastBreakpointPc == target && !hasBreakpoint(target)) {
        hitBreakpoint = false;
    }
    return totalExec;
}

uint32_t PPCCPU::run(uint32_t maxCycles) {
    yieldRequested = false;
    hitBreakpoint = false;
    hitTempBreakpoint = false;
    hitWatchpoint = false;
    bool hasDbg = (!breakpoints_.empty() || tempBreakpoint_ != 0u || !watchpoints_.empty() || profilerEnabled_);
    if (hasDbg) {
        return traceEnabled ? runLoop<false, true, true>(maxCycles, 0u)
                            : runLoop<false, false, true>(maxCycles, 0u);
    }
    if (traceEnabled) {
        return runLoop<false, true, false>(maxCycles, 0u);
    }
    return runLoop<false, false, false>(maxCycles, 0u);
}

uint32_t PPCCPU::runUntil(uint32_t stopPc, uint32_t maxCycles) {
    yieldRequested = false;
    hitBreakpoint = false;
    hitTempBreakpoint = false;
    hitWatchpoint = false;
    bool hasDbg = (!breakpoints_.empty() || tempBreakpoint_ != 0u || !watchpoints_.empty() || profilerEnabled_);
    if (hasDbg) {
        return traceEnabled ? runLoop<true, true, true>(maxCycles, stopPc)
                            : runLoop<true, false, true>(maxCycles, stopPc);
    }
    if (traceEnabled) {
        return runLoop<true, true, false>(maxCycles, stopPc);
    }
    return runLoop<true, false, false>(maxCycles, stopPc);
}

std::vector<std::pair<uint32_t, uint64_t>> PPCCPU::topHotspots(size_t maxCount) const {
    std::vector<std::pair<uint32_t, uint64_t>> out;
    out.reserve(profileSamples_.size());
    for (const auto& kv : profileSamples_) out.push_back(kv);
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
        if (a.second != b.second) return a.second > b.second;
        return a.first < b.first;
    });
    if (out.size() > maxCount) out.resize(maxCount);
    return out;
}

uint32_t PPCCPU::callTVector(uint32_t tvecAddr,
                             const uint32_t* args,
                             uint32_t argCount,
                             uint32_t maxCycles,
                             uint32_t* outR4) {
    if (!tvecAddr) return 0u;
    uint32_t codeAddr = mem_.read32(tvecAddr);
    uint32_t tocPtr   = mem_.read32(tvecAddr + 4u);
    if (!codeAddr) return 0u;

    // Save full caller volatile + context state across nested host->PPC invocation
    // (VBL / Sound Manager callBackCmd / Deferred Task may preempt guest mid-trampoline,
    // e.g. between `lwz r0,0(r12)` and `mtctr r0; bctr`, so r0/r11/r12/xer MUST be preserved!)
    uint32_t savedPc   = pc;
    uint32_t savedLr   = lr;
    uint32_t savedCtr  = ctr;
    uint32_t savedCr   = cr;
    uint32_t savedXer  = xer;
    uint32_t savedR1   = gpr[1];
    uint32_t savedRegs[32];
    std::memcpy(savedRegs, &gpr[0], sizeof(savedRegs));
    bool savedYield = yieldRequested;
    bool savedHalted = halted;
    bool savedHitBp = hitBreakpoint;
    uint32_t savedTempBp = tempBreakpoint_;
    tempBreakpoint_ = 0u;

    // Allocate aligned linkage + parameter stack frame
    uint32_t frameBytes = 64u + ((argCount > 8u) ? ((argCount - 8u + 3u) & ~3u) * 4u : 0u);
    uint32_t newSp = (gpr[1] - frameBytes) & ~15u;
    mem_.write32(newSp, savedR1);
    gpr[1] = newSp;
    gpr[2] = tocPtr;
    gpr[12] = tvecAddr;

    for (uint32_t i = 0; i < argCount; ++i) {
        if (i < 8u) gpr[3u + i] = args[i];
        else mem_.write32(newSp + 24u + i * 4u, args[i]);
    }

    pc = codeAddr;
    lr = CALLBACK_RETURN_ADDR;
    halted = false;
    yieldRequested = false;

    runUntil(CALLBACK_RETURN_ADDR, maxCycles);
    uint32_t retVal = gpr[3];
    if (outR4) *outR4 = gpr[4];

    // Restore caller state (keep halted if callback actually faulted!)
    bool cbFault = halted && !lastError.empty();
    pc = savedPc;
    lr = savedLr;
    ctr = savedCtr;
    cr = savedCr;
    xer = savedXer;
    std::memcpy(&gpr[0], savedRegs, sizeof(savedRegs));
    yieldRequested = savedYield;
    halted = savedHalted || cbFault;
    hitBreakpoint = savedHitBp;
    tempBreakpoint_ = savedTempBp;
    return retVal;
}

std::string PPCCPU::formatRecentTrace(int maxEntries) const {
    std::ostringstream oss;
    int count = std::min<int>(maxEntries, static_cast<int>(TRACE_SIZE));
    int available = static_cast<int>(std::min<uint32_t>(tracePos, TRACE_SIZE));
    count = std::min(count, available);
    for (int i = count; i > 0; --i) {
        uint32_t idx = (tracePos - static_cast<uint32_t>(i)) & (TRACE_SIZE - 1u);
        const auto& e = traceBuf[idx];
        char buf[160];
        std::snprintf(buf, sizeof(buf), "  0x%08X: %08X  %s\n",
                      e.pc, e.insn, disassemble(e.insn, e.pc).c_str());
        oss << buf;
    }
    return oss.str();
}

std::string PPCCPU::disassemble(uint32_t insn, uint32_t pc) {
    char buf[128];
    uint32_t op  = insn >> 26;
    uint32_t rD  = (insn >> 21) & 31u;
    uint32_t rA  = (insn >> 16) & 31u;
    uint32_t rB  = (insn >> 11) & 31u;
    int32_t  simm = static_cast<int16_t>(insn & 0xFFFFu);
    uint32_t uimm = insn & 0xFFFFu;
    const char* dot = (insn & 1u) ? "." : "";

    switch (op) {
        case 3:  std::snprintf(buf, sizeof(buf), "twi %u, r%u, %d", rD, rA, simm); return buf;
        case 7:  std::snprintf(buf, sizeof(buf), "mulli r%u, r%u, %d", rD, rA, simm); return buf;
        case 8:  std::snprintf(buf, sizeof(buf), "subfic r%u, r%u, %d", rD, rA, simm); return buf;
        case 10: std::snprintf(buf, sizeof(buf), "cmplwi cr%u, r%u, 0x%X", (insn >> 23) & 7u, rA, uimm); return buf;
        case 11: std::snprintf(buf, sizeof(buf), "cmpwi cr%u, r%u, %d", (insn >> 23) & 7u, rA, simm); return buf;
        case 12: std::snprintf(buf, sizeof(buf), "addic r%u, r%u, %d", rD, rA, simm); return buf;
        case 13: std::snprintf(buf, sizeof(buf), "addic. r%u, r%u, %d", rD, rA, simm); return buf;
        case 14:
            if (rA == 0) std::snprintf(buf, sizeof(buf), "li r%u, %d", rD, simm);
            else         std::snprintf(buf, sizeof(buf), "addi r%u, r%u, %d", rD, rA, simm);
            return buf;
        case 15:
            if (rA == 0) std::snprintf(buf, sizeof(buf), "lis r%u, 0x%X", rD, uimm);
            else         std::snprintf(buf, sizeof(buf), "addis r%u, r%u, 0x%X", rD, rA, uimm);
            return buf;
        case 16: {
            int32_t bd = static_cast<int16_t>(insn & 0xFFFCu);
            uint32_t tgt = (insn & 2u) ? static_cast<uint32_t>(bd) : static_cast<uint32_t>(static_cast<int32_t>(pc) + bd);
            std::snprintf(buf, sizeof(buf), "bc%s%s %u, %u, 0x%08X",
                          (insn & 1u) ? "l" : "", (insn & 2u) ? "a" : "", rD, rA, tgt);
            return buf;
        }
        case 17: return "sc";
        case 18: {
            int32_t li = signExtend26(insn & 0x03FFFFFCu);
            uint32_t tgt = (insn & 2u) ? static_cast<uint32_t>(li) : static_cast<uint32_t>(static_cast<int32_t>(pc) + li);
            std::snprintf(buf, sizeof(buf), "b%s%s 0x%08X",
                          (insn & 1u) ? "l" : "", (insn & 2u) ? "a" : "", tgt);
            return buf;
        }
        case 19: {
            uint32_t xo = (insn >> 1) & 0x3FFu;
            if (xo == 16u) {
                if (rD == 20u && rA == 0u) return (insn & 1u) ? "blrl" : "blr";
                std::snprintf(buf, sizeof(buf), "bclr%s %u, %u", (insn & 1u) ? "l" : "", rD, rA);
                return buf;
            }
            if (xo == 528u) {
                if (rD == 20u && rA == 0u) return (insn & 1u) ? "bctrl" : "bctr";
                std::snprintf(buf, sizeof(buf), "bcctr%s %u, %u", (insn & 1u) ? "l" : "", rD, rA);
                return buf;
            }
            if (xo == 0u) {
                std::snprintf(buf, sizeof(buf), "mcrf cr%u, cr%u", (insn >> 23) & 7u, (insn >> 18) & 7u);
                return buf;
            }
            if (xo == 150u) return "isync";
            std::snprintf(buf, sizeof(buf), "cr_op(%u) %u, %u, %u", xo, rD, rA, rB);
            return buf;
        }
        case 20: std::snprintf(buf, sizeof(buf), "rlwimi%s r%u, r%u, %u, %u, %u", dot, rA, rD, rB, (insn >> 6) & 31u, (insn >> 1) & 31u); return buf;
        case 21: std::snprintf(buf, sizeof(buf), "rlwinm%s r%u, r%u, %u, %u, %u", dot, rA, rD, rB, (insn >> 6) & 31u, (insn >> 1) & 31u); return buf;
        case 23: std::snprintf(buf, sizeof(buf), "rlwnm%s r%u, r%u, r%u, %u, %u", dot, rA, rD, rB, (insn >> 6) & 31u, (insn >> 1) & 31u); return buf;
        case 24:
            if (insn == 0x60000000u) return "nop";
            std::snprintf(buf, sizeof(buf), "ori r%u, r%u, 0x%X", rA, rD, uimm);
            return buf;
        case 25: std::snprintf(buf, sizeof(buf), "oris r%u, r%u, 0x%X", rA, rD, uimm); return buf;
        case 26: std::snprintf(buf, sizeof(buf), "xori r%u, r%u, 0x%X", rA, rD, uimm); return buf;
        case 27: std::snprintf(buf, sizeof(buf), "xoris r%u, r%u, 0x%X", rA, rD, uimm); return buf;
        case 28: std::snprintf(buf, sizeof(buf), "andi. r%u, r%u, 0x%X", rA, rD, uimm); return buf;
        case 29: std::snprintf(buf, sizeof(buf), "andis. r%u, r%u, 0x%X", rA, rD, uimm); return buf;
        case 31: {
            uint32_t xo = (insn >> 1) & 0x3FFu;
            switch (xo) {
                case 0:   std::snprintf(buf, sizeof(buf), "cmpw cr%u, r%u, r%u", (insn >> 23) & 7u, rA, rB); return buf;
                case 8:   std::snprintf(buf, sizeof(buf), "subfc%s r%u, r%u, r%u", dot, rD, rA, rB); return buf;
                case 10:  std::snprintf(buf, sizeof(buf), "addc%s r%u, r%u, r%u", dot, rD, rA, rB); return buf;
                case 11:  std::snprintf(buf, sizeof(buf), "mulhwu%s r%u, r%u, r%u", dot, rD, rA, rB); return buf;
                case 19:  std::snprintf(buf, sizeof(buf), "mfcr r%u", rD); return buf;
                case 20:  std::snprintf(buf, sizeof(buf), "lwarx r%u, r%u, r%u", rD, rA, rB); return buf;
                case 23:  std::snprintf(buf, sizeof(buf), "lwzx r%u, r%u, r%u", rD, rA, rB); return buf;
                case 24:  std::snprintf(buf, sizeof(buf), "slw%s r%u, r%u, r%u", dot, rA, rD, rB); return buf;
                case 26:  std::snprintf(buf, sizeof(buf), "cntlzw%s r%u, r%u", dot, rA, rD); return buf;
                case 28:  std::snprintf(buf, sizeof(buf), "and%s r%u, r%u, r%u", dot, rA, rD, rB); return buf;
                case 32:  std::snprintf(buf, sizeof(buf), "cmplw cr%u, r%u, r%u", (insn >> 23) & 7u, rA, rB); return buf;
                case 40:  std::snprintf(buf, sizeof(buf), "subf%s r%u, r%u, r%u", dot, rD, rA, rB); return buf;
                case 54:  std::snprintf(buf, sizeof(buf), "dcbst r%u, r%u", rA, rB); return buf;
                case 75:  std::snprintf(buf, sizeof(buf), "mulhw%s r%u, r%u, r%u", dot, rD, rA, rB); return buf;
                case 86:  std::snprintf(buf, sizeof(buf), "dcbf r%u, r%u", rA, rB); return buf;
                case 87:  std::snprintf(buf, sizeof(buf), "lbzx r%u, r%u, r%u", rD, rA, rB); return buf;
                case 104: std::snprintf(buf, sizeof(buf), "neg%s r%u, r%u", dot, rD, rA); return buf;
                case 150: std::snprintf(buf, sizeof(buf), "stwcx. r%u, r%u, r%u", rD, rA, rB); return buf;
                case 151: std::snprintf(buf, sizeof(buf), "stwx r%u, r%u, r%u", rD, rA, rB); return buf;
                case 215: std::snprintf(buf, sizeof(buf), "stbx r%u, r%u, r%u", rD, rA, rB); return buf;
                case 235: std::snprintf(buf, sizeof(buf), "mullw%s r%u, r%u, r%u", dot, rD, rA, rB); return buf;
                case 246: std::snprintf(buf, sizeof(buf), "dcbtst r%u, r%u", rA, rB); return buf;
                case 266: std::snprintf(buf, sizeof(buf), "add%s r%u, r%u, r%u", dot, rD, rA, rB); return buf;
                case 278: std::snprintf(buf, sizeof(buf), "dcbt r%u, r%u", rA, rB); return buf;
                case 316: std::snprintf(buf, sizeof(buf), "xor%s r%u, r%u, r%u", dot, rA, rD, rB); return buf;
                case 342: std::snprintf(buf, sizeof(buf), "%s r%u, r%u, %u", (insn & 0x02000000u) ? "dstt" : "dst", rA, rB, rD & 3u); return buf;
                case 374: std::snprintf(buf, sizeof(buf), "%s r%u, r%u, %u", (insn & 0x02000000u) ? "dststt" : "dstst", rA, rB, rD & 3u); return buf;
                case 339: {
                    uint32_t spr = rA | (rB << 5);
                    if (spr == 8u)      std::snprintf(buf, sizeof(buf), "mflr r%u", rD);
                    else if (spr == 9u) std::snprintf(buf, sizeof(buf), "mfctr r%u", rD);
                    else if (spr == 1u) std::snprintf(buf, sizeof(buf), "mfxer r%u", rD);
                    else                std::snprintf(buf, sizeof(buf), "mfspr r%u, %u", rD, spr);
                    return buf;
                }
                case 371: {
                    uint32_t tb = rA | (rB << 5);
                    if (tb == 268u)      std::snprintf(buf, sizeof(buf), "mftb r%u", rD);
                    else if (tb == 269u) std::snprintf(buf, sizeof(buf), "mftbu r%u", rD);
                    else                 std::snprintf(buf, sizeof(buf), "mftb r%u, %u", rD, tb);
                    return buf;
                }
                case 444:
                    if (rD == rB) std::snprintf(buf, sizeof(buf), "mr%s r%u, r%u", dot, rA, rD);
                    else          std::snprintf(buf, sizeof(buf), "or%s r%u, r%u, r%u", dot, rA, rD, rB);
                    return buf;
                case 459: std::snprintf(buf, sizeof(buf), "divwu%s r%u, r%u, r%u", dot, rD, rA, rB); return buf;
                case 467: {
                    uint32_t spr = rA | (rB << 5);
                    if (spr == 8u)       std::snprintf(buf, sizeof(buf), "mtlr r%u", rD);
                    else if (spr == 9u)  std::snprintf(buf, sizeof(buf), "mtctr r%u", rD);
                    else if (spr == 1u)  std::snprintf(buf, sizeof(buf), "mtxer r%u", rD);
                    else if (spr == 284u) std::snprintf(buf, sizeof(buf), "mttbl r%u", rD);
                    else if (spr == 285u) std::snprintf(buf, sizeof(buf), "mttbu r%u", rD);
                    else                 std::snprintf(buf, sizeof(buf), "mtspr %u, r%u", spr, rD);
                    return buf;
                }
                case 107: case 619: std::snprintf(buf, sizeof(buf), "mul%s r%u, r%u, r%u", dot, rD, rA, rB); return buf;
                case 331: case 843: std::snprintf(buf, sizeof(buf), "div%s r%u, r%u, r%u", dot, rD, rA, rB); return buf;
                case 363: case 875: std::snprintf(buf, sizeof(buf), "divs%s r%u, r%u, r%u", dot, rD, rA, rB); return buf;
                case 491: std::snprintf(buf, sizeof(buf), "divw%s r%u, r%u, r%u", dot, rD, rA, rB); return buf;
                case 533: std::snprintf(buf, sizeof(buf), "lswx r%u, r%u, r%u", rD, rA, rB); return buf;
                case 534: std::snprintf(buf, sizeof(buf), "lwbrx r%u, r%u, r%u", rD, rA, rB); return buf;
                case 536: std::snprintf(buf, sizeof(buf), "srw%s r%u, r%u, r%u", dot, rA, rD, rB); return buf;
                case 597: std::snprintf(buf, sizeof(buf), "lswi r%u, r%u, %u", rD, rA, rB); return buf;
                case 598: return "sync";
                case 661: std::snprintf(buf, sizeof(buf), "stswx r%u, r%u, r%u", rD, rA, rB); return buf;
                case 662: std::snprintf(buf, sizeof(buf), "stwbrx r%u, r%u, r%u", rD, rA, rB); return buf;
                case 725: std::snprintf(buf, sizeof(buf), "stswi r%u, r%u, %u", rD, rA, rB); return buf;
                case 792: std::snprintf(buf, sizeof(buf), "sraw%s r%u, r%u, r%u", dot, rA, rD, rB); return buf;
                case 822:
                    if (insn & 0x02000000u) return "dssall";
                    std::snprintf(buf, sizeof(buf), "dss %u", rD & 3u);
                    return buf;
                case 824: std::snprintf(buf, sizeof(buf), "srawi%s r%u, r%u, %u", dot, rA, rD, rB); return buf;
                case 854: return "eieio";
                case 922: std::snprintf(buf, sizeof(buf), "extsh%s r%u, r%u", dot, rA, rD); return buf;
                case 954: std::snprintf(buf, sizeof(buf), "extsb%s r%u, r%u", dot, rA, rD); return buf;
                case 982: std::snprintf(buf, sizeof(buf), "icbi r%u, r%u", rA, rB); return buf;
                case 983: std::snprintf(buf, sizeof(buf), "stfiwx f%u, r%u, r%u", rD, rA, rB); return buf;
                case 1014: std::snprintf(buf, sizeof(buf), "dcbz r%u, r%u", rA, rB); return buf;
                default:  std::snprintf(buf, sizeof(buf), "op31(%u) r%u, r%u, r%u", xo, rD, rA, rB); return buf;
            }
        }
        case 32: std::snprintf(buf, sizeof(buf), "lwz r%u, %d(r%u)", rD, simm, rA); return buf;
        case 33: std::snprintf(buf, sizeof(buf), "lwzu r%u, %d(r%u)", rD, simm, rA); return buf;
        case 34: std::snprintf(buf, sizeof(buf), "lbz r%u, %d(r%u)", rD, simm, rA); return buf;
        case 35: std::snprintf(buf, sizeof(buf), "lbzu r%u, %d(r%u)", rD, simm, rA); return buf;
        case 36: std::snprintf(buf, sizeof(buf), "stw r%u, %d(r%u)", rD, simm, rA); return buf;
        case 37: std::snprintf(buf, sizeof(buf), "stwu r%u, %d(r%u)", rD, simm, rA); return buf;
        case 38: std::snprintf(buf, sizeof(buf), "stb r%u, %d(r%u)", rD, simm, rA); return buf;
        case 39: std::snprintf(buf, sizeof(buf), "stbu r%u, %d(r%u)", rD, simm, rA); return buf;
        case 40: std::snprintf(buf, sizeof(buf), "lhz r%u, %d(r%u)", rD, simm, rA); return buf;
        case 41: std::snprintf(buf, sizeof(buf), "lhzu r%u, %d(r%u)", rD, simm, rA); return buf;
        case 42: std::snprintf(buf, sizeof(buf), "lha r%u, %d(r%u)", rD, simm, rA); return buf;
        case 43: std::snprintf(buf, sizeof(buf), "lhau r%u, %d(r%u)", rD, simm, rA); return buf;
        case 44: std::snprintf(buf, sizeof(buf), "sth r%u, %d(r%u)", rD, simm, rA); return buf;
        case 45: std::snprintf(buf, sizeof(buf), "sthu r%u, %d(r%u)", rD, simm, rA); return buf;
        case 46: std::snprintf(buf, sizeof(buf), "lmw r%u, %d(r%u)", rD, simm, rA); return buf;
        case 47: std::snprintf(buf, sizeof(buf), "stmw r%u, %d(r%u)", rD, simm, rA); return buf;
        case 48: std::snprintf(buf, sizeof(buf), "lfs f%u, %d(r%u)", rD, simm, rA); return buf;
        case 49: std::snprintf(buf, sizeof(buf), "lfsu f%u, %d(r%u)", rD, simm, rA); return buf;
        case 50: std::snprintf(buf, sizeof(buf), "lfd f%u, %d(r%u)", rD, simm, rA); return buf;
        case 51: std::snprintf(buf, sizeof(buf), "lfdu f%u, %d(r%u)", rD, simm, rA); return buf;
        case 52: std::snprintf(buf, sizeof(buf), "stfs f%u, %d(r%u)", rD, simm, rA); return buf;
        case 53: std::snprintf(buf, sizeof(buf), "stfsu f%u, %d(r%u)", rD, simm, rA); return buf;
        case 54: std::snprintf(buf, sizeof(buf), "stfd f%u, %d(r%u)", rD, simm, rA); return buf;
        case 55: std::snprintf(buf, sizeof(buf), "stfdu f%u, %d(r%u)", rD, simm, rA); return buf;
        case 59: {
            uint32_t xo5 = (insn >> 1) & 31u;
            uint32_t frC = (insn >> 6) & 31u;
            switch (xo5) {
                case 18: std::snprintf(buf, sizeof(buf), "fdivs%s f%u, f%u, f%u", dot, rD, rA, rB); return buf;
                case 20: std::snprintf(buf, sizeof(buf), "fsubs%s f%u, f%u, f%u", dot, rD, rA, rB); return buf;
                case 21: std::snprintf(buf, sizeof(buf), "fadds%s f%u, f%u, f%u", dot, rD, rA, rB); return buf;
                case 22: std::snprintf(buf, sizeof(buf), "fsqrts%s f%u, f%u", dot, rD, rB); return buf;
                case 24: std::snprintf(buf, sizeof(buf), "fres%s f%u, f%u", dot, rD, rB); return buf;
                case 25: std::snprintf(buf, sizeof(buf), "fmuls%s f%u, f%u, f%u", dot, rD, rA, frC); return buf;
                case 28: std::snprintf(buf, sizeof(buf), "fmsubs%s f%u, f%u, f%u, f%u", dot, rD, rA, frC, rB); return buf;
                case 29: std::snprintf(buf, sizeof(buf), "fmadds%s f%u, f%u, f%u, f%u", dot, rD, rA, frC, rB); return buf;
                case 30: std::snprintf(buf, sizeof(buf), "fnmsubs%s f%u, f%u, f%u, f%u", dot, rD, rA, frC, rB); return buf;
                case 31: std::snprintf(buf, sizeof(buf), "fnmadds%s f%u, f%u, f%u, f%u", dot, rD, rA, frC, rB); return buf;
                default: std::snprintf(buf, sizeof(buf), "fp59(%u) f%u, f%u, f%u", xo5, rD, rA, rB); return buf;
            }
        }
        case 63: {
            uint32_t xo5 = (insn >> 1) & 31u;
            uint32_t xo10 = (insn >> 1) & 0x3FFu;
            uint32_t frC = (insn >> 6) & 31u;
            if (xo5 >= 18u && xo5 <= 31u) {
                switch (xo5) {
                    case 18: std::snprintf(buf, sizeof(buf), "fdiv%s f%u, f%u, f%u", dot, rD, rA, rB); return buf;
                    case 20: std::snprintf(buf, sizeof(buf), "fsub%s f%u, f%u, f%u", dot, rD, rA, rB); return buf;
                    case 21: std::snprintf(buf, sizeof(buf), "fadd%s f%u, f%u, f%u", dot, rD, rA, rB); return buf;
                    case 22: std::snprintf(buf, sizeof(buf), "fsqrt%s f%u, f%u", dot, rD, rB); return buf;
                    case 23: std::snprintf(buf, sizeof(buf), "fsel%s f%u, f%u, f%u, f%u", dot, rD, rA, frC, rB); return buf;
                    case 25: std::snprintf(buf, sizeof(buf), "fmul%s f%u, f%u, f%u", dot, rD, rA, frC); return buf;
                    case 26: std::snprintf(buf, sizeof(buf), "frsqrte%s f%u, f%u", dot, rD, rB); return buf;
                    case 28: std::snprintf(buf, sizeof(buf), "fmsub%s f%u, f%u, f%u, f%u", dot, rD, rA, frC, rB); return buf;
                    case 29: std::snprintf(buf, sizeof(buf), "fmadd%s f%u, f%u, f%u, f%u", dot, rD, rA, frC, rB); return buf;
                    case 30: std::snprintf(buf, sizeof(buf), "fnmsub%s f%u, f%u, f%u, f%u", dot, rD, rA, frC, rB); return buf;
                    case 31: std::snprintf(buf, sizeof(buf), "fnmadd%s f%u, f%u, f%u, f%u", dot, rD, rA, frC, rB); return buf;
                    default: std::snprintf(buf, sizeof(buf), "fp63(%u) f%u, f%u, f%u", xo5, rD, rA, rB); return buf;
                }
            }
            switch (xo10) {
                case 0:   std::snprintf(buf, sizeof(buf), "fcmpu cr%u, f%u, f%u", (insn >> 23) & 7u, rA, rB); return buf;
                case 12:  std::snprintf(buf, sizeof(buf), "frsp%s f%u, f%u", dot, rD, rB); return buf;
                case 14:  std::snprintf(buf, sizeof(buf), "fctiw%s f%u, f%u", dot, rD, rB); return buf;
                case 15:  std::snprintf(buf, sizeof(buf), "fctiwz%s f%u, f%u", dot, rD, rB); return buf;
                case 32:  std::snprintf(buf, sizeof(buf), "fcmpo cr%u, f%u, f%u", (insn >> 23) & 7u, rA, rB); return buf;
                case 40:  std::snprintf(buf, sizeof(buf), "fneg%s f%u, f%u", dot, rD, rB); return buf;
                case 72:  std::snprintf(buf, sizeof(buf), "fmr%s f%u, f%u", dot, rD, rB); return buf;
                case 136: std::snprintf(buf, sizeof(buf), "fnabs%s f%u, f%u", dot, rD, rB); return buf;
                case 264: std::snprintf(buf, sizeof(buf), "fabs%s f%u, f%u", dot, rD, rB); return buf;
                case 583: std::snprintf(buf, sizeof(buf), "mffs%s f%u", dot, rD); return buf;
                case 711: std::snprintf(buf, sizeof(buf), "mtfsf%s 0x%X, f%u", dot, (insn >> 17) & 0xFFu, rB); return buf;
                default:  std::snprintf(buf, sizeof(buf), "op63(%u) f%u, f%u, f%u", xo10, rD, rA, rB); return buf;
            }
        }
        default:
            std::snprintf(buf, sizeof(buf), ".long 0x%08X", insn);
            return buf;
    }
}

} // namespace mac
