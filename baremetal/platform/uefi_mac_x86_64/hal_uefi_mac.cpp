// Intel Mac / MacBook UEFI (BOOTX64.EFI) BSP implementing bm::hal::*.
// Clean-room UEFI 2.x ABI (no gnu-efi dependency): queries EFI GOP linear framebuffer,
// allocates 128 MB heap + unmapped 4 KB Guard Page via Boot Services, calls
// ExitBootServices(), installs own GDT/4-level page tables/IDT/PIC/PIT/PS2/COM1,
// and boots the unmodified ClassicMac bare-metal kernel.
#include "bm/hal.h"
#include "bm/kruntime.h"
#include <string.h>

extern "C" {
void kernel_main();
extern uint64_t uefi_isr_stub_table[48];
extern uint8_t uefi_stack_top[];
int hal_save_context(uint64_t regs[24]);
[[noreturn]] void hal_restore_context(uint64_t regs[24], int val);
[[noreturn]] void uefi_switch_gdt_and_run(void* gdtPtr, uint64_t newStackTop, void (*fn)());
void uefi_mac_fault_trampoline();
}

namespace {

// ---------------------------------------------------------------------------
// Minimal clean-room UEFI 2.x structures (Microsoft x64 ABI)
// ---------------------------------------------------------------------------
using EFI_HANDLE = void*;
using EFI_STATUS = uint64_t;
using EFI_PHYSICAL_ADDRESS = uint64_t;

static constexpr EFI_STATUS EFI_SUCCESS = 0;
static constexpr uint32_t kAllocateAnyPages = 0;
static constexpr uint32_t kEfiLoaderData = 2;

struct EFI_GUID {
    uint32_t Data1;
    uint16_t Data2;
    uint16_t Data3;
    uint8_t  Data4[8];
};

struct EFI_TABLE_HEADER {
    uint64_t Signature;
    uint32_t Revision;
    uint32_t HeaderSize;
    uint32_t CRC32;
    uint32_t Reserved;
};

struct EFI_MEMORY_DESCRIPTOR {
    uint32_t Type;
    uint32_t Pad;
    EFI_PHYSICAL_ADDRESS PhysicalStart;
    uint64_t VirtualStart;
    uint64_t NumberOfPages;
    uint64_t Attribute;
};

struct EFI_GRAPHICS_OUTPUT_MODE_INFORMATION {
    uint32_t Version;
    uint32_t HorizontalResolution;
    uint32_t VerticalResolution;
    uint32_t PixelFormat; // 0=RGBX, 1=BGRX, 2=BitMask, 3=BltOnly
    uint32_t PixelMask[4];
    uint32_t PixelsPerScanLine;
};

struct EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE {
    uint32_t MaxMode;
    uint32_t Mode;
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION* Info;
    uint64_t SizeOfInfo;
    EFI_PHYSICAL_ADDRESS FrameBufferBase;
    uint64_t FrameBufferSize;
};

struct EFI_GRAPHICS_OUTPUT_PROTOCOL {
    EFI_STATUS (*QueryMode)(EFI_GRAPHICS_OUTPUT_PROTOCOL*, uint32_t, uint64_t*,
                            EFI_GRAPHICS_OUTPUT_MODE_INFORMATION**);
    EFI_STATUS (*SetMode)(EFI_GRAPHICS_OUTPUT_PROTOCOL*, uint32_t);
    void* Blt;
    EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE* Mode;
};

struct EFI_BOOT_SERVICES {
    EFI_TABLE_HEADER Hdr;
    void* RaiseTPL;
    void* RestoreTPL;
    EFI_STATUS (*AllocatePages)(uint32_t Type, uint32_t MemoryType, uint64_t Pages,
                                EFI_PHYSICAL_ADDRESS* Memory);
    EFI_STATUS (*FreePages)(EFI_PHYSICAL_ADDRESS Memory, uint64_t Pages);
    EFI_STATUS (*GetMemoryMap)(uint64_t* MemoryMapSize, EFI_MEMORY_DESCRIPTOR* MemoryMap,
                               uint64_t* MapKey, uint64_t* DescriptorSize, uint32_t* DescriptorVersion);
    EFI_STATUS (*AllocatePool)(uint32_t PoolType, uint64_t Size, void** Buffer);
    EFI_STATUS (*FreePool)(void* Buffer);
    void* CreateEvent;
    void* SetTimer;
    void* WaitForEvent;
    void* SignalEvent;
    void* CloseEvent;
    void* CheckEvent;
    void* InstallProtocolInterface;
    void* ReinstallProtocolInterface;
    void* UninstallProtocolInterface;
    EFI_STATUS (*HandleProtocol)(EFI_HANDLE Handle, const EFI_GUID* Protocol, void** Interface);
    void* Reserved;
    void* RegisterProtocolNotify;
    void* LocateHandle;
    void* LocateDevicePath;
    void* InstallConfigurationTable;
    void* LoadImage;
    void* StartImage;
    void* Exit;
    void* UnloadImage;
    EFI_STATUS (*ExitBootServices)(EFI_HANDLE ImageHandle, uint64_t MapKey);
    void* GetNextMonotonicCount;
    void* Stall;
    void* SetWatchdogTimer;
    void* ConnectController;
    void* DisconnectController;
    void* OpenProtocol;
    void* CloseProtocol;
    void* OpenProtocolInformation;
    void* ProtocolsPerHandle;
    void* LocateHandleBuffer;
    EFI_STATUS (*LocateProtocol)(const EFI_GUID* Protocol, void* Registration, void** Interface);
};

struct EFI_SYSTEM_TABLE {
    EFI_TABLE_HEADER Hdr;
    uint16_t* FirmwareVendor;
    uint32_t FirmwareRevision;
    uint32_t Pad;
    EFI_HANDLE ConsoleInHandle;
    void* ConIn;
    EFI_HANDLE ConsoleOutHandle;
    void* ConOut;
    EFI_HANDLE StandardErrorHandle;
    void* StdErr;
    void* RuntimeServices;
    EFI_BOOT_SERVICES* BootServices;
};

static const EFI_GUID kGopGuid = {
    0x9042A9DEu, 0x23DCu, 0x4A38u,
    {0x96u, 0xFBu, 0x7Au, 0xDEu, 0xD0u, 0x80u, 0x51u, 0x6Au}
};

// ---------------------------------------------------------------------------
// Bare-metal x86_64 state after ExitBootServices()
// ---------------------------------------------------------------------------
static constexpr size_t   kHeapTotalSize = 128ULL * 1024ULL * 1024ULL;
static constexpr uint32_t kTimerHz = 100u;

struct __attribute__((packed)) IDTEntry {
    uint16_t offset_lo;
    uint16_t selector;
    uint8_t  ist;
    uint8_t  type_attr;
    uint16_t offset_mid;
    uint32_t offset_hi;
    uint32_t zero;
};

struct __attribute__((packed)) DescTablePtr {
    uint16_t limit;
    uint64_t base;
};

struct InterruptFrame {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rbp, rdi, rsi, rdx, rcx, rbx, rax;
    uint64_t vector, err_code;
    uint64_t rip, cs, rflags, rsp, ss;
};

static const uint64_t g_gdt64[3] = {
    0x0000000000000000ULL,
    0x00AF9A000000FFFFULL, // 0x08: 64-bit code
    0x00CF92000000FFFFULL, // 0x10: 64-bit data
};

static DescTablePtr g_gdtPtr{};
static IDTEntry g_idt[256];

static uint64_t g_heapPhys = 0;
static uint64_t g_guardPhys = 0;
static uint64_t g_ptPoolPhys = 0;
static uint64_t g_fbPhys = 0;
static int      g_fbW = 1024;
static int      g_fbH = 768;
static int      g_fbPitch = 1024;
static bool     g_fbSwapRB = false;
static bool     g_hasFb = false;
static uint32_t g_efiRev = 0;

static volatile uint64_t g_pitTicks = 0;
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
static int g_mouseMaxH = 768;
static uint8_t g_mouseCycle = 0;
static int8_t g_mousePkt[3] = {0, 0, 0};

static inline void outb(uint16_t port, uint8_t val) {
    __asm__ volatile("outb %0, %1" : : "a"(val), "Nd"(port));
}
static inline uint8_t inb(uint16_t port) {
    uint8_t ret;
    __asm__ volatile("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}
static inline void ioWait() { outb(0x80, 0); }

static inline uint64_t readCR2() {
    uint64_t v;
    __asm__ volatile("mov %%cr2, %0" : "=r"(v));
    return v;
}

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
        uint64_t addr = uefi_isr_stub_table[i];
        g_idt[i].offset_lo  = static_cast<uint16_t>(addr & 0xFFFFu);
        g_idt[i].selector   = 0x08;
        g_idt[i].ist        = 0;
        g_idt[i].type_attr  = 0x8E;
        g_idt[i].offset_mid = static_cast<uint16_t>((addr >> 16) & 0xFFFFu);
        g_idt[i].offset_hi  = static_cast<uint32_t>((addr >> 32) & 0xFFFFFFFFu);
        g_idt[i].zero       = 0;
    }
    DescTablePtr ptr{sizeof(g_idt) - 1, reinterpret_cast<uint64_t>(g_idt)};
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

static void setupIdentityPageTablesWithGuard() {
    if (!g_ptPoolPhys) return;
    // Pool holds: pml4(1), pdpt(1), pd[0..7](8 -> 8 GB identity), pt_guard(1) = 11 pages
    uint64_t* pml4 = reinterpret_cast<uint64_t*>(g_ptPoolPhys);
    memset(pml4, 0, 12u * 4096u);
    uint64_t* pdpt = pml4 + 512;
    uint64_t* pds  = pdpt + 512; // 8 * 512 = 4096 qwords (covers 0..8 GB)
    uint64_t* ptGuard = pds + 8 * 512;

    pml4[0] = reinterpret_cast<uint64_t>(pdpt) | 0x03ULL;
    for (uint64_t g = 0; g < 8; ++g) {
        uint64_t* pd = pds + g * 512;
        pdpt[g] = reinterpret_cast<uint64_t>(pd) | 0x03ULL;
        for (uint64_t i = 0; i < 512; ++i) {
            uint64_t addr = (g << 30) | (i << 21);
            pd[i] = addr | 0x83ULL; // P | RW | PS (2 MB huge page)
        }
    }

    // Split the 2 MB page containing g_guardPhys into 512 x 4 KB PTEs and unmap g_guardPhys
    if (g_guardPhys != 0 && g_guardPhys < (8ULL << 30)) {
        uint64_t gbIdx = g_guardPhys >> 30;
        uint64_t pdIdx = (g_guardPhys >> 21) & 0x1FFULL;
        uint64_t ptIdx = (g_guardPhys >> 12) & 0x1FFULL;
        uint64_t base2M = g_guardPhys & ~0x1FFFFFULL;
        for (uint64_t i = 0; i < 512; ++i) {
            if (i == ptIdx) {
                ptGuard[i] = 0; // unmapped -> #PF vector 14 with CR2 == g_guardPhys
            } else {
                ptGuard[i] = (base2M + (i << 12)) | 0x03ULL;
            }
        }
        pds[gbIdx * 512 + pdIdx] = reinterpret_cast<uint64_t>(ptGuard) | 0x03ULL;
    }

    uint64_t cr3 = reinterpret_cast<uint64_t>(pml4);
    __asm__ volatile("mov %0, %%cr3" : : "r"(cr3) : "memory");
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

static void uefi_after_stack_switch() {
    setupIdentityPageTablesWithGuard();
    serialInit();
    idtInit();
    picInit();
    pitInit();
    ps2Init();
    kernel_main();
    bm::hal::haltForever();
}

} // namespace

namespace bm::hal {

bool init(int desiredWidth, int desiredHeight, Framebuffer& outFb, PlatformInfo& outInfo) {
    (void)desiredWidth;
    (void)desiredHeight;
    outInfo.platformName = "Intel Mac (UEFI GOP)";
    outInfo.archName = "x86_64";
    outInfo.displayDriver = "UEFI GOP LFB";
    outInfo.forceQuitHint = "Cmd+Opt+Esc";
    outInfo.timerHz = kTimerHz;
    outInfo.guardPageAddr = static_cast<uintptr_t>(g_guardPhys);
    outInfo.heapStartAddr = static_cast<uintptr_t>(g_heapPhys);
    outInfo.heapSizeBytes = kHeapTotalSize;
    outInfo.bootMagic = g_efiRev;

    outFb.pixels = reinterpret_cast<uint32_t*>(static_cast<uintptr_t>(g_fbPhys));
    outFb.width = g_fbW;
    outFb.height = g_fbH;
    outFb.pitchPixels = g_fbPitch;

    bm::kprintf("[UEFI] GOP %dx%dx32 pitch=%dpx swapRB=%d LFB=0x%lx Guard=0x%lx Heap=0x%lx\n",
                g_fbW, g_fbH, g_fbPitch, g_fbSwapRB ? 1 : 0,
                static_cast<unsigned long>(g_fbPhys),
                static_cast<unsigned long>(g_guardPhys),
                static_cast<unsigned long>(g_heapPhys));
    return g_hasFb;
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

void setMouseBounds(int w, int h) { g_mouseMaxW = w; g_mouseMaxH = h; g_mouseX = w / 2; g_mouseY = h / 2; }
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
    volatile uint32_t* guard = reinterpret_cast<volatile uint32_t*>(static_cast<uintptr_t>(g_guardPhys));
    *guard = 0xDEADBEEFu;
}

} // namespace bm::hal

extern "C" EFI_STATUS efi_main(EFI_HANDLE imageHandle, EFI_SYSTEM_TABLE* st) {
    if (!st || !st->BootServices) return 1;
    auto* bs = st->BootServices;
    g_efiRev = st->Hdr.Revision;

    // 1. Locate UEFI Graphics Output Protocol (GOP) and prefer 1024x768 (or 1024x684)
    EFI_GRAPHICS_OUTPUT_PROTOCOL* gop = nullptr;
    if (bs->LocateProtocol(&kGopGuid, nullptr, reinterpret_cast<void**>(&gop)) == EFI_SUCCESS && gop && gop->Mode) {
        uint32_t bestMode = gop->Mode->Mode;
        bool foundExact = false;
        for (uint32_t m = 0; m < gop->Mode->MaxMode; ++m) {
            EFI_GRAPHICS_OUTPUT_MODE_INFORMATION* info = nullptr;
            uint64_t sz = 0;
            if (gop->QueryMode(gop, m, &sz, &info) != EFI_SUCCESS || !info) continue;
            if (info->PixelFormat > 1) continue; // RGBX or BGRX only
            if (info->HorizontalResolution == 1024 && info->VerticalResolution == 768) {
                bestMode = m;
                foundExact = true;
                break;
            }
            if (!foundExact && info->HorizontalResolution == 1024 && info->VerticalResolution == 684) {
                bestMode = m;
                foundExact = true;
            }
        }
        if (bestMode != gop->Mode->Mode) gop->SetMode(gop, bestMode);
        if (gop->Mode->Info && gop->Mode->FrameBufferBase != 0 && gop->Mode->Info->PixelFormat <= 1) {
            g_fbPhys = gop->Mode->FrameBufferBase;
            g_fbW = static_cast<int>(gop->Mode->Info->HorizontalResolution);
            g_fbH = static_cast<int>(gop->Mode->Info->VerticalResolution);
            g_fbPitch = static_cast<int>(gop->Mode->Info->PixelsPerScanLine);
            g_fbSwapRB = (gop->Mode->Info->PixelFormat == 0); // RGBX -> swap R/B vs 0x00RRGGBB
            g_hasFb = true;
        }
    }

    // 2. Allocate 128 MB heap, 1 unmapped 4 KB Guard Page, and 12 pages for page tables
    uint64_t heapPages = kHeapTotalSize / 4096u;
    bs->AllocatePages(kAllocateAnyPages, kEfiLoaderData, heapPages, &g_heapPhys);
    bs->AllocatePages(kAllocateAnyPages, kEfiLoaderData, 1, &g_guardPhys);
    bs->AllocatePages(kAllocateAnyPages, kEfiLoaderData, 12, &g_ptPoolPhys);

    // 3. Allocate memory map buffer and exit UEFI Boot Services (retry once if mapKey changed)
    static uint8_t mmapBuf[65536];
    for (int attempt = 0; attempt < 4; ++attempt) {
        uint64_t mapSize = sizeof(mmapBuf);
        uint64_t mapKey = 0;
        uint64_t descSize = 0;
        uint32_t descVer = 0;
        EFI_STATUS s = bs->GetMemoryMap(&mapSize, reinterpret_cast<EFI_MEMORY_DESCRIPTOR*>(mmapBuf),
                                        &mapKey, &descSize, &descVer);
        if (s != EFI_SUCCESS) continue;
        if (bs->ExitBootServices(imageHandle, mapKey) == EFI_SUCCESS) break;
    }

    // 4. Take full bare-metal ownership: GDT + dedicated 128 KB stack -> kernel_main()
    g_gdtPtr.limit = sizeof(g_gdt64) - 1;
    g_gdtPtr.base = reinterpret_cast<uint64_t>(g_gdt64);
    uefi_switch_gdt_and_run(&g_gdtPtr, reinterpret_cast<uint64_t>(uefi_stack_top),
                            &uefi_after_stack_switch);
}

extern "C" [[noreturn]] void uefi_mac_fault_recover() {
    if (g_recoveryCtx) {
        hal_restore_context(g_recoveryCtx->regs, 1);
    }
    bm::hal::haltForever();
}

extern "C" void uefi_mac_isr_dispatch(InterruptFrame* frame) {
    uint64_t vec = frame->vector;
    if (vec < 32) {
        bm::hal::FaultInfo info;
        info.kind = mapX86Vector(vec);
        info.code = frame->err_code;
        info.pc = frame->rip;
        info.faultAddr = (vec == 14) ? readCR2() : 0;
        if (g_faultHook && g_recoveryCtx && g_faultHook(info)) {
            frame->rip = reinterpret_cast<uint64_t>(&uefi_mac_fault_trampoline);
            frame->rsp = g_recoveryCtx->regs[8] & ~0xFULL; // saved caller RSP in MS ABI save slot 8
            frame->rflags |= 0x200ULL;
            return;
        }
        bm::kprintf("\n[UEFI PANIC] vec=%lu err=0x%lx rip=0x%lx cr2=0x%lx\n",
                    static_cast<unsigned long>(vec),
                    static_cast<unsigned long>(frame->err_code),
                    static_cast<unsigned long>(frame->rip),
                    static_cast<unsigned long>(info.faultAddr));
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
