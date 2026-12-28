#include "mac_desktop.h"
#include "archive_extractor.h"
#include "host_volume.h"
#include "m68k_asm.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <queue>

namespace mac {

namespace {

// Clean-room 32x32 1-bit Classic Macintosh pixel-art icons (128 bytes each = 32 rows * 4 bytes)
struct Icon32 {
    uint8_t img[128];
    uint8_t mask[128];
};

static Icon32 makeIcon(const char* rows[32], const char* maskRows[32] = nullptr) {
    Icon32 ic{};
    for (int r = 0; r < 32; ++r) {
        for (int c = 0; c < 32; ++c) {
            char ch = rows[r][c];
            bool imgBit = (ch == '#');
            bool mskBit = maskRows ? (maskRows[r][c] == '#') : (ch != '.');
            int idx = r * 4 + (c >> 3);
            uint8_t m = static_cast<uint8_t>(0x80u >> (c & 7));
            if (imgBit) ic.img[idx] |= m;
            if (mskBit) ic.mask[idx] |= m;
        }
    }
    return ic;
}

// '#' = black pixel, 'W' = white opaque pixel, '.' = transparent
static const Icon32& iconHappyMac() {
    static const char* art[32] = {
        "................................",
        "......####################......",
        ".....#WWWWWWWWWWWWWWWWWWWW#.....",
        ".....#WWWWWWWWWWWWWWWWWWWW#.....",
        ".....#WW################WW#.....",
        ".....#WW#WWWWWWWWWWWWWW#WW#.....",
        ".....#WW#WWWWWWWWWWWWWW#WW#.....",
        ".....#WW#WWW##WWWW##WWW#WW#.....",
        ".....#WW#WWW##WWWW##WWW#WW#.....",
        ".....#WW#WWWWWW##WWWWWW#WW#.....",
        ".....#WW#WWWWWW##WWWWWW#WW#.....",
        ".....#WW#WWWWWW##WWWWWW#WW#.....",
        ".....#WW#WW#WWWWWWWW#WW#WW#.....",
        ".....#WW#WWW########WWW#WW#.....",
        ".....#WW#WWWWWWWWWWWWWW#WW#.....",
        ".....#WW################WW#.....",
        ".....#WWWWWWWWWWWWWWWWWWWW#.....",
        ".....#WWWWWWWWWWWWWWWWWWWW#.....",
        ".....#WWW##WWWWWW######WWW#.....",
        ".....#WWWWWWWWWWWWWWWWWWWW#.....",
        ".....#WWWWWWWWWWWWWWWWWWWW#.....",
        ".....######################.....",
        "......#WWWWWWWWWWWWWWWWWW#......",
        "......#WWWWWWWWWWWWWWWWWW#......",
        "......####################......",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................"
    };
    static Icon32 ic = makeIcon(art);
    return ic;
}

static const Icon32& iconHardDisk() {
    static const char* art[32] = {
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "..############################..",
        ".#WWWWWWWWWWWWWWWWWWWWWWWWWWWW#.",
        ".#WWWWWWWWWWWWWWWWWWWWWWWWWWWW#.",
        ".#WWWWWWWWWWWWWWWWWWWWWWWWWWWW#.",
        ".#WWWWWWWWWWWWWWWWWWWWWWWWWWWW#.",
        ".#WWWWWWWWWWWWWWWWWWWWWWWWWWWW#.",
        ".#WWWWWWWWWWWWWWWWWWWWWWWWWWWW#.",
        ".#WWWWWWWWWWWWWWWWWWWWWWWWWWWW#.",
        ".#WWWWWWWWWWWWWWWWWWWWWWWWWWWW#.",
        ".#WWWWWWWWWWWWWWWWWWWWWWWWWWWW#.",
        ".#W##########################W#.",
        ".#WWWWWWWWWWWWWWWWWWWWWWWWWWWW#.",
        ".#WW###WWWWWWWWWWWWWWWWWWWWWWW#.",
        ".#WWWWWWWWWWWWWWWWWWWWWWWWWWWW#.",
        "..############################..",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................"
    };
    static Icon32 ic = makeIcon(art);
    return ic;
}

static const Icon32& iconFloppy() {
    static const char* art[32] = {
        "................................",
        "....######################......",
        "...#WWWWWW#WWWWWWWWWW#WWWW#.....",
        "...#WWWWWW#WWWWWW###W#WWWWW#....",
        "...#WWWWWW#WWWWWW###W#WWWWWW#...",
        "...#WWWWWW#WWWWWW###W#WWWWWW#...",
        "...#WWWWWW#WWWWWW###W#WWWWWW#...",
        "...#WWWWWW#WWWWWW###W#WWWWWW#...",
        "...#WWWWWW#WWWWWWWWWW#WWWWWW#...",
        "...#WWWWWW############WWWWWW#...",
        "...#WWWWWWWWWWWWWWWWWWWWWWWW#...",
        "...#WWWWWWWWWWWWWWWWWWWWWWWW#...",
        "...#WW####################WW#...",
        "...#WW#WWWWWWWWWWWWWWWWWW#WW#...",
        "...#WW#WW##############WW#WW#...",
        "...#WW#WWWWWWWWWWWWWWWWWW#WW#...",
        "...#WW#WW##############WW#WW#...",
        "...#WW#WWWWWWWWWWWWWWWWWW#WW#...",
        "...#WW#WW##############WW#WW#...",
        "...#WW#WWWWWWWWWWWWWWWWWW#WW#...",
        "...#WW#WWWWWWWWWWWWWWWWWW#WW#...",
        "...#WW#WWWWWWWWWWWWWWWWWW#WW#...",
        "...#WW#WWWWWWWWWWWWWWWWWW#WW#...",
        "...#WW#WWWWWWWWWWWWWWWWWW#WW#...",
        "...#WW#WWWWWWWWWWWWWWWWWW#WW#...",
        "...#WW#WWWWWWWWWWWWWWWWWW#WW#...",
        "...#WW#WWWWWWWWWWWWWWWWWW#WW#...",
        "...#WW#WWWWWWWWWWWWWWWWWW#WW#...",
        "...##########################...",
        "................................",
        "................................",
        "................................"
    };
    static Icon32 ic = makeIcon(art);
    return ic;
}

static const Icon32& iconTrash() {
    static const char* art[32] = {
        "................................",
        "............########............",
        "...........#WWWWWWWW#...........",
        "......####################......",
        ".....#WWWWWWWWWWWWWWWWWWWW#.....",
        ".....######################.....",
        ".......#WWWWWWWWWWWWWWWW#.......",
        ".......#WW#WWW#WW#WWW#WW#.......",
        ".......#WW#WWW#WW#WWW#WW#.......",
        ".......#WW#WWW#WW#WWW#WW#.......",
        ".......#WW#WWW#WW#WWW#WW#.......",
        ".......#WW#WWW#WW#WWW#WW#.......",
        ".......#WW#WWW#WW#WWW#WW#.......",
        ".......#WW#WWW#WW#WWW#WW#.......",
        ".......#WW#WWW#WW#WWW#WW#.......",
        ".......#WW#WWW#WW#WWW#WW#.......",
        ".......#WW#WWW#WW#WWW#WW#.......",
        ".......#WW#WWW#WW#WWW#WW#.......",
        ".......#WW#WWW#WW#WWW#WW#.......",
        ".......#WW#WWW#WW#WWW#WW#.......",
        ".......#WW#WWW#WW#WWW#WW#.......",
        ".......#WW#WWW#WW#WWW#WW#.......",
        ".......#WW#WWW#WW#WWW#WW#.......",
        ".......#WW#WWW#WW#WWW#WW#.......",
        ".......#WW#WWW#WW#WWW#WW#.......",
        ".......#WWWWWWWWWWWWWWWW#.......",
        ".......##################.......",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................"
    };
    static Icon32 ic = makeIcon(art);
    return ic;
}

static const Icon32& iconAppDiamond() {
    static const char* art[32] = {
        "................................",
        "...............##...............",
        "..............#WW#..............",
        ".............#WWWW#.............",
        "............#WWWWWW#............",
        "...........#WWWWWWWW#...........",
        "..........#WWWWWWWWWW#..........",
        ".........#WWWW#WW#WWWW#.........",
        "........#WWWW#WWWW#WWWW#........",
        ".......#WWWW########WWWW#.......",
        "......#WWWW#WWWWWWWW#WWWW#......",
        ".....#WWWW#WW######WW#WWWW#.....",
        "....#WWWWWWWWWWWWWWWWWWWWWW#....",
        "...#WWWW################WWWW#...",
        "..#WWWWWWWWWWWWWWWWWWWWWWWWWW#..",
        ".#WWWWWWWWWW########WWWWWWWWWW#.",
        "..#WWWWWWWW#WWWWWWWW#WWWWWWWW#..",
        "...#WWWWWWW#WW####WW#WWWWWWW#...",
        "....#WWWWWW#WWWWWWWW#WWWWWW#....",
        ".....#WWWWWW########WWWWWW#.....",
        "......#WWWWWWWWWWWWWWWWWW#......",
        ".......#WWWWWWWWWWWWWWWW#.......",
        "........#WWWWWWWWWWWWWW#........",
        ".........#WWWWWWWWWWWW#.........",
        "..........#WWWWWWWWWW#..........",
        "...........#WWWWWWWW#...........",
        "............#WWWWWW#............",
        ".............#WWWW#.............",
        "..............#WW#..............",
        "...............##...............",
        "................................",
        "................................"
    };
    static Icon32 ic = makeIcon(art);
    return ic;
}

static const Icon32& iconPaintApp() {
    static const char* art[32] = {
        "................................",
        "...............##...............",
        "..............#WW#..............",
        ".............#WWWW#.............",
        "............#WWWWWW#............",
        "...........#WW####WW#...........",
        "..........#WW#WWWW#WW#..........",
        ".........#WW#WWWWWW#WW#.........",
        "........#WW#WW####WW#WW#........",
        ".......#WW#WW#WWWW#WW#WW#.......",
        "......#WW#WW#WW##WW#WW#WW#......",
        ".....#WW#WW#WW####WW#WW#WW#.....",
        "....#WW#WWWWWWWWWWWWWWWW#WW#....",
        "...#WWWWWWWWWW####WWWWWWWWWW#...",
        "..#WWWWWWWWWW######WWWWWWWWWW#..",
        ".#WWWWWWWWWW########WWWWWWWWWW#.",
        "..#WWWWWWWW###WWWW###WWWWWWWW#..",
        "...#WWWWWW###WWWWWW###WWWWWW#...",
        "....#WWWW###WWWWWWWW###WWWW#....",
        ".....#WWWWWWWWWWWWWWWWWWWW#.....",
        "......#WWWW##########WWWW#......",
        ".......#WWWWWWWWWWWWWWWW#.......",
        "........#WWWWWWWWWWWWWW#........",
        ".........#WWWWWWWWWWWW#.........",
        "..........#WWWWWWWWWW#..........",
        "...........#WWWWWWWW#...........",
        "............#WWWWWW#............",
        ".............#WWWW#.............",
        "..............#WW#..............",
        "...............##...............",
        "................................",
        "................................"
    };
    static Icon32 ic = makeIcon(art);
    return ic;
}

static const Icon32& icon68kChip() {
    static const char* art[32] = {
        "................................",
        "................................",
        "......#..#..#..#..#..#..#.......",
        "......#..#..#..#..#..#..#.......",
        "....########################....",
        "....#WWWWWWWWWWWWWWWWWWWWWW#....",
        "..###W####################W###..",
        "....#W#WWWWWWWWWWWWWWWWWW#W#....",
        "..###W#WW###WW###WW#WW#WW#W###..",
        "....#W#W#WWWW#WWW#W#W#WWW#W#....",
        "..###W#W####WW###WW##WWWW#W###..",
        "....#W#W#WW#W#WWW#W#W#WWW#W#....",
        "..###W#WW##WWW###WW#WW#WW#W###..",
        "....#W#WWWWWWWWWWWWWWWWWW#W#....",
        "..###W#WW##############WW#W###..",
        "....#W#WWWWWWWWWWWWWWWWWW#W#....",
        "..###W#WW##############WW#W###..",
        "....#W#WWWWWWWWWWWWWWWWWW#W#....",
        "..###W#WWWWWWWWWWWWWWWWWW#W###..",
        "....#W####################W#....",
        "....#WWWWWWWWWWWWWWWWWWWWWW#....",
        "....########################....",
        "......#..#..#..#..#..#..#.......",
        "......#..#..#..#..#..#..#.......",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................"
    };
    static Icon32 ic = makeIcon(art);
    return ic;
}

static const Icon32& iconDocument() {
    static const char* art[32] = {
        "................................",
        "................................",
        ".....################...........",
        ".....#WWWWWWWWWWWWWW##..........",
        ".....#WWWWWWWWWWWWWW#W#.........",
        ".....#WWWWWWWWWWWWWW#WW#........",
        ".....#WWWWWWWWWWWWWW#WWW#.......",
        ".....#WWWWWWWWWWWWWW#####.......",
        ".....#WWWWWWWWWWWWWWWWWW#.......",
        ".....#WW##############WW#.......",
        ".....#WWWWWWWWWWWWWWWWWW#.......",
        ".....#WW##############WW#.......",
        ".....#WWWWWWWWWWWWWWWWWW#.......",
        ".....#WW##############WW#.......",
        ".....#WWWWWWWWWWWWWWWWWW#.......",
        ".....#WW##############WW#.......",
        ".....#WWWWWWWWWWWWWWWWWW#.......",
        ".....#WW##############WW#.......",
        ".....#WWWWWWWWWWWWWWWWWW#.......",
        ".....#WW##########WWWWWW#.......",
        ".....#WWWWWWWWWWWWWWWWWW#.......",
        ".....#WWWWWWWWWWWWWWWWWW#.......",
        ".....#WWWWWWWWWWWWWWWWWW#.......",
        ".....#WWWWWWWWWWWWWWWWWW#.......",
        ".....#WWWWWWWWWWWWWWWWWW#.......",
        ".....####################.......",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................"
    };
    static Icon32 ic = makeIcon(art);
    return ic;
}

// Colorized 32x32 System 7 pixel-art icons (automatically fall back to crisp 1-bit B&W in Monochrome mode!)
static const char* const* colorArtHappyMac() {
    static const char* const art[32] = {
        "................................",
        "......####################......",
        ".....#CCCCCCCCCCCCCCCCCCCC#.....",
        ".....#CCCCCCCCCCCCCCCCCCCC#.....",
        ".....#CC################CC#.....",
        ".....#CC#SSSSSSSSSSSSSS#CC#.....",
        ".....#CC#SSSSSSSSSSSSSS#CC#.....",
        ".....#CC#SSS##SSSS##SSS#CC#.....",
        ".....#CC#SSS##SSSS##SSS#CC#.....",
        ".....#CC#SSSSSS##SSSSSS#CC#.....",
        ".....#CC#SSSSSS##SSSSSS#CC#.....",
        ".....#CC#SSSSSS##SSSSSS#CC#.....",
        ".....#CC#SS#SSSSSSSS#SS#CC#.....",
        ".....#CC#SSS########SSS#CC#.....",
        ".....#CC#SSSSSSSSSSSSSS#CC#.....",
        ".....#CC################CC#.....",
        ".....#CCCCCCCCCCCCCCCCCCCC#.....",
        ".....#CCCCCCCCCCCCCCCCCCCC#.....",
        ".....#CCC##CCCCCC######CCC#.....",
        ".....#CCCCCCCCCCCCCCCCCCCC#.....",
        ".....#CCCCCCCCCCCCCCCCCCCC#.....",
        ".....######################.....",
        "......#GGGGGGGGGGGGGGGGGG#......",
        "......#GGGGGGGGGGGGGGGGGG#......",
        "......####################......",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................"
    };
    return art;
}

static const char* const* colorArtHardDisk() {
    static const char* const art[32] = {
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "..############################..",
        ".#WWWWWWWWWWWWWWWWWWWWWWWWWWWW#.",
        ".#GGGGGGGGGGGGGGGGGGGGGGGGGGGG#.",
        ".#GGGGGGGGGGGGGGGGGGGGGGGGGGGG#.",
        ".#GGGGGGGGGGGGGGGGGGGGGGGGGGGG#.",
        ".#GGGGGGGGGGGGGGGGGGGGGGGGGGGG#.",
        ".#GGGGGGGGGGGGGGGGGGGGGGGGGGGG#.",
        ".#GGGGGGGGGGGGGGGGGGGGGGGGGGGG#.",
        ".#GGGGGGGGGGGGGGGGGGGGGGGGGGGG#.",
        ".#GGGGGGGGGGGGGGGGGGGGGGGGGGGG#.",
        ".#G##########################G#.",
        ".#GGGGGGGGGGGGGGGGGGGGGGGGGGGG#.",
        ".#GGEEEGGGGGGGGGGGGGGGGGGGGGGG#.",
        ".#DDDDDDDDDDDDDDDDDDDDDDDDDDDD#.",
        "..############################..",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................"
    };
    return art;
}

static const char* const* colorArtFloppy() {
    static const char* const art[32] = {
        "................................",
        "....######################......",
        "...#BBBBBB#GGGGGGGGGG#BBBB#.....",
        "...#BBBBBB#GGGGGG###G#BBBBB#....",
        "...#BBBBBB#GGGGGG###G#BBBBBB#...",
        "...#BBBBBB#GGGGGG###G#BBBBBB#...",
        "...#BBBBBB#GGGGGG###G#BBBBBB#...",
        "...#BBBBBB#GGGGGG###G#BBBBBB#...",
        "...#BBBBBB#GGGGGGGGGG#BBBBBB#...",
        "...#BBBBBB############BBBBBB#...",
        "...#BBBBBBBBBBBBBBBBBBBBBBBB#...",
        "...#BBBBBBBBBBBBBBBBBBBBBBBB#...",
        "...#BB####################BB#...",
        "...#BB#WWWWWWWWWWWWWWWWWW#BB#...",
        "...#BB#WW##############WW#BB#...",
        "...#BB#WWWWWWWWWWWWWWWWWW#BB#...",
        "...#BB#WW##############WW#BB#...",
        "...#BB#WWWWWWWWWWWWWWWWWW#BB#...",
        "...#BB#WW##############WW#BB#...",
        "...#BB#WWWWWWWWWWWWWWWWWW#BB#...",
        "...#BB#WWWWWWWWWWWWWWWWWW#BB#...",
        "...#BB#WWWWWWWWWWWWWWWWWW#BB#...",
        "...#BB#WWWWWWWWWWWWWWWWWW#BB#...",
        "...#BB#WWWWWWWWWWWWWWWWWW#BB#...",
        "...#BB#WWWWWWWWWWWWWWWWWW#BB#...",
        "...#BB#WWWWWWWWWWWWWWWWWW#BB#...",
        "...#BB#WWWWWWWWWWWWWWWWWW#BB#...",
        "...#BB#WWWWWWWWWWWWWWWWWW#BB#...",
        "...##########################...",
        "................................",
        "................................",
        "................................"
    };
    return art;
}

static const char* const* colorArtTrash() {
    static const char* const art[32] = {
        "................................",
        "............########............",
        "...........#GGGGGGGG#...........",
        "......####################......",
        ".....#WWWWGGGGGGGGGGGGDDDD#.....",
        ".....######################.....",
        ".......#WWGGGGGGGGGGGGDD#.......",
        ".......#GG#GGG#GG#GGG#DD#.......",
        ".......#GG#GGG#GG#GGG#DD#.......",
        ".......#GG#GGG#GG#GGG#DD#.......",
        ".......#GG#GGG#GG#GGG#DD#.......",
        ".......#GG#GGG#GG#GGG#DD#.......",
        ".......#GG#GGG#GG#GGG#DD#.......",
        ".......#GG#GGG#GG#GGG#DD#.......",
        ".......#GG#GGG#GG#GGG#DD#.......",
        ".......#GG#GGG#GG#GGG#DD#.......",
        ".......#GG#GGG#GG#GGG#DD#.......",
        ".......#GG#GGG#GG#GGG#DD#.......",
        ".......#GG#GGG#GG#GGG#DD#.......",
        ".......#GG#GGG#GG#GGG#DD#.......",
        ".......#GG#GGG#GG#GGG#DD#.......",
        ".......#GG#GGG#GG#GGG#DD#.......",
        ".......#GG#GGG#GG#GGG#DD#.......",
        ".......#GG#GGG#GG#GGG#DD#.......",
        ".......#GG#GGG#GG#GGG#DD#.......",
        ".......#GGGGGGGGGGGGGGDD#.......",
        ".......##################.......",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................"
    };
    return art;
}

static const char* const* colorArtPaintApp() {
    static const char* const art[32] = {
        "................................",
        "...............##...............",
        "..............#WW#..............",
        ".............#WWWW#.............",
        "............#WWWWWW#............",
        "...........#WW####WW#...........",
        "..........#WW#RRRR#WW#..........",
        ".........#WW#RRRRRR#WW#.........",
        "........#WW#RR####RR#WW#........",
        ".......#WW#YY#YYYY#BB#WW#.......",
        "......#WW#YY#YY##BB#BB#WW#......",
        ".....#WW#YY#YY####BB#BB#WW#.....",
        "....#WW#WWWWWWWWWWWWWWWW#WW#....",
        "...#WWWWWWWWWW####WWWWWWWWWW#...",
        "..#WWWWWWWWWW######WWWWWWWWWW#..",
        ".#WWWWWWWWWW########WWWWWWWWWW#.",
        "..#WWWWWWWW###WWWW###WWWWWWWW#..",
        "...#WWWWWW###WWWWWW###WWWWWW#...",
        "....#WWWW###WWWWWWWW###WWWW#....",
        ".....#WWWWWWWWWWWWWWWWWWWW#.....",
        "......#WWWW##########WWWW#......",
        ".......#WWWWWWWWWWWWWWWW#.......",
        "........#WWWWWWWWWWWWWW#........",
        ".........#WWWWWWWWWWWW#.........",
        "..........#WWWWWWWWWW#..........",
        "...........#WWWWWWWW#...........",
        "............#WWWWWW#............",
        ".............#WWWW#.............",
        "..............#WW#..............",
        "...............##...............",
        "................................",
        "................................"
    };
    return art;
}

static const char* const* colorArt68kChip() {
    static const char* const art[32] = {
        "................................",
        "................................",
        "......Y..Y..Y..Y..Y..Y..Y.......",
        "......Y..Y..Y..Y..Y..Y..Y.......",
        "....########################....",
        "....#DDDDDDDDDDDDDDDDDDDDDD#....",
        "..YYYD####################DYYY..",
        "....#D#BBBBBBBBBBBBBBBBBB#D#....",
        "..YYYD#BBYYYBBYYYBBYBBYBB#DYYY..",
        "....#D#BYBBBBYBBBYBYBYBBB#D#....",
        "..YYYD#BY####BBYYYBB##BBB#DYYY..",
        "....#D#BYBBYBYBBBYBYBYBBB#D#....",
        "..YYYD#BBYYBBBYYYBBYBBYBB#DYYY..",
        "....#D#BBBBBBBBBBBBBBBBBB#D#....",
        "..YYYD#BB##############BB#DYYY..",
        "....#D#BBBBBBBBBBBBBBBBBB#D#....",
        "..YYYD#BB##############BB#DYYY..",
        "....#D#BBBBBBBBBBBBBBBBBB#D#....",
        "..YYYD#BBBBBBBBBBBBBBBBBB#DYYY..",
        "....#D####################D#....",
        "....#DDDDDDDDDDDDDDDDDDDDDD#....",
        "....########################....",
        "......Y..Y..Y..Y..Y..Y..Y.......",
        "......Y..Y..Y..Y..Y..Y..Y.......",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................"
    };
    return art;
}

static const char* const* colorArtAppDiamond() {
    static const char* const art[32] = {
        "................................",
        "...............##...............",
        "..............#SS#..............",
        ".............#SSSS#.............",
        "............#SSSSSS#............",
        "...........#SSSSSSSS#...........",
        "..........#SSSSSSSSSS#..........",
        ".........#SSSS#SS#SSSS#.........",
        "........#SSSS#WWWW#SSSS#........",
        ".......#SSSS########SSSS#.......",
        "......#SSSS#WWWWWWWW#SSSS#......",
        ".....#SSSS#WW######WW#SSSS#.....",
        "....#SSSSWWWWWWWWWWWWWWSSSS#....",
        "...#SSSS################SSSS#...",
        "..#SSSSSSSSSSSSSSSSSSSSSSSSSS#..",
        ".#SSSSSSSSSS########SSSSSSSSSS#.",
        "..#SSSSSSSS#WWWWWWWW#SSSSSSSS#..",
        "...#SSSSSSS#WW####WW#SSSSSSS#...",
        "....#SSSSSS#WWWWWWWW#SSSSSS#....",
        ".....#SSSSSS########SSSSSS#.....",
        "......#SSSSSSSSSSSSSSSSSS#......",
        ".......#SSSSSSSSSSSSSSSS#.......",
        "........#SSSSSSSSSSSSSS#........",
        ".........#SSSSSSSSSSSS#.........",
        "..........#SSSSSSSSSS#..........",
        "...........#SSSSSSSS#...........",
        "............#SSSSSS#............",
        ".............#SSSS#.............",
        "..............#SS#..............",
        "...............##...............",
        "................................",
        "................................"
    };
    return art;
}

static const char* const* colorArtDocument() {
    static const char* const art[32] = {
        "................................",
        "................................",
        ".....################...........",
        ".....#WWWWWWWWWWWWWW##..........",
        ".....#WWWWWWWWWWWWWW#G#.........",
        ".....#WWWWWWWWWWWWWW#GG#........",
        ".....#WWWWWWWWWWWWWW#GGG#.......",
        ".....#WWWWWWWWWWWWWW#####.......",
        ".....#WWWWWWWWWWWWWWWWWW#.......",
        ".....#WWBBBBBBBBBBBBBBWW#.......",
        ".....#WWWWWWWWWWWWWWWWWW#.......",
        ".....#WWBBBBBBBBBBBBBBWW#.......",
        ".....#WWWWWWWWWWWWWWWWWW#.......",
        ".....#WWBBBBBBBBBBBBBBWW#.......",
        ".....#WWWWWWWWWWWWWWWWWW#.......",
        ".....#WWBBBBBBBBBBBBBBWW#.......",
        ".....#WWWWWWWWWWWWWWWWWW#.......",
        ".....#WWBBBBBBBBBBBBBBWW#.......",
        ".....#WWWWWWWWWWWWWWWWWW#.......",
        ".....#WWBBBBBBBBBBWWWWWW#.......",
        ".....#WWWWWWWWWWWWWWWWWW#.......",
        ".....#WWWWWWWWWWWWWWWWWW#.......",
        ".....#WWWWWWWWWWWWWWWWWW#.......",
        ".....#WWWWWWWWWWWWWWWWWW#.......",
        ".....#WWWWWWWWWWWWWWWWWW#.......",
        ".....####################.......",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "................................"
    };
    return art;
}

// System 7 Desktop Pattern Color Schemes (fg, bg) for the 16 pattern swatches in Color Mode!
static void desktopPatternColors(int idx, RGBColor& fg, RGBColor& bg) {
    struct Pair { RGBColor f, b; };
    static const Pair kSchemes[16] = {
        {{232, 238, 248}, {255, 255, 255}}, // 0: Crisp Sky White
        {{ 36,  54,  92}, { 22,  34,  62}}, // 1: Deep Mac Navy
        {{ 74, 108, 168}, {132, 162, 206}}, // 2: Iconic System 7 Mac OS Blue!
        {{ 52, 138, 146}, {154, 212, 214}}, // 3: Classic Teal Dots
        {{116, 108, 168}, {182, 178, 218}}, // 4: Classic System 7 Lavender
        {{ 76, 152, 102}, {188, 232, 198}}, // 5: Mint Green Dots
        {{ 84, 128, 184}, {198, 222, 244}}, // 6: Sky Stripes
        {{124, 132, 154}, {210, 214, 226}}, // 7: Platinum Stripes
        {{ 64, 118, 178}, {158, 196, 230}}, // 8: Diagonal Blue
        {{148,  86, 164}, {216, 184, 226}}, // 9: Diagonal Purple
        {{178,  82,  62}, {228, 178, 158}}, // 10: Terracotta Brick Wall
        {{ 68, 136, 136}, {186, 222, 222}}, // 11: Teal Tiles
        {{ 96, 112, 160}, {168, 180, 214}}, // 12: Periwinkle Checker
        {{ 56, 102, 156}, {112, 154, 202}}, // 13: Bold Blue Checker
        {{136,  92, 144}, {206, 188, 214}}, // 14: Diamond Plum
        {{ 92, 108, 134}, {196, 206, 220}}, // 15: Subtle Platinum
    };
    const Pair& p = kSchemes[((idx % 16) + 16) % 16];
    fg = p.f;
    bg = p.b;
}

} // namespace

static ArchPref gDefaultArchPref = ArchPref::Auto;
static bool gDefaultArchPrefFromCli = false;

void MacDesktop::setDefaultArchPref(ArchPref pref) { gDefaultArchPref = pref; }
ArchPref MacDesktop::defaultArchPref() { return gDefaultArchPref; }
void MacDesktop::setDefaultArchPrefFromCli(bool fromCli) { gDefaultArchPrefFromCli = fromCli; }
bool MacDesktop::defaultArchPrefFromCli() { return gDefaultArchPrefFromCli; }

MacDesktop::MacDesktop(Memory& mem, M68kCPU& cpu, QuickDraw& qd, Toolbox& tb)
    : mem_(mem), cpu_(cpu), qd_(qd), tb_(tb),
      ppcCpu_(mem), ppcTb_(mem, ppcCpu_, qd),
      archPref_(gDefaultArchPref),
      paintCanvas_(PAINT_W * PAINT_H, 0),
      paintUndo_(PAINT_W * PAINT_H, 0) {
    tb_.onExitToShell = [this]() {
        showToast("Returned to Finder.");
        render();
    };
    ppcTb_.onExitToShell = [this]() {
        tb_.stopApplication();
        showToast("Returned to Finder.");
        render();
    };
    tb_.webEngine().onDownloadFile = [this](const std::string& fname, const std::vector<uint8_t>& data) {
        MountedVolume vol;
        bool isArch = ArchiveExtractor::isArchiveFilename(fname) || ArchiveExtractor::isArchiveBuffer(data, fname);
        if (isArch) {
            vol.name = fname;
            vol.format = "Archive";
            vol.totalBytes = static_cast<uint32_t>(data.size());
            MacFileRecord f;
            f.name = fname;
            f.fileType = fourCC("SIT!");
            f.creator = fourCC("SIT!");
            f.dataFork = data;
            vol.files.push_back(std::move(f));
        } else {
            std::string err;
            if (!DiskLoader::loadBuffer(data, fname, vol, err)) {
                vol.name = fname;
                vol.format = "Download";
                vol.totalBytes = static_cast<uint32_t>(data.size());
                MacFileRecord f;
                f.name = fname;
                f.dataFork = data;
                vol.files.push_back(std::move(f));
            }
        }
        int idx = static_cast<int>(mountedVolumes_.size());
        mountedVolumes_.push_back(std::move(vol));
        desktopIcons_.push_back({mountedVolumes_.back().name, qd_.screenWidth() - 56, 98 + idx * 62, 2, idx, false});
        if (isArch) {
            showToast("Downloaded " + mountedVolumes_.back().name + " — right-click to Extract!");
        } else {
            showToast("Downloaded & mounted: " + mountedVolumes_.back().name);
        }
    };
    reset(false);
}

void MacDesktop::reset(bool fastBoot) {
    tb_.reset();
    ppcTb_.reset();
    mem_.reset();
    cpu_.reset();
    ppcCpu_.reset();
    qd_.reset();

    bootPhase_ = fastBoot ? 2 : 0;
    bootTimer_ = 0;
    frameCount_ = 0;
    openMenu_ = -1;
    hoverMenuItem_ = -1;
    contextMenu_ = ContextMenuState{};
    dragWinId_ = -1;
    dragOffX_ = 0;
    dragOffY_ = 0;
    resizeWinId_ = -1;
    resizeOffX_ = 0;
    resizeOffY_ = 0;
    dragIconIdx_ = -1;
    dragScrollWinId_ = -1;
    dragScrollGrabY_ = 0;
    holdScrollWinId_ = -1;
    holdScrollPart_ = 0;
    holdScrollTimer_ = 0;
    dragHScrollWinId_ = -1;
    dragHScrollGrabX_ = 0;
    holdHScrollWinId_ = -1;
    holdHScrollPart_ = 0;
    holdHScrollTimer_ = 0;
    windows_.clear();
    nextWinId_ = 1;

    // Desktop icons (positioned cleanly along right edge for active resolution!)
    int sw = qd_.screenWidth();
    int sh = qd_.screenHeight();
    desktopIcons_.clear();
    desktopIcons_.push_back({"Macintosh HD", sw - 56, 34, 0, -1, false});
    desktopIcons_.push_back({"Trash", sw - 56, sh - 60, 1, -1, false});

    // Re-attach any mounted volumes as desktop icons
    for (size_t i = 0; i < mountedVolumes_.size(); ++i) {
        desktopIcons_.push_back({mountedVolumes_[i].name, sw - 56, 98 + static_cast<int>(i) * 62, 2, static_cast<int>(i), false});
    }

    // Virtual Macintosh HD contents (Mac OS 7.5.5)
    hdItems_ = {
        {"MacWeb 7.5 (OS)", 4, "web_os"},
        {"MacWeb (68k)",    3, "68k:browser"},
        {"SimpleText",      0, "teachtext"},
        {"MacPaint",        1, "macpaint"},
        {"Stickies",        2, "stickies"},
        {"Read Me 7.5.5",   2, "readme"},
        {"Bounce (68k)",    3, "68k:bounce"},
        {"QuickDraw (68k)", 3, "68k:qd"},
    };
    webUrlInput_ = "about:home";
    webUrlCursor_ = webUrlInput_.size();
    webUrlFocused_ = false;

    // Init SimpleText default document
    textDocTitle_ = "Read Me 7.5.5";
    textDoc_ =
        "Welcome to Mac OS 7.5.5 (ROM-Free 68000 Emulator)!\n\n"
        "No proprietary Apple ROM or System disk is required.\n"
        "Everything runs on a clean-room Motorola 68000 CPU\n"
        "plus a built-in HLE Mac OS 7.5.5 Toolbox ROM.\n\n"
        "Mac OS 7.5.5 Features:\n"
        "  * WindowShade: Double-click any title bar to roll up!\n"
        "  * Control Strip: Quick toggles at bottom-left.\n"
        "  * Stickies, SimpleText, MacPaint, Control Panels.\n"
        "  * Real 68000 apps: Bounce, QuickDraw, Moire, Hello.\n\n"
        "Host Shortcuts:\n"
        "  * Ctrl+G: GPU Shader Modifiers (CRT, Scanlines, Bloom)\n"
        "  * Ctrl+D: 68000 CPU & Registers Debugger\n"
        "  * Ctrl+E: Main Memory Viewer & Live Editor\n"
        "  * Ctrl+O: Open MacBinary (.bin) / HFS / MFS disk";
    textCursor_ = textDoc_.size();

    // Init MacPaint canvas with a nice little starter doodle border
    std::fill(paintCanvas_.begin(), paintCanvas_.end(), 0);
    std::fill(paintUndo_.begin(), paintUndo_.end(), 0);

    // Init Calculator
    calcDisplay_ = "0";
    calcAcc_ = 0.0;
    calcOp_ = 0;
    calcClearOnNext_ = true;

    // Init Puzzle
    shufflePuzzle();

    // Init Note Pad
    notePages_[0] = "Mac OS 7.5.5 Note Pad\n\nClick the folded corner\nat bottom-left to turn\npages! Type anything.";
    notePages_[1] = "Page 2:\n- Zero ROM required\n- Real 68000 CPU core\n- Color QuickDraw HLE";
    for (int i = 2; i < 8; ++i) notePages_[i].clear();
    for (int i = 0; i < 8; ++i) noteCursors_[i] = notePages_[i].size();
    notePage_ = 0;

    // Init Mac OS 7.5.5 Stickies
    stickyText_ = "Mac OS 7.5.5 Stickies!\n\n- Double-click any window\n  title bar for WindowShade\n- Click color dot to tint\n- Type notes right here!";
    stickyCursor_ = stickyText_.size();
    stickyColor_ = 0;
    controlStripExpanded_ = true;

    // Open Macintosh HD window right away so user sees all launchable apps immediately!
    openOrFocusWindow(DeskWinKind::FinderHD, "Macintosh HD", defaultRectForKind(DeskWinKind::FinderHD));

    render();
}

MacRect MacDesktop::defaultRectForKind(DeskWinKind kind) const {
    bool hi = qd_.hiResMode();
    switch (kind) {
        case DeskWinKind::WebBrowser:
            return hi ? MacRect{44, 24, 646, 946} : MacRect{42, 18, 316, 486};
        case DeskWinKind::TeachText:
            return hi ? MacRect{56, 60, 560, 740} : MacRect{54, 72, 290, 434};
        case DeskWinKind::FinderHD:
            return hi ? MacRect{52, 24, 380, 540} : MacRect{48, 22, 280, 422};
        case DeskWinKind::FinderVolume:
            return hi ? MacRect{76, 60, 420, 580} : MacRect{68, 48, 296, 430};
        case DeskWinKind::ControlPanel:
            return hi ? MacRect{80, 120, 266, 430} : MacRect{72, 114, 248, 396};
        default:
            return {64, 64, 280, 420};
    }
}

void MacDesktop::repositionDesktopIconsForScreen() {
    int sw = qd_.screenWidth();
    int sh = qd_.screenHeight();
    int volRow = 0;
    for (auto& ic : desktopIcons_) {
        if (ic.iconKind == 0) { ic.x = sw - 56; ic.y = 34; }
        else if (ic.iconKind == 1) { ic.x = sw - 56; ic.y = sh - 60; }
        else { ic.x = sw - 56; ic.y = 98 + (volRow++) * 62; }
    }
}

void MacDesktop::setHiResMode(bool hiRes) {
    if (qd_.hiResMode() == hiRes) return;
    qd_.setHiResMode(hiRes);
    repositionDesktopIconsForScreen();
    int sw = qd_.screenWidth();
    int sh = qd_.screenHeight();
    for (auto& w : windows_) {
        if (w.kind == DeskWinKind::WebBrowser || w.kind == DeskWinKind::TeachText) {
            w.rect = defaultRectForKind(w.kind);
            w.zoomed = false;
        } else {
            int ww = std::min(w.rect.width(), sw - 40);
            int wh = std::min(w.rect.height(), sh - 56);
            int nx = std::clamp<int>(w.rect.left, 8, std::max(8, sw - ww - 16));
            int ny = std::clamp<int>(w.rect.top, 42, std::max(42, sh - wh - 24));
            w.rect = {static_cast<int16_t>(ny), static_cast<int16_t>(nx),
                      static_cast<int16_t>(ny + wh), static_cast<int16_t>(nx + ww)};
        }
    }
    showToast(hiRes ? "Switched to High-Resolution Mode (1024x684)." : "Switched to Classic Resolution (512x342).");
    render();
}

void MacDesktop::showToast(const std::string& msg) {
    toastMsg_ = msg;
    toastTimer_ = 180; // 3 seconds
}

bool MacDesktop::launchMacAppRecord(const MacFileRecord& f, const MountedVolume* vol, std::string& statusOut) {
    ResourceFork rf;
    bool hasRF = !f.resourceFork.empty() && rf.parse(f.resourceFork);
    bool has68k = hasRF && (rf.find(fourCC("CODE"), 0) != nullptr);
    CfrgMember cfrg{};
    bool hasPPC = (hasRF && PEFLoader::findPowerPCApp(rf, cfrg)) ||
                  PEFLoader::isPEF(f.dataFork.data(), f.dataFork.size());

    bool tryPPC = hasPPC && (archPref_ == ArchPref::PPC || (archPref_ == ArchPref::Auto));
    bool try68k = has68k && (archPref_ == ArchPref::M68k || !tryPPC);

    if (tryPPC) {
        if (tb_.isAppRunning()) tb_.stopApplication();
        ppcTb_.setAudio(tb_.audio());
        if (!vfsPersistDir_.empty()) {
            ppcTb_.vfs().setHostPersistDir(vfsPersistDir_);
        }
        std::string launchErr;
        if (ppcTb_.launchApplication(f.name, f.dataFork, rf, launchErr, vol)) {
            // Wire bidirectional Mixed Mode Manager (PPC <-> 68k) so PPC apps like Wolfenstein 3D
            // can invoke 68k MDRV #11 sound drivers and stream live 68k double-buffered music!
            tb_.prepareForMixedModeBridge(rf, vol);
            if (!vfsPersistDir_.empty()) {
                tb_.vfs().setHostPersistDir(vfsPersistDir_);
            }
            ppcTb_.setM68kCallBridge([this](uint32_t proc68k, uint32_t procInfo,
                                            const uint32_t* args, int nargs) -> uint32_t {
                return tb_.call68kMixedMode(proc68k, procInfo, args, nargs);
            });
            ppcTb_.setM68kFrameTick([this]() {
                tb_.pumpMixedModeFrame();
            });
            tb_.onInvokePPCDescriptor = [this](uint32_t rdAddr, const uint32_t* args,
                                               uint32_t argCount, uint32_t& outResult) -> bool {
                return ppcTb_.invokePPCRoutineDescriptor(rdAddr, args, argCount, outResult);
            };
            statusOut = "Launched PowerPC app: " + f.name;
            return true;
        }
        if (!has68k || archPref_ == ArchPref::PPC) {
            statusOut = launchErr.empty() ? ("Failed to launch PowerPC app: " + f.name) : launchErr;
            return false;
        }
        try68k = true;
    }

    if (try68k) {
        if (ppcTb_.isAppRunning()) ppcTb_.stopApplication();
        if (!vfsPersistDir_.empty()) {
            tb_.vfs().setHostPersistDir(vfsPersistDir_);
        }
        std::string launchErr;
        if (tb_.launchApplication(f.name, rf, launchErr, vol, f.dataFork, f.creator)) {
            statusOut = "Launched 68k app: " + f.name;
            return true;
        }
        statusOut = launchErr.empty() ? ("Failed to launch 68k app: " + f.name) : launchErr;
        return false;
    }
    return false;
}

bool MacDesktop::mountExternalFile(const std::string& path, std::string& statusMsg) {
    MountedVolume vol;
    std::string err;
    if (!DiskLoader::loadFile(path, vol, err)) {
        statusMsg = err;
        return false;
    }

    int idx = static_cast<int>(mountedVolumes_.size());
    mountedVolumes_.push_back(std::move(vol));
    const auto& mv = mountedVolumes_.back();

    // Add floppy/disk icon to desktop
    desktopIcons_.push_back({mv.name, qd_.screenWidth() - 56, 98 + idx * 62, 2, idx, false});

    // If it's a MacBinary, ResourceFork, StuffIt, or BinHex archive containing a single APPL, launch immediately!
    if (mv.format == "MacBinary" || mv.format == "ResourceFork" ||
        mv.format == "StuffIt" || mv.format == "StuffIt 5" || mv.format == "BinHex 4.0") {
        const MacFileRecord* singleApp = nullptr;
        int appCount = 0;
        for (const auto& f : mv.files) {
            if (f.isFolder) continue;
            bool isAppCand = (f.fileType == fourCC("APPL") || mv.files.size() == 1) &&
                             (!f.resourceFork.empty() || PEFLoader::isPEF(f.dataFork.data(), f.dataFork.size()));
            if (isAppCand) {
                singleApp = &f;
                appCount++;
            }
        }
        if (appCount == 1 && singleApp) {
            std::string launchMsg;
            bootPhase_ = 2;
            if (launchMacAppRecord(*singleApp, &mv, launchMsg)) {
                statusMsg = launchMsg;
                return true;
            }
        }
    }

    bootPhase_ = 2;
    openOrFocusWindow(DeskWinKind::FinderVolume, mv.name,
                      {static_cast<int16_t>(68 + idx * 14), static_cast<int16_t>(48 + idx * 14),
                       static_cast<int16_t>(296 + idx * 14), static_cast<int16_t>(430 + idx * 14)}, idx);
    statusMsg = "Mounted " + mv.format + " volume: " + mv.name + " (" + std::to_string(mv.files.size()) + " files)";
    showToast(statusMsg);
    render();
    return true;
}

bool MacDesktop::extractArchiveBuffer(const std::vector<uint8_t>& raw, const std::string& filename,
                                      std::string& statusMsg) {
    MountedVolume vol;
    std::string err;
    if (!ArchiveExtractor::extract(raw, filename, vol, err)) {
        if (!DiskLoader::loadBuffer(raw, filename, vol, err)) {
            statusMsg = err.empty() ? ("Could not extract " + filename) : err;
            showToast(statusMsg);
            return false;
        }
    }

    int idx = static_cast<int>(mountedVolumes_.size());
    mountedVolumes_.push_back(std::move(vol));
    const auto& mv = mountedVolumes_.back();

    desktopIcons_.push_back({mv.name, qd_.screenWidth() - 56, 98 + idx * 62, 2, idx, false});
    bootPhase_ = 2;
    openOrFocusWindow(DeskWinKind::FinderVolume, mv.name,
                      {static_cast<int16_t>(68 + (idx % 6) * 14), static_cast<int16_t>(48 + (idx % 6) * 14),
                       static_cast<int16_t>(296 + (idx % 6) * 14), static_cast<int16_t>(430 + (idx % 6) * 14)}, idx);
    statusMsg = "Extracted " + mv.format + ": " + mv.name + " (" + std::to_string(mv.files.size()) + " files)";
    showToast(statusMsg);
    render();
    return true;
}

bool MacDesktop::mountHostDirectory(const std::string& dirPath, const std::string& volumeName,
                                    std::string& statusMsg, bool openWindow) {
    // If already mounted, refresh it in place!
    for (size_t i = 0; i < mountedVolumes_.size(); ++i) {
        if (mountedVolumes_[i].isHostBacked && mountedVolumes_[i].hostDir == dirPath) {
            std::string err;
            if (!HostVolume::refresh(mountedVolumes_[i], err)) {
                statusMsg = err;
                return false;
            }
            if (openWindow) {
                bootPhase_ = 2;
                openOrFocusWindow(DeskWinKind::FinderVolume, mountedVolumes_[i].name,
                                  defaultRectForKind(DeskWinKind::FinderVolume), static_cast<int>(i));
            }
            statusMsg = "Refreshed host volume: " + mountedVolumes_[i].name;
            showToast(statusMsg);
            render();
            return true;
        }
    }

    MountedVolume vol;
    std::string err;
    if (!HostVolume::mountDirectory(dirPath, volumeName, vol, err)) {
        statusMsg = err;
        return false;
    }

    int idx = static_cast<int>(mountedVolumes_.size());
    mountedVolumes_.push_back(std::move(vol));
    const auto& mv = mountedVolumes_.back();
    desktopIcons_.push_back({mv.name, qd_.screenWidth() - 56, 98 + idx * 62, 2, idx, false});

    if (openWindow) {
        bootPhase_ = 2;
        openOrFocusWindow(DeskWinKind::FinderVolume, mv.name,
                          {static_cast<int16_t>(68 + (idx % 6) * 14), static_cast<int16_t>(48 + (idx % 6) * 14),
                           static_cast<int16_t>(296 + (idx % 6) * 14), static_cast<int16_t>(430 + (idx % 6) * 14)}, idx);
    }
    statusMsg = "Mounted Host Folder: " + mv.name + " (" + std::to_string(mv.files.size()) + " files)";
    showToast(statusMsg);
    render();
    return true;
}

bool MacDesktop::setVolumeFileExecutable(int volIdx, int fileIdx, bool executable, std::string& statusMsg) {
    if (volIdx < 0 || volIdx >= static_cast<int>(mountedVolumes_.size()) ||
        fileIdx < 0 || fileIdx >= static_cast<int>(mountedVolumes_[volIdx].files.size())) {
        statusMsg = "Invalid file selection.";
        return false;
    }
    std::string err;
    if (!HostVolume::setExecutable(mountedVolumes_[volIdx], static_cast<size_t>(fileIdx), executable, err)) {
        statusMsg = err;
        showToast(statusMsg);
        return false;
    }
    const auto& f = mountedVolumes_[volIdx].files[fileIdx];
    statusMsg = std::string(executable ? "Set executable (+x / APPL): " : "Cleared executable bit: ") + f.name;
    showToast(statusMsg);
    render();
    return true;
}

bool MacDesktop::saveCurrentTextDocument(std::string& statusMsg) {
    if (!textDocHostPath_.empty()) {
        std::string err;
        if (!HostVolume::writeTextFile(textDocHostPath_, textDoc_, err)) {
            statusMsg = err;
            showToast(statusMsg);
            return false;
        }
        if (textDocVolumeIdx_ >= 0 && textDocVolumeIdx_ < static_cast<int>(mountedVolumes_.size()) &&
            mountedVolumes_[textDocVolumeIdx_].isHostBacked) {
            HostVolume::refresh(mountedVolumes_[textDocVolumeIdx_], err);
        }
        statusMsg = "Saved to host storage: " + textDocTitle_;
        showToast(statusMsg);
        return true;
    }
    // If no file path yet, save into the first mounted host-backed volume!
    int hIdx = findFirstHostVolumeIndex();
    if (hIdx >= 0) {
        MacFileRecord f;
        f.name = textDocTitle_.empty() ? "Untitled.txt" : textDocTitle_;
        f.fileType = fourCC("TEXT");
        f.creator = fourCC("ttxt");
        f.dataFork.assign(textDoc_.begin(), textDoc_.end());
        std::string err;
        if (HostVolume::saveFile(mountedVolumes_[hIdx], f, err)) {
            textDocVolumeIdx_ = hIdx;
            for (const auto& mf : mountedVolumes_[hIdx].files) {
                if (mf.name == f.name) { textDocHostPath_ = mf.hostPath; break; }
            }
            statusMsg = "Saved '" + f.name + "' to " + mountedVolumes_[hIdx].name;
            showToast(statusMsg);
            return true;
        }
        statusMsg = err;
        showToast(statusMsg);
        return false;
    }
    statusMsg = "Mount a Host Folder first to persist SimpleText documents.";
    showToast(statusMsg);
    return false;
}

int MacDesktop::findFirstHostVolumeIndex() const {
    for (size_t i = 0; i < mountedVolumes_.size(); ++i) {
        if (mountedVolumes_[i].isHostBacked) return static_cast<int>(i);
    }
    return -1;
}

bool MacDesktop::launchBuiltin68kApp(const std::string& id) {
    bootPhase_ = 2;
    ResourceFork rf;
    std::string name;
    if (id == "bounce") {
        rf = Builtin68kApps::buildBounceDemo();
        name = "Bounce (68k)";
    } else if (id == "qd" || id == "quickdraw") {
        rf = Builtin68kApps::buildQuickDrawDemo();
        name = "QuickDraw (68k)";
    } else if (id == "moire") {
        rf = Builtin68kApps::buildMoireDemo();
        name = "Moire Art (68k)";
    } else if (id == "hello") {
        rf = Builtin68kApps::buildHelloMacDemo();
        name = "Hello Mac (68k)";
    } else if (id == "browser" || id == "macweb") {
        rf = Builtin68kApps::buildWebBrowserApp();
        name = "MacWeb (68k)";
    } else {
        return false;
    }

    std::string err;
    bool ok = tb_.launchApplication(name, rf, err);
    if (!ok) showToast(err);
    return ok;
}

void MacDesktop::forceQuitApp() {
    if (ppcTb_.isAppRunning()) {
        ppcTb_.stopApplication();
        showToast("Force quit PowerPC application.");
        render();
        return;
    }
    if (tb_.isAppRunning()) {
        tb_.stopApplication();
        showToast("Force quit 68k application.");
        render();
    }
}

std::string MacDesktop::statusText() const {
    if (bootPhase_ < 2) return "Starting Mac OS 7.5.5...";
    if (ppcTb_.isAppRunning()) {
        char buf[192];
        std::snprintf(buf, sizeof(buf), "Mac OS 7.5.5 | PPC App: %s [640x480 256c | PowerPC] | PC=$%06X | Insns=%llu",
                      ppcTb_.currentAppName().c_str(), ppcCpu_.pc,
                      static_cast<unsigned long long>(ppcCpu_.totalInstructions));
        return buf;
    }
    if (tb_.isAppRunning()) {
        char buf[192];
        const char* resTag = tb_.isColorQD640Active()
            ? (tb_.turboSpeed() ? "640x480 256c | Turbo" : "640x480 256c | 16MHz")
            : (tb_.isResolutionFallbackActive()
                ? (tb_.turboSpeed() ? "512x342 Fallback | Turbo" : "512x342 Fallback | 16MHz")
                : (tb_.isSpeedUnlocked() ? "1024x684 Hi-Res | Full Speed"
                    : (tb_.turboSpeed() ? "512x342 Classic | Turbo" : "512x342 Classic | 16MHz")));
        std::snprintf(buf, sizeof(buf), "Mac OS 7.5.5 | 68k App: %s [%s] | PC=$%06X | Insns=%llu",
                      tb_.currentAppName().c_str(), resTag, cpu_.pc,
                      static_cast<unsigned long long>(cpu_.totalInstructions));
        return buf;
    }
    if (toastTimer_ > 0 && !toastMsg_.empty()) return toastMsg_;
    char buf[128];
    std::snprintf(buf, sizeof(buf), "Mac OS 7.5.5 Finder (%dx%d %s) | 8 MB RAM | ROM-Free 68000",
                  qd_.screenWidth(), qd_.screenHeight(),
                  qd_.colorMode() ? "Color QD" : "Mono");
    return buf;
}

CursorType MacDesktop::activeCursor() const {
    if (bootPhase_ < 2) return CURSOR_WATCH;
    if (tb_.isAppRunning() || ppcTb_.isAppRunning()) return CURSOR_ARROW;
    if (!windows_.empty()) {
        const auto& w = windows_.back();
        if (!w.shaded && w.rect.contains(mousePos_.h, mousePos_.v)) {
            if (w.kind == DeskWinKind::TeachText) {
                if (mousePos_.h < w.rect.right - 16 && mousePos_.v < w.rect.bottom - 16 &&
                    mousePos_.v >= w.rect.top + 19) {
                    return CURSOR_IBEAM;
                }
                return CURSOR_ARROW;
            }
            if (w.kind == DeskWinKind::NotePad) return CURSOR_IBEAM;
            if (w.kind == DeskWinKind::MacPaint && mousePos_.h >= w.rect.left + 44) return CURSOR_CROSS;
        }
    }
    return CURSOR_ARROW;
}

DeskWindow* MacDesktop::openOrFocusWindow(DeskWinKind kind, const std::string& title, MacRect rect, int volIdx) {
    for (auto& w : windows_) {
        if (w.kind == kind && w.volumeIndex == volIdx) {
            w.visible = true;
            bringToFront(w.id);
            return topWindow();
        }
    }
    DeskWindow w;
    w.id = nextWinId_++;
    w.kind = kind;
    w.title = title;
    w.rect = rect;
    w.visible = true;
    w.hasClose = true;
    w.hasZoom = (kind == DeskWinKind::FinderHD || kind == DeskWinKind::FinderVolume ||
                 kind == DeskWinKind::TeachText || kind == DeskWinKind::WebBrowser);
    w.shaded = false;
    w.zoomed = false;
    w.savedRect = rect;
    w.volumeIndex = volIdx;
    windows_.push_back(w);
    return &windows_.back();
}

DeskWindow* MacDesktop::findWindowById(int id) {
    for (auto& w : windows_) {
        if (w.id == id) return &w;
    }
    return nullptr;
}

DeskWindow* MacDesktop::topWindow() {
    return windows_.empty() ? nullptr : &windows_.back();
}

void MacDesktop::bringToFront(int id) {
    for (size_t i = 0; i < windows_.size(); ++i) {
        if (windows_[i].id == id) {
            if (i + 1 != windows_.size()) {
                DeskWindow w = windows_[i];
                windows_.erase(windows_.begin() + static_cast<ptrdiff_t>(i));
                windows_.push_back(w);
            }
            return;
        }
    }
}

void MacDesktop::closeWindow(int id) {
    if (dragWinId_ == id) dragWinId_ = -1;
    if (resizeWinId_ == id) { resizeWinId_ = -1; resizeOffX_ = 0; resizeOffY_ = 0; }
    if (dragScrollWinId_ == id) { dragScrollWinId_ = -1; dragScrollGrabY_ = 0; }
    if (holdScrollWinId_ == id) { holdScrollWinId_ = -1; holdScrollPart_ = 0; holdScrollTimer_ = 0; }
    if (dragHScrollWinId_ == id) { dragHScrollWinId_ = -1; dragHScrollGrabX_ = 0; }
    if (holdHScrollWinId_ == id) { holdHScrollWinId_ = -1; holdHScrollPart_ = 0; holdHScrollTimer_ = 0; }
    windows_.erase(std::remove_if(windows_.begin(), windows_.end(),
        [id](const DeskWindow& w) { return w.id == id; }), windows_.end());
}

void MacDesktop::tick() {
    frameCount_++;
    if (toastTimer_ > 0) {
        toastTimer_--;
        if (toastTimer_ == 0) dirty_ = true;
    }

    if (bootPhase_ < 2) {
        bootTimer_++;
        if (bootPhase_ == 0 && bootTimer_ >= 24) {
            bootPhase_ = 1;
            bootTimer_ = 0;
        } else if (bootPhase_ == 1 && bootTimer_ >= 42) {
            bootPhase_ = 2;
        }
        render();
        return;
    }

    if (ppcTb_.isAppRunning()) {
        ppcTb_.tickFrame(2000000u);
        return;
    }
    if (tb_.isAppRunning()) {
        tb_.tickFrame(50000);
        if (tb_.beepRequested() && onBeep) onBeep();
        return;
    }

    // Scrollbar arrow / page-track hold-to-repeat while mouse button is held down!
    if (mouseDown_ && holdScrollWinId_ >= 0 && holdScrollPart_ > 0) {
        holdScrollTimer_++;
        if (holdScrollTimer_ >= 18 && ((holdScrollTimer_ - 18) % 3) == 0) {
            if (auto* w = findWindowById(holdScrollWinId_); w && windowHasVScrollBar(*w)) {
                int sPos = 0, maxS = 0, pageS = 1;
                getWindowScrollMetrics(*w, sPos, maxS, pageS);
                int lineStep = (w->kind == DeskWinKind::WebBrowser) ? 32
                             : (w->kind == DeskWinKind::TeachText) ? (BitmapFonts::lineHeight(textFont_) + 1)
                             : 24;
                int pageStep = std::max(lineStep, pageS - 18);
                if (holdScrollPart_ == 1) setWindowScrollY(*w, sPos - lineStep);
                else if (holdScrollPart_ == 2) setWindowScrollY(*w, sPos + lineStep);
                else if (holdScrollPart_ == 3) setWindowScrollY(*w, sPos - pageStep);
                else if (holdScrollPart_ == 4) setWindowScrollY(*w, sPos + pageStep);
                dirty_ = true;
            }
        }
    }

    // Horizontal scrollbar arrow / page-track hold-to-repeat while mouse button is held down!
    if (mouseDown_ && holdHScrollWinId_ >= 0 && holdHScrollPart_ > 0) {
        holdHScrollTimer_++;
        if (holdHScrollTimer_ >= 18 && ((holdHScrollTimer_ - 18) % 3) == 0) {
            if (auto* w = findWindowById(holdHScrollWinId_); w && windowHasHScrollBar(*w)) {
                int hPos = 0, maxHS = 0, hPage = 1;
                getWindowHScrollMetrics(*w, hPos, maxHS, hPage);
                int colStep = 24;
                int pageStep = std::max(colStep, hPage - 18);
                if (holdHScrollPart_ == 1) setWindowScrollX(*w, hPos - colStep);
                else if (holdHScrollPart_ == 2) setWindowScrollX(*w, hPos + colStep);
                else if (holdHScrollPart_ == 3) setWindowScrollX(*w, hPos - pageStep);
                else if (holdHScrollPart_ == 4) setWindowScrollX(*w, hPos + pageStep);
                dirty_ = true;
            }
        }
    }

    // Poll embedded WebEngine async HTTPS & image fetches, plus WebEngine scrollbar hold-repeat!
    if (tb_.webEngine().poll()) {
        if (!webUrlFocused_) webUrlInput_ = tb_.webEngine().currentUrl();
        dirty_ = true;
    }
    if (tb_.webEngine().isHoldingScrollbar() && tb_.webEngine().tickScrollbarHold(16)) {
        dirty_ = true;
    }

    // Only trigger a blink redraw when a text/URL caret is active, and clock redraw once per second!
    int blinkPhase = static_cast<int>((frameCount_ / 20) & 1);
    if (blinkPhase != lastBlinkPhase_) {
        lastBlinkPhase_ = blinkPhase;
        if (auto* tw = topWindow(); tw && !tw->shaded &&
            (tw->kind == DeskWinKind::TeachText || tw->kind == DeskWinKind::NotePad ||
             tw->kind == DeskWinKind::Stickies || (tw->kind == DeskWinKind::WebBrowser && webUrlFocused_))) {
            dirty_ = true;
        }
    }
    if ((frameCount_ % 60) == 0) {
        // Live-sync any mounted host-backed folders (only reloads if directory fingerprint changed!)
        for (auto& mv : mountedVolumes_) {
            if (mv.isHostBacked) {
                std::string err;
                HostVolume::refreshIfChanged(mv, err);
            }
        }
        dirty_ = true;
    }

    if (dirty_) {
        render();
    }
}

void MacDesktop::render() {
    dirty_ = false;
    qd_.resetClip();
    qd_.setOrigin(0, 0);
    qd_.penNormal();

    if (bootPhase_ < 2) {
        renderBootScreen();
        return;
    }

    if (tb_.isAppRunning() || ppcTb_.isAppRunning()) {
        return; // Running 68k/PowerPC application owns the QuickDraw framebuffer!
    }

    // 1. Desktop background pattern
    int16_t scrW = static_cast<int16_t>(qd_.screenWidth());
    int16_t scrH = static_cast<int16_t>(qd_.screenHeight());
    if (qd_.colorMode()) {
        RGBColor fg, bg;
        desktopPatternColors(deskPatternIdx_, fg, bg);
        qd_.fillPatternColor({20, 0, scrH, scrW}, QuickDraw::pattern(deskPatternIdx_), fg, bg);
    } else {
        qd_.fillRect({20, 0, scrH, scrW}, QuickDraw::pattern(deskPatternIdx_));
    }

    // 2. Desktop icons
    renderDesktopIcons();

    // 3. Open windows (back to front)
    for (size_t i = 0; i < windows_.size(); ++i) {
        if (windows_[i].visible) {
            renderWindow(windows_[i], i + 1 == windows_.size());
        }
    }

    // 4. Mac OS 7.5.5 Control Strip (bottom-left floating bar)
    renderControlStrip();

    // 5. Top Menu Bar, open dropdown, and right-click context menu
    renderMenuBar();
    if (openMenu_ >= 0) {
        renderOpenDropdown();
    }
    if (contextMenu_.open) {
        renderContextMenu();
    }

    // 6. Rounded CRT corners
    qd_.drawDesktopCorners();
}

void MacDesktop::renderBootScreen() {
    int sw = qd_.screenWidth();
    int sh = qd_.screenHeight();
    int16_t scrW = static_cast<int16_t>(sw);
    int16_t scrH = static_cast<int16_t>(sh);
    if (qd_.colorMode()) {
        qd_.fillPatternColor({0, 0, scrH, scrW}, QuickDraw::PAT_GRAY, {74, 108, 168}, {132, 162, 206});
    } else {
        qd_.fillRect({0, 0, scrH, scrW}, QuickDraw::PAT_GRAY);
    }
    if (bootPhase_ == 0) {
        // Classic Happy Mac centered on startup screen!
        if (qd_.colorMode()) qd_.drawColorIcon32(colorArtHappyMac(), (sw - 32) / 2, (sh - 32) / 2);
        else qd_.drawIcon32(iconHappyMac().img, iconHappyMac().mask, (sw - 32) / 2, (sh - 32) / 2);
    } else {
        // Iconic Mac OS 7.5.5 "Welcome to Macintosh." Splash Screen centered for any resolution!
        int16_t bx = static_cast<int16_t>((sw - 360) / 2);
        int16_t by = static_cast<int16_t>((sh - 176) / 2);
        MacRect box = {by, bx, static_cast<int16_t>(by + 176), static_cast<int16_t>(bx + 360)};
        qd_.fillRect({static_cast<int16_t>(box.top + 2), box.right, static_cast<int16_t>(box.bottom + 2), static_cast<int16_t>(box.right + 2)}, QuickDraw::PAT_BLACK);
        qd_.fillRect({box.bottom, static_cast<int16_t>(box.left + 2), static_cast<int16_t>(box.bottom + 2), static_cast<int16_t>(box.right + 2)}, QuickDraw::PAT_BLACK);
        qd_.fillRect(box, QuickDraw::PAT_WHITE);
        qd_.frameRect(box);
        MacRect inner = {static_cast<int16_t>(box.top + 3), static_cast<int16_t>(box.left + 3),
                         static_cast<int16_t>(box.bottom - 3), static_cast<int16_t>(box.right - 3)};
        qd_.state().penW = 2; qd_.state().penH = 2;
        if (qd_.colorMode()) qd_.setForeColor({54, 92, 174});
        qd_.frameRect(inner);
        qd_.setForeColor({0, 0, 0});
        qd_.penNormal();

        // Iconic Mac OS 7.5 Picasso face logo on the left!
        qd_.drawMacOSLogo32(box.left + 28, box.top + 36);

        qd_.state().txFont = FONT_CHICAGO;
        qd_.state().txMode = srcOr;
        if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
        qd_.drawStringAt(static_cast<int16_t>(box.left + 76), static_cast<int16_t>(box.top + 48), "Mac OS 7.5.5");
        qd_.setForeColor({0, 0, 0});
        qd_.drawStringAt(static_cast<int16_t>(box.left + 76), static_cast<int16_t>(box.top + 68), "Welcome to Macintosh.");

        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(static_cast<int16_t>(box.left + 76), static_cast<int16_t>(box.top + 88),
                         "Clean-Room 68000 HLE  -  Zero ROM required");
        qd_.drawStringAt(static_cast<int16_t>(box.left + 76), static_cast<int16_t>(box.top + 106), "Starting Up...");

        // Classic System 7.5 startup progress bar!
        MacRect bar = {static_cast<int16_t>(box.top + 114), static_cast<int16_t>(box.left + 76),
                       static_cast<int16_t>(box.top + 126), static_cast<int16_t>(box.right - 32)};
        qd_.frameRect(bar);
        int maxFill = bar.width() - 4;
        int pct = std::min(maxFill, (bootTimer_ * maxFill) / 40);
        if (pct > 0) {
            MacRect fill = {static_cast<int16_t>(bar.top + 2), static_cast<int16_t>(bar.left + 2),
                            static_cast<int16_t>(bar.bottom - 2), static_cast<int16_t>(bar.left + 2 + pct)};
            if (qd_.colorMode()) qd_.fillRectRGB(fill, {66, 114, 212});
            else qd_.fillRect(fill, QuickDraw::PAT_GRAY);
        }

        // Marching Mac OS 7.5 startup extension icons along bottom of screen!
        int numExt = std::min(4, 1 + bootTimer_ / 9);
        for (int e = 0; e < numExt; ++e) {
            int ex = 14 + e * 38;
            int ey = sh - 40;
            if (e == 0) qd_.drawColorIcon32(colorArt68kChip(), ex, ey);
            else if (e == 1) qd_.drawColorIcon32(colorArtPaintApp(), ex, ey);
            else if (e == 2) qd_.drawColorIcon32(colorArtAppDiamond(), ex, ey);
            else qd_.drawColorIcon32(colorArtHardDisk(), ex, ey);
        }
    }
    qd_.drawDesktopCorners();
}

std::vector<MacDesktop::MenuDef> MacDesktop::getMenus() const {
    std::string apple(1, static_cast<char>(CHAR_APPLE_LOGO));
    return {
        {apple,     8,  26, {"About This Macintosh...", "-", "MacWeb 7.5 Browser", "Calculator", "Note Pad", "Puzzle", "Stickies", "SimpleText", "-", "Control Panels"}},
        {"File",    36, 36, {"New SimpleText Doc", "Open Selected", "Close Window", "-", "Launch Bounce (68k)", "Launch QuickDraw (68k)"}},
        {"Edit",    74, 36, {"Undo", "-", "Cut", "Copy", "Paste", "Clear"}},
        {"View",    112, 42, {"by Icon", "by Name"}},
        {"Label",   156, 46, {"None", "Essential (Red)", "Hot (Orange)", "Cool (Blue)", "Personal (Green)"}},
        {"Special", 204, 56, {"Clean Up Desktop", "Empty Trash", "-", "Restart"}}
    };
}

void MacDesktop::renderMenuBar() {
    int sw = qd_.screenWidth();
    qd_.penNormal();
    qd_.fillRect({0, 0, 19, static_cast<int16_t>(sw)}, QuickDraw::PAT_WHITE);
    qd_.moveTo(0, 19);
    qd_.lineTo(static_cast<int16_t>(sw - 1), 19);

    auto menus = getMenus();
    qd_.state().txFont = FONT_CHICAGO;
    for (size_t i = 0; i < menus.size(); ++i) {
        const auto& m = menus[i];
        MacRect mr = {0, static_cast<int16_t>(m.x), 19, static_cast<int16_t>(m.x + m.w)};
        if (static_cast<int>(i) == openMenu_) {
            if (qd_.colorMode()) qd_.fillRectRGB(mr, {51, 102, 204});
            else qd_.fillRect(mr, QuickDraw::PAT_BLACK);
            qd_.state().txMode = srcBic;
            qd_.drawCenteredString(mr, m.title);
            qd_.state().txMode = srcOr;
        } else if (i == 0 && qd_.colorMode()) {
            qd_.drawRainbowApple(m.x + 8, 4);
        } else {
            qd_.state().txMode = srcOr;
            qd_.drawCenteredString(mr, m.title);
        }
    }

    std::time_t now = std::time(nullptr);
    std::tm* lt = std::localtime(&now);
    if (lt) {
        char tbuf[32];
        int hr = lt->tm_hour % 12;
        if (hr == 0) hr = 12;
        std::snprintf(tbuf, sizeof(tbuf), "%d:%02d %s", hr, lt->tm_min, lt->tm_hour >= 12 ? "PM" : "AM");
        int tw = BitmapFonts::stringWidth(FONT_CHICAGO, tbuf);
        qd_.state().txMode = srcOr;
        qd_.drawStringAt(static_cast<int16_t>(sw - tw - 48), 13, tbuf);
    }

    MacRect helpBox = {3, static_cast<int16_t>(sw - 42), 16, static_cast<int16_t>(sw - 28)};
    qd_.frameRoundRect(helpBox, 6, 6);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(static_cast<int16_t>(sw - 38), 12, "?");

    MacRect appIcon = {3, static_cast<int16_t>(sw - 23), 16, static_cast<int16_t>(sw - 10)};
    if (qd_.colorMode()) qd_.fillRectRGB(appIcon, {218, 224, 240});
    qd_.frameRect(appIcon);
    if (qd_.colorMode()) qd_.fillRectRGB({5, static_cast<int16_t>(sw - 21), 11, static_cast<int16_t>(sw - 12)}, {102, 168, 228});
    qd_.frameRect({5, static_cast<int16_t>(sw - 21), 11, static_cast<int16_t>(sw - 12)});
    qd_.state().txFont = FONT_CHICAGO;
}

void MacDesktop::renderOpenDropdown() {
    auto menus = getMenus();
    if (openMenu_ < 0 || openMenu_ >= static_cast<int>(menus.size())) return;
    const auto& m = menus[openMenu_];

    int maxW = 100;
    for (const auto& it : m.items) {
        if (it != "-") maxW = std::max(maxW, BitmapFonts::stringWidth(FONT_CHICAGO, it) + 28);
    }
    int totalH = 4;
    for (const auto& it : m.items) totalH += (it == "-") ? 9 : 16;

    MacRect r = {19, static_cast<int16_t>(m.x), static_cast<int16_t>(19 + totalH), static_cast<int16_t>(m.x + maxW)};
    // Drop shadow
    qd_.fillRect({static_cast<int16_t>(r.top + 2), r.right, static_cast<int16_t>(r.bottom + 2), static_cast<int16_t>(r.right + 2)}, QuickDraw::PAT_BLACK);
    qd_.fillRect({r.bottom, static_cast<int16_t>(r.left + 2), static_cast<int16_t>(r.bottom + 2), static_cast<int16_t>(r.right + 2)}, QuickDraw::PAT_BLACK);
    qd_.fillRect(r, QuickDraw::PAT_WHITE);
    qd_.frameRect(r);

    qd_.state().txFont = FONT_CHICAGO;
    int y = r.top + 2;
    for (size_t i = 0; i < m.items.size(); ++i) {
        if (m.items[i] == "-") {
            qd_.fillRect({static_cast<int16_t>(y + 4), static_cast<int16_t>(r.left + 1),
                          static_cast<int16_t>(y + 5), static_cast<int16_t>(r.right - 1)}, QuickDraw::PAT_GRAY);
            y += 9;
        } else {
            MacRect ir = {static_cast<int16_t>(y), static_cast<int16_t>(r.left + 1),
                          static_cast<int16_t>(y + 16), static_cast<int16_t>(r.right - 1)};
            bool hov = (static_cast<int>(i) == hoverMenuItem_);
            if (hov) {
                if (qd_.colorMode()) qd_.fillRectRGB(ir, {51, 102, 204});
                else qd_.fillRect(ir, QuickDraw::PAT_BLACK);
                qd_.state().txMode = srcBic;
            } else {
                qd_.state().txMode = srcOr;
            }
            // Checkmark on active View mode
            if (openMenu_ == 3 && ((i == 0 && !listView_) || (i == 1 && listView_))) {
                qd_.drawStringAt(static_cast<int16_t>(r.left + 4), static_cast<int16_t>(y + 12), std::string(1, static_cast<char>(CHAR_CHECK_MARK)));
            }
            qd_.drawStringAt(static_cast<int16_t>(r.left + 16), static_cast<int16_t>(y + 12), m.items[i]);
            qd_.state().txMode = srcOr;
            y += 16;
        }
    }
}

void MacDesktop::renderContextMenu() {
    if (!contextMenu_.open || contextMenu_.items.empty()) return;

    int totalH = 4;
    for (const auto& it : contextMenu_.items) {
        totalH += 16;
        if (it.separatorAfter) totalH += 7;
    }

    MacRect r = {static_cast<int16_t>(contextMenu_.y),
                 static_cast<int16_t>(contextMenu_.x),
                 static_cast<int16_t>(contextMenu_.y + totalH),
                 static_cast<int16_t>(contextMenu_.x + contextMenu_.width)};
    // Classic Mac OS drop shadow
    qd_.fillRect({static_cast<int16_t>(r.top + 2), r.right,
                  static_cast<int16_t>(r.bottom + 2), static_cast<int16_t>(r.right + 2)}, QuickDraw::PAT_BLACK);
    qd_.fillRect({r.bottom, static_cast<int16_t>(r.left + 2),
                  static_cast<int16_t>(r.bottom + 2), static_cast<int16_t>(r.right + 2)}, QuickDraw::PAT_BLACK);
    qd_.fillRect(r, QuickDraw::PAT_WHITE);
    qd_.frameRect(r);

    qd_.state().txFont = FONT_CHICAGO;
    int y = r.top + 2;
    for (size_t i = 0; i < contextMenu_.items.size(); ++i) {
        const auto& it = contextMenu_.items[i];
        MacRect ir = {static_cast<int16_t>(y), static_cast<int16_t>(r.left + 1),
                      static_cast<int16_t>(y + 16), static_cast<int16_t>(r.right - 1)};
        bool hov = (static_cast<int>(i) == contextMenu_.hoverIndex) && it.enabled;
        if (hov) {
            if (qd_.colorMode()) qd_.fillRectRGB(ir, {42, 86, 178});
            else qd_.fillRect(ir, QuickDraw::PAT_BLACK);
            qd_.state().txMode = srcBic;
            qd_.drawStringAt(static_cast<int16_t>(r.left + 12), static_cast<int16_t>(y + 11), it.label);
            qd_.state().txMode = srcOr;
        } else if (!it.enabled) {
            if (qd_.colorMode()) {
                qd_.state().txMode = srcOr;
                qd_.setForeColor({140, 140, 140});
                qd_.drawStringAt(static_cast<int16_t>(r.left + 12), static_cast<int16_t>(y + 11), it.label);
                qd_.setForeColor({0, 0, 0});
            } else {
                qd_.state().txMode = srcOr;
                qd_.drawStringAt(static_cast<int16_t>(r.left + 12), static_cast<int16_t>(y + 11), it.label);
                qd_.fillRect(ir, QuickDraw::PAT_LTGRAY);
            }
        } else {
            qd_.state().txMode = srcOr;
            qd_.drawStringAt(static_cast<int16_t>(r.left + 12), static_cast<int16_t>(y + 11), it.label);
        }
        y += 16;
        if (it.separatorAfter) {
            qd_.fillRect({static_cast<int16_t>(y + 3), static_cast<int16_t>(r.left + 1),
                          static_cast<int16_t>(y + 4), static_cast<int16_t>(r.right - 1)}, QuickDraw::PAT_GRAY);
            y += 7;
        }
    }
}

void MacDesktop::renderDesktopIcons() {
    qd_.state().txFont = FONT_GENEVA;
    for (const auto& ic : desktopIcons_) {
        if (qd_.colorMode()) {
            const char* const* art = (ic.iconKind == 0) ? colorArtHardDisk()
                                   : (ic.iconKind == 1 ? colorArtTrash() : colorArtFloppy());
            qd_.drawColorIcon32(art, ic.x, ic.y, ic.selected);
        } else {
            const Icon32& bmp = (ic.iconKind == 0) ? iconHardDisk()
                              : (ic.iconKind == 1 ? iconTrash() : iconFloppy());
            qd_.drawIcon32(bmp.img, bmp.mask, ic.x, ic.y, ic.selected);
        }

        int lw = BitmapFonts::stringWidth(FONT_GENEVA, ic.label);
        int lx = ic.x + 16 - lw / 2;
        int ly = ic.y + 34;
        MacRect lblR = {static_cast<int16_t>(ly), static_cast<int16_t>(lx - 3),
                        static_cast<int16_t>(ly + 11), static_cast<int16_t>(lx + lw + 3)};
        if (ic.selected) {
            if (qd_.colorMode()) qd_.fillRectRGB(lblR, {42, 86, 178});
            else qd_.fillRect(lblR, QuickDraw::PAT_BLACK);
            qd_.state().txMode = srcBic;
            qd_.drawStringAt(static_cast<int16_t>(lx), static_cast<int16_t>(ly + 8), ic.label);
            qd_.state().txMode = srcOr;
        } else {
            qd_.fillRect(lblR, QuickDraw::PAT_WHITE);
            qd_.state().txMode = srcOr;
            qd_.drawStringAt(static_cast<int16_t>(lx), static_cast<int16_t>(ly + 8), ic.label);
        }
    }
}

void MacDesktop::renderWindow(const DeskWindow& w, bool active) {
    qd_.resetClip();
    qd_.setOrigin(0, 0);

    // Calculator has the iconic classic black rounded Desk Accessory title bar!
    if (w.kind == DeskWinKind::Calculator) {
        MacRect full = {static_cast<int16_t>(w.rect.top - 18), w.rect.left, w.rect.bottom, w.rect.right};
        qd_.fillRoundRect({static_cast<int16_t>(full.top + 2), static_cast<int16_t>(full.left + 2),
                           static_cast<int16_t>(full.bottom + 2), static_cast<int16_t>(full.right + 2)}, 12, 12, QuickDraw::PAT_GRAY);
        qd_.fillRoundRect(full, 12, 12, QuickDraw::PAT_BLACK);
        // Close box on black bar
        MacRect cb = {static_cast<int16_t>(full.top + 4), static_cast<int16_t>(full.left + 9),
                      static_cast<int16_t>(full.top + 14), static_cast<int16_t>(full.left + 19)};
        qd_.fillRect(cb, QuickDraw::PAT_WHITE);
        qd_.frameRect({static_cast<int16_t>(cb.top + 1), static_cast<int16_t>(cb.left + 1),
                       static_cast<int16_t>(cb.bottom - 1), static_cast<int16_t>(cb.right - 1)});
        qd_.state().txFont = FONT_CHICAGO;
        qd_.state().txMode = srcBic;
        qd_.drawCenteredString({full.top, full.left, w.rect.top, full.right}, w.title);
        qd_.state().txMode = srcOr;
    } else {
        bool hasGrow = windowHasGrowBox(w);
        qd_.drawWindowFrame(w.rect, w.title, active, w.hasClose, hasGrow, w.hasZoom, w.shaded);
    }

    if (w.shaded) {
        qd_.resetClip();
        qd_.setOrigin(0, 0);
        return;
    }

    // Clip to window content area and set origin to window top-left
    bool hasGrow = windowHasGrowBox(w);
    int rightInset = hasGrow ? 16 : (w.kind == DeskWinKind::Stickies ? 14 : 1);
    int botInset   = hasGrow ? 16 : 1;
    MacRect clip = {
        static_cast<int16_t>(std::max<int>(20, w.rect.top + 1)),
        static_cast<int16_t>(std::max<int>(0, w.rect.left + 1)),
        static_cast<int16_t>(std::min<int>(qd_.screenHeight(), w.rect.bottom - botInset)),
        static_cast<int16_t>(std::min<int>(qd_.screenWidth(), w.rect.right - rightInset))
    };
    qd_.setClipRect(clip);
    qd_.setOrigin(w.rect.left, w.rect.top);

    switch (w.kind) {
        case DeskWinKind::FinderHD:
        case DeskWinKind::FinderVolume:
            renderFinderWindow(w, active);
            break;
        case DeskWinKind::MacPaint:
            renderMacPaint(w);
            break;
        case DeskWinKind::TeachText:
            renderTeachText(w, active);
            break;
        case DeskWinKind::Calculator:
            renderCalculator(w);
            break;
        case DeskWinKind::Puzzle:
            renderPuzzle(w);
            break;
        case DeskWinKind::NotePad:
            renderNotePad(w, active);
            break;
        case DeskWinKind::Stickies:
            renderStickies(w, active);
            break;
        case DeskWinKind::WebBrowser:
            renderWebBrowser(w, active);
            break;
        case DeskWinKind::ControlPanel:
            renderControlPanel(w);
            break;
        case DeskWinKind::AboutMac:
            renderAboutMac(w);
            break;
    }

    qd_.resetClip();
    qd_.setOrigin(0, 0);

    // Draw live interactive Mac OS 7.5.5 vertical & horizontal scrollbars cleanly around the grow box!
    if (windowHasVScrollBar(w)) {
        int sPos = 0, maxS = 0, pageS = 1;
        getWindowScrollMetrics(w, sPos, maxS, pageS);
        qd_.drawVScrollBar(windowVScrollRect(w), sPos, maxS, pageS, active);
    }
    if (windowHasHScrollBar(w)) {
        int hPos = 0, maxHS = 0, hPage = 1;
        getWindowHScrollMetrics(w, hPos, maxHS, hPage);
        qd_.drawHScrollBar(windowHScrollRect(w), hPos, maxHS, hPage, active);
    }
}

void MacDesktop::renderFinderWindow(const DeskWindow& w, bool active) {
    (void)active;
    int width = w.rect.width();
    int itemCount = (w.kind == DeskWinKind::FinderHD)
        ? static_cast<int>(hdItems_.size())
        : (w.volumeIndex >= 0 && w.volumeIndex < static_cast<int>(mountedVolumes_.size())
           ? static_cast<int>(mountedVolumes_[w.volumeIndex].files.size()) : 0);

    // Classic Finder info bar below title bar
    qd_.penNormal();
    qd_.state().txFont = FONT_GENEVA;
    qd_.state().txMode = srcOr;
    char hdr[96];
    if (w.kind == DeskWinKind::FinderHD) {
        std::snprintf(hdr, sizeof(hdr), "%d items       3.4 MB in disk       640 K available", itemCount);
    } else {
        const auto& mv = mountedVolumes_[w.volumeIndex];
        std::snprintf(hdr, sizeof(hdr), "%d items       %s (%u K)", itemCount, mv.format.c_str(), mv.totalBytes / 1024);
    }
    qd_.drawCenteredString({0, 0, 17, static_cast<int16_t>(width - 16)}, hdr);
    qd_.moveTo(0, 17); qd_.lineTo(static_cast<int16_t>(width - 16), 17);
    qd_.moveTo(0, 19); qd_.lineTo(static_cast<int16_t>(width - 16), 19);

    // Clip scrollable file area strictly below the 20px Finder info bar
    MacRect savedClip = qd_.state().clipRect;
    MacRect bodyClip = savedClip;
    bodyClip.top = std::max(bodyClip.top, static_cast<int16_t>(w.rect.top + 20));
    qd_.setClipRect(bodyClip);

    auto drawEntry = [&](int idx, const std::string& name, int iconType, const std::string& kindLabel) {
        bool sel = (w.selectedItem == idx);
        if (!listView_) {
            int cols = std::max(1, (width - 24) / 92);
            int col = idx % cols;
            int row = idx / cols;
            int ix = 32 + col * 92;
            int iy = 30 + row * 64 - w.scrollY;
            if (iy + 52 < 18 || iy > w.rect.height() - 14) return;

            if (qd_.colorMode()) {
                const char* const* art = (iconType == 1) ? colorArtPaintApp()
                                       : (iconType == 2) ? colorArtDocument()
                                       : (iconType == 3) ? colorArt68kChip()
                                       : colorArtAppDiamond();
                qd_.drawColorIcon32(art, ix, iy, sel);
            } else {
                const Icon32& bmp = (iconType == 1) ? iconPaintApp()
                                  : (iconType == 2) ? iconDocument()
                                  : (iconType == 3) ? icon68kChip()
                                  : iconAppDiamond();
                qd_.drawIcon32(bmp.img, bmp.mask, ix, iy, sel);
            }

            int lw = BitmapFonts::stringWidth(FONT_GENEVA, name);
            int lx = ix + 16 - lw / 2;
            int ly = iy + 34;
            MacRect lr = {static_cast<int16_t>(ly), static_cast<int16_t>(lx - 2),
                          static_cast<int16_t>(ly + 11), static_cast<int16_t>(lx + lw + 2)};
            if (sel) {
                if (qd_.colorMode()) qd_.fillRectRGB(lr, {42, 86, 178});
                else qd_.fillRect(lr, QuickDraw::PAT_BLACK);
                qd_.state().txMode = srcBic;
                qd_.drawStringAt(static_cast<int16_t>(lx), static_cast<int16_t>(ly + 8), name);
                qd_.state().txMode = srcOr;
            } else {
                qd_.drawStringAt(static_cast<int16_t>(lx), static_cast<int16_t>(ly + 8), name);
            }
        } else {
            int ry = 24 + idx * 16 - w.scrollY;
            if (ry + 16 < 18 || ry > w.rect.height() - 14) return;
            MacRect rowR = {static_cast<int16_t>(ry), 2, static_cast<int16_t>(ry + 15), static_cast<int16_t>(width - 18)};
            if (sel) {
                qd_.fillRect(rowR, QuickDraw::PAT_BLACK);
                qd_.state().txMode = srcBic;
            }
            qd_.drawStringAt(static_cast<int16_t>(14 - w.scrollX), static_cast<int16_t>(ry + 11), name);
            qd_.drawStringAt(static_cast<int16_t>(190 - w.scrollX), static_cast<int16_t>(ry + 11), kindLabel);
            qd_.state().txMode = srcOr;
        }
    };

    if (w.kind == DeskWinKind::FinderHD) {
        for (size_t i = 0; i < hdItems_.size(); ++i) {
            const char* kindStr = (hdItems_[i].iconType == 3) ? "68000 Application"
                                : (hdItems_[i].iconType == 2) ? "Text Document" : "Application";
            drawEntry(static_cast<int>(i), hdItems_[i].name, hdItems_[i].iconType, kindStr);
        }
    } else if (w.volumeIndex >= 0 && w.volumeIndex < static_cast<int>(mountedVolumes_.size())) {
        const auto& mv = mountedVolumes_[w.volumeIndex];
        for (size_t i = 0; i < mv.files.size(); ++i) {
            const auto& f = mv.files[i];
            bool isApp = f.executable || (f.fileType == fourCC("APPL"));
            drawEntry(static_cast<int>(i), f.name, isApp ? 3 : 2,
                      isApp ? "68000 Application (+x)" : fourCCToString(f.fileType));
        }
    }
    qd_.setClipRect(savedClip);
}

void MacDesktop::renderMacPaint(const DeskWindow& w) {
    (void)w;
    qd_.penNormal();
    // Left tool palette (2 cols x 5 rows, 20x20 cells at x=4, y=6)
    static const char* toolShort[10] = {"P","B","S","/","[]","[#]","()","(#)","F","E"};
    for (int i = 0; i < 10; ++i) {
        int col = i % 2;
        int row = i / 2;
        MacRect tr = {static_cast<int16_t>(6 + row * 22), static_cast<int16_t>(4 + col * 20),
                      static_cast<int16_t>(26 + row * 22), static_cast<int16_t>(24 + col * 20)};
        bool sel = (static_cast<int>(paintTool_) == i);
        qd_.fillRect(tr, sel ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        qd_.frameRect(tr);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = sel ? srcBic : srcOr;
        qd_.drawCenteredString(tr, toolShort[i]);
        qd_.state().txMode = srcOr;
    }

    // Undo & Clear buttons below tools
    qd_.drawButton({122, 4, 140, 44}, "Undo", false, false);
    qd_.drawButton({144, 4, 162, 44}, "Clr", false, false);

    // Canvas frame at (48, 4) size 290x180
    MacRect cv = {4, 48, static_cast<int16_t>(4 + PAINT_H), static_cast<int16_t>(48 + PAINT_W)};
    qd_.frameRect({static_cast<int16_t>(cv.top - 1), static_cast<int16_t>(cv.left - 1),
                   static_cast<int16_t>(cv.bottom + 1), static_cast<int16_t>(cv.right + 1)});
    for (int y = 0; y < PAINT_H; ++y) {
        for (int x = 0; x < PAINT_W; ++x) {
            uint8_t val = paintCanvas_[static_cast<size_t>(y * PAINT_W + x)];
            if (val != 0) {
                if (qd_.colorMode()) {
                    qd_.setPixelRGBGlobal(48 + x + qd_.state().origin.h, 4 + y + qd_.state().origin.v,
                                          QuickDraw::macColor(val));
                } else {
                    qd_.plotPixelLocal(48 + x, 4 + y, QuickDraw::PAT_BLACK, patCopy);
                }
            }
        }
    }

    // Bottom palette strip: 12 Classic Mac Colors in Color Mode, or 12 QuickDraw patterns in Mono Mode!
    static const int kPaintColors[12] = {1, 8, 7, 6, 5, 3, 10, 2, 9, 4, 13, 0};
    for (int i = 0; i < 12; ++i) {
        MacRect pr = {189, static_cast<int16_t>(48 + i * 24), 205, static_cast<int16_t>(70 + i * 24)};
        if (qd_.colorMode()) {
            qd_.fillRectRGB(pr, QuickDraw::macColor(kPaintColors[i]));
        } else {
            qd_.fillRect(pr, QuickDraw::pattern(i));
        }
        qd_.frameRect(pr);
        bool selected = qd_.colorMode() ? (paintColorIdx_ == kPaintColors[i]) : (paintPatIdx_ == i);
        if (selected) {
            qd_.frameRect({static_cast<int16_t>(pr.top - 2), static_cast<int16_t>(pr.left - 2),
                           static_cast<int16_t>(pr.bottom + 2), static_cast<int16_t>(pr.right + 2)});
        }
    }
    // Active color/pattern preview box bottom-left
    MacRect curP = {186, 6, 206, 42};
    if (qd_.colorMode()) qd_.fillRectRGB(curP, QuickDraw::macColor(paintColorIdx_));
    else qd_.fillRect(curP, QuickDraw::pattern(paintPatIdx_));
    qd_.frameRect(curP);
}

void MacDesktop::renderTeachText(const DeskWindow& w, bool active) {
    int width = w.rect.width();
    qd_.penNormal();
    // Font switcher toolbar at top (18px)
    qd_.fillRect({0, 0, 19, static_cast<int16_t>(width)}, QuickDraw::PAT_LTGRAY);
    qd_.moveTo(0, 19); qd_.lineTo(static_cast<int16_t>(width), 19);
    const char* fnames[3] = {"Chicago", "Geneva", "Monaco"};
    const int16_t fids[3] = {FONT_CHICAGO, FONT_GENEVA, FONT_MONACO};
    for (int i = 0; i < 3; ++i) {
        MacRect br = {2, static_cast<int16_t>(6 + i * 62), 17, static_cast<int16_t>(64 + i * 62)};
        bool sel = (textFont_ == fids[i]);
        qd_.fillRect(br, sel ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        qd_.frameRect(br);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = sel ? srcBic : srcOr;
        qd_.drawCenteredString(br, fnames[i]);
        qd_.state().txMode = srcOr;
    }

    // Text rendering with word/line wrap, vertical scroll offset & blinking caret
    MacRect savedClip = qd_.state().clipRect;
    MacRect textClip = savedClip;
    textClip.top = std::max(textClip.top, static_cast<int16_t>(w.rect.top + 20));
    qd_.setClipRect(textClip);

    qd_.state().txFont = textFont_;
    qd_.state().txMode = srcOr;
    int lh = BitmapFonts::lineHeight(textFont_) + 1;
    int ascent = BitmapFonts::fontAscent(textFont_);
    int x = 8;
    int y = 24 + ascent - w.scrollY;
    int maxX = width - 24;
    int visBottom = w.rect.height() - 16;

    for (size_t i = 0; i <= textDoc_.size(); ++i) {
        if (i == textCursor_ && active && ((frameCount_ / 20) & 1) == 0) {
            if (y >= 16 && y - ascent <= visBottom) {
                qd_.moveTo(static_cast<int16_t>(x), static_cast<int16_t>(y - ascent));
                qd_.lineTo(static_cast<int16_t>(x), static_cast<int16_t>(y + 2));
            }
        }
        if (i == textDoc_.size()) break;
        char ch = textDoc_[i];
        if (ch == '\n') {
            x = 8;
            y += lh;
            continue;
        }
        int cw = BitmapFonts::charWidth(textFont_, static_cast<uint8_t>(ch));
        if (x + cw > maxX) {
            x = 8;
            y += lh;
        }
        if (y >= 16 && y - ascent <= visBottom) {
            qd_.moveTo(static_cast<int16_t>(x), static_cast<int16_t>(y));
            qd_.drawChar(static_cast<uint8_t>(ch));
        }
        x += cw;
    }
    qd_.setClipRect(savedClip);
}

void MacDesktop::renderCalculator(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();
    // Classic Mac Calculator dark stippled body
    qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_DKGRAY);

    // LCD display box at top
    MacRect disp = {8, 10, 30, static_cast<int16_t>(width - 10)};
    qd_.fillRect(disp, QuickDraw::PAT_WHITE);
    qd_.frameRect(disp);
    qd_.state().txFont = FONT_CHICAGO;
    qd_.state().txMode = srcOr;
    int dw = BitmapFonts::stringWidth(FONT_CHICAGO, calcDisplay_);
    qd_.drawStringAt(static_cast<int16_t>(disp.right - dw - 6), 23, calcDisplay_);

    // 4x5 Classic Mac Calculator keys
    static const char* keys[5][4] = {
        {"C", "E", "=", "*"},
        {"7", "8", "9", "/"},
        {"4", "5", "6", "-"},
        {"1", "2", "3", "+"},
        {"0", "0", ".", "="}
    };
    for (int r = 0; r < 5; ++r) {
        for (int c = 0; c < 4; ++c) {
            if (r == 4 && c == 1) continue; // Wide '0' key
            int bx = 10 + c * 28;
            int by = 38 + r * 26;
            int bw = (r == 4 && c == 0) ? 50 : 22;
            int bh = 20;
            MacRect kr = {static_cast<int16_t>(by), static_cast<int16_t>(bx),
                          static_cast<int16_t>(by + bh), static_cast<int16_t>(bx + bw)};
            // Crisp 2px key shadow
            qd_.fillRect({static_cast<int16_t>(kr.top + 2), kr.right, static_cast<int16_t>(kr.bottom + 2), static_cast<int16_t>(kr.right + 2)}, QuickDraw::PAT_BLACK);
            qd_.fillRect({kr.bottom, static_cast<int16_t>(kr.left + 2), static_cast<int16_t>(kr.bottom + 2), static_cast<int16_t>(kr.right + 2)}, QuickDraw::PAT_BLACK);
            qd_.fillRect(kr, QuickDraw::PAT_WHITE);
            qd_.frameRect(kr);
            qd_.drawCenteredString(kr, keys[r][c]);
        }
    }
}

void MacDesktop::renderPuzzle(const DeskWindow& w) {
    (void)w;
    qd_.penNormal();
    qd_.fillRect({0, 0, 170, 148}, QuickDraw::PAT_LTGRAY);
    MacRect board = {10, 14, 130, 134};
    qd_.fillRect(board, QuickDraw::PAT_DKGRAY);
    qd_.frameRect(board);

    qd_.state().txFont = FONT_CHICAGO;
    for (int i = 0; i < 16; ++i) {
        int val = puzzleTiles_[i];
        if (val == 0) continue;
        int r = i / 4;
        int c = i % 4;
        MacRect tr = {static_cast<int16_t>(11 + r * 30), static_cast<int16_t>(15 + c * 30),
                      static_cast<int16_t>(39 + r * 30), static_cast<int16_t>(43 + c * 30)};
        qd_.fillRect(tr, QuickDraw::PAT_WHITE);
        qd_.frameRect(tr);
        qd_.drawCenteredString(tr, std::to_string(val));
    }

    qd_.state().txFont = FONT_GENEVA;
    char status[48];
    if (puzzleSolved_) std::snprintf(status, sizeof(status), "Solved in %d!", puzzleMoves_);
    else std::snprintf(status, sizeof(status), "Moves: %d", puzzleMoves_);
    qd_.drawStringAt(14, 148, status);
    qd_.drawButton({136, 84, 154, 136}, "Shuffle");
}

void MacDesktop::renderNotePad(const DeskWindow& w, bool active) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();
    qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Classic stacked pages edge at bottom
    qd_.moveTo(0, static_cast<int16_t>(height - 20)); qd_.lineTo(static_cast<int16_t>(width), static_cast<int16_t>(height - 20));
    qd_.moveTo(0, static_cast<int16_t>(height - 4));  qd_.lineTo(static_cast<int16_t>(width), static_cast<int16_t>(height - 4));
    qd_.moveTo(0, static_cast<int16_t>(height - 2));  qd_.lineTo(static_cast<int16_t>(width), static_cast<int16_t>(height - 2));

    // Iconic dog-eared bottom-left page turn triangle!
    int fy = height - 20;
    qd_.moveTo(0, static_cast<int16_t>(fy));
    qd_.lineTo(22, static_cast<int16_t>(fy - 22));
    qd_.lineTo(22, static_cast<int16_t>(fy));
    qd_.moveTo(0, static_cast<int16_t>(fy - 22));
    qd_.lineTo(22, static_cast<int16_t>(fy - 22));

    // Page number centered at bottom
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawCenteredString({static_cast<int16_t>(height - 19), 0, static_cast<int16_t>(height - 5), static_cast<int16_t>(width)},
                           std::to_string(notePage_ + 1) + " of 8");

    // Page text with full cursor support
    const std::string& txt = notePages_[notePage_];
    size_t cur = std::min(noteCursors_[notePage_], txt.size());
    int x = 8, y = 16;
    for (size_t i = 0; i <= txt.size(); ++i) {
        if (i == cur && active && ((frameCount_ / 20) & 1) == 0) {
            qd_.moveTo(static_cast<int16_t>(x), static_cast<int16_t>(y - 7));
            qd_.lineTo(static_cast<int16_t>(x), static_cast<int16_t>(y + 2));
        }
        if (i == txt.size()) break;
        if (txt[i] == '\n') { x = 8; y += 11; continue; }
        int cw = BitmapFonts::charWidth(FONT_GENEVA, static_cast<uint8_t>(txt[i]));
        if (x + cw > width - 8) { x = 8; y += 11; }
        if (y > height - 30) break;
        qd_.moveTo(static_cast<int16_t>(x), static_cast<int16_t>(y));
        qd_.drawChar(static_cast<uint8_t>(txt[i]));
        x += cw;
    }
}

void MacDesktop::renderStickies(const DeskWindow& w, bool active) {
    int width = w.rect.width() - 14;
    int height = w.rect.height();
    qd_.penNormal();
    static const RGBColor kStickyBg[4] = {
        {255, 248, 172}, // Iconic Mac OS 7.5 Pastel Yellow
        {192, 228, 255}, // Pastel Blue
        {198, 248, 198}, // Pastel Green
        {255, 206, 224}  // Pastel Pink
    };
    if (qd_.colorMode()) {
        qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, kStickyBg[stickyColor_ % 4]);
    } else {
        qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);
    }

    // Small color-cycle button in bottom-right corner (left of scrollbar)
    MacRect colBtn = {static_cast<int16_t>(height - 16), static_cast<int16_t>(width - 46),
                      static_cast<int16_t>(height - 4), static_cast<int16_t>(width - 4)};
    qd_.fillRect(colBtn, QuickDraw::PAT_WHITE);
    qd_.frameRect(colBtn);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawCenteredString(colBtn, "Color");

    MacRect savedClip = qd_.state().clipRect;
    MacRect txtClip = savedClip;
    txtClip.bottom = std::min(txtClip.bottom, static_cast<int16_t>(w.rect.bottom - 18));
    qd_.setClipRect(txtClip);

    size_t cur = std::min(stickyCursor_, stickyText_.size());
    int lh = BitmapFonts::lineHeight(FONT_GENEVA) + 1;
    int x = 8, y = 16 - w.scrollY;
    int maxX = width - 8;
    for (size_t i = 0; i <= stickyText_.size(); ++i) {
        if (i == cur && active && ((frameCount_ / 20) & 1) == 0) {
            if (y >= 4 && y <= height - 16) {
                qd_.moveTo(static_cast<int16_t>(x), static_cast<int16_t>(y - 7));
                qd_.lineTo(static_cast<int16_t>(x), static_cast<int16_t>(y + 2));
            }
        }
        if (i == stickyText_.size()) break;
        if (stickyText_[i] == '\n') { x = 8; y += lh; continue; }
        int cw = BitmapFonts::charWidth(FONT_GENEVA, static_cast<uint8_t>(stickyText_[i]));
        if (x + cw > maxX) { x = 8; y += lh; }
        if (y >= 4 && y <= height - 16) {
            qd_.moveTo(static_cast<int16_t>(x), static_cast<int16_t>(y));
            qd_.drawChar(static_cast<uint8_t>(stickyText_[i]));
        }
        x += cw;
    }
    qd_.setClipRect(savedClip);
}

void MacDesktop::renderWebBrowser(const DeskWindow& w, bool active) {
    int vw = w.rect.width() - 16;
    int vh = w.rect.height() - 16;
    auto& web = tb_.webEngine();

    qd_.penNormal();
    // Classic System 7.5 platinum toolbar (42px tall)
    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, 42, static_cast<int16_t>(vw)}, {224, 226, 238});
    else qd_.fillRect({0, 0, 42, static_cast<int16_t>(vw)}, QuickDraw::PAT_LTGRAY);
    qd_.moveTo(0, 42); qd_.lineTo(static_cast<int16_t>(vw), 42);

    // Row 1 Buttons (y=3..19): <, >, Home, MacRepo, JSTest, JS:On/Off, Up, Dn
    auto drawBtn = [&](int x0, int x1, const std::string& lbl, bool lit = false) {
        MacRect br = {3, static_cast<int16_t>(x0), 19, static_cast<int16_t>(x1)};
        if (qd_.colorMode()) qd_.fillRectRGB(br, lit ? RGBColor{188, 214, 248} : RGBColor{246, 246, 252});
        else qd_.fillRect(br, QuickDraw::PAT_WHITE);
        qd_.frameRect(br);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawCenteredString(br, lbl);
    };
    drawBtn(4,   24,  "<");
    drawBtn(26,  46,  ">");
    drawBtn(50,  84,  "Home");
    drawBtn(88,  142, "MacRepo");
    drawBtn(146, 192, "JS Test");
    drawBtn(196, 242, web.jsEnabled() ? "JS:On" : "JS:Off", web.jsEnabled());
    drawBtn(vw - 56, vw - 30, "Up");
    drawBtn(vw - 28, vw - 4,  "Dn");

    // Row 2 URL Bar (y=22..38) + Go button
    MacRect urlBox = {22, 4, 38, static_cast<int16_t>(vw - 36)};
    qd_.fillRect(urlBox, QuickDraw::PAT_WHITE);
    qd_.frameRect(urlBox);
    if (webUrlFocused_ && qd_.colorMode()) {
        qd_.setForeColor({44, 92, 196});
        qd_.frameRect({21, 3, 39, static_cast<int16_t>(vw - 35)});
        qd_.setForeColor({0, 0, 0});
    }
    qd_.state().txFont = FONT_GENEVA;
    std::string shownUrl = webUrlInput_;
    size_t ucur = std::min(webUrlCursor_, shownUrl.size());
    if (webUrlFocused_ && active && ((frameCount_ / 20) & 1) == 0) {
        shownUrl.insert(ucur, 1, '|');
    }
    int maxChars = std::max(10, (urlBox.width() - 8) / 5);
    if (static_cast<int>(shownUrl.size()) > maxChars) {
        shownUrl = shownUrl.substr(shownUrl.size() - static_cast<size_t>(maxChars));
    }
    qd_.drawStringAt(8, 33, shownUrl);

    MacRect goBtn = {22, static_cast<int16_t>(vw - 32), 38, static_cast<int16_t>(vw - 4)};
    if (qd_.colorMode()) qd_.fillRectRGB(goBtn, {204, 218, 244});
    else qd_.fillRect(goBtn, QuickDraw::PAT_WHITE);
    qd_.frameRect(goBtn);
    qd_.drawCenteredString(goBtn, "Go");

    // Page viewport (43 .. vh - 16)
    MacRect vp = {43, 2, static_cast<int16_t>(vh - 16), static_cast<int16_t>(vw - 2)};
    web.render(vp);

    // Bottom browser status strip
    MacRect stR = {static_cast<int16_t>(vh - 15), 0, static_cast<int16_t>(vh), static_cast<int16_t>(vw)};
    if (qd_.colorMode()) qd_.fillRectRGB(stR, {228, 230, 240});
    else qd_.fillRect(stR, QuickDraw::PAT_WHITE);
    qd_.moveTo(0, static_cast<int16_t>(vh - 15)); qd_.lineTo(static_cast<int16_t>(vw), static_cast<int16_t>(vh - 15));
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(6, static_cast<int16_t>(vh - 4), web.statusText());
}

void MacDesktop::renderControlStrip() {
    qd_.resetClip();
    qd_.setOrigin(0, 0);
    qd_.penNormal();

    int stripH = 22;
    int top = qd_.screenHeight() - stripH - 4;
    int stripW = controlStripExpanded_ ? 310 : 24;
    MacRect r = {static_cast<int16_t>(top), 0, static_cast<int16_t>(top + stripH), static_cast<int16_t>(stripW)};

    // Drop shadow
    qd_.fillRect({static_cast<int16_t>(r.top + 1), r.right, static_cast<int16_t>(r.bottom + 1), static_cast<int16_t>(r.right + 1)}, QuickDraw::PAT_BLACK);
    qd_.fillRect({r.bottom, 0, static_cast<int16_t>(r.bottom + 1), static_cast<int16_t>(r.right + 1)}, QuickDraw::PAT_BLACK);

    if (qd_.colorMode()) qd_.fillRectRGB(r, {218, 220, 232});
    else qd_.fillRect(r, QuickDraw::PAT_WHITE);
    qd_.frameRect(r);

    qd_.state().txFont = FONT_GENEVA;
    if (controlStripExpanded_) {
        const char* labels[6] = {
            qd_.colorMode() ? "Color" : "Mono",
            "Desk",
            "Sticky",
            "Web",
            "7.5.5",
            qd_.hiResMode() ? "HiRes" : "512px"
        };
        for (int i = 0; i < 6; ++i) {
            MacRect cell = {static_cast<int16_t>(top + 3), static_cast<int16_t>(4 + i * 48),
                            static_cast<int16_t>(top + stripH - 3), static_cast<int16_t>(48 + i * 48)};
            bool lit = (i == 0 && qd_.colorMode()) || (i == 5 && qd_.hiResMode());
            if (qd_.colorMode()) qd_.fillRectRGB(cell, lit ? RGBColor{188, 212, 246} : RGBColor{240, 242, 248});
            else qd_.fillRect(cell, QuickDraw::PAT_WHITE);
            qd_.frameRect(cell);
            qd_.drawCenteredString(cell, labels[i]);
        }
    }

    // Collapse/expand tab at right end of Control Strip
    MacRect tab = {static_cast<int16_t>(top + 2), static_cast<int16_t>(stripW - 18),
                   static_cast<int16_t>(top + stripH - 2), static_cast<int16_t>(stripW - 2)};
    if (qd_.colorMode()) qd_.fillRectRGB(tab, {188, 192, 212});
    qd_.frameRect(tab);
    qd_.drawCenteredString(tab, controlStripExpanded_ ? "<" : ">");
}

void MacDesktop::renderControlPanel(const DeskWindow& w) {
    (void)w;
    qd_.penNormal();
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(14, 20, "Desktop Pattern:");

    // 16 clickable classic pattern swatches (8x2 grid)
    for (int i = 0; i < 16; ++i) {
        int col = i % 8;
        int row = i / 8;
        MacRect r = {static_cast<int16_t>(28 + row * 28), static_cast<int16_t>(14 + col * 32),
                     static_cast<int16_t>(50 + row * 28), static_cast<int16_t>(40 + col * 32)};
        if (qd_.colorMode()) {
            RGBColor fg, bg;
            desktopPatternColors(i, fg, bg);
            qd_.fillPatternColor(r, QuickDraw::pattern(i), fg, bg);
        } else {
            qd_.fillRect(r, QuickDraw::pattern(i));
        }
        qd_.frameRect(r);
        if (i == deskPatternIdx_) {
            qd_.frameRect({static_cast<int16_t>(r.top - 2), static_cast<int16_t>(r.left - 2),
                           static_cast<int16_t>(r.bottom + 2), static_cast<int16_t>(r.right + 2)});
        }
    }

    qd_.moveTo(10, 88); qd_.lineTo(270, 88);
    qd_.drawCheckbox(14, 94, "Color Macintosh (Mac II)", qd_.colorMode());
    qd_.drawCheckbox(14, 112, "High-Resolution Mode (1024x684)", qd_.hiResMode());

    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(14, 138, "CPU: Motorola 68000 (24-bit addressing)");
    qd_.drawStringAt(14, 151, "ROM: Clean-Room HLE Toolbox (No Apple ROM)");
    char dispInfo[96];
    std::snprintf(dispInfo, sizeof(dispInfo), "Display: %d x %d %s",
                  qd_.screenWidth(), qd_.screenHeight(),
                  qd_.colorMode() ? "Color QuickDraw" : "1-bit Mono");
    qd_.drawStringAt(14, 164, dispInfo);
}

void MacDesktop::renderAboutMac(const DeskWindow& w) {
    (void)w;
    qd_.penNormal();
    qd_.drawMacOSLogo32(18, 14);
    qd_.state().txFont = FONT_CHICAGO;
    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(64, 26, "Mac OS 7.5.5");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(64, 42, qd_.colorMode()
        ? "System Software 7.5.5 (Color QuickDraw HLE)"
        : "System Software 7.5.5 (1-bit Monochrome HLE)");
    qd_.drawStringAt(64, 56, "Motorola 68000 CPU + Built-in Toolbox ROM");

    qd_.moveTo(12, 72); qd_.lineTo(298, 72);

    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(16, 90, "Built-in Memory: 4,096 K");
    qd_.drawStringAt(16, 106, "System Software 7.5.5: 640 K");
    MacRect bar = {96, 174, 108, 288};
    qd_.frameRect(bar);
    if (qd_.colorMode()) {
        qd_.fillRectRGB({98, 176, 106, 224}, {136, 174, 232});
        qd_.fillRectRGB({98, 176, 106, 200}, { 44,  92, 192});
    } else {
        qd_.fillRect({98, 176, 106, 224}, QuickDraw::PAT_GRAY);
        qd_.fillRect({98, 176, 106, 200}, QuickDraw::PAT_BLACK);
    }

    qd_.drawStringAt(16, 124, "Largest Unused Block: 3,456 K");
    qd_.drawButton({136, 116, 156, 194}, "OK", true);
}

void MacDesktop::executeMenuAction(int menuIdx, int itemIdx) {
    if (menuIdx == 0) { // Apple Menu
        if (itemIdx == 0) openOrFocusWindow(DeskWinKind::AboutMac, "About This Macintosh", {78, 100, 246, 412});
        else if (itemIdx == 2) {
            webUrlInput_ = tb_.webEngine().currentUrl();
            openOrFocusWindow(DeskWinKind::WebBrowser, "MacWeb 7.5 (litehtml + QuickJS)", defaultRectForKind(DeskWinKind::WebBrowser));
        }
        else if (itemIdx == 3) openOrFocusWindow(DeskWinKind::Calculator, "Calculator", {66, 330, 240, 456});
        else if (itemIdx == 4) openOrFocusWindow(DeskWinKind::NotePad, "Note Pad", {84, 150, 266, 356});
        else if (itemIdx == 5) openOrFocusWindow(DeskWinKind::Puzzle, "Puzzle", {74, 184, 240, 332});
        else if (itemIdx == 6) openOrFocusWindow(DeskWinKind::Stickies, "Stickies", {96, 270, 244, 466});
        else if (itemIdx == 7) openOrFocusWindow(DeskWinKind::TeachText, "SimpleText - " + textDocTitle_, defaultRectForKind(DeskWinKind::TeachText));
        else if (itemIdx == 9) openOrFocusWindow(DeskWinKind::ControlPanel, "Control Panels", defaultRectForKind(DeskWinKind::ControlPanel));
    } else if (menuIdx == 1) { // File Menu
        if (itemIdx == 0) {
            textDocTitle_ = "Untitled";
            textDoc_.clear();
            textDocHostPath_.clear();
            textDocVolumeIdx_ = -1;
            textCursor_ = 0;
            openOrFocusWindow(DeskWinKind::TeachText, "SimpleText - Untitled", defaultRectForKind(DeskWinKind::TeachText));
        } else if (itemIdx == 1) {
            if (auto* tw = topWindow()) {
                if (tw->kind == DeskWinKind::FinderHD && tw->selectedItem >= 0 && tw->selectedItem < static_cast<int>(hdItems_.size())) {
                    launchHDItem(hdItems_[tw->selectedItem]);
                }
            }
        } else if (itemIdx == 2) {
            if (auto* tw = topWindow()) closeWindow(tw->id);
        } else if (itemIdx == 4) {
            launchBuiltin68kApp("bounce");
        } else if (itemIdx == 5) {
            launchBuiltin68kApp("qd");
        }
    } else if (menuIdx == 2) { // Edit Menu
        if (itemIdx == 2) {
            cutToHostClipboard();
        } else if (itemIdx == 3) {
            copyToHostClipboard();
        } else if (itemIdx == 4) {
            pasteFromHostClipboard();
        } else if (auto* tw = topWindow()) {
            if (tw->kind == DeskWinKind::MacPaint) {
                if (itemIdx == 0) paintCanvas_ = paintUndo_;
                else if (itemIdx == 5) { paintUndo_ = paintCanvas_; std::fill(paintCanvas_.begin(), paintCanvas_.end(), 0); }
            } else if (tw->kind == DeskWinKind::TeachText && itemIdx == 5) {
                textDoc_.clear();
                textCursor_ = 0;
            } else if (tw->kind == DeskWinKind::NotePad && itemIdx == 5) {
                notePages_[notePage_].clear();
                noteCursors_[notePage_] = 0;
            } else if (tw->kind == DeskWinKind::Stickies && itemIdx == 5) {
                stickyText_.clear();
                stickyCursor_ = 0;
            }
        }
    } else if (menuIdx == 3) { // View Menu
        if (itemIdx == 0) listView_ = false;
        else if (itemIdx == 1) listView_ = true;
    } else if (menuIdx == 4) { // Label Menu (System 7.5.5)
        const char* lblNames[5] = {"None", "Essential", "Hot", "Cool", "Personal"};
        if (itemIdx >= 0 && itemIdx < 5) {
            showToast(std::string("Label set to: ") + lblNames[itemIdx]);
        }
    } else if (menuIdx == 5) { // Special Menu
        if (itemIdx == 0) {
            repositionDesktopIconsForScreen();
            showToast("Desktop cleaned up.");
        } else if (itemIdx == 1) {
            showToast("The Trash is empty.");
            if (onBeep) onBeep();
        } else if (itemIdx == 3) {
            reset(false);
        }
    }
}

void MacDesktop::launchHDItem(const HDItem& item) {
    if (item.actionId == "web_os") {
        webUrlInput_ = tb_.webEngine().currentUrl();
        openOrFocusWindow(DeskWinKind::WebBrowser, "MacWeb 7.5 (litehtml + QuickJS)", defaultRectForKind(DeskWinKind::WebBrowser));
    } else if (item.actionId == "macpaint") {
        openOrFocusWindow(DeskWinKind::MacPaint, "MacPaint", {52, 66, 266, 412});
    } else if (item.actionId == "teachtext") {
        openOrFocusWindow(DeskWinKind::TeachText, "SimpleText - " + textDocTitle_, defaultRectForKind(DeskWinKind::TeachText));
    } else if (item.actionId == "readme") {
        textDocTitle_ = "Read Me 7.5.5";
        openOrFocusWindow(DeskWinKind::TeachText, "SimpleText - Read Me 7.5.5", defaultRectForKind(DeskWinKind::TeachText));
    } else if (item.actionId == "stickies") {
        openOrFocusWindow(DeskWinKind::Stickies, "Stickies", {96, 270, 244, 466});
    } else if (item.actionId == "controlpanel") {
        openOrFocusWindow(DeskWinKind::ControlPanel, "Control Panels", defaultRectForKind(DeskWinKind::ControlPanel));
    } else if (item.actionId.rfind("68k:", 0) == 0) {
        launchBuiltin68kApp(item.actionId.substr(4));
    }
}

void MacDesktop::launchVolumeFile(const MacFileRecord& f, const MountedVolume* vol) {
    {
        std::string launchMsg;
        if (launchMacAppRecord(f, vol, launchMsg)) {
            showToast(launchMsg);
            return;
        }
    }

    auto tryLaunchRF = [&](const std::vector<uint8_t>& buf) -> bool {
        if (buf.empty()) return false;
        ResourceFork rf;
        if (rf.parse(buf) && rf.find(fourCC("CODE"), 0)) {
            std::string err;
            if (!tb_.launchApplication(f.name, rf, err, vol, f.dataFork, f.creator)) {
                showToast(err);
                if (onBeep) onBeep();
            }
            return true;
        }
        return false;
    };

    if (tryLaunchRF(f.resourceFork)) return;

    // Check archives & disk images BEFORE attempting raw 68000 execution!
    if (!f.dataFork.empty() &&
        (ArchiveExtractor::isArchiveFilename(f.name) || ArchiveExtractor::isArchiveBuffer(f.dataFork, f.name))) {
        std::string msg;
        extractArchiveBuffer(f.dataFork, f.name, msg);
        return;
    }
    if (!f.dataFork.empty()) {
        MountedVolume innerVol;
        std::string innerErr;
        if (DiskLoader::parseHFS(f.dataFork, innerVol) || DiskLoader::parseMFS(f.dataFork, innerVol)) {
            int idx = static_cast<int>(mountedVolumes_.size());
            mountedVolumes_.push_back(std::move(innerVol));
            const auto& mv = mountedVolumes_.back();
            desktopIcons_.push_back({mv.name, qd_.screenWidth() - 56, 98 + idx * 62, 2, idx, false});
            openOrFocusWindow(DeskWinKind::FinderVolume, mv.name, defaultRectForKind(DeskWinKind::FinderVolume), idx);
            showToast("Mounted disk image: " + mv.name);
            return;
        }
    }

    // If marked executable (+x / APPL), also accept raw .rsrc, MacBinary, or raw 68000 machine code!
    if (f.executable || f.fileType == fourCC("APPL")) {
        if (tryLaunchRF(f.dataFork)) return;
        MacFileRecord mb;
        if (DiskLoader::parseMacBinary(f.dataFork, mb) && tryLaunchRF(mb.resourceFork)) return;
        if (f.dataFork.size() >= 8 && std::memcmp(f.dataFork.data(), "Joy!peff", 8) == 0) {
            showToast(f.name + " is a PowerPC-only binary (Joy!peff); ClassicMac runs 68000 apps.");
            return;
        }
        if (f.executable && !f.dataFork.empty()) {
            // Wrap raw 68000 binary bytes into a synthetic CODE 0 / CODE 1 ResourceFork
            ResourceFork synth;
            std::vector<uint8_t> code0 = {
                0x00, 0x00, 0x00, 0x20, // aboveA5
                0x00, 0x00, 0x00, 0x20, // belowA5
                0x00, 0x00, 0x00, 0x08, // jtSize
                0x00, 0x00, 0x00, 0x20, // jtOffset
                0x00, 0x00,             // entry offset 0
                0x3F, 0x3C, 0x00, 0x01, // MOVE.W #1, -(SP)
                0xA9, 0xF0              // _LoadSeg
            };
            std::vector<uint8_t> code1 = {0x00, 0x00, 0x00, 0x01};
            code1.insert(code1.end(), f.dataFork.begin(), f.dataFork.end());
            synth.addResource(fourCC("CODE"), 0, code0);
            synth.addResource(fourCC("CODE"), 1, code1);
            std::string err;
            if (!tb_.launchApplication(f.name, synth, err)) {
                showToast(err);
                if (onBeep) onBeep();
            }
            return;
        }
    }

    if (!f.dataFork.empty() &&
        (ArchiveExtractor::isArchiveFilename(f.name) || ArchiveExtractor::isArchiveBuffer(f.dataFork, f.name))) {
        std::string msg;
        extractArchiveBuffer(f.dataFork, f.name, msg);
        return;
    }
    if (!f.dataFork.empty()) {
        textDocTitle_ = f.name;
        textDocHostPath_ = f.hostPath;
        textDocVolumeIdx_ = -1;
        if (!f.hostPath.empty()) {
            for (size_t vi = 0; vi < mountedVolumes_.size(); ++vi) {
                if (mountedVolumes_[vi].isHostBacked) {
                    for (const auto& mf : mountedVolumes_[vi].files) {
                        if (mf.hostPath == f.hostPath) { textDocVolumeIdx_ = static_cast<int>(vi); break; }
                    }
                }
            }
        }
        textDoc_.assign(reinterpret_cast<const char*>(f.dataFork.data()),
                        std::min<size_t>(f.dataFork.size(), 8192));
        std::replace(textDoc_.begin(), textDoc_.end(), '\r', '\n');
        textCursor_ = 0;
        openOrFocusWindow(DeskWinKind::TeachText, "SimpleText - " + f.name, defaultRectForKind(DeskWinKind::TeachText));
        return;
    }
    showToast("Cannot open " + f.name + " (no CODE or text data)");
}

int MacDesktop::hitTestFinderItem(const DeskWindow& w, int lx, int ly) const {
    int width = w.rect.width();
    int count = (w.kind == DeskWinKind::FinderHD)
        ? static_cast<int>(hdItems_.size())
        : (w.volumeIndex >= 0 && w.volumeIndex < static_cast<int>(mountedVolumes_.size())
           ? static_cast<int>(mountedVolumes_[w.volumeIndex].files.size()) : 0);

    if (!listView_) {
        int cols = std::max(1, (width - 24) / 92);
        for (int i = 0; i < count; ++i) {
            int col = i % cols;
            int row = i / cols;
            int ix = 32 + col * 92;
            int iy = 30 + row * 64 - w.scrollY;
            if (ly >= 20 && lx >= ix - 20 && lx <= ix + 52 && ly >= iy && ly <= iy + 48) {
                return i;
            }
        }
    } else if (ly >= 24) {
        int idx = (ly - 24 + w.scrollY) / 16;
        if (idx >= 0 && idx < count) return idx;
    }
    return -1;
}

void MacDesktop::ejectVolume(int volIdx) {
    if (volIdx < 0 || volIdx >= static_cast<int>(mountedVolumes_.size())) return;
    std::string vname = mountedVolumes_[volIdx].name;

    // Close any FinderVolume window pointing to this volume, and shift indices > volIdx
    windows_.erase(std::remove_if(windows_.begin(), windows_.end(),
        [volIdx](const DeskWindow& w) {
            return w.kind == DeskWinKind::FinderVolume && w.volumeIndex == volIdx;
        }), windows_.end());
    for (auto& w : windows_) {
        if (w.kind == DeskWinKind::FinderVolume && w.volumeIndex > volIdx) w.volumeIndex--;
    }

    // Remove desktop icon and shift remaining volume indices
    desktopIcons_.erase(std::remove_if(desktopIcons_.begin(), desktopIcons_.end(),
        [volIdx](const DesktopIcon& ic) {
            return ic.iconKind == 2 && ic.volumeIndex == volIdx;
        }), desktopIcons_.end());
    for (auto& ic : desktopIcons_) {
        if (ic.iconKind == 2 && ic.volumeIndex > volIdx) ic.volumeIndex--;
    }

    mountedVolumes_.erase(mountedVolumes_.begin() + volIdx);
    repositionDesktopIconsForScreen();
    showToast("Ejected: " + vname);
}

void MacDesktop::onRightClick(int x, int y) {
    mousePos_ = {static_cast<int16_t>(y), static_cast<int16_t>(x)};
    if (bootPhase_ < 2 || tb_.isAppRunning() || ppcTb_.isAppRunning()) return;

    openMenu_ = -1;
    hoverMenuItem_ = -1;
    contextMenu_ = ContextMenuState{};

    // 1. Check if right-clicked inside a visible window (top to bottom)
    bool hitWindow = false;
    for (int i = static_cast<int>(windows_.size()) - 1; i >= 0; --i) {
        auto& w = windows_[i];
        if (!w.visible) continue;
        MacRect full = {static_cast<int16_t>(w.rect.top - 19), w.rect.left,
                        w.shaded ? w.rect.top : w.rect.bottom, w.rect.right};
        if (!full.contains(x, y)) continue;
        hitWindow = true;
        int winId = w.id;
        bringToFront(winId);
        DeskWindow* tw = topWindow();
        if (tw && !tw->shaded && tw->kind == DeskWinKind::FinderVolume &&
            tw->volumeIndex >= 0 && tw->volumeIndex < static_cast<int>(mountedVolumes_.size()) &&
            tw->rect.contains(x, y)) {
            int lx = x - tw->rect.left;
            int ly = y - tw->rect.top;
            int itemIdx = hitTestFinderItem(*tw, lx, ly);
            if (itemIdx >= 0) {
                tw->selectedItem = itemIdx;
                const auto& mv = mountedVolumes_[tw->volumeIndex];
                const auto& f = mv.files[itemIdx];
                bool canExtract = !f.dataFork.empty() &&
                                  (ArchiveExtractor::isArchiveFilename(f.name) ||
                                   ArchiveExtractor::isArchiveBuffer(f.dataFork, f.name));
                bool isExec = f.executable || (f.fileType == fourCC("APPL"));
                int hostVolIdx = findFirstHostVolumeIndex();
                contextMenu_.targetVolumeIdx = tw->volumeIndex;
                contextMenu_.targetFileIdx = itemIdx;
                contextMenu_.items.push_back({"Extract Archive", "extract_file", canExtract, false});
                contextMenu_.items.push_back({isExec ? "Remove Executable (-x)" : "Set Executable (+x / APPL)",
                                              isExec ? "clear_exec" : "set_exec", true, true});
                if (!mv.isHostBacked && hostVolIdx >= 0) {
                    contextMenu_.items.push_back({"Save to " + mountedVolumes_[hostVolIdx].name,
                                                  "save_file_host", true, true});
                }
                contextMenu_.items.push_back({"Open", "open_file", true, false});
                contextMenu_.items.push_back({"Get Info", "get_info", true, false});
            } else {
                const auto& mv = mountedVolumes_[tw->volumeIndex];
                contextMenu_.targetVolumeIdx = tw->volumeIndex;
                if (mv.isHostBacked) {
                    contextMenu_.items.push_back({"Refresh Host Folder", "refresh_vol", true, true});
                }
                contextMenu_.items.push_back({"Extract Archive (.sit/.hqx)...", "extract_host", true, false});
                contextMenu_.items.push_back({"Mount Host Folder...", "mount_host_dir", true, true});
                contextMenu_.items.push_back({"Open Mac App or Disk...", "open_host", true, false});
            }
        } else {
            contextMenu_.items.push_back({"Extract Archive (.sit/.hqx)...", "extract_host", true, false});
            contextMenu_.items.push_back({"Mount Host Folder...", "mount_host_dir", true, true});
            contextMenu_.items.push_back({"Open Mac App or Disk...", "open_host", true, false});
        }
        break;
    }

    // 2. If no window hit, check Desktop Icons (e.g. downloaded .sit/.hqx volume!)
    if (!hitWindow) {
        int hitIcon = -1;
        for (int i = static_cast<int>(desktopIcons_.size()) - 1; i >= 0; --i) {
            const auto& ic = desktopIcons_[i];
            if (x >= ic.x - 16 && x <= ic.x + 48 && y >= ic.y && y <= ic.y + 46) {
                hitIcon = i;
                break;
            }
        }
        if (hitIcon >= 0 && desktopIcons_[hitIcon].iconKind == 2 &&
            desktopIcons_[hitIcon].volumeIndex >= 0 &&
            desktopIcons_[hitIcon].volumeIndex < static_cast<int>(mountedVolumes_.size())) {
            for (auto& ic : desktopIcons_) ic.selected = false;
            desktopIcons_[hitIcon].selected = true;
            int vIdx = desktopIcons_[hitIcon].volumeIndex;
            const auto& mv = mountedVolumes_[vIdx];
            int archFileIdx = -1;
            for (size_t fi = 0; fi < mv.files.size(); ++fi) {
                const auto& f = mv.files[fi];
                if (!f.dataFork.empty() &&
                    (ArchiveExtractor::isArchiveFilename(f.name) ||
                     ArchiveExtractor::isArchiveBuffer(f.dataFork, f.name))) {
                    archFileIdx = static_cast<int>(fi);
                    break;
                }
            }
            contextMenu_.targetVolumeIdx = vIdx;
            contextMenu_.targetFileIdx = archFileIdx;
            int hostVolIdx = findFirstHostVolumeIndex();
            if (mv.isHostBacked) {
                contextMenu_.items.push_back({"Refresh Host Folder", "refresh_vol", true, true});
            } else {
                contextMenu_.items.push_back({"Extract Archive", "extract_vol", archFileIdx >= 0,
                                              hostVolIdx < 0});
                if (hostVolIdx >= 0) {
                    contextMenu_.items.push_back({"Save All to " + mountedVolumes_[hostVolIdx].name,
                                                  "save_vol_host", true, true});
                }
            }
            contextMenu_.items.push_back({"Open Volume", "open_vol", true, false});
            contextMenu_.items.push_back({"Eject", "eject_vol", true, false});
        } else {
            contextMenu_.items.push_back({"Extract Archive (.sit/.hqx)...", "extract_host", true, false});
            contextMenu_.items.push_back({"Mount Host Folder...", "mount_host_dir", true, true});
            contextMenu_.items.push_back({"Open Mac App or Disk...", "open_host", true, false});
            contextMenu_.items.push_back({"Clean Up Desktop", "cleanup", true, false});
        }
    }

    if (contextMenu_.items.empty()) return;

    int maxW = 136;
    int totalH = 4;
    for (const auto& it : contextMenu_.items) {
        maxW = std::max(maxW, BitmapFonts::stringWidth(FONT_CHICAGO, it.label) + 26);
        totalH += 16;
        if (it.separatorAfter) totalH += 7;
    }
    contextMenu_.width = maxW;
    contextMenu_.x = std::clamp(x, 4, std::max(4, qd_.screenWidth() - maxW - 4));
    contextMenu_.y = std::clamp(y, 22, std::max(22, qd_.screenHeight() - totalH - 4));
    contextMenu_.hoverIndex = -1;
    contextMenu_.open = true;
    render();
}

void MacDesktop::updateContextMenuHover(int x, int y) {
    if (!contextMenu_.open) return;
    int yy = contextMenu_.y + 2;
    int newHover = -1;
    for (size_t i = 0; i < contextMenu_.items.size(); ++i) {
        const auto& it = contextMenu_.items[i];
        if (x >= contextMenu_.x && x < contextMenu_.x + contextMenu_.width &&
            y >= yy && y < yy + 16) {
            if (it.enabled) newHover = static_cast<int>(i);
            break;
        }
        yy += 16;
        if (it.separatorAfter) yy += 7;
    }
    if (newHover != contextMenu_.hoverIndex) {
        contextMenu_.hoverIndex = newHover;
        dirty_ = true;
    }
}

bool MacDesktop::handleContextMenuClick(int x, int y) {
    if (!contextMenu_.open) return false;
    updateContextMenuHover(x, y);
    int idx = contextMenu_.hoverIndex;
    ContextMenuItem chosen;
    bool hasChosen = (idx >= 0 && idx < static_cast<int>(contextMenu_.items.size()) &&
                      contextMenu_.items[idx].enabled);
    if (hasChosen) chosen = contextMenu_.items[idx];

    int targetVol = contextMenu_.targetVolumeIdx;
    int targetFile = contextMenu_.targetFileIdx;
    contextMenu_.open = false;
    contextMenu_.items.clear();
    contextMenu_.hoverIndex = -1;

    if (hasChosen) {
        contextMenu_.targetVolumeIdx = targetVol;
        contextMenu_.targetFileIdx = targetFile;
        executeContextMenuAction(chosen);
    }
    render();
    return true;
}

void MacDesktop::executeContextMenuAction(const ContextMenuItem& item) {
    int vIdx = contextMenu_.targetVolumeIdx;
    int fIdx = contextMenu_.targetFileIdx;

    if (item.action == "extract_file" || item.action == "extract_vol") {
        if (vIdx >= 0 && vIdx < static_cast<int>(mountedVolumes_.size()) &&
            fIdx >= 0 && fIdx < static_cast<int>(mountedVolumes_[vIdx].files.size())) {
            // Copy name & dataFork before extractArchiveBuffer mutates mountedVolumes_!
            std::string fname = mountedVolumes_[vIdx].files[fIdx].name;
            std::vector<uint8_t> raw = mountedVolumes_[vIdx].files[fIdx].dataFork;
            std::string msg;
            extractArchiveBuffer(raw, fname, msg);
        }
    } else if (item.action == "set_exec" || item.action == "clear_exec") {
        std::string msg;
        setVolumeFileExecutable(vIdx, fIdx, item.action == "set_exec", msg);
    } else if (item.action == "save_file_host") {
        int hIdx = findFirstHostVolumeIndex();
        if (hIdx >= 0 && vIdx >= 0 && vIdx < static_cast<int>(mountedVolumes_.size()) &&
            fIdx >= 0 && fIdx < static_cast<int>(mountedVolumes_[vIdx].files.size())) {
            MacFileRecord copy = mountedVolumes_[vIdx].files[fIdx];
            std::string err;
            if (HostVolume::saveFile(mountedVolumes_[hIdx], copy, err)) {
                showToast("Saved '" + copy.name + "' to " + mountedVolumes_[hIdx].name);
            } else {
                showToast(err);
            }
        }
    } else if (item.action == "save_vol_host") {
        int hIdx = findFirstHostVolumeIndex();
        if (hIdx >= 0 && vIdx >= 0 && vIdx < static_cast<int>(mountedVolumes_.size())) {
            int saved = 0;
            std::string err;
            for (const auto& f : mountedVolumes_[vIdx].files) {
                if (HostVolume::saveFile(mountedVolumes_[hIdx], f, err)) saved++;
            }
            showToast("Saved " + std::to_string(saved) + " files to " + mountedVolumes_[hIdx].name);
        }
    } else if (item.action == "refresh_vol") {
        if (vIdx >= 0 && vIdx < static_cast<int>(mountedVolumes_.size()) && mountedVolumes_[vIdx].isHostBacked) {
            std::string err;
            if (HostVolume::refresh(mountedVolumes_[vIdx], err)) {
                showToast("Refreshed " + mountedVolumes_[vIdx].name + " (" +
                          std::to_string(mountedVolumes_[vIdx].files.size()) + " files)");
            } else {
                showToast(err);
            }
        }
    } else if (item.action == "open_file") {
        if (vIdx >= 0 && vIdx < static_cast<int>(mountedVolumes_.size()) &&
            fIdx >= 0 && fIdx < static_cast<int>(mountedVolumes_[vIdx].files.size())) {
            MacFileRecord copy = mountedVolumes_[vIdx].files[fIdx];
            launchVolumeFile(copy, &mountedVolumes_[vIdx]);
        }
    } else if (item.action == "get_info") {
        if (vIdx >= 0 && vIdx < static_cast<int>(mountedVolumes_.size()) &&
            fIdx >= 0 && fIdx < static_cast<int>(mountedVolumes_[vIdx].files.size())) {
            const auto& f = mountedVolumes_[vIdx].files[fIdx];
            bool isExec = f.executable || (f.fileType == fourCC("APPL"));
            char info[180];
            std::snprintf(info, sizeof(info), "%s [%s/%s]%s Data: %zu B, Rsrc: %zu B",
                          f.name.c_str(), fourCCToString(f.fileType).c_str(),
                          fourCCToString(f.creator).c_str(),
                          isExec ? " [+x]" : "",
                          f.dataFork.size(), f.resourceFork.size());
            showToast(info);
        }
    } else if (item.action == "open_vol") {
        if (vIdx >= 0 && vIdx < static_cast<int>(mountedVolumes_.size())) {
            if (mountedVolumes_[vIdx].isHostBacked) {
                std::string err;
                HostVolume::refresh(mountedVolumes_[vIdx], err);
            }
            openOrFocusWindow(DeskWinKind::FinderVolume, mountedVolumes_[vIdx].name,
                              defaultRectForKind(DeskWinKind::FinderVolume), vIdx);
        }
    } else if (item.action == "eject_vol") {
        ejectVolume(vIdx);
    } else if (item.action == "extract_host") {
        if (onRequestExtractArchive) onRequestExtractArchive();
    } else if (item.action == "mount_host_dir") {
        if (onRequestMountHostFolder) onRequestMountHostFolder();
    } else if (item.action == "open_host") {
        if (onRequestOpenFile) onRequestOpenFile();
    } else if (item.action == "cleanup") {
        repositionDesktopIconsForScreen();
        showToast("Desktop icons cleaned up.");
    }
}

void MacDesktop::onMouseDown(int x, int y, bool shift, bool cmd, bool doubleClick) {
    mousePos_ = {static_cast<int16_t>(y), static_cast<int16_t>(x)};
    mouseDown_ = true;

    if (bootPhase_ < 2) {
        bootPhase_ = 2; // Instant skip boot on click!
        render();
        return;
    }

    if (ppcTb_.isAppRunning()) {
        if (ppcTb_.isAppCrashed()) {
            std::string err = ppcCpu_.lastError;
            forceQuitApp();
            if (!err.empty()) showToast(err);
            return;
        }
        uint16_t mods = (shift ? 0x0200 : 0) | (cmd ? 0x0100 : 0);
        ppcTb_.postMouseDown(x, y, mods);
        return;
    }

    if (tb_.isAppRunning()) {
        if (tb_.isAppCrashed()) {
            // Click anywhere on the Bomb dialog to return cleanly to Finder!
            std::string err = cpu_.lastError;
            forceQuitApp();
            if (!err.empty()) showToast(err);
            return;
        }
        uint16_t mods = (shift ? 0x0200 : 0) | (cmd ? 0x0100 : 0);
        tb_.postMouseDown(x, y, mods);
        return;
    }

    // 0. If a right-click context menu is open, handle click or dismiss it
    if (contextMenu_.open) {
        handleContextMenuClick(x, y);
        return;
    }

    // 1. Check Menu Bar click
    if (y < 20) {
        int sw = qd_.screenWidth();
        if (x >= sw - 44 && x < sw - 26) {
            openMenu_ = -1;
            showToast("Mac OS 7.5.5 Balloon Help: Double-click title bars for WindowShade!");
            render();
            return;
        }
        if (x >= sw - 25) {
            openMenu_ = -1;
            openOrFocusWindow(DeskWinKind::AboutMac, "About This Macintosh", {78, 100, 246, 412});
            render();
            return;
        }
        auto menus = getMenus();
        int clicked = -1;
        for (size_t i = 0; i < menus.size(); ++i) {
            if (x >= menus[i].x && x < menus[i].x + menus[i].w) {
                clicked = static_cast<int>(i);
                break;
            }
        }
        openMenu_ = (clicked == openMenu_) ? -1 : clicked;
        hoverMenuItem_ = -1;
        render();
        return;
    }

    // 2. If a dropdown menu is open, check item hit
    if (openMenu_ >= 0) {
        auto menus = getMenus();
        const auto& m = menus[openMenu_];
        int maxW = 100;
        for (const auto& it : m.items) {
            if (it != "-") maxW = std::max(maxW, BitmapFonts::stringWidth(FONT_CHICAGO, it) + 28);
        }
        int yy = 21;
        int hitItem = -1;
        for (size_t i = 0; i < m.items.size(); ++i) {
            int ih = (m.items[i] == "-") ? 9 : 16;
            if (m.items[i] != "-" && x >= m.x && x < m.x + maxW && y >= yy && y < yy + ih) {
                hitItem = static_cast<int>(i);
                break;
            }
            yy += ih;
        }
        int chosenMenu = openMenu_;
        openMenu_ = -1;
        hoverMenuItem_ = -1;
        if (hitItem >= 0) executeMenuAction(chosenMenu, hitItem);
        render();
        return;
    }

    // 2.5 Check Mac OS 7.5.5 Control Strip (bottom-left)
    if (handleControlStripClick(x, y)) {
        render();
        return;
    }

    // 3. Check windows top-to-bottom
    for (int i = static_cast<int>(windows_.size()) - 1; i >= 0; --i) {
        DeskWindow& w = windows_[i];
        if (!w.visible) continue;
        int titleH = (w.kind == DeskWinKind::Calculator) ? 18 : 19;
        MacRect full = {static_cast<int16_t>(w.rect.top - titleH), w.rect.left,
                        w.shaded ? w.rect.top : w.rect.bottom, w.rect.right};
        if (!full.contains(x, y)) continue;

        int wid = w.id;
        bringToFront(wid);
        DeskWindow* fw = findWindowById(wid);
        if (!fw) break;

        // Title bar?
        if (y < fw->rect.top) {
            MacRect closeBox = {static_cast<int16_t>(fw->rect.top - titleH + 3), static_cast<int16_t>(fw->rect.left + 7),
                                static_cast<int16_t>(fw->rect.top - 3), static_cast<int16_t>(fw->rect.left + 21)};
            MacRect zoomBox  = {static_cast<int16_t>(fw->rect.top - titleH + 3), static_cast<int16_t>(fw->rect.right - 21),
                                static_cast<int16_t>(fw->rect.top - 3), static_cast<int16_t>(fw->rect.right - 7)};
            if (fw->hasClose && closeBox.contains(x, y)) {
                closeWindow(wid);
            } else if (fw->hasZoom && zoomBox.contains(x, y)) {
                if (!fw->zoomed) {
                    fw->savedRect = fw->rect;
                    fw->rect = {42, 8, static_cast<int16_t>(qd_.screenHeight() - 32), static_cast<int16_t>(qd_.screenWidth() - 64)};
                    fw->zoomed = true;
                    fw->shaded = false;
                } else {
                    fw->rect = fw->savedRect;
                    fw->zoomed = false;
                }
                if (fw->kind == DeskWinKind::WebBrowser) {
                    render();
                }
                int sPos = 0, maxS = 0, pageS = 1;
                getWindowScrollMetrics(*fw, sPos, maxS, pageS);
                setWindowScrollY(*fw, sPos);
                int hPos = 0, maxHS = 0, hPage = 1;
                getWindowHScrollMetrics(*fw, hPos, maxHS, hPage);
                setWindowScrollX(*fw, hPos);
            } else if (doubleClick && fw->kind != DeskWinKind::Calculator) {
                // Iconic Mac OS 7.5.5 WindowShade: double-click title bar to roll up / unroll!
                fw->shaded = !fw->shaded;
                showToast(fw->shaded ? "WindowShade: collapsed window." : "WindowShade: expanded window.");
            } else {
                dragWinId_ = wid;
                dragOffX_ = x - fw->rect.left;
                dragOffY_ = y - fw->rect.top;
            }
            render();
            return;
        }

        // Bottom-right grow box live resize (must precede scrollbars & content clicks!)
        if (!fw->shaded && windowHasGrowBox(*fw) && windowGrowRect(*fw).contains(x, y)) {
            resizeWinId_ = wid;
            resizeOffX_ = fw->rect.right - x;
            resizeOffY_ = fw->rect.bottom - y;
            fw->zoomed = false;
            render();
            return;
        }

        // Interactive Mac OS 7.5.5 vertical scrollbar click / thumb drag?
        if (!fw->shaded && handleVScrollBarDown(*fw, x, y)) {
            render();
            return;
        }

        // Interactive Mac OS 7.5.5 horizontal scrollbar click / thumb drag?
        if (!fw->shaded && handleHScrollBarDown(*fw, x, y)) {
            render();
            return;
        }

        // Content click!
        int lx = x - fw->rect.left;
        int ly = y - fw->rect.top;
        switch (fw->kind) {
            case DeskWinKind::FinderHD:
            case DeskWinKind::FinderVolume:
                handleFinderClick(*fw, lx, ly, doubleClick);
                break;
            case DeskWinKind::MacPaint:
                handleMacPaintDown(*fw, lx, ly);
                break;
            case DeskWinKind::TeachText:
                handleTeachTextClick(*fw, lx, ly);
                break;
            case DeskWinKind::Calculator:
                handleCalculatorClick(*fw, lx, ly);
                break;
            case DeskWinKind::Puzzle:
                handlePuzzleClick(*fw, lx, ly);
                break;
            case DeskWinKind::NotePad:
                handleNotePadClick(*fw, lx, ly);
                break;
            case DeskWinKind::Stickies:
                handleStickiesClick(*fw, lx, ly);
                break;
            case DeskWinKind::WebBrowser:
                handleWebBrowserClick(*fw, lx, ly);
                break;
            case DeskWinKind::ControlPanel:
                handleControlPanelClick(*fw, lx, ly);
                break;
            case DeskWinKind::AboutMac:
                handleAboutClick(*fw, lx, ly);
                break;
        }
        render();
        return;
    }

    // 4. Desktop icons click
    bool hitIcon = false;
    for (size_t i = 0; i < desktopIcons_.size(); ++i) {
        auto& ic = desktopIcons_[i];
        MacRect ir = {static_cast<int16_t>(ic.y), static_cast<int16_t>(ic.x - 10),
                      static_cast<int16_t>(ic.y + 46), static_cast<int16_t>(ic.x + 42)};
        if (ir.contains(x, y)) {
            for (auto& other : desktopIcons_) other.selected = false;
            ic.selected = true;
            hitIcon = true;
            if (doubleClick) {
                if (ic.iconKind == 0) {
                    openOrFocusWindow(DeskWinKind::FinderHD, "Macintosh HD", {52, 24, 286, 424});
                } else if (ic.iconKind == 1) {
                    showToast("Trash is empty.");
                } else if (ic.iconKind == 2 && ic.volumeIndex >= 0 &&
                           ic.volumeIndex < static_cast<int>(mountedVolumes_.size())) {
                    if (mountedVolumes_[ic.volumeIndex].isHostBacked) {
                        std::string err;
                        HostVolume::refresh(mountedVolumes_[ic.volumeIndex], err);
                    }
                    openOrFocusWindow(DeskWinKind::FinderVolume, ic.label,
                                      defaultRectForKind(DeskWinKind::FinderVolume), ic.volumeIndex);
                }
            } else {
                dragIconIdx_ = static_cast<int>(i);
                dragOffX_ = x - ic.x;
                dragOffY_ = y - ic.y;
            }
            break;
        }
    }
    if (!hitIcon) {
        for (auto& ic : desktopIcons_) ic.selected = false;
    }
    render();
}

void MacDesktop::onMouseMove(int x, int y, bool buttonDown) {
    mousePos_ = {static_cast<int16_t>(y), static_cast<int16_t>(x)};
    mouseDown_ = buttonDown;

    if (ppcTb_.isAppRunning()) {
        ppcTb_.postMouseMove(x, y, buttonDown);
        return;
    }

    if (tb_.isAppRunning()) {
        tb_.postMouseMove(x, y, buttonDown);
        return;
    }

    // Embedded MacWeb inner WebEngine scrollbar thumb drag / hold tracking!
    if (buttonDown && (tb_.webEngine().isDraggingScrollbar() || tb_.webEngine().isHoldingScrollbar())) {
        tb_.webEngine().handleScrollbarDrag(y);
        render();
        return;
    }

    if (contextMenu_.open) {
        updateContextMenuHover(x, y);
        return;
    }

    if (openMenu_ >= 0) {
        auto menus = getMenus();
        const auto& m = menus[openMenu_];
        int maxW = 100;
        for (const auto& it : m.items) {
            if (it != "-") maxW = std::max(maxW, BitmapFonts::stringWidth(FONT_CHICAGO, it) + 28);
        }
        int yy = 21;
        hoverMenuItem_ = -1;
        for (size_t i = 0; i < m.items.size(); ++i) {
            int ih = (m.items[i] == "-") ? 9 : 16;
            if (m.items[i] != "-" && x >= m.x && x < m.x + maxW && y >= yy && y < yy + ih) {
                hoverMenuItem_ = static_cast<int>(i);
                break;
            }
            yy += ih;
        }
        dirty_ = true;
        return;
    }

    if (resizeWinId_ >= 0 && buttonDown) {
        if (auto* w = findWindowById(resizeWinId_)) {
            int minW = 180, minH = 120;
            getWindowMinSize(*w, minW, minH);
            int maxR = qd_.screenWidth() - 2;
            int maxB = qd_.screenHeight() - 2;
            int minR = std::min(maxR, static_cast<int>(w->rect.left) + minW);
            int minB = std::min(maxB, static_cast<int>(w->rect.top) + minH);
            int newR = std::clamp(x + resizeOffX_, minR, maxR);
            int newB = std::clamp(y + resizeOffY_, minB, maxB);
            if (newR != w->rect.right || newB != w->rect.bottom) {
                w->rect.right = static_cast<int16_t>(newR);
                w->rect.bottom = static_cast<int16_t>(newB);
                w->zoomed = false;
                if (w->kind == DeskWinKind::WebBrowser) {
                    // Reflow WebEngine first so contentHeight reflects the new width before clamping scrollY
                    render();
                    int beforeY = tb_.webEngine().scrollY();
                    int sPos = 0, maxS = 0, pageS = 1;
                    getWindowScrollMetrics(*w, sPos, maxS, pageS);
                    setWindowScrollY(*w, sPos);
                    if (tb_.webEngine().scrollY() != beforeY) {
                        render();
                    }
                } else {
                    int sPos = 0, maxS = 0, pageS = 1;
                    getWindowScrollMetrics(*w, sPos, maxS, pageS);
                    setWindowScrollY(*w, sPos);
                    int hPos = 0, maxHS = 0, hPage = 1;
                    getWindowHScrollMetrics(*w, hPos, maxHS, hPage);
                    setWindowScrollX(*w, hPos);
                    render();
                }
            }
        }
        return;
    }

    if (dragScrollWinId_ >= 0 && buttonDown) {
        if (auto* w = findWindowById(dragScrollWinId_)) {
            handleVScrollBarDrag(*w, y);
            render();
        }
        return;
    }

    if (dragHScrollWinId_ >= 0 && buttonDown) {
        if (auto* w = findWindowById(dragHScrollWinId_)) {
            handleHScrollBarDrag(*w, x);
            render();
        }
        return;
    }

    if (dragWinId_ >= 0 && buttonDown) {
        if (auto* w = findWindowById(dragWinId_)) {
            int ww = w->rect.width();
            int wh = w->rect.height();
            int nx = std::clamp(x - dragOffX_, -ww + 60, qd_.screenWidth() - 40);
            int ny = std::clamp(y - dragOffY_, 39, qd_.screenHeight() - 24);
            w->rect = {static_cast<int16_t>(ny), static_cast<int16_t>(nx),
                       static_cast<int16_t>(ny + wh), static_cast<int16_t>(nx + ww)};
            dirty_ = true;
        }
        return;
    }

    if (dragIconIdx_ >= 0 && buttonDown && dragIconIdx_ < static_cast<int>(desktopIcons_.size())) {
        desktopIcons_[dragIconIdx_].x = std::clamp(x - dragOffX_, 8, qd_.screenWidth() - 40);
        desktopIcons_[dragIconIdx_].y = std::clamp(y - dragOffY_, 26, qd_.screenHeight() - 48);
        dirty_ = true;
        return;
    }

    if (paintDrawing_ && buttonDown) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::MacPaint) {
            handleMacPaintDrag(*tw, x - tw->rect.left, y - tw->rect.top);
            dirty_ = true;
        }
    }
}

void MacDesktop::onMouseUp(int x, int y) {
    mousePos_ = {static_cast<int16_t>(y), static_cast<int16_t>(x)};
    mouseDown_ = false;

    if (ppcTb_.isAppRunning()) {
        ppcTb_.postMouseUp(x, y, 0x0080);
        return;
    }

    if (tb_.isAppRunning()) {
        tb_.postMouseUp(x, y, 0x0080);
        return;
    }

    if (tb_.webEngine().isDraggingScrollbar() || tb_.webEngine().isHoldingScrollbar()) {
        tb_.webEngine().endScrollbarDrag();
        dirty_ = true;
    }

    if (paintDrawing_) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::MacPaint) {
            handleMacPaintUp(*tw, x - tw->rect.left, y - tw->rect.top);
            dirty_ = true;
        }
        paintDrawing_ = false;
    }
    dragWinId_ = -1;
    dragOffX_ = 0;
    dragOffY_ = 0;
    resizeWinId_ = -1;
    resizeOffX_ = 0;
    resizeOffY_ = 0;
    dragIconIdx_ = -1;
    dragScrollWinId_ = -1;
    dragScrollGrabY_ = 0;
    holdScrollWinId_ = -1;
    holdScrollPart_ = 0;
    holdScrollTimer_ = 0;
    dragHScrollWinId_ = -1;
    dragHScrollGrabX_ = 0;
    holdHScrollWinId_ = -1;
    holdHScrollPart_ = 0;
    holdHScrollTimer_ = 0;
}

void MacDesktop::onMouseWheel(int deltaY) {
    if (ppcTb_.isAppRunning()) return;
    if (tb_.isAppRunning()) {
        tb_.webEngine().scrollBy(deltaY * 24);
        return;
    }
    if (auto* tw = topWindow(); tw && !tw->shaded && windowHasVScrollBar(*tw)) {
        scrollWindowBy(*tw, deltaY * 24);
        render();
    }
}

void MacDesktop::onKeyDown(uint8_t ascii, uint8_t macKeyCode, bool shift, bool cmd) {
    if (bootPhase_ < 2) {
        bootPhase_ = 2;
        render();
        return;
    }

    if (ppcTb_.isAppRunning()) {
        if (ppcTb_.isAppCrashed() && (ascii == '\r' || ascii == '\n' || ascii == 27 || (cmd && (ascii == 'q' || ascii == 'Q')))) {
            std::string err = ppcCpu_.lastError;
            forceQuitApp();
            if (!err.empty()) showToast(err);
            return;
        }
        if (cmd && (ascii == 'q' || ascii == 'Q')) {
            forceQuitApp();
            return;
        }
        uint16_t mods = (shift ? 0x0200 : 0) | (cmd ? 0x0100 : 0);
        ppcTb_.postKeyDown(ascii, macKeyCode, mods);
        return;
    }

    if (tb_.isAppRunning()) {
        if (tb_.isAppCrashed() && (ascii == '\r' || ascii == '\n' || ascii == 27 || (cmd && (ascii == 'q' || ascii == 'Q')))) {
            std::string err = cpu_.lastError;
            forceQuitApp();
            if (!err.empty()) showToast(err);
            return;
        }
        if (cmd && (ascii == 'q' || ascii == 'Q')) {
            forceQuitApp();
            return;
        }
        uint16_t mods = (shift ? 0x0200 : 0) | (cmd ? 0x0100 : 0);
        tb_.postKeyDown(ascii, macKeyCode, mods);
        return;
    }

    if (cmd && (ascii == 'w' || ascii == 'W')) {
        if (auto* tw = topWindow()) closeWindow(tw->id);
        render();
        return;
    }
    if (cmd && (ascii == 'c' || ascii == 'C')) {
        if (copyToHostClipboard()) render();
        return;
    }
    if (cmd && (ascii == 'x' || ascii == 'X')) {
        if (cutToHostClipboard()) render();
        return;
    }
    if (cmd && (ascii == 'v' || ascii == 'V')) {
        if (pasteFromHostClipboard()) render();
        return;
    }
    if (cmd && (ascii == 's' || ascii == 'S')) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::TeachText) {
            std::string msg;
            saveCurrentTextDocument(msg);
            render();
            return;
        }
    }

    DeskWindow* tw = topWindow();
    if (!tw || tw->shaded) return;

    auto handleEditableTextKey = [&](std::string& doc, size_t& cursor, int16_t fontId, int maxX,
                                     bool hasScroll, int startY, int viewH) {
        cursor = std::min(cursor, doc.size());
        if (ascii == 8) { // Backspace
            if (cursor > 0 && !doc.empty()) {
                doc.erase(cursor - 1, 1);
                cursor--;
            }
        } else if (ascii == 127) { // Forward Delete
            if (cursor < doc.size()) {
                doc.erase(cursor, 1);
            }
        } else if (ascii == '\r' || ascii == '\n') {
            doc.insert(cursor, 1, '\n');
            cursor++;
        } else if (ascii == 28) { // Left arrow
            if (cursor > 0) cursor--;
        } else if (ascii == 29) { // Right arrow
            if (cursor < doc.size()) cursor++;
        } else if (ascii == 30) { // Up arrow
            cursor = moveTextCursorVertically(doc, cursor, -1, fontId, maxX);
        } else if (ascii == 31) { // Down arrow
            cursor = moveTextCursorVertically(doc, cursor, +1, fontId, maxX);
        } else if (ascii == 11) { // Page Up
            if (hasScroll) scrollWindowBy(*tw, -std::max(24, viewH - 20));
            for (int i = 0; i < 6; ++i) cursor = moveTextCursorVertically(doc, cursor, -1, fontId, maxX);
        } else if (ascii == 12) { // Page Down
            if (hasScroll) scrollWindowBy(*tw, std::max(24, viewH - 20));
            for (int i = 0; i < 6; ++i) cursor = moveTextCursorVertically(doc, cursor, +1, fontId, maxX);
        } else if (ascii == 1) { // Home
            if (cmd) { cursor = 0; }
            else {
                while (cursor > 0 && doc[cursor - 1] != '\n') cursor--;
            }
        } else if (ascii == 4) { // End
            if (cmd) { cursor = doc.size(); }
            else {
                while (cursor < doc.size() && doc[cursor] != '\n') cursor++;
            }
        } else if (ascii >= 32 && ascii < 127) {
            doc.insert(cursor, 1, static_cast<char>(ascii));
            cursor++;
        }
        if (hasScroll) {
            ensureTextCursorVisible(*tw, doc, cursor, fontId, startY, maxX, viewH);
        }
    };

    if (tw->kind == DeskWinKind::TeachText) {
        int maxX = tw->rect.width() - 24;
        int viewH = std::max(20, tw->rect.height() - 16 - 22);
        handleEditableTextKey(textDoc_, textCursor_, textFont_, maxX, true, 24, viewH);
    } else if (tw->kind == DeskWinKind::NotePad) {
        int maxX = tw->rect.width() - 8;
        handleEditableTextKey(notePages_[notePage_], noteCursors_[notePage_], FONT_GENEVA, maxX, false, 16, 120);
    } else if (tw->kind == DeskWinKind::Stickies) {
        int maxX = tw->rect.width() - 22;
        int viewH = std::max(20, tw->rect.height() - 24);
        handleEditableTextKey(stickyText_, stickyCursor_, FONT_GENEVA, maxX, true, 16, viewH);
    } else if (tw->kind == DeskWinKind::FinderHD || tw->kind == DeskWinKind::FinderVolume) {
        int count = (tw->kind == DeskWinKind::FinderHD)
            ? static_cast<int>(hdItems_.size())
            : (tw->volumeIndex >= 0 && tw->volumeIndex < static_cast<int>(mountedVolumes_.size())
               ? static_cast<int>(mountedVolumes_[tw->volumeIndex].files.size()) : 0);
        int cols = listView_ ? 1 : std::max(1, (tw->rect.width() - 24) / 92);
        if (ascii == 11) { // Page Up
            scrollWindowBy(*tw, -std::max(32, tw->rect.height() - 56));
        } else if (ascii == 12) { // Page Down
            scrollWindowBy(*tw, std::max(32, tw->rect.height() - 56));
        } else if (count > 0 && (ascii == 28 || ascii == 29 || ascii == 30 || ascii == 31)) {
            int sel = tw->selectedItem;
            if (sel < 0) sel = 0;
            else if (ascii == 28) sel = std::max(0, sel - 1);
            else if (ascii == 29) sel = std::min(count - 1, sel + 1);
            else if (ascii == 30) sel = std::max(0, sel - cols);
            else if (ascii == 31) sel = std::min(count - 1, sel + cols);
            tw->selectedItem = sel;
            int viewH = std::max(24, tw->rect.height() - 36);
            int itemTop = listView_ ? (4 + sel * 16) : (10 + (sel / cols) * 64);
            int itemBot = itemTop + (listView_ ? 16 : 52);
            if (itemTop < tw->scrollY) setWindowScrollY(*tw, itemTop);
            else if (itemBot > tw->scrollY + viewH) setWindowScrollY(*tw, itemBot - viewH);
        } else if ((ascii == '\r' || ascii == '\n') && tw->selectedItem >= 0 && tw->selectedItem < count) {
            if (tw->kind == DeskWinKind::FinderHD) launchHDItem(hdItems_[tw->selectedItem]);
            else if (tw->volumeIndex >= 0 && tw->volumeIndex < static_cast<int>(mountedVolumes_.size())) {
                launchVolumeFile(mountedVolumes_[tw->volumeIndex].files[tw->selectedItem], &mountedVolumes_[tw->volumeIndex]);
            }
        }
    } else if (tw->kind == DeskWinKind::WebBrowser) {
        int pageStep = std::max(40, tw->rect.height() - 16 - 70);
        if (!webUrlFocused_ && tb_.webEngine().hasFocusedInput()) {
            if (ascii == 11) { tb_.webEngine().scrollBy(-pageStep); }
            else if (ascii == 12) { tb_.webEngine().scrollBy(pageStep); }
            else if (tb_.webEngine().handleKeyDown(ascii, shift, cmd)) {
                webUrlInput_ = tb_.webEngine().currentUrl();
            }
        } else if (ascii == 30) { tb_.webEngine().scrollBy(-36); }
        else if (ascii == 31) { tb_.webEngine().scrollBy(36); }
        else if (ascii == 11) { tb_.webEngine().scrollBy(-pageStep); }
        else if (ascii == 12) { tb_.webEngine().scrollBy(pageStep); }
        else if (webUrlFocused_) {
            webUrlCursor_ = std::min(webUrlCursor_, webUrlInput_.size());
            if (ascii == 8) {
                if (webUrlCursor_ > 0 && !webUrlInput_.empty()) {
                    webUrlInput_.erase(webUrlCursor_ - 1, 1);
                    webUrlCursor_--;
                }
            } else if (ascii == 127) {
                if (webUrlCursor_ < webUrlInput_.size()) webUrlInput_.erase(webUrlCursor_, 1);
            } else if (ascii == 28) {
                if (webUrlCursor_ > 0) webUrlCursor_--;
            } else if (ascii == 29) {
                if (webUrlCursor_ < webUrlInput_.size()) webUrlCursor_++;
            } else if (ascii == 1) {
                webUrlCursor_ = 0;
            } else if (ascii == 4) {
                webUrlCursor_ = webUrlInput_.size();
            } else if (ascii == '\r' || ascii == '\n') {
                webUrlFocused_ = false;
                tb_.webEngine().navigate(webUrlInput_);
            } else if (ascii == 27) {
                webUrlFocused_ = false;
                webUrlInput_ = tb_.webEngine().currentUrl();
                webUrlCursor_ = webUrlInput_.size();
            } else if (ascii >= 32 && ascii < 127) {
                webUrlInput_.insert(webUrlCursor_, 1, static_cast<char>(ascii));
                webUrlCursor_++;
            }
        } else {
            if (ascii == ' ') tb_.webEngine().scrollBy(shift ? -pageStep : pageStep);
            else if (ascii == 1) tb_.webEngine().scrollTo(0);
            else if (ascii == 4) tb_.webEngine().scrollTo(tb_.webEngine().contentHeight());
        }
    } else if (tw->kind == DeskWinKind::Calculator) {
        handleCalculatorKey(static_cast<char>(ascii));
    } else if (tw->kind == DeskWinKind::AboutMac && (ascii == '\r' || ascii == '\n' || ascii == 27)) {
        closeWindow(tw->id);
    }
    render();
}

void MacDesktop::onKeyUp(uint8_t ascii, uint8_t macKeyCode) {
    if (ppcTb_.isAppRunning()) {
        ppcTb_.postKeyUp(ascii, macKeyCode, 0);
        return;
    }
    if (tb_.isAppRunning()) {
        tb_.postKeyUp(ascii, macKeyCode, 0);
    }
}

void MacDesktop::setKeyMapBit(uint8_t macVk, bool down) {
    if (macVk >= 128) return;
    if (ppcTb_.isAppRunning()) {
        ppcTb_.setKeyMapBit(macVk, down);
        return;
    }
    tb_.setKeyMapBit(macVk, down);
}

void MacDesktop::setVfsPersistDir(const std::string& dir) {
    vfsPersistDir_ = dir;
    tb_.vfs().setHostPersistDir(dir);
    ppcTb_.vfs().setHostPersistDir(dir);
}

void MacDesktop::stepDebugCPU(int n) {
    if (n <= 0) return;
    if (ppcTb_.isAppRunning()) {
        if (!ppcCpu_.halted) {
            ppcCpu_.run(static_cast<uint32_t>(n));
        }
        return;
    }
    if (tb_.isAppRunning() && !cpu_.halted) {
        cpu_.run(n);
    }
}

static std::string sanitizeClipboardText(const std::string& raw, bool allowNewlines) {
    std::string out;
    out.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(raw[i]);
        if (c == '\r') {
            if (i + 1 < raw.size() && raw[i + 1] == '\n') ++i;
            if (allowNewlines) out.push_back('\n');
        } else if (c == '\n') {
            if (allowNewlines) out.push_back('\n');
        } else if (c == '\t') {
            out.push_back(' ');
        } else if (c >= 32 && c < 127) {
            out.push_back(static_cast<char>(c));
        }
    }
    return out;
}

bool MacDesktop::copyToHostClipboard() {
    if (tb_.isAppRunning()) {
        if (tb_.webEngine().hasFocusedInput()) {
            std::string s = tb_.webEngine().copyFocusedInput();
            if (!s.empty()) {
                tb_.setHostClipboardText(s);
                return true;
            }
        }
        return false;
    }
    DeskWindow* tw = topWindow();
    if (!tw || tw->shaded) return false;

    std::string copied;
    switch (tw->kind) {
        case DeskWinKind::TeachText:
            copied = textDoc_;
            break;
        case DeskWinKind::NotePad:
            copied = notePages_[notePage_];
            break;
        case DeskWinKind::Stickies:
            copied = stickyText_;
            break;
        case DeskWinKind::Calculator:
            copied = calcDisplay_;
            break;
        case DeskWinKind::WebBrowser:
            if (webUrlFocused_) copied = webUrlInput_;
            else if (tb_.webEngine().hasFocusedInput()) copied = tb_.webEngine().copyFocusedInput();
            else copied = tb_.webEngine().currentUrl();
            break;
        default:
            return false;
    }
    if (copied.empty()) return false;
    tb_.setHostClipboardText(copied);
    showToast("Copied to host clipboard.");
    return true;
}

bool MacDesktop::cutToHostClipboard() {
    if (tb_.isAppRunning()) {
        if (tb_.webEngine().hasFocusedInput()) {
            std::string s = tb_.webEngine().cutFocusedInput();
            if (!s.empty()) {
                tb_.setHostClipboardText(s);
                return true;
            }
        }
        return false;
    }
    DeskWindow* tw = topWindow();
    if (!tw || tw->shaded) return false;

    std::string cut;
    switch (tw->kind) {
        case DeskWinKind::TeachText:
            cut = textDoc_;
            textDoc_.clear();
            textCursor_ = 0;
            break;
        case DeskWinKind::NotePad:
            cut = notePages_[notePage_];
            notePages_[notePage_].clear();
            noteCursors_[notePage_] = 0;
            break;
        case DeskWinKind::Stickies:
            cut = stickyText_;
            stickyText_.clear();
            stickyCursor_ = 0;
            break;
        case DeskWinKind::WebBrowser:
            if (webUrlFocused_) {
                cut = webUrlInput_;
                webUrlInput_.clear();
                webUrlCursor_ = 0;
            } else if (tb_.webEngine().hasFocusedInput()) {
                cut = tb_.webEngine().cutFocusedInput();
            }
            break;
        default:
            return false;
    }
    if (cut.empty()) return false;
    tb_.setHostClipboardText(cut);
    showToast("Cut to host clipboard.");
    dirty_ = true;
    return true;
}

bool MacDesktop::pasteFromHostClipboard() {
    std::string raw = tb_.getHostClipboardText();
    if (raw.empty()) return false;

    if (tb_.isAppRunning()) {
        if (tb_.webEngine().hasFocusedInput()) {
            return tb_.webEngine().pasteIntoFocusedInput(raw);
        }
        // Forward printable text as keyDown events to running 68k app
        std::string clean = sanitizeClipboardText(raw, true);
        for (char ch : clean) {
            tb_.postKeyDown(static_cast<uint8_t>(ch == '\n' ? '\r' : ch), 0, 0);
        }
        return !clean.empty();
    }

    DeskWindow* tw = topWindow();
    if (!tw || tw->shaded) return false;

    if (tw->kind == DeskWinKind::TeachText) {
        std::string clean = sanitizeClipboardText(raw, true);
        if (clean.empty()) return false;
        textCursor_ = std::min(textCursor_, textDoc_.size());
        textDoc_.insert(textCursor_, clean);
        textCursor_ += clean.size();
        int maxX = tw->rect.width() - 24;
        int viewH = std::max(20, tw->rect.height() - 16 - 22);
        ensureTextCursorVisible(*tw, textDoc_, textCursor_, textFont_, 24, maxX, viewH);
        dirty_ = true;
        return true;
    }
    if (tw->kind == DeskWinKind::NotePad) {
        std::string clean = sanitizeClipboardText(raw, true);
        if (clean.empty()) return false;
        auto& page = notePages_[notePage_];
        auto& cur = noteCursors_[notePage_];
        cur = std::min(cur, page.size());
        page.insert(cur, clean);
        cur += clean.size();
        dirty_ = true;
        return true;
    }
    if (tw->kind == DeskWinKind::Stickies) {
        std::string clean = sanitizeClipboardText(raw, true);
        if (clean.empty()) return false;
        stickyCursor_ = std::min(stickyCursor_, stickyText_.size());
        stickyText_.insert(stickyCursor_, clean);
        stickyCursor_ += clean.size();
        int maxX = tw->rect.width() - 22;
        int viewH = std::max(20, tw->rect.height() - 24);
        ensureTextCursorVisible(*tw, stickyText_, stickyCursor_, FONT_GENEVA, 16, maxX, viewH);
        dirty_ = true;
        return true;
    }
    if (tw->kind == DeskWinKind::Calculator) {
        bool any = false;
        for (char ch : raw) {
            if ((ch >= '0' && ch <= '9') || ch == '.' || ch == '+' || ch == '-' ||
                ch == '*' || ch == '/' || ch == '=' || ch == '\r' || ch == '\n') {
                handleCalculatorKey(ch);
                any = true;
            }
        }
        if (any) dirty_ = true;
        return any;
    }
    if (tw->kind == DeskWinKind::WebBrowser) {
        if (webUrlFocused_) {
            std::string clean = sanitizeClipboardText(raw, false);
            if (clean.empty()) return false;
            webUrlCursor_ = std::min(webUrlCursor_, webUrlInput_.size());
            webUrlInput_.insert(webUrlCursor_, clean);
            webUrlCursor_ += clean.size();
            dirty_ = true;
            return true;
        }
        if (tb_.webEngine().hasFocusedInput()) {
            bool ok = tb_.webEngine().pasteIntoFocusedInput(raw);
            if (ok) dirty_ = true;
            return ok;
        }
    }
    return false;
}

void MacDesktop::handleFinderClick(DeskWindow& w, int lx, int ly, bool dbl) {
    int width = w.rect.width();
    int count = (w.kind == DeskWinKind::FinderHD)
        ? static_cast<int>(hdItems_.size())
        : (w.volumeIndex >= 0 && w.volumeIndex < static_cast<int>(mountedVolumes_.size())
           ? static_cast<int>(mountedVolumes_[w.volumeIndex].files.size()) : 0);

    int hit = -1;
    if (!listView_) {
        int cols = std::max(1, (width - 24) / 92);
        for (int i = 0; i < count; ++i) {
            int col = i % cols;
            int row = i / cols;
            int ix = 32 + col * 92;
            int iy = 30 + row * 64 - w.scrollY;
            if (ly >= 20 && lx >= ix - 20 && lx <= ix + 52 && ly >= iy && ly <= iy + 48) {
                hit = i;
                break;
            }
        }
    } else {
        if (ly >= 24) {
            int idx = (ly - 24 + w.scrollY) / 16;
            if (idx >= 0 && idx < count) hit = idx;
        }
    }

    w.selectedItem = hit;
    if (hit >= 0 && dbl) {
        if (w.kind == DeskWinKind::FinderHD) {
            launchHDItem(hdItems_[hit]);
        } else if (w.volumeIndex >= 0 && w.volumeIndex < static_cast<int>(mountedVolumes_.size())) {
            launchVolumeFile(mountedVolumes_[w.volumeIndex].files[hit], &mountedVolumes_[w.volumeIndex]);
        }
    }
}

void MacDesktop::paintPlot(int x, int y, bool usePat) {
    if (x < 0 || x >= PAINT_W || y < 0 || y >= PAINT_H) return;
    if (!usePat) {
        paintCanvas_[static_cast<size_t>(y * PAINT_W + x)] = 0;
        return;
    }
    if (qd_.colorMode()) {
        paintCanvas_[static_cast<size_t>(y * PAINT_W + x)] = static_cast<uint8_t>(paintColorIdx_);
        return;
    }
    const Pattern& pat = QuickDraw::pattern(paintPatIdx_);
    bool bit = (pat[y & 7] & (0x80u >> (x & 7))) != 0;
    paintCanvas_[static_cast<size_t>(y * PAINT_W + x)] = bit ? 1 : 0;
}

void MacDesktop::paintLine(int x0, int y0, int x1, int y1, bool thick, bool erase) {
    int dx = std::abs(x1 - x0), dy = std::abs(y1 - y0);
    int sx = (x0 < x1) ? 1 : -1, sy = (y0 < y1) ? 1 : -1;
    int err = dx - dy;
    while (true) {
        if (thick || erase) {
            int r = erase ? 4 : 2;
            for (int oy = -r; oy <= r; ++oy)
                for (int ox = -r; ox <= r; ++ox)
                    paintPlot(x0 + ox, y0 + oy, !erase);
        } else {
            paintPlot(x0, y0, true);
        }
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 > -dy) { err -= dy; x0 += sx; }
        if (e2 <  dx) { err += dx; y0 += sy; }
    }
}

void MacDesktop::paintFloodFill(int sx, int sy) {
    if (sx < 0 || sx >= PAINT_W || sy < 0 || sy >= PAINT_H) return;
    uint8_t target = paintCanvas_[static_cast<size_t>(sy * PAINT_W + sx)];
    std::vector<uint8_t> vis(PAINT_W * PAINT_H, 0);
    std::queue<std::pair<int, int>> q;
    q.push({sx, sy});
    vis[static_cast<size_t>(sy * PAINT_W + sx)] = 1;
    while (!q.empty()) {
        auto [cx, cy] = q.front(); q.pop();
        paintPlot(cx, cy, true);
        const int dirs[4][2] = {{1,0},{-1,0},{0,1},{0,-1}};
        for (auto& d : dirs) {
            int nx = cx + d[0], ny = cy + d[1];
            if (nx < 0 || nx >= PAINT_W || ny < 0 || ny >= PAINT_H) continue;
            size_t idx = static_cast<size_t>(ny * PAINT_W + nx);
            if (!vis[idx] && paintCanvas_[idx] == target) {
                vis[idx] = 1;
                q.push({nx, ny});
            }
        }
    }
}

void MacDesktop::handleMacPaintDown(const DeskWindow& w, int lx, int ly) {
    (void)w;
    // Tool palette click
    for (int i = 0; i < 10; ++i) {
        int col = i % 2, row = i / 2;
        if (lx >= 4 + col * 20 && lx < 24 + col * 20 && ly >= 6 + row * 22 && ly < 26 + row * 22) {
            paintTool_ = static_cast<PaintTool>(i);
            return;
        }
    }
    // Undo / Clear buttons
    if (lx >= 4 && lx <= 44 && ly >= 122 && ly <= 140) { paintCanvas_ = paintUndo_; return; }
    if (lx >= 4 && lx <= 44 && ly >= 144 && ly <= 162) { paintUndo_ = paintCanvas_; std::fill(paintCanvas_.begin(), paintCanvas_.end(), 0); return; }

    // Pattern / Color strip click
    if (ly >= 187 && ly <= 207) {
        static const int kPaintColors[12] = {1, 8, 7, 6, 5, 3, 10, 2, 9, 4, 13, 0};
        for (int i = 0; i < 12; ++i) {
            if (lx >= 48 + i * 24 && lx <= 70 + i * 24) {
                if (qd_.colorMode()) paintColorIdx_ = kPaintColors[i];
                else paintPatIdx_ = i;
                return;
            }
        }
    }

    // Canvas click
    int cx = lx - 48, cy = ly - 4;
    if (cx >= 0 && cx < PAINT_W && cy >= 0 && cy < PAINT_H) {
        paintUndo_ = paintCanvas_;
        paintDrawing_ = true;
        paintStartX_ = paintLastX_ = cx;
        paintStartY_ = paintLastY_ = cy;
        if (paintTool_ == PaintTool::Bucket) {
            paintFloodFill(cx, cy);
            paintDrawing_ = false;
        } else if (paintTool_ == PaintTool::Pencil) {
            paintPlot(cx, cy, true);
        } else if (paintTool_ == PaintTool::Brush) {
            paintLine(cx, cy, cx, cy, true, false);
        } else if (paintTool_ == PaintTool::Eraser) {
            paintLine(cx, cy, cx, cy, false, true);
        } else if (paintTool_ == PaintTool::Spray) {
            for (int k = 0; k < 18; ++k) {
                int ox = (static_cast<int>(frameCount_ * 37 + k * 73) % 13) - 6;
                int oy = (static_cast<int>(frameCount_ * 53 + k * 41) % 13) - 6;
                if (ox * ox + oy * oy <= 36) paintPlot(cx + ox, cy + oy, true);
            }
        }
    }
}

void MacDesktop::handleMacPaintDrag(const DeskWindow& w, int lx, int ly) {
    (void)w;
    int cx = std::clamp(lx - 48, 0, PAINT_W - 1);
    int cy = std::clamp(ly - 4, 0, PAINT_H - 1);
    if (paintTool_ == PaintTool::Pencil) {
        paintLine(paintLastX_, paintLastY_, cx, cy, false, false);
    } else if (paintTool_ == PaintTool::Brush) {
        paintLine(paintLastX_, paintLastY_, cx, cy, true, false);
    } else if (paintTool_ == PaintTool::Eraser) {
        paintLine(paintLastX_, paintLastY_, cx, cy, false, true);
    } else if (paintTool_ == PaintTool::Spray) {
        for (int k = 0; k < 14; ++k) {
            int ox = (static_cast<int>(frameCount_ * 29 + cx * 7 + k * 59) % 15) - 7;
            int oy = (static_cast<int>(frameCount_ * 43 + cy * 11 + k * 31) % 15) - 7;
            if (ox * ox + oy * oy <= 49) paintPlot(cx + ox, cy + oy, true);
        }
    }
    paintLastX_ = cx;
    paintLastY_ = cy;
}

void MacDesktop::handleMacPaintUp(const DeskWindow& w, int lx, int ly) {
    (void)w;
    int cx = std::clamp(lx - 48, 0, PAINT_W - 1);
    int cy = std::clamp(ly - 4, 0, PAINT_H - 1);
    int x0 = std::min(paintStartX_, cx), x1 = std::max(paintStartX_, cx);
    int y0 = std::min(paintStartY_, cy), y1 = std::max(paintStartY_, cy);

    if (paintTool_ == PaintTool::Line) {
        paintLine(paintStartX_, paintStartY_, cx, cy, false, false);
    } else if (paintTool_ == PaintTool::Rect) {
        paintLine(x0, y0, x1, y0); paintLine(x0, y1, x1, y1);
        paintLine(x0, y0, x0, y1); paintLine(x1, y0, x1, y1);
    } else if (paintTool_ == PaintTool::FillRect) {
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) paintPlot(x, y, true);
    } else if (paintTool_ == PaintTool::Oval || paintTool_ == PaintTool::FillOval) {
        double rx = (x1 - x0) * 0.5, ry = (y1 - y0) * 0.5;
        double mx = x0 + rx, my = y0 + ry;
        if (rx > 0.5 && ry > 0.5) {
            for (int y = y0; y <= y1; ++y) {
                for (int x = x0; x <= x1; ++x) {
                    double dx = (x - mx) / rx, dy = (y - my) / ry;
                    double d = dx * dx + dy * dy;
                    if (paintTool_ == PaintTool::FillOval) {
                        if (d <= 1.0) paintPlot(x, y, true);
                    } else {
                        if (d <= 1.0 && d >= 0.78) paintPlot(x, y, true);
                    }
                }
            }
        }
    }
}

void MacDesktop::handleTeachTextClick(const DeskWindow& w, int lx, int ly) {
    if (ly < 19) {
        const int16_t fids[3] = {FONT_CHICAGO, FONT_GENEVA, FONT_MONACO};
        for (int i = 0; i < 3; ++i) {
            if (lx >= 6 + i * 62 && lx <= 64 + i * 62) { textFont_ = fids[i]; return; }
        }
    } else {
        int maxX = w.rect.width() - 24;
        textCursor_ = hitTestTextCursor(textDoc_, lx, ly, textFont_, 24, maxX, w.scrollY);
    }
}

void MacDesktop::handleCalculatorKey(char ch) {
    auto formatNum = [](double v) -> std::string {
        char buf[32];
        if (std::fabs(v - std::round(v)) < 1e-9 && std::fabs(v) < 1e12) {
            std::snprintf(buf, sizeof(buf), "%.0f", v);
        } else {
            std::snprintf(buf, sizeof(buf), "%.6g", v);
        }
        return buf;
    };

    if (ch == 'c' || ch == 'C' || ch == 27) {
        calcDisplay_ = "0"; calcAcc_ = 0.0; calcOp_ = 0; calcClearOnNext_ = true;
        return;
    }
    if (ch >= '0' && ch <= '9') {
        if (calcClearOnNext_ || calcDisplay_ == "0") { calcDisplay_.assign(1, ch); calcClearOnNext_ = false; }
        else if (calcDisplay_.size() < 12) calcDisplay_.push_back(ch);
        return;
    }
    if (ch == '.') {
        if (calcClearOnNext_) { calcDisplay_ = "0."; calcClearOnNext_ = false; }
        else if (calcDisplay_.find('.') == std::string::npos) calcDisplay_.push_back('.');
        return;
    }
    if (ch == '+' || ch == '-' || ch == '*' || ch == '/' || ch == '=' || ch == '\r' || ch == '\n') {
        double cur = 0.0;
        try { cur = std::stod(calcDisplay_); } catch (...) {}
        if (calcOp_ && !calcClearOnNext_) {
            if (calcOp_ == '+') calcAcc_ += cur;
            else if (calcOp_ == '-') calcAcc_ -= cur;
            else if (calcOp_ == '*') calcAcc_ *= cur;
            else if (calcOp_ == '/') calcAcc_ = (cur != 0.0) ? (calcAcc_ / cur) : 0.0;
            calcDisplay_ = formatNum(calcAcc_);
        } else {
            calcAcc_ = cur;
        }
        calcOp_ = (ch == '=' || ch == '\r' || ch == '\n') ? 0 : ch;
        calcClearOnNext_ = true;
    }
}

void MacDesktop::handleCalculatorClick(const DeskWindow& w, int lx, int ly) {
    (void)w;
    static const char keys[5][4] = {
        {'C', 'C', '=', '*'},
        {'7', '8', '9', '/'},
        {'4', '5', '6', '-'},
        {'1', '2', '3', '+'},
        {'0', '0', '.', '='}
    };
    for (int r = 0; r < 5; ++r) {
        for (int c = 0; c < 4; ++c) {
            if (r == 4 && c == 1) continue;
            int bx = 10 + c * 28, by = 38 + r * 26;
            int bw = (r == 4 && c == 0) ? 50 : 22;
            if (lx >= bx && lx <= bx + bw && ly >= by && ly <= by + 20) {
                handleCalculatorKey(keys[r][c]);
                return;
            }
        }
    }
}

void MacDesktop::shufflePuzzle() {
    for (int i = 0; i < 15; ++i) puzzleTiles_[i] = i + 1;
    puzzleTiles_[15] = 0;
    // Perform 60 valid random slides from solved state so it's ALWAYS solvable!
    int blank = 15;
    uint32_t rng = 0x5A3C19F3u ^ frameCount_;
    for (int step = 0; step < 60; ++step) {
        int r = blank / 4, c = blank % 4;
        int cand[4], n = 0;
        if (r > 0) cand[n++] = blank - 4;
        if (r < 3) cand[n++] = blank + 4;
        if (c > 0) cand[n++] = blank - 1;
        if (c < 3) cand[n++] = blank + 1;
        rng = rng * 1664525u + 1013904223u;
        int pick = cand[(rng >> 16) % n];
        std::swap(puzzleTiles_[blank], puzzleTiles_[pick]);
        blank = pick;
    }
    puzzleMoves_ = 0;
    puzzleSolved_ = false;
}

void MacDesktop::handlePuzzleClick(const DeskWindow& w, int lx, int ly) {
    (void)w;
    if (lx >= 84 && lx <= 136 && ly >= 136 && ly <= 154) {
        shufflePuzzle();
        return;
    }
    if (lx >= 14 && lx < 134 && ly >= 10 && ly < 130) {
        int c = (lx - 14) / 30;
        int r = (ly - 10) / 30;
        int idx = r * 4 + c;
        int blank = -1;
        for (int i = 0; i < 16; ++i) if (puzzleTiles_[i] == 0) blank = i;
        int br = blank / 4, bc = blank % 4;
        if (std::abs(r - br) + std::abs(c - bc) == 1) {
            std::swap(puzzleTiles_[idx], puzzleTiles_[blank]);
            puzzleMoves_++;
            puzzleSolved_ = true;
            for (int i = 0; i < 15; ++i) if (puzzleTiles_[i] != i + 1) puzzleSolved_ = false;
            if (puzzleSolved_ && onBeep) onBeep();
        }
    }
}

void MacDesktop::handleNotePadClick(const DeskWindow& w, int lx, int ly) {
    int fy = w.rect.height() - 20;
    if (lx <= 24 && ly >= fy - 24 && ly <= fy) {
        if (lx + (ly - (fy - 22)) < 22) notePage_ = (notePage_ + 7) % 8;
        else notePage_ = (notePage_ + 1) % 8;
        noteCursors_[notePage_] = std::min(noteCursors_[notePage_], notePages_[notePage_].size());
        return;
    }
    if (ly < fy - 4) {
        noteCursors_[notePage_] = hitTestTextCursor(notePages_[notePage_], lx, ly, FONT_GENEVA, 16, w.rect.width() - 8, 0);
    }
}

void MacDesktop::handleStickiesClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width() - 14;
    int height = w.rect.height();
    if (lx >= width - 46 && lx <= width - 4 && ly >= height - 16 && ly <= height - 4) {
        stickyColor_ = (stickyColor_ + 1) % 4;
        return;
    }
    if (lx < width && ly < height - 16) {
        stickyCursor_ = hitTestTextCursor(stickyText_, lx, ly, FONT_GENEVA, 16, width - 8, w.scrollY);
    }
}

void MacDesktop::handleWebBrowserClick(const DeskWindow& w, int lx, int ly) {
    int vw = w.rect.width() - 16;
    int vh = w.rect.height() - 16;
    auto& web = tb_.webEngine();

    // Row 1 buttons
    if (ly >= 2 && ly <= 20) {
        webUrlFocused_ = false;
        if (lx >= 4 && lx <= 24) { web.goBack(); webUrlInput_ = web.currentUrl(); }
        else if (lx >= 26 && lx <= 46) { web.goForward(); webUrlInput_ = web.currentUrl(); }
        else if (lx >= 50 && lx <= 84) { web.goHome(); webUrlInput_ = web.currentUrl(); }
        else if (lx >= 88 && lx <= 142) { web.navigate("https://www.macintoshrepository.org/"); webUrlInput_ = web.currentUrl(); }
        else if (lx >= 146 && lx <= 192) { web.navigate("about:jstest"); webUrlInput_ = web.currentUrl(); }
        else if (lx >= 196 && lx <= 242) { web.setJsEnabled(!web.jsEnabled()); web.reload(); }
        else if (lx >= vw - 56 && lx <= vw - 30) { web.scrollBy(-64); }
        else if (lx >= vw - 28 && lx <= vw - 4)  { web.scrollBy(64); }
        return;
    }

    // Row 2 URL box / Go button
    if (ly >= 22 && ly <= 39) {
        if (lx >= vw - 32 && lx <= vw - 4) {
            webUrlFocused_ = false;
            web.navigate(webUrlInput_);
        } else {
            web.blurFocusedInput();
            webUrlFocused_ = true;
            webUrlCursor_ = webUrlInput_.size();
        }
        return;
    }

    // Viewport click -> litehtml anchor hit test!
    webUrlFocused_ = false;
    MacRect vp = {43, 2, static_cast<int16_t>(vh - 16), static_cast<int16_t>(vw - 2)};
    if (vp.contains(lx, ly)) {
        if (web.handleClick(lx - vp.left, ly - vp.top, vp)) {
            webUrlInput_ = web.currentUrl();
        }
    }
}

bool MacDesktop::handleControlStripClick(int x, int y) {
    int stripH = 22;
    int top = qd_.screenHeight() - stripH - 4;
    int stripW = controlStripExpanded_ ? 310 : 24;
    if (x < 0 || x >= stripW || y < top || y >= top + stripH) return false;

    // Right collapse/expand tab
    if (x >= stripW - 18) {
        controlStripExpanded_ = !controlStripExpanded_;
        return true;
    }
    if (!controlStripExpanded_) return true;

    int idx = (x - 4) / 48;
    if (idx == 0) {
        qd_.setColorMode(!qd_.colorMode());
        showToast(qd_.colorMode() ? "Switched to Mac OS 7.5.5 Color mode." : "Switched to 1-bit Monochrome mode.");
    } else if (idx == 1) {
        deskPatternIdx_ = (deskPatternIdx_ + 1) % 16;
        mem_.writeBytes(lm::DeskPattern, QuickDraw::pattern(deskPatternIdx_).data(), 8);
    } else if (idx == 2) {
        openOrFocusWindow(DeskWinKind::Stickies, "Stickies", {96, 270, 244, 466});
    } else if (idx == 3) {
        webUrlInput_ = tb_.webEngine().currentUrl();
        openOrFocusWindow(DeskWinKind::WebBrowser, "MacWeb 7.5 (litehtml + QuickJS)", defaultRectForKind(DeskWinKind::WebBrowser));
    } else if (idx == 4) {
        openOrFocusWindow(DeskWinKind::AboutMac, "About This Macintosh", {78, 100, 246, 412});
    } else if (idx == 5) {
        setHiResMode(!qd_.hiResMode());
    }
    return true;
}

void MacDesktop::handleControlPanelClick(const DeskWindow& w, int lx, int ly) {
    (void)w;
    for (int i = 0; i < 16; ++i) {
        int col = i % 8, row = i / 8;
        if (lx >= 14 + col * 32 && lx <= 40 + col * 32 && ly >= 28 + row * 28 && ly <= 50 + row * 28) {
            deskPatternIdx_ = i;
            mem_.writeBytes(lm::DeskPattern, QuickDraw::pattern(i).data(), 8);
            return;
        }
    }
    // Color Macintosh (Mac II) toggle checkbox at (14, 94)
    if (lx >= 14 && lx <= 240 && ly >= 90 && ly <= 108) {
        qd_.setColorMode(!qd_.colorMode());
        return;
    }
    // High-Resolution Mode (1024x684) toggle checkbox at (14, 112)
    if (lx >= 14 && lx <= 260 && ly >= 110 && ly <= 128) {
        setHiResMode(!qd_.hiResMode());
        return;
    }
}

void MacDesktop::handleAboutClick(const DeskWindow& w, int lx, int ly) {
    if (lx >= 116 && lx <= 194 && ly >= 136 && ly <= 156) {
        closeWindow(w.id);
    }
}

// =========================================================================
// Mac OS 7.5.5 Grow Box, Interactive Scrollbar & Text Cursor Navigation Helpers
// =========================================================================

bool MacDesktop::windowHasGrowBox(const DeskWindow& w) const {
    return (w.kind == DeskWinKind::FinderHD || w.kind == DeskWinKind::FinderVolume ||
            w.kind == DeskWinKind::TeachText || w.kind == DeskWinKind::WebBrowser);
}

MacRect MacDesktop::windowGrowRect(const DeskWindow& w) const {
    return {static_cast<int16_t>(w.rect.bottom - 16),
            static_cast<int16_t>(w.rect.right - 16),
            w.rect.bottom,
            w.rect.right};
}

void MacDesktop::getWindowMinSize(const DeskWindow& w, int& minW, int& minH) const {
    if (w.kind == DeskWinKind::WebBrowser) {
        minW = 320;
        minH = 180;
    } else {
        minW = 180;
        minH = 120;
    }
}

bool MacDesktop::windowHasVScrollBar(const DeskWindow& w) const {
    return (w.kind == DeskWinKind::FinderHD || w.kind == DeskWinKind::FinderVolume ||
            w.kind == DeskWinKind::TeachText || w.kind == DeskWinKind::WebBrowser ||
            w.kind == DeskWinKind::Stickies);
}

MacRect MacDesktop::windowVScrollRect(const DeskWindow& w) const {
    if (w.kind == DeskWinKind::Stickies) {
        return {w.rect.top, static_cast<int16_t>(w.rect.right - 14),
                w.rect.bottom, w.rect.right};
    }
    // Stops cleanly above the 16x16 grow box (shares the 1px border row at bottom - 16)
    return {w.rect.top, static_cast<int16_t>(w.rect.right - 16),
            static_cast<int16_t>(w.rect.bottom - 15), w.rect.right};
}

bool MacDesktop::windowHasHScrollBar(const DeskWindow& w) const {
    return windowHasGrowBox(w);
}

MacRect MacDesktop::windowHScrollRect(const DeskWindow& w) const {
    // Stops cleanly to the left of the 16x16 grow box (shares the 1px border col at right - 16)
    return {static_cast<int16_t>(w.rect.bottom - 16), w.rect.left,
            w.rect.bottom, static_cast<int16_t>(w.rect.right - 15)};
}

void MacDesktop::getWindowHScrollMetrics(const DeskWindow& w, int& scrollPos, int& maxScroll, int& pageSize) const {
    scrollPos = 0;
    maxScroll = 0;
    pageSize = std::max(24, w.rect.width() - 16);
    if ((w.kind == DeskWinKind::FinderHD || w.kind == DeskWinKind::FinderVolume) && listView_) {
        pageSize = std::max(24, w.rect.width() - 18);
        constexpr int kListContentWidth = 310;
        maxScroll = std::max(0, kListContentWidth - pageSize);
        scrollPos = std::clamp(w.scrollX, 0, maxScroll);
    }
}

void MacDesktop::setWindowScrollX(DeskWindow& w, int newScrollX) {
    int hPos = 0, maxHS = 0, hPage = 1;
    getWindowHScrollMetrics(w, hPos, maxHS, hPage);
    w.scrollX = std::clamp(newScrollX, 0, maxHS);
}

bool MacDesktop::handleHScrollBarDown(DeskWindow& w, int gx, int gy) {
    if (!windowHasHScrollBar(w)) return false;
    MacRect bar = windowHScrollRect(w);
    if (!bar.contains(gx, gy)) return false;
    // Never steal clicks from the 16x16 grow box
    if (windowHasGrowBox(w) && windowGrowRect(w).contains(gx, gy)) return false;

    int hPos = 0, maxHS = 0, hPage = 1;
    getWindowHScrollMetrics(w, hPos, maxHS, hPage);
    if (maxHS <= 0) return true; // Consume click inside disabled H-scrollbar strip cleanly

    int bw = bar.width();
    int arrowW = std::min(16, std::max(8, bw / 3));
    MacRect leftBtn  = {bar.top, bar.left, bar.bottom, static_cast<int16_t>(bar.left + arrowW)};
    MacRect rightBtn = {bar.top, static_cast<int16_t>(bar.right - arrowW), bar.bottom, bar.right};
    MacRect track    = {bar.top, leftBtn.right, bar.bottom, rightBtn.left};

    int colStep = 24;
    int pageStep = std::max(colStep, hPage - 18);

    if (leftBtn.contains(gx, gy)) {
        setWindowScrollX(w, hPos - colStep);
        holdHScrollWinId_ = w.id; holdHScrollPart_ = 1; holdHScrollTimer_ = 0;
        return true;
    }
    if (rightBtn.contains(gx, gy)) {
        setWindowScrollX(w, hPos + colStep);
        holdHScrollWinId_ = w.id; holdHScrollPart_ = 2; holdHScrollTimer_ = 0;
        return true;
    }

    int trackW = track.width();
    if (trackW >= 16) {
        int64_t totalW = std::max<int64_t>(1, static_cast<int64_t>(hPage) + maxHS);
        int maxThumbW = std::min(trackW, std::max(16, trackW - 2));
        int thumbW = static_cast<int>(std::clamp<int64_t>((static_cast<int64_t>(trackW) * std::max(16, hPage)) / totalW,
                                                          16, maxThumbW));
        int range = std::max(0, trackW - thumbW);
        int thumbLeft = track.left + (range > 0
            ? static_cast<int>((static_cast<int64_t>(hPos) * range + maxHS / 2) / maxHS)
            : 0);
        MacRect thumb = {bar.top, static_cast<int16_t>(thumbLeft),
                         bar.bottom, static_cast<int16_t>(thumbLeft + thumbW)};
        if (thumb.contains(gx, gy)) {
            dragHScrollWinId_ = w.id;
            dragHScrollGrabX_ = gx - thumb.left;
        } else if (gx < thumb.left) {
            setWindowScrollX(w, hPos - pageStep);
            holdHScrollWinId_ = w.id; holdHScrollPart_ = 3; holdHScrollTimer_ = 0;
        } else if (gx >= thumb.right) {
            setWindowScrollX(w, hPos + pageStep);
            holdHScrollWinId_ = w.id; holdHScrollPart_ = 4; holdHScrollTimer_ = 0;
        }
    }
    return true;
}

void MacDesktop::handleHScrollBarDrag(DeskWindow& w, int gx) {
    if (!windowHasHScrollBar(w)) return;
    int hPos = 0, maxHS = 0, hPage = 1;
    getWindowHScrollMetrics(w, hPos, maxHS, hPage);
    if (maxHS <= 0) return;

    MacRect bar = windowHScrollRect(w);
    int bw = bar.width();
    int arrowW = std::min(16, std::max(8, bw / 3));
    int trackLeft = bar.left + arrowW;
    int trackRight = bar.right - arrowW;
    int trackW = trackRight - trackLeft;
    if (trackW < 16) return;

    int64_t totalW = std::max<int64_t>(1, static_cast<int64_t>(hPage) + maxHS);
    int maxThumbW = std::min(trackW, std::max(16, trackW - 2));
    int thumbW = static_cast<int>(std::clamp<int64_t>((static_cast<int64_t>(trackW) * std::max(16, hPage)) / totalW,
                                                      16, maxThumbW));
    int range = std::max(0, trackW - thumbW);
    if (range <= 0) return;

    int desiredLeft = std::clamp(gx - dragHScrollGrabX_, trackLeft, trackLeft + range);
    int rel = desiredLeft - trackLeft;
    int newScroll = static_cast<int>((static_cast<int64_t>(rel) * maxHS + range / 2) / range);
    setWindowScrollX(w, newScroll);
}

int MacDesktop::computeWrappedTextHeight(const std::string& text, int16_t fontId, int maxX) const {
    int lh = BitmapFonts::lineHeight(fontId) + 1;
    int x = 8;
    int lines = 1;
    for (char ch : text) {
        if (ch == '\n') {
            x = 8;
            lines++;
            continue;
        }
        int cw = BitmapFonts::charWidth(fontId, static_cast<uint8_t>(ch));
        if (x + cw > maxX) {
            x = 8;
            lines++;
        }
        x += cw;
    }
    return lines * lh + 12;
}

void MacDesktop::getWindowScrollMetrics(const DeskWindow& w, int& scrollPos, int& maxScroll, int& pageSize) const {
    scrollPos = 0;
    maxScroll = 0;
    pageSize = std::max(24, w.rect.height() - 32);

    if (w.kind == DeskWinKind::WebBrowser) {
        const auto& web = tb_.webEngine();
        int vh = w.rect.height() - 16;
        pageSize = std::max(40, (vh - 16) - 43);
        maxScroll = std::max(0, web.contentHeight() - pageSize);
        scrollPos = std::clamp(web.scrollY(), 0, maxScroll);
    } else if (w.kind == DeskWinKind::TeachText) {
        pageSize = std::max(24, w.rect.height() - 16 - 24);
        int contentH = computeWrappedTextHeight(textDoc_, textFont_, w.rect.width() - 24);
        maxScroll = std::max(0, contentH - pageSize);
        scrollPos = std::clamp(w.scrollY, 0, maxScroll);
    } else if (w.kind == DeskWinKind::Stickies) {
        pageSize = std::max(24, w.rect.height() - 24);
        int contentH = computeWrappedTextHeight(stickyText_, FONT_GENEVA, w.rect.width() - 22);
        maxScroll = std::max(0, contentH - pageSize);
        scrollPos = std::clamp(w.scrollY, 0, maxScroll);
    } else if (w.kind == DeskWinKind::FinderHD || w.kind == DeskWinKind::FinderVolume) {
        int count = (w.kind == DeskWinKind::FinderHD)
            ? static_cast<int>(hdItems_.size())
            : (w.volumeIndex >= 0 && w.volumeIndex < static_cast<int>(mountedVolumes_.size())
               ? static_cast<int>(mountedVolumes_[w.volumeIndex].files.size()) : 0);
        pageSize = std::max(24, w.rect.height() - 16 - 20);
        int contentH = 0;
        if (listView_) {
            contentH = count * 16 + 12;
        } else {
            int cols = std::max(1, (w.rect.width() - 24) / 92);
            int rows = (count + cols - 1) / cols;
            contentH = rows * 64 + 16;
        }
        maxScroll = std::max(0, contentH - pageSize);
        scrollPos = std::clamp(w.scrollY, 0, maxScroll);
    }
}

void MacDesktop::setWindowScrollY(DeskWindow& w, int newScrollY) {
    int sPos = 0, maxS = 0, pageS = 1;
    getWindowScrollMetrics(w, sPos, maxS, pageS);
    int clamped = std::clamp(newScrollY, 0, maxS);
    if (w.kind == DeskWinKind::WebBrowser) {
        tb_.webEngine().scrollTo(clamped);
    } else {
        w.scrollY = clamped;
    }
}

void MacDesktop::scrollWindowBy(DeskWindow& w, int deltaY) {
    int sPos = 0, maxS = 0, pageS = 1;
    getWindowScrollMetrics(w, sPos, maxS, pageS);
    setWindowScrollY(w, sPos + deltaY);
}

bool MacDesktop::handleVScrollBarDown(DeskWindow& w, int gx, int gy) {
    if (!windowHasVScrollBar(w)) return false;
    if (windowHasGrowBox(w) && windowGrowRect(w).contains(gx, gy)) return false;
    MacRect bar = windowVScrollRect(w);
    if (!bar.contains(gx, gy)) return false;

    int sPos = 0, maxS = 0, pageS = 1;
    getWindowScrollMetrics(w, sPos, maxS, pageS);
    if (maxS <= 0) return true;

    auto g = QuickDraw::computeVScrollBar(bar, sPos, maxS, pageS);
    int lineStep = (w.kind == DeskWinKind::WebBrowser) ? 32
                 : (w.kind == DeskWinKind::TeachText) ? (BitmapFonts::lineHeight(textFont_) + 1)
                 : 24;
    int pageStep = std::max(lineStep, pageS - 18);

    if (g.upBtn.contains(gx, gy)) {
        setWindowScrollY(w, sPos - lineStep);
        holdScrollWinId_ = w.id; holdScrollPart_ = 1; holdScrollTimer_ = 0;
    } else if (g.downBtn.contains(gx, gy)) {
        setWindowScrollY(w, sPos + lineStep);
        holdScrollWinId_ = w.id; holdScrollPart_ = 2; holdScrollTimer_ = 0;
    } else if (!g.thumb.empty() && g.thumb.contains(gx, gy)) {
        dragScrollWinId_ = w.id;
        dragScrollGrabY_ = gy - g.thumb.top;
    } else if (gy < g.thumb.top) {
        setWindowScrollY(w, sPos - pageStep);
        holdScrollWinId_ = w.id; holdScrollPart_ = 3; holdScrollTimer_ = 0;
    } else if (gy >= g.thumb.bottom) {
        setWindowScrollY(w, sPos + pageStep);
        holdScrollWinId_ = w.id; holdScrollPart_ = 4; holdScrollTimer_ = 0;
    }
    return true;
}

void MacDesktop::handleVScrollBarDrag(DeskWindow& w, int gy) {
    if (!windowHasVScrollBar(w)) return;
    int sPos = 0, maxS = 0, pageS = 1;
    getWindowScrollMetrics(w, sPos, maxS, pageS);
    if (maxS <= 0) return;

    MacRect bar = windowVScrollRect(w);
    auto g = QuickDraw::computeVScrollBar(bar, sPos, maxS, pageS);
    if (g.thumbRange <= 0) return;

    int desiredThumbTop = std::clamp(gy - dragScrollGrabY_, static_cast<int>(g.track.top),
                                     static_cast<int>(g.track.top) + g.thumbRange);
    int rel = desiredThumbTop - g.track.top;
    int newScroll = static_cast<int>((static_cast<int64_t>(rel) * maxS + g.thumbRange / 2) / g.thumbRange);
    setWindowScrollY(w, newScroll);
}

size_t MacDesktop::moveTextCursorVertically(const std::string& text, size_t cursor, int dir, int16_t fontId, int maxX) const {
    struct CharPos { int line; int x; };
    std::vector<CharPos> pos(text.size() + 1);
    int x = 8, line = 0;
    for (size_t i = 0; i < text.size(); ++i) {
        pos[i] = {line, x};
        char ch = text[i];
        if (ch == '\n') {
            x = 8;
            line++;
            continue;
        }
        int cw = BitmapFonts::charWidth(fontId, static_cast<uint8_t>(ch));
        if (x + cw > maxX) {
            x = 8;
            line++;
            pos[i] = {line, x};
        }
        x += cw;
    }
    pos[text.size()] = {line, x};

    size_t c = std::min(cursor, text.size());
    int curLine = pos[c].line;
    int targetX = pos[c].x;
    int targetLine = curLine + dir;
    if (targetLine < 0) return 0;
    if (targetLine > line) return text.size();

    size_t bestIdx = c;
    int bestDist = 1000000;
    for (size_t i = 0; i <= text.size(); ++i) {
        if (pos[i].line == targetLine) {
            int d = std::abs(pos[i].x - targetX);
            if (d < bestDist) {
                bestDist = d;
                bestIdx = i;
            }
        }
    }
    return bestIdx;
}

size_t MacDesktop::hitTestTextCursor(const std::string& text, int clickX, int clickY, int16_t fontId,
                                     int startY, int maxX, int scrollY) const {
    int lh = BitmapFonts::lineHeight(fontId) + 1;
    int ascent = BitmapFonts::fontAscent(fontId);
    int x = 8;
    int y = startY + ascent - scrollY;
    size_t bestIdx = text.size();
    int bestScore = 1000000;

    auto consider = [&](size_t idx, int cx, int cy) {
        int lineCenterY = cy - ascent / 2;
        int dy = std::abs(clickY - lineCenterY);
        int dx = std::abs(clickX - cx);
        int score = dy * 16 + dx;
        if (score < bestScore) {
            bestScore = score;
            bestIdx = idx;
        }
    };

    for (size_t i = 0; i < text.size(); ++i) {
        char ch = text[i];
        if (ch == '\n') {
            consider(i, x, y);
            x = 8;
            y += lh;
            continue;
        }
        int cw = BitmapFonts::charWidth(fontId, static_cast<uint8_t>(ch));
        if (x + cw > maxX) {
            x = 8;
            y += lh;
        }
        consider(i, x, y);
        x += cw;
    }
    consider(text.size(), x, y);
    return bestIdx;
}

void MacDesktop::ensureTextCursorVisible(DeskWindow& w, const std::string& text, size_t cursor,
                                         int16_t fontId, int startY, int maxX, int viewH) {
    (void)startY;
    int lh = BitmapFonts::lineHeight(fontId) + 1;
    int x = 8, line = 0;
    size_t c = std::min(cursor, text.size());
    for (size_t i = 0; i < c; ++i) {
        char ch = text[i];
        if (ch == '\n') { x = 8; line++; continue; }
        int cw = BitmapFonts::charWidth(fontId, static_cast<uint8_t>(ch));
        if (x + cw > maxX) { x = 8; line++; }
        x += cw;
    }
    int curTop = line * lh;
    int curBot = curTop + lh + 4;
    if (curTop < w.scrollY) setWindowScrollY(w, curTop);
    else if (curBot > w.scrollY + viewH) setWindowScrollY(w, curBot - viewH);
}

} // namespace mac
