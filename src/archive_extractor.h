#pragma once

#include "disk_loader.h"
#include <cstdint>
#include <string>
#include <vector>

namespace mac {

// Self-contained Classic Macintosh archive extractor supporting:
//   - BinHex 4.0 (.hqx)
//   - StuffIt Classic v1.5 - v4.5 (.sit, .sea: SIT!/ST46..STi4, Methods 0, 1, 2, 3, 13)
//   - StuffIt 5 (.sit, .sea: "StuffIt (c)1997-", Methods 0, 13, 15 Arsenic)
//   - Recursive unwrapping (.sit.hqx, .sit.bin, .sea.bin, .dsk.sit, etc.)
class ArchiveExtractor {
public:
    // Quick filename extension check (.sit, .hqx, .sea)
    static bool isArchiveFilename(const std::string& filename);

    // Content/signature check (detects BinHex 4.0, StuffIt Classic, StuffIt 5,
    // or a MacBinary/SEA container wrapping a StuffIt archive).
    static bool isArchiveBuffer(const std::vector<uint8_t>& raw, const std::string& filename = "");

    // Unified extraction entry point with recursive unwrapping (max depth 4).
    // Populates outVol with extracted Classic Mac files (preserving Type, Creator,
    // Data Fork, and Resource Fork).
    static bool extract(const std::vector<uint8_t>& raw, const std::string& filename,
                        MountedVolume& outVol, std::string& errorMsg, int depth = 0);

    // Format-specific parsers (also directly unit-testable)
    static bool extractBinHex(const std::vector<uint8_t>& raw, MacFileRecord& outFile, std::string& errorMsg);
    static bool extractStuffItClassic(const std::vector<uint8_t>& raw, size_t baseOff,
                                      const std::string& archiveName,
                                      MountedVolume& outVol, std::string& errorMsg);
    static bool extractStuffIt5(const std::vector<uint8_t>& raw, size_t baseOff,
                                const std::string& archiveName,
                                MountedVolume& outVol, std::string& errorMsg);

    // CRC helpers
    static uint16_t crc16Xmodem(const uint8_t* data, size_t len, uint16_t init = 0);
    static uint16_t crc16Arc(const uint8_t* data, size_t len, uint16_t init = 0);

    // StuffIt / BinHex decompression codecs
    static bool decompressRLE90(const uint8_t* src, size_t srcLen, std::vector<uint8_t>& out,
                                size_t maxOut = 32 * 1024 * 1024);
    static bool decompressLZW14(const uint8_t* src, size_t srcLen, size_t expectedLen,
                                std::vector<uint8_t>& out);
    static bool decompressHuffman(const uint8_t* src, size_t srcLen, size_t expectedLen,
                                  std::vector<uint8_t>& out);
    static bool decompressMethod13(const uint8_t* src, size_t srcLen, size_t expectedLen,
                                   std::vector<uint8_t>& out);
    static bool decompressArsenic(const uint8_t* src, size_t srcLen, size_t expectedLen,
                                  std::vector<uint8_t>& out);

    // StuffIt codec dispatch
    static bool decompressStuffItFork(uint8_t method, const uint8_t* src, size_t srcLen,
                                      size_t expectedLen, std::vector<uint8_t>& out,
                                      std::string& errorMsg);
};

} // namespace mac
