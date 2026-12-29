#include "bm/sandbox.h"
#include "bm/hal.h"

namespace bm {

static AppSandbox* g_activeSandbox = nullptr;

static void sandboxTimerHook(uint64_t ticks) {
    if (g_activeSandbox) {
        g_activeSandbox->onTimerTick(ticks);
    }
}

static bool sandboxFaultHook(const hal::FaultInfo& info) {
    if (!g_activeSandbox) return false;
    g_activeSandbox->recordFault(info);
    return true;
}

void sandboxInit() {
    hal::setTimerHook(sandboxTimerHook);
}

bool sandboxRunIsolated(AppSandbox& sb, SandboxFn fn, void* ctx) {
    sb.fault = {};
    sb.beginSlice(hal::ticks());
    g_activeSandbox = &sb;
    hal::setFaultHook(sandboxFaultHook, &sb.recovery);
    if (hal::saveContext(&sb.recovery) == 0) {
        fn(&sb, ctx);
        hal::setFaultHook(nullptr, nullptr);
        g_activeSandbox = nullptr;
        if (sb.state == SandboxState::Running) {
            sb.state = SandboxState::Exited;
        }
        return sb.state == SandboxState::Exited;
    }
    // Recovered cleanly via platform HAL exception unwind into sb.recovery
    hal::setFaultHook(nullptr, nullptr);
    g_activeSandbox = nullptr;
    return false;
}

} // namespace bm
