#pragma once

#include "memory.h"
#include <array>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace mac {

// PowerPC XER bit masks (IBM bit numbering: bit 0 = MSB)
namespace ppc_xer {
    static constexpr uint32_t SO = 0x80000000u; // Summary Overflow
    static constexpr uint32_t OV = 0x40000000u; // Overflow
    static constexpr uint32_t CA = 0x20000000u; // Carry
    static constexpr uint32_t BYTE_COUNT_MASK = 0x0000007Fu;
}

// PowerPC FPSCR bit masks
namespace ppc_fpscr {
    static constexpr uint32_t FX   = 0x80000000u; // Floating-Point Exception Summary
    static constexpr uint32_t FEX  = 0x40000000u; // Floating-Point Enabled Exception Summary
    static constexpr uint32_t VX   = 0x20000000u; // Invalid Operation Summary
    static constexpr uint32_t OX   = 0x10000000u; // Overflow
    static constexpr uint32_t UX   = 0x08000000u; // Underflow
    static constexpr uint32_t ZX   = 0x04000000u; // Zero Divide
    static constexpr uint32_t XX   = 0x02000000u; // Inexact
    static constexpr uint32_t VXSNAN = 0x01000000u; // Invalid Operation: Signaling NaN
    static constexpr uint32_t VXSQRT = 0x00000200u; // Invalid Operation: Square Root of negative
    static constexpr uint32_t FL   = 0x00008000u; // FPCC Less Than (<)
    static constexpr uint32_t FG   = 0x00004000u; // FPCC Greater Than (>)
    static constexpr uint32_t FE   = 0x00002000u; // FPCC Equal (=)
    static constexpr uint32_t FU   = 0x00001000u; // FPCC Unordered (NaN)
    static constexpr uint32_t FPCC_MASK = 0x0000F000u;
    static constexpr uint32_t RN_MASK   = 0x00000003u; // Rounding mode (0=nearest, 1=zero, 2=+inf, 3=-inf)
}

// PowerPC 32-bit Big-Endian CPU Core (601 / 603 / 604 / 750 G3 user-mode ISA)
class PPCCPU {
public:
    using ImportHandler = std::function<void(PPCCPU&, uint32_t stubId)>;

    // Magic tag placed at stub+8 by PEFLoader for direct-call stub identification
    static constexpr uint32_t STUB_MAGIC           = 0x53545542u; // 'STUB'
    // Sentinel LR address inside synthetic ROM for host-to-PPC re-entrant callbacks
    static constexpr uint32_t CALLBACK_RETURN_ADDR = ROM_BASE + ROM_SIZE - 8u;

    explicit PPCCPU(Memory& mem);

    void reset();
    void setImportHandler(ImportHandler handler) { importHandler_ = std::move(handler); }

    // Execute a single 32-bit PowerPC instruction (returns 1 if executed, 0 if halted)
    uint32_t step();

    // Execute one instruction, or if at a call instruction (bl/bctrl/bcl/blrl),
    // run until control returns to pc + 4 (returns instructions executed)
    uint32_t stepOver(uint32_t maxCycles = 2000000u);
    // Run until control returns to caller (pc == (lr & ~3u))
    uint32_t stepOut(uint32_t maxCycles = 2000000u);
    static bool isCallInstruction(uint32_t insn);

    // Zero-overhead PC breakpoint & 32-bit Data Watchpoint API (0 cycles overhead in run() when empty!)
    struct Watchpoint {
        uint32_t addr    = 0;
        uint32_t lastVal = 0;
    };

    void addBreakpoint(uint32_t addr)    { breakpoints_.insert(addr & ~3u); }
    void removeBreakpoint(uint32_t addr) { breakpoints_.erase(addr & ~3u); }
    void toggleBreakpoint(uint32_t addr) {
        uint32_t a = addr & ~3u;
        if (!breakpoints_.erase(a)) breakpoints_.insert(a);
    }
    bool hasBreakpoint(uint32_t addr) const { return breakpoints_.count(addr & ~3u) != 0u; }
    void clearBreakpoints() { breakpoints_.clear(); tempBreakpoint_ = 0u; hitBreakpoint = false; hitTempBreakpoint = false; }
    const std::unordered_set<uint32_t>& breakpoints() const { return breakpoints_; }

    // Run to Cursor: one-shot temporary breakpoint, auto-cleared when hit (sets hitBreakpoint +
    // hitTempBreakpoint). Zero overhead in the threaded hot loop when unset. stepOver/stepOut reuse it.
    void setTempBreakpoint(uint32_t addr) { tempBreakpoint_ = addr & 0x00FFFFFCu; }
    void clearTempBreakpoint() { tempBreakpoint_ = 0u; }
    uint32_t tempBreakpoint() const { return tempBreakpoint_; }

    void addWatchpoint(uint32_t addr) {
        uint32_t a = addr & 0x00FFFFFCu;
        for (auto& w : watchpoints_) {
            if (w.addr == a) { w.lastVal = mem_.read32(a); return; }
        }
        watchpoints_.push_back({a, mem_.read32(a)});
    }
    void removeWatchpoint(uint32_t addr) {
        uint32_t a = addr & 0x00FFFFFCu;
        for (auto it = watchpoints_.begin(); it != watchpoints_.end(); ++it) {
            if (it->addr == a) { watchpoints_.erase(it); return; }
        }
    }
    bool hasWatchpoint(uint32_t addr) const {
        uint32_t a = addr & 0x00FFFFFCu;
        for (const auto& w : watchpoints_) if (w.addr == a) return true;
        return false;
    }
    void clearWatchpoints() { watchpoints_.clear(); hitWatchpoint = false; }
    const std::vector<Watchpoint>& watchpoints() const { return watchpoints_; }

    // Opt-in Live Execution Hotspot Profiler (0% overhead in hot runLoop when disabled!)
    void setProfilerEnabled(bool enabled) { profilerEnabled_ = enabled; }
    bool profilerEnabled() const { return profilerEnabled_; }
    void clearProfileSamples() { profileSamples_.clear(); profileTotalSamples_ = 0; }
    uint64_t profileTotalSamples() const { return profileTotalSamples_; }
    std::vector<std::pair<uint32_t, uint64_t>> topHotspots(size_t maxCount = 15) const;

    // Execute up to maxCycles instructions in high-speed threaded dispatch loop.
    // Stops early on halt, yieldRequested, or error. Returns instructions executed.
    uint32_t run(uint32_t maxCycles);

    // Execute until pc == stopPc (used for re-entrant CFM TVector / Mixed Mode callbacks)
    uint32_t runUntil(uint32_t stopPc, uint32_t maxCycles = 5000000u);

    // Re-entrantly invoke a Classic Mac CFM Transition Vector {codeAddr, tocPtr}
    // passing up to 8 integer arguments in r3..r10. Restores caller PC/LR/R2/R1.
    // Returns r3 (and optionally writes r4 into *outR4 for 64-bit returns).
    uint32_t callTVector(uint32_t tvecAddr,
                         const uint32_t* args = nullptr,
                         uint32_t argCount = 0,
                         uint32_t maxCycles = 5000000u,
                         uint32_t* outR4 = nullptr);

    // -------------------------------------------------------------------------
    // User-mode Architectural State (PowerPC 601/603/604/G3)
    // -------------------------------------------------------------------------
    uint32_t gpr[32] = {};
    double   fpr[32] = {};
    uint32_t cr      = 0;
    uint32_t lr      = 0;
    uint32_t ctr     = 0;
    uint32_t xer     = 0;
    uint32_t fpscr   = 0;
    uint32_t msr     = 0x0000D032u; // Standard PowerPC G3 user-mode MSR (FP|ME|IR|DR|PR)
    uint32_t pc      = 0;
    uint64_t tbr     = 0;       // 64-bit Time Base Register (mftb/mftbu)
    uint32_t pvr     = 0x00080200u; // PowerPC 750 (G3) rev 2.0
    uint32_t mq      = 0;       // PowerPC 601 MQ register (SPR 0)
    uint32_t vrsave  = 0;       // AltiVec VRSAVE (SPR 256)

    // Atomic reservation state for lwarx / stwcx.
    uint32_t reserveAddr  = 0;
    bool     reserveValid = false;

    uint64_t totalInstructions = 0;
    bool     halted            = false;
    bool     yieldRequested    = false;
    bool     traceEnabled      = false; // Optional per-insn ring buffer inside fast run()
    bool     hitBreakpoint        = false;
    bool     hitTempBreakpoint    = false; // last stop was a Run-to-Cursor target
    uint32_t lastBreakpointPc     = 0;
    bool     hitWatchpoint        = false;
    uint32_t lastWatchpointAddr   = 0;
    uint32_t lastWatchpointOldVal = 0;
    uint32_t lastWatchpointNewVal = 0;
    std::string lastError;

    // Ring buffer execution trace (always updated in step(), and in run() when traceEnabled)
    struct TraceEntry {
        uint32_t pc   = 0;
        uint32_t insn = 0;
    };
    static constexpr uint32_t TRACE_SIZE = 32;
    TraceEntry traceBuf[TRACE_SIZE]{};
    uint32_t   tracePos = 0;

    std::string formatRecentTrace(int maxEntries = 12) const;
    static std::string disassemble(uint32_t insn, uint32_t pc = 0);

    // CR field helpers (crf 0..7; IBM bit 0..31)
    inline uint32_t getCRField(uint32_t crf) const {
        return (cr >> ((7u - crf) * 4u)) & 0xFu;
    }
    inline void setCRField(uint32_t crf, uint32_t val4) {
        uint32_t shift = (7u - crf) * 4u;
        cr = (cr & ~(0xFu << shift)) | ((val4 & 0xFu) << shift);
    }
    inline uint32_t getCRBit(uint32_t bit) const {
        return (cr >> (31u - bit)) & 1u;
    }
    inline void setCRBit(uint32_t bit, uint32_t v) {
        uint32_t mask = 1u << (31u - bit);
        if (v) cr |= mask;
        else   cr &= ~mask;
    }

    // Raw 64-bit IEEE-754 FPR bit helpers (for fctiw/fctiwz/stfiwx/mffs/fneg/fabs/fmr)
    inline uint64_t fprBits(uint32_t idx) const {
        uint64_t bits;
        std::memcpy(&bits, &fpr[idx & 31u], sizeof(bits));
        return bits;
    }
    inline void setFprBits(uint32_t idx, uint64_t bits) {
        std::memcpy(&fpr[idx & 31u], &bits, sizeof(bits));
    }

    Memory& memory() { return mem_; }
    const Memory& memory() const { return mem_; }

private:
    Memory& mem_;
    ImportHandler importHandler_;

    // Precomputed 32x32 PowerPC rotate mask table (MB, ME)
    static const std::array<std::array<uint32_t, 32>, 32> kMaskTable;

    // Helper routines for cold / complex instructions (keeps run() I-cache hot)
#if defined(__GNUC__) || defined(__clang__)
#define PPC_NOINLINE __attribute__((noinline))
#else
#define PPC_NOINLINE
#endif
    PPC_NOINLINE void execOp19Cold(uint32_t insn, uint32_t& curPc, uint32_t& curCr, uint32_t& curLr, uint32_t& curCtr);
    PPC_NOINLINE void execOp31Cold(uint32_t insn, uint32_t& curPc, uint32_t& curCr, uint32_t& curLr,
                                   uint32_t& curCtr, uint32_t& curXer, uint32_t executedSoFar);
    PPC_NOINLINE void execFloatSingle(uint32_t insn, uint32_t& curCr);
    PPC_NOINLINE void execFloatDouble(uint32_t insn, uint32_t& curCr);
    PPC_NOINLINE void execFloatLoadStore(uint32_t op, uint32_t insn);
    PPC_NOINLINE void execSyscall(uint32_t insn, uint32_t insnPc);
    PPC_NOINLINE void execTrap(uint32_t to, uint32_t a, uint32_t b, uint32_t insnPc);
    PPC_NOINLINE void raiseFault(const char* reason, uint32_t faultPc, uint32_t insn);
#undef PPC_NOINLINE

    // Core loop parameterized on stopPc, trace, and zero-overhead breakpoint check
    template <bool CheckStopPc, bool RecordTrace, bool CheckBreakpoints>
    uint32_t runLoop(uint32_t maxCycles, uint32_t stopPc);

    std::unordered_set<uint32_t> breakpoints_;
    std::vector<Watchpoint> watchpoints_;
    uint32_t tempBreakpoint_ = 0;
    bool profilerEnabled_ = false;
    uint64_t profileTotalSamples_ = 0;
    std::unordered_map<uint32_t, uint64_t> profileSamples_;
};

} // namespace mac
