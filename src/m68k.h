#pragma once

#include "memory.h"
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace mac {

// Motorola 68000 Status Register flags
namespace sr {
    static constexpr uint16_t C = 0x0001; // Carry
    static constexpr uint16_t V = 0x0002; // Overflow
    static constexpr uint16_t Z = 0x0004; // Zero
    static constexpr uint16_t N = 0x0008; // Negative
    static constexpr uint16_t X = 0x0010; // Extend
    static constexpr uint16_t S = 0x2000; // Supervisor mode
    static constexpr uint16_t T = 0x8000; // Trace
}

namespace detail {
constexpr std::array<uint8_t, 256> makeM68kCondTable() {
    std::array<uint8_t, 256> t{};
    for (int cc = 0; cc < 16; ++cc) {
        for (int f = 0; f < 16; ++f) {
            bool c = (f & 1) != 0;
            bool v = (f & 2) != 0;
            bool z = (f & 4) != 0;
            bool n = (f & 8) != 0;
            bool r = false;
            switch (cc) {
                case 0x0: r = true; break;                  // T
                case 0x1: r = false; break;                 // F
                case 0x2: r = !c && !z; break;              // HI
                case 0x3: r = c || z; break;                // LS
                case 0x4: r = !c; break;                    // CC / HS
                case 0x5: r = c; break;                     // CS / LO
                case 0x6: r = !z; break;                    // NE
                case 0x7: r = z; break;                     // EQ
                case 0x8: r = !v; break;                    // VC
                case 0x9: r = v; break;                     // VS
                case 0xA: r = !n; break;                    // PL
                case 0xB: r = n; break;                     // MI
                case 0xC: r = (n == v); break;              // GE
                case 0xD: r = (n != v); break;              // LT
                case 0xE: r = !z && (n == v); break;        // GT
                case 0xF: r = z || (n != v); break;         // LE
            }
            t[static_cast<size_t>((cc << 4) | f)] = r ? 1 : 0;
        }
    }
    return t;
}
inline constexpr std::array<uint8_t, 256> kM68kCondTable = makeM68kCondTable();
} // namespace detail

class M68kCPU {
public:
    using TrapHandler = std::function<void(uint16_t opcode, M68kCPU& cpu)>;

    explicit M68kCPU(Memory& mem);

    void reset();
    void setTrapHandler(TrapHandler handler) { trapHandler_ = std::move(handler); }

    // Execute a single 68000 instruction; returns approximate cycle count
    int step();

    // Execute up to maxInstructions (stops immediately if halted or yieldRequested)
    int run(int maxInstructions);

    // Cooperative yield hook for Toolbox idle traps (_WaitNextEvent/_GetNextEvent/_ModalDialog)
    void requestYield() { yieldRequested = true; }

    // -------------------------------------------------------------------------
    // Zero-Overhead 68000 PC Breakpoints & 32-bit Data Watchpoints
    // -------------------------------------------------------------------------
    struct Watchpoint {
        uint32_t addr    = 0;
        uint32_t lastVal = 0;
    };

    void addBreakpoint(uint32_t addr)    { breakpoints_.insert(addr & 0x00FFFFFEu); }
    void removeBreakpoint(uint32_t addr) { breakpoints_.erase(addr & 0x00FFFFFEu); }
    void toggleBreakpoint(uint32_t addr) {
        uint32_t a = addr & 0x00FFFFFEu;
        if (breakpoints_.count(a)) breakpoints_.erase(a);
        else breakpoints_.insert(a);
    }
    bool hasBreakpoint(uint32_t addr) const { return breakpoints_.count(addr & 0x00FFFFFEu) != 0u; }
    void clearBreakpoints() { breakpoints_.clear(); tempBreakpoint_ = 0u; hitBreakpoint = false; hitTempBreakpoint = false; }
    const std::unordered_set<uint32_t>& breakpoints() const { return breakpoints_; }

    // Run to Cursor: one-shot temporary breakpoint, auto-cleared when hit (sets hitBreakpoint +
    // hitTempBreakpoint). 0% overhead in runHot() when unset (0 = none; $000000 is the vector table).
    void setTempBreakpoint(uint32_t addr) { tempBreakpoint_ = addr & 0x00FFFFFEu; }
    void clearTempBreakpoint() { tempBreakpoint_ = 0u; }
    uint32_t tempBreakpoint() const { return tempBreakpoint_; }

    void addWatchpoint(uint32_t addr) {
        uint32_t a = addr & 0x00FFFFFEu;
        for (auto& w : watchpoints_) {
            if (w.addr == a) { w.lastVal = mem_.read32(a); return; }
        }
        watchpoints_.push_back({a, mem_.read32(a)});
    }
    void removeWatchpoint(uint32_t addr) {
        uint32_t a = addr & 0x00FFFFFEu;
        for (auto it = watchpoints_.begin(); it != watchpoints_.end(); ++it) {
            if (it->addr == a) { watchpoints_.erase(it); return; }
        }
    }
    bool hasWatchpoint(uint32_t addr) const {
        uint32_t a = addr & 0x00FFFFFEu;
        for (const auto& w : watchpoints_) if (w.addr == a) return true;
        return false;
    }
    void clearWatchpoints() { watchpoints_.clear(); hitWatchpoint = false; }
    const std::vector<Watchpoint>& watchpoints() const { return watchpoints_; }

    // Opt-in Live Execution Hotspot Profiler (0% overhead in runHot() when disabled!)
    void setProfilerEnabled(bool enabled) { profilerEnabled_ = enabled; }
    bool profilerEnabled() const { return profilerEnabled_; }
    void clearProfileSamples() { profileSamples_.clear(); profileTotalSamples_ = 0; }
    uint64_t profileTotalSamples() const { return profileTotalSamples_; }
    std::vector<std::pair<uint32_t, uint64_t>> topHotspots(size_t maxCount = 15) const;

    // Registers
    uint32_t d[8] = {};
    uint32_t a[8] = {}; // a[7] is SP
    uint32_t pc = 0;
    uint16_t sr = 0x2700;
    uint32_t usp = 0;
    uint32_t ssp = 0;

    bool halted = false;
    bool yieldRequested = false;
    bool hitBreakpoint = false;
    bool hitTempBreakpoint = false; // last stop was a Run-to-Cursor target
    uint32_t lastBreakpointPc = 0;
    bool hitWatchpoint = false;
    uint32_t lastWatchpointAddr = 0;
    uint32_t lastWatchpointOldVal = 0;
    uint32_t lastWatchpointNewVal = 0;
    uint32_t trapccCount = 0;
    uint32_t lastTrapccPc = 0;
    uint32_t lastTrapccOperand = 0;
    uint64_t totalInstructions = 0;
    uint64_t totalCycles = 0;
    uint32_t zeroOpRun_ = 0;
    uint64_t lastZeroInsn_ = ~0ull;
    std::string lastError;

    // Ring buffer of last 16 executed (PC, opcode) pairs for instant fault diagnosis
    struct TraceEntry { uint32_t pc = 0; uint16_t op = 0; };
    TraceEntry traceBuf[16]{};
    uint32_t tracePos = 0;
    std::string formatRecentTrace(int maxEntries = 6) const;

    // Inline stack helpers (big-endian on A7 — hot in every Pascal Toolbox trap!)
    inline void push16(uint16_t val) {
        a[7] -= 2;
        mem_.write16(a[7], val);
    }

    inline void push32(uint32_t val) {
        a[7] -= 4;
        mem_.write32(a[7], val);
    }

    inline uint16_t pop16() {
        uint16_t v = mem_.read16(a[7]);
        a[7] += 2;
        return v;
    }

    inline uint32_t pop32() {
        uint32_t v = mem_.read32(a[7]);
        a[7] += 4;
        return v;
    }

    // Condition code helpers (branchless 256-byte LUT for evalCond!)
    inline bool flagC() const { return (sr & sr::C) != 0; }
    inline bool flagV() const { return (sr & sr::V) != 0; }
    inline bool flagZ() const { return (sr & sr::Z) != 0; }
    inline bool flagN() const { return (sr & sr::N) != 0; }
    inline bool flagX() const { return (sr & sr::X) != 0; }
    inline void setFlag(uint16_t mask, bool v) { if (v) sr |= mask; else sr &= static_cast<uint16_t>(~mask); }
    void setNZ(uint32_t val, int size); // size: 1, 2, 4
    inline bool evalCond(uint8_t cc) const {
        return detail::kM68kCondTable[((cc & 0xFu) << 4) | (sr & 0xFu)] != 0;
    }

    // Disassembler for live 68000 debugger
    std::string disassemble(uint32_t addr, uint32_t* nextAddr = nullptr) const;
    std::string formatSR() const;

    Memory& memory() { return mem_; }
    const Memory& memory() const { return mem_; }

private:
    Memory& mem_;
    TrapHandler trapHandler_;
    std::unordered_set<uint32_t> breakpoints_;
    uint32_t tempBreakpoint_ = 0;
    bool dbgStopLatched_ = false; // breakpoint/watchpoint stop awaiting debugger acknowledgement
    std::vector<Watchpoint> watchpoints_;
    bool profilerEnabled_ = false;
    uint64_t profileTotalSamples_ = 0;
    std::unordered_map<uint32_t, uint64_t> profileSamples_;

    int  runHot(int maxInstructions);
    int  runWithDebugTraps(int maxInstructions);
    bool checkWatchpoints();

    struct EA {
        bool isRegD = false;
        bool isRegA = false;
        bool isImm  = false;
        uint8_t reg = 0;
        uint32_t addr = 0;
        uint32_t immVal = 0;
    };

    inline uint16_t fetch16() {
        uint16_t v = mem_.read16(pc);
        pc = (pc + 2u) & 0x00FFFFFFu;
        return v;
    }

    inline uint32_t fetch32() {
        uint32_t v = mem_.read32(pc);
        pc = (pc + 4u) & 0x00FFFFFFu;
        return v;
    }

    EA decodeEA(uint8_t mode, uint8_t reg, int size);
    uint32_t readEA(const EA& ea, int size);
    void writeEA(const EA& ea, int size, uint32_t val);
    uint32_t calcEffectiveAddr(uint8_t mode, uint8_t reg);

    uint32_t doAdd(uint32_t dst, uint32_t src, int size, bool withX);
    uint32_t doSub(uint32_t dst, uint32_t src, int size, bool withX, bool setX = true);

    // Cold/rare instruction helpers (kept out of hot run() loop frame!)
    void faultInvalidPC(uint32_t opPC);
    void faultZeroRun(uint32_t opPC);
    void faultFLine(uint16_t op, uint32_t opPC);
    void execSlow(uint16_t op, uint32_t opPC);
    void execGroup0Misc(uint16_t op);
    void execGroup4Misc(uint16_t op);
    void execGroup8Misc(uint16_t op);
    void execBitfield(uint16_t op);
    void execMovem(uint16_t op);
    void execMovep(uint16_t op);
    void execAbcd(uint16_t op);
};

} // namespace mac
