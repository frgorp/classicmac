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

struct DecodedPixPat {
    int patType = 0; // 0 = old 1-bit pat1Data, 1 = full color PixMap tile, 2 = RGB dither
    Pattern pat1Data = QuickDraw::PAT_BLACK;
    MacRGB16 ditherRGB{};
    int width = 0;
    int height = 0;
    std::vector<MacRGB16> tileRGB;  // width * height RGB16 pixels
    std::vector<uint8_t>  tileIdx8; // width * height CLUT indices for active device
};

// Complete Classic Macintosh Color QuickDraw, GDevice, Color Manager, Palette Manager,
// Complex Regions, PixPat Tiling, SeedCFill/CalcCMask, and Multi-Depth CopyBits/CopyDeepMask Engine.
class ColorQD {
public:
    using ResourceLoader = std::function<bool(uint32_t type, int16_t id, std::vector<uint8_t>& outData)>;
    using ColorMatchFn   = std::function<bool(MacRGB16 rgb, uint32_t& outPosition)>;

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
    void setHardwareDacEntries(int16_t start, int16_t count, uint32_t aTablePtr);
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

    // PixPat helpers & full color pattern fills
    uint32_t newPixPat();
    uint32_t instantiatePixPatResource(uint32_t resH);
    void disposePixPat(uint32_t ppH);
    void makeRGBPat(uint32_t ppH, MacRGB16 rgb);
    void penPixPat(uint32_t portPtr, uint32_t ppH);
    void backPixPat(uint32_t portPtr, uint32_t ppH);
    bool decodePixPat(uint32_t ppH, DecodedPixPat& out);
    void buildHostPixPat(const uint8_t* pixData, int rowBytes, int pixelSize,
                         const MacRect& bounds, const MacRGB16* clut, int clutCount,
                         const Pattern& pat1Data, DecodedPixPat& out);
    void fillSpanWithPixPat(int ly, int lx0, int lx1, const DecodedPixPat& pp);
    void fillRectWithPixPat(const MacRect& r, const DecodedPixPat& pp);
    void fillOvalWithPixPat(const MacRect& r, const DecodedPixPat& pp);
    void fillRoundRectWithPixPat(const MacRect& r, int16_t ovalW, int16_t ovalH, const DecodedPixPat& pp);
    void fillArcWithPixPat(const MacRect& r, int16_t startAngle, int16_t arcAngle, const DecodedPixPat& pp);
    void fillRgnBytesWithPixPat(const uint8_t* rgnData, size_t rgnLen, const DecodedPixPat& pp,
                                const std::function<int16_t(int32_t)>& mapX = nullptr,
                                const std::function<int16_t(int32_t)>& mapY = nullptr);
    void fillPolyPointsWithPixPat(const MacPoint* pts, size_t count, const DecodedPixPat& pp);

    void fillCRect(uint32_t currentPort, const MacRect& r, uint32_t ppH);
    void fillCOval(uint32_t currentPort, const MacRect& r, uint32_t ppH);
    void fillCRoundRect(uint32_t currentPort, const MacRect& r, int16_t ovalW, int16_t ovalH, uint32_t ppH);
    void fillCArc(uint32_t currentPort, const MacRect& r, int16_t startAngle, int16_t arcAngle, uint32_t ppH);
    void fillCRgn(uint32_t currentPort, uint32_t rgnH, uint32_t ppH);
    void fillCPoly(uint32_t currentPort, uint32_t polyH, uint32_t ppH);

    // Authentic Complex Mac Regions (delegates to QuickDraw scanline-inversion engine)
    void openRgn() { qd_.openRgn(); }
    void closeRgn(uint32_t dstRgnH) { qd_.closeRgn(dstRgnH); }
    void unionRgn(uint32_t srcA, uint32_t srcB, uint32_t dstRgn) { qd_.regionOp(srcA, srcB, dstRgn, QuickDraw::RgnBoolOp::Union); }
    void sectRgn(uint32_t srcA, uint32_t srcB, uint32_t dstRgn)  { qd_.regionOp(srcA, srcB, dstRgn, QuickDraw::RgnBoolOp::Sect); }
    void diffRgn(uint32_t srcA, uint32_t srcB, uint32_t dstRgn)  { qd_.regionOp(srcA, srcB, dstRgn, QuickDraw::RgnBoolOp::Diff); }
    void xorRgn(uint32_t srcA, uint32_t srcB, uint32_t dstRgn)   { qd_.regionOp(srcA, srcB, dstRgn, QuickDraw::RgnBoolOp::Xor); }
    void offsetRgn(uint32_t rgnH, int16_t dh, int16_t dv)        { qd_.offsetRgn(rgnH, dh, dv); }
    void insetRgn(uint32_t rgnH, int16_t dh, int16_t dv)         { qd_.insetRgn(rgnH, dh, dv); }
    void copyRgn(uint32_t srcRgn, uint32_t dstRgn)               { qd_.copyRgn(srcRgn, dstRgn); }
    void setEmptyRgn(uint32_t rgnH)                              { qd_.setEmptyRgn(rgnH); }
    void setRectRgn(uint32_t rgnH, int16_t l, int16_t t, int16_t r, int16_t b) { qd_.setRectRgn(rgnH, l, t, r, b); }
    void rectRgn(uint32_t rgnH, const MacRect& r)                { qd_.rectRgn(rgnH, r); }
    void mapRgn(uint32_t rgnH, const MacRect& srcR, const MacRect& dstR) { qd_.mapRgn(rgnH, srcR, dstR); }
    bool ptInRgn(MacPoint pt, uint32_t rgnH) const               { return qd_.ptInRgn(pt, rgnH); }
    bool rectInRgn(const MacRect& r, uint32_t rgnH) const        { return qd_.rectInRgn(r, rgnH); }
    bool emptyRgn(uint32_t rgnH) const                           { return qd_.emptyRgn(rgnH); }
    bool equalRgn(uint32_t rgnA, uint32_t rgnB) const            { return qd_.equalRgn(rgnA, rgnB); }

    // ScrollRect with exact complex exposed updateRgn computation
    void scrollRect(uint32_t currentPort, const MacRect& r, int16_t dh, int16_t dv, uint32_t updateRgnH = 0);

    // SeedCFill / CalcCMask (MacPaint 2.0 color bucket & lasso!) + 1-bit SeedFill / CalcMask
    void seedCFill(uint32_t srcBitsPtr, uint32_t dstBitsPtr,
                   const MacRect& srcRect, const MacRect& dstRect,
                   int16_t seedH, int16_t seedV, const ColorMatchFn& matchProc = nullptr);
    void calcCMask(uint32_t srcBitsPtr, uint32_t dstBitsPtr,
                   const MacRect& srcRect, const MacRect& dstRect,
                   const MacRGB16* seedRGB, const ColorMatchFn& matchProc = nullptr);
    void seedFill(uint32_t srcPtr, uint32_t dstPtr, int16_t srcRow, int16_t dstRow,
                  int16_t height, int16_t words, int16_t seedH, int16_t seedV);
    void calcMask(uint32_t srcPtr, uint32_t dstPtr, int16_t srcRow, int16_t dstRow,
                  int16_t height, int16_t words);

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
    void copyDeepMask(uint32_t currentPort, uint32_t srcBitsPtr, uint32_t maskBitsPtr, uint32_t dstBitsPtr,
                      const MacRect& srcRect, const MacRect& maskRect, const MacRect& dstRect,
                      int16_t mode = srcCopy, uint32_t maskRgnH = 0) {
        copyMask(currentPort, srcBitsPtr, maskBitsPtr, dstBitsPtr, srcRect, maskRect, dstRect, mode, maskRgnH);
    }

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

    // --- QuickDraw Bottleneck QDProcs / CQDProcs ---
    enum class QDProcSlot : int {
        Text = 0, Line = 1, Rect = 2, RRect = 3, Oval = 4, Arc = 5,
        Poly = 6, Rgn = 7, Bits = 8, Comment = 9, TxMeas = 10,
        GetPic = 11, PutPic = 12, Opcode = 13
    };
    enum GrafVerb : uint8_t {
        kQDGrafFrame = 0, kQDGrafPaint = 1, kQDGrafErase = 2,
        kQDGrafInvert = 3, kQDGrafFill = 4
    };
    using BottleneckCallback = std::function<bool(QDProcSlot slot, uint32_t procPtr,
                                                  const uint32_t* args, int nargs, uint32_t& outRet)>;

    void setStdProcTable(const std::array<uint32_t, 14>& stdAddrs) { stdProcs_ = stdAddrs; }
    const std::array<uint32_t, 14>& stdProcTable() const { return stdProcs_; }
    void setBottleneckCallback(BottleneckCallback cb) { bottleneckCb_ = std::move(cb); }
    void setStdProcs(uint32_t procsPtr) const;
    void setStdCProcs(uint32_t cProcsPtr) const;
    uint32_t customPortProc(uint32_t portPtr, QDProcSlot slot) const;
    bool dispatchBottleneck(uint32_t portPtr, QDProcSlot slot,
                            const uint32_t* args, int nargs, uint32_t& outRet);

    // Built-in standard QuickDraw bottleneck implementations
    void stdText(int16_t byteCount, uint32_t textAddr);
    void stdLine(MacPoint newPt);
    void stdRect(uint8_t verb, const MacRect& r);
    void stdRRect(uint8_t verb, const MacRect& r, int16_t ovalW, int16_t ovalH);
    void stdOval(uint8_t verb, const MacRect& r);
    void stdArc(uint8_t verb, const MacRect& r, int16_t startAngle, int16_t arcAngle);
    void stdPoly(uint8_t verb, uint32_t polyH);
    void stdRgn(uint8_t verb, uint32_t rgnH);
    void stdBits(uint32_t currentPort, uint32_t srcBitsPtr, const MacRect& srcRect,
                 const MacRect& dstRect, int16_t mode, uint32_t maskRgnH);
    void stdComment(int16_t kind, int16_t dataSize, uint32_t dataHandle);
    int16_t stdTxMeas(int16_t byteCount, uint32_t textAddr, uint32_t infoPtr);

    // --- QuickDraw PICT v2 Recording (OpenPicture / OpenCPicture / ClosePicture) ---
    uint32_t openPicture(const MacRect& picFrame);
    uint32_t openCPicture(uint32_t openCPicParamsPtr);
    void closePicture();
    bool isRecordingPicture() const { return picRecording_; }
    void picRecordRGBForeColor(MacRGB16 rgb);
    void picRecordRGBBackColor(MacRGB16 rgb);
    void picRecordPenSize(int16_t w, int16_t h);
    void picRecordPenMode(int16_t mode);
    void picRecordPenPat(const Pattern& pat);
    void picRecordBackPat(const Pattern& pat);
    void picRecordRect(uint8_t verb, const MacRect& r, const Pattern* fillPat = nullptr);
    void picRecordRRect(uint8_t verb, const MacRect& r, int16_t ovalW, int16_t ovalH, const Pattern* fillPat = nullptr);
    void picRecordOval(uint8_t verb, const MacRect& r, const Pattern* fillPat = nullptr);
    void picRecordArc(uint8_t verb, const MacRect& r, int16_t startAngle, int16_t arcAngle);
    void picRecordLine(MacPoint fromPt, MacPoint toPt);
    void picRecordText(int16_t txFont, int16_t txSize, uint8_t txFace, int16_t txMode,
                       MacPoint penLoc, const std::string& text);
    void picRecordCopyBits(uint32_t currentPort, uint32_t srcBitsPtr,
                           const MacRect& srcRect, const MacRect& dstRect, int16_t mode);
    // Polygons -> opcodes 0x0070..0x0074 (frame/paint/erase/invert/fill; fill preceded by 0x000A FillPat)
    void picRecordPoly(uint8_t verb, uint32_t polyH, const Pattern* fillPat = nullptr);
    void picRecordPolyPoints(uint8_t verb, const MacPoint* pts, size_t count, const Pattern* fillPat = nullptr);
    void picRecordComment(int16_t kind, int16_t dataSize, const uint8_t* data);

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

    // QDProcs / CQDProcs standard proc table + custom bottleneck dispatcher
    std::array<uint32_t, 14> stdProcs_ = {
        0x00F90000u, 0x00F90004u, 0x00F90008u, 0x00F9000Cu, 0x00F90010u,
        0x00F90014u, 0x00F90018u, 0x00F9001Cu, 0x00F90020u, 0x00F90024u,
        0x00F90028u, 0x00F9002Cu, 0x00F90030u, 0x00F90034u
    };
    BottleneckCallback bottleneckCb_;
    int bottleneckDepth_ = 0;

    // PICT v2 Recording buffer state (OpenPicture / OpenCPicture / ClosePicture)
    bool picRecording_ = false;
    uint32_t picHandle_ = 0;
    MacRect picFrame_{};
    std::vector<uint8_t> picBuf_;
    void picAlign2();
    void picU8(uint8_t v);
    void picU16(uint16_t v);
    void picU32(uint32_t v);
    void picRect(const MacRect& r);
    void picPoint(MacPoint pt);
    void picBytes(const void* data, size_t len);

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
                  const MacRect& maskBounds, const MacRect& maskRect, bool hasMaskBits,
                  uint32_t maskPmTable = 0);
};

} // namespace mac
