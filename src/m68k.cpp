#include "m68k.h"
#include <cstdio>
#include <sstream>
#include <iomanip>

namespace mac {

static inline uint32_t maskForSize(int size) {
    if (size == 1) return 0xFFu;
    if (size == 2) return 0xFFFFu;
    return 0xFFFFFFFFu;
}

static inline uint32_t signBitForSize(int size) {
    if (size == 1) return 0x80u;
    if (size == 2) return 0x8000u;
    return 0x80000000u;
}

static inline int32_t signExtend(uint32_t val, int size) {
    if (size == 1) return static_cast<int8_t>(val & 0xFF);
    if (size == 2) return static_cast<int16_t>(val & 0xFFFF);
    return static_cast<int32_t>(val);
}

static inline int decodeSize2(uint8_t bits) {
    switch (bits & 3) {
        case 0: return 1;
        case 1: return 2;
        case 2: return 4;
        default: return 0;
    }
}

M68kCPU::M68kCPU(Memory& mem) : mem_(mem) {
    reset();
}

void M68kCPU::reset() {
    for (int i = 0; i < 8; ++i) { d[i] = 0; a[i] = 0; }
    a[7] = STACK_TOP;
    ssp = STACK_TOP;
    usp = STACK_TOP;
    a[5] = A5_DEFAULT;
    pc = 0;
    sr = 0x2000;
    halted = true;
    totalInstructions = 0;
    totalCycles = 0;
    zeroOpRun_ = 0;
    tracePos = 0;
    for (auto& e : traceBuf) e = TraceEntry{};
    lastError.clear();
}

std::string M68kCPU::formatRecentTrace(int maxEntries) const {
    int count = std::min<int>(maxEntries, static_cast<int>(std::min<uint64_t>(totalInstructions, 16)));
    std::string out;
    for (int i = count; i > 0; --i) {
        const auto& e = traceBuf[(tracePos - static_cast<uint32_t>(i)) & 15u];
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%s$%06X:%04X", out.empty() ? "" : " -> ", e.pc, e.op);
        out += buf;
    }
    return out;
}

void M68kCPU::push16(uint16_t val) {
    a[7] -= 2;
    mem_.write16(a[7], val);
}

void M68kCPU::push32(uint32_t val) {
    a[7] -= 4;
    mem_.write32(a[7], val);
}

uint16_t M68kCPU::pop16() {
    uint16_t v = mem_.read16(a[7]);
    a[7] += 2;
    return v;
}

uint32_t M68kCPU::pop32() {
    uint32_t v = mem_.read32(a[7]);
    a[7] += 4;
    return v;
}

uint16_t M68kCPU::fetch16() {
    uint16_t v = mem_.read16(pc);
    pc = (pc + 2) & 0x00FFFFFFu;
    return v;
}

uint32_t M68kCPU::fetch32() {
    uint32_t v = mem_.read32(pc);
    pc = (pc + 4) & 0x00FFFFFFu;
    return v;
}

void M68kCPU::setNZ(uint32_t val, int size) {
    uint32_t m = maskForSize(size);
    uint32_t sb = signBitForSize(size);
    val &= m;
    setFlag(sr::Z, val == 0);
    setFlag(sr::N, (val & sb) != 0);
}

bool M68kCPU::evalCond(uint8_t cc) const {
    switch (cc & 0xF) {
        case 0x0: return true;                              // T
        case 0x1: return false;                             // F
        case 0x2: return !flagC() && !flagZ();              // HI
        case 0x3: return flagC() || flagZ();                // LS
        case 0x4: return !flagC();                          // CC / HS
        case 0x5: return flagC();                           // CS / LO
        case 0x6: return !flagZ();                          // NE
        case 0x7: return flagZ();                           // EQ
        case 0x8: return !flagV();                          // VC
        case 0x9: return flagV();                           // VS
        case 0xA: return !flagN();                          // PL
        case 0xB: return flagN();                           // MI
        case 0xC: return flagN() == flagV();                // GE
        case 0xD: return flagN() != flagV();                // LT
        case 0xE: return !flagZ() && (flagN() == flagV());  // GT
        case 0xF: return flagZ() || (flagN() != flagV());   // LE
    }
    return false;
}

uint32_t M68kCPU::calcEffectiveAddr(uint8_t mode, uint8_t reg) {
    switch (mode) {
        case 2: return a[reg];
        case 5: {
            int16_t disp = static_cast<int16_t>(fetch16());
            return a[reg] + static_cast<int32_t>(disp);
        }
        case 6: {
            uint16_t ext = fetch16();
            uint8_t xreg = (ext >> 12) & 7;
            bool isA = (ext & 0x8000) != 0;
            bool isLong = (ext & 0x0800) != 0;
            int scale = (ext >> 9) & 3;
            uint32_t xval = isA ? a[xreg] : d[xreg];
            int32_t idx = (isLong ? static_cast<int32_t>(xval) : static_cast<int16_t>(xval & 0xFFFF)) << scale;
            if ((ext & 0x0100) == 0) {
                // 68000/68020 Brief Extension Word
                int8_t disp = static_cast<int8_t>(ext & 0xFF);
                return a[reg] + static_cast<int32_t>(disp) + idx;
            }
            // 68020 Full Extension Word (base displacement + optional memory indirect + outer displacement)
            bool bs = (ext & 0x0080) != 0;
            bool is = (ext & 0x0040) != 0;
            int bdSize = (ext >> 4) & 3;
            int iis = ext & 7;
            int32_t bd = 0;
            if (bdSize == 2) bd = static_cast<int16_t>(fetch16());
            else if (bdSize == 3) bd = static_cast<int32_t>(fetch32());
            int32_t od = 0;
            if ((iis & 3) == 2) od = static_cast<int16_t>(fetch16());
            else if ((iis & 3) == 3) od = static_cast<int32_t>(fetch32());
            uint32_t base = bs ? 0u : a[reg];
            int32_t indexVal = is ? 0 : idx;
            if (iis == 0) {
                return base + static_cast<uint32_t>(bd) + static_cast<uint32_t>(indexVal);
            } else if (iis <= 3) {
                // Pre-indexed memory indirect: ([bd, An, Xn], od)
                uint32_t ptr = mem_.read32(base + static_cast<uint32_t>(bd) + static_cast<uint32_t>(indexVal));
                return ptr + static_cast<uint32_t>(od);
            } else {
                // Post-indexed memory indirect: ([bd, An], Xn, od)
                uint32_t ptr = mem_.read32(base + static_cast<uint32_t>(bd));
                return ptr + static_cast<uint32_t>(indexVal) + static_cast<uint32_t>(od);
            }
        }
        case 7: {
            switch (reg) {
                case 0: return static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(fetch16())));
                case 1: return fetch32();
                case 2: {
                    uint32_t base = pc;
                    int16_t disp = static_cast<int16_t>(fetch16());
                    return base + static_cast<int32_t>(disp);
                }
                case 3: {
                    uint32_t basePC = pc;
                    uint16_t ext = fetch16();
                    uint8_t xreg = (ext >> 12) & 7;
                    bool isA = (ext & 0x8000) != 0;
                    bool isLong = (ext & 0x0800) != 0;
                    int scale = (ext >> 9) & 3;
                    uint32_t xval = isA ? a[xreg] : d[xreg];
                    int32_t idx = (isLong ? static_cast<int32_t>(xval) : static_cast<int16_t>(xval & 0xFFFF)) << scale;
                    if ((ext & 0x0100) == 0) {
                        int8_t disp = static_cast<int8_t>(ext & 0xFF);
                        return basePC + static_cast<int32_t>(disp) + idx;
                    }
                    bool bs = (ext & 0x0080) != 0;
                    bool is = (ext & 0x0040) != 0;
                    int bdSize = (ext >> 4) & 3;
                    int iis = ext & 7;
                    int32_t bd = 0;
                    if (bdSize == 2) bd = static_cast<int16_t>(fetch16());
                    else if (bdSize == 3) bd = static_cast<int32_t>(fetch32());
                    int32_t od = 0;
                    if ((iis & 3) == 2) od = static_cast<int16_t>(fetch16());
                    else if ((iis & 3) == 3) od = static_cast<int32_t>(fetch32());
                    uint32_t base = bs ? 0u : basePC;
                    int32_t indexVal = is ? 0 : idx;
                    if (iis == 0) {
                        return base + static_cast<uint32_t>(bd) + static_cast<uint32_t>(indexVal);
                    } else if (iis <= 3) {
                        uint32_t ptr = mem_.read32(base + static_cast<uint32_t>(bd) + static_cast<uint32_t>(indexVal));
                        return ptr + static_cast<uint32_t>(od);
                    } else {
                        uint32_t ptr = mem_.read32(base + static_cast<uint32_t>(bd));
                        return ptr + static_cast<uint32_t>(indexVal) + static_cast<uint32_t>(od);
                    }
                }
            }
            break;
        }
    }
    return 0;
}

M68kCPU::EA M68kCPU::decodeEA(uint8_t mode, uint8_t reg, int size) {
    EA ea;
    switch (mode) {
        case 0:
            ea.isRegD = true;
            ea.reg = reg;
            break;
        case 1:
            ea.isRegA = true;
            ea.reg = reg;
            break;
        case 2:
            ea.addr = a[reg];
            break;
        case 3: {
            ea.addr = a[reg];
            uint32_t inc = (size == 1 && reg == 7) ? 2u : static_cast<uint32_t>(size);
            a[reg] += inc;
            break;
        }
        case 4: {
            uint32_t dec = (size == 1 && reg == 7) ? 2u : static_cast<uint32_t>(size);
            a[reg] -= dec;
            ea.addr = a[reg];
            break;
        }
        case 5:
        case 6:
            ea.addr = calcEffectiveAddr(mode, reg);
            break;
        case 7:
            if (reg == 4) {
                ea.isImm = true;
                if (size == 1) ea.immVal = fetch16() & 0xFFu;
                else if (size == 2) ea.immVal = fetch16();
                else ea.immVal = fetch32();
            } else {
                ea.addr = calcEffectiveAddr(mode, reg);
            }
            break;
    }
    return ea;
}

uint32_t M68kCPU::readEA(const EA& ea, int size) {
    if (ea.isRegD) return d[ea.reg] & maskForSize(size);
    if (ea.isRegA) return a[ea.reg] & maskForSize(size);
    if (ea.isImm)  return ea.immVal & maskForSize(size);
    if (size == 1) return mem_.read8(ea.addr);
    if (size == 2) return mem_.read16(ea.addr);
    return mem_.read32(ea.addr);
}

void M68kCPU::writeEA(const EA& ea, int size, uint32_t val) {
    if (ea.isRegD) {
        uint32_t m = maskForSize(size);
        d[ea.reg] = (d[ea.reg] & ~m) | (val & m);
        return;
    }
    if (ea.isRegA) {
        if (size == 2) a[ea.reg] = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(val & 0xFFFF)));
        else a[ea.reg] = val;
        return;
    }
    if (ea.isImm) return;
    if (size == 1) mem_.write8(ea.addr, static_cast<uint8_t>(val & 0xFF));
    else if (size == 2) mem_.write16(ea.addr, static_cast<uint16_t>(val & 0xFFFF));
    else mem_.write32(ea.addr, val);
}

uint32_t M68kCPU::doAdd(uint32_t dst, uint32_t src, int size, bool withX) {
    uint32_t m = maskForSize(size);
    uint32_t sb = signBitForSize(size);
    uint64_t a64 = dst & m;
    uint64_t b64 = src & m;
    uint64_t cin = (withX && flagX()) ? 1u : 0u;
    uint64_t res64 = a64 + b64 + cin;
    uint32_t res = static_cast<uint32_t>(res64 & m);

    bool carry = (res64 > m);
    bool ovf = (((~(a64 ^ b64)) & (a64 ^ res)) & sb) != 0;
    setFlag(sr::C, carry);
    setFlag(sr::X, carry);
    setFlag(sr::V, ovf);
    setFlag(sr::N, (res & sb) != 0);
    if (withX) {
        if (res != 0) setFlag(sr::Z, false);
    } else {
        setFlag(sr::Z, res == 0);
    }
    return res;
}

uint32_t M68kCPU::doSub(uint32_t dst, uint32_t src, int size, bool withX, bool setX) {
    uint32_t m = maskForSize(size);
    uint32_t sb = signBitForSize(size);
    uint64_t a64 = dst & m;
    uint64_t b64 = src & m;
    uint64_t bin = (withX && flagX()) ? 1u : 0u;
    uint64_t res64 = a64 - b64 - bin;
    uint32_t res = static_cast<uint32_t>(res64 & m);

    bool borrow = (a64 < b64 + bin);
    bool ovf = (((a64 ^ b64) & (a64 ^ res)) & sb) != 0;
    setFlag(sr::C, borrow);
    if (setX) setFlag(sr::X, borrow);
    setFlag(sr::V, ovf);
    setFlag(sr::N, (res & sb) != 0);
    if (withX) {
        if (res != 0) setFlag(sr::Z, false);
    } else {
        setFlag(sr::Z, res == 0);
    }
    return res;
}

int M68kCPU::step() {
    if (halted) return 0;

    uint32_t opPC = pc;
    if (opPC < 0x100 || opPC >= RAM_SIZE + ROM_SIZE || (opPC & 1u) != 0) {
        char buf[96];
        std::snprintf(buf, sizeof(buf), "Invalid PC $%06X (bus/address fault)", opPC);
        lastError = buf;
        halted = true;
        return 0;
    }

    uint16_t op = fetch16();
    traceBuf[tracePos++ & 15u] = {opPC, op};
    if (op == 0x0000) {
        if (++zeroOpRun_ >= 32) {
            char buf[96];
            std::snprintf(buf, sizeof(buf), "Runaway zero-memory execution at PC $%06X", opPC);
            lastError = buf;
            halted = true;
            return 0;
        }
    } else {
        zeroOpRun_ = 0;
    }
    totalInstructions++;
    uint8_t group = (op >> 12) & 0xF;

    switch (group) {
        case 0x0: execGroup0(op); break;
        case 0x1: execMove(op, 1); break;
        case 0x2: execMove(op, 4); break;
        case 0x3: execMove(op, 2); break;
        case 0x4: execGroup4(op); break;
        case 0x5: execGroup5(op); break;
        case 0x6: execGroup6(op); break;
        case 0x7: execGroup7(op); break;
        case 0x8: execGroup8(op); break;
        case 0x9: execGroup9(op); break;
        case 0xA: // Macintosh A-Line Toolbox / OS Trap!
            if (trapHandler_) {
                trapHandler_(op, *this);
            } else {
                lastError = "Unhandled A-line trap";
                halted = true;
            }
            break;
        case 0xB: execGroupB(op); break;
        case 0xC: execGroupC(op); break;
        case 0xD: execGroupD(op); break;
        case 0xE: execGroupE(op); break;
        case 0xF: {
            // F-line opcode (68881 FPU / PMMU / non-68000 data) — never route to A-line Toolbox!
            char buf[96];
            std::snprintf(buf, sizeof(buf), "Invalid/F-line opcode $%04X at PC $%06X", op, opPC);
            lastError = buf;
            halted = true;
            break;
        }
    }

    int cycles = 8;
    totalCycles += cycles;
    return cycles;
}

int M68kCPU::run(int maxInstructions) {
    int count = 0;
    while (!halted && count < maxInstructions) {
        step();
        count++;
    }
    return count;
}

void M68kCPU::execMove(uint16_t op, int size) {
    uint8_t srcMode = (op >> 3) & 7;
    uint8_t srcReg  = op & 7;
    uint8_t dstReg  = (op >> 9) & 7;
    uint8_t dstMode = (op >> 6) & 7;

    EA src = decodeEA(srcMode, srcReg, size);
    uint32_t val = readEA(src, size);

    if (dstMode == 1) {
        // MOVEA (does not affect flags; sign-extends word to 32-bit)
        if (size == 2) {
            a[dstReg] = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(val & 0xFFFF)));
        } else {
            a[dstReg] = val;
        }
    } else {
        EA dst = decodeEA(dstMode, dstReg, size);
        writeEA(dst, size, val);
        setNZ(val, size);
        setFlag(sr::V, false);
        setFlag(sr::C, false);
    }
}

void M68kCPU::execGroup0(uint16_t op) {
    uint8_t mode = (op >> 3) & 7;
    uint8_t reg  = op & 7;

    // Dynamic bit ops & MOVEP: bit 8 = 1
    if (op & 0x0100) {
        if (mode == 1) {
            // MOVEP
            uint8_t dreg = (op >> 9) & 7;
            uint8_t opmode = (op >> 6) & 7;
            int16_t disp = static_cast<int16_t>(fetch16());
            uint32_t addr = a[reg] + disp;
            if (opmode == 4) { // word mem -> reg
                uint16_t v = (static_cast<uint16_t>(mem_.read8(addr)) << 8) | mem_.read8(addr + 2);
                d[dreg] = (d[dreg] & 0xFFFF0000u) | v;
            } else if (opmode == 5) { // long mem -> reg
                d[dreg] = (static_cast<uint32_t>(mem_.read8(addr)) << 24) |
                          (static_cast<uint32_t>(mem_.read8(addr + 2)) << 16) |
                          (static_cast<uint32_t>(mem_.read8(addr + 4)) << 8) |
                          mem_.read8(addr + 6);
            } else if (opmode == 6) { // word reg -> mem
                mem_.write8(addr, static_cast<uint8_t>((d[dreg] >> 8) & 0xFF));
                mem_.write8(addr + 2, static_cast<uint8_t>(d[dreg] & 0xFF));
            } else if (opmode == 7) { // long reg -> mem
                mem_.write8(addr, static_cast<uint8_t>((d[dreg] >> 24) & 0xFF));
                mem_.write8(addr + 2, static_cast<uint8_t>((d[dreg] >> 16) & 0xFF));
                mem_.write8(addr + 4, static_cast<uint8_t>((d[dreg] >> 8) & 0xFF));
                mem_.write8(addr + 6, static_cast<uint8_t>(d[dreg] & 0xFF));
            }
            return;
        }
        // Dynamic BTST/BCHG/BCLR/BSET
        uint8_t bitReg = (op >> 9) & 7;
        uint8_t bitOp  = (op >> 6) & 3;
        int sz = (mode == 0) ? 4 : 1;
        uint32_t bitNum = d[bitReg] & ((sz == 4) ? 31u : 7u);
        EA ea = decodeEA(mode, reg, sz);
        uint32_t val = readEA(ea, sz);
        uint32_t mask = 1u << bitNum;
        setFlag(sr::Z, (val & mask) == 0);
        if (bitOp == 1) writeEA(ea, sz, val ^ mask);      // BCHG
        else if (bitOp == 2) writeEA(ea, sz, val & ~mask); // BCLR
        else if (bitOp == 3) writeEA(ea, sz, val | mask);  // BSET
        return;
    }

    // Static BTST/BCHG/BCLR/BSET (0x0800 - 0x08FF)
    if ((op & 0x0F00) == 0x0800) {
        uint8_t bitOp = (op >> 6) & 3;
        uint16_t imm = fetch16();
        int sz = (mode == 0) ? 4 : 1;
        uint32_t bitNum = imm & ((sz == 4) ? 31u : 7u);
        EA ea = decodeEA(mode, reg, sz);
        uint32_t val = readEA(ea, sz);
        uint32_t mask = 1u << bitNum;
        setFlag(sr::Z, (val & mask) == 0);
        if (bitOp == 1) writeEA(ea, sz, val ^ mask);
        else if (bitOp == 2) writeEA(ea, sz, val & ~mask);
        else if (bitOp == 3) writeEA(ea, sz, val | mask);
        return;
    }

    // Immediate ops: ORI, ANDI, SUBI, ADDI, EORI, CMPI — plus 68020 MOVES / CAS / CAS2 / CMP2 / CHK2
    uint8_t subop = (op >> 8) & 0xF;
    int sz = decodeSize2((op >> 6) & 3);

    // 68010/68020 MOVES (0x0E00..0x0EBF)
    if (subop == 0xE && sz != 0) {
        uint16_t ext = fetch16();
        EA ea = decodeEA(mode, reg, sz);
        uint8_t r = (ext >> 12) & 7;
        bool isA = (ext & 0x8000) != 0;
        bool regToMem = (ext & 0x0800) != 0;
        if (regToMem) {
            writeEA(ea, sz, isA ? a[r] : d[r]);
        } else {
            uint32_t v = readEA(ea, sz);
            if (isA) a[r] = (sz == 2) ? static_cast<uint32_t>(signExtend(v, 2)) : v;
            else { uint32_t m = maskForSize(sz); d[r] = (d[r] & ~m) | (v & m); }
        }
        return;
    }

    // 68020 sz == 0 (bits 7..6 == 11): CMP2/CHK2 (subop 0,2,4), CAS (subop A,C,E), CAS2 (0x0CFC, 0x0EFC)
    if (sz == 0) {
        if ((op == 0x0CFC || op == 0x0EFC)) { // CAS2.W / CAS2.L
            int csz = (op == 0x0CFC) ? 2 : 4;
            uint16_t e1 = fetch16();
            uint16_t e2 = fetch16();
            int rn1 = (e1 >> 12) & 7, du1 = (e1 >> 6) & 7, dc1 = e1 & 7;
            int rn2 = (e2 >> 12) & 7, du2 = (e2 >> 6) & 7, dc2 = e2 & 7;
            uint32_t addr1 = (e1 & 0x8000) ? a[rn1] : d[rn1];
            uint32_t addr2 = (e2 & 0x8000) ? a[rn2] : d[rn2];
            uint32_t m = maskForSize(csz);
            uint32_t v1 = (csz == 2) ? mem_.read16(addr1) : mem_.read32(addr1);
            uint32_t v2 = (csz == 2) ? mem_.read16(addr2) : mem_.read32(addr2);
            doSub(v1, d[dc1], csz, false, false);
            if ((v1 & m) == (d[dc1] & m)) {
                doSub(v2, d[dc2], csz, false, false);
                if ((v2 & m) == (d[dc2] & m)) {
                    if (csz == 2) { mem_.write16(addr1, static_cast<uint16_t>(d[du1])); mem_.write16(addr2, static_cast<uint16_t>(d[du2])); }
                    else { mem_.write32(addr1, d[du1]); mem_.write32(addr2, d[du2]); }
                    return;
                }
            }
            d[dc1] = (d[dc1] & ~m) | (v1 & m);
            d[dc2] = (d[dc2] & ~m) | (v2 & m);
            return;
        }
        if (subop == 0xA || subop == 0xC || subop == 0xE) { // CAS.B / CAS.W / CAS.L
            int csz = (subop == 0xA) ? 1 : (subop == 0xC ? 2 : 4);
            uint16_t ext = fetch16();
            int du = (ext >> 6) & 7;
            int dc = ext & 7;
            EA ea = decodeEA(mode, reg, csz);
            uint32_t m = maskForSize(csz);
            uint32_t cur = readEA(ea, csz) & m;
            doSub(cur, d[dc], csz, false, false);
            if (cur == (d[dc] & m)) {
                writeEA(ea, csz, d[du] & m);
            } else {
                d[dc] = (d[dc] & ~m) | cur;
            }
            return;
        }
        if (subop == 0x0 || subop == 0x2 || subop == 0x4) { // CMP2 / CHK2
            int csz = (subop == 0x0) ? 1 : (subop == 0x2 ? 2 : 4);
            uint16_t ext = fetch16();
            uint32_t addr = calcEffectiveAddr(mode, reg);
            int rn = (ext >> 12) & 7;
            bool isA = (ext & 0x8000) != 0;
            uint32_t lo = (csz == 1) ? mem_.read8(addr) : (csz == 2 ? mem_.read16(addr) : mem_.read32(addr));
            uint32_t hi = (csz == 1) ? mem_.read8(addr + 1) : (csz == 2 ? mem_.read16(addr + 2) : mem_.read32(addr + 4));
            uint32_t rv = isA ? a[rn] : d[rn];
            int32_t sv = signExtend(rv, csz), slo = signExtend(lo, csz), shi = signExtend(hi, csz);
            setFlag(sr::Z, sv == slo || sv == shi);
            setFlag(sr::C, sv < slo || sv > shi);
            return;
        }
        return;
    }

    // Special CCR/SR forms
    if (mode == 7 && reg == 4) {
        uint16_t imm = fetch16();
        if (sz == 1) { // CCR
            uint8_t ccr = sr & 0xFF;
            if (subop == 0x0) ccr |= (imm & 0xFF);       // ORI to CCR
            else if (subop == 0x2) ccr &= (imm & 0xFF);  // ANDI to CCR
            else if (subop == 0xA) ccr ^= (imm & 0xFF);  // EORI to CCR
            sr = (sr & 0xFF00) | (ccr & 0x1F);
        } else { // SR
            if (subop == 0x0) sr |= imm;
            else if (subop == 0x2) sr &= imm;
            else if (subop == 0xA) sr ^= imm;
        }
        return;
    }

    uint32_t imm = (sz == 4) ? fetch32() : (fetch16() & maskForSize(sz));
    EA ea = decodeEA(mode, reg, sz);
    uint32_t val = readEA(ea, sz);
    uint32_t res = 0;

    switch (subop) {
        case 0x0: // ORI
            res = (val | imm) & maskForSize(sz);
            writeEA(ea, sz, res);
            setNZ(res, sz); setFlag(sr::V, false); setFlag(sr::C, false);
            break;
        case 0x2: // ANDI
            res = (val & imm) & maskForSize(sz);
            writeEA(ea, sz, res);
            setNZ(res, sz); setFlag(sr::V, false); setFlag(sr::C, false);
            break;
        case 0x4: // SUBI
            res = doSub(val, imm, sz, false);
            writeEA(ea, sz, res);
            break;
        case 0x6: // ADDI
            res = doAdd(val, imm, sz, false);
            writeEA(ea, sz, res);
            break;
        case 0xA: // EORI
            res = (val ^ imm) & maskForSize(sz);
            writeEA(ea, sz, res);
            setNZ(res, sz); setFlag(sr::V, false); setFlag(sr::C, false);
            break;
        case 0xC: // CMPI
            doSub(val, imm, sz, false, false);
            break;
    }
}

void M68kCPU::execGroup4(uint16_t op) {
    uint8_t mode = (op >> 3) & 7;
    uint8_t reg  = op & 7;

    // LEA <ea>, An (control addressing modes only: mode != 0, 1, 3, 4)
    if ((op & 0x01C0) == 0x01C0 && mode != 0 && mode != 1 && mode != 3 && mode != 4) {
        uint8_t areg = (op >> 9) & 7;
        a[areg] = calcEffectiveAddr(mode, reg);
        return;
    }

    // CHK.W <ea>, Dn (0x4180) and 68020 CHK.L <ea>, Dn (0x4100)
    if ((op & 0x01C0) == 0x0180 || (op & 0x01C0) == 0x0100) {
        uint8_t dreg = (op >> 9) & 7;
        int csz = ((op & 0x01C0) == 0x0180) ? 2 : 4;
        EA ea = decodeEA(mode, reg, csz);
        int32_t bound = signExtend(readEA(ea, csz), csz);
        int32_t val = signExtend(d[dreg], csz);
        if (val < 0) setFlag(sr::N, true);
        else if (val > bound) setFlag(sr::N, false);
        return;
    }

    // Single-word fixed opcodes in 0x4E40 - 0x4E7F
    if ((op & 0xFFF0) == 0x4E40) { // TRAP #vector
        return;
    }
    if ((op & 0xFFF8) == 0x4E50) { // LINK An, #disp
        int16_t disp = static_cast<int16_t>(fetch16());
        push32(a[reg]);
        a[reg] = a[7];
        a[7] += static_cast<int32_t>(disp);
        return;
    }
    if ((op & 0xFFF8) == 0x4E58) { // UNLK An
        a[7] = a[reg];
        a[reg] = pop32();
        return;
    }
    if ((op & 0xFFF8) == 0x4E60) { usp = a[reg]; return; } // MOVE An, USP
    if ((op & 0xFFF8) == 0x4E68) { a[reg] = usp; return; } // MOVE USP, An
    if (op == 0x4E70) { return; } // RESET
    if (op == 0x4E71) { return; } // NOP
    if (op == 0x4E72) { sr = fetch16(); halted = true; return; } // STOP
    if (op == 0x4E73) { sr = pop16(); pc = pop32() & 0x00FFFFFFu; return; } // RTE
    if (op == 0x4E74) { // RTD #disp16 (68010/68020)
        int16_t disp = static_cast<int16_t>(fetch16());
        uint32_t ret = pop32();
        a[7] += static_cast<int32_t>(disp);
        pc = ret & 0x00FFFFFFu;
        return;
    }
    if (op == 0x4E75) { pc = pop32() & 0x00FFFFFFu; return; } // RTS
    if (op == 0x4E76) { return; } // TRAPV
    if (op == 0x4E77) { uint16_t c = pop16(); sr = (sr & 0xFF00) | (c & 0x1F); pc = pop32() & 0x00FFFFFFu; return; } // RTR
    if (op == 0x4E7A || op == 0x4E7B) { (void)fetch16(); return; } // MOVEC (68010/68020)

    // JSR / JMP
    if ((op & 0xFFC0) == 0x4E80) {
        uint32_t target = calcEffectiveAddr(mode, reg);
        push32(pc);
        pc = target & 0x00FFFFFFu;
        return;
    }
    if ((op & 0xFFC0) == 0x4EC0) {
        pc = calcEffectiveAddr(mode, reg) & 0x00FFFFFFu;
        return;
    }

    // MOVEM
    if ((op & 0xFB80) == 0x4880 && mode != 0) {
        bool toReg = (op & 0x0400) != 0;
        int sz = (op & 0x0040) ? 4 : 2;
        uint16_t mask = fetch16();

        if (!toReg) { // Registers -> Memory
            if (mode == 4) { // Predecrement -(An): mask bits 0..15 correspond to A7..A0, D7..D0
                uint32_t addr = a[reg];
                for (int i = 0; i < 16; ++i) {
                    if (mask & (1u << i)) {
                        addr -= sz;
                        int r = 15 - i;
                        uint32_t val = (r < 8) ? d[r] : a[r - 8];
                        if (sz == 2) mem_.write16(addr, static_cast<uint16_t>(val));
                        else mem_.write32(addr, val);
                    }
                }
                a[reg] = addr;
            } else {
                uint32_t addr = calcEffectiveAddr(mode, reg);
                for (int i = 0; i < 16; ++i) {
                    if (mask & (1u << i)) {
                        uint32_t val = (i < 8) ? d[i] : a[i - 8];
                        if (sz == 2) mem_.write16(addr, static_cast<uint16_t>(val));
                        else mem_.write32(addr, val);
                        addr += sz;
                    }
                }
            }
        } else { // Memory -> Registers
            uint32_t addr = (mode == 3) ? a[reg] : calcEffectiveAddr(mode, reg);
            for (int i = 0; i < 16; ++i) {
                if (mask & (1u << i)) {
                    uint32_t val = (sz == 2)
                        ? static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(mem_.read16(addr))))
                        : mem_.read32(addr);
                    if (i < 8) d[i] = val;
                    else a[i - 8] = val;
                    addr += sz;
                }
            }
            if (mode == 3) a[reg] = addr;
        }
        return;
    }

    // EXT.W / EXT.L / EXTB.L (68020)
    if ((op & 0xFFB8) == 0x4880 && mode == 0) {
        if (op & 0x0040) { // EXT.L
            uint32_t v = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(d[reg] & 0xFFFF)));
            d[reg] = v;
            setNZ(v, 4);
        } else { // EXT.W
            uint16_t v = static_cast<uint16_t>(static_cast<int16_t>(static_cast<int8_t>(d[reg] & 0xFF)));
            d[reg] = (d[reg] & 0xFFFF0000u) | v;
            setNZ(v, 2);
        }
        setFlag(sr::V, false);
        setFlag(sr::C, false);
        return;
    }
    if ((op & 0xFFF8) == 0x49C0) { // EXTB.L Dn (68020)
        uint32_t v = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(d[reg] & 0xFF)));
        d[reg] = v;
        setNZ(v, 4);
        setFlag(sr::V, false);
        setFlag(sr::C, false);
        return;
    }
    if ((op & 0xFFF8) == 0x4808) { // LINK.L An, #disp32 (68020)
        int32_t disp = static_cast<int32_t>(fetch32());
        push32(a[reg]);
        a[reg] = a[7];
        a[7] += disp;
        return;
    }
    if ((op & 0xFFC0) == 0x4C00) { // MULS.L / MULU.L (68020)
        uint16_t ext = fetch16();
        EA ea = decodeEA(mode, reg, 4);
        uint32_t src = readEA(ea, 4);
        int dl = (ext >> 12) & 7;
        int dh = ext & 7;
        bool isSigned = (ext & 0x0800) != 0;
        bool is64 = (ext & 0x0400) != 0;
        if (isSigned) {
            int64_t r = static_cast<int64_t>(static_cast<int32_t>(d[dl])) * static_cast<int64_t>(static_cast<int32_t>(src));
            d[dl] = static_cast<uint32_t>(r & 0xFFFFFFFFull);
            if (is64) d[dh] = static_cast<uint32_t>((static_cast<uint64_t>(r) >> 32) & 0xFFFFFFFFull);
            setFlag(sr::N, is64 ? (r < 0) : ((d[dl] & 0x80000000u) != 0));
            setFlag(sr::Z, is64 ? (r == 0) : (d[dl] == 0));
            setFlag(sr::V, !is64 && (r < INT32_MIN || r > INT32_MAX));
        } else {
            uint64_t r = static_cast<uint64_t>(d[dl]) * static_cast<uint64_t>(src);
            d[dl] = static_cast<uint32_t>(r & 0xFFFFFFFFull);
            if (is64) d[dh] = static_cast<uint32_t>((r >> 32) & 0xFFFFFFFFull);
            setFlag(sr::N, is64 ? ((d[dh] & 0x80000000u) != 0) : ((d[dl] & 0x80000000u) != 0));
            setFlag(sr::Z, is64 ? (r == 0) : (d[dl] == 0));
            setFlag(sr::V, !is64 && (r > 0xFFFFFFFFull));
        }
        setFlag(sr::C, false);
        return;
    }
    if ((op & 0xFFC0) == 0x4C40) { // DIVS.L / DIVU.L (68020)
        uint16_t ext = fetch16();
        EA ea = decodeEA(mode, reg, 4);
        uint32_t divisor = readEA(ea, 4);
        int dq = (ext >> 12) & 7;
        int dr = ext & 7;
        bool isSigned = (ext & 0x0800) != 0;
        bool is64 = (ext & 0x0400) != 0;
        setFlag(sr::C, false);
        if (divisor == 0) { setFlag(sr::V, true); return; }
        if (isSigned) {
            int64_t dividend = is64
                ? ((static_cast<int64_t>(static_cast<int32_t>(d[dr])) << 32) | static_cast<uint32_t>(d[dq]))
                : static_cast<int64_t>(static_cast<int32_t>(d[dq]));
            int64_t q = dividend / static_cast<int32_t>(divisor);
            int64_t r = dividend % static_cast<int32_t>(divisor);
            if (q < INT32_MIN || q > INT32_MAX) { setFlag(sr::V, true); return; }
            if (dr != dq) d[dr] = static_cast<uint32_t>(static_cast<int32_t>(r));
            d[dq] = static_cast<uint32_t>(static_cast<int32_t>(q));
            setNZ(d[dq], 4); setFlag(sr::V, false);
        } else {
            uint64_t dividend = is64
                ? ((static_cast<uint64_t>(d[dr]) << 32) | d[dq])
                : static_cast<uint64_t>(d[dq]);
            uint64_t q = dividend / divisor;
            uint64_t r = dividend % divisor;
            if (q > 0xFFFFFFFFull) { setFlag(sr::V, true); return; }
            if (dr != dq) d[dr] = static_cast<uint32_t>(r);
            d[dq] = static_cast<uint32_t>(q);
            setNZ(d[dq], 4); setFlag(sr::V, false);
        }
        return;
    }

    // SWAP Dn (0x4840..0x4847) / BKPT #vec (0x4848..0x484F)
    if ((op & 0xFFF8) == 0x4840) {
        d[reg] = ((d[reg] & 0xFFFFu) << 16) | ((d[reg] >> 16) & 0xFFFFu);
        setNZ(d[reg], 4);
        setFlag(sr::V, false);
        setFlag(sr::C, false);
        return;
    }
    if ((op & 0xFFF8) == 0x4848) { return; } // BKPT (68010+)

    // PEA <ea>
    if ((op & 0xFFC0) == 0x4840) {
        push32(calcEffectiveAddr(mode, reg));
        return;
    }

    // NBCD
    if ((op & 0xFFC0) == 0x4800) {
        EA ea = decodeEA(mode, reg, 1);
        uint8_t v = static_cast<uint8_t>(readEA(ea, 1));
        int res = 0 - (v & 0xF) - (flagX() ? 1 : 0);
        int borrow = 0;
        if (res < 0) { res += 10; borrow = 1; }
        int hi = 0 - ((v >> 4) & 0xF) - borrow;
        bool c = false;
        if (hi < 0) { hi += 10; c = true; }
        uint8_t out = static_cast<uint8_t>(((hi & 0xF) << 4) | (res & 0xF));
        writeEA(ea, 1, out);
        setFlag(sr::C, c); setFlag(sr::X, c);
        if (out != 0) setFlag(sr::Z, false);
        return;
    }

    // MOVE from SR (0x40C0) / MOVE from CCR (0x42C0, 68010+)
    if ((op & 0xFFC0) == 0x40C0) {
        EA ea = decodeEA(mode, reg, 2);
        writeEA(ea, 2, sr);
        return;
    }
    if ((op & 0xFFC0) == 0x42C0) {
        EA ea = decodeEA(mode, reg, 2);
        writeEA(ea, 2, sr & 0x00FFu);
        return;
    }
    // MOVE to CCR (0x44C0)
    if ((op & 0xFFC0) == 0x44C0) {
        EA ea = decodeEA(mode, reg, 2);
        uint16_t v = static_cast<uint16_t>(readEA(ea, 2));
        sr = (sr & 0xFF00) | (v & 0x1F);
        return;
    }
    // MOVE to SR (0x46C0)
    if ((op & 0xFFC0) == 0x46C0) {
        EA ea = decodeEA(mode, reg, 2);
        sr = static_cast<uint16_t>(readEA(ea, 2));
        return;
    }

    // ILLEGAL (0x4AFC)
    if (op == 0x4AFC) {
        lastError = "ILLEGAL instruction";
        halted = true;
        return;
    }

    // TAS (0x4AC0)
    if ((op & 0xFFC0) == 0x4AC0) {
        EA ea = decodeEA(mode, reg, 1);
        uint8_t v = static_cast<uint8_t>(readEA(ea, 1));
        setNZ(v, 1); setFlag(sr::V, false); setFlag(sr::C, false);
        writeEA(ea, 1, v | 0x80u);
        return;
    }

    // NEGX (0x4000), CLR (0x4200), NEG (0x4400), NOT (0x4600), TST (0x4A00)
    int sz = decodeSize2((op >> 6) & 3);
    if (sz == 0) return;
    uint8_t sub = (op >> 8) & 0xF;
    EA ea = decodeEA(mode, reg, sz);

    if (sub == 0x0) { // NEGX
        uint32_t v = readEA(ea, sz);
        writeEA(ea, sz, doSub(0, v, sz, true));
    } else if (sub == 0x2) { // CLR
        writeEA(ea, sz, 0);
        setFlag(sr::N, false); setFlag(sr::Z, true);
        setFlag(sr::V, false); setFlag(sr::C, false);
    } else if (sub == 0x4) { // NEG
        uint32_t v = readEA(ea, sz);
        writeEA(ea, sz, doSub(0, v, sz, false));
    } else if (sub == 0x6) { // NOT
        uint32_t v = (~readEA(ea, sz)) & maskForSize(sz);
        writeEA(ea, sz, v);
        setNZ(v, sz); setFlag(sr::V, false); setFlag(sr::C, false);
    } else if (sub == 0xA) { // TST
        uint32_t v = readEA(ea, sz);
        setNZ(v, sz); setFlag(sr::V, false); setFlag(sr::C, false);
    }
}

void M68kCPU::execGroup5(uint16_t op) {
    uint8_t mode = (op >> 3) & 7;
    uint8_t reg  = op & 7;

    // Scc / DBcc
    if (((op >> 6) & 3) == 3) {
        uint8_t cc = (op >> 8) & 0xF;
        if (mode == 1) {
            // DBcc Dn, disp
            uint32_t dispPC = pc;
            int16_t disp = static_cast<int16_t>(fetch16());
            if (!evalCond(cc)) {
                uint16_t cnt = static_cast<uint16_t>((d[reg] & 0xFFFF) - 1);
                d[reg] = (d[reg] & 0xFFFF0000u) | cnt;
                if (cnt != 0xFFFF) {
                    pc = (dispPC + static_cast<int32_t>(disp)) & 0x00FFFFFFu;
                }
            }
        } else if (mode == 7 && (reg == 2 || reg == 3 || reg == 4)) {
            // 68020 TRAPcc / TRAPcc.W #imm16 / TRAPcc.L #imm32
            if (reg == 2) (void)fetch16();
            else if (reg == 3) (void)fetch32();
        } else {
            // Scc <ea>
            EA ea = decodeEA(mode, reg, 1);
            writeEA(ea, 1, evalCond(cc) ? 0xFFu : 0x00u);
        }
        return;
    }

    // ADDQ / SUBQ
    int sz = decodeSize2((op >> 6) & 3);
    uint32_t imm = (op >> 9) & 7;
    if (imm == 0) imm = 8;
    bool isSub = (op & 0x0100) != 0;

    if (mode == 1) {
        // Address register: always 32-bit, no flags modified
        a[reg] = isSub ? (a[reg] - imm) : (a[reg] + imm);
    } else {
        EA ea = decodeEA(mode, reg, sz);
        uint32_t val = readEA(ea, sz);
        uint32_t res = isSub ? doSub(val, imm, sz, false) : doAdd(val, imm, sz, false);
        writeEA(ea, sz, res);
    }
}

void M68kCPU::execGroup6(uint16_t op) {
    uint8_t cc = (op >> 8) & 0xF;
    uint32_t basePC = pc;
    int32_t disp = static_cast<int8_t>(op & 0xFF);
    if (disp == 0) {
        disp = static_cast<int16_t>(fetch16());
    } else if (disp == -1) {
        disp = static_cast<int32_t>(fetch32());
    }

    if (cc == 0x0) { // BRA
        pc = (basePC + disp) & 0x00FFFFFFu;
    } else if (cc == 0x1) { // BSR
        push32(pc);
        pc = (basePC + disp) & 0x00FFFFFFu;
    } else { // Bcc
        if (evalCond(cc)) {
            pc = (basePC + disp) & 0x00FFFFFFu;
        }
    }
}

void M68kCPU::execGroup7(uint16_t op) {
    // MOVEQ #imm8, Dn
    uint8_t reg = (op >> 9) & 7;
    uint32_t val = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(op & 0xFF)));
    d[reg] = val;
    setNZ(val, 4);
    setFlag(sr::V, false);
    setFlag(sr::C, false);
}

void M68kCPU::execGroup8(uint16_t op) {
    uint8_t dreg   = (op >> 9) & 7;
    uint8_t opmode = (op >> 6) & 7;
    uint8_t mode   = (op >> 3) & 7;
    uint8_t reg    = op & 7;

    if (opmode == 3) { // DIVU <ea>, Dn
        EA ea = decodeEA(mode, reg, 2);
        uint16_t divisor = static_cast<uint16_t>(readEA(ea, 2));
        if (divisor == 0) {
            setFlag(sr::V, true); setFlag(sr::C, false);
            return;
        }
        uint32_t quot = d[dreg] / divisor;
        uint32_t rem  = d[dreg] % divisor;
        setFlag(sr::C, false);
        if (quot > 0xFFFFu) {
            setFlag(sr::V, true);
        } else {
            d[dreg] = (rem << 16) | (quot & 0xFFFFu);
            setNZ(quot, 2);
            setFlag(sr::V, false);
        }
        return;
    }

    if (opmode == 7) { // DIVS <ea>, Dn
        EA ea = decodeEA(mode, reg, 2);
        int16_t divisor = static_cast<int16_t>(readEA(ea, 2));
        if (divisor == 0) {
            setFlag(sr::V, true); setFlag(sr::C, false);
            return;
        }
        int32_t dividend = static_cast<int32_t>(d[dreg]);
        int32_t quot = dividend / divisor;
        int32_t rem  = dividend % divisor;
        setFlag(sr::C, false);
        if (quot < -32768 || quot > 32767) {
            setFlag(sr::V, true);
        } else {
            d[dreg] = ((static_cast<uint32_t>(rem) & 0xFFFFu) << 16) | (static_cast<uint32_t>(quot) & 0xFFFFu);
            setNZ(static_cast<uint32_t>(quot), 2);
            setFlag(sr::V, false);
        }
        return;
    }

    // SBCD
    if (opmode == 4 && (mode == 0 || mode == 1)) {
        uint8_t s, t;
        if (mode == 0) { s = d[reg] & 0xFF; t = d[dreg] & 0xFF; }
        else { a[reg] -= (reg == 7 ? 2 : 1); a[dreg] -= (dreg == 7 ? 2 : 1); s = mem_.read8(a[reg]); t = mem_.read8(a[dreg]); }
        int lo = (t & 0xF) - (s & 0xF) - (flagX() ? 1 : 0);
        int b = 0; if (lo < 0) { lo += 10; b = 1; }
        int hi = ((t >> 4) & 0xF) - ((s >> 4) & 0xF) - b;
        bool c = false; if (hi < 0) { hi += 10; c = true; }
        uint8_t out = static_cast<uint8_t>(((hi & 0xF) << 4) | (lo & 0xF));
        if (mode == 0) d[dreg] = (d[dreg] & ~0xFFu) | out;
        else mem_.write8(a[dreg], out);
        setFlag(sr::C, c); setFlag(sr::X, c);
        if (out != 0) setFlag(sr::Z, false);
        return;
    }

    // 68020 PACK (opmode=5, mode=0/1) and UNPK (opmode=6, mode=0/1) — fetch 16-bit adjustment word!
    if ((opmode == 5 || opmode == 6) && (mode == 0 || mode == 1)) {
        uint16_t adj = fetch16();
        if (opmode == 5) { // PACK
            uint16_t src = 0;
            if (mode == 0) {
                src = static_cast<uint16_t>(d[reg] & 0xFFFFu);
            } else {
                a[reg] -= 2;
                src = mem_.read16(a[reg]);
            }
            uint16_t sum = static_cast<uint16_t>(src + adj);
            uint8_t packed = static_cast<uint8_t>(((sum >> 4) & 0xF0u) | (sum & 0x0Fu));
            if (mode == 0) {
                d[dreg] = (d[dreg] & ~0xFFu) | packed;
            } else {
                a[dreg] -= (dreg == 7 ? 2 : 1);
                mem_.write8(a[dreg], packed);
            }
        } else { // UNPK
            uint8_t src = 0;
            if (mode == 0) {
                src = static_cast<uint8_t>(d[reg] & 0xFFu);
            } else {
                a[reg] -= (reg == 7 ? 2 : 1);
                src = mem_.read8(a[reg]);
            }
            uint16_t unp = static_cast<uint16_t>((((static_cast<uint16_t>(src) & 0xF0u) << 4) | (src & 0x0Fu)) + adj);
            if (mode == 0) {
                d[dreg] = (d[dreg] & 0xFFFF0000u) | unp;
            } else {
                a[dreg] -= 2;
                mem_.write16(a[dreg], unp);
            }
        }
        return;
    }

    // OR
    int sz = decodeSize2(opmode & 3);
    EA ea = decodeEA(mode, reg, sz);
    uint32_t m = maskForSize(sz);
    uint32_t res = (readEA(ea, sz) | (d[dreg] & m)) & m;
    if (opmode < 4) {
        d[dreg] = (d[dreg] & ~m) | res;
    } else {
        writeEA(ea, sz, res);
    }
    setNZ(res, sz);
    setFlag(sr::V, false);
    setFlag(sr::C, false);
}

void M68kCPU::execGroup9(uint16_t op) {
    uint8_t dreg   = (op >> 9) & 7;
    uint8_t opmode = (op >> 6) & 7;
    uint8_t mode   = (op >> 3) & 7;
    uint8_t reg    = op & 7;

    if (opmode == 3 || opmode == 7) { // SUBA
        int sz = (opmode == 3) ? 2 : 4;
        EA ea = decodeEA(mode, reg, sz);
        uint32_t src = readEA(ea, sz);
        if (sz == 2) src = static_cast<uint32_t>(signExtend(src, 2));
        a[dreg] -= src;
        return;
    }

    if ((op & 0x0130) == 0x0100 && (mode == 0 || mode == 1)) { // SUBX
        int sz = decodeSize2(opmode & 3);
        uint32_t src, dst;
        if (mode == 0) {
            src = d[reg]; dst = d[dreg];
            uint32_t res = doSub(dst, src, sz, true);
            uint32_t m = maskForSize(sz);
            d[dreg] = (d[dreg] & ~m) | res;
        } else {
            uint32_t step = (sz == 1 && reg == 7) ? 2u : static_cast<uint32_t>(sz);
            a[reg] -= step;
            uint32_t stepD = (sz == 1 && dreg == 7) ? 2u : static_cast<uint32_t>(sz);
            a[dreg] -= stepD;
            src = (sz == 1) ? mem_.read8(a[reg]) : (sz == 2 ? mem_.read16(a[reg]) : mem_.read32(a[reg]));
            dst = (sz == 1) ? mem_.read8(a[dreg]) : (sz == 2 ? mem_.read16(a[dreg]) : mem_.read32(a[dreg]));
            uint32_t res = doSub(dst, src, sz, true);
            if (sz == 1) mem_.write8(a[dreg], static_cast<uint8_t>(res));
            else if (sz == 2) mem_.write16(a[dreg], static_cast<uint16_t>(res));
            else mem_.write32(a[dreg], res);
        }
        return;
    }

    int sz = decodeSize2(opmode & 3);
    EA ea = decodeEA(mode, reg, sz);
    uint32_t m = maskForSize(sz);
    if (opmode < 4) {
        uint32_t res = doSub(d[dreg], readEA(ea, sz), sz, false);
        d[dreg] = (d[dreg] & ~m) | res;
    } else {
        uint32_t res = doSub(readEA(ea, sz), d[dreg], sz, false);
        writeEA(ea, sz, res);
    }
}

void M68kCPU::execGroupB(uint16_t op) {
    uint8_t dreg   = (op >> 9) & 7;
    uint8_t opmode = (op >> 6) & 7;
    uint8_t mode   = (op >> 3) & 7;
    uint8_t reg    = op & 7;

    if (opmode == 3 || opmode == 7) { // CMPA
        int sz = (opmode == 3) ? 2 : 4;
        EA ea = decodeEA(mode, reg, sz);
        uint32_t src = readEA(ea, sz);
        if (sz == 2) src = static_cast<uint32_t>(signExtend(src, 2));
        doSub(a[dreg], src, 4, false, false);
        return;
    }

    if (opmode < 3) { // CMP <ea>, Dn
        int sz = decodeSize2(opmode);
        EA ea = decodeEA(mode, reg, sz);
        doSub(d[dreg], readEA(ea, sz), sz, false, false);
        return;
    }

    if (mode == 1) { // CMPM (Ay)+, (Ax)+
        int sz = decodeSize2(opmode & 3);
        uint32_t src = (sz == 1) ? mem_.read8(a[reg]) : (sz == 2 ? mem_.read16(a[reg]) : mem_.read32(a[reg]));
        a[reg] += (sz == 1 && reg == 7) ? 2 : sz;
        uint32_t dst = (sz == 1) ? mem_.read8(a[dreg]) : (sz == 2 ? mem_.read16(a[dreg]) : mem_.read32(a[dreg]));
        a[dreg] += (sz == 1 && dreg == 7) ? 2 : sz;
        doSub(dst, src, sz, false, false);
        return;
    }

    // EOR Dn, <ea>
    int sz = decodeSize2(opmode & 3);
    EA ea = decodeEA(mode, reg, sz);
    uint32_t m = maskForSize(sz);
    uint32_t res = (readEA(ea, sz) ^ (d[dreg] & m)) & m;
    writeEA(ea, sz, res);
    setNZ(res, sz);
    setFlag(sr::V, false);
    setFlag(sr::C, false);
}

void M68kCPU::execGroupC(uint16_t op) {
    uint8_t dreg   = (op >> 9) & 7;
    uint8_t opmode = (op >> 6) & 7;
    uint8_t mode   = (op >> 3) & 7;
    uint8_t reg    = op & 7;

    if (opmode == 3) { // MULU
        EA ea = decodeEA(mode, reg, 2);
        uint32_t res = (d[dreg] & 0xFFFFu) * (readEA(ea, 2) & 0xFFFFu);
        d[dreg] = res;
        setNZ(res, 4); setFlag(sr::V, false); setFlag(sr::C, false);
        return;
    }
    if (opmode == 7) { // MULS
        EA ea = decodeEA(mode, reg, 2);
        int32_t a16 = static_cast<int16_t>(d[dreg] & 0xFFFF);
        int32_t b16 = static_cast<int16_t>(readEA(ea, 2) & 0xFFFF);
        uint32_t res = static_cast<uint32_t>(a16 * b16);
        d[dreg] = res;
        setNZ(res, 4); setFlag(sr::V, false); setFlag(sr::C, false);
        return;
    }

    // EXG
    if ((op & 0x01F8) == 0x0140) { std::swap(d[dreg], d[reg]); return; }
    if ((op & 0x01F8) == 0x0148) { std::swap(a[dreg], a[reg]); return; }
    if ((op & 0x01F8) == 0x0188) { std::swap(d[dreg], a[reg]); return; }

    // ABCD
    if (opmode == 4 && (mode == 0 || mode == 1)) {
        uint8_t s, t;
        if (mode == 0) { s = d[reg] & 0xFF; t = d[dreg] & 0xFF; }
        else { a[reg] -= (reg == 7 ? 2 : 1); a[dreg] -= (dreg == 7 ? 2 : 1); s = mem_.read8(a[reg]); t = mem_.read8(a[dreg]); }
        int lo = (t & 0xF) + (s & 0xF) + (flagX() ? 1 : 0);
        int c0 = 0; if (lo > 9) { lo -= 10; c0 = 1; }
        int hi = ((t >> 4) & 0xF) + ((s >> 4) & 0xF) + c0;
        bool c = false; if (hi > 9) { hi -= 10; c = true; }
        uint8_t out = static_cast<uint8_t>(((hi & 0xF) << 4) | (lo & 0xF));
        if (mode == 0) d[dreg] = (d[dreg] & ~0xFFu) | out;
        else mem_.write8(a[dreg], out);
        setFlag(sr::C, c); setFlag(sr::X, c);
        if (out != 0) setFlag(sr::Z, false);
        return;
    }

    // AND
    int sz = decodeSize2(opmode & 3);
    EA ea = decodeEA(mode, reg, sz);
    uint32_t m = maskForSize(sz);
    uint32_t res = (readEA(ea, sz) & (d[dreg] & m)) & m;
    if (opmode < 4) {
        d[dreg] = (d[dreg] & ~m) | res;
    } else {
        writeEA(ea, sz, res);
    }
    setNZ(res, sz); setFlag(sr::V, false); setFlag(sr::C, false);
}

void M68kCPU::execGroupD(uint16_t op) {
    uint8_t dreg   = (op >> 9) & 7;
    uint8_t opmode = (op >> 6) & 7;
    uint8_t mode   = (op >> 3) & 7;
    uint8_t reg    = op & 7;

    if (opmode == 3 || opmode == 7) { // ADDA
        int sz = (opmode == 3) ? 2 : 4;
        EA ea = decodeEA(mode, reg, sz);
        uint32_t src = readEA(ea, sz);
        if (sz == 2) src = static_cast<uint32_t>(signExtend(src, 2));
        a[dreg] += src;
        return;
    }

    if ((op & 0x0130) == 0x0100 && (mode == 0 || mode == 1)) { // ADDX
        int sz = decodeSize2(opmode & 3);
        if (mode == 0) {
            uint32_t res = doAdd(d[dreg], d[reg], sz, true);
            uint32_t m = maskForSize(sz);
            d[dreg] = (d[dreg] & ~m) | res;
        } else {
            a[reg] -= (sz == 1 && reg == 7) ? 2 : sz;
            a[dreg] -= (sz == 1 && dreg == 7) ? 2 : sz;
            uint32_t src = (sz == 1) ? mem_.read8(a[reg]) : (sz == 2 ? mem_.read16(a[reg]) : mem_.read32(a[reg]));
            uint32_t dst = (sz == 1) ? mem_.read8(a[dreg]) : (sz == 2 ? mem_.read16(a[dreg]) : mem_.read32(a[dreg]));
            uint32_t res = doAdd(dst, src, sz, true);
            if (sz == 1) mem_.write8(a[dreg], static_cast<uint8_t>(res));
            else if (sz == 2) mem_.write16(a[dreg], static_cast<uint16_t>(res));
            else mem_.write32(a[dreg], res);
        }
        return;
    }

    int sz = decodeSize2(opmode & 3);
    EA ea = decodeEA(mode, reg, sz);
    uint32_t m = maskForSize(sz);
    if (opmode < 4) {
        uint32_t res = doAdd(d[dreg], readEA(ea, sz), sz, false);
        d[dreg] = (d[dreg] & ~m) | res;
    } else {
        uint32_t res = doAdd(readEA(ea, sz), d[dreg], sz, false);
        writeEA(ea, sz, res);
    }
}

void M68kCPU::execGroupE(uint16_t op) {
    bool isLeft = (op & 0x0100) != 0;
    uint8_t sizeBits = (op >> 6) & 3;
    uint8_t type = 0;
    int sz = 2;
    uint32_t count = 1;
    EA ea;

    if (sizeBits == 3 && (op & 0x0800) != 0) {
        // 68020 Bitfield instructions: BFTST(0), BFEXTU(1), BFCHG(2), BFEXTS(3), BFCLR(4), BFFFO(5), BFSET(6), BFINS(7)
        uint16_t ext = fetch16();
        uint8_t bfOp = (op >> 8) & 7;
        uint8_t mode = (op >> 3) & 7;
        uint8_t reg  = op & 7;
        uint8_t dreg = (ext >> 12) & 7;
        int32_t offset = (ext & 0x0800) ? static_cast<int32_t>(d[(ext >> 6) & 7])
                                        : static_cast<int32_t>((ext >> 6) & 31);
        int width = (ext & 0x0020) ? static_cast<int>(d[ext & 7] & 31u) : static_cast<int>(ext & 31u);
        if (width == 0) width = 32;

        uint32_t fieldVal = 0;
        uint32_t eaAddr = 0;
        if (mode == 0) {
            int bitOff = ((offset % 32) + 32) % 32;
            uint32_t rv = d[reg];
            for (int i = 0; i < width; ++i) {
                int b = (bitOff + i) & 31;
                fieldVal = (fieldVal << 1) | ((rv >> (31 - b)) & 1u);
            }
            if (bfOp == 2 || bfOp == 4 || bfOp == 6 || bfOp == 7) {
                uint32_t insVal = (bfOp == 7) ? d[dreg] : 0;
                for (int i = 0; i < width; ++i) {
                    int b = (bitOff + i) & 31;
                    uint32_t mask = 1u << (31 - b);
                    if (bfOp == 2) rv ^= mask;
                    else if (bfOp == 4) rv &= ~mask;
                    else if (bfOp == 6) rv |= mask;
                    else {
                        bool bit = ((insVal >> (width - 1 - i)) & 1u) != 0;
                        if (bit) rv |= mask; else rv &= ~mask;
                    }
                }
                d[reg] = rv;
            }
        } else {
            eaAddr = calcEffectiveAddr(mode, reg);
            int32_t byteOff = (offset >= 0) ? (offset >> 3) : -(((-offset) + 7) >> 3);
            int bitInByte = offset - byteOff * 8;
            uint32_t base = eaAddr + static_cast<uint32_t>(byteOff);
            for (int i = 0; i < width; ++i) {
                int pos = bitInByte + i;
                uint8_t bv = mem_.read8(base + static_cast<uint32_t>(pos >> 3));
                fieldVal = (fieldVal << 1) | ((bv >> (7 - (pos & 7))) & 1u);
            }
            if (bfOp == 2 || bfOp == 4 || bfOp == 6 || bfOp == 7) {
                uint32_t insVal = (bfOp == 7) ? d[dreg] : 0;
                for (int i = 0; i < width; ++i) {
                    int pos = bitInByte + i;
                    uint32_t addr = base + static_cast<uint32_t>(pos >> 3);
                    uint8_t mask = static_cast<uint8_t>(0x80u >> (pos & 7));
                    uint8_t bv = mem_.read8(addr);
                    if (bfOp == 2) bv ^= mask;
                    else if (bfOp == 4) bv &= static_cast<uint8_t>(~mask);
                    else if (bfOp == 6) bv |= mask;
                    else {
                        bool bit = ((insVal >> (width - 1 - i)) & 1u) != 0;
                        if (bit) bv |= mask; else bv &= static_cast<uint8_t>(~mask);
                    }
                    mem_.write8(addr, bv);
                }
            }
        }

        uint32_t signBit = 1u << (width - 1);
        setFlag(sr::N, (fieldVal & signBit) != 0);
        setFlag(sr::Z, fieldVal == 0);
        setFlag(sr::V, false);
        setFlag(sr::C, false);

        if (bfOp == 1) { // BFEXTU
            d[dreg] = fieldVal;
        } else if (bfOp == 3) { // BFEXTS
            if ((fieldVal & signBit) != 0 && width < 32) {
                fieldVal |= (~0u << width);
            }
            d[dreg] = fieldVal;
        } else if (bfOp == 5) { // BFFFO
            int found = width;
            for (int i = 0; i < width; ++i) {
                if ((fieldVal & (1u << (width - 1 - i))) != 0) { found = i; break; }
            }
            d[dreg] = static_cast<uint32_t>(offset + found);
        }
        return;
    }

    if (sizeBits == 3) {
        // Memory shift/rotate by 1 (word)
        type = (op >> 9) & 3;
        sz = 2;
        ea = decodeEA((op >> 3) & 7, op & 7, 2);
    } else {
        // Register shift/rotate
        sz = decodeSize2(sizeBits);
        type = (op >> 3) & 3;
        bool isRegCount = (op & 0x0020) != 0;
        uint8_t cntField = (op >> 9) & 7;
        count = isRegCount ? (d[cntField] & 63u) : (cntField == 0 ? 8u : cntField);
        ea.isRegD = true;
        ea.reg = op & 7;
    }

    uint32_t m = maskForSize(sz);
    uint32_t sb = signBitForSize(sz);
    uint32_t val = readEA(ea, sz) & m;
    int bits = sz * 8;

    if (count == 0) {
        setNZ(val, sz);
        setFlag(sr::V, false);
        setFlag(sr::C, (type == 2) ? flagX() : false);
        return;
    }

    bool lastOut = false;
    bool ovf = false;

    for (uint32_t i = 0; i < count; ++i) {
        if (type == 0) { // ASL / ASR
            if (isLeft) {
                bool oldSign = (val & sb) != 0;
                lastOut = oldSign;
                val = (val << 1) & m;
                if (((val & sb) != 0) != oldSign) ovf = true;
            } else {
                lastOut = (val & 1u) != 0;
                uint32_t sign = val & sb;
                val = (val >> 1) | sign;
            }
        } else if (type == 1) { // LSL / LSR
            if (isLeft) {
                lastOut = (val & sb) != 0;
                val = (val << 1) & m;
            } else {
                lastOut = (val & 1u) != 0;
                val >>= 1;
            }
        } else if (type == 2) { // ROXL / ROXR
            bool oldX = flagX();
            if (isLeft) {
                lastOut = (val & sb) != 0;
                val = ((val << 1) | (oldX ? 1u : 0u)) & m;
            } else {
                lastOut = (val & 1u) != 0;
                val = (val >> 1) | (oldX ? sb : 0u);
            }
            setFlag(sr::X, lastOut);
        } else { // ROL / ROR
            if (isLeft) {
                lastOut = (val & sb) != 0;
                val = ((val << 1) | (lastOut ? 1u : 0u)) & m;
            } else {
                lastOut = (val & 1u) != 0;
                val = (val >> 1) | (lastOut ? sb : 0u);
            }
        }
        (void)bits;
    }

    writeEA(ea, sz, val);
    setNZ(val, sz);
    setFlag(sr::C, lastOut);
    if (type != 3) setFlag(sr::X, lastOut);
    setFlag(sr::V, (type == 0 && isLeft) ? ovf : false);
}

std::string M68kCPU::formatSR() const {
    std::string s;
    s += (sr & sr::T) ? 'T' : '-';
    s += (sr & sr::S) ? 'S' : '-';
    s += ' ';
    s += (sr & sr::X) ? 'X' : '-';
    s += (sr & sr::N) ? 'N' : '-';
    s += (sr & sr::Z) ? 'Z' : '-';
    s += (sr & sr::V) ? 'V' : '-';
    s += (sr & sr::C) ? 'C' : '-';
    return s;
}

std::string M68kCPU::disassemble(uint32_t addr, uint32_t* nextAddr) const {
    uint32_t cur = addr & 0x00FFFFFFu;
    auto rd16 = [&]() { uint16_t v = mem_.read16(cur); cur += 2; return v; };
    auto rd32 = [&]() { uint32_t v = mem_.read32(cur); cur += 4; return v; };

    auto fmtEA = [&](uint8_t mode, uint8_t reg, int sz) -> std::string {
        char buf[64];
        switch (mode) {
            case 0: std::snprintf(buf, sizeof(buf), "D%d", reg); return buf;
            case 1: std::snprintf(buf, sizeof(buf), "A%d", reg); return buf;
            case 2: std::snprintf(buf, sizeof(buf), "(A%d)", reg); return buf;
            case 3: std::snprintf(buf, sizeof(buf), "(A%d)+", reg); return buf;
            case 4: std::snprintf(buf, sizeof(buf), "-(A%d)", reg); return buf;
            case 5: {
                int16_t d = static_cast<int16_t>(rd16());
                std::snprintf(buf, sizeof(buf), "%d(A%d)", d, reg);
                return buf;
            }
            case 6: {
                uint16_t ext = rd16();
                int8_t d = static_cast<int8_t>(ext & 0xFF);
                std::snprintf(buf, sizeof(buf), "%d(A%d,%c%d.%c)", d, reg,
                              (ext & 0x8000) ? 'A' : 'D', (ext >> 12) & 7, (ext & 0x0800) ? 'L' : 'W');
                return buf;
            }
            case 7:
                switch (reg) {
                    case 0: std::snprintf(buf, sizeof(buf), "$%04X.W", rd16()); return buf;
                    case 1: std::snprintf(buf, sizeof(buf), "$%06X.L", rd32()); return buf;
                    case 2: {
                        uint32_t b = cur;
                        int16_t d = static_cast<int16_t>(rd16());
                        std::snprintf(buf, sizeof(buf), "$%06X(PC)", (b + d) & 0xFFFFFF);
                        return buf;
                    }
                    case 3: {
                        uint32_t b = cur;
                        uint16_t ext = rd16();
                        int8_t d = static_cast<int8_t>(ext & 0xFF);
                        std::snprintf(buf, sizeof(buf), "$%06X(PC,Xn)", (b + d) & 0xFFFFFF);
                        return buf;
                    }
                    case 4:
                        if (sz == 4) std::snprintf(buf, sizeof(buf), "#$%X", rd32());
                        else std::snprintf(buf, sizeof(buf), "#$%X", rd16());
                        return buf;
                }
        }
        return "?";
    };

    static const char* ccNames[16] = {
        "T","F","HI","LS","CC","CS","NE","EQ","VC","VS","PL","MI","GE","LT","GT","LE"
    };

    uint16_t op = rd16();
    char out[128];
    uint8_t grp = (op >> 12) & 0xF;
    uint8_t mode = (op >> 3) & 7;
    uint8_t reg  = op & 7;
    uint8_t dreg = (op >> 9) & 7;

    if (grp == 0xA) {
        std::snprintf(out, sizeof(out), "A-TRAP  $%04X", op);
    } else if (op == 0x4E75) {
        std::snprintf(out, sizeof(out), "RTS");
    } else if (op == 0x4E71) {
        std::snprintf(out, sizeof(out), "NOP");
    } else if (op == 0x4E73) {
        std::snprintf(out, sizeof(out), "RTE");
    } else if ((op & 0xFFF8) == 0x4E50) {
        int16_t d = static_cast<int16_t>(rd16());
        std::snprintf(out, sizeof(out), "LINK    A%d,#%d", reg, d);
    } else if ((op & 0xFFF8) == 0x4E58) {
        std::snprintf(out, sizeof(out), "UNLK    A%d", reg);
    } else if ((op & 0xFFC0) == 0x4E80) {
        std::snprintf(out, sizeof(out), "JSR     %s", fmtEA(mode, reg, 4).c_str());
    } else if ((op & 0xFFC0) == 0x4EC0) {
        std::snprintf(out, sizeof(out), "JMP     %s", fmtEA(mode, reg, 4).c_str());
    } else if ((op & 0xFFC0) == 0x4840 && mode != 0) {
        std::snprintf(out, sizeof(out), "PEA     %s", fmtEA(mode, reg, 4).c_str());
    } else if ((op & 0xF1C0) == 0x41C0) {
        std::snprintf(out, sizeof(out), "LEA     %s,A%d", fmtEA(mode, reg, 4).c_str(), dreg);
    } else if (grp == 1 || grp == 2 || grp == 3) {
        int sz = (grp == 1) ? 1 : (grp == 3 ? 2 : 4);
        char s = (sz == 1) ? 'B' : (sz == 2 ? 'W' : 'L');
        std::string src = fmtEA(mode, reg, sz);
        std::string dst = fmtEA((op >> 6) & 7, dreg, sz);
        std::snprintf(out, sizeof(out), "MOVE.%c  %s,%s", s, src.c_str(), dst.c_str());
    } else if (grp == 7) {
        std::snprintf(out, sizeof(out), "MOVEQ   #%d,D%d", static_cast<int8_t>(op & 0xFF), dreg);
    } else if (grp == 6) {
        uint8_t cc = (op >> 8) & 0xF;
        uint32_t base = cur;
        int32_t disp = static_cast<int8_t>(op & 0xFF);
        if (disp == 0) disp = static_cast<int16_t>(rd16());
        const char* mn = (cc == 0) ? "BRA" : (cc == 1 ? "BSR" : nullptr);
        if (mn) std::snprintf(out, sizeof(out), "%-7s $%06X", mn, (base + disp) & 0xFFFFFF);
        else std::snprintf(out, sizeof(out), "B%-6s $%06X", ccNames[cc], (base + disp) & 0xFFFFFF);
    } else if (grp == 5) {
        if (((op >> 6) & 3) == 3 && mode == 1) {
            uint32_t base = cur;
            int16_t disp = static_cast<int16_t>(rd16());
            std::snprintf(out, sizeof(out), "DB%-5s D%d,$%06X", ccNames[(op >> 8) & 0xF], reg, (base + disp) & 0xFFFFFF);
        } else {
            int sz = decodeSize2((op >> 6) & 3);
            uint32_t imm = (dreg == 0) ? 8 : dreg;
            std::snprintf(out, sizeof(out), "%s.%c  #%u,%s", (op & 0x0100) ? "SUBQ" : "ADDQ",
                          sz == 1 ? 'B' : (sz == 2 ? 'W' : 'L'), imm, fmtEA(mode, reg, sz).c_str());
        }
    } else if (grp == 0xD || grp == 0x9 || grp == 0xB) {
        const char* mn = (grp == 0xD) ? "ADD" : (grp == 0x9 ? "SUB" : "CMP");
        uint8_t opm = (op >> 6) & 7;
        int sz = (opm == 3) ? 2 : (opm == 7 ? 4 : decodeSize2(opm & 3));
        std::snprintf(out, sizeof(out), "%s.%c   %s,D%d", mn, sz == 1 ? 'B' : (sz == 2 ? 'W' : 'L'),
                      fmtEA(mode, reg, sz).c_str(), dreg);
    } else {
        std::snprintf(out, sizeof(out), "DC.W    $%04X", op);
    }

    if (nextAddr) *nextAddr = cur;
    return out;
}

} // namespace mac
