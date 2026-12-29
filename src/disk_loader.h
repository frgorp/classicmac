#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace mac {

struct MacFileRecord {
    std::string name;
    uint32_t fileType = 0;     // e.g. 'APPL', 'TEXT', 'PNTG'
    uint32_t creator  = 0;     // e.g. 'MACA', 'ttxt', 'MPNT'
    uint32_t prevFileType = 0; // Original type before toggling executable bit
    bool executable = false;   // Explicit executable bit (+x / APPL)
    bool isFolder = false;
    uint32_t parentId = 0;
    uint32_t nodeId = 0;
    std::string hostPath;      // Bound host filesystem path (if on a Host Folder volume)
    std::vector<uint8_t> dataFork;
    std::vector<uint8_t> resourceFork;
};

struct MountedVolume {
    std::string name;
    std::string sourcePath;
    std::string format; // "HFS", "MFS", "MacBinary", "ResourceFork", "StuffIt", "Host Folder", "Virtual"
    bool isHostBacked = false;
    std::string hostDir;
    uint64_t hostFingerprint = 0;
    uint32_t totalBytes = 0;
    uint32_t freeBytes = 0;
    std::vector<MacFileRecord> files;
};

class DiskLoader {
public:
    // Auto-detect and load a StuffIt (.sit/.sea), BinHex (.hqx), MacBinary (.bin),
    // HFS/MFS/APM/DiskCopy 4.2 disk image (.dsk/.img/.hfv/.image), or raw Resource Fork (.rsrc).
    static bool loadFile(const std::string& path, MountedVolume& outVol, std::string& errorMsg);

    // Same auto-detection on an in-memory byte buffer.
    static bool loadBuffer(const std::vector<uint8_t>& raw, const std::string& filename,
                           MountedVolume& outVol, std::string& errorMsg);

    // Individual parsers (also directly testable).
    // parseHFS and parseMFS transparently unwrap Disk Copy 4.2 headers and APM partitions.
    static bool parseMacBinary(const std::vector<uint8_t>& raw, MacFileRecord& outFile);
    static bool parseHFS(const std::vector<uint8_t>& raw, MountedVolume& outVol);
    static bool parseMFS(const std::vector<uint8_t>& raw, MountedVolume& outVol);
    static bool unwrapDiskCopy42(const std::vector<uint8_t>& raw, std::vector<uint8_t>& outDiskData);
    static bool unwrapNDIF(const std::vector<uint8_t>& dataFork, const std::vector<uint8_t>& resFork,
                           std::vector<uint8_t>& outDiskData);
    static bool unwrapMoof(const std::vector<uint8_t>& raw, std::vector<uint8_t>& outDiskData);
    static bool decompressADC(const uint8_t* src, size_t srcLen, std::vector<uint8_t>& out,
                              size_t maxOut = 128u * 1024u * 1024u);
};

} // namespace mac
