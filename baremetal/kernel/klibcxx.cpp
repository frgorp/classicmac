// Minimal freestanding libstdc++ ABI runtime backing header-only STL containers
// (std::string, std::unordered_map, std::vector) across 64-bit & 32-bit targets.
#include "bm/kruntime.h"
#include <stddef.h>
#include <stdint.h>

extern "C" {
void* malloc(size_t);
void free(void*);
void* memcpy(void*, const void*, size_t);
void* memmove(void*, const void*, size_t);
void* memset(void*, int, size_t);
int memcmp(const void*, const void*, size_t);
double round(double);

int abs(int x) { return x < 0 ? -x : x; }
long lroundf(float x) { return static_cast<long>(round(static_cast<double>(x))); }
}

namespace {

struct RawString {
    char*  data;
    size_t length;
    union {
        char   localBuf[16];
        size_t allocatedCap;
    };

    bool isLocal() const { return data == localBuf; }
    size_t capacity() const { return isLocal() ? 15u : allocatedCap; }
};

static size_t growCap(size_t curCap, size_t need) {
    size_t next = curCap * 2u;
    if (next < need) next = need;
    if (next < 31u) next = 31u;
    return next;
}

static char* strCreateImpl(RawString*, size_t* capacity, size_t oldCap) {
    size_t cap = *capacity;
    if (cap > oldCap && cap < 2u * oldCap) cap = 2u * oldCap;
    *capacity = cap;
    return static_cast<char*>(malloc(cap + 1u));
}

static void strConstructImpl(RawString* s, size_t n, char c) {
    if (n > 15u) {
        s->data = static_cast<char*>(malloc(n + 1u));
        s->allocatedCap = n;
    } else {
        s->data = s->localBuf;
    }
    if (n > 0) memset(s->data, c, n);
    s->length = n;
    s->data[n] = '\0';
}

static RawString* strMutateImpl(RawString* s, size_t pos, size_t len1, const char* src, size_t len2) {
    size_t howMuch = s->length - pos - len1;
    size_t newLen = s->length + len2 - len1;
    size_t newCap = growCap(s->capacity(), newLen);
    char* newBuf = static_cast<char*>(malloc(newCap + 1u));
    if (pos > 0) memcpy(newBuf, s->data, pos);
    if (src && len2 > 0) memcpy(newBuf + pos, src, len2);
    if (howMuch > 0) memcpy(newBuf + pos + len2, s->data + pos + len1, howMuch);
    if (!s->isLocal()) free(s->data);
    s->data = newBuf;
    s->allocatedCap = newCap;
    s->length = newLen;
    s->data[newLen] = '\0';
    return s;
}

static RawString* strReplaceImpl(RawString* s, size_t pos, size_t len1, const char* src, size_t len2) {
    size_t oldLen = s->length;
    size_t newLen = oldLen - len1 + len2;
    if (newLen <= s->capacity()) {
        if (src && len2 > 0 && src >= s->data && src < s->data + oldLen) {
            char* tmp = static_cast<char*>(malloc(len2));
            memcpy(tmp, src, len2);
            size_t tail = oldLen - pos - len1;
            if (tail > 0) memmove(s->data + pos + len2, s->data + pos + len1, tail);
            memcpy(s->data + pos, tmp, len2);
            free(tmp);
        } else {
            size_t tail = oldLen - pos - len1;
            if (tail > 0 && len1 != len2) memmove(s->data + pos + len2, s->data + pos + len1, tail);
            if (src && len2 > 0) memcpy(s->data + pos, src, len2);
        }
        s->length = newLen;
        s->data[newLen] = '\0';
        return s;
    }
    return strMutateImpl(s, pos, len1, src, len2);
}

static RawString* strAppendImpl(RawString* s, const char* src, size_t len) {
    size_t newLen = s->length + len;
    if (newLen <= s->capacity()) {
        if (src && len > 0) memcpy(s->data + s->length, src, len);
        s->length = newLen;
        s->data[newLen] = '\0';
        return s;
    }
    return strMutateImpl(s, s->length, 0, src, len);
}

static void strEraseImpl(RawString* s, size_t pos, size_t n) {
    size_t tail = s->length - pos - n;
    if (tail > 0) memmove(s->data + pos, s->data + pos + n, tail);
    s->length -= n;
    s->data[s->length] = '\0';
}

static size_t strFindCharImpl(const RawString* s, char c, size_t pos) {
    for (size_t i = pos; i < s->length; ++i) {
        if (s->data[i] == c) return i;
    }
    return ~static_cast<size_t>(0);
}

static size_t strFindStrImpl(const RawString* s, const char* needle, size_t pos, size_t n) {
    if (n == 0) return pos <= s->length ? pos : ~static_cast<size_t>(0);
    if (pos + n > s->length) return ~static_cast<size_t>(0);
    for (size_t i = pos; i + n <= s->length; ++i) {
        if (s->data[i] == needle[0] && memcmp(s->data + i, needle, n) == 0) return i;
    }
    return ~static_cast<size_t>(0);
}

struct RehashResult {
    bool   doRehash;
    size_t newBuckets;
};

struct PrimePolicy {
    float  maxLoadFactor;
    size_t nextResize;
};

static const size_t kPrimes[] = {
    11, 23, 47, 97, 199, 409, 823, 1741, 3469, 6949,
    14033, 28411, 57557, 116731, 236897, 480881, 976369, 1982627
};

static RehashResult rehashImpl(const PrimePolicy* self, size_t nBkt, size_t nElt, size_t nIns) {
    size_t total = nElt + nIns;
    if (total <= self->nextResize) return {false, 0};
    float mlf = self->maxLoadFactor > 0.1f ? self->maxLoadFactor : 1.0f;
    size_t minBkt = static_cast<size_t>(static_cast<float>(total) / mlf) + 1u;
    size_t target = nBkt * 2u + 1u;
    if (target < minBkt) target = minBkt;
    size_t chosen = target;
    for (size_t p : kPrimes) {
        if (p >= target) { chosen = p; break; }
    }
    const_cast<PrimePolicy*>(self)->nextResize = static_cast<size_t>(static_cast<float>(chosen) * mlf);
    return {true, chosen};
}

} // namespace

extern "C" {

void _ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE9_M_assignERKS4_(
    RawString* dst, const RawString* src) {
    if (dst == src) return;
    strReplaceImpl(dst, 0, dst->length, src->data, src->length);
}

#if defined(_WIN64)
char* _ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE9_M_createERyy(RawString* s, size_t* c, size_t o) { return strCreateImpl(s, c, o); }
void _ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE12_M_constructEyc(RawString* s, size_t n, char c) { strConstructImpl(s, n, c); }
RawString* _ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE9_M_mutateEyyPKcy(RawString* s, size_t p, size_t l1, const char* src, size_t l2) { return strMutateImpl(s, p, l1, src, l2); }
RawString* _ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE10_M_replaceEyyPKcy(RawString* s, size_t p, size_t l1, const char* src, size_t l2) { return strReplaceImpl(s, p, l1, src, l2); }
RawString* _ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE9_M_appendEPKcy(RawString* s, const char* src, size_t l) { return strAppendImpl(s, src, l); }
void _ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE8_M_eraseEyy(RawString* s, size_t p, size_t n) { strEraseImpl(s, p, n); }
size_t _ZNKSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE4findEcy(const RawString* s, char c, size_t p) { return strFindCharImpl(s, c, p); }
size_t _ZNKSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE4findEPKcyy(const RawString* s, const char* n, size_t p, size_t l) { return strFindStrImpl(s, n, p, l); }
RehashResult _ZNKSt8__detail20_Prime_rehash_policy14_M_need_rehashEyyy(const PrimePolicy* s, size_t nb, size_t ne, size_t ni) { return rehashImpl(s, nb, ne, ni); }
#elif defined(__LP64__) || defined(_LP64)
char* _ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE9_M_createERmm(RawString* s, size_t* c, size_t o) { return strCreateImpl(s, c, o); }
void _ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE12_M_constructEmc(RawString* s, size_t n, char c) { strConstructImpl(s, n, c); }
RawString* _ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE9_M_mutateEmmPKcm(RawString* s, size_t p, size_t l1, const char* src, size_t l2) { return strMutateImpl(s, p, l1, src, l2); }
RawString* _ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE10_M_replaceEmmPKcm(RawString* s, size_t p, size_t l1, const char* src, size_t l2) { return strReplaceImpl(s, p, l1, src, l2); }
RawString* _ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE9_M_appendEPKcm(RawString* s, const char* src, size_t l) { return strAppendImpl(s, src, l); }
void _ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE8_M_eraseEmm(RawString* s, size_t p, size_t n) { strEraseImpl(s, p, n); }
size_t _ZNKSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE4findEcm(const RawString* s, char c, size_t p) { return strFindCharImpl(s, c, p); }
size_t _ZNKSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE4findEPKcmm(const RawString* s, const char* n, size_t p, size_t l) { return strFindStrImpl(s, n, p, l); }
RehashResult _ZNKSt8__detail20_Prime_rehash_policy14_M_need_rehashEmmm(const PrimePolicy* s, size_t nb, size_t ne, size_t ni) { return rehashImpl(s, nb, ne, ni); }
#else
char* _ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE9_M_createERjj(RawString* s, size_t* c, size_t o) { return strCreateImpl(s, c, o); }
void _ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE12_M_constructEjc(RawString* s, size_t n, char c) { strConstructImpl(s, n, c); }
RawString* _ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE9_M_mutateEjjPKcj(RawString* s, size_t p, size_t l1, const char* src, size_t l2) { return strMutateImpl(s, p, l1, src, l2); }
RawString* _ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE10_M_replaceEjjPKcj(RawString* s, size_t p, size_t l1, const char* src, size_t l2) { return strReplaceImpl(s, p, l1, src, l2); }
RawString* _ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE9_M_appendEPKcj(RawString* s, const char* src, size_t l) { return strAppendImpl(s, src, l); }
void _ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE8_M_eraseEjj(RawString* s, size_t p, size_t n) { strEraseImpl(s, p, n); }
size_t _ZNKSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE4findEcj(const RawString* s, char c, size_t p) { return strFindCharImpl(s, c, p); }
size_t _ZNKSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE4findEPKcjj(const RawString* s, const char* n, size_t p, size_t l) { return strFindStrImpl(s, n, p, l); }
RehashResult _ZNKSt8__detail20_Prime_rehash_policy14_M_need_rehashEjjj(const PrimePolicy* s, size_t nb, size_t ne, size_t ni) { return rehashImpl(s, nb, ne, ni); }
#endif

// Dead-code read-only pointers from uncalled PPCCPU formatting helper
void* _ZTVNSt7__cxx1119basic_ostringstreamIcSt11char_traitsIcESaIcEEE[8] = {};
void* _ZTVSt15basic_streambufIcSt11char_traitsIcEE[8] = {};

} // extern "C"
