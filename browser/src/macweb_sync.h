#pragma once

// =========================================================================
// Threading shim for MacWeb
// =========================================================================
// Linux / Windows builds use real std::thread / std::mutex for background
// HTTP fetches and image decoding.
//
// Classic Mac OS (Retro68 PowerPC / 68k) has no preemptive threads, so the
// port is built with -DMACWEB_NO_THREADS. In that mode these types become
// no-ops and WebEngine fetches pages and images synchronously from poll().

#if defined(MACWEB_NO_THREADS)

namespace mac {
namespace sync {

struct mutex {
    void lock() {}
    void unlock() {}
    bool try_lock() { return true; }
};

template <class M>
struct lock_guard {
    explicit lock_guard(M&) {}
};

template <class M>
struct unique_lock {
    explicit unique_lock(M&) {}
    void lock() {}
    void unlock() {}
};

struct condition_variable {
    void notify_one() {}
    void notify_all() {}
    template <class L, class P>
    void wait(L&, P) {}
};

} // namespace sync
} // namespace mac

#else

#include <condition_variable>
#include <mutex>
#include <thread>

namespace mac {
namespace sync {
using std::condition_variable;
using std::lock_guard;
using std::mutex;
using std::unique_lock;
} // namespace sync
} // namespace mac

#endif
