#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include <unordered_map>

namespace mac {

// Classic 4MB Macintosh Plus memory layout (24-bit address space)
static constexpr uint32_t RAM_SIZE          = 4 * 1024 * 1024; // 0x000000 - 0x3FFFFF
static constexpr uint32_t ROM_BASE          = 0x400000;        // Clean-room synthetic ROM stub
static constexpr uint32_t ROM_SIZE          = 128 * 1024;      // 128 KB
static constexpr uint32_t SCREEN_WIDTH       = 512;
static constexpr uint32_t SCREEN_HEIGHT      = 342;
static constexpr uint32_t SCREEN_ROW_BYTES   = SCREEN_WIDTH / 8; // 64
static constexpr uint32_t SCREEN_SIZE        = SCREEN_ROW_BYTES * SCREEN_HEIGHT; // 21888 (0x5580)
static constexpr uint32_t SCREEN_BASE        = 0x3FA700;        // Authentic 4MB Mac Plus ScrnBase!

// ClassicMac Daily-Driver High-Resolution Mode (exact 2x classic aspect ratio, 87,552 bytes in upper RAM)
static constexpr uint32_t HIRES_SCREEN_WIDTH  = 1024;
static constexpr uint32_t HIRES_SCREEN_HEIGHT = 684;
static constexpr uint32_t HIRES_SCREEN_BASE   = 0x3E4000;        // 0x3E4000..0x3F9600 (safe above A5 world)

// Memory regions in RAM
static constexpr uint32_t MASTER_PTR_BASE   = 0x010000; // 16384 Handle master pointers (64 KB)
static constexpr uint32_t MASTER_PTR_COUNT  = 16384;
static constexpr uint32_t HEAP_BASE         = 0x020000; // Application & System heap (~3.375 MB)
static constexpr uint32_t HEAP_END          = 0x380000;
static constexpr uint32_t STACK_TOP         = 0x3B0000; // Initial A7 stack pointer
static constexpr uint32_t A5_DEFAULT        = 0x3D0000; // A5 world (globals below, jump table above)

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
    static constexpr uint32_t ROM85         = 0x028E; // $7FFF on Mac Plus+ (128K ROM+)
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
    static constexpr uint32_t ScreenRow     = 0x0106; // 64 bytes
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
    void reset();

    // 24-bit big-endian memory access
    uint8_t  read8(uint32_t addr) const;
    uint16_t read16(uint32_t addr) const;
    uint32_t read32(uint32_t addr) const;

    void write8(uint32_t addr, uint8_t val);
    void write16(uint32_t addr, uint16_t val);
    void write32(uint32_t addr, uint32_t val);

    // Raw block helpers
    void readBytes(uint32_t addr, void* dst, uint32_t len) const;
    void writeBytes(uint32_t addr, const void* src, uint32_t len);
    void zeroBytes(uint32_t addr, uint32_t len);

    // Direct pointers for fast framebuffer & debug access
    uint8_t* rawRam() { return ram_.data(); }
    const uint8_t* rawRam() const { return ram_.data(); }
    uint8_t* framebuffer() { return ram_.data() + screenBase_; }
    const uint8_t* framebuffer() const { return ram_.data() + screenBase_; }

    // Dynamic Display Resolution (Classic 512x342 or HiRes 1024x684)
    void setScreenMode(bool hiRes);
    bool isHiRes() const { return screenWidth_ > SCREEN_WIDTH; }
    uint32_t screenWidth() const { return screenWidth_; }
    uint32_t screenHeight() const { return screenHeight_; }
    uint32_t screenRowBytes() const { return screenRowBytes_; }
    uint32_t screenSize() const { return screenRowBytes_ * screenHeight_; }
    uint32_t screenBase() const { return screenBase_; }

    // Macintosh Pascal string & geometry helpers
    std::string readPString(uint32_t addr) const;
    void writePString(uint32_t addr, const std::string& s, size_t maxLen = 255);
    MacRect readRect(uint32_t addr) const;
    void writeRect(uint32_t addr, const MacRect& r);
    MacPoint readPoint(uint32_t addr) const;
    void writePoint(uint32_t addr, const MacPoint& p);

    // Macintosh Memory Manager (Ptr & Handle heap)
    uint32_t newPtr(uint32_t size, bool clear = false);
    void     disposePtr(uint32_t ptr);
    uint32_t getPtrSize(uint32_t ptr) const;

    uint32_t newHandle(uint32_t size, bool clear = false);
    uint32_t newEmptyHandle();
    void     disposeHandle(uint32_t handle);
    uint32_t getHandleSize(uint32_t handle) const;
    bool     setHandleSize(uint32_t handle, uint32_t newSize);
    void     hLock(uint32_t handle);
    void     hUnlock(uint32_t handle);
    uint8_t  hGetState(uint32_t handle) const;
    void     hSetState(uint32_t handle, uint8_t state);
    uint32_t derefHandle(uint32_t handle) const;

    uint32_t freeMem() const;
    uint32_t maxBlock() const;
    uint32_t usedMem() const;

    void blockMove(uint32_t src, uint32_t dst, uint32_t count);

    int16_t lastMemErr() const { return static_cast<int16_t>(read16(lm::MemErr)); }
    void setMemErr(int16_t err) { write16(lm::MemErr, static_cast<uint16_t>(err)); }

    // Reset only the application heap (for launching/exiting 68k apps cleanly)
    void resetAppHeap();

private:
    std::vector<uint8_t> ram_;
    std::vector<uint8_t> rom_;
    std::vector<HeapBlock> blocks_;
    std::vector<bool> masterPtrUsed_;
    std::vector<uint8_t> masterPtrFlags_;

    uint32_t screenWidth_    = SCREEN_WIDTH;
    uint32_t screenHeight_   = SCREEN_HEIGHT;
    uint32_t screenRowBytes_ = SCREEN_ROW_BYTES;
    uint32_t screenBase_     = SCREEN_BASE;

    uint32_t allocBlock(uint32_t size, uint32_t handleAddr, bool clear);
    void freeBlockByAddr(uint32_t addr);
    void coalesceFreeBlocks();
    uint32_t allocMasterPtr();
    void freeMasterPtr(uint32_t mpAddr);
    void initSyntheticRom();
    void initLowMemory();
};

} // namespace mac
