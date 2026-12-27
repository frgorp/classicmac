#include "fonts.h"
#include <array>
#include <cstring>

namespace mac {

// Clean-room hand-crafted 1-bit pixel bitmap fonts inspired by classic 1984-1991 Macintosh typography.
// Each glyph row uses bit 15 as leftmost pixel (x=0), bit 14 as x=1, etc.

namespace {

// Helper: convert 1-bit ASCII art strings ('.' = 0, '#' = 1) to MSB-aligned uint16_t rows
struct RawGlyph {
    uint8_t w;
    uint8_t h;
    int8_t ascent;
    const char* art[12];
};

static GlyphBitmap bakeGlyph(uint8_t ch, uint8_t w, uint8_t h, int8_t asc, const char* const* rows, int numRows) {
    (void)ch;
    GlyphBitmap g{};
    g.width = w;
    g.height = h;
    g.ascent = asc;
    for (int r = 0; r < numRows && r < 14; ++r) {
        uint16_t bits = 0;
        const char* s = rows[r];
        if (s) {
            for (int c = 0; s[c] != '\0' && c < 16; ++c) {
                if (s[c] == '#' || s[c] == 'X' || s[c] == '*') {
                    bits |= static_cast<uint16_t>(0x8000u >> c);
                }
            }
        }
        g.rows[r] = bits;
    }
    return g;
}

// 5x7 crisp base font (used for Geneva 9 and Monaco 9, and boldened/extended for Chicago 12!)
struct SmallGlyph {
    uint8_t width;
    uint8_t rows[8]; // 5-7 bits left-aligned in byte (bit 7 = x=0)
};

// Clean-room 5x7 proportional/mono pixel glyphs for ASCII 32..126
static const SmallGlyph kBase5x7[95] = {
    // 32 ' '
    {4, {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}},
    // 33 '!'
    {3, {0x80,0x80,0x80,0x80,0x80,0x00,0x80,0x00}},
    // 34 '"'
    {5, {0xA0,0xA0,0xA0,0x00,0x00,0x00,0x00,0x00}},
    // 35 '#'
    {6, {0x50,0xF8,0x50,0x50,0xF8,0x50,0x00,0x00}},
    // 36 '$'
    {6, {0x20,0x78,0xA0,0x70,0x28,0xF0,0x20,0x00}},
    // 37 '%'
    {6, {0xC8,0xD0,0x20,0x20,0x58,0x98,0x00,0x00}},
    // 38 '&'
    {6, {0x60,0x90,0x60,0x98,0x90,0x68,0x00,0x00}},
    // 39 '\''
    {3, {0x80,0x80,0x00,0x00,0x00,0x00,0x00,0x00}},
    // 40 '('
    {4, {0x40,0x80,0x80,0x80,0x80,0x80,0x40,0x00}},
    // 41 ')'
    {4, {0x80,0x40,0x40,0x40,0x40,0x40,0x80,0x00}},
    // 42 '*'
    {6, {0x00,0xA8,0x70,0xF8,0x70,0xA8,0x00,0x00}},
    // 43 '+'
    {6, {0x00,0x20,0x20,0xF8,0x20,0x20,0x00,0x00}},
    // 44 ','
    {3, {0x00,0x00,0x00,0x00,0x00,0x40,0x40,0x80}},
    // 45 '-'
    {5, {0x00,0x00,0x00,0xF0,0x00,0x00,0x00,0x00}},
    // 46 '.'
    {3, {0x00,0x00,0x00,0x00,0x00,0x80,0x80,0x00}},
    // 47 '/'
    {6, {0x08,0x10,0x20,0x20,0x40,0x80,0x00,0x00}},
    // 48 '0'
    {6, {0x70,0x88,0x98,0xA8,0xC8,0x88,0x70,0x00}},
    // 49 '1'
    {5, {0x40,0xC0,0x40,0x40,0x40,0x40,0xE0,0x00}},
    // 50 '2'
    {6, {0x70,0x88,0x08,0x30,0x40,0x80,0xF8,0x00}},
    // 51 '3'
    {6, {0x70,0x88,0x08,0x30,0x08,0x88,0x70,0x00}},
    // 52 '4'
    {6, {0x10,0x30,0x50,0x90,0xF8,0x10,0x10,0x00}},
    // 53 '5'
    {6, {0xF8,0x80,0xF0,0x08,0x08,0x88,0x70,0x00}},
    // 54 '6'
    {6, {0x38,0x40,0x80,0xF0,0x88,0x88,0x70,0x00}},
    // 55 '7'
    {6, {0xF8,0x08,0x10,0x20,0x40,0x40,0x40,0x00}},
    // 56 '8'
    {6, {0x70,0x88,0x88,0x70,0x88,0x88,0x70,0x00}},
    // 57 '9'
    {6, {0x70,0x88,0x88,0x78,0x08,0x10,0xE0,0x00}},
    // 58 ':'
    {3, {0x00,0x00,0x80,0x00,0x00,0x80,0x00,0x00}},
    // 59 ';'
    {3, {0x00,0x00,0x40,0x00,0x00,0x40,0x40,0x80}},
    // 60 '<'
    {5, {0x00,0x20,0x40,0x80,0x40,0x20,0x00,0x00}},
    // 61 '='
    {6, {0x00,0x00,0xF8,0x00,0xF8,0x00,0x00,0x00}},
    // 62 '>'
    {5, {0x00,0x80,0x40,0x20,0x40,0x80,0x00,0x00}},
    // 63 '?'
    {6, {0x70,0x88,0x08,0x30,0x20,0x00,0x20,0x00}},
    // 64 '@'
    {6, {0x70,0x88,0xB8,0xA8,0xB8,0x80,0x70,0x00}},
    // 65 'A'
    {6, {0x70,0x88,0x88,0xF8,0x88,0x88,0x88,0x00}},
    // 66 'B'
    {6, {0xF0,0x88,0x88,0xF0,0x88,0x88,0xF0,0x00}},
    // 67 'C'
    {6, {0x70,0x88,0x80,0x80,0x80,0x88,0x70,0x00}},
    // 68 'D'
    {6, {0xE0,0x90,0x88,0x88,0x88,0x90,0xE0,0x00}},
    // 69 'E'
    {6, {0xF8,0x80,0x80,0xF0,0x80,0x80,0xF8,0x00}},
    // 70 'F'
    {6, {0xF8,0x80,0x80,0xF0,0x80,0x80,0x80,0x00}},
    // 71 'G'
    {6, {0x70,0x88,0x80,0x98,0x88,0x88,0x78,0x00}},
    // 72 'H'
    {6, {0x88,0x88,0x88,0xF8,0x88,0x88,0x88,0x00}},
    // 73 'I'
    {4, {0xE0,0x40,0x40,0x40,0x40,0x40,0xE0,0x00}},
    // 74 'J'
    {5, {0x30,0x10,0x10,0x10,0x90,0x90,0x60,0x00}},
    // 75 'K'
    {6, {0x88,0x90,0xA0,0xC0,0xA0,0x90,0x88,0x00}},
    // 76 'L'
    {5, {0x80,0x80,0x80,0x80,0x80,0x80,0xF0,0x00}},
    // 77 'M'
    {6, {0x88,0xD8,0xA8,0xA8,0x88,0x88,0x88,0x00}},
    // 78 'N'
    {6, {0x88,0xC8,0xA8,0x98,0x88,0x88,0x88,0x00}},
    // 79 'O'
    {6, {0x70,0x88,0x88,0x88,0x88,0x88,0x70,0x00}},
    // 80 'P'
    {6, {0xF0,0x88,0x88,0xF0,0x80,0x80,0x80,0x00}},
    // 81 'Q'
    {6, {0x70,0x88,0x88,0x88,0xA8,0x90,0x68,0x00}},
    // 82 'R'
    {6, {0xF0,0x88,0x88,0xF0,0xA0,0x90,0x88,0x00}},
    // 83 'S'
    {6, {0x70,0x88,0x80,0x70,0x08,0x88,0x70,0x00}},
    // 84 'T'
    {6, {0xF8,0x20,0x20,0x20,0x20,0x20,0x20,0x00}},
    // 85 'U'
    {6, {0x88,0x88,0x88,0x88,0x88,0x88,0x70,0x00}},
    // 86 'V'
    {6, {0x88,0x88,0x88,0x88,0x50,0x50,0x20,0x00}},
    // 87 'W'
    {6, {0x88,0x88,0x88,0xA8,0xA8,0xD8,0x88,0x00}},
    // 88 'X'
    {6, {0x88,0x88,0x50,0x20,0x50,0x88,0x88,0x00}},
    // 89 'Y'
    {6, {0x88,0x88,0x50,0x20,0x20,0x20,0x20,0x00}},
    // 90 'Z'
    {6, {0xF8,0x08,0x10,0x20,0x40,0x80,0xF8,0x00}},
    // 91 '['
    {4, {0xC0,0x80,0x80,0x80,0x80,0x80,0xC0,0x00}},
    // 92 '\\'
    {6, {0x80,0x40,0x20,0x20,0x10,0x08,0x00,0x00}},
    // 93 ']'
    {4, {0xC0,0x40,0x40,0x40,0x40,0x40,0xC0,0x00}},
    // 94 '^'
    {6, {0x20,0x50,0x88,0x00,0x00,0x00,0x00,0x00}},
    // 95 '_'
    {6, {0x00,0x00,0x00,0x00,0x00,0x00,0xF8,0x00}},
    // 96 '`'
    {4, {0x80,0x40,0x00,0x00,0x00,0x00,0x00,0x00}},
    // 97 'a'
    {5, {0x00,0x00,0x60,0x10,0x70,0x90,0x70,0x00}},
    // 98 'b'
    {5, {0x80,0x80,0xE0,0x90,0x90,0x90,0xE0,0x00}},
    // 99 'c'
    {5, {0x00,0x00,0x70,0x80,0x80,0x80,0x70,0x00}},
    // 100 'd'
    {5, {0x10,0x10,0x70,0x90,0x90,0x90,0x70,0x00}},
    // 101 'e'
    {5, {0x00,0x00,0x60,0x90,0xF0,0x80,0x70,0x00}},
    // 102 'f'
    {4, {0x60,0x80,0xE0,0x80,0x80,0x80,0x80,0x00}},
    // 103 'g'
    {5, {0x00,0x00,0x70,0x90,0x90,0x70,0x10,0xE0}},
    // 104 'h'
    {5, {0x80,0x80,0xE0,0x90,0x90,0x90,0x90,0x00}},
    // 105 'i'
    {3, {0x80,0x00,0x80,0x80,0x80,0x80,0x80,0x00}},
    // 106 'j'
    {4, {0x40,0x00,0x40,0x40,0x40,0x40,0x40,0x80}},
    // 107 'k'
    {5, {0x80,0x80,0x90,0xA0,0xC0,0xA0,0x90,0x00}},
    // 108 'l'
    {3, {0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x00}},
    // 109 'm'
    {6, {0x00,0x00,0xD0,0xA8,0xA8,0xA8,0xA8,0x00}},
    // 110 'n'
    {5, {0x00,0x00,0xE0,0x90,0x90,0x90,0x90,0x00}},
    // 111 'o'
    {5, {0x00,0x00,0x60,0x90,0x90,0x90,0x60,0x00}},
    // 112 'p'
    {5, {0x00,0x00,0xE0,0x90,0x90,0xE0,0x80,0x80}},
    // 113 'q'
    {5, {0x00,0x00,0x70,0x90,0x90,0x70,0x10,0x10}},
    // 114 'r'
    {4, {0x00,0x00,0xA0,0xC0,0x80,0x80,0x80,0x00}},
    // 115 's'
    {5, {0x00,0x00,0x70,0x80,0x60,0x10,0xE0,0x00}},
    // 116 't'
    {4, {0x40,0x40,0xE0,0x40,0x40,0x40,0x20,0x00}},
    // 117 'u'
    {5, {0x00,0x00,0x90,0x90,0x90,0x90,0x70,0x00}},
    // 118 'v'
    {6, {0x00,0x00,0x88,0x88,0x50,0x50,0x20,0x00}},
    // 119 'w'
    {6, {0x00,0x00,0x88,0xA8,0xA8,0xA8,0x50,0x00}},
    // 120 'x'
    {5, {0x00,0x00,0x90,0x60,0x60,0x90,0x90,0x00}},
    // 121 'y'
    {5, {0x00,0x00,0x90,0x90,0x90,0x70,0x10,0xE0}},
    // 122 'z'
    {5, {0x00,0x00,0xF0,0x20,0x40,0x80,0xF0,0x00}},
    // 123 '{'
    {4, {0x60,0x40,0x40,0x80,0x40,0x40,0x60,0x00}},
    // 124 '|'
    {3, {0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x00}},
    // 125 '}'
    {4, {0xC0,0x40,0x40,0x20,0x40,0x40,0xC0,0x00}},
    // 126 '~'
    {6, {0x00,0x50,0xA8,0x00,0x00,0x00,0x00,0x00}},
};

struct FontTable {
    std::array<GlyphBitmap, 256> chicago;
    std::array<GlyphBitmap, 256> geneva;
    std::array<GlyphBitmap, 256> monaco;

    FontTable() {
        GlyphBitmap blank{};
        blank.width = 4; blank.height = 10; blank.ascent = 8;
        chicago.fill(blank);
        geneva.fill(blank);
        monaco.fill(blank);

        for (int c = 32; c <= 126; ++c) {
            const SmallGlyph& sg = kBase5x7[c - 32];

            // Geneva 9 (crisp 1px strokes, proportional)
            {
                GlyphBitmap g{};
                g.width = sg.width;
                g.height = 9;
                g.ascent = 7;
                for (int r = 0; r < 8; ++r) {
                    g.rows[r + 1] = static_cast<uint16_t>(sg.rows[r]) << 8;
                }
                geneva[c] = g;
            }

            // Monaco 9 (crisp fixed 6px width monospace)
            {
                GlyphBitmap g{};
                g.width = 6;
                g.height = 10;
                g.ascent = 8;
                for (int r = 0; r < 8; ++r) {
                    g.rows[r + 1] = static_cast<uint16_t>(sg.rows[r]) << 8;
                }
                monaco[c] = g;
            }

            // Chicago 12 (classic Mac bold system font: 2px vertical stems, taller cap height!)
            {
                GlyphBitmap g{};
                // Bolden horizontally (OR with 1px right shift) and slightly heighten vertical stems
                bool isPunct = (c == '.' || c == ',' || c == ':' || c == ';' || c == '\'' || c == '!' || c == 'i' || c == 'l' || c == '|');
                g.width = static_cast<uint8_t>(sg.width + (c == ' ' ? 0 : (isPunct ? 1 : 2)));
                g.height = 12;
                g.ascent = 9;

                // Map 8 source rows into 10 target rows (rows 1..10) with crisp boldening
                // Stretch rows slightly for uppercase/tall glyphs for classic Chicago 9px ascent feel
                auto srcRow = [&](int r) -> uint16_t {
                    if (r < 0 || r >= 8) return 0;
                    uint16_t b = static_cast<uint16_t>(sg.rows[r]) << 8;
                    return b | (b >> 1); // Classic Chicago 2px bold vertical stems!
                };
                // Row mapping: 0->1, 1->2, 2->3, 2/3->4, 3->5, 4->6, 5->7, 6->8, 7->9, 7->10
                bool hasUpper = (sg.rows[0] != 0 || sg.rows[1] != 0);
                if (hasUpper) {
                    g.rows[1] = srcRow(0);
                    g.rows[2] = srcRow(1);
                    g.rows[3] = srcRow(2);
                    g.rows[4] = srcRow(3);
                    g.rows[5] = srcRow(3); // Slight vertical stem body
                    g.rows[6] = srcRow(4);
                    g.rows[7] = srcRow(5);
                    g.rows[8] = srcRow(6);
                    g.rows[9] = srcRow(6);
                    g.rows[10] = srcRow(7);
                    // Avoid double-bar on E, F, H, A, B, P, R, 2, 3, 5, 6, 8, 9, =, +, -
                    if (c == 'E' || c == 'F' || c == 'H' || c == 'A' || c == 'B' ||
                        c == 'P' || c == 'R' || c == 'G' || c == 'S' || c == '4' ||
                        c == '5' || c == '6' || c == '8' || c == '9' || c == '2' ||
                        c == '3' || c == '+' || c == '-' || c == '=' || c == '0' ||
                        c == 'O' || c == 'C' || c == 'D' || c == 'Q' || c == 'U' ||
                        c == 'Z' || c == 'L' || c == 'I' || c == 'J' || c == '7') {
                        g.rows[1] = srcRow(0);
                        g.rows[2] = srcRow(1);
                        g.rows[3] = srcRow(1);
                        g.rows[4] = srcRow(2);
                        g.rows[5] = srcRow(3);
                        g.rows[6] = srcRow(4);
                        g.rows[7] = srcRow(5);
                        g.rows[8] = srcRow(5);
                        g.rows[9] = srcRow(6);
                        g.rows[10] = srcRow(7);
                        if (c == 'A' || c == 'E' || c == 'F' || c == 'H' || c == 'B' || c == 'P' || c == 'R') {
                            g.rows[3] = srcRow(2);
                            g.rows[4] = srcRow(2);
                            g.rows[5] = srcRow(3);
                            g.rows[6] = srcRow(4);
                            g.rows[7] = srcRow(5);
                            g.rows[8] = srcRow(5);
                            g.rows[9] = srcRow(6);
                        }
                        if (c == '0' || c == 'O' || c == 'C' || c == 'D' || c == 'U' || c == 'G') {
                            g.rows[2] = srcRow(1);
                            g.rows[3] = srcRow(2);
                            g.rows[4] = srcRow(3);
                            g.rows[5] = srcRow(4);
                            g.rows[6] = srcRow(4);
                            g.rows[7] = srcRow(5);
                            g.rows[8] = srcRow(5);
                            g.rows[9] = srcRow(6);
                        }
                        if (c == '2' || c == '3' || c == '5' || c == '6' || c == '8' || c == '9' || c == 'S' || c == 'Z' || c == '7' || c == '4') {
                            g.rows[2] = srcRow(1);
                            g.rows[3] = srcRow(2);
                            g.rows[4] = srcRow(3);
                            g.rows[5] = srcRow(4);
                            g.rows[6] = srcRow(5);
                            g.rows[7] = srcRow(5);
                            g.rows[8] = srcRow(6);
                            g.rows[9] = 0;
                        }
                    }
                    // Keep thin horizontal bars crisp for -, +, =
                    if (c == '-' || c == '=' || c == '+') {
                        for (int r = 0; r < 12; ++r) g.rows[r] = 0;
                        for (int r = 0; r < 8; ++r) g.rows[r + 2] = srcRow(r);
                    }
                    // Punctuation clean alignment
                    if (c == '.' || c == ',' || c == ':' || c == ';' || c == '\'' || c == '"' || c == '!' || c == '(' || c == ')') {
                        for (int r = 0; r < 12; ++r) g.rows[r] = 0;
                        for (int r = 0; r < 8; ++r) g.rows[r + 2] = srcRow(r);
                    }
                } else {
                    // Lowercase / baseline symbols
                    for (int r = 0; r < 8; ++r) {
                        g.rows[r + 2] = srcRow(r);
                    }
                    // Give lowercase clean x-height (rows 4..9)
                    if (c >= 'a' && c <= 'z') {
                        g.rows[1] = 0;
                        g.rows[2] = srcRow(0);
                        g.rows[3] = srcRow(1);
                        g.rows[4] = srcRow(2);
                        g.rows[5] = srcRow(3);
                        g.rows[6] = srcRow(4);
                        g.rows[7] = srcRow(5);
                        g.rows[8] = srcRow(6);
                        g.rows[9] = srcRow(6);
                        g.rows[10] = srcRow(7);
                        // Avoid double horizontal bottom bar on lowercase
                        if (c == 'a' || c == 'c' || c == 'e' || c == 'o' || c == 's' || c == 'u' || c == 'z' || c == 'b' || c == 'd') {
                            g.rows[8] = srcRow(5);
                            g.rows[9] = srcRow(6);
                        }
                        if (c == 'g' || c == 'p' || c == 'q' || c == 'y') {
                            g.rows[8] = srcRow(6);
                            g.rows[9] = srcRow(7);
                            g.rows[10] = srcRow(7);
                            g.rows[11] = 0;
                        }
                    }
                }
                chicago[c] = g;
            }
        }

        // Hand-tuned crisp Chicago 12 wide glyphs (M, W, N, m, w, v, k) so interior counters stay sharp!
        {
            const char* artM[12] = {
                "..........",
                "##......##",
                "###....###",
                "####..####",
                "##.####.##",
                "##..##..##",
                "##......##",
                "##......##",
                "##......##",
                "##......##",
                "..........",
                ".........."
            };
            chicago['M'] = bakeGlyph('M', 11, 12, 9, artM, 12);

            const char* artW[12] = {
                "..........",
                "##......##",
                "##......##",
                "##......##",
                "##..##..##",
                "##..##..##",
                "##.####.##",
                "####..####",
                "###....###",
                "##......##",
                "..........",
                ".........."
            };
            chicago['W'] = bakeGlyph('W', 11, 12, 9, artW, 12);

            const char* artN[12] = {
                ".........",
                "##....##.",
                "###...##.",
                "####..##.",
                "##.##.##.",
                "##..####.",
                "##...###.",
                "##....##.",
                "##....##.",
                "##....##.",
                ".........",
                "........."
            };
            chicago['N'] = bakeGlyph('N', 9, 12, 9, artN, 12);

            const char* artm[12] = {
                "..........",
                "..........",
                "..........",
                "..........",
                "##.###.##.",
                "##..##..##",
                "##..##..##",
                "##..##..##",
                "##..##..##",
                "##..##..##",
                "..........",
                ".........."
            };
            chicago['m'] = bakeGlyph('m', 11, 12, 9, artm, 12);

            const char* artw[12] = {
                "..........",
                "..........",
                "..........",
                "..........",
                "##..##..##",
                "##..##..##",
                "##..##..##",
                "##..##..##",
                ".###..###.",
                "..##..##..",
                "..........",
                ".........."
            };
            chicago['w'] = bakeGlyph('w', 11, 12, 9, artw, 12);

            const char* artv[12] = {
                "........",
                "........",
                "........",
                "........",
                "##...##.",
                "##...##.",
                ".##.##..",
                ".##.##..",
                "..###...",
                "...#....",
                "........",
                "........"
            };
            chicago['v'] = bakeGlyph('v', 8, 12, 9, artv, 12);

            const char* artV[12] = {
                ".........",
                "##....##.",
                "##....##.",
                "##....##.",
                "##....##.",
                ".##..##..",
                ".##..##..",
                "..####...",
                "..####...",
                "...##....",
                ".........",
                "........."
            };
            chicago['V'] = bakeGlyph('V', 9, 12, 9, artV, 12);

            const char* artk[12] = {
                "........",
                "##......",
                "##......",
                "##......",
                "##..##..",
                "##.##...",
                "####....",
                "##.##...",
                "##..##..",
                "##...##.",
                "........",
                "........"
            };
            chicago['k'] = bakeGlyph('k', 8, 12, 9, artk, 12);
        }

        // Special Classic Macintosh Menu Bar & UI glyphs!
        // 0x14: Classic Macintosh Apple Menu Icon (clean-room 10x11 pixel art)
        const char* appleArt[11] = {
            ".....##...",
            "....##....",
            "....#.....",
            ".###..###.",
            "########..",
            "#######...",
            "#######...",
            "########..",
            "#########.",
            ".#######..",
            "..##.##..."
        };
        GlyphBitmap appleG = bakeGlyph(CHAR_APPLE_LOGO, 12, 12, 10, appleArt, 11);
        chicago[CHAR_APPLE_LOGO] = appleG;
        geneva[CHAR_APPLE_LOGO]  = appleG;
        monaco[CHAR_APPLE_LOGO]  = appleG;

        // 0x11: Classic Macintosh Command Key Cloverleaf
        const char* cmdArt[10] = {
            "..........",
            ".##...##..",
            "#..#.#..#.",
            ".#######..",
            "..#...#...",
            "..#...#...",
            ".#######..",
            "#..#.#..#.",
            ".##...##..",
            ".........."
        };
        GlyphBitmap cmdG = bakeGlyph(CHAR_CMD_MARK, 11, 12, 9, cmdArt, 10);
        chicago[CHAR_CMD_MARK] = cmdG;
        geneva[CHAR_CMD_MARK]  = cmdG;
        monaco[CHAR_CMD_MARK]  = cmdG;

        // 0x12: Checkmark
        const char* chkArt[10] = {
            "..........",
            "........#.",
            ".......##.",
            "......##..",
            ".#...##...",
            "##..##....",
            ".####.....",
            "..##......",
            "..........",
            ".........."
        };
        GlyphBitmap chkG = bakeGlyph(CHAR_CHECK_MARK, 10, 12, 9, chkArt, 10);
        chicago[CHAR_CHECK_MARK] = chkG;
        geneva[CHAR_CHECK_MARK]  = chkG;
        monaco[CHAR_CHECK_MARK]  = chkG;

        // 0x13: Diamond
        const char* diaArt[10] = {
            "..........",
            "..........",
            "...##.....",
            "..####....",
            ".######...",
            "..####....",
            "...##.....",
            "..........",
            "..........",
            ".........."
        };
        GlyphBitmap diaG = bakeGlyph(CHAR_DIAMOND, 9, 12, 9, diaArt, 10);
        chicago[CHAR_DIAMOND] = diaG;
        geneva[CHAR_DIAMOND]  = diaG;
        monaco[CHAR_DIAMOND]  = diaG;
    }
};

static const FontTable& fontTable() {
    static FontTable tbl;
    return tbl;
}

} // namespace

const GlyphBitmap& BitmapFonts::getGlyph(int16_t fontId, uint8_t ch) {
    const auto& tbl = fontTable();
    if (fontId == FONT_MONACO) return tbl.monaco[ch];
    if (fontId == FONT_GENEVA || fontId == FONT_APPL) return tbl.geneva[ch];
    return tbl.chicago[ch];
}

int BitmapFonts::charWidth(int16_t fontId, uint8_t ch, uint8_t style) {
    int w = getGlyph(fontId, ch).width;
    if (style & 0x01) w += 1; // bold
    return w;
}

int BitmapFonts::stringWidth(int16_t fontId, const std::string& s, uint8_t style) {
    int total = 0;
    for (unsigned char ch : s) {
        total += charWidth(fontId, ch, style);
    }
    return total;
}

int BitmapFonts::lineHeight(int16_t fontId) {
    if (fontId == FONT_MONACO) return 11;
    if (fontId == FONT_GENEVA || fontId == FONT_APPL) return 10;
    return 13;
}

int BitmapFonts::fontAscent(int16_t fontId) {
    if (fontId == FONT_MONACO) return 8;
    if (fontId == FONT_GENEVA || fontId == FONT_APPL) return 7;
    return 10;
}

int BitmapFonts::fontDescent(int16_t fontId) {
    if (fontId == FONT_MONACO) return 2;
    if (fontId == FONT_GENEVA || fontId == FONT_APPL) return 2;
    return 3;
}

} // namespace mac
