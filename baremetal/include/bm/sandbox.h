#pragma once
#include "hal.h"
#include <stdint.h>

namespace bm {

enum class SandboxState : uint8_t {
    Ready = 0,
    Running = 1,
    NotResponding = 2,
    Faulted = 3,
    ForceQuit = 4,
    Exited = 5
};

inline const char* sandboxStateName(SandboxState s) {
    switch (s) {
        case SandboxState::Ready:         return "READY";
        case SandboxState::Running:       return "RUNNING";
        case SandboxState::NotResponding: return "NOT RESPONDING";
        case SandboxState::Faulted:       return "FAULTED";
        case SandboxState::ForceQuit:     return "FORCE QUIT";
        case SandboxState::Exited:        return "EXITED";
    }
    return "UNKNOWN";
}

struct FaultRecord {
    bool valid = false;
    hal::FaultKind kind = hal::FaultKind::Unknown;
    uint64_t code = 0;
    uint64_t pc = 0;
    uint64_t faultAddr = 0;
};

struct SandboxPolicy {
    uint64_t watchdogTicks = 4; // e.g. 40 ms @ 100 Hz timer
    uint32_t maxArenaBytes = 12u * 1024u * 1024u;
};

struct AppSandbox {
    const char* name = "Untitled";
    SandboxState state = SandboxState::Ready;
    SandboxPolicy policy;
    uint64_t sliceStartTick = 0;
    uint64_t ticksUsed = 0;
    uint64_t preemptCount = 0;
    uint32_t arenaBytes = 0;
    hal::SavedContext recovery;
    FaultRecord fault;
    volatile bool preemptRequested = false;

    void beginSlice(uint64_t nowTick) {
        state = SandboxState::Running;
        sliceStartTick = nowTick;
        preemptRequested = false;
    }

    // Called from hardware timer hook (or host unit tests) to enforce watchdog preemption.
    bool onTimerTick(uint64_t nowTick) {
        if (state != SandboxState::Running) return false;
        uint64_t elapsed = (nowTick >= sliceStartTick) ? (nowTick - sliceStartTick) : 0;
        ticksUsed = elapsed;
        if (elapsed >= policy.watchdogTicks) {
            state = SandboxState::NotResponding;
            preemptRequested = true;
            preemptCount++;
            return true;
        }
        return false;
    }

    void recordFault(const hal::FaultInfo& info) {
        fault.valid = true;
        fault.kind = info.kind;
        fault.code = info.code;
        fault.pc = info.pc;
        fault.faultAddr = info.faultAddr;
        state = SandboxState::Faulted;
        preemptRequested = true;
    }

    uint32_t forceQuitAndReclaim() {
        uint32_t reclaimed = arenaBytes;
        arenaBytes = 0;
        preemptRequested = false;
        if (state == SandboxState::Running || state == SandboxState::NotResponding) {
            state = SandboxState::ForceQuit;
        }
        return reclaimed;
    }
};

#ifdef CLASSICMAC_BAREMETAL
void sandboxInit();
using SandboxFn = void (*)(AppSandbox* sb, void* ctx);
// Runs fn inside hardware fault + preemptive timer watchdog isolation.
// Returns true if fn finished cleanly, false if faulted or preempted.
bool sandboxRunIsolated(AppSandbox& sb, SandboxFn fn, void* ctx);
#endif

} // namespace bm
