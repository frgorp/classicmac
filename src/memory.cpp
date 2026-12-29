#include "memory.h"
#include <algorithm>
#include <ctime>

namespace mac {

static constexpr uint32_t BASE_HEAP_BYTES =
    (HEAP_END - HEAP_BASE) + (HEAP2_END - HEAP2_BASE);

Memory::Memory()
    : ram_(RAM_SIZE + ROM_SIZE, 0),
      ramPtr_(ram_.data()),
      totalHeapBytes_(BASE_HEAP_BYTES),
      vram_(COLOR_VRAM_SIZE, 0),
      vramPtr_(vram_.data()),
      masterPtrUsed_(MASTER_PTR_COUNT, 0),
      masterPtrFlags_(MASTER_PTR_COUNT, 0),
      masterPtrReqSize_(MASTER_PTR_COUNT, 0) {
    reset();
}

void Memory::reset() {
    memProfile_ = MemoryProfile{};
    extRamEnabled_ = false;
    extRamSize_ = 0;
    extRamPtr_ = nullptr;
    if (extRamHighWater_ > 0 && !extRam_.empty()) {
        std::memset(extRam_.data(), 0, std::min<size_t>(extRamHighWater_, extRam_.size()));
    }
    extRamHighWater_ = 0;
    std::memset(ramPtr_, 0, RAM_SIZE + ROM_SIZE);
    std::memset(vramPtr_, 0, vram_.size());
    if (!extMonoFB_.empty()) std::memset(extMonoFB_.data(), 0, extMonoFB_.size());
    vramDirty_ = true;
    displayDirty_ = true;
    initDefaultClut();
    initSyntheticRom();
    initLowMemory();
    resetAppHeap();
}

void Memory::configureMemoryProfile(const MemoryProfile& profile) {
    MemoryProfile clamped = profile;
#ifdef CLASSICMAC_BAREMETAL
    clamped.extHeapMB = 0;
#else
    if (clamped.extHeapMB > MAX_EXT_RAM_MB) clamped.extHeapMB = MAX_EXT_RAM_MB;
#endif
    if (!clamped.addressing32Bit) clamped.extHeapMB = 0;

    if (extRamHighWater_ > 0 && !extRam_.empty()) {
        std::memset(extRam_.data(), 0, std::min<size_t>(extRamHighWater_, extRam_.size()));
        extRamHighWater_ = 0;
    }

    memProfile_ = clamped;
    extRamEnabled_ = clamped.addressing32Bit;
    extRamSize_ = clamped.extHeapMB * 1024u * 1024u;
    if (extRamEnabled_ && extRamSize_ > 0u) {
        if (extRam_.size() < extRamSize_) {
            extRam_.assign(extRamSize_, 0);
        }
        extRamPtr_ = extRam_.data();
    } else {
        extRamPtr_ = nullptr;
    }

    write32(lm::MemTop, totalLogicalRamBytes());
    resetAppHeap();
}

void Memory::initDefaultClut() {
    // Authentic Apple Macintosh II Standard 256-Color System Palette (clut ID 8):
    // Indices 0..214: 6x6x6 RGB color cube (0xFF down to 0x00, step 0x33), index 0 = white
    // Indices 215..254: 4 x 10-step ramps (Red, Green, Blue, Gray)
    // Index 255: pure black
    auto pack = [](uint8_t r, uint8_t g, uint8_t b) -> uint32_t {
        return detail::packRGBA(r, g, b);
    };

    static const uint8_t kCube[6] = {0xFF, 0xCC, 0x99, 0x66, 0x33, 0x00};
    int idx = 0;
    for (int r = 0; r < 6; ++r) {
        for (int g = 0; g < 6; ++g) {
            for (int b = 0; b < 6; ++b) {
                if (idx < 215) {
                    clutRGBA_[static_cast<size_t>(idx++)] = pack(kCube[r], kCube[g], kCube[b]);
                }
            }
        }
    }
    static const uint8_t kRamp[10] = {0xEE, 0xDD, 0xBB, 0xAA, 0x88, 0x77, 0x55, 0x44, 0x22, 0x11};
    for (int i = 0; i < 10; ++i) clutRGBA_[static_cast<size_t>(215 + i)] = pack(kRamp[i], 0, 0);
    for (int i = 0; i < 10; ++i) clutRGBA_[static_cast<size_t>(225 + i)] = pack(0, kRamp[i], 0);
    for (int i = 0; i < 10; ++i) clutRGBA_[static_cast<size_t>(235 + i)] = pack(0, 0, kRamp[i]);
    for (int i = 0; i < 10; ++i) clutRGBA_[static_cast<size_t>(245 + i)] = pack(kRamp[i], kRamp[i], kRamp[i]);
    clutRGBA_[255] = pack(0, 0, 0);
}

void Memory::setClutRGBA(const uint32_t rgba[256]) {
    if (!rgba) return;
    std::memcpy(clutRGBA_.data(), rgba, 256 * sizeof(uint32_t));
    vramDirty_ = true;
}

void Memory::setClutEntry(uint8_t idx, uint8_t r, uint8_t g, uint8_t b) {
    uint32_t packed = detail::packRGBA(r, g, b);
    if (clutRGBA_[idx] != packed) {
        clutRGBA_[idx] = packed;
        vramDirty_ = true;
    }
}

void Memory::resetAppHeap() {
    std::memset(masterPtrUsed_.data(), 0, MASTER_PTR_COUNT);
    std::memset(masterPtrFlags_.data(), 0, MASTER_PTR_COUNT);
    std::memset(masterPtrReqSize_.data(), 0, MASTER_PTR_COUNT * sizeof(uint32_t));
    nextMasterPtr_ = 0;
    zeroBytes(MASTER_PTR_BASE, MASTER_PTR_COUNT * 4);

    if (extRamHighWater_ > 0 && !extRam_.empty()) {
        std::memset(extRam_.data(), 0, std::min<size_t>(extRamHighWater_, extRam_.size()));
        extRamHighWater_ = 0;
    }

    blocks_.clear();
    blocks_.reserve(1024);

    // Pool 1: Classic 3.375 MB heap [HEAP_BASE .. HEAP_END]
    HeapBlock pool1;
    pool1.addr = HEAP_BASE;
    pool1.size = HEAP_END - HEAP_BASE;
    pool1.requestedSize = 0;
    pool1.free = true;
    blocks_.push_back(pool1);

    // Pool 2: Extended Mac II 3.81 MB heap [HEAP2_BASE .. HEAP2_END]
    HeapBlock pool2;
    pool2.addr = HEAP2_BASE;
    pool2.size = HEAP2_END - HEAP2_BASE;
    pool2.requestedSize = 0;
    pool2.free = true;
    blocks_.push_back(pool2);

    totalHeapBytes_ = BASE_HEAP_BYTES;

    // Pool 3: Contiguous 32-bit clean extended heap [EXT_RAM_BASE .. EXT_RAM_BASE + extRamSize_)
    if (extRamEnabled_ && extRamPtr_ && extRamSize_ > 0u) {
        HeapBlock pool3;
        pool3.addr = EXT_RAM_BASE;
        pool3.size = extRamSize_;
        pool3.requestedSize = 0;
        pool3.free = true;
        blocks_.push_back(pool3);
        totalHeapBytes_ += extRamSize_;
    }

    freeMemBytes_ = totalHeapBytes_;
    setMemErr(0);
}

void Memory::initSyntheticRom() {
    // Clean-room synthetic ROM stub stored contiguously at ram_[ROM_BASE..ROM_BASE+ROM_SIZE-1].
    // Zero bytes of proprietary Apple code; read-only via write* checks (addr < RAM_SIZE).
    uint8_t* rom = ramPtr_ + ROM_BASE;
    auto put16 = [rom](uint32_t off, uint16_t v) {
        rom[off]     = static_cast<uint8_t>((v >> 8) & 0xFF);
        rom[off + 1] = static_cast<uint8_t>(v & 0xFF);
    };
    auto put32 = [&put16](uint32_t off, uint32_t v) {
        put16(off, static_cast<uint16_t>((v >> 16) & 0xFFFF));
        put16(off + 2, static_cast<uint16_t>(v & 0xFFFF));
    };

    put32(0x00, 0x434D4143); // "CMAC" clean-room checksum marker
    put32(0x04, ROM_BASE + 0x2A);
    put16(0x08, 0x0075);     // Mac Plus / Mac II ROM version class
    put16(0x2A, 0x4E75);     // RTS at entry point
    const char* banner = "ClassicMac HLE Clean-Room ROM v1.0 (No Proprietary ROM Required)";
    std::memcpy(rom + 0x100, banner, std::strlen(banner));

    // Synthetic A-line trap trampoline table at ROM_BASE + 0x10000..0x13FFF:
    // Each trap 0xA000..0xAFFF gets a 4-byte [0xAxxx, RTS] stub so apps calling
    // _GetTrapAddress / _NGetTrapAddress and JSR (A0) execute cleanly!
    for (uint32_t t = 0; t < 0x1000u; ++t) {
        uint32_t off = 0x10000u + t * 4u;
        put16(off + 0, static_cast<uint16_t>(0xA000u | t));
        put16(off + 2, 0x4E75u); // RTS
    }
    // Sentinel RTE right after trampoline table so classic 68k apps (e.g. Shanghai)
    // scanning forward from _GetTrapAddress() for 0x4E73 terminate cleanly inside ROM!
    put16(0x14000u, 0x4E73u); // RTE
    // _Unimplemented sentinel at ROM_BASE + 0x1FFFC: RTS
    put16(0x1FFFCu, 0x4E75u);
}

void Memory::initLowMemory() {
    write32(lm::MemTop, RAM_SIZE);
    write32(lm::TheZone, HEAP_BASE);
    write32(lm::ApplZone, HEAP_BASE);
    write32(lm::ROMBase, ROM_BASE);
    write32(lm::RAMBase, 0x00000000);
    write16(lm::ROM85, 0x7FFF); // Indicates 128K+ ROM / modern Toolbox
    write32(lm::ScrnBase, activeScreenBase_);
    write16(lm::ScrHRes, 72);
    write16(lm::ScrVRes, 72);
    write16(lm::ScreenRow, static_cast<uint16_t>(activeScreenRowBytes_));
    write32(lm::CurrentA5, A5_DEFAULT);
    write32(lm::CurStackBase, STACK_TOP);
    write16(lm::MBarHeight, 20);
    write32(lm::RndSeed, 0x12345678);
    write8(lm::MBState, 0x80); // Bit 7 = 1 means mouse button is UP on Classic Mac
    writePString(lm::CurApName, "Finder", 31);

    // Classic 50% gray desktop pattern (0xAA, 0x55 alternating)
    for (int i = 0; i < 8; ++i) {
        write8(lm::DeskPattern + i, (i & 1) ? 0x55 : 0xAA);
    }

    // Mac epoch is Jan 1, 1904 (2082844800 seconds before Unix epoch 1970)
    uint32_t macTime = static_cast<uint32_t>(std::time(nullptr)) + 2082844800u;
    write32(lm::Time, macTime);
}

void Memory::setScreenMode(bool hiRes) {
    screenDepth_          = 1;
    screenWidth_          = hiRes ? HIRES_SCREEN_WIDTH  : SCREEN_WIDTH;
    screenHeight_         = hiRes ? HIRES_SCREEN_HEIGHT : SCREEN_HEIGHT;
    screenRowBytes_       = screenWidth_ / 8;
    screenBase_           = hiRes ? HIRES_SCREEN_BASE   : SCREEN_BASE;
    useExtMonoFB_         = false;
    activeScreenBase_     = screenBase_;
    activeScreenRowBytes_ = static_cast<int>(screenRowBytes_);
    write32(lm::ScrnBase, activeScreenBase_);
    write16(lm::ScreenRow, static_cast<uint16_t>(activeScreenRowBytes_));
    displayDirty_ = true;
}

void Memory::setDisplayMode(int width, int height, int depth) {
    uint32_t w = static_cast<uint32_t>(std::clamp(width, 64, static_cast<int>(MAX_DISPLAY_WIDTH)));
    uint32_t h = static_cast<uint32_t>(std::clamp(height, 64, static_cast<int>(MAX_DISPLAY_HEIGHT)));
    int d = (depth == 8 || depth == 24 || depth == 32) ? depth : 1;

    screenWidth_  = w;
    screenHeight_ = h;
    screenDepth_  = d;
    screenRowBytes_ = (w + 7u) / 8u;

    // Keep classic 512x342 at authentic SCREEN_BASE; larger resolutions start at HIRES_SCREEN_BASE
    // and automatically spill 1-bit backing to host-side extMonoFB_ so HEAP2_BASE (0x420000) is NEVER touched!
    screenBase_ = (w <= SCREEN_WIDTH && h <= SCREEN_HEIGHT) ? SCREEN_BASE : HIRES_SCREEN_BASE;
    const uint32_t monoBytes = screenRowBytes_ * screenHeight_;
    if (screenBase_ + monoBytes > MONO_RAM_SAFE_LIMIT) {
        useExtMonoFB_ = true;
        if (extMonoFB_.size() != monoBytes) {
            extMonoFB_.assign(monoBytes, 0);
        } else {
            std::memset(extMonoFB_.data(), 0, monoBytes);
        }
    } else {
        useExtMonoFB_ = false;
    }

    if (d == 8) {
        // 8-bit indexed color mode backed by VRAM at COLOR_VRAM_BASE (dynamically expanded for widescreen!)
        activeScreenBase_     = COLOR_VRAM_BASE;
        activeScreenRowBytes_ = static_cast<int>((w + 1u) & ~1u); // even rowBytes (640 for 640x480)
        size_t needVram = std::max<size_t>(COLOR_VRAM_SIZE,
                                           static_cast<size_t>(activeScreenRowBytes_) * h);
        if (vram_.size() < needVram) {
            vram_.assign(needVram, 0);
            vramPtr_ = vram_.data();
        }
        vramDirty_ = true;
    } else {
        activeScreenBase_     = screenBase_;
        activeScreenRowBytes_ = static_cast<int>(screenRowBytes_);
    }

    write32(lm::ScrnBase, activeScreenBase_);
    write16(lm::ScreenRow, static_cast<uint16_t>(activeScreenRowBytes_));
    displayDirty_ = true;
}

uint8_t Memory::read8Slow(uint32_t addr) const {
    const uint32_t vramSz = vramMappedSize();
    if (addr >= COLOR_VRAM_BASE && addr < COLOR_VRAM_BASE + vramSz) {
        return vramPtr_[addr - COLOR_VRAM_BASE];
    }
    return 0;
}

uint16_t Memory::read16Slow(uint32_t addr) const {
    const uint32_t vramSz = vramMappedSize();
    if (addr >= COLOR_VRAM_BASE && addr <= COLOR_VRAM_BASE + vramSz - 2u) {
        uint16_t v;
        std::memcpy(&v, vramPtr_ + (addr - COLOR_VRAM_BASE), 2);
        return detail::be16(v);
    }
    return (static_cast<uint16_t>(read8(addr)) << 8) |
            static_cast<uint16_t>(read8(addr + 1u));
}

uint32_t Memory::read32Slow(uint32_t addr) const {
    const uint32_t vramSz = vramMappedSize();
    if (addr >= COLOR_VRAM_BASE && addr <= COLOR_VRAM_BASE + vramSz - 4u) {
        uint32_t v;
        std::memcpy(&v, vramPtr_ + (addr - COLOR_VRAM_BASE), 4);
        return detail::be32(v);
    }
    return (static_cast<uint32_t>(read16(addr)) << 16) |
            static_cast<uint32_t>(read16(addr + 2u));
}

void Memory::write8Slow(uint32_t addr, uint8_t val) {
    const uint32_t vramSz = vramMappedSize();
    if (addr >= COLOR_VRAM_BASE && addr < COLOR_VRAM_BASE + vramSz) {
        vramPtr_[addr - COLOR_VRAM_BASE] = val;
        vramDirty_ = true;
    }
}

void Memory::write16Slow(uint32_t addr, uint16_t val) {
    const uint32_t vramSz = vramMappedSize();
    if (addr >= COLOR_VRAM_BASE && addr <= COLOR_VRAM_BASE + vramSz - 2u) {
        uint16_t be = detail::be16(val);
        std::memcpy(vramPtr_ + (addr - COLOR_VRAM_BASE), &be, 2);
        vramDirty_ = true;
        return;
    }
    write8(addr, static_cast<uint8_t>((val >> 8) & 0xFF));
    write8(addr + 1u, static_cast<uint8_t>(val & 0xFF));
}

void Memory::write32Slow(uint32_t addr, uint32_t val) {
    const uint32_t vramSz = vramMappedSize();
    if (addr >= COLOR_VRAM_BASE && addr <= COLOR_VRAM_BASE + vramSz - 4u) {
        uint32_t be = detail::be32(val);
        std::memcpy(vramPtr_ + (addr - COLOR_VRAM_BASE), &be, 4);
        vramDirty_ = true;
        return;
    }
    write16(addr, static_cast<uint16_t>((val >> 16) & 0xFFFF));
    write16(addr + 2u, static_cast<uint16_t>(val & 0xFFFF));
}

uint8_t* Memory::rawWritableSlice(uint32_t addr, uint32_t len) {
    addr = maskAddr(addr);
    if (addr <= RAM_SIZE && len <= RAM_SIZE - addr) {
        return ramPtr_ + addr;
    }
    if (extRamPtr_ && addr >= EXT_RAM_BASE && addr - EXT_RAM_BASE <= extRamSize_ &&
        len <= extRamSize_ - (addr - EXT_RAM_BASE)) {
        return extRamPtr_ + (addr - EXT_RAM_BASE);
    }
    const uint32_t vramSz = vramMappedSize();
    if (addr >= COLOR_VRAM_BASE && addr <= COLOR_VRAM_BASE + vramSz &&
        len <= (COLOR_VRAM_BASE + vramSz) - addr) {
        vramDirty_ = true;
        return vramPtr_ + (addr - COLOR_VRAM_BASE);
    }
    return nullptr;
}

const uint8_t* Memory::rawReadableSlice(uint32_t addr, uint32_t len) const {
    addr = maskAddr(addr);
    if (addr <= RAM_SIZE + ROM_SIZE && len <= (RAM_SIZE + ROM_SIZE) - addr) {
        return ramPtr_ + addr;
    }
    if (extRamPtr_ && addr >= EXT_RAM_BASE && addr - EXT_RAM_BASE <= extRamSize_ &&
        len <= extRamSize_ - (addr - EXT_RAM_BASE)) {
        return extRamPtr_ + (addr - EXT_RAM_BASE);
    }
    const uint32_t vramSz = vramMappedSize();
    if (addr >= COLOR_VRAM_BASE && addr <= COLOR_VRAM_BASE + vramSz &&
        len <= (COLOR_VRAM_BASE + vramSz) - addr) {
        return vramPtr_ + (addr - COLOR_VRAM_BASE);
    }
    return nullptr;
}

void Memory::readBytes(uint32_t addr, void* dst, uint32_t len) const {
    if (len == 0) return;
    if (const uint8_t* p = rawReadableSlice(addr, len)) {
        std::memcpy(dst, p, len);
        return;
    }
    uint8_t* out = static_cast<uint8_t*>(dst);
    for (uint32_t i = 0; i < len; ++i) {
        out[i] = read8(addr + i);
    }
}

void Memory::writeBytes(uint32_t addr, const void* src, uint32_t len) {
    if (len == 0) return;
    if (uint8_t* p = rawWritableSlice(addr, len)) {
        std::memcpy(p, src, len);
        return;
    }
    const uint8_t* in = static_cast<const uint8_t*>(src);
    for (uint32_t i = 0; i < len; ++i) {
        write8(addr + i, in[i]);
    }
}

void Memory::zeroBytes(uint32_t addr, uint32_t len) {
    if (len == 0) return;
    if (uint8_t* p = rawWritableSlice(addr, len)) {
        std::memset(p, 0, len);
        return;
    }
    for (uint32_t i = 0; i < len; ++i) {
        write8(addr + i, 0);
    }
}

std::vector<Memory::QuickJump> Memory::quickJumpTargets(uint32_t m68kA7, uint32_t m68kA5, uint32_t ppcR1) const {
    auto zone = [&](uint32_t global, uint32_t fallback) {
        uint32_t z = maskAddr(read32(global));
        return (z >= HEAP_BASE && z < RAM_SIZE) ? z : fallback;
    };
    auto clampRam = [&](uint32_t a) {
        a = maskAddr(a);
        if (a < RAM_SIZE) return a;
        if (extRamPtr_ && a >= EXT_RAM_BASE && a - EXT_RAM_BASE < extRamSize_) return a;
        return 0u;
    };
    return {
        {"LowMem $0000", 0x000000u,                          "Low-memory globals ($0000-$0FFF)"},
        {"SysHeap",      zone(lm::SysZone, HEAP_BASE),       "System heap zone (SysZone $02A6)"},
        {"AppHeap",      zone(lm::ApplZone, HEAP2_BASE),     "Application heap zone (ApplZone $02AA)"},
        {"Framebuffer",  activeScreenBase_,                  "Active screen framebuffer (ScrnBase)"},
        {"VRAM",         COLOR_VRAM_BASE,                    "8-bit Color VRAM"},
        {"68k A7",       clampRam(m68kA7),                   "68k stack pointer"},
        {"68k A5",       clampRam(m68kA5),                   "68k A5 world (application globals)"},
        {"PPC r1",       clampRam(ppcR1),                    "PowerPC stack pointer (r1)"},
    };
}

std::string Memory::readPString(uint32_t addr) const {
    addr = maskAddr(addr);
    if (addr == 0) return {};
    uint8_t len = read8(addr);
    if (len == 0) return {};
    std::string s(len, '\0');
    readBytes(addr + 1u, &s[0], len);
    return s;
}

void Memory::writePString(uint32_t addr, const std::string& s, size_t maxLen) {
    addr = maskAddr(addr);
    if (addr == 0) return;
    size_t len = std::min(s.size(), std::min<size_t>(maxLen, 255));
    write8(addr, static_cast<uint8_t>(len));
    if (len > 0) {
        writeBytes(addr + 1u, s.data(), static_cast<uint32_t>(len));
    }
}

MacRect Memory::readRect(uint32_t addr) const {
    MacRect r;
    r.top    = static_cast<int16_t>(read16(addr + 0));
    r.left   = static_cast<int16_t>(read16(addr + 2));
    r.bottom = static_cast<int16_t>(read16(addr + 4));
    r.right  = static_cast<int16_t>(read16(addr + 6));
    return r;
}

void Memory::writeRect(uint32_t addr, const MacRect& r) {
    write16(addr + 0, static_cast<uint16_t>(r.top));
    write16(addr + 2, static_cast<uint16_t>(r.left));
    write16(addr + 4, static_cast<uint16_t>(r.bottom));
    write16(addr + 6, static_cast<uint16_t>(r.right));
}

MacPoint Memory::readPoint(uint32_t addr) const {
    MacPoint p;
    p.v = static_cast<int16_t>(read16(addr + 0));
    p.h = static_cast<int16_t>(read16(addr + 2));
    return p;
}

void Memory::writePoint(uint32_t addr, const MacPoint& p) {
    write16(addr + 0, static_cast<uint16_t>(p.v));
    write16(addr + 2, static_cast<uint16_t>(p.h));
}

// =========================================================================
// Macintosh Memory Manager (O(1) handle lookup, O(log N) block lookup,
// real heap compaction & purging across Pool 1 + Pool 2)
// =========================================================================

size_t Memory::findBlockIndex(uint32_t addr) const {
    auto it = std::lower_bound(blocks_.begin(), blocks_.end(), addr,
                               [](const HeapBlock& b, uint32_t a) { return b.addr < a; });
    if (it != blocks_.end() && it->addr == addr) {
        return static_cast<size_t>(it - blocks_.begin());
    }
    return blocks_.size();
}

uint32_t Memory::allocMasterPtr() {
    for (uint32_t step = 0; step < MASTER_PTR_COUNT; ++step) {
        uint32_t i = (nextMasterPtr_ + step) & (MASTER_PTR_COUNT - 1u);
        if (!masterPtrUsed_[i]) {
            masterPtrUsed_[i] = 1;
            masterPtrFlags_[i] = 0;
            masterPtrReqSize_[i] = 0;
            nextMasterPtr_ = (i + 1u) & (MASTER_PTR_COUNT - 1u);
            uint32_t mp = MASTER_PTR_BASE + i * 4u;
            write32(mp, 0);
            return mp;
        }
    }
    return 0;
}

void Memory::freeMasterPtr(uint32_t mpAddr) {
    mpAddr = maskAddr(mpAddr);
    if (mpAddr >= MASTER_PTR_BASE && mpAddr < MASTER_PTR_BASE + MASTER_PTR_COUNT * 4u) {
        uint32_t idx = (mpAddr - MASTER_PTR_BASE) >> 2;
        masterPtrUsed_[idx] = 0;
        masterPtrFlags_[idx] = 0;
        masterPtrReqSize_[idx] = 0;
        write32(mpAddr, 0);
    }
}

uint32_t Memory::allocBlockNoCompact(uint32_t size, uint32_t handleAddr, bool clear) {
    uint32_t aligned = (size == 0) ? 4u : ((size + 3u) & ~3u);
    if (memProfile_.heapCapBytes > 0u) {
        uint32_t curUsed = usedMem();
        if (aligned > memProfile_.heapCapBytes || curUsed > memProfile_.heapCapBytes - aligned) {
            return 0;
        }
    }
    for (size_t i = 0; i < blocks_.size(); ++i) {
        if (blocks_[i].free && blocks_[i].size >= aligned) {
            uint32_t addr = blocks_[i].addr;
            uint32_t rem = blocks_[i].size - aligned;
            blocks_[i].size = aligned;
            blocks_[i].requestedSize = size;
            blocks_[i].free = false;
            blocks_[i].handleAddr = handleAddr;
            blocks_[i].flags = 0;
            if (rem > 0) {
                HeapBlock tail;
                tail.addr = addr + aligned;
                tail.size = rem;
                tail.free = true;
                blocks_.insert(blocks_.begin() + static_cast<ptrdiff_t>(i + 1), tail);
            }
            freeMemBytes_ -= aligned;
            if (addr >= EXT_RAM_BASE) {
                uint32_t endOff = (addr - EXT_RAM_BASE) + aligned;
                if (endOff > extRamHighWater_) extRamHighWater_ = endOff;
            }
            if (handleAddr >= MASTER_PTR_BASE && handleAddr < MASTER_PTR_BASE + MASTER_PTR_COUNT * 4u) {
                masterPtrReqSize_[(handleAddr - MASTER_PTR_BASE) >> 2] = size;
            }
            if (clear && aligned > 0) {
                zeroBytes(addr, aligned);
            }
            setMemErr(0);
            return addr;
        }
    }
    return 0;
}

uint32_t Memory::allocBlock(uint32_t size, uint32_t handleAddr, bool clear) {
    uint32_t addr = allocBlockNoCompact(size, handleAddr, clear);
    if (addr) return addr;

    uint32_t aligned = (size == 0) ? 4u : ((size + 3u) & ~3u);
    if (compactMem(aligned) >= aligned) {
        addr = allocBlockNoCompact(size, handleAddr, clear);
        if (addr) return addr;
    }
    if (purgeMem(aligned) >= aligned) {
        addr = allocBlockNoCompact(size, handleAddr, clear);
        if (addr) return addr;
    }
    setMemErr(-108); // memFullErr
    return 0;
}

void Memory::coalesceAround(size_t idx) {
    if (idx >= blocks_.size() || !blocks_[idx].free) return;
    // Merge with next block ONLY if physically adjacent (same heap pool)
    if (idx + 1 < blocks_.size() && blocks_[idx + 1].free &&
        blocks_[idx].addr + blocks_[idx].size == blocks_[idx + 1].addr) {
        blocks_[idx].size += blocks_[idx + 1].size;
        blocks_.erase(blocks_.begin() + static_cast<ptrdiff_t>(idx + 1));
    }
    // Merge with previous block ONLY if physically adjacent (same heap pool)
    if (idx > 0 && blocks_[idx - 1].free &&
        blocks_[idx - 1].addr + blocks_[idx - 1].size == blocks_[idx].addr) {
        blocks_[idx - 1].size += blocks_[idx].size;
        blocks_.erase(blocks_.begin() + static_cast<ptrdiff_t>(idx));
    }
}

void Memory::freeBlockByAddr(uint32_t addr) {
    addr = maskAddr(addr);
    size_t idx = findBlockIndex(addr);
    if (idx < blocks_.size() && !blocks_[idx].free) {
        uint32_t h = blocks_[idx].handleAddr;
        if (h >= MASTER_PTR_BASE && h < MASTER_PTR_BASE + MASTER_PTR_COUNT * 4u) {
            masterPtrReqSize_[(h - MASTER_PTR_BASE) >> 2] = 0;
        }
        freeMemBytes_ += blocks_[idx].size;
        blocks_[idx].free = true;
        blocks_[idx].requestedSize = 0;
        blocks_[idx].handleAddr = 0;
        blocks_[idx].flags = 0;
        coalesceAround(idx);
        setMemErr(0);
        return;
    }
    setMemErr(-111); // memWZErr
}

uint32_t Memory::compactMem(uint32_t cbNeeded) {
    // Slide unlocked relocatable Handle blocks downward into contiguous free gaps within each pool.
    for (size_t i = 0; i + 1 < blocks_.size(); ) {
        if (blocks_[i].free && !blocks_[i + 1].free &&
            blocks_[i].addr + blocks_[i].size == blocks_[i + 1].addr) {
            uint32_t h = blocks_[i + 1].handleAddr;
            bool relocatable = (h >= MASTER_PTR_BASE && h < MASTER_PTR_BASE + MASTER_PTR_COUNT * 4u) &&
                               ((masterPtrFlags_[(h - MASTER_PTR_BASE) >> 2] & 0x80u) == 0);
            if (relocatable) {
                uint32_t newAddr = blocks_[i].addr;
                uint32_t oldAddr = blocks_[i + 1].addr;
                uint32_t blkSize = blocks_[i + 1].size;
                uint32_t freeSize = blocks_[i].size;
                blockMove(oldAddr, newAddr, blkSize);

                HeapBlock moved = blocks_[i + 1];
                moved.addr = newAddr;
                HeapBlock gap;
                gap.addr = newAddr + blkSize;
                gap.size = freeSize;
                gap.free = true;

                blocks_[i] = moved;
                blocks_[i + 1] = gap;
                write32(h, maskAddr(newAddr));
                coalesceAround(i + 1);
                ++i;
                if (cbNeeded != 0xFFFFFFFFu && blocks_[i].free && blocks_[i].size >= cbNeeded) {
                    return maxBlock();
                }
                continue;
            }
        }
        ++i;
    }
    return maxBlock();
}

uint32_t Memory::purgeMem(uint32_t cbNeeded) {
    // Discard unlocked purgeable handles (bit 6 set, bit 7 clear) until maxBlock >= cbNeeded.
    for (size_t i = 0; i < blocks_.size(); ) {
        if (!blocks_[i].free && blocks_[i].handleAddr != 0) {
            uint32_t h = blocks_[i].handleAddr;
            if (h >= MASTER_PTR_BASE && h < MASTER_PTR_BASE + MASTER_PTR_COUNT * 4u) {
                uint8_t fl = masterPtrFlags_[(h - MASTER_PTR_BASE) >> 2];
                if ((fl & 0x40u) != 0 && (fl & 0x80u) == 0) {
                    write32(h, 0);
                    masterPtrReqSize_[(h - MASTER_PTR_BASE) >> 2] = 0;
                    freeMemBytes_ += blocks_[i].size;
                    blocks_[i].free = true;
                    blocks_[i].requestedSize = 0;
                    blocks_[i].handleAddr = 0;
                    blocks_[i].flags = 0;
                    coalesceAround(i);
                    continue;
                }
            }
        }
        ++i;
    }
    return compactMem(cbNeeded);
}

uint32_t Memory::newPtr(uint32_t size, bool clear) {
    return allocBlock(size, 0, clear);
}

void Memory::disposePtr(uint32_t ptr) {
    if (maskAddr(ptr) == 0) return;
    freeBlockByAddr(ptr);
}

uint32_t Memory::getPtrSize(uint32_t ptr) const {
    ptr = maskAddr(ptr);
    size_t idx = findBlockIndex(ptr);
    if (idx < blocks_.size() && !blocks_[idx].free) {
        return blocks_[idx].requestedSize;
    }
    return 0;
}

bool Memory::setPtrSize(uint32_t ptr, uint32_t newSize) {
    ptr = maskAddr(ptr);
    size_t idx = findBlockIndex(ptr);
    if (idx >= blocks_.size() || blocks_[idx].free) {
        setMemErr(-111); // memWZErr
        return false;
    }
    uint32_t alignedNew = (newSize == 0) ? 4u : ((newSize + 3u) & ~3u);
    uint32_t curSize = blocks_[idx].size;
    if (alignedNew <= curSize) {
        uint32_t rem = curSize - alignedNew;
        blocks_[idx].requestedSize = newSize;
        if (rem >= 16u) {
            blocks_[idx].size = alignedNew;
            HeapBlock tail;
            tail.addr = blocks_[idx].addr + alignedNew;
            tail.size = rem;
            tail.free = true;
            blocks_.insert(blocks_.begin() + static_cast<ptrdiff_t>(idx + 1), tail);
            freeMemBytes_ += rem;
            coalesceAround(idx + 1);
        }
        setMemErr(0);
        return true;
    }
    // Check if an adjacent free block immediately follows in the same pool
    uint32_t need = alignedNew - curSize;
    if (memProfile_.heapCapBytes > 0u && (usedMem() + need) > memProfile_.heapCapBytes) {
        setMemErr(-108);
        return false;
    }
    if (idx + 1 < blocks_.size() && blocks_[idx + 1].free &&
        blocks_[idx].addr + curSize == blocks_[idx + 1].addr &&
        blocks_[idx + 1].size >= need) {
        blocks_[idx].size = alignedNew;
        blocks_[idx].requestedSize = newSize;
        freeMemBytes_ -= need;
        if (blocks_[idx].addr >= EXT_RAM_BASE) {
            uint32_t endOff = (blocks_[idx].addr - EXT_RAM_BASE) + alignedNew;
            if (endOff > extRamHighWater_) extRamHighWater_ = endOff;
        }
        if (blocks_[idx + 1].size == need) {
            blocks_.erase(blocks_.begin() + static_cast<ptrdiff_t>(idx + 1));
        } else {
            blocks_[idx + 1].addr += need;
            blocks_[idx + 1].size -= need;
        }
        setMemErr(0);
        return true;
    }
    setMemErr(-108); // memFullErr
    return false;
}

uint32_t Memory::newHandle(uint32_t size, bool clear) {
    uint32_t mp = allocMasterPtr();
    if (!mp) {
        setMemErr(-108);
        return 0;
    }
    uint32_t dataAddr = allocBlock(size, mp, clear);
    if (!dataAddr) {
        freeMasterPtr(mp);
        return 0;
    }
    write32(mp, dataAddr);
    return mp;
}

uint32_t Memory::newEmptyHandle() {
    uint32_t mp = allocMasterPtr();
    if (!mp) {
        setMemErr(-108);
        return 0;
    }
    write32(mp, 0);
    setMemErr(0);
    return mp;
}

void Memory::disposeHandle(uint32_t handle) {
    handle = maskAddr(handle);
    if (handle == 0) return;
    uint32_t dataAddr = maskAddr(read32(handle));
    if (dataAddr != 0) {
        freeBlockByAddr(dataAddr);
    }
    freeMasterPtr(handle);
}

uint32_t Memory::derefHandle(uint32_t handle) const {
    handle = maskAddr(handle);
    if (handle == 0) return 0;
    return maskAddr(read32(handle));
}

uint32_t Memory::getHandleSize(uint32_t handle) const {
    handle = maskAddr(handle);
    if (handle == 0) return 0;
    if (handle >= MASTER_PTR_BASE && handle < MASTER_PTR_BASE + MASTER_PTR_COUNT * 4u) {
        uint32_t idx = (handle - MASTER_PTR_BASE) >> 2;
        if (masterPtrUsed_[idx]) {
            uint32_t dataAddr = maskAddr(read32(handle));
            return dataAddr ? masterPtrReqSize_[idx] : 0u;
        }
    }
    uint32_t dataAddr = derefHandle(handle);
    if (!dataAddr) return 0;
    size_t idx = findBlockIndex(dataAddr);
    if (idx < blocks_.size() && !blocks_[idx].free) {
        return blocks_[idx].requestedSize;
    }
    return 0;
}

bool Memory::setHandleSize(uint32_t handle, uint32_t newSize) {
    handle = maskAddr(handle);
    if (handle == 0) return false;
    uint32_t oldAddr = derefHandle(handle);
    uint32_t oldReqSize = getHandleSize(handle);
    if (oldAddr == 0) {
        uint32_t dataAddr = allocBlock(newSize, handle, true);
        if (!dataAddr) return false;
        write32(handle, dataAddr);
        return true;
    }
    uint32_t alignedNew = (newSize == 0) ? 4u : ((newSize + 3u) & ~3u);
    size_t idx = findBlockIndex(oldAddr);
    if (idx < blocks_.size() && !blocks_[idx].free) {
        if (alignedNew <= blocks_[idx].size) {
            blocks_[idx].requestedSize = newSize;
            if (handle >= MASTER_PTR_BASE && handle < MASTER_PTR_BASE + MASTER_PTR_COUNT * 4u) {
                masterPtrReqSize_[(handle - MASTER_PTR_BASE) >> 2] = newSize;
            }
            setMemErr(0);
            return true;
        }
        // Try growing in place into an immediately following free block
        uint32_t need = alignedNew - blocks_[idx].size;
        if (memProfile_.heapCapBytes > 0u && (usedMem() + need) > memProfile_.heapCapBytes) {
            setMemErr(-108);
            return false;
        }
        if (idx + 1 < blocks_.size() && blocks_[idx + 1].free &&
            blocks_[idx].addr + blocks_[idx].size == blocks_[idx + 1].addr &&
            blocks_[idx + 1].size >= need) {
            zeroBytes(blocks_[idx].addr + blocks_[idx].size, need);
            blocks_[idx].size = alignedNew;
            blocks_[idx].requestedSize = newSize;
            freeMemBytes_ -= need;
            if (blocks_[idx].addr >= EXT_RAM_BASE) {
                uint32_t endOff = (blocks_[idx].addr - EXT_RAM_BASE) + alignedNew;
                if (endOff > extRamHighWater_) extRamHighWater_ = endOff;
            }
            if (blocks_[idx + 1].size == need) {
                blocks_.erase(blocks_.begin() + static_cast<ptrdiff_t>(idx + 1));
            } else {
                blocks_[idx + 1].addr += need;
                blocks_[idx + 1].size -= need;
            }
            if (handle >= MASTER_PTR_BASE && handle < MASTER_PTR_BASE + MASTER_PTR_COUNT * 4u) {
                masterPtrReqSize_[(handle - MASTER_PTR_BASE) >> 2] = newSize;
            }
            setMemErr(0);
            return true;
        }
    }
    uint32_t newAddr = allocBlock(newSize, handle, true);
    if (!newAddr) return false;
    // Re-read oldAddr in case allocBlock triggered compaction!
    oldAddr = derefHandle(handle);
    uint32_t copyLen = std::min(oldReqSize, newSize);
    if (oldAddr && copyLen > 0) {
        blockMove(oldAddr, newAddr, copyLen);
    }
    if (oldAddr) {
        // Temporarily clear handleAddr on old block before freeing so masterPtrReqSize_ stays newSize
        size_t oidx = findBlockIndex(oldAddr);
        if (oidx < blocks_.size() && !blocks_[oidx].free) {
            blocks_[oidx].handleAddr = 0;
        }
        freeBlockByAddr(oldAddr);
    }
    write32(handle, maskAddr(newAddr));
    if (handle >= MASTER_PTR_BASE && handle < MASTER_PTR_BASE + MASTER_PTR_COUNT * 4u) {
        masterPtrReqSize_[(handle - MASTER_PTR_BASE) >> 2] = newSize;
    }
    return true;
}

void Memory::hLock(uint32_t handle) {
    handle = maskAddr(handle);
    if (handle >= MASTER_PTR_BASE && handle < MASTER_PTR_BASE + MASTER_PTR_COUNT * 4u) {
        uint32_t idx = (handle - MASTER_PTR_BASE) >> 2;
        masterPtrFlags_[idx] |= 0x80u;
    }
    setMemErr(0);
}

void Memory::hUnlock(uint32_t handle) {
    handle = maskAddr(handle);
    if (handle >= MASTER_PTR_BASE && handle < MASTER_PTR_BASE + MASTER_PTR_COUNT * 4u) {
        uint32_t idx = (handle - MASTER_PTR_BASE) >> 2;
        masterPtrFlags_[idx] &= static_cast<uint8_t>(~0x80u);
    }
    setMemErr(0);
}

void Memory::hPurge(uint32_t handle) {
    handle = maskAddr(handle);
    if (handle >= MASTER_PTR_BASE && handle < MASTER_PTR_BASE + MASTER_PTR_COUNT * 4u) {
        uint32_t idx = (handle - MASTER_PTR_BASE) >> 2;
        masterPtrFlags_[idx] |= 0x40u;
    }
    setMemErr(0);
}

void Memory::hNoPurge(uint32_t handle) {
    handle = maskAddr(handle);
    if (handle >= MASTER_PTR_BASE && handle < MASTER_PTR_BASE + MASTER_PTR_COUNT * 4u) {
        uint32_t idx = (handle - MASTER_PTR_BASE) >> 2;
        masterPtrFlags_[idx] &= static_cast<uint8_t>(~0x40u);
    }
    setMemErr(0);
}

void Memory::emptyHandle(uint32_t handle) {
    handle = maskAddr(handle);
    if (handle == 0) return;
    if (handle >= MASTER_PTR_BASE && handle < MASTER_PTR_BASE + MASTER_PTR_COUNT * 4u) {
        uint32_t idx = (handle - MASTER_PTR_BASE) >> 2;
        if ((masterPtrFlags_[idx] & 0x80u) != 0) {
            setMemErr(-112); // memPurErr (cannot empty locked handle)
            return;
        }
    }
    uint32_t dataAddr = maskAddr(read32(handle));
    if (dataAddr != 0) {
        freeBlockByAddr(dataAddr);
        write32(handle, 0);
    }
    setMemErr(0);
}

void Memory::moveHHi(uint32_t handle) {
    handle = maskAddr(handle);
    if (handle < MASTER_PTR_BASE || handle >= MASTER_PTR_BASE + MASTER_PTR_COUNT * 4u) {
        setMemErr(0);
        return;
    }
    uint32_t mpIdx = (handle - MASTER_PTR_BASE) >> 2;
    if ((masterPtrFlags_[mpIdx] & 0x80u) != 0) {
        setMemErr(0); // Locked handle cannot move
        return;
    }
    uint32_t oldAddr = maskAddr(read32(handle));
    if (!oldAddr) { setMemErr(0); return; }

    size_t oldIdx = findBlockIndex(oldAddr);
    if (oldIdx >= blocks_.size() || blocks_[oldIdx].free) { setMemErr(0); return; }

    uint32_t blkSize = blocks_[oldIdx].size;
    uint32_t reqSize = blocks_[oldIdx].requestedSize;
    // Search from highest address downward for a free block that can hold blkSize
    for (size_t i = blocks_.size(); i > 0; --i) {
        size_t fi = i - 1;
        if (blocks_[fi].free && blocks_[fi].size >= blkSize && blocks_[fi].addr > oldAddr) {
            uint32_t rem = blocks_[fi].size - blkSize;
            uint32_t newAddr = blocks_[fi].addr + rem; // Place at top end of free block
            blockMove(oldAddr, newAddr, blkSize);

            HeapBlock placed;
            placed.addr = newAddr;
            placed.size = blkSize;
            placed.requestedSize = reqSize;
            placed.free = false;
            placed.handleAddr = handle;

            if (rem > 0) {
                blocks_[fi].size = rem;
                blocks_.insert(blocks_.begin() + static_cast<ptrdiff_t>(fi + 1), placed);
            } else {
                blocks_[fi] = placed;
            }
            freeMemBytes_ -= blkSize;
            if (newAddr >= EXT_RAM_BASE) {
                uint32_t endOff = (newAddr - EXT_RAM_BASE) + blkSize;
                if (endOff > extRamHighWater_) extRamHighWater_ = endOff;
            }
            write32(handle, maskAddr(newAddr));

            // Free old block (preserving masterPtrReqSize_)
            size_t curOldIdx = findBlockIndex(oldAddr);
            if (curOldIdx < blocks_.size() && !blocks_[curOldIdx].free) {
                blocks_[curOldIdx].handleAddr = 0;
                freeBlockByAddr(oldAddr);
            }
            masterPtrReqSize_[mpIdx] = reqSize;
            setMemErr(0);
            return;
        }
    }
    setMemErr(0);
}

uint8_t Memory::hGetState(uint32_t handle) const {
    handle = maskAddr(handle);
    if (handle >= MASTER_PTR_BASE && handle < MASTER_PTR_BASE + MASTER_PTR_COUNT * 4u) {
        uint32_t idx = (handle - MASTER_PTR_BASE) >> 2;
        return masterPtrFlags_[idx];
    }
    return 0;
}

void Memory::hSetState(uint32_t handle, uint8_t state) {
    handle = maskAddr(handle);
    if (handle >= MASTER_PTR_BASE && handle < MASTER_PTR_BASE + MASTER_PTR_COUNT * 4u) {
        uint32_t idx = (handle - MASTER_PTR_BASE) >> 2;
        masterPtrFlags_[idx] = state;
    }
    setMemErr(0);
}

uint32_t Memory::freeMem() const {
    if (memProfile_.heapCapBytes > 0u) {
        uint32_t curUsed = usedMem();
        uint32_t capRem = (curUsed < memProfile_.heapCapBytes) ? (memProfile_.heapCapBytes - curUsed) : 0u;
        return std::min(freeMemBytes_, capRem);
    }
    return freeMemBytes_;
}

uint32_t Memory::maxBlock() const {
    uint32_t best = 0;
    for (const auto& b : blocks_) {
        if (b.free && b.size > best) best = b.size;
    }
    if (memProfile_.heapCapBytes > 0u) {
        return std::min(best, freeMem());
    }
    return best;
}

uint32_t Memory::usedMem() const {
    return totalHeapBytes_ - freeMemBytes_;
}

void Memory::blockMove(uint32_t src, uint32_t dst, uint32_t count) {
    src = maskAddr(src);
    dst = maskAddr(dst);
    if (count == 0 || src == dst) return;

    const uint8_t* sp = rawReadableSlice(src, count);
    uint8_t*       dp = rawWritableSlice(dst, count);
    if (sp && dp) {
        std::memmove(dp, sp, count);
        return;
    }

    if (dst < src || dst >= src + count) {
        for (uint32_t i = 0; i < count; ++i) {
            write8(dst + i, read8(src + i));
        }
    } else {
        for (uint32_t i = count; i > 0; --i) {
            write8(dst + i - 1, read8(src + i - 1));
        }
    }
}

} // namespace mac
