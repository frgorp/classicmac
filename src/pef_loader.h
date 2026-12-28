#pragma once

#include "memory.h"
#include "resource_mgr.h"
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace mac {

// Apple Code Fragment Manager ('cfrg' resource ID 0) member entry
struct CfrgMember {
    uint32_t architecture   = 0; // 'pwpc' (0x70777063) or 'm68k' (0x6D36386B)
    uint32_t updateLevel    = 0;
    uint32_t currentVersion = 0;
    uint32_t oldDefVersion  = 0;
    uint32_t appStackSize   = 0; // 0 = system default (e.g. 64 KB)
    int16_t  appSubFolderID = 0;
    uint8_t  usage          = 0; // 0=import lib, 1=app, 2=drop-in, 3=stub
    uint8_t  where          = 0; // 1=data fork, 2=resource
    uint32_t offset         = 0; // byte offset in data fork (or resource ID)
    uint32_t length         = 0; // byte length (0 = to end of fork)
    std::string name;
};

// Apple PEF section kinds (Mac OS Runtime Architectures)
enum PEFSectionKind : uint8_t {
    kPEFCodeSection         = 0,
    kPEFUnpackedDataSection = 1,
    kPEFPatternDataSection  = 2,
    kPEFConstantSection     = 3,
    kPEFLoaderSection       = 4,
    kPEFDebugSection        = 5,
    kPEFExecDataSection     = 6,
    kPEFExceptionSection    = 7,
    kPEFTracebackSection    = 8
};

// Apple PEF symbol classes
enum PEFSymbolClass : uint8_t {
    kPEFCodeSymbol    = 0,
    kPEFDataSymbol    = 1,
    kPEFTVectorSymbol = 2,
    kPEFTOCSymbol     = 3,
    kPEFGlueSymbol    = 4
};

struct PEFSectionInfo {
    uint32_t index           = 0;
    std::string name;
    uint32_t defaultAddress  = 0;
    uint32_t totalSize       = 0;
    uint32_t unpackedSize    = 0;
    uint32_t packedSize      = 0;
    uint32_t containerOffset = 0;
    uint8_t  sectionKind     = 0;
    uint8_t  shareKind       = 0;
    uint8_t  alignment       = 0;
    uint32_t loadedAddr      = 0; // Allocated address in emulated Memory (0 if non-instantiated)
};

struct PEFImportedLibrary {
    std::string name;
    uint32_t oldImpVersion       = 0;
    uint32_t currentVersion      = 0;
    uint32_t importedSymbolCount = 0;
    uint32_t firstImportedSymbol = 0;
    uint8_t  options             = 0; // 0x40=weak, 0x80=initBefore
};

struct PEFImportedSymbol {
    std::string libraryName;
    std::string symbolName;
    uint8_t  symClass  = 0; // kPEF*Symbol
    bool     isWeak    = false;
    uint32_t stubId    = 0; // Assigned stub ID (for code/TVector imports)
    uint32_t stubAddr  = 0; // Address of [sc; blr; 'STUB'; stubId] in RAM
    uint32_t tvecAddr  = 0; // Address of CFM TVector {stubAddr, stubId} in RAM
    uint32_t resolvedAddr = 0; // Value added to relocations referencing this import
};

struct PEFExportedSymbol {
    std::string name;
    uint8_t  symClass     = 0;
    int16_t  sectionIndex = 0;
    uint32_t offset       = 0;
    uint32_t resolvedAddr = 0;
};

// Result of loading a PEF fragment or ELF32 PPC binary into emulated Memory
struct LoadedFragment {
    std::string name;
    bool isELF = false;

    uint32_t architecture    = 0; // 'pwpc'
    uint32_t formatVersion   = 0;
    uint32_t mainTVectorAddr = 0; // CFM main TVector address (or 0 for raw ELF)
    uint32_t initTVectorAddr = 0; // CFM init TVector address (optional)
    uint32_t termTVectorAddr = 0; // CFM term TVector address (optional)
    uint32_t entryCodeAddr   = 0; // Initial PC
    uint32_t entryTocAddr    = 0; // Initial r2 (TOC)
    uint32_t stackTop        = 0; // Initial r1
    uint32_t stubBlockAddr   = 0; // Allocated stub+TVector block in RAM

    std::vector<PEFSectionInfo>     sections;
    std::vector<PEFImportedLibrary> importedLibraries;
    std::vector<PEFImportedSymbol>  importedSymbols;
    std::vector<PEFExportedSymbol>  exportedSymbols;
};

// Callback used during PEF loading to resolve imported symbols.
// - For data symbols (kPEFDataSymbol), return the emulated RAM address (e.g. &qd or &errno)
//   or 0 to auto-allocate a zeroed scratch buffer.
// - For code/TVector/glue symbols, assign a non-zero stubId in outStubId (PEFLoader will
//   automatically emit the [sc; blr; 'STUB'; stubId] stub + TVector {stubAddr, stubId}).
struct PEFImportResolver {
    std::function<uint32_t(const std::string& lib, const std::string& sym,
                           uint8_t symClass, bool isWeak, uint32_t& outStubId)> resolve;
};

class PEFLoader {
public:
    static constexpr uint32_t PEF_TAG1 = 0x4A6F7921u; // 'Joy!'
    static constexpr uint32_t PEF_TAG2 = 0x70656666u; // 'peff'
    static constexpr uint32_t ARCH_PWPC = 0x70777063u; // 'pwpc'
    static constexpr uint32_t ARCH_M68K = 0x6D36386Bu; // 'm68k'

    // Parse Classic Mac 'cfrg' resource ID 0 (supports pure PPC and Fat 68k+PPC apps)
    static bool parseCfrg(const uint8_t* data, size_t len, std::vector<CfrgMember>& outMembers);
    static bool parseCfrg(const ResourceFork& rsrc, std::vector<CfrgMember>& outMembers);
    static bool findPowerPCApp(const ResourceFork& rsrc, CfrgMember& outMember);

    // Quick check if buffer begins with a valid Apple PEF ('Joy!peff' + 'pwpc') header
    static bool isPEF(const uint8_t* data, size_t len);
    // Quick check if buffer begins with a valid big-endian 32-bit PowerPC ELF header
    static bool isELF32PPC(const uint8_t* data, size_t len);

    // Decode Apple PEF Pattern-Initialized Data (sectionKind == 2) into output buffer
    static bool decodePatternData(const uint8_t* packed, size_t packedLen,
                                  uint8_t* out, size_t unpackedSize,
                                  std::string& errorMsg);

    // Inspect a PEF container without allocating in emulated Memory (fast metadata dump)
    static bool inspectPEF(const uint8_t* data, size_t len,
                           LoadedFragment& outInfo, std::string& errorMsg);

    // Load a complete PEF container into emulated Memory, decode all sections,
    // generate CFM TVector stubs for all imports, and execute all PEF relocations.
    static bool loadPEF(const uint8_t* data, size_t len,
                        Memory& mem,
                        const PEFImportResolver& resolver,
                        LoadedFragment& outFrag,
                        std::string& errorMsg,
                        const std::string& fragName = "");

    // High-level helper: locate PowerPC fragment via 'cfrg' ID 0 in ResourceFork + dataFork
    // (or direct PEF container in dataFork if no 'cfrg' is present) and load it into Memory.
    static bool loadFromForks(const std::vector<uint8_t>& dataFork,
                              const ResourceFork& rsrcFork,
                              Memory& mem,
                              const PEFImportResolver& resolver,
                              LoadedFragment& outFrag,
                              std::string& errorMsg,
                              const std::string& appName = "");

    // Load a big-endian 32-bit PowerPC ELF executable (e.g. compiled with powerpc-linux-gnu-g++)
    // into emulated Memory for direct execution & benchmarking on PPCCPU.
    static bool loadELF32(const uint8_t* data, size_t len,
                          Memory& mem,
                          LoadedFragment& outFrag,
                          std::string& errorMsg,
                          const std::string& name = "elf32-ppc");
};

} // namespace mac
