#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace mac::macpkg {

// Exact MacBinary II CRC-16-CCITT (polynomial 0x1021, initial value 0, non-reflected)
uint16_t crc16CCITT(const uint8_t* data, size_t len);

// Pack a 4-character Macintosh OSType / ResType constant
constexpr uint32_t fourCC(char a, char b, char c, char d) {
    return (static_cast<uint32_t>(static_cast<uint8_t>(a)) << 24) |
           (static_cast<uint32_t>(static_cast<uint8_t>(b)) << 16) |
           (static_cast<uint32_t>(static_cast<uint8_t>(c)) << 8)  |
            static_cast<uint32_t>(static_cast<uint8_t>(d));
}

struct PackagedFile {
    std::string name;               // MacRoman filename (1..31 chars for HFS, 1..63 for MacBinary II)
    uint32_t fileType = fourCC('T', 'E', 'X', 'T');
    uint32_t creator  = fourCC('t', 't', 'x', 't');
    uint16_t finderFlags = 0;       // e.g. 0x2000 = kHasBundle for APPL
    int16_t  iconY = 0;
    int16_t  iconX = 0;
    std::vector<uint8_t> dataFork;
    std::vector<uint8_t> resourceFork;
};

// Serialize a file with optional data & resource forks as a spec-compliant MacBinary II (.bin) buffer.
std::vector<uint8_t> writeMacBinaryII(const PackagedFile& file);

// Build a spec-compliant HFS (.dsk) volume image containing root files with both data & resource forks.
// Default totalBytes is 1,474,560 bytes (standard 1.44 MB Macintosh floppy); supports 800 KB .. 16 MB.
bool buildHFSDiskImage(const std::string& volumeName,
                       const std::vector<PackagedFile>& files,
                       std::vector<uint8_t>& outImage,
                       std::string& errorMsg,
                       uint32_t totalBytes = 1474560u);

// Wrap raw big-endian PowerPC machine code + optional initial data into a valid Apple 'Joy!peff' ('pwpc')
// data fork + Macintosh ResourceFork ('cfrg' #0, 'SIZE' #-1, optional 'HRES' #0, 'vers' #1, 'BNDL',
// 'FREF', and clean-room 32x32 'ICN#' icon + mask).
bool buildSelfContainedPEFApp(const std::string& fragName,
                              uint32_t creator,
                              const std::vector<uint8_t>& ppcCodeBE,
                              const std::vector<uint8_t>& initDataBytes,
                              std::vector<uint8_t>& outDataFork,
                              std::vector<uint8_t>& outRsrcFork,
                              std::string& errorMsg,
                              uint32_t codeEntryOffset = 0u,
                              bool includeHiRes = true);

// Build the clean-room ClassicMac PowerPC sample machine code bytes (from apps/ppc_sdk/hello_ppc.cpp,
// GCC 15.2.0 -mcpu=603e -O2 -ffreestanding -nostdlib).
std::vector<uint8_t> sampleHelloPPCCodeBE();

// Build the full clean-room packaging suite into outDir:
//   - HelloPPC.bin         (MacBinary II PowerPC PEF app)
//   - ClassicMac_Apps.dsk  (1.44 MB HFS disk image with HelloPPC, ReadMe.txt, About_HFS.txt)
bool buildPackagedSuite(const std::string& outDir, std::string& errorMsg);

} // namespace mac::macpkg
