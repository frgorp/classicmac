// Raspberry Pi 3B / 4B (AArch64) BSP implementing bm::hal::*.
// Drives PL011 UART0, VideoCore Property Mailbox linear framebuffer,
// EL1 identity MMU with an unmapped 4 KB Guard Page (0x00E00000),
// ARM Generic Timer (100 Hz IRQ), and EL1 synchronous fault unwinding.
#include "bm/hal.h"
#include "bm/kruntime.h"
#include <string.h>

extern "C" {
void kernel_main();
int hal_save_context(uint64_t regs[24]);
[[noreturn]] void hal_restore_context(uint64_t regs[24], int val);
void hal_arm64_flush_icache(const void* addr, size_t len);
void hal_arm64_dcache_clean_inv(const void* addr, size_t len);
}

namespace {

static constexpr uintptr_t kGuardPageAddr = 0x00E00000ULL;
static constexpr uintptr_t kHeapStartAddr = 0x02000000ULL;
static constexpr size_t    kHeapTotalSize = 128ULL * 1024ULL * 1024ULL;
static constexpr uint32_t  kTimerHz = 100u;

// Detected at runtime from MIDR_EL1 (Pi 3B BCM2837 vs Pi 4B BCM2711)
static uintptr_t g_periphBase = 0x3F000000ULL;
static bool      g_isPi4 = false;
static uint32_t  g_midr = 0;

// PL011 UART0 offsets
static inline volatile uint32_t& mmio(uintptr_t addr) {
    return *reinterpret_cast<volatile uint32_t*>(addr);
}

static uintptr_t uartBase() { return g_periphBase + 0x201000ULL; }
static uintptr_t mboxBase() { return g_periphBase + 0x00B880ULL; }

static volatile uint64_t g_ticks = 0;
static uint64_t g_cntFreq = 19200000ULL;
static uint32_t g_timerReload = 192000u;
static bool     g_fbSwapRB = false;
static uintptr_t g_fbPhys = 0;

static bm::hal::TimerHook g_timerHook = nullptr;
static bm::hal::FaultHook g_faultHook = nullptr;
static bm::hal::SavedContext* g_recoveryCtx = nullptr;
static bool g_inDivideTest = false;

static int g_mouseX = 512;
static int g_mouseY = 342;
static uint8_t g_mouseBtn = 0;

// 16-byte aligned mailbox buffer (accessed before MMU or cleaned with dc civac)
alignas(64) static volatile uint32_t g_mboxBuf[36];

// Static 4 KB-aligned EL1 identity page tables (39-bit VA, 4 KB granule)
alignas(4096) static uint64_t g_l1Table[512];
alignas(4096) static uint64_t g_l2Ram[512];
alignas(4096) static uint64_t g_l3Guard[512];

static void uartInit() {
    uintptr_t u = uartBase();
    mmio(u + 0x30) = 0;          // CR: disable UART
    mmio(u + 0x44) = 0x7FF;      // ICR: clear interrupts
    mmio(u + 0x24) = 1;          // IBRD
    mmio(u + 0x28) = 40;         // FBRD
    mmio(u + 0x2C) = (3u << 5) | (1u << 4); // LCRH: 8N1 + FIFO
    mmio(u + 0x30) = (1u << 9) | (1u << 8) | 1u; // RXE | TXE | UARTEN
}

static void uartPutc(char c) {
    uintptr_t u = uartBase();
    for (int i = 0; i < 100000; ++i) {
        if ((mmio(u + 0x18) & (1u << 5)) == 0) break; // !TXFF
    }
    mmio(u + 0x00) = static_cast<uint32_t>(static_cast<uint8_t>(c));
}

static bool mboxCall(uint8_t ch) {
    uintptr_t mb = mboxBase();
    uint32_t addr = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(g_mboxBuf));
    uint32_t val = (addr & ~0xFu) | (ch & 0xFu);
    __asm__ volatile("dsb sy" ::: "memory");
    for (int i = 0; i < 1000000; ++i) {
        if ((mmio(mb + 0x18) & 0x80000000u) == 0) break; // !MBOX_FULL
    }
    mmio(mb + 0x20) = val; // WRITE
    for (int i = 0; i < 1000000; ++i) {
        if ((mmio(mb + 0x18) & 0x40000000u) != 0) continue; // MBOX_EMPTY
        if (mmio(mb + 0x00) == val) {
            __asm__ volatile("dsb sy" ::: "memory");
            return g_mboxBuf[1] == 0x80000000u;
        }
    }
    return false;
}

static bool initVideoCoreFB(int reqW, int reqH, bm::hal::Framebuffer& outFb) {
    memset(const_cast<uint32_t*>(g_mboxBuf), 0, sizeof(g_mboxBuf));
    g_mboxBuf[0]  = 35u * 4u;
    g_mboxBuf[1]  = 0;

    g_mboxBuf[2]  = 0x00048003u; // set physical w/h
    g_mboxBuf[3]  = 8; g_mboxBuf[4] = 8;
    g_mboxBuf[5]  = static_cast<uint32_t>(reqW);
    g_mboxBuf[6]  = static_cast<uint32_t>(reqH);

    g_mboxBuf[7]  = 0x00048004u; // set virtual w/h
    g_mboxBuf[8]  = 8; g_mboxBuf[9] = 8;
    g_mboxBuf[10] = static_cast<uint32_t>(reqW);
    g_mboxBuf[11] = static_cast<uint32_t>(reqH);

    g_mboxBuf[12] = 0x00048009u; // set virtual offset
    g_mboxBuf[13] = 8; g_mboxBuf[14] = 8;
    g_mboxBuf[15] = 0; g_mboxBuf[16] = 0;

    g_mboxBuf[17] = 0x00048005u; // set depth = 32
    g_mboxBuf[18] = 4; g_mboxBuf[19] = 4;
    g_mboxBuf[20] = 32;

    g_mboxBuf[21] = 0x00048006u; // set pixel order (0=BGR, 1=RGB)
    g_mboxBuf[22] = 4; g_mboxBuf[23] = 4;
    g_mboxBuf[24] = 0;

    g_mboxBuf[25] = 0x00040001u; // allocate framebuffer
    g_mboxBuf[26] = 8; g_mboxBuf[27] = 8;
    g_mboxBuf[28] = 16;          // alignment
    g_mboxBuf[29] = 0;           // returned size

    g_mboxBuf[30] = 0x00040008u; // get pitch
    g_mboxBuf[31] = 4; g_mboxBuf[32] = 4;
    g_mboxBuf[33] = 0;

    g_mboxBuf[34] = 0;           // end tag

    if (!mboxCall(8)) return false;
    uint32_t fbBus = g_mboxBuf[28];
    uint32_t pitchBytes = g_mboxBuf[33];
    uint32_t w = g_mboxBuf[5];
    uint32_t h = g_mboxBuf[6];
    uint32_t pixOrder = g_mboxBuf[24];
    if (fbBus == 0 || w == 0 || h == 0) return false;

    uint32_t fbPhys = fbBus & 0x3FFFFFFFu;
    if (pitchBytes == 0) pitchBytes = w * 4u;
    g_fbPhys = fbPhys;
    g_fbSwapRB = (pixOrder == 1u); // RGB byte order vs 0x00RRGGBB LE (BGRX)

    outFb.pixels = reinterpret_cast<uint32_t*>(static_cast<uintptr_t>(fbPhys));
    outFb.width = static_cast<int>(w);
    outFb.height = static_cast<int>(h);
    outFb.pitchPixels = static_cast<int>(pitchBytes / 4u);
    return true;
}

static void setupMMUWithGuardPage() {
    memset(g_l1Table, 0, sizeof(g_l1Table));
    memset(g_l2Ram,   0, sizeof(g_l2Ram));
    memset(g_l3Guard, 0, sizeof(g_l3Guard));

    // Attr0 = Normal WB/WA (0xFF), Attr1 = Device-nGnRE (0x04), Attr2 = Normal NC (0x44)
    constexpr uint64_t kNormalWB = (1ULL << 10) | (3ULL << 8) | (0ULL << 2) | 1ULL; // L2 block
    constexpr uint64_t kDevice   = (1ULL << 10) | (1ULL << 2) | 1ULL;               // L1/L2 block
    constexpr uint64_t kNormalNC = (1ULL << 10) | (2ULL << 2) | 1ULL;               // L2 block
    constexpr uint64_t kPageWB   = (1ULL << 10) | (3ULL << 8) | (0ULL << 2) | 3ULL; // L3 page

    // L1[0] = 0..1 GB via 512 x 2 MB L2 entries
    g_l1Table[0] = reinterpret_cast<uint64_t>(g_l2Ram) | 3ULL;
    for (uint64_t i = 0; i < 512; ++i) {
        uint64_t addr = i << 21;
        if (addr == (kGuardPageAddr & ~0x1FFFFFULL)) {
            // Split 0x00E00000..0x00FFFFFF into 512 x 4 KB pages; leave 0x00E00000 unmapped
            for (uint64_t p = 0; p < 512; ++p) {
                uint64_t pa = addr + (p << 12);
                g_l3Guard[p] = (pa == kGuardPageAddr) ? 0ULL : (pa | kPageWB);
            }
            g_l2Ram[i] = reinterpret_cast<uint64_t>(g_l3Guard) | 3ULL;
        } else if (addr >= 0x3F000000ULL) {
            g_l2Ram[i] = addr | kDevice; // BCM2837 MMIO
        } else if (g_fbPhys != 0 && addr >= (g_fbPhys & ~0x1FFFFFULL) && addr < 0x3F000000ULL) {
            g_l2Ram[i] = addr | kNormalNC; // VideoCore framebuffer: coherent non-cacheable
        } else {
            g_l2Ram[i] = addr | kNormalWB;
        }
    }
    // L1[1] = 1..2 GB (covers Pi 3B QA7 local timer/IRQ controller at 0x40000000)
    g_l1Table[1] = 0x40000000ULL | kDevice;
    // L1[3] = 3..4 GB (covers Pi 4B BCM2711 MMIO 0xFE000000 & GIC-400 0xFF840000)
    g_l1Table[3] = 0xC0000000ULL | kDevice;

    uint64_t mair = 0x00000000004404FFULL;
    uint64_t tcr  = (25ULL) | (1ULL << 8) | (1ULL << 10) | (3ULL << 12) |
                    (1ULL << 23) | (2ULL << 32); // 39-bit VA, 4 KB granule, 40-bit PA
    uint64_t ttbr = reinterpret_cast<uint64_t>(g_l1Table);
    __asm__ volatile(
        "msr mair_el1, %0\n"
        "msr tcr_el1, %1\n"
        "msr ttbr0_el1, %2\n"
        "isb\n"
        "tlbi vmalle1\n"
        "dsb sy\n"
        "isb\n"
        : : "r"(mair), "r"(tcr), "r"(ttbr) : "memory");

    uint64_t sctlr;
    __asm__ volatile("mrs %0, sctlr_el1" : "=r"(sctlr));
    sctlr |= (1ULL << 0) | (1ULL << 2) | (1ULL << 12); // M | C | I
    __asm__ volatile("msr sctlr_el1, %0\nisb\n" : : "r"(sctlr) : "memory");
}

static void timerInit() {
    uint64_t freq = 0;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(freq));
    if (freq > 1000ULL) g_cntFreq = freq;
    g_timerReload = static_cast<uint32_t>(g_cntFreq / kTimerHz);

    if (g_isPi4) {
        // Minimal GIC-400 setup for Pi 4B PPI 30 (CNTPNSIRQ)
        constexpr uintptr_t kGicd = 0xFF841000ULL;
        constexpr uintptr_t kGicc = 0xFF842000ULL;
        mmio(kGicd + 0x000) = 0;
        mmio(kGicd + 0x100) = (1u << 30); // ISENABLER0: enable PPI 30
        mmio(kGicd + 0x000) = 1;          // enable distributor
        mmio(kGicc + 0x004) = 0xFF;       // PMR: allow all priorities
        mmio(kGicc + 0x000) = 1;          // enable CPU interface
    } else {
        // BCM2837 QA7 Core 0 Timers Interrupt Control: route nCNTPNSIRQ (bit 1) to IRQ
        mmio(0x40000040ULL) = 0x02u;
    }

    __asm__ volatile("msr cntp_tval_el0, %0" : : "r"(static_cast<uint64_t>(g_timerReload)));
    uint64_t ctl = 1; // ENABLE=1, IMASK=0
    __asm__ volatile("msr cntp_ctl_el0, %0\nisb\n" : : "r"(ctl));
}

} // namespace

namespace bm::hal {

bool init(int desiredWidth, int desiredHeight, Framebuffer& outFb, PlatformInfo& outInfo) {
    uint64_t midr = 0;
    __asm__ volatile("mrs %0, midr_el1" : "=r"(midr));
    g_midr = static_cast<uint32_t>(midr);
    uint32_t part = (g_midr >> 4) & 0xFFFu;
    g_isPi4 = (part == 0xD08u); // Cortex-A72 -> Pi 4B; Cortex-A53 (0xD03) -> Pi 3B
    g_periphBase = g_isPi4 ? 0xFE000000ULL : 0x3F000000ULL;

    uartInit();

    bool hasFb = initVideoCoreFB(desiredWidth > 0 ? desiredWidth : 1024,
                                 desiredHeight > 0 ? desiredHeight : 684,
                                 outFb);
    setupMMUWithGuardPage();
    timerInit();

    outInfo.platformName = g_isPi4 ? "Raspberry Pi 4B (AArch64)" : "Raspberry Pi 3B (AArch64)";
    outInfo.archName = "aarch64";
    outInfo.displayDriver = "VideoCore Mailbox FB";
    outInfo.forceQuitHint = "Ctrl+Alt+Esc";
    outInfo.timerHz = kTimerHz;
    outInfo.guardPageAddr = kGuardPageAddr;
    outInfo.heapStartAddr = kHeapStartAddr;
    outInfo.heapSizeBytes = kHeapTotalSize;
    outInfo.bootMagic = g_midr;

    if (hasFb) {
        bm::kprintf("[RPi] VideoCore FB %dx%dx32 pitch=%dpx swapRB=%d LFB=0x%lx CNTFRQ=%luHz\n",
                    outFb.width, outFb.height, outFb.pitchPixels, g_fbSwapRB ? 1 : 0,
                    static_cast<unsigned long>(g_fbPhys),
                    static_cast<unsigned long>(g_cntFreq));
    } else {
        bm::kprintf("[RPi] VideoCore Mailbox FB unavailable (headless)\n");
        outFb = {nullptr, desiredWidth, desiredHeight, desiredWidth};
    }
    return hasFb;
}

void debugPutc(char c) {
    if (c == '\n') uartPutc('\r');
    uartPutc(c);
}

void debugPuts(const char* s) {
    while (s && *s) debugPutc(*s++);
}

void beep(uint32_t, uint32_t) {}

uint64_t ticks() { return g_ticks; }
uint32_t timerHz() { return kTimerHz; }
uint64_t perfCounter() {
    uint64_t v = 0;
    __asm__ volatile("mrs %0, cntvct_el0" : "=r"(v));
    return v;
}
uint64_t perfFreqHz() { return g_cntFreq; }

void setMouseBounds(int w, int h) { g_mouseX = w / 2; g_mouseY = h / 2; }
void getMouseState(int& x, int& y, uint8_t& buttons) {
    x = g_mouseX; y = g_mouseY; buttons = g_mouseBtn;
}

bool consumeForceQuitHotkey() { return false; }

void presentFramebuffer(const Framebuffer& fb, const uint32_t* backbuffer) {
    if (!fb.pixels || !backbuffer) return;
    if (!g_fbSwapRB && fb.pitchPixels == fb.width) {
        memcpy(fb.pixels, backbuffer, static_cast<size_t>(fb.width * fb.height) * 4u);
        return;
    }
    for (int y = 0; y < fb.height; ++y) {
        const uint32_t* src = backbuffer + y * fb.width;
        uint32_t* dst = fb.pixels + y * fb.pitchPixels;
        if (!g_fbSwapRB) {
            memcpy(dst, src, static_cast<size_t>(fb.width) * 4u);
        } else {
            for (int x = 0; x < fb.width; ++x) {
                uint32_t p = src[x];
                dst[x] = ((p & 0x00FF0000u) >> 16) | (p & 0x0000FF00u) | ((p & 0x000000FFu) << 16);
            }
        }
    }
}

void flushInstructionCache(const void* addr, size_t len) {
    hal_arm64_flush_icache(addr, len);
}

void setTimerHook(TimerHook hook) { g_timerHook = hook; }
void setFaultHook(FaultHook hook, SavedContext* recoveryCtx) {
    g_faultHook = hook;
    g_recoveryCtx = recoveryCtx;
}

int saveContext(SavedContext* ctx) { return hal_save_context(ctx->regs); }
[[noreturn]] void restoreContext(SavedContext* ctx, int val) { hal_restore_context(ctx->regs, val); }

void enableInterrupts()  { __asm__ volatile("msr daifclr, #2\nisb" ::: "memory"); }
void disableInterrupts() { __asm__ volatile("msr daifset, #2\nisb" ::: "memory"); }
void waitForInterrupt()  { __asm__ volatile("wfi"); }

[[noreturn]] void haltForever() {
    disableInterrupts();
    for (;;) __asm__ volatile("wfe");
}

void triggerDivideFaultForTest() {
    g_inDivideTest = true;
    // ARMv8 hardware sdiv/udiv by 0 does not trap; emit explicit BRK #0 synchronous exception
    __asm__ volatile("brk #0");
    g_inDivideTest = false;
}

void triggerGuardPageFaultForTest() {
    volatile uint32_t* guard = reinterpret_cast<volatile uint32_t*>(kGuardPageAddr);
    *guard = 0xDEADBEEFu;
}

} // namespace bm::hal

extern "C" void rpi_arm64_entry() {
    kernel_main();
}

extern "C" void rpi_arm64_irq_dispatch() {
    if (g_isPi4) {
        constexpr uintptr_t kGicc = 0xFF842000ULL;
        uint32_t iar = mmio(kGicc + 0x00C);
        uint32_t id = iar & 0x3FFu;
        if (id == 30u) {
            __asm__ volatile("msr cntp_tval_el0, %0" : : "r"(static_cast<uint64_t>(g_timerReload)));
            g_ticks++;
            if (g_timerHook) g_timerHook(g_ticks);
        }
        mmio(kGicc + 0x010) = iar; // EOIR
    } else {
        uint32_t src = mmio(0x40000060ULL);
        if ((src & 0x02u) != 0) {
            __asm__ volatile("msr cntp_tval_el0, %0" : : "r"(static_cast<uint64_t>(g_timerReload)));
            g_ticks++;
            if (g_timerHook) g_timerHook(g_ticks);
        }
    }
}

extern "C" uint64_t rpi_arm64_sync_dispatch(uint64_t esr, uint64_t far, uint64_t elr, uint64_t spsr) {
    (void)spsr;
    uint32_t ec = static_cast<uint32_t>((esr >> 26) & 0x3Fu);
    bm::hal::FaultInfo info;
    info.code = esr;
    info.pc = elr;
    info.faultAddr = 0;

    if (ec == 0x24u || ec == 0x25u) { // Data Abort (lower / current EL)
        info.kind = bm::hal::FaultKind::PageFault;
        info.faultAddr = far;
    } else if (ec == 0x3Cu) { // BRK instruction
        info.kind = g_inDivideTest ? bm::hal::FaultKind::DivideByZero
                                   : bm::hal::FaultKind::IllegalInstruction;
    } else if (ec == 0x22u || ec == 0x26u) { // PC / SP alignment fault
        info.kind = bm::hal::FaultKind::AlignmentFault;
    } else {
        info.kind = bm::hal::FaultKind::IllegalInstruction;
    }
    g_inDivideTest = false;

    if (g_faultHook && g_recoveryCtx && g_faultHook(info)) {
        return 1ULL;
    }
    bm::kprintf("\n[RPi PANIC] ec=0x%x esr=0x%lx far=0x%lx elr=0x%lx\n",
                ec, static_cast<unsigned long>(esr),
                static_cast<unsigned long>(far), static_cast<unsigned long>(elr));
    bm::hal::haltForever();
}

extern "C" [[noreturn]] void rpi_arm64_fault_recover() {
    if (g_recoveryCtx) {
        hal_restore_context(g_recoveryCtx->regs, 1);
    }
    bm::hal::haltForever();
}
