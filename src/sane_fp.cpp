#include "sane_fp.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>

namespace mac {

namespace {

constexpr uint64_t kCompNaN = 0x8000000000000000ULL;
constexpr long double kLn2 = 0.693147180559945309417232121458176568L;

uint64_t readU64BE(const Memory& mem, uint32_t addr) {
    uint64_t hi = mem.read32(addr);
    uint64_t lo = mem.read32(addr + 4);
    return (hi << 32) | lo;
}

void writeU64BE(Memory& mem, uint32_t addr, uint64_t val) {
    mem.write32(addr, static_cast<uint32_t>(val >> 32));
    mem.write32(addr + 4, static_cast<uint32_t>(val & 0xFFFFFFFFu));
}

bool ext80IsNaN(const SaneFP::Ext80& x) {
    return (x.signExp & 0x7FFFu) == 0x7FFFu && (x.sig & 0x7FFFFFFFFFFFFFFFULL) != 0;
}

bool ext80IsInf(const SaneFP::Ext80& x) {
    return (x.signExp & 0x7FFFu) == 0x7FFFu && (x.sig & 0x7FFFFFFFFFFFFFFFULL) == 0;
}

bool ext80IsZero(const SaneFP::Ext80& x) {
    return (x.signExp & 0x7FFFu) == 0 && x.sig == 0;
}

long double roundToNearestEven(long double v) {
    if (!std::isfinite(v) || v == 0.0L) return v;
    bool neg = std::signbit(v);
    long double av = std::fabsl(v);
    // Above 2^63, all 80-bit extended values are already exact integers
    if (av >= 9223372036854775808.0L) return v;
    long double fl = std::floorl(av);
    long double frac = av - fl;
    long double res = fl;
    if (frac > 0.5L) {
        res = fl + 1.0L;
    } else if (frac == 0.5L) {
        if (std::fmodl(fl, 2.0L) != 0.0L) {
            res = fl + 1.0L;
        }
    }
    return neg ? -res : res;
}

} // namespace

void SaneFP::reset() {
    env_ = 0;
    haltVector_ = 0;
}

SaneFP::Ext80 SaneFP::readExt80(const Memory& mem, uint32_t addr) {
    Ext80 x;
    x.signExp = mem.read16(addr);
    x.sig = readU64BE(mem, addr + 2);
    return x;
}

void SaneFP::writeExt80(Memory& mem, uint32_t addr, const Ext80& x) {
    mem.write16(addr, x.signExp);
    writeU64BE(mem, addr + 2, x.sig);
}

long double SaneFP::ext80ToLongDouble(const Ext80& x) {
    bool neg = (x.signExp & 0x8000u) != 0;
    uint16_t exp = x.signExp & 0x7FFFu;

    if (exp == 0x7FFFu) {
        // SANE accepts both 0x0000... and 0x8000... significands for Infinity
        if ((x.sig & 0x7FFFFFFFFFFFFFFFULL) == 0) {
            long double inf = std::numeric_limits<long double>::infinity();
            return neg ? -inf : inf;
        }
        long double qnan = std::numeric_limits<long double>::quiet_NaN();
        return neg ? -qnan : qnan;
    }

    if (exp == 0) {
        if (x.sig == 0) {
            return neg ? -0.0L : 0.0L;
        }
        // Subnormal (biased exponent 0 represents 2^-16382 * (0.fraction))
        long double v = std::ldexpl(static_cast<long double>(x.sig), -16382 - 63);
        return neg ? -v : v;
    }

    // Normal or unnormal: value = (-1)^sign * sig * 2^(exp - 16383 - 63)
    long double v = std::ldexpl(static_cast<long double>(x.sig), static_cast<int>(exp) - 16383 - 63);
    return neg ? -v : v;
}

SaneFP::Ext80 SaneFP::longDoubleToExt80(long double v) {
    Ext80 x{};
    bool neg = std::signbit(v);
    uint16_t signBit = neg ? 0x8000u : 0x0000u;

    if (std::isnan(v)) {
        x.signExp = static_cast<uint16_t>(signBit | 0x7FFFu);
        x.sig = 0xC000000000000000ULL | (1ULL << 56); // Quiet NaN
        return x;
    }
    if (std::isinf(v)) {
        x.signExp = static_cast<uint16_t>(signBit | 0x7FFFu);
        x.sig = 0x8000000000000000ULL;
        return x;
    }
    if (v == 0.0L) {
        x.signExp = signBit;
        x.sig = 0;
        return x;
    }

    long double av = std::fabsl(v);
    int exp2 = 0;
    long double frac = std::frexpl(av, &exp2); // av = frac * 2^exp2, frac in [0.5, 1.0)
    int biasedExp = (exp2 - 1) + 16383;

    if (biasedExp >= 0x7FFF) {
        x.signExp = static_cast<uint16_t>(signBit | 0x7FFFu);
        x.sig = 0x8000000000000000ULL;
        return x;
    }

    if (biasedExp <= 0) {
        // Subnormal
        int shift = 1 - biasedExp;
        if (shift >= 64) {
            x.signExp = signBit;
            x.sig = 0;
            return x;
        }
        long double scaled = std::ldexpl(frac, 64 - shift);
        uint64_t sig = static_cast<uint64_t>(roundToNearestEven(scaled));
        x.signExp = signBit;
        x.sig = sig;
        return x;
    }

    // Normal: frac in [0.5, 1.0) -> frac * 2^64 in [2^63, 2^64)
    long double scaled = std::ldexpl(frac, 64);
    uint64_t sig = 0;
    if (scaled >= 18446744073709551616.0L) {
        // Carry out of 64-bit significand
        sig = 0x8000000000000000ULL;
        biasedExp++;
        if (biasedExp >= 0x7FFF) {
            x.signExp = static_cast<uint16_t>(signBit | 0x7FFFu);
            x.sig = 0x8000000000000000ULL;
            return x;
        }
    } else {
        sig = static_cast<uint64_t>(scaled);
    }

    x.signExp = static_cast<uint16_t>(signBit | (biasedExp & 0x7FFF));
    x.sig = sig;
    return x;
}

long double SaneFP::roundIntegral(long double v) const {
    if (!std::isfinite(v) || v == 0.0L) return v;
    switch (roundingMode()) {
        case 0: return roundToNearestEven(v);
        case 1: return std::ceill(v);
        case 2: return std::floorl(v);
        case 3: return std::truncl(v);
        default: return roundToNearestEven(v);
    }
}

long double SaneFP::readOperand(const Memory& mem, uint32_t addr, uint16_t fmt) {
    switch (fmt) {
        case FFEXT:
            return ext80ToLongDouble(readExt80(mem, addr));
        case FFDBL: {
            uint64_t bits = readU64BE(mem, addr);
            double d = 0.0;
            std::memcpy(&d, &bits, sizeof(d));
            return static_cast<long double>(d);
        }
        case FFSGL: {
            uint32_t bits = mem.read32(addr);
            float f = 0.0f;
            std::memcpy(&f, &bits, sizeof(f));
            return static_cast<long double>(f);
        }
        case FFINT:
            return static_cast<long double>(static_cast<int16_t>(mem.read16(addr)));
        case FFLNG:
            return static_cast<long double>(static_cast<int32_t>(mem.read32(addr)));
        case FFCOMP: {
            uint64_t raw = readU64BE(mem, addr);
            if (raw == kCompNaN) {
                return std::numeric_limits<long double>::quiet_NaN();
            }
            int64_t c = static_cast<int64_t>(raw);
            return static_cast<long double>(c);
        }
        default:
            return ext80ToLongDouble(readExt80(mem, addr));
    }
}

void SaneFP::writeOperand(Memory& mem, uint32_t addr, uint16_t fmt, long double v) {
    switch (fmt) {
        case FFEXT:
            writeExt80(mem, addr, longDoubleToExt80(v));
            break;
        case FFDBL: {
            double d = static_cast<double>(v);
            uint64_t bits = 0;
            std::memcpy(&bits, &d, sizeof(bits));
            writeU64BE(mem, addr, bits);
            break;
        }
        case FFSGL: {
            float f = static_cast<float>(v);
            uint32_t bits = 0;
            std::memcpy(&bits, &f, sizeof(bits));
            mem.write32(addr, bits);
            break;
        }
        case FFINT: {
            long double r = roundIntegral(v);
            if (std::isnan(r) || r < -32768.0L || r > 32767.0L) {
                raiseException(EXC_INVALID);
                mem.write16(addr, 0x8000u);
            } else {
                if (r != v) raiseException(EXC_INEXACT);
                mem.write16(addr, static_cast<uint16_t>(static_cast<int16_t>(r)));
            }
            break;
        }
        case FFLNG: {
            long double r = roundIntegral(v);
            if (std::isnan(r) || r < -2147483648.0L || r > 2147483647.0L) {
                raiseException(EXC_INVALID);
                mem.write32(addr, 0x80000000u);
            } else {
                if (r != v) raiseException(EXC_INEXACT);
                mem.write32(addr, static_cast<uint32_t>(static_cast<int32_t>(r)));
            }
            break;
        }
        case FFCOMP: {
            long double r = roundIntegral(v);
            if (std::isnan(r) || std::isinf(r) ||
                r <= -9223372036854775808.0L || r >= 9223372036854775808.0L) {
                if (!std::isnan(v)) raiseException(EXC_INVALID);
                writeU64BE(mem, addr, kCompNaN);
            } else {
                if (r != v) raiseException(EXC_INEXACT);
                int64_t c = static_cast<int64_t>(r);
                writeU64BE(mem, addr, static_cast<uint64_t>(c));
            }
            break;
        }
        default:
            writeExt80(mem, addr, longDoubleToExt80(v));
            break;
    }
}

int16_t SaneFP::classifyOperand(const Memory& mem, uint32_t addr, uint16_t fmt) const {
    bool neg = false;
    int16_t cls = FC_NORM;

    switch (fmt) {
        case FFEXT: {
            Ext80 x = readExt80(mem, addr);
            neg = (x.signExp & 0x8000u) != 0;
            uint16_t exp = x.signExp & 0x7FFFu;
            if (exp == 0x7FFFu) {
                if ((x.sig & 0x7FFFFFFFFFFFFFFFULL) == 0) {
                    cls = FC_INF;
                } else {
                    cls = (x.sig & 0x4000000000000000ULL) ? FC_QNAN : FC_SNAN;
                }
            } else if (exp == 0) {
                cls = (x.sig == 0) ? FC_ZERO : FC_DENORM;
            } else {
                cls = (x.sig & 0x8000000000000000ULL) ? FC_NORM : FC_DENORM;
            }
            break;
        }
        case FFDBL: {
            uint64_t bits = readU64BE(mem, addr);
            neg = (bits >> 63) != 0;
            uint32_t exp = static_cast<uint32_t>((bits >> 52) & 0x7FFu);
            uint64_t frac = bits & 0x000FFFFFFFFFFFFFULL;
            if (exp == 0x7FFu) {
                if (frac == 0) cls = FC_INF;
                else cls = (frac & (1ULL << 51)) ? FC_QNAN : FC_SNAN;
            } else if (exp == 0) {
                cls = (frac == 0) ? FC_ZERO : FC_DENORM;
            } else {
                cls = FC_NORM;
            }
            break;
        }
        case FFSGL: {
            uint32_t bits = mem.read32(addr);
            neg = (bits >> 31) != 0;
            uint32_t exp = (bits >> 23) & 0xFFu;
            uint32_t frac = bits & 0x007FFFFFu;
            if (exp == 0xFFu) {
                if (frac == 0) cls = FC_INF;
                else cls = (frac & (1u << 22)) ? FC_QNAN : FC_SNAN;
            } else if (exp == 0) {
                cls = (frac == 0) ? FC_ZERO : FC_DENORM;
            } else {
                cls = FC_NORM;
            }
            break;
        }
        case FFCOMP: {
            uint64_t raw = readU64BE(mem, addr);
            if (raw == kCompNaN) {
                return FC_QNAN; // Comp NaN is quiet and positive
            }
            int64_t c = static_cast<int64_t>(raw);
            if (c == 0) return FC_ZERO;
            return (c < 0) ? static_cast<int16_t>(-FC_NORM) : FC_NORM;
        }
        case FFINT: {
            int16_t v = static_cast<int16_t>(mem.read16(addr));
            if (v == 0) return FC_ZERO;
            return (v < 0) ? static_cast<int16_t>(-FC_NORM) : FC_NORM;
        }
        case FFLNG: {
            int32_t v = static_cast<int32_t>(mem.read32(addr));
            if (v == 0) return FC_ZERO;
            return (v < 0) ? static_cast<int16_t>(-FC_NORM) : FC_NORM;
        }
        default:
            break;
    }
    return neg ? static_cast<int16_t>(-cls) : cls;
}

void SaneFP::setCompareCCR(M68kCPU& cpu, long double dst, long double src, bool signalOnQuietNaN) {
    // Clear all 5 CCR bits (X, N, Z, V, C), preserving supervisor/interrupt mask bits
    cpu.sr &= static_cast<uint16_t>(~(sr::X | sr::N | sr::Z | sr::V | sr::C));

    if (std::isnan(dst) || std::isnan(src)) {
        if (signalOnQuietNaN) raiseException(EXC_INVALID);
        // Unordered: V=1, N=0, Z=0, C=0, X=0 (BVS true)
        cpu.sr |= sr::V;
    } else if (dst < src) {
        // Less: N=1, X=1, V=0, Z=0, C=0 (BLT/BMI true)
        cpu.sr |= (sr::N | sr::X);
    } else if (dst == src) {
        // Equal: Z=1, N=0, V=0, C=0, X=0 (BEQ true)
        cpu.sr |= sr::Z;
    } else {
        // Greater: all 5 CCR flags 0 (BGT/BGE true)
    }
}

SaneFP::Ext80 SaneFP::nextAfterExt80(const Ext80& x, const Ext80& y) {
    if (ext80IsNaN(x)) return x;
    if (ext80IsNaN(y)) return y;

    long double xd = ext80ToLongDouble(x);
    long double yd = ext80ToLongDouble(y);
    if (xd == yd) return y;

    bool xNeg = (x.signExp & 0x8000u) != 0;
    uint16_t xExp = x.signExp & 0x7FFFu;

    if (ext80IsZero(x)) {
        // Step from +/-0 toward y -> smallest positive or negative subnormal
        Ext80 res{};
        res.signExp = (yd < 0.0L) ? 0x8000u : 0x0000u;
        res.sig = 1ULL;
        return res;
    }

    // Moving away from zero if (x > 0 && y > x) or (x < 0 && y < x)
    bool moveUpMag = xNeg ? (yd < xd) : (yd > xd);
    Ext80 res = x;

    if (moveUpMag) {
        if (ext80IsInf(x)) return x;
        if (xExp == 0) {
            res.sig++;
            if (res.sig == 0x8000000000000000ULL) {
                res.signExp = static_cast<uint16_t>((xNeg ? 0x8000u : 0u) | 1u);
            }
        } else {
            if (res.sig == 0xFFFFFFFFFFFFFFFFULL) {
                res.sig = 0x8000000000000000ULL;
                xExp++;
                res.signExp = static_cast<uint16_t>((xNeg ? 0x8000u : 0u) | (xExp & 0x7FFFu));
            } else {
                res.sig++;
            }
        }
    } else {
        // Move toward zero
        if (ext80IsInf(x)) {
            res.signExp = static_cast<uint16_t>((xNeg ? 0x8000u : 0u) | 0x7FFEu);
            res.sig = 0xFFFFFFFFFFFFFFFFULL;
        } else if (xExp == 0) {
            if (res.sig > 0) res.sig--;
        } else if (res.sig == 0x8000000000000000ULL) {
            xExp--;
            res.signExp = static_cast<uint16_t>((xNeg ? 0x8000u : 0u) | (xExp & 0x7FFFu));
            res.sig = (xExp == 0) ? 0x7FFFFFFFFFFFFFFFULL : 0xFFFFFFFFFFFFFFFFULL;
        } else {
            res.sig--;
        }
    }
    return res;
}

void SaneFP::execDec2X(const Memory& mem, Memory& memOut, uint32_t srcPtr, uint32_t dstPtr) {
    // Mac SANE decimal record:
    //   +0: sgn (char + unused char, or int16_t)
    //   +2: exp (int16_t)
    //   +4: sig.length (uint8_t)
    //   +5: sig.text[sig.length] (ASCII digits or '0', 'I', 'N'...)
    bool neg = (mem.read16(srcPtr) != 0);
    int16_t decExp = static_cast<int16_t>(mem.read16(srcPtr + 2));
    uint8_t sigLen = mem.read8(srcPtr + 4);
    if (sigLen > 24) sigLen = 24;

    std::string digits;
    digits.reserve(sigLen);
    for (uint8_t i = 0; i < sigLen; ++i) {
        digits.push_back(static_cast<char>(mem.read8(srcPtr + 5 + i)));
    }

    long double val = 0.0L;
    if (digits.empty() || digits[0] == '0') {
        bool allZero = true;
        for (char c : digits) {
            if (c != '0') { allZero = false; break; }
        }
        if (allZero) {
            val = neg ? -0.0L : 0.0L;
            writeExt80(memOut, dstPtr, longDoubleToExt80(val));
            return;
        }
    }

    char first = digits.empty() ? '0' : static_cast<char>(std::toupper(static_cast<unsigned char>(digits[0])));
    if (first == 'I') {
        val = std::numeric_limits<long double>::infinity();
        if (neg) val = -val;
    } else if (first == 'N') {
        val = std::numeric_limits<long double>::quiet_NaN();
        if (neg) val = -val;
    } else {
        std::string buf;
        if (neg) buf.push_back('-');
        for (char c : digits) {
            if (c >= '0' && c <= '9') buf.push_back(c);
        }
        if (buf.empty() || buf == "-") {
            val = neg ? -0.0L : 0.0L;
        } else {
            buf.push_back('e');
            buf += std::to_string(decExp);
            val = std::strtold(buf.c_str(), nullptr);
        }
    }
    writeExt80(memOut, dstPtr, longDoubleToExt80(val));
}

void SaneFP::execX2Dec(Memory& mem, uint16_t fmt, uint32_t fmtPtr, uint32_t srcPtr, uint32_t dstPtr) {
    // decform: +0 style (0=FLOATDECIMAL, 1=FIXEDDECIMAL), +2 digits (int16_t)
    uint16_t rawStyle = mem.read16(fmtPtr);
    bool isFixed = ((rawStyle & 0x00FFu) != 0) || ((rawStyle >> 8) != 0);
    int16_t digits = static_cast<int16_t>(mem.read16(fmtPtr + 2));

    long double v = readOperand(mem, srcPtr, fmt);
    bool neg = std::signbit(v);

    auto writeDecimal = [&](bool isNeg, int16_t exp, const std::string& sig) {
        mem.write8(dstPtr + 0, isNeg ? 1 : 0);
        mem.write8(dstPtr + 1, 0);
        mem.write16(dstPtr + 2, static_cast<uint16_t>(exp));
        uint8_t len = static_cast<uint8_t>(std::min<size_t>(sig.size(), 19));
        mem.write8(dstPtr + 4, len);
        for (uint8_t i = 0; i < len; ++i) {
            mem.write8(dstPtr + 5 + i, static_cast<uint8_t>(sig[i]));
        }
    };

    if (std::isnan(v)) {
        writeDecimal(neg, 0, "N0001");
        return;
    }
    if (std::isinf(v)) {
        writeDecimal(neg, 0, "I");
        return;
    }
    if (v == 0.0L) {
        writeDecimal(neg, 0, "0");
        return;
    }

    long double av = std::fabsl(v);
    if (!isFixed) {
        // FLOATDECIMAL: `digits` significant digits (1..19)
        int sigDigits = std::clamp<int>(digits, 1, 19);
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%.*Le", sigDigits - 1, av);
        // Format is d.ddddde+eee
        std::string s(buf);
        size_t ePos = s.find_first_of("eE");
        std::string mant = (ePos != std::string::npos) ? s.substr(0, ePos) : s;
        int eVal = (ePos != std::string::npos) ? std::atoi(s.c_str() + ePos + 1) : 0;
        std::string clean;
        for (char c : mant) {
            if (c >= '0' && c <= '9') clean.push_back(c);
        }
        int decExp = eVal - (static_cast<int>(clean.size()) - 1);
        writeDecimal(neg, static_cast<int16_t>(std::clamp(decExp, -32768, 32767)), clean);
    } else {
        // FIXEDDECIMAL: `digits` digits to the right of the decimal point (can be negative!)
        int fracDigits = std::clamp<int>(digits, -19, 19);
        long double scaled = av * std::pow(10.0L, static_cast<long double>(fracDigits));
        long double rounded = roundIntegral(scaled);
        if (rounded == 0.0L) {
            writeDecimal(neg, static_cast<int16_t>(-fracDigits), "0");
            return;
        }
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%.0Lf", rounded);
        std::string clean;
        for (const char* p = buf; *p; ++p) {
            if (*p >= '0' && *p <= '9') clean.push_back(*p);
        }
        if (clean.size() > 19) {
            // Overflow fixed representation per SANE spec -> "?"
            writeDecimal(neg, static_cast<int16_t>(-fracDigits), "?");
            return;
        }
        writeDecimal(neg, static_cast<int16_t>(-fracDigits), clean.empty() ? "0" : clean);
    }
}

bool SaneFP::handleFP68K(M68kCPU& cpu, Memory& mem) {
    uint16_t opword = cpu.pop16();
    uint16_t fmt = (opword >> 11) & 0x07u;
    uint16_t op  = opword & 0x001Fu;

    switch (op) {
        // ---- Binary arithmetic: dst (ext80) = dst OP src (fmt) ----
        case 0x00: { // FADD
            uint32_t dstPtr = cpu.pop32();
            uint32_t srcPtr = cpu.pop32();
            long double dst = ext80ToLongDouble(readExt80(mem, dstPtr));
            long double src = readOperand(mem, srcPtr, fmt);
            writeExt80(mem, dstPtr, longDoubleToExt80(dst + src));
            return true;
        }
        case 0x02: { // FSUB: dst = dst - src
            uint32_t dstPtr = cpu.pop32();
            uint32_t srcPtr = cpu.pop32();
            long double dst = ext80ToLongDouble(readExt80(mem, dstPtr));
            long double src = readOperand(mem, srcPtr, fmt);
            writeExt80(mem, dstPtr, longDoubleToExt80(dst - src));
            return true;
        }
        case 0x04: { // FMUL
            uint32_t dstPtr = cpu.pop32();
            uint32_t srcPtr = cpu.pop32();
            long double dst = ext80ToLongDouble(readExt80(mem, dstPtr));
            long double src = readOperand(mem, srcPtr, fmt);
            writeExt80(mem, dstPtr, longDoubleToExt80(dst * src));
            return true;
        }
        case 0x06: { // FDIV: dst = dst / src
            uint32_t dstPtr = cpu.pop32();
            uint32_t srcPtr = cpu.pop32();
            long double dst = ext80ToLongDouble(readExt80(mem, dstPtr));
            long double src = readOperand(mem, srcPtr, fmt);
            if (src == 0.0L && dst != 0.0L && std::isfinite(dst)) {
                raiseException(EXC_DIVBYZERO);
            } else if ((src == 0.0L && dst == 0.0L) || (std::isinf(dst) && std::isinf(src))) {
                raiseException(EXC_INVALID);
            }
            writeExt80(mem, dstPtr, longDoubleToExt80(dst / src));
            return true;
        }

        // ---- Comparisons: compare dst (ext80) vs src (fmt) ----
        case 0x08: { // FCMP (quiet on quiet NaN)
            uint32_t dstPtr = cpu.pop32();
            uint32_t srcPtr = cpu.pop32();
            long double dst = ext80ToLongDouble(readExt80(mem, dstPtr));
            long double src = readOperand(mem, srcPtr, fmt);
            setCompareCCR(cpu, dst, src, false);
            return true;
        }
        case 0x0A: { // FCPX (signals invalid on any NaN)
            uint32_t dstPtr = cpu.pop32();
            uint32_t srcPtr = cpu.pop32();
            long double dst = ext80ToLongDouble(readExt80(mem, dstPtr));
            long double src = readOperand(mem, srcPtr, fmt);
            setCompareCCR(cpu, dst, src, true);
            return true;
        }

        // ---- Remainder: dst = IEEE remainder(dst, src), D0.W = signed 7-bit quotient ----
        case 0x0C: { // FREM
            uint32_t dstPtr = cpu.pop32();
            uint32_t srcPtr = cpu.pop32();
            long double dst = ext80ToLongDouble(readExt80(mem, dstPtr));
            long double src = readOperand(mem, srcPtr, fmt);
            int quo = 0;
            long double rem = std::remquol(dst, src, &quo);
            if (std::isnan(rem)) {
                raiseException(EXC_INVALID);
            }
            writeExt80(mem, dstPtr, longDoubleToExt80(rem));
            int absQ = (quo < 0) ? -quo : quo;
            int16_t q7 = static_cast<int16_t>(absQ & 0x7F);
            if (quo < 0) q7 = static_cast<int16_t>(-q7);
            cpu.d[0] = (cpu.d[0] & 0xFFFF0000u) | static_cast<uint16_t>(q7);
            return true;
        }

        // ---- Format conversions ----
        case 0x0E: { // FZ2X: convert src (fmt) -> dst (ext80)
            uint32_t dstPtr = cpu.pop32();
            uint32_t srcPtr = cpu.pop32();
            long double val = readOperand(mem, srcPtr, fmt);
            writeExt80(mem, dstPtr, longDoubleToExt80(val));
            return true;
        }
        case 0x10: { // FX2Z: convert src (ext80) -> dst (fmt)
            uint32_t dstPtr = cpu.pop32();
            uint32_t srcPtr = cpu.pop32();
            long double val = ext80ToLongDouble(readExt80(mem, srcPtr));
            writeOperand(mem, dstPtr, fmt, val);
            return true;
        }

        // ---- Unary ext80 math ----
        case 0x12: { // FSQRT
            uint32_t dstPtr = cpu.pop32();
            long double v = ext80ToLongDouble(readExt80(mem, dstPtr));
            if (v < 0.0L) raiseException(EXC_INVALID);
            long double r = (v == 0.0L) ? v : std::sqrtl(v);
            writeExt80(mem, dstPtr, longDoubleToExt80(r));
            return true;
        }
        case 0x14: { // FRINT (round to integral per rounding mode)
            uint32_t dstPtr = cpu.pop32();
            long double v = ext80ToLongDouble(readExt80(mem, dstPtr));
            writeExt80(mem, dstPtr, longDoubleToExt80(roundIntegral(v)));
            return true;
        }
        case 0x16: { // FTINT (truncate toward zero)
            uint32_t dstPtr = cpu.pop32();
            long double v = ext80ToLongDouble(readExt80(mem, dstPtr));
            writeExt80(mem, dstPtr, longDoubleToExt80(std::truncl(v)));
            return true;
        }
        case 0x18: { // FSCALB: dst (ext80) *= 2^(int16 src)
            uint32_t dstPtr = cpu.pop32();
            uint32_t srcPtr = cpu.pop32();
            long double dst = ext80ToLongDouble(readExt80(mem, dstPtr));
            int16_t n = static_cast<int16_t>(mem.read16(srcPtr));
            writeExt80(mem, dstPtr, longDoubleToExt80(std::ldexpl(dst, n)));
            return true;
        }
        case 0x1A: { // FLOGB: dst (ext80) = unbiased binary exponent
            uint32_t dstPtr = cpu.pop32();
            long double v = ext80ToLongDouble(readExt80(mem, dstPtr));
            long double r = 0.0L;
            if (std::isnan(v)) {
                r = v;
            } else if (v == 0.0L) {
                raiseException(EXC_DIVBYZERO);
                r = -std::numeric_limits<long double>::infinity();
            } else if (std::isinf(v)) {
                r = std::numeric_limits<long double>::infinity();
            } else {
                r = std::logbl(v);
            }
            writeExt80(mem, dstPtr, longDoubleToExt80(r));
            return true;
        }
        case 0x1C: { // FCLASS: classify src (fmt) -> int16 dst
            uint32_t dstPtr = cpu.pop32();
            uint32_t srcPtr = cpu.pop32();
            int16_t cls = classifyOperand(mem, srcPtr, fmt);
            mem.write16(dstPtr, static_cast<uint16_t>(cls));
            return true;
        }

        // ---- Environment & Control (odd opcodes) ----
        case 0x01: { // FSETENV
            uint32_t srcPtr = cpu.pop32();
            env_ = mem.read16(srcPtr);
            return true;
        }
        case 0x03: { // FGETENV
            uint32_t dstPtr = cpu.pop32();
            mem.write16(dstPtr, env_);
            return true;
        }
        case 0x05: { // FSETHV
            uint32_t srcPtr = cpu.pop32();
            haltVector_ = mem.read32(srcPtr);
            return true;
        }
        case 0x07: { // FGETHV
            uint32_t dstPtr = cpu.pop32();
            mem.write32(dstPtr, haltVector_);
            return true;
        }
        case 0x09: { // FDEC2X (2 ptrs: dst=ext80*, src=decimal*)
            uint32_t dstPtr = cpu.pop32();
            uint32_t srcPtr = cpu.pop32();
            execDec2X(mem, mem, srcPtr, dstPtr);
            return true;
        }
        case 0x0B: { // FX2DEC (3 ptrs: dst=decimal*, src=fmt*, fmtPtr=decform*)
            uint32_t dstPtr = cpu.pop32();
            uint32_t srcPtr = cpu.pop32();
            uint32_t fmtPtr = cpu.pop32();
            execX2Dec(mem, fmt, fmtPtr, srcPtr, dstPtr);
            return true;
        }
        case 0x0D: { // FNEG (ext80 sign flip, never signals)
            uint32_t dstPtr = cpu.pop32();
            uint8_t b0 = mem.read8(dstPtr);
            mem.write8(dstPtr, static_cast<uint8_t>(b0 ^ 0x80u));
            return true;
        }
        case 0x0F: { // FABS (ext80 clear sign, never signals)
            uint32_t dstPtr = cpu.pop32();
            uint8_t b0 = mem.read8(dstPtr);
            mem.write8(dstPtr, static_cast<uint8_t>(b0 & 0x7Fu));
            return true;
        }
        case 0x11: { // FCPYSGN (copy sign bit of src into dst)
            uint32_t dstPtr = cpu.pop32();
            uint32_t srcPtr = cpu.pop32();
            uint8_t sb0 = mem.read8(srcPtr);
            uint8_t db0 = mem.read8(dstPtr);
            mem.write8(dstPtr, static_cast<uint8_t>((db0 & 0x7Fu) | (sb0 & 0x80u)));
            return true;
        }
        case 0x13: { // FNEXT (both dst and src in format fmt; step dst toward src)
            uint32_t dstPtr = cpu.pop32();
            uint32_t srcPtr = cpu.pop32();
            if (fmt == FFEXT) {
                Ext80 x = readExt80(mem, dstPtr);
                Ext80 y = readExt80(mem, srcPtr);
                Ext80 res = nextAfterExt80(x, y);
                writeExt80(mem, dstPtr, res);
                if (!ext80IsNaN(x) && !ext80IsNaN(y) && ext80ToLongDouble(x) != ext80ToLongDouble(y)) {
                    if (!ext80IsInf(x) && ext80IsInf(res)) {
                        raiseException(EXC_OVERFLOW | EXC_INEXACT);
                    } else if ((res.signExp & 0x7FFFu) == 0u) {
                        raiseException(EXC_UNDERFLOW | EXC_INEXACT);
                    }
                }
            } else if (fmt == FFDBL) {
                uint64_t bx = readU64BE(mem, dstPtr);
                uint64_t by = readU64BE(mem, srcPtr);
                double dx = 0.0, dy = 0.0;
                std::memcpy(&dx, &bx, sizeof(dx));
                std::memcpy(&dy, &by, sizeof(dy));
                double res = std::nextafter(dx, dy);
                uint64_t br = 0;
                std::memcpy(&br, &res, sizeof(br));
                writeU64BE(mem, dstPtr, br);
                if (!std::isnan(dx) && !std::isnan(dy) && dx != dy) {
                    if (!std::isinf(dx) && std::isinf(res)) raiseException(EXC_OVERFLOW | EXC_INEXACT);
                    else if (((br >> 52) & 0x7FFu) == 0u) raiseException(EXC_UNDERFLOW | EXC_INEXACT);
                }
            } else if (fmt == FFSGL) {
                uint32_t bx = mem.read32(dstPtr);
                uint32_t by = mem.read32(srcPtr);
                float fx = 0.0f, fy = 0.0f;
                std::memcpy(&fx, &bx, sizeof(fx));
                std::memcpy(&fy, &by, sizeof(fy));
                float res = std::nextafterf(fx, fy);
                uint32_t br = 0;
                std::memcpy(&br, &res, sizeof(br));
                mem.write32(dstPtr, br);
                if (!std::isnan(fx) && !std::isnan(fy) && fx != fy) {
                    if (!std::isinf(fx) && std::isinf(res)) raiseException(EXC_OVERFLOW | EXC_INEXACT);
                    else if (((br >> 23) & 0xFFu) == 0u) raiseException(EXC_UNDERFLOW | EXC_INEXACT);
                }
            }
            return true;
        }
        case 0x15: { // FSETXCP: src points to 16-bit exception bitmask
            uint32_t srcPtr = cpu.pop32();
            uint16_t mask = mem.read16(srcPtr);
            // Support either low-byte mask (standard SANE) or high-byte mask
            uint16_t bits = (mask & 0x1Fu) ? (mask & 0x1Fu) : ((mask >> 8) & 0x1Fu);
            raiseException(bits);
            return true;
        }
        case 0x17: { // FPROCENTRY: save env to *dstPtr, reset env to 0
            uint32_t dstPtr = cpu.pop32();
            mem.write16(dstPtr, env_);
            env_ = 0;
            return true;
        }
        case 0x19: { // FPROCEXIT: restore env from *srcPtr, preserving current accrued exceptions
            uint32_t srcPtr = cpu.pop32();
            uint16_t curExc = env_ & 0x1F00u;
            env_ = static_cast<uint16_t>(mem.read16(srcPtr) | curExc);
            return true;
        }
        case 0x1B: { // FTESTXCP: test exception bits at *dstPtr, write boolean result to *dstPtr
            uint32_t dstPtr = cpu.pop32();
            uint16_t mask = mem.read16(dstPtr);
            uint16_t bits = (mask & 0x1Fu) ? (mask & 0x1Fu) : ((mask >> 8) & 0x1Fu);
            bool any = (((env_ >> 8) & bits) != 0);
            // High byte holds Pascal Boolean (byte 0 on big-endian 68k); word is also nonzero when true
            mem.write16(dstPtr, any ? 0x0100u : 0x0000u);
            return true;
        }
        default:
            return false;
    }
}

bool SaneFP::handleElems68K(M68kCPU& cpu, Memory& mem) {
    uint16_t opword = cpu.pop16();
    // Note: Elems68K sets bit 15 (0x8000) for 2-arg ops (e.g. FXPWRY = 0x8012)
    // and bits 15..14 (0xC000) for 3-arg ops (FCOMPOUND = 0xC014, FANNUITY = 0xC016).
    uint16_t op = opword & 0x003Fu;

    switch (op) {
        case 0x00: { // FLNX: ln(dst)
            uint32_t dstPtr = cpu.pop32();
            long double x = ext80ToLongDouble(readExt80(mem, dstPtr));
            if (x == 0.0L) raiseException(EXC_DIVBYZERO);
            else if (x < 0.0L) raiseException(EXC_INVALID);
            writeExt80(mem, dstPtr, longDoubleToExt80(std::logl(x)));
            return true;
        }
        case 0x02: { // FLOG2X: log2(dst)
            uint32_t dstPtr = cpu.pop32();
            long double x = ext80ToLongDouble(readExt80(mem, dstPtr));
            if (x == 0.0L) raiseException(EXC_DIVBYZERO);
            else if (x < 0.0L) raiseException(EXC_INVALID);
            writeExt80(mem, dstPtr, longDoubleToExt80(std::log2l(x)));
            return true;
        }
        case 0x04: { // FLN1X: ln(1 + dst)
            uint32_t dstPtr = cpu.pop32();
            long double x = ext80ToLongDouble(readExt80(mem, dstPtr));
            if (x == -1.0L) raiseException(EXC_DIVBYZERO);
            else if (x < -1.0L) raiseException(EXC_INVALID);
            writeExt80(mem, dstPtr, longDoubleToExt80(std::log1pl(x)));
            return true;
        }
        case 0x06: { // FLOG21X: log2(1 + dst)
            uint32_t dstPtr = cpu.pop32();
            long double x = ext80ToLongDouble(readExt80(mem, dstPtr));
            if (x == -1.0L) raiseException(EXC_DIVBYZERO);
            else if (x < -1.0L) raiseException(EXC_INVALID);
            long double res = (x >= 0.5L) ? std::log2l(1.0L + x) : (std::log1pl(x) / kLn2);
            writeExt80(mem, dstPtr, longDoubleToExt80(res));
            return true;
        }
        case 0x08: { // FEXPX: exp(dst)
            uint32_t dstPtr = cpu.pop32();
            long double x = ext80ToLongDouble(readExt80(mem, dstPtr));
            long double res = std::expl(x);
            if (std::isfinite(x) && std::isinf(res)) raiseException(EXC_OVERFLOW | EXC_INEXACT);
            writeExt80(mem, dstPtr, longDoubleToExt80(res));
            return true;
        }
        case 0x0A: { // FEXP2X: 2^dst
            uint32_t dstPtr = cpu.pop32();
            long double x = ext80ToLongDouble(readExt80(mem, dstPtr));
            long double res = std::exp2l(x);
            if (std::isfinite(x) && std::isinf(res)) raiseException(EXC_OVERFLOW | EXC_INEXACT);
            writeExt80(mem, dstPtr, longDoubleToExt80(res));
            return true;
        }
        case 0x0C: { // FEXP1X: exp(dst) - 1
            uint32_t dstPtr = cpu.pop32();
            long double x = ext80ToLongDouble(readExt80(mem, dstPtr));
            long double res = std::expm1l(x);
            if (std::isfinite(x) && std::isinf(res)) raiseException(EXC_OVERFLOW | EXC_INEXACT);
            writeExt80(mem, dstPtr, longDoubleToExt80(res));
            return true;
        }
        case 0x0E: { // FEXP21X: 2^dst - 1
            uint32_t dstPtr = cpu.pop32();
            long double x = ext80ToLongDouble(readExt80(mem, dstPtr));
            long double res = (x >= 1.0L) ? (std::exp2l(x) - 1.0L) : std::expm1l(x * kLn2);
            if (std::isfinite(x) && std::isinf(res)) raiseException(EXC_OVERFLOW | EXC_INEXACT);
            writeExt80(mem, dstPtr, longDoubleToExt80(res));
            return true;
        }
        case 0x10: { // FXPWRI: dst (ext80) = dst ^ (*src int16)
            uint32_t dstPtr = cpu.pop32();
            uint32_t srcPtr = cpu.pop32();
            long double x = ext80ToLongDouble(readExt80(mem, dstPtr));
            int16_t n = static_cast<int16_t>(mem.read16(srcPtr));
            long double res = 1.0L;
            if (n == 0) {
                res = 1.0L; // Per SANE spec, x^0 == 1 even for 0, Inf, NaN
            } else {
                uint32_t un = (n < 0) ? static_cast<uint32_t>(-static_cast<int32_t>(n))
                                      : static_cast<uint32_t>(n);
                long double base = x;
                while (un > 0) {
                    if (un & 1u) res *= base;
                    base *= base;
                    un >>= 1;
                }
                if (n < 0) {
                    if (res == 0.0L) raiseException(EXC_DIVBYZERO);
                    res = 1.0L / res;
                }
            }
            writeExt80(mem, dstPtr, longDoubleToExt80(res));
            return true;
        }
        case 0x12: { // FXPWRY: dst (ext80) = dst ^ src (ext80)
            uint32_t dstPtr = cpu.pop32();
            uint32_t srcPtr = cpu.pop32();
            long double x = ext80ToLongDouble(readExt80(mem, dstPtr));
            long double y = ext80ToLongDouble(readExt80(mem, srcPtr));
            long double res = std::powl(x, y);
            writeExt80(mem, dstPtr, longDoubleToExt80(res));
            return true;
        }
        case 0x14: { // FCOMPOUND: dst = (1 + r)^n  (stack: PEA r, PEA n, PEA dst)
            uint32_t dstPtr = cpu.pop32();
            uint32_t nPtr   = cpu.pop32();
            uint32_t rPtr   = cpu.pop32();
            long double r = ext80ToLongDouble(readExt80(mem, rPtr));
            long double n = ext80ToLongDouble(readExt80(mem, nPtr));
            long double res = 1.0L;
            if (std::isnan(r) || std::isnan(n)) {
                res = std::numeric_limits<long double>::quiet_NaN();
            } else if (r < -1.0L) {
                raiseException(EXC_INVALID);
                res = std::numeric_limits<long double>::quiet_NaN();
            } else if (n == 0.0L || r == 0.0L) {
                res = 1.0L;
            } else if (r == -1.0L) {
                if (n < 0.0L) raiseException(EXC_DIVBYZERO);
                res = (n > 0.0L) ? 0.0L : std::numeric_limits<long double>::infinity();
            } else {
                res = std::expl(n * std::log1pl(r));
            }
            writeExt80(mem, dstPtr, longDoubleToExt80(res));
            return true;
        }
        case 0x16: { // FANNUITY: dst = (1 - (1 + r)^(-n)) / r  (stack: PEA r, PEA n, PEA dst)
            uint32_t dstPtr = cpu.pop32();
            uint32_t nPtr   = cpu.pop32();
            uint32_t rPtr   = cpu.pop32();
            long double r = ext80ToLongDouble(readExt80(mem, rPtr));
            long double n = ext80ToLongDouble(readExt80(mem, nPtr));
            long double res = 0.0L;
            if (std::isnan(r) || std::isnan(n)) {
                res = std::numeric_limits<long double>::quiet_NaN();
            } else if (r < -1.0L) {
                raiseException(EXC_INVALID);
                res = std::numeric_limits<long double>::quiet_NaN();
            } else if (n == 0.0L) {
                res = 0.0L;
            } else if (r == 0.0L) {
                res = n;
            } else if (r == -1.0L) {
                if (n > 0.0L) {
                    raiseException(EXC_DIVBYZERO);
                    res = std::numeric_limits<long double>::infinity();
                } else {
                    res = -1.0L;
                }
            } else if (std::isinf(r)) {
                res = (n < 0.0L) ? -std::numeric_limits<long double>::infinity() : 0.0L;
            } else {
                res = -std::expm1l(-n * std::log1pl(r)) / r;
            }
            writeExt80(mem, dstPtr, longDoubleToExt80(res));
            return true;
        }
        case 0x18: { // FSINX: sin(dst)
            uint32_t dstPtr = cpu.pop32();
            long double x = ext80ToLongDouble(readExt80(mem, dstPtr));
            if (std::isinf(x)) raiseException(EXC_INVALID);
            writeExt80(mem, dstPtr, longDoubleToExt80(std::sinl(x)));
            return true;
        }
        case 0x1A: { // FCOSX: cos(dst)
            uint32_t dstPtr = cpu.pop32();
            long double x = ext80ToLongDouble(readExt80(mem, dstPtr));
            if (std::isinf(x)) raiseException(EXC_INVALID);
            writeExt80(mem, dstPtr, longDoubleToExt80(std::cosl(x)));
            return true;
        }
        case 0x1C: { // FTANX: tan(dst)
            uint32_t dstPtr = cpu.pop32();
            long double x = ext80ToLongDouble(readExt80(mem, dstPtr));
            if (std::isinf(x)) raiseException(EXC_INVALID);
            writeExt80(mem, dstPtr, longDoubleToExt80(std::tanl(x)));
            return true;
        }
        case 0x1E: { // FATANX: atan(dst)
            uint32_t dstPtr = cpu.pop32();
            long double x = ext80ToLongDouble(readExt80(mem, dstPtr));
            writeExt80(mem, dstPtr, longDoubleToExt80(std::atanl(x)));
            return true;
        }
        case 0x20: { // FRANDX: Apple SANE Park-Miller PRNG: x = (16807 * x) mod (2^31 - 1)
            uint32_t dstPtr = cpu.pop32();
            long double x = ext80ToLongDouble(readExt80(mem, dstPtr));
            int64_t seed = static_cast<int64_t>(roundToNearestEven(x));
            constexpr int64_t kMod = 2147483647LL; // 2^31 - 1
            seed %= kMod;
            if (seed <= 0) seed += kMod;
            int64_t next = (16807LL * seed) % kMod;
            if (next <= 0) next += kMod;
            writeExt80(mem, dstPtr, longDoubleToExt80(static_cast<long double>(next)));
            return true;
        }
        default:
            return false;
    }
}

namespace fixmath {
namespace {
constexpr int32_t kMax = 0x7FFFFFFF;
constexpr int32_t kMin = static_cast<int32_t>(0x80000000u);
uint64_t mag(int64_t v) { return v < 0 ? static_cast<uint64_t>(-(v + 1)) + 1u : static_cast<uint64_t>(v); }
int32_t signedSat(bool neg, uint64_t m) {
    if (neg) return m >= 0x80000000ull ? kMin : -static_cast<int32_t>(m);
    return m > 0x7FFFFFFFull ? kMax : static_cast<int32_t>(m);
}
int32_t mulShift(int32_t a, int32_t b, int shift) {
    uint64_t m = mag(a) * mag(b);
    m = (m + (1ull << (shift - 1))) >> shift;
    return signedSat((a < 0) != (b < 0) && m != 0, m);
}
int32_t divShift(int32_t a, int32_t b, int shift) {
    if (b == 0) return a < 0 ? kMin : kMax;
    uint64_t mb = mag(b);
    uint64_t m = ((mag(a) << shift) + mb / 2) / mb;
    return signedSat((a < 0) != (b < 0) && m != 0, m);
}
int32_t roundShift(int32_t x, int shift) {
    uint64_t m = (mag(x) + (1ull << (shift - 1))) >> shift;
    return signedSat(x < 0 && m != 0, m);
}
uint64_t isqrt64(uint64_t v) {
    uint64_t r = std::min<uint64_t>(0xFFFFFFFFull, static_cast<uint64_t>(std::sqrt(static_cast<long double>(v))));
    while (r > 0 && r * r > v) --r;
    while (r < 0xFFFFFFFFull && (r + 1) * (r + 1) <= v) ++r;
    return r;
}
int32_t roundLD(long double v) {
    if (std::isnan(v)) return kMin;
    long double r = (v < 0) ? -std::floor(-v + 0.5L) : std::floor(v + 0.5L);
    if (r >= 2147483647.0L) return kMax;
    if (r <= -2147483648.0L) return kMin;
    return static_cast<int32_t>(r);
}
} // namespace

int64_t wideToInt64(const Wide& w) {
    return static_cast<int64_t>((static_cast<uint64_t>(static_cast<uint32_t>(w.hi)) << 32) | w.lo);
}
Wide int64ToWide(int64_t v) {
    Wide w;
    w.hi = static_cast<int32_t>(static_cast<uint64_t>(v) >> 32);
    w.lo = static_cast<uint32_t>(static_cast<uint64_t>(v) & 0xFFFFFFFFull);
    return w;
}
int32_t saturate32(int64_t v) { return v > kMax ? kMax : (v < kMin ? kMin : static_cast<int32_t>(v)); }
int32_t fixMul(int32_t a, int32_t b) { return mulShift(a, b, 16); }
int32_t fixDiv(int32_t a, int32_t b) { return divShift(a, b, 16); }
int32_t fixRatio(int16_t numer, int16_t denom) { return divShift(numer, denom, 16); }
int16_t fixRound(int32_t x) { return static_cast<int16_t>((static_cast<int64_t>(x) + 0x8000) >> 16); }
int32_t long2Fix(int32_t x) { return x > 32767 ? kMax : (x < -32768 ? kMin : static_cast<int32_t>(static_cast<uint32_t>(x) << 16)); }
int32_t fix2Long(int32_t x) { return roundShift(x, 16); }
int32_t fix2Frac(int32_t x) { return saturate32(static_cast<int64_t>(x) * 16384); }
int32_t frac2Fix(int32_t x) { return roundShift(x, 14); }
int32_t fracMul(int32_t a, int32_t b) { return mulShift(a, b, 30); }
int32_t fracDiv(int32_t a, int32_t b) { return divShift(a, b, 30); }
int32_t fracSqrt(int32_t x) {
    uint64_t v = static_cast<uint64_t>(static_cast<uint32_t>(x)) << 30; // x is an unsigned 2.30 value in [0, 4)
    uint64_t r = isqrt64(v);
    if (v - r * r > r) ++r; // round to nearest
    return r > 0x7FFFFFFFull ? kMax : static_cast<int32_t>(r);
}
int32_t fracSin(int32_t fixedRadians) { return roundLD(std::sin(fixedRadians / 65536.0L) * 1073741824.0L); }
int32_t fracCos(int32_t fixedRadians) { return roundLD(std::cos(fixedRadians / 65536.0L) * 1073741824.0L); }
int32_t fixATan2(int32_t x, int32_t y) {
    if (x == 0 && y == 0) return 0;
    return roundLD(std::atan2(static_cast<long double>(y), static_cast<long double>(x)) * 65536.0L);
}
long double fix2X(int32_t x) { return x / 65536.0L; }
long double frac2X(int32_t x) { return x / 1073741824.0L; }
int32_t x2Fix(long double x) { return roundLD(x * 65536.0L); }
int32_t x2Frac(long double x) { return roundLD(x * 1073741824.0L); }
void wideAdd(Wide& target, const Wide& source) {
    target = int64ToWide(static_cast<int64_t>(static_cast<uint64_t>(wideToInt64(target)) + static_cast<uint64_t>(wideToInt64(source))));
}
void wideSubtract(Wide& target, const Wide& source) {
    target = int64ToWide(static_cast<int64_t>(static_cast<uint64_t>(wideToInt64(target)) - static_cast<uint64_t>(wideToInt64(source))));
}
void wideNegate(Wide& target) { target = int64ToWide(static_cast<int64_t>(0ull - static_cast<uint64_t>(wideToInt64(target)))); }
int16_t wideCompare(const Wide& a, const Wide& b) {
    int64_t x = wideToInt64(a), y = wideToInt64(b);
    return static_cast<int16_t>(x < y ? -1 : (x > y ? 1 : 0));
}
Wide wideMultiply(int32_t a, int32_t b) { return int64ToWide(static_cast<int64_t>(a) * static_cast<int64_t>(b)); }
int32_t wideDivide(const Wide& dividend, int32_t divisor, int32_t* remainder) {
    int64_t n = wideToInt64(dividend);
    if (divisor == 0 || (n == INT64_MIN && divisor == -1)) {
        if (remainder) *remainder = kMin;
        return n < 0 ? kMin : kMax; // overflow
    }
    int64_t q = n / divisor;
    if (q > kMax || q < kMin) {
        if (remainder) *remainder = kMin;
        return q < 0 ? kMin : kMax;
    }
    if (remainder) *remainder = static_cast<int32_t>(n % divisor);
    return static_cast<int32_t>(q);
}
Wide wideWideDivide(const Wide& dividend, int32_t divisor, int32_t* remainder) {
    int64_t n = wideToInt64(dividend);
    if (divisor == 0 || (n == INT64_MIN && divisor == -1)) {
        if (remainder) *remainder = kMin;
        return int64ToWide(n < 0 ? INT64_MIN : INT64_MAX);
    }
    if (remainder) *remainder = static_cast<int32_t>(n % divisor);
    return int64ToWide(n / divisor);
}
void wideShift(Wide& target, int32_t shift) { // arithmetic shift, rounding on right shifts (shift > 0)
    int64_t v = wideToInt64(target);
    if (shift > 0) {
        if (shift >= 64) v = 0;
        else {
            int64_t half = static_cast<int64_t>(1ull << (shift - 1));
            v = (v >= INT64_MAX - half) ? (v >> shift) : ((v + half) >> shift);
        }
    } else if (shift < 0) {
        v = (shift <= -64) ? 0 : static_cast<int64_t>(static_cast<uint64_t>(v) << (-shift));
    }
    target = int64ToWide(v);
}
void wideBitShift(Wide& target, int32_t shift) { // plain shift: right (shift > 0) is arithmetic, no rounding
    int64_t v = wideToInt64(target);
    if (shift > 0) v = (shift >= 64) ? (v < 0 ? -1 : 0) : (v >> shift);
    else if (shift < 0) v = (shift <= -64) ? 0 : static_cast<int64_t>(static_cast<uint64_t>(v) << (-shift));
    target = int64ToWide(v);
}
uint32_t wideSquareRoot(const Wide& source) {
    uint64_t v = static_cast<uint64_t>(wideToInt64(source)); // treated as unsigned
    uint64_t r = isqrt64(v);
    if (v - r * r > r) ++r;
    return r > 0xFFFFFFFFull ? 0xFFFFFFFFu : static_cast<uint32_t>(r);
}
} // namespace fixmath

} // namespace mac
