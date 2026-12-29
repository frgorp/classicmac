// Generic x86_64 PC Board Support Package implementing bm::hal::*
// Supports Multiboot1 bootloaders (QEMU, Bochs, VirtualBox, GRUB2 PCs).
#include "bm/hal.h"
#include "bm/kruntime.h"
#include <string.h>

extern "C" {
void kernel_main();
extern uint64_t isr_stub_table[48];
int hal_save_context(uint64_t regs[16]);
[[noreturn]] void hal_restore_context(uint64_t regs[16], int val);
void pc_x86_64_fault_trampoline();
}

namespace {

static constexpr uintptr_t kGuardPageAddr = 0x00E00000ULL;
static constexpr uintptr_t kHeapStartAddr = 0x02000000ULL;
static constexpr size_t    kHeapTotalSize = 128ULL * 1024ULL * 1024ULL;
static constexpr uint32_t  kTimerHz = 100u;

struct InterruptFrame {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rbp, rdi, rsi, rdx, rcx, rbx, rax;
    uint64_t vector, err_code;
    uint64_t rip, cs, rflags, rsp, ss;
};

struct __attribute__((packed)) IDTEntry {
    uint16_t offset_lo;
    uint16_t selector;
    uint8_t  ist;
    uint8_t  type_attr;
    uint16_t offset_mid;
    uint32_t offset_hi;
    uint32_t zero;
};

struct __attribute__((packed)) IDTPtr {
    uint16_t limit;
    uint64_t base;
};

static inline void outb(uint16_t port, uint8_t val) {
    __asm__ volatile("outb %0, %1" : : "a"(val), "Nd"(port));
}
static inline uint8_t inb(uint16_t port) {
    uint8_t ret;
    __asm__ volatile("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}
static inline void outw(uint16_t port, uint16_t val) {
    __asm__ volatile("outw %0, %1" : : "a"(val), "Nd"(port));
}
static inline void outl(uint16_t port, uint32_t val) {
    __asm__ volatile("outl %0, %1" : : "a"(val), "Nd"(port));
}
static inline uint32_t inl(uint16_t port) {
    uint32_t ret;
    __asm__ volatile("inl %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}
static inline void ioWait() { outb(0x80, 0); }

static inline uint64_t readCR2() {
    uint64_t v;
    __asm__ volatile("mov %%cr2, %0" : "=r"(v));
    return v;
}

static IDTEntry g_idt[256];
static volatile uint64_t g_pitTicks = 0;
static uint64_t g_bootMagic = 0;
static bm::hal::TimerHook g_timerHook = nullptr;
static bm::hal::FaultHook g_faultHook = nullptr;
static bm::hal::SavedContext* g_recoveryCtx = nullptr;

static volatile bool g_ctrlDown = false;
static volatile bool g_altDown = false;
static volatile bool g_forceQuitFlag = false;

static volatile int g_mouseX = 512;
static volatile int g_mouseY = 342;
static volatile uint8_t g_mouseBtn = 0;
static int g_mouseMaxW = 1024;
static int g_mouseMaxH = 684;
static uint8_t g_mouseCycle = 0;
static int8_t g_mousePkt[3] = {0, 0, 0};

static void serialInit() {
    outb(0x3F8 + 1, 0x00);
    outb(0x3F8 + 3, 0x80);
    outb(0x3F8 + 0, 0x03);
    outb(0x3F8 + 1, 0x00);
    outb(0x3F8 + 3, 0x03);
    outb(0x3F8 + 2, 0xC7);
    outb(0x3F8 + 4, 0x0B);
}

static void idtInit() {
    for (int i = 0; i < 48; ++i) {
        uint64_t addr = isr_stub_table[i];
        g_idt[i].offset_lo  = static_cast<uint16_t>(addr & 0xFFFFu);
        g_idt[i].selector   = 0x08;
        g_idt[i].ist        = 0;
        g_idt[i].type_attr  = 0x8E;
        g_idt[i].offset_mid = static_cast<uint16_t>((addr >> 16) & 0xFFFFu);
        g_idt[i].offset_hi  = static_cast<uint32_t>((addr >> 32) & 0xFFFFFFFFu);
        g_idt[i].zero       = 0;
    }
    IDTPtr ptr{sizeof(g_idt) - 1, reinterpret_cast<uint64_t>(g_idt)};
    __asm__ volatile("lidt %0" : : "m"(ptr));
}

static void picInit() {
    outb(0x20, 0x11); ioWait();
    outb(0xA0, 0x11); ioWait();
    outb(0x21, 0x20); ioWait();
    outb(0xA1, 0x28); ioWait();
    outb(0x21, 0x04); ioWait();
    outb(0xA1, 0x02); ioWait();
    outb(0x21, 0x01); ioWait();
    outb(0xA1, 0x01); ioWait();
    outb(0x21, 0xF8); // IRQ0 PIT, IRQ1 KBD, IRQ2 cascade
    outb(0xA1, 0xEF); // IRQ12 PS/2 mouse
}

static void pitInit() {
    uint32_t divisor = 1193180u / kTimerHz;
    outb(0x43, 0x36);
    outb(0x40, static_cast<uint8_t>(divisor & 0xFFu));
    outb(0x40, static_cast<uint8_t>((divisor >> 8) & 0xFFu));
}

static void ps2WaitWrite() { for (int i = 0; i < 100000; ++i) if ((inb(0x64) & 0x02) == 0) return; }
static void ps2WaitRead()  { for (int i = 0; i < 100000; ++i) if ((inb(0x64) & 0x01) != 0) return; }

static void ps2Init() {
    ps2WaitWrite(); outb(0x64, 0xA8);
    ps2WaitWrite(); outb(0x64, 0x20);
    ps2WaitRead();
    uint8_t status = static_cast<uint8_t>(inb(0x60) | 0x02u);
    ps2WaitWrite(); outb(0x64, 0x60);
    ps2WaitWrite(); outb(0x60, status);
    ps2WaitWrite(); outb(0x64, 0xD4); ps2WaitWrite(); outb(0x60, 0xF6);
    ps2WaitRead(); (void)inb(0x60);
    ps2WaitWrite(); outb(0x64, 0xD4); ps2WaitWrite(); outb(0x60, 0xF4);
    ps2WaitRead(); (void)inb(0x60);
}

static uint32_t pciRead32(uint8_t bus, uint8_t slot, uint8_t func, uint8_t off) {
    uint32_t addr = 0x80000000u | (static_cast<uint32_t>(bus) << 16) |
                    (static_cast<uint32_t>(slot) << 11) |
                    (static_cast<uint32_t>(func) << 8) | (off & 0xFCu);
    outl(0xCF8, addr);
    return inl(0xCFC);
}

static void vbeWrite(uint16_t reg, uint16_t val) {
    outw(0x01CE, reg);
    outw(0x01CF, val);
}

static bool vbeInit(int width, int height, bm::hal::Framebuffer& out) {
    uint32_t lfbAddr = 0;
    for (uint8_t slot = 0; slot < 32; ++slot) {
        uint32_t id = pciRead32(0, slot, 0, 0x00);
        if (id == 0x11111234u) { // Bochs / standard PCI VBE DISPI LFB
            lfbAddr = pciRead32(0, slot, 0, 0x10) & 0xFFFFFFF0u;
            break;
        }
    }
    if (!lfbAddr) return false;
    vbeWrite(0x04, 0x00);
    vbeWrite(0x01, static_cast<uint16_t>(width));
    vbeWrite(0x02, static_cast<uint16_t>(height));
    vbeWrite(0x03, 32);
    vbeWrite(0x04, 0x41);
    out.pixels = reinterpret_cast<uint32_t*>(static_cast<uintptr_t>(lfbAddr));
    out.width = width;
    out.height = height;
    out.pitchPixels = width;
    bm::kprintf("[VBE] Bochs DISPI %dx%dx32 LFB=0x%x\n", width, height, lfbAddr);
    return true;
}

static bm::hal::FaultKind mapX86Vector(uint64_t vec) {
    switch (vec) {
        case 0:  return bm::hal::FaultKind::DivideByZero;
        case 6:  return bm::hal::FaultKind::IllegalInstruction;
        case 13: return bm::hal::FaultKind::GeneralProtection;
        case 14: return bm::hal::FaultKind::PageFault;
        case 17: return bm::hal::FaultKind::AlignmentFault;
        default: return bm::hal::FaultKind::Unknown;
    }
}

} // namespace

namespace bm::hal {

bool init(int desiredWidth, int desiredHeight, Framebuffer& outFb, PlatformInfo& outInfo) {
    serialInit();
    idtInit();
    picInit();
    pitInit();
    ps2Init();

    outInfo.platformName = "Generic PC (Multiboot1)";
    outInfo.archName = "x86_64";
    outInfo.displayDriver = "Bochs VBE LFB";
    outInfo.forceQuitHint = "Ctrl+Alt+Esc";
    outInfo.timerHz = kTimerHz;
    outInfo.guardPageAddr = kGuardPageAddr;
    outInfo.heapStartAddr = kHeapStartAddr;
    outInfo.heapSizeBytes = kHeapTotalSize;
    outInfo.bootMagic = g_bootMagic;

    return vbeInit(desiredWidth, desiredHeight, outFb);
}

void debugPutc(char c) {
    if (c == '\n') debugPutc('\r');
    for (int i = 0; i < 100000; ++i) {
        if ((inb(0x3F8 + 5) & 0x20) != 0) break;
    }
    outb(0x3F8, static_cast<uint8_t>(c));
}

void debugPuts(const char* s) {
    while (s && *s) debugPutc(*s++);
}

void beep(uint32_t freqHz, uint32_t durationMs) {
    if (freqHz == 0) return;
    uint32_t div = 1193180u / freqHz;
    outb(0x43, 0xB6);
    outb(0x42, static_cast<uint8_t>(div & 0xFF));
    outb(0x42, static_cast<uint8_t>((div >> 8) & 0xFF));
    outb(0x61, static_cast<uint8_t>(inb(0x61) | 0x03));
    volatile uint32_t loops = durationMs * 40000u;
    while (loops--) {}
    outb(0x61, static_cast<uint8_t>(inb(0x61) & 0xFC));
}

uint64_t ticks() { return g_pitTicks; }
uint32_t timerHz() { return kTimerHz; }

uint64_t perfCounter() {
    uint32_t lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return (static_cast<uint64_t>(hi) << 32) | lo;
}
uint64_t perfFreqHz() { return 0; }

void setMouseBounds(int w, int h) { g_mouseMaxW = w; g_mouseMaxH = h; }
void getMouseState(int& x, int& y, uint8_t& buttons) {
    x = g_mouseX; y = g_mouseY; buttons = g_mouseBtn;
}

bool consumeForceQuitHotkey() {
    bool v = g_forceQuitFlag;
    g_forceQuitFlag = false;
    return v;
}

void presentFramebuffer(const Framebuffer& fb, const uint32_t* backbuffer) {
    if (!fb.pixels || !backbuffer) return;
    memcpy(fb.pixels, backbuffer, static_cast<size_t>(fb.width * fb.height) * 4u);
}

void flushInstructionCache(const void*, size_t) {}

void setTimerHook(TimerHook hook) { g_timerHook = hook; }
void setFaultHook(FaultHook hook, SavedContext* recoveryCtx) {
    g_faultHook = hook;
    g_recoveryCtx = recoveryCtx;
}

int saveContext(SavedContext* ctx) { return hal_save_context(ctx->regs); }
[[noreturn]] void restoreContext(SavedContext* ctx, int val) { hal_restore_context(ctx->regs, val); }

void enableInterrupts()  { __asm__ volatile("sti"); }
void disableInterrupts() { __asm__ volatile("cli"); }
void waitForInterrupt()  { __asm__ volatile("hlt"); }

[[noreturn]] void haltForever() {
    disableInterrupts();
    for (;;) waitForInterrupt();
}

void triggerDivideFaultForTest() {
    volatile int a = 42;
    volatile int b = 0;
    volatile int c = a / b;
    (void)c;
}

void triggerGuardPageFaultForTest() {
    volatile uint32_t* guard = reinterpret_cast<volatile uint32_t*>(kGuardPageAddr);
    *guard = 0xDEADBEEFu;
}

} // namespace bm::hal

extern "C" void pc_x86_64_entry(uint64_t multibootInfoPtr, uint64_t multibootMagic) {
    (void)multibootInfoPtr;
    g_bootMagic = multibootMagic;
    kernel_main();
}

extern "C" [[noreturn]] void pc_x86_64_fault_recover() {
    if (g_recoveryCtx) {
        hal_restore_context(g_recoveryCtx->regs, 1);
    }
    bm::hal::haltForever();
}

extern "C" void pc_x86_64_isr_dispatch(InterruptFrame* frame) {
    uint64_t vec = frame->vector;
    if (vec < 32) {
        bm::hal::FaultInfo info;
        info.kind = mapX86Vector(vec);
        info.code = frame->err_code;
        info.pc = frame->rip;
        info.faultAddr = (vec == 14) ? readCR2() : 0;
        if (g_faultHook && g_recoveryCtx && g_faultHook(info)) {
            frame->rip = reinterpret_cast<uint64_t>(&pc_x86_64_fault_trampoline);
            frame->rsp = g_recoveryCtx->regs[6] & ~0xFULL;
            frame->rflags |= 0x200ULL;
            return;
        }
        bm::kprintf("\n[KERNEL PANIC] vec=%lu err=0x%lx rip=0x%lx cr2=0x%lx\n",
                    vec, frame->err_code, frame->rip, info.faultAddr);
        bm::hal::haltForever();
    }

    if (vec == 32) {
        g_pitTicks++;
        if (g_timerHook) g_timerHook(g_pitTicks);
        outb(0x20, 0x20);
        return;
    }

    if (vec == 33) {
        uint8_t sc = inb(0x60);
        if (sc == 0x1D) g_ctrlDown = true;
        else if (sc == 0x9D) g_ctrlDown = false;
        else if (sc == 0x38) g_altDown = true;
        else if (sc == 0xB8) g_altDown = false;
        else if (sc == 0x01 && g_ctrlDown && g_altDown) g_forceQuitFlag = true;
        outb(0x20, 0x20);
        return;
    }

    if (vec == 44) {
        int8_t data = static_cast<int8_t>(inb(0x60));
        if (g_mouseCycle != 0 || ((data & 0x08) != 0)) {
            g_mousePkt[g_mouseCycle++] = data;
            if (g_mouseCycle == 3) {
                g_mouseCycle = 0;
                uint8_t flags = static_cast<uint8_t>(g_mousePkt[0]);
                g_mouseBtn = flags & 0x07u;
                int nx = g_mouseX + g_mousePkt[1];
                int ny = g_mouseY - g_mousePkt[2];
                if (nx < 0) nx = 0;
                if (ny < 0) ny = 0;
                if (nx >= g_mouseMaxW) nx = g_mouseMaxW - 1;
                if (ny >= g_mouseMaxH) ny = g_mouseMaxH - 1;
                g_mouseX = nx;
                g_mouseY = ny;
            }
        }
        outb(0xA0, 0x20);
        outb(0x20, 0x20);
        return;
    }

    if (vec >= 40) outb(0xA0, 0x20);
    outb(0x20, 0x20);
}
