#include "mem_inspector.h"
#include <cctype>
#include <cstdio>
#include <cstdlib>

namespace mac {

bool MemInspector::parseHexAddress(const std::string& text, uint32_t& outAddr) {
    size_t i = 0;
    while (i < text.size() && std::isspace(static_cast<unsigned char>(text[i]))) ++i;
    if (i >= text.size()) return false;
    if (text[i] == '$') ++i;
    else if (i + 1 < text.size() && text[i] == '0' && (text[i + 1] == 'x' || text[i + 1] == 'X')) i += 2;
    if (i >= text.size()) return false;

    uint32_t val = 0;
    bool any = false;
    while (i < text.size()) {
        unsigned char ch = static_cast<unsigned char>(text[i]);
        if (std::isspace(ch)) break;
        int digit = -1;
        if (ch >= '0' && ch <= '9') digit = ch - '0';
        else if (ch >= 'a' && ch <= 'f') digit = 10 + (ch - 'a');
        else if (ch >= 'A' && ch <= 'F') digit = 10 + (ch - 'A');
        else return false;
        val = (val << 4) | static_cast<uint32_t>(digit);
        any = true;
        ++i;
    }
    if (!any) return false;
    outAddr = val & 0x00FFFFFFu;
    return true;
}

bool MemInspector::parseHexBytes(const std::string& text, std::vector<uint8_t>& outBytes) {
    outBytes.clear();
    std::string hex;
    hex.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        char c = text[i];
        if (std::isspace(static_cast<unsigned char>(c)) || c == ',' || c == '-' || c == ':') continue;
        if (c == '$') continue;
        if (c == '0' && i + 1 < text.size() && (text[i + 1] == 'x' || text[i + 1] == 'X')) {
            ++i;
            continue;
        }
        if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
        hex.push_back(c);
    }
    if (hex.empty() || (hex.size() & 1u) != 0) return false;

    auto nibble = [](char c) -> uint8_t {
        if (c >= '0' && c <= '9') return static_cast<uint8_t>(c - '0');
        if (c >= 'a' && c <= 'f') return static_cast<uint8_t>(10 + (c - 'a'));
        return static_cast<uint8_t>(10 + (c - 'A'));
    };

    for (size_t i = 0; i < hex.size(); i += 2) {
        outBytes.push_back(static_cast<uint8_t>((nibble(hex[i]) << 4) | nibble(hex[i + 1])));
    }
    return !outBytes.empty();
}

std::string MemInspector::formatHexDump(const Memory& mem, uint32_t baseAddr,
                                        int numRows, int bytesPerRow) {
    baseAddr &= 0x00FFFFFFu;
    std::string out;
    out.reserve(static_cast<size_t>(numRows) * 80);

    // Header row
    out += "Address   00 01 02 03 04 05 06 07  08 09 0A 0B 0C 0D 0E 0F  ASCII\n";
    out += "---------------------------------------------------------------------------\n";

    char line[128];
    for (int r = 0; r < numRows; ++r) {
        uint32_t rowAddr = (baseAddr + static_cast<uint32_t>(r * bytesPerRow)) & 0x00FFFFFFu;
        int pos = std::snprintf(line, sizeof(line), "$%06X:  ", rowAddr);
        char ascii[32];
        for (int c = 0; c < bytesPerRow; ++c) {
            uint8_t b = mem.read8(rowAddr + static_cast<uint32_t>(c));
            pos += std::snprintf(line + pos, sizeof(line) - static_cast<size_t>(pos),
                                 (c == 7) ? "%02X  " : "%02X ", b);
            ascii[c] = (b >= 32 && b < 127) ? static_cast<char>(b) : '.';
        }
        ascii[bytesPerRow] = '\0';
        std::snprintf(line + pos, sizeof(line) - static_cast<size_t>(pos), " %s\n", ascii);
        out += line;
    }
    return out;
}

size_t MemInspector::writeMemory(Memory& mem, uint32_t addr, MemWriteKind kind,
                                 const std::string& valueText, std::string& statusMsg) {
    addr &= 0x00FFFFFFu;
    if (addr >= RAM_SIZE) {
        statusMsg = "Address is outside writable RAM ($000000-$3FFFFF).";
        return 0;
    }

    char buf[128];
    switch (kind) {
        case MemWriteKind::HexBytes: {
            std::vector<uint8_t> bytes;
            if (!parseHexBytes(valueText, bytes)) {
                statusMsg = "Invalid hex bytes (use even-length hex like 'FF 00 AA 55').";
                return 0;
            }
            for (size_t i = 0; i < bytes.size(); ++i) {
                mem.write8(addr + static_cast<uint32_t>(i), bytes[i]);
            }
            std::snprintf(buf, sizeof(buf), "Wrote %zu byte(s) at $%06X.", bytes.size(), addr);
            statusMsg = buf;
            return bytes.size();
        }
        case MemWriteKind::Byte8: {
            uint32_t val = 0;
            if (!parseHexAddress(valueText, val)) {
                statusMsg = "Invalid 8-bit hex value.";
                return 0;
            }
            mem.write8(addr, static_cast<uint8_t>(val & 0xFF));
            std::snprintf(buf, sizeof(buf), "Wrote byte $%02X to $%06X.", val & 0xFF, addr);
            statusMsg = buf;
            return 1;
        }
        case MemWriteKind::Word16BE: {
            uint32_t val = 0;
            if (!parseHexAddress(valueText, val)) {
                statusMsg = "Invalid 16-bit hex value.";
                return 0;
            }
            mem.write16(addr, static_cast<uint16_t>(val & 0xFFFF));
            std::snprintf(buf, sizeof(buf), "Wrote word $%04X (BE) to $%06X.", val & 0xFFFF, addr);
            statusMsg = buf;
            return 2;
        }
        case MemWriteKind::Long32BE: {
            // Allow full 32-bit hex value
            std::vector<uint8_t> tmp;
            uint32_t val = 0;
            size_t i = 0;
            while (i < valueText.size() && std::isspace(static_cast<unsigned char>(valueText[i]))) ++i;
            if (i < valueText.size() && valueText[i] == '$') ++i;
            else if (i + 1 < valueText.size() && valueText[i] == '0' && (valueText[i + 1] == 'x' || valueText[i + 1] == 'X')) i += 2;
            if (i >= valueText.size()) { statusMsg = "Invalid 32-bit hex value."; return 0; }
            bool any = false;
            while (i < valueText.size() && !std::isspace(static_cast<unsigned char>(valueText[i]))) {
                unsigned char ch = static_cast<unsigned char>(valueText[i]);
                int d = (ch >= '0' && ch <= '9') ? (ch - '0')
                      : (ch >= 'a' && ch <= 'f') ? (10 + ch - 'a')
                      : (ch >= 'A' && ch <= 'F') ? (10 + ch - 'A') : -1;
                if (d < 0) { statusMsg = "Invalid 32-bit hex value."; return 0; }
                val = (val << 4) | static_cast<uint32_t>(d);
                any = true;
                ++i;
            }
            if (!any) { statusMsg = "Invalid 32-bit hex value."; return 0; }
            mem.write32(addr, val);
            std::snprintf(buf, sizeof(buf), "Wrote long $%08X (BE) to $%06X.", val, addr);
            statusMsg = buf;
            return 4;
        }
        case MemWriteKind::AsciiText: {
            if (valueText.empty()) {
                statusMsg = "ASCII text is empty.";
                return 0;
            }
            mem.writeBytes(addr, valueText.data(), static_cast<uint32_t>(valueText.size()));
            std::snprintf(buf, sizeof(buf), "Wrote %zu ASCII byte(s) to $%06X.", valueText.size(), addr);
            statusMsg = buf;
            return valueText.size();
        }
    }
    return 0;
}

bool MemInspector::findBytes(const Memory& mem, uint32_t startAddr,
                             const std::vector<uint8_t>& pattern, uint32_t& foundAddr) {
    if (pattern.empty()) return false;
    startAddr &= 0x00FFFFFFu;
    if (startAddr >= RAM_SIZE || pattern.size() > RAM_SIZE) return false;
    const uint8_t* ram = mem.rawRam();
    uint32_t limit = RAM_SIZE - static_cast<uint32_t>(pattern.size());
    for (uint32_t addr = startAddr; addr <= limit; ++addr) {
        if (ram[addr] == pattern[0]) {
            bool match = true;
            for (size_t j = 1; j < pattern.size(); ++j) {
                if (ram[addr + j] != pattern[j]) {
                    match = false;
                    break;
                }
            }
            if (match) {
                foundAddr = addr;
                return true;
            }
        }
    }
    return false;
}

} // namespace mac
