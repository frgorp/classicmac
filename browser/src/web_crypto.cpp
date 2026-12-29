// Pure-C++ Web Crypto (SHA/HMAC/PBKDF2/HKDF/AES-GCM/CBC/CTR/KW) & DEFLATE/gzip/zlib
#include "web_internal.h"

namespace mac {

// Pure C++ SHA-1 / SHA-256 / SHA-384 / SHA-512 (FIPS 180-4) for crypto.subtle.digest
// Byte-oriented big-endian word assembly keeps this correct on x86, PowerPC & 68k alike.
// =========================================================================
static std::vector<uint8_t> shaPadMessage(const uint8_t* data, size_t len, size_t blockBytes) {
    const size_t lenFieldBytes = (blockBytes == 128) ? 16u : 8u;
    std::vector<uint8_t> msg(data, data + len);
    msg.push_back(0x80);
    while ((msg.size() + lenFieldBytes) % blockBytes != 0) msg.push_back(0);
    const uint64_t bitLen = static_cast<uint64_t>(len) * 8u;
    for (size_t i = 0; i + 8 < lenFieldBytes; ++i) msg.push_back(0);
    for (int i = 7; i >= 0; --i) msg.push_back(static_cast<uint8_t>((bitLen >> (i * 8)) & 0xFFu));
    return msg;
}

static inline uint32_t shaRotl32(uint32_t x, int n) { return (x << n) | (x >> (32 - n)); }
static inline uint32_t shaRotr32(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
static inline uint64_t shaRotr64(uint64_t x, int n) { return (x >> n) | (x << (64 - n)); }

static std::vector<uint8_t> computeSha1(const uint8_t* data, size_t len) {
    std::vector<uint8_t> msg = shaPadMessage(data, len, 64);
    uint32_t h[5] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};
    uint32_t w[80];
    for (size_t off = 0; off < msg.size(); off += 64) {
        for (int i = 0; i < 16; ++i) {
            const uint8_t* p = msg.data() + off + static_cast<size_t>(i) * 4u;
            w[i] = (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
                   (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
        }
        for (int i = 16; i < 80; ++i) w[i] = shaRotl32(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; ++i) {
            uint32_t f, k;
            if (i < 20)      { f = (b & c) | (~b & d);          k = 0x5A827999u; }
            else if (i < 40) { f = b ^ c ^ d;                   k = 0x6ED9EBA1u; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDCu; }
            else             { f = b ^ c ^ d;                   k = 0xCA62C1D6u; }
            uint32_t t = shaRotl32(a, 5) + f + e + k + w[i];
            e = d; d = c; c = shaRotl32(b, 30); b = a; a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    std::vector<uint8_t> out;
    for (uint32_t v : h) for (int s = 24; s >= 0; s -= 8) out.push_back(static_cast<uint8_t>((v >> s) & 0xFFu));
    return out;
}

static std::vector<uint8_t> computeSha256(const uint8_t* data, size_t len) {
    static const uint32_t k[64] = {
        0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
        0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
        0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
        0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
        0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
        0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
        0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
        0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u};
    std::vector<uint8_t> msg = shaPadMessage(data, len, 64);
    uint32_t h[8] = {0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au, 0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u};
    uint32_t w[64];
    for (size_t off = 0; off < msg.size(); off += 64) {
        for (int i = 0; i < 16; ++i) {
            const uint8_t* p = msg.data() + off + static_cast<size_t>(i) * 4u;
            w[i] = (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
                   (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
        }
        for (int i = 16; i < 64; ++i) {
            uint32_t s0 = shaRotr32(w[i - 15], 7) ^ shaRotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
            uint32_t s1 = shaRotr32(w[i - 2], 17) ^ shaRotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i) {
            uint32_t S1 = shaRotr32(e, 6) ^ shaRotr32(e, 11) ^ shaRotr32(e, 25);
            uint32_t ch = (e & f) ^ (~e & g);
            uint32_t t1 = hh + S1 + ch + k[i] + w[i];
            uint32_t S0 = shaRotr32(a, 2) ^ shaRotr32(a, 13) ^ shaRotr32(a, 22);
            uint32_t mj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t t2 = S0 + mj;
            hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
    std::vector<uint8_t> out;
    for (uint32_t v : h) for (int s = 24; s >= 0; s -= 8) out.push_back(static_cast<uint8_t>((v >> s) & 0xFFu));
    return out;
}

static std::vector<uint8_t> computeSha512Family(const uint8_t* data, size_t len, bool is384) {
    static const uint64_t k[80] = {
        0x428a2f98d728ae22ULL, 0x7137449123ef65cdULL, 0xb5c0fbcfec4d3b2fULL, 0xe9b5dba58189dbbcULL,
        0x3956c25bf348b538ULL, 0x59f111f1b605d019ULL, 0x923f82a4af194f9bULL, 0xab1c5ed5da6d8118ULL,
        0xd807aa98a3030242ULL, 0x12835b0145706fbeULL, 0x243185be4ee4b28cULL, 0x550c7dc3d5ffb4e2ULL,
        0x72be5d74f27b896fULL, 0x80deb1fe3b1696b1ULL, 0x9bdc06a725c71235ULL, 0xc19bf174cf692694ULL,
        0xe49b69c19ef14ad2ULL, 0xefbe4786384f25e3ULL, 0x0fc19dc68b8cd5b5ULL, 0x240ca1cc77ac9c65ULL,
        0x2de92c6f592b0275ULL, 0x4a7484aa6ea6e483ULL, 0x5cb0a9dcbd41fbd4ULL, 0x76f988da831153b5ULL,
        0x983e5152ee66dfabULL, 0xa831c66d2db43210ULL, 0xb00327c898fb213fULL, 0xbf597fc7beef0ee4ULL,
        0xc6e00bf33da88fc2ULL, 0xd5a79147930aa725ULL, 0x06ca6351e003826fULL, 0x142929670a0e6e70ULL,
        0x27b70a8546d22ffcULL, 0x2e1b21385c26c926ULL, 0x4d2c6dfc5ac42aedULL, 0x53380d139d95b3dfULL,
        0x650a73548baf63deULL, 0x766a0abb3c77b2a8ULL, 0x81c2c92e47edaee6ULL, 0x92722c851482353bULL,
        0xa2bfe8a14cf10364ULL, 0xa81a664bbc423001ULL, 0xc24b8b70d0f89791ULL, 0xc76c51a30654be30ULL,
        0xd192e819d6ef5218ULL, 0xd69906245565a910ULL, 0xf40e35855771202aULL, 0x106aa07032bbd1b8ULL,
        0x19a4c116b8d2d0c8ULL, 0x1e376c085141ab53ULL, 0x2748774cdf8eeb99ULL, 0x34b0bcb5e19b48a8ULL,
        0x391c0cb3c5c95a63ULL, 0x4ed8aa4ae3418acbULL, 0x5b9cca4f7763e373ULL, 0x682e6ff3d6b2b8a3ULL,
        0x748f82ee5defb2fcULL, 0x78a5636f43172f60ULL, 0x84c87814a1f0ab72ULL, 0x8cc702081a6439ecULL,
        0x90befffa23631e28ULL, 0xa4506cebde82bde9ULL, 0xbef9a3f7b2c67915ULL, 0xc67178f2e372532bULL,
        0xca273eceea26619cULL, 0xd186b8c721c0c207ULL, 0xeada7dd6cde0eb1eULL, 0xf57d4f7fee6ed178ULL,
        0x06f067aa72176fbaULL, 0x0a637dc5a2c898a6ULL, 0x113f9804bef90daeULL, 0x1b710b35131c471bULL,
        0x28db77f523047d84ULL, 0x32caab7b40c72493ULL, 0x3c9ebe0a15c9bebcULL, 0x431d67c49c100d4cULL,
        0x4cc5d4becb3e42b6ULL, 0x597f299cfc657e2aULL, 0x5fcb6fab3ad6faecULL, 0x6c44198c4a475817ULL};
    uint64_t h[8];
    if (is384) {
        const uint64_t init[8] = {0xcbbb9d5dc1059ed8ULL, 0x629a292a367cd507ULL, 0x9159015a3070dd17ULL, 0x152fecd8f70e5939ULL,
                                  0x67332667ffc00b31ULL, 0x8eb44a8768581511ULL, 0xdb0c2e0d64f98fa7ULL, 0x47b5481dbefa4fa4ULL};
        for (int i = 0; i < 8; ++i) h[i] = init[i];
    } else {
        const uint64_t init[8] = {0x6a09e667f3bcc908ULL, 0xbb67ae8584caa73bULL, 0x3c6ef372fe94f82bULL, 0xa54ff53a5f1d36f1ULL,
                                  0x510e527fade682d1ULL, 0x9b05688c2b3e6c1fULL, 0x1f83d9abfb41bd6bULL, 0x5be0cd19137e2179ULL};
        for (int i = 0; i < 8; ++i) h[i] = init[i];
    }
    std::vector<uint8_t> msg = shaPadMessage(data, len, 128);
    uint64_t w[80];
    for (size_t off = 0; off < msg.size(); off += 128) {
        for (int i = 0; i < 16; ++i) {
            uint64_t v = 0;
            for (int b = 0; b < 8; ++b) v = (v << 8) | msg[off + static_cast<size_t>(i) * 8u + static_cast<size_t>(b)];
            w[i] = v;
        }
        for (int i = 16; i < 80; ++i) {
            uint64_t s0 = shaRotr64(w[i - 15], 1) ^ shaRotr64(w[i - 15], 8) ^ (w[i - 15] >> 7);
            uint64_t s1 = shaRotr64(w[i - 2], 19) ^ shaRotr64(w[i - 2], 61) ^ (w[i - 2] >> 6);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint64_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 80; ++i) {
            uint64_t S1 = shaRotr64(e, 14) ^ shaRotr64(e, 18) ^ shaRotr64(e, 41);
            uint64_t ch = (e & f) ^ (~e & g);
            uint64_t t1 = hh + S1 + ch + k[i] + w[i];
            uint64_t S0 = shaRotr64(a, 28) ^ shaRotr64(a, 34) ^ shaRotr64(a, 39);
            uint64_t mj = (a & b) ^ (a & c) ^ (b & c);
            uint64_t t2 = S0 + mj;
            hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
    std::vector<uint8_t> out;
    const int words = is384 ? 6 : 8;
    for (int i = 0; i < words; ++i) for (int s = 56; s >= 0; s -= 8) out.push_back(static_cast<uint8_t>((h[i] >> s) & 0xFFu));
    return out;
}


// HMAC (RFC 2104) & PBKDF2 (RFC 8018) over the pure C++ SHA family for crypto.subtle sign/verify/deriveBits
std::vector<uint8_t> shaDigestByName(const std::string& alg, const uint8_t* data, size_t len) {
    static const uint8_t kEmpty[1] = {0};
    if (!data) data = kEmpty;
    if (alg == "SHA-1") return computeSha1(data, len);
    if (alg == "SHA-384") return computeSha512Family(data, len, true);
    if (alg == "SHA-512") return computeSha512Family(data, len, false);
    return computeSha256(data, len);
}

size_t shaBlockSize(const std::string& alg) {
    return (alg == "SHA-384" || alg == "SHA-512") ? 128u : 64u;
}

std::vector<uint8_t> computeHmac(const std::string& alg, const std::vector<uint8_t>& key, const uint8_t* msg, size_t msgLen) {
    const size_t block = shaBlockSize(alg);
    std::vector<uint8_t> k = key;
    if (k.size() > block) k = shaDigestByName(alg, k.data(), k.size());
    k.resize(block, 0);
    std::vector<uint8_t> inner(block + msgLen);
    for (size_t i = 0; i < block; ++i) inner[i] = static_cast<uint8_t>(k[i] ^ 0x36u);
    if (msgLen) std::memcpy(inner.data() + block, msg, msgLen);
    std::vector<uint8_t> ih = shaDigestByName(alg, inner.data(), inner.size());
    std::vector<uint8_t> outer(block + ih.size());
    for (size_t i = 0; i < block; ++i) outer[i] = static_cast<uint8_t>(k[i] ^ 0x5Cu);
    std::memcpy(outer.data() + block, ih.data(), ih.size());
    return shaDigestByName(alg, outer.data(), outer.size());
}

std::vector<uint8_t> computePbkdf2(const std::string& alg, const std::vector<uint8_t>& password,
                                          const std::vector<uint8_t>& salt, uint32_t iterations, size_t outLen) {
    std::vector<uint8_t> out;
    out.reserve(outLen);
    uint32_t blockIdx = 1;
    while (out.size() < outLen) {
        std::vector<uint8_t> s = salt;
        s.push_back(static_cast<uint8_t>((blockIdx >> 24) & 0xFFu));
        s.push_back(static_cast<uint8_t>((blockIdx >> 16) & 0xFFu));
        s.push_back(static_cast<uint8_t>((blockIdx >> 8) & 0xFFu));
        s.push_back(static_cast<uint8_t>(blockIdx & 0xFFu));
        std::vector<uint8_t> u = computeHmac(alg, password, s.data(), s.size());
        std::vector<uint8_t> t = u;
        for (uint32_t it = 1; it < iterations; ++it) {
            u = computeHmac(alg, password, u.data(), u.size());
            for (size_t i = 0; i < t.size(); ++i) t[i] ^= u[i];
        }
        for (size_t i = 0; i < t.size() && out.size() < outLen; ++i) out.push_back(t[i]);
        ++blockIdx;
    }
    return out;
}


size_t shaHashLen(const std::string& alg) {
    if (alg == "SHA-1") return 20u;
    if (alg == "SHA-384") return 48u;
    if (alg == "SHA-512") return 64u;
    return 32u;
}

std::vector<uint8_t> computeHkdf(const std::string& alg, const std::vector<uint8_t>& ikm,
                                        const std::vector<uint8_t>& saltIn, const std::vector<uint8_t>& info,
                                        size_t outLen) {
    if (outLen == 0) return {};
    const size_t hashLen = shaHashLen(alg);
    std::vector<uint8_t> salt = saltIn;
    if (salt.empty()) salt.assign(hashLen, 0u);
    std::vector<uint8_t> prk = computeHmac(alg, salt, ikm.data(), ikm.size());
    std::vector<uint8_t> okm;
    okm.reserve(outLen);
    std::vector<uint8_t> prevT;
    size_t nBlocks = (outLen + hashLen - 1u) / hashLen;
    for (size_t i = 1; i <= nBlocks && i <= 255u; ++i) {
        std::vector<uint8_t> buf;
        buf.reserve(prevT.size() + info.size() + 1u);
        buf.insert(buf.end(), prevT.begin(), prevT.end());
        buf.insert(buf.end(), info.begin(), info.end());
        buf.push_back(static_cast<uint8_t>(i));
        prevT = computeHmac(alg, prk, buf.data(), buf.size());
        size_t take = std::min(prevT.size(), outLen - okm.size());
        okm.insert(okm.end(), prevT.begin(), prevT.begin() + static_cast<ptrdiff_t>(take));
    }
    return okm;
}


// Pure C++ AES (FIPS-197) + GCM (NIST SP 800-38D) for crypto.subtle AES-GCM encrypt/decrypt.
// Byte-oriented throughout, so results are identical on little- and big-endian hosts.
// =========================================================================
static const uint8_t kAesSbox[256] = {
    0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,
    0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
    0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,
    0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
    0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,
    0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
    0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,
    0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
    0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,
    0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
    0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16};

struct AesKeySchedule {
    uint8_t rk[240];
    int rounds = 0;
};

static inline uint8_t aesXtime(uint8_t x) { return static_cast<uint8_t>((x << 1) ^ ((x & 0x80u) ? 0x1Bu : 0x00u)); }

static bool aesExpandKey(const std::vector<uint8_t>& key, AesKeySchedule& ks) {
    const size_t nk = key.size() / 4;
    if (key.size() != 16 && key.size() != 24 && key.size() != 32) return false;
    ks.rounds = static_cast<int>(nk) + 6;
    const size_t total = 4u * static_cast<size_t>(ks.rounds + 1);
    std::memcpy(ks.rk, key.data(), key.size());
    uint8_t rcon = 1;
    for (size_t i = nk; i < total; ++i) {
        uint8_t t[4] = {ks.rk[(i - 1) * 4], ks.rk[(i - 1) * 4 + 1], ks.rk[(i - 1) * 4 + 2], ks.rk[(i - 1) * 4 + 3]};
        if (i % nk == 0) {
            uint8_t tmp = t[0];
            t[0] = static_cast<uint8_t>(kAesSbox[t[1]] ^ rcon);
            t[1] = kAesSbox[t[2]];
            t[2] = kAesSbox[t[3]];
            t[3] = kAesSbox[tmp];
            rcon = aesXtime(rcon);
        } else if (nk > 6 && i % nk == 4) {
            for (auto& b : t) b = kAesSbox[b];
        }
        for (int k = 0; k < 4; ++k) ks.rk[i * 4 + static_cast<size_t>(k)] = static_cast<uint8_t>(ks.rk[(i - nk) * 4 + static_cast<size_t>(k)] ^ t[k]);
    }
    return true;
}

static void aesEncryptBlock(const AesKeySchedule& ks, const uint8_t in[16], uint8_t out[16]) {
    uint8_t s[16];
    for (int i = 0; i < 16; ++i) s[i] = static_cast<uint8_t>(in[i] ^ ks.rk[i]);
    for (int r = 1; r <= ks.rounds; ++r) {
        uint8_t t[16];
        // SubBytes + ShiftRows (state is column-major: s[col*4 + row])
        for (int c = 0; c < 4; ++c) {
            for (int row = 0; row < 4; ++row) t[c * 4 + row] = kAesSbox[s[((c + row) & 3) * 4 + row]];
        }
        if (r != ks.rounds) {
            for (int c = 0; c < 4; ++c) {
                uint8_t* col = t + c * 4;
                uint8_t a0 = col[0], a1 = col[1], a2 = col[2], a3 = col[3];
                uint8_t all = static_cast<uint8_t>(a0 ^ a1 ^ a2 ^ a3);
                col[0] = static_cast<uint8_t>(a0 ^ all ^ aesXtime(static_cast<uint8_t>(a0 ^ a1)));
                col[1] = static_cast<uint8_t>(a1 ^ all ^ aesXtime(static_cast<uint8_t>(a1 ^ a2)));
                col[2] = static_cast<uint8_t>(a2 ^ all ^ aesXtime(static_cast<uint8_t>(a2 ^ a3)));
                col[3] = static_cast<uint8_t>(a3 ^ all ^ aesXtime(static_cast<uint8_t>(a3 ^ a0)));
            }
        }
        for (int i = 0; i < 16; ++i) s[i] = static_cast<uint8_t>(t[i] ^ ks.rk[r * 16 + i]);
    }
    std::memcpy(out, s, 16);
}

// GF(2^128) multiply per SP 800-38D (bit 0 = MSB of byte 0)
static void gcmGfMul(const uint8_t x[16], const uint8_t y[16], uint8_t out[16]) {
    uint8_t z[16] = {0};
    uint8_t v[16];
    std::memcpy(v, y, 16);
    for (int i = 0; i < 128; ++i) {
        if (x[i / 8] & (0x80u >> (i % 8))) {
            for (int k = 0; k < 16; ++k) z[k] ^= v[k];
        }
        bool lsb = (v[15] & 1u) != 0;
        for (int k = 15; k > 0; --k) v[k] = static_cast<uint8_t>((v[k] >> 1) | ((v[k - 1] & 1u) << 7));
        v[0] >>= 1;
        if (lsb) v[0] ^= 0xE1u;
    }
    std::memcpy(out, z, 16);
}

static void gcmGhashUpdate(uint8_t y[16], const uint8_t h[16], const uint8_t* data, size_t len) {
    for (size_t off = 0; off < len; off += 16) {
        uint8_t blk[16] = {0};
        std::memcpy(blk, data + off, std::min<size_t>(16, len - off));
        for (int k = 0; k < 16; ++k) y[k] ^= blk[k];
        gcmGfMul(y, h, y);
    }
}

static void gcmGhashLengths(uint8_t y[16], const uint8_t h[16], uint64_t aadBits, uint64_t ctBits) {
    uint8_t blk[16];
    for (int i = 0; i < 8; ++i) {
        blk[i] = static_cast<uint8_t>((aadBits >> (56 - 8 * i)) & 0xFFu);
        blk[8 + i] = static_cast<uint8_t>((ctBits >> (56 - 8 * i)) & 0xFFu);
    }
    for (int k = 0; k < 16; ++k) y[k] ^= blk[k];
    gcmGfMul(y, h, y);
}

// Returns false on bad parameters or (decrypt) authentication failure.
bool aesGcmCrypt(bool encrypt, const std::vector<uint8_t>& key, const std::vector<uint8_t>& iv,
                        const std::vector<uint8_t>& aad, const std::vector<uint8_t>& input, size_t tagBytes,
                        std::vector<uint8_t>& output) {
    AesKeySchedule ks;
    if (!aesExpandKey(key, ks) || iv.empty() || tagBytes < 4 || tagBytes > 16) return false;
    if (!encrypt && input.size() < tagBytes) return false;
    uint8_t h[16] = {0};
    aesEncryptBlock(ks, h, h);
    uint8_t j0[16] = {0};
    if (iv.size() == 12) {
        std::memcpy(j0, iv.data(), 12);
        j0[15] = 1;
    } else {
        gcmGhashUpdate(j0, h, iv.data(), iv.size());
        gcmGhashLengths(j0, h, 0, static_cast<uint64_t>(iv.size()) * 8u);
    }
    const size_t dataLen = encrypt ? input.size() : input.size() - tagBytes;
    std::vector<uint8_t> data(input.begin(), input.begin() + static_cast<std::ptrdiff_t>(dataLen));
    std::vector<uint8_t> result(dataLen);
    uint8_t ctr[16];
    std::memcpy(ctr, j0, 16);
    for (size_t off = 0; off < dataLen; off += 16) {
        for (int k = 15; k >= 12; --k) { if (++ctr[k] != 0) break; }
        uint8_t ksb[16];
        aesEncryptBlock(ks, ctr, ksb);
        for (size_t k = 0; k < 16 && off + k < dataLen; ++k) result[off + k] = static_cast<uint8_t>(data[off + k] ^ ksb[k]);
    }
    const std::vector<uint8_t>& ct = encrypt ? result : data;
    uint8_t s[16] = {0};
    gcmGhashUpdate(s, h, aad.data(), aad.size());
    gcmGhashUpdate(s, h, ct.data(), ct.size());
    gcmGhashLengths(s, h, static_cast<uint64_t>(aad.size()) * 8u, static_cast<uint64_t>(ct.size()) * 8u);
    uint8_t ej0[16];
    aesEncryptBlock(ks, j0, ej0);
    uint8_t tag[16];
    for (int k = 0; k < 16; ++k) tag[k] = static_cast<uint8_t>(s[k] ^ ej0[k]);
    if (encrypt) {
        output = std::move(result);
        output.insert(output.end(), tag, tag + tagBytes);
        return true;
    }
    uint8_t diff = 0;
    for (size_t k = 0; k < tagBytes; ++k) diff |= static_cast<uint8_t>(tag[k] ^ input[dataLen + k]);
    if (diff != 0) return false;
    output = std::move(result);
    return true;
}


// Inverse S-box (FIPS-197) and byte-oriented AES inverse cipher for endian-safe AES-CBC decrypt.
static const uint8_t kAesInvSbox[256] = {
    0x52,0x09,0x6a,0xd5,0x30,0x36,0xa5,0x38,0xbf,0x40,0xa3,0x9e,0x81,0xf3,0xd7,0xfb,0x7c,0xe3,0x39,0x82,0x9b,0x2f,0xff,0x87,
    0x34,0x8e,0x43,0x44,0xc4,0xde,0xe9,0xcb,0x54,0x7b,0x94,0x32,0xa6,0xc2,0x23,0x3d,0xee,0x4c,0x95,0x0b,0x42,0xfa,0xc3,0x4e,
    0x08,0x2e,0xa1,0x66,0x28,0xd9,0x24,0xb2,0x76,0x5b,0xa2,0x49,0x6d,0x8b,0xd1,0x25,0x72,0xf8,0xf6,0x64,0x86,0x68,0x98,0x16,
    0xd4,0xa4,0x5c,0xcc,0x5d,0x65,0xb6,0x92,0x6c,0x70,0x48,0x50,0xfd,0xed,0xb9,0xda,0x5e,0x15,0x46,0x57,0xa7,0x8d,0x9d,0x84,
    0x90,0xd8,0xab,0x00,0x8c,0xbc,0xd3,0x0a,0xf7,0xe4,0x58,0x05,0xb8,0xb3,0x45,0x06,0xd0,0x2c,0x1e,0x8f,0xca,0x3f,0x0f,0x02,
    0xc1,0xaf,0xbd,0x03,0x01,0x13,0x8a,0x6b,0x3a,0x91,0x11,0x41,0x4f,0x67,0xdc,0xea,0x97,0xf2,0xcf,0xce,0xf0,0xb4,0xe6,0x73,
    0x96,0xac,0x74,0x22,0xe7,0xad,0x35,0x85,0xe2,0xf9,0x37,0xe8,0x1c,0x75,0xdf,0x6e,0x47,0xf1,0x1a,0x71,0x1d,0x29,0xc5,0x89,
    0x6f,0xb7,0x62,0x0e,0xaa,0x18,0xbe,0x1b,0xfc,0x56,0x3e,0x4b,0xc6,0xd2,0x79,0x20,0x9a,0xdb,0xc0,0xfe,0x78,0xcd,0x5a,0xf4,
    0x1f,0xdd,0xa8,0x33,0x88,0x07,0xc7,0x31,0xb1,0x12,0x10,0x59,0x27,0x80,0xec,0x5f,0x60,0x51,0x7f,0xa9,0x19,0xb5,0x4a,0x0d,
    0x2d,0xe5,0x7a,0x9f,0x93,0xc9,0x9c,0xef,0xa0,0xe0,0x3b,0x4d,0xae,0x2a,0xf5,0xb0,0xc8,0xeb,0xbb,0x3c,0x83,0x53,0x99,0x61,
    0x17,0x2b,0x04,0x7e,0xba,0x77,0xd6,0x26,0xe1,0x69,0x14,0x63,0x55,0x21,0x0c,0x7d};

static inline uint8_t aesGfMulByte(uint8_t a, uint8_t b) {
    uint8_t res = 0;
    for (int i = 0; i < 8; ++i) {
        if (b & 1u) res ^= a;
        a = aesXtime(a);
        b >>= 1;
    }
    return res;
}

static void aesDecryptBlock(const AesKeySchedule& ks, const uint8_t in[16], uint8_t out[16]) {
    uint8_t s[16];
    for (int i = 0; i < 16; ++i) s[i] = static_cast<uint8_t>(in[i] ^ ks.rk[ks.rounds * 16 + i]);
    for (int r = ks.rounds - 1; r >= 0; --r) {
        uint8_t t[16];
        // InvShiftRows + InvSubBytes
        for (int c = 0; c < 4; ++c) {
            for (int row = 0; row < 4; ++row) {
                t[c * 4 + row] = kAesInvSbox[s[((c - row + 4) & 3) * 4 + row]];
            }
        }
        for (int i = 0; i < 16; ++i) t[i] = static_cast<uint8_t>(t[i] ^ ks.rk[r * 16 + i]);
        if (r != 0) {
            for (int c = 0; c < 4; ++c) {
                uint8_t* col = t + c * 4;
                uint8_t a0 = col[0], a1 = col[1], a2 = col[2], a3 = col[3];
                col[0] = static_cast<uint8_t>(aesGfMulByte(a0, 14) ^ aesGfMulByte(a1, 11) ^ aesGfMulByte(a2, 13) ^ aesGfMulByte(a3, 9));
                col[1] = static_cast<uint8_t>(aesGfMulByte(a0, 9)  ^ aesGfMulByte(a1, 14) ^ aesGfMulByte(a2, 11) ^ aesGfMulByte(a3, 13));
                col[2] = static_cast<uint8_t>(aesGfMulByte(a0, 13) ^ aesGfMulByte(a1, 9)  ^ aesGfMulByte(a2, 14) ^ aesGfMulByte(a3, 11));
                col[3] = static_cast<uint8_t>(aesGfMulByte(a0, 11) ^ aesGfMulByte(a1, 13) ^ aesGfMulByte(a2, 9)  ^ aesGfMulByte(a3, 14));
            }
        }
        std::memcpy(s, t, 16);
    }
    std::memcpy(out, s, 16);
}

// AES-CBC (NIST SP 800-38A) with PKCS#7 padding and constant-time unpadding validation.
bool aesCbcCrypt(bool encrypt, const std::vector<uint8_t>& key, const std::vector<uint8_t>& iv,
                        const std::vector<uint8_t>& input, std::vector<uint8_t>& output) {
    AesKeySchedule ks;
    if (!aesExpandKey(key, ks) || iv.size() != 16) return false;
    uint8_t prev[16];
    std::memcpy(prev, iv.data(), 16);
    if (encrypt) {
        size_t pad = 16 - (input.size() % 16);
        std::vector<uint8_t> padded = input;
        padded.resize(input.size() + pad, static_cast<uint8_t>(pad));
        output.resize(padded.size());
        for (size_t off = 0; off < padded.size(); off += 16) {
            uint8_t blk[16];
            for (int k = 0; k < 16; ++k) blk[k] = static_cast<uint8_t>(padded[off + k] ^ prev[k]);
            aesEncryptBlock(ks, blk, output.data() + off);
            std::memcpy(prev, output.data() + off, 16);
        }
        return true;
    }
    if (input.empty() || (input.size() % 16) != 0) return false;
    std::vector<uint8_t> plain(input.size());
    for (size_t off = 0; off < input.size(); off += 16) {
        uint8_t dec[16];
        aesDecryptBlock(ks, input.data() + off, dec);
        for (int k = 0; k < 16; ++k) plain[off + k] = static_cast<uint8_t>(dec[k] ^ prev[k]);
        std::memcpy(prev, input.data() + off, 16);
    }
    uint8_t padByte = plain.back();
    uint8_t bad = (padByte == 0 || padByte > 16 || padByte > plain.size()) ? 1u : 0u;
    for (size_t k = 0; k < 16; ++k) {
        uint8_t b = plain[plain.size() - 1u - k];
        if (k < padByte) bad |= static_cast<uint8_t>(b ^ padByte);
    }
    if (bad != 0) return false;
    plain.resize(plain.size() - padByte);
    output = std::move(plain);
    return true;
}

// AES-CTR (NIST SP 800-38A): increments the rightmost `lengthBits` (1..128) bits of the big-endian counter.
bool aesCtrCrypt(const std::vector<uint8_t>& key, const std::vector<uint8_t>& counterInit,
                        int lengthBits, const std::vector<uint8_t>& input, std::vector<uint8_t>& output) {
    AesKeySchedule ks;
    if (!aesExpandKey(key, ks) || counterInit.size() != 16 || lengthBits < 1 || lengthBits > 128) return false;
    uint8_t ctr[16];
    std::memcpy(ctr, counterInit.data(), 16);
    output.resize(input.size());
    for (size_t off = 0; off < input.size(); off += 16) {
        uint8_t ksb[16];
        aesEncryptBlock(ks, ctr, ksb);
        for (size_t k = 0; k < 16 && off + k < input.size(); ++k) {
            output[off + k] = static_cast<uint8_t>(input[off + k] ^ ksb[k]);
        }
        // Increment rightmost `lengthBits` bits big-endian with wrap within `lengthBits`.
        int bitsLeft = lengthBits;
        uint8_t carry = 1;
        for (int idx = 15; idx >= 0 && bitsLeft > 0 && carry; --idx) {
            int take = std::min(8, bitsLeft);
            uint8_t mask = (take == 8) ? 0xFFu : static_cast<uint8_t>((1u << take) - 1u);
            uint16_t low = static_cast<uint16_t>(ctr[idx] & mask) + carry;
            ctr[idx] = static_cast<uint8_t>((ctr[idx] & static_cast<uint8_t>(~mask)) | (low & mask));
            carry = (low > mask) ? 1u : 0u;
            bitsLeft -= take;
        }
    }
    return true;
}

// RFC 3394 AES Key Wrap / Unwrap (pure C++, endian-safe).
bool aesKeyWrap(const std::vector<uint8_t>& kek, const std::vector<uint8_t>& plainKey,
                       std::vector<uint8_t>& output) {
    AesKeySchedule ks;
    if (!aesExpandKey(kek, ks) || plainKey.size() < 16 || (plainKey.size() % 8) != 0) return false;
    const size_t n = plainKey.size() / 8;
    uint8_t A[8] = {0xA6, 0xA6, 0xA6, 0xA6, 0xA6, 0xA6, 0xA6, 0xA6};
    std::vector<uint8_t> R(plainKey);
    uint8_t B[16], inBlk[16];
    for (size_t j = 0; j < 6; ++j) {
        for (size_t i = 0; i < n; ++i) {
            std::memcpy(inBlk, A, 8);
            std::memcpy(inBlk + 8, R.data() + i * 8, 8);
            aesEncryptBlock(ks, inBlk, B);
            uint64_t t = static_cast<uint64_t>(n * j + i + 1);
            for (int k = 0; k < 8; ++k) {
                A[k] = static_cast<uint8_t>(B[k] ^ static_cast<uint8_t>((t >> (56 - 8 * k)) & 0xFFu));
            }
            std::memcpy(R.data() + i * 8, B + 8, 8);
        }
    }
    output.resize(8 + R.size());
    std::memcpy(output.data(), A, 8);
    std::memcpy(output.data() + 8, R.data(), R.size());
    return true;
}

bool aesKeyUnwrap(const std::vector<uint8_t>& kek, const std::vector<uint8_t>& wrappedKey,
                         std::vector<uint8_t>& output) {
    AesKeySchedule ks;
    if (!aesExpandKey(kek, ks) || wrappedKey.size() < 24 || (wrappedKey.size() % 8) != 0) return false;
    const size_t n = wrappedKey.size() / 8 - 1;
    uint8_t A[8];
    std::memcpy(A, wrappedKey.data(), 8);
    std::vector<uint8_t> R(wrappedKey.begin() + 8, wrappedKey.end());
    uint8_t B[16], inBlk[16];
    for (int j = 5; j >= 0; --j) {
        for (size_t ii = n; ii > 0; --ii) {
            size_t i = ii - 1;
            uint64_t t = static_cast<uint64_t>(n * static_cast<size_t>(j) + i + 1);
            for (int k = 0; k < 8; ++k) {
                inBlk[k] = static_cast<uint8_t>(A[k] ^ static_cast<uint8_t>((t >> (56 - 8 * k)) & 0xFFu));
            }
            std::memcpy(inBlk + 8, R.data() + i * 8, 8);
            aesDecryptBlock(ks, inBlk, B);
            std::memcpy(A, B, 8);
            std::memcpy(R.data() + i * 8, B + 8, 8);
        }
    }
    uint8_t diff = 0;
    for (int k = 0; k < 8; ++k) diff |= static_cast<uint8_t>(A[k] ^ 0xA6u);
    if (diff != 0) return false;
    output = std::move(R);
    return true;
}


// Pure-C++ Endian-Safe RFC 1950 (zlib) / 1951 (DEFLATE) / 1952 (gzip)
// Backs Web Streams CompressionStream / DecompressionStream ('gzip', 'deflate', 'deflate-raw').
// =========================================================================
uint32_t mwCrc32(const uint8_t* data, size_t len) {
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        c ^= data[i];
        for (int k = 0; k < 8; ++k) c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
    }
    return c ^ 0xFFFFFFFFu;
}

uint32_t mwAdler32(const uint8_t* data, size_t len) {
    uint32_t s1 = 1u, s2 = 0u;
    for (size_t i = 0; i < len; ++i) {
        s1 = (s1 + data[i]) % 65521u;
        s2 = (s2 + s1) % 65521u;
    }
    return (s2 << 16) | s1;
}

struct MwBitWriter {
    std::vector<uint8_t> buf;
    uint32_t bits = 0;
    int nbits = 0;
    void putBits(uint32_t val, int count) {
        bits |= (val << nbits);
        nbits += count;
        while (nbits >= 8) {
            buf.push_back(static_cast<uint8_t>(bits & 0xFFu));
            bits >>= 8;
            nbits -= 8;
        }
    }
    void putCodeRev(uint32_t code, int len) {
        uint32_t r = 0;
        for (int i = 0; i < len; ++i) r = (r << 1) | ((code >> i) & 1u);
        putBits(r, len);
    }
    void alignByte() {
        if (nbits > 0) {
            buf.push_back(static_cast<uint8_t>(bits & 0xFFu));
            bits = 0;
            nbits = 0;
        }
    }
};

static void mwEmitFixedLit(MwBitWriter& bw, int sym) {
    if (sym <= 143) bw.putCodeRev(static_cast<uint32_t>(0x30 + sym), 8);
    else if (sym <= 255) bw.putCodeRev(static_cast<uint32_t>(0x190 + (sym - 144)), 9);
    else if (sym <= 279) bw.putCodeRev(static_cast<uint32_t>(sym - 256), 7);
    else bw.putCodeRev(static_cast<uint32_t>(0xC0 + (sym - 280)), 8);
}

std::vector<uint8_t> mwDeflateRaw(const uint8_t* in, size_t len) {
    static const uint16_t kLenBase[29] = {
        3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
    static const uint8_t kLenExtra[29] = {
        0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
    static const uint16_t kDistBase[30] = {
        1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,
        4097,6145,8193,12289,16385,24577};
    static const uint8_t kDistExtra[30] = {
        0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};

    MwBitWriter bw;
    bw.putBits(1, 1); // BFINAL = 1
    bw.putBits(1, 2); // BTYPE = 01 (fixed Huffman)

    std::vector<int> head(4096, -1);
    std::vector<int> prev(len, -1);
    auto hash3 = [&](size_t p) -> uint32_t {
        uint32_t h = (static_cast<uint32_t>(in[p]) << 10) ^
                     (static_cast<uint32_t>(in[p + 1]) << 5) ^
                     static_cast<uint32_t>(in[p + 2]);
        return h & 4095u;
    };
    size_t i = 0;
    while (i < len) {
        size_t bestLen = 0, bestDist = 0;
        if (i + 3 <= len) {
            uint32_t h = hash3(i);
            int cand = head[h];
            prev[i] = cand;
            head[h] = static_cast<int>(i);
            int steps = 0;
            while (cand >= 0 && i - static_cast<size_t>(cand) <= 32768u && steps < 32) {
                size_t dist = i - static_cast<size_t>(cand);
                size_t maxL = std::min<size_t>(258u, len - i);
                size_t ml = 0;
                while (ml < maxL && in[static_cast<size_t>(cand) + ml] == in[i + ml]) ++ml;
                if (ml >= 3 && ml > bestLen) {
                    bestLen = ml;
                    bestDist = dist;
                    if (ml == maxL) break;
                }
                cand = prev[static_cast<size_t>(cand)];
                ++steps;
            }
        }
        if (bestLen >= 3) {
            int lCode = 0;
            for (int k = 28; k >= 0; --k) {
                if (bestLen >= kLenBase[k]) { lCode = k; break; }
            }
            mwEmitFixedLit(bw, 257 + lCode);
            if (kLenExtra[lCode] > 0) bw.putBits(static_cast<uint32_t>(bestLen - kLenBase[lCode]), kLenExtra[lCode]);
            int dCode = 0;
            for (int k = 29; k >= 0; --k) {
                if (bestDist >= kDistBase[k]) { dCode = k; break; }
            }
            bw.putCodeRev(static_cast<uint32_t>(dCode), 5);
            if (kDistExtra[dCode] > 0) bw.putBits(static_cast<uint32_t>(bestDist - kDistBase[dCode]), kDistExtra[dCode]);
            for (size_t skip = 1; skip < bestLen && i + skip + 3 <= len; ++skip) {
                uint32_t sh = hash3(i + skip);
                prev[i + skip] = head[sh];
                head[sh] = static_cast<int>(i + skip);
            }
            i += bestLen;
        } else {
            mwEmitFixedLit(bw, in[i]);
            ++i;
        }
    }
    mwEmitFixedLit(bw, 256); // end of block
    bw.alignByte();
    return bw.buf;
}

struct MwBitReader {
    const uint8_t* data;
    size_t len;
    size_t bytePos = 0;
    uint32_t bits = 0;
    int nbits = 0;
    bool ok = true;
    uint32_t readBits(int count) {
        while (nbits < count) {
            if (bytePos >= len) { ok = false; return 0; }
            bits |= static_cast<uint32_t>(data[bytePos++]) << nbits;
            nbits += 8;
        }
        uint32_t v = bits & ((count == 32) ? 0xFFFFFFFFu : ((1u << count) - 1u));
        bits >>= count;
        nbits -= count;
        return v;
    }
    void alignByte() {
        int drop = nbits & 7;
        bits >>= drop;
        nbits -= drop;
    }
};

struct MwHuffTable {
    static constexpr int kMaxBits = 15;
    int count[kMaxBits + 1] = {};
    std::vector<int> symbols;
    bool build(const int* lengths, int numSyms) {
        std::memset(count, 0, sizeof(count));
        for (int i = 0; i < numSyms; ++i) {
            if (lengths[i] < 0 || lengths[i] > kMaxBits) return false;
            count[lengths[i]]++;
        }
        if (count[0] == numSyms) { symbols.clear(); return true; }
        int left = 1;
        for (int len = 1; len <= kMaxBits; ++len) {
            left = (left << 1) - count[len];
            if (left < 0) return false;
        }
        int offs[kMaxBits + 1] = {};
        for (int len = 1; len < kMaxBits; ++len) offs[len + 1] = offs[len] + count[len];
        symbols.assign(static_cast<size_t>(numSyms), 0);
        for (int sym = 0; sym < numSyms; ++sym) {
            if (lengths[sym] != 0) symbols[static_cast<size_t>(offs[lengths[sym]]++)] = sym;
        }
        return true;
    }
    int decode(MwBitReader& br) const {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len <= kMaxBits; ++len) {
            code |= static_cast<int>(br.readBits(1));
            if (!br.ok) return -1;
            int cnt = count[len];
            if (code - cnt < first) {
                return symbols[static_cast<size_t>(index + (code - first))];
            }
            index += cnt;
            first = (first + cnt) << 1;
            code <<= 1;
        }
        return -1;
    }
};

bool mwInflateRaw(const uint8_t* in, size_t len, std::vector<uint8_t>& out, size_t* consumedOut) {
    static const uint16_t kLenBase[29] = {
        3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
    static const uint8_t kLenExtra[29] = {
        0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
    static const uint16_t kDistBase[30] = {
        1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,
        4097,6145,8193,12289,16385,24577};
    static const uint8_t kDistExtra[30] = {
        0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
    static const int kCodeOrder[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
    static constexpr size_t kMaxOut = 64u * 1024u * 1024u;

    out.clear();
    MwBitReader br{in, len};
    uint32_t bfinal = 0;
    do {
        bfinal = br.readBits(1);
        uint32_t btype = br.readBits(2);
        if (!br.ok || btype == 3) return false;
        if (btype == 0) {
            br.alignByte();
            uint32_t blen = br.readBits(16);
            uint32_t bnlen = br.readBits(16);
            if (!br.ok || ((blen ^ bnlen) & 0xFFFFu) != 0xFFFFu) return false;
            if (out.size() + blen > kMaxOut) return false;
            for (uint32_t k = 0; k < blen; ++k) {
                if (br.nbits >= 8) {
                    out.push_back(static_cast<uint8_t>(br.bits & 0xFFu));
                    br.bits >>= 8; br.nbits -= 8;
                } else {
                    if (br.bytePos >= br.len) return false;
                    out.push_back(br.data[br.bytePos++]);
                }
            }
            continue;
        }
        MwHuffTable litTab, distTab;
        if (btype == 1) {
            int lLens[288];
            int dLens[32];
            for (int k = 0; k <= 143; ++k) lLens[k] = 8;
            for (int k = 144; k <= 255; ++k) lLens[k] = 9;
            for (int k = 256; k <= 279; ++k) lLens[k] = 7;
            for (int k = 280; k <= 287; ++k) lLens[k] = 8;
            for (int k = 0; k < 32; ++k) dLens[k] = 5;
            if (!litTab.build(lLens, 288) || !distTab.build(dLens, 32)) return false;
        } else {
            int hlit = static_cast<int>(br.readBits(5)) + 257;
            int hdist = static_cast<int>(br.readBits(5)) + 1;
            int hclen = static_cast<int>(br.readBits(4)) + 4;
            if (!br.ok || hlit > 286 || hdist > 30) return false;
            int clLens[19] = {};
            for (int k = 0; k < hclen; ++k) clLens[kCodeOrder[k]] = static_cast<int>(br.readBits(3));
            MwHuffTable clTab;
            if (!clTab.build(clLens, 19)) return false;
            int total = hlit + hdist;
            std::vector<int> lens(static_cast<size_t>(total), 0);
            int idx = 0;
            while (idx < total) {
                int sym = clTab.decode(br);
                if (sym < 0) return false;
                if (sym < 16) {
                    lens[static_cast<size_t>(idx++)] = sym;
                } else {
                    int rep = 0, val = 0;
                    if (sym == 16) {
                        if (idx == 0) return false;
                        val = lens[static_cast<size_t>(idx - 1)];
                        rep = 3 + static_cast<int>(br.readBits(2));
                    } else if (sym == 17) {
                        rep = 3 + static_cast<int>(br.readBits(3));
                    } else {
                        rep = 11 + static_cast<int>(br.readBits(7));
                    }
                    if (!br.ok || idx + rep > total) return false;
                    for (int r = 0; r < rep; ++r) lens[static_cast<size_t>(idx++)] = val;
                }
            }
            if (!litTab.build(lens.data(), hlit) || !distTab.build(lens.data() + hlit, hdist)) return false;
        }
        while (true) {
            int sym = litTab.decode(br);
            if (sym < 0) return false;
            if (sym < 256) {
                if (out.size() >= kMaxOut) return false;
                out.push_back(static_cast<uint8_t>(sym));
            } else if (sym == 256) {
                break;
            } else {
                int li = sym - 257;
                if (li < 0 || li >= 29) return false;
                size_t mlen = static_cast<size_t>(kLenBase[li]) + br.readBits(kLenExtra[li]);
                int dsym = distTab.decode(br);
                if (!br.ok || dsym < 0 || dsym >= 30) return false;
                size_t dist = static_cast<size_t>(kDistBase[dsym]) + br.readBits(kDistExtra[dsym]);
                if (!br.ok || dist == 0 || dist > out.size() || out.size() + mlen > kMaxOut) return false;
                for (size_t k = 0; k < mlen; ++k) {
                    out.push_back(out[out.size() - dist]);
                }
            }
        }
    } while (!bfinal);
    if (consumedOut) {
        size_t unreadBytes = static_cast<size_t>(br.nbits / 8);
        *consumedOut = (br.bytePos >= unreadBytes) ? (br.bytePos - unreadBytes) : 0u;
    }
    return true;
}


} // namespace mac
