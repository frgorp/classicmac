#include "pef_loader.h"
#include "ppc.h"

#include <algorithm>
#include <cstring>
#include <unordered_map>

namespace mac {

namespace {

inline uint16_t rdBE16(const uint8_t* p) {
    return (static_cast<uint16_t>(p[0]) << 8) | static_cast<uint16_t>(p[1]);
}

inline uint32_t rdBE32(const uint8_t* p) {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8)  |
            static_cast<uint32_t>(p[3]);
}

inline int32_t rdBE32S(const uint8_t* p) {
    return static_cast<int32_t>(rdBE32(p));
}

inline std::string readCStringBounded(const uint8_t* base, size_t maxLen, size_t offset) {
    if (offset >= maxLen) return {};
    size_t end = offset;
    while (end < maxLen && base[end] != 0) ++end;
    return std::string(reinterpret_cast<const char*>(base + offset), end - offset);
}

inline uint32_t alignUp(uint32_t val, uint32_t align) {
    if (align <= 1u) return val;
    return (val + align - 1u) & ~(align - 1u);
}

bool readPEFVarInt(const uint8_t* data, size_t len, size_t& pos, uint32_t& out) {
    uint32_t val = 0;
    for (int i = 0; i < 5; ++i) {
        if (pos >= len) return false;
        uint8_t b = data[pos++];
        val = (val << 7) | static_cast<uint32_t>(b & 0x7Fu);
        if ((b & 0x80u) == 0u) {
            out = val;
            return true;
        }
    }
    return false;
}

} // namespace

// =========================================================================
// 'cfrg' Resource Parser (Code Fragment Manager)
// =========================================================================
bool PEFLoader::parseCfrg(const uint8_t* data, size_t len, std::vector<CfrgMember>& outMembers) {
    outMembers.clear();
    if (!data || len < 32u) return false;

    uint32_t version     = rdBE32(data + 8);
    uint32_t memberCount = rdBE32(data + 28);
    if (version != 1u || memberCount > 256u) return false;

    size_t pos = 32u;
    for (uint32_t i = 0; i < memberCount; ++i) {
        if (pos + 42u > len) break;
        CfrgMember m;
        m.architecture   = rdBE32(data + pos + 0);
        m.updateLevel    = rdBE32(data + pos + 4);
        m.currentVersion = rdBE32(data + pos + 8);
        m.oldDefVersion  = rdBE32(data + pos + 12);
        m.appStackSize   = rdBE32(data + pos + 16);
        m.appSubFolderID = static_cast<int16_t>(rdBE16(data + pos + 20));
        m.usage          = data[pos + 22];
        m.where          = data[pos + 23];
        m.offset         = rdBE32(data + pos + 24);
        m.length         = rdBE32(data + pos + 28);
        uint16_t memberSize = rdBE16(data + pos + 40);
        if (memberSize < 42u || pos + memberSize > len) {
            memberSize = static_cast<uint16_t>(std::min<size_t>(len - pos, 42u));
        }

        if (pos + 43u <= len) {
            uint8_t nameLen = data[pos + 42];
            size_t avail = (pos + memberSize > pos + 43u) ? (pos + memberSize - (pos + 43u)) : 0u;
            size_t copyLen = std::min<size_t>(nameLen, avail);
            m.name.assign(reinterpret_cast<const char*>(data + pos + 43), copyLen);
        }
        outMembers.push_back(std::move(m));
        pos += memberSize;
    }
    return !outMembers.empty();
}

bool PEFLoader::parseCfrg(const ResourceFork& rsrc, std::vector<CfrgMember>& outMembers) {
    const ResourceEntry* e = rsrc.find(fourCC("cfrg"), 0);
    if (!e || e->data.empty()) return false;
    return parseCfrg(e->data.data(), e->data.size(), outMembers);
}

bool PEFLoader::findPowerPCApp(const ResourceFork& rsrc, CfrgMember& outMember) {
    std::vector<CfrgMember> members;
    if (!parseCfrg(rsrc, members)) return false;

    // Prefer usage == 1 (kApplicationCFrag) with architecture == 'pwpc'
    for (const auto& m : members) {
        if (m.architecture == ARCH_PWPC && m.usage == 1u) {
            outMember = m;
            return true;
        }
    }
    // Fallback: any 'pwpc' member
    for (const auto& m : members) {
        if (m.architecture == ARCH_PWPC) {
            outMember = m;
            return true;
        }
    }
    return false;
}

bool PEFLoader::isPEF(const uint8_t* data, size_t len) {
    if (!data || len < 40u) return false;
    return rdBE32(data + 0) == PEF_TAG1 &&
           rdBE32(data + 4) == PEF_TAG2 &&
           rdBE32(data + 8) == ARCH_PWPC &&
           rdBE32(data + 12) == 1u;
}

bool PEFLoader::isELF32PPC(const uint8_t* data, size_t len) {
    if (!data || len < 52u) return false;
    return data[0] == 0x7Fu && data[1] == 'E' && data[2] == 'L' && data[3] == 'F' &&
           data[4] == 1u && // ELFCLASS32
           data[5] == 2u && // ELFDATA2MSB (big-endian)
           rdBE16(data + 18) == 20u; // EM_PPC
}

// =========================================================================
// Apple PEF Pattern-Initialized Data (pidata) Decoder
// =========================================================================
bool PEFLoader::decodePatternData(const uint8_t* packed, size_t packedLen,
                                  uint8_t* out, size_t unpackedSize,
                                  std::string& errorMsg) {
    if (!out) return false;
    if (unpackedSize == 0u) return true;
    std::memset(out, 0, unpackedSize);
    if (!packed || packedLen == 0u) return true;

    size_t inPos  = 0;
    size_t outPos = 0;

    auto emitZero = [&](uint32_t count) -> bool {
        if (outPos + count > unpackedSize) {
            errorMsg = "PEF pidata: zero run exceeds unpackedSize";
            return false;
        }
        std::memset(out + outPos, 0, count);
        outPos += count;
        return true;
    };

    auto emitCopy = [&](const uint8_t* src, uint32_t count) -> bool {
        if (outPos + count > unpackedSize) {
            errorMsg = "PEF pidata: block copy exceeds unpackedSize";
            return false;
        }
        if (count > 0u) std::memcpy(out + outPos, src, count);
        outPos += count;
        return true;
    };

    while (inPos < packedLen && outPos < unpackedSize) {
        uint8_t first = packed[inPos++];
        uint8_t op    = first >> 5;
        uint32_t arg1 = first & 0x1Fu;

        if (arg1 == 0u) {
            if (!readPEFVarInt(packed, packedLen, inPos, arg1)) {
                errorMsg = "PEF pidata: truncated variable-length count";
                return false;
            }
        }

        switch (op) {
            case 0: { // pefZero
                if (!emitZero(arg1)) return false;
                break;
            }
            case 1: { // pefBlockCopy
                if (inPos + arg1 > packedLen) {
                    errorMsg = "PEF pidata: truncated block copy payload";
                    return false;
                }
                if (!emitCopy(packed + inPos, arg1)) return false;
                inPos += arg1;
                break;
            }
            case 2: { // pefRepeatedBlock (blockSize = arg1, repeatCount = varint + 1)
                uint32_t repMinus1 = 0;
                if (!readPEFVarInt(packed, packedLen, inPos, repMinus1)) {
                    errorMsg = "PEF pidata: truncated repeat count";
                    return false;
                }
                uint32_t repeatCount = repMinus1 + 1u;
                if (inPos + arg1 > packedLen) {
                    errorMsg = "PEF pidata: truncated repeated block data";
                    return false;
                }
                const uint8_t* blk = packed + inPos;
                inPos += arg1;
                for (uint32_t r = 0; r < repeatCount; ++r) {
                    if (!emitCopy(blk, arg1)) return false;
                }
                break;
            }
            case 3: { // pefInterleaveRepeatBlockWithBlockCopy
                uint32_t commonSize  = arg1;
                uint32_t customSize  = 0;
                uint32_t repeatCount = 0;
                if (!readPEFVarInt(packed, packedLen, inPos, customSize) ||
                    !readPEFVarInt(packed, packedLen, inPos, repeatCount)) {
                    errorMsg = "PEF pidata: truncated interleave-copy args";
                    return false;
                }
                if (inPos + commonSize > packedLen) {
                    errorMsg = "PEF pidata: truncated interleave common data";
                    return false;
                }
                const uint8_t* commonData = packed + inPos;
                inPos += commonSize;

                for (uint32_t r = 0; r < repeatCount; ++r) {
                    if (!emitCopy(commonData, commonSize)) return false;
                    if (inPos + customSize > packedLen) {
                        errorMsg = "PEF pidata: truncated interleave custom data";
                        return false;
                    }
                    if (!emitCopy(packed + inPos, customSize)) return false;
                    inPos += customSize;
                }
                if (!emitCopy(commonData, commonSize)) return false;
                break;
            }
            case 4: { // pefInterleaveRepeatBlockWithZero
                uint32_t commonSize  = arg1;
                uint32_t customSize  = 0;
                uint32_t repeatCount = 0;
                if (!readPEFVarInt(packed, packedLen, inPos, customSize) ||
                    !readPEFVarInt(packed, packedLen, inPos, repeatCount)) {
                    errorMsg = "PEF pidata: truncated interleave-zero args";
                    return false;
                }
                for (uint32_t r = 0; r < repeatCount; ++r) {
                    if (!emitZero(commonSize)) return false;
                    if (inPos + customSize > packedLen) {
                        errorMsg = "PEF pidata: truncated interleave-zero custom data";
                        return false;
                    }
                    if (!emitCopy(packed + inPos, customSize)) return false;
                    inPos += customSize;
                }
                if (!emitZero(commonSize)) return false;
                break;
            }
            default:
                errorMsg = "PEF pidata: invalid opcode " + std::to_string(op);
                return false;
        }
    }
    return true;
}

// =========================================================================
// Internal PEF Parsing & Loading Engine
// =========================================================================
namespace {

struct PEFLoaderSectionData {
    int32_t  mainSection  = -1;
    uint32_t mainOffset   = 0;
    int32_t  initSection  = -1;
    uint32_t initOffset   = 0;
    int32_t  termSection  = -1;
    uint32_t termOffset   = 0;
    uint32_t relocSectionCount  = 0;
    uint32_t relocInstrOffset   = 0;
    uint32_t loaderStringsOffset = 0;
    uint32_t exportHashOffset    = 0;
    uint32_t exportHashPower     = 0;
    uint32_t exportedSymbolCount = 0;

    struct RelocHeader {
        uint16_t sectionIndex     = 0;
        uint32_t relocCount       = 0;
        uint32_t firstRelocOffset = 0;
    };
    std::vector<RelocHeader> relocHeaders;
    const uint8_t* loaderPtr = nullptr;
    size_t loaderLen = 0;
};

bool parsePEFHeadersAndLoader(const uint8_t* data, size_t len,
                              LoadedFragment& frag,
                              PEFLoaderSectionData& ldr,
                              std::string& errorMsg) {
    if (!PEFLoader::isPEF(data, len)) {
        errorMsg = "Invalid PEF container header (expected Joy!peff pwpc v1)";
        return false;
    }

    frag.architecture  = rdBE32(data + 8);
    frag.formatVersion = rdBE32(data + 12);
    uint16_t sectionCount = rdBE16(data + 32);

    size_t sectTableEnd = 40u + static_cast<size_t>(sectionCount) * 28u;
    if (sectTableEnd > len) {
        errorMsg = "PEF section header table truncated";
        return false;
    }

    frag.sections.clear();
    frag.sections.reserve(sectionCount);
    const uint8_t* sectNameTable = data + sectTableEnd;
    size_t sectNameAvail = len - sectTableEnd;

    int loaderSectionIdx = -1;
    for (uint16_t i = 0; i < sectionCount; ++i) {
        const uint8_t* sh = data + 40u + static_cast<size_t>(i) * 28u;
        PEFSectionInfo s;
        s.index           = i;
        int32_t nameOff   = rdBE32S(sh + 0);
        s.defaultAddress  = rdBE32(sh + 4);
        s.totalSize       = rdBE32(sh + 8);
        s.unpackedSize    = rdBE32(sh + 12);
        s.packedSize      = rdBE32(sh + 16);
        s.containerOffset = rdBE32(sh + 20);
        s.sectionKind     = sh[24];
        s.shareKind       = sh[25];
        s.alignment       = sh[26];
        if (nameOff >= 0 && static_cast<size_t>(nameOff) < sectNameAvail) {
            s.name = readCStringBounded(sectNameTable, sectNameAvail, static_cast<size_t>(nameOff));
        }
        if (s.sectionKind == kPEFLoaderSection && loaderSectionIdx < 0) {
            loaderSectionIdx = i;
        }
        frag.sections.push_back(std::move(s));
    }

    if (loaderSectionIdx < 0) {
        // Rare, but valid if container has no loader section
        return true;
    }

    const auto& ls = frag.sections[static_cast<size_t>(loaderSectionIdx)];
    if (static_cast<size_t>(ls.containerOffset) + 56u > len) {
        errorMsg = "PEF loader section truncated";
        return false;
    }

    size_t lSize = std::min<size_t>(
        ls.packedSize ? ls.packedSize : (len - ls.containerOffset),
        len - ls.containerOffset);
    const uint8_t* lp = data + ls.containerOffset;
    ldr.loaderPtr = lp;
    ldr.loaderLen = lSize;

    ldr.mainSection         = rdBE32S(lp + 0);
    ldr.mainOffset          = rdBE32(lp + 4);
    ldr.initSection         = rdBE32S(lp + 8);
    ldr.initOffset          = rdBE32(lp + 12);
    ldr.termSection         = rdBE32S(lp + 16);
    ldr.termOffset          = rdBE32(lp + 20);
    uint32_t impLibCount    = rdBE32(lp + 24);
    uint32_t totalImpSyms   = rdBE32(lp + 28);
    ldr.relocSectionCount   = rdBE32(lp + 32);
    ldr.relocInstrOffset    = rdBE32(lp + 36);
    ldr.loaderStringsOffset = rdBE32(lp + 40);
    ldr.exportHashOffset    = rdBE32(lp + 44);
    ldr.exportHashPower     = rdBE32(lp + 48);
    ldr.exportedSymbolCount = rdBE32(lp + 52);

    const uint8_t* strTbl = (ldr.loaderStringsOffset < lSize) ? (lp + ldr.loaderStringsOffset) : nullptr;
    size_t strTblLen = strTbl ? (lSize - ldr.loaderStringsOffset) : 0u;

    // Parse Imported Libraries
    size_t cur = 56u;
    frag.importedLibraries.clear();
    frag.importedLibraries.reserve(impLibCount);
    for (uint32_t i = 0; i < impLibCount; ++i) {
        if (cur + 24u > lSize) {
            errorMsg = "PEF imported library table truncated";
            return false;
        }
        PEFImportedLibrary lib;
        uint32_t nameOff        = rdBE32(lp + cur + 0);
        lib.oldImpVersion       = rdBE32(lp + cur + 4);
        lib.currentVersion      = rdBE32(lp + cur + 8);
        lib.importedSymbolCount = rdBE32(lp + cur + 12);
        lib.firstImportedSymbol = rdBE32(lp + cur + 16);
        lib.options             = lp[cur + 20];
        if (strTbl) lib.name    = readCStringBounded(strTbl, strTblLen, nameOff);
        frag.importedLibraries.push_back(std::move(lib));
        cur += 24u;
    }

    // Parse Imported Symbols
    frag.importedSymbols.clear();
    frag.importedSymbols.reserve(totalImpSyms);
    for (uint32_t i = 0; i < totalImpSyms; ++i) {
        if (cur + 4u > lSize) {
            errorMsg = "PEF imported symbol table truncated";
            return false;
        }
        uint32_t entry = rdBE32(lp + cur);
        cur += 4u;

        PEFImportedSymbol sym;
        uint8_t clsByte = static_cast<uint8_t>(entry >> 24);
        sym.isWeak      = (clsByte & 0x80u) != 0u;
        sym.symClass    = clsByte & 0x0Fu;
        uint32_t nameOff = entry & 0x00FFFFFFu;
        if (strTbl) sym.symbolName = readCStringBounded(strTbl, strTblLen, nameOff);

        // Map to owning imported library
        for (const auto& lib : frag.importedLibraries) {
            if (i >= lib.firstImportedSymbol &&
                i < lib.firstImportedSymbol + lib.importedSymbolCount) {
                sym.libraryName = lib.name;
                if (lib.options & 0x40u) sym.isWeak = true;
                break;
            }
        }
        frag.importedSymbols.push_back(std::move(sym));
    }

    // Parse Relocation Headers
    ldr.relocHeaders.clear();
    ldr.relocHeaders.reserve(ldr.relocSectionCount);
    for (uint32_t i = 0; i < ldr.relocSectionCount; ++i) {
        if (cur + 12u > lSize) {
            errorMsg = "PEF relocation header table truncated";
            return false;
        }
        PEFLoaderSectionData::RelocHeader rh;
        rh.sectionIndex     = rdBE16(lp + cur + 0);
        rh.relocCount       = rdBE32(lp + cur + 4);
        rh.firstRelocOffset = rdBE32(lp + cur + 8);
        ldr.relocHeaders.push_back(rh);
        cur += 12u;
    }

    // Parse Exported Symbols (optional metadata)
    frag.exportedSymbols.clear();
    if (ldr.exportedSymbolCount > 0u && ldr.exportHashPower <= 16u) {
        size_t hashSlotBytes = (size_t(1u) << ldr.exportHashPower) * 4u;
        size_t keyTblOff     = static_cast<size_t>(ldr.exportHashOffset) + hashSlotBytes;
        size_t symTblOff     = keyTblOff + static_cast<size_t>(ldr.exportedSymbolCount) * 4u;
        if (symTblOff + static_cast<size_t>(ldr.exportedSymbolCount) * 10u <= lSize) {
            frag.exportedSymbols.reserve(ldr.exportedSymbolCount);
            for (uint32_t i = 0; i < ldr.exportedSymbolCount; ++i) {
                uint32_t hashWord = rdBE32(lp + keyTblOff + i * 4u);
                uint16_t nameLen  = static_cast<uint16_t>(hashWord >> 16);
                const uint8_t* ep = lp + symTblOff + i * 10u;
                uint32_t clsAndOff = rdBE32(ep + 0);
                PEFExportedSymbol exp;
                exp.symClass     = static_cast<uint8_t>((clsAndOff >> 24) & 0x0Fu);
                uint32_t nameOff = clsAndOff & 0x00FFFFFFu;
                exp.offset       = rdBE32(ep + 4);
                exp.sectionIndex = static_cast<int16_t>(rdBE16(ep + 8));
                if (strTbl && nameOff + nameLen <= strTblLen) {
                    exp.name.assign(reinterpret_cast<const char*>(strTbl + nameOff), nameLen);
                }
                frag.exportedSymbols.push_back(std::move(exp));
            }
        }
    }

    return true;
}

bool executeRelocations(const PEFLoaderSectionData& ldr,
                        LoadedFragment& frag,
                        Memory& mem,
                        std::string& errorMsg) {
    auto addWord = [&](uint32_t addr, uint32_t delta) {
        mem.write32(addr, mem.read32(addr) + delta);
    };

    auto sectAddr = [&](uint32_t idx) -> uint32_t {
        if (idx < frag.sections.size()) return frag.sections[idx].loadedAddr;
        return 0u;
    };

    auto symAddr = [&](uint32_t idx) -> uint32_t {
        if (idx < frag.importedSymbols.size()) return frag.importedSymbols[idx].resolvedAddr;
        return 0u;
    };

    for (const auto& rh : ldr.relocHeaders) {
        if (rh.sectionIndex >= frag.sections.size() ||
            frag.sections[rh.sectionIndex].loadedAddr == 0u) {
            errorMsg = "PEF relocation targets non-instantiated section " + std::to_string(rh.sectionIndex);
            return false;
        }

        size_t startOff = static_cast<size_t>(ldr.relocInstrOffset) + rh.firstRelocOffset;
        size_t byteLen  = static_cast<size_t>(rh.relocCount) * 2u;
        if (startOff + byteLen > ldr.loaderLen) {
            errorMsg = "PEF relocation instruction stream out of bounds";
            return false;
        }

        const uint8_t* stream = ldr.loaderPtr + startOff;
        uint32_t relocAddr = frag.sections[rh.sectionIndex].loadedAddr;
        uint32_t importIdx = 0u;
        uint32_t sectionC  = sectAddr(0u);
        uint32_t sectionD  = sectAddr(1u);

        // Repeat loop counters keyed by instruction index (supports nested repeats)
        std::unordered_map<uint32_t, uint32_t> repeatRemaining;

        uint32_t pc = 0u;
        uint64_t safetySteps = 0;
        const uint64_t maxSteps = 10000000ULL;

        while (pc < rh.relocCount) {
            if (++safetySteps > maxSteps) {
                errorMsg = "PEF relocation loop exceeded safety limit";
                return false;
            }
            uint16_t op = rdBE16(stream + pc * 2u);
            uint32_t curPc = pc;
            ++pc;

            if ((op & 0xC000u) == 0x0000u) {
                // DDAT: RelocBySectDWithSkip (00xx xxxx xxxx xxxx)
                uint32_t skipCount  = (op >> 6) & 0xFFu;
                uint32_t relocCount = op & 0x3Fu;
                relocAddr += skipCount * 4u;
                for (uint32_t r = 0; r < relocCount; ++r) {
                    addWord(relocAddr, sectionD);
                    relocAddr += 4u;
                }
            } else if ((op & 0xE000u) == 0x4000u) {
                // Group 010x: 7-bit opcode in bits 15..9, 9-bit runLength-1 in bits 8..0
                uint32_t sub = (op >> 9) & 0x7Fu;
                uint32_t run = (op & 0x1FFu) + 1u;
                switch (sub) {
                    case 0x20: // CODE: RelocBySectC
                        for (uint32_t r = 0; r < run; ++r) { addWord(relocAddr, sectionC); relocAddr += 4u; }
                        break;
                    case 0x21: // DATA: RelocBySectD
                        for (uint32_t r = 0; r < run; ++r) { addWord(relocAddr, sectionD); relocAddr += 4u; }
                        break;
                    case 0x22: // DESC: RelocTVector12
                        for (uint32_t r = 0; r < run; ++r) {
                            addWord(relocAddr, sectionC);
                            addWord(relocAddr + 4u, sectionD);
                            relocAddr += 12u;
                        }
                        break;
                    case 0x23: // DSC2: RelocTVector8
                        for (uint32_t r = 0; r < run; ++r) {
                            addWord(relocAddr, sectionC);
                            addWord(relocAddr + 4u, sectionD);
                            relocAddr += 8u;
                        }
                        break;
                    case 0x24: // VTBL: RelocVTable8
                        for (uint32_t r = 0; r < run; ++r) {
                            addWord(relocAddr, sectionD);
                            relocAddr += 8u;
                        }
                        break;
                    case 0x25: // SYMR: RelocImportRun
                        for (uint32_t r = 0; r < run; ++r) {
                            addWord(relocAddr, symAddr(importIdx++));
                            relocAddr += 4u;
                        }
                        break;
                    default:
                        errorMsg = "PEF unknown relocation opcode (0x4xxx)";
                        return false;
                }
            } else if ((op & 0xE000u) == 0x6000u) {
                // Group 011x: 6-bit opcode in bits 15..10, 10-bit index in bits 9..0
                uint32_t sub   = (op >> 10) & 0x3Fu;
                uint32_t index = op & 0x3FFu;
                switch (sub) {
                    case 0x18: // SYMB: RelocSmByImport
                        addWord(relocAddr, symAddr(index));
                        relocAddr += 4u;
                        importIdx = index + 1u;
                        break;
                    case 0x19: // CDIS: RelocSmSetSectC
                        sectionC = sectAddr(index);
                        break;
                    case 0x1A: // DTIS: RelocSmSetSectD
                        sectionD = sectAddr(index);
                        break;
                    case 0x1B: // SECN: RelocSmBySection
                        addWord(relocAddr, sectAddr(index));
                        relocAddr += 4u;
                        break;
                    default:
                        errorMsg = "PEF unknown relocation opcode (0x6xxx)";
                        return false;
                }
            } else if ((op & 0xF000u) == 0x8000u) {
                // DELTA: RelocIncrPosition (bytes = low12 + 1)
                relocAddr += (op & 0x0FFFu) + 1u;
            } else if ((op & 0xF000u) == 0x9000u) {
                // RPT: RelocSmRepeat
                uint32_t blockCount  = ((op >> 8) & 0xFu) + 1u;
                uint32_t repeatCount = (op & 0xFFu) + 1u;
                auto it = repeatRemaining.find(curPc);
                if (it == repeatRemaining.end()) {
                    repeatRemaining[curPc] = repeatCount - 1u;
                    pc = (curPc >= blockCount) ? (curPc - blockCount) : 0u;
                } else if (it->second > 0u) {
                    --(it->second);
                    pc = (curPc >= blockCount) ? (curPc - blockCount) : 0u;
                } else {
                    repeatRemaining.erase(it);
                }
            } else if ((op & 0xFC00u) == 0xA000u) {
                // LARG1 / LABS: RelocSetPosition (26-bit offset)
                if (pc >= rh.relocCount) { errorMsg = "PEF truncated RelocSetPosition"; return false; }
                uint16_t lo = rdBE16(stream + pc * 2u);
                ++pc;
                uint32_t off = ((static_cast<uint32_t>(op) & 0x3FFu) << 16) | lo;
                relocAddr = frag.sections[rh.sectionIndex].loadedAddr + off;
            } else if ((op & 0xFC00u) == 0xA400u) {
                // LSYM: RelocLgByImport (26-bit import index)
                if (pc >= rh.relocCount) { errorMsg = "PEF truncated RelocLgByImport"; return false; }
                uint16_t lo = rdBE16(stream + pc * 2u);
                ++pc;
                uint32_t idx = ((static_cast<uint32_t>(op) & 0x3FFu) << 16) | lo;
                addWord(relocAddr, symAddr(idx));
                relocAddr += 4u;
                importIdx = idx + 1u;
            } else if ((op & 0xFC00u) == 0xB000u) {
                // LRPT: RelocLgRepeat (4-bit blockCount-1, 22-bit exact repeatCount)
                if (pc >= rh.relocCount) { errorMsg = "PEF truncated RelocLgRepeat"; return false; }
                uint16_t lo = rdBE16(stream + pc * 2u);
                ++pc;
                uint32_t blockCount  = ((op >> 6) & 0xFu) + 1u;
                uint32_t repeatCount = ((static_cast<uint32_t>(op) & 0x3Fu) << 16) | lo;
                if (repeatCount > 0u) {
                    auto it = repeatRemaining.find(curPc);
                    if (it == repeatRemaining.end()) {
                        repeatRemaining[curPc] = repeatCount - 1u;
                        pc = (curPc >= blockCount) ? (curPc - blockCount) : 0u;
                    } else if (it->second > 0u) {
                        --(it->second);
                        pc = (curPc >= blockCount) ? (curPc - blockCount) : 0u;
                    } else {
                        repeatRemaining.erase(it);
                    }
                }
            } else if ((op & 0xFC00u) == 0xB400u) {
                // LSEC / LARG2: RelocLgSetOrBySection
                if (pc >= rh.relocCount) { errorMsg = "PEF truncated RelocLgSetOrBySection"; return false; }
                uint16_t lo = rdBE16(stream + pc * 2u);
                ++pc;
                uint32_t subop = (op >> 6) & 0xFu;
                uint32_t idx   = ((static_cast<uint32_t>(op) & 0x3Fu) << 16) | lo;
                if (subop == 0u) {
                    addWord(relocAddr, sectAddr(idx));
                    relocAddr += 4u;
                } else if (subop == 1u) {
                    sectionC = sectAddr(idx);
                } else if (subop == 2u) {
                    sectionD = sectAddr(idx);
                } else {
                    errorMsg = "PEF unknown RelocLgSetOrBySection subop";
                    return false;
                }
            } else {
                errorMsg = "PEF unsupported relocation opcode";
                return false;
            }
        }
    }
    return true;
}

} // namespace

bool PEFLoader::inspectPEF(const uint8_t* data, size_t len,
                           LoadedFragment& outInfo, std::string& errorMsg) {
    outInfo = LoadedFragment{};
    PEFLoaderSectionData ldr;
    return parsePEFHeadersAndLoader(data, len, outInfo, ldr, errorMsg);
}

bool PEFLoader::loadPEF(const uint8_t* data, size_t len,
                        Memory& mem,
                        const PEFImportResolver& resolver,
                        LoadedFragment& outFrag,
                        std::string& errorMsg,
                        const std::string& fragName) {
    outFrag = LoadedFragment{};
    outFrag.name = fragName;

    PEFLoaderSectionData ldr;
    if (!parsePEFHeadersAndLoader(data, len, outFrag, ldr, errorMsg)) {
        return false;
    }

    // 1. Instantiate all loadable sections (Code=0, UnpackedData=1, PIData=2, Const=3, ExecData=6)
    for (auto& s : outFrag.sections) {
        bool instantiate = (s.sectionKind == kPEFCodeSection ||
                            s.sectionKind == kPEFUnpackedDataSection ||
                            s.sectionKind == kPEFPatternDataSection ||
                            s.sectionKind == kPEFConstantSection ||
                            s.sectionKind == kPEFExecDataSection);
        if (!instantiate) continue;

        uint32_t allocSz = std::max<uint32_t>(s.totalSize, std::max<uint32_t>(s.unpackedSize, 16u));
        uint32_t align = (s.alignment < 12u) ? (1u << s.alignment) : 16u;
        if (align < 16u) align = 16u;

        // Allocate with extra alignment slack so section base honors alignment
        uint32_t rawPtr = mem.newPtr(allocSz + align, true);
        if (!rawPtr) {
            errorMsg = "Out of emulated Mac RAM allocating PEF section " + std::to_string(s.index) +
                       " (" + std::to_string(allocSz) + " bytes)";
            return false;
        }
        uint32_t alignedPtr = alignUp(rawPtr, align);
        s.loadedAddr = alignedPtr;

        if (s.sectionKind == kPEFPatternDataSection) {
            if (static_cast<size_t>(s.containerOffset) + s.packedSize > len) {
                errorMsg = "PEF pidata section exceeds container bounds";
                return false;
            }
            std::vector<uint8_t> expanded(s.unpackedSize, 0);
            if (!decodePatternData(data + s.containerOffset, s.packedSize,
                                   expanded.data(), expanded.size(), errorMsg)) {
                return false;
            }
            if (!expanded.empty()) {
                mem.writeBytes(alignedPtr, expanded.data(), static_cast<uint32_t>(expanded.size()));
            }
        } else {
            uint32_t copyLen = std::min<uint32_t>(s.packedSize, allocSz);
            if (copyLen > 0u) {
                if (static_cast<size_t>(s.containerOffset) + copyLen > len) {
                    errorMsg = "PEF section payload exceeds container bounds";
                    return false;
                }
                mem.writeBytes(alignedPtr, data + s.containerOffset, copyLen);
            }
        }
    }

    // 2. Allocate CFM TVector + Stub table for all imported symbols
    //    Per symbol: 16 bytes stub ([sc, blr, 'STUB', stubId]) + 8 bytes TVector ({stubAddr, stubId})
    //    For data symbols: either resolver-provided address or 64-byte zeroed scratch block.
    if (!outFrag.importedSymbols.empty()) {
        uint32_t numSyms = static_cast<uint32_t>(outFrag.importedSymbols.size());
        // Reserve 24 bytes per code/tvec import + 64 bytes per potential data import
        uint32_t blockBytes = numSyms * 32u + 64u;
        uint32_t dataCount = 0;
        for (const auto& sym : outFrag.importedSymbols) {
            if (sym.symClass == kPEFDataSymbol) ++dataCount;
        }
        blockBytes += dataCount * 64u;

        uint32_t stubBase = mem.newPtr(blockBytes, true);
        if (!stubBase) {
            errorMsg = "Out of emulated Mac RAM allocating CFM import stubs";
            return false;
        }
        outFrag.stubBlockAddr = stubBase;
        uint32_t cursor = alignUp(stubBase, 16u);

        uint32_t autoStubId = 1u;
        for (auto& sym : outFrag.importedSymbols) {
            uint32_t assignedId = 0u;
            uint32_t customAddr = 0u;
            if (resolver.resolve) {
                customAddr = resolver.resolve(sym.libraryName, sym.symbolName,
                                              sym.symClass, sym.isWeak, assignedId);
            }

            if (sym.symClass == kPEFDataSymbol) {
                if (customAddr != 0u) {
                    sym.resolvedAddr = customAddr;
                } else {
                    sym.resolvedAddr = cursor;
                    cursor += 64u;
                }
            } else {
                if (assignedId == 0u) assignedId = autoStubId++;
                else autoStubId = std::max(autoStubId, assignedId + 1u);

                sym.stubId   = assignedId;
                sym.stubAddr = cursor;
                // Emit 16-byte stub: sc; blr; 'STUB'; stubId
                mem.write32(cursor + 0u,  0x44000002u); // sc
                mem.write32(cursor + 4u,  0x4E800020u); // blr
                mem.write32(cursor + 8u,  PPCCPU::STUB_MAGIC);
                mem.write32(cursor + 12u, assignedId);
                cursor += 16u;

                // Emit 8-byte CFM TVector: {stubAddr, stubId}
                sym.tvecAddr = cursor;
                mem.write32(cursor + 0u, sym.stubAddr);
                mem.write32(cursor + 4u, assignedId);
                cursor += 8u;
                // Keep 16-byte alignment tidy
                cursor = alignUp(cursor, 8u);

                if (customAddr != 0u) {
                    sym.resolvedAddr = customAddr;
                } else if (sym.symClass == kPEFCodeSymbol) {
                    sym.resolvedAddr = sym.stubAddr;
                } else {
                    // kPEFTVectorSymbol (2), kPEFTOCSymbol (3), kPEFGlueSymbol (4)
                    sym.resolvedAddr = sym.tvecAddr;
                }
            }
        }
    }

    // 3. Execute all PEF relocations
    if (!executeRelocations(ldr, outFrag, mem, errorMsg)) {
        return false;
    }

    // 4. Resolve exported symbol runtime addresses
    for (auto& exp : outFrag.exportedSymbols) {
        if (exp.sectionIndex >= 0 &&
            static_cast<size_t>(exp.sectionIndex) < outFrag.sections.size()) {
            exp.resolvedAddr = outFrag.sections[static_cast<size_t>(exp.sectionIndex)].loadedAddr + exp.offset;
        }
    }

    // 5. Resolve Main / Init / Term TVectors
    auto resolveTVector = [&](int32_t secIdx, uint32_t off) -> uint32_t {
        if (secIdx < 0 || static_cast<size_t>(secIdx) >= outFrag.sections.size()) return 0u;
        uint32_t base = outFrag.sections[static_cast<size_t>(secIdx)].loadedAddr;
        return base ? (base + off) : 0u;
    };

    outFrag.mainTVectorAddr = resolveTVector(ldr.mainSection, ldr.mainOffset);
    outFrag.initTVectorAddr = resolveTVector(ldr.initSection, ldr.initOffset);
    outFrag.termTVectorAddr = resolveTVector(ldr.termSection, ldr.termOffset);

    if (outFrag.mainTVectorAddr) {
        outFrag.entryCodeAddr = mem.read32(outFrag.mainTVectorAddr + 0u);
        outFrag.entryTocAddr  = mem.read32(outFrag.mainTVectorAddr + 4u);
    } else if (!outFrag.sections.empty() && outFrag.sections[0].loadedAddr != 0u) {
        outFrag.entryCodeAddr = outFrag.sections[0].loadedAddr;
    }

    outFrag.stackTop = (STACK_TOP - 128u) & ~15u;
    return true;
}

bool PEFLoader::loadFromForks(const std::vector<uint8_t>& dataFork,
                              const ResourceFork& rsrcFork,
                              Memory& mem,
                              const PEFImportResolver& resolver,
                              LoadedFragment& outFrag,
                              std::string& errorMsg,
                              const std::string& appName) {
    CfrgMember member;
    if (findPowerPCApp(rsrcFork, member)) {
        if (member.where == 1u) {
            // Data fork fragment
            if (member.offset >= dataFork.size()) {
                errorMsg = "cfrg PowerPC fragment offset exceeds data fork size";
                return false;
            }
            size_t avail = dataFork.size() - member.offset;
            size_t fragLen = (member.length == 0u) ? avail : std::min<size_t>(member.length, avail);
            return loadPEF(dataFork.data() + member.offset, fragLen, mem, resolver, outFrag, errorMsg,
                           member.name.empty() ? appName : member.name);
        }
        errorMsg = "Unsupported cfrg fragment storage location: " + std::to_string(member.where);
        return false;
    }

    // Fallback: direct PEF container at start of data fork (e.g. raw PEF binary / test)
    if (isPEF(dataFork.data(), dataFork.size())) {
        return loadPEF(dataFork.data(), dataFork.size(), mem, resolver, outFrag, errorMsg, appName);
    }

    errorMsg = "No PowerPC 'cfrg' resource or PEF container found";
    return false;
}

// =========================================================================
// Big-Endian 32-bit PowerPC ELF Loader (for gcc/g++ PPC test/bench binaries)
// =========================================================================
bool PEFLoader::loadELF32(const uint8_t* data, size_t len,
                          Memory& mem,
                          LoadedFragment& outFrag,
                          std::string& errorMsg,
                          const std::string& name) {
    outFrag = LoadedFragment{};
    outFrag.name  = name;
    outFrag.isELF = true;
    outFrag.architecture = ARCH_PWPC;

    if (!isELF32PPC(data, len)) {
        errorMsg = "Invalid ELF32 big-endian PowerPC header";
        return false;
    }

    uint32_t eEntry  = rdBE32(data + 24);
    uint32_t ePhoff  = rdBE32(data + 28);
    uint16_t ePhent  = rdBE16(data + 42);
    uint16_t ePhnum  = rdBE16(data + 44);

    if (ePhoff == 0u || ePhnum == 0u ||
        static_cast<size_t>(ePhoff) + static_cast<size_t>(ePhent) * ePhnum > len) {
        errorMsg = "ELF32 program header table out of bounds";
        return false;
    }

    struct Seg {
        uint32_t offset;
        uint32_t vaddr;
        uint32_t filesz;
        uint32_t memsz;
        uint32_t flags;
    };
    struct NoteRange {
        uint32_t vaddr;
        uint32_t memsz;
    };
    std::vector<NoteRange> notes;
    for (uint16_t i = 0; i < ePhnum; ++i) {
        const uint8_t* ph = data + ePhoff + static_cast<size_t>(i) * ePhent;
        if (rdBE32(ph + 0) == 4u) { // PT_NOTE
            notes.push_back({rdBE32(ph + 8), rdBE32(ph + 20)});
        }
    }

    std::vector<Seg> segs;
    uint32_t minVaddr = 0xFFFFFFFFu;
    uint32_t maxVaddr = 0u;

    for (uint16_t i = 0; i < ePhnum; ++i) {
        const uint8_t* ph = data + ePhoff + static_cast<size_t>(i) * ePhent;
        uint32_t pType = rdBE32(ph + 0);
        if (pType != 1u) continue; // PT_LOAD
        Seg s;
        s.offset = rdBE32(ph + 4);
        s.vaddr  = rdBE32(ph + 8);
        s.filesz = rdBE32(ph + 16);
        s.memsz  = rdBE32(ph + 20);
        s.flags  = rdBE32(ph + 24);
        if (s.memsz == 0u) continue;
        // Skip standalone read-only build-id/note PT_LOAD segments placed at default 0x10000000
        bool isNoteOnly = false;
        if ((s.flags & 3u) == 0u) { // Neither PF_X (1) nor PF_W (2)
            for (const auto& nr : notes) {
                if (s.vaddr >= nr.vaddr && s.vaddr + s.memsz <= nr.vaddr + nr.memsz) {
                    isNoteOnly = true;
                    break;
                }
            }
        }
        if (isNoteOnly) continue;
        if (static_cast<size_t>(s.offset) + s.filesz > len) {
            errorMsg = "ELF32 PT_LOAD segment exceeds file size";
            return false;
        }
        minVaddr = std::min(minVaddr, s.vaddr);
        maxVaddr = std::max(maxVaddr, s.vaddr + s.memsz);
        segs.push_back(s);
    }

    if (segs.empty() || maxVaddr <= minVaddr) {
        errorMsg = "ELF32 contains no loadable segments";
        return false;
    }

    // If segments already target safe ClassicMac RAM range [0x020000..0x7E0000], load in-place;
    // otherwise rebase the contiguous span into heap memory.
    int64_t rebaseDelta = 0;
    if (minVaddr < HEAP_BASE || maxVaddr >= HEAP2_END) {
        uint32_t span = maxVaddr - minVaddr;
        uint32_t base = mem.newPtr(span + 64u, true);
        if (!base) {
            errorMsg = "Out of emulated RAM loading ELF32 (" + std::to_string(span) + " bytes)";
            return false;
        }
        base = alignUp(base, 16u);
        rebaseDelta = static_cast<int64_t>(base) - static_cast<int64_t>(minVaddr);
    }

    uint32_t idx = 0;
    for (const auto& s : segs) {
        uint32_t dstAddr = static_cast<uint32_t>(static_cast<int64_t>(s.vaddr) + rebaseDelta);
        mem.zeroBytes(dstAddr, s.memsz);
        if (s.filesz > 0u) {
            mem.writeBytes(dstAddr, data + s.offset, s.filesz);
        }
        PEFSectionInfo si;
        si.index        = idx++;
        si.totalSize    = s.memsz;
        si.unpackedSize = s.filesz;
        si.packedSize   = s.filesz;
        si.loadedAddr   = dstAddr;
        outFrag.sections.push_back(si);
    }

    outFrag.entryCodeAddr = static_cast<uint32_t>(static_cast<int64_t>(eEntry) + rebaseDelta);
    outFrag.stackTop      = (STACK_TOP - 128u) & ~15u;
    return true;
}

} // namespace mac
