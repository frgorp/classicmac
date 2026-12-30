#include "archive_extractor.h"
#include "resource_mgr.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>

namespace mac {
namespace {

static constexpr size_t kMaxExtractBytes = 64u * 1024u * 1024u;

static uint16_t rd16BE(const uint8_t* p) {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | p[1]);
}

static uint32_t rd32BE(const uint8_t* p) {
    return (static_cast<uint32_t>(rd16BE(p)) << 16) | rd16BE(p + 2);
}

static uint16_t rd16LE(const uint8_t* p) {
    return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
}

static uint32_t rd32LE(const uint8_t* p) {
    return static_cast<uint32_t>(rd16LE(p)) | (static_cast<uint32_t>(rd16LE(p + 2)) << 16);
}

static std::string toLowerCopy(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

static std::string stripExtension(const std::string& path) {
    size_t slash = path.find_last_of("/\\");
    std::string base = (slash == std::string::npos) ? path : path.substr(slash + 1);
    size_t dot = base.find_last_of('.');
    if (dot != std::string::npos && dot > 0) return base.substr(0, dot);
    return base;
}

static bool hasEndingCI(const std::string& s, const char* suffix) {
    std::string ls = toLowerCopy(s);
    std::string lsu = toLowerCopy(suffix);
    if (ls.size() < lsu.size()) return false;
    return ls.compare(ls.size() - lsu.size(), lsu.size(), lsu) == 0;
}

// =========================================================================
// Bitstream Readers (LSB-first for LZW/Method 13, MSB-first for Huffman/Arsenic)
// =========================================================================

struct BitReaderLE {
    const uint8_t* data = nullptr;
    size_t size = 0;
    size_t bytePos = 0;
    uint64_t bitBuf = 0;
    int bitCount = 0;

    BitReaderLE(const uint8_t* d, size_t s) : data(d), size(s) {}

    void refill(int need) {
        while (bitCount < need && bytePos < size) {
            bitBuf |= static_cast<uint64_t>(data[bytePos++]) << bitCount;
            bitCount += 8;
        }
    }

    bool eof() const { return bitCount == 0 && bytePos >= size; }

    int readBit() {
        refill(1);
        if (bitCount < 1) return -1;
        int b = static_cast<int>(bitBuf & 1u);
        bitBuf >>= 1;
        bitCount -= 1;
        return b;
    }

    uint32_t readBits(int n) {
        if (n <= 0) return 0;
        refill(n);
        if (bitCount < n) {
            uint32_t v = static_cast<uint32_t>(bitBuf);
            bitBuf = 0;
            bitCount = 0;
            return v;
        }
        uint32_t v = static_cast<uint32_t>(bitBuf & ((1ull << n) - 1ull));
        bitBuf >>= n;
        bitCount -= n;
        return v;
    }

    void skipBits(int n) {
        while (n > 0) {
            int step = std::min(n, 32);
            (void)readBits(step);
            n -= step;
        }
    }

    void alignToByte() {
        int rem = bitCount & 7;
        if (rem != 0) {
            bitBuf >>= rem;
            bitCount -= rem;
        }
    }

    bool readAlignedByte(uint8_t& out) {
        if (bitCount >= 8) {
            out = static_cast<uint8_t>(bitBuf & 0xFFu);
            bitBuf >>= 8;
            bitCount -= 8;
            return true;
        }
        if (bytePos >= size) return false;
        out = data[bytePos++];
        return true;
    }
};

struct BitReaderMSB {
    const uint8_t* data = nullptr;
    size_t size = 0;
    size_t bytePos = 0;
    uint64_t bitBuf = 0;
    int bitCount = 0;

    BitReaderMSB(const uint8_t* d, size_t s) : data(d), size(s) {}

    void refill(int need) {
        while (bitCount < need && bytePos < size) {
            bitBuf = (bitBuf << 8) | data[bytePos++];
            bitCount += 8;
        }
    }

    bool eof() const { return bitCount == 0 && bytePos >= size; }

    int readBit() {
        refill(1);
        if (bitCount < 1) return 0; // Arsenic arithmetic coder pads with 0 bits at EOF
        int b = static_cast<int>((bitBuf >> (bitCount - 1)) & 1u);
        bitCount -= 1;
        return b;
    }

    int readBitChecked() {
        refill(1);
        if (bitCount < 1) return -1;
        int b = static_cast<int>((bitBuf >> (bitCount - 1)) & 1u);
        bitCount -= 1;
        return b;
    }

    uint32_t readBits(int n) {
        uint32_t v = 0;
        for (int i = 0; i < n; ++i) {
            v = (v << 1) | static_cast<uint32_t>(readBit());
        }
        return v;
    }
};

// =========================================================================
// Prefix Code Tree (for StuffIt Method 13)
// =========================================================================

struct PrefixTree {
    struct Node {
        int child[2] = {-1, -1};
        int symbol = -1;
    };
    std::vector<Node> nodes;

    PrefixTree() { nodes.push_back(Node{}); }

    void clear() {
        nodes.clear();
        nodes.push_back(Node{});
    }

    // Add code where bit 0 is the FIRST bit read from stream (LSB-first code table)
    void addCodeLowBitFirst(int symbol, uint32_t code, int length) {
        int cur = 0;
        for (int i = 0; i < length; ++i) {
            int b = static_cast<int>((code >> i) & 1u);
            if (nodes[cur].child[b] < 0) {
                nodes[cur].child[b] = static_cast<int>(nodes.size());
                nodes.push_back(Node{});
            }
            cur = nodes[cur].child[b];
        }
        nodes[cur].symbol = symbol;
    }

    // Add code where bit (length - 1) is the FIRST bit read from stream (canonical MSB-first)
    void addCodeHighBitFirst(int symbol, uint32_t code, int length) {
        int cur = 0;
        for (int i = length - 1; i >= 0; --i) {
            int b = static_cast<int>((code >> i) & 1u);
            if (nodes[cur].child[b] < 0) {
                nodes[cur].child[b] = static_cast<int>(nodes.size());
                nodes.push_back(Node{});
            }
            cur = nodes[cur].child[b];
        }
        nodes[cur].symbol = symbol;
    }

    // Build canonical prefix tree (shortest codes start at all zeros)
    bool buildFromLengths(const int* lengths, int numSymbols, int maxLen = 32) {
        clear();
        uint32_t code = 0;
        bool any = false;
        for (int len = 1; len <= maxLen; ++len) {
            for (int sym = 0; sym < numSymbols; ++sym) {
                if (lengths[sym] == len) {
                    addCodeHighBitFirst(sym, code, len);
                    code++;
                    any = true;
                }
            }
            code <<= 1;
        }
        return any;
    }

    int decodeLE(BitReaderLE& br) const {
        int cur = 0;
        while (cur >= 0) {
            if (nodes[cur].symbol >= 0) return nodes[cur].symbol;
            int b = br.readBit();
            if (b < 0) return -1;
            cur = nodes[cur].child[b];
        }
        return -1;
    }
};

// =========================================================================
// StuffIt Method 13 Static Tables (Standard SIT13 Presets + MetaCode)
// =========================================================================

static const int kSit13FirstLengths1[321] = {
     4, 5, 7, 8, 8, 9, 9, 9, 9, 7, 9, 9, 9, 8, 9, 9,
     9, 9, 9, 9, 9, 9, 9,10, 9, 9,10,10, 9,10, 9, 9,
     5, 9, 9, 9, 9,10, 9, 9, 9, 9, 9, 9, 9, 9, 7, 9,
     9, 8, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9,
     9, 8, 9, 9, 8, 8, 9, 9, 9, 9, 9, 9, 9, 7, 8, 9,
     7, 9, 9, 7, 7, 9, 9, 9, 9,10, 9,10,10,10, 9, 9,
     9, 5, 9, 8, 7, 5, 9, 8, 8, 7, 9, 9, 8, 8, 5, 5,
     7,10, 5, 8, 5, 8, 9, 9, 9, 9, 9,10, 9, 9,10, 9,
     9,10,10,10,10,10,10,10, 9,10,10,10,10,10,10,10,
     9,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,
     9,10,10,10,10,10,10,10, 9, 9,10,10,10,10,10,10,
    10,10,10,10,10,10,10,10,10,10, 9,10,10,10,10,10,
     9,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,
    10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,
     9,10,10,10,10,10,10,10,10,10,10,10, 9, 9,10,10,
     9,10,10,10,10,10,10,10, 9,10,10,10, 9,10, 9, 5,
     6, 5, 5, 8, 9, 9, 9, 9, 9, 9,10,10,10, 9,10,10,
    10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,
    10,10,10, 9,10, 9, 9, 9,10, 9,10, 9,10, 9,10, 9,
    10,10,10, 9,10, 9,10,10, 9, 9, 9, 6, 9, 9,10, 9,
     5
};

static const int kSit13SecondLengths1[321] = {
     4, 5, 6, 6, 7, 7, 6, 7, 7, 7, 6, 8, 7, 8, 8, 8,
     8, 9, 6, 9, 8, 9, 8, 9, 9, 9, 8,10, 5, 9, 7, 9,
     6, 9, 8,10, 9,10, 8, 8, 9, 9, 7, 9, 8, 9, 8, 9,
     8, 8, 6, 9, 9, 8, 8, 9, 9,10, 8, 9, 9,10, 8,10,
     8, 8, 8, 8, 8, 9, 7,10, 6, 9, 9,11, 7, 8, 8, 9,
     8,10, 7, 8, 6, 9,10, 9, 9,10, 8,11, 9,11, 9,10,
     9, 8, 9, 8, 8, 8, 8,10, 9, 9,10,10, 8, 9, 8, 8,
     8,11, 9, 8, 8, 9, 9,10, 8,11,10,10, 8,10, 9,10,
     8, 9, 9,11, 9,11, 9,10,10,11,10,12, 9,12,10,11,
    10,11, 9,10,10,11,10,11,10,11,10,11,10,10,10, 9,
     9, 9, 8, 7, 6, 8,11,11, 9,12,10,12, 9,11,11,11,
    10,12,11,11,10,12,10,11,10,10,10,11,10,11,11,11,
     9,12,10,12,11,12,10,11,10,12,11,12,11,12,11,12,
    10,12,11,12,11,11,10,12,10,11,10,12,10,12,10,12,
    10,11,11,11,10,11,11,11,10,12,11,12,10,10,11,11,
     9,12,11,12,10,11,10,12,10,11,10,12,10,11,10, 7,
     5, 4, 6, 6, 7, 7, 7, 8, 8, 7, 7, 6, 8, 6, 7, 7,
     9, 8, 9, 9,10,11,11,11,12,11,10,11,12,11,12,11,
    12,12,12,12,11,12,12,11,12,11,12,11,13,11,12,10,
    13,10,14,14,13,14,15,14,16,15,15,18,18,18, 9,18,
     8
};

static const int kSit13OffsetLengths1[11] = { 5, 6, 3, 3, 3, 3, 3, 3, 3, 4, 6 };

static const int kSit13FirstLengths2[321] = {
     4, 7, 7, 8, 7, 8, 8, 8, 8, 7, 8, 7, 8, 7, 9, 8,
     8, 8, 9, 9, 9, 9,10,10, 9,10,10,10,10,10, 9, 9,
     5, 9, 8, 9, 9,11,10, 9, 8, 9, 9, 9, 8, 9, 7, 8,
     8, 8, 9, 9, 9, 9, 9,10, 9, 9, 9,10, 9, 9,10, 9,
     8, 8, 7, 7, 7, 8, 8, 9, 8, 8, 9, 9, 8, 8, 7, 8,
     7,10, 8, 7, 7, 9, 9, 9, 9,10,10,11,11,11,10, 9,
     8, 6, 8, 7, 7, 5, 7, 7, 7, 6, 9, 8, 6, 7, 6, 6,
     7, 9, 6, 6, 6, 7, 8, 8, 8, 8, 9,10, 9,10, 9, 9,
     8, 9,10,10, 9,10,10, 9, 9,10,10,10,10,10,10,10,
     9,10,10,11,10,10,10,10,10,10,10,11,10,11,10,10,
     9,11,10,10,10,10,10,10, 9, 9,10,11,10,11,10,11,
    10,12,10,11,10,12,11,12,10,12,10,11,10,11,11,11,
     9,10,11,11,11,12,12,10,10,10,11,11,10,11,10,10,
     9,11,10,11,10,11,11,11,10,11,11,12,11,11,10,10,
    10,11,10,10,11,11,12,10,10,11,11,12,11,11,10,11,
     9,12,10,11,11,11,10,11,10,11,10,11, 9,10, 9, 7,
     3, 5, 6, 6, 7, 7, 8, 8, 8, 9, 9, 9,11,10,10,10,
    12,13,11,12,12,11,13,12,12,11,12,12,13,12,14,13,
    14,13,15,13,14,15,15,14,13,15,15,14,15,14,15,15,
    14,15,13,13,14,15,15,14,14,16,16,15,15,15,12,15,
    10
};

static const int kSit13SecondLengths2[321] = {
     5, 6, 6, 6, 6, 7, 7, 7, 7, 7, 7, 8, 7, 8, 7, 7,
     7, 8, 8, 8, 8, 9, 8, 9, 8, 9, 9, 9, 7, 9, 8, 8,
     6, 9, 8, 9, 8, 9, 8, 9, 8, 9, 8, 9, 8, 9, 8, 8,
     8, 8, 8, 9, 8, 9, 8, 9, 9,10, 8,10, 8, 9, 9, 8,
     8, 8, 7, 8, 8, 9, 8, 9, 7, 9, 8,10, 8, 9, 8, 9,
     8, 9, 8, 8, 8, 9, 9, 9, 9,10, 9,11, 9,10, 9,10,
     8, 8, 8, 9, 8, 8, 8, 9, 9, 8, 9,10, 8, 9, 8, 8,
     8,11, 8, 7, 8, 9, 9, 9, 9,10, 9,10, 9,10, 9, 8,
     8, 9, 9,10, 9,10, 9,10, 8,10, 9,10, 9,11,10,11,
     9,11,10,10,10,11, 9,11, 9,10, 9,11, 9,11,10,10,
     9,10, 9, 9, 8,10, 9,11, 9, 9, 9,11,10,11, 9,11,
     9,11, 9,11,10,11,10,11,10,11, 9,10,10,11,10,10,
     8,10, 9,10,10,11, 9,11, 9,10,10,11, 9,10,10, 9,
     9,10, 9,10, 9,10, 9,10, 9,11, 9,11,10,10, 9,10,
     9,11, 9,11, 9,11, 9,10, 9,11, 9,11, 9,11, 9,10,
     8,11, 9,10, 9,10, 9,10, 8,10, 8, 9, 8, 9, 8, 7,
     4, 4, 5, 6, 6, 6, 7, 7, 7, 7, 8, 8, 8, 7, 8, 8,
     9, 9,10,10,10,10,10,10,11,11,10,10,12,11,11,12,
    12,11,12,12,11,12,12,12,12,12,12,11,12,11,13,12,
    13,12,13,14,14,14,15,13,14,13,14,18,18,17, 7,16,
     9
};

static const int kSit13OffsetLengths2[13] = { 5, 6, 4, 4, 3, 3, 3, 3, 3, 4, 4, 4, 6 };

static const int kSit13FirstLengths3[321] = {
     6, 6, 6, 6, 6, 9, 8, 8, 4, 9, 8, 9, 8, 9, 9, 9,
     8, 9, 9,10, 8,10,10,10, 9,10,10,10, 9,10,10, 9,
     9, 9, 8,10, 9,10, 9,10, 9,10, 9,10, 9, 9, 8, 9,
     8, 9, 9, 9,10,10,10,10, 9, 9, 9,10, 9,10, 9, 9,
     7, 8, 8, 9, 8, 9, 9, 9, 8, 9, 9,10, 9, 9, 8, 9,
     8, 9, 8, 8, 8, 9, 9, 9, 9, 9,10,10,10,10,10, 9,
     8, 8, 9, 8, 9, 7, 8, 8, 9, 8,10,10, 8, 9, 8, 8,
     8,10, 8, 8, 8, 8, 9, 9, 9, 9,10,10,10,10,10, 9,
     7, 9, 9,10,10,10,10,10, 9,10,10,10,10,10,10, 9,
     9,10,10,10,10,10,10,10,10, 9,10,10,10,10,10,10,
     9,10,10,10,10,10,10,10, 9, 9, 9,10,10,10,10,10,
    10,10,10,10,10,10,10,10,10,10, 9,10,10,10,10, 9,
     8, 9,10,10,10,10,10,10,10,10,10,10, 9,10,10,10,
     9,10,10,10,10,10,10,10,10,10,10,10,10,10,10, 9,
     9,10,10,10,10,10,10, 9,10,10,10,10,10,10, 9, 9,
     9,10,10,10,10,10,10, 9, 9,10, 9, 9, 8, 9, 8, 9,
     4, 6, 6, 6, 7, 8, 8, 9, 9,10,10,10, 9,10,10,10,
    10,10,10,10,10,10,10,10,10,10,10,10,10,10, 7,10,
    10,10, 7,10,10, 7, 7, 7, 7, 7, 6, 7,10, 7, 7,10,
     7, 7, 7, 6, 7, 6, 6, 7, 7, 6, 6, 9, 6, 9,10, 6,
    10
};

static const int kSit13SecondLengths3[321] = {
     5, 6, 6, 6, 6, 7, 7, 7, 6, 8, 7, 8, 7, 9, 8, 8,
     7, 7, 8, 9, 9, 9, 9,10, 8, 9, 9,10, 8,10, 9, 8,
     6,10, 8,10, 8,10, 9, 9, 9, 9, 9,10, 9, 9, 8, 9,
     8, 9, 8, 9, 9,10, 9,10, 9, 9, 8,10, 9,11,10, 8,
     8, 8, 8, 9, 7, 9, 9,10, 8, 9, 8,11, 9,10, 9,10,
     8, 9, 9, 9, 9, 8, 9, 9,10,10,10,12,10,11,10,10,
     8, 9, 9, 9, 8, 9, 8, 8,10, 9,10,11, 8,10, 9, 9,
     8,12, 8, 9, 9, 9, 9, 8, 9,10, 9,12,10,10,10, 8,
     7,11,10, 9,10,11, 9,11, 7,11,10,12,10,12,10,11,
     9,11, 9,12,10,12,10,12,10, 9,11,12,10,12,10,11,
     9,10, 9,10, 9,11,11,12, 9,10, 8,12,11,12, 9,12,
    10,12,10,13,10,12,10,12,10,12,10, 9,10,12,10, 9,
     8,11,10,12,10,12,10,12,10,11,10,12, 8,12,10,11,
    10,10,10,12, 9,11,10,12,10,12,11,12,10, 9,10,12,
     9,10,10,12,10,11,10,11,10,12, 8,12, 9,12, 8,12,
     8,11,10,11,10,11, 9,10, 8,10, 9, 9, 8, 9, 8, 7,
     4, 3, 5, 5, 6, 5, 6, 6, 7, 7, 8, 8, 8, 7, 7, 7,
     9, 8, 9, 9,11, 9,11, 9, 8, 9, 9,11,12,11,12,12,
    13,13,12,13,14,13,14,13,14,13,13,13,12,13,13,12,
    13,13,14,14,13,13,14,14,14,14,15,18,17,18, 8,16,
    10
};

static const int kSit13OffsetLengths3[14] = { 6, 7, 4, 4, 3, 3, 3, 3, 3, 4, 4, 4, 5, 7 };

static const int kSit13FirstLengths4[321] = {
     2, 6, 6, 7, 7, 8, 7, 8, 7, 8, 8, 9, 8, 9, 9, 9,
     8, 8, 9, 9, 9,10,10, 9, 8,10, 9,10, 9,10, 9, 9,
     6, 9, 8, 9, 9,10, 9, 9, 9,10, 9, 9, 9, 9, 8, 8,
     8, 8, 8, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9,10,10, 9,
     7, 7, 8, 8, 8, 8, 9, 9, 7, 8, 9,10, 8, 8, 7, 8,
     8,10, 8, 8, 8, 9, 8, 9, 9,10, 9,11,10,11, 9, 9,
     8, 7, 9, 8, 8, 6, 8, 8, 8, 7,10, 9, 7, 8, 7, 7,
     8,10, 7, 7, 7, 8, 9, 9, 9, 9,10,11, 9,11,10, 9,
     7, 9,10,10,10,11,11,10,10,11,10,10,10,11,11,10,
     9,10,10,11,10,11,10,11,10,10,10,11,10,11,10,10,
     9,10,10,11,10,10,10,10, 9,10,10,10,10,11,10,11,
    10,11,10,11,11,11,10,12,10,11,10,11,10,11,11,10,
     8,10,10,11,10,11,11,11,10,11,10,11,10,11,11,11,
     9,10,11,11,10,11,11,11,10,11,11,11,10,10,10,10,
    10,11,10,10,11,11,10,10, 9,11,10,10,11,11,10,10,
    10,11,10,10,10,10,10,10, 9,11,10,10, 8,10, 8, 6,
     5, 6, 6, 7, 7, 8, 8, 8, 9,10,11,10,10,11,11,12,
    12,10,11,12,12,12,12,13,13,13,13,13,12,13,13,15,
    14,12,14,15,16,12,12,13,15,14,16,15,17,18,15,17,
    16,15,15,15,15,13,13,10,14,12,13,17,17,18,10,17,
     4
};

static const int kSit13SecondLengths4[321] = {
     4, 5, 6, 6, 6, 6, 7, 7, 6, 7, 7, 9, 6, 8, 8, 7,
     7, 8, 8, 8, 6, 9, 8, 8, 7, 9, 8, 9, 8, 9, 8, 9,
     6, 9, 8, 9, 8,10, 9, 9, 8,10, 8,10, 8, 9, 8, 9,
     8, 8, 7, 9, 9, 9, 9, 9, 8,10, 9,10, 9,10, 9, 8,
     7, 8, 9, 9, 8, 9, 9, 9, 7,10, 9,10, 9, 9, 8, 9,
     8, 9, 8, 8, 8, 9, 9,10, 9, 9, 8,11, 9,11,10,10,
     8, 8,10, 8, 8, 9, 9, 9,10, 9,10,11, 9, 9, 9, 9,
     8, 9, 8, 8, 8,10,10, 9, 9, 8,10,11,10,11,11, 9,
     8, 9,10,11, 9,10,11,11, 9,12,10,10,10,12,11,11,
     9,11,11,12, 9,11, 9,10,10,10,10,12, 9,11,10,11,
     9,11,11,11,10,11,11,12, 9,10,10,12,11,11,10,11,
     9,11,10,11,10,11, 9,11,11, 9, 8,11,10,11,11,10,
     7,12,11,11,11,11,11,12,10,12,11,13,11,10,12,11,
    10,11,10,11,10,11,11,11,10,12,11,11,10,11,10,10,
    10,11,10,12,11,12,10,11, 9,11,10,11,10,11,10,12,
     9,11,11,11, 9,11,10,10, 9,11,10,10, 9,10, 9, 7,
     4, 5, 5, 5, 6, 6, 7, 6, 8, 7, 8, 9, 9, 7, 8, 8,
    10, 9,10,10,12,10,11,11,11,11,10,11,12,11,11,11,
    11,11,13,12,11,12,13,12,12,12,13,11, 9,12,13, 7,
    13,11,13,11,10,11,13,15,15,12,14,15,15,15, 6,15,
     5
};

static const int kSit13OffsetLengths4[11] = { 3, 6, 5, 4, 2, 3, 3, 3, 4, 4, 6 };

static const int kSit13FirstLengths5[321] = {
     7, 9, 9, 9, 9, 9, 9, 9, 9, 8, 9, 9, 9, 7, 9, 9,
     9, 9, 9, 9, 9, 9, 9,10, 9,10, 9,10, 9,10, 9, 9,
     5, 9, 7, 9, 9, 9, 9, 9, 7, 7, 7, 9, 7, 7, 8, 7,
     8, 8, 7, 7, 9, 9, 9, 9, 7, 7, 7, 9, 9, 9, 9, 9,
     9, 7, 9, 7, 7, 7, 7, 9, 9, 7, 9, 9, 7, 7, 7, 7,
     7, 9, 7, 8, 7, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9,
     9, 7, 8, 7, 7, 7, 8, 8, 6, 7, 9, 7, 7, 8, 7, 5,
     6, 9, 5, 7, 5, 6, 7, 7, 9, 8, 9, 9, 9, 9, 9, 9,
     9, 9,10, 9,10,10,10, 9, 9,10,10,10,10,10,10,10,
     9,10,10,10,10,10,10,10,10,10,10,10, 9,10,10,10,
     9,10,10,10, 9, 9,10, 9, 9, 9, 9,10,10,10,10,10,
    10,10,10,10,10,10, 9,10,10,10,10,10,10,10,10,10,
     9,10,10,10, 9,10,10,10, 9, 9, 9,10,10,10,10,10,
     9,10, 9,10,10, 9,10,10, 9,10,10,10,10,10,10,10,
     9,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,
     9,10,10,10,10,10,10,10, 9,10, 9,10, 9,10,10, 9,
     5, 6, 8, 8, 7, 7, 7, 9, 9, 9, 9, 9, 9, 9, 9, 9,
     9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9,
     9,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,
    10,10,10,10,10,10,10,10, 9,10,10, 5,10, 8, 9, 8,
     9
};

static const int kSit13SecondLengths5[321] = {
     8,10,11,11,11,12,11,11,12, 6,11,12,10, 5,12,12,
    12,12,12,12,12,13,13,14,13,13,12,13,12,13,12,15,
     4,10, 7, 9,11,11,10, 9, 6, 7, 8, 9, 6, 7, 6, 7,
     8, 7, 7, 8, 8, 8, 8, 8, 8, 9, 8, 7,10, 9,10,10,
    11, 7, 8, 6, 7, 8, 8, 9, 8, 7,10,10, 8, 7, 8, 8,
     7,10, 7, 6, 7, 9, 9, 8,11,11,11,10,11,11,11, 8,
    11, 6, 7, 6, 6, 6, 6, 8, 7, 6,10, 9, 6, 7, 6, 6,
     7,10, 6, 5, 6, 7, 7, 7,10, 8,11, 9,13, 7,14,16,
    12,14,14,15,15,16,16,14,15,15,15,15,15,15,15,15,
    14,15,13,14,14,16,15,17,14,17,15,17,12,14,13,16,
    12,17,13,17,14,13,13,14,14,12,13,15,15,14,15,17,
    14,17,15,14,15,16,12,16,15,14,15,16,15,16,17,17,
    15,15,17,17,13,14,15,15,13,12,16,16,17,14,15,16,
    15,15,13,13,15,13,16,17,15,17,17,17,16,17,14,17,
    14,16,15,17,15,15,14,17,15,17,15,16,15,15,16,16,
    14,17,17,15,15,16,15,17,15,14,16,16,16,16,16,12,
     4, 4, 5, 5, 6, 6, 6, 7, 7, 7, 8, 8, 8, 8, 9, 9,
     9, 9, 9,10,10,10,11,10,11,11,11,11,11,12,12,12,
    13,13,12,13,12,14,14,12,13,13,13,13,14,12,13,13,
    14,14,14,13,14,14,15,15,13,15,13,17,17,17, 9,17,
     7
};

static const int kSit13OffsetLengths5[11] = { 6, 7, 7, 6, 4, 3, 2, 2, 3, 3, 6 };

static const int* kSit13FirstTables[5] = {
    kSit13FirstLengths1, kSit13FirstLengths2, kSit13FirstLengths3,
    kSit13FirstLengths4, kSit13FirstLengths5
};
static const int* kSit13SecondTables[5] = {
    kSit13SecondLengths1, kSit13SecondLengths2, kSit13SecondLengths3,
    kSit13SecondLengths4, kSit13SecondLengths5
};
static const int* kSit13OffsetTables[5] = {
    kSit13OffsetLengths1, kSit13OffsetLengths2, kSit13OffsetLengths3,
    kSit13OffsetLengths4, kSit13OffsetLengths5
};
static const int kSit13OffsetSizes[5] = { 11, 13, 14, 11, 11 };

static const uint32_t kSit13MetaCodes[37] = {
    0x5d8, 0x058, 0x040, 0x0c0, 0x000, 0x078, 0x02b, 0x014,
    0x00c, 0x01c, 0x01b, 0x00b, 0x010, 0x020, 0x038, 0x018,
    0x0d8, 0xbd8, 0x180, 0x680, 0x380, 0xf80, 0x780, 0x480,
    0x080, 0x280, 0x3d8, 0xfd8, 0x7d8, 0x9d8, 0x1d8, 0x004,
    0x001, 0x002, 0x007, 0x003, 0x008
};
static const int kSit13MetaLengths[37] = {
    11, 8, 8, 8, 8, 7, 6, 5, 5, 5, 5, 6, 5, 6, 7, 7, 9, 12,
    10, 11, 11, 12, 12, 11, 11, 11, 12, 12, 12, 12, 12, 5, 2, 2, 3, 4, 5
};

// =========================================================================
// StuffIt Method 15 (Arsenic) Arithmetic Model & Randomization Table
// =========================================================================

static const uint16_t kArsenicRandTable[256] = {
    0xee,  0x56,  0xf8,  0xc3,  0x9d,  0x9f,  0xae,  0x2c,
    0xad,  0xcd,  0x24,  0x9d,  0xa6, 0x101,  0x18,  0xb9,
    0xa1,  0x82,  0x75,  0xe9,  0x9f,  0x55,  0x66,  0x6a,
    0x86,  0x71,  0xdc,  0x84,  0x56,  0x96,  0x56,  0xa1,
    0x84,  0x78,  0xb7,  0x32,  0x6a,   0x3,  0xe3,   0x2,
    0x11, 0x101,   0x8,  0x44,  0x83, 0x100,  0x43,  0xe3,
    0x1c,  0xf0,  0x86,  0x6a,  0x6b,   0xf,   0x3,  0x2d,
    0x86,  0x17,  0x7b,  0x10,  0xf6,  0x80,  0x78,  0x7a,
    0xa1,  0xe1,  0xef,  0x8c,  0xf6,  0x87,  0x4b,  0xa7,
    0xe2,  0x77,  0xfa,  0xb8,  0x81,  0xee,  0x77,  0xc0,
    0x9d,  0x29,  0x20,  0x27,  0x71,  0x12,  0xe0,  0x6b,
    0xd1,  0x7c,   0xa,  0x89,  0x7d,  0x87,  0xc4, 0x101,
    0xc1,  0x31,  0xaf,  0x38,   0x3,  0x68,  0x1b,  0x76,
    0x79,  0x3f,  0xdb,  0xc7,  0x1b,  0x36,  0x7b,  0xe2,
    0x63,  0x81,  0xee,   0xc,  0x63,  0x8b,  0x78,  0x38,
    0x97,  0x9b,  0xd7,  0x8f,  0xdd,  0xf2,  0xa3,  0x77,
    0x8c,  0xc3,  0x39,  0x20,  0xb3,  0x12,  0x11,   0xe,
    0x17,  0x42,  0x80,  0x2c,  0xc4,  0x92,  0x59,  0xc8,
    0xdb,  0x40,  0x76,  0x64,  0xb4,  0x55,  0x1a,  0x9e,
    0xfe,  0x5f,   0x6,  0x3c,  0x41,  0xef,  0xd4,  0xaa,
    0x98,  0x29,  0xcd,  0x1f,   0x2,  0xa8,  0x87,  0xd2,
    0xa0,  0x93,  0x98,  0xef,   0xc,  0x43,  0xed,  0x9d,
    0xc2,  0xeb,  0x81,  0xe9,  0x64,  0x23,  0x68,  0x1e,
    0x25,  0x57,  0xde,  0x9a,  0xcf,  0x7f,  0xe5,  0xba,
    0x41,  0xea,  0xea,  0x36,  0x1a,  0x28,  0x79,  0x20,
    0x5e,  0x18,  0x4e,  0x7c,  0x8e,  0x58,  0x7a,  0xef,
    0x91,   0x2,  0x93,  0xbb,  0x56,  0xa1,  0x49,  0x1b,
    0x79,  0x92,  0xf3,  0x58,  0x4f,  0x52,  0x9c,   0x2,
    0x77,  0xaf,  0x2a,  0x8f,  0x49,  0xd0,  0x99,  0x4d,
    0x98, 0x101,  0x60,  0x93, 0x100,  0x75,  0x31,  0xce,
    0x49,  0x20,  0x56,  0x57,  0xe2,  0xf5,  0x26,  0x2b,
    0x8a,  0xbf,  0xde,  0xd0,  0x83,  0x34,  0xf4,  0x17
};

struct ArithModel {
    int totalFreq = 0;
    int increment = 1;
    int freqLimit = 256;
    int numSymbols = 0;
    int symbols[128]{};
    int freqs[128]{};

    void init(int firstSym, int lastSym, int inc, int limit) {
        increment = inc;
        freqLimit = limit;
        numSymbols = lastSym - firstSym + 1;
        for (int i = 0; i < numSymbols; ++i) symbols[i] = firstSym + i;
        reset();
    }

    void reset() {
        totalFreq = increment * numSymbols;
        for (int i = 0; i < numSymbols; ++i) freqs[i] = increment;
    }

    void bump(int idx) {
        freqs[idx] += increment;
        totalFreq += increment;
        if (totalFreq > freqLimit) {
            totalFreq = 0;
            for (int i = 0; i < numSymbols; ++i) {
                freqs[i] = (freqs[i] + 1) >> 1;
                totalFreq += freqs[i];
            }
        }
    }
};

struct ArithDecoder {
    static constexpr int kNumBits = 26;
    static constexpr int kOne = 1 << (kNumBits - 1);
    static constexpr int kHalf = 1 << (kNumBits - 2);

    BitReaderMSB* br = nullptr;
    int range = kOne;
    int code = 0;

    void init(BitReaderMSB* reader) {
        br = reader;
        range = kOne;
        code = static_cast<int>(br->readBits(kNumBits));
    }

    void advance(int symLow, int symSize, int symTot) {
        int renorm = range / symTot;
        int lowIncr = renorm * symLow;
        code -= lowIncr;
        if (symLow + symSize == symTot) range -= lowIncr;
        else range = symSize * renorm;

        while (range <= kHalf) {
            range <<= 1;
            code = (code << 1) | br->readBit();
        }
    }

    int nextSymbol(ArithModel& m) {
        int denom = range / m.totalFreq;
        if (denom <= 0) denom = 1;
        int freq = code / denom;
        int cum = 0;
        int n = 0;
        for (; n < m.numSymbols - 1; ++n) {
            if (cum + m.freqs[n] > freq) break;
            cum += m.freqs[n];
        }
        advance(cum, m.freqs[n], m.totalFreq);
        m.bump(n);
        return m.symbols[n];
    }

    uint32_t nextBits(ArithModel& m, int bits) {
        uint32_t res = 0;
        for (int i = 0; i < bits; ++i) {
            if (nextSymbol(m)) res |= (1u << i);
        }
        return res;
    }
};

// =========================================================================
// StuffIt Magic Detection Helpers
// =========================================================================

static bool isStuffItClassicAt(const std::vector<uint8_t>& raw, size_t off) {
    if (off + 22 > raw.size()) return false;
    const uint8_t* p = raw.data() + off;
    if (std::memcmp(p + 10, "rLau", 4) != 0) return false;
    static const char* kMagics[] = {"SIT!", "ST46", "ST50", "ST60", "ST65", "STin", "STi2", "STi3", "STi4"};
    for (const char* m : kMagics) {
        if (std::memcmp(p, m, 4) == 0) return true;
    }
    return false;
}

static bool isStuffIt5At(const std::vector<uint8_t>& raw, size_t off) {
    if (off + 100 > raw.size()) return false;
    const uint8_t* p = raw.data() + off;
    if (std::memcmp(p, "StuffIt (c)1997-", 16) != 0) return false;
    return p[82] == 5;
}

static bool findZipEOCD(const std::vector<uint8_t>& raw, size_t& outEocdOff) {
    if (raw.size() < 22) return false;
    size_t minOff = (raw.size() > 65557u) ? (raw.size() - 65557u) : 0u;
    for (size_t pos = raw.size() - 22u;; --pos) {
        if (raw[pos] == 0x50u && raw[pos + 1] == 0x4Bu &&
            raw[pos + 2] == 0x05u && raw[pos + 3] == 0x06u) {
            uint16_t commentLen = rd16LE(raw.data() + pos + 20);
            if (pos + 22u + commentLen == raw.size()) {
                uint32_t cdSize = rd32LE(raw.data() + pos + 12);
                uint32_t cdOff  = rd32LE(raw.data() + pos + 16);
                if (static_cast<uint64_t>(cdOff) + static_cast<uint64_t>(cdSize) <= pos) {
                    outEocdOff = pos;
                    return true;
                }
            }
        }
        if (pos == minOff) break;
    }
    return false;
}

static bool isZipBuffer(const std::vector<uint8_t>& raw) {
    if (raw.size() < 22) return false;
    size_t eocd = 0;
    if (findZipEOCD(raw, eocd)) return true;
    // Fallback for streamed/truncated ZIP starting directly with a Local File Header
    if (raw.size() >= 30 &&
        raw[0] == 0x50u && raw[1] == 0x4Bu && raw[2] == 0x03u && raw[3] == 0x04u) {
        uint16_t nameLen = rd16LE(raw.data() + 26);
        uint16_t method  = rd16LE(raw.data() + 8);
        if (nameLen > 0 && nameLen <= 1024 && (method == 0u || method == 8u)) {
            return true;
        }
    }
    return false;
}

static bool findStuffItHeader(const std::vector<uint8_t>& raw, size_t& outOff, bool& outIsSit5) {
    if (isStuffIt5At(raw, 0)) { outOff = 0; outIsSit5 = true; return true; }
    if (isStuffItClassicAt(raw, 0)) { outOff = 0; outIsSit5 = false; return true; }

    // Scan first 512 KB for embedded StuffIt archive inside 68k/PPC/Fat .sea self-extracting stubs
    size_t limit = std::min<size_t>(raw.size(), 524288u);
    for (size_t i = 1; i + 22 <= limit; ++i) {
        if (raw[i] == 'S') {
            if (isStuffIt5At(raw, i)) { outOff = i; outIsSit5 = true; return true; }
            if (isStuffItClassicAt(raw, i)) { outOff = i; outIsSit5 = false; return true; }
        }
    }
    return false;
}

static bool looksLikeBinHex(const std::vector<uint8_t>& raw) {
    if (raw.size() < 32) return false;
    size_t start = 0;
    if (raw.size() >= 3 && raw[0] == 0xEFu && raw[1] == 0xBBu && raw[2] == 0xBFu) {
        start = 3;
    }
    size_t scanLen = std::min<size_t>(raw.size() - start, 8192u);
    std::string head(reinterpret_cast<const char*>(raw.data() + start), scanLen);
    std::string lowHead = toLowerCopy(head);
    if (lowHead.find("must be converted with binhex") != std::string::npos) return true;
    // Also tolerate stripped BinHex starting directly with ':' and valid 64-char alphabet
    size_t pos = start;
    while (pos < start + scanLen &&
           (raw[pos] == ' ' || raw[pos] == '\t' || raw[pos] == '\r' || raw[pos] == '\n')) {
        pos++;
    }
    if (pos < start + scanLen && raw[pos] == ':') {
        size_t colon2 = head.find(':', (pos - start) + 1);
        if (colon2 != std::string::npos && colon2 - (pos - start) >= 24) return true;
    }
    return false;
}

} // namespace

// =========================================================================
// Public CRC Helpers
// =========================================================================

uint16_t ArchiveExtractor::crc16Xmodem(const uint8_t* data, size_t len, uint16_t init) {
    uint16_t crc = init;
    for (size_t i = 0; i < len; ++i) {
        crc ^= static_cast<uint16_t>(data[i]) << 8;
        for (int b = 0; b < 8; ++b) {
            crc = (crc & 0x8000u) ? static_cast<uint16_t>((crc << 1) ^ 0x1021u)
                                  : static_cast<uint16_t>(crc << 1);
        }
    }
    return crc;
}

uint16_t ArchiveExtractor::crc16Arc(const uint8_t* data, size_t len, uint16_t init) {
    uint16_t crc = init;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            crc = (crc & 1u) ? static_cast<uint16_t>((crc >> 1) ^ 0xA001u)
                             : static_cast<uint16_t>(crc >> 1);
        }
    }
    return crc;
}

// =========================================================================
// Format Detection
// =========================================================================

bool ArchiveExtractor::isArchiveFilename(const std::string& filename) {
    return hasEndingCI(filename, ".zip") ||
           hasEndingCI(filename, ".sit") ||
           hasEndingCI(filename, ".hqx") ||
           hasEndingCI(filename, ".sea");
}

bool ArchiveExtractor::isArchiveBuffer(const std::vector<uint8_t>& raw, const std::string& filename) {
    if (isZipBuffer(raw)) return true;
    size_t off = 0;
    bool isSit5 = false;
    if (findStuffItHeader(raw, off, isSit5)) return true;
    if (looksLikeBinHex(raw)) return true;

    // Check if this is a MacBinary wrapper around a .zip / .sit / .sea / .hqx archive!
    MacFileRecord mb;
    if (DiskLoader::parseMacBinary(raw, mb)) {
        if (!mb.dataFork.empty()) {
            if (isZipBuffer(mb.dataFork)) return true;
            if (findStuffItHeader(mb.dataFork, off, isSit5)) return true;
            if (looksLikeBinHex(mb.dataFork)) return true;
        }
        if (isArchiveFilename(mb.name)) return true;
    }

    (void)filename;
    return false;
}

// =========================================================================
// Codec 0 (ZIP): Clean-Room RFC 1951 Raw DEFLATE Decompressor
// =========================================================================

bool ArchiveExtractor::decompressDeflateRaw(const uint8_t* src, size_t srcLen, size_t expectedLen,
                                            std::vector<uint8_t>& out, size_t maxOut) {
    out.clear();
    size_t cap = std::min(maxOut, kMaxExtractBytes);
    if (expectedLen > cap) return false;
    if (expectedLen > 0) out.reserve(expectedLen);

    static const int kLenBase[29] = {
        3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
        35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258
    };
    static const int kLenExtra[29] = {
        0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
        3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0
    };
    static const int kDistBase[30] = {
        1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
        257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577
    };
    static const int kDistExtra[30] = {
        0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
        7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13
    };
    static const int kCodeLenOrder[19] = {
        16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15
    };

    BitReaderLE br(src, srcLen);
    PrefixTree fixedLitTree, fixedDistTree;
    bool fixedBuilt = false;

    auto ensureFixedTrees = [&]() {
        if (fixedBuilt) return;
        int litLens[288];
        for (int i = 0; i <= 143; ++i) litLens[i] = 8;
        for (int i = 144; i <= 255; ++i) litLens[i] = 9;
        for (int i = 256; i <= 279; ++i) litLens[i] = 7;
        for (int i = 280; i <= 287; ++i) litLens[i] = 8;
        fixedLitTree.buildFromLengths(litLens, 288, 15);

        int distLens[32];
        for (int i = 0; i < 32; ++i) distLens[i] = 5;
        fixedDistTree.buildFromLengths(distLens, 32, 15);
        fixedBuilt = true;
    };

    PrefixTree dynLitTree, dynDistTree, codeLenTree;

    for (;;) {
        int bfinal = br.readBit();
        if (bfinal < 0) return false;
        int btype = static_cast<int>(br.readBits(2));

        if (btype == 0) {
            // Stored (uncompressed) block
            br.alignToByte();
            uint8_t b0 = 0, b1 = 0, b2 = 0, b3 = 0;
            if (!br.readAlignedByte(b0) || !br.readAlignedByte(b1) ||
                !br.readAlignedByte(b2) || !br.readAlignedByte(b3)) {
                return false;
            }
            uint16_t len = static_cast<uint16_t>(b0 | (static_cast<uint16_t>(b1) << 8));
            uint16_t nlen = static_cast<uint16_t>(b2 | (static_cast<uint16_t>(b3) << 8));
            if (static_cast<uint16_t>(len ^ 0xFFFFu) != nlen) return false;
            if (out.size() + len > cap) return false;
            for (uint16_t i = 0; i < len; ++i) {
                uint8_t v = 0;
                if (!br.readAlignedByte(v)) return false;
                out.push_back(v);
            }
        } else if (btype == 1 || btype == 2) {
            const PrefixTree* litTree = nullptr;
            const PrefixTree* distTree = nullptr;
            bool hasDistTree = true;

            if (btype == 1) {
                ensureFixedTrees();
                litTree = &fixedLitTree;
                distTree = &fixedDistTree;
            } else {
                int hlit  = static_cast<int>(br.readBits(5)) + 257;
                int hdist = static_cast<int>(br.readBits(5)) + 1;
                int hclen = static_cast<int>(br.readBits(4)) + 4;
                if (hlit > 286 || hdist > 30) return false;

                int clLengths[19] = {};
                for (int i = 0; i < hclen; ++i) {
                    clLengths[kCodeLenOrder[i]] = static_cast<int>(br.readBits(3));
                }
                if (!codeLenTree.buildFromLengths(clLengths, 19, 7)) return false;

                int totalCodes = hlit + hdist;
                int allLens[320] = {};
                int idx = 0;
                while (idx < totalCodes) {
                    int sym = codeLenTree.decodeLE(br);
                    if (sym < 0) return false;
                    if (sym < 16) {
                        allLens[idx++] = sym;
                    } else if (sym == 16) {
                        if (idx == 0) return false;
                        int rep = static_cast<int>(br.readBits(2)) + 3;
                        int prev = allLens[idx - 1];
                        if (idx + rep > totalCodes) return false;
                        for (int r = 0; r < rep; ++r) allLens[idx++] = prev;
                    } else if (sym == 17) {
                        int rep = static_cast<int>(br.readBits(3)) + 3;
                        if (idx + rep > totalCodes) return false;
                        for (int r = 0; r < rep; ++r) allLens[idx++] = 0;
                    } else if (sym == 18) {
                        int rep = static_cast<int>(br.readBits(7)) + 11;
                        if (idx + rep > totalCodes) return false;
                        for (int r = 0; r < rep; ++r) allLens[idx++] = 0;
                    } else {
                        return false;
                    }
                }
                if (allLens[256] == 0) return false;
                if (!dynLitTree.buildFromLengths(allLens, hlit, 15)) return false;
                hasDistTree = dynDistTree.buildFromLengths(allLens + hlit, hdist, 15);
                litTree = &dynLitTree;
                distTree = &dynDistTree;
            }

            for (;;) {
                int sym = litTree->decodeLE(br);
                if (sym < 0) return false;
                if (sym < 256) {
                    if (out.size() >= cap) return false;
                    out.push_back(static_cast<uint8_t>(sym));
                } else if (sym == 256) {
                    break;
                } else if (sym <= 285) {
                    int li = sym - 257;
                    int matchLen = kLenBase[li] + static_cast<int>(br.readBits(kLenExtra[li]));
                    if (!hasDistTree) return false;
                    int dsym = distTree->decodeLE(br);
                    if (dsym < 0 || dsym >= 30) return false;
                    size_t dist = static_cast<size_t>(kDistBase[dsym]) +
                                  static_cast<size_t>(br.readBits(kDistExtra[dsym]));
                    if (dist == 0 || dist > out.size()) return false;
                    if (out.size() + static_cast<size_t>(matchLen) > cap) return false;
                    for (int k = 0; k < matchLen; ++k) {
                        out.push_back(out[out.size() - dist]);
                    }
                } else {
                    return false;
                }
            }
        } else {
            return false; // Reserved BTYPE 3
        }

        if (bfinal != 0) break;
    }

    if (expectedLen > 0 && out.size() != expectedLen) {
        return false;
    }
    return true;
}

// =========================================================================
// Codec 1: RLE90 (BinHex 4.0 & StuffIt Method 1)
// =========================================================================

bool ArchiveExtractor::decompressRLE90(const uint8_t* src, size_t srcLen, std::vector<uint8_t>& out,
                                       size_t maxOut) {
    out.clear();
    out.reserve(std::min<size_t>(srcLen * 2, maxOut));
    uint8_t lastByte = 0;
    size_t i = 0;
    while (i < srcLen) {
        uint8_t b = src[i++];
        if (b != 0x90) {
            if (out.size() >= maxOut) return false;
            out.push_back(b);
            lastByte = b;
        } else {
            if (i >= srcLen) return false;
            uint8_t count = src[i++];
            if (count == 0) {
                if (out.size() >= maxOut) return false;
                out.push_back(0x90);
                lastByte = 0x90;
            } else {
                size_t rep = static_cast<size_t>(count - 1);
                if (out.size() + rep > maxOut) rep = maxOut - out.size();
                out.insert(out.end(), rep, lastByte);
            }
        }
    }
    return true;
}

// =========================================================================
// Codec 2: StuffIt Method 2 (14-bit Unix compress-style LZW)
// =========================================================================

bool ArchiveExtractor::decompressLZW14(const uint8_t* src, size_t srcLen, size_t expectedLen,
                                       std::vector<uint8_t>& out) {
    out.clear();
    if (expectedLen == 0) return true;
    if (expectedLen > kMaxExtractBytes) return false;
    out.reserve(expectedLen);

    static constexpr int kMaxBits = 14;
    static constexpr int kTableSize = 1 << kMaxBits; // 16384
    static constexpr int kClearCode = 256;
    static constexpr int kFirstCode = 257;

    std::vector<uint16_t> prefix(kTableSize, 0);
    std::vector<uint8_t> suffix(kTableSize, 0);
    std::vector<uint8_t> stack;
    stack.reserve(4096);

    BitReaderLE br(src, srcLen);
    int nBits = 9;
    int maxCode = (1 << nBits) - 1;
    int freeEnt = kFirstCode;
    int groupCount = 0;

    auto alignGroup = [&](int width) {
        int rem = groupCount & 7;
        if (rem != 0) {
            br.skipBits((8 - rem) * width);
        }
        groupCount = 0;
    };

    auto readCode = [&]() -> int {
        if (br.eof()) return -1;
        int c = static_cast<int>(br.readBits(nBits));
        groupCount++;
        return c;
    };

    int oldCode = -1;
    uint8_t finChar = 0;

    while (out.size() < expectedLen) {
        int code = readCode();
        if (code < 0) break;

        if (code == kClearCode) {
            alignGroup(nBits);
            nBits = 9;
            maxCode = (1 << nBits) - 1;
            freeEnt = kFirstCode;
            oldCode = -1;
            continue;
        }

        if (oldCode < 0) {
            if (code > 255) return false;
            finChar = static_cast<uint8_t>(code);
            out.push_back(finChar);
            oldCode = code;
            continue;
        }

        int inCode = code;
        stack.clear();
        if (code >= freeEnt) {
            if (code > freeEnt) return false;
            stack.push_back(finChar);
            code = oldCode;
        }

        int guard = 0;
        while (code >= 256 && guard++ < kTableSize) {
            stack.push_back(suffix[code]);
            code = prefix[code];
        }
        if (code >= 256) return false;

        finChar = static_cast<uint8_t>(code);
        stack.push_back(finChar);

        for (auto it = stack.rbegin(); it != stack.rend() && out.size() < expectedLen; ++it) {
            out.push_back(*it);
        }

        if (freeEnt < kTableSize) {
            prefix[freeEnt] = static_cast<uint16_t>(oldCode);
            suffix[freeEnt] = finChar;
            freeEnt++;
            if (freeEnt > maxCode && nBits < kMaxBits) {
                alignGroup(nBits);
                nBits++;
                maxCode = (1 << nBits) - 1;
            }
        }
        oldCode = inCode;
    }

    return out.size() == expectedLen;
}

// =========================================================================
// Codec 3: StuffIt Method 3 (Static Huffman)
// =========================================================================

bool ArchiveExtractor::decompressHuffman(const uint8_t* src, size_t srcLen, size_t expectedLen,
                                         std::vector<uint8_t>& out) {
    out.clear();
    if (expectedLen == 0) return true;
    if (expectedLen > kMaxExtractBytes) return false;
    out.reserve(expectedLen);

    struct HNode {
        int left = -1;
        int right = -1;
        int val = -1;
    };
    std::vector<HNode> nodes;
    nodes.reserve(512);

    BitReaderMSB br(src, srcLen);
    bool treeOk = true;

    auto readNode = [&](auto&& self, int depth) -> int {
        if (!treeOk || depth > 64 || nodes.size() > 1024) {
            treeOk = false;
            return -1;
        }
        int bit = br.readBitChecked();
        if (bit < 0) {
            treeOk = false;
            return -1;
        }
        int idx = static_cast<int>(nodes.size());
        nodes.push_back(HNode{});
        if (bit == 1) {
            int val = 0;
            for (int b = 0; b < 8; ++b) {
                int vbit = br.readBitChecked();
                if (vbit < 0) { treeOk = false; return -1; }
                val = (val << 1) | vbit;
            }
            nodes[idx].val = val;
        } else {
            int l = self(self, depth + 1);
            int r = self(self, depth + 1);
            nodes[idx].left = l;
            nodes[idx].right = r;
        }
        return idx;
    };

    int root = readNode(readNode, 0);
    if (!treeOk || root < 0) return false;

    while (out.size() < expectedLen) {
        int cur = root;
        while (cur >= 0 && nodes[cur].val < 0) {
            int bit = br.readBitChecked();
            if (bit < 0) return false;
            cur = bit ? nodes[cur].right : nodes[cur].left;
        }
        if (cur < 0) return false;
        out.push_back(static_cast<uint8_t>(nodes[cur].val));
    }
    return true;
}

// =========================================================================
// Codec 13: StuffIt Method 13 (LZSS + Canonical Huffman, 64 KB Window)
// =========================================================================

bool ArchiveExtractor::decompressMethod13(const uint8_t* src, size_t srcLen, size_t expectedLen,
                                          std::vector<uint8_t>& out) {
    out.clear();
    if (expectedLen == 0) return true;
    if (expectedLen > kMaxExtractBytes || srcLen < 1) return false;
    out.reserve(expectedLen);

    BitReaderLE br(src, srcLen);
    int headerVal = static_cast<int>(br.readBits(8));
    int codeMode = headerVal >> 4;

    PrefixTree firstCode, secondCode, offsetCode;
    bool useSameSecond = false;

    auto parseDynamicCode = [&](int numCodes, const PrefixTree& meta, PrefixTree& dst) -> bool {
        std::vector<int> lengths(static_cast<size_t>(numCodes), -1);
        int length = 0;
        for (int i = 0; i < numCodes; ++i) {
            int val = meta.decodeLE(br);
            if (val < 0) return false;
            switch (val) {
                case 31: length = -1; break;
                case 32: length++; break;
                case 33: length--; break;
                case 34: {
                    int b = br.readBit();
                    if (b < 0) return false;
                    if (b && i < numCodes - 1) lengths[static_cast<size_t>(i++)] = length;
                    break;
                }
                case 35: {
                    int rep = static_cast<int>(br.readBits(3)) + 2;
                    while (rep-- > 0 && i < numCodes - 1) lengths[static_cast<size_t>(i++)] = length;
                    break;
                }
                case 36: {
                    int rep = static_cast<int>(br.readBits(6)) + 10;
                    while (rep-- > 0 && i < numCodes - 1) lengths[static_cast<size_t>(i++)] = length;
                    break;
                }
                default:
                    length = val + 1;
                    break;
            }
            lengths[static_cast<size_t>(i)] = length;
        }
        return dst.buildFromLengths(lengths.data(), numCodes, 32);
    };

    if (codeMode == 0) {
        PrefixTree metaCode;
        for (int i = 0; i < 37; ++i) {
            metaCode.addCodeLowBitFirst(i, kSit13MetaCodes[i], kSit13MetaLengths[i]);
        }
        if (!parseDynamicCode(321, metaCode, firstCode)) return false;
        if (headerVal & 0x08) {
            useSameSecond = true;
        } else {
            if (!parseDynamicCode(321, metaCode, secondCode)) return false;
        }
        int offsetCount = (headerVal & 0x07) + 10;
        if (!parseDynamicCode(offsetCount, metaCode, offsetCode)) return false;
    } else if (codeMode >= 1 && codeMode <= 5) {
        int idx = codeMode - 1;
        firstCode.buildFromLengths(kSit13FirstTables[idx], 321, 32);
        secondCode.buildFromLengths(kSit13SecondTables[idx], 321, 32);
        offsetCode.buildFromLengths(kSit13OffsetTables[idx], kSit13OffsetSizes[idx], 32);
    } else {
        return false;
    }

    const PrefixTree* curCode = &firstCode;
    const PrefixTree* secPtr = useSameSecond ? &firstCode : &secondCode;

    while (out.size() < expectedLen) {
        int val = curCode->decodeLE(br);
        if (val < 0) break;

        if (val < 0x100) {
            out.push_back(static_cast<uint8_t>(val));
            curCode = &firstCode;
        } else {
            curCode = secPtr;
            int matchLen = 0;
            if (val < 0x13E) {
                matchLen = val - 0x100 + 3;
            } else if (val == 0x13E) {
                matchLen = static_cast<int>(br.readBits(10)) + 65;
            } else if (val == 0x13F) {
                matchLen = static_cast<int>(br.readBits(15)) + 65;
            } else {
                break; // End-of-stream marker (0x140)
            }

            int bitLen = offsetCode.decodeLE(br);
            if (bitLen < 0 || bitLen > 16) return false;
            size_t offset = 1;
            if (bitLen == 0) offset = 1;
            else if (bitLen == 1) offset = 2;
            else offset = (1u << (bitLen - 1)) + br.readBits(bitLen - 1) + 1u;

            for (int k = 0; k < matchLen && out.size() < expectedLen; ++k) {
                uint8_t b = (offset <= out.size()) ? out[out.size() - offset] : 0;
                out.push_back(b);
            }
        }
    }

    return out.size() == expectedLen;
}

// =========================================================================
// Codec 15: StuffIt Method 15 ("Arsenic": BWT + MTF + 26-bit Arithmetic)
// =========================================================================

bool ArchiveExtractor::decompressArsenic(const uint8_t* src, size_t srcLen, size_t expectedLen,
                                         std::vector<uint8_t>& out) {
    out.clear();
    if (expectedLen == 0) return true;
    if (expectedLen > kMaxExtractBytes || srcLen < 4) return false;
    out.reserve(expectedLen);

    BitReaderMSB br(src, srcLen);
    ArithDecoder dec;
    dec.init(&br);

    ArithModel initialModel, selectorModel, mtfModel[7];
    initialModel.init(0, 1, 1, 256);
    selectorModel.init(0, 10, 8, 1024);
    mtfModel[0].init(2, 3, 8, 1024);
    mtfModel[1].init(4, 7, 4, 1024);
    mtfModel[2].init(8, 15, 4, 1024);
    mtfModel[3].init(16, 31, 4, 1024);
    mtfModel[4].init(32, 63, 2, 1024);
    mtfModel[5].init(64, 127, 2, 1024);
    mtfModel[6].init(128, 255, 1, 1024);

    if (dec.nextBits(initialModel, 8) != 'A') return false;
    if (dec.nextBits(initialModel, 8) != 's') return false;

    int blockBits = static_cast<int>(dec.nextBits(initialModel, 4)) + 9;
    if (blockBits < 9 || blockBits > 24) return false;
    size_t blockSize = 1u << blockBits;

    bool endOfBlocks = dec.nextSymbol(initialModel) != 0;

    std::vector<uint8_t> block(blockSize);
    std::vector<uint32_t> transform;
    std::array<uint8_t, 256> mtf{};

    auto resetMTF = [&]() {
        for (int i = 0; i < 256; ++i) mtf[static_cast<size_t>(i)] = static_cast<uint8_t>(i);
    };
    auto decodeMTF = [&](int idx) -> uint8_t {
        uint8_t val = mtf[static_cast<size_t>(idx)];
        if (idx > 0) {
            std::memmove(&mtf[1], &mtf[0], static_cast<size_t>(idx));
            mtf[0] = val;
        }
        return val;
    };

    while (!endOfBlocks && out.size() < expectedLen) {
        resetMTF();
        bool randomized = dec.nextSymbol(initialModel) != 0;
        uint32_t transformIndex = dec.nextBits(initialModel, blockBits);
        size_t numBytes = 0;

        for (;;) {
            int sel = dec.nextSymbol(selectorModel);
            if (sel == 0 || sel == 1) {
                size_t zeroState = 1;
                size_t zeroCount = 0;
                while (sel < 2) {
                    if (sel == 0) zeroCount += zeroState;
                    else zeroCount += 2 * zeroState;
                    zeroState *= 2;
                    if (zeroCount > blockSize) return false;
                    sel = dec.nextSymbol(selectorModel);
                }
                if (numBytes + zeroCount > blockSize) return false;
                uint8_t zval = decodeMTF(0);
                std::memset(&block[numBytes], zval, zeroCount);
                numBytes += zeroCount;
            }

            if (sel == 10) break;
            int sym = 0;
            if (sel == 2) {
                sym = 1;
            } else if (sel >= 3 && sel <= 9) {
                sym = dec.nextSymbol(mtfModel[sel - 3]);
            } else {
                return false;
            }
            if (numBytes >= blockSize) return false;
            block[numBytes++] = decodeMTF(sym);
        }

        if (numBytes == 0 || transformIndex >= numBytes) return false;

        selectorModel.reset();
        for (int i = 0; i < 7; ++i) mtfModel[i].reset();

        if (dec.nextSymbol(initialModel)) {
            (void)dec.nextBits(initialModel, 32); // Stream CRC-32
            endOfBlocks = true;
        }

        // Compute inverse BWT transform array
        uint32_t counts[256] = {};
        for (size_t i = 0; i < numBytes; ++i) counts[block[i]]++;
        uint32_t cum[256] = {};
        uint32_t sum = 0;
        for (int i = 0; i < 256; ++i) {
            cum[i] = sum;
            sum += counts[i];
        }
        transform.resize(numBytes);
        for (size_t i = 0; i < numBytes; ++i) {
            transform[cum[block[i]]++] = static_cast<uint32_t>(i);
        }

        // Emit block bytes (with optional randomization + RLE4 undo)
        size_t byteCount = 0;
        int count = 0;
        int last = 0;
        int randIdx = 0;
        size_t randCount = kArsenicRandTable[0];

        while (byteCount < numBytes && out.size() < expectedLen) {
            transformIndex = transform[transformIndex];
            int byte = block[transformIndex];

            if (randomized && randCount == byteCount) {
                byte ^= 1;
                randIdx = (randIdx + 1) & 255;
                randCount += kArsenicRandTable[randIdx];
            }
            byteCount++;

            if (count == 4) {
                count = 0;
                if (byte == 0) continue;
                for (int r = 0; r < byte && out.size() < expectedLen; ++r) {
                    out.push_back(static_cast<uint8_t>(last));
                }
            } else {
                if (byte == last) count++;
                else { count = 1; last = byte; }
                out.push_back(static_cast<uint8_t>(byte));
            }
        }
    }

    return out.size() == expectedLen;
}

// =========================================================================
// StuffIt Fork Decompression Dispatch
// =========================================================================

bool ArchiveExtractor::decompressStuffItFork(uint8_t method, const uint8_t* src, size_t srcLen,
                                             size_t expectedLen, std::vector<uint8_t>& out,
                                             std::string& errorMsg) {
    out.clear();
    if (expectedLen == 0) return true;
    if (expectedLen > kMaxExtractBytes) {
        errorMsg = "Fork exceeds maximum supported size.";
        return false;
    }

    uint8_t codec = method & 0x0Fu;
    switch (codec) {
        case 0: { // Stored (uncompressed)
            size_t copyLen = std::min(srcLen, expectedLen);
            out.assign(src, src + copyLen);
            return out.size() == expectedLen;
        }
        case 1: { // RLE90
            if (!decompressRLE90(src, srcLen, out, expectedLen)) {
                errorMsg = "StuffIt Method 1 (RLE90) decompression failed.";
                return false;
            }
            return true;
        }
        case 2: { // LZW 14-bit
            if (!decompressLZW14(src, srcLen, expectedLen, out)) {
                errorMsg = "StuffIt Method 2 (LZW) decompression failed.";
                return false;
            }
            return true;
        }
        case 3: { // Static Huffman
            if (!decompressHuffman(src, srcLen, expectedLen, out)) {
                errorMsg = "StuffIt Method 3 (Huffman) decompression failed.";
                return false;
            }
            return true;
        }
        case 13: { // LZSS + Huffman (SIT13)
            if (!decompressMethod13(src, srcLen, expectedLen, out)) {
                errorMsg = "StuffIt Method 13 (LZSS+Huffman) decompression failed.";
                return false;
            }
            return true;
        }
        case 15: { // Arsenic (BWT + MTF + Arithmetic)
            if (!decompressArsenic(src, srcLen, expectedLen, out)) {
                errorMsg = "StuffIt Method 15 (Arsenic) decompression failed.";
                return false;
            }
            return true;
        }
        default:
            errorMsg = "Unsupported StuffIt compression method: " + std::to_string(codec);
            return false;
    }
}

// =========================================================================
// BinHex 4.0 (.hqx) Parser
// =========================================================================

bool ArchiveExtractor::extractBinHex(const std::vector<uint8_t>& raw, MacFileRecord& outFile,
                                     std::string& errorMsg) {
    static const char kBinHexAlphabet[65] =
        "!\"#$%&'()*+,-012345689@ABCDEFGHIJKLMNPQRSTUVXYZ[`abcdefhijklmpqr";

    int8_t lut[256];
    std::memset(lut, -1, sizeof(lut));
    for (int i = 0; i < 64; ++i) {
        lut[static_cast<uint8_t>(kBinHexAlphabet[i])] = static_cast<int8_t>(i);
    }

    // Locate starting ':' (prefer after standard BinHex 4.0 banner if present; tolerate UTF-8 BOM & case variants)
    size_t searchFrom = 0;
    if (raw.size() >= 3 && raw[0] == 0xEFu && raw[1] == 0xBBu && raw[2] == 0xBFu) {
        searchFrom = 3;
    }
    const std::string needle = "must be converted with binhex";
    if (raw.size() - searchFrom > needle.size()) {
        size_t headLimit = std::min<size_t>(raw.size() - searchFrom, 8192u);
        std::string headLow = toLowerCopy(
            std::string(reinterpret_cast<const char*>(raw.data() + searchFrom), headLimit));
        size_t bpos = headLow.find(needle);
        if (bpos != std::string::npos) {
            searchFrom += bpos + needle.size();
            while (searchFrom < raw.size() && raw[searchFrom] != '\r' && raw[searchFrom] != '\n') {
                searchFrom++;
            }
        }
    }

    size_t startColon = raw.size();
    for (size_t i = searchFrom; i < raw.size(); ++i) {
        if (raw[i] == ':') {
            startColon = i + 1;
            break;
        }
    }
    if (startColon >= raw.size()) {
        errorMsg = "BinHex 4.0 start delimiter ':' not found.";
        return false;
    }

    // Decode 6-bit ASCII characters into raw RLE-encoded byte stream
    std::vector<uint8_t> packed;
    packed.reserve((raw.size() - startColon) * 3 / 4);
    uint32_t acc = 0;
    int bits = 0;
    bool foundEnd = false;
    for (size_t i = startColon; i < raw.size(); ++i) {
        uint8_t ch = raw[i];
        if (ch == ':') {
            foundEnd = true;
            break;
        }
        if (ch == '\r' || ch == '\n' || ch == ' ' || ch == '\t') continue;
        int8_t v = lut[ch];
        if (v < 0) {
            errorMsg = "Invalid character in BinHex 4.0 stream.";
            return false;
        }
        acc = (acc << 6) | static_cast<uint32_t>(v);
        bits += 6;
        while (bits >= 8) {
            bits -= 8;
            packed.push_back(static_cast<uint8_t>((acc >> bits) & 0xFFu));
        }
    }
    if (!foundEnd && packed.size() < 22) {
        errorMsg = "Truncated BinHex 4.0 stream.";
        return false;
    }

    // Expand RLE90 compression
    std::vector<uint8_t> decoded;
    if (!decompressRLE90(packed.data(), packed.size(), decoded, kMaxExtractBytes)) {
        errorMsg = "BinHex 4.0 RLE90 decompression failed.";
        return false;
    }

    // Parse BinHex 4.0 header
    if (decoded.size() < 22) {
        errorMsg = "BinHex 4.0 header too short.";
        return false;
    }
    uint8_t nameLen = decoded[0];
    if (nameLen == 0 || nameLen > 63 || decoded.size() < static_cast<size_t>(nameLen) + 22u) {
        errorMsg = "Invalid BinHex 4.0 filename length.";
        return false;
    }
    size_t hdrOff = 2u + nameLen;
    if (decoded[1u + nameLen] != 0) {
        errorMsg = "Invalid BinHex 4.0 version byte.";
        return false;
    }

    uint32_t fileType = rd32BE(&decoded[hdrOff + 0]);
    uint32_t creator  = rd32BE(&decoded[hdrOff + 4]);
    // uint16_t flags = rd16BE(&decoded[hdrOff + 8]);
    uint32_t dataLen  = rd32BE(&decoded[hdrOff + 10]);
    uint32_t rsrcLen  = rd32BE(&decoded[hdrOff + 14]);
    uint16_t hdrCRC   = rd16BE(&decoded[hdrOff + 18]);

    uint16_t calcHdrCRC = crc16Xmodem(decoded.data(), hdrOff + 18);
    if (calcHdrCRC != hdrCRC) {
        errorMsg = "BinHex 4.0 header CRC mismatch.";
        return false;
    }

    size_t dataStart = hdrOff + 20;
    if (dataStart + static_cast<size_t>(dataLen) + 2u + static_cast<size_t>(rsrcLen) + 2u > decoded.size()) {
        errorMsg = "BinHex 4.0 fork lengths exceed stream size.";
        return false;
    }

    size_t rsrcStart = dataStart + dataLen + 2u;
    uint16_t dataCRC = rd16BE(&decoded[dataStart + dataLen]);
    uint16_t rsrcCRC = rd16BE(&decoded[rsrcStart + rsrcLen]);
    if (crc16Xmodem(&decoded[dataStart], dataLen) != dataCRC ||
        crc16Xmodem(&decoded[rsrcStart], rsrcLen) != rsrcCRC) {
        errorMsg = "BinHex 4.0 fork CRC mismatch.";
        return false;
    }

    outFile = MacFileRecord{};
    outFile.name.assign(reinterpret_cast<const char*>(&decoded[1]), nameLen);
    outFile.fileType = fileType;
    outFile.creator  = creator;
    outFile.executable = (fileType == fourCC("APPL"));
    if (dataLen > 0) {
        outFile.dataFork.assign(decoded.begin() + static_cast<ptrdiff_t>(dataStart),
                                decoded.begin() + static_cast<ptrdiff_t>(dataStart + dataLen));
    }
    if (rsrcLen > 0) {
        outFile.resourceFork.assign(decoded.begin() + static_cast<ptrdiff_t>(rsrcStart),
                                    decoded.begin() + static_cast<ptrdiff_t>(rsrcStart + rsrcLen));
    }
    return true;
}

// =========================================================================
// StuffIt Classic (v1.5 - v4.5: SIT! / ST46..STi4) Parser
// =========================================================================

bool ArchiveExtractor::extractStuffItClassic(const std::vector<uint8_t>& raw, size_t baseOff,
                                             const std::string& archiveName,
                                             MountedVolume& outVol, std::string& errorMsg) {
    if (!isStuffItClassicAt(raw, baseOff)) {
        errorMsg = "Not a StuffIt Classic archive.";
        return false;
    }

    outVol = MountedVolume{};
    outVol.name = archiveName.empty() ? "StuffIt Archive" : stripExtension(archiveName);
    outVol.format = "StuffIt";
    outVol.totalBytes = 0;

    std::vector<std::string> folderStack;
    size_t pos = baseOff + 22;
    int skippedEncrypted = 0;
    int skippedUnsupported = 0;
    int guard = 0;

    while (pos + 112 <= raw.size() && guard++ < 4096) {
        const uint8_t* hdr = raw.data() + pos;
        uint8_t rsrcMethod = hdr[0];
        uint8_t dataMethod = hdr[1];

        // Folder end marker (method 33)
        if (rsrcMethod == 33 || dataMethod == 33) {
            if (!folderStack.empty()) folderStack.pop_back();
            pos += 112;
            continue;
        }

        uint8_t nameLen = hdr[2];
        if (nameLen == 0 || nameLen > 63) break;
        std::string entryName(reinterpret_cast<const char*>(hdr + 3), nameLen);

        // Folder start marker (method 32)
        if (rsrcMethod == 32 || dataMethod == 32) {
            folderStack.push_back(entryName);
            pos += 112;
            continue;
        }

        uint32_t fileType      = rd32BE(hdr + 66);
        uint32_t creator       = rd32BE(hdr + 70);
        uint32_t rsrcUncompLen = rd32BE(hdr + 84);
        uint32_t dataUncompLen = rd32BE(hdr + 88);
        uint32_t rsrcCompLen   = rd32BE(hdr + 92);
        uint32_t dataCompLen   = rd32BE(hdr + 96);

        size_t forksStart = pos + 112;
        if (forksStart + static_cast<size_t>(rsrcCompLen) + static_cast<size_t>(dataCompLen) > raw.size()) {
            break;
        }

        bool encrypted = ((rsrcMethod & 0x10u) != 0 && rsrcUncompLen > 0) ||
                         ((dataMethod & 0x10u) != 0 && dataUncompLen > 0);
        if (encrypted) {
            skippedEncrypted++;
            pos = forksStart + rsrcCompLen + dataCompLen;
            continue;
        }

        MacFileRecord f;
        if (!folderStack.empty()) {
            std::string prefix;
            for (const auto& dir : folderStack) prefix += dir + "/";
            f.name = prefix + entryName;
        } else {
            f.name = entryName;
        }
        f.fileType = fileType;
        f.creator  = creator;
        f.executable = (fileType == fourCC("APPL"));

        std::string forkErr;
        bool ok = true;
        if (rsrcUncompLen > 0) {
            ok = decompressStuffItFork(rsrcMethod, raw.data() + forksStart, rsrcCompLen,
                                       rsrcUncompLen, f.resourceFork, forkErr);
        }
        if (ok && dataUncompLen > 0) {
            ok = decompressStuffItFork(dataMethod, raw.data() + forksStart + rsrcCompLen, dataCompLen,
                                       dataUncompLen, f.dataFork, forkErr);
        }

        if (ok) {
            outVol.totalBytes += static_cast<uint32_t>(f.dataFork.size() + f.resourceFork.size());
            outVol.files.push_back(std::move(f));
        } else {
            skippedUnsupported++;
            if (errorMsg.empty()) errorMsg = forkErr;
        }

        pos = forksStart + rsrcCompLen + dataCompLen;
    }

    if (outVol.files.empty()) {
        if (skippedEncrypted > 0) errorMsg = "StuffIt archive entries are password-encrypted.";
        else if (errorMsg.empty() && skippedUnsupported > 0) errorMsg = "StuffIt archive uses an unsupported compression method.";
        else if (errorMsg.empty()) errorMsg = "No extractable files found in StuffIt archive.";
        return false;
    }
    return true;
}

// =========================================================================
// StuffIt 5 ("StuffIt (c)1997-") Parser
// =========================================================================

bool ArchiveExtractor::extractStuffIt5(const std::vector<uint8_t>& raw, size_t baseOff,
                                       const std::string& archiveName,
                                       MountedVolume& outVol, std::string& errorMsg) {
    if (!isStuffIt5At(raw, baseOff)) {
        errorMsg = "Not a StuffIt 5 archive.";
        return false;
    }

    static constexpr uint32_t kSit5ID = 0xA5A5A5A5u;
    static constexpr uint8_t kFlagDirectory = 0x40u;
    static constexpr uint8_t kFlagCrypted   = 0x20u;

    const uint8_t* hdr = raw.data() + baseOff;
    uint16_t numTopEntries = rd16BE(hdr + 92);
    uint32_t firstOffs     = rd32BE(hdr + 94);

    size_t pos = baseOff + firstOffs;
    if (pos >= raw.size()) {
        errorMsg = "Invalid StuffIt 5 first-entry offset.";
        return false;
    }

    outVol = MountedVolume{};
    outVol.name = archiveName.empty() ? "StuffIt 5 Archive" : stripExtension(archiveName);
    outVol.format = "StuffIt 5";
    outVol.totalBytes = 0;

    // Track directory paths by their archive-relative byte offset
    std::vector<std::pair<uint32_t, std::string>> dirMap;
    auto findDirPrefix = [&](uint32_t dirOffs) -> std::string {
        for (const auto& kv : dirMap) {
            if (kv.first == dirOffs) return kv.second;
        }
        return {};
    };

    int totalEntries = numTopEntries;
    int skippedEncrypted = 0;

    for (int i = 0; i < totalEntries && i < 8192; ++i) {
        if (pos + 48 > raw.size()) break;
        size_t entryStart = pos;
        const uint8_t* p = raw.data();

        uint32_t headId = rd32BE(p + pos);
        if (headId != kSit5ID) break;
        pos += 4;

        uint8_t version     = p[pos++];
        pos += 1; // unknown
        uint16_t headerSize = rd16BE(p + pos); pos += 2;
        size_t headerEnd    = entryStart + headerSize;
        pos += 1; // system id
        uint8_t flags       = p[pos++];
        pos += 4; // creation date
        pos += 4; // mod date
        pos += 4; // prev offs
        pos += 4; // next offs
        uint32_t dirOffs    = rd32BE(p + pos); pos += 4;
        uint16_t nameLen    = rd16BE(p + pos); pos += 2;
        pos += 2; // header crc
        uint32_t dataLen    = rd32BE(p + pos); pos += 4;
        uint32_t dataComp   = rd32BE(p + pos); pos += 4;
        pos += 2; // data crc
        pos += 2; // unknown

        uint8_t dataMethod = 0;
        uint16_t dirNumFiles = 0;
        bool crypted = (flags & kFlagCrypted) != 0;

        if (flags & kFlagDirectory) {
            if (pos + 2 > raw.size()) break;
            dirNumFiles = rd16BE(p + pos); pos += 2;
            if (dataLen == 0xFFFFFFFFu) {
                // End-of-directory marker (skip and compensate loop count)
                totalEntries++;
                continue;
            }
        } else {
            if (pos + 2 > raw.size()) break;
            dataMethod = p[pos++];
            uint8_t passLen = p[pos++];
            if (pos + passLen > raw.size()) break;
            pos += passLen;
        }

        if (pos + nameLen > raw.size()) break;
        std::string entryName(reinterpret_cast<const char*>(p + pos), nameLen);
        pos += nameLen;

        if (pos < headerEnd) {
            if (pos + 4 <= raw.size()) {
                uint16_t commentSize = rd16BE(p + pos);
                pos += 4;
                if (pos + commentSize <= raw.size()) pos += commentSize;
            }
        }

        // Second header block
        size_t skip2 = (version == 1) ? 22u : 18u;
        if (pos + 14 + skip2 > raw.size()) break;
        uint16_t flags2      = rd16BE(p + pos); pos += 2;
        pos += 2; // unknown
        uint32_t fileType    = rd32BE(p + pos); pos += 4;
        uint32_t creator     = rd32BE(p + pos); pos += 4;
        pos += 2; // finder flags
        pos += skip2;

        uint32_t rsrcLen = 0, rsrcComp = 0;
        uint8_t rsrcMethod = 0;
        bool hasRsrc = (flags2 & 0x01u) != 0;
        if (hasRsrc) {
            if (pos + 14 > raw.size()) break;
            rsrcLen    = rd32BE(p + pos); pos += 4;
            rsrcComp   = rd32BE(p + pos); pos += 4;
            pos += 2; // rsrc crc
            pos += 2; // unknown
            rsrcMethod = p[pos++];
            uint8_t rPassLen = p[pos++];
            if (pos + rPassLen > raw.size()) break;
            pos += rPassLen;
        }

        size_t dataStart = pos;
        std::string parentPrefix = findDirPrefix(dirOffs);
        std::string fullName = parentPrefix.empty() ? entryName : (parentPrefix + "/" + entryName);

        if (flags & kFlagDirectory) {
            dirMap.push_back({static_cast<uint32_t>(entryStart - baseOff), fullName});
            totalEntries += dirNumFiles;
            pos = dataStart;
            continue;
        }

        if (dataStart + static_cast<size_t>(rsrcComp) + static_cast<size_t>(dataComp) > raw.size()) {
            break;
        }

        if (crypted) {
            skippedEncrypted++;
            pos = dataStart + rsrcComp + dataComp;
            continue;
        }

        MacFileRecord f;
        f.name     = fullName;
        f.fileType = fileType;
        f.creator  = creator;
        f.executable = (fileType == fourCC("APPL"));

        std::string forkErr;
        bool ok = true;
        if (hasRsrc && rsrcLen > 0) {
            ok = decompressStuffItFork(rsrcMethod, p + dataStart, rsrcComp, rsrcLen, f.resourceFork, forkErr);
        }
        if (ok && dataLen > 0) {
            ok = decompressStuffItFork(dataMethod, p + dataStart + rsrcComp, dataComp, dataLen, f.dataFork, forkErr);
        }

        if (ok) {
            outVol.totalBytes += static_cast<uint32_t>(f.dataFork.size() + f.resourceFork.size());
            outVol.files.push_back(std::move(f));
        } else if (errorMsg.empty()) {
            errorMsg = forkErr;
        }

        pos = dataStart + rsrcComp + dataComp;
    }

    if (outVol.files.empty()) {
        if (skippedEncrypted > 0) errorMsg = "StuffIt 5 archive entries are password-encrypted.";
        else if (errorMsg.empty()) errorMsg = "No extractable files found in StuffIt 5 archive.";
        return false;
    }
    return true;
}

// =========================================================================
// Aladdin StuffIt InstallerMaker Multi-Segment (0x41A7 / "STinSTin") Stitching
// =========================================================================

static bool isAladdinSegment(const std::vector<uint8_t>& data, uint16_t& outSegNum,
                             uint32_t& outTotalSize, std::string& outBaseName) {
    if (data.size() <= 100) return false;
    if (data[0] != 0x41u || data[1] != 0xA7u) return false;
    if (std::memcmp(data.data() + 68, "STinSTin", 8) != 0) return false;
    outSegNum = static_cast<uint16_t>((static_cast<uint16_t>(data[2]) << 8) | data[3]);
    outTotalSize = (static_cast<uint32_t>(data[90]) << 24) |
                   (static_cast<uint32_t>(data[91]) << 16) |
                   (static_cast<uint32_t>(data[92]) << 8)  |
                    static_cast<uint32_t>(data[93]);
    uint8_t nameLen = data[4];
    if (nameLen > 63) nameLen = 63;
    outBaseName.assign(reinterpret_cast<const char*>(data.data() + 5), nameLen);
    return outSegNum >= 1;
}

static bool tryStitchAladdinSegments(const MountedVolume& vol,
                                     std::vector<uint8_t>& outStitched,
                                     std::string& outBaseName,
                                     std::vector<bool>& outIsSegFile) {
    struct SegInfo {
        size_t fileIdx = 0;
        uint16_t segNum = 0;
        uint32_t totalSize = 0;
        std::string baseName;
    };
    std::vector<SegInfo> segs;
    outIsSegFile.assign(vol.files.size(), false);

    for (size_t i = 0; i < vol.files.size(); ++i) {
        uint16_t segNum = 0;
        uint32_t totalSize = 0;
        std::string baseName;
        if (isAladdinSegment(vol.files[i].dataFork, segNum, totalSize, baseName)) {
            segs.push_back({i, segNum, totalSize, std::move(baseName)});
            outIsSegFile[i] = true;
        }
    }
    if (segs.empty()) return false;

    std::sort(segs.begin(), segs.end(), [](const SegInfo& a, const SegInfo& b) {
        return a.segNum < b.segNum;
    });
    if (segs.front().segNum != 1) return false;

    size_t totalPayloads = 0;
    for (const auto& s : segs) {
        totalPayloads += vol.files[s.fileIdx].dataFork.size() - 100u;
    }
    outStitched.clear();
    outStitched.reserve(totalPayloads);
    for (const auto& s : segs) {
        const auto& df = vol.files[s.fileIdx].dataFork;
        outStitched.insert(outStitched.end(), df.begin() + 100, df.end());
    }
    if (segs.front().totalSize > 0 && segs.front().totalSize < outStitched.size()) {
        outStitched.resize(segs.front().totalSize);
    }
    outBaseName = segs.front().baseName.empty() ? vol.name : segs.front().baseName;
    return !outStitched.empty();
}

// =========================================================================
// AppleDouble (0x00051607) & AppleSingle (0x00051600) Parser
// (Preserves Finder Type/Creator + Resource Fork from macOS __MACOSX/._* ZIPs!)
// =========================================================================

bool ArchiveExtractor::parseAppleDouble(const std::vector<uint8_t>& raw, uint32_t& outFileType,
                                        uint32_t& outCreator, std::vector<uint8_t>& outRsrcFork,
                                        std::vector<uint8_t>* outDataFork) {
    if (raw.size() < 26) return false;
    uint32_t magic = rd32BE(raw.data());
    if (magic != 0x00051607u && magic != 0x00051600u) return false;
    uint32_t version = rd32BE(raw.data() + 4);
    if (version != 0x00010000u && version != 0x00020000u) return false;
    uint16_t numEntries = rd16BE(raw.data() + 24);
    if (numEntries == 0 || numEntries > 64) return false;
    if (26u + static_cast<size_t>(numEntries) * 12u > raw.size()) return false;

    bool foundAny = false;
    for (uint16_t i = 0; i < numEntries; ++i) {
        size_t eoff = 26u + static_cast<size_t>(i) * 12u;
        uint32_t entryId = rd32BE(raw.data() + eoff + 0);
        uint32_t offset  = rd32BE(raw.data() + eoff + 4);
        uint32_t length  = rd32BE(raw.data() + eoff + 8);
        if (static_cast<uint64_t>(offset) + static_cast<uint64_t>(length) > raw.size()) continue;
        if (entryId == 9u && length >= 8u) {
            // Finder Info: 4-byte Type + 4-byte Creator
            outFileType = rd32BE(raw.data() + offset + 0);
            outCreator  = rd32BE(raw.data() + offset + 4);
            foundAny = true;
        } else if (entryId == 2u && length > 0u && length <= kMaxExtractBytes) {
            // Resource Fork
            outRsrcFork.assign(raw.begin() + static_cast<ptrdiff_t>(offset),
                               raw.begin() + static_cast<ptrdiff_t>(offset + length));
            foundAny = true;
        } else if (entryId == 1u && magic == 0x00051600u && outDataFork && length <= kMaxExtractBytes) {
            // Data Fork (AppleSingle)
            outDataFork->assign(raw.begin() + static_cast<ptrdiff_t>(offset),
                                raw.begin() + static_cast<ptrdiff_t>(offset + length));
            foundAny = true;
        }
    }
    return foundAny;
}

// =========================================================================
// ZIP Archive Parser (Stored + RFC 1951 Deflate + macOS AppleDouble Merge)
// =========================================================================

static std::string normalizeZipEntryPath(const std::string& rawPath) {
    std::string s;
    s.reserve(rawPath.size());
    for (char c : rawPath) {
        s.push_back(c == '\\' ? '/' : c);
    }
    while (s.size() >= 2 && s[0] == '.' && s[1] == '/') s.erase(0, 2);
    while (!s.empty() && s.front() == '/') s.erase(0, 1);

    // Split and drop unsafe ".." or "." path components
    std::vector<std::string> parts;
    size_t pos = 0;
    while (pos < s.size()) {
        size_t sl = s.find('/', pos);
        std::string seg = (sl == std::string::npos) ? s.substr(pos) : s.substr(pos, sl - pos);
        if (seg == "..") {
            if (!parts.empty()) parts.pop_back();
        } else if (!seg.empty() && seg != ".") {
            parts.push_back(std::move(seg));
        }
        if (sl == std::string::npos) break;
        pos = sl + 1;
    }
    std::string out;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) out.push_back('/');
        out += parts[i];
    }
    return out;
}

bool ArchiveExtractor::extractZip(const std::vector<uint8_t>& raw, const std::string& archiveName,
                                  MountedVolume& outVol, std::string& errorMsg) {
    struct ZipItem {
        std::string name;
        uint16_t method = 0;
        uint16_t flags = 0;
        uint32_t compSize = 0;
        uint32_t uncompSize = 0;
        size_t dataOffset = 0;
    };

    std::vector<ZipItem> items;
    size_t eocdOff = 0;
    if (findZipEOCD(raw, eocdOff)) {
        uint16_t totalEntries = rd16LE(raw.data() + eocdOff + 10);
        uint32_t cdSize       = rd32LE(raw.data() + eocdOff + 12);
        uint32_t cdOff        = rd32LE(raw.data() + eocdOff + 16);
        size_t cdEnd          = static_cast<size_t>(cdOff) + static_cast<size_t>(cdSize);
        size_t pos            = cdOff;
        int guard = 0;
        while (pos + 46u <= cdEnd && pos + 46u <= raw.size() && guard++ < 4096) {
            if (rd32LE(raw.data() + pos) != 0x02014B50u) break;
            uint16_t flags      = rd16LE(raw.data() + pos + 8);
            uint16_t method     = rd16LE(raw.data() + pos + 10);
            uint32_t compSize   = rd32LE(raw.data() + pos + 20);
            uint32_t uncompSize = rd32LE(raw.data() + pos + 24);
            uint16_t nameLen    = rd16LE(raw.data() + pos + 28);
            uint16_t extraLen   = rd16LE(raw.data() + pos + 30);
            uint16_t commentLen = rd16LE(raw.data() + pos + 32);
            uint32_t lhOff      = rd32LE(raw.data() + pos + 42);
            size_t nextPos = pos + 46u + nameLen + extraLen + commentLen;
            if (nextPos > raw.size()) break;

            std::string entryName(reinterpret_cast<const char*>(raw.data() + pos + 46u), nameLen);
            pos = nextPos;
            if (entryName.empty() || entryName.back() == '/') continue;
            if (static_cast<size_t>(lhOff) + 30u > raw.size()) continue;
            if (rd32LE(raw.data() + lhOff) != 0x04034B50u) continue;
            uint16_t lfNameLen  = rd16LE(raw.data() + lhOff + 26);
            uint16_t lfExtraLen = rd16LE(raw.data() + lhOff + 28);
            size_t dataStart    = static_cast<size_t>(lhOff) + 30u + lfNameLen + lfExtraLen;
            if (dataStart + static_cast<size_t>(compSize) > raw.size()) continue;

            items.push_back({std::move(entryName), method, flags, compSize, uncompSize, dataStart});
            if (totalEntries > 0 && items.size() >= 4096u) break;
        }
    } else {
        // Local File Header sequential fallback
        size_t pos = 0;
        int guard = 0;
        while (pos + 30u <= raw.size() && guard++ < 4096) {
            if (rd32LE(raw.data() + pos) != 0x04034B50u) break;
            uint16_t flags      = rd16LE(raw.data() + pos + 6);
            uint16_t method     = rd16LE(raw.data() + pos + 8);
            uint32_t compSize   = rd32LE(raw.data() + pos + 18);
            uint32_t uncompSize = rd32LE(raw.data() + pos + 22);
            uint16_t nameLen    = rd16LE(raw.data() + pos + 26);
            uint16_t extraLen   = rd16LE(raw.data() + pos + 28);
            size_t dataStart    = pos + 30u + nameLen + extraLen;
            if (dataStart + static_cast<size_t>(compSize) > raw.size()) break;

            std::string entryName(reinterpret_cast<const char*>(raw.data() + pos + 30u), nameLen);
            pos = dataStart + compSize;
            if (!entryName.empty() && entryName.back() != '/') {
                items.push_back({std::move(entryName), method, flags, compSize, uncompSize, dataStart});
            }
        }
    }

    if (items.empty()) {
        errorMsg = "ZIP archive contains no extractable entries.";
        return false;
    }

    outVol = MountedVolume{};
    outVol.name = archiveName.empty() ? "ZIP Archive" : stripExtension(archiveName);
    outVol.format = "ZIP";
    outVol.totalBytes = 0;

    struct SidecarInfo {
        uint32_t fileType = 0;
        uint32_t creator = 0;
        std::vector<uint8_t> rsrcFork;
    };
    std::vector<std::pair<std::string, SidecarInfo>> sidecars;
    int skippedEncrypted = 0;
    int skippedUnsupported = 0;
    static constexpr size_t kMaxZipVolumeBytes = 128u * 1024u * 1024u;
    size_t totalExtracted = 0;

    auto leafNameOf = [](const std::string& p) -> std::string {
        size_t sl = p.find_last_of('/');
        return (sl == std::string::npos) ? p : p.substr(sl + 1);
    };

    for (const auto& it : items) {
        if (it.flags & 0x0001u) {
            skippedEncrypted++;
            continue;
        }
        std::string norm = normalizeZipEntryPath(it.name);
        if (norm.empty()) continue;

        std::string leaf = leafNameOf(norm);
        std::string leafLow = toLowerCopy(leaf);
        if (leafLow == ".ds_store" || leafLow == "thumbs.db" || leafLow == "desktop.ini") {
            continue;
        }

        bool inMacOsxDir = (norm.size() >= 9 && norm.compare(0, 9, "__MACOSX/") == 0);
        bool isDotUnderscore = (leaf.size() >= 3 && leaf[0] == '.' && leaf[1] == '_');
        if (inMacOsxDir && !isDotUnderscore) {
            continue; // Skip non-AppleDouble junk inside __MACOSX/
        }

        if (it.uncompSize > kMaxExtractBytes || totalExtracted + it.uncompSize > kMaxZipVolumeBytes) {
            skippedUnsupported++;
            continue;
        }

        std::vector<uint8_t> payload;
        bool ok = false;
        if (it.method == 0u) {
            size_t len = (it.uncompSize > 0) ? std::min<size_t>(it.compSize, it.uncompSize) : it.compSize;
            payload.assign(raw.begin() + static_cast<ptrdiff_t>(it.dataOffset),
                           raw.begin() + static_cast<ptrdiff_t>(it.dataOffset + len));
            ok = true;
        } else if (it.method == 8u) {
            ok = decompressDeflateRaw(raw.data() + it.dataOffset, it.compSize, it.uncompSize, payload);
        } else {
            skippedUnsupported++;
            if (errorMsg.empty()) {
                errorMsg = "ZIP entry uses unsupported compression method " + std::to_string(it.method) + ".";
            }
            continue;
        }

        if (!ok) {
            skippedUnsupported++;
            if (errorMsg.empty()) errorMsg = "ZIP DEFLATE decompression failed for " + leaf + ".";
            continue;
        }
        totalExtracted += payload.size();

        // Merge macOS AppleDouble (__MACOSX/dir/._file or dir/._file) sidecars
        if (isDotUnderscore) {
            uint32_t ft = 0, cr = 0;
            std::vector<uint8_t> rf;
            if (parseAppleDouble(payload, ft, cr, rf)) {
                std::string targetPath = inMacOsxDir ? norm.substr(9) : norm;
                size_t sl = targetPath.find_last_of('/');
                if (sl == std::string::npos) {
                    targetPath = targetPath.substr(2);
                } else {
                    targetPath = targetPath.substr(0, sl + 1) + targetPath.substr(sl + 3);
                }
                if (!targetPath.empty()) {
                    sidecars.push_back({std::move(targetPath), {ft, cr, std::move(rf)}});
                }
            }
            continue;
        }

        // Check AppleSingle container (0x00051600)
        MacFileRecord f;
        f.name = norm;
        uint32_t asType = 0, asCreator = 0;
        std::vector<uint8_t> asRsrc, asData;
        if (payload.size() >= 26 && rd32BE(payload.data()) == 0x00051600u &&
            parseAppleDouble(payload, asType, asCreator, asRsrc, &asData)) {
            f.fileType = asType;
            f.creator = asCreator;
            f.executable = (asType == fourCC("APPL"));
            f.dataFork = std::move(asData);
            f.resourceFork = std::move(asRsrc);
        } else {
            f.dataFork = std::move(payload);
        }
        outVol.files.push_back(std::move(f));
    }

    // Apply collected AppleDouble sidecars onto matching files (or synthesize resource-only 68k apps!)
    for (auto& sc : sidecars) {
        std::string targetLow = toLowerCopy(sc.first);
        bool matched = false;
        for (auto& f : outVol.files) {
            if (f.name == sc.first || toLowerCopy(f.name) == targetLow) {
                if (sc.second.fileType != 0) f.fileType = sc.second.fileType;
                if (sc.second.creator != 0) f.creator = sc.second.creator;
                if (!sc.second.rsrcFork.empty()) f.resourceFork = std::move(sc.second.rsrcFork);
                if (f.fileType == fourCC("APPL")) f.executable = true;
                matched = true;
                break;
            }
        }
        if (!matched && (!sc.second.rsrcFork.empty() || sc.second.fileType != 0)) {
            MacFileRecord f;
            f.name = sc.first;
            f.fileType = sc.second.fileType;
            f.creator = sc.second.creator;
            f.executable = (f.fileType == fourCC("APPL"));
            f.resourceFork = std::move(sc.second.rsrcFork);
            outVol.files.push_back(std::move(f));
        }
    }

    outVol.totalBytes = 0;
    for (const auto& f : outVol.files) {
        outVol.totalBytes += static_cast<uint32_t>(f.dataFork.size() + f.resourceFork.size());
    }

    if (outVol.files.empty()) {
        if (skippedEncrypted > 0) errorMsg = "ZIP archive entries are password-encrypted.";
        else if (errorMsg.empty() && skippedUnsupported > 0) errorMsg = "ZIP archive uses an unsupported compression method or exceeds size limits.";
        else if (errorMsg.empty()) errorMsg = "No extractable Classic Mac files found in ZIP archive.";
        return false;
    }
    return true;
}

// =========================================================================
// Smart Container Unwrapping (handles .zip/.sit/.hqx wrapping inner archives,
// disk images, NDIF .img/.smi, MOOF, or MacBinary -- even alongside ReadMe.txt!)
// =========================================================================

static bool looksLikeRawPPCExecutable(const std::vector<uint8_t>& data) {
    if (data.size() >= 12 &&
        std::memcmp(data.data(), "Joy!peff", 8) == 0 &&
        std::memcmp(data.data() + 8, "pwpc", 4) == 0) {
        return true;
    }
    // Big-endian 32-bit PowerPC ELF (e_machine == 20)
    if (data.size() >= 52 &&
        data[0] == 0x7Fu && data[1] == 'E' && data[2] == 'L' && data[3] == 'F' &&
        data[4] == 1u && data[5] == 2u && rd16BE(data.data() + 18) == 20u) {
        return true;
    }
    return false;
}

static bool hasNdifBcemResource(const std::vector<uint8_t>& rsrcFork) {
    if (rsrcFork.empty()) return false;
    ResourceFork rf;
    if (!rf.parse(rsrcFork)) return false;
    return !rf.listType(fourCC("bcem")).empty();
}

static bool fileIsRunnableMacApp(const MacFileRecord& f) {
    if (f.isFolder) return false;
    if (looksLikeRawPPCExecutable(f.dataFork)) return true;
    if (!f.resourceFork.empty()) {
        ResourceFork rf;
        if (rf.parse(f.resourceFork)) {
            // Skip NDIF Self-Mounting Images (.smi) -- unwrap their inner HFS disk instead!
            if (!rf.listType(fourCC("bcem")).empty()) return false;
            if (rf.find(fourCC("CODE"), 0) != nullptr) return true;
            if (rf.find(fourCC("cfrg"), 0) != nullptr) return true;
        }
    }
    return false;
}

static bool volumeHasRunnableApp(const MountedVolume& vol) {
    for (const auto& f : vol.files) {
        if (fileIsRunnableMacApp(f)) return true;
    }
    return false;
}

static bool isTrivialNoteOrMetadata(const std::string& name) {
    std::string low = toLowerCopy(name);
    static const char* const kNoteExts[] = {
        ".txt", ".url", ".webloc", ".nfo", ".md", ".htm", ".html", ".pdf",
        ".rtf", ".jpg", ".jpeg", ".png", ".gif", ".bmp", ".ico", ".diz"
    };
    for (const char* ext : kNoteExts) {
        if (hasEndingCI(low, ext)) return true;
    }
    size_t sl = low.find_last_of('/');
    std::string leaf = (sl == std::string::npos) ? low : low.substr(sl + 1);
    return leaf.find("readme") != std::string::npos || leaf.find("read me") != std::string::npos ||
           leaf.find("serial") != std::string::npos || leaf.find("macintoshrepository") != std::string::npos;
}

static bool tryUnwrapSingleRecord(const MacFileRecord& rec, MountedVolume& outInner, int depth) {
    // 1. NDIF Disk Copy 6 (.img / .smi) using both dataFork + bcem resourceFork
    if (!rec.dataFork.empty() && !rec.resourceFork.empty() && hasNdifBcemResource(rec.resourceFork)) {
        std::vector<uint8_t> ndifDisk;
        if (DiskLoader::unwrapNDIF(rec.dataFork, rec.resourceFork, ndifDisk)) {
            if (DiskLoader::parseHFS(ndifDisk, outInner) || DiskLoader::parseMFS(ndifDisk, outInner)) {
                return true;
            }
        }
    }

    if (rec.dataFork.empty()) return false;

    // 2. Nested archive (.zip, .sit, .sea, .hqx, .sit.bin, .sit.hqx)
    if (ArchiveExtractor::isArchiveBuffer(rec.dataFork, rec.name)) {
        std::string innerErr;
        if (ArchiveExtractor::extract(rec.dataFork, rec.name, outInner, innerErr, depth + 1)) {
            return true;
        }
    }

    // 3. Applesauce .moof floppy image
    {
        std::vector<uint8_t> moofDisk;
        if (DiskLoader::unwrapMoof(rec.dataFork, moofDisk)) {
            if (DiskLoader::parseHFS(moofDisk, outInner) || DiskLoader::parseMFS(moofDisk, outInner)) {
                return true;
            }
        }
    }

    // 4. HFS or MFS disk image (.dsk, .img, .toast, .iso, .dc42, .hfv, .image)
    if (DiskLoader::parseHFS(rec.dataFork, outInner) ||
        DiskLoader::parseMFS(rec.dataFork, outInner)) {
        return true;
    }

    // 5. MacBinary (.bin, .img.bin, .sit.bin, .dsk.bin)
    MacFileRecord mb;
    if (rec.resourceFork.empty() && DiskLoader::parseMacBinary(rec.dataFork, mb)) {
        // Recursively unwrap if the MacBinary wraps an NDIF image, HFS/MFS disk, or archive!
        MountedVolume nested;
        if (tryUnwrapSingleRecord(mb, nested, depth + 1)) {
            outInner = std::move(nested);
            return true;
        }
        outInner = MountedVolume{};
        outInner.name = mb.name.empty() ? stripExtension(rec.name) : mb.name;
        outInner.format = "MacBinary";
        outInner.totalBytes = static_cast<uint32_t>(mb.dataFork.size() + mb.resourceFork.size());
        outInner.files.push_back(std::move(mb));
        return true;
    }

    return false;
}

static bool tryUnwrapContainerVolume(MountedVolume& vol, int depth) {
    if (depth > 4 || vol.files.empty()) return false;
    if (volumeHasRunnableApp(vol)) return false;

    int bestIdx = -1;
    MountedVolume bestInner;
    int64_t bestScore = -1;

    for (size_t i = 0; i < vol.files.size(); ++i) {
        const auto& f = vol.files[i];
        if (f.isFolder) continue;
        if (isTrivialNoteOrMetadata(f.name) && !looksLikeBinHex(f.dataFork)) continue;

        MountedVolume candidate;
        if (!tryUnwrapSingleRecord(f, candidate, depth)) continue;

        int64_t score = static_cast<int64_t>(candidate.totalBytes);
        if (volumeHasRunnableApp(candidate)) score += 1000000000LL;
        if (bestIdx < 0 || score > bestScore) {
            bestIdx = static_cast<int>(i);
            bestScore = score;
            bestInner = std::move(candidate);
        }
    }

    if (bestIdx < 0) return false;

    // Unwrap if single file, if the unwrapped inner volume contains a runnable app,
    // or if all remaining outer files are just companion notes/metadata.
    bool othersAreTrivial = true;
    for (size_t i = 0; i < vol.files.size(); ++i) {
        if (static_cast<int>(i) == bestIdx) continue;
        if (!isTrivialNoteOrMetadata(vol.files[i].name)) {
            othersAreTrivial = false;
            break;
        }
    }
    if (vol.files.size() != 1 && !volumeHasRunnableApp(bestInner) && !othersAreTrivial) {
        return false;
    }

    // Preserve small sibling docs/readmes alongside the unwrapped volume
    auto leafOf = [](const std::string& s) -> std::string {
        size_t p = s.find_last_of('/');
        return (p == std::string::npos) ? s : s.substr(p + 1);
    };
    for (size_t i = 0; i < vol.files.size(); ++i) {
        if (static_cast<int>(i) == bestIdx) continue;
        if (!isTrivialNoteOrMetadata(vol.files[i].name)) continue;
        std::string leaf = leafOf(vol.files[i].name);
        bool dup = false;
        for (const auto& inf : bestInner.files) {
            if (toLowerCopy(leafOf(inf.name)) == toLowerCopy(leaf)) {
                dup = true;
                break;
            }
        }
        if (!dup) {
            bestInner.totalBytes += static_cast<uint32_t>(
                vol.files[i].dataFork.size() + vol.files[i].resourceFork.size());
            bestInner.files.push_back(std::move(vol.files[i]));
        }
    }

    vol = std::move(bestInner);
    return true;
}

// =========================================================================
// Unified Recursive Extractor (.zip, .sit, .hqx, .sea, .sit.zip, .hqx.zip, .sit.hqx, .sit.bin, etc.)
// =========================================================================

bool ArchiveExtractor::extract(const std::vector<uint8_t>& raw, const std::string& filename,
                               MountedVolume& outVol, std::string& errorMsg, int depth) {
    if (depth > 5) {
        errorMsg = "Archive nesting depth exceeded.";
        return false;
    }

    // 0. ZIP archive (.zip: Stored + RFC 1951 Deflate + macOS __MACOSX/._* AppleDouble)
    if (isZipBuffer(raw)) {
        MountedVolume vol;
        if (!extractZip(raw, filename, vol, errorMsg)) return false;
        // Recursively unwrap inner .sit/.hqx/.dsk/.img/.img.bin/.moof if present (even with sibling ReadMe.txt!)
        tryUnwrapContainerVolume(vol, depth);
        outVol = std::move(vol);
        return true;
    }

    // 1. Direct StuffIt Classic or StuffIt 5 (also handles .sea stubs)
    size_t sitOff = 0;
    bool isSit5 = false;
    if (findStuffItHeader(raw, sitOff, isSit5)) {
        MountedVolume vol;
        bool ok = isSit5 ? extractStuffIt5(raw, sitOff, filename, vol, errorMsg)
                         : extractStuffItClassic(raw, sitOff, filename, vol, errorMsg);
        if (!ok) return false;

        // Check for Aladdin StuffIt InstallerMaker multi-segment archives (0x41A7 / "STinSTin")!
        {
            std::vector<uint8_t> stitched;
            std::string stitchedName;
            std::vector<bool> isSegFile;
            if (tryStitchAladdinSegments(vol, stitched, stitchedName, isSegFile)) {
                MountedVolume inner;
                std::string innerErr;
                if (isArchiveBuffer(stitched, stitchedName) &&
                    extract(stitched, stitchedName, inner, innerErr, depth + 1)) {
                    // Append any non-segment sibling files from the outer archive (skipping identical duplicates)
                    auto leafOf = [](const std::string& s) -> std::string {
                        size_t p = s.find_last_of('/');
                        return (p == std::string::npos) ? s : s.substr(p + 1);
                    };
                    for (size_t i = 0; i < vol.files.size(); ++i) {
                        if (isSegFile[i]) continue;
                        std::string leaf = leafOf(vol.files[i].name);
                        bool dup = false;
                        for (const auto& inf : inner.files) {
                            if (leafOf(inf.name) == leaf &&
                                inf.dataFork.size() == vol.files[i].dataFork.size() &&
                                inf.resourceFork.size() == vol.files[i].resourceFork.size()) {
                                dup = true;
                                break;
                            }
                        }
                        if (!dup) {
                            inner.totalBytes += static_cast<uint32_t>(
                                vol.files[i].dataFork.size() + vol.files[i].resourceFork.size());
                            inner.files.push_back(std::move(vol.files[i]));
                        }
                    }
                    outVol = std::move(inner);
                    return true;
                }
            }
        }

        // Unwrap inner disk images (HFS/MFS/NDIF/MOOF) or nested archives (.sit/.hqx/.zip/.bin)
        tryUnwrapContainerVolume(vol, depth);
        outVol = std::move(vol);
        return true;
    }

    // 2. BinHex 4.0 (.hqx) -> decode and recursively unwrap inner .sit/.zip/.bin/NDIF/MOOF/HFS/MFS
    if (looksLikeBinHex(raw)) {
        MacFileRecord hqxFile;
        if (!extractBinHex(raw, hqxFile, errorMsg)) return false;

        MountedVolume inner;
        if (tryUnwrapSingleRecord(hqxFile, inner, depth)) {
            outVol = std::move(inner);
            return true;
        }

        outVol = MountedVolume{};
        outVol.name = hqxFile.name;
        outVol.format = "BinHex 4.0";
        outVol.totalBytes = static_cast<uint32_t>(hqxFile.dataFork.size() + hqxFile.resourceFork.size());
        outVol.files.push_back(std::move(hqxFile));
        return true;
    }

    // 3. MacBinary wrapper around ZIP / StuffIt / BinHex (e.g. .sit.bin, .sea.bin, .zip.bin)
    MacFileRecord mb;
    if (DiskLoader::parseMacBinary(raw, mb) && !mb.dataFork.empty()) {
        if (isArchiveBuffer(mb.dataFork, mb.name)) {
            return extract(mb.dataFork, mb.name, outVol, errorMsg, depth + 1);
        }
    }

    errorMsg = "Not a recognized ZIP (.zip), StuffIt (.sit/.sea), or BinHex (.hqx) archive.";
    return false;
}

} // namespace mac
