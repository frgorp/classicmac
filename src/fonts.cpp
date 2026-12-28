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

        // =================================================================
        // Complete Authentic MacRoman Extended Glyphs (0x80..0xFF)
        // Ensures Classic Mac titles/menus/dialogs render accurately:
        //   0x8E 'é' ("Shufflepuck Café"), 0xAA '™' ("Wolfenstein 3D™"),
        //   0xA9 '©', 0xA8 '®', 0xA5 '•', 0xC9 '…', 0xD1 '—', 0xA1 '°',
        //   0xC3 '√', 0xB2/0xB3/0xAD '≤/≥/≠', 0xF0 '', plus full accents!
        // =================================================================
        auto setAll3 = [&](uint8_t code,
                           uint8_t chiW, const char* const* chiArt, int chiRows,
                           uint8_t genW, const char* const* genArt, int genRows) {
            chicago[code] = bakeGlyph(code, chiW, 12, 9, chiArt, chiRows);
            geneva[code]  = bakeGlyph(code, genW, 9, 7, genArt, genRows);
            GlyphBitmap mg = bakeGlyph(code, std::max<uint8_t>(6, genW), 10, 8, genArt, genRows);
            // Shift Monaco 1px down so baseline aligns with ascent=8
            for (int r = 9; r >= 1; --r) mg.rows[r] = mg.rows[r - 1];
            mg.rows[0] = 0;
            monaco[code] = mg;
        };

        // Helper to compose accented MacRoman Latin glyphs cleanly from each font's base glyph!
        enum class Diacritic { Acute, Grave, Circumflex, Diaeresis, Tilde, Ring, Cedilla };
        auto makeAccented = [&](uint8_t code, uint8_t baseChar, Diacritic dia) {
            auto composeFor = [&](std::array<GlyphBitmap, 256>& arr, bool isChicago) {
                GlyphBitmap g = arr[baseChar];
                bool isLower = (baseChar >= 'a' && baseChar <= 'z');
                bool isDotlessI = (baseChar == 'i');

                // Find active horizontal span of the base glyph so accents center nicely
                uint16_t mask = 0;
                for (int r = 0; r < g.height; ++r) mask |= g.rows[r];
                int minX = 15, maxX = 0;
                for (int x = 0; x < 16; ++x) {
                    if (mask & (0x8000u >> x)) {
                        if (x < minX) minX = x;
                        if (x > maxX) maxX = x;
                    }
                }
                if (minX > maxX) { minX = 1; maxX = std::max(1, static_cast<int>(g.width) - 2); }
                int cx = (minX + maxX) / 2;

                auto setPx = [&](int x, int y) {
                    if (x >= 0 && x < 16 && y >= 0 && y < 14) {
                        g.rows[y] |= static_cast<uint16_t>(0x8000u >> x);
                    }
                };

                if (dia == Diacritic::Cedilla) {
                    int baseY = isChicago ? 10 : (g.ascent + 1);
                    setPx(cx, baseY - 1);
                    setPx(cx, baseY);
                    setPx(cx - 1, baseY);
                    if (isChicago) { setPx(cx + 1, baseY - 1); setPx(cx, baseY + 1); setPx(cx - 1, baseY + 1); }
                    arr[code] = g;
                    return;
                }

                // Clear the dot on 'i' so accents sit cleanly over the stem
                if (isDotlessI) {
                    if (isChicago) { g.rows[1] = 0; g.rows[2] = 0; g.rows[3] = 0; }
                    else { g.rows[0] = 0; g.rows[1] = 0; }
                }

                // For tall uppercase letters, nudge rows down 1px if top row is occupied
                int topRow = 0;
                if (isChicago) {
                    if (!isLower) {
                        if (g.rows[0] != 0 || g.rows[1] != 0) {
                            // Keep baseline fixed by compacting upper accent into rows 0..1
                            topRow = 0;
                            if (g.rows[1] != 0 && g.rows[2] != 0) {
                                g.rows[1] = 0;
                            }
                        }
                    } else {
                        topRow = isDotlessI ? 1 : 2;
                    }
                } else {
                    if (!isLower) {
                        if (g.rows[1] != 0) {
                            // Shift cap down 1px into unused descender row so accent fits cleanly on row 0
                            for (int r = 8; r >= 2; --r) g.rows[r] = g.rows[r - 1];
                            g.rows[1] = 0;
                        }
                        topRow = 0;
                    } else {
                        topRow = 0;
                    }
                }

                switch (dia) {
                    case Diacritic::Acute:
                        setPx(cx + 1, topRow);
                        if (isChicago) setPx(cx + 2, topRow);
                        setPx(cx, topRow + 1);
                        if (isChicago) setPx(cx + 1, topRow + 1);
                        break;
                    case Diacritic::Grave:
                        setPx(cx - 1, topRow);
                        if (isChicago) setPx(cx, topRow);
                        setPx(cx, topRow + 1);
                        if (isChicago) setPx(cx + 1, topRow + 1);
                        break;
                    case Diacritic::Circumflex:
                        setPx(cx, topRow);
                        setPx(cx - 1, topRow + 1);
                        setPx(cx + 1, topRow + 1);
                        if (isChicago) { setPx(cx + 1, topRow); setPx(cx + 2, topRow + 1); }
                        break;
                    case Diacritic::Diaeresis:
                        setPx(cx - 1, topRow + (isChicago && isLower ? 1 : 0));
                        setPx(cx + 1, topRow + (isChicago && isLower ? 1 : 0));
                        if (isChicago) {
                            setPx(cx + 2, topRow + (isLower ? 1 : 0));
                            if (cx >= 2) setPx(cx - 2, topRow + (isLower ? 1 : 0));
                        }
                        break;
                    case Diacritic::Tilde:
                        setPx(cx - 1, topRow + 1);
                        setPx(cx, topRow);
                        setPx(cx + 1, topRow + 1);
                        setPx(cx + 2, topRow);
                        break;
                    case Diacritic::Ring:
                        setPx(cx, topRow);
                        setPx(cx - 1, topRow + 1);
                        setPx(cx + 1, topRow + 1);
                        if (isChicago) setPx(cx, topRow + 2);
                        break;
                    case Diacritic::Cedilla:
                        break;
                }
                arr[code] = g;
            };
            composeFor(chicago, true);
            composeFor(geneva, false);
            composeFor(monaco, false);
        };

        // Standard MacRoman accented Latin letters (0x80..0x9F, 0xCB..0xCD, 0xD8..0xD9, 0xE5..0xF4)
        makeAccented(0x80, 'A', Diacritic::Diaeresis);  // Ä
        makeAccented(0x81, 'A', Diacritic::Ring);       // Å
        makeAccented(0x82, 'C', Diacritic::Cedilla);    // Ç
        makeAccented(0x83, 'E', Diacritic::Acute);      // É
        makeAccented(0x84, 'N', Diacritic::Tilde);      // Ñ
        makeAccented(0x85, 'O', Diacritic::Diaeresis);  // Ö
        makeAccented(0x86, 'U', Diacritic::Diaeresis);  // Ü
        makeAccented(0x87, 'a', Diacritic::Acute);      // á
        makeAccented(0x88, 'a', Diacritic::Grave);      // à
        makeAccented(0x89, 'a', Diacritic::Circumflex); // â
        makeAccented(0x8A, 'a', Diacritic::Diaeresis);  // ä
        makeAccented(0x8B, 'a', Diacritic::Tilde);      // ã
        makeAccented(0x8C, 'a', Diacritic::Ring);       // å
        makeAccented(0x8D, 'c', Diacritic::Cedilla);    // ç
        makeAccented(0x8E, 'e', Diacritic::Acute);      // é ("Shufflepuck Café")
        makeAccented(0x8F, 'e', Diacritic::Grave);      // è
        makeAccented(0x90, 'e', Diacritic::Circumflex); // ê
        makeAccented(0x91, 'e', Diacritic::Diaeresis);  // ë
        makeAccented(0x92, 'i', Diacritic::Acute);      // í
        makeAccented(0x93, 'i', Diacritic::Grave);      // ì
        makeAccented(0x94, 'i', Diacritic::Circumflex); // î
        makeAccented(0x95, 'i', Diacritic::Diaeresis);  // ï
        makeAccented(0x96, 'n', Diacritic::Tilde);      // ñ
        makeAccented(0x97, 'o', Diacritic::Acute);      // ó
        makeAccented(0x98, 'o', Diacritic::Grave);      // ò
        makeAccented(0x99, 'o', Diacritic::Circumflex); // ô
        makeAccented(0x9A, 'o', Diacritic::Diaeresis);  // ö
        makeAccented(0x9B, 'o', Diacritic::Tilde);      // õ
        makeAccented(0x9C, 'u', Diacritic::Acute);      // ú
        makeAccented(0x9D, 'u', Diacritic::Grave);      // ù
        makeAccented(0x9E, 'u', Diacritic::Circumflex); // û
        makeAccented(0x9F, 'u', Diacritic::Diaeresis);  // ü
        makeAccented(0xCB, 'A', Diacritic::Grave);      // À
        makeAccented(0xCC, 'A', Diacritic::Tilde);      // Ã
        makeAccented(0xCD, 'O', Diacritic::Tilde);      // Õ
        makeAccented(0xD8, 'y', Diacritic::Diaeresis);  // ÿ
        makeAccented(0xD9, 'Y', Diacritic::Diaeresis);  // Ÿ
        makeAccented(0xE5, 'A', Diacritic::Circumflex); // Â
        makeAccented(0xE6, 'E', Diacritic::Circumflex); // Ê
        makeAccented(0xE7, 'A', Diacritic::Acute);      // Á
        makeAccented(0xE8, 'E', Diacritic::Diaeresis);  // Ë
        makeAccented(0xE9, 'E', Diacritic::Grave);      // È
        makeAccented(0xEA, 'I', Diacritic::Acute);      // Í
        makeAccented(0xEB, 'I', Diacritic::Circumflex); // Î
        makeAccented(0xEC, 'I', Diacritic::Diaeresis);  // Ï
        makeAccented(0xED, 'I', Diacritic::Grave);      // Ì
        makeAccented(0xEE, 'O', Diacritic::Acute);      // Ó
        makeAccented(0xEF, 'O', Diacritic::Circumflex); // Ô
        makeAccented(0xF1, 'O', Diacritic::Grave);      // Ò
        makeAccented(0xF2, 'U', Diacritic::Acute);      // Ú
        makeAccented(0xF3, 'U', Diacritic::Circumflex); // Û
        makeAccented(0xF4, 'U', Diacritic::Grave);      // Ù

        // 0xAA: ™ Trademark ("Wolfenstein 3D™")
        {
            const char* chi[12] = {
                "..........","###.#...#.",".#..##.##.",".#..#.#.#.",
                ".#..#...#.","..........","..........","..........",
                "..........","..........","..........",".........."
            };
            const char* gen[9] = {
                ".........","###.#...#",".#..##.##",".#..#.#.#",
                ".#..#...#",".........",".........",".........","........."
            };
            setAll3(0xAA, 10, chi, 12, 10, gen, 9);
        }
        // 0xA9: © Copyright
        {
            const char* chi[12] = {
                "..........","..######..",".#......#.","#..####..#",
                "#.#....#.#","#.#......#","#.#....#.#","#..####..#",
                ".#......#.","..######..","..........",".........."
            };
            const char* gen[9] = {
                "........",".#####..","#.....#.","#..##.#.",
                "#.#...#.","#..##.#.","#.....#.",".#####..","........"
            };
            setAll3(0xA9, 11, chi, 12, 8, gen, 9);
        }
        // 0xA8: ® Registered Trademark
        {
            const char* chi[12] = {
                "..........","..######..",".#......#.","#..####..#",
                "#..#...#.#","#..####..#","#..#..#..#","#..#...#.#",
                ".#......#.","..######..","..........",".........."
            };
            const char* gen[9] = {
                "........",".#####..","#.....#.","#.###.#.",
                "#.##..#.","#.#.#.#.","#.....#.",".#####..","........"
            };
            setAll3(0xA8, 11, chi, 12, 8, gen, 9);
        }
        // 0xA5: • Bullet
        {
            const char* chi[12] = {
                ".......",".......",".......","..###..",
                ".#####.",".#####.",".#####.","..###..",
                ".......",".......",".......","......."
            };
            const char* gen[9] = {
                ".....",".....",".....",".##..","####.",".##..",".....",".....","....."
            };
            setAll3(0xA5, 7, chi, 12, 5, gen, 9);
        }
        // 0xC9: … Ellipsis ("Open…", "Save As…")
        {
            const char* chi[12] = {
                "..........","..........","..........","..........",
                "..........","..........","..........","..........",
                "##..##..##","##..##..##","..........",".........."
            };
            const char* gen[9] = {
                "........","........","........","........",
                "........","........","#..#..#.","#..#..#.","........"
            };
            setAll3(0xC9, 11, chi, 12, 8, gen, 9);
        }
        // 0xD0: – En-dash & 0xD1: — Em-dash
        {
            const char* chiEn[12] = {
                ".......",".......",".......",".......",
                ".......","######.","######.",".......",
                ".......",".......",".......","......."
            };
            const char* genEn[9] = {
                "......","......","......","......","#####.","......","......","......","......"
            };
            setAll3(0xD0, 7, chiEn, 12, 6, genEn, 9);

            const char* chiEm[12] = {
                "...........","...........","...........","...........",
                "...........","##########.","##########.","...........",
                "...........","...........","...........","..........."
            };
            const char* genEm[9] = {
                ".........",".........",".........",".........","########.",".........",".........",".........","........."
            };
            setAll3(0xD1, 11, chiEm, 12, 9, genEm, 9);
        }
        // 0xA1: ° Degree
        {
            const char* chi[12] = {
                "......","..##..",".#..#.",".#..#.","..##..",
                "......","......","......","......","......","......","......"
            };
            const char* gen[9] = {
                ".....",".##..","#..#.",".##..",".....",".....",".....",".....","....."
            };
            setAll3(0xA1, 6, chi, 12, 5, gen, 9);
        }
        // 0xC3: √ Square Root
        {
            const char* chi[12] = {
                ".........",".....####",".....#...","....##...",
                "....#....","###.#....","..###....","...##....",
                "...#.....","...#.....",".........","........."
            };
            const char* gen[9] = {
                ".......","...####","...#...","...#...","##.#...","..##...","..#....","..#....","......."
            };
            setAll3(0xC3, 9, chi, 12, 7, gen, 9);
        }
        // 0xAD: ≠ Not Equal, 0xB2: ≤ Less-or-Equal, 0xB3: ≥ Greater-or-Equal, 0xB1: ± Plus-Minus
        {
            const char* chiNe[12] = {
                "........",".....##.","....##..","########",
                "...##...","..##....","########",".##.....",
                "##......","........","........","........"
            };
            const char* genNe[9] = {
                "......","....#.","...#..","#####.","..#...","#####.",".#....","#.....","......"
            };
            setAll3(0xAD, 9, chiNe, 12, 6, genNe, 9);

            const char* chiLe[12] = {
                "........",".....##.","...###..",".###....",
                "...###..",".....##.","........","########",
                "########","........","........","........"
            };
            const char* genLe[9] = {
                "......","...#..","..#...",".#....","..#...","...#..","#####.","......","......"
            };
            setAll3(0xB2, 9, chiLe, 12, 6, genLe, 9);

            const char* chiGe[12] = {
                "........",".##.....","..###...","....###.",
                "..###...",".##.....","........","########",
                "########","........","........","........"
            };
            const char* genGe[9] = {
                "......",".#....","..#...","...#..","..#...",".#....","#####.","......","......"
            };
            setAll3(0xB3, 9, chiGe, 12, 6, genGe, 9);

            const char* chiPm[12] = {
                "........","...##...","...##...","########",
                "...##...","...##...","........","########",
                "########","........","........","........"
            };
            const char* genPm[9] = {
                "......","..#...","..#...","#####.","..#...","..#...","#####.","......","......"
            };
            setAll3(0xB1, 9, chiPm, 12, 6, genPm, 9);
        }
        // 0xB0: ∞ Infinity, 0xC5: ≈ Approx, 0xD6: ÷ Division, 0xB9: π Pi, 0xB5: µ Micro
        {
            const char* chiInf[12] = {
                "..........","..........","..........",".###..###.",
                "##.####.##","##..##..##","##.####.##",".###..###.",
                "..........","..........","..........",".........."
            };
            const char* genInf[9] = {
                "........","........","........",".##..##.","#..##..#","#..##..#",".##..##.","........","........"
            };
            setAll3(0xB0, 11, chiInf, 12, 9, genInf, 9);

            const char* chiApp[12] = {
                "........","........","........",".##..##.",
                "##.##.##","........",".##..##.","##.##.##",
                "........","........","........","........"
            };
            const char* genApp[9] = {
                "......","......","......",".#..#.","#.##..",".#..#.","#.##..","......","......"
            };
            setAll3(0xC5, 9, chiApp, 12, 6, genApp, 9);

            const char* chiDiv[12] = {
                "........","........","...##...","...##...",
                "........","########","........","...##...",
                "...##...","........","........","........"
            };
            const char* genDiv[9] = {
                "......","......","..#...","......","#####.","......","..#...","......","......"
            };
            setAll3(0xD6, 9, chiDiv, 12, 6, genDiv, 9);

            const char* chiPi[12] = {
                "........","........","........","########",
                ".##..##.",".##..##.",".##..##.",".##..##.",
                ".##..##.",".##...##","........","........"
            };
            const char* genPi[9] = {
                "......","......","......","#####.",".#.#..",".#.#..",".#.#..",".#..#.","......"
            };
            setAll3(0xB9, 9, chiPi, 12, 6, genPi, 9);

            const char* chiMu[12] = {
                "........","........","........","##...##.",
                "##...##.","##...##.","##...##.","##..###.",
                "#####.##","##......","##......","........"
            };
            const char* genMu[9] = {
                "......","......","......","#..#..","#..#..","#..#..","####..","#.....","#....."
            };
            setAll3(0xB5, 9, chiMu, 12, 6, genMu, 9);
        }
        // Currency & Legal: 0xA2 ¢, 0xA3 £, 0xB4 ¥, 0xDB €, 0xA4 §, 0xA6 ¶, 0xA7 ß
        {
            const char* chiCent[12] = {
                ".......","...#...","..####.",".##..##",
                "##.#...","##.#...",".##..##","..####.",
                "...#...",".......",".......","......."
            };
            const char* genCent[9] = {
                "......","..#...",".###..","#.#...","#.#...",".###..","..#...","......","......"
            };
            setAll3(0xA2, 8, chiCent, 12, 6, genCent, 9);

            const char* chiPound[12] = {
                "........","..####..",".##..##.",".##.....",
                "######..",".##.....",".##.....",".##.....",
                "########","........","........","........"
            };
            const char* genPound[9] = {
                "......","..###.",".#..#.",".#....","####..",".#....","#####.","......","......"
            };
            setAll3(0xA3, 9, chiPound, 12, 6, genPound, 9);

            const char* chiYen[12] = {
                "........","##....##",".##..##.","..####..",
                "########","...##...","########","...##...",
                "...##...","...##...","........","........"
            };
            const char* genYen[9] = {
                "......","#...#.",".#.#..","#####.","..#...","#####.","..#...","..#...","......"
            };
            setAll3(0xB4, 9, chiYen, 12, 6, genYen, 9);

            const char* chiEuro[12] = {
                "........","..#####.",".##...##","######..",
                "##......","######..","##......",".##...##",
                "..#####.","........","........","........"
            };
            const char* genEuro[9] = {
                "......","..###.",".#....","####..",".#....","####..",".#....","..###.","......"
            };
            setAll3(0xDB, 9, chiEuro, 12, 6, genEuro, 9);

            const char* chiSec[12] = {
                ".......","..####.",".##..##",".##....",
                "..####.",".##..##","..####.","....##.",
                ".##..##","..####.",".......","......."
            };
            const char* genSec[9] = {
                ".....",".###.","#....",".###.","#..#.",".###.","...#.",".###.","....."
            };
            setAll3(0xA4, 8, chiSec, 12, 5, genSec, 9);

            const char* chiPil[12] = {
                "........",".#######","####.##.","####.##.",
                ".###.##.","...#.##.","...#.##.","...#.##.",
                "...#.##.","...#.##.","........","........"
            };
            const char* genPil[9] = {
                "......",".#####","###.#.","###.#.","..#.#.","..#.#.","..#.#.","..#.#.","......"
            };
            setAll3(0xA6, 9, chiPil, 12, 6, genPil, 9);

            const char* chiSz[12] = {
                "........","..####..",".##..##.",".##..##.",
                ".##.##..",".##..##.",".##..##.",".##..##.",
                ".##.##..",".##.....","........","........"
            };
            const char* genSz[9] = {
                "......",".###..","#..#..","#.#...","#..#..","#..#..","#.#...","#.....","......"
            };
            setAll3(0xA7, 9, chiSz, 12, 6, genSz, 9);
        }
        // Quotes & Punctuation: 0xD2 “, 0xD3 ”, 0xD4 ‘, 0xD5 ’, 0xC7 «, 0xC8 », 0xC0 ¿, 0xC1 ¡, 0xE1 ·, 0xCA NBSP
        {
            const char* chiLQ[12] = {".......",".##.##.","##.##..","##.##..",".......",".......",".......",".......",".......",".......",".......","......."};
            const char* genLQ[9]  = {"......",".#.#..","#.#...","#.#...","......","......","......","......","......"};
            setAll3(0xD2, 7, chiLQ, 12, 5, genLQ, 9);

            const char* chiRQ[12] = {".......",".##.##.",".##.##.","##.##..",".......",".......",".......",".......",".......",".......",".......","......."};
            const char* genRQ[9]  = {"......",".#.#..",".#.#..","#.#...","......","......","......","......","......"};
            setAll3(0xD3, 7, chiRQ, 12, 5, genRQ, 9);

            const char* chiLSQ[12] = {"....",".##.","##..","##..","....","....","....","....","....","....","....","...."};
            const char* genLSQ[9]  = {"...",".#.","#..","#..","...","...","...","...","..."};
            setAll3(0xD4, 4, chiLSQ, 12, 3, genLSQ, 9);

            const char* chiRSQ[12] = {"....",".##.",".##.","##..","....","....","....","....","....","....","....","...."};
            const char* genRSQ[9]  = {"...",".#.",".#.","#..","...","...","...","...","..."};
            setAll3(0xD5, 4, chiRSQ, 12, 3, genRSQ, 9);

            const char* chiGuiL[12] = {"........","........","........","..##.##.",".##.##..","##.##...",".##.##..","..##.##.","........","........","........","........"};
            const char* genGuiL[9]  = {".......",".......",".......","..#.#..",".#.#...","..#.#..",".......",".......","......."};
            setAll3(0xC7, 8, chiGuiL, 12, 6, genGuiL, 9);

            const char* chiGuiR[12] = {"........","........","........","##.##...",".##.##..","..##.##.",".##.##..","##.##...","........","........","........","........"};
            const char* genGuiR[9]  = {".......",".......",".......","#.#....",".#.#...","#.#....",".......",".......","......."};
            setAll3(0xC8, 8, chiGuiR, 12, 6, genGuiR, 9);

            const char* chiIQ[12] = {".......",".......","...##..",".......","...##..","..###..",".###...","##..##.",".####..",".......",".......","......."};
            const char* genIQ[9]  = {"......","......","..#...","......","..#...",".#....","#..#..",".##...","......"};
            setAll3(0xC0, 7, chiIQ, 12, 5, genIQ, 9);

            const char* chiIE[12] = {"....","....",".##.","....",".##.",".##.",".##.",".##.",".##.",".##.","....","...."};
            const char* genIE[9]  = {"...","...","#..","...","#..","#..","#..","#..","..."};
            setAll3(0xC1, 4, chiIE, 12, 3, genIE, 9);

            const char* chiDot[12] = {"....","....","....","....",".##.",".##.","....","....","....","....","....","...."};
            const char* genDot[9]  = {"...","...","...","...","#..","...","...","...","..."};
            setAll3(0xE1, 4, chiDot, 12, 3, genDot, 9);

            // 0xCA: Non-breaking space
            chicago[0xCA] = chicago[' '];
            geneva[0xCA]  = geneva[' '];
            monaco[0xCA]  = monaco[' '];
        }
        // Ligatures & Slashed O: 0xAE Æ, 0xBE æ, 0xAF Ø, 0xBF ø, 0xCE Œ, 0xCF œ, 0xA0 †, 0xD7 ◊, 0xF0 
        {
            const char* chiAE[12] = {
                "..........","..########",".##.##....","##..##....",
                "########..","##..##....","##..##....","##..##....",
                "##..######","..........","..........",".........."
            };
            const char* genAE[9] = {
                "........",".#######","#..#....","######..","#..#....","#..#....","#..#####","........","........"
            };
            setAll3(0xAE, 11, chiAE, 12, 9, genAE, 9);

            const char* chiae[12] = {
                "..........","..........","..........","..........",
                ".###..###.","...####.##",".#####.###","##..###...",
                ".####.####","..........","..........",".........."
            };
            const char* genae[9] = {
                "........","........","........",".######.","..##..#.",".#####..","#.##....",".######.","........"
            };
            setAll3(0xBE, 11, chiae, 12, 8, genae, 9);

            const char* chiOs[12] = {
                ".........","..#####.#",".##...##.","##...####",
                "##..##.##","##.##..##","####...##",".##...##.",
                "#.#####..",".........",".........","........."
            };
            const char* genOs[9] = {
                "......",".###.#","#..##.","#.#.#.","##..#.","#.###.","......","......","......"
            };
            setAll3(0xAF, 10, chiOs, 12, 7, genOs, 9);

            const char* chios[12] = {
                "........","........","........","......##",
                ".######.","##..###.","##.##.##","###..##.",
                ".######.","##......","........","........"
            };
            const char* genos[9] = {
                "......","......","....#.",".####.","#.##.#","###.#.",".###..","#.....","......"
            };
            setAll3(0xBF, 9, chios, 12, 6, genos, 9);

            // 0xCE Œ, 0xCF œ, 0xA0 †, 0xD7 ◊
            const char* chiOE[12] = {
                "..........",".#########","##..##....","##..##....",
                "##..#####.","##..##....","##..##....","##..##....",
                ".#########","..........","..........",".........."
            };
            const char* genOE[9] = {
                "........",".#######","#..#....","#..####.","#..#....","#..#....",".#######","........","........"
            };
            setAll3(0xCE, 11, chiOE, 12, 9, genOE, 9);

            const char* chioe[12] = {
                "..........","..........","..........","..........",
                ".###..###.","##..##..##","##..######","##..##....",
                ".###..####","..........","..........",".........."
            };
            const char* genoe[9] = {
                "........","........","........",".######.","#..#..#.","#..####.","#..#....",".######.","........"
            };
            setAll3(0xCF, 11, chioe, 12, 8, genoe, 9);

            const char* chiDag[12] = {
                ".......","...#...","...#...",".#####.","...#...",
                "...#...","...#...","...#...","...#...",".......",".......","......."
            };
            const char* genDag[9] = {
                ".....","..#..",".###.","..#..","..#..","..#..","..#..",".....","....."
            };
            setAll3(0xA0, 7, chiDag, 12, 5, genDag, 9);

            const char* chiLoz[12] = {
                "........","...##...","..#..#..",".#....#.","#......#",
                ".#....#.","..#..#..","...##...","........","........","........","........"
            };
            const char* genLoz[9] = {
                "......","..#...",".#.#..","#...#.",".#.#..","..#...","......","......","......"
            };
            setAll3(0xD7, 9, chiLoz, 12, 6, genLoz, 9);

            // 0xF0:  Classic Mac Apple Logo (same authentic glyph as CHAR_APPLE_LOGO!)
            chicago[0xF0] = appleG;
            geneva[0xF0]  = appleG;
            monaco[0xF0]  = appleG;
        }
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

void TrueTypeFonts::drawTextToRgba(uint8_t* rgba, int bufW, int bufH, const TTFontSpec& spec,
                                   const char* utf8, size_t len, float x, float baselineY,
                                   RGBColor color, uint8_t alpha) {
    if (!rgba || bufW <= 0 || bufH <= 0 || !utf8 || len == 0 || alpha == 0) return;
    int16_t fid = (spec.family == TTFontFamily::Mono) ? FONT_MONACO
                : ((spec.sizePx >= 13.0f || spec.bold) ? FONT_CHICAGO : FONT_GENEVA);
    int penX = static_cast<int>(std::lround(x));
    int baseY = static_cast<int>(std::lround(baselineY));
    float sa = static_cast<float>(alpha) / 255.0f;
    for (size_t i = 0; i < len; ++i) {
        uint8_t ch = static_cast<uint8_t>(utf8[i]);
        if (ch < 32) continue;
        const auto& g = BitmapFonts::getGlyph(fid, ch);
        int topY = baseY - g.ascent;
        for (int r = 0; r < g.height && r < 14; ++r) {
            int dy = topY + r;
            if (dy < 0 || dy >= bufH) continue;
            uint16_t bits = g.rows[r];
            for (int c = 0; c < g.width && c < 16; ++c) {
                if ((bits & (0x8000u >> c)) == 0) continue;
                int dx = penX + c;
                if (dx < 0 || dx >= bufW) continue;
                uint8_t* dp = rgba + static_cast<size_t>(dy * bufW + dx) * 4;
                float da = static_cast<float>(dp[3]) / 255.0f;
                float outA = sa + da * (1.0f - sa);
                if (outA > 1e-4f) {
                    dp[0] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround((color.r * sa + dp[0] * da * (1.0f - sa)) / outA)), 0, 255));
                    dp[1] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround((color.g * sa + dp[1] * da * (1.0f - sa)) / outA)), 0, 255));
                    dp[2] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround((color.b * sa + dp[2] * da * (1.0f - sa)) / outA)), 0, 255));
                    dp[3] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(outA * 255.0f)), 0, 255));
                }
            }
        }
        penX += g.width;
        if (penX >= bufW) break;
    }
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
    bool hasKern = false;
    std::array<int, 128> asciiGlyph{};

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
        hasKern = (info.kern != 0 || info.gpos != 0);
        for (int c = 0; c < 128; ++c) {
            asciiGlyph[c] = (c >= 32) ? stbtt_FindGlyphIndex(&info, c) : 0;
        }
        loaded = true;
        return true;
    }
};

struct CachedGlyph {
    int width = 0;
    int height = 0;
    int xoff = 0;
    int yoff = 0;
    int glyphIdx = 0;
    float advance = 0.0f;
    std::vector<uint8_t> alpha; // Pre-gamma-corrected alpha coverage!
};

struct AsciiFontPage {
    int faceSlot = 0;
    float scale = 1.0f;
    std::array<CachedGlyph, 128> glyphs;
    std::array<uint8_t, 128> ready{};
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
    std::unordered_map<uint32_t, std::unique_ptr<AsciiFontPage>> asciiPages;
    uint32_t lastAsciiPageKey = 0xFFFFFFFFu;
    AsciiFontPage* lastAsciiPage = nullptr;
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

    void rasterizeInto(const LoadedFace& face, int glyphIdx, float scale, CachedGlyph& cg) const {
        cg.glyphIdx = glyphIdx;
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
            // Pre-bake gamma curve once at rasterization time so drawText hot loop has 0 LUT lookups!
            for (uint8_t& px : cg.alpha) {
                if (px != 0) px = gammaLut[px];
            }
        }
    }

    AsciiFontPage* getAsciiPage(int faceSlot, float sizePx) {
        float clampedSz = std::clamp(sizePx, 6.0f, 144.0f);
        uint16_t sizeQ2 = static_cast<uint16_t>(clampedSz * 4.0f + 0.5f);
        uint32_t pageKey = (static_cast<uint32_t>(faceSlot) << 16) | sizeQ2;
        if (pageKey == lastAsciiPageKey && lastAsciiPage) return lastAsciiPage;
        auto it = asciiPages.find(pageKey);
        if (it != asciiPages.end()) {
            lastAsciiPageKey = pageKey;
            lastAsciiPage = it->second.get();
            return lastAsciiPage;
        }
        if (asciiPages.size() > 192) {
            asciiPages.clear();
            lastAsciiPageKey = 0xFFFFFFFFu;
            lastAsciiPage = nullptr;
        }
        auto pg = std::make_unique<AsciiFontPage>();
        pg->faceSlot = faceSlot;
        pg->scale = stbtt_ScaleForMappingEmToPixels(&faces[faceSlot].info, clampedSz);
        AsciiFontPage* raw = pg.get();
        asciiPages.emplace(pageKey, std::move(pg));
        lastAsciiPageKey = pageKey;
        lastAsciiPage = raw;
        return raw;
    }

    const CachedGlyph& getAsciiGlyph(AsciiFontPage* page, uint8_t ch) const {
        if (!page->ready[ch]) {
            const LoadedFace& face = faces[page->faceSlot];
            int gidx = face.asciiGlyph[ch];
            rasterizeInto(face, gidx, page->scale, page->glyphs[ch]);
            page->ready[ch] = 1;
        }
        return page->glyphs[ch];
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
        float scale = stbtt_ScaleForMappingEmToPixels(&face.info, clampedSz);
        rasterizeInto(face, glyphIdx, scale, cg);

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
        float w = static_cast<float>(BitmapFonts::stringWidth(fid, std::string(utf8, len), style));
        if (std::fabs(spec.letterSpacingPx) > 0.01f || std::fabs(spec.wordSpacingPx) > 0.01f) {
            int glyphs = 0;
            int spaces = 0;
            size_t bi = 0;
            while (bi < len) {
                uint32_t cp = nextUtf8(utf8, len, bi);
                if (cp >= 32u) {
                    ++glyphs;
                    if (cp == ' ' || cp == 0x00A0u) ++spaces;
                }
            }
            w = std::max(0.0f, w + spec.letterSpacingPx * static_cast<float>(glyphs) +
                                   spec.wordSpacingPx * static_cast<float>(spaces));
        }
        return w;
    }
    float sz = std::clamp(spec.sizePx, 6.0f, 144.0f);
    AsciiFontPage* asciiPage = st.getAsciiPage(primary, sz);
    const LoadedFace& primaryFace = st.faces[primary];
    float primaryScale = asciiPage->scale;
    float total = 0.0f;
    int prevGlyph = 0;
    int prevSlot = -1;
    size_t i = 0;
    while (i < len) {
        unsigned char raw = static_cast<unsigned char>(utf8[i]);
        if (raw < 0x80u) {
            ++i;
            if (raw < 32u) continue;
            const CachedGlyph& cg = st.getAsciiGlyph(asciiPage, raw);
            if (primaryFace.hasKern && prevGlyph != 0 && prevSlot == primary && cg.glyphIdx != 0) {
                total += static_cast<float>(stbtt_GetGlyphKernAdvance(&primaryFace.info, prevGlyph, cg.glyphIdx)) * primaryScale;
            }
            total += cg.advance + spec.letterSpacingPx + (raw == ' ' ? spec.wordSpacingPx : 0.0f);
            prevGlyph = cg.glyphIdx;
            prevSlot = primary;
            continue;
        }
        uint32_t cp = nextUtf8(utf8, len, i);
        if (cp == 0 || cp == '\r' || cp == '\n') continue;
        if (cp == 0x00A0u) cp = ' '; // Non-breaking space
        if (cp == 0x200Bu || cp == 0xFEFFu) continue; // Zero-width space / BOM
        int gidx = 0;
        int slot = st.resolveFaceForCodepoint(primary, cp, gidx);
        if (slot < 0) continue;
        if (st.faces[slot].hasKern && prevGlyph != 0 && prevSlot == slot) {
            float sc = (slot == primary)
                           ? primaryScale
                           : stbtt_ScaleForMappingEmToPixels(&st.faces[slot].info, sz);
            total += static_cast<float>(stbtt_GetGlyphKernAdvance(&st.faces[slot].info, prevGlyph, gidx)) * sc;
        }
        const CachedGlyph& cg = st.getGlyph(slot, gidx, sz, cp);
        total += cg.advance + spec.letterSpacingPx + (cp == ' ' ? spec.wordSpacingPx : 0.0f);
        prevGlyph = gidx;
        prevSlot = slot;
    }
    return std::max(0.0f, total);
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
        if (std::fabs(spec.letterSpacingPx) > 0.01f || std::fabs(spec.wordSpacingPx) > 0.01f) {
            float px = localX;
            int16_t by = static_cast<int16_t>(std::lround(localBaselineY));
            for (size_t bi = 0; bi < len; ++bi) {
                uint8_t ch = static_cast<uint8_t>(utf8[bi]);
                if (ch < 32u) continue;
                std::string one(1, static_cast<char>(ch));
                qd.drawStringAt(static_cast<int16_t>(std::lround(px)), by, one);
                px += static_cast<float>(BitmapFonts::charWidth(fid, ch, qd.state().txFace)) +
                      spec.letterSpacingPx + (ch == ' ' ? spec.wordSpacingPx : 0.0f);
            }
        } else {
            qd.drawStringAt(static_cast<int16_t>(std::lround(localX)),
                            static_cast<int16_t>(std::lround(localBaselineY)),
                            std::string(utf8, len));
        }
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

    float penX = localX + static_cast<float>(qst.origin.h);
    int baseY = static_cast<int>(std::lround(localBaselineY)) + qst.origin.v;

    // Quick vertical & right-edge reject before any cache lookup
    int approxTop = baseY - static_cast<int>(std::ceil(sz * 1.4f));
    int approxBot = baseY + static_cast<int>(std::ceil(sz * 0.6f));
    if (approxBot < clipT || approxTop >= clipB || penX > static_cast<float>(clipR) + 16.0f) return;

    AsciiFontPage* asciiPage = st.getAsciiPage(primary, sz);
    const LoadedFace& primaryFace = st.faces[primary];
    float primaryScale = asciiPage->scale;

    int prevGlyph = 0;
    int prevSlot = -1;
    size_t i = 0;
    while (i < len) {
        const CachedGlyph* cgPtr = nullptr;
        int curSlot = primary;
        int curGlyph = 0;
        bool isSpaceGlyph = false;
        unsigned char raw = static_cast<unsigned char>(utf8[i]);
        if (raw < 0x80u) {
            ++i;
            if (raw < 32u) continue;
            isSpaceGlyph = (raw == ' ');
            const CachedGlyph& cg = st.getAsciiGlyph(asciiPage, raw);
            curGlyph = cg.glyphIdx;
            if (primaryFace.hasKern && prevGlyph != 0 && prevSlot == primary && curGlyph != 0) {
                penX += static_cast<float>(stbtt_GetGlyphKernAdvance(&primaryFace.info, prevGlyph, curGlyph)) * primaryScale;
            }
            cgPtr = &cg;
        } else {
            uint32_t cp = nextUtf8(utf8, len, i);
            if (cp == 0 || cp == '\r' || cp == '\n') continue;
            if (cp == 0x00A0u) cp = ' ';
            if (cp == 0x200Bu || cp == 0xFEFFu) continue;
            isSpaceGlyph = (cp == ' ');
            curSlot = st.resolveFaceForCodepoint(primary, cp, curGlyph);
            if (curSlot < 0) continue;
            if (st.faces[curSlot].hasKern && prevGlyph != 0 && prevSlot == curSlot) {
                float sc = (curSlot == primary)
                               ? primaryScale
                               : stbtt_ScaleForMappingEmToPixels(&st.faces[curSlot].info, sz);
                penX += static_cast<float>(stbtt_GetGlyphKernAdvance(&st.faces[curSlot].info, prevGlyph, curGlyph)) * sc;
            }
            cgPtr = &st.getGlyph(curSlot, curGlyph, sz, cp);
        }

        const CachedGlyph& cg = *cgPtr;
        int gx0 = static_cast<int>(penX + (penX >= 0.0f ? 0.5f : -0.5f)) + cg.xoff;
        int gy0 = baseY + cg.yoff;

        if (cg.width > 0 && cg.height > 0 && !cg.alpha.empty()) {
            int xStart = std::max(0, clipL - gx0);
            int yStart = std::max(0, clipT - gy0);
            int xEnd = std::min(cg.width, clipR - gx0);
            int yEnd = std::min(cg.height, clipB - gy0);

            if (xStart < xEnd && yStart < yEnd) {
                if (colorMode) {
                    const uint32_t cr = color.r;
                    const uint32_t cgCol = color.g;
                    const uint32_t cbCol = color.b;
                    if (alpha == 255) {
                        for (int row = yStart; row < yEnd; ++row) {
                            int dy = gy0 + row;
                            const uint8_t* aRow = cg.alpha.data() + row * cg.width;
                            const uint8_t* cRow = cfb + static_cast<size_t>(dy * sw) * 3;
                            for (int col = xStart; col < xEnd; ++col) {
                                uint32_t cov = aRow[col]; // Already gamma-baked!
                                if (cov == 0) continue;
                                int dx = gx0 + col;
                                if (cov >= 253) {
                                    qd.setPixelRGBGlobal(dx, dy, color);
                                } else {
                                    const uint8_t* dst = cRow + static_cast<size_t>(dx) * 3;
                                    uint32_t inv = 255u - cov;
                                    RGBColor blended{
                                        static_cast<uint8_t>(((cr * cov + dst[0] * inv + 128u) * 257u) >> 16),
                                        static_cast<uint8_t>(((cgCol * cov + dst[1] * inv + 128u) * 257u) >> 16),
                                        static_cast<uint8_t>(((cbCol * cov + dst[2] * inv + 128u) * 257u) >> 16)
                                    };
                                    qd.setPixelRGBGlobal(dx, dy, blended);
                                }
                            }
                        }
                    } else {
                        const uint32_t aMul = alpha;
                        for (int row = yStart; row < yEnd; ++row) {
                            int dy = gy0 + row;
                            const uint8_t* aRow = cg.alpha.data() + row * cg.width;
                            const uint8_t* cRow = cfb + static_cast<size_t>(dy * sw) * 3;
                            for (int col = xStart; col < xEnd; ++col) {
                                uint32_t cov = aRow[col];
                                if (cov == 0) continue;
                                uint32_t effA = ((cov * aMul + 128u) * 257u) >> 16;
                                if (effA == 0) continue;
                                int dx = gx0 + col;
                                if (effA >= 253) {
                                    qd.setPixelRGBGlobal(dx, dy, color);
                                } else {
                                    const uint8_t* dst = cRow + static_cast<size_t>(dx) * 3;
                                    uint32_t inv = 255u - effA;
                                    RGBColor blended{
                                        static_cast<uint8_t>(((cr * effA + dst[0] * inv + 128u) * 257u) >> 16),
                                        static_cast<uint8_t>(((cgCol * effA + dst[1] * inv + 128u) * 257u) >> 16),
                                        static_cast<uint8_t>(((cbCol * effA + dst[2] * inv + 128u) * 257u) >> 16)
                                    };
                                    qd.setPixelRGBGlobal(dx, dy, blended);
                                }
                            }
                        }
                    }
                } else {
                    for (int row = yStart; row < yEnd; ++row) {
                        int dy = gy0 + row;
                        const uint8_t* aRow = cg.alpha.data() + row * cg.width;
                        for (int col = xStart; col < xEnd; ++col) {
                            uint32_t cov = aRow[col];
                            if (cov == 0) continue;
                            uint32_t effA = (alpha == 255) ? cov : (((cov * alpha + 128u) * 257u) >> 16);
                            if (effA >= 96) {
                                qd.setPixelGlobal(gx0 + col, dy, true);
                            }
                        }
                    }
                }
            }
        }

        penX += cg.advance + spec.letterSpacingPx + (isSpaceGlyph ? spec.wordSpacingPx : 0.0f);
        prevGlyph = curGlyph;
        prevSlot = curSlot;
        if (penX > static_cast<float>(clipR) + 16.0f) break;
    }
}

void TrueTypeFonts::drawTextToRgba(uint8_t* rgba, int bufW, int bufH, const TTFontSpec& spec,
                                   const char* utf8, size_t len, float x, float baselineY,
                                   RGBColor color, uint8_t alpha) {
    if (!rgba || bufW <= 0 || bufH <= 0 || !utf8 || len == 0 || alpha == 0) return;
    auto& st = ttState();
    int primary = st.resolvePrimarySlot(spec);
    if (primary < 0) {
        // Fallback to BitmapFonts if no TTF face available
        int16_t fid = (spec.family == TTFontFamily::Mono) ? FONT_MONACO
                    : ((spec.sizePx >= 13.0f || spec.bold) ? FONT_CHICAGO : FONT_GENEVA);
        int penX = static_cast<int>(std::lround(x));
        int baseY = static_cast<int>(std::lround(baselineY));
        float sa = static_cast<float>(alpha) / 255.0f;
        for (size_t i = 0; i < len; ++i) {
            uint8_t ch = static_cast<uint8_t>(utf8[i]);
            if (ch < 32) continue;
            const auto& g = BitmapFonts::getGlyph(fid, ch);
            int topY = baseY - g.ascent;
            for (int r = 0; r < g.height && r < 14; ++r) {
                int dy = topY + r;
                if (dy < 0 || dy >= bufH) continue;
                uint16_t bits = g.rows[r];
                for (int c = 0; c < g.width && c < 16; ++c) {
                    if ((bits & (0x8000u >> c)) == 0) continue;
                    int dx = penX + c;
                    if (dx < 0 || dx >= bufW) continue;
                    uint8_t* dp = rgba + static_cast<size_t>(dy * bufW + dx) * 4;
                    float da = static_cast<float>(dp[3]) / 255.0f;
                    float outA = sa + da * (1.0f - sa);
                    if (outA > 1e-4f) {
                        dp[0] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround((color.r * sa + dp[0] * da * (1.0f - sa)) / outA)), 0, 255));
                        dp[1] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround((color.g * sa + dp[1] * da * (1.0f - sa)) / outA)), 0, 255));
                        dp[2] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround((color.b * sa + dp[2] * da * (1.0f - sa)) / outA)), 0, 255));
                        dp[3] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(outA * 255.0f)), 0, 255));
                    }
                }
            }
            penX += g.width;
        }
        return;
    }

    float sz = std::clamp(spec.sizePx, 6.0f, 144.0f);
    LoadedFace& primaryFace = st.faces[primary];
    float primaryScale = stbtt_ScaleForMappingEmToPixels(&primaryFace.info, sz);
    AsciiFontPage* asciiPage = st.getAsciiPage(primary, sz);

    float penX = x;
    int baseY = static_cast<int>(std::lround(baselineY));
    int prevGlyph = 0;
    int prevSlot = -1;
    size_t i = 0;
    while (i < len) {
        const CachedGlyph* cgPtr = nullptr;
        int curSlot = primary;
        int curGlyph = 0;
        bool isSpaceGlyph = false;
        unsigned char raw = static_cast<unsigned char>(utf8[i]);
        if (raw < 0x80u) {
            ++i;
            if (raw < 32u) continue;
            isSpaceGlyph = (raw == ' ');
            const CachedGlyph& cg = st.getAsciiGlyph(asciiPage, raw);
            curGlyph = cg.glyphIdx;
            if (primaryFace.hasKern && prevGlyph != 0 && prevSlot == primary && curGlyph != 0) {
                penX += static_cast<float>(stbtt_GetGlyphKernAdvance(&primaryFace.info, prevGlyph, curGlyph)) * primaryScale;
            }
            cgPtr = &cg;
        } else {
            uint32_t cp = nextUtf8(utf8, len, i);
            if (cp == 0 || cp == '\r' || cp == '\n' || cp == 0x200Bu || cp == 0xFEFFu) continue;
            if (cp == 0x00A0u) cp = ' ';
            isSpaceGlyph = (cp == ' ');
            curSlot = st.resolveFaceForCodepoint(primary, cp, curGlyph);
            if (curSlot < 0) continue;
            cgPtr = &st.getGlyph(curSlot, curGlyph, sz, cp);
        }

        const CachedGlyph& cg = *cgPtr;
        int gx0 = static_cast<int>(penX + (penX >= 0.0f ? 0.5f : -0.5f)) + cg.xoff;
        int gy0 = baseY + cg.yoff;
        if (cg.width > 0 && cg.height > 0 && !cg.alpha.empty()) {
            int xStart = std::max(0, -gx0);
            int yStart = std::max(0, -gy0);
            int xEnd = std::min(cg.width, bufW - gx0);
            int yEnd = std::min(cg.height, bufH - gy0);
            for (int row = yStart; row < yEnd; ++row) {
                int dy = gy0 + row;
                const uint8_t* aRow = cg.alpha.data() + row * cg.width;
                uint8_t* dRow = rgba + static_cast<size_t>(dy * bufW) * 4;
                for (int col = xStart; col < xEnd; ++col) {
                    uint32_t cov = aRow[col];
                    if (cov == 0) continue;
                    float sa = (static_cast<float>(cov) / 255.0f) * (static_cast<float>(alpha) / 255.0f);
                    if (sa <= 0.001f) continue;
                    uint8_t* dp = dRow + static_cast<size_t>(gx0 + col) * 4;
                    float da = static_cast<float>(dp[3]) / 255.0f;
                    float outA = sa + da * (1.0f - sa);
                    if (outA > 1e-4f) {
                        dp[0] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround((color.r * sa + dp[0] * da * (1.0f - sa)) / outA)), 0, 255));
                        dp[1] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround((color.g * sa + dp[1] * da * (1.0f - sa)) / outA)), 0, 255));
                        dp[2] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround((color.b * sa + dp[2] * da * (1.0f - sa)) / outA)), 0, 255));
                        dp[3] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(outA * 255.0f)), 0, 255));
                    }
                }
            }
        }
        penX += cg.advance + spec.letterSpacingPx + (isSpaceGlyph ? spec.wordSpacingPx : 0.0f);
        prevGlyph = curGlyph;
        prevSlot = curSlot;
        if (penX > static_cast<float>(bufW) + 16.0f) break;
    }
}

#endif

} // namespace mac
