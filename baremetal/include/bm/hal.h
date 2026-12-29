#pragma once
#include <stddef.h>
#include <stdint.h>

namespace bm::hal {

enum class FaultKind : uint8_t {
    Unknown = 0,
    DivideByZero = 1,
    IllegalInstruction = 2,
    GeneralProtection = 3,
    PageFault = 4,
    AlignmentFault = 5
};

inline const char* faultKindName(FaultKind k) {
    switch (k) {
        case FaultKind::DivideByZero:       return "DivideByZero";
        case FaultKind::IllegalInstruction: return "IllegalInstruction";
        case FaultKind::GeneralProtection:  return "GeneralProtection";
        case FaultKind::PageFault:          return "PageFault";
        case FaultKind::AlignmentFault:     return "AlignmentFault";
        default:                            return "Unknown";
    }
}

struct FaultInfo {
    FaultKind kind = FaultKind::Unknown;
    uint64_t code = 0;
    uint64_t pc = 0;
    uint64_t faultAddr = 0;
};

// Sized to hold callee-saved state across x86_64, AArch64, and PowerPC ABIs.
struct SavedContext {
    uint64_t regs[24] = {};
};

struct PlatformInfo {
    const char* platformName = "Unknown Platform";
    const char* archName = "unknown";
    const char* displayDriver = "none";
    const char* forceQuitHint = "Force Quit";
    uint32_t timerHz = 100;
    uintptr_t guardPageAddr = 0;
    uintptr_t heapStartAddr = 0;
    size_t heapSizeBytes = 0;
    uint64_t bootMagic = 0;
};

struct Framebuffer {
    uint32_t* pixels = nullptr;
    int width = 1024;
    int height = 684;
    int pitchPixels = 1024;
};

using TimerHook = void (*)(uint64_t ticks);
using FaultHook = bool (*)(const FaultInfo& info);

// Platform lifecycle & hardware abstraction (implemented per BSP under platform/<name>/)
bool init(int desiredWidth, int desiredHeight, Framebuffer& outFb, PlatformInfo& outInfo);
void debugPutc(char c);
void debugPuts(const char* s);
void beep(uint32_t freqHz, uint32_t durationMs);

uint64_t ticks();
uint32_t timerHz();
uint64_t perfCounter();
uint64_t perfFreqHz(); // 0 if unknown/uncalibrated

void setMouseBounds(int w, int h);
void getMouseState(int& x, int& y, uint8_t& buttons);
bool consumeForceQuitHotkey();

void presentFramebuffer(const Framebuffer& fb, const uint32_t* backbuffer);
void flushInstructionCache(const void* addr, size_t len);

void setTimerHook(TimerHook hook);
void setFaultHook(FaultHook hook, SavedContext* recoveryCtx);

// Portable non-local control flow for hardware exception unwind
int saveContext(SavedContext* ctx);
[[noreturn]] void restoreContext(SavedContext* ctx, int val);

void enableInterrupts();
void disableInterrupts();
void waitForInterrupt();
[[noreturn]] void haltForever();

// Self-test fault probes implemented by each platform BSP
void triggerDivideFaultForTest();
void triggerGuardPageFaultForTest();

} // namespace bm::hal
