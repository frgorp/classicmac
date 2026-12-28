#pragma once

#include "memory.h"
#include <cstdint>
#include <string>
#include <vector>

namespace mac {

enum class MemWriteKind {
    HexBytes = 0, // Space-separated hex bytes, e.g. "FF 00 AA 55"
    Byte8,        // Single 8-bit hex value
    Word16BE,     // 16-bit big-endian hex value
    Long32BE,     // 32-bit big-endian hex value
    AsciiText     // Raw ASCII string
};

class MemInspector {
public:
    // Parse a 24-bit hex address string (accepts optional "0x" or "$")
    static bool parseHexAddress(const std::string& text, uint32_t& outAddr);

    // Parse a full 32-bit hex integer (accepts optional "0x" or "$", does not mask to 24 bits)
    static bool parseHexU32(const std::string& text, uint32_t& outVal);

    // Parse space/comma separated hex bytes (e.g. "4E 71 FF 00" or "4E71FF00")
    static bool parseHexBytes(const std::string& text, std::vector<uint8_t>& outBytes);

    // Format a classic 16-byte-per-row Hex + ASCII dump starting at baseAddr
    static std::string formatHexDump(const Memory& mem, uint32_t baseAddr,
                                     int numRows = 24, int bytesPerRow = 16);

    // Write to main memory using the chosen format; returns number of bytes written (0 on error)
    static size_t writeMemory(Memory& mem, uint32_t addr, MemWriteKind kind,
                              const std::string& valueText, std::string& statusMsg);

    // Search RAM [startAddr, RAM_SIZE) for a byte pattern; returns true and sets foundAddr if found
    static bool findBytes(const Memory& mem, uint32_t startAddr,
                          const std::vector<uint8_t>& pattern, uint32_t& foundAddr);
};

} // namespace mac
