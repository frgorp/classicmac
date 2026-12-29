// Apple PowerPC G3 / G4 / G5 Open Firmware (IEEE-1275) BSP implementing bm::hal::*.
// Zero PowerPC emulation: native PPC code executes directly on the hardware CPU,
// while ClassicMac's 68020 engine runs legacy 68k apps.
#include "bm/hal.h"
#include "bm/kruntime.h"
#include <string.h>

extern "C" {
void kernel_main();
int hal_save_context(uint64_t regs[24]);
[[noreturn]] void hal_restore_context(uint64_t regs[24], int val);
void hal_ppc_flush_icache(const void* addr, size_t len);
void ppc_vec_dsi();
void ppc_vec_prog();
void ppc_vec_dec();
}

namespace {

static constexpr uintptr_t kGuardPageAddr = 0x7F000000u; // unmapped on mac99 / Power Macs -> DSI 0x300
static constexpr uintptr_t kHeapStartAddr = 0x02000000u; // 32 MB..160 MB (128 MB heap)
static constexpr size_t    kHeapTotalSize = 128u * 1024u * 1024u;
static constexpr uint32_t  kTimerHz = 100u;

using OFWCifFn = int (*)(void*);
static OFWCifFn g_cif = nullptr;
static uint32_t g_stdoutIhandle = 0;
static volatile uint8_t* g_esccCmd = nullptr;
static volatile uint8_t* g_esccData = nullptr;

static volatile uint64_t g_ticks = 0;
static uint32_t g_tbFreq = 25000000u; // default 25 MHz (QEMU mac99); queried from OF if present
static uint32_t g_decReload = 250000u;
static bm::hal::TimerHook g_timerHook = nullptr;
static bm::hal::FaultHook g_faultHook = nullptr;
static bm::hal::SavedContext* g_recoveryCtx = nullptr;
static bool g_inDivideTest = false;

static int g_mouseX = 512;
static int g_mouseY = 342;
static uint8_t g_mouseBtn = 0;

static inline bool ofwValid(uint32_t handle) {
    return handle != 0u && handle != 0xFFFFFFFFu;
}

static uint32_t ofwFindDevice(const char* path) {
    if (!g_cif) return 0u;
    uint32_t args[5] = {
        reinterpret_cast<uint32_t>("finddevice"), 1, 1,
        reinterpret_cast<uint32_t>(path), 0
    };
    if (g_cif(args) != 0) return 0u;
    return args[4];
}

static uint32_t ofwChild(uint32_t phandle) {
    if (!g_cif || !ofwValid(phandle)) return 0u;
    uint32_t args[5] = {
        reinterpret_cast<uint32_t>("child"), 1, 1,
        phandle, 0
    };
    if (g_cif(args) != 0) return 0u;
    return args[4];
}

static int ofwGetProp(uint32_t phandle, const char* name, void* buf, uint32_t bufLen) {
    if (!g_cif || !ofwValid(phandle)) return -1;
    uint32_t args[8] = {
        reinterpret_cast<uint32_t>("getprop"), 4, 1,
        phandle,
        reinterpret_cast<uint32_t>(name),
        reinterpret_cast<uint32_t>(buf),
        bufLen, 0
    };
    if (g_cif(args) != 0) return -1;
    return static_cast<int>(args[7]);
}

static void ofwWrite(uint32_t ihandle, const char* s, uint32_t len) {
    if (!g_cif || !ihandle || len == 0) return;
    uint32_t args[7] = {
        reinterpret_cast<uint32_t>("write"), 3, 1,
        ihandle, reinterpret_cast<uint32_t>(s), len, 0
    };
    g_cif(args);
}

static void esccInitFromOF() {
    // Look up mac-io base for Heathrow/KeyLargo ESCC Ch-A (classic Power Mac serial)
    uint32_t macio = ofwFindDevice("/pci/mac-io");
    if (!ofwValid(macio)) macio = ofwFindDevice("mac-io");
    if (ofwValid(macio)) {
        uint32_t regs[8] = {};
        uint32_t base = 0;
        int n = ofwGetProp(macio, "assigned-addresses", regs, sizeof(regs));
        if (n >= 12 && regs[2] != 0) {
            base = regs[2];
        } else {
            n = ofwGetProp(macio, "ranges", regs, sizeof(regs));
            if (n >= 12 && regs[2] != 0) base = regs[2];
            else base = 0x80000000u; // Power Mac Core99/mac99 default KeyLargo base
        }
        g_esccCmd  = reinterpret_cast<volatile uint8_t*>(base + 0x13020u);
        g_esccData = reinterpret_cast<volatile uint8_t*>(base + 0x13030u);
    }
}

static void esccPutc(char c) {
    if (!g_esccCmd || !g_esccData) return;
    for (int i = 0; i < 10000; ++i) {
        if ((*g_esccCmd & 0x04u) != 0) break; // TX buffer empty
    }
    *g_esccData = static_cast<uint8_t>(c);
}

static uint32_t readPVR() {
    uint32_t pvr = 0;
    __asm__ volatile("mfspr %0, 287" : "=r"(pvr));
    return pvr;
}

static const char* identifyPPCModel(uint32_t pvr) {
    uint16_t fam = static_cast<uint16_t>(pvr >> 16);
    switch (fam) {
        case 0x0008: return "PowerPC G3 (750)";
        case 0x7000: case 0x7001: case 0x7002: return "PowerPC G3 (750FX/GX)";
        case 0x000C: return "PowerPC G4 (7400)";
        case 0x800C: return "PowerPC G4 (7410)";
        case 0x8000: case 0x8001: case 0x8002: case 0x8003: case 0x8004:
            return "PowerPC G4 (7450/7447)";
        case 0x0039: case 0x003C: case 0x0044: case 0x0045:
            return "PowerPC G5 (970)";
        default: return "PowerPC (OFW)";
    }
}

static void installVectorBA(uint32_t vecAddr, void (*target)()) {
    uint32_t dst = reinterpret_cast<uint32_t>(target);
    // Single absolute PowerPC branch instruction: ba target (0x48000002 | (dst & 0x03FFFFFC))
    uint32_t ba = 0x48000002u | (dst & 0x03FFFFFCu);
    *reinterpret_cast<volatile uint32_t*>(vecAddr) = ba;
    hal_ppc_flush_icache(reinterpret_cast<const void*>(vecAddr), 32);
}

static void setDecrementer(uint32_t val) {
    __asm__ volatile("mtdec %0" : : "r"(val));
}

static uint64_t readTimebase() {
    uint32_t hi1, lo, hi2;
    do {
        __asm__ volatile("mftbu %0" : "=r"(hi1));
        __asm__ volatile("mftb %0"  : "=r"(lo));
        __asm__ volatile("mftbu %0" : "=r"(hi2));
    } while (hi1 != hi2);
    return (static_cast<uint64_t>(hi1) << 32) | lo;
}

static void setupPowerPCBATs(uint32_t fbAddr, uint32_t macioAddr) {
    // Wait: disable interrupts before updating BATs; cover 0..256 MB RAM (DBAT0/IBAT0)
    // plus 256 MB cache-inhibited guarded windows for framebuffer (DBAT1) and mac-io (DBAT2).
    // 0x7F000000 stays unmapped by any BAT so Guard Page faults reliably trigger DSI 0x300.
    constexpr uint32_t kBL256M = 0x1FFEu; // BL=0x7FF (256 MB), Vs=1, Vp=0
    uint32_t ramU = 0x00000000u | kBL256M;
    uint32_t ramL = 0x00000012u; // M=1 (coherent), PP=RW
    __asm__ volatile(
        "sync\n"
        "mtdbatu 0, %0\n"
        "mtdbatl 0, %1\n"
        "mtibatu 0, %0\n"
        "mtibatl 0, %1\n"
        "isync\n"
        : : "r"(ramU), "r"(ramL));

    if (fbAddr != 0) {
        uint32_t fbBase = fbAddr & 0xF0000000u;
        uint32_t fbU = fbBase | kBL256M;
        uint32_t fbL = fbBase | 0x002Au; // I=1 (cache-inhibited), G=1 (guarded), PP=RW
        __asm__ volatile(
            "sync\n"
            "mtdbatu 1, %0\n"
            "mtdbatl 1, %1\n"
            "isync\n"
            : : "r"(fbU), "r"(fbL));
    }
    if (macioAddr != 0 && (macioAddr & 0xF0000000u) != (fbAddr & 0xF0000000u)) {
        uint32_t ioBase = macioAddr & 0xF0000000u;
        uint32_t ioU = ioBase | kBL256M;
        uint32_t ioL = ioBase | 0x002Au;
        __asm__ volatile(
            "sync\n"
            "mtdbatu 2, %0\n"
            "mtdbatl 2, %1\n"
            "isync\n"
            : : "r"(ioU), "r"(ioL));
    }
}

static bool initDisplayFromOF(bm::hal::Framebuffer& fb, uint32_t& outFbAddr) {
    uint32_t scr = ofwFindDevice("screen");
    if (!ofwValid(scr)) scr = ofwFindDevice("/pci/ATY,Parent");
    if (!ofwValid(scr)) scr = ofwFindDevice("/pci/pci-bridge/display");
    if (!ofwValid(scr)) return false;

    uint32_t addr = 0, w = 0, h = 0, depth = 0, linebytes = 0;
    if (ofwGetProp(scr, "address", &addr, sizeof(addr)) != 4 || addr == 0) return false;
    ofwGetProp(scr, "width", &w, sizeof(w));
    ofwGetProp(scr, "height", &h, sizeof(h));
    ofwGetProp(scr, "depth", &depth, sizeof(depth));
    ofwGetProp(scr, "linebytes", &linebytes, sizeof(linebytes));
    if (w == 0 || h == 0 || (depth != 0 && depth != 32)) return false;
    if (linebytes == 0) linebytes = w * 4u;

    outFbAddr = addr;
    fb.pixels = reinterpret_cast<uint32_t*>(static_cast<uintptr_t>(addr));
    fb.width = static_cast<int>(w);
    fb.height = static_cast<int>(h);
    fb.pitchPixels = static_cast<int>(linebytes / 4u);
    bm::kprintf("[OFW] Display %ux%ux%u pitch=%uB LFB=0x%x\n", w, h, depth, linebytes, addr);
    return true;
}

} // namespace

namespace bm::hal {

bool init(int desiredWidth, int desiredHeight, Framebuffer& outFb, PlatformInfo& outInfo) {
    // Ensure 0..256 MB RAM (DBAT0/IBAT0) and 0x80000000..0x8FFFFFFF I/O (mac-io ESCC + VGA LFB)
    // are mapped immediately; 0x7F000000 remains unmapped for Guard Page DSI (0x300) testing.
    setupPowerPCBATs(0x81000000u, 0x80000000u);

    uint32_t chosen = ofwFindDevice("/chosen");
    if (ofwValid(chosen)) {
        ofwGetProp(chosen, "stdout", &g_stdoutIhandle, sizeof(g_stdoutIhandle));
    }
    esccInitFromOF();
    if (!g_esccCmd || !g_esccData) {
        // Apple Power Mac Core99 / mac99 KeyLargo ESCC Ch-A fallback
        g_esccCmd  = reinterpret_cast<volatile uint8_t*>(0x80013020u);
        g_esccData = reinterpret_cast<volatile uint8_t*>(0x80013030u);
    }

    // Read real timebase frequency from first CPU node
    uint32_t cpus = ofwFindDevice("/cpus");
    if (ofwValid(cpus)) {
        uint32_t cpu0 = ofwChild(cpus);
        if (ofwValid(cpu0)) {
            uint32_t f = 0;
            if (ofwGetProp(cpu0, "timebase-frequency", &f, sizeof(f)) == 4 && f > 1000u) {
                g_tbFreq = f;
            }
        }
    }
    g_decReload = g_tbFreq / kTimerHz;

    uint32_t pvr = readPVR();
    outInfo.platformName = "Apple Power Mac (OFW)";
    outInfo.archName = identifyPPCModel(pvr);
    outInfo.displayDriver = "Open Firmware LFB";
    outInfo.forceQuitHint = "Cmd+Opt+Esc";
    outInfo.timerHz = kTimerHz;
    outInfo.guardPageAddr = kGuardPageAddr;
    outInfo.heapStartAddr = kHeapStartAddr;
    outInfo.heapSizeBytes = kHeapTotalSize;
    outInfo.bootMagic = pvr;

    uint32_t fbAddr = 0;
    bool hasDisp = initDisplayFromOF(outFb, fbAddr);
    if (!hasDisp) {
        // OpenBIOS mac99 standard VGA BAR0 linear framebuffer fallback (1024x768x32)
        fbAddr = 0x81000000u;
        outFb.pixels = reinterpret_cast<uint32_t*>(fbAddr);
        outFb.width = desiredWidth > 0 ? desiredWidth : 1024;
        outFb.height = desiredHeight > 0 ? (desiredHeight < 768 ? 768 : desiredHeight) : 768;
        outFb.pitchPixels = outFb.width;
        hasDisp = true;
        bm::kprintf("[OFW] Using mac99 VGA LFB fallback %dx%dx32 at 0x%x (chosen=0x%x)\n",
                    outFb.width, outFb.height, fbAddr, chosen);
    }
    uint32_t macioBase = g_esccCmd ? reinterpret_cast<uint32_t>(g_esccCmd) : 0x80000000u;
    setupPowerPCBATs(fbAddr, macioBase);

    installVectorBA(0x00000300u, ppc_vec_dsi);
    installVectorBA(0x00000700u, ppc_vec_prog);
    installVectorBA(0x00000900u, ppc_vec_dec);
    setDecrementer(g_decReload);

    return hasDisp;
}

void debugPutc(char c) {
    if (c == '\n') debugPutc('\r');
    esccPutc(c);
    ofwWrite(g_stdoutIhandle, &c, 1);
}

void debugPuts(const char* s) {
    if (!s) return;
    if (g_esccCmd && g_esccData) {
        for (const char* p = s; *p; ++p) {
            if (*p == '\n') esccPutc('\r');
            esccPutc(*p);
        }
    }
    ofwWrite(g_stdoutIhandle, s, static_cast<uint32_t>(strlen(s)));
}

void beep(uint32_t, uint32_t) {}

uint64_t ticks() { return g_ticks; }
uint32_t timerHz() { return kTimerHz; }
uint64_t perfCounter() { return readTimebase(); }
uint64_t perfFreqHz() { return g_tbFreq; }

void setMouseBounds(int w, int h) { g_mouseX = w / 2; g_mouseY = h / 2; }
void getMouseState(int& x, int& y, uint8_t& buttons) {
    x = g_mouseX; y = g_mouseY; buttons = g_mouseBtn;
}

bool consumeForceQuitHotkey() { return false; }

void presentFramebuffer(const Framebuffer& fb, const uint32_t* backbuffer) {
    if (!fb.pixels || !backbuffer) return;
    if (fb.pitchPixels == fb.width) {
        memcpy(fb.pixels, backbuffer, static_cast<size_t>(fb.width * fb.height) * 4u);
    } else {
        for (int y = 0; y < fb.height; ++y) {
            memcpy(fb.pixels + y * fb.pitchPixels,
                   backbuffer + y * fb.width,
                   static_cast<size_t>(fb.width) * 4u);
        }
    }
}

void flushInstructionCache(const void* addr, size_t len) {
    hal_ppc_flush_icache(addr, len);
}

void setTimerHook(TimerHook hook) { g_timerHook = hook; }
void setFaultHook(FaultHook hook, SavedContext* recoveryCtx) {
    g_faultHook = hook;
    g_recoveryCtx = recoveryCtx;
}

int saveContext(SavedContext* ctx) { return hal_save_context(ctx->regs); }
[[noreturn]] void restoreContext(SavedContext* ctx, int val) { hal_restore_context(ctx->regs, val); }

void enableInterrupts() {
    uint32_t msr;
    __asm__ volatile("mfmsr %0; ori %0, %0, 0x8000; mtmsr %0; isync" : "=r"(msr));
}

void disableInterrupts() {
    uint32_t msr;
    __asm__ volatile("mfmsr %0; rlwinm %0, %0, 0, 17, 15; mtmsr %0; isync" : "=r"(msr));
}

void waitForInterrupt() {
    // Low-power spin until next Decrementer exception updates g_ticks
    uint64_t t = g_ticks;
    while (g_ticks == t) {}
}

[[noreturn]] void haltForever() {
    disableInterrupts();
    for (;;) {}
}

void triggerDivideFaultForTest() {
    g_inDivideTest = true;
    // PowerPC hardware divw/0 does not trap; emit explicit Program Exception (0x700)
    __asm__ volatile("twi 31, 0, 0");
    g_inDivideTest = false;
}

void triggerGuardPageFaultForTest() {
    volatile uint32_t* guard = reinterpret_cast<volatile uint32_t*>(kGuardPageAddr);
    *guard = 0xDEADBEEFu;
}

} // namespace bm::hal

extern "C" void ofw_ppc_entry(uint32_t cifPtr) {
    g_cif = reinterpret_cast<OFWCifFn>(cifPtr);
    kernel_main();
}

extern "C" void ofw_ppc_dec_handler() {
    setDecrementer(g_decReload);
    g_ticks++;
    if (g_timerHook) g_timerHook(g_ticks);
}

extern "C" int ofw_ppc_fault_handler(uint32_t kindVal, uint32_t code, uint32_t pc, uint32_t addr) {
    if (!g_faultHook || !g_recoveryCtx) {
        bm::kprintf("\n[PPC PANIC] kind=%u code=0x%x pc=0x%x addr=0x%x\n", kindVal, code, pc, addr);
        bm::hal::haltForever();
    }
    bm::hal::FaultInfo info;
    info.kind = (kindVal == 1 && !g_inDivideTest)
        ? bm::hal::FaultKind::IllegalInstruction
        : static_cast<bm::hal::FaultKind>(kindVal);
    info.code = code;
    info.pc = pc;
    info.faultAddr = addr;
    g_inDivideTest = false;
    return g_faultHook(info) ? 1 : 0;
}

extern "C" [[noreturn]] void ofw_ppc_fault_recover() {
    if (g_recoveryCtx) {
        hal_restore_context(g_recoveryCtx->regs, 1);
    }
    bm::hal::haltForever();
}
