#include "m68k.h"
#include <algorithm>
#include <climits>
#include <cstdio>
#include <cstring>
#if defined(_MSC_VER)
#include <intrin.h>
#endif

namespace mac {

namespace {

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

static inline int ctz16(uint16_t m) {
#if defined(_MSC_VER)
    unsigned long idx = 0;
    _BitScanForward(&idx, static_cast<unsigned long>(m));
    return static_cast<int>(idx);
#else
    return __builtin_ctz(m);
#endif
}

static inline uint16_t setNZ_B(uint16_t lsr, uint8_t v) {
    return static_cast<uint16_t>((lsr & ~0x0Fu) | (v == 0 ? sr::Z : 0u) | ((v >> 4) & sr::N));
}
static inline uint16_t setNZ_W(uint16_t lsr, uint16_t v) {
    return static_cast<uint16_t>((lsr & ~0x0Fu) | (v == 0 ? sr::Z : 0u) | ((v >> 12) & sr::N));
}
static inline uint16_t setNZ_L(uint16_t lsr, uint32_t v) {
    return static_cast<uint16_t>((lsr & ~0x0Fu) | (v == 0 ? sr::Z : 0u) | ((v >> 28) & sr::N));
}

template <int Sz>
static inline uint32_t addFast(uint32_t dst, uint32_t src, uint16_t& lsr) {
    if constexpr (Sz == 1) {
        uint32_t a = dst & 0xFFu, b = src & 0xFFu;
        uint32_t r = a + b;
        uint8_t res = static_cast<uint8_t>(r);
        uint16_t cx = (r > 0xFFu) ? (sr::C | sr::X) : 0u;
        uint16_t ov = (((~(a ^ b)) & (a ^ res)) >> 6) & sr::V;
        lsr = static_cast<uint16_t>((lsr & ~0x1Fu) | cx | ov | (res == 0 ? sr::Z : 0u) | ((res >> 4) & sr::N));
        return res;
    } else if constexpr (Sz == 2) {
        uint32_t a = dst & 0xFFFFu, b = src & 0xFFFFu;
        uint32_t r = a + b;
        uint16_t res = static_cast<uint16_t>(r);
        uint16_t cx = (r > 0xFFFFu) ? (sr::C | sr::X) : 0u;
        uint16_t ov = (((~(a ^ b)) & (a ^ res)) >> 14) & sr::V;
        lsr = static_cast<uint16_t>((lsr & ~0x1Fu) | cx | ov | (res == 0 ? sr::Z : 0u) | ((res >> 12) & sr::N));
        return res;
    } else {
        uint32_t res = dst + src;
        uint16_t cx = (res < dst) ? (sr::C | sr::X) : 0u;
        uint16_t ov = (((~(dst ^ src)) & (dst ^ res)) >> 30) & sr::V;
        lsr = static_cast<uint16_t>((lsr & ~0x1Fu) | cx | ov | (res == 0 ? sr::Z : 0u) | ((res >> 28) & sr::N));
        return res;
    }
}

template <int Sz, bool SetX>
static inline uint32_t subFast(uint32_t dst, uint32_t src, uint16_t& lsr) {
    constexpr uint16_t clrMask = SetX ? 0x1Fu : 0x0Fu;
    if constexpr (Sz == 1) {
        uint32_t a = dst & 0xFFu, b = src & 0xFFu;
        uint8_t res = static_cast<uint8_t>(a - b);
        uint16_t c = (a < b) ? (SetX ? (sr::C | sr::X) : sr::C) : 0u;
        uint16_t ov = (((a ^ b) & (a ^ res)) >> 6) & sr::V;
        lsr = static_cast<uint16_t>((lsr & ~clrMask) | c | ov | (res == 0 ? sr::Z : 0u) | ((res >> 4) & sr::N));
        return res;
    } else if constexpr (Sz == 2) {
        uint32_t a = dst & 0xFFFFu, b = src & 0xFFFFu;
        uint16_t res = static_cast<uint16_t>(a - b);
        uint16_t c = (a < b) ? (SetX ? (sr::C | sr::X) : sr::C) : 0u;
        uint16_t ov = (((a ^ b) & (a ^ res)) >> 14) & sr::V;
        lsr = static_cast<uint16_t>((lsr & ~clrMask) | c | ov | (res == 0 ? sr::Z : 0u) | ((res >> 12) & sr::N));
        return res;
    } else {
        uint32_t res = dst - src;
        uint16_t c = (dst < src) ? (SetX ? (sr::C | sr::X) : sr::C) : 0u;
        uint16_t ov = (((dst ^ src) & (dst ^ res)) >> 30) & sr::V;
        lsr = static_cast<uint16_t>((lsr & ~clrMask) | c | ov | (res == 0 ? sr::Z : 0u) | ((res >> 28) & sr::N));
        return res;
    }
}

// Lean ~56-entry hot dispatch table: keeps computed-goto CFG small so GCC/Clang
// holds all hot CPU state in registers with ZERO stack spills and L1i-resident loop!
enum FastOp : uint8_t {
    FOP_SLOW = 0, // Out-of-line execSlow() for rare ops & complex EAs
    FOP_NOP,
    FOP_RTS,
    FOP_ATRAP,

    // Hot MOVE / MOVEA specializations (zero EA struct construction, zero calls!)
    FOP_MOVE_B_D_D,
    FOP_MOVE_W_D_D,
    FOP_MOVE_L_D_D,
    FOP_MOVE_B_POST_POST,
    FOP_MOVE_W_POST_POST,
    FOP_MOVE_L_POST_POST,
    FOP_MOVE_B_POST_D,
    FOP_MOVE_W_POST_D,
    FOP_MOVE_L_POST_D,
    FOP_MOVE_B_IND_D,
    FOP_MOVE_W_IND_D,
    FOP_MOVE_L_IND_D,
    FOP_MOVE_B_D_IND,
    FOP_MOVE_W_D_IND,
    FOP_MOVE_L_D_IND,
    FOP_MOVE_B_D_POST,
    FOP_MOVE_W_D_POST,
    FOP_MOVE_L_D_POST,
    FOP_MOVE_W_D_PRE,
    FOP_MOVE_L_D_PRE,
    FOP_MOVE_A_D,
    FOP_MOVE_A_PRE,
    FOP_MOVE_DISP_PRE,
    FOP_MOVE_B_DISP_D,
    FOP_MOVE_W_DISP_D,
    FOP_MOVE_L_DISP_D,
    FOP_MOVE_B_D_DISP,
    FOP_MOVE_W_D_DISP,
    FOP_MOVE_L_D_DISP,
    FOP_MOVE_D_IDX,
    FOP_MOVE_IDX_D,
    FOP_MOVE_W_IMM_D,
    FOP_MOVE_L_IMM_D,
    FOP_MOVE_W_IMM_PUSH,
    FOP_MOVE_L_IMM_PUSH,
    FOP_MOVEA_L_IMM,
    FOP_MOVEA_DISP,
    FOP_MOVEA_IND,
    FOP_MOVEA_POST,
    FOP_MOVEA_REG,
    FOP_MOVEA_IDX,

    // Branches, loops, quick ops
    FOP_MOVEQ,
    FOP_ADDQ_SUBQ_A,
    FOP_ADDQ_SUBQ_D,
    FOP_DBRA,
    FOP_DBCC,
    FOP_BRA_S,
    FOP_BRA_W,
    FOP_BSR,
    FOP_BCC_S,
    FOP_BCC_W,

    // Hot Group 4 (C calls, frames, unary reg/mem ops, MOVEM)
    FOP_LEA_DISP,
    FOP_PEA_DISP,
    FOP_LINK_W,
    FOP_UNLK,
    FOP_JSR_ABS_L,
    FOP_JSR_PC,
    FOP_JSR_DISP,
    FOP_JMP_ABS_L,
    FOP_JMP_IND,
    FOP_MOVEM_L_PUSH,
    FOP_MOVEM_L_POP,
    FOP_MULL_REG,
    FOP_DIVL_REG,
    FOP_EXT,
    FOP_SWAP,
    FOP_TST_D,
    FOP_TST_DISP,
    FOP_CLR_D,
    FOP_NEG_D,
    FOP_NOT_D,

    // Hot ALU & O(1) shifts
    FOP_CMPI_D,
    FOP_ALU_IMM_D,
    FOP_ADD_DD,
    FOP_ADD_DISP_D,
    FOP_SUB_DD,
    FOP_SUB_DISP_D,
    FOP_ADDA_SUBA_REG,
    FOP_CMP_DD,
    FOP_CMP_POST_D,
    FOP_CMP_DISP_D,
    FOP_AND_DD,
    FOP_OR_DD,
    FOP_EOR_DD,
    FOP_MULS_DD,
    FOP_SHIFT_REG,

    FOP_COUNT
};

static uint8_t gFastOp[65536];
static bool gFastOpReady = false;

static void initFastOpTable() {
    if (gFastOpReady) return;
    std::memset(gFastOp, FOP_SLOW, sizeof(gFastOp));
    for (uint32_t op32 = 0; op32 < 65536u; ++op32) {
        uint16_t op = static_cast<uint16_t>(op32);
        uint8_t grp  = (op >> 12) & 0xFu;
        uint8_t mode = (op >> 3) & 7u;
        uint8_t reg  = op & 7u;
        uint8_t dreg = (op >> 9) & 7u;
        uint8_t opm  = (op >> 6) & 7u;
        uint8_t cls  = FOP_SLOW;

        switch (grp) {
            case 0x0:
                if (op != 0x0000 && !(op & 0x0100u) && mode == 0 && decodeSize2((op >> 6) & 3u) != 0) {
                    uint8_t sub = (op >> 8) & 0xFu;
                    if (sub == 0xCu) cls = FOP_CMPI_D;
                    else if (sub == 0x0u || sub == 0x2u || sub == 0x4u || sub == 0x6u || sub == 0xAu) cls = FOP_ALU_IMM_D;
                }
                break;
            case 0x1:
            case 0x2:
            case 0x3: {
                int sz = (grp == 1) ? 1 : (grp == 3 ? 2 : 4);
                uint8_t dstMode = opm;
                if (dstMode == 1) {
                    if (sz == 4 && mode == 7 && reg == 4) cls = FOP_MOVEA_L_IMM;
                    else if (sz != 1 && mode == 5) cls = FOP_MOVEA_DISP;
                    else if (sz != 1 && mode == 2) cls = FOP_MOVEA_IND;
                    else if (sz != 1 && mode == 3) cls = FOP_MOVEA_POST;
                    else if (sz != 1 && mode <= 1) cls = FOP_MOVEA_REG;
                    else if (sz != 1 && mode == 6) cls = FOP_MOVEA_IDX;
                } else {
                    bool safePostSrc = !(sz == 1 && reg == 7);
                    bool safePostDst = !(sz == 1 && dreg == 7);
                    if (mode == 0 && dstMode == 0) {
                        cls = (sz == 1) ? FOP_MOVE_B_D_D : (sz == 2 ? FOP_MOVE_W_D_D : FOP_MOVE_L_D_D);
                    } else if (mode == 1 && dstMode == 0 && sz != 1) {
                        cls = FOP_MOVE_A_D;
                    } else if (mode == 1 && dstMode == 4 && sz != 1) {
                        cls = FOP_MOVE_A_PRE;
                    } else if (mode == 3 && dstMode == 3 && safePostSrc && safePostDst) {
                        cls = (sz == 1) ? FOP_MOVE_B_POST_POST : (sz == 2 ? FOP_MOVE_W_POST_POST : FOP_MOVE_L_POST_POST);
                    } else if (mode == 3 && dstMode == 0 && safePostSrc) {
                        cls = (sz == 1) ? FOP_MOVE_B_POST_D : (sz == 2 ? FOP_MOVE_W_POST_D : FOP_MOVE_L_POST_D);
                    } else if (mode == 2 && dstMode == 0) {
                        cls = (sz == 1) ? FOP_MOVE_B_IND_D : (sz == 2 ? FOP_MOVE_W_IND_D : FOP_MOVE_L_IND_D);
                    } else if (mode == 0 && dstMode == 2) {
                        cls = (sz == 1) ? FOP_MOVE_B_D_IND : (sz == 2 ? FOP_MOVE_W_D_IND : FOP_MOVE_L_D_IND);
                    } else if (mode == 0 && dstMode == 3 && safePostDst) {
                        cls = (sz == 1) ? FOP_MOVE_B_D_POST : (sz == 2 ? FOP_MOVE_W_D_POST : FOP_MOVE_L_D_POST);
                    } else if (mode == 0 && dstMode == 4 && sz != 1) {
                        cls = (sz == 2) ? FOP_MOVE_W_D_PRE : FOP_MOVE_L_D_PRE;
                    } else if (mode == 5 && dstMode == 0) {
                        cls = (sz == 1) ? FOP_MOVE_B_DISP_D : (sz == 2 ? FOP_MOVE_W_DISP_D : FOP_MOVE_L_DISP_D);
                    } else if (mode == 5 && dstMode == 4 && sz != 1) {
                        cls = FOP_MOVE_DISP_PRE;
                    } else if (mode == 0 && dstMode == 5) {
                        cls = (sz == 1) ? FOP_MOVE_B_D_DISP : (sz == 2 ? FOP_MOVE_W_D_DISP : FOP_MOVE_L_D_DISP);
                    } else if (mode == 0 && dstMode == 6) {
                        cls = FOP_MOVE_D_IDX;
                    } else if (mode == 6 && dstMode == 0) {
                        cls = FOP_MOVE_IDX_D;
                    } else if (mode == 7 && reg == 4 && dstMode == 0 && sz != 1) {
                        cls = (sz == 2) ? FOP_MOVE_W_IMM_D : FOP_MOVE_L_IMM_D;
                    } else if (mode == 7 && reg == 4 && dstMode == 4 && dreg == 7 && sz != 1) {
                        cls = (sz == 2) ? FOP_MOVE_W_IMM_PUSH : FOP_MOVE_L_IMM_PUSH;
                    }
                }
                break;
            }
            case 0x4: {
                if ((op & 0x01C0u) == 0x01C0u && mode == 5) cls = FOP_LEA_DISP;
                else if ((op & 0xFFF8u) == 0x4E50u) cls = FOP_LINK_W;
                else if ((op & 0xFFF8u) == 0x4E58u) cls = FOP_UNLK;
                else if (op == 0x4E71u) cls = FOP_NOP;
                else if (op == 0x4E75u) cls = FOP_RTS;
                else if (op == 0x4EB9u) cls = FOP_JSR_ABS_L;
                else if (op == 0x4EBAu) cls = FOP_JSR_PC;
                else if ((op & 0xFFF8u) == 0x4EA8u) cls = FOP_JSR_DISP;
                else if (op == 0x4EF9u) cls = FOP_JMP_ABS_L;
                else if ((op & 0xFFF8u) == 0x4ED0u) cls = FOP_JMP_IND;
                else if ((op & 0xFFF8u) == 0x48E0u) cls = FOP_MOVEM_L_PUSH;
                else if ((op & 0xFFF8u) == 0x4CD8u) cls = FOP_MOVEM_L_POP;
                else if ((op & 0xFFF8u) == 0x4C00u) cls = FOP_MULL_REG;
                else if ((op & 0xFFF8u) == 0x4C40u) cls = FOP_DIVL_REG;
                else if ((op & 0xFFB8u) == 0x4880u && mode == 0) cls = FOP_EXT;
                else if ((op & 0xFFF8u) == 0x4840u) cls = FOP_SWAP;
                else if ((op & 0xFFF8u) == 0x4868u) cls = FOP_PEA_DISP;
                else if (decodeSize2((op >> 6) & 3u) != 0) {
                    uint8_t sub = (op >> 8) & 0xFu;
                    if (mode == 0) {
                        if (sub == 0xAu) cls = FOP_TST_D;
                        else if (sub == 0x2u) cls = FOP_CLR_D;
                        else if (sub == 0x4u) cls = FOP_NEG_D;
                        else if (sub == 0x6u) cls = FOP_NOT_D;
                    } else if (mode == 5 && sub == 0xAu) {
                        cls = FOP_TST_DISP;
                    }
                }
                break;
            }
            case 0x5:
                if (((op >> 6) & 3u) == 3u) {
                    if (mode == 1) cls = (((op >> 8) & 0xFu) == 1u) ? FOP_DBRA : FOP_DBCC;
                } else if (mode == 1) {
                    cls = FOP_ADDQ_SUBQ_A;
                } else if (mode == 0) {
                    cls = FOP_ADDQ_SUBQ_D;
                }
                break;
            case 0x6: {
                uint8_t cc = (op >> 8) & 0xFu;
                uint8_t d8 = static_cast<uint8_t>(op & 0xFFu);
                if (cc == 0u) {
                    if (d8 == 0u) cls = FOP_BRA_W;
                    else if (d8 != 0xFFu) cls = FOP_BRA_S;
                } else if (cc == 1u) {
                    cls = FOP_BSR;
                } else {
                    if (d8 == 0u) cls = FOP_BCC_W;
                    else if (d8 != 0xFFu) cls = FOP_BCC_S;
                }
                break;
            }
            case 0x7:
                cls = FOP_MOVEQ;
                break;
            case 0x8:
                if (opm < 3 && mode == 0) cls = FOP_OR_DD;
                break;
            case 0x9:
                if (opm < 3 && mode == 0) cls = FOP_SUB_DD;
                else if (opm < 3 && mode == 5) cls = FOP_SUB_DISP_D;
                else if ((opm == 3 || opm == 7) && mode <= 1) cls = FOP_ADDA_SUBA_REG;
                break;
            case 0xA:
                cls = FOP_ATRAP;
                break;
            case 0xB:
                if (opm < 3) {
                    if (mode == 0) cls = FOP_CMP_DD;
                    else if (mode == 3 && !(opm == 0 && reg == 7)) cls = FOP_CMP_POST_D;
                    else if (mode == 5) cls = FOP_CMP_DISP_D;
                } else if (opm >= 4 && opm <= 6 && mode == 0) {
                    cls = FOP_EOR_DD;
                }
                break;
            case 0xC:
                if (opm == 7 && mode == 0) cls = FOP_MULS_DD;
                else if (opm < 3 && mode == 0) cls = FOP_AND_DD;
                break;
            case 0xD:
                if (opm < 3 && mode == 0) cls = FOP_ADD_DD;
                else if (opm < 3 && mode == 5) cls = FOP_ADD_DISP_D;
                else if ((opm == 3 || opm == 7) && mode <= 1) cls = FOP_ADDA_SUBA_REG;
                break;
            case 0xE:
                if (((op >> 6) & 3u) != 3u) cls = FOP_SHIFT_REG;
                break;
            default:
                break;
        }
        gFastOp[op32] = cls;
    }
    gFastOpReady = true;
}

} // namespace

M68kCPU::M68kCPU(Memory& mem) : mem_(mem) {
    initFastOpTable();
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
    yieldRequested = false;
    hitBreakpoint = false;
    lastBreakpointPc = 0;
    hitWatchpoint = false;
    lastWatchpointAddr = 0;
    lastWatchpointOldVal = 0;
    lastWatchpointNewVal = 0;
    trapccCount = 0;
    lastTrapccPc = 0;
    lastTrapccOperand = 0;
    totalInstructions = 0;
    totalCycles = 0;
    zeroOpRun_ = 0;
    lastZeroInsn_ = ~0ull;
    tracePos = 0;
    for (auto& e : traceBuf) e = TraceEntry{};
    profileSamples_.clear();
    profileTotalSamples_ = 0;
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

void M68kCPU::setNZ(uint32_t val, int size) {
    if (size == 1) sr = setNZ_B(sr, static_cast<uint8_t>(val));
    else if (size == 2) sr = setNZ_W(sr, static_cast<uint16_t>(val));
    else sr = setNZ_L(sr, val);
}

#if defined(__GNUC__) || defined(__clang__)
__attribute__((cold, noinline))
#endif
void M68kCPU::faultInvalidPC(uint32_t opPC) {
    char buf[96];
    std::snprintf(buf, sizeof(buf), "Invalid PC $%06X (bus/address fault)", opPC);
    lastError = buf;
    halted = true;
}

#if defined(__GNUC__) || defined(__clang__)
__attribute__((cold, noinline))
#endif
void M68kCPU::faultZeroRun(uint32_t opPC) {
    char buf[96];
    std::snprintf(buf, sizeof(buf), "Runaway zero-memory execution at PC $%06X", opPC);
    lastError = buf;
    halted = true;
}

#if defined(__GNUC__) || defined(__clang__)
__attribute__((cold, noinline))
#endif
void M68kCPU::faultFLine(uint16_t op, uint32_t opPC) {
    char buf[96];
    std::snprintf(buf, sizeof(buf), "Invalid/F-line opcode $%04X at PC $%06X", op, opPC);
    lastError = buf;
    halted = true;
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
                int8_t disp = static_cast<int8_t>(ext & 0xFF);
                return a[reg] + static_cast<int32_t>(disp) + idx;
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
            uint32_t base = bs ? 0u : a[reg];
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
        case 0: ea.isRegD = true; ea.reg = reg; break;
        case 1: ea.isRegA = true; ea.reg = reg; break;
        case 2: ea.addr = a[reg]; break;
        case 3: {
            ea.addr = a[reg];
            a[reg] += (size == 1 && reg == 7) ? 2u : static_cast<uint32_t>(size);
            break;
        }
        case 4: {
            a[reg] -= (size == 1 && reg == 7) ? 2u : static_cast<uint32_t>(size);
            ea.addr = a[reg];
            break;
        }
        case 5: {
            int16_t disp = static_cast<int16_t>(fetch16());
            ea.addr = a[reg] + static_cast<int32_t>(disp);
            break;
        }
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
        if (size == 4) d[ea.reg] = val;
        else if (size == 2) d[ea.reg] = (d[ea.reg] & 0xFFFF0000u) | (val & 0xFFFFu);
        else d[ea.reg] = (d[ea.reg] & 0xFFFFFF00u) | (val & 0xFFu);
        return;
    }
    if (ea.isRegA) {
        if (size == 2) a[ea.reg] = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(val & 0xFFFF)));
        else a[ea.reg] = val;
        return;
    }
    if (ea.isImm) return;
    if (size == 1) mem_.write8(ea.addr, static_cast<uint8_t>(val));
    else if (size == 2) mem_.write16(ea.addr, static_cast<uint16_t>(val));
    else mem_.write32(ea.addr, val);
}

uint32_t M68kCPU::doAdd(uint32_t dst, uint32_t src, int size, bool withX) {
    if (!withX) {
        if (size == 4) return addFast<4>(dst, src, sr);
        if (size == 2) return addFast<2>(dst, src, sr);
        return addFast<1>(dst, src, sr);
    }
    uint32_t m = maskForSize(size);
    uint32_t sb = signBitForSize(size);
    uint64_t a64 = dst & m;
    uint64_t b64 = src & m;
    uint64_t cin = flagX() ? 1u : 0u;
    uint64_t res64 = a64 + b64 + cin;
    uint32_t res = static_cast<uint32_t>(res64 & m);

    bool carry = (res64 > m);
    bool ovf = (((~(a64 ^ b64)) & (a64 ^ res)) & sb) != 0;
    setFlag(sr::C, carry);
    setFlag(sr::X, carry);
    setFlag(sr::V, ovf);
    setFlag(sr::N, (res & sb) != 0);
    if (res != 0) setFlag(sr::Z, false);
    return res;
}

uint32_t M68kCPU::doSub(uint32_t dst, uint32_t src, int size, bool withX, bool setX) {
    if (!withX) {
        if (setX) {
            if (size == 4) return subFast<4, true>(dst, src, sr);
            if (size == 2) return subFast<2, true>(dst, src, sr);
            return subFast<1, true>(dst, src, sr);
        } else {
            if (size == 4) return subFast<4, false>(dst, src, sr);
            if (size == 2) return subFast<2, false>(dst, src, sr);
            return subFast<1, false>(dst, src, sr);
        }
    }
    uint32_t m = maskForSize(size);
    uint32_t sb = signBitForSize(size);
    uint64_t a64 = dst & m;
    uint64_t b64 = src & m;
    uint64_t bin = flagX() ? 1u : 0u;
    uint64_t res64 = a64 - b64 - bin;
    uint32_t res = static_cast<uint32_t>(res64 & m);

    bool borrow = (a64 < b64 + bin);
    bool ovf = (((a64 ^ b64) & (a64 ^ res)) & sb) != 0;
    setFlag(sr::C, borrow);
    if (setX) setFlag(sr::X, borrow);
    setFlag(sr::V, ovf);
    setFlag(sr::N, (res & sb) != 0);
    if (res != 0) setFlag(sr::Z, false);
    return res;
}

void M68kCPU::execMovep(uint16_t op) {
    uint8_t reg    = op & 7;
    uint8_t dreg   = (op >> 9) & 7;
    uint8_t opmode = (op >> 6) & 7;
    int16_t disp = static_cast<int16_t>(fetch16());
    uint32_t addr = a[reg] + disp;
    if (opmode == 4) {
        uint16_t v = (static_cast<uint16_t>(mem_.read8(addr)) << 8) | mem_.read8(addr + 2);
        d[dreg] = (d[dreg] & 0xFFFF0000u) | v;
    } else if (opmode == 5) {
        d[dreg] = (static_cast<uint32_t>(mem_.read8(addr)) << 24) |
                  (static_cast<uint32_t>(mem_.read8(addr + 2)) << 16) |
                  (static_cast<uint32_t>(mem_.read8(addr + 4)) << 8) |
                  mem_.read8(addr + 6);
    } else if (opmode == 6) {
        mem_.write8(addr, static_cast<uint8_t>((d[dreg] >> 8) & 0xFF));
        mem_.write8(addr + 2, static_cast<uint8_t>(d[dreg] & 0xFF));
    } else if (opmode == 7) {
        mem_.write8(addr, static_cast<uint8_t>((d[dreg] >> 24) & 0xFF));
        mem_.write8(addr + 2, static_cast<uint8_t>((d[dreg] >> 16) & 0xFF));
        mem_.write8(addr + 4, static_cast<uint8_t>((d[dreg] >> 8) & 0xFF));
        mem_.write8(addr + 6, static_cast<uint8_t>(d[dreg] & 0xFF));
    }
}

void M68kCPU::execGroup0Misc(uint16_t op) {
    uint8_t mode  = (op >> 3) & 7;
    uint8_t reg   = op & 7;
    uint8_t subop = (op >> 8) & 0xF;
    int sz = decodeSize2((op >> 6) & 3);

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

    if (sz == 0) {
        if (op == 0x0CFC || op == 0x0EFC) {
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
        if (subop == 0xA || subop == 0xC || subop == 0xE) {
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
        if (subop == 0x0 || subop == 0x2 || subop == 0x4) {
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

    if (mode == 7 && reg == 4) {
        uint16_t imm = fetch16();
        if (sz == 1) {
            uint8_t ccr = sr & 0xFF;
            if (subop == 0x0) ccr |= (imm & 0xFF);
            else if (subop == 0x2) ccr &= (imm & 0xFF);
            else if (subop == 0xA) ccr ^= (imm & 0xFF);
            sr = (sr & 0xFF00) | (ccr & 0x1F);
        } else {
            if (subop == 0x0) sr |= imm;
            else if (subop == 0x2) sr &= imm;
            else if (subop == 0xA) sr ^= imm;
        }
    }
}

void M68kCPU::execMovem(uint16_t op) {
    uint8_t mode = (op >> 3) & 7;
    uint8_t reg  = op & 7;
    bool toReg   = (op & 0x0400) != 0;
    int sz       = (op & 0x0040) ? 4 : 2;
    uint16_t mask = fetch16();

    if (!toReg) {
        if (mode == 4) {
            uint32_t addr = a[reg];
            if (sz == 4) {
                for (uint16_t m = mask; m; m &= static_cast<uint16_t>(m - 1)) {
                    int i = ctz16(m);
                    addr -= 4;
                    int r = 15 - i;
                    mem_.write32(addr, (r < 8) ? d[r] : a[r - 8]);
                }
            } else {
                for (uint16_t m = mask; m; m &= static_cast<uint16_t>(m - 1)) {
                    int i = ctz16(m);
                    addr -= 2;
                    int r = 15 - i;
                    mem_.write16(addr, static_cast<uint16_t>((r < 8) ? d[r] : a[r - 8]));
                }
            }
            a[reg] = addr;
        } else {
            uint32_t addr = calcEffectiveAddr(mode, reg);
            if (sz == 4) {
                for (uint16_t m = mask; m; m &= static_cast<uint16_t>(m - 1)) {
                    int i = ctz16(m);
                    mem_.write32(addr, (i < 8) ? d[i] : a[i - 8]);
                    addr += 4;
                }
            } else {
                for (uint16_t m = mask; m; m &= static_cast<uint16_t>(m - 1)) {
                    int i = ctz16(m);
                    mem_.write16(addr, static_cast<uint16_t>((i < 8) ? d[i] : a[i - 8]));
                    addr += 2;
                }
            }
        }
    } else {
        uint32_t addr = (mode == 3) ? a[reg] : calcEffectiveAddr(mode, reg);
        if (sz == 4) {
            for (uint16_t m = mask; m; m &= static_cast<uint16_t>(m - 1)) {
                int i = ctz16(m);
                uint32_t val = mem_.read32(addr);
                if (i < 8) d[i] = val; else a[i - 8] = val;
                addr += 4;
            }
        } else {
            for (uint16_t m = mask; m; m &= static_cast<uint16_t>(m - 1)) {
                int i = ctz16(m);
                uint32_t val = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(mem_.read16(addr))));
                if (i < 8) d[i] = val; else a[i - 8] = val;
                addr += 2;
            }
        }
        if (mode == 3) a[reg] = addr;
    }
}

void M68kCPU::execGroup4Misc(uint16_t op) {
    uint8_t mode = (op >> 3) & 7;
    uint8_t reg  = op & 7;

    if ((op & 0x01C0) == 0x01C0 && mode != 0 && mode != 1 && mode != 3 && mode != 4) {
        a[(op >> 9) & 7] = calcEffectiveAddr(mode, reg);
        return;
    }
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
    if ((op & 0xFFF0) == 0x4E40) return;
    if ((op & 0xFFF8) == 0x4E60) { usp = a[reg]; return; }
    if ((op & 0xFFF8) == 0x4E68) { a[reg] = usp; return; }
    if (op == 0x4E70 || op == 0x4E71 || op == 0x4E76) return;
    if (op == 0x4E72) { sr = fetch16(); halted = true; return; }
    if (op == 0x4E73) { sr = pop16(); pc = pop32() & 0x00FFFFFFu; return; }
    if (op == 0x4E74) { int16_t disp = static_cast<int16_t>(fetch16()); uint32_t ret = pop32(); a[7] += disp; pc = ret & 0x00FFFFFFu; return; }
    if (op == 0x4E75) { pc = pop32() & 0x00FFFFFFu; return; }
    if (op == 0x4E77) { uint16_t c = pop16(); sr = (sr & 0xFF00) | (c & 0x1F); pc = pop32() & 0x00FFFFFFu; return; }
    if (op == 0x4E7A || op == 0x4E7B) { (void)fetch16(); return; }
    if ((op & 0xFFC0) == 0x4E80) { uint32_t t = calcEffectiveAddr(mode, reg); push32(pc); pc = t & 0x00FFFFFFu; return; }
    if ((op & 0xFFC0) == 0x4EC0) { pc = calcEffectiveAddr(mode, reg) & 0x00FFFFFFu; return; }
    if ((op & 0xFB80) == 0x4880 && mode != 0) { execMovem(op); return; }
    if ((op & 0xFFF8) == 0x49C0) {
        uint32_t v = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(d[reg] & 0xFF)));
        d[reg] = v;
        sr = setNZ_L(sr, v);
        return;
    }
    if ((op & 0xFFF8) == 0x4808) {
        int32_t disp = static_cast<int32_t>(fetch32());
        push32(a[reg]); a[reg] = a[7]; a[7] += disp;
        return;
    }
    if ((op & 0xFFC0) == 0x4C00) {
        uint16_t ext = fetch16();
        EA ea = decodeEA(mode, reg, 4);
        uint32_t src = readEA(ea, 4);
        int dl = (ext >> 12) & 7, dh = ext & 7;
        bool isSigned = (ext & 0x0800) != 0, is64 = (ext & 0x0400) != 0;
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
    if ((op & 0xFFC0) == 0x4C40) {
        uint16_t ext = fetch16();
        EA ea = decodeEA(mode, reg, 4);
        uint32_t divisor = readEA(ea, 4);
        int dq = (ext >> 12) & 7, dr = ext & 7;
        bool isSigned = (ext & 0x0800) != 0, is64 = (ext & 0x0400) != 0;
        setFlag(sr::C, false);
        if (divisor == 0) { setFlag(sr::V, true); return; }
        if (isSigned) {
            int64_t dividend = is64
                ? ((static_cast<int64_t>(static_cast<int32_t>(d[dr])) << 32) | static_cast<uint32_t>(d[dq]))
                : static_cast<int64_t>(static_cast<int32_t>(d[dq]));
            int32_t sdiv = static_cast<int32_t>(divisor);
            if (dividend == INT64_MIN && sdiv == -1) { setFlag(sr::V, true); return; }
            int64_t q = dividend / sdiv;
            int64_t r = dividend % sdiv;
            if (q < INT32_MIN || q > INT32_MAX) { setFlag(sr::V, true); return; }
            if (dr != dq) d[dr] = static_cast<uint32_t>(static_cast<int32_t>(r));
            d[dq] = static_cast<uint32_t>(static_cast<int32_t>(q));
            setNZ(d[dq], 4);
        } else {
            uint64_t dividend = is64 ? ((static_cast<uint64_t>(d[dr]) << 32) | d[dq]) : static_cast<uint64_t>(d[dq]);
            uint64_t q = dividend / divisor, r = dividend % divisor;
            if (q > 0xFFFFFFFFull) { setFlag(sr::V, true); return; }
            if (dr != dq) d[dr] = static_cast<uint32_t>(r);
            d[dq] = static_cast<uint32_t>(q);
            setNZ(d[dq], 4);
        }
        return;
    }
    if ((op & 0xFFF8) == 0x4848) return; // BKPT
    if ((op & 0xFFC0) == 0x4840) { push32(calcEffectiveAddr(mode, reg)); return; } // PEA
    if ((op & 0xFFC0) == 0x4800) { // NBCD
        EA ea = decodeEA(mode, reg, 1);
        uint8_t v = static_cast<uint8_t>(readEA(ea, 1));
        int res = 0 - (v & 0xF) - (flagX() ? 1 : 0);
        int borrow = 0; if (res < 0) { res += 10; borrow = 1; }
        int hi = 0 - ((v >> 4) & 0xF) - borrow;
        bool c = false; if (hi < 0) { hi += 10; c = true; }
        uint8_t out = static_cast<uint8_t>(((hi & 0xF) << 4) | (res & 0xF));
        writeEA(ea, 1, out);
        setFlag(sr::C, c); setFlag(sr::X, c);
        if (out != 0) setFlag(sr::Z, false);
        return;
    }
    if ((op & 0xFFC0) == 0x40C0) { EA ea = decodeEA(mode, reg, 2); writeEA(ea, 2, sr); return; }
    if ((op & 0xFFC0) == 0x42C0) { EA ea = decodeEA(mode, reg, 2); writeEA(ea, 2, sr & 0x00FFu); return; }
    if ((op & 0xFFC0) == 0x44C0) { EA ea = decodeEA(mode, reg, 2); sr = (sr & 0xFF00) | (static_cast<uint16_t>(readEA(ea, 2)) & 0x1F); return; }
    if ((op & 0xFFC0) == 0x46C0) { EA ea = decodeEA(mode, reg, 2); sr = static_cast<uint16_t>(readEA(ea, 2)); return; }
    if (op == 0x4AFC) { lastError = "ILLEGAL instruction"; halted = true; return; }
    if ((op & 0xFFC0) == 0x4AC0) {
        EA ea = decodeEA(mode, reg, 1);
        uint8_t v = static_cast<uint8_t>(readEA(ea, 1));
        sr = setNZ_B(sr, v);
        writeEA(ea, 1, v | 0x80u);
        return;
    }
    int sz = decodeSize2((op >> 6) & 3);
    if (sz == 0) return;
    uint8_t sub = (op >> 8) & 0xF;
    EA ea = decodeEA(mode, reg, sz);
    if (sub == 0x0) writeEA(ea, sz, doSub(0, readEA(ea, sz), sz, true));
    else if (sub == 0x2) { writeEA(ea, sz, 0); sr = static_cast<uint16_t>((sr & ~0x0Fu) | sr::Z); }
    else if (sub == 0x4) writeEA(ea, sz, doSub(0, readEA(ea, sz), sz, false));
    else if (sub == 0x6) { uint32_t v = (~readEA(ea, sz)) & maskForSize(sz); writeEA(ea, sz, v); setNZ(v, sz); }
    else if (sub == 0xA) { setNZ(readEA(ea, sz), sz); }
}

void M68kCPU::execGroup8Misc(uint16_t op) {
    uint8_t dreg   = (op >> 9) & 7;
    uint8_t opmode = (op >> 6) & 7;
    uint8_t mode   = (op >> 3) & 7;
    uint8_t reg    = op & 7;

    if (opmode == 4) {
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
    uint16_t adj = fetch16();
    if (opmode == 5) {
        uint16_t src = (mode == 0) ? static_cast<uint16_t>(d[reg] & 0xFFFFu) : (a[reg] -= 2, mem_.read16(a[reg]));
        uint16_t sum = static_cast<uint16_t>(src + adj);
        uint8_t packed = static_cast<uint8_t>(((sum >> 4) & 0xF0u) | (sum & 0x0Fu));
        if (mode == 0) d[dreg] = (d[dreg] & ~0xFFu) | packed;
        else { a[dreg] -= (dreg == 7 ? 2 : 1); mem_.write8(a[dreg], packed); }
    } else {
        uint8_t src = (mode == 0) ? static_cast<uint8_t>(d[reg] & 0xFFu) : (a[reg] -= (reg == 7 ? 2 : 1), mem_.read8(a[reg]));
        uint16_t unp = static_cast<uint16_t>((((static_cast<uint16_t>(src) & 0xF0u) << 4) | (src & 0x0Fu)) + adj);
        if (mode == 0) d[dreg] = (d[dreg] & 0xFFFF0000u) | unp;
        else { a[dreg] -= 2; mem_.write16(a[dreg], unp); }
    }
}

void M68kCPU::execAbcd(uint16_t op) {
    uint8_t dreg = (op >> 9) & 7;
    uint8_t mode = (op >> 3) & 7;
    uint8_t reg  = op & 7;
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
}

void M68kCPU::execBitfield(uint16_t op) {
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
        uint32_t eaAddr = calcEffectiveAddr(mode, reg);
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
    uint32_t flagVal = fieldVal;
    if (bfOp == 7) {
        uint32_t wMask = (width == 32) ? 0xFFFFFFFFu : ((1u << width) - 1u);
        flagVal = d[dreg] & wMask;
    }
    setFlag(sr::N, (flagVal & signBit) != 0);
    setFlag(sr::Z, flagVal == 0);
    setFlag(sr::V, false);
    setFlag(sr::C, false);

    if (bfOp == 1) d[dreg] = fieldVal;
    else if (bfOp == 3) {
        if ((fieldVal & signBit) != 0 && width < 32) fieldVal |= (~0u << width);
        d[dreg] = fieldVal;
    } else if (bfOp == 5) {
        int found = width;
        for (int i = 0; i < width; ++i) {
            if ((fieldVal & (1u << (width - 1 - i))) != 0) { found = i; break; }
        }
        d[dreg] = static_cast<uint32_t>(offset + found);
    }
}

// Unified out-of-line slow path for all complex EAs & rare 68000/68020 ops.
// Keeping this `noinline` ensures zero stack spills in the hot threaded run() loop!
#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
void M68kCPU::execSlow(uint16_t op, uint32_t opPC) {
    uint8_t grp  = (op >> 12) & 0xFu;
    uint8_t dreg = (op >> 9) & 7u;
    uint8_t opm  = (op >> 6) & 7u;
    uint8_t mode = (op >> 3) & 7u;
    uint8_t reg  = op & 7u;

    switch (grp) {
        case 0x0: {
            if (op == 0x0000) {
                uint64_t curInsn = totalInstructions;
                if (lastZeroInsn_ + 1u == curInsn) {
                    if (++zeroOpRun_ >= 32u) {
                        faultZeroRun(opPC);
                        return;
                    }
                } else {
                    zeroOpRun_ = 1u;
                }
                lastZeroInsn_ = curInsn;
            }
            if (op & 0x0100u) {
                if (mode == 1) { execMovep(op); return; }
                uint8_t bitOp = (op >> 6) & 3u;
                int sz = (mode == 0) ? 4 : 1;
                uint32_t mask = 1u << (d[dreg] & ((sz == 4) ? 31u : 7u));
                EA ea = decodeEA(mode, reg, sz);
                uint32_t val = readEA(ea, sz);
                setFlag(sr::Z, (val & mask) == 0);
                if (bitOp == 1) writeEA(ea, sz, val ^ mask);
                else if (bitOp == 2) writeEA(ea, sz, val & ~mask);
                else if (bitOp == 3) writeEA(ea, sz, val | mask);
                return;
            }
            if ((op & 0x0F00u) == 0x0800u) {
                uint8_t bitOp = (op >> 6) & 3u;
                uint16_t imm = fetch16();
                int sz = (mode == 0) ? 4 : 1;
                uint32_t mask = 1u << (imm & ((sz == 4) ? 31u : 7u));
                EA ea = decodeEA(mode, reg, sz);
                uint32_t val = readEA(ea, sz);
                setFlag(sr::Z, (val & mask) == 0);
                if (bitOp == 1) writeEA(ea, sz, val ^ mask);
                else if (bitOp == 2) writeEA(ea, sz, val & ~mask);
                else if (bitOp == 3) writeEA(ea, sz, val | mask);
                return;
            }
            uint8_t subop = (op >> 8) & 0xFu;
            int sz = decodeSize2((op >> 6) & 3u);
            if ((subop == 0xE && sz != 0) || sz == 0 || (mode == 7 && reg == 4)) {
                execGroup0Misc(op);
                return;
            }
            uint32_t imm = (sz == 4) ? fetch32() : (fetch16() & maskForSize(sz));
            EA ea = decodeEA(mode, reg, sz);
            uint32_t val = readEA(ea, sz);
            if (subop == 0x0) { uint32_t r = (val | imm) & maskForSize(sz); writeEA(ea, sz, r); setNZ(r, sz); }
            else if (subop == 0x2) { uint32_t r = (val & imm) & maskForSize(sz); writeEA(ea, sz, r); setNZ(r, sz); }
            else if (subop == 0x4) { writeEA(ea, sz, doSub(val, imm, sz, false)); }
            else if (subop == 0x6) { writeEA(ea, sz, doAdd(val, imm, sz, false)); }
            else if (subop == 0xA) { uint32_t r = (val ^ imm) & maskForSize(sz); writeEA(ea, sz, r); setNZ(r, sz); }
            else if (subop == 0xC) { doSub(val, imm, sz, false, false); }
            return;
        }
        case 0x1:
        case 0x2:
        case 0x3: {
            int sz = (grp == 1) ? 1 : (grp == 3 ? 2 : 4);
            EA src = decodeEA(mode, reg, sz);
            uint32_t val = readEA(src, sz);
            if (opm == 1) {
                a[dreg] = (sz == 2) ? static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(val & 0xFFFF))) : val;
            } else {
                EA dst = decodeEA(opm, dreg, sz);
                writeEA(dst, sz, val);
                setNZ(val, sz);
            }
            return;
        }
        case 0x4:
            execGroup4Misc(op);
            return;
        case 0x5: {
            if (((op >> 6) & 3u) == 3u) {
                if (mode == 7 && (reg == 2 || reg == 3 || reg == 4)) {
                    uint32_t trapOp = 0u;
                    if (reg == 2) trapOp = fetch16();
                    else if (reg == 3) trapOp = fetch32();
                    if (evalCond((op >> 8) & 0xFu)) {
                        ++trapccCount;
                        lastTrapccPc = opPC;
                        lastTrapccOperand = trapOp;
                    }
                } else {
                    EA ea = decodeEA(mode, reg, 1);
                    writeEA(ea, 1, evalCond((op >> 8) & 0xFu) ? 0xFFu : 0x00u);
                }
                return;
            }
            int sz = decodeSize2((op >> 6) & 3u);
            uint32_t imm = (dreg == 0) ? 8u : dreg;
            EA ea = decodeEA(mode, reg, sz);
            uint32_t val = readEA(ea, sz);
            writeEA(ea, sz, (op & 0x0100u) ? doSub(val, imm, sz, false) : doAdd(val, imm, sz, false));
            return;
        }
        case 0x6: {
            uint8_t cc = (op >> 8) & 0xFu;
            uint32_t basePC = pc;
            int32_t disp = static_cast<int32_t>(fetch32()); // only disp==-1 reaches slow path
            if (cc == 0u || evalCond(cc)) {
                pc = (basePC + disp) & 0x00FFFFFFu;
            }
            return;
        }
        case 0x8: {
            if (opm == 3) {
                EA ea = decodeEA(mode, reg, 2);
                uint16_t divisor = static_cast<uint16_t>(readEA(ea, 2));
                setFlag(sr::C, false);
                if (divisor == 0) { setFlag(sr::V, true); return; }
                uint32_t q = d[dreg] / divisor, r = d[dreg] % divisor;
                if (q > 0xFFFFu) { setFlag(sr::V, true); return; }
                d[dreg] = (r << 16) | (q & 0xFFFFu);
                sr = setNZ_W(sr, static_cast<uint16_t>(q));
                return;
            }
            if (opm == 7) {
                EA ea = decodeEA(mode, reg, 2);
                int16_t divisor = static_cast<int16_t>(readEA(ea, 2));
                setFlag(sr::C, false);
                if (divisor == 0) { setFlag(sr::V, true); return; }
                int32_t dividend = static_cast<int32_t>(d[dreg]);
                int32_t q = dividend / divisor, r = dividend % divisor;
                if (q < -32768 || q > 32767) { setFlag(sr::V, true); return; }
                d[dreg] = ((static_cast<uint32_t>(r) & 0xFFFFu) << 16) | (static_cast<uint32_t>(q) & 0xFFFFu);
                sr = setNZ_W(sr, static_cast<uint16_t>(q));
                return;
            }
            if ((opm == 4 || opm == 5 || opm == 6) && (mode == 0 || mode == 1)) {
                execGroup8Misc(op);
                return;
            }
            int sz = decodeSize2(opm & 3u);
            EA ea = decodeEA(mode, reg, sz);
            uint32_t m = maskForSize(sz);
            uint32_t res = (readEA(ea, sz) | (d[dreg] & m)) & m;
            if (opm < 4) d[dreg] = (d[dreg] & ~m) | res;
            else writeEA(ea, sz, res);
            setNZ(res, sz);
            return;
        }
        case 0x9: {
            if (opm == 3 || opm == 7) {
                int sz = (opm == 3) ? 2 : 4;
                EA ea = decodeEA(mode, reg, sz);
                uint32_t src = readEA(ea, sz);
                if (sz == 2) src = static_cast<uint32_t>(signExtend(src, 2));
                a[dreg] -= src;
                return;
            }
            if ((op & 0x0130u) == 0x0100u && (mode == 0 || mode == 1)) {
                int sz = decodeSize2(opm & 3u);
                if (mode == 0) {
                    uint32_t m = maskForSize(sz);
                    d[dreg] = (d[dreg] & ~m) | doSub(d[dreg], d[reg], sz, true);
                } else {
                    a[reg] -= (sz == 1 && reg == 7) ? 2u : static_cast<uint32_t>(sz);
                    a[dreg] -= (sz == 1 && dreg == 7) ? 2u : static_cast<uint32_t>(sz);
                    uint32_t s = (sz == 1) ? mem_.read8(a[reg]) : (sz == 2 ? mem_.read16(a[reg]) : mem_.read32(a[reg]));
                    uint32_t t = (sz == 1) ? mem_.read8(a[dreg]) : (sz == 2 ? mem_.read16(a[dreg]) : mem_.read32(a[dreg]));
                    uint32_t r = doSub(t, s, sz, true);
                    if (sz == 1) mem_.write8(a[dreg], static_cast<uint8_t>(r));
                    else if (sz == 2) mem_.write16(a[dreg], static_cast<uint16_t>(r));
                    else mem_.write32(a[dreg], r);
                }
                return;
            }
            int sz = decodeSize2(opm & 3u);
            EA ea = decodeEA(mode, reg, sz);
            uint32_t m = maskForSize(sz);
            if (opm < 4) d[dreg] = (d[dreg] & ~m) | doSub(d[dreg], readEA(ea, sz), sz, false);
            else writeEA(ea, sz, doSub(readEA(ea, sz), d[dreg], sz, false));
            return;
        }
        case 0xB: {
            if (opm == 3 || opm == 7) {
                int sz = (opm == 3) ? 2 : 4;
                EA ea = decodeEA(mode, reg, sz);
                uint32_t src = readEA(ea, sz);
                if (sz == 2) src = static_cast<uint32_t>(signExtend(src, 2));
                subFast<4, false>(a[dreg], src, sr);
                return;
            }
            if (opm < 3) {
                int sz = decodeSize2(opm);
                EA ea = decodeEA(mode, reg, sz);
                doSub(d[dreg], readEA(ea, sz), sz, false, false);
                return;
            }
            if (mode == 1) {
                int sz = decodeSize2(opm & 3u);
                uint32_t s = (sz == 1) ? mem_.read8(a[reg]) : (sz == 2 ? mem_.read16(a[reg]) : mem_.read32(a[reg]));
                a[reg] += (sz == 1 && reg == 7) ? 2u : static_cast<uint32_t>(sz);
                uint32_t t = (sz == 1) ? mem_.read8(a[dreg]) : (sz == 2 ? mem_.read16(a[dreg]) : mem_.read32(a[dreg]));
                a[dreg] += (sz == 1 && dreg == 7) ? 2u : static_cast<uint32_t>(sz);
                doSub(t, s, sz, false, false);
                return;
            }
            int sz = decodeSize2(opm & 3u);
            EA ea = decodeEA(mode, reg, sz);
            uint32_t m = maskForSize(sz);
            uint32_t res = (readEA(ea, sz) ^ (d[dreg] & m)) & m;
            writeEA(ea, sz, res);
            setNZ(res, sz);
            return;
        }
        case 0xC: {
            if (opm == 3) {
                EA ea = decodeEA(mode, reg, 2);
                uint32_t res = (d[dreg] & 0xFFFFu) * (readEA(ea, 2) & 0xFFFFu);
                d[dreg] = res;
                sr = setNZ_L(sr, res);
                return;
            }
            if (opm == 7) {
                EA ea = decodeEA(mode, reg, 2);
                uint32_t res = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(d[dreg] & 0xFFFF)) *
                                                     static_cast<int32_t>(static_cast<int16_t>(readEA(ea, 2) & 0xFFFF)));
                d[dreg] = res;
                sr = setNZ_L(sr, res);
                return;
            }
            if ((op & 0x01F8u) == 0x0140u) { std::swap(d[dreg], d[reg]); return; }
            if ((op & 0x01F8u) == 0x0148u) { std::swap(a[dreg], a[reg]); return; }
            if ((op & 0x01F8u) == 0x0188u) { std::swap(d[dreg], a[reg]); return; }
            if (opm == 4 && (mode == 0 || mode == 1)) { execAbcd(op); return; }
            int sz = decodeSize2(opm & 3u);
            EA ea = decodeEA(mode, reg, sz);
            uint32_t m = maskForSize(sz);
            uint32_t res = (readEA(ea, sz) & (d[dreg] & m)) & m;
            if (opm < 4) d[dreg] = (d[dreg] & ~m) | res;
            else writeEA(ea, sz, res);
            setNZ(res, sz);
            return;
        }
        case 0xD: {
            if (opm == 3 || opm == 7) {
                int sz = (opm == 3) ? 2 : 4;
                EA ea = decodeEA(mode, reg, sz);
                uint32_t src = readEA(ea, sz);
                if (sz == 2) src = static_cast<uint32_t>(signExtend(src, 2));
                a[dreg] += src;
                return;
            }
            if ((op & 0x0130u) == 0x0100u && (mode == 0 || mode == 1)) {
                int sz = decodeSize2(opm & 3u);
                if (mode == 0) {
                    uint32_t m = maskForSize(sz);
                    d[dreg] = (d[dreg] & ~m) | doAdd(d[dreg], d[reg], sz, true);
                } else {
                    a[reg] -= (sz == 1 && reg == 7) ? 2u : static_cast<uint32_t>(sz);
                    a[dreg] -= (sz == 1 && dreg == 7) ? 2u : static_cast<uint32_t>(sz);
                    uint32_t s = (sz == 1) ? mem_.read8(a[reg]) : (sz == 2 ? mem_.read16(a[reg]) : mem_.read32(a[reg]));
                    uint32_t t = (sz == 1) ? mem_.read8(a[dreg]) : (sz == 2 ? mem_.read16(a[dreg]) : mem_.read32(a[dreg]));
                    uint32_t r = doAdd(t, s, sz, true);
                    if (sz == 1) mem_.write8(a[dreg], static_cast<uint8_t>(r));
                    else if (sz == 2) mem_.write16(a[dreg], static_cast<uint16_t>(r));
                    else mem_.write32(a[dreg], r);
                }
                return;
            }
            int sz = decodeSize2(opm & 3u);
            EA ea = decodeEA(mode, reg, sz);
            uint32_t m = maskForSize(sz);
            if (opm < 4) d[dreg] = (d[dreg] & ~m) | doAdd(d[dreg], readEA(ea, sz), sz, false);
            else writeEA(ea, sz, doAdd(readEA(ea, sz), d[dreg], sz, false));
            return;
        }
        case 0xE: {
            if (op & 0x0800u) { execBitfield(op); return; }
            bool isLeft = (op & 0x0100u) != 0;
            uint8_t type = (op >> 9) & 3u;
            EA ea = decodeEA(mode, reg, 2);
            uint16_t val = static_cast<uint16_t>(readEA(ea, 2));
            uint16_t res = val;
            bool lastOut = false, ovf = false;
            if (type == 0) {
                if (isLeft) { bool os = (val & 0x8000u) != 0; lastOut = os; res = static_cast<uint16_t>(val << 1); ovf = (((res & 0x8000u) != 0) != os); }
                else { lastOut = (val & 1u) != 0; res = static_cast<uint16_t>(static_cast<int16_t>(val) >> 1); }
            } else if (type == 1) {
                if (isLeft) { lastOut = (val & 0x8000u) != 0; res = static_cast<uint16_t>(val << 1); }
                else { lastOut = (val & 1u) != 0; res = static_cast<uint16_t>(val >> 1); }
            } else if (type == 2) {
                bool ox = (sr & sr::X) != 0;
                if (isLeft) { lastOut = (val & 0x8000u) != 0; res = static_cast<uint16_t>((val << 1) | (ox ? 1u : 0u)); }
                else { lastOut = (val & 1u) != 0; res = static_cast<uint16_t>((val >> 1) | (ox ? 0x8000u : 0u)); }
            } else {
                if (isLeft) { lastOut = (val & 0x8000u) != 0; res = static_cast<uint16_t>((val << 1) | (lastOut ? 1u : 0u)); }
                else { lastOut = (val & 1u) != 0; res = static_cast<uint16_t>((val >> 1) | (lastOut ? 0x8000u : 0u)); }
            }
            writeEA(ea, 2, res);
            uint16_t cxMask = (type == 3) ? 0x0Fu : 0x1Fu;
            uint16_t cxVal  = lastOut ? ((type == 3) ? sr::C : (sr::C | sr::X)) : 0u;
            sr = static_cast<uint16_t>((sr & ~cxMask) | cxVal | (ovf ? sr::V : 0u) |
                                       (res == 0 ? sr::Z : 0u) | ((res >> 12) & sr::N));
            return;
        }
        case 0xF:
            faultFLine(op, opPC);
            return;
    }
}

// =========================================================================
// Lean, Zero-Spill Threaded Execution Loop (run & step)
// =========================================================================

bool M68kCPU::checkWatchpoints() {
    for (auto& wp : watchpoints_) {
        uint32_t cur = mem_.read32(wp.addr);
        if (cur != wp.lastVal) {
            hitWatchpoint = true;
            lastWatchpointAddr = wp.addr;
            lastWatchpointOldVal = wp.lastVal;
            lastWatchpointNewVal = cur;
            wp.lastVal = cur;
            return true;
        }
    }
    return false;
}

int M68kCPU::step() {
    if (halted) return 0;
    hitBreakpoint = false;
    hitWatchpoint = false;
    if (CM_UNLIKELY(profilerEnabled_)) {
        ++profileSamples_[pc & 0x00FFFFFFu];
        ++profileTotalSamples_;
    }
    int ran = runHot(1);
    if (ran > 0 && CM_UNLIKELY(!watchpoints_.empty())) {
        checkWatchpoints();
    }
    return ran > 0 ? 8 : 0;
}

int M68kCPU::runWithDebugTraps(int maxInstructions) {
    if (halted || maxInstructions <= 0) return 0;
    yieldRequested = false;
    hitBreakpoint = false;
    hitTempBreakpoint = false;
    hitWatchpoint = false;
    const uint32_t startPc = pc & 0x00FFFFFFu;
    const bool hasBps = !breakpoints_.empty();
    const bool hasWps = !watchpoints_.empty();
    const bool doProf = profilerEnabled_;
    int totalRan = 0;
    for (int i = 0; i < maxInstructions && !halted && !yieldRequested; ++i) {
        uint32_t curPc = pc & 0x00FFFFFFu;
        if ((i > 0 || curPc != startPc) &&
            ((tempBreakpoint_ != 0u && curPc == tempBreakpoint_) ||
             (hasBps && breakpoints_.count(curPc) != 0u))) {
            hitBreakpoint = true;
            lastBreakpointPc = curPc;
            if (tempBreakpoint_ != 0u && curPc == tempBreakpoint_) {
                tempBreakpoint_ = 0u;      // one-shot Run to Cursor
                hitTempBreakpoint = true;
            }
            dbgStopLatched_ = true;
            break;
        }
        if (doProf) {
            ++profileSamples_[curPc];
            ++profileTotalSamples_;
        }
        int ran = runHot(1);
        totalRan += ran;
        if (ran == 0) break;
        if (hasWps && checkWatchpoints()) {
            dbgStopLatched_ = true;
            break;
        }
    }
    return totalRan;
}

int M68kCPU::run(int maxInstructions) {
    if (halted || maxInstructions <= 0) return 0;
    // Hold position on an unacknowledged breakpoint/watchpoint stop so host frame loops that call
    // run() repeatedly can't slip past it; the debugger acknowledges by clearing hitBreakpoint /
    // hitWatchpoint. (One branch per run() call -- zero per-instruction overhead.)
    if (CM_UNLIKELY(dbgStopLatched_)) {
        if (hitBreakpoint || hitWatchpoint) return 0;
        dbgStopLatched_ = false;
    }
    if (CM_UNLIKELY(!breakpoints_.empty() || tempBreakpoint_ != 0u || !watchpoints_.empty() || profilerEnabled_)) {
        return runWithDebugTraps(maxInstructions);
    }
    return runHot(maxInstructions);
}

std::vector<std::pair<uint32_t, uint64_t>> M68kCPU::topHotspots(size_t maxCount) const {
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

int M68kCPU::runHot(int maxInstructions) {
    if (halted || maxInstructions <= 0) return 0;
    yieldRequested = false;

    const uint8_t* const ram = mem_.rawRam();
    static constexpr uint32_t kCodeLimit = RAM_SIZE + ROM_SIZE;

    uint32_t lpc = pc & 0x00FFFFFFu;
    uint16_t lsr = sr;
    uint32_t ltp = tracePos;
    int rem = maxInstructions;
    int flushRem = maxInstructions;

    #define M68K_VALIDATE_PC_OR_RET() do { \
        if (CM_UNLIKELY((lpc - 0x100u) >= (kCodeLimit - 0x100u) || (lpc & 1u) != 0u)) { \
            int done_ = flushRem - rem; \
            pc = lpc; sr = lsr; tracePos = ltp; \
            totalInstructions += static_cast<uint64_t>(done_); \
            totalCycles += static_cast<uint64_t>(done_) * 8u; \
            faultInvalidPC(lpc); \
            return maxInstructions - rem; \
        } \
    } while (0)

    #define M68K_FETCH16(dst) do { uint16_t raw16_; std::memcpy(&raw16_, ram + lpc, 2); lpc += 2u; (dst) = detail::be16(raw16_); } while (0)
    #define M68K_FETCH32(dst) do { uint32_t raw32_; std::memcpy(&raw32_, ram + lpc, 4); lpc += 4u; (dst) = detail::be32(raw32_); } while (0)

    M68K_VALIDATE_PC_OR_RET();

    uint16_t op = 0;
    uint32_t opPC = 0;

#if (defined(__GNUC__) || defined(__clang__)) && !defined(__EMSCRIPTEN__) && !defined(M68K_FORCE_SWITCH_LOOP)
    static const void* const kJumpTable[FOP_COUNT] = {
        &&L_SLOW, &&L_NOP, &&L_RTS, &&L_ATRAP,
        &&L_MOVE_B_D_D, &&L_MOVE_W_D_D, &&L_MOVE_L_D_D,
        &&L_MOVE_B_POST_POST, &&L_MOVE_W_POST_POST, &&L_MOVE_L_POST_POST,
        &&L_MOVE_B_POST_D, &&L_MOVE_W_POST_D, &&L_MOVE_L_POST_D,
        &&L_MOVE_B_IND_D, &&L_MOVE_W_IND_D, &&L_MOVE_L_IND_D,
        &&L_MOVE_B_D_IND, &&L_MOVE_W_D_IND, &&L_MOVE_L_D_IND,
        &&L_MOVE_B_D_POST, &&L_MOVE_W_D_POST, &&L_MOVE_L_D_POST,
        &&L_MOVE_W_D_PRE, &&L_MOVE_L_D_PRE,
        &&L_MOVE_A_D, &&L_MOVE_A_PRE, &&L_MOVE_DISP_PRE,
        &&L_MOVE_B_DISP_D, &&L_MOVE_W_DISP_D, &&L_MOVE_L_DISP_D,
        &&L_MOVE_B_D_DISP, &&L_MOVE_W_D_DISP, &&L_MOVE_L_D_DISP,
        &&L_MOVE_D_IDX, &&L_MOVE_IDX_D,
        &&L_MOVE_W_IMM_D, &&L_MOVE_L_IMM_D,
        &&L_MOVE_W_IMM_PUSH, &&L_MOVE_L_IMM_PUSH,
        &&L_MOVEA_L_IMM, &&L_MOVEA_DISP, &&L_MOVEA_IND, &&L_MOVEA_POST, &&L_MOVEA_REG, &&L_MOVEA_IDX,
        &&L_MOVEQ, &&L_ADDQ_SUBQ_A, &&L_ADDQ_SUBQ_D,
        &&L_DBRA, &&L_DBCC, &&L_BRA_S, &&L_BRA_W, &&L_BSR, &&L_BCC_S, &&L_BCC_W,
        &&L_LEA_DISP, &&L_PEA_DISP, &&L_LINK_W, &&L_UNLK,
        &&L_JSR_ABS_L, &&L_JSR_PC, &&L_JSR_DISP, &&L_JMP_ABS_L, &&L_JMP_IND,
        &&L_MOVEM_L_PUSH, &&L_MOVEM_L_POP, &&L_MULL_REG, &&L_DIVL_REG,
        &&L_EXT, &&L_SWAP, &&L_TST_D, &&L_TST_DISP, &&L_CLR_D, &&L_NEG_D, &&L_NOT_D,
        &&L_CMPI_D, &&L_ALU_IMM_D, &&L_ADD_DD, &&L_ADD_DISP_D, &&L_SUB_DD, &&L_SUB_DISP_D, &&L_ADDA_SUBA_REG,
        &&L_CMP_DD, &&L_CMP_POST_D, &&L_CMP_DISP_D,
        &&L_AND_DD, &&L_OR_DD, &&L_EOR_DD, &&L_MULS_DD, &&L_SHIFT_REG
    };

    #define M68K_DISPATCH() do { \
        if (CM_UNLIKELY(rem <= 0)) goto L_DONE; \
        opPC = lpc; \
        if (CM_UNLIKELY(lpc >= kCodeLimit - 1u)) { M68K_VALIDATE_PC_OR_RET(); } \
        uint16_t raw_; \
        std::memcpy(&raw_, ram + lpc, 2); \
        lpc += 2u; \
        op = detail::be16(raw_); \
        traceBuf[ltp++ & 15u] = {opPC, op}; \
        rem--; \
        goto *kJumpTable[gFastOp[op]]; \
    } while (0)

    #define M68K_DISPATCH_CHECK_PC() do { \
        if (CM_UNLIKELY((lpc - 0x100u) >= (kCodeLimit - 0x100u) || (lpc & 1u) != 0u)) { \
            if (rem <= 0) goto L_DONE; \
            M68K_VALIDATE_PC_OR_RET(); \
        } \
        M68K_DISPATCH(); \
    } while (0)

    #define M68K_CASE(name) L_##name:
    M68K_DISPATCH();
#else
    #define M68K_DISPATCH() goto L_LOOP_NEXT
    #define M68K_DISPATCH_CHECK_PC() goto L_LOOP_CHECK_PC
    #define M68K_CASE(name) case FOP_##name:
L_LOOP_CHECK_PC:
    M68K_VALIDATE_PC_OR_RET();
L_LOOP_NEXT:
    if (rem <= 0) goto L_DONE;
    opPC = lpc;
    if (lpc >= kCodeLimit - 1u) { M68K_VALIDATE_PC_OR_RET(); }
    { uint16_t raw_; std::memcpy(&raw_, ram + lpc, 2); lpc += 2u; op = detail::be16(raw_); }
    traceBuf[ltp++ & 15u] = {opPC, op};
    rem--;
    switch (gFastOp[op]) {
#endif

    M68K_CASE(SLOW) {
    L_SLOW_FALLBACK:
        int done_ = flushRem - rem;
        pc = lpc;
        sr = lsr;
        tracePos = ltp;
        totalInstructions += static_cast<uint64_t>(done_);
        totalCycles += static_cast<uint64_t>(done_) * 8u;
        flushRem = rem;
        execSlow(op, opPC);
        lpc = pc & 0x00FFFFFFu;
        lsr = sr;
        if (halted) goto L_DONE;
        M68K_DISPATCH_CHECK_PC();
    }

    M68K_CASE(NOP) { M68K_DISPATCH(); }

    M68K_CASE(RTS) {
        uint32_t sp = a[7];
        a[7] = sp + 4u;
        lpc = mem_.read32(sp) & 0x00FFFFFFu;
        M68K_DISPATCH_CHECK_PC();
    }

    M68K_CASE(ATRAP) {
        if (CM_LIKELY(static_cast<bool>(trapHandler_))) {
            int done_ = flushRem - rem;
            pc = lpc;
            sr = lsr;
            tracePos = ltp;
            totalInstructions += static_cast<uint64_t>(done_);
            totalCycles += static_cast<uint64_t>(done_) * 8u;
            flushRem = rem;
            trapHandler_(op, *this);
            lpc = pc & 0x00FFFFFFu;
            lsr = sr;
            ltp = tracePos;
            if (halted || yieldRequested) goto L_DONE;
            M68K_DISPATCH_CHECK_PC();
        } else {
            lastError = "Unhandled A-line trap";
            halted = true;
            goto L_DONE;
        }
    }

    // Hot MOVE specializations
    M68K_CASE(MOVE_B_D_D) {
        uint8_t v = static_cast<uint8_t>(d[op & 7]);
        int dr = (op >> 9) & 7;
        d[dr] = (d[dr] & 0xFFFFFF00u) | v;
        lsr = setNZ_B(lsr, v);
        M68K_DISPATCH();
    }
    M68K_CASE(MOVE_W_D_D) {
        uint16_t v = static_cast<uint16_t>(d[op & 7]);
        int dr = (op >> 9) & 7;
        d[dr] = (d[dr] & 0xFFFF0000u) | v;
        lsr = setNZ_W(lsr, v);
        M68K_DISPATCH();
    }
    M68K_CASE(MOVE_L_D_D) {
        uint32_t v = d[op & 7];
        d[(op >> 9) & 7] = v;
        lsr = setNZ_L(lsr, v);
        M68K_DISPATCH();
    }
    M68K_CASE(MOVE_B_POST_POST) {
        int s = op & 7, dr = (op >> 9) & 7;
        uint32_t sa = a[s]; a[s] = sa + 1u;
        uint8_t v = mem_.read8(sa);
        uint32_t da = a[dr]; a[dr] = da + 1u;
        mem_.write8(da, v);
        lsr = setNZ_B(lsr, v);
        M68K_DISPATCH();
    }
    M68K_CASE(MOVE_W_POST_POST) {
        int s = op & 7, dr = (op >> 9) & 7;
        uint32_t sa = a[s]; a[s] = sa + 2u;
        uint16_t v = mem_.read16(sa);
        uint32_t da = a[dr]; a[dr] = da + 2u;
        mem_.write16(da, v);
        lsr = setNZ_W(lsr, v);
        M68K_DISPATCH();
    }
    M68K_CASE(MOVE_L_POST_POST) {
        int s = op & 7, dr = (op >> 9) & 7;
        uint32_t sa = a[s]; a[s] = sa + 4u;
        uint32_t v = mem_.read32(sa);
        uint32_t da = a[dr]; a[dr] = da + 4u;
        mem_.write32(da, v);
        lsr = setNZ_L(lsr, v);
        M68K_DISPATCH();
    }
    M68K_CASE(MOVE_B_POST_D) {
        int s = op & 7, dr = (op >> 9) & 7;
        uint32_t sa = a[s]; a[s] = sa + 1u;
        uint8_t v = mem_.read8(sa);
        d[dr] = (d[dr] & 0xFFFFFF00u) | v;
        lsr = setNZ_B(lsr, v);
        M68K_DISPATCH();
    }
    M68K_CASE(MOVE_W_POST_D) {
        int s = op & 7, dr = (op >> 9) & 7;
        uint32_t sa = a[s]; a[s] = sa + 2u;
        uint16_t v = mem_.read16(sa);
        d[dr] = (d[dr] & 0xFFFF0000u) | v;
        lsr = setNZ_W(lsr, v);
        M68K_DISPATCH();
    }
    M68K_CASE(MOVE_L_POST_D) {
        int s = op & 7, dr = (op >> 9) & 7;
        uint32_t sa = a[s]; a[s] = sa + 4u;
        uint32_t v = mem_.read32(sa);
        d[dr] = v;
        lsr = setNZ_L(lsr, v);
        M68K_DISPATCH();
    }
    M68K_CASE(MOVE_B_IND_D) {
        uint8_t v = mem_.read8(a[op & 7]);
        int dr = (op >> 9) & 7;
        d[dr] = (d[dr] & 0xFFFFFF00u) | v;
        lsr = setNZ_B(lsr, v);
        M68K_DISPATCH();
    }
    M68K_CASE(MOVE_W_IND_D) {
        uint16_t v = mem_.read16(a[op & 7]);
        int dr = (op >> 9) & 7;
        d[dr] = (d[dr] & 0xFFFF0000u) | v;
        lsr = setNZ_W(lsr, v);
        M68K_DISPATCH();
    }
    M68K_CASE(MOVE_L_IND_D) {
        uint32_t v = mem_.read32(a[op & 7]);
        d[(op >> 9) & 7] = v;
        lsr = setNZ_L(lsr, v);
        M68K_DISPATCH();
    }
    M68K_CASE(MOVE_B_D_IND) {
        uint8_t v = static_cast<uint8_t>(d[op & 7]);
        mem_.write8(a[(op >> 9) & 7], v);
        lsr = setNZ_B(lsr, v);
        M68K_DISPATCH();
    }
    M68K_CASE(MOVE_W_D_IND) {
        uint16_t v = static_cast<uint16_t>(d[op & 7]);
        mem_.write16(a[(op >> 9) & 7], v);
        lsr = setNZ_W(lsr, v);
        M68K_DISPATCH();
    }
    M68K_CASE(MOVE_L_D_IND) {
        uint32_t v = d[op & 7];
        mem_.write32(a[(op >> 9) & 7], v);
        lsr = setNZ_L(lsr, v);
        M68K_DISPATCH();
    }
    M68K_CASE(MOVE_B_D_POST) {
        uint8_t v = static_cast<uint8_t>(d[op & 7]);
        int dr = (op >> 9) & 7;
        uint32_t da = a[dr]; a[dr] = da + 1u;
        mem_.write8(da, v);
        lsr = setNZ_B(lsr, v);
        M68K_DISPATCH();
    }
    M68K_CASE(MOVE_W_D_POST) {
        uint16_t v = static_cast<uint16_t>(d[op & 7]);
        int dr = (op >> 9) & 7;
        uint32_t da = a[dr]; a[dr] = da + 2u;
        mem_.write16(da, v);
        lsr = setNZ_W(lsr, v);
        M68K_DISPATCH();
    }
    M68K_CASE(MOVE_L_D_POST) {
        uint32_t v = d[op & 7];
        int dr = (op >> 9) & 7;
        uint32_t da = a[dr]; a[dr] = da + 4u;
        mem_.write32(da, v);
        lsr = setNZ_L(lsr, v);
        M68K_DISPATCH();
    }
    M68K_CASE(MOVE_W_D_PRE) {
        uint16_t v = static_cast<uint16_t>(d[op & 7]);
        int dr = (op >> 9) & 7;
        a[dr] -= 2u;
        mem_.write16(a[dr], v);
        lsr = setNZ_W(lsr, v);
        M68K_DISPATCH();
    }
    M68K_CASE(MOVE_L_D_PRE) {
        uint32_t v = d[op & 7];
        int dr = (op >> 9) & 7;
        uint32_t da = a[dr] - 4u; a[dr] = da;
        mem_.write32(da, v);
        lsr = setNZ_L(lsr, v);
        M68K_DISPATCH();
    }
    M68K_CASE(MOVE_A_D) {
        int dr = (op >> 9) & 7, srR = op & 7;
        if (op & 0x1000u) {
            uint16_t v = static_cast<uint16_t>(a[srR]);
            d[dr] = (d[dr] & 0xFFFF0000u) | v;
            lsr = setNZ_W(lsr, v);
        } else {
            uint32_t v = a[srR];
            d[dr] = v;
            lsr = setNZ_L(lsr, v);
        }
        M68K_DISPATCH();
    }
    M68K_CASE(MOVE_A_PRE) {
        int dr = (op >> 9) & 7, srR = op & 7;
        if (op & 0x1000u) {
            uint16_t v = static_cast<uint16_t>(a[srR]);
            uint32_t da = a[dr] - 2u; a[dr] = da;
            mem_.write16(da, v);
            lsr = setNZ_W(lsr, v);
        } else {
            uint32_t v = a[srR];
            uint32_t da = a[dr] - 4u; a[dr] = da;
            mem_.write32(da, v);
            lsr = setNZ_L(lsr, v);
        }
        M68K_DISPATCH();
    }
    M68K_CASE(MOVE_DISP_PRE) {
        uint16_t dw; M68K_FETCH16(dw);
        uint32_t sa = a[op & 7] + static_cast<int32_t>(static_cast<int16_t>(dw));
        int dr = (op >> 9) & 7;
        if (op & 0x1000u) {
            uint16_t v = mem_.read16(sa);
            uint32_t da = a[dr] - 2u; a[dr] = da;
            mem_.write16(da, v);
            lsr = setNZ_W(lsr, v);
        } else {
            uint32_t v = mem_.read32(sa);
            uint32_t da = a[dr] - 4u; a[dr] = da;
            mem_.write32(da, v);
            lsr = setNZ_L(lsr, v);
        }
        M68K_DISPATCH();
    }
    M68K_CASE(MOVE_B_DISP_D) {
        uint16_t dw; M68K_FETCH16(dw);
        int16_t disp = static_cast<int16_t>(dw);
        uint8_t v = mem_.read8(a[op & 7] + static_cast<int32_t>(disp));
        int dr = (op >> 9) & 7;
        d[dr] = (d[dr] & 0xFFFFFF00u) | v;
        lsr = setNZ_B(lsr, v);
        M68K_DISPATCH();
    }
    M68K_CASE(MOVE_W_DISP_D) {
        uint16_t dw; M68K_FETCH16(dw);
        int16_t disp = static_cast<int16_t>(dw);
        uint16_t v = mem_.read16(a[op & 7] + static_cast<int32_t>(disp));
        int dr = (op >> 9) & 7;
        d[dr] = (d[dr] & 0xFFFF0000u) | v;
        lsr = setNZ_W(lsr, v);
        M68K_DISPATCH();
    }
    M68K_CASE(MOVE_L_DISP_D) {
        uint16_t dw; M68K_FETCH16(dw);
        int16_t disp = static_cast<int16_t>(dw);
        uint32_t v = mem_.read32(a[op & 7] + static_cast<int32_t>(disp));
        d[(op >> 9) & 7] = v;
        lsr = setNZ_L(lsr, v);
        M68K_DISPATCH();
    }
    M68K_CASE(MOVE_B_D_DISP) {
        uint16_t dw; M68K_FETCH16(dw);
        int16_t disp = static_cast<int16_t>(dw);
        uint8_t v = static_cast<uint8_t>(d[op & 7]);
        mem_.write8(a[(op >> 9) & 7] + static_cast<int32_t>(disp), v);
        lsr = setNZ_B(lsr, v);
        M68K_DISPATCH();
    }
    M68K_CASE(MOVE_W_D_DISP) {
        uint16_t dw; M68K_FETCH16(dw);
        int16_t disp = static_cast<int16_t>(dw);
        uint16_t v = static_cast<uint16_t>(d[op & 7]);
        mem_.write16(a[(op >> 9) & 7] + static_cast<int32_t>(disp), v);
        lsr = setNZ_W(lsr, v);
        M68K_DISPATCH();
    }
    M68K_CASE(MOVE_L_D_DISP) {
        uint16_t dw; M68K_FETCH16(dw);
        int16_t disp = static_cast<int16_t>(dw);
        uint32_t v = d[op & 7];
        mem_.write32(a[(op >> 9) & 7] + static_cast<int32_t>(disp), v);
        lsr = setNZ_L(lsr, v);
        M68K_DISPATCH();
    }
    M68K_CASE(MOVE_D_IDX) {
        uint16_t ext; M68K_FETCH16(ext);
        if (CM_UNLIKELY((ext & 0x0100u) != 0u)) { lpc -= 2u; goto L_SLOW_FALLBACK; }
        uint8_t xreg = (ext >> 12) & 7;
        uint32_t xval = (ext & 0x8000u) ? a[xreg] : d[xreg];
        int32_t idx = ((ext & 0x0800u) ? static_cast<int32_t>(xval) : static_cast<int16_t>(xval & 0xFFFFu)) << ((ext >> 9) & 3);
        uint32_t addr = a[(op >> 9) & 7] + static_cast<int32_t>(static_cast<int8_t>(ext & 0xFFu)) + static_cast<uint32_t>(idx);
        uint32_t v = d[op & 7];
        uint8_t grp = (op >> 12) & 3u;
        if (grp == 1u) {
            uint8_t b = static_cast<uint8_t>(v);
            mem_.write8(addr, b);
            lsr = setNZ_B(lsr, b);
        } else if (grp == 3u) {
            uint16_t w = static_cast<uint16_t>(v);
            mem_.write16(addr, w);
            lsr = setNZ_W(lsr, w);
        } else {
            mem_.write32(addr, v);
            lsr = setNZ_L(lsr, v);
        }
        M68K_DISPATCH();
    }
    M68K_CASE(MOVE_IDX_D) {
        uint16_t ext; M68K_FETCH16(ext);
        if (CM_UNLIKELY((ext & 0x0100u) != 0u)) { lpc -= 2u; goto L_SLOW_FALLBACK; }
        uint8_t xreg = (ext >> 12) & 7;
        uint32_t xval = (ext & 0x8000u) ? a[xreg] : d[xreg];
        int32_t idx = ((ext & 0x0800u) ? static_cast<int32_t>(xval) : static_cast<int16_t>(xval & 0xFFFFu)) << ((ext >> 9) & 3);
        uint32_t addr = a[op & 7] + static_cast<int32_t>(static_cast<int8_t>(ext & 0xFFu)) + static_cast<uint32_t>(idx);
        int dr = (op >> 9) & 7;
        uint8_t grp = (op >> 12) & 3u;
        if (grp == 1u) {
            uint8_t b = mem_.read8(addr);
            d[dr] = (d[dr] & 0xFFFFFF00u) | b;
            lsr = setNZ_B(lsr, b);
        } else if (grp == 3u) {
            uint16_t w = mem_.read16(addr);
            d[dr] = (d[dr] & 0xFFFF0000u) | w;
            lsr = setNZ_W(lsr, w);
        } else {
            uint32_t l = mem_.read32(addr);
            d[dr] = l;
            lsr = setNZ_L(lsr, l);
        }
        M68K_DISPATCH();
    }
    M68K_CASE(MOVE_W_IMM_D) {
        uint16_t v; M68K_FETCH16(v);
        int dr = (op >> 9) & 7;
        d[dr] = (d[dr] & 0xFFFF0000u) | v;
        lsr = setNZ_W(lsr, v);
        M68K_DISPATCH();
    }
    M68K_CASE(MOVE_L_IMM_D) {
        uint32_t v; M68K_FETCH32(v);
        d[(op >> 9) & 7] = v;
        lsr = setNZ_L(lsr, v);
        M68K_DISPATCH();
    }
    M68K_CASE(MOVE_W_IMM_PUSH) {
        uint16_t v; M68K_FETCH16(v);
        a[7] -= 2u;
        mem_.write16(a[7], v);
        lsr = setNZ_W(lsr, v);
        M68K_DISPATCH();
    }
    M68K_CASE(MOVE_L_IMM_PUSH) {
        uint32_t v; M68K_FETCH32(v);
        a[7] -= 4u;
        mem_.write32(a[7], v);
        lsr = setNZ_L(lsr, v);
        M68K_DISPATCH();
    }
    M68K_CASE(MOVEA_L_IMM) {
        uint32_t v; M68K_FETCH32(v);
        a[(op >> 9) & 7] = v;
        M68K_DISPATCH();
    }
    M68K_CASE(MOVEA_DISP) {
        uint16_t dw; M68K_FETCH16(dw);
        uint32_t addr = a[op & 7] + static_cast<int32_t>(static_cast<int16_t>(dw));
        int dr = (op >> 9) & 7;
        if (op & 0x1000u) a[dr] = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(mem_.read16(addr))));
        else a[dr] = mem_.read32(addr);
        M68K_DISPATCH();
    }
    M68K_CASE(MOVEA_IND) {
        int dr = (op >> 9) & 7, srR = op & 7;
        if (op & 0x1000u) a[dr] = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(mem_.read16(a[srR]))));
        else a[dr] = mem_.read32(a[srR]);
        M68K_DISPATCH();
    }
    M68K_CASE(MOVEA_POST) {
        int dr = (op >> 9) & 7, srR = op & 7;
        if (op & 0x1000u) {
            uint32_t sa = a[srR]; a[srR] = sa + 2u;
            a[dr] = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(mem_.read16(sa))));
        } else {
            uint32_t sa = a[srR]; a[srR] = sa + 4u;
            a[dr] = mem_.read32(sa);
        }
        M68K_DISPATCH();
    }
    M68K_CASE(MOVEA_REG) {
        int dr = (op >> 9) & 7, srR = op & 7;
        uint32_t v = (op & 0x0008u) ? a[srR] : d[srR];
        if (op & 0x1000u) v = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(v & 0xFFFFu)));
        a[dr] = v;
        M68K_DISPATCH();
    }
    M68K_CASE(MOVEA_IDX) {
        uint16_t ext; M68K_FETCH16(ext);
        if (CM_UNLIKELY((ext & 0x0100u) != 0u)) { lpc -= 2u; goto L_SLOW_FALLBACK; }
        uint8_t xreg = (ext >> 12) & 7;
        uint32_t xval = (ext & 0x8000u) ? a[xreg] : d[xreg];
        int32_t idx = ((ext & 0x0800u) ? static_cast<int32_t>(xval) : static_cast<int16_t>(xval & 0xFFFFu)) << ((ext >> 9) & 3);
        uint32_t addr = a[op & 7] + static_cast<int32_t>(static_cast<int8_t>(ext & 0xFFu)) + static_cast<uint32_t>(idx);
        int dr = (op >> 9) & 7;
        if (op & 0x1000u) a[dr] = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(mem_.read16(addr))));
        else a[dr] = mem_.read32(addr);
        M68K_DISPATCH();
    }

    // Branches, loops, quick ops
    M68K_CASE(MOVEQ) {
        uint32_t val = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(op & 0xFF)));
        d[(op >> 9) & 7] = val;
        lsr = setNZ_L(lsr, val);
        M68K_DISPATCH();
    }
    M68K_CASE(ADDQ_SUBQ_A) {
        uint32_t imm = (op >> 9) & 7; if (!imm) imm = 8;
        if (op & 0x0100u) a[op & 7] -= imm; else a[op & 7] += imm;
        M68K_DISPATCH();
    }
    M68K_CASE(ADDQ_SUBQ_D) {
        uint32_t imm = (op >> 9) & 7; if (!imm) imm = 8;
        int r = op & 7;
        uint8_t sb = (op >> 6) & 3;
        if (op & 0x0100u) {
            if (sb == 2) d[r] = subFast<4, true>(d[r], imm, lsr);
            else if (sb == 1) d[r] = (d[r] & 0xFFFF0000u) | subFast<2, true>(d[r], imm, lsr);
            else d[r] = (d[r] & 0xFFFFFF00u) | subFast<1, true>(d[r], imm, lsr);
        } else {
            if (sb == 2) d[r] = addFast<4>(d[r], imm, lsr);
            else if (sb == 1) d[r] = (d[r] & 0xFFFF0000u) | addFast<2>(d[r], imm, lsr);
            else d[r] = (d[r] & 0xFFFFFF00u) | addFast<1>(d[r], imm, lsr);
        }
        M68K_DISPATCH();
    }
    M68K_CASE(DBRA) {
        uint32_t dispPC = lpc;
        uint16_t dw; M68K_FETCH16(dw);
        int16_t disp = static_cast<int16_t>(dw);
        int r = op & 7;
        uint16_t cnt = static_cast<uint16_t>(d[r] - 1u);
        d[r] = (d[r] & 0xFFFF0000u) | cnt;
        if (cnt != 0xFFFFu) {
            lpc = (dispPC + static_cast<int32_t>(disp)) & 0x00FFFFFFu;
            M68K_DISPATCH_CHECK_PC();
        }
        M68K_DISPATCH();
    }
    M68K_CASE(DBCC) {
        uint32_t dispPC = lpc;
        uint16_t dw; M68K_FETCH16(dw);
        int16_t disp = static_cast<int16_t>(dw);
        if (!detail::kM68kCondTable[(((op >> 8) & 0xFu) << 4) | (lsr & 0xFu)]) {
            int r = op & 7;
            uint16_t cnt = static_cast<uint16_t>(d[r] - 1u);
            d[r] = (d[r] & 0xFFFF0000u) | cnt;
            if (cnt != 0xFFFFu) {
                lpc = (dispPC + static_cast<int32_t>(disp)) & 0x00FFFFFFu;
                M68K_DISPATCH_CHECK_PC();
            }
        }
        M68K_DISPATCH();
    }
    M68K_CASE(BRA_S) {
        lpc = (lpc + static_cast<int32_t>(static_cast<int8_t>(op & 0xFF))) & 0x00FFFFFFu;
        M68K_DISPATCH_CHECK_PC();
    }
    M68K_CASE(BRA_W) {
        uint32_t basePC = lpc;
        uint16_t dw; M68K_FETCH16(dw);
        int16_t disp = static_cast<int16_t>(dw);
        lpc = (basePC + static_cast<int32_t>(disp)) & 0x00FFFFFFu;
        M68K_DISPATCH_CHECK_PC();
    }
    M68K_CASE(BSR) {
        uint32_t basePC = lpc;
        int32_t disp = static_cast<int8_t>(op & 0xFF);
        if (disp == 0) { uint16_t dw; M68K_FETCH16(dw); disp = static_cast<int16_t>(dw); }
        else if (disp == -1) { uint32_t dl; M68K_FETCH32(dl); disp = static_cast<int32_t>(dl); }
        a[7] -= 4u;
        mem_.write32(a[7], lpc);
        lpc = (basePC + disp) & 0x00FFFFFFu;
        M68K_DISPATCH_CHECK_PC();
    }
    M68K_CASE(BCC_S) {
        if (detail::kM68kCondTable[(((op >> 8) & 0xFu) << 4) | (lsr & 0xFu)]) {
            lpc = (lpc + static_cast<int32_t>(static_cast<int8_t>(op & 0xFF))) & 0x00FFFFFFu;
            M68K_DISPATCH_CHECK_PC();
        }
        M68K_DISPATCH();
    }
    M68K_CASE(BCC_W) {
        uint32_t basePC = lpc;
        uint16_t dw; M68K_FETCH16(dw);
        int16_t disp = static_cast<int16_t>(dw);
        if (detail::kM68kCondTable[(((op >> 8) & 0xFu) << 4) | (lsr & 0xFu)]) {
            lpc = (basePC + static_cast<int32_t>(disp)) & 0x00FFFFFFu;
            M68K_DISPATCH_CHECK_PC();
        }
        M68K_DISPATCH();
    }

    // Hot Group 4
    M68K_CASE(LEA_DISP) {
        uint16_t dw; M68K_FETCH16(dw);
        int16_t disp = static_cast<int16_t>(dw);
        a[(op >> 9) & 7] = a[op & 7] + static_cast<int32_t>(disp);
        M68K_DISPATCH();
    }
    M68K_CASE(PEA_DISP) {
        uint16_t dw; M68K_FETCH16(dw);
        uint32_t ea = a[op & 7] + static_cast<int32_t>(static_cast<int16_t>(dw));
        uint32_t sp = a[7] - 4u; a[7] = sp;
        mem_.write32(sp, ea);
        M68K_DISPATCH();
    }
    M68K_CASE(LINK_W) {
        uint16_t dw; M68K_FETCH16(dw);
        int16_t disp = static_cast<int16_t>(dw);
        int r = op & 7;
        uint32_t oldAn = a[r];
        uint32_t sp = a[7] - 4u;
        mem_.write32(sp, oldAn);
        a[r] = sp;
        a[7] = sp + static_cast<int32_t>(disp);
        M68K_DISPATCH();
    }
    M68K_CASE(UNLK) {
        int r = op & 7;
        uint32_t sp = a[r];
        uint32_t saved = mem_.read32(sp);
        a[7] = sp + 4u;
        a[r] = saved;
        M68K_DISPATCH();
    }
    M68K_CASE(JSR_ABS_L) {
        uint32_t target; M68K_FETCH32(target);
        uint32_t sp = a[7] - 4u; a[7] = sp;
        mem_.write32(sp, lpc);
        lpc = target & 0x00FFFFFFu;
        M68K_DISPATCH_CHECK_PC();
    }
    M68K_CASE(JSR_PC) {
        uint32_t basePC = lpc;
        uint16_t dw; M68K_FETCH16(dw);
        int16_t disp = static_cast<int16_t>(dw);
        uint32_t sp = a[7] - 4u; a[7] = sp;
        mem_.write32(sp, lpc);
        lpc = (basePC + static_cast<int32_t>(disp)) & 0x00FFFFFFu;
        M68K_DISPATCH_CHECK_PC();
    }
    M68K_CASE(JSR_DISP) {
        uint16_t dw; M68K_FETCH16(dw);
        uint32_t target = a[op & 7] + static_cast<int32_t>(static_cast<int16_t>(dw));
        uint32_t sp = a[7] - 4u; a[7] = sp;
        mem_.write32(sp, lpc);
        lpc = target & 0x00FFFFFFu;
        M68K_DISPATCH_CHECK_PC();
    }
    M68K_CASE(JMP_ABS_L) {
        uint32_t target; M68K_FETCH32(target);
        lpc = target & 0x00FFFFFFu;
        M68K_DISPATCH_CHECK_PC();
    }
    M68K_CASE(JMP_IND) {
        lpc = a[op & 7] & 0x00FFFFFFu;
        M68K_DISPATCH_CHECK_PC();
    }
    M68K_CASE(MOVEM_L_PUSH) {
        uint16_t mask; M68K_FETCH16(mask);
        int rn = op & 7;
        uint32_t addr = a[rn];
        for (uint16_t m = mask; m; m &= static_cast<uint16_t>(m - 1)) {
            int i = ctz16(m);
            addr -= 4u;
            int r = 15 - i;
            mem_.write32(addr, (r < 8) ? d[r] : a[r - 8]);
        }
        a[rn] = addr;
        M68K_DISPATCH();
    }
    M68K_CASE(MOVEM_L_POP) {
        uint16_t mask; M68K_FETCH16(mask);
        int rn = op & 7;
        uint32_t addr = a[rn];
        for (uint16_t m = mask; m; m &= static_cast<uint16_t>(m - 1)) {
            int i = ctz16(m);
            uint32_t val = mem_.read32(addr);
            if (i < 8) d[i] = val; else a[i - 8] = val;
            addr += 4u;
        }
        if ((mask & (1u << (8 + rn))) == 0u) a[rn] = addr;
        M68K_DISPATCH();
    }
    M68K_CASE(MULL_REG) {
        uint16_t ext; M68K_FETCH16(ext);
        uint32_t src = d[op & 7];
        int dl = (ext >> 12) & 7, dh = ext & 7;
        bool isSigned = (ext & 0x0800u) != 0u;
        bool is64 = (ext & 0x0400u) != 0u;
        uint16_t fl = 0;
        if (isSigned) {
            int64_t r = static_cast<int64_t>(static_cast<int32_t>(d[dl])) * static_cast<int64_t>(static_cast<int32_t>(src));
            uint32_t lo = static_cast<uint32_t>(r & 0xFFFFFFFFull);
            d[dl] = lo;
            if (is64) {
                d[dh] = static_cast<uint32_t>((static_cast<uint64_t>(r) >> 32) & 0xFFFFFFFFull);
                if (r < 0) fl |= sr::N;
                if (r == 0) fl |= sr::Z;
            } else {
                if (lo & 0x80000000u) fl |= sr::N;
                if (lo == 0) fl |= sr::Z;
                if (r < INT32_MIN || r > INT32_MAX) fl |= sr::V;
            }
        } else {
            uint64_t r = static_cast<uint64_t>(d[dl]) * static_cast<uint64_t>(src);
            uint32_t lo = static_cast<uint32_t>(r & 0xFFFFFFFFull);
            d[dl] = lo;
            if (is64) {
                uint32_t hi = static_cast<uint32_t>(r >> 32);
                d[dh] = hi;
                if (hi & 0x80000000u) fl |= sr::N;
                if (r == 0) fl |= sr::Z;
            } else {
                if (lo & 0x80000000u) fl |= sr::N;
                if (lo == 0) fl |= sr::Z;
                if (r > 0xFFFFFFFFull) fl |= sr::V;
            }
        }
        lsr = static_cast<uint16_t>((lsr & ~0x0Fu) | fl);
        M68K_DISPATCH();
    }
    M68K_CASE(DIVL_REG) {
        uint16_t ext; M68K_FETCH16(ext);
        uint32_t divisor = d[op & 7];
        int dq = (ext >> 12) & 7, dr = ext & 7;
        bool isSigned = (ext & 0x0800u) != 0u;
        bool is64 = (ext & 0x0400u) != 0u;
        lsr = static_cast<uint16_t>(lsr & ~sr::C);
        if (CM_UNLIKELY(divisor == 0u)) { lsr = static_cast<uint16_t>(lsr | sr::V); M68K_DISPATCH(); }
        if (isSigned) {
            int64_t dividend = is64
                ? ((static_cast<int64_t>(static_cast<int32_t>(d[dr])) << 32) | static_cast<uint32_t>(d[dq]))
                : static_cast<int64_t>(static_cast<int32_t>(d[dq]));
            int32_t sdiv = static_cast<int32_t>(divisor);
            if (CM_UNLIKELY(dividend == INT64_MIN && sdiv == -1)) {
                lsr = static_cast<uint16_t>(lsr | sr::V); M68K_DISPATCH();
            }
            int64_t q = dividend / sdiv;
            int64_t r = dividend % sdiv;
            if (CM_UNLIKELY(q < INT32_MIN || q > INT32_MAX)) {
                lsr = static_cast<uint16_t>(lsr | sr::V); M68K_DISPATCH();
            }
            if (dr != dq) d[dr] = static_cast<uint32_t>(static_cast<int32_t>(r));
            uint32_t q32 = static_cast<uint32_t>(static_cast<int32_t>(q));
            d[dq] = q32;
            lsr = setNZ_L(lsr, q32);
        } else {
            uint64_t dividend = is64 ? ((static_cast<uint64_t>(d[dr]) << 32) | d[dq]) : static_cast<uint64_t>(d[dq]);
            uint64_t q = dividend / divisor;
            uint64_t r = dividend % divisor;
            if (CM_UNLIKELY(q > 0xFFFFFFFFull)) {
                lsr = static_cast<uint16_t>(lsr | sr::V); M68K_DISPATCH();
            }
            if (dr != dq) d[dr] = static_cast<uint32_t>(r);
            uint32_t q32 = static_cast<uint32_t>(q);
            d[dq] = q32;
            lsr = setNZ_L(lsr, q32);
        }
        M68K_DISPATCH();
    }
    M68K_CASE(EXT) {
        int r = op & 7;
        if (op & 0x0040u) {
            uint32_t v = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(d[r] & 0xFFFF)));
            d[r] = v;
            lsr = setNZ_L(lsr, v);
        } else {
            uint16_t v = static_cast<uint16_t>(static_cast<int16_t>(static_cast<int8_t>(d[r] & 0xFF)));
            d[r] = (d[r] & 0xFFFF0000u) | v;
            lsr = setNZ_W(lsr, v);
        }
        M68K_DISPATCH();
    }
    M68K_CASE(SWAP) {
        int r = op & 7;
        uint32_t v = (d[r] << 16) | (d[r] >> 16);
        d[r] = v;
        lsr = setNZ_L(lsr, v);
        M68K_DISPATCH();
    }
    M68K_CASE(TST_D) {
        int r = op & 7;
        uint8_t sb = (op >> 6) & 3;
        if (sb == 2) lsr = setNZ_L(lsr, d[r]);
        else if (sb == 1) lsr = setNZ_W(lsr, static_cast<uint16_t>(d[r]));
        else lsr = setNZ_B(lsr, static_cast<uint8_t>(d[r]));
        M68K_DISPATCH();
    }
    M68K_CASE(TST_DISP) {
        uint16_t dw; M68K_FETCH16(dw);
        uint32_t addr = a[op & 7] + static_cast<int32_t>(static_cast<int16_t>(dw));
        uint8_t sb = (op >> 6) & 3;
        if (sb == 0) lsr = setNZ_B(lsr, mem_.read8(addr));
        else if (sb == 1) lsr = setNZ_W(lsr, mem_.read16(addr));
        else lsr = setNZ_L(lsr, mem_.read32(addr));
        M68K_DISPATCH();
    }
    M68K_CASE(CLR_D) {
        int r = op & 7;
        uint8_t sb = (op >> 6) & 3;
        if (sb == 2) d[r] = 0;
        else if (sb == 1) d[r] &= 0xFFFF0000u;
        else d[r] &= 0xFFFFFF00u;
        lsr = static_cast<uint16_t>((lsr & ~0x0Fu) | sr::Z);
        M68K_DISPATCH();
    }
    M68K_CASE(NEG_D) {
        int r = op & 7;
        uint8_t sb = (op >> 6) & 3;
        if (sb == 2) d[r] = subFast<4, true>(0u, d[r], lsr);
        else if (sb == 1) d[r] = (d[r] & 0xFFFF0000u) | subFast<2, true>(0u, d[r], lsr);
        else d[r] = (d[r] & 0xFFFFFF00u) | subFast<1, true>(0u, d[r], lsr);
        M68K_DISPATCH();
    }
    M68K_CASE(NOT_D) {
        int r = op & 7;
        uint8_t sb = (op >> 6) & 3;
        if (sb == 2) { uint32_t v = ~d[r]; d[r] = v; lsr = setNZ_L(lsr, v); }
        else if (sb == 1) { uint16_t v = static_cast<uint16_t>(~d[r]); d[r] = (d[r] & 0xFFFF0000u) | v; lsr = setNZ_W(lsr, v); }
        else { uint8_t v = static_cast<uint8_t>(~d[r]); d[r] = (d[r] & 0xFFFFFF00u) | v; lsr = setNZ_B(lsr, v); }
        M68K_DISPATCH();
    }

    // Hot ALU & O(1) Shifts
    M68K_CASE(CMPI_D) {
        uint8_t sb = (op >> 6) & 3;
        int r = op & 7;
        if (sb == 2) { uint32_t imm; M68K_FETCH32(imm); subFast<4, false>(d[r], imm, lsr); }
        else if (sb == 1) { uint16_t imm; M68K_FETCH16(imm); subFast<2, false>(d[r], imm, lsr); }
        else { uint16_t imm; M68K_FETCH16(imm); subFast<1, false>(d[r], static_cast<uint8_t>(imm & 0xFFu), lsr); }
        M68K_DISPATCH();
    }
    M68K_CASE(ALU_IMM_D) {
        uint8_t sb = (op >> 6) & 3;
        uint8_t sub = (op >> 8) & 0xFu;
        int r = op & 7;
        uint32_t imm = 0;
        if (sb == 2) { M68K_FETCH32(imm); }
        else { uint16_t iw; M68K_FETCH16(iw); imm = (sb == 1) ? iw : (iw & 0xFFu); }
        if (sub == 0x6u) { // ADDI
            if (sb == 2) d[r] = addFast<4>(d[r], imm, lsr);
            else if (sb == 1) d[r] = (d[r] & 0xFFFF0000u) | addFast<2>(d[r], imm, lsr);
            else d[r] = (d[r] & 0xFFFFFF00u) | addFast<1>(d[r], imm, lsr);
        } else if (sub == 0x4u) { // SUBI
            if (sb == 2) d[r] = subFast<4, true>(d[r], imm, lsr);
            else if (sb == 1) d[r] = (d[r] & 0xFFFF0000u) | subFast<2, true>(d[r], imm, lsr);
            else d[r] = (d[r] & 0xFFFFFF00u) | subFast<1, true>(d[r], imm, lsr);
        } else if (sub == 0x2u) { // ANDI
            if (sb == 2) { uint32_t v = d[r] & imm; d[r] = v; lsr = setNZ_L(lsr, v); }
            else if (sb == 1) { uint16_t v = static_cast<uint16_t>(d[r] & imm); d[r] = (d[r] & 0xFFFF0000u) | v; lsr = setNZ_W(lsr, v); }
            else { uint8_t v = static_cast<uint8_t>(d[r] & imm); d[r] = (d[r] & 0xFFFFFF00u) | v; lsr = setNZ_B(lsr, v); }
        } else if (sub == 0x0u) { // ORI
            if (sb == 2) { uint32_t v = d[r] | imm; d[r] = v; lsr = setNZ_L(lsr, v); }
            else if (sb == 1) { uint16_t v = static_cast<uint16_t>(d[r] | imm); d[r] = (d[r] & 0xFFFF0000u) | v; lsr = setNZ_W(lsr, v); }
            else { uint8_t v = static_cast<uint8_t>(d[r] | imm); d[r] = (d[r] & 0xFFFFFF00u) | v; lsr = setNZ_B(lsr, v); }
        } else { // EORI (0xA)
            if (sb == 2) { uint32_t v = d[r] ^ imm; d[r] = v; lsr = setNZ_L(lsr, v); }
            else if (sb == 1) { uint16_t v = static_cast<uint16_t>(d[r] ^ imm); d[r] = (d[r] & 0xFFFF0000u) | v; lsr = setNZ_W(lsr, v); }
            else { uint8_t v = static_cast<uint8_t>(d[r] ^ imm); d[r] = (d[r] & 0xFFFFFF00u) | v; lsr = setNZ_B(lsr, v); }
        }
        M68K_DISPATCH();
    }
    M68K_CASE(ADD_DD) {
        int dr = (op >> 9) & 7, srR = op & 7;
        uint8_t sb = (op >> 6) & 3;
        if (sb == 2) d[dr] = addFast<4>(d[dr], d[srR], lsr);
        else if (sb == 1) d[dr] = (d[dr] & 0xFFFF0000u) | addFast<2>(d[dr], d[srR], lsr);
        else d[dr] = (d[dr] & 0xFFFFFF00u) | addFast<1>(d[dr], d[srR], lsr);
        M68K_DISPATCH();
    }
    M68K_CASE(ADD_DISP_D) {
        uint16_t dw; M68K_FETCH16(dw);
        uint32_t addr = a[op & 7] + static_cast<int32_t>(static_cast<int16_t>(dw));
        int dr = (op >> 9) & 7;
        uint8_t sb = (op >> 6) & 3;
        if (sb == 2) d[dr] = addFast<4>(d[dr], mem_.read32(addr), lsr);
        else if (sb == 1) d[dr] = (d[dr] & 0xFFFF0000u) | addFast<2>(d[dr], mem_.read16(addr), lsr);
        else d[dr] = (d[dr] & 0xFFFFFF00u) | addFast<1>(d[dr], mem_.read8(addr), lsr);
        M68K_DISPATCH();
    }
    M68K_CASE(SUB_DD) {
        int dr = (op >> 9) & 7, srR = op & 7;
        uint8_t sb = (op >> 6) & 3;
        if (sb == 2) d[dr] = subFast<4, true>(d[dr], d[srR], lsr);
        else if (sb == 1) d[dr] = (d[dr] & 0xFFFF0000u) | subFast<2, true>(d[dr], d[srR], lsr);
        else d[dr] = (d[dr] & 0xFFFFFF00u) | subFast<1, true>(d[dr], d[srR], lsr);
        M68K_DISPATCH();
    }
    M68K_CASE(SUB_DISP_D) {
        uint16_t dw; M68K_FETCH16(dw);
        uint32_t addr = a[op & 7] + static_cast<int32_t>(static_cast<int16_t>(dw));
        int dr = (op >> 9) & 7;
        uint8_t sb = (op >> 6) & 3;
        if (sb == 2) d[dr] = subFast<4, true>(d[dr], mem_.read32(addr), lsr);
        else if (sb == 1) d[dr] = (d[dr] & 0xFFFF0000u) | subFast<2, true>(d[dr], mem_.read16(addr), lsr);
        else d[dr] = (d[dr] & 0xFFFFFF00u) | subFast<1, true>(d[dr], mem_.read8(addr), lsr);
        M68K_DISPATCH();
    }
    M68K_CASE(ADDA_SUBA_REG) {
        int dr = (op >> 9) & 7, srR = op & 7;
        uint32_t v = (op & 0x0008u) ? a[srR] : d[srR];
        if ((op & 0x0100u) == 0u) {
            v = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(v & 0xFFFFu)));
        }
        if (op & 0x4000u) a[dr] += v;
        else a[dr] -= v;
        M68K_DISPATCH();
    }
    M68K_CASE(CMP_DD) {
        int dr = (op >> 9) & 7, srR = op & 7;
        uint8_t sb = (op >> 6) & 3;
        if (sb == 2) subFast<4, false>(d[dr], d[srR], lsr);
        else if (sb == 1) subFast<2, false>(d[dr], d[srR], lsr);
        else subFast<1, false>(d[dr], d[srR], lsr);
        M68K_DISPATCH();
    }
    M68K_CASE(CMP_POST_D) {
        int srR = op & 7, dr = (op >> 9) & 7;
        uint8_t sb = (op >> 6) & 3;
        uint32_t sa = a[srR];
        if (sb == 1) { a[srR] = sa + 2u; subFast<2, false>(d[dr], mem_.read16(sa), lsr); }
        else if (sb == 2) { a[srR] = sa + 4u; subFast<4, false>(d[dr], mem_.read32(sa), lsr); }
        else { a[srR] = sa + 1u; subFast<1, false>(d[dr], mem_.read8(sa), lsr); }
        M68K_DISPATCH();
    }
    M68K_CASE(CMP_DISP_D) {
        uint16_t dw; M68K_FETCH16(dw);
        uint32_t addr = a[op & 7] + static_cast<int32_t>(static_cast<int16_t>(dw));
        int dr = (op >> 9) & 7;
        uint8_t sb = (op >> 6) & 3;
        if (sb == 2) subFast<4, false>(d[dr], mem_.read32(addr), lsr);
        else if (sb == 1) subFast<2, false>(d[dr], mem_.read16(addr), lsr);
        else subFast<1, false>(d[dr], mem_.read8(addr), lsr);
        M68K_DISPATCH();
    }
    M68K_CASE(AND_DD) {
        int dr = (op >> 9) & 7, srR = op & 7;
        uint8_t sb = (op >> 6) & 3;
        if (sb == 2) { uint32_t res = d[dr] & d[srR]; d[dr] = res; lsr = setNZ_L(lsr, res); }
        else if (sb == 1) { uint16_t res = static_cast<uint16_t>(d[dr] & d[srR]); d[dr] = (d[dr] & 0xFFFF0000u) | res; lsr = setNZ_W(lsr, res); }
        else { uint8_t res = static_cast<uint8_t>(d[dr] & d[srR]); d[dr] = (d[dr] & 0xFFFFFF00u) | res; lsr = setNZ_B(lsr, res); }
        M68K_DISPATCH();
    }
    M68K_CASE(OR_DD) {
        int dr = (op >> 9) & 7, srR = op & 7;
        uint8_t sb = (op >> 6) & 3;
        if (sb == 2) { uint32_t res = d[dr] | d[srR]; d[dr] = res; lsr = setNZ_L(lsr, res); }
        else if (sb == 1) { uint16_t res = static_cast<uint16_t>(d[dr] | d[srR]); d[dr] = (d[dr] & 0xFFFF0000u) | res; lsr = setNZ_W(lsr, res); }
        else { uint8_t res = static_cast<uint8_t>(d[dr] | d[srR]); d[dr] = (d[dr] & 0xFFFFFF00u) | res; lsr = setNZ_B(lsr, res); }
        M68K_DISPATCH();
    }
    M68K_CASE(EOR_DD) {
        int srcR = (op >> 9) & 7, dstR = op & 7;
        uint8_t sb = (op >> 6) & 3;
        if (sb == 2) { uint32_t res = d[dstR] ^ d[srcR]; d[dstR] = res; lsr = setNZ_L(lsr, res); }
        else if (sb == 1) { uint16_t res = static_cast<uint16_t>(d[dstR] ^ d[srcR]); d[dstR] = (d[dstR] & 0xFFFF0000u) | res; lsr = setNZ_W(lsr, res); }
        else { uint8_t res = static_cast<uint8_t>(d[dstR] ^ d[srcR]); d[dstR] = (d[dstR] & 0xFFFFFF00u) | res; lsr = setNZ_B(lsr, res); }
        M68K_DISPATCH();
    }
    M68K_CASE(MULS_DD) {
        int dr = (op >> 9) & 7, srR = op & 7;
        uint32_t res = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(d[dr] & 0xFFFF)) *
                                             static_cast<int32_t>(static_cast<int16_t>(d[srR] & 0xFFFF)));
        d[dr] = res;
        lsr = setNZ_L(lsr, res);
        M68K_DISPATCH();
    }
    M68K_CASE(SHIFT_REG) {
        bool isLeft = (op & 0x0100u) != 0;
        uint8_t sb  = (op >> 6) & 3u;
        int sz      = (sb == 2) ? 4 : (sb == 1 ? 2 : 1);
        uint32_t bits = static_cast<uint32_t>(sz * 8);
        uint32_t m  = (sz == 4) ? 0xFFFFFFFFu : (sz == 2 ? 0xFFFFu : 0xFFu);
        uint32_t sbit = 1u << (bits - 1u);
        uint8_t type = (op >> 3) & 3u;
        uint8_t cntField = (op >> 9) & 7u;
        uint32_t count = (op & 0x0020u) ? (d[cntField] & 63u) : (cntField == 0 ? 8u : cntField);
        int r = op & 7;
        uint32_t val = d[r] & m;

        if (count == 0) {
            uint16_t c = (type == 2 && (lsr & sr::X)) ? sr::C : 0u;
            lsr = static_cast<uint16_t>((lsr & ~0x0Fu) | c | (val == 0 ? sr::Z : 0u) | ((val & sbit) ? sr::N : 0u));
            M68K_DISPATCH();
        }

        uint32_t res = val;
        bool lastOut = false;
        bool ovf = false;

        if (type == 1) {
            if (isLeft) {
                if (count < bits) { lastOut = ((val >> (bits - count)) & 1u) != 0; res = (val << count) & m; }
                else if (count == bits) { lastOut = (val & 1u) != 0; res = 0; }
                else { lastOut = false; res = 0; }
            } else {
                if (count < bits) { lastOut = ((val >> (count - 1u)) & 1u) != 0; res = val >> count; }
                else if (count == bits) { lastOut = (val & sbit) != 0; res = 0; }
                else { lastOut = false; res = 0; }
            }
        } else if (type == 0) {
            if (isLeft) {
                if (count < bits) {
                    lastOut = ((val >> (bits - count)) & 1u) != 0;
                    uint32_t topMask = m & (~0u << (bits - 1u - count));
                    uint32_t topBits = val & topMask;
                    ovf = (topBits != 0u && topBits != topMask);
                    res = (val << count) & m;
                } else if (count == bits) {
                    lastOut = (val & 1u) != 0; ovf = (val != 0u); res = 0;
                } else {
                    lastOut = false; ovf = (val != 0u); res = 0;
                }
            } else {
                if (count < bits) {
                    lastOut = ((val >> (count - 1u)) & 1u) != 0;
                    res = static_cast<uint32_t>(signExtend(val, sz) >> count) & m;
                } else {
                    lastOut = (val & sbit) != 0; res = lastOut ? m : 0u;
                }
            }
        } else if (type == 3) {
            uint32_t s = count & (bits - 1u);
            if (isLeft) {
                res = s ? (((val << s) | (val >> (bits - s))) & m) : val;
                lastOut = (res & 1u) != 0;
            } else {
                res = s ? (((val >> s) | (val << (bits - s))) & m) : val;
                lastOut = (res & sbit) != 0;
            }
        } else {
            bool x = (lsr & sr::X) != 0;
            uint32_t eff = count % (bits + 1u);
            for (uint32_t i = 0; i < eff; ++i) {
                if (isLeft) { bool out = (res & sbit) != 0; res = ((res << 1) | (x ? 1u : 0u)) & m; x = out; }
                else { bool out = (res & 1u) != 0; res = (res >> 1) | (x ? sbit : 0u); x = out; }
            }
            lastOut = x;
        }

        if (sz == 4) d[r] = res;
        else d[r] = (d[r] & ~m) | res;

        uint16_t cxMask = (type == 3) ? 0x0Fu : 0x1Fu;
        uint16_t cxVal  = lastOut ? ((type == 3) ? sr::C : (sr::C | sr::X)) : 0u;
        lsr = static_cast<uint16_t>((lsr & ~cxMask) | cxVal | (ovf ? sr::V : 0u) |
                                    (res == 0 ? sr::Z : 0u) | ((res & sbit) ? sr::N : 0u));
        M68K_DISPATCH();
    }

#if !((defined(__GNUC__) || defined(__clang__)) && !defined(__EMSCRIPTEN__) && !defined(M68K_FORCE_SWITCH_LOOP))
    }
#endif

    #undef M68K_DISPATCH
    #undef M68K_DISPATCH_CHECK_PC
    #undef M68K_CASE
    #undef M68K_VALIDATE_PC_OR_RET
    #undef M68K_FETCH16
    #undef M68K_FETCH32

L_DONE:
    {
        int done_ = flushRem - rem;
        pc = lpc;
        sr = lsr;
        tracePos = ltp;
        totalInstructions += static_cast<uint64_t>(done_);
        totalCycles += static_cast<uint64_t>(done_) * 8u;
        return maxInstructions - rem;
    }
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
    } else if (grp == 0 && ((op >> 6) & 3) == 3 &&
               (((op >> 8) & 0xF) == 0xA || ((op >> 8) & 0xF) == 0xC || ((op >> 8) & 0xF) == 0xE)) {
        uint8_t sub = (op >> 8) & 0xF;
        char s = (sub == 0xA) ? 'B' : (sub == 0xC ? 'W' : 'L');
        int sz = (sub == 0xA) ? 1 : (sub == 0xC ? 2 : 4);
        uint16_t ext = rd16();
        std::snprintf(out, sizeof(out), "CAS.%c   D%d,D%d,%s", s, ext & 7, (ext >> 6) & 7, fmtEA(mode, reg, sz).c_str());
    } else if (grp == 5) {
        if (((op >> 6) & 3) == 3 && mode == 1) {
            uint32_t base = cur;
            int16_t disp = static_cast<int16_t>(rd16());
            std::snprintf(out, sizeof(out), "DB%-5s D%d,$%06X", ccNames[(op >> 8) & 0xF], reg, (base + disp) & 0xFFFFFF);
        } else if (((op >> 6) & 3) == 3 && mode == 7 && (reg == 2 || reg == 3 || reg == 4)) {
            uint8_t cc = (op >> 8) & 0xF;
            if (reg == 2)      std::snprintf(out, sizeof(out), "TRAP%s.W #$%04X", ccNames[cc], rd16());
            else if (reg == 3) std::snprintf(out, sizeof(out), "TRAP%s.L #$%08X", ccNames[cc], rd32());
            else               std::snprintf(out, sizeof(out), "TRAP%s", ccNames[cc]);
        } else {
            int sz = decodeSize2((op >> 6) & 3);
            uint32_t imm = (dreg == 0) ? 8 : dreg;
            std::snprintf(out, sizeof(out), "%s.%c  #%u,%s", (op & 0x0100) ? "SUBQ" : "ADDQ",
                          sz == 1 ? 'B' : (sz == 2 ? 'W' : 'L'), imm, fmtEA(mode, reg, sz).c_str());
        }
    } else if (grp == 0xE && (op & 0x0800u)) {
        static const char* const kBfNames[8] = {"BFTST","BFEXTU","BFCHG","BFEXTS","BFCLR","BFFFO","BFSET","BFINS"};
        uint8_t bfOp = (op >> 8) & 7;
        uint16_t ext = rd16();
        int dr = (ext >> 12) & 7;
        char offBuf[16], widBuf[16];
        if (ext & 0x0800u) std::snprintf(offBuf, sizeof(offBuf), "D%d", (ext >> 6) & 7);
        else               std::snprintf(offBuf, sizeof(offBuf), "%d", (ext >> 6) & 31);
        if (ext & 0x0020u) std::snprintf(widBuf, sizeof(widBuf), "D%d", ext & 7);
        else               std::snprintf(widBuf, sizeof(widBuf), "%d", (ext & 31) ? (ext & 31) : 32);
        std::string eaStr = fmtEA(mode, reg, 4);
        if (bfOp == 1 || bfOp == 3 || bfOp == 5) {
            std::snprintf(out, sizeof(out), "%-7s %s{%s:%s},D%d", kBfNames[bfOp], eaStr.c_str(), offBuf, widBuf, dr);
        } else if (bfOp == 7) {
            std::snprintf(out, sizeof(out), "BFINS   D%d,%s{%s:%s}", dr, eaStr.c_str(), offBuf, widBuf);
        } else {
            std::snprintf(out, sizeof(out), "%-7s %s{%s:%s}", kBfNames[bfOp], eaStr.c_str(), offBuf, widBuf);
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
