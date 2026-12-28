#pragma once

#include "memory.h"
#include "quickdraw.h"
#include <array>
#include <cstdint>
#include <functional>
#include <unordered_map>
#include <vector>

namespace mac {

struct MacRGB16 {
    uint16_t r = 0;
    uint16_t g = 0;
    uint16_t b = 0;
};

struct ResolvedPixMap {
    bool     isPixMap  = false;
    uint32_t baseAddr  = 0;
    int      rowBytes  = 0;
    MacRect  bounds{};
    int      pixelType = 0;   // 0 = chunky indexed, 16 = RGBDirect
    int      pixelSize = 1;   // 1, 2, 4, 8, 16, 32
    int      cmpCount  = 1;
    int      cmpSize   = 1;
    uint32_t pmTable   = 0;   // CTabHandle
    uint32_t handle    = 0;   // PixMapHandle if resolved through one
};

// Complete Classic Macintosh Color QuickDraw, GDevice, Color Manager, Palette Manager,
// and Multi-Depth CopyBits / CopyMask / CopyDeepMask / PlotCIcon Engine.
class ColorQD {
public:
    using ResourceLoader = std::function<bool(uint32_t type, int16_t id, std::vector<uint8_t>& outData)>;

    ColorQD(Memory& mem, QuickDraw& qd);

    void reset();
    void setResourceLoader(ResourceLoader loader) { resLoader_ = std::move(loader); }

    // --- Standard Macintosh CLUTs & ColorTables ---
    static void fillStandardMacCLUT(int depth, MacRGB16 outRGB[256], int& outCount);
    static void fillGrayscaleCLUT(int depth, MacRGB16 outRGB[256], int& outCount);
    uint32_t nextCTSeed() { return ++ctSeedCounter_; }

    uint32_t createColorTableFromRGB(const MacRGB16* colors, int count, uint16_t ctFlags = 0);
    uint32_t getCTable(int16_t ctID); // _GetCTable (0xAA42)
    void disposeCTable(uint32_t cTabH);
    bool readColorTable(uint32_t cTabH, MacRGB16 outRGB[256], int& outCount, uint32_t* outSeed = nullptr) const;

    // --- Main GDevice & Active GDevice ---
    void initMainDevice(int width, int height, int depth);
    uint32_t mainGDevice() const { return mainGDeviceHandle_; }
    uint32_t mainPixMap() const { return mainPixMapHandle_; }
    uint32_t mainClut() const { return mainClutHandle_; }
    uint32_t currentGDevice() const { return curGDeviceHandle_ ? curGDeviceHandle_ : mainGDeviceHandle_; }
    void setGDevice(uint32_t gdH);
    bool testDeviceAttribute(uint32_t gdH, int16_t attr) const;
    void setDeviceAttribute(uint32_t gdH, int16_t attr, bool value);
    uint32_t newGDevice(int16_t refNum, int32_t mode);
    void initGDevice(int16_t refNum, int32_t mode, uint32_t gdH);
    void disposeGDevice(uint32_t gdH);

    // Depth switching (_PaletteDispatch 0xAAA2: HasDepth=0x0A14, SetDepth=0x0A13)
    int16_t hasDepth(uint32_t gdH, int16_t newDepth, int16_t whichFlags, int16_t flags) const;
    int16_t setDepth(uint32_t gdH, int16_t newDepth, int16_t whichFlags, int16_t flags);
    void restoreDeviceClut(uint32_t gdH);

    // --- Color Manager (ITab, Color2Index, Index2Color, SetEntries) ---
    void makeITable(uint32_t cTabH, uint32_t iTabH, int16_t res);
    uint32_t color2Index(MacRGB16 rgb);
    MacRGB16 index2Color(uint32_t index);
    bool realColor(MacRGB16 rgb);
    void invertColor(MacRGB16& rgb);
    void setEntries(int16_t start, int16_t count, uint32_t aTablePtr);
    void saveEntries(uint32_t srcTableH, uint32_t resultTableH, uint32_t selectionPtr);
    void restoreEntries(uint32_t srcTableH, uint32_t dstTableH, uint32_t selectionPtr);
    void syncClutToMemory(bool force = false);

    // --- CGrafPort & PixMap Lifecycle ---
    bool isColorPort(uint32_t portPtr) const;
    void initCGrafPort(uint32_t portPtr, const MacRect& bounds, const MacRect& portRect,
                       uint32_t pixMapH = 0);
    void closeCGrafPort(uint32_t portPtr);
    uint32_t newPixMap();
    void disposePixMap(uint32_t pmH);
    void copyPixMap(uint32_t srcPMH, uint32_t dstPMH);
    void setCPortPix(uint32_t portPtr, uint32_t pmH);

    // Unified GrafPort / CGrafPort <-> QuickDraw sync (replaces legacy 1-bit-only sync)
    void syncQuickDrawFromPort(uint32_t portPtr);
    void syncPortFromQuickDraw(uint32_t portPtr);
    MacRect getPortBounds(uint32_t portPtr) const;
    void setPortBounds(uint32_t portPtr, const MacRect& bounds);
    void setPortPenPat(uint32_t portPtr, const Pattern& pat);
    void setPortBackPat(uint32_t portPtr, const Pattern& pat);

    void setRGBForeColor(uint32_t portPtr, MacRGB16 rgb);
    void setRGBBackColor(uint32_t portPtr, MacRGB16 rgb);
    MacRGB16 getRGBForeColor(uint32_t portPtr) const;
    MacRGB16 getRGBBackColor(uint32_t portPtr) const;
    void setOldForeColor(uint32_t portPtr, int32_t qdColorId);
    void setOldBackColor(uint32_t portPtr, int32_t qdColorId);
    void setOpColor(uint32_t portPtr, MacRGB16 rgb);
    void setHiliteColor(uint32_t portPtr, MacRGB16 rgb);

    // PixPat helpers
    uint32_t newPixPat();
    void disposePixPat(uint32_t ppH);
    void makeRGBPat(uint32_t ppH, MacRGB16 rgb);
    void penPixPat(uint32_t portPtr, uint32_t ppH);
    void backPixPat(uint32_t portPtr, uint32_t ppH);

    // --- Palette Manager (0xAA90..0xAAA2) ---
    void initPalettes();
    uint32_t newPalette(int16_t entries, uint32_t srcColorsCTabH, int16_t srcUsage, int16_t srcTolerance);
    uint32_t getNewPalette(int16_t paletteID);
    void disposePalette(uint32_t palH);
    void setPalette(uint32_t winPtr, uint32_t palH, bool cUpdates);
    void nSetPalette(uint32_t winPtr, uint32_t palH, int16_t nCUpdates);
    uint32_t getPalette(uint32_t winPtr) const;
    void activatePalette(uint32_t winPtr);
    void pmForeColor(uint32_t portPtr, int16_t dstEntry);
    void pmBackColor(uint32_t portPtr, int16_t dstEntry);
    void animateEntry(uint32_t winPtr, int16_t dstEntry, MacRGB16 srcRGB);
    void animatePalette(uint32_t winPtr, uint32_t srcCTabH, int16_t srcIndex, int16_t dstEntry, int16_t dstLength);
    MacRGB16 getEntryColor(uint32_t palH, int16_t entry) const;
    void setEntryColor(uint32_t palH, int16_t entry, MacRGB16 rgb);
    void getEntryUsage(uint32_t palH, int16_t entry, int16_t& usage, int16_t& tolerance) const;
    void setEntryUsage(uint32_t palH, int16_t entry, int16_t usage, int16_t tolerance);
    void cTab2Palette(uint32_t srcCTabH, uint32_t dstPalH, int16_t srcUsage, int16_t srcTolerance);
    void palette2CTab(uint32_t srcPalH, uint32_t dstCTabH);
    void copyPalette(uint32_t srcPalH, uint32_t dstPalH, int16_t srcEntry, int16_t dstEntry, int16_t dstLength);
    void saveFore(uint32_t portPtr, uint32_t colorSpecPtr);
    void restoreFore(uint32_t portPtr, uint32_t colorSpecPtr);
    void saveBack(uint32_t portPtr, uint32_t colorSpecPtr);
    void restoreBack(uint32_t portPtr, uint32_t colorSpecPtr);

    // --- Blitting (CopyBits, CopyMask, CopyDeepMask, PlotCIcon, PICT raw buffer blit) ---
    ResolvedPixMap resolveBitOrPixMap(uint32_t bitsPtr) const;
    void copyBits(uint32_t currentPort, uint32_t srcBitsPtr, uint32_t dstBitsPtr,
                  const MacRect& srcRect, const MacRect& dstRect,
                  int16_t mode, uint32_t maskRgnH = 0);
    void copyMask(uint32_t currentPort, uint32_t srcBitsPtr, uint32_t maskBitsPtr, uint32_t dstBitsPtr,
                  const MacRect& srcRect, const MacRect& maskRect, const MacRect& dstRect,
                  int16_t mode = srcCopy, uint32_t maskRgnH = 0);

    // Direct host-buffer blit into active port (used by PictDecoder & PlotCIcon — zero RAM allocation!)
    void blitHostBufferToPort(uint32_t currentPort,
                              const uint8_t* srcData, int srcRowBytes, int srcPixelSize,
                              const MacRect& srcBounds,
                              const MacRGB16* srcClut, int srcClutCount, bool srcClutIsIdentity,
                              const MacRect& srcRect, const MacRect& dstRect,
                              int16_t mode,
                              const uint8_t* maskRgnBytes = nullptr, size_t maskRgnLen = 0,
                              const uint8_t* maskBits1Bit = nullptr, int maskRowBytes = 0,
                              const MacRect* maskBounds = nullptr);

    void plotCIcon(uint32_t currentPort, const MacRect& dstRect, uint32_t cIconHandle);

    int16_t qdError() const { return lastQDErr_; }
    void setQDError(int16_t err) { lastQDErr_ = err; }

    // Reusable 4-4-4 inverse table builder (exposed for PictDecoder / tests)
    static void buildInvTable444(const MacRGB16* colors, int count, uint8_t out444[4096]);
    static inline uint8_t lookupInvTable444(const uint8_t inv444[4096], MacRGB16 rgb) {
        return inv444[((rgb.r >> 12) << 8) | ((rgb.g >> 12) << 4) | (rgb.b >> 12)];
    }

private:
    Memory& mem_;
    QuickDraw& qd_;
    ResourceLoader resLoader_;

    uint32_t mainGDeviceHandle_ = 0;
    uint32_t curGDeviceHandle_  = 0;
    uint32_t mainPixMapHandle_  = 0;
    uint32_t mainClutHandle_    = 0;
    uint32_t mainITableHandle_  = 0;
    uint32_t ctSeedCounter_     = 0x00000401u;
    int16_t  lastQDErr_         = 0;

    // Host-side cached active CLUT & 4-4-4 inverse lookup table (built lazily)
    std::array<MacRGB16, 256> activeClut_{};
    int activeClutCount_ = 256;
    uint32_t activeClutSeed_ = 0;
    std::array<uint8_t, 4096> invTable444_{};
    bool invTableValid_ = false;

    // 8-entry LRU cache for offscreen / sprite ColorTables & lazy 4-4-4 inverse tables
    struct ClutCacheEntry {
        uint32_t pmTable = 0;
        uint32_t seed    = 0;
        uint64_t hash    = 0;
        uint64_t lastUse = 0;
        int      count   = 0;
        bool     invValid = false;
        std::array<MacRGB16, 256> clut{};
        std::array<uint8_t, 4096> inv444{};
    };
    static constexpr size_t kClutCacheSize = 8;
    std::array<ClutCacheEntry, kClutCacheSize> clutCache_{};
    uint64_t clutCacheTick_ = 0;

    // Window -> PaletteHandle registry
    std::unordered_map<uint32_t, uint32_t> windowPalettes_;
    uint32_t activePaletteHandle_ = 0;
    MacRGB16 opColor_ = {0x8000, 0x8000, 0x8000};
    MacRGB16 hiliteColor_ = {0x9999, 0xCCCC, 0xFFFF};

    // Reusable scratch buffers (zero per-call heap allocations in CopyBits/CopyMask!)
    std::vector<uint8_t> copyTmpBuf_;
    std::vector<uint8_t> rgnMaskBuf_;

    uint32_t createRectRegion(const MacRect& r);
    MacRect regionBBox(uint32_t rgnHandle) const;
    uint8_t* resolveHostPtr(uint32_t addr, uint32_t byteLen) const;
    void ensureActiveClutSynced();
    void ensureActiveInvTable();
    void pushActiveClutToMemory();
    void updateGDITableInRam();
    void applyPaletteToMainDevice(uint32_t palH);
    bool resolveCachedColorTable(uint32_t cTabH, bool needInv,
                                 const MacRGB16*& outClut, int& outCount,
                                 const uint8_t*& outInv444, uint32_t* outSeed = nullptr);

    // Core unified blit engine (handles RAM or host source, optional mask bitmap, optional mask/clip regions)
    void blitCore(uint32_t currentPort,
                  const uint8_t* srcHostPtr, uint32_t srcBaseAddr, int srcRowBytes, int srcPixelSize,
                  const MacRect& srcBounds,
                  const MacRGB16* srcClut, int srcClutCount, bool srcClutIdentity,
                  const ResolvedPixMap& dst,
                  const MacRect& srcRect, const MacRect& dstRect,
                  int16_t mode,
                  uint32_t maskRgnH, const uint8_t* maskRgnBytes, size_t maskRgnLen,
                  const uint8_t* maskHostPtr, uint32_t maskBaseAddr, int maskRowBytes, int maskPixelSize,
                  const MacRect& maskBounds, const MacRect& maskRect, bool hasMaskBits);
};

} // namespace mac
