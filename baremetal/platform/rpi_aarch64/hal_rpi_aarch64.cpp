// Porting skeleton: Raspberry Pi 4/5 (AArch64) BSP implementing bm::hal::*.
// Zero kernel changes required — replace each TODO with BCM2711/BCM2712 MMIO.
#include "bm/hal.h"

namespace bm::hal {

static uint64_t g_ticks = 0;

bool init(int desiredWidth, int desiredHeight, Framebuffer& outFb, PlatformInfo& outInfo) {
    // TODO: Init PL011 UART0 (0xFE201000), MMU with unmapped Guard Page, GIC-400,
    //       ARM Generic Timer (100 Hz), and VideoCore Mailbox linear ARGB FB.
    outInfo.platformName = "Raspberry Pi (AArch64)";
    outInfo.archName = "aarch64";
    outInfo.displayDriver = "VideoCore Mailbox FB";
    outInfo.forceQuitHint = "Ctrl+Alt+Esc";
    outInfo.timerHz = 100;
    outInfo.guardPageAddr = 0x00E00000ULL;
    outInfo.heapStartAddr = 0x02000000ULL;
    outInfo.heapSizeBytes = 128ULL * 1024ULL * 1024ULL;
    outFb = {nullptr, desiredWidth, desiredHeight, desiredWidth};
    return false;
}

void debugPutc(char) {}
void debugPuts(const char*) {}
void beep(uint32_t, uint32_t) {}
uint64_t ticks() { return g_ticks; }
uint32_t timerHz() { return 100; }
uint64_t perfCounter() { return 0; } // TODO: mrs x0, cntvct_el0
void setMouseBounds(int, int) {}
void getMouseState(int& x, int& y, uint8_t& buttons) { x = 0; y = 0; buttons = 0; }
bool consumeForceQuitHotkey() { return false; }
void presentFramebuffer(const Framebuffer&, const uint32_t*) {}
void flushInstructionCache(const void*, size_t) {}
void setTimerHook(TimerHook) {}
void setFaultHook(FaultHook, SavedContext*) {}
int saveContext(SavedContext*) { return 0; }
[[noreturn]] void restoreContext(SavedContext*, int) { haltForever(); }
void enableInterrupts() {}
void disableInterrupts() {}
void waitForInterrupt() {}
[[noreturn]] void haltForever() { for (;;) {} }
void triggerDivideFaultForTest() {}
void triggerGuardPageFaultForTest() {}

} // namespace bm::hal
