#include "fonts.h"
#include "quickdraw.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <unordered_map>
#include <vector>

#if !defined(MACWEB_REAL_MACOS)
#  if defined(__GNUC__) || defined(__clang__)
#    pragma GCC diagnostic push
#    pragma GCC diagnostic ignored "-Wunused-function"
#    pragma GCC diagnostic ignored "-Wsign-compare"
#    pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#    pragma GCC diagnostic ignored "-Wunused-parameter"
#    pragma GCC diagnostic ignored "-Wtype-limits"
#  endif
#  define STB_TRUETYPE_IMPLEMENTATION
#  include <stb_truetype.h>
#  if defined(__GNUC__) || defined(__clang__)
#    pragma GCC diagnostic pop
#  endif
#endif

namespace mac {

// Clean-room hand-crafted 1-bit pixel bitmap fonts inspired by classic 1984-1991 Macintosh typography.
// Each glyph row uses bit 15 as leftmost pixel (x=0), bit 14 as x=1, etc.

namespace {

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

struct SmallGlyph {
    uint8_t width;
    uint8_t rows[8];
};

static const SmallGlyph kBase5x7[95] = {
    {4, {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}},
    {3, {0x80,0x80,0x80,0x80,0x80,0x00,0x80,0x00}},
    {5, {0xA0,0xA0,0xA0,0x00,0x00,0x00,0x00,0x00}},
    {6, {0x50,0xF8,0x50,0x50,0xF8,0x50,0x00,0x00}},
    {6, {0x20,0x78,0xA0,0x70,0x28,0xF0,0x20,0x00}},
    {6, {0xC8,0xD0,0x20,0x20,0x58,0x98,0x00,0x00}},
    {6, {0x60,0x90,0x60,0x98,0x90,0x68,0x00,0x00}},
    {3, {0x80,0x80,0x00,0x00,0x00,0x00,0x00,0x00}},
    {4, {0x40,0x80,0x80,0x80,0x80,0x80,0x40,0x00}},
    {4, {0x80,0x40,0x40,0x40,0x40,0x40,0x80,0x00}},
    {6, {0x00,0xA8,0x70,0xF8,0x70,0xA8,0x00,0x00}},
    {6, {0x00,0x20,0x20,0xF8,0x20,0x20,0x00,0x00}},
    {3, {0x00,0x00,0x00,0x00,0x00,0x40,0x40,0x80}},
    {5, {0x00,0x00,0x00,0xF0,0x00,0x00,0x00,0x00}},
    {3, {0x00,0x00,0x00,0x00,0x00,0x80,0x80,0x00}},
    {6, {0x08,0x10,0x20,0x20,0x40,0x80,0x00,0x00}},
    {6, {0x70,0x88,0x98,0xA8,0xC8,0x88,0x70,0x00}},
    {5, {0x40,0xC0,0x40,0x40,0x40,0x40,0xE0,0x00}},
    {6, {0x70,0x88,0x08,0x30,0x40,0x80,0xF8,0x00}},
    {6, {0x70,0x88,0x08,0x30,0x08,0x88,0x70,0x00}},
    {6, {0x10,0x30,0x50,0x90,0xF8,0x10,0x10,0x00}},
    {6, {0xF8,0x80,0xF0,0x08,0x08,0x88,0x70,0x00}},
    {6, {0x38,0x40,0x80,0xF0,0x88,0x88,0x70,0x00}},
    {6, {0xF8,0x08,0x10,0x20,0x40,0x40,0x40,0x00}},
    {6, {0x70,0x88,0x88,0x70,0x88,0x88,0x70,0x00}},
    {6, {0x70,0x88,0x88,0x78,0x08,0x10,0xE0,0x00}},
    {3, {0x00,0x00,0x80,0x00,0x00,0x80,0x00,0x00}},
    {3, {0x00,0x00,0x40,0x00,0x00,0x40,0x40,0x80}},
    {5, {0x00,0x20,0x40,0x80,0x40,0x20,0x00,0x00}},
    {6, {0x00,0x00,0xF8,0x00,0xF8,0x00,0x00,0x00}},
    {5, {0x00,0x80,0x40,0x20,0x40,0x80,0x00,0x00}},
    {6, {0x70,0x88,0x08,0x30,0x20,0x00,0x20,0x00}},
    {6, {0x70,0x88,0xB8,0xA8,0xB8,0x80,0x70,0x00}},
    {6, {0x70,0x88,0x88,0xF8,0x88,0x88,0x88,0x00}},
    {6, {0xF0,0x88,0x88,0xF0,0x88,0x88,0xF0,0x00}},
    {6, {0x70,0x88,0x80,0x80,0x80,0x88,0x70,0x00}},
    {6, {0xE0,0x90,0x88,0x88,0x88,0x90,0xE0,0x00}},
    {6, {0xF8,0x80,0x80,0xF0,0x80,0x80,0xF8,0x00}},
    {6, {0xF8,0x80,0x80,0xF0,0x80,0x80,0x80,0x00}},
    {6, {0x70,0x88,0x80,0x98,0x88,0x88,0x78,0x00}},
    {6, {0x88,0x88,0x88,0xF8,0x88,0x88,0x88,0x00}},
    {4, {0xE0,0x40,0x40,0x40,0x40,0x40,0xE0,0x00}},
    {5, {0x30,0x10,0x10,0x10,0x90,0x90,0x60,0x00}},
    {6, {0x88,0x90,0xA0,0xC0,0xA0,0x90,0x88,0x00}},
    {5, {0x80,0x80,0x80,0x80,0x80,0x80,0xF0,0x00}},
    {6, {0x88,0xD8,0xA8,0xA8,0x88,0x88,0x88,0x00}},
    {6, {0x88,0xC8,0xA8,0x98,0x88,0x88,0x88,0x00}},
    {6, {0x70,0x88,0x88,0x88,0x88,0x88,0x70,0x00}},
    {6, {0xF0,0x88,0x88,0xF0,0x80,0x80,0x80,0x00}},
    {6, {0x70,0x88,0x88,0x88,0xA8,0x90,0x68,0x00}},
    {6, {0xF0,0x88,0x88,0xF0,0xA0,0x90,0x88,0x00}},
    {6, {0x70,0x88,0x80,0x70,0x08,0x88,0x70,0x00}},
    {6, {0xF8,0x20,0x20,0x20,0x20,0x20,0x20,0x00}},
    {6, {0x88,0x88,0x88,0x88,0x88,0x88,0x70,0x00}},
    {6, {0x88,0x88,0x88,0x88,0x50,0x50,0x20,0x00}},
    {6, {0x88,0x88,0x88,0xA8,0xA8,0xD8,0x88,0x00}},
    {6, {0x88,0x88,0x50,0x20,0x50,0x88,0x88,0x00}},
    {6, {0x88,0x88,0x50,0x20,0x20,0x20,0x20,0x00}},
    {6, {0xF8,0x08,0x10,0x20,0x40,0x80,0xF8,0x00}},
    {4, {0xC0,0x80,0x80,0x80,0x80,0x80,0xC0,0x00}},
    {6, {0x80,0x40,0x20,0x20,0x10,0x08,0x00,0x00}},
    {4, {0xC0,0x40,0x40,0x40,0x40,0x40,0xC0,0x00}},
    {6, {0x20,0x50,0x88,0x00,0x00,0x00,0x00,0x00}},
    {6, {0x00,0x00,0x00,0x00,0x00,0x00,0xF8,0x00}},
    {4, {0x80,0x40,0x00,0x00,0x00,0x00,0x00,0x00}},
    {5, {0x00,0x00,0x60,0x10,0x70,0x90,0x70,0x00}},
    {5, {0x80,0x80,0xE0,0x90,0x90,0x90,0xE0,0x00}},
    {5, {0x00,0x00,0x70,0x80,0x80,0x80,0x70,0x00}},
    {5, {0x10,0x10,0x70,0x90,0x90,0x90,0x70,0x00}},
    {5, {0x00,0x00,0x60,0x90,0xF0,0x80,0x70,0x00}},
    {4, {0x60,0x80,0xE0,0x80,0x80,0x80,0x80,0x00}},
    {5, {0x00,0x00,0x70,0x90,0x90,0x70,0x10,0xE0}},
    {5, {0x80,0x80,0xE0,0x90,0x90,0x90,0x90,0x00}},
    {3, {0x80,0x00,0x80,0x80,0x80,0x80,0x80,0x00}},
    {4, {0x40,0x00,0x40,0x40,0x40,0x40,0x40,0x80}},
    {5, {0x80,0x80,0x90,0xA0,0xC0,0xA0,0x90,0x00}},
    {3, {0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x00}},
    {6, {0x00,0x00,0xD0,0xA8,0xA8,0xA8,0xA8,0x00}},
    {5, {0x00,0x00,0xE0,0x90,0x90,0x90,0x90,0x00}},
    {5, {0x00,0x00,0x60,0x90,0x90,0x90,0x60,0x00}},
    {5, {0x00,0x00,0xE0,0x90,0x90,0xE0,0x80,0x80}},
    {5, {0x00,0x00,0x70,0x90,0x90,0x70,0x10,0x10}},
    {4, {0x00,0x00,0xA0,0xC0,0x80,0x80,0x80,0x00}},
    {5, {0x00,0x00,0x70,0x80,0x60,0x10,0xE0,0x00}},
    {4, {0x40,0x40,0xE0,0x40,0x40,0x40,0x20,0x00}},
    {5, {0x00,0x00,0x90,0x90,0x90,0x90,0x70,0x00}},
    {6, {0x00,0x00,0x88,0x88,0x50,0x50,0x20,0x00}},
    {6, {0x00,0x00,0x88,0xA8,0xA8,0xA8,0x50,0x00}},
    {5, {0x00,0x00,0x90,0x60,0x60,0x90,0x90,0x00}},
    {5, {0x00,0x00,0x90,0x90,0x90,0x70,0x10,0xE0}},
    {5, {0x00,0x00,0xF0,0x20,0x40,0x80,0xF0,0x00}},
    {4, {0x60,0x40,0x40,0x80,0x40,0x40,0x60,0x00}},
    {3, {0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x00}},
    {4, {0xC0,0x40,0x40,0x20,0x40,0x40,0xC0,0x00}},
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

            {
                GlyphBitmap g{};
                bool isPunct = (c == '.' || c == ',' || c == ':' || c == ';' || c == '\'' || c == '!' || c == 'i' || c == 'l' || c == '|');
                g.width = static_cast<uint8_t>(sg.width + (c == ' ' ? 0 : (isPunct ? 1 : 2)));
                g.height = 12;
                g.ascent = 9;

                auto srcRow = [&](int r) -> uint16_t {
                    if (r < 0 || r >= 8) return 0;
                    uint16_t b = static_cast<uint16_t>(sg.rows[r]) << 8;
                    return b | (b >> 1);
                };
                bool hasUpper = (sg.rows[0] != 0 || sg.rows[1] != 0);
                if (hasUpper) {
                    g.rows[1] = srcRow(0);
                    g.rows[2] = srcRow(1);
                    g.rows[3] = srcRow(2);
                    g.rows[4] = srcRow(3);
                    g.rows[5] = srcRow(3);
                    g.rows[6] = srcRow(4);
                    g.rows[7] = srcRow(5);
                    g.rows[8] = srcRow(6);
                    g.rows[9] = srcRow(6);
                    g.rows[10] = srcRow(7);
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
                    if (c == '-' || c == '=' || c == '+') {
                        for (int r = 0; r < 12; ++r) g.rows[r] = 0;
                        for (int r = 0; r < 8; ++r) g.rows[r + 2] = srcRow(r);
                    }
                    if (c == '.' || c == ',' || c == ':' || c == ';' || c == '\'' || c == '"' || c == '!' || c == '(' || c == ')') {
                        for (int r = 0; r < 12; ++r) g.rows[r] = 0;
                        for (int r = 0; r < 8; ++r) g.rows[r + 2] = srcRow(r);
                    }
                } else {
                    for (int r = 0; r < 8; ++r) {
                        g.rows[r + 2] = srcRow(r);
                    }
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

        {
            const char* artM[12] = {
                "..........","##......##","###....###","####..####",
                "##.####.##","##..##..##","##......##","##......##",
                "##......##","##......##","..........",".........."
            };
            chicago['M'] = bakeGlyph('M', 11, 12, 9, artM, 12);

            const char* artW[12] = {
                "..........","##......##","##......##","##......##",
                "##..##..##","##..##..##","##.####.##","####..####",
                "###....###","##......##","..........",".........."
            };
            chicago['W'] = bakeGlyph('W', 11, 12, 9, artW, 12);

            const char* artN[12] = {
                ".........","##....##.","###...##.","####..##.",
                "##.##.##.","##..####.","##...###.","##....##.",
                "##....##.","##....##.",".........","........."
            };
            chicago['N'] = bakeGlyph('N', 9, 12, 9, artN, 12);

            const char* artm[12] = {
                "..........","..........","..........","..........",
                "##.###.##.","##..##..##","##..##..##","##..##..##",
                "##..##..##","##..##..##","..........",".........."
            };
            chicago['m'] = bakeGlyph('m', 11, 12, 9, artm, 12);

            const char* artw[12] = {
                "..........","..........","..........","..........",
                "##..##..##","##..##..##","##..##..##","##..##..##",
                ".###..###.","..##..##..","..........",".........."
            };
            chicago['w'] = bakeGlyph('w', 11, 12, 9, artw, 12);

            const char* artv[12] = {
                "........","........","........","........",
                "##...##.","##...##.",".##.##..",".##.##..",
                "..###...","...#....","........","........"
            };
            chicago['v'] = bakeGlyph('v', 8, 12, 9, artv, 12);

            const char* artV[12] = {
                ".........","##....##.","##....##.","##....##.",
                "##....##.",".##..##..",".##..##..","..####...",
                "..####...","...##....",".........","........."
            };
            chicago['V'] = bakeGlyph('V', 9, 12, 9, artV, 12);

            const char* artk[12] = {
                "........","##......","##......","##......",
                "##..##..","##.##...","####....","##.##...",
                "##..##..","##...##.","........","........"
            };
            chicago['k'] = bakeGlyph('k', 8, 12, 9, artk, 12);
        }

        const char* appleArt[11] = {
            ".....##...","....##....","....#.....",".###..###.",
            "########..","#######...","#######...","########..",
            "#########.", ".#######..","..##.##..."
        };
        GlyphBitmap appleG = bakeGlyph(CHAR_APPLE_LOGO, 12, 12, 10, appleArt, 11);
        chicago[CHAR_APPLE_LOGO] = appleG;
        geneva[CHAR_APPLE_LOGO]  = appleG;
        monaco[CHAR_APPLE_LOGO]  = appleG;

        const char* cmdArt[10] = {
            "..........",".##...##..","#..#.#..#.",".#######..",
            "..#...#...","..#...#...",".#######..","#..#.#..#.",
            ".##...##..",".........."
        };
        GlyphBitmap cmdG = bakeGlyph(CHAR_CMD_MARK, 11, 12, 9, cmdArt, 10);
        chicago[CHAR_CMD_MARK] = cmdG;
        geneva[CHAR_CMD_MARK]  = cmdG;
        monaco[CHAR_CMD_MARK]  = cmdG;

        const char* chkArt[10] = {
            "..........","........#.",".......##.","......##..",
            ".#...##...","##..##....",".####.....","..##......",
            "..........",".........."
        };
        GlyphBitmap chkG = bakeGlyph(CHAR_CHECK_MARK, 10, 12, 9, chkArt, 10);
        chicago[CHAR_CHECK_MARK] = chkG;
        geneva[CHAR_CHECK_MARK]  = chkG;
        monaco[CHAR_CHECK_MARK]  = chkG;

        const char* diaArt[10] = {
            "..........","..........","...##.....","..####....",
            ".######...","..####....","...##.....","..........",
            "..........",".........."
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
    if (style & 0x01) w += 1;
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

// =========================================================================
// TrueType Anti-Aliased Font Engine (stb_truetype)
// =========================================================================

uint32_t TrueTypeFonts::nextUtf8(const char* s, size_t len, size_t& i) {
    if (!s || i >= len) return 0;
    unsigned char c0 = static_cast<unsigned char>(s[i++]);
    if (c0 < 0x80u) return c0;
    if ((c0 & 0xE0u) == 0xC0u && i < len) {
        unsigned char c1 = static_cast<unsigned char>(s[i]);
        if ((c1 & 0xC0u) == 0x80u) {
            ++i;
            return ((static_cast<uint32_t>(c0 & 0x1Fu) << 6) | (c1 & 0x3Fu));
        }
    } else if ((c0 & 0xF0u) == 0xE0u && i + 1 < len) {
        unsigned char c1 = static_cast<unsigned char>(s[i]);
        unsigned char c2 = static_cast<unsigned char>(s[i + 1]);
        if ((c1 & 0xC0u) == 0x80u && (c2 & 0xC0u) == 0x80u) {
            i += 2;
            return ((static_cast<uint32_t>(c0 & 0x0Fu) << 12) |
                    (static_cast<uint32_t>(c1 & 0x3Fu) << 6) |
                    (c2 & 0x3Fu));
        }
    } else if ((c0 & 0xF8u) == 0xF0u && i + 2 < len) {
        unsigned char c1 = static_cast<unsigned char>(s[i]);
        unsigned char c2 = static_cast<unsigned char>(s[i + 1]);
        unsigned char c3 = static_cast<unsigned char>(s[i + 2]);
        if ((c1 & 0xC0u) == 0x80u && (c2 & 0xC0u) == 0x80u && (c3 & 0xC0u) == 0x80u) {
            i += 3;
            return ((static_cast<uint32_t>(c0 & 0x07u) << 18) |
                    (static_cast<uint32_t>(c1 & 0x3Fu) << 12) |
                    (static_cast<uint32_t>(c2 & 0x3Fu) << 6) |
                    (c3 & 0x3Fu));
        }
    }
    return 0xFFFDu;
}

TTFontFamily TrueTypeFonts::matchCssFamily(const std::string& cssFamilyList) {
    // Parse comma-separated family list in priority order!
    size_t pos = 0;
    while (pos <= cssFamilyList.size()) {
        size_t comma = cssFamilyList.find(',', pos);
        std::string tok = (comma == std::string::npos)
                              ? cssFamilyList.substr(pos)
                              : cssFamilyList.substr(pos, comma - pos);
        // Trim whitespace & quotes and lowercase
        std::string low;
        for (char c : tok) {
            if (c == '\'' || c == '"') continue;
            low.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        }
        while (!low.empty() && std::isspace(static_cast<unsigned char>(low.front()))) low.erase(low.begin());
        while (!low.empty() && std::isspace(static_cast<unsigned char>(low.back()))) low.pop_back();

        if (!low.empty()) {
            if (low == "monospace" || low.find("mono") != std::string::npos ||
                low.find("courier") != std::string::npos || low.find("consolas") != std::string::npos ||
                low.find("menlo") != std::string::npos || low.find("code") != std::string::npos) {
                return TTFontFamily::Mono;
            }
            if (low.find("verdana") != std::string::npos || low.find("geneva") != std::string::npos ||
                low.find("tahoma") != std::string::npos) {
                return TTFontFamily::Verdana;
            }
            if (low.find("georgia") != std::string::npos || low.find("libertine") != std::string::npos) {
                return TTFontFamily::Georgia;
            }
            if (low == "serif" || low.find("times") != std::string::npos ||
                low.find("cambria") != std::string::npos || low.find("garamond") != std::string::npos ||
                low.find("palatino") != std::string::npos) {
                return TTFontFamily::Serif;
            }
            if (low == "sans-serif" || low == "system-ui" || low.find("arial") != std::string::npos ||
                low.find("helvetica") != std::string::npos || low.find("roboto") != std::string::npos ||
                low.find("segoe") != std::string::npos || low.find("inter") != std::string::npos ||
                low.find("noto") != std::string::npos || low.find("dejavu sans") != std::string::npos ||
                low.find("liberation sans") != std::string::npos || low.find("sans") != std::string::npos) {
                return TTFontFamily::Sans;
            }
        }
        if (comma == std::string::npos) break;
        pos = comma + 1;
    }
    return TTFontFamily::Sans;
}

#if defined(MACWEB_REAL_MACOS)

TrueTypeFonts& TrueTypeFonts::instance() {
    static TrueTypeFonts inst;
    return inst;
}
bool TrueTypeFonts::available() const { return false; }

TTFontMetrics TrueTypeFonts::metrics(const TTFontSpec& spec) {
    int16_t fid = (spec.family == TTFontFamily::Mono) ? FONT_MONACO
                : ((spec.sizePx >= 13.0f || spec.bold) ? FONT_CHICAGO : FONT_GENEVA);
    TTFontMetrics m;
    m.ascent = static_cast<float>(BitmapFonts::fontAscent(fid));
    m.descent = static_cast<float>(BitmapFonts::fontDescent(fid));
    m.height = static_cast<float>(BitmapFonts::lineHeight(fid) + 1);
    m.xHeight = std::max(4.0f, m.ascent - 2.0f);
    m.capHeight = m.ascent - 1.0f;
    return m;
}

float TrueTypeFonts::measureText(const TTFontSpec& spec, const char* utf8, size_t len) {
    if (!utf8 || len == 0) return 0.0f;
    int16_t fid = (spec.family == TTFontFamily::Mono) ? FONT_MONACO
                : ((spec.sizePx >= 13.0f || spec.bold) ? FONT_CHICAGO : FONT_GENEVA);
    uint8_t st = (spec.bold && fid != FONT_CHICAGO) ? STYLE_BOLD : STYLE_PLAIN;
    return static_cast<float>(BitmapFonts::stringWidth(fid, std::string(utf8, len), st));
}

float TrueTypeFonts::measureText(const TTFontSpec& spec, const std::string& utf8) {
    return measureText(spec, utf8.data(), utf8.size());
}

void TrueTypeFonts::drawText(QuickDraw& qd, const TTFontSpec& spec, const char* utf8, size_t len,
                             float localX, float localBaselineY, RGBColor color, uint8_t) {
    if (!utf8 || len == 0) return;
    int16_t fid = (spec.family == TTFontFamily::Mono) ? FONT_MONACO
                : ((spec.sizePx >= 13.0f || spec.bold) ? FONT_CHICAGO : FONT_GENEVA);
    GrafState saved = qd.state();
    qd.state().txFont = fid;
    qd.state().txFace = (spec.bold && fid != FONT_CHICAGO) ? STYLE_BOLD : STYLE_PLAIN;
    if (spec.italic) qd.state().txFace |= STYLE_ITALIC;
    qd.state().txMode = srcOr;
    if (qd.colorMode()) qd.setForeColor(color);
    else qd.setForeColor({0, 0, 0});
    qd.drawStringAt(static_cast<int16_t>(std::lround(localX)),
                    static_cast<int16_t>(std::lround(localBaselineY)),
                    std::string(utf8, len));
    qd.state() = saved;
}

#else // Desktop Linux / Windows / m68k-linux / ppc-linux with stb_truetype!

namespace {

struct LoadedFace {
    std::vector<uint8_t> data;
    stbtt_fontinfo info{};
    int ascent = 0;
    int descent = 0;
    int lineGap = 0;
    bool loaded = false;

    bool loadFromFile(const char* path) {
        FILE* f = std::fopen(path, "rb");
        if (!f) return false;
        std::fseek(f, 0, SEEK_END);
        long sz = std::ftell(f);
        if (sz <= 128 || sz > 32 * 1024 * 1024) {
            std::fclose(f);
            return false;
        }
        std::fseek(f, 0, SEEK_SET);
        data.resize(static_cast<size_t>(sz));
        size_t rd = std::fread(data.data(), 1, data.size(), f);
        std::fclose(f);
        if (rd != data.size()) {
            data.clear();
            return false;
        }
        int offset = stbtt_GetFontOffsetForIndex(data.data(), 0);
        if (offset < 0 || !stbtt_InitFont(&info, data.data(), offset)) {
            data.clear();
            return false;
        }
        stbtt_GetFontVMetrics(&info, &ascent, &descent, &lineGap);
        loaded = true;
        return true;
    }
};

struct CachedGlyph {
    int width = 0;
    int height = 0;
    int xoff = 0;
    int yoff = 0;
    float advance = 0.0f;
    std::vector<uint8_t> alpha;
};

struct GlyphKey {
    uint8_t faceSlot;
    uint16_t sizeQ2; // sizePx * 4 (quarter-pixel precision)
    uint32_t codepoint;
    bool operator==(const GlyphKey& o) const {
        return faceSlot == o.faceSlot && sizeQ2 == o.sizeQ2 && codepoint == o.codepoint;
    }
};

struct GlyphKeyHash {
    size_t operator()(const GlyphKey& k) const {
        uint64_t h = (static_cast<uint64_t>(k.faceSlot) << 48) ^
                     (static_cast<uint64_t>(k.sizeQ2) << 32) ^
                     static_cast<uint64_t>(k.codepoint);
        h ^= h >> 33;
        h *= 0xff51afd7ed558ccdULL;
        h ^= h >> 33;
        return static_cast<size_t>(h);
    }
};

// 5 families * 4 style variants (R, B, I, BI) + 2 Unicode fallback faces
static constexpr int kNumFamilies = 5;
static constexpr int kNumVariants = 4;
static constexpr int kFallbackSlot0 = kNumFamilies * kNumVariants;     // DejaVu Sans
static constexpr int kFallbackSlot1 = kNumFamilies * kNumVariants + 1; // Symbola / DejaVu Serif
static constexpr int kTotalSlots    = kNumFamilies * kNumVariants + 2;

struct TrueTypeState {
    std::array<LoadedFace, kTotalSlots> faces;
    std::unordered_map<GlyphKey, CachedGlyph, GlyphKeyHash> cache;
    std::array<uint8_t, 256> gammaLut{};
    bool anyLoaded = false;

    static int slotFor(TTFontFamily fam, bool bold, bool italic) {
        return static_cast<int>(fam) * kNumVariants + (bold ? 1 : 0) + (italic ? 2 : 0);
    }

    bool tryLoadSlot(int slot, std::initializer_list<const char*> paths) {
        for (const char* p : paths) {
            if (faces[slot].loadFromFile(p)) {
                anyLoaded = true;
                return true;
            }
        }
        return false;
    }

    TrueTypeState() {
        // Gentle gamma curve (0.86) gives Chromium-like crisp dark glyph stems on light backgrounds
        for (int i = 0; i < 256; ++i) {
            double norm = static_cast<double>(i) / 255.0;
            double g = std::pow(norm, 0.86);
            gammaLut[i] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(g * 255.0)), 0, 255));
        }

        // Sans (Arial / Liberation Sans / DejaVu Sans)
        tryLoadSlot(slotFor(TTFontFamily::Sans, false, false), {
            "/usr/share/fonts/truetype/msttcorefonts/Arial.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
            "/usr/share/fonts/truetype/roboto/unhinted/RobotoTTF/Roboto-Regular.ttf",
            "C:/Windows/Fonts/arial.ttf"
        });
        tryLoadSlot(slotFor(TTFontFamily::Sans, true, false), {
            "/usr/share/fonts/truetype/msttcorefonts/Arial_Bold.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
            "C:/Windows/Fonts/arialbd.ttf"
        });
        tryLoadSlot(slotFor(TTFontFamily::Sans, false, true), {
            "/usr/share/fonts/truetype/msttcorefonts/Arial_Italic.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationSans-Italic.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSans-Oblique.ttf",
            "C:/Windows/Fonts/ariali.ttf"
        });
        tryLoadSlot(slotFor(TTFontFamily::Sans, true, true), {
            "/usr/share/fonts/truetype/msttcorefonts/Arial_Bold_Italic.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationSans-BoldItalic.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSans-BoldOblique.ttf",
            "C:/Windows/Fonts/arialbi.ttf"
        });

        // Verdana (exact match for Hacker News & classic UI)
        tryLoadSlot(slotFor(TTFontFamily::Verdana, false, false), {
            "/usr/share/fonts/truetype/msttcorefonts/Verdana.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
            "C:/Windows/Fonts/verdana.ttf"
        });
        tryLoadSlot(slotFor(TTFontFamily::Verdana, true, false), {
            "/usr/share/fonts/truetype/msttcorefonts/Verdana_Bold.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
            "C:/Windows/Fonts/verdanab.ttf"
        });
        tryLoadSlot(slotFor(TTFontFamily::Verdana, false, true), {
            "/usr/share/fonts/truetype/msttcorefonts/Verdana_Italic.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSans-Oblique.ttf",
            "C:/Windows/Fonts/verdanai.ttf"
        });
        tryLoadSlot(slotFor(TTFontFamily::Verdana, true, true), {
            "/usr/share/fonts/truetype/msttcorefonts/Verdana_Bold_Italic.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSans-BoldOblique.ttf",
            "C:/Windows/Fonts/verdanaz.ttf"
        });

        // Serif (Times New Roman / Liberation Serif / DejaVu Serif)
        tryLoadSlot(slotFor(TTFontFamily::Serif, false, false), {
            "/usr/share/fonts/truetype/msttcorefonts/Times_New_Roman.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationSerif-Regular.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSerif.ttf",
            "C:/Windows/Fonts/times.ttf"
        });
        tryLoadSlot(slotFor(TTFontFamily::Serif, true, false), {
            "/usr/share/fonts/truetype/msttcorefonts/Times_New_Roman_Bold.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationSerif-Bold.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSerif-Bold.ttf",
            "C:/Windows/Fonts/timesbd.ttf"
        });
        tryLoadSlot(slotFor(TTFontFamily::Serif, false, true), {
            "/usr/share/fonts/truetype/msttcorefonts/Times_New_Roman_Italic.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationSerif-Italic.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSerif-Italic.ttf",
            "C:/Windows/Fonts/timesi.ttf"
        });
        tryLoadSlot(slotFor(TTFontFamily::Serif, true, true), {
            "/usr/share/fonts/truetype/msttcorefonts/Times_New_Roman_Bold_Italic.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationSerif-BoldItalic.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSerif-BoldItalic.ttf",
            "C:/Windows/Fonts/timesbi.ttf"
        });

        // Georgia (Wikipedia Vector 2022 headings & editorial serif)
        tryLoadSlot(slotFor(TTFontFamily::Georgia, false, false), {
            "/usr/share/fonts/truetype/msttcorefonts/Georgia.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationSerif-Regular.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSerif.ttf",
            "C:/Windows/Fonts/georgia.ttf"
        });
        tryLoadSlot(slotFor(TTFontFamily::Georgia, true, false), {
            "/usr/share/fonts/truetype/msttcorefonts/Georgia_Bold.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationSerif-Bold.ttf",
            "C:/Windows/Fonts/georgiab.ttf"
        });
        tryLoadSlot(slotFor(TTFontFamily::Georgia, false, true), {
            "/usr/share/fonts/truetype/msttcorefonts/Georgia_Italic.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationSerif-Italic.ttf",
            "C:/Windows/Fonts/georgiai.ttf"
        });
        tryLoadSlot(slotFor(TTFontFamily::Georgia, true, true), {
            "/usr/share/fonts/truetype/msttcorefonts/Georgia_Bold_Italic.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationSerif-BoldItalic.ttf",
            "C:/Windows/Fonts/georgiaz.ttf"
        });

        // Monospace (Liberation Mono / DejaVu Sans Mono / Courier New)
        tryLoadSlot(slotFor(TTFontFamily::Mono, false, false), {
            "/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
            "/usr/share/fonts/truetype/msttcorefonts/Courier_New.ttf",
            "C:/Windows/Fonts/cour.ttf"
        });
        tryLoadSlot(slotFor(TTFontFamily::Mono, true, false), {
            "/usr/share/fonts/truetype/liberation/LiberationMono-Bold.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf",
            "/usr/share/fonts/truetype/msttcorefonts/Courier_New_Bold.ttf",
            "C:/Windows/Fonts/courbd.ttf"
        });
        tryLoadSlot(slotFor(TTFontFamily::Mono, false, true), {
            "/usr/share/fonts/truetype/liberation/LiberationMono-Italic.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Oblique.ttf",
            "/usr/share/fonts/truetype/msttcorefonts/Courier_New_Italic.ttf",
            "C:/Windows/Fonts/couri.ttf"
        });
        tryLoadSlot(slotFor(TTFontFamily::Mono, true, true), {
            "/usr/share/fonts/truetype/liberation/LiberationMono-BoldItalic.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSansMono-BoldOblique.ttf",
            "/usr/share/fonts/truetype/msttcorefonts/Courier_New_Bold_Italic.ttf",
            "C:/Windows/Fonts/courbi.ttf"
        });

        // Broad Unicode fallback faces (DejaVu Sans + Symbola for arrows, math, triangles, punctuation)
        tryLoadSlot(kFallbackSlot0, {
            "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf"
        });
        tryLoadSlot(kFallbackSlot1, {
            "/usr/share/fonts/truetype/ancient-scripts/Symbola_hint.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSerif.ttf"
        });
    }

    int resolvePrimarySlot(const TTFontSpec& spec) const {
        int s = slotFor(spec.family, spec.bold, spec.italic);
        if (faces[s].loaded) return s;
        s = slotFor(spec.family, spec.bold, false);
        if (faces[s].loaded) return s;
        s = slotFor(spec.family, false, false);
        if (faces[s].loaded) return s;
        s = slotFor(TTFontFamily::Sans, spec.bold, spec.italic);
        if (faces[s].loaded) return s;
        s = slotFor(TTFontFamily::Sans, false, false);
        if (faces[s].loaded) return s;
        for (int i = 0; i < kTotalSlots; ++i) {
            if (faces[i].loaded) return i;
        }
        return -1;
    }

    int resolveFaceForCodepoint(int primarySlot, uint32_t cp, int& outGlyphIdx) const {
        if (primarySlot >= 0 && faces[primarySlot].loaded) {
            int g = stbtt_FindGlyphIndex(&faces[primarySlot].info, static_cast<int>(cp));
            if (g != 0) {
                outGlyphIdx = g;
                return primarySlot;
            }
        }
        if (faces[kFallbackSlot0].loaded) {
            int g = stbtt_FindGlyphIndex(&faces[kFallbackSlot0].info, static_cast<int>(cp));
            if (g != 0) {
                outGlyphIdx = g;
                return kFallbackSlot0;
            }
        }
        if (faces[kFallbackSlot1].loaded) {
            int g = stbtt_FindGlyphIndex(&faces[kFallbackSlot1].info, static_cast<int>(cp));
            if (g != 0) {
                outGlyphIdx = g;
                return kFallbackSlot1;
            }
        }
        outGlyphIdx = 0;
        return primarySlot;
    }

    const CachedGlyph& getGlyph(int faceSlot, int glyphIdx, float sizePx, uint32_t cp) {
        float clampedSz = std::clamp(sizePx, 6.0f, 144.0f);
        uint16_t sizeQ2 = static_cast<uint16_t>(std::lround(clampedSz * 4.0f));
        GlyphKey key{static_cast<uint8_t>(faceSlot), sizeQ2, cp};
        auto it = cache.find(key);
        if (it != cache.end()) return it->second;

        if (cache.size() > 16384) cache.clear();

        CachedGlyph cg;
        const LoadedFace& face = faces[faceSlot];
        // Use MappingForEmToPixels so CSS font-size (16px) matches Chromium's exact em-square height!
        float scale = stbtt_ScaleForMappingEmToPixels(&face.info, clampedSz);
        int adv = 0, lsb = 0;
        stbtt_GetGlyphHMetrics(&face.info, glyphIdx, &adv, &lsb);
        cg.advance = static_cast<float>(adv) * scale;

        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        stbtt_GetGlyphBitmapBox(&face.info, glyphIdx, scale, scale, &x0, &y0, &x1, &y1);
        int w = x1 - x0;
        int h = y1 - y0;
        if (w > 0 && h > 0 && w <= 256 && h <= 256) {
            cg.width = w;
            cg.height = h;
            cg.xoff = x0;
            cg.yoff = y0;
            cg.alpha.resize(static_cast<size_t>(w * h));
            stbtt_MakeGlyphBitmap(&face.info, cg.alpha.data(), w, h, w, scale, scale, glyphIdx);
        }

        auto res = cache.emplace(key, std::move(cg));
        return res.first->second;
    }
};

static TrueTypeState& ttState() {
    static TrueTypeState st;
    return st;
}

} // namespace

TrueTypeFonts& TrueTypeFonts::instance() {
    static TrueTypeFonts inst;
    return inst;
}

bool TrueTypeFonts::available() const {
    return ttState().anyLoaded;
}

TTFontMetrics TrueTypeFonts::metrics(const TTFontSpec& spec) {
    auto& st = ttState();
    int slot = st.resolvePrimarySlot(spec);
    if (slot < 0) {
        int16_t fid = (spec.family == TTFontFamily::Mono) ? FONT_MONACO
                    : ((spec.sizePx >= 13.0f || spec.bold) ? FONT_CHICAGO : FONT_GENEVA);
        TTFontMetrics m;
        m.ascent = static_cast<float>(BitmapFonts::fontAscent(fid));
        m.descent = static_cast<float>(BitmapFonts::fontDescent(fid));
        m.height = static_cast<float>(BitmapFonts::lineHeight(fid) + 1);
        m.xHeight = std::max(4.0f, m.ascent - 2.0f);
        m.capHeight = m.ascent - 1.0f;
        return m;
    }
    const LoadedFace& face = st.faces[slot];
    float sz = std::clamp(spec.sizePx, 6.0f, 144.0f);
    float scale = stbtt_ScaleForMappingEmToPixels(&face.info, sz);
    TTFontMetrics m;
    m.ascent = std::ceil(static_cast<float>(face.ascent) * scale);
    m.descent = std::ceil(static_cast<float>(-face.descent) * scale);
    float gap = static_cast<float>(face.lineGap) * scale;
    m.height = std::max(m.ascent + m.descent + gap, std::ceil(sz * 1.15f));

    // Measure actual 'x' and 'H' bounding boxes for accurate CSS ex / vertical-align metrics!
    int gx = stbtt_FindGlyphIndex(&face.info, 'x');
    if (gx != 0) {
        int bx0, by0, bx1, by1;
        stbtt_GetGlyphBox(&face.info, gx, &bx0, &by0, &bx1, &by1);
        m.xHeight = std::max(3.0f, static_cast<float>(by1) * scale);
    } else {
        m.xHeight = sz * 0.52f;
    }
    int gH = stbtt_FindGlyphIndex(&face.info, 'H');
    if (gH != 0) {
        int bx0, by0, bx1, by1;
        stbtt_GetGlyphBox(&face.info, gH, &bx0, &by0, &bx1, &by1);
        m.capHeight = std::max(4.0f, static_cast<float>(by1) * scale);
    } else {
        m.capHeight = m.ascent * 0.8f;
    }
    m.underlinePos = std::max(1.0f, m.descent * 0.45f);
    m.underlineThickness = std::max(1.0f, sz / 14.0f);
    return m;
}

float TrueTypeFonts::measureText(const TTFontSpec& spec, const char* utf8, size_t len) {
    if (!utf8 || len == 0) return 0.0f;
    auto& st = ttState();
    int primary = st.resolvePrimarySlot(spec);
    if (primary < 0) {
        int16_t fid = (spec.family == TTFontFamily::Mono) ? FONT_MONACO
                    : ((spec.sizePx >= 13.0f || spec.bold) ? FONT_CHICAGO : FONT_GENEVA);
        uint8_t style = (spec.bold && fid != FONT_CHICAGO) ? STYLE_BOLD : STYLE_PLAIN;
        return static_cast<float>(BitmapFonts::stringWidth(fid, std::string(utf8, len), style));
    }
    float sz = std::clamp(spec.sizePx, 6.0f, 144.0f);
    float primaryScale = stbtt_ScaleForMappingEmToPixels(&st.faces[primary].info, sz);
    float total = 0.0f;
    int prevGlyph = 0;
    int prevSlot = -1;
    size_t i = 0;
    while (i < len) {
        uint32_t cp = nextUtf8(utf8, len, i);
        if (cp == 0 || cp == '\r' || cp == '\n') continue;
        if (cp == 0x00A0u) cp = ' '; // Non-breaking space
        if (cp == 0x200Bu || cp == 0xFEFFu) continue; // Zero-width space / BOM
        int gidx = 0;
        int slot = st.resolveFaceForCodepoint(primary, cp, gidx);
        if (slot < 0) continue;
        if (prevGlyph != 0 && prevSlot == slot) {
            float sc = (slot == primary)
                           ? primaryScale
                           : stbtt_ScaleForMappingEmToPixels(&st.faces[slot].info, sz);
            total += static_cast<float>(stbtt_GetGlyphKernAdvance(&st.faces[slot].info, prevGlyph, gidx)) * sc;
        }
        const CachedGlyph& cg = st.getGlyph(slot, gidx, sz, cp);
        total += cg.advance;
        prevGlyph = gidx;
        prevSlot = slot;
    }
    return total;
}

float TrueTypeFonts::measureText(const TTFontSpec& spec, const std::string& utf8) {
    return measureText(spec, utf8.data(), utf8.size());
}

void TrueTypeFonts::drawText(QuickDraw& qd, const TTFontSpec& spec, const char* utf8, size_t len,
                             float localX, float localBaselineY, RGBColor color, uint8_t alpha) {
    if (!utf8 || len == 0 || alpha == 0) return;
    auto& st = ttState();
    int primary = st.resolvePrimarySlot(spec);
    if (primary < 0) {
        int16_t fid = (spec.family == TTFontFamily::Mono) ? FONT_MONACO
                    : ((spec.sizePx >= 13.0f || spec.bold) ? FONT_CHICAGO : FONT_GENEVA);
        GrafState saved = qd.state();
        qd.state().txFont = fid;
        qd.state().txFace = (spec.bold && fid != FONT_CHICAGO) ? STYLE_BOLD : STYLE_PLAIN;
        if (spec.italic) qd.state().txFace |= STYLE_ITALIC;
        qd.state().txMode = srcOr;
        if (qd.colorMode()) qd.setForeColor(color);
        else qd.setForeColor({0, 0, 0});
        qd.drawStringAt(static_cast<int16_t>(std::lround(localX)),
                        static_cast<int16_t>(std::lround(localBaselineY)),
                        std::string(utf8, len));
        qd.state() = saved;
        return;
    }

    const GrafState& qst = qd.state();
    const int sw = qd.screenWidth();
    const int sh = qd.screenHeight();
    const int clipL = std::max<int>(0, qst.clipRect.left);
    const int clipT = std::max<int>(0, qst.clipRect.top);
    const int clipR = std::min<int>(sw, qst.clipRect.right);
    const int clipB = std::min<int>(sh, qst.clipRect.bottom);
    if (clipL >= clipR || clipT >= clipB) return;

    const bool colorMode = qd.colorMode();
    const uint8_t* cfb = qd.colorFramebuffer();
    float sz = std::clamp(spec.sizePx, 6.0f, 144.0f);
    float primaryScale = stbtt_ScaleForMappingEmToPixels(&st.faces[primary].info, sz);

    float penX = localX + static_cast<float>(qst.origin.h);
    int baseY = static_cast<int>(std::lround(localBaselineY)) + qst.origin.v;

    // Quick vertical reject before decoding glyphs
    int approxTop = baseY - static_cast<int>(std::ceil(sz * 1.4f));
    int approxBot = baseY + static_cast<int>(std::ceil(sz * 0.6f));
    if (approxBot < clipT || approxTop >= clipB) return;

    int prevGlyph = 0;
    int prevSlot = -1;
    size_t i = 0;
    while (i < len) {
        uint32_t cp = nextUtf8(utf8, len, i);
        if (cp == 0 || cp == '\r' || cp == '\n') continue;
        if (cp == 0x00A0u) cp = ' ';
        if (cp == 0x200Bu || cp == 0xFEFFu) continue;

        int gidx = 0;
        int slot = st.resolveFaceForCodepoint(primary, cp, gidx);
        if (slot < 0) continue;

        if (prevGlyph != 0 && prevSlot == slot) {
            float sc = (slot == primary)
                           ? primaryScale
                           : stbtt_ScaleForMappingEmToPixels(&st.faces[slot].info, sz);
            penX += static_cast<float>(stbtt_GetGlyphKernAdvance(&st.faces[slot].info, prevGlyph, gidx)) * sc;
        }

        const CachedGlyph& cg = st.getGlyph(slot, gidx, sz, cp);
        int gx0 = static_cast<int>(std::lround(penX)) + cg.xoff;
        int gy0 = baseY + cg.yoff;

        if (cg.width > 0 && cg.height > 0 && !cg.alpha.empty()) {
            int xStart = std::max(0, clipL - gx0);
            int yStart = std::max(0, clipT - gy0);
            int xEnd = std::min(cg.width, clipR - gx0);
            int yEnd = std::min(cg.height, clipB - gy0);

            if (xStart < xEnd && yStart < yEnd) {
                for (int row = yStart; row < yEnd; ++row) {
                    int dy = gy0 + row;
                    const uint8_t* aRow = cg.alpha.data() + row * cg.width;
                    for (int col = xStart; col < xEnd; ++col) {
                        uint8_t rawA = aRow[col];
                        if (rawA == 0) continue;
                        uint8_t cov = st.gammaLut[rawA];
                        uint16_t effA = (alpha == 255) ? cov : static_cast<uint16_t>((cov * alpha + 127) / 255);
                        if (effA == 0) continue;

                        int dx = gx0 + col;
                        if (colorMode) {
                            if (effA >= 253) {
                                qd.setPixelRGBGlobal(dx, dy, color);
                            } else {
                                size_t off = static_cast<size_t>((dy * sw + dx) * 3);
                                uint16_t inv = static_cast<uint16_t>(255 - effA);
                                RGBColor blended{
                                    static_cast<uint8_t>((color.r * effA + cfb[off + 0] * inv + 127) / 255),
                                    static_cast<uint8_t>((color.g * effA + cfb[off + 1] * inv + 127) / 255),
                                    static_cast<uint8_t>((color.b * effA + cfb[off + 2] * inv + 127) / 255)
                                };
                                qd.setPixelRGBGlobal(dx, dy, blended);
                            }
                        } else {
                            if (effA >= 96) {
                                qd.setPixelGlobal(dx, dy, true);
                            }
                        }
                    }
                }
            }
        }

        penX += cg.advance;
        prevGlyph = gidx;
        prevSlot = slot;
        if (penX > static_cast<float>(clipR) + 16.0f) break;
    }
}

#endif

} // namespace mac
