#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#if defined(_MSC_VER)
#include <cstdlib>
#endif

#if defined(__GNUC__) || defined(__clang__)
#define CM_LIKELY(x)   __builtin_expect(!!(x), 1)
#define CM_UNLIKELY(x) __builtin_expect(!!(x), 0)
#else
#define CM_LIKELY(x)   (x)
#define CM_UNLIKELY(x) (x)
#endif

namespace mac {

namespace detail {
inline uint16_t bswap16(uint16_t v) {
#if defined(_MSC_VER)
    return _byteswap_ushort(v);
#else
    return __builtin_bswap16(v);
#endif
}

inline uint32_t bswap32(uint32_t v) {
#if defined(_MSC_VER)
    return _byteswap_ulong(v);
#else
    return __builtin_bswap32(v);
#endif
}

// Host <-> Big-Endian conversion (no-op on big-endian m68k/PowerPC hosts!)
inline uint16_t be16(uint16_t v) {
#if defined(__BYTE_ORDER__) && defined(__ORDER_BIG_ENDIAN__) && (__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
    return v;
#else
    return bswap16(v);
#endif
}

inline uint32_t be32(uint32_t v) {
#if defined(__BYTE_ORDER__) && defined(__ORDER_BIG_ENDIAN__) && (__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
    return v;
#else
    return bswap32(v);
#endif
}

// Pack RGBA bytes in memory order [R, G, B, 0xFF] for direct GL_RGBA upload on any endianness
inline uint32_t packRGBA(uint8_t r, uint8_t g, uint8_t b) {
#if defined(__BYTE_ORDER__) && defined(__ORDER_BIG_ENDIAN__) && (__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
    return (static_cast<uint32_t>(r) << 24) |
           (static_cast<uint32_t>(g) << 16) |
           (static_cast<uint32_t>(b) << 8) |
           0x000000FFu;
#else
    return static_cast<uint32_t>(r) |
           (static_cast<uint32_t>(g) << 8) |
           (static_cast<uint32_t>(b) << 16) |
           0xFF000000u;
#endif
}
} // namespace detail

// 8 MB Macintosh II base memory layout + optional dynamically-sized 32-bit clean extended RAM.
// Preserves all Classic 4 MB Mac Plus / 8 MB Mac II fixed addresses (SCREEN_BASE, HIRES_SCREEN_BASE,
// HEAP_BASE..HEAP_END, STACK_TOP, A5_DEFAULT, HEAP2_BASE..HEAP2_END, ROM_BASE, COLOR_VRAM_BASE)
// while allowing per-app compatibility memory profiles up to 256 MB at EXT_RAM_BASE (0x01000000+).
static constexpr uint32_t RAM_SIZE          = 8 * 1024 * 1024; // 0x000000 - 0x7FFFFF (8 MB base RAM)
static constexpr uint32_t ROM_BASE          = 0x800000;        // 0x800000 - 0x81FFFF (128 KB synthetic ROM, contiguous!)
static constexpr uint32_t ROM_SIZE          = 128 * 1024;      // 128 KB
static constexpr uint32_t COLOR_VRAM_BASE   = 0x900000;        // 0x900000 - 0x9FFFFF (1 MB 8-bit Color VRAM)
static constexpr uint32_t COLOR_VRAM_SIZE   = 1024 * 1024;     // 1 MB
static constexpr uint32_t EXT_RAM_BASE      = 0x01000000u;     // 16 MB boundary (cleanly above 24-bit space)
static constexpr uint32_t DEFAULT_PPC_EXT_MB = 64u;            // Default 64 MB contiguous PowerPC pool (72 MB total)
static constexpr uint32_t MAX_EXT_RAM_MB    = 256u;            // Per-instance upper safety cap (256 MB)

// Per-instance memory compatibility profile: caps addressing width (24-bit vs 32-bit clean),
// extended heap size, and optional app-compatibility heap cap independently per emulator instance.
struct MemoryProfile {
    bool     addressing32Bit = false; // false = classic 24-bit Mac, true = 32-bit clean (PowerPC / System 7)
    uint32_t extHeapMB       = 0;     // Contiguous extended pool at EXT_RAM_BASE (0..MAX_EXT_RAM_MB)
    uint32_t heapCapBytes    = 0;     // Optional compatibility cap for FreeMem/MaxBlock/allocs (0 = uncapped)
};

static constexpr uint32_t SCREEN_WIDTH       = 512;
static constexpr uint32_t SCREEN_HEIGHT      = 342;
static constexpr uint32_t SCREEN_ROW_BYTES   = SCREEN_WIDTH / 8; // 64
static constexpr uint32_t SCREEN_SIZE        = SCREEN_ROW_BYTES * SCREEN_HEIGHT; // 21888 (0x5580)
static constexpr uint32_t SCREEN_BASE        = 0x3FA700;        // Authentic 4MB Mac Plus ScrnBase!

// ClassicMac Daily-Driver High-Resolution Mode (exact 2x classic aspect ratio, 87,552 bytes in upper RAM)
static constexpr uint32_t HIRES_SCREEN_WIDTH  = 1024;
static constexpr uint32_t HIRES_SCREEN_HEIGHT = 684;
static constexpr uint32_t HIRES_SCREEN_BASE   = 0x3E4000;        // 0x3E4000..0x3F9600 (safe above A5 world)
static constexpr uint32_t MONO_RAM_SAFE_LIMIT = 0x410000;        // Guard band below HEAP2_BASE (0x420000)
static constexpr uint32_t MAX_DISPLAY_WIDTH   = 3840;            // Up to 4K UHD dynamic desktop
static constexpr uint32_t MAX_DISPLAY_HEIGHT  = 2160;

// Memory regions in RAM
static constexpr uint32_t MASTER_PTR_BASE   = 0x010000; // 16384 Handle master pointers (64 KB)
static constexpr uint32_t MASTER_PTR_COUNT  = 16384;
static constexpr uint32_t HEAP_BASE         = 0x020000; // Pool 1: Application & System heap (~3.375 MB)
static constexpr uint32_t HEAP_END          = 0x380000;
static constexpr uint32_t STACK_TOP         = 0x3B0000; // Initial A7 stack pointer
static constexpr uint32_t A5_DEFAULT        = 0x3D0000; // A5 world (globals below, jump table above)
static constexpr uint32_t HEAP2_BASE        = 0x420000; // Pool 2: Extended Mac II heap (~3.81 MB)
static constexpr uint32_t HEAP2_END         = 0x7F0000;

// Classic Macintosh Low-Memory Globals ($0000 - $0FFF)
namespace lm {
    static constexpr uint32_t MemTop        = 0x0108;
    static constexpr uint32_t TheZone       = 0x0118;
    static constexpr uint32_t RndSeed       = 0x0156;
    static constexpr uint32_t Ticks         = 0x016A;
    static constexpr uint32_t MBState       = 0x0172;
    static constexpr uint32_t KeyMap        = 0x0174; // 16 bytes
    static constexpr uint32_t Time          = 0x020C;
    static constexpr uint32_t MemErr        = 0x0220;
    static constexpr uint32_t ROM85         = 0x028E; // $7FFF on Mac Plus+, $3FFF on Mac II Color QD
    static constexpr uint32_t SysZone       = 0x02A6;
    static constexpr uint32_t ApplZone      = 0x02AA;
    static constexpr uint32_t ROMBase       = 0x02AE;
    static constexpr uint32_t RAMBase       = 0x02B2;
    static constexpr uint32_t ScrnBase      = 0x0824;
    static constexpr uint32_t Mouse         = 0x0830; // Point (v, h)
    static constexpr uint32_t CrsrNew       = 0x08CE;
    static constexpr uint32_t CurrentA5     = 0x0904;
    static constexpr uint32_t CurStackBase  = 0x0908;
    static constexpr uint32_t CurApName     = 0x0910; // Str31
    static constexpr uint32_t WindowList    = 0x09D6;
    static constexpr uint32_t GrayRgn       = 0x09EE;
    static constexpr uint32_t ResErr        = 0x0A60;
    static constexpr uint32_t CurMap        = 0x0A5A;
    static constexpr uint32_t TopMapHndl    = 0x0A50;
    static constexpr uint32_t SysMapHndl    = 0x0A54;
    static constexpr uint32_t SysMap        = 0x0A58;
    static constexpr uint32_t MBarHeight    = 0x0BAA;
    static constexpr uint32_t DeskPattern   = 0x0A3C; // 8 bytes
    static constexpr uint32_t ScrHRes       = 0x0102; // 72 dpi
    static constexpr uint32_t ScrVRes       = 0x0104; // 72 dpi
    static constexpr uint32_t ScreenRow     = 0x0106; // bytes per screen row
}

struct MacRect {
    int16_t top = 0;
    int16_t left = 0;
    int16_t bottom = 0;
    int16_t right = 0;

    int width() const { return right - left; }
    int height() const { return bottom - top; }
    bool empty() const { return right <= left || bottom <= top; }
    bool contains(int x, int y) const { return x >= left && x < right && y >= top && y < bottom; }
};

struct MacPoint {
    int16_t v = 0; // y
    int16_t h = 0; // x
};

struct HeapBlock {
    uint32_t addr = 0;
    uint32_t size = 0;          // 4-byte aligned allocated block size
    uint32_t requestedSize = 0; // Exact byte size requested by caller
    bool free = true;
    uint32_t handleAddr = 0;    // 0 if Ptr, else Master Pointer address
    uint8_t flags = 0;          // bit 7 = locked, bit 6 = purgeable, bit 5 = resource
};

class Memory {
public:
    Memory();
    Memory(const Memory&) = delete;
    Memory& operator=(const Memory&) = delete;

    void reset();

    // Per-instance memory compatibility profile (24-bit 8 MB classic vs 32-bit clean PowerPC/big-heap)
    void configureMemoryProfile(const MemoryProfile& profile);
    const MemoryProfile& memoryProfile() const { return memProfile_; }
    bool addressing32Bit() const { return extRamEnabled_; }
    uint32_t extRamSize() const { return extRamSize_; }
    uint32_t totalLogicalRamBytes() const { return RAM_SIZE + extRamSize_; }
    uint8_t* extRamData() { return extRamPtr_; }
    const uint8_t* extRamData() const { return extRamPtr_; }

    inline uint32_t maskAddr(uint32_t addr) const {
        return extRamEnabled_ ? addr : (addr & 0x00FFFFFFu);
    }

    // Direct host pointer slice across base RAM, Color VRAM, and 32-bit extended RAM (nullptr if unmapped)
    uint8_t* rawWritableSlice(uint32_t addr, uint32_t len);
    const uint8_t* rawReadableSlice(uint32_t addr, uint32_t len) const;

    // Fast inline big-endian memory access (24-bit masked in classic mode, full 32-bit in PPC/32-bit mode)
    inline uint8_t read8(uint32_t addr) const {
        addr = maskAddr(addr);
        if (CM_LIKELY(addr < RAM_SIZE + ROM_SIZE)) {
            return ramPtr_[addr];
        }
        if (extRamPtr_ && addr >= EXT_RAM_BASE && addr - EXT_RAM_BASE < extRamSize_) {
            return extRamPtr_[addr - EXT_RAM_BASE];
        }
        return read8Slow(addr);
    }

    inline uint16_t read16(uint32_t addr) const {
        addr = maskAddr(addr);
        if (CM_LIKELY(addr < RAM_SIZE + ROM_SIZE - 1u)) {
            uint16_t v;
            std::memcpy(&v, ramPtr_ + addr, 2);
            return detail::be16(v);
        }
        if (extRamPtr_ && addr >= EXT_RAM_BASE && extRamSize_ >= 2u && addr - EXT_RAM_BASE <= extRamSize_ - 2u) {
            uint16_t v;
            std::memcpy(&v, extRamPtr_ + (addr - EXT_RAM_BASE), 2);
            return detail::be16(v);
        }
        return read16Slow(addr);
    }

    inline uint32_t read32(uint32_t addr) const {
        addr = maskAddr(addr);
        if (CM_LIKELY(addr < RAM_SIZE + ROM_SIZE - 3u)) {
            uint32_t v;
            std::memcpy(&v, ramPtr_ + addr, 4);
            return detail::be32(v);
        }
        if (extRamPtr_ && addr >= EXT_RAM_BASE && extRamSize_ >= 4u && addr - EXT_RAM_BASE <= extRamSize_ - 4u) {
            uint32_t v;
            std::memcpy(&v, extRamPtr_ + (addr - EXT_RAM_BASE), 4);
            return detail::be32(v);
        }
        return read32Slow(addr);
    }

    inline void write8(uint32_t addr, uint8_t val) {
        addr = maskAddr(addr);
        if (CM_LIKELY(addr < RAM_SIZE)) {
            ramPtr_[addr] = val;
            return;
        }
        if (extRamPtr_ && addr >= EXT_RAM_BASE && addr - EXT_RAM_BASE < extRamSize_) {
            extRamPtr_[addr - EXT_RAM_BASE] = val;
            return;
        }
        write8Slow(addr, val);
    }

    inline void write16(uint32_t addr, uint16_t val) {
        addr = maskAddr(addr);
        if (CM_LIKELY(addr < RAM_SIZE - 1u)) {
            uint16_t be = detail::be16(val);
            std::memcpy(ramPtr_ + addr, &be, 2);
            return;
        }
        if (extRamPtr_ && addr >= EXT_RAM_BASE && extRamSize_ >= 2u && addr - EXT_RAM_BASE <= extRamSize_ - 2u) {
            uint16_t be = detail::be16(val);
            std::memcpy(extRamPtr_ + (addr - EXT_RAM_BASE), &be, 2);
            return;
        }
        write16Slow(addr, val);
    }

    inline void write32(uint32_t addr, uint32_t val) {
        addr = maskAddr(addr);
        if (CM_LIKELY(addr < RAM_SIZE - 3u)) {
            uint32_t be = detail::be32(val);
            std::memcpy(ramPtr_ + addr, &be, 4);
            return;
        }
        if (extRamPtr_ && addr >= EXT_RAM_BASE && extRamSize_ >= 4u && addr - EXT_RAM_BASE <= extRamSize_ - 4u) {
            uint32_t be = detail::be32(val);
            std::memcpy(extRamPtr_ + (addr - EXT_RAM_BASE), &be, 4);
            return;
        }
        write32Slow(addr, val);
    }

    // Raw block helpers (memcpy/memset/memmove fast paths)
    void readBytes(uint32_t addr, void* dst, uint32_t len) const;
    void writeBytes(uint32_t addr, const void* src, uint32_t len);
    void zeroBytes(uint32_t addr, uint32_t len);

    // Direct pointers for fast framebuffer, VRAM, CPU fetch & debug access
    uint8_t* rawRam() { return ramPtr_; }
    const uint8_t* rawRam() const { return ramPtr_; }
    uint8_t* framebuffer() { return useExtMonoFB_ ? extMonoFB_.data() : (ramPtr_ + screenBase_); }
    const uint8_t* framebuffer() const { return useExtMonoFB_ ? extMonoFB_.data() : (ramPtr_ + screenBase_); }
    bool isExtMonoFramebuffer() const { return useExtMonoFB_; }

    // 8-bit Color VRAM & CLUT (Mac II / Color QuickDraw; dynamically expandable for widescreen)
    uint8_t* vram() { return vramPtr_; }
    const uint8_t* vram() const { return vramPtr_; }
    size_t vramSize() const { return vram_.size(); }
    uint32_t vramMappedSize() const {
        return static_cast<uint32_t>(std::min<size_t>(vram_.size(), 0x01000000u - COLOR_VRAM_BASE));
    }
    bool vramDirty() const { return vramDirty_; }
    void markVramDirty() { vramDirty_ = true; }
    void clearVramDirty() { vramDirty_ = false; }

    // General display dirty flag (for SDL texture upload skipping)
    bool displayDirty() const { return displayDirty_ || vramDirty_; }
    void markDisplayDirty() { displayDirty_ = true; }
    void clearDisplayDirty() { displayDirty_ = false; vramDirty_ = false; }

    void setClutRGBA(const uint32_t rgba[256]);
    void setClutEntry(uint8_t idx, uint8_t r, uint8_t g, uint8_t b);
    const uint32_t* clutRGBA() const { return clutRGBA_.data(); }

    // Dynamic Display Resolution & Color Depth (Classic 512x342 .. 4K 3840x2160, 1/8/24/32-bit)
    void setScreenMode(bool hiRes);
    void setDisplayMode(int width, int height, int depth);
    bool isHiRes() const { return (screenWidth_ > SCREEN_WIDTH || screenHeight_ > SCREEN_HEIGHT) && screenDepth_ != 8; }
    uint32_t screenWidth() const { return screenWidth_; }
    uint32_t screenHeight() const { return screenHeight_; }
    uint32_t screenRowBytes() const { return screenRowBytes_; }
    uint32_t screenSize() const { return screenRowBytes_ * screenHeight_; }
    uint32_t screenBase() const { return screenBase_; }
    int screenDepth() const { return screenDepth_; }
    bool indexedColorMode() const { return screenDepth_ == 8; }
    uint32_t activeScreenBase() const { return activeScreenBase_; }
    int activeScreenRowBytes() const { return activeScreenRowBytes_; }

    // Debugger Memory Quick-Jump targets (LowMem, SysHeap, AppHeap, Framebuffer, VRAM, 68k A7/A5, PPC r1).
    // Zone pointers come from the SysZone / ApplZone low-memory globals, falling back to the heap pools.
    struct QuickJump { const char* label; uint32_t addr; const char* tip; };
    std::vector<QuickJump> quickJumpTargets(uint32_t m68kA7, uint32_t m68kA5, uint32_t ppcR1) const;

    // Macintosh Pascal string & geometry helpers
    std::string readPString(uint32_t addr) const;
    void writePString(uint32_t addr, const std::string& s, size_t maxLen = 255);
    MacRect readRect(uint32_t addr) const;
    void writeRect(uint32_t addr, const MacRect& r);
    MacPoint readPoint(uint32_t addr) const;
    void writePoint(uint32_t addr, const MacPoint& p);

    // Macintosh Memory Manager (Ptr & Handle heap across Pool 1 + Pool 2)
    uint32_t newPtr(uint32_t size, bool clear = false);
    void     disposePtr(uint32_t ptr);
    uint32_t getPtrSize(uint32_t ptr) const;
    bool     setPtrSize(uint32_t ptr, uint32_t newSize);

    uint32_t newHandle(uint32_t size, bool clear = false);
    uint32_t newEmptyHandle();
    void     disposeHandle(uint32_t handle);
    uint32_t getHandleSize(uint32_t handle) const;
    bool     setHandleSize(uint32_t handle, uint32_t newSize);
    void     hLock(uint32_t handle);
    void     hUnlock(uint32_t handle);
    void     hPurge(uint32_t handle);
    void     hNoPurge(uint32_t handle);
    void     emptyHandle(uint32_t handle);
    void     moveHHi(uint32_t handle);
    uint8_t  hGetState(uint32_t handle) const;
    void     hSetState(uint32_t handle, uint8_t state);
    uint32_t derefHandle(uint32_t handle) const;

    uint32_t freeMem() const;
    uint32_t maxBlock() const;
    uint32_t usedMem() const;
    uint32_t compactMem(uint32_t cbNeeded);
    uint32_t purgeMem(uint32_t cbNeeded);

    void blockMove(uint32_t src, uint32_t dst, uint32_t count);

    int16_t lastMemErr() const { return static_cast<int16_t>(read16(lm::MemErr)); }
    void setMemErr(int16_t err) { write16(lm::MemErr, static_cast<uint16_t>(err)); }

    // Reset only the application heap (for launching/exiting 68k apps cleanly)
    void resetAppHeap();

private:
    std::vector<uint8_t> ram_;  // Contiguous [0..RAM_SIZE-1] RAM + [ROM_BASE..ROM_BASE+ROM_SIZE-1] ROM
    uint8_t* ramPtr_ = nullptr;
    MemoryProfile memProfile_{};
    bool extRamEnabled_ = false;
    std::vector<uint8_t> extRam_; // Optional 32-bit clean extended RAM at EXT_RAM_BASE
    uint8_t* extRamPtr_ = nullptr;
    uint32_t extRamSize_ = 0;
    uint32_t extRamHighWater_ = 0;
    uint32_t totalHeapBytes_ = 0;
    std::vector<uint8_t> vram_; // 8-bit Color VRAM mapped at COLOR_VRAM_BASE (grows past 1 MB for widescreen)
    uint8_t* vramPtr_ = nullptr;
    std::vector<uint8_t> extMonoFB_; // Host-side 1-bit framebuffer when resolution exceeds in-RAM safe window
    bool useExtMonoFB_ = false;
    bool vramDirty_ = true;
    bool displayDirty_ = true;
    std::array<uint32_t, 256> clutRGBA_{};

    std::vector<HeapBlock> blocks_;
    std::vector<uint8_t> masterPtrUsed_;
    std::vector<uint8_t> masterPtrFlags_;
    std::vector<uint32_t> masterPtrReqSize_; // O(1) getHandleSize side-table!
    uint32_t nextMasterPtr_ = 0;
    uint32_t freeMemBytes_ = 0;

    uint32_t screenWidth_        = SCREEN_WIDTH;
    uint32_t screenHeight_       = SCREEN_HEIGHT;
    uint32_t screenRowBytes_     = SCREEN_ROW_BYTES;
    uint32_t screenBase_         = SCREEN_BASE;
    int      screenDepth_        = 1;
    uint32_t activeScreenBase_   = SCREEN_BASE;
    int      activeScreenRowBytes_ = static_cast<int>(SCREEN_ROW_BYTES);

    uint8_t  read8Slow(uint32_t addr) const;
    uint16_t read16Slow(uint32_t addr) const;
    uint32_t read32Slow(uint32_t addr) const;
    void write8Slow(uint32_t addr, uint8_t val);
    void write16Slow(uint32_t addr, uint16_t val);
    void write32Slow(uint32_t addr, uint32_t val);

    size_t findBlockIndex(uint32_t addr) const;
    uint32_t allocBlockNoCompact(uint32_t size, uint32_t handleAddr, bool clear);
    uint32_t allocBlock(uint32_t size, uint32_t handleAddr, bool clear);
    void freeBlockByAddr(uint32_t addr);
    void coalesceAround(size_t idx);
    uint32_t allocMasterPtr();
    void freeMasterPtr(uint32_t mpAddr);
    void initSyntheticRom();
    void initLowMemory();
    void initDefaultClut();
};

} // namespace mac
