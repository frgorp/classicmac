#pragma once

#include "memory.h"
#include <cstdint>
#include <functional>
#include <string>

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

class M68kCPU {
public:
    using TrapHandler = std::function<void(uint16_t opcode, M68kCPU& cpu)>;

    explicit M68kCPU(Memory& mem);

    void reset();
    void setTrapHandler(TrapHandler handler) { trapHandler_ = std::move(handler); }

    // Execute a single 68000 instruction; returns approximate cycle count
    int step();

    // Execute up to maxInstructions (stops early if halted or stopped)
    int run(int maxInstructions);

    // Registers
    uint32_t d[8] = {};
    uint32_t a[8] = {}; // a[7] is SP
    uint32_t pc = 0;
    uint16_t sr = 0x2700;
    uint32_t usp = 0;
    uint32_t ssp = 0;

    bool halted = false;
    uint64_t totalInstructions = 0;
    uint64_t totalCycles = 0;
    uint32_t zeroOpRun_ = 0;
    std::string lastError;

    // Ring buffer of last 16 executed (PC, opcode) pairs for instant fault diagnosis
    struct TraceEntry { uint32_t pc = 0; uint16_t op = 0; };
    TraceEntry traceBuf[16]{};
    uint32_t tracePos = 0;
    std::string formatRecentTrace(int maxEntries = 6) const;

    // Stack helpers (big-endian on A7)
    void push16(uint16_t val);
    void push32(uint32_t val);
    uint16_t pop16();
    uint32_t pop32();

    // Condition code helpers
    bool flagC() const { return (sr & sr::C) != 0; }
    bool flagV() const { return (sr & sr::V) != 0; }
    bool flagZ() const { return (sr & sr::Z) != 0; }
    bool flagN() const { return (sr & sr::N) != 0; }
    bool flagX() const { return (sr & sr::X) != 0; }
    void setFlag(uint16_t mask, bool v) { if (v) sr |= mask; else sr &= ~mask; }
    void setNZ(uint32_t val, int size); // size: 1, 2, 4
    bool evalCond(uint8_t cc) const;

    // Disassembler for live 68000 debugger
    std::string disassemble(uint32_t addr, uint32_t* nextAddr = nullptr) const;
    std::string formatSR() const;

    Memory& memory() { return mem_; }
    const Memory& memory() const { return mem_; }

private:
    Memory& mem_;
    TrapHandler trapHandler_;

    struct EA {
        bool isRegD = false;
        bool isRegA = false;
        bool isImm  = false;
        uint8_t reg = 0;
        uint32_t addr = 0;
        uint32_t immVal = 0;
    };

    uint16_t fetch16();
    uint32_t fetch32();

    EA decodeEA(uint8_t mode, uint8_t reg, int size);
    uint32_t readEA(const EA& ea, int size);
    void writeEA(const EA& ea, int size, uint32_t val);
    uint32_t calcEffectiveAddr(uint8_t mode, uint8_t reg);

    uint32_t doAdd(uint32_t dst, uint32_t src, int size, bool withX);
    uint32_t doSub(uint32_t dst, uint32_t src, int size, bool withX, bool setX = true);

    void execGroup0(uint16_t op); // Bit manipulation / MOVEP / Immediate
    void execMove(uint16_t op, int size);
    void execGroup4(uint16_t op); // Miscellaneous
    void execGroup5(uint16_t op); // ADDQ / SUBQ / Scc / DBcc
    void execGroup6(uint16_t op); // Bcc / BRA / BSR
    void execGroup7(uint16_t op); // MOVEQ
    void execGroup8(uint16_t op); // OR / DIV / SBCD
    void execGroup9(uint16_t op); // SUB / SUBX / SUBA
    void execGroupB(uint16_t op); // CMP / EOR / CMPA / CMPM
    void execGroupC(uint16_t op); // AND / MUL / ABCD / EXG
    void execGroupD(uint16_t op); // ADD / ADDX / ADDA
    void execGroupE(uint16_t op); // Shift / Rotate
};

} // namespace mac
