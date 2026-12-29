#include "bm/kruntime.h"
#include "bm/hal.h"
#include <stdarg.h>

extern "C" {
extern void (*__init_array_start[])();
extern void (*__init_array_end[])();
void* __dso_handle = nullptr;
}

namespace bm {

void runGlobalCtors() {
    for (auto* fn = __init_array_start; fn < __init_array_end; ++fn) {
        if (*fn) (*fn)();
    }
}

// ---------------------------------------------------------------------------
// Portable Freestanding Free-List Heap (16-byte aligned blocks)
// ---------------------------------------------------------------------------
struct HeapBlock {
    size_t size;
    uint32_t free;
    uint32_t magic;
    HeapBlock* next;
    HeapBlock* prev;
};

static constexpr uint32_t kHeapMagic = 0xC1A551C1u;
static HeapBlock* g_heapHead = nullptr;
static size_t g_heapUsed = 0;
static size_t g_heapTotal = 0;

void heapInit(uintptr_t startAddr, size_t totalBytes) {
    if (g_heapHead || !startAddr || totalBytes <= sizeof(HeapBlock) + 64u) return;
    g_heapHead = reinterpret_cast<HeapBlock*>(startAddr);
    g_heapHead->size = totalBytes - sizeof(HeapBlock);
    g_heapHead->free = 1;
    g_heapHead->magic = kHeapMagic;
    g_heapHead->next = nullptr;
    g_heapHead->prev = nullptr;
    g_heapUsed = 0;
    g_heapTotal = totalBytes;
}

size_t heapUsedBytes() { return g_heapUsed; }
size_t heapFreeBytes() { return g_heapTotal > g_heapUsed ? g_heapTotal - g_heapUsed : 0; }
size_t heapTotalBytes() { return g_heapTotal; }

static size_t align16(size_t n) { return (n + 15u) & ~static_cast<size_t>(15u); }

} // namespace bm

// ---------------------------------------------------------------------------
// Portable C Library Core (mem*, str*, malloc/free, vsnprintf/snprintf, math)
// ---------------------------------------------------------------------------
extern "C" {

void* memcpy(void* dst, const void* src, size_t n) {
    auto* d = static_cast<uint8_t*>(dst);
    auto* s = static_cast<const uint8_t*>(src);
    while (n >= 8) {
        *reinterpret_cast<uint64_t*>(d) = *reinterpret_cast<const uint64_t*>(s);
        d += 8; s += 8; n -= 8;
    }
    while (n--) *d++ = *s++;
    return dst;
}

void* memmove(void* dst, const void* src, size_t n) {
    auto* d = static_cast<uint8_t*>(dst);
    auto* s = static_cast<const uint8_t*>(src);
    if (d < s) return memcpy(dst, src, n);
    if (d > s) {
        d += n; s += n;
        while (n--) *--d = *--s;
    }
    return dst;
}

void* memset(void* dst, int v, size_t n) {
    auto* d = static_cast<uint8_t*>(dst);
    uint8_t b = static_cast<uint8_t>(v);
    uint64_t q = 0x0101010101010101ULL * b;
    while (n >= 8) {
        *reinterpret_cast<uint64_t*>(d) = q;
        d += 8; n -= 8;
    }
    while (n--) *d++ = b;
    return dst;
}

int memcmp(const void* a, const void* b, size_t n) {
    auto* p = static_cast<const uint8_t*>(a);
    auto* q = static_cast<const uint8_t*>(b);
    while (n--) {
        if (*p != *q) return static_cast<int>(*p) - static_cast<int>(*q);
        ++p; ++q;
    }
    return 0;
}

const void* memchr(const void* s, int c, size_t n) {
    auto* p = static_cast<const uint8_t*>(s);
    uint8_t b = static_cast<uint8_t>(c);
    while (n--) {
        if (*p == b) return p;
        ++p;
    }
    return nullptr;
}

size_t strlen(const char* s) {
    size_t n = 0;
    while (s && s[n]) ++n;
    return n;
}

int strcmp(const char* a, const char* b) {
    while (*a && *a == *b) { ++a; ++b; }
    return static_cast<unsigned char>(*a) - static_cast<unsigned char>(*b);
}

int strncmp(const char* a, const char* b, size_t n) {
    while (n && *a && *a == *b) { ++a; ++b; --n; }
    if (n == 0) return 0;
    return static_cast<unsigned char>(*a) - static_cast<unsigned char>(*b);
}

char* strcpy(char* dst, const char* src) {
    char* r = dst;
    while ((*dst++ = *src++) != '\0') {}
    return r;
}

char* strncpy(char* dst, const char* src, size_t n) {
    size_t i = 0;
    for (; i < n && src[i]; ++i) dst[i] = src[i];
    for (; i < n; ++i) dst[i] = '\0';
    return dst;
}

const char* strchr(const char* s, int c) {
    char ch = static_cast<char>(c);
    while (*s) {
        if (*s == ch) return s;
        ++s;
    }
    return ch == '\0' ? s : nullptr;
}

void* malloc(size_t sz) {
    if (!bm::g_heapHead) return nullptr;
    if (sz == 0) sz = 16;
    size_t need = bm::align16(sz);
    for (bm::HeapBlock* b = bm::g_heapHead; b; b = b->next) {
        if (b->free && b->size >= need) {
            if (b->size >= need + sizeof(bm::HeapBlock) + 32) {
                auto* split = reinterpret_cast<bm::HeapBlock*>(
                    reinterpret_cast<uint8_t*>(b) + sizeof(bm::HeapBlock) + need);
                split->size = b->size - need - sizeof(bm::HeapBlock);
                split->free = 1;
                split->magic = bm::kHeapMagic;
                split->next = b->next;
                split->prev = b;
                if (b->next) b->next->prev = split;
                b->next = split;
                b->size = need;
            }
            b->free = 0;
            bm::g_heapUsed += b->size + sizeof(bm::HeapBlock);
            return reinterpret_cast<uint8_t*>(b) + sizeof(bm::HeapBlock);
        }
    }
    return nullptr;
}

void free(void* ptr) {
    if (!ptr) return;
    auto* b = reinterpret_cast<bm::HeapBlock*>(
        static_cast<uint8_t*>(ptr) - sizeof(bm::HeapBlock));
    if (b->magic != bm::kHeapMagic || b->free) return;
    b->free = 1;
    size_t reclaimed = b->size + sizeof(bm::HeapBlock);
    bm::g_heapUsed = bm::g_heapUsed >= reclaimed ? bm::g_heapUsed - reclaimed : 0;
    if (b->next && b->next->free) {
        b->size += sizeof(bm::HeapBlock) + b->next->size;
        b->next = b->next->next;
        if (b->next) b->next->prev = b;
    }
    if (b->prev && b->prev->free) {
        bm::HeapBlock* p = b->prev;
        p->size += sizeof(bm::HeapBlock) + b->size;
        p->next = b->next;
        if (b->next) b->next->prev = p;
    }
}

void* calloc(size_t nmemb, size_t size) {
    size_t total = nmemb * size;
    void* p = malloc(total);
    if (p) memset(p, 0, total);
    return p;
}

void* realloc(void* ptr, size_t sz) {
    if (!ptr) return malloc(sz);
    if (sz == 0) { free(ptr); return nullptr; }
    auto* b = reinterpret_cast<bm::HeapBlock*>(
        static_cast<uint8_t*>(ptr) - sizeof(bm::HeapBlock));
    if (b->magic != bm::kHeapMagic) return nullptr;
    if (b->size >= sz) return ptr;
    void* np = malloc(sz);
    if (!np) return nullptr;
    memcpy(np, ptr, b->size);
    free(ptr);
    return np;
}

[[noreturn]] void abort() {
    bm::hal::debugPuts("\n[KERNEL ABORT]\n");
    bm::hal::haltForever();
}

void __assert_fail(const char* expr, const char* file, unsigned line, const char*) {
    bm::kprintf("\n[ASSERT FAIL] %s at %s:%u\n", expr, file, line);
    abort();
}

static void outChar(char* buf, size_t cap, size_t& pos, char c) {
    if (pos + 1 < cap) buf[pos] = c;
    ++pos;
}

static void outStr(char* buf, size_t cap, size_t& pos, const char* s, int width, bool left, char pad) {
    if (!s) s = "(null)";
    int len = static_cast<int>(strlen(s));
    int pads = width > len ? width - len : 0;
    if (!left) for (int i = 0; i < pads; ++i) outChar(buf, cap, pos, pad);
    for (int i = 0; i < len; ++i) outChar(buf, cap, pos, s[i]);
    if (left) for (int i = 0; i < pads; ++i) outChar(buf, cap, pos, ' ');
}

static void outUInt(char* buf, size_t cap, size_t& pos, uint64_t val, unsigned base, bool upper,
                    int width, bool left, char pad, bool neg) {
    char tmp[32];
    const char* digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    int n = 0;
    if (val == 0) tmp[n++] = '0';
    else while (val > 0) { tmp[n++] = digits[val % base]; val /= base; }
    int total = n + (neg ? 1 : 0);
    int pads = width > total ? width - total : 0;
    if (!left && pad == ' ') for (int i = 0; i < pads; ++i) outChar(buf, cap, pos, ' ');
    if (neg) outChar(buf, cap, pos, '-');
    if (!left && pad == '0') for (int i = 0; i < pads; ++i) outChar(buf, cap, pos, '0');
    for (int i = n - 1; i >= 0; --i) outChar(buf, cap, pos, tmp[i]);
    if (left) for (int i = 0; i < pads; ++i) outChar(buf, cap, pos, ' ');
}

int vsnprintf(char* buf, size_t cap, const char* fmt, va_list ap) {
    size_t pos = 0;
    for (const char* p = fmt; *p; ++p) {
        if (*p != '%') { outChar(buf, cap, pos, *p); continue; }
        ++p;
        bool left = false;
        char pad = ' ';
        while (*p == '-' || *p == '0') {
            if (*p == '-') left = true;
            if (*p == '0') pad = '0';
            ++p;
        }
        int width = 0;
        while (*p >= '0' && *p <= '9') { width = width * 10 + (*p - '0'); ++p; }
        int prec = -1;
        if (*p == '.') {
            ++p; prec = 0;
            while (*p >= '0' && *p <= '9') { prec = prec * 10 + (*p - '0'); ++p; }
        }
        int isLong = 0;
        bool isSize = false;
        while (*p == 'l' || *p == 'z') {
            if (*p == 'z') isSize = true;
            else ++isLong;
            ++p;
        }
        if (*p == '\0') break;
        switch (*p) {
            case '%': outChar(buf, cap, pos, '%'); break;
            case 'c': outChar(buf, cap, pos, static_cast<char>(va_arg(ap, int))); break;
            case 's': outStr(buf, cap, pos, va_arg(ap, const char*), width, left, ' '); break;
            case 'd': case 'i': {
                int64_t v = (isLong >= 2) ? va_arg(ap, long long)
                          : (isLong == 1) ? static_cast<int64_t>(va_arg(ap, long))
                          : isSize        ? static_cast<int64_t>(va_arg(ap, ptrdiff_t))
                                          : static_cast<int64_t>(va_arg(ap, int));
                bool neg = v < 0;
                uint64_t u = neg ? static_cast<uint64_t>(-v) : static_cast<uint64_t>(v);
                outUInt(buf, cap, pos, u, 10, false, width, left, pad, neg);
                break;
            }
            case 'u': {
                uint64_t v = (isLong >= 2) ? va_arg(ap, unsigned long long)
                           : (isLong == 1) ? static_cast<uint64_t>(va_arg(ap, unsigned long))
                           : isSize        ? static_cast<uint64_t>(va_arg(ap, size_t))
                                           : static_cast<uint64_t>(va_arg(ap, unsigned));
                outUInt(buf, cap, pos, v, 10, false, width, left, pad, false);
                break;
            }
            case 'x': case 'X': {
                uint64_t v = (isLong >= 2) ? va_arg(ap, unsigned long long)
                           : (isLong == 1) ? static_cast<uint64_t>(va_arg(ap, unsigned long))
                           : isSize        ? static_cast<uint64_t>(va_arg(ap, size_t))
                                           : static_cast<uint64_t>(va_arg(ap, unsigned));
                outUInt(buf, cap, pos, v, 16, *p == 'X', width, left, pad, false);
                break;
            }
            case 'p': {
                uint64_t v = reinterpret_cast<uintptr_t>(va_arg(ap, void*));
                outChar(buf, cap, pos, '0'); outChar(buf, cap, pos, 'x');
                outUInt(buf, cap, pos, v, 16, false, width > 2 ? width - 2 : 0, left, '0', false);
                break;
            }
            case 'f': {
                double d = va_arg(ap, double);
                bool neg = d < 0.0;
                if (neg) d = -d;
                int dp = prec >= 0 ? prec : 2;
                if (dp > 6) dp = 6;
                uint64_t ip = static_cast<uint64_t>(d);
                double frac = d - static_cast<double>(ip);
                outUInt(buf, cap, pos, ip, 10, false, 0, false, ' ', neg);
                if (dp > 0) {
                    outChar(buf, cap, pos, '.');
                    for (int i = 0; i < dp; ++i) {
                        frac *= 10.0;
                        int dig = static_cast<int>(frac);
                        if (dig > 9) dig = 9;
                        outChar(buf, cap, pos, static_cast<char>('0' + dig));
                        frac -= dig;
                    }
                }
                break;
            }
            default:
                outChar(buf, cap, pos, '%');
                outChar(buf, cap, pos, *p);
                break;
        }
    }
    if (cap > 0) buf[pos < cap ? pos : cap - 1] = '\0';
    return static_cast<int>(pos);
}

int snprintf(char* buf, size_t cap, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int r = vsnprintf(buf, cap, fmt, ap);
    va_end(ap);
    return r;
}

int sprintf(char* buf, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int r = vsnprintf(buf, 4096, fmt, ap);
    va_end(ap);
    return r;
}

int __mingw_vsnprintf(char* buf, size_t cap, const char* fmt, va_list ap) {
    return vsnprintf(buf, cap, fmt, ap);
}

int __mingw_snprintf(char* buf, size_t cap, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int r = vsnprintf(buf, cap, fmt, ap);
    va_end(ap);
    return r;
}

int __mingw_sprintf(char* buf, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int r = vsnprintf(buf, 4096, fmt, ap);
    va_end(ap);
    return r;
}

// 100% portable C++ math helpers (zero arch-specific instructions)
double fabs(double x) { return x < 0.0 ? -x : x; }
float fabsf(float x) { return x < 0.0f ? -x : x; }
double floor(double x) {
    int64_t i = static_cast<int64_t>(x);
    return (x < static_cast<double>(i)) ? static_cast<double>(i - 1) : static_cast<double>(i);
}
float floorf(float x) { return static_cast<float>(floor(static_cast<double>(x))); }
double ceil(double x) {
    int64_t i = static_cast<int64_t>(x);
    return (x > static_cast<double>(i)) ? static_cast<double>(i + 1) : static_cast<double>(i);
}
float ceilf(float x) { return static_cast<float>(ceil(static_cast<double>(x))); }
double round(double x) { return x >= 0.0 ? floor(x + 0.5) : ceil(x - 0.5); }
float roundf(float x) { return static_cast<float>(round(static_cast<double>(x))); }
double trunc(double x) { return static_cast<double>(static_cast<int64_t>(x)); }
double rint(double x) { return round(x); }
long lrint(double x) { return static_cast<long>(round(x)); }
double sqrt(double x) {
    if (x <= 0.0) return 0.0;
    double g = x > 1.0 ? x : 1.0;
    for (int i = 0; i < 24; ++i) g = 0.5 * (g + x / g);
    return g;
}
float sqrtf(float x) { return static_cast<float>(sqrt(static_cast<double>(x))); }
double fmod(double x, double y) {
    if (y == 0.0) return 0.0;
    return x - trunc(x / y) * y;
}
double fma(double x, double y, double z) { return x * y + z; }
float fmaf(float x, float y, float z) { return x * y + z; }
double sin(double x) {
    static constexpr double kTwoPi = 6.28318530717958647692;
    x = fmod(x, kTwoPi);
    if (x > 3.14159265358979323846) x -= kTwoPi;
    if (x < -3.14159265358979323846) x += kTwoPi;
    double term = x, sum = x;
    for (int i = 1; i <= 7; ++i) {
        term *= -x * x / static_cast<double>((2 * i) * (2 * i + 1));
        sum += term;
    }
    return sum;
}
double cos(double x) { return sin(x + 1.57079632679489661923); }
float sinf(float x) { return static_cast<float>(sin(x)); }
float cosf(float x) { return static_cast<float>(cos(x)); }
double copysign(double x, double y) {
    uint64_t ux, uy;
    memcpy(&ux, &x, 8); memcpy(&uy, &y, 8);
    ux = (ux & 0x7FFFFFFFFFFFFFFFULL) | (uy & 0x8000000000000000ULL);
    memcpy(&x, &ux, 8);
    return x;
}
static double atanApprox(double z) {
    // Accurate polynomial for |z| <= 1
    double z2 = z * z;
    return z * (1.0 - z2 * (1.0 / 3.0 - z2 * (1.0 / 5.0 - z2 * (1.0 / 7.0 - z2 / 9.0))));
}
double atan2(double y, double x) {
    static constexpr double kPi = 3.14159265358979323846;
    static constexpr double kHalfPi = 1.57079632679489661923;
    if (x == 0.0) return y > 0.0 ? kHalfPi : (y < 0.0 ? -kHalfPi : 0.0);
    double ax = fabs(x), ay = fabs(y);
    double a = (ay <= ax) ? atanApprox(ay / ax) : (kHalfPi - atanApprox(ax / ay));
    if (x < 0.0) a = kPi - a;
    return y < 0.0 ? -a : a;
}
double ldexp(double x, int exp) {
    while (exp > 0) { x *= 2.0; --exp; }
    while (exp < 0) { x *= 0.5; ++exp; }
    return x;
}
double frexp(double x, int* exp) {
    int e = 0;
    double a = fabs(x);
    if (a == 0.0) { if (exp) *exp = 0; return 0.0; }
    while (a >= 1.0) { a *= 0.5; ++e; }
    while (a < 0.5) { a *= 2.0; --e; }
    if (exp) *exp = e;
    return x < 0.0 ? -a : a;
}
int __isnan(double x) { return x != x; }
int __isinf(double x) { return fabs(x) == __builtin_huge_val(); }
long time(long* t) { if (t) *t = 0; return 0; }
int64_t __time64(int64_t* t) { if (t) *t = 0; return 0; }
int64_t _time64(int64_t* t) { if (t) *t = 0; return 0; }
void* __cxa_pure_virtual() { abort(); return nullptr; }
int __cxa_atexit(void (*)(void*), void*, void*) { return 0; }
int toupper(int c) { return (c >= 'a' && c <= 'z') ? c - 32 : c; }
int tolower(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }
int isspace(int c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f'; }
int isdigit(int c) { return c >= '0' && c <= '9'; }
int isalpha(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
int isalnum(int c) { return isalpha(c) || isdigit(c); }
long strtol(const char* s, char** end, int base) {
    while (isspace(*s)) ++s;
    bool neg = false;
    if (*s == '-') { neg = true; ++s; }
    else if (*s == '+') ++s;
    if (base == 0) base = 10;
    long v = 0;
    while (*s) {
        int d = -1;
        if (*s >= '0' && *s <= '9') d = *s - '0';
        else if (*s >= 'a' && *s <= 'f') d = 10 + *s - 'a';
        else if (*s >= 'A' && *s <= 'F') d = 10 + *s - 'A';
        if (d < 0 || d >= base) break;
        v = v * base + d;
        ++s;
    }
    if (end) *end = const_cast<char*>(s);
    return neg ? -v : v;
}

} // extern "C"

void bm::kprintf(const char* fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    hal::debugPuts(buf);
}

void* operator new(size_t sz) { return malloc(sz); }
void* operator new[](size_t sz) { return malloc(sz); }
void operator delete(void* p) noexcept { free(p); }
void operator delete[](void* p) noexcept { free(p); }
void operator delete(void* p, size_t) noexcept { free(p); }
void operator delete[](void* p, size_t) noexcept { free(p); }

namespace std {
[[noreturn]] void __throw_bad_alloc() { bm::hal::debugPuts("[BAD_ALLOC]\n"); abort(); }
[[noreturn]] void __throw_bad_array_new_length() { bm::hal::debugPuts("[BAD_ARRAY_NEW]\n"); abort(); }
[[noreturn]] void __throw_length_error(const char* m) { bm::kprintf("[LEN_ERR] %s\n", m); abort(); }
[[noreturn]] void __throw_out_of_range(const char* m) { bm::kprintf("[OOR] %s\n", m); abort(); }
[[noreturn]] void __throw_out_of_range_fmt(const char* m, ...) { bm::kprintf("[OOR] %s\n", m); abort(); }
[[noreturn]] void __throw_logic_error(const char* m) { bm::kprintf("[LOGIC] %s\n", m); abort(); }
[[noreturn]] void __throw_invalid_argument(const char* m) { bm::kprintf("[INVARG] %s\n", m); abort(); }
[[noreturn]] void __throw_bad_function_call() { bm::hal::debugPuts("[BAD_FN]\n"); abort(); }
[[noreturn]] void __throw_runtime_error(const char* m) { bm::kprintf("[RUNTIME] %s\n", m); abort(); }
void terminate() noexcept { bm::hal::debugPuts("[TERMINATE]\n"); abort(); }
} // namespace std
