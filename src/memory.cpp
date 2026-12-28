#include "memory.h"
#include <algorithm>
#include <ctime>

namespace mac {

Memory::Memory()
    : ram_(RAM_SIZE, 0),
      rom_(ROM_SIZE, 0),
      masterPtrUsed_(MASTER_PTR_COUNT, false),
      masterPtrFlags_(MASTER_PTR_COUNT, 0) {
    reset();
}

void Memory::reset() {
    std::fill(ram_.begin(), ram_.end(), 0);
    std::fill(rom_.begin(), rom_.end(), 0);
    initSyntheticRom();
    initLowMemory();
    resetAppHeap();
}

void Memory::resetAppHeap() {
    std::fill(masterPtrUsed_.begin(), masterPtrUsed_.end(), false);
    std::fill(masterPtrFlags_.begin(), masterPtrFlags_.end(), 0);
    zeroBytes(MASTER_PTR_BASE, MASTER_PTR_COUNT * 4);
    blocks_.clear();
    HeapBlock initial;
    initial.addr = HEAP_BASE;
    initial.size = HEAP_END - HEAP_BASE;
    initial.requestedSize = 0;
    initial.free = true;
    blocks_.push_back(initial);
    setMemErr(0);
}

void Memory::initSyntheticRom() {
    // Clean-room synthetic ROM stub (0 bytes of Apple code).
    // Provides standard Mac Plus header constants so apps inspecting ROMBase work cleanly:
    // +0x00: Checksum (synthetic)
    // +0x04: Entry point offset
    // +0x08: Machine/ROM version ($0075 = Mac Plus 128K ROM class)
    auto put16 = [this](uint32_t off, uint16_t v) {
        rom_[off]     = static_cast<uint8_t>((v >> 8) & 0xFF);
        rom_[off + 1] = static_cast<uint8_t>(v & 0xFF);
    };
    auto put32 = [&put16](uint32_t off, uint32_t v) {
        put16(off, static_cast<uint16_t>((v >> 16) & 0xFFFF));
        put16(off + 2, static_cast<uint16_t>(v & 0xFFFF));
    };

    put32(0x00, 0x434D4143); // "CMAC" clean-room checksum marker
    put32(0x04, ROM_BASE + 0x2A);
    put16(0x08, 0x0075);     // Mac Plus ROM version class
    // At +0x2A: simple RTS instruction (0x4E75)
    put16(0x2A, 0x4E75);
    // Clean-room identification string at +0x100
    const char* banner = "ClassicMac HLE Clean-Room ROM v1.0 (No Proprietary ROM Required)";
    std::memcpy(rom_.data() + 0x100, banner, std::strlen(banner));

    // Clean-room synthetic A-line trap trampoline table at ROM_BASE + 0x10000..0x13FFF:
    // Each trap 0xA000..0xAFFF gets a 4-byte [0xAxxx, RTS] stub so apps that call
    // _GetTrapAddress / _NGetTrapAddress and JSR (A0) execute the trap cleanly!
    for (uint32_t t = 0; t < 0x1000u; ++t) {
        uint32_t off = 0x10000u + t * 4u;
        put16(off + 0, static_cast<uint16_t>(0xA000u | t));
        put16(off + 2, 0x4E75u); // RTS
    }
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
    write32(lm::ScrnBase, screenBase_);
    write16(lm::ScrHRes, 72);
    write16(lm::ScrVRes, 72);
    write16(lm::ScreenRow, static_cast<uint16_t>(screenRowBytes_));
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
    screenWidth_    = hiRes ? HIRES_SCREEN_WIDTH  : SCREEN_WIDTH;
    screenHeight_   = hiRes ? HIRES_SCREEN_HEIGHT : SCREEN_HEIGHT;
    screenRowBytes_ = screenWidth_ / 8;
    screenBase_     = hiRes ? HIRES_SCREEN_BASE   : SCREEN_BASE;
    write32(lm::ScrnBase, screenBase_);
    write16(lm::ScreenRow, static_cast<uint16_t>(screenRowBytes_));
}

uint8_t Memory::read8(uint32_t addr) const {
    addr &= 0x00FFFFFFu; // 24-bit classic Mac addressing
    if (addr < RAM_SIZE) {
        return ram_[addr];
    }
    if (addr >= ROM_BASE && addr < ROM_BASE + ROM_SIZE) {
        return rom_[addr - ROM_BASE];
    }
    return 0;
}

uint16_t Memory::read16(uint32_t addr) const {
    return (static_cast<uint16_t>(read8(addr)) << 8) |
            static_cast<uint16_t>(read8(addr + 1));
}

uint32_t Memory::read32(uint32_t addr) const {
    return (static_cast<uint32_t>(read16(addr)) << 16) |
            static_cast<uint32_t>(read16(addr + 2));
}

void Memory::write8(uint32_t addr, uint8_t val) {
    addr &= 0x00FFFFFFu;
    if (addr < RAM_SIZE) {
        ram_[addr] = val;
    }
    // Writes to ROM are silently ignored
}

void Memory::write16(uint32_t addr, uint16_t val) {
    write8(addr, static_cast<uint8_t>((val >> 8) & 0xFF));
    write8(addr + 1, static_cast<uint8_t>(val & 0xFF));
}

void Memory::write32(uint32_t addr, uint32_t val) {
    write16(addr, static_cast<uint16_t>((val >> 16) & 0xFFFF));
    write16(addr + 2, static_cast<uint16_t>(val & 0xFFFF));
}

void Memory::readBytes(uint32_t addr, void* dst, uint32_t len) const {
    uint8_t* out = static_cast<uint8_t*>(dst);
    for (uint32_t i = 0; i < len; ++i) {
        out[i] = read8(addr + i);
    }
}

void Memory::writeBytes(uint32_t addr, const void* src, uint32_t len) {
    const uint8_t* in = static_cast<const uint8_t*>(src);
    for (uint32_t i = 0; i < len; ++i) {
        write8(addr + i, in[i]);
    }
}

void Memory::zeroBytes(uint32_t addr, uint32_t len) {
    for (uint32_t i = 0; i < len; ++i) {
        write8(addr + i, 0);
    }
}

std::string Memory::readPString(uint32_t addr) const {
    if ((addr & 0x00FFFFFFu) == 0) return {};
    uint8_t len = read8(addr);
    std::string s;
    s.reserve(len);
    for (uint8_t i = 0; i < len; ++i) {
        s.push_back(static_cast<char>(read8(addr + 1 + i)));
    }
    return s;
}

void Memory::writePString(uint32_t addr, const std::string& s, size_t maxLen) {
    if ((addr & 0x00FFFFFFu) == 0) return;
    size_t len = std::min(s.size(), std::min<size_t>(maxLen, 255));
    write8(addr, static_cast<uint8_t>(len));
    for (size_t i = 0; i < len; ++i) {
        write8(addr + 1 + static_cast<uint32_t>(i), static_cast<uint8_t>(s[i]));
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

uint32_t Memory::allocMasterPtr() {
    for (uint32_t i = 0; i < MASTER_PTR_COUNT; ++i) {
        if (!masterPtrUsed_[i]) {
            masterPtrUsed_[i] = true;
            masterPtrFlags_[i] = 0;
            uint32_t mp = MASTER_PTR_BASE + i * 4;
            write32(mp, 0);
            return mp;
        }
    }
    return 0;
}

void Memory::freeMasterPtr(uint32_t mpAddr) {
    mpAddr &= 0x00FFFFFFu;
    if (mpAddr >= MASTER_PTR_BASE && mpAddr < MASTER_PTR_BASE + MASTER_PTR_COUNT * 4) {
        uint32_t idx = (mpAddr - MASTER_PTR_BASE) / 4;
        masterPtrUsed_[idx] = false;
        masterPtrFlags_[idx] = 0;
        write32(mpAddr, 0);
    }
}

uint32_t Memory::allocBlock(uint32_t size, uint32_t handleAddr, bool clear) {
    uint32_t aligned = (size == 0) ? 4 : ((size + 3u) & ~3u);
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
            if (clear && aligned > 0) {
                zeroBytes(addr, aligned);
            }
            setMemErr(0);
            return addr;
        }
    }
    setMemErr(-108); // memFullErr
    return 0;
}

void Memory::freeBlockByAddr(uint32_t addr) {
    addr &= 0x00FFFFFFu;
    for (auto& b : blocks_) {
        if (!b.free && b.addr == addr) {
            b.free = true;
            b.handleAddr = 0;
            b.flags = 0;
            coalesceFreeBlocks();
            setMemErr(0);
            return;
        }
    }
    setMemErr(-111); // memWZErr
}

void Memory::coalesceFreeBlocks() {
    for (size_t i = 0; i + 1 < blocks_.size(); ) {
        if (blocks_[i].free && blocks_[i + 1].free) {
            blocks_[i].size += blocks_[i + 1].size;
            blocks_.erase(blocks_.begin() + static_cast<ptrdiff_t>(i + 1));
        } else {
            ++i;
        }
    }
}

uint32_t Memory::newPtr(uint32_t size, bool clear) {
    return allocBlock(size, 0, clear);
}

void Memory::disposePtr(uint32_t ptr) {
    if ((ptr & 0x00FFFFFFu) == 0) return;
    freeBlockByAddr(ptr);
}

uint32_t Memory::getPtrSize(uint32_t ptr) const {
    ptr &= 0x00FFFFFFu;
    for (const auto& b : blocks_) {
        if (!b.free && b.addr == ptr) return b.requestedSize;
    }
    return 0;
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
    handle &= 0x00FFFFFFu;
    if (handle == 0) return;
    uint32_t dataAddr = read32(handle) & 0x00FFFFFFu;
    if (dataAddr != 0) {
        freeBlockByAddr(dataAddr);
    }
    freeMasterPtr(handle);
}

uint32_t Memory::derefHandle(uint32_t handle) const {
    handle &= 0x00FFFFFFu;
    if (handle == 0) return 0;
    return read32(handle) & 0x00FFFFFFu;
}

uint32_t Memory::getHandleSize(uint32_t handle) const {
    uint32_t dataAddr = derefHandle(handle);
    if (!dataAddr) return 0;
    for (const auto& b : blocks_) {
        if (!b.free && b.addr == dataAddr) return b.requestedSize;
    }
    return 0;
}

bool Memory::setHandleSize(uint32_t handle, uint32_t newSize) {
    handle &= 0x00FFFFFFu;
    if (handle == 0) return false;
    uint32_t oldAddr = derefHandle(handle);
    uint32_t oldReqSize = getHandleSize(handle);
    if (oldAddr == 0) {
        uint32_t dataAddr = allocBlock(newSize, handle, true);
        if (!dataAddr) return false;
        write32(handle, dataAddr);
        return true;
    }
    uint32_t alignedNew = (newSize == 0) ? 4 : ((newSize + 3u) & ~3u);
    for (auto& b : blocks_) {
        if (!b.free && b.addr == oldAddr) {
            if (alignedNew <= b.size) {
                b.requestedSize = newSize;
                setMemErr(0);
                return true;
            }
            break;
        }
    }
    uint32_t newAddr = allocBlock(newSize, handle, true);
    if (!newAddr) return false;
    uint32_t copyLen = std::min(oldReqSize, newSize);
    blockMove(oldAddr, newAddr, copyLen);
    freeBlockByAddr(oldAddr);
    write32(handle, newAddr & 0x00FFFFFFu);
    return true;
}

void Memory::hLock(uint32_t handle) {
    handle &= 0x00FFFFFFu;
    if (handle >= MASTER_PTR_BASE && handle < MASTER_PTR_BASE + MASTER_PTR_COUNT * 4) {
        uint32_t idx = (handle - MASTER_PTR_BASE) / 4;
        masterPtrFlags_[idx] |= 0x80u;
    }
    setMemErr(0);
}

void Memory::hUnlock(uint32_t handle) {
    handle &= 0x00FFFFFFu;
    if (handle >= MASTER_PTR_BASE && handle < MASTER_PTR_BASE + MASTER_PTR_COUNT * 4) {
        uint32_t idx = (handle - MASTER_PTR_BASE) / 4;
        masterPtrFlags_[idx] &= static_cast<uint8_t>(~0x80u);
    }
    setMemErr(0);
}

uint8_t Memory::hGetState(uint32_t handle) const {
    handle &= 0x00FFFFFFu;
    if (handle >= MASTER_PTR_BASE && handle < MASTER_PTR_BASE + MASTER_PTR_COUNT * 4) {
        uint32_t idx = (handle - MASTER_PTR_BASE) / 4;
        return masterPtrFlags_[idx];
    }
    return 0;
}

void Memory::hSetState(uint32_t handle, uint8_t state) {
    handle &= 0x00FFFFFFu;
    if (handle >= MASTER_PTR_BASE && handle < MASTER_PTR_BASE + MASTER_PTR_COUNT * 4) {
        uint32_t idx = (handle - MASTER_PTR_BASE) / 4;
        masterPtrFlags_[idx] = state;
    }
    setMemErr(0);
}

uint32_t Memory::freeMem() const {
    uint32_t total = 0;
    for (const auto& b : blocks_) {
        if (b.free) total += b.size;
    }
    return total;
}

uint32_t Memory::maxBlock() const {
    uint32_t best = 0;
    for (const auto& b : blocks_) {
        if (b.free && b.size > best) best = b.size;
    }
    return best;
}

uint32_t Memory::usedMem() const {
    return (HEAP_END - HEAP_BASE) - freeMem();
}

void Memory::blockMove(uint32_t src, uint32_t dst, uint32_t count) {
    src &= 0x00FFFFFFu;
    dst &= 0x00FFFFFFu;
    if (count == 0 || src == dst) return;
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
