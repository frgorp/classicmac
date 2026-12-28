#include "mac_desktop.h"
#include "archive_extractor.h"
#include "host_volume.h"
#include "m68k_asm.h"
#include <algorithm>
#include <cctype>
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

static const Icon32& iconFolder() {
    static const char* art[32] = {
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "...#########....................",
        "..#WWWWWWWWW#...................",
        ".#WWWWWWWWWWW################...",
        ".#WWWWWWWWWWWWWWWWWWWWWWWWWWW#..",
        ".#WWWWWWWWWWWWWWWWWWWWWWWWWWW#..",
        ".#WWWWWWWWWWWWWWWWWWWWWWWWWWW#..",
        ".#WWWWWWWWWWWWWWWWWWWWWWWWWWW#..",
        ".#WWWWWWWWWWWWWWWWWWWWWWWWWWW#..",
        ".#WWWWWWWWWWWWWWWWWWWWWWWWWWW#..",
        ".#WWWWWWWWWWWWWWWWWWWWWWWWWWW#..",
        ".#WWWWWWWWWWWWWWWWWWWWWWWWWWW#..",
        ".#WWWWWWWWWWWWWWWWWWWWWWWWWWW#..",
        ".#WWWWWWWWWWWWWWWWWWWWWWWWWWW#..",
        ".#WWWWWWWWWWWWWWWWWWWWWWWWWWW#..",
        ".#WWWWWWWWWWWWWWWWWWWWWWWWWWW#..",
        ".#WWWWWWWWWWWWWWWWWWWWWWWWWWW#..",
        ".#WWWWWWWWWWWWWWWWWWWWWWWWWWW#..",
        ".#WWWWWWWWWWWWWWWWWWWWWWWWWWW#..",
        ".#WWWWWWWWWWWWWWWWWWWWWWWWWWW#..",
        ".#############################..",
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

static const Icon32& iconTrashFull() {
    static const char* art[32] = {
        "................................",
        "............########............",
        "...........#WWWWWWWW#...........",
        ".....######################.....",
        "....#WWWWWWWWWWWWWWWWWWWWWW#....",
        "....########################....",
        ".....#WWWWWWWWWWWWWWWWWWWW#.....",
        "....#WWW#WWWW#WWWW#WWWW#WWW#....",
        "....#WWW#WWWW#WWWW#WWWW#WWW#....",
        "....#WWW#WWWW#WWWW#WWWW#WWW#....",
        "...#WWWW#WWWW#WWWW#WWWW#WWWW#...",
        "...#WWWW#WWWW#WWWW#WWWW#WWWW#...",
        "...#WWWW#WWWW#WWWW#WWWW#WWWW#...",
        "...#WWWW#WWWW#WWWW#WWWW#WWWW#...",
        "...#WWWW#WWWW#WWWW#WWWW#WWWW#...",
        "...#WWWW#WWWW#WWWW#WWWW#WWWW#...",
        "...#WWWW#WWWW#WWWW#WWWW#WWWW#...",
        "...#WWWW#WWWW#WWWW#WWWW#WWWW#...",
        "...#WWWW#WWWW#WWWW#WWWW#WWWW#...",
        "....#WWW#WWWW#WWWW#WWWW#WWW#....",
        "....#WWW#WWWW#WWWW#WWWW#WWW#....",
        "....#WWW#WWWW#WWWW#WWWW#WWW#....",
        ".....#WW#WWWW#WWWW#WWWW#WW#.....",
        ".....#WW#WWWW#WWWW#WWWW#WW#.....",
        "......#WWWWWWWWWWWWWWWWWW#......",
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

static const char* const* colorArtFolder() {
    static const char* const art[32] = {
        "................................",
        "................................",
        "................................",
        "................................",
        "................................",
        "...#########....................",
        "..#SSSSSSSSS#...................",
        ".#SSSSSSSSSSS################...",
        ".#WWWWWWWWWWWWWWWWWWWWWWWWWWW#..",
        ".#WSSSSSSSSSSSSSSSSSSSSSSSSSB#..",
        ".#WSSSSSSSSSSSSSSSSSSSSSSSSSB#..",
        ".#WSSSSSSSSSSSSSSSSSSSSSSSSSB#..",
        ".#WSSSSSSSSSSSSSSSSSSSSSSSSSB#..",
        ".#WSSSSSSSSSSSSSSSSSSSSSSSSSB#..",
        ".#WSSSSSSSSSSSSSSSSSSSSSSSSSB#..",
        ".#WSSSSSSSSSSSSSSSSSSSSSSSSSB#..",
        ".#WSSSSSSSSSSSSSSSSSSSSSSSSSB#..",
        ".#WSSSSSSSSSSSSSSSSSSSSSSSSSB#..",
        ".#WSSSSSSSSSSSSSSSSSSSSSSSSSB#..",
        ".#WSSSSSSSSSSSSSSSSSSSSSSSSSB#..",
        ".#WSSSSSSSSSSSSSSSSSSSSSSSSSB#..",
        ".#WSSSSSSSSSSSSSSSSSSSSSSSSSB#..",
        ".#WSSSSSSSSSSSSSSSSSSSSSSSSSB#..",
        ".#WBBBBBBBBBBBBBBBBBBBBBBBBBB#..",
        ".#############################..",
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

static const char* const* colorArtTrashFull() {
    static const char* const art[32] = {
        "................................",
        "............########............",
        "...........#GGGGGGGG#...........",
        ".....######################.....",
        "....#WWWWGGGGGGGGGGGGGGDDDD#....",
        "....########################....",
        ".....#WWGGGGGGGGGGGGGGGGDD#.....",
        "....#WWG#GGGG#GGGG#GGGG#GDD#....",
        "....#WWG#GGGG#GGGG#GGGG#GDD#....",
        "....#WWG#GGGG#GGGG#GGGG#GDD#....",
        "...#WWGG#GGGG#GGGG#GGGG#GGDD#...",
        "...#WWGG#GGGG#GGGG#GGGG#GGDD#...",
        "...#WWGG#GGGG#GGGG#GGGG#GGDD#...",
        "...#WWGG#GGGG#GGGG#GGGG#GGDD#...",
        "...#WWGG#GGGG#GGGG#GGGG#GGDD#...",
        "...#WWGG#GGGG#GGGG#GGGG#GGDD#...",
        "...#WWGG#GGGG#GGGG#GGGG#GGDD#...",
        "...#WWGG#GGGG#GGGG#GGGG#GGDD#...",
        "...#WWGG#GGGG#GGGG#GGGG#GGDD#...",
        "....#WWG#GGGG#GGGG#GGGG#GDD#....",
        "....#WWG#GGGG#GGGG#GGGG#GDD#....",
        "....#WWG#GGGG#GGGG#GGGG#GDD#....",
        ".....#GG#GGGG#GGGG#GGGG#DD#.....",
        ".....#GG#GGGG#GGGG#GGGG#DD#.....",
        "......#GGGGGGGGGGGGGGGGDD#......",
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

static const Icon32& iconTextClipping() {
    static const char* art[32] = {
        "................................",
        "................................",
        ".....#################..........",
        "....#WWWWWWWWWWWWWWWWW#.........",
        "....#WWWWWWWWWWWWWWWWW##........",
        "....#WWWWWWWWWWWWWWWWW#W#.......",
        "....#WWWWWWWWWWWWWWWWW#WW#......",
        "....#WWWWWWWWWWWWWWWWW#####.....",
        "....#WW#############WWWWWW#.....",
        "....#WWWWWWWWWWWWWWWWWWWWW#.....",
        "....#WW#################WW#.....",
        "....#WWWWWWWWWWWWWWWWWWWWW#.....",
        "....#WW#############WWWWWW#.....",
        "....#WWWWWWWWWWWWWWWWWWWWW#.....",
        "....#WW###############WWWW#.....",
        "....#WWWWWWWWWWWWWWWWWWWWW#.....",
        "....#WW###########WWWWWWWW#.....",
        "....#WWWWWWWWWWWWWWWWWWWWW#.....",
        "....#WW################WWW#.....",
        "....#WWWWWWWWWWWWWWWWWWWWW#.....",
        "....#WWWWWWWWWWWWWWWWWWWWW#.....",
        "....#W##WW##WW##WW##WW##WW#.....",
        "....##WW##WW##WW##WW##WW###.....",
        "................................",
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

static const char* const* colorArtTextClipping() {
    static const char* const art[32] = {
        "................................",
        "................................",
        ".....#################..........",
        "....#WWWWWWWWWWWWWWWWW#.........",
        "....#WWWWWWWWWWWWWWWWW##........",
        "....#WWWWWWWWWWWWWWWWW#G#.......",
        "....#WWWWWWWWWWWWWWWWW#GG#......",
        "....#WWWWWWWWWWWWWWWWW#####.....",
        "....#WWBBBBBBBBBBBBBWWWWWW#.....",
        "....#WWWWWWWWWWWWWWWWWWWWW#.....",
        "....#WWDDDDDDDDDDDDDDDDDWW#.....",
        "....#WWWWWWWWWWWWWWWWWWWWW#.....",
        "....#WWBBBBBBBBBBBBBWWWWWW#.....",
        "....#WWWWWWWWWWWWWWWWWWWWW#.....",
        "....#WWDDDDDDDDDDDDDDDWWWW#.....",
        "....#WWWWWWWWWWWWWWWWWWWWW#.....",
        "....#WWBBBBBBBBBBBWWWWWWWW#.....",
        "....#WWWWWWWWWWWWWWWWWWWWW#.....",
        "....#WWDDDDDDDDDDDDDDDDWWW#.....",
        "....#WWWWWWWWWWWWWWWWWWWWW#.....",
        "....#WWWWWWWWWWWWWWWWWWWWW#.....",
        "....#W##WW##WW##WW##WW##WW#.....",
        "....##WW##WW##WW##WW##WW###.....",
        "................................",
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

static std::string toLowerCopy(const std::string& s) {
    std::string out = s;
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

static std::string formatWithCommas(uint64_t v) {
    std::string raw = std::to_string(v);
    std::string out;
    int len = static_cast<int>(raw.size());
    for (int i = 0; i < len; ++i) {
        if (i > 0 && ((len - i) % 3) == 0) out.push_back(',');
        out.push_back(raw[static_cast<size_t>(i)]);
    }
    return out;
}

static std::string formatSizeK(uint32_t bytes, bool isFolder, bool calcFolderSizes = false) {
    if (isFolder && !calcFolderSizes) return "--";
    uint32_t eff = (isFolder && bytes == 0) ? 4096u : bytes;
    uint32_t k = std::max<uint32_t>(1, (eff + 1023u) / 1024u);
    return formatWithCommas(k) + " K";
}

// Upgraded Color MacPaint 16-swatch palette (QuickDraw::macColor indices; 0 = white)
static const int kPaintPalette16[16] = {1, 8, 7, 6, 5, 3, 10, 2, 9, 4, 13, 11, 12, 14, 15, 0};

// Deterministic per-item Finder "Date Modified" (days since Jan 1, 1993 -> spans 1993..1996)
static int finderModDays(const std::string& name) {
    uint32_t h = 2166136261u;
    for (char c : name) {
        h ^= static_cast<uint8_t>(std::tolower(static_cast<unsigned char>(c)));
        h *= 16777619u;
    }
    return static_cast<int>(h % (4u * 365u + 280u));
}

static std::string finderModDateString(const std::string& name) {
    static const char* kMonths[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                      "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    static const int kMonthDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int days = finderModDays(name);
    int year = 1993;
    while (true) {
        int ylen = (year % 4 == 0) ? 366 : 365;
        if (days < ylen) break;
        days -= ylen;
        ++year;
    }
    int month = 0;
    while (month < 11) {
        int mlen = kMonthDays[month] + ((month == 1 && year % 4 == 0) ? 1 : 0);
        if (days < mlen) break;
        days -= mlen;
        ++month;
    }
    char buf[24];
    std::snprintf(buf, sizeof(buf), "%s %d, %d", kMonths[month], days + 1, year);
    return buf;
}

// System 7.5.5 Desktop Pattern Color Schemes (fg, bg) for the 16 pattern swatches in Color Mode!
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
    tb_.onExitImmersive = [this]() {
        setImmersiveMode(false);
        if (onRequestImmersiveMode) onRequestImmersiveMode(false);
    };
    ppcTb_.onExitImmersive = [this]() {
        setImmersiveMode(false);
        if (onRequestImmersiveMode) onRequestImmersiveMode(false);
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
        desktopIcons_.push_back({mountedVolumes_.back().name, qd_.screenWidth() - 56, 98 + idx * 62, 2, idx, -1, false});
        if (isArch) {
            showToast("Downloaded " + mountedVolumes_.back().name + " - right-click to Extract!");
        } else {
            showToast("Downloaded & mounted: " + mountedVolumes_.back().name);
        }
    };
    reset(false);
}

void MacDesktop::reset(bool fastBoot, bool extensionsOff) {
    tb_.reset();
    ppcTb_.reset();
    mem_.reset();
    cpu_.reset();
    ppcCpu_.reset();
    qd_.reset();

    bootPhase_ = fastBoot ? 2 : 0;
    bootTimer_ = 0;
    extensionsOffBoot_ = extensionsOff;
    bootExtShownCount_ = 0;
    shutDownScreen_ = false;
    frameCount_ = 0;
    if (extensions_.empty()) {
        seedDefaultExtensions();
    }
    extMgrScrollY_ = 0;
    extMgrSelected_ = -1;
    controlStripScrollOff_ = 0;
    openStripModuleIdx_ = -1;
    hoverStripPopupItem_ = -1;
    systemFolderSelected_ = -1;
    desktopClippings_.clear();
    nextClippingId_ = 1;
    cdPlaying_ = false;
    cdPaused_ = false;
    cdDiscInserted_ = true;
    cdShuffle_ = false;
    cdRepeat_ = false;
    cdTrackIdx_ = 0;
    cdElapsedTicks_ = 0;
    cdNoteStep_ = 0;
    pendingEraseVolIdx_ = -1;
    jigsawDragPieceIdx_ = -1;
    jigsawDragOffX_ = 0;
    jigsawDragOffY_ = 0;
    initJigsawPuzzle(3, 0);
    launcherTab_ = 0;
    menuBarShowDate_ = false;
    webTabs_.clear();
    webTabs_.reserve(8);
    webTabs_.push_back(WebBrowserTab{"about:home", "Home", 0, {}});
    activeWebTab_ = 0;
    if (webBookmarks_.empty()) seedDefaultBookmarks();
    webBookmarksOpen_ = false;
    webBookmarkHover_ = -1;
    if (simpleSounds_.empty()) seedSimpleSounds();
    simpleSoundSel_ = 1;
    soundRecording_ = false;
    soundRecordedNotes_.clear();
    soundLastKeyIdx_ = -1;
    soundKeyFlashTimer_ = 0;
    dfaSelectedVol_ = 0;
    dfaLog_.clear();
    dfaStatus_ = "Ready";
    dfaLogScroll_ = 0;
    webHistory_.clear();
    webHistoryOpen_ = false;
    webHistoryHover_ = -1;
    lastPPCRequest_.clear();
    mapHomeIdx_ = 0;
    mapUseKm_ = false;
    mapQuery_.clear();
    mapSelectCity(0);
    guideTab_ = 0;
    guideTopic_ = 0;
    guideArticle_ = -1;
    guideQuery_.clear();
    guideSearched_ = false;
    guideCoachTimer_ = 0;
    guideCoachRect_ = {0, 0, 0, 0};
    textFace_ = 0;
    speechVoice_ = 0;
    speechRate_ = 180;
    speakAlerts_ = false;
    dragSpeechRateSlider_ = false;
    spokenAlertCount_ = 0;
    appleSubmenus_ = true;
    recentAppsMax_ = 8;
    recentDocsMax_ = 8;
    stickyKeys_ = false;
    stickyShiftLatched_ = false;
    stickyCmdLatched_ = false;
    slowKeys_ = false;
    slowKeysCooldown_ = 0;
    slowKeysLastCode_ = 0;
    mouseKeys_ = false;
    closeView2x_ = false;
    fontSuitcaseSel_ = 0;
    useDesktopPatternPreset_ = false;
    desktopPatternPresetIdx_ = 0;
    patternBrowserIdx_ = 0;
    confirmEmptyTrash_ = true;
    speakingTicks_ = 0;
    lastSpokenText_.clear();
    textFindOpen_ = false;
    textFindFocused_ = false;
    textFindQuery_.clear();
    textFindIdx_ = -1;
    screenSaverActive_ = false;
    screenSaverFrame_ = 0;
    screenSaverGrace_ = 0;
    idleTicks_ = 0;
    paintBrushSize_ = 3;
    renameActive_ = false;
    renameKind_ = 0;
    renameIndex_ = -1;
    renameWinId_ = -1;
    renameBuffer_.clear();
    userFolderName_.clear();
    folderContents_.clear();
    nextFolderId_ = 1;
    folderDragWin_ = -1;
    folderDragIdx_ = -1;
    folderDragActive_ = false;
    scriptBeeps_ = 0;
    scriptLastSpeech_.clear();
    scriptLastDialog_.clear();
    scriptLog_.clear();
    scriptVars_.clear();
    scriptResult_.clear();
    scriptError_.clear();
    scriptErrorLine_ = 0;
    scriptStatus_ = "Ready";
    loadScriptPreset(0);
    menuBlinkTicks_ = 0;
    printQueue_.clear();
    printJobsCompleted_ = 0;
    printJobsCancelled_ = 0;
    dblTestCount_ = 0;
    dblTestFlash_ = 0;
    keyTestText_.clear();
    lastClickValid_ = false;
    tb_.setImmersiveMode(immersiveMode_);
    ppcTb_.setImmersiveMode(immersiveMode_);
    dragPatternEditor_ = false;
    listView_ = false;
    finderSortCol_ = FinderSortCol::Name;
    finderSortAsc_ = true;
    balloonHelpEnabled_ = false;
    finderHidden_ = false;
    openMenu_ = -1;
    hoverMenuItem_ = -1;
    openSubmenu_ = -1;
    hoverSubmenuItem_ = -1;
    contextMenu_ = ContextMenuState{};
    dragWinId_ = -1;
    dragOffX_ = 0;
    dragOffY_ = 0;
    dragOutlineActive_ = false;
    dragOutlineRect_ = MacRect{};
    resizeWinId_ = -1;
    resizeOffX_ = 0;
    resizeOffY_ = 0;
    dragIconIdx_ = -1;
    dragIconOutlineActive_ = false;
    dragIconOutlineX_ = 0;
    dragIconOutlineY_ = 0;
    dragIconStartX_ = 0;
    dragIconStartY_ = 0;
    dragAlertVolSlider_ = false;
    dragSpeechRateSlider_ = false;
    dragFinderWinId_ = -1;
    dragFinderItemIdx_ = -1;
    dragFinderStartX_ = 0;
    dragFinderStartY_ = 0;
    dragFinderActive_ = false;
    marqueeWinId_ = -1;
    marqueeStartX_ = 0;
    marqueeStartY_ = 0;
    marqueeCurX_ = 0;
    marqueeCurY_ = 0;
    marqueeActive_ = false;
    pendingCloseStickyWinId_ = -1;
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
    itemMeta_.clear();
    expandedFolders_.clear();
    recentApps_.clear();
    recentDocs_.clear();
    trashItems_.clear();
    getInfoTarget_ = GetInfoTarget{};
    findQuery_.clear();
    findQueryCursor_ = 0;
    findResults_.clear();
    findSelectedResult_ = -1;
    findExecuted_ = false;
    findScrollY_ = 0;
    typeSelectBuf_.clear();
    typeSelectLastTick_ = 0;

    // Desktop icons (positioned cleanly along right edge for active resolution!)
    int sw = qd_.screenWidth();
    int sh = qd_.screenHeight();
    desktopIcons_.clear();
    desktopIcons_.push_back({"Macintosh HD", sw - 56, 34, 0, -1, -1, false});
    desktopIcons_.push_back({"Trash", sw - 56, sh - 60, 1, -1, -1, false});

    // Re-attach any mounted volumes as desktop icons
    for (size_t i = 0; i < mountedVolumes_.size(); ++i) {
        desktopIcons_.push_back({mountedVolumes_[i].name, sw - 56, 98 + static_cast<int>(i) * 62, 2, static_cast<int>(i), -1, false});
    }

    // Virtual Macintosh HD contents (Mac OS 7.5.5)
    auto mkHD = [](const char* nm, int icon, const char* act, uint32_t ft, uint32_t cr, uint32_t sz, bool folder) {
        HDItem it;
        it.name = nm; it.iconType = icon; it.actionId = act;
        it.fileType = ft; it.creator = cr; it.sizeBytes = sz; it.isFolder = folder;
        return it;
    };
    hdItems_.clear();
    hdItems_.reserve(14);
    hdItems_.push_back(mkHD("MacWeb 7.5 (OS)",  4, "web_os",         fourCC("APPL"), fourCC("MW75"), 524288, false));
    hdItems_.push_back(mkHD("MacWeb (68k)",     3, "68k:browser",    fourCC("APPL"), fourCC("MW68"), 196608, false));
    hdItems_.push_back(mkHD("MacWeb (PPC)",     3, "ppc:browser",    fourCC("APPL"), fourCC("MWPP"), 262144, false));
    hdItems_.push_back(mkHD("SimpleText",       0, "teachtext",      fourCC("APPL"), fourCC("ttxt"),  86016, false));
    hdItems_.push_back(mkHD("MacPaint",         1, "macpaint",       fourCC("APPL"), fourCC("MPNT"), 114688, false));
    hdItems_.push_back(mkHD("Stickies",         2, "stickies",       fourCC("APPL"), fourCC("notz"),  53248, false));
    hdItems_.push_back(mkHD("Read Me 7.5.5",    2, "readme",         fourCC("TEXT"), fourCC("ttxt"),   2048, false));
    hdItems_.push_back(mkHD("Bounce (68k)",     3, "68k:bounce",     fourCC("APPL"), fourCC("BNCE"),  24576, false));
    hdItems_.push_back(mkHD("QuickDraw (68k)",  3, "68k:qd",         fourCC("APPL"), fourCC("QDDM"),  28672, false));
    hdItems_.push_back(mkHD("Mandelbrot (PPC)", 3, "ppc:mandelbrot", fourCC("APPL"), fourCC("MNDL"), 131072, false));
    hdItems_.push_back(mkHD("QuickDraw (PPC)",  3, "ppc:quickdraw",  fourCC("APPL"), fourCC("QDPP"),  98304, false));
    hdItems_.push_back(mkHD("System Folder",    5, "sysfolder",      fourCC("fldr"), fourCC("MACS"), 393216, true));
    hdItems_.push_back(mkHD("Graphing Calculator (PPC)", 3, "ppc:graphcalc", fourCC("APPL"), fourCC("GRPH"), 245760, false));
    hdItems_.push_back(mkHD("Launcher",         4, "launcher",       fourCC("APPL"), fourCC("LNCH"),  65536, false));
    hdItems_.push_back(mkHD("Raytracer (PPC)",  3, "ppc:raytrace",   fourCC("APPL"), fourCC("RAYT"), 196608, false));
    hdItems_.push_back(mkHD("Synth (PPC)",      3, "ppc:synth",      fourCC("APPL"), fourCC("SNTH"), 163840, false));
    hdItems_.push_back(mkHD("Life (PPC)",       3, "ppc:life",       fourCC("APPL"), fourCC("LIFE"), 131072, false));
    hdItems_.push_back(mkHD("3D Solid (PPC)",   3, "ppc:cube3d",     fourCC("APPL"), fourCC("CU3D"), 131072, false));
    hdItems_.push_back(mkHD("Plasma & Fire (PPC)", 3, "ppc:plasma",  fourCC("APPL"), fourCC("PLSM"), 131072, false));
    hdItems_.push_back(mkHD("Particle Physics (PPC)", 3, "ppc:particles", fourCC("APPL"), fourCC("PRTC"), 131072, false));
    hdItems_.push_back(mkHD("3D Maze (PPC)",          3, "ppc:maze3d",    fourCC("APPL"), fourCC("MZ3D"), 131072, false));

    webUrlInput_ = "about:home";
    webUrlCursor_ = webUrlInput_.size();
    webUrlSelAnchor_ = webUrlCursor_;
    webUrlViewStart_ = 0;
    webUrlFocused_ = false;
    webUrlSelecting_ = false;
    webUrlClickCount_ = 0;
    webUrlLastClickFrame_ = 0;
    webFindOpen_ = false;
    webFindFocused_ = false;
    webFindInput_.clear();
    webFindCursor_ = 0;
    webFindSelAnchor_ = 0;
    webFindViewStart_ = 0;
    webFindSelecting_ = false;
    webFindClickCount_ = 0;
    webFindLastClickFrame_ = 0;
    webSelecting_ = false;
    webLastVp_ = MacRect{};
    webSnapUrl_.clear();
    webSnapStatus_.clear();
    webSnapContentH_ = 0;
    webSnapScrollY_ = 0;
    webAutoRefreshCount_ = 0;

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
    textSelAnchor_ = textCursor_;
    textSelecting_ = false;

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
    for (int i = 0; i < 8; ++i) {
        noteCursors_[i] = notePages_[i].size();
        noteSelAnchors_[i] = noteCursors_[i];
    }
    noteSelecting_ = false;
    notePage_ = 0;

    // Init Mac OS 7.5.5 Stickies (6 classic pastel colors + multi-note store)
    stickyNotes_.clear();
    stickyNotes_.reserve(4);
    nextStickyNoteId_ = 1;
    {
        StickyNote first;
        first.id = nextStickyNoteId_++;
        first.text = "Mac OS 7.5.5 Stickies!\n\n- Double-click any window\n  title bar for WindowShade\n- Click pastel swatch to tint\n- Type notes right here!";
        first.cursor = first.text.size();
        first.selAnchor = first.cursor;
        first.color = 0;
        stickyNotes_.push_back(std::move(first));
    }
    stickySelecting_ = false;

    // Init Chooser Desk Accessory
    chooserDriverIdx_ = 0;
    chooserDeviceIdx_ = {0, 0, 0, 0, 0};
    chooserUserCursor_ = chooserUserName_.size();
    chooserUserFocused_ = false;

    // Init Key Caps, Alarm Clock, Scrapbook & Control Panels
    keyCapsText_.clear();
    keyCapsFont_ = FONT_CHICAGO;
    keyCapsShift_ = false;
    keyCapsOption_ = false;
    keyCapsHighlightChar_ = 0;
    keyCapsHighlightTimer_ = 0;
    calcTapeOpen_ = false;
    calcTape_.clear();
    calcTapeScroll_ = 0;
    sysProfTab_ = 0;
    sysProfScroll_ = 0;
    sharingFocusField_ = 0;
    windowShadeSoundCount_ = 0;
    sleeping_ = false;
    sleepFrame_ = 0;
    savedTextDocs_.clear();
    tcpFocusField_ = 0;
    labelNames_ = {"Essential", "Hot", "In Progress", "Cool", "Personal", "Project 1", "Project 2"};
    labelColorIdx_ = {0, 1, 2, 3, 4, 5, 6};
    labelsFocusIdx_ = -1;
    getInfoFocusField_ = -1;
    getInfoMemBuf_.clear();
    webClosedTabs_.clear();
    lastExportedBookmarksHtml_.clear();
    // Sync static label lookup arrays to clean defaults
    setCustomLabelName(0, labelNames_[0]);
    for (int i = 0; i < 7; ++i) {
        setCustomLabelName(i, labelNames_[static_cast<size_t>(i)]);
        setCustomLabelColorIdx(i, labelColorIdx_[static_cast<size_t>(i)]);
    }
    alarmExpanded_ = false;
    alarmEnabled_ = false;
    alarmHour_ = 12;
    alarmMinute_ = 0;
    alarmRinging_ = false;
    seedScrapbookDefaults();
    controlPanelTab_ = 0;
    controlStripExpanded_ = true;

    // Open Macintosh HD window right away so user sees all launchable apps immediately!
    openOrFocusWindow(DeskWinKind::FinderHD, "Macintosh HD", defaultRectForKind(DeskWinKind::FinderHD));
    if (bootPhase_ >= 2) {
        if (showLauncherAtStartup_) {
            openOrFocusWindow(DeskWinKind::Launcher, "Launcher", defaultRectForKind(DeskWinKind::Launcher));
        }
        runStartupItemsIfAllowed();
    }

    render();
}

MacRect MacDesktop::defaultRectForKind(DeskWinKind kind) const {
    bool hi = qd_.hiResMode();
    int sw = qd_.screenWidth();
    int sh = qd_.screenHeight();
    switch (kind) {
        case DeskWinKind::WebBrowser:
            if (sw > 1024 || sh > 684) {
                return {44, 24,
                        static_cast<int16_t>(std::min(sh - 38, 860)),
                        static_cast<int16_t>(std::min(sw - 78, 1280))};
            }
            return hi ? MacRect{44, 24, 646, 946} : MacRect{42, 18, 316, 486};
        case DeskWinKind::TeachText:
            if (sw > 1024 || sh > 684) {
                return {56, 60,
                        static_cast<int16_t>(std::min(sh - 48, 660)),
                        static_cast<int16_t>(std::min(sw - 96, 820))};
            }
            return hi ? MacRect{56, 60, 560, 740} : MacRect{54, 72, 290, 434};
        case DeskWinKind::FinderHD:
            return hi ? MacRect{52, 24, 380, 540} : MacRect{48, 22, 280, 422};
        case DeskWinKind::FinderVolume:
            return hi ? MacRect{76, 60, 420, 580} : MacRect{68, 48, 296, 430};
        case DeskWinKind::FinderTrash:
            return hi ? MacRect{92, 84, 340, 480} : MacRect{78, 56, 286, 404};
        case DeskWinKind::ControlPanel:
            return hi ? MacRect{68, 120, 396, 566} : MacRect{24, 32, 336, 478};
        case DeskWinKind::JigsawPuzzle:
            return hi ? MacRect{80, 440, 376, 808} : MacRect{34, 72, 316, 440};
        case DeskWinKind::Launcher:
            return hi ? MacRect{110, 480, 502, 852} : MacRect{26, 70, 336, 442};
        case DeskWinKind::SimpleSound:
            return hi ? MacRect{86, 140, 370, 524} : MacRect{32, 64, 316, 448};
        case DeskWinKind::DiskFirstAid:
            return hi ? MacRect{86, 540, 394, 960} : MacRect{26, 46, 334, 466};
        case DeskWinKind::MapDA:
            return hi ? MacRect{72, 96, 406, 520} : MacRect{26, 44, 338, 468};
        case DeskWinKind::MacGuide:
            return hi ? MacRect{64, 600, 400, 980} : MacRect{28, 100, 336, 480};
        case DeskWinKind::ScreenSaverCP:
            return hi ? MacRect{120, 320, 404, 720} : MacRect{40, 56, 324, 456};
        case DeskWinKind::FinderFolder:
            return hi ? MacRect{110, 150, 370, 560} : MacRect{80, 60, 290, 400};
        case DeskWinKind::ScriptEditor:
            return hi ? MacRect{60, 420, 470, 940} : MacRect{26, 20, 336, 492};
        case DeskWinKind::ScriptDialog: {
            int16_t lx = static_cast<int16_t>((sw - 360) / 2);
            int16_t ty = static_cast<int16_t>((sh - 120) / 2);
            return {ty, lx, static_cast<int16_t>(ty + 120), static_cast<int16_t>(lx + 360)};
        }
        case DeskWinKind::PageSetupDialog: {
            int16_t lx = static_cast<int16_t>((sw - 380) / 2);
            int16_t ty = static_cast<int16_t>(std::max(30, (sh - 200) / 2 - 40));
            return {ty, lx, static_cast<int16_t>(ty + 200), static_cast<int16_t>(lx + 380)};
        }
        case DeskWinKind::PrintDialog: {
            int16_t lx = static_cast<int16_t>((sw - 400) / 2);
            int16_t ty = static_cast<int16_t>(std::max(30, (sh - 220) / 2 - 40));
            return {ty, lx, static_cast<int16_t>(ty + 220), static_cast<int16_t>(lx + 400)};
        }
        case DeskWinKind::PrintMonitor:
            return hi ? MacRect{420, 560, 640, 980} : MacRect{110, 60, 330, 470};
        case DeskWinKind::MouseKeyboardCP:
            return hi ? MacRect{100, 300, 390, 690} : MacRect{36, 60, 326, 450};
        case DeskWinKind::SystemProfiler:
            return hi ? MacRect{62, 70, 412, 560} : MacRect{26, 22, 332, 488};
        case DeskWinKind::SharingSetup:
            return hi ? MacRect{96, 80, 404, 510} : MacRect{32, 40, 332, 470};
        case DeskWinKind::EnergySaver:
            return hi ? MacRect{92, 92, 372, 512} : MacRect{36, 46, 316, 466};
        case DeskWinKind::TcpIp:
            return hi ? MacRect{76, 60, 384, 510} : MacRect{28, 32, 332, 482};
        case DeskWinKind::LabelsCP:
            return hi ? MacRect{92, 140, 396, 520} : MacRect{30, 56, 334, 436};
        case DeskWinKind::NumbersCP:
            return hi ? MacRect{76, 48, 388, 496} : MacRect{26, 26, 334, 474};
        case DeskWinKind::StartupItems:
            return hi ? MacRect{96, 520, 376, 892} : MacRect{36, 70, 316, 442};
        case DeskWinKind::ColorCP:
            return hi ? MacRect{64, 34, 376, 466} : MacRect{28, 36, 332, 468};
        case DeskWinKind::DesktopPatterns:
            return hi ? MacRect{76, 48, 396, 476} : MacRect{22, 24, 342, 452};
        case DeskWinKind::SpeechCP:
            return hi ? MacRect{96, 496, 386, 896} : MacRect{32, 56, 322, 456};
        case DeskWinKind::AppleMenuOpt:
            return hi ? MacRect{76, 36, 362, 436} : MacRect{32, 36, 318, 436};
        case DeskWinKind::EasyAccessCP:
            return hi ? MacRect{76, 464, 382, 864} : MacRect{26, 56, 332, 456};
        case DeskWinKind::FontSuitcase:
            return hi ? MacRect{400, 120, 668, 700} : MacRect{42, 16, 310, 496};
        case DeskWinKind::Calculator: {
            int16_t cw = calcTapeOpen_ ? 312 : 126;
            return {66, 330, 260, static_cast<int16_t>(330 + cw)};
        }
        case DeskWinKind::TextClipping:
            return hi ? MacRect{112, 260, 312, 560} : MacRect{70, 92, 254, 392};
        case DeskWinKind::AudioCDPlayer:
            return hi ? MacRect{120, 560, 274, 876} : MacRect{88, 96, 242, 412};
        case DeskWinKind::EraseDiskConfirm: {
            int16_t lx = static_cast<int16_t>((sw - 344) / 2);
            int16_t ty = static_cast<int16_t>((sh - 126) / 2);
            return {ty, lx, static_cast<int16_t>(ty + 126), static_cast<int16_t>(lx + 344)};
        }
        case DeskWinKind::ExtensionsManager:
            if (hi) {
                int16_t lx = static_cast<int16_t>(std::clamp((sw - 456) / 2, 24, std::max(24, sw - 472)));
                int16_t ty = static_cast<int16_t>(std::clamp((sh - 348) / 2, 46, std::max(46, sh - 376)));
                return {ty, lx, static_cast<int16_t>(ty + 348), static_cast<int16_t>(lx + 456)};
            }
            return {38, 32, 312, 476};
        case DeskWinKind::SystemFolder:
            return hi ? MacRect{96, 48, 342, 572} : MacRect{62, 6, 296, 506};
        case DeskWinKind::KeyCaps:
            return hi ? MacRect{110, 180, 286, 540} : MacRect{76, 76, 252, 436};
        case DeskWinKind::AlarmClock:
            return hi ? MacRect{64, 520, 96, 678} : MacRect{52, 316, 84, 474};
        case DeskWinKind::Scrapbook:
            return hi ? MacRect{78, 170, 322, 514} : MacRect{50, 74, 294, 418};
        case DeskWinKind::Chooser:
            return hi ? MacRect{72, 160, 344, 560} : MacRect{44, 56, 316, 456};
        case DeskWinKind::StickyCloseConfirm: {
            int16_t lx = static_cast<int16_t>((sw - 332) / 2);
            int16_t ty = static_cast<int16_t>((sh - 122) / 2);
            return {ty, lx, static_cast<int16_t>(ty + 122), static_cast<int16_t>(lx + 332)};
        }
        case DeskWinKind::RestartConfirm:
        case DeskWinKind::ShutDownConfirm: {
            int16_t lx = static_cast<int16_t>((sw - 336) / 2);
            int16_t ty = static_cast<int16_t>((sh - 118) / 2);
            return {ty, lx, static_cast<int16_t>(ty + 118), static_cast<int16_t>(lx + 336)};
        }
        case DeskWinKind::AboutMac:
            return hi ? MacRect{90, 240, 338, 624} : MacRect{50, 68, 298, 444};
        case DeskWinKind::GetInfo:
            return hi ? MacRect{86, 340, 356, 624} : MacRect{46, 116, 310, 396};
        case DeskWinKind::FindFile:
            return hi ? MacRect{76, 180, 356, 600} : MacRect{46, 64, 302, 448};
        case DeskWinKind::EmptyTrashConfirm: {
            int16_t lx = static_cast<int16_t>((sw - 324) / 2);
            int16_t ty = static_cast<int16_t>((sh - 122) / 2);
            return {ty, lx, static_cast<int16_t>(ty + 122), static_cast<int16_t>(lx + 324)};
        }
        default:
            return {64, 64, 280, 420};
    }
}

void MacDesktop::repositionDesktopIconsForScreen() {
    int sw = qd_.screenWidth();
    int sh = qd_.screenHeight();
    int volRow = 0;
    int clipRow = 0;
    for (auto& ic : desktopIcons_) {
        if (ic.iconKind == 0) { ic.x = sw - 56; ic.y = 34; }
        else if (ic.iconKind == 1) { ic.x = sw - 56; ic.y = sh - 60; }
        else if (ic.iconKind == 3) {
            ic.x = std::max(16, sw - 134);
            ic.y = 34 + (clipRow++) * 64;
        } else {
            ic.x = sw - 56;
            ic.y = 98 + (volRow++) * 62;
        }
    }
}

void MacDesktop::applyDisplayResolution(int width, int height) {
    int reqW = std::clamp(width, 512, 3840);
    int reqH = std::clamp(height, 342, 2160);
    bool prevHi = qd_.hiResMode();

    if (reqW == static_cast<int>(SCREEN_WIDTH) && reqH == static_cast<int>(SCREEN_HEIGHT)) {
        qd_.setHiResMode(false);
    } else if (reqW == static_cast<int>(HIRES_SCREEN_WIDTH) && reqH == static_cast<int>(HIRES_SCREEN_HEIGHT)) {
        qd_.setHiResMode(true);
    } else {
        qd_.setDisplayMode(reqW, reqH, 1);
    }

    int sw = qd_.screenWidth();
    int sh = qd_.screenHeight();
    bool newHi = qd_.hiResMode();

    openMenu_ = -1;
    hoverMenuItem_ = -1;
    openSubmenu_ = -1;
    hoverSubmenuItem_ = -1;
    contextMenu_.open = false;
    openStripModuleIdx_ = -1;
    hoverStripPopupItem_ = -1;
    controlStripScrollOff_ = 0;

    repositionDesktopIconsForScreen();

    for (auto& w : windows_) {
        if (w.zoomed) {
            w.rect = {42, 8, static_cast<int16_t>(sh - 32), static_cast<int16_t>(sw - 64)};
        } else if ((w.kind == DeskWinKind::WebBrowser || w.kind == DeskWinKind::TeachText) &&
                   (prevHi != newHi || w.rect.right > sw - 16 || w.rect.bottom > sh - 24)) {
            w.rect = defaultRectForKind(w.kind);
            w.zoomed = false;
        } else {
            int maxW = std::max(140, sw - 40);
            int maxH = std::max(96, sh - 56);
            int ww = std::min(w.rect.width(), maxW);
            int wh = std::min(w.rect.height(), maxH);
            int nx = std::clamp<int>(w.rect.left, 8, std::max(8, sw - ww - 16));
            int ny = std::clamp<int>(w.rect.top, 42, std::max(42, sh - wh - 24));
            w.rect = {static_cast<int16_t>(ny), static_cast<int16_t>(nx),
                      static_cast<int16_t>(ny + wh), static_cast<int16_t>(nx + ww)};
        }
        int sPos = 0, maxS = 0, pageS = 1;
        getWindowScrollMetrics(w, sPos, maxS, pageS);
        setWindowScrollY(w, sPos);
        int hPos = 0, maxHS = 0, hPage = 1;
        getWindowHScrollMetrics(w, hPos, maxHS, hPage);
        setWindowScrollX(w, hPos);
    }

    mousePos_.h = static_cast<int16_t>(std::clamp<int>(mousePos_.h, 0, std::max(0, sw - 1)));
    mousePos_.v = static_cast<int16_t>(std::clamp<int>(mousePos_.v, 0, std::max(0, sh - 1)));

    char buf[96];
    std::snprintf(buf, sizeof(buf), "Display resolution set to %dx%d.", sw, sh);
    showToast(buf);
    render();
}

void MacDesktop::setImmersiveMode(bool active) {
    immersiveMode_ = active;
    tb_.setImmersiveMode(active);
    ppcTb_.setImmersiveMode(active);
    openMenu_ = -1;
    openSubmenu_ = -1;
    openStripModuleIdx_ = -1;
    hoverStripPopupItem_ = -1;
    if (!tb_.isAppRunning() && !ppcTb_.isAppRunning()) {
        showToast(active ? "Immersive Mode active (Apple menu -> Exit Immersive Mode)."
                         : "Exited Immersive Mode.");
        render();
    }
}

void MacDesktop::setHiResMode(bool hiRes) {
    int targetW = hiRes ? static_cast<int>(HIRES_SCREEN_WIDTH) : static_cast<int>(SCREEN_WIDTH);
    int targetH = hiRes ? static_cast<int>(HIRES_SCREEN_HEIGHT) : static_cast<int>(SCREEN_HEIGHT);
    if (qd_.hiResMode() == hiRes && qd_.screenWidth() == targetW && qd_.screenHeight() == targetH) return;
    applyDisplayResolution(targetW, targetH);
    showToast(hiRes ? "Switched to High-Resolution Mode (1024x684)." : "Switched to Classic Resolution (512x342).");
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
    desktopIcons_.push_back({mv.name, qd_.screenWidth() - 56, 98 + idx * 62, 2, idx, -1, false});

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

    desktopIcons_.push_back({mv.name, qd_.screenWidth() - 56, 98 + idx * 62, 2, idx, -1, false});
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
    desktopIcons_.push_back({mv.name, qd_.screenWidth() - 56, 98 + idx * 62, 2, idx, -1, false});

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
    if (id == "browser-ppc" || id == "macweb-ppc" || id == "ppc-browser" ||
        id == "mandelbrot-ppc" || id == "mandelbrot" ||
        id == "quickdraw-ppc" || id == "qd-ppc" || id == "bounce-ppc" ||
        id == "graphcalc-ppc" || id == "graphcalc" ||
        id == "raytrace-ppc" || id == "raytrace" || id == "raytracer-ppc" || id == "raytracer" ||
        id == "synth-ppc" || id == "synth" || id == "life-ppc" || id == "life" ||
        id == "cube3d-ppc" || id == "cube3d" || id == "3d-ppc" ||
        id == "plasma-ppc" || id == "plasma" ||
        id == "particles-ppc" || id == "particles" ||
        id == "maze3d-ppc" || id == "maze-ppc" || id == "maze3d") {
        return launchBuiltinPPCApp(id);
    }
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

    if (ppcTb_.isAppRunning()) ppcTb_.stopApplication();
    std::string err;
    bool ok = tb_.launchApplication(name, rf, err);
    if (ok) {
        recordRecentApp({name, "builtin_68k", id, -1, -1, -1});
    } else {
        showToast(err);
    }
    return ok;
}

bool MacDesktop::launchBuiltinPPCApp(const std::string& id) {
    lastPPCRequest_ = id;
    if (id == "raytrace-ppc" || id == "raytrace" || id == "raytracer-ppc" || id == "raytracer") {
        lastPPCRequest_ = "raytrace-ppc";
        bootPhase_ = 2;
        if (tb_.isAppRunning()) tb_.stopApplication();
        ppcTb_.setAudio(tb_.audio());
        ppcTb_.setWebEngine(&tb_.webEngine());
        if (!vfsPersistDir_.empty()) {
            ppcTb_.vfs().setHostPersistDir(vfsPersistDir_);
        }
        std::string err;
        bool ok = ppcTb_.launchDemo("raytrace-ppc", err);
        if (ok) {
            recordRecentApp({"Raytracer (PPC)", "builtin_ppc", "raytrace-ppc", -1, -1, -1});
            showToast("Launched PowerPC native 32-bit Raytracer (PPC).");
        } else {
            showToast(err.empty() ? "Failed to launch Raytracer (PPC)." : ("Raytracer (PPC): " + err));
        }
        return ok;
    }
    if (id == "synth-ppc" || id == "synth") {
        lastPPCRequest_ = "synth-ppc";
        bootPhase_ = 2;
        if (tb_.isAppRunning()) tb_.stopApplication();
        ppcTb_.setAudio(tb_.audio());
        ppcTb_.setWebEngine(&tb_.webEngine());
        if (!vfsPersistDir_.empty()) {
            ppcTb_.vfs().setHostPersistDir(vfsPersistDir_);
        }
        std::string err;
        bool ok = ppcTb_.launchDemo("synth-ppc", err);
        if (ok) {
            recordRecentApp({"Synth (PPC)", "builtin_ppc", "synth-ppc", -1, -1, -1});
            showToast("Launched PowerPC native 32-bit Synth (PPC).");
        } else {
            showToast(err.empty() ? "Failed to launch Synth (PPC)." : ("Synth (PPC): " + err));
        }
        return ok;
    }
    if (id == "life-ppc" || id == "life") {
        lastPPCRequest_ = "life-ppc";
        bootPhase_ = 2;
        if (tb_.isAppRunning()) tb_.stopApplication();
        ppcTb_.setAudio(tb_.audio());
        ppcTb_.setWebEngine(&tb_.webEngine());
        if (!vfsPersistDir_.empty()) {
            ppcTb_.vfs().setHostPersistDir(vfsPersistDir_);
        }
        std::string err;
        bool ok = ppcTb_.launchDemo("life-ppc", err);
        if (ok) {
            recordRecentApp({"Life (PPC)", "builtin_ppc", "life-ppc", -1, -1, -1});
            showToast("Launched PowerPC native 32-bit Conway's Life Lab (PPC).");
        } else {
            showToast(err.empty() ? "Failed to launch Life (PPC)." : ("Life (PPC): " + err));
        }
        return ok;
    }
    if (id == "cube3d-ppc" || id == "cube3d" || id == "3d-ppc") {
        lastPPCRequest_ = "cube3d-ppc";
        bootPhase_ = 2;
        if (tb_.isAppRunning()) tb_.stopApplication();
        ppcTb_.setAudio(tb_.audio());
        ppcTb_.setWebEngine(&tb_.webEngine());
        if (!vfsPersistDir_.empty()) {
            ppcTb_.vfs().setHostPersistDir(vfsPersistDir_);
        }
        std::string err;
        bool ok = ppcTb_.launchDemo("cube3d-ppc", err);
        if (ok) {
            recordRecentApp({"3D Solid (PPC)", "builtin_ppc", "cube3d-ppc", -1, -1, -1});
            showToast("Launched PowerPC native 32-bit 3D Solid Renderer (PPC).");
        } else {
            showToast(err.empty() ? "Failed to launch 3D Solid (PPC)." : ("3D Solid (PPC): " + err));
        }
        return ok;
    }
    if (id == "plasma-ppc" || id == "plasma") {
        lastPPCRequest_ = "plasma-ppc";
        bootPhase_ = 2;
        if (tb_.isAppRunning()) tb_.stopApplication();
        ppcTb_.setAudio(tb_.audio());
        ppcTb_.setWebEngine(&tb_.webEngine());
        if (!vfsPersistDir_.empty()) {
            ppcTb_.vfs().setHostPersistDir(vfsPersistDir_);
        }
        std::string err;
        bool ok = ppcTb_.launchDemo("plasma-ppc", err);
        if (ok) {
            recordRecentApp({"Plasma & Fire (PPC)", "builtin_ppc", "plasma-ppc", -1, -1, -1});
            showToast("Launched PowerPC native 32-bit Plasma & Fire (PPC).");
        } else {
            showToast(err.empty() ? "Failed to launch Plasma & Fire (PPC)." : ("Plasma & Fire (PPC): " + err));
        }
        return ok;
    }
    if (id == "particles-ppc" || id == "particles") {
        lastPPCRequest_ = "particles-ppc";
        bootPhase_ = 2;
        if (tb_.isAppRunning()) tb_.stopApplication();
        ppcTb_.setAudio(tb_.audio());
        ppcTb_.setWebEngine(&tb_.webEngine());
        if (!vfsPersistDir_.empty()) {
            ppcTb_.vfs().setHostPersistDir(vfsPersistDir_);
        }
        std::string err;
        bool ok = ppcTb_.launchDemo("particles-ppc", err);
        if (ok) {
            recordRecentApp({"Particle Physics (PPC)", "builtin_ppc", "particles-ppc", -1, -1, -1});
            showToast("Launched PowerPC native 32-bit Particle Physics (PPC).");
        } else {
            showToast(err.empty() ? "Failed to launch Particle Physics (PPC)." : ("Particle Physics (PPC): " + err));
        }
        return ok;
    }
    if (id == "maze3d-ppc" || id == "maze-ppc" || id == "maze3d") {
        lastPPCRequest_ = "maze3d-ppc";
        bootPhase_ = 2;
        if (tb_.isAppRunning()) tb_.stopApplication();
        ppcTb_.setAudio(tb_.audio());
        ppcTb_.setWebEngine(&tb_.webEngine());
        if (!vfsPersistDir_.empty()) {
            ppcTb_.vfs().setHostPersistDir(vfsPersistDir_);
        }
        std::string err;
        bool ok = ppcTb_.launchDemo("maze3d-ppc", err);
        if (ok) {
            recordRecentApp({"3D Maze (PPC)", "builtin_ppc", "maze3d-ppc", -1, -1, -1});
            showToast("Launched PowerPC native 32-bit 3D Maze (PPC).");
        } else {
            showToast(err.empty() ? "Failed to launch 3D Maze (PPC)." : ("3D Maze (PPC): " + err));
        }
        return ok;
    }
    std::string appName;
    std::string canonicalId;
    std::vector<uint8_t> dataFork;
    ResourceFork rf;
    bool built = false;

    if (id == "graphcalc-ppc" || id == "graphcalc") {
        bootPhase_ = 2;
        if (tb_.isAppRunning()) tb_.stopApplication();
        ppcTb_.setAudio(tb_.audio());
        ppcTb_.setWebEngine(&tb_.webEngine());
        if (!vfsPersistDir_.empty()) {
            ppcTb_.vfs().setHostPersistDir(vfsPersistDir_);
        }
        std::string err;
        bool ok = ppcTb_.launchDemo("graphcalc-ppc", err);
        if (ok) {
            recordRecentApp({"Graphing Calculator (PPC)", "builtin_ppc", "graphcalc-ppc", -1, -1, -1});
            showToast("Launched PowerPC native Graphing Calculator (PPC).");
        } else {
            showToast(err.empty() ? "Failed to launch Graphing Calculator (PPC)." : err);
        }
        return ok;
    }

    if (id == "browser-ppc" || id == "macweb-ppc" || id == "ppc-browser" || id == "browser") {
        appName = "MacWeb (PPC)";
        canonicalId = "browser-ppc";
        built = buildMacWebPPCApp(dataFork, rf);
    } else if (id == "mandelbrot-ppc" || id == "mandelbrot") {
        appName = "Mandelbrot (PPC)";
        canonicalId = "mandelbrot-ppc";
        built = buildMandelbrotPPCApp(dataFork, rf);
    } else if (id == "quickdraw-ppc" || id == "qd-ppc" || id == "quickdraw") {
        appName = "QuickDraw (PPC)";
        canonicalId = "quickdraw-ppc";
        built = buildQuickDrawPPCApp(dataFork, rf);
    } else if (id == "bounce-ppc" || id == "bounce") {
        appName = "Bounce (PPC)";
        canonicalId = "bounce-ppc";
        built = buildBouncePPCApp(dataFork, rf);
    } else {
        return false;
    }

    bootPhase_ = 2;
    if (tb_.isAppRunning()) tb_.stopApplication();
    ppcTb_.setAudio(tb_.audio());
    ppcTb_.setWebEngine(&tb_.webEngine());
    if (!vfsPersistDir_.empty()) {
        ppcTb_.vfs().setHostPersistDir(vfsPersistDir_);
    }

    if (!built) {
        showToast("Failed to build PowerPC app: " + appName);
        return false;
    }
    std::string err;
    bool ok = ppcTb_.launchApplication(appName, dataFork, rf, err);
    if (ok) {
        recordRecentApp({appName, "builtin_ppc", canonicalId, -1, -1, -1});
        showToast("Launched PowerPC native " + appName + ".");
    } else {
        showToast(err.empty() ? ("Failed to launch " + appName + ".") : err);
    }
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
    if (ppcTb_.isAppRunning()) {
        return ppcTb_.isOverSelectableText() ? CURSOR_IBEAM : CURSOR_ARROW;
    }
    if (tb_.isAppRunning()) {
        return tb_.webEngine().isOverSelectableText() ? CURSOR_IBEAM : CURSOR_ARROW;
    }
    if (const auto* w = activeWindow()) {
        if (!w->shaded && w->rect.contains(mousePos_.h, mousePos_.v)) {
            if (w->kind == DeskWinKind::TeachText) {
                if (mousePos_.h < w->rect.right - 16 && mousePos_.v < w->rect.bottom - 16 &&
                    mousePos_.v >= w->rect.top + 19) {
                    return CURSOR_IBEAM;
                }
                return CURSOR_ARROW;
            }
            if (w->kind == DeskWinKind::Stickies) {
                if (mousePos_.h < w->rect.right - 14 && mousePos_.v < w->rect.bottom - 16) {
                    return CURSOR_IBEAM;
                }
                return CURSOR_ARROW;
            }
            if (w->kind == DeskWinKind::NotePad) return CURSOR_IBEAM;
            if (w->kind == DeskWinKind::WebBrowser) {
                int lx = mousePos_.h - w->rect.left;
                int ly = mousePos_.v - w->rect.top;
                if (ly >= 22 && ly <= 38 && lx >= 4 && lx <= w->rect.width() - 52) return CURSOR_IBEAM;
                if (webFindOpen_ && ly >= 45 && ly <= 61 && lx >= 36 && lx <= w->rect.width() - 150) return CURSOR_IBEAM;
                std::string cur = webCursorName();
                if (cur == "text" || cur == "vertical-text") return CURSOR_IBEAM;
                if (cur == "crosshair") return CURSOR_CROSS;
                if (cur == "wait" || cur == "progress") return CURSOR_WATCH;
                if (cur == "move" || cur == "grab" || cur == "grabbing") return CURSOR_PLUS;
                if (cur.empty() && !webLastVp_.empty() && webLastVp_.contains(lx, ly) &&
                    tb_.webEngine().isOverSelectableText()) {
                    return CURSOR_IBEAM;
                }
                return CURSOR_ARROW;
            }
            if (w->kind == DeskWinKind::SharingSetup) {
                int lx = mousePos_.h - w->rect.left;
                int ly = mousePos_.v - w->rect.top;
                if (lx >= 134 && lx <= w->rect.width() - 22 &&
                    ((ly >= 56 && ly <= 74) || (ly >= 82 && ly <= 100) || (ly >= 108 && ly <= 126))) {
                    return CURSOR_IBEAM;
                }
                return CURSOR_ARROW;
            }
            if (w->kind == DeskWinKind::Chooser) {
                int lx = mousePos_.h - w->rect.left;
                int ly = mousePos_.v - w->rect.top;
                if (lx >= 84 && lx <= 226 && ly >= 204 && ly <= 222) return CURSOR_IBEAM;
                return CURSOR_ARROW;
            }
            if (w->kind == DeskWinKind::MacPaint && mousePos_.h >= w->rect.left + 44) return CURSOR_CROSS;
        }
    }
    return CURSOR_ARROW;
}

DeskWindow* MacDesktop::openOrFocusWindow(DeskWinKind kind, const std::string& title, MacRect rect, int volIdx) {
    for (auto& w : windows_) {
        if (w.kind == kind && w.volumeIndex == volIdx) {
            w.title = title;
            w.visible = true;
            if (kind == DeskWinKind::FinderHD || kind == DeskWinKind::FinderVolume || kind == DeskWinKind::FinderTrash) {
                finderHidden_ = false;
            }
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
    w.hasClose = (kind != DeskWinKind::EmptyTrashConfirm && kind != DeskWinKind::StickyCloseConfirm &&
                  kind != DeskWinKind::RestartConfirm && kind != DeskWinKind::ShutDownConfirm &&
                  kind != DeskWinKind::EraseDiskConfirm);
    w.hasZoom = (kind == DeskWinKind::FinderHD || kind == DeskWinKind::FinderVolume ||
                 kind == DeskWinKind::FinderTrash || kind == DeskWinKind::TeachText ||
                 kind == DeskWinKind::WebBrowser);
    w.shaded = false;
    w.zoomed = false;
    w.savedRect = rect;
    w.volumeIndex = volIdx;
    if (kind == DeskWinKind::Stickies) {
        if (stickyNotes_.empty()) {
            StickyNote sn;
            sn.id = nextStickyNoteId_++;
            stickyNotes_.push_back(std::move(sn));
        }
        w.stickyNoteId = stickyNotes_[0].id;
    }
    if (kind == DeskWinKind::FinderHD || kind == DeskWinKind::FinderVolume || kind == DeskWinKind::FinderTrash) {
        finderHidden_ = false;
    }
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
    for (int i = static_cast<int>(windows_.size()) - 1; i >= 0; --i) {
        if (windows_[i].visible) return &windows_[i];
    }
    return nullptr;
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
    if (dragWinId_ == id) { dragWinId_ = -1; dragOutlineActive_ = false; }
    if (dragFinderWinId_ == id) { dragFinderWinId_ = -1; dragFinderItemIdx_ = -1; dragFinderActive_ = false; }
    if (marqueeWinId_ == id) { marqueeWinId_ = -1; marqueeActive_ = false; }
    if (resizeWinId_ == id) { resizeWinId_ = -1; resizeOffX_ = 0; resizeOffY_ = 0; }
    if (dragScrollWinId_ == id) { dragScrollWinId_ = -1; dragScrollGrabY_ = 0; }
    if (holdScrollWinId_ == id) { holdScrollWinId_ = -1; holdScrollPart_ = 0; holdScrollTimer_ = 0; }
    if (dragHScrollWinId_ == id) { dragHScrollWinId_ = -1; dragHScrollGrabX_ = 0; }
    if (holdHScrollWinId_ == id) { holdHScrollWinId_ = -1; holdHScrollPart_ = 0; holdHScrollTimer_ = 0; }
    if (pendingCloseStickyWinId_ == id) pendingCloseStickyWinId_ = -1;
    windows_.erase(std::remove_if(windows_.begin(), windows_.end(),
        [id](const DeskWindow& w) { return w.id == id; }), windows_.end());
}

void MacDesktop::tick() {
    frameCount_++;
    if (toastTimer_ > 0) {
        toastTimer_--;
        if (toastTimer_ == 0) dirty_ = true;
    }
    if (speakingTicks_ > 0) {
        speakingTicks_--;
        if (speakingTicks_ == 0) dirty_ = true;
    }
    if (menuBlinkTicks_ > 0) {
        menuBlinkTicks_--;
        dirty_ = true;
    }
    if (dblTestFlash_ > 0) {
        dblTestFlash_--;
        if (dblTestFlash_ == 0) dirty_ = true;
    }
    tickPrintMonitor();
    // Energy Saver sleep screen breathing LED & idle auto-sleep
    if (sleeping_) {
        sleepFrame_++;
        if ((sleepFrame_ % 4) == 0) dirty_ = true;
        if (dirty_) render();
        return;
    }
    // Classic Mac Screen Saver animation & idle-timeout activation
    if (screenSaverActive_) {
        screenSaverFrame_++;
        if (screenSaverGrace_ > 0) screenSaverGrace_--;
        dirty_ = true;
    } else if (bootPhase_ >= 2 && !shutDownScreen_ && !tb_.isAppRunning() && !ppcTb_.isAppRunning()) {
        int activeSleepMin = (separateDispSleep_ && dispSleepMin_ > 0) ? dispSleepMin_ : sysSleepMin_;
        if (screenSaverTimeoutMin_ > 0 || activeSleepMin > 0) {
            idleTicks_++;
            if (activeSleepMin > 0 && idleTicks_ >= activeSleepMin * 3600) enterSleep();
            else if (screenSaverTimeoutMin_ > 0 && idleTicks_ >= screenSaverTimeoutMin_ * 3600) startScreenSaver();
        }
    }

    if (shutDownScreen_) {
        if (dirty_) render();
        return;
    }

    if (bootPhase_ < 2) {
        bootTimer_++;
        if (bootPhase_ == 0 && bootTimer_ >= 24) {
            bootPhase_ = 1;
            bootTimer_ = 0;
            bootExtShownCount_ = 0;
        } else if (bootPhase_ == 1) {
            if (extensionsOffBoot_) {
                bootExtShownCount_ = 0;
            } else {
                int enabledSys = 0;
                for (const auto& ext : extensions_) {
                    if (ext.category == "System Extension" && ext.enabled) enabledSys++;
                }
                bootExtShownCount_ = std::min(enabledSys, (bootTimer_ + 3) / 4);
            }
            if (bootTimer_ >= 42) {
                bootPhase_ = 2;
                if (showLauncherAtStartup_) {
                    openOrFocusWindow(DeskWinKind::Launcher, "Launcher", defaultRectForKind(DeskWinKind::Launcher));
                }
                runStartupItemsIfAllowed();
            }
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

    // Poll embedded WebEngine live video frames, animated GIFs, requestAnimationFrame,
    // async HTTPS & image fetches, plus scrollbar hold-repeat even while idle!
    {
        auto& web = tb_.webEngine();
        bool polled = web.poll();
        bool hasVisibleWeb = false;
        for (const auto& w : windows_) {
            if (w.kind == DeskWinKind::WebBrowser && w.visible && !w.shaded) {
                hasVisibleWeb = true;
                break;
            }
        }
        bool stateChanged = false;
        if (hasVisibleWeb) {
            if (web.currentUrl() != webSnapUrl_ ||
                web.statusText() != webSnapStatus_ ||
                web.contentHeight() != webSnapContentH_ ||
                web.scrollY() != webSnapScrollY_) {
                stateChanged = true;
                webSnapUrl_ = web.currentUrl();
                webSnapStatus_ = web.statusText();
                webSnapContentH_ = web.contentHeight();
                webSnapScrollY_ = web.scrollY();
            }
        }
        if (polled || stateChanged) {
            noteWebHistoryVisit();
            if (!webUrlFocused_) {
                webUrlInput_ = web.currentUrl();
                webUrlCursor_ = webUrlInput_.size();
                webUrlSelAnchor_ = webUrlCursor_;
            }
            if (hasVisibleWeb) {
                webAutoRefreshCount_++;
            }
            dirty_ = true;
        }
        if (web.isHoldingScrollbar() && web.tickScrollbarHold(16)) {
            dirty_ = true;
        }
    }

    if (slowKeysCooldown_ > 0) slowKeysCooldown_--;

    // Only trigger a blink redraw when a text/URL/Find/Chooser caret is active!
    int blinkPhase = static_cast<int>((frameCount_ / 20) & 1);
    if (blinkPhase != lastBlinkPhase_) {
        lastBlinkPhase_ = blinkPhase;
        if (auto* tw = topWindow(); tw && !tw->shaded &&
            (tw->kind == DeskWinKind::TeachText || tw->kind == DeskWinKind::NotePad ||
             tw->kind == DeskWinKind::Stickies || tw->kind == DeskWinKind::FindFile ||
             (tw->kind == DeskWinKind::Chooser && chooserUserFocused_) ||
             (tw->kind == DeskWinKind::WebBrowser && (webUrlFocused_ || webFindOpen_)))) {
            dirty_ = true;
        }
    }
    if (keyCapsHighlightTimer_ > 0) {
        keyCapsHighlightTimer_--;
        if (keyCapsHighlightTimer_ == 0) {
            keyCapsHighlightChar_ = 0;
            dirty_ = true;
        }
    }

    // AppleCD Audio Player 60 Hz chiptune/ambient track playback & LCD timer
    tickAudioCDPlayer();

    // Flash Menu Bar clock colon separator at 1 Hz when enabled in Date & Time
    if (dtFlashSeparators_ && (frameCount_ % 30) == 0) {
        dirty_ = true;
    }
    if (soundKeyFlashTimer_ > 0) {
        soundKeyFlashTimer_--;
        if (soundKeyFlashTimer_ == 0) {
            soundLastKeyIdx_ = -1;
            dirty_ = true;
        }
    }
    if (guideCoachTimer_ > 0) {
        guideCoachTimer_--;
        if ((guideCoachTimer_ % 10) == 0) dirty_ = true; // Pulse Apple Guide coach mark
    }
    if ((frameCount_ % 15) == 0) {
        for (const auto& mw : windows_) {
            if (mw.kind == DeskWinKind::MapDA && mw.visible && !mw.shaded) {
                dirty_ = true; // Blink Map DA city crosshair
                break;
            }
        }
    }
    if ((frameCount_ % 3) == 0) {
        for (const auto& sw : windows_) {
            if (sw.kind == DeskWinKind::ScreenSaverCP && sw.visible && !sw.shaded) {
                dirty_ = true; // Animate Screen Saver control panel live preview
                break;
            }
        }
    }

    if ((frameCount_ % 60) == 0) {
        // Check Alarm Clock ringing trigger once per second
        if (alarmEnabled_ && !alarmRinging_) {
            std::time_t now = std::time(nullptr);
            std::tm* lt = std::localtime(&now);
            if (lt && lt->tm_hour == alarmHour_ && lt->tm_min == alarmMinute_ && lt->tm_sec == 0) {
                alarmRinging_ = true;
                playAlertSound();
                showToast("Alarm Clock ringing!");
            }
        }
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

    if (shutDownScreen_) {
        renderShutDownScreen();
        return;
    }

    if (bootPhase_ < 2) {
        renderBootScreen();
        return;
    }

    if (tb_.isAppRunning() || ppcTb_.isAppRunning()) {
        return; // Running 68k/PowerPC application owns the QuickDraw framebuffer!
    }

    if (sleeping_) {
        renderSleepScreen();
        return;
    }

    if (screenSaverActive_) {
        renderScreenSaverScene({0, 0, static_cast<int16_t>(qd_.screenHeight()), static_cast<int16_t>(qd_.screenWidth())},
                               screenSaverFrame_, screenSaverMode_, 1.0);
        return;
    }

    // 1. Desktop background pattern (preset 0..15 or live custom 8x8 pattern!)
    renderDesktopBackground();

    // 2. Desktop icons
    renderDesktopIcons();

    // 3. Open windows (back to front; topmost visible window is active)
    int topVisIdx = -1;
    for (int i = static_cast<int>(windows_.size()) - 1; i >= 0; --i) {
        if (windows_[i].visible) { topVisIdx = i; break; }
    }
    for (size_t i = 0; i < windows_.size(); ++i) {
        if (windows_[i].visible) {
            renderWindow(windows_[i], static_cast<int>(i) == topVisIdx);
        }
    }

    // 3.5 Live dotted gray drag/resize/marquee drop outline frame & drag-to-Trash item outline
    if ((dragWinId_ >= 0 && dragOutlineActive_) || resizeWinId_ >= 0 ||
        (dragIconIdx_ >= 0 && dragIconOutlineActive_) ||
        (marqueeWinId_ >= 0 && marqueeActive_)) {
        renderWindowDragOutline();
    }
    if (dragFinderActive_) {
        renderDragPreview();
    }

    // 4. Mac OS 7.5.5 Modular Control Strip (bottom-left floating bar + upward popup menus)
    renderControlStrip();
    if (openStripModuleIdx_ >= 0) {
        renderControlStripPopup();
    }
    if (webBookmarksOpen_) {
        renderWebBookmarksDropdown();
    }
    if (webHistoryOpen_) {
        renderWebHistoryDropdown();
    }
    if (guideCoachTimer_ > 0) {
        renderGuideCoachMark();
    }
    if (renameActive_) {
        renderRenameOverlay();
    }
    if (menuBlinkTicks_ > 0) {
        renderMenuBlink();
    }
    if (folderDragActive_) {
        qd_.resetClip();
        qd_.setOrigin(0, 0);
        qd_.penNormal();
        qd_.frameRect({static_cast<int16_t>(mousePos_.v - 16), static_cast<int16_t>(mousePos_.h - 16),
                       static_cast<int16_t>(mousePos_.v + 16), static_cast<int16_t>(mousePos_.h + 16)});
    }

    // 5. Top Menu Bar, open dropdown, cascading submenu, and right-click context menu
    renderMenuBar();
    if (openMenu_ >= 0) {
        renderOpenDropdown();
        if (openMenu_ == 0 && openSubmenu_ >= 0) {
            renderOpenSubmenu();
        }
    }
    if (contextMenu_.open) {
        renderContextMenu();
    }

    // 5.5 Mac OS 7.5.5 Balloon Help speech bubble overlay
    if (balloonHelpEnabled_ && openMenu_ < 0 && !contextMenu_.open) {
        renderBalloonHelp();
    }

    // 5.75 CloseView 2x Magnifier loupe lens (Easy Access)
    if (closeView2x_) {
        renderCloseViewLens();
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
        if (extensionsOffBoot_) {
            if (qd_.colorMode()) qd_.setForeColor({176, 36, 36});
            qd_.state().txFont = FONT_CHICAGO;
            qd_.drawStringAt(static_cast<int16_t>(box.left + 76), static_cast<int16_t>(box.top + 88), "Extensions Off");
            qd_.setForeColor({0, 0, 0});
            qd_.state().txFont = FONT_GENEVA;
            qd_.drawStringAt(static_cast<int16_t>(box.left + 76), static_cast<int16_t>(box.top + 106),
                             "Starting Up without System Extensions...");
        } else {
            qd_.drawStringAt(static_cast<int16_t>(box.left + 76), static_cast<int16_t>(box.top + 88),
                             "Clean-Room 68000/PPC HLE  -  Zero ROM required");
            qd_.drawStringAt(static_cast<int16_t>(box.left + 76), static_cast<int16_t>(box.top + 106),
                             "Starting Up... (Hold Shift for Extensions Off)");
        }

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

        // Marching Mac OS 7.5.5 Startup Extension Icon Parade along bottom-left!
        if (!extensionsOffBoot_) {
            std::vector<const SystemExtensionInfo*> activeSysExts;
            activeSysExts.reserve(extensions_.size());
            for (const auto& ext : extensions_) {
                if (ext.category == "System Extension" && ext.enabled) {
                    activeSysExts.push_back(&ext);
                }
            }
            int toShow = std::min<int>(bootExtShownCount_, static_cast<int>(activeSysExts.size()));
            int perRow = std::max(1, (sw - 28) / 38);
            auto drawExtBadge32 = [&](int kind, int ex, int ey) {
                if (kind == 0) {
                    // Color QuickDraw palette badge
                    MacRect r = {static_cast<int16_t>(ey), static_cast<int16_t>(ex),
                                 static_cast<int16_t>(ey + 32), static_cast<int16_t>(ex + 32)};
                    if (qd_.colorMode()) qd_.fillRectRGB(r, {244, 244, 250});
                    else qd_.fillRect(r, QuickDraw::PAT_WHITE);
                    qd_.frameRect(r);
                    static const RGBColor kStripes[6] = {
                        {94, 184, 62}, {248, 200, 32}, {244, 128, 36},
                        {224, 56, 56}, {152, 68, 178}, {52, 132, 218}
                    };
                    for (int s = 0; s < 6; ++s) {
                        MacRect sr = {static_cast<int16_t>(ey + 4 + s * 4), static_cast<int16_t>(ex + 4),
                                      static_cast<int16_t>(ey + 8 + s * 4), static_cast<int16_t>(ex + 28)};
                        if (qd_.colorMode()) qd_.fillRectRGB(sr, kStripes[s]);
                        else qd_.fillRect(sr, (s & 1) ? QuickDraw::PAT_GRAY : QuickDraw::PAT_BLACK);
                    }
                } else if (kind == 1) {
                    // Sound Manager speaker icon
                    MacRect r = {static_cast<int16_t>(ey), static_cast<int16_t>(ex),
                                 static_cast<int16_t>(ey + 32), static_cast<int16_t>(ex + 32)};
                    if (qd_.colorMode()) qd_.fillRectRGB(r, {238, 244, 254});
                    else qd_.fillRect(r, QuickDraw::PAT_WHITE);
                    qd_.frameRect(r);
                    MacRect spk = {static_cast<int16_t>(ey + 11), static_cast<int16_t>(ex + 6),
                                   static_cast<int16_t>(ey + 21), static_cast<int16_t>(ex + 13)};
                    if (qd_.colorMode()) qd_.fillRectRGB(spk, {86, 108, 148});
                    else qd_.fillRect(spk, QuickDraw::PAT_BLACK);
                    qd_.frameRect(spk);
                    MacRect cone = {static_cast<int16_t>(ey + 7), static_cast<int16_t>(ex + 13),
                                    static_cast<int16_t>(ey + 25), static_cast<int16_t>(ex + 18)};
                    if (qd_.colorMode()) qd_.fillRectRGB(cone, {136, 158, 198});
                    else qd_.fillRect(cone, QuickDraw::PAT_GRAY);
                    qd_.frameRect(cone);
                    qd_.moveTo(static_cast<int16_t>(ex + 21), static_cast<int16_t>(ey + 11));
                    qd_.lineTo(static_cast<int16_t>(ex + 24), static_cast<int16_t>(ey + 16));
                    qd_.lineTo(static_cast<int16_t>(ex + 21), static_cast<int16_t>(ey + 21));
                    qd_.moveTo(static_cast<int16_t>(ex + 25), static_cast<int16_t>(ey + 8));
                    qd_.lineTo(static_cast<int16_t>(ex + 28), static_cast<int16_t>(ey + 16));
                    qd_.lineTo(static_cast<int16_t>(ex + 25), static_cast<int16_t>(ey + 24));
                } else if (kind == 2) {
                    // Control Strip mini bar icon
                    MacRect r = {static_cast<int16_t>(ey), static_cast<int16_t>(ex),
                                 static_cast<int16_t>(ey + 32), static_cast<int16_t>(ex + 32)};
                    if (qd_.colorMode()) qd_.fillRectRGB(r, {226, 232, 246});
                    else qd_.fillRect(r, QuickDraw::PAT_WHITE);
                    qd_.frameRect(r);
                    MacRect barR = {static_cast<int16_t>(ey + 11), static_cast<int16_t>(ex + 3),
                                    static_cast<int16_t>(ey + 22), static_cast<int16_t>(ex + 29)};
                    if (qd_.colorMode()) qd_.fillRectRGB(barR, {186, 206, 242});
                    else qd_.fillRect(barR, QuickDraw::PAT_LTGRAY);
                    qd_.frameRect(barR);
                    for (int t = 0; t < 3; ++t) {
                        qd_.frameRect({static_cast<int16_t>(ey + 13), static_cast<int16_t>(ex + 5 + t * 7),
                                       static_cast<int16_t>(ey + 20), static_cast<int16_t>(ex + 11 + t * 7)});
                    }
                } else if (kind == 3) {
                    // WindowShade rolled titlebar icon
                    MacRect r = {static_cast<int16_t>(ey), static_cast<int16_t>(ex),
                                 static_cast<int16_t>(ey + 32), static_cast<int16_t>(ex + 32)};
                    if (qd_.colorMode()) qd_.fillRectRGB(r, {244, 244, 250});
                    else qd_.fillRect(r, QuickDraw::PAT_WHITE);
                    qd_.frameRect(r);
                    MacRect tbR = {static_cast<int16_t>(ey + 7), static_cast<int16_t>(ex + 4),
                                   static_cast<int16_t>(ey + 16), static_cast<int16_t>(ex + 28)};
                    if (qd_.colorMode()) qd_.fillRectRGB(tbR, {194, 210, 244});
                    else qd_.fillRect(tbR, QuickDraw::PAT_GRAY);
                    qd_.frameRect(tbR);
                    qd_.frameRect({static_cast<int16_t>(ey + 18), static_cast<int16_t>(ex + 4),
                                   static_cast<int16_t>(ey + 26), static_cast<int16_t>(ex + 28)});
                } else if (kind == 4) {
                    // AppleTalk network icon
                    MacRect r = {static_cast<int16_t>(ey), static_cast<int16_t>(ex),
                                 static_cast<int16_t>(ey + 32), static_cast<int16_t>(ex + 32)};
                    if (qd_.colorMode()) qd_.fillRectRGB(r, {236, 248, 240});
                    else qd_.fillRect(r, QuickDraw::PAT_WHITE);
                    qd_.frameRect(r);
                    MacRect n1 = {static_cast<int16_t>(ey + 5), static_cast<int16_t>(ex + 5),
                                  static_cast<int16_t>(ey + 15), static_cast<int16_t>(ex + 15)};
                    MacRect n2 = {static_cast<int16_t>(ey + 17), static_cast<int16_t>(ex + 17),
                                  static_cast<int16_t>(ey + 27), static_cast<int16_t>(ex + 27)};
                    if (qd_.colorMode()) {
                        qd_.fillRectRGB(n1, {96, 178, 124});
                        qd_.fillRectRGB(n2, {68, 138, 216});
                    } else {
                        qd_.fillRect(n1, QuickDraw::PAT_LTGRAY);
                        qd_.fillRect(n2, QuickDraw::PAT_GRAY);
                    }
                    qd_.frameRect(n1);
                    qd_.frameRect(n2);
                    qd_.moveTo(static_cast<int16_t>(ex + 15), static_cast<int16_t>(ey + 10));
                    qd_.lineTo(static_cast<int16_t>(ex + 22), static_cast<int16_t>(ey + 10));
                    qd_.lineTo(static_cast<int16_t>(ex + 22), static_cast<int16_t>(ey + 17));
                } else if (kind == 5) {
                    // QuickTime 2.5 blue 'Q' badge
                    MacRect r = {static_cast<int16_t>(ey), static_cast<int16_t>(ex),
                                 static_cast<int16_t>(ey + 32), static_cast<int16_t>(ex + 32)};
                    if (qd_.colorMode()) qd_.fillRectRGB(r, {234, 242, 255});
                    else qd_.fillRect(r, QuickDraw::PAT_WHITE);
                    qd_.frameRect(r);
                    MacRect ov = {static_cast<int16_t>(ey + 5), static_cast<int16_t>(ex + 5),
                                  static_cast<int16_t>(ey + 25), static_cast<int16_t>(ex + 25)};
                    if (qd_.colorMode()) qd_.setForeColor({36, 108, 214});
                    qd_.state().penW = 2; qd_.state().penH = 2;
                    qd_.frameOval(ov);
                    qd_.moveTo(static_cast<int16_t>(ex + 17), static_cast<int16_t>(ey + 17));
                    qd_.lineTo(static_cast<int16_t>(ex + 27), static_cast<int16_t>(ey + 27));
                    qd_.penNormal();
                    qd_.setForeColor({0, 0, 0});
                } else if (kind == 6) {
                    // Open Transport TCP/IP globe badge
                    MacRect r = {static_cast<int16_t>(ey), static_cast<int16_t>(ex),
                                 static_cast<int16_t>(ey + 32), static_cast<int16_t>(ex + 32)};
                    if (qd_.colorMode()) qd_.fillRectRGB(r, {236, 246, 254});
                    else qd_.fillRect(r, QuickDraw::PAT_WHITE);
                    qd_.frameRect(r);
                    MacRect gl = {static_cast<int16_t>(ey + 4), static_cast<int16_t>(ex + 4),
                                  static_cast<int16_t>(ey + 28), static_cast<int16_t>(ex + 28)};
                    if (qd_.colorMode()) qd_.fillOval(gl, QuickDraw::PAT_LTGRAY);
                    qd_.frameOval(gl);
                    qd_.moveTo(static_cast<int16_t>(ex + 4), static_cast<int16_t>(ey + 16));
                    qd_.lineTo(static_cast<int16_t>(ex + 28), static_cast<int16_t>(ey + 16));
                    qd_.moveTo(static_cast<int16_t>(ex + 16), static_cast<int16_t>(ey + 4));
                    qd_.lineTo(static_cast<int16_t>(ex + 16), static_cast<int16_t>(ey + 28));
                } else if (kind == 7) {
                    if (qd_.colorMode()) qd_.drawColorIcon32(colorArtAppDiamond(), ex, ey);
                    else qd_.drawIcon32(iconAppDiamond().img, iconAppDiamond().mask, ex, ey);
                } else if (kind == 8) {
                    if (qd_.colorMode()) qd_.drawColorIcon32(colorArt68kChip(), ex, ey);
                    else qd_.drawIcon32(icon68kChip().img, icon68kChip().mask, ex, ey);
                } else {
                    if (qd_.colorMode()) qd_.drawColorIcon32(colorArtHardDisk(), ex, ey);
                    else qd_.drawIcon32(iconHardDisk().img, iconHardDisk().mask, ex, ey);
                }
            };
            for (int e = 0; e < toShow; ++e) {
                int row = e / perRow;
                int col = e % perRow;
                int ex = 14 + col * 38;
                int ey = sh - 40 - row * 38;
                drawExtBadge32(activeSysExts[static_cast<size_t>(e)]->iconKind, ex, ey);
            }
        }
    }
    qd_.drawDesktopCorners();
}

static const RGBColor kLabelSwatchPalette[8] = {
    {255, 100,   2}, // 0: Orange
    {221,   9,   7}, // 1: Red
    {242,   8, 132}, // 2: Magenta
    {  2, 171, 234}, // 3: Cyan
    {  0,   0, 212}, // 4: Blue
    { 31, 183,  20}, // 5: Green
    {112,  62,  16}, // 6: Brown
    {132,  42, 198}, // 7: Purple
};
static std::array<std::string, 7> gLiveLabelNames = {
    "Essential", "Hot", "In Progress", "Cool", "Personal", "Project 1", "Project 2"
};
static std::array<uint8_t, 7> gLiveLabelColors = {0, 1, 2, 3, 4, 5, 6};

RGBColor MacDesktop::labelColor(uint8_t labelIdx) {
    if (labelIdx == 0 || labelIdx > 7) return {0, 0, 0};
    return kLabelSwatchPalette[gLiveLabelColors[static_cast<size_t>(labelIdx - 1)] & 7u];
}

const char* MacDesktop::labelName(uint8_t labelIdx) {
    if (labelIdx == 0 || labelIdx > 7) return "None";
    return gLiveLabelNames[static_cast<size_t>(labelIdx - 1)].c_str();
}

static void drawTintedColorIcon32(QuickDraw& qd, const char* const* art, const Icon32& mono,
                                  int x, int y, bool selected, uint8_t labelIdx) {
    if (qd.colorMode()) {
        qd.drawColorIcon32(art, x, y, selected);
        if (labelIdx >= 1 && labelIdx <= 7) {
            RGBColor tint = MacDesktop::labelColor(labelIdx);
            const uint8_t* cfb = qd.colorFramebuffer();
            int sw = qd.screenWidth();
            int sh = qd.screenHeight();
            MacRect clip = qd.state().clipRect;
            int ox = qd.state().origin.h;
            int oy = qd.state().origin.v;
            for (int r = 0; r < 32; ++r) {
                int gy = oy + y + r;
                if (gy < clip.top || gy >= clip.bottom || gy < 0 || gy >= sh) continue;
                for (int c = 0; c < 32; ++c) {
                    char ch = art[r][c];
                    if (ch == '.' || ch == '#') continue;
                    int gx = ox + x + c;
                    if (gx < clip.left || gx >= clip.right || gx < 0 || gx >= sw) continue;
                    size_t off = static_cast<size_t>(gy * sw + gx) * 3u;
                    uint8_t rr = static_cast<uint8_t>((static_cast<int>(cfb[off + 0]) * 52 + static_cast<int>(tint.r) * 48) / 100);
                    uint8_t gg = static_cast<uint8_t>((static_cast<int>(cfb[off + 1]) * 52 + static_cast<int>(tint.g) * 48) / 100);
                    uint8_t bb = static_cast<uint8_t>((static_cast<int>(cfb[off + 2]) * 52 + static_cast<int>(tint.b) * 48) / 100);
                    qd.setPixelRGBGlobal(gx, gy, {rr, gg, bb});
                }
            }
        }
    } else {
        qd.drawIcon32(mono.img, mono.mask, x, y, selected);
        if (labelIdx >= 1 && labelIdx <= 7) {
            qd.fillRect({static_cast<int16_t>(y + 2), static_cast<int16_t>(x + 25),
                         static_cast<int16_t>(y + 7), static_cast<int16_t>(x + 30)}, QuickDraw::PAT_BLACK);
        }
    }
}

std::vector<MacDesktop::MenuDef> MacDesktop::getMenus() const {
    int sw = qd_.screenWidth();
    std::string apple(1, static_cast<char>(CHAR_APPLE_LOGO));

    // Build live Application Menu items (preserve items 0..4 for Finder compatibility + Hide <Active App>)
    std::string hideActiveLabel = "Hide Active";
    if (!windows_.empty()) {
        for (int i = static_cast<int>(windows_.size()) - 1; i >= 0; --i) {
            if (!windows_[static_cast<size_t>(i)].visible) continue;
            std::string t = windows_[static_cast<size_t>(i)].title;
            size_t dash = t.find(" - ");
            if (dash != std::string::npos) t = t.substr(0, dash);
            if (t.size() > 18) t = t.substr(0, 17) + ".";
            hideActiveLabel = "Hide " + t;
            break;
        }
    }
    std::vector<std::string> appItems = {
        finderHidden_ ? "Show Finder" : "Hide Finder",
        "Hide Others",
        "Show All",
        "-",
        "Finder",
        hideActiveLabel
    };
    for (const auto& w : windows_) {
        if (w.kind == DeskWinKind::EmptyTrashConfirm || w.kind == DeskWinKind::StickyCloseConfirm ||
            w.kind == DeskWinKind::RestartConfirm || w.kind == DeskWinKind::ShutDownConfirm ||
            w.kind == DeskWinKind::EraseDiskConfirm) continue;
        std::string entry = w.title;
        if (!w.visible) entry += " (hidden)";
        appItems.push_back(entry);
    }

    return {
        {apple,     8,  26, {"About This Macintosh...", "-", "MacWeb 7.5 Browser", "Calculator", "Note Pad", "Puzzle", "Stickies", "SimpleText", "-", "Control Panels", "Find File...", "Key Caps", "Alarm Clock", "Scrapbook", "-", "Recent Applications", "Recent Documents", "Chooser", "Extensions Manager", "-", immersiveMode_ ? "Exit Immersive Mode" : "Enter Immersive Mode", "-", "AppleCD Audio Player", "Graphing Calculator", "Jigsaw Puzzle", "Launcher", "SimpleSound", "Disk First Aid", "Map", "Script Editor", "Apple System Profiler"}, false},
        {"File",    36, 36, {"New SimpleText Doc", "New Folder", "New Sticky Note", "Open Selected", "Close Window", "-", "Get Info", "Duplicate", "Make Alias", "Find...", "-", "Launch Bounce (68k)", "Launch QuickDraw (68k)", "Launch MacWeb (PPC)", "Launch Mandelbrot (PPC)", "-", "Page Setup...", "Print...", "Put Away"}, false},
        {"Edit",    74, 36, {"Undo", "-", "Cut", "Copy", "Paste", "Clear", "-", "Select All", "-", "Create Text Clipping"}, false},
        {"View",    112, 42, {"by Small Icon", "by Icon", "by Name", "by Size", "by Kind", "by Label", "by Date", "-", "Clean Up by Name", "Clean Up Selection"}, false},
        {"Label",   156, 46, {"None", labelName(1), labelName(2), labelName(3), labelName(4), labelName(5), labelName(6), labelName(7)}, false},
        {"Special", 204, 56, {"Clean Up Window", "Clean Up Desktop", "Empty Trash...", "-", "Restart...", "Shut Down...", "-", "Eject", "Erase Disk...", "-", "Start Screen Saver", "Sleep"}, false},
        {"?",       sw - 44, 18, {"About Balloon Help...", "-", balloonHelpEnabled_ ? "Hide Balloons" : "Show Balloons", "Finder Shortcuts", "-", "Macintosh Guide"}, true},
        {"App",     sw - 25, 23, std::move(appItems), true}
    };
}

MacRect MacDesktop::dropdownRectForMenu(const MenuDef& m) const {
    int sw = qd_.screenWidth();
    int maxW = 112;
    for (const auto& it : m.items) {
        if (it != "-") maxW = std::max(maxW, BitmapFonts::stringWidth(FONT_CHICAGO, it) + 34);
    }
    int totalH = 4;
    for (const auto& it : m.items) totalH += (it == "-") ? 9 : 16;

    int left = m.x;
    if (m.rightAligned) {
        int rightEdge = std::min(sw - 2, m.x + m.w);
        left = std::max(4, rightEdge - maxW);
    } else {
        left = std::min(m.x, std::max(4, sw - maxW - 4));
    }
    return {19, static_cast<int16_t>(left), static_cast<int16_t>(19 + totalH), static_cast<int16_t>(left + maxW)};
}

void MacDesktop::renderMenuBar() {
    int sw = qd_.screenWidth();
    qd_.penNormal();
    qd_.fillRect({0, 0, 19, static_cast<int16_t>(sw)}, QuickDraw::PAT_WHITE);
    qd_.moveTo(0, 19);
    qd_.lineTo(static_cast<int16_t>(sw - 1), 19);

    auto menus = getMenus();
    qd_.state().txFont = FONT_CHICAGO;
    for (size_t i = 0; i < 6 && i < menus.size(); ++i) {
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

    std::string clkStr = formatMenuBarClock();
    if (!clkStr.empty()) {
        MacRect cr = menuBarClockRect();
        qd_.state().txMode = srcOr;
        qd_.drawStringAt(static_cast<int16_t>(cr.left + 2), 13, clkStr);
        // Easy Access Sticky Keys / Accessibility latch badge to the left of the clock
        if (stickyKeys_ && (stickyShiftLatched_ || stickyCmdLatched_)) {
            std::string badge;
            if (stickyShiftLatched_) badge += "SHIFT";
            if (stickyCmdLatched_) badge += (badge.empty() ? "CMD" : "+CMD");
            int bw = BitmapFonts::stringWidth(FONT_GENEVA, badge) + 10;
            MacRect br = {2, static_cast<int16_t>(cr.left - bw - 6), 17, static_cast<int16_t>(cr.left - 6)};
            if (qd_.colorMode()) qd_.fillRectRGB(br, {255, 224, 112});
            else qd_.fillRect(br, QuickDraw::PAT_BLACK);
            qd_.frameRect(br);
            qd_.state().txFont = FONT_GENEVA;
            qd_.state().txMode = qd_.colorMode() ? srcOr : srcBic;
            qd_.drawCenteredString(br, badge);
            qd_.state().txMode = srcOr;
            qd_.state().txFont = FONT_CHICAGO;
        }
    }

    // Menu 6: Balloon Help (?) icon
    MacRect helpBg = {0, static_cast<int16_t>(sw - 44), 19, static_cast<int16_t>(sw - 26)};
    MacRect helpBox = {3, static_cast<int16_t>(sw - 42), 16, static_cast<int16_t>(sw - 28)};
    if (openMenu_ == 6) {
        if (qd_.colorMode()) qd_.fillRectRGB(helpBg, {51, 102, 204});
        else qd_.fillRect(helpBg, QuickDraw::PAT_BLACK);
        qd_.fillRect(helpBox, QuickDraw::PAT_WHITE);
    } else if (balloonHelpEnabled_ && qd_.colorMode()) {
        qd_.fillRectRGB(helpBox, {255, 246, 168});
    }
    qd_.frameRoundRect(helpBox, 6, 6);
    qd_.state().txFont = FONT_GENEVA;
    qd_.state().txMode = srcOr;
    qd_.drawStringAt(static_cast<int16_t>(sw - 38), 12, "?");

    // Menu 7: Application Menu icon (far top-right)
    MacRect appBg = {0, static_cast<int16_t>(sw - 25), 19, static_cast<int16_t>(sw - 2)};
    if (openMenu_ == 7) {
        if (qd_.colorMode()) qd_.fillRectRGB(appBg, {51, 102, 204});
        else qd_.fillRect(appBg, QuickDraw::PAT_BLACK);
    }
    MacRect appIcon = {3, static_cast<int16_t>(sw - 21), 16, static_cast<int16_t>(sw - 8)};
    if (qd_.colorMode()) qd_.fillRectRGB(appIcon, {218, 224, 240});
    else qd_.fillRect(appIcon, QuickDraw::PAT_WHITE);
    qd_.frameRect(appIcon);
    if (qd_.colorMode()) qd_.fillRectRGB({5, static_cast<int16_t>(sw - 19), 11, static_cast<int16_t>(sw - 10)}, {102, 168, 228});
    qd_.frameRect({5, static_cast<int16_t>(sw - 19), 11, static_cast<int16_t>(sw - 10)});
    qd_.state().txFont = FONT_CHICAGO;
}

void MacDesktop::renderOpenDropdown() {
    auto menus = getMenus();
    if (openMenu_ < 0 || openMenu_ >= static_cast<int>(menus.size())) return;
    const auto& m = menus[openMenu_];
    MacRect r = dropdownRectForMenu(m);

    // Drop shadow
    qd_.fillRect({static_cast<int16_t>(r.top + 2), r.right, static_cast<int16_t>(r.bottom + 2), static_cast<int16_t>(r.right + 2)}, QuickDraw::PAT_BLACK);
    qd_.fillRect({r.bottom, static_cast<int16_t>(r.left + 2), static_cast<int16_t>(r.bottom + 2), static_cast<int16_t>(r.right + 2)}, QuickDraw::PAT_BLACK);
    qd_.fillRect(r, QuickDraw::PAT_WHITE);
    qd_.frameRect(r);

    uint8_t curSelLbl = (openMenu_ == 4) ? currentSelectionLabel() : 0;
    const DeskWindow* actW = activeWindow();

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

            // Checkmarks for View, Label, Help, and Application Menu
            bool checked = false;
            if (openMenu_ == 3) {
                checked = (i == 0 && !listView_ && viewSmallIcons_) ||
                          (i == 1 && !listView_ && !viewSmallIcons_) ||
                          (listView_ && ((i == 2 && finderSortCol_ == FinderSortCol::Name) ||
                                         (i == 3 && finderSortCol_ == FinderSortCol::Size) ||
                                         (i == 4 && finderSortCol_ == FinderSortCol::Kind) ||
                                         (i == 5 && finderSortCol_ == FinderSortCol::Label) ||
                                         (i == 6 && finderSortCol_ == FinderSortCol::Date)));
            } else if (openMenu_ == 4) {
                checked = (i == curSelLbl);
            } else if (openMenu_ == 6 && i == 2) {
                checked = balloonHelpEnabled_;
            } else if (openMenu_ == 7) {
                if (i == 4) {
                    checked = (!actW || actW->kind == DeskWinKind::FinderHD ||
                               actW->kind == DeskWinKind::FinderVolume || actW->kind == DeskWinKind::FinderTrash);
                } else if (i >= 5) {
                    size_t wIdx = 0;
                    for (const auto& w : windows_) {
                        if (w.kind == DeskWinKind::EmptyTrashConfirm) continue;
                        if (5 + wIdx == i) {
                            checked = (actW && actW->id == w.id);
                            break;
                        }
                        wIdx++;
                    }
                }
            }

            if (checked) {
                qd_.drawStringAt(static_cast<int16_t>(r.left + 4), static_cast<int16_t>(y + 12),
                                 std::string(1, static_cast<char>(CHAR_CHECK_MARK)));
            }

            // Classic System 7.5.5 Label color swatch box in Label menu!
            int textX = r.left + 16;
            if (openMenu_ == 4 && i >= 1 && i <= 7) {
                MacRect swR = {static_cast<int16_t>(y + 3), static_cast<int16_t>(r.left + 16),
                               static_cast<int16_t>(y + 13), static_cast<int16_t>(r.left + 26)};
                if (qd_.colorMode()) qd_.fillRectRGB(swR, labelColor(static_cast<uint8_t>(i)));
                else qd_.fillRect(swR, QuickDraw::PAT_GRAY);
                qd_.frameRect(swR);
                textX = r.left + 30;
            }
            qd_.drawStringAt(static_cast<int16_t>(textX), static_cast<int16_t>(y + 12), m.items[i]);
            // Cascading submenu arrow (>) on Apple Menu Recent Applications / Recent Documents!
            if (openMenu_ == 0 && appleSubmenus_ && (i == 15 || i == 16)) {
                int ax = r.right - 12;
                int ay = y + 4;
                for (int row = 0; row < 7; ++row) {
                    int span = (row <= 3) ? (row + 1) : (7 - row);
                    for (int col = 0; col < span; ++col) {
                        if (hov) {
                            if (qd_.colorMode()) qd_.setPixelRGBGlobal(ax + col, ay + row, {255, 255, 255});
                            else qd_.plotPixelLocal(ax + col, ay + row, QuickDraw::PAT_WHITE, patCopy);
                        } else {
                            qd_.plotPixelLocal(ax + col, ay + row, QuickDraw::PAT_BLACK, patCopy);
                        }
                    }
                }
            }
            qd_.state().txMode = srcOr;
            y += 16;
        }
    }
}

std::vector<std::string> MacDesktop::activeSubmenuLabels() const {
    std::vector<std::string> labels;
    const auto& list = (openSubmenu_ == 0) ? recentApps_ : recentDocs_;
    if (list.empty()) {
        labels.push_back("(None)");
    } else {
        for (const auto& e : list) labels.push_back(e.name);
    }
    return labels;
}

MacRect MacDesktop::activeSubmenuRect() const {
    if (!appleSubmenus_ || openMenu_ != 0 || openSubmenu_ < 0 || openSubmenu_ > 1) return {0, 0, 0, 0};
    auto menus = getMenus();
    if (menus.empty()) return {0, 0, 0, 0};
    const auto& m = menus[0];
    MacRect parent = dropdownRectForMenu(m);
    int itemIdx = (openSubmenu_ == 0) ? 15 : 16;
    int topY = parent.top + 2;
    for (int i = 0; i < itemIdx && i < static_cast<int>(m.items.size()); ++i) {
        topY += (m.items[static_cast<size_t>(i)] == "-") ? 9 : 16;
    }
    auto labels = activeSubmenuLabels();
    int maxW = 128;
    for (const auto& s : labels) {
        maxW = std::max(maxW, BitmapFonts::stringWidth(FONT_CHICAGO, s) + 28);
    }
    int totalH = 4 + static_cast<int>(labels.size()) * 16;
    int sw = qd_.screenWidth();
    int sh = qd_.screenHeight();
    int left = std::min(static_cast<int>(parent.right) - 2, std::max(4, sw - maxW - 4));
    int top = std::min(topY, std::max(20, sh - totalH - 4));
    return {static_cast<int16_t>(top), static_cast<int16_t>(left),
            static_cast<int16_t>(top + totalH), static_cast<int16_t>(left + maxW)};
}

void MacDesktop::renderOpenSubmenu() {
    if (!appleSubmenus_ || openMenu_ != 0 || openSubmenu_ < 0 || openSubmenu_ > 1) return;
    MacRect r = activeSubmenuRect();
    if (r.empty()) return;

    qd_.fillRect({static_cast<int16_t>(r.top + 2), r.right,
                  static_cast<int16_t>(r.bottom + 2), static_cast<int16_t>(r.right + 2)}, QuickDraw::PAT_BLACK);
    qd_.fillRect({r.bottom, static_cast<int16_t>(r.left + 2),
                  static_cast<int16_t>(r.bottom + 2), static_cast<int16_t>(r.right + 2)}, QuickDraw::PAT_BLACK);
    qd_.fillRect(r, QuickDraw::PAT_WHITE);
    qd_.frameRect(r);

    auto labels = activeSubmenuLabels();
    bool hasItems = !((openSubmenu_ == 0) ? recentApps_.empty() : recentDocs_.empty());
    qd_.state().txFont = FONT_CHICAGO;
    int y = r.top + 2;
    for (size_t i = 0; i < labels.size(); ++i) {
        MacRect ir = {static_cast<int16_t>(y), static_cast<int16_t>(r.left + 1),
                      static_cast<int16_t>(y + 16), static_cast<int16_t>(r.right - 1)};
        bool hov = hasItems && (static_cast<int>(i) == hoverSubmenuItem_);
        if (hov) {
            if (qd_.colorMode()) qd_.fillRectRGB(ir, {51, 102, 204});
            else qd_.fillRect(ir, QuickDraw::PAT_BLACK);
            qd_.state().txMode = srcBic;
            qd_.drawStringAt(static_cast<int16_t>(r.left + 12), static_cast<int16_t>(y + 12), labels[i]);
            qd_.state().txMode = srcOr;
        } else if (!hasItems) {
            if (qd_.colorMode()) qd_.setForeColor({140, 140, 140});
            qd_.state().txMode = srcOr;
            qd_.drawStringAt(static_cast<int16_t>(r.left + 12), static_cast<int16_t>(y + 12), labels[i]);
            qd_.setForeColor({0, 0, 0});
        } else {
            qd_.state().txMode = srcOr;
            qd_.drawStringAt(static_cast<int16_t>(r.left + 12), static_cast<int16_t>(y + 12), labels[i]);
        }
        y += 16;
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
    bool trashHover = (dragFinderActive_ || (dragIconIdx_ >= 0 && dragIconIdx_ < static_cast<int>(desktopIcons_.size()) &&
                       (desktopIcons_[dragIconIdx_].iconKind == 2 || desktopIcons_[dragIconIdx_].iconKind == 3))) &&
                      isPointOverTrash(mousePos_.h, mousePos_.v);
    for (size_t i = 0; i < desktopIcons_.size(); ++i) {
        const auto& ic = desktopIcons_[i];
        bool isTrash = (ic.iconKind == 1);
        bool isClip = (ic.iconKind == 3);
        bool fullTrash = isTrash && !trashItems_.empty();
        bool hi = ic.selected || (isTrash && trashHover);
        uint8_t lbl = itemLabel(metaKeyForDesktopIcon(static_cast<int>(i)));

        const char* const* art = (ic.iconKind == 0) ? colorArtHardDisk()
                               : (isTrash ? (fullTrash ? colorArtTrashFull() : colorArtTrash())
                                          : (isClip ? colorArtTextClipping() : colorArtFloppy()));
        const Icon32& bmp = (ic.iconKind == 0) ? iconHardDisk()
                          : (isTrash ? (fullTrash ? iconTrashFull() : iconTrash())
                                     : (isClip ? iconTextClipping() : iconFloppy()));
        drawTintedColorIcon32(qd_, art, bmp, ic.x, ic.y, hi, lbl);

        int lw = BitmapFonts::stringWidth(FONT_GENEVA, ic.label);
        int lx = ic.x + 16 - lw / 2;
        int ly = ic.y + 34;
        MacRect lblR = {static_cast<int16_t>(ly), static_cast<int16_t>(lx - 3),
                        static_cast<int16_t>(ly + 11), static_cast<int16_t>(lx + lw + 3)};
        if (hi) {
            if (qd_.colorMode()) qd_.fillRectRGB(lblR, {42, 86, 178});
            else qd_.fillRect(lblR, QuickDraw::PAT_BLACK);
            qd_.state().txMode = srcBic;
            qd_.drawStringAt(static_cast<int16_t>(lx), static_cast<int16_t>(ly + 8), ic.label);
            qd_.state().txMode = srcOr;
        } else {
            if (qd_.colorMode() && lbl >= 1 && lbl <= 7) {
                RGBColor tc = labelColor(lbl);
                qd_.fillRectRGB(lblR, {static_cast<uint8_t>((tc.r + 255 * 2) / 3),
                                       static_cast<uint8_t>((tc.g + 255 * 2) / 3),
                                       static_cast<uint8_t>((tc.b + 255 * 2) / 3)});
            } else {
                qd_.fillRect(lblR, QuickDraw::PAT_WHITE);
            }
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
    int rightInset = hasGrow ? 16 : (w.kind == DeskWinKind::Stickies ? 14 : ((w.kind == DeskWinKind::ExtensionsManager || w.kind == DeskWinKind::TextClipping) ? 16 : 1));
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
        case DeskWinKind::FinderTrash:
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
        case DeskWinKind::GetInfo:
            renderGetInfo(w);
            break;
        case DeskWinKind::FindFile:
            renderFindFile(w, active);
            break;
        case DeskWinKind::EmptyTrashConfirm:
            renderEmptyTrashConfirm(w);
            break;
        case DeskWinKind::KeyCaps:
            renderKeyCaps(w, active);
            break;
        case DeskWinKind::AlarmClock:
            renderAlarmClock(w);
            break;
        case DeskWinKind::Scrapbook:
            renderScrapbook(w);
            break;
        case DeskWinKind::Chooser:
            renderChooser(w, active);
            break;
        case DeskWinKind::StickyCloseConfirm:
            renderStickyCloseConfirm(w);
            break;
        case DeskWinKind::RestartConfirm:
            renderRestartConfirm(w);
            break;
        case DeskWinKind::ShutDownConfirm:
            renderShutDownConfirm(w);
            break;
        case DeskWinKind::ExtensionsManager:
            renderExtensionsManager(w);
            break;
        case DeskWinKind::SystemFolder:
            renderSystemFolder(w);
            break;
        case DeskWinKind::TextClipping:
            renderTextClipping(w);
            break;
        case DeskWinKind::AudioCDPlayer:
            renderAudioCDPlayer(w);
            break;
        case DeskWinKind::EraseDiskConfirm:
            renderEraseDiskConfirm(w);
            break;
        case DeskWinKind::JigsawPuzzle:
            renderJigsawPuzzle(w);
            break;
        case DeskWinKind::Launcher:
            renderLauncher(w);
            break;
        case DeskWinKind::SimpleSound:
            renderSimpleSound(w);
            break;
        case DeskWinKind::DiskFirstAid:
            renderDiskFirstAid(w);
            break;
        case DeskWinKind::MapDA:
            renderMapDA(w);
            break;
        case DeskWinKind::MacGuide:
            renderMacGuide(w);
            break;
        case DeskWinKind::ScreenSaverCP:
            renderScreenSaverCP(w);
            break;
        case DeskWinKind::FinderFolder:
            renderUserFolder(w);
            break;
        case DeskWinKind::ScriptEditor:
            renderScriptEditor(w, active);
            break;
        case DeskWinKind::ScriptDialog:
            renderScriptDialog(w);
            break;
        case DeskWinKind::PageSetupDialog:
            renderPageSetup(w);
            break;
        case DeskWinKind::PrintDialog:
            renderPrintDialog(w);
            break;
        case DeskWinKind::PrintMonitor:
            renderPrintMonitor(w);
            break;
        case DeskWinKind::MouseKeyboardCP:
            renderMouseKeyboard(w, active);
            break;
        case DeskWinKind::SystemProfiler:
            renderSystemProfiler(w);
            break;
        case DeskWinKind::SharingSetup:
            renderSharingSetup(w, active);
            break;
        case DeskWinKind::EnergySaver:
            renderEnergySaver(w);
            break;
        case DeskWinKind::TcpIp:
            renderTcpIp(w, active);
            break;
        case DeskWinKind::LabelsCP:
            renderLabelsPanel(w, active);
            break;
        case DeskWinKind::NumbersCP:
            renderNumbersPanel(w);
            break;
        case DeskWinKind::StartupItems:
            renderStartupItems(w);
            break;
        case DeskWinKind::ColorCP:
            renderColorPanel(w);
            break;
        case DeskWinKind::DesktopPatterns:
            renderDesktopPatterns(w);
            break;
        case DeskWinKind::SpeechCP:
            renderSpeechPanel(w);
            break;
        case DeskWinKind::AppleMenuOpt:
            renderAppleMenuOptions(w);
            break;
        case DeskWinKind::EasyAccessCP:
            renderEasyAccessPanel(w);
            break;
        case DeskWinKind::FontSuitcase:
            renderFontSuitcase(w);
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
    std::vector<int> order = sortedFinderIndicesForWindow(w);
    std::vector<FinderListRow> listRows = listView_ ? finderListRows(w) : std::vector<FinderListRow>{};
    int itemCount = listView_ ? static_cast<int>(listRows.size()) : static_cast<int>(order.size());

    // Classic Finder info bar below title bar
    qd_.penNormal();
    qd_.state().txFont = FONT_GENEVA;
    qd_.state().txMode = srcOr;
    char hdr[112];
    if (w.kind == DeskWinKind::FinderHD) {
        uint64_t totalB = 0;
        for (const auto& it : hdItems_) totalB += it.sizeBytes;
        int nDisp = static_cast<int>(hdItems_.size());
        std::snprintf(hdr, sizeof(hdr), "%d item%s      %s K in disk      6,912 K available",
                      nDisp, nDisp == 1 ? "" : "s",
                      formatWithCommas(std::max<uint64_t>(1, (totalB + 1023u) / 1024u)).c_str());
    } else if (w.kind == DeskWinKind::FinderTrash) {
        uint64_t totalB = 0;
        for (const auto& it : trashItems_) totalB += it.sizeBytes;
        int nDisp = static_cast<int>(trashItems_.size());
        std::snprintf(hdr, sizeof(hdr), "%d item%s in Trash      %s K",
                      nDisp, nDisp == 1 ? "" : "s",
                      formatWithCommas((totalB + 1023u) / 1024u).c_str());
    } else if (w.volumeIndex >= 0 && w.volumeIndex < static_cast<int>(mountedVolumes_.size())) {
        const auto& mv = mountedVolumes_[w.volumeIndex];
        int nDisp = listView_ ? itemCount : static_cast<int>(mv.files.size());
        std::snprintf(hdr, sizeof(hdr), "%d item%s      %s (%s K)", nDisp, nDisp == 1 ? "" : "s",
                      mv.format.c_str(), formatWithCommas(std::max<uint32_t>(1, mv.totalBytes / 1024)).c_str());
    } else {
        std::snprintf(hdr, sizeof(hdr), "0 items");
    }
    qd_.drawCenteredString({0, 0, 17, static_cast<int16_t>(width - 16)}, hdr);
    qd_.moveTo(0, 17); qd_.lineTo(static_cast<int16_t>(width - 16), 17);
    qd_.moveTo(0, 19); qd_.lineTo(static_cast<int16_t>(width - 16), 19);

    MacRect savedClip = qd_.state().clipRect;

    // Sortable System 7.5.5 List View column header bar (Name | Size | Kind | Label)
    int bodyTopOffset = 20;
    if (listView_) {
        bodyTopOffset = 37;
        MacRect hdrClip = savedClip;
        hdrClip.top = std::max(hdrClip.top, static_cast<int16_t>(w.rect.top + 20));
        hdrClip.bottom = std::min(hdrClip.bottom, static_cast<int16_t>(w.rect.top + 37));
        qd_.setClipRect(hdrClip);
        MacRect colBg = {20, 0, 36, static_cast<int16_t>(width - 16)};
        if (qd_.colorMode()) qd_.fillRectRGB(colBg, {236, 236, 244});
        else qd_.fillRect(colBg, QuickDraw::PAT_WHITE);

        struct ColSpec { FinderSortCol col; const char* title; int x; bool visible; };
        const ColSpec kCols[4] = {
            {FinderSortCol::Name,  "Name",  14,  true},
            {FinderSortCol::Size,  "Size",  152, viewShowSize_},
            {FinderSortCol::Kind,  "Kind",  208, viewShowKind_},
            {FinderSortCol::Label, "Label", 310, viewShowLabel_},
        };
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = srcOr;
        for (const auto& cs : kCols) {
            if (!cs.visible) continue;
            int cx = cs.x - w.scrollX;
            bool isSort = (finderSortCol_ == cs.col);
            std::string lbl = cs.title;
            if (isSort) lbl += finderSortAsc_ ? " ^" : " v";
            qd_.drawStringAt(static_cast<int16_t>(cx), 31, lbl);
            if (isSort) {
                int tw = BitmapFonts::stringWidth(FONT_GENEVA, cs.title);
                qd_.moveTo(static_cast<int16_t>(cx), 33);
                qd_.lineTo(static_cast<int16_t>(cx + tw), 33);
            }
        }
        if (viewShowDate_) {
            bool dateSort = (finderSortCol_ == FinderSortCol::Date);
            std::string dl = "Modified";
            if (dateSort) dl += finderSortAsc_ ? " ^" : " v";
            qd_.drawStringAt(static_cast<int16_t>(378 - w.scrollX), 31, dl);
            if (dateSort) {
                qd_.moveTo(static_cast<int16_t>(378 - w.scrollX), 33);
                qd_.lineTo(static_cast<int16_t>(378 - w.scrollX + BitmapFonts::stringWidth(FONT_GENEVA, "Modified")), 33);
            }
        }
        qd_.moveTo(0, 36); qd_.lineTo(static_cast<int16_t>(width - 16), 36);
    }

    // Clip scrollable file area strictly below info bar (and List View column header)
    MacRect bodyClip = savedClip;
    bodyClip.top = std::max(bodyClip.top, static_cast<int16_t>(w.rect.top + bodyTopOffset));
    qd_.setClipRect(bodyClip);

    if (!listView_) {
        auto drawIconEntry = [&](int displayIdx, int origIdx, const std::string& name, int iconType,
                                 uint8_t labelIdx, bool locked, bool isAlias) {
            bool sel = isFinderItemSelected(w, origIdx);
            if (viewSmallIcons_) {
                int cols = std::max(1, (width - 20) / 146);
                int col = displayIdx % cols;
                int row = displayIdx / cols;
                int ix = 12 + col * 146;
                int iy = 26 + row * 24 - w.scrollY;
                if (iy + 22 < 18 || iy > w.rect.height() - 14) return;

                // Crisp 16x16 miniature Finder icon
                MacRect mini = {static_cast<int16_t>(iy + 2), static_cast<int16_t>(ix),
                                static_cast<int16_t>(iy + 16), static_cast<int16_t>(ix + 14)};
                RGBColor fillC = (iconType == 5) ? RGBColor{186, 206, 240}
                               : (iconType == 3) ? RGBColor{164, 184, 224}
                               : (iconType == 1) ? RGBColor{242, 208, 174}
                               : RGBColor{248, 248, 252};
                if (qd_.colorMode()) {
                    if (labelIdx >= 1 && labelIdx <= 7) {
                        RGBColor tc = labelColor(labelIdx);
                        fillC = {static_cast<uint8_t>((fillC.r + tc.r) / 2),
                                 static_cast<uint8_t>((fillC.g + tc.g) / 2),
                                 static_cast<uint8_t>((fillC.b + tc.b) / 2)};
                    }
                    qd_.fillRectRGB(mini, sel ? RGBColor{51, 102, 204} : fillC);
                } else {
                    qd_.fillRect(mini, sel ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
                }
                qd_.frameRect(mini);
                if (iconType == 5) {
                    qd_.fillRect({static_cast<int16_t>(iy), static_cast<int16_t>(ix + 1),
                                  static_cast<int16_t>(iy + 3), static_cast<int16_t>(ix + 7)}, QuickDraw::PAT_BLACK);
                }

                std::string shown = locked ? (name + "*") : name;
                uint8_t face = isAlias ? STYLE_ITALIC : STYLE_PLAIN;
                int lw = std::min(122, BitmapFonts::stringWidth(FONT_GENEVA, shown, face));
                int lx = ix + 18;
                int ly = iy + 3;
                MacRect lr = {static_cast<int16_t>(ly), static_cast<int16_t>(lx - 2),
                              static_cast<int16_t>(ly + 12), static_cast<int16_t>(lx + lw + 2)};
                qd_.state().txFace = face;
                if (sel) {
                    if (qd_.colorMode()) qd_.fillRectRGB(lr, {42, 86, 178});
                    else qd_.fillRect(lr, QuickDraw::PAT_BLACK);
                    qd_.state().txMode = srcBic;
                    qd_.drawStringAt(static_cast<int16_t>(lx), static_cast<int16_t>(ly + 9), shown);
                    qd_.state().txMode = srcOr;
                } else {
                    qd_.drawStringAt(static_cast<int16_t>(lx), static_cast<int16_t>(ly + 9), shown);
                }
                qd_.state().txFace = STYLE_PLAIN;
                return;
            }

            int cols = std::max(1, (width - 24) / 92);
            int col = displayIdx % cols;
            int row = displayIdx / cols;
            int ix = 32 + col * 92;
            int iy = 30 + row * 64 - w.scrollY;
            if (iy + 52 < 18 || iy > w.rect.height() - 14) return;

            const char* const* art = (iconType == 5) ? colorArtFolder()
                                   : (iconType == 1) ? colorArtPaintApp()
                                   : (iconType == 2) ? colorArtDocument()
                                   : (iconType == 3) ? colorArt68kChip()
                                   : colorArtAppDiamond();
            const Icon32& bmp = (iconType == 5) ? iconFolder()
                              : (iconType == 1) ? iconPaintApp()
                              : (iconType == 2) ? iconDocument()
                              : (iconType == 3) ? icon68kChip()
                              : iconAppDiamond();
            drawTintedColorIcon32(qd_, art, bmp, ix, iy, sel, labelIdx);

            std::string shown = locked ? (name + "*") : name;
            uint8_t face = isAlias ? STYLE_ITALIC : STYLE_PLAIN;
            int lw = BitmapFonts::stringWidth(FONT_GENEVA, shown, face);
            int lx = ix + 16 - lw / 2;
            int ly = iy + 34;
            MacRect lr = {static_cast<int16_t>(ly), static_cast<int16_t>(lx - 2),
                          static_cast<int16_t>(ly + 11), static_cast<int16_t>(lx + lw + 2)};
            qd_.state().txFace = face;
            if (sel) {
                if (qd_.colorMode()) qd_.fillRectRGB(lr, {42, 86, 178});
                else qd_.fillRect(lr, QuickDraw::PAT_BLACK);
                qd_.state().txMode = srcBic;
                qd_.drawStringAt(static_cast<int16_t>(lx), static_cast<int16_t>(ly + 8), shown);
                qd_.state().txMode = srcOr;
            } else {
                if (qd_.colorMode() && labelIdx >= 1 && labelIdx <= 7) {
                    RGBColor tc = labelColor(labelIdx);
                    qd_.fillRectRGB(lr, {static_cast<uint8_t>((tc.r + 255 * 2) / 3),
                                         static_cast<uint8_t>((tc.g + 255 * 2) / 3),
                                         static_cast<uint8_t>((tc.b + 255 * 2) / 3)});
                }
                qd_.drawStringAt(static_cast<int16_t>(lx), static_cast<int16_t>(ly + 8), shown);
            }
            qd_.state().txFace = STYLE_PLAIN;
        };

        for (int d = 0; d < static_cast<int>(order.size()); ++d) {
            int idx = order[static_cast<size_t>(d)];
            if (w.kind == DeskWinKind::FinderHD) {
                const auto& it = hdItems_[static_cast<size_t>(idx)];
                std::string mkey = metaKeyForHDItem(idx);
                drawIconEntry(d, idx, it.name, it.isFolder ? 5 : it.iconType,
                              itemLabel(mkey), itemLocked(mkey), it.isAlias);
            } else if (w.kind == DeskWinKind::FinderTrash) {
                const auto& it = trashItems_[static_cast<size_t>(idx)];
                std::string mkey = metaKeyForTrashItem(idx);
                drawIconEntry(d, idx, it.name, it.isFolder ? 5 : it.iconType,
                              itemLabel(mkey), itemLocked(mkey), false);
            } else if (w.volumeIndex >= 0 && w.volumeIndex < static_cast<int>(mountedVolumes_.size())) {
                const auto& mv = mountedVolumes_[w.volumeIndex];
                const auto& f = mv.files[static_cast<size_t>(idx)];
                bool isApp = !f.isFolder && (f.executable || (f.fileType == fourCC("APPL")));
                std::string mkey = metaKeyForVolumeFile(w.volumeIndex, idx);
                drawIconEntry(d, idx, f.name, f.isFolder ? 5 : (isApp ? 3 : 2),
                              itemLabel(mkey), itemLocked(mkey), isVolumeFileAlias(w.volumeIndex, idx));
            }
        }
    } else {
        bool hasAnyFolders = false;
        for (const auto& r : listRows) {
            if (r.isFolder || r.depth > 0) { hasAnyFolders = true; break; }
        }
        for (int d = 0; d < static_cast<int>(listRows.size()); ++d) {
            const auto& row = listRows[static_cast<size_t>(d)];
            int ry = 38 + d * 16 - w.scrollY;
            if (ry + 16 < 36 || ry > w.rect.height() - 14) continue;
            bool sel = isFinderItemSelected(w, row.itemIndex);
            MacRect rowR = {static_cast<int16_t>(ry), 1, static_cast<int16_t>(ry + 15), static_cast<int16_t>(width - 17)};
            if (sel) {
                if (qd_.colorMode()) qd_.fillRectRGB(rowR, {42, 86, 178});
                else qd_.fillRect(rowR, QuickDraw::PAT_BLACK);
                qd_.state().txMode = srcBic;
            }
            if (row.labelIdx >= 1 && row.labelIdx <= 7 && qd_.colorMode()) {
                MacRect dot = {static_cast<int16_t>(ry + 4), static_cast<int16_t>(4 - w.scrollX),
                               static_cast<int16_t>(ry + 11), static_cast<int16_t>(11 - w.scrollX)};
                qd_.fillRectRGB(dot, labelColor(row.labelIdx));
                qd_.frameRect(dot);
            }

            int indentX = row.depth * 14;
            int triX = 14 + indentX - w.scrollX;
            if (row.isFolder) {
                // Authentic Mac OS 7.5.5 Finder disclosure triangle (> collapsed, v expanded)
                int gxBase = qd_.state().origin.h + triX;
                int gyBase = qd_.state().origin.v + ry + 3;
                RGBColor triCol = sel ? RGBColor{255, 255, 255} : RGBColor{55, 65, 95};
                auto plotTri = [&](int dx, int dy) {
                    if (qd_.colorMode()) qd_.setPixelRGBGlobal(gxBase + dx, gyBase + dy, triCol);
                    else qd_.plotPixelLocal(triX + dx, ry + 3 + dy, sel ? QuickDraw::PAT_WHITE : QuickDraw::PAT_BLACK, patCopy);
                };
                if (!row.expanded) {
                    // Right-pointing triangle (>)
                    for (int rIdx = 0; rIdx < 9; ++rIdx) {
                        int span = (rIdx <= 4) ? (rIdx + 1) : (9 - rIdx);
                        for (int cIdx = 0; cIdx < span; ++cIdx) plotTri(1 + cIdx, rIdx);
                    }
                } else {
                    // Down-pointing triangle (v)
                    for (int rIdx = 0; rIdx < 5; ++rIdx) {
                        for (int cIdx = rIdx; cIdx < 9 - rIdx; ++cIdx) plotTri(cIdx, 2 + rIdx);
                    }
                }
            }

            int nameX = (hasAnyFolders ? 26 : 14) + indentX - w.scrollX;
            // Subtle mini folder glyph for folder rows
            if (row.isFolder) {
                MacRect fIcon = {static_cast<int16_t>(ry + 4), static_cast<int16_t>(nameX),
                                 static_cast<int16_t>(ry + 12), static_cast<int16_t>(nameX + 10)};
                if (qd_.colorMode()) {
                    qd_.fillRectRGB(fIcon, sel ? RGBColor{180, 210, 255} : RGBColor{186, 206, 240});
                } else {
                    qd_.fillRect(fIcon, QuickDraw::PAT_WHITE);
                }
                qd_.frameRect(fIcon);
                nameX += 13;
            }

            qd_.state().txFace = row.isAlias ? STYLE_ITALIC : STYLE_PLAIN;
            qd_.drawStringAt(static_cast<int16_t>(nameX), static_cast<int16_t>(ry + 11),
                             row.locked ? (row.displayName + " [L]") : row.displayName);
            qd_.state().txFace = STYLE_PLAIN;

            if (viewShowSize_) {
                qd_.drawStringAt(static_cast<int16_t>(152 - w.scrollX), static_cast<int16_t>(ry + 11),
                                 formatSizeK(row.sizeBytes, row.isFolder, viewCalcFolderSizes_));
            }
            if (viewShowKind_) {
                qd_.drawStringAt(static_cast<int16_t>(208 - w.scrollX), static_cast<int16_t>(ry + 11), row.kindLabel);
            }
            if (viewShowLabel_) {
                if (row.labelIdx >= 1 && row.labelIdx <= 7) {
                    if (!sel && qd_.colorMode()) qd_.setForeColor(labelColor(row.labelIdx));
                    qd_.drawStringAt(static_cast<int16_t>(310 - w.scrollX), static_cast<int16_t>(ry + 11), labelName(row.labelIdx));
                    qd_.setForeColor({0, 0, 0});
                } else {
                    qd_.drawStringAt(static_cast<int16_t>(310 - w.scrollX), static_cast<int16_t>(ry + 11), "-");
                }
            }
            if (viewShowDate_) {
                qd_.drawStringAt(static_cast<int16_t>(378 - w.scrollX), static_cast<int16_t>(ry + 11), finderModDateString(row.displayName));
            }
            qd_.state().txMode = srcOr;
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

    // Brush size selector (1px / 3px / 6px) at y = 166..182
    static const int kSizes[3] = {1, 3, 6};
    for (int i = 0; i < 3; ++i) {
        MacRect sr = {166, static_cast<int16_t>(4 + i * 14), 182, static_cast<int16_t>(17 + i * 14)};
        bool sel = (paintBrushSize_ == kSizes[i]);
        qd_.fillRect(sr, sel ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        qd_.frameRect(sr);
        int cx = sr.left + 6, cy = sr.top + 8;
        int half = kSizes[i] / 2;
        MacRect dot = {static_cast<int16_t>(cy - half), static_cast<int16_t>(cx - half),
                       static_cast<int16_t>(cy - half + kSizes[i]), static_cast<int16_t>(cx - half + kSizes[i])};
        qd_.fillRect(dot, sel ? QuickDraw::PAT_WHITE : QuickDraw::PAT_BLACK);
    }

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

    // Bottom palette strip: 16 Classic Mac Colors in Color Mode, or 16 QuickDraw patterns in Mono Mode!
    for (int i = 0; i < 16; ++i) {
        MacRect pr = {189, static_cast<int16_t>(48 + i * 18), 205, static_cast<int16_t>(64 + i * 18)};
        if (qd_.colorMode()) {
            qd_.fillRectRGB(pr, QuickDraw::macColor(kPaintPalette16[i]));
        } else {
            qd_.fillRect(pr, QuickDraw::pattern(i));
        }
        qd_.frameRect(pr);
        bool selected = qd_.colorMode() ? (paintColorIdx_ == kPaintPalette16[i]) : (paintPatIdx_ == i);
        if (selected) {
            qd_.frameRect({static_cast<int16_t>(pr.top - 2), static_cast<int16_t>(pr.left - 1),
                           static_cast<int16_t>(pr.bottom + 2), static_cast<int16_t>(pr.right + 1)});
        }
    }
    // Active color/pattern preview box bottom-left
    MacRect curP = {188, 6, 206, 42};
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

    // SimpleText Style (B / I / U), PlainTalk Speak + Voice, and Find toolbar buttons
    auto drawTool = [&](int x0, int x1, const std::string& lbl, bool lit, uint8_t face) {
        if (x1 > width - 20) return;
        MacRect br = {2, static_cast<int16_t>(x0), 17, static_cast<int16_t>(x1)};
        if (qd_.colorMode()) qd_.fillRectRGB(br, lit ? RGBColor{176, 206, 250} : RGBColor{250, 250, 254});
        else qd_.fillRect(br, lit ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        qd_.frameRect(br);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txFace = face;
        qd_.state().txMode = (!qd_.colorMode() && lit) ? srcBic : srcOr;
        qd_.drawCenteredString(br, lbl);
        qd_.state().txFace = STYLE_PLAIN;
        qd_.state().txMode = srcOr;
    };
    drawTool(196, 214, "B", (textFace_ & STYLE_BOLD) != 0, STYLE_BOLD);
    drawTool(216, 234, "I", (textFace_ & STYLE_ITALIC) != 0, STYLE_ITALIC);
    drawTool(236, 254, "U", (textFace_ & STYLE_UNDERLINE) != 0, STYLE_UNDERLINE);
    drawTool(262, 316, speakingTicks_ > 0 ? "Speaking" : "Speak", speakingTicks_ > 0, STYLE_PLAIN);
    drawTool(318, 386, std::string("Voice: ") + speechVoiceName(speechVoice_), false, STYLE_PLAIN);
    drawTool(392, 428, "Find", textFindOpen_, STYLE_PLAIN);
    drawTool(432, 468, "Save", false, STYLE_PLAIN);

    // Text rendering with word/line wrap, vertical scroll offset & blinking caret
    MacRect savedClip = qd_.state().clipRect;
    MacRect textClip = savedClip;
    textClip.top = std::max(textClip.top, static_cast<int16_t>(w.rect.top + 20));
    if (textFindOpen_) {
        textClip.bottom = std::min(textClip.bottom, static_cast<int16_t>(w.rect.bottom - 16 - 22));
    }
    qd_.setClipRect(textClip);

    qd_.state().txFont = textFont_;
    qd_.state().txMode = srcOr;
    int lh = BitmapFonts::lineHeight(textFont_) + 1;
    int ascent = BitmapFonts::fontAscent(textFont_);
    int x = 8;
    int y = 24 + ascent - w.scrollY;
    int maxX = width - 24;
    int visBottom = w.rect.height() - 16 - (textFindOpen_ ? 22 : 0);

    // Inline Find (Cmd+F) match highlighting across the whole document
    std::vector<uint8_t> findMask;
    if (textFindOpen_ && !textFindQuery_.empty()) {
        findMask.assign(textDoc_.size(), 0);
        for (size_t m : textFindMatches()) {
            for (size_t k = m; k < m + textFindQuery_.size() && k < findMask.size(); ++k) findMask[k] = 1;
        }
    }
    const uint8_t glyphFace = static_cast<uint8_t>(textFace_ & (STYLE_BOLD | STYLE_ITALIC));
    const bool underline = (textFace_ & STYLE_UNDERLINE) != 0;

    size_t curPos = std::min(textCursor_, textDoc_.size());
    size_t ancPos = std::min(textSelAnchor_, textDoc_.size());
    size_t selLo = std::min(curPos, ancPos);
    size_t selHi = std::max(curPos, ancPos);

    for (size_t i = 0; i <= textDoc_.size(); ++i) {
        if (selLo == selHi && i == curPos && active && caretVisible()) {
            if (y >= 16 && y - ascent <= visBottom) {
                qd_.moveTo(static_cast<int16_t>(x), static_cast<int16_t>(y - ascent));
                qd_.lineTo(static_cast<int16_t>(x), static_cast<int16_t>(y + 2));
            }
        }
        if (i == textDoc_.size()) break;
        char ch = textDoc_[i];
        bool inSel = (selLo < selHi && i >= selLo && i < selHi);
        if (ch == '\n') {
            if (inSel && y >= 16 && y - ascent <= visBottom) {
                MacRect hl = {static_cast<int16_t>(y - ascent), static_cast<int16_t>(x),
                              static_cast<int16_t>(y + 3), static_cast<int16_t>(x + 5)};
                if (qd_.colorMode()) qd_.fillRectRGB(hl, highlightColorRGB());
                else qd_.fillRect(hl, QuickDraw::PAT_BLACK);
            }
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
            if (inSel) {
                MacRect hl = {static_cast<int16_t>(y - ascent), static_cast<int16_t>(x),
                              static_cast<int16_t>(y + 3), static_cast<int16_t>(x + cw)};
                if (qd_.colorMode()) {
                    qd_.fillRectRGB(hl, highlightColorRGB());
                    qd_.state().txMode = srcOr;
                } else {
                    qd_.fillRect(hl, QuickDraw::PAT_BLACK);
                    qd_.state().txMode = srcBic;
                }
            } else {
                qd_.state().txMode = srcOr;
                if (!findMask.empty() && findMask[i]) {
                    MacRect fh = {static_cast<int16_t>(y - ascent), static_cast<int16_t>(x),
                                  static_cast<int16_t>(y + 3), static_cast<int16_t>(x + cw)};
                    if (qd_.colorMode()) qd_.fillRectRGB(fh, {255, 232, 110});
                    else qd_.fillRect(fh, QuickDraw::PAT_LTGRAY);
                }
            }
            qd_.moveTo(static_cast<int16_t>(x), static_cast<int16_t>(y));
            qd_.state().txFace = glyphFace;
            qd_.drawChar(static_cast<uint8_t>(ch));
            qd_.state().txFace = STYLE_PLAIN;
            if (underline && ch != ' ') {
                qd_.moveTo(static_cast<int16_t>(x), static_cast<int16_t>(y + 1));
                qd_.lineTo(static_cast<int16_t>(x + cw - 1), static_cast<int16_t>(y + 1));
            } else if (underline) {
                qd_.moveTo(static_cast<int16_t>(x), static_cast<int16_t>(y + 1));
                qd_.lineTo(static_cast<int16_t>(x + cw), static_cast<int16_t>(y + 1));
            }
            qd_.state().txMode = srcOr;
        }
        x += cw;
    }
    qd_.setClipRect(savedClip);
    if (textFindOpen_) renderTextFindBar(w, active);
}

void MacDesktop::renderCalculator(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();
    // Classic Mac Calculator dark stippled body
    qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_DKGRAY);

    // LCD display box at top (fixed keypad width so expanding Paper Tape keeps keypad intact)
    MacRect disp = {8, 10, 30, 116};
    qd_.fillRect(disp, QuickDraw::PAT_WHITE);
    qd_.frameRect(disp);
    qd_.state().txFont = FONT_CHICAGO;
    qd_.state().txMode = srcOr;
    std::string dispStr = formatCalcDisplayLocalized();
    int dw = BitmapFonts::stringWidth(FONT_CHICAGO, dispStr);
    qd_.drawStringAt(static_cast<int16_t>(disp.right - dw - 6), 23, dispStr);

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

    // Tape toggle pill below keypad (Cmd+T)
    if (height >= 190) {
        MacRect tr = {169, 10, 187, 116};
        if (qd_.colorMode()) qd_.fillRectRGB(tr, calcTapeOpen_ ? RGBColor{188, 214, 248} : RGBColor{240, 242, 248});
        else qd_.fillRect(tr, calcTapeOpen_ ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        qd_.frameRect(tr);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = (!qd_.colorMode() && calcTapeOpen_) ? srcBic : srcOr;
        qd_.drawCenteredString(tr, calcTapeOpen_ ? "Hide Tape (Cmd+T)" : "Tape (Cmd+T)");
        qd_.state().txMode = srcOr;
    }

    // Paper Tape history roll panel on right when expanded
    if (calcTapeOpen_ && width >= 220) {
        MacRect panel = {8, 126, static_cast<int16_t>(height - 8), static_cast<int16_t>(width - 8)};
        if (qd_.colorMode()) qd_.fillRectRGB(panel, {254, 253, 244});
        else qd_.fillRect(panel, QuickDraw::PAT_WHITE);
        qd_.frameRect(panel);

        // Header bar
        MacRect hdr = {panel.top, panel.left, static_cast<int16_t>(panel.top + 18), panel.right};
        if (qd_.colorMode()) qd_.fillRectRGB(hdr, {228, 232, 242});
        else qd_.fillRect(hdr, QuickDraw::PAT_LTGRAY);
        qd_.frameRect(hdr);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(static_cast<int16_t>(hdr.left + 6), static_cast<int16_t>(hdr.top + 12), "Paper Tape");
        qd_.drawStringAt(static_cast<int16_t>(hdr.right - 34), static_cast<int16_t>(hdr.top + 12),
                         std::to_string(calcTape_.size()));

        // Subtle perforated tear line under header
        for (int tx = panel.left + 3; tx < panel.right - 3; tx += 6) {
            qd_.moveTo(static_cast<int16_t>(tx), static_cast<int16_t>(hdr.bottom + 2));
            qd_.lineTo(static_cast<int16_t>(std::min<int>(tx + 2, panel.right - 3)), static_cast<int16_t>(hdr.bottom + 2));
        }

        int listTop = hdr.bottom + 6;
        int listBot = panel.bottom - 26;
        int rowH = 13;
        int visRows = std::max(1, (listBot - listTop) / rowH);
        int total = static_cast<int>(calcTape_.size());
        int maxScroll = std::max(0, total - visRows);
        int scroll = std::clamp(calcTapeScroll_, 0, maxScroll);

        qd_.state().txFont = FONT_MONACO;
        if (total == 0) {
            if (qd_.colorMode()) qd_.setForeColor({120, 120, 132});
            qd_.drawStringAt(static_cast<int16_t>(panel.left + 8), static_cast<int16_t>(listTop + 14), "(No entries yet)");
            qd_.setForeColor({0, 0, 0});
        } else {
            for (int i = 0; i < visRows && (scroll + i) < total; ++i) {
                const std::string& line = calcTape_[static_cast<size_t>(scroll + i)];
                int y = listTop + i * rowH + 10;
                std::string shown = line;
                int maxW = (panel.right - panel.left) - 12;
                while (shown.size() > 3 && BitmapFonts::stringWidth(FONT_MONACO, shown) > maxW) {
                    shown.erase(shown.begin());
                }
                int lw = BitmapFonts::stringWidth(FONT_MONACO, shown);
                qd_.drawStringAt(static_cast<int16_t>(panel.right - 6 - lw), static_cast<int16_t>(y), shown);
            }
        }

        // Bottom Tape action buttons: Up, Dn, Clear, Copy Tape
        int by = panel.bottom - 21;
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawButton({static_cast<int16_t>(by), static_cast<int16_t>(panel.left + 5),
                        static_cast<int16_t>(by + 16), static_cast<int16_t>(panel.left + 23)}, "^", false);
        qd_.drawButton({static_cast<int16_t>(by), static_cast<int16_t>(panel.left + 26),
                        static_cast<int16_t>(by + 16), static_cast<int16_t>(panel.left + 44)}, "v", false);
        qd_.drawButton({static_cast<int16_t>(by), static_cast<int16_t>(panel.left + 48),
                        static_cast<int16_t>(by + 16), static_cast<int16_t>(panel.left + 92)}, "Clear", false);
        qd_.drawButton({static_cast<int16_t>(by), static_cast<int16_t>(panel.left + 96),
                        static_cast<int16_t>(by + 16), static_cast<int16_t>(panel.right - 5)}, "Copy Tape", false);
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

    // Page text with full cursor & soft-blue selection highlighting
    const std::string& txt = notePages_[notePage_];
    size_t cur = std::min(noteCursors_[notePage_], txt.size());
    size_t anc = std::min(noteSelAnchors_[notePage_], txt.size());
    size_t selLo = std::min(cur, anc);
    size_t selHi = std::max(cur, anc);
    int x = 8, y = 16;
    for (size_t i = 0; i <= txt.size(); ++i) {
        if (selLo == selHi && i == cur && active && caretVisible()) {
            qd_.moveTo(static_cast<int16_t>(x), static_cast<int16_t>(y - 7));
            qd_.lineTo(static_cast<int16_t>(x), static_cast<int16_t>(y + 2));
        }
        if (i == txt.size()) break;
        bool inSel = (selLo < selHi && i >= selLo && i < selHi);
        if (txt[i] == '\n') { x = 8; y += 11; continue; }
        int cw = BitmapFonts::charWidth(FONT_GENEVA, static_cast<uint8_t>(txt[i]));
        if (x + cw > width - 8) { x = 8; y += 11; }
        if (y > height - 30) break;
        if (inSel) {
            MacRect hl = {static_cast<int16_t>(y - 8), static_cast<int16_t>(x),
                          static_cast<int16_t>(y + 2), static_cast<int16_t>(x + cw)};
            if (qd_.colorMode()) {
                qd_.fillRectRGB(hl, highlightColorRGB());
                qd_.state().txMode = srcOr;
            } else {
                qd_.fillRect(hl, QuickDraw::PAT_BLACK);
                qd_.state().txMode = srcBic;
            }
        } else {
            qd_.state().txMode = srcOr;
        }
        qd_.moveTo(static_cast<int16_t>(x), static_cast<int16_t>(y));
        qd_.drawChar(static_cast<uint8_t>(txt[i]));
        qd_.state().txMode = srcOr;
        x += cw;
    }
}

void MacDesktop::renderStickies(const DeskWindow& w, bool active) {
    int width = w.rect.width() - 14;
    int height = w.rect.height();
    qd_.penNormal();
    static const RGBColor kStickyBg[6] = {
        {255, 248, 172}, // 0: Iconic Mac OS 7.5 Pastel Yellow
        {192, 228, 255}, // 1: Pastel Blue
        {198, 248, 198}, // 2: Pastel Green
        {255, 206, 224}, // 3: Pastel Pink
        {226, 206, 255}, // 4: Pastel Purple
        {224, 226, 232}  // 5: Classic Pastel Gray
    };
    const StickyNote* note = stickyNoteForWindow(w);
    int colIdx = note ? ((note->color % 6 + 6) % 6) : 0;
    const std::string& stText = note ? note->text : std::string();
    size_t stCur = note ? note->cursor : 0;
    size_t stAnc = note ? note->selAnchor : 0;

    if (qd_.colorMode()) {
        qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, kStickyBg[colIdx]);
    } else {
        qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);
    }

    // Bottom bar: 6 classic pastel color swatches + "New" + "Color" button
    qd_.moveTo(0, static_cast<int16_t>(height - 18));
    qd_.lineTo(static_cast<int16_t>(width), static_cast<int16_t>(height - 18));
    for (int i = 0; i < 6; ++i) {
        MacRect sw = {static_cast<int16_t>(height - 15), static_cast<int16_t>(6 + i * 16),
                      static_cast<int16_t>(height - 5), static_cast<int16_t>(18 + i * 16)};
        if (qd_.colorMode()) qd_.fillRectRGB(sw, kStickyBg[i]);
        else qd_.fillRect(sw, (i == colIdx) ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        qd_.frameRect(sw);
        if (i == colIdx) {
            qd_.frameRect({static_cast<int16_t>(sw.top - 1), static_cast<int16_t>(sw.left - 1),
                           static_cast<int16_t>(sw.bottom + 1), static_cast<int16_t>(sw.right + 1)});
        }
    }
    if (width >= 170) {
        MacRect newBtn = {static_cast<int16_t>(height - 16), 104,
                          static_cast<int16_t>(height - 4), 132};
        qd_.fillRect(newBtn, QuickDraw::PAT_WHITE);
        qd_.frameRect(newBtn);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawCenteredString(newBtn, "New");
    }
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

    size_t cur = std::min(stCur, stText.size());
    size_t anc = std::min(stAnc, stText.size());
    size_t selLo = std::min(cur, anc);
    size_t selHi = std::max(cur, anc);
    int lh = BitmapFonts::lineHeight(FONT_GENEVA) + 1;
    int x = 8, y = 16 - w.scrollY;
    int maxX = width - 8;
    for (size_t i = 0; i <= stText.size(); ++i) {
        if (selLo == selHi && i == cur && active && caretVisible()) {
            if (y >= 4 && y <= height - 18) {
                qd_.moveTo(static_cast<int16_t>(x), static_cast<int16_t>(y - 7));
                qd_.lineTo(static_cast<int16_t>(x), static_cast<int16_t>(y + 2));
            }
        }
        if (i == stText.size()) break;
        bool inSel = (selLo < selHi && i >= selLo && i < selHi);
        if (stText[i] == '\n') { x = 8; y += lh; continue; }
        int cw = BitmapFonts::charWidth(FONT_GENEVA, static_cast<uint8_t>(stText[i]));
        if (x + cw > maxX) { x = 8; y += lh; }
        if (y >= 4 && y <= height - 18) {
            if (inSel) {
                MacRect hl = {static_cast<int16_t>(y - 8), static_cast<int16_t>(x),
                              static_cast<int16_t>(y + 2), static_cast<int16_t>(x + cw)};
                if (qd_.colorMode()) {
                    qd_.fillRectRGB(hl, highlightColorRGB());
                    qd_.state().txMode = srcOr;
                } else {
                    qd_.fillRect(hl, QuickDraw::PAT_BLACK);
                    qd_.state().txMode = srcBic;
                }
            } else {
                qd_.state().txMode = srcOr;
            }
            qd_.moveTo(static_cast<int16_t>(x), static_cast<int16_t>(y));
            qd_.drawChar(static_cast<uint8_t>(stText[i]));
            qd_.state().txMode = srcOr;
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

    // Row 1 Buttons (y=3..19): <, >, Reload, Home, MacRepo, JS Test, JS:On/Off, Up, Dn
    auto drawBtn = [&](int x0, int x1, const std::string& lbl, bool lit = false) {
        MacRect br = {3, static_cast<int16_t>(x0), 19, static_cast<int16_t>(x1)};
        if (qd_.colorMode()) qd_.fillRectRGB(br, lit ? RGBColor{188, 214, 248} : RGBColor{246, 246, 252});
        else qd_.fillRect(br, QuickDraw::PAT_WHITE);
        qd_.frameRect(br);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawCenteredString(br, lbl);
    };
    drawBtn(4,   20,  "<");
    drawBtn(22,  38,  ">");
    drawBtn(41,  81,  "Reload");
    drawBtn(84,  116, "Home");
    drawBtn(119, 165, "MacRepo");
    drawBtn(168, 208, "JS Test");
    drawBtn(211, 247, web.jsEnabled() ? "JS:On" : "JS:Off", web.jsEnabled());
    if (vw >= 360) drawBtn(250, 298, "Reader", web.isReaderMode());
    if (vw >= 406) drawBtn(301, 345, "Bkmk", webBookmarksOpen_);
    if (vw >= 436) drawBtn(348, 376, "+Bm", false);
    if (vw >= 470) drawBtn(379, 411, "Hist", webHistoryOpen_);
    if (vw >= 506) drawBtn(414, 446, "Dark", web.prefersDarkMode());
    if (vw >= 540) drawBtn(449, 477, "Img", web.loadImages());
    drawBtn(vw - 54, vw - 30, "Up");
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
    const_cast<MacDesktop*>(this)->renderSingleLineFieldText(
        webUrlInput_, webUrlCursor_, webUrlSelAnchor_, webUrlFocused_, active,
        urlBox, 8, 33, const_cast<MacDesktop*>(this)->webUrlViewStart_);

    MacRect goBtn = {22, static_cast<int16_t>(vw - 32), 38, static_cast<int16_t>(vw - 4)};
    if (qd_.colorMode()) qd_.fillRectRGB(goBtn, {204, 218, 244});
    else qd_.fillRect(goBtn, QuickDraw::PAT_WHITE);
    qd_.frameRect(goBtn);
    qd_.drawCenteredString(goBtn, "Go");

    int vpTop = 43;
    if (webFindOpen_) {
        vpTop = 65;
        MacRect findBar = {42, 0, 64, static_cast<int16_t>(vw)};
        if (qd_.colorMode()) qd_.fillRectRGB(findBar, {236, 238, 248});
        else qd_.fillRect(findBar, QuickDraw::PAT_WHITE);
        qd_.moveTo(0, 64); qd_.lineTo(static_cast<int16_t>(vw), 64);

        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(6, 56, "Find:");

        int inputRight = std::max(100, vw - 134);
        MacRect findBox = {45, 36, 61, static_cast<int16_t>(inputRight)};
        qd_.fillRect(findBox, QuickDraw::PAT_WHITE);
        qd_.frameRect(findBox);
        if (webFindFocused_ && !webUrlFocused_ && qd_.colorMode()) {
            qd_.setForeColor({44, 92, 196});
            qd_.frameRect({44, 35, 62, static_cast<int16_t>(inputRight + 1)});
            qd_.setForeColor({0, 0, 0});
        }
        const_cast<MacDesktop*>(this)->renderSingleLineFieldText(
            webFindInput_, webFindCursor_, webFindSelAnchor_, webFindFocused_ && !webUrlFocused_, active,
            findBox, 40, 56, const_cast<MacDesktop*>(this)->webFindViewStart_);

        // Live match counter ("1/5" or "0/0")
        int mc = web.findMatchCount();
        int ci = web.findCurrentIndex();
        char cntBuf[32];
        if (webFindInput_.empty()) cntBuf[0] = '\0';
        else if (mc > 0) std::snprintf(cntBuf, sizeof(cntBuf), "%d/%d", ci + 1, mc);
        else std::snprintf(cntBuf, sizeof(cntBuf), "0/0");
        MacRect cntR = {45, static_cast<int16_t>(inputRight + 4), 61, static_cast<int16_t>(vw - 74)};
        qd_.drawCenteredString(cntR, cntBuf);

        auto drawFindBtn = [&](int x0, int x1, const char* lbl) {
            MacRect br = {45, static_cast<int16_t>(x0), 61, static_cast<int16_t>(x1)};
            if (qd_.colorMode()) qd_.fillRectRGB(br, {246, 246, 252});
            else qd_.fillRect(br, QuickDraw::PAT_WHITE);
            qd_.frameRect(br);
            qd_.drawCenteredString(br, lbl);
        };
        drawFindBtn(vw - 72, vw - 52, "<");
        drawFindBtn(vw - 50, vw - 30, ">");
        drawFindBtn(vw - 26, vw - 6,  "X");
    }

    // Classic Mac OS 7.5.5 Folder-Tab Strip (right above the page viewport!)
    const_cast<MacDesktop*>(this)->syncActiveWebTabFromEngine();
    int tabBarTop = webFindOpen_ ? 64 : 42;
    int tabBarBot = tabBarTop + 20;
    vpTop = tabBarBot + 1;
    MacRect tabBg = {static_cast<int16_t>(tabBarTop), 0, static_cast<int16_t>(tabBarBot), static_cast<int16_t>(vw)};
    if (qd_.colorMode()) qd_.fillRectRGB(tabBg, {210, 214, 228});
    else qd_.fillRect(tabBg, QuickDraw::PAT_LTGRAY);
    qd_.moveTo(0, static_cast<int16_t>(tabBarBot)); qd_.lineTo(static_cast<int16_t>(vw), static_cast<int16_t>(tabBarBot));

    int tCount = std::max(1, static_cast<int>(webTabs_.size()));
    int availW = std::max(60, vw - 30);
    int tabW = std::clamp(availW / tCount, 68, 152);
    int curX = 4;
    qd_.state().txFont = FONT_GENEVA;
    for (int ti = 0; ti < tCount; ++ti) {
        int x1 = std::min(vw - 26, curX + tabW - 2);
        if (x1 <= curX + 24) break;
        bool isAct = (ti == activeWebTab_);
        MacRect tr = {static_cast<int16_t>(tabBarTop + (isAct ? 2 : 4)), static_cast<int16_t>(curX),
                      static_cast<int16_t>(tabBarBot + (isAct ? 1 : 0)), static_cast<int16_t>(x1)};
        if (qd_.colorMode()) {
            qd_.fillRectRGB(tr, isAct ? RGBColor{255, 255, 255} : RGBColor{224, 228, 240});
        } else {
            qd_.fillRect(tr, isAct ? QuickDraw::PAT_WHITE : QuickDraw::PAT_LTGRAY);
        }
        // Top, left, right borders (active tab blends cleanly into viewport below!)
        qd_.moveTo(tr.left, tr.bottom); qd_.lineTo(tr.left, tr.top);
        qd_.lineTo(tr.right, tr.top); qd_.lineTo(tr.right, tr.bottom);
        if (!isAct) {
            qd_.moveTo(tr.left, static_cast<int16_t>(tabBarBot));
            qd_.lineTo(tr.right, static_cast<int16_t>(tabBarBot));
        }

        std::string tLabel = (ti < static_cast<int>(webTabs_.size()) && !webTabs_[static_cast<size_t>(ti)].title.empty())
            ? webTabs_[static_cast<size_t>(ti)].title : "Tab";
        int maxLblPx = std::max(16, (x1 - curX) - (tCount > 1 ? 22 : 10));
        while (tLabel.size() > 3 && BitmapFonts::stringWidth(FONT_GENEVA, tLabel) > maxLblPx) {
            tLabel.pop_back();
        }
        qd_.state().txMode = srcOr;
        qd_.drawStringAt(static_cast<int16_t>(curX + 6), static_cast<int16_t>(tabBarTop + 14), tLabel);

        // Per-tab close 'x' button when > 1 tab
        if (tCount > 1) {
            MacRect xr = {static_cast<int16_t>(tabBarTop + 5), static_cast<int16_t>(x1 - 13),
                          static_cast<int16_t>(tabBarTop + 16), static_cast<int16_t>(x1 - 3)};
            qd_.drawCenteredString(xr, "x");
        }
        curX += tabW;
    }
    // New Tab [+] button right after last tab
    int plusX = std::min(vw - 22, curX + 2);
    MacRect plusR = {static_cast<int16_t>(tabBarTop + 3), static_cast<int16_t>(plusX),
                     static_cast<int16_t>(tabBarBot - 2), static_cast<int16_t>(plusX + 18)};
    if (qd_.colorMode()) qd_.fillRectRGB(plusR, {242, 244, 252});
    else qd_.fillRect(plusR, QuickDraw::PAT_WHITE);
    qd_.frameRect(plusR);
    qd_.drawCenteredString(plusR, "+");

    // Page viewport (vpTop .. vh - 16)
    MacRect vp = {static_cast<int16_t>(vpTop), 2, static_cast<int16_t>(vh - 16), static_cast<int16_t>(vw - 2)};
    const_cast<MacDesktop*>(this)->webLastVp_ = vp;
    web.render(vp);

    // Bottom browser status strip (shows hovered link URL when hovering a link!)
    MacRect stR = {static_cast<int16_t>(vh - 15), 0, static_cast<int16_t>(vh), static_cast<int16_t>(vw)};
    if (qd_.colorMode()) qd_.fillRectRGB(stR, {228, 230, 240});
    else qd_.fillRect(stR, QuickDraw::PAT_WHITE);
    qd_.moveTo(0, static_cast<int16_t>(vh - 15)); qd_.lineTo(static_cast<int16_t>(vw), static_cast<int16_t>(vh - 15));
    qd_.state().txFont = FONT_GENEVA;
    const std::string& hovUrl = web.hoveredUrl();
    qd_.drawStringAt(6, static_cast<int16_t>(vh - 4), hovUrl.empty() ? web.statusText() : hovUrl);
}

void MacDesktop::seedDefaultExtensions() {
    extensions_.clear();
    extensions_.reserve(19);
    auto addExt = [&](const char* id, const char* name, const char* cat, const char* desc, bool base, int iconKind) {
        SystemExtensionInfo info;
        info.id = id;
        info.name = name;
        info.category = cat;
        info.description = desc;
        info.enabled = true;
        info.baseSet = base;
        info.iconKind = iconKind;
        extensions_.push_back(std::move(info));
    };

    // 10 Authentic Mac OS 7.5.5 System Extensions (marched during Startup Extension Icon Parade)
    addExt("color_qd",      "Color QuickDraw 32-Bit", "System Extension", "32-bit Color QuickDraw graphics engine", true,  0);
    addExt("sound_mgr",     "Sound Manager 3.2",      "System Extension", "Digital audio & classic alert sound synth", true, 1);
    addExt("control_strip", "Control Strip",          "System Extension", "Bottom-left floating quick-control bar", true,  2);
    addExt("windowshade",   "WindowShade 1.3",        "System Extension", "Double-click title bar to roll up windows", true, 3);
    addExt("appletalk",     "AppleTalk Network",      "System Extension", "LocalTalk & Chooser printer networking", true,  4);
    addExt("quicktime",     "QuickTime 2.5",          "System Extension", "Video, PICT & multimedia acceleration", false, 5);
    addExt("opentransport", "Open Transport TCP/IP",  "System Extension", "TCP/IP & HTTPS networking for MacWeb", false, 6);
    addExt("macweb_js",     "QuickJS Web Engine",     "System Extension", "JavaScript & CSS layout for MacWeb 7.5", false, 7);
    addExt("ppc_cfm",       "PowerPC CFM Enabler",    "System Extension", "Code Fragment Manager for PowerPC apps", true,  8);
    addExt("host_bridge",   "Host Shared Volumes",    "System Extension", "Persistent host folder volume bridge", false, 9);

    // 9 Modular Mac OS 7.5.5 Control Strip Modules (Slot 0..3 preserve legacy quick-click coordinates!)
    addExt("csm_depth",     "Monitor Depth Module",   "Control Strip Module", "Switch Color / Black & White depth", true,  0);
    addExt("csm_sound",     "Sound Volume Module",    "Control Strip Module", "Alert volume, mute & test sound popup", true, 1);
    addExt("csm_sticky",    "Stickies Module",        "Control Strip Module", "Open Stickies or create colored notes", true, 2);
    addExt("csm_web",       "MacWeb Module",          "Control Strip Module", "Launch MacWeb 7.5 (OS, PowerPC, or 68k)", true, 7);
    addExt("csm_res",       "Resolution Module",      "Control Strip Module", "Dynamic desktop resolution & Immersive Mode", true, 3);
    addExt("csm_appletalk", "AppleTalk Module",       "Control Strip Module", "Toggle AppleTalk Active/Inactive & Chooser", false, 4);
    addExt("csm_cpu",       "CPU Speed Module",       "Control Strip Module", "Toggle 68k Turbo Speed vs Classic 16 MHz", false, 8);
    addExt("csm_arch",      "Architecture Module",    "Control Strip Module", "Select Auto / PowerPC / 68k preference", false, 8);
    addExt("csm_ext",       "Extensions Module",      "Control Strip Module", "Open Extensions Manager & quick presets", true, 9);
}

bool MacDesktop::isExtensionEnabled(const std::string& id) const {
    for (const auto& ext : extensions_) {
        if (ext.id == id) return ext.enabled;
    }
    return false;
}

void MacDesktop::setExtensionEnabled(const std::string& id, bool enabled) {
    for (auto& ext : extensions_) {
        if (ext.id == id) {
            ext.enabled = enabled;
            if (id == "appletalk") {
                appleTalkActive_ = enabled;
            }
            openStripModuleIdx_ = -1;
            hoverStripPopupItem_ = -1;
            int visCount = static_cast<int>(visibleControlStripModuleIds().size());
            if (controlStripScrollOff_ >= visCount) {
                controlStripScrollOff_ = std::max(0, visCount - 1);
            }
            dirty_ = true;
            return;
        }
    }
}

std::string MacDesktop::serializeDisabledExtensions() const {
    std::string out;
    for (const auto& ext : extensions_) {
        if (!ext.enabled) {
            if (!out.empty()) out += ",";
            out += ext.id;
        }
    }
    return out;
}

void MacDesktop::applyDisabledExtensions(const std::string& csv) {
    if (extensions_.empty()) seedDefaultExtensions();
    std::unordered_set<std::string> disabledSet;
    size_t pos = 0;
    while (pos < csv.size()) {
        size_t comma = csv.find(',', pos);
        std::string tok = (comma == std::string::npos) ? csv.substr(pos) : csv.substr(pos, comma - pos);
        size_t s = 0;
        while (s < tok.size() && std::isspace(static_cast<unsigned char>(tok[s]))) s++;
        size_t e = tok.size();
        while (e > s && std::isspace(static_cast<unsigned char>(tok[e - 1]))) e--;
        tok = tok.substr(s, e - s);
        if (!tok.empty()) disabledSet.insert(tok);
        if (comma == std::string::npos) break;
        pos = comma + 1;
    }
    for (auto& ext : extensions_) {
        ext.enabled = (disabledSet.count(ext.id) == 0);
    }
    openStripModuleIdx_ = -1;
    hoverStripPopupItem_ = -1;
    controlStripScrollOff_ = 0;
    dirty_ = true;
}

void MacDesktop::applyExtensionPreset(int preset) {
    if (extensions_.empty()) seedDefaultExtensions();
    for (auto& ext : extensions_) {
        if (preset == 0) ext.enabled = true;             // Mac OS 7.5.5 All
        else if (preset == 1) ext.enabled = ext.baseSet; // Base Set
        else ext.enabled = false;                        // All Off
    }
    openStripModuleIdx_ = -1;
    hoverStripPopupItem_ = -1;
    controlStripScrollOff_ = 0;
    if (preset == 0) showToast("Extensions Preset: Mac OS 7.5.5 All enabled.");
    else if (preset == 1) showToast("Extensions Preset: Mac OS 7.5.5 Base Set enabled.");
    else showToast("Extensions Preset: All Extensions Off.");
    dirty_ = true;
}

bool MacDesktop::isControlStripVisible() const {
    return !extensionsOffBoot_ && isExtensionEnabled("control_strip");
}

std::vector<std::string> MacDesktop::visibleControlStripModuleIds() const {
    std::vector<std::string> ids;
    ids.reserve(9);
    for (const auto& ext : extensions_) {
        if (ext.category == "Control Strip Module" && ext.enabled) {
            ids.push_back(ext.id);
        }
    }
    return ids;
}

bool MacDesktop::controlStripTileRect(const std::string& moduleId, MacRect& outRect) const {
    if (!isControlStripVisible() || !controlStripExpanded_) return false;
    auto mods = visibleControlStripModuleIds();
    int total = static_cast<int>(mods.size());
    if (total <= 0) return false;

    int sw = qd_.screenWidth();
    int sh = qd_.screenHeight();
    int stripH = 22;
    int top = sh - stripH - 4;
    constexpr int tileStep = 48;
    constexpr int tileW = 44;

    bool needsScroll = (4 + total * tileStep + 22 > sw - 16);
    int leftPad = needsScroll ? 20 : 4;
    int rightArrowsW = needsScroll ? 16 : 0;
    int maxVisible = std::max(1, (sw - 16 - leftPad - rightArrowsW - 22) / tileStep);
    int visibleCount = std::min(total, maxVisible);
    int scrollOff = needsScroll ? std::clamp(controlStripScrollOff_, 0, std::max(0, total - visibleCount)) : 0;

    for (int slot = 0; slot < visibleCount; ++slot) {
        if (mods[static_cast<size_t>(scrollOff + slot)] == moduleId) {
            int x0 = leftPad + slot * tileStep;
            outRect = {static_cast<int16_t>(top + 3), static_cast<int16_t>(x0),
                       static_cast<int16_t>(top + stripH - 3), static_cast<int16_t>(x0 + tileW)};
            return true;
        }
    }
    return false;
}

std::vector<MacDesktop::StripPopupItem> MacDesktop::stripPopupItemsForModule(const std::string& modId) const {
    std::vector<StripPopupItem> items;
    items.reserve(10);
    auto add = [&](const char* lbl, const char* act, bool chk = false, bool sep = false) {
        StripPopupItem it;
        it.label = lbl;
        it.action = act;
        it.checked = chk;
        it.separator = sep;
        items.push_back(std::move(it));
    };

    if (modId == "csm_depth") {
        add("Color (24-bit)",         "depth_color", qd_.colorMode());
        add("Black & White (1-bit)",  "depth_mono",  !qd_.colorMode());
    } else if (modId == "csm_sound") {
        add("Volume 7 (Max)",         "vol_7", alertVolume_ == 7);
        add("Volume 5",               "vol_5", alertVolume_ == 5 || alertVolume_ == 6);
        add("Volume 3",               "vol_3", alertVolume_ == 3 || alertVolume_ == 4);
        add("Volume 1 (Quiet)",       "vol_1", alertVolume_ == 1 || alertVolume_ == 2);
        add("Mute (0)",               "vol_0", alertVolume_ == 0);
        add("-",                      "",      false, true);
        add("Test Alert Sound",       "vol_test", false);
        add("Monitors & Sound...",    "vol_cp",   false);
    } else if (modId == "csm_sticky") {
        add("Open Stickies",          "sticky_open",   false);
        add("New Yellow Note",        "sticky_new_0",  false);
        add("New Blue Note",          "sticky_new_1",  false);
        add("New Green Note",         "sticky_new_2",  false);
    } else if (modId == "csm_web") {
        add("MacWeb 7.5 (OS)",        "web_os",  false);
        add("MacWeb (PowerPC)",       "web_ppc", false);
        add("MacWeb (68k)",           "web_68k", false);
    } else if (modId == "csm_res") {
        int sw = qd_.screenWidth();
        int sh = qd_.screenHeight();
        add("512 x 342 (Classic)",    "res_512x342",   sw == 512  && sh == 342);
        add("640 x 480",              "res_640x480",   sw == 640  && sh == 480);
        add("800 x 600",              "res_800x600",   sw == 800  && sh == 600);
        add("1024 x 684 (HiRes)",     "res_1024x684",  sw == 1024 && sh == 684);
        add("1280 x 800",             "res_1280x800",  sw == 1280 && sh == 800);
        add("1440 x 900",             "res_1440x900",  sw == 1440 && sh == 900);
        add("1920 x 1080",            "res_1920x1080", sw == 1920 && sh == 1080);
        add("-",                      "",              false, true);
        add(immersiveMode_ ? "Exit Immersive Mode" : "Enter Immersive Mode",
            "res_immersive", immersiveMode_);
    } else if (modId == "csm_appletalk") {
        add("AppleTalk Active",       "atalk_on",      appleTalkActive_);
        add("AppleTalk Inactive",     "atalk_off",     !appleTalkActive_);
        add("-",                      "",              false, true);
        add("Open Chooser...",        "atalk_chooser", false);
    } else if (modId == "csm_cpu") {
        add("Turbo Speed (Uncapped)", "cpu_turbo",     turboSpeed());
        add("Classic 16 MHz",         "cpu_16mhz",     !turboSpeed());
    } else if (modId == "csm_arch") {
        add("Auto (Prefer PPC)",      "arch_auto",     archPref_ == ArchPref::Auto);
        add("PowerPC Only (PEF)",     "arch_ppc",      archPref_ == ArchPref::PPC);
        add("Motorola 68k Only",      "arch_68k",      archPref_ == ArchPref::M68k);
    } else if (modId == "csm_ext") {
        add("Extensions Manager...",  "ext_open",      false);
        add("-",                      "",              false, true);
        add("Mac OS 7.5.5 All",       "ext_all",       false);
        add("Base Set",               "ext_base",      false);
        add("All Off",                "ext_off",       false);
    }
    return items;
}

MacRect MacDesktop::activeStripPopupRect() const {
    if (openStripModuleIdx_ < 0 || !isControlStripVisible() || !controlStripExpanded_) {
        return {0, 0, 0, 0};
    }
    auto mods = visibleControlStripModuleIds();
    if (openStripModuleIdx_ >= static_cast<int>(mods.size())) return {0, 0, 0, 0};
    const std::string& modId = mods[static_cast<size_t>(openStripModuleIdx_)];
    MacRect tile{};
    if (!controlStripTileRect(modId, tile)) return {0, 0, 0, 0};

    auto items = stripPopupItemsForModule(modId);
    if (items.empty()) return {0, 0, 0, 0};

    int popW = 128;
    int totalH = 4;
    for (const auto& it : items) {
        if (it.separator) {
            totalH += 9;
        } else {
            popW = std::max(popW, BitmapFonts::stringWidth(FONT_CHICAGO, it.label) + 28);
            totalH += 16;
        }
    }

    int sw = qd_.screenWidth();
    int stripTop = qd_.screenHeight() - 26;
    int left = std::clamp<int>(tile.left, 2, std::max(2, sw - popW - 4));
    int bottom = stripTop + 1;
    int top = std::max(22, bottom - totalH);
    return {static_cast<int16_t>(top), static_cast<int16_t>(left),
            static_cast<int16_t>(bottom), static_cast<int16_t>(left + popW)};
}

void MacDesktop::renderControlStrip() {
    if (!isControlStripVisible()) return;
    qd_.resetClip();
    qd_.setOrigin(0, 0);
    qd_.penNormal();

    auto mods = visibleControlStripModuleIds();
    int total = static_cast<int>(mods.size());
    int sw = qd_.screenWidth();
    int sh = qd_.screenHeight();
    int stripH = 22;
    int top = sh - stripH - 4;
    constexpr int tileStep = 48;
    constexpr int tileW = 44;

    bool needsScroll = controlStripExpanded_ && (4 + total * tileStep + 22 > sw - 16);
    int leftPad = needsScroll ? 20 : 4;
    int rightArrowsW = needsScroll ? 16 : 0;
    int maxVisible = std::max(1, (sw - 16 - leftPad - rightArrowsW - 22) / tileStep);
    int visibleCount = controlStripExpanded_ ? std::min(total, maxVisible) : 0;
    int scrollOff = needsScroll ? std::clamp(controlStripScrollOff_, 0, std::max(0, total - visibleCount)) : 0;

    int stripW = controlStripExpanded_
        ? (leftPad + visibleCount * tileStep + rightArrowsW + 22)
        : 24;
    stripW = std::min(stripW, sw - 4);
    MacRect r = {static_cast<int16_t>(top), 0, static_cast<int16_t>(top + stripH), static_cast<int16_t>(stripW)};

    // Drop shadow
    qd_.fillRect({static_cast<int16_t>(r.top + 1), r.right, static_cast<int16_t>(r.bottom + 1), static_cast<int16_t>(r.right + 1)}, QuickDraw::PAT_BLACK);
    qd_.fillRect({r.bottom, 0, static_cast<int16_t>(r.bottom + 1), static_cast<int16_t>(r.right + 1)}, QuickDraw::PAT_BLACK);

    if (qd_.colorMode()) qd_.fillRectRGB(r, {218, 220, 232});
    else qd_.fillRect(r, QuickDraw::PAT_WHITE);
    qd_.frameRect(r);

    qd_.state().txFont = FONT_GENEVA;
    if (controlStripExpanded_) {
        if (needsScroll) {
            MacRect lArr = {static_cast<int16_t>(top + 3), 3, static_cast<int16_t>(top + stripH - 3), 17};
            if (qd_.colorMode()) qd_.fillRectRGB(lArr, {204, 208, 224});
            else qd_.fillRect(lArr, QuickDraw::PAT_WHITE);
            qd_.frameRect(lArr);
            qd_.drawCenteredString(lArr, "<");
        }

        for (int slot = 0; slot < visibleCount; ++slot) {
            int modIdx = scrollOff + slot;
            const std::string& modId = mods[static_cast<size_t>(modIdx)];
            int x0 = leftPad + slot * tileStep;
            MacRect cell = {static_cast<int16_t>(top + 3), static_cast<int16_t>(x0),
                            static_cast<int16_t>(top + stripH - 3), static_cast<int16_t>(x0 + tileW)};
            bool isOpen = (openStripModuleIdx_ == modIdx);
            bool lit = isOpen ||
                       (modId == "csm_depth" && qd_.colorMode()) ||
                       (modId == "csm_appletalk" && appleTalkActive_) ||
                       (modId == "csm_res" && (qd_.hiResMode() || immersiveMode_)) ||
                       (modId == "csm_cpu" && turboSpeed());
            if (qd_.colorMode()) {
                qd_.fillRectRGB(cell, isOpen ? RGBColor{51, 102, 204}
                                             : (lit ? RGBColor{188, 212, 246} : RGBColor{240, 242, 248}));
            } else {
                qd_.fillRect(cell, isOpen ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
            }
            qd_.frameRect(cell);

            std::string lbl = "Mod";
            if (modId == "csm_depth")          lbl = qd_.colorMode() ? "Color" : "Mono";
            else if (modId == "csm_sound")     lbl = (alertVolume_ == 0) ? "Mute" : ("Vol" + std::to_string(alertVolume_));
            else if (modId == "csm_sticky")    lbl = "Sticky";
            else if (modId == "csm_web")       lbl = "Web";
            else if (modId == "csm_res")       lbl = immersiveMode_ ? "Full" : (qd_.hiResMode() ? "Res" : "512");
            else if (modId == "csm_appletalk") lbl = appleTalkActive_ ? "ATalk" : "AToff";
            else if (modId == "csm_cpu")       lbl = turboSpeed() ? "Turbo" : "16MHz";
            else if (modId == "csm_arch")      lbl = (archPref_ == ArchPref::PPC) ? "PPC" : ((archPref_ == ArchPref::M68k) ? "68k" : "Auto");
            else if (modId == "csm_ext")       lbl = "Ext";

            MacRect lblR = {cell.top, static_cast<int16_t>(cell.left + 1),
                            cell.bottom, static_cast<int16_t>(cell.right - 9)};
            qd_.state().txMode = isOpen ? srcBic : srcOr;
            qd_.drawCenteredString(lblR, lbl);

            // Subtle upward popup chevron triangle on right side of each Control Strip tile!
            int cx = cell.right - 6;
            int cy = cell.top + 6;
            for (int row = 0; row < 4; ++row) {
                for (int col = -row; col <= row; ++col) {
                    if (isOpen) {
                        if (qd_.colorMode()) qd_.setPixelRGBGlobal(cx + col, cy + row, {255, 255, 255});
                        else qd_.plotPixelLocal(cx + col, cy + row, QuickDraw::PAT_WHITE, patCopy);
                    } else {
                        qd_.plotPixelLocal(cx + col, cy + row, QuickDraw::PAT_BLACK, patCopy);
                    }
                }
            }
            qd_.state().txMode = srcOr;
        }

        if (needsScroll) {
            int rx = leftPad + visibleCount * tileStep;
            MacRect rArr = {static_cast<int16_t>(top + 3), static_cast<int16_t>(rx),
                            static_cast<int16_t>(top + stripH - 3), static_cast<int16_t>(rx + 14)};
            if (qd_.colorMode()) qd_.fillRectRGB(rArr, {204, 208, 224});
            else qd_.fillRect(rArr, QuickDraw::PAT_WHITE);
            qd_.frameRect(rArr);
            qd_.drawCenteredString(rArr, ">");
        }
    }

    // Collapse/expand tab at right end of Control Strip
    MacRect tab = {static_cast<int16_t>(top + 2), static_cast<int16_t>(stripW - 18),
                   static_cast<int16_t>(top + stripH - 2), static_cast<int16_t>(stripW - 2)};
    if (qd_.colorMode()) qd_.fillRectRGB(tab, {188, 192, 212});
    else qd_.fillRect(tab, QuickDraw::PAT_WHITE);
    qd_.frameRect(tab);
    qd_.drawCenteredString(tab, controlStripExpanded_ ? "<" : ">");
}

void MacDesktop::renderControlStripPopup() {
    MacRect pr = activeStripPopupRect();
    if (pr.empty()) return;

    auto mods = visibleControlStripModuleIds();
    if (openStripModuleIdx_ < 0 || openStripModuleIdx_ >= static_cast<int>(mods.size())) return;
    auto items = stripPopupItemsForModule(mods[static_cast<size_t>(openStripModuleIdx_)]);
    if (items.empty()) return;

    qd_.resetClip();
    qd_.setOrigin(0, 0);
    qd_.penNormal();

    // Classic Mac OS 7.5.5 drop shadow + upward popup box
    qd_.fillRect({static_cast<int16_t>(pr.top + 2), pr.right, static_cast<int16_t>(pr.bottom + 2), static_cast<int16_t>(pr.right + 2)}, QuickDraw::PAT_BLACK);
    qd_.fillRect({pr.bottom, static_cast<int16_t>(pr.left + 2), static_cast<int16_t>(pr.bottom + 2), static_cast<int16_t>(pr.right + 2)}, QuickDraw::PAT_BLACK);
    qd_.fillRect(pr, QuickDraw::PAT_WHITE);
    qd_.frameRect(pr);

    qd_.state().txFont = FONT_CHICAGO;
    int y = pr.top + 2;
    for (size_t i = 0; i < items.size(); ++i) {
        const auto& it = items[i];
        if (it.separator) {
            qd_.fillRect({static_cast<int16_t>(y + 4), static_cast<int16_t>(pr.left + 1),
                          static_cast<int16_t>(y + 5), static_cast<int16_t>(pr.right - 1)}, QuickDraw::PAT_GRAY);
            y += 9;
        } else {
            MacRect ir = {static_cast<int16_t>(y), static_cast<int16_t>(pr.left + 1),
                          static_cast<int16_t>(y + 16), static_cast<int16_t>(pr.right - 1)};
            bool hov = (static_cast<int>(i) == hoverStripPopupItem_);
            if (hov) {
                if (qd_.colorMode()) qd_.fillRectRGB(ir, {51, 102, 204});
                else qd_.fillRect(ir, QuickDraw::PAT_BLACK);
                qd_.state().txMode = srcBic;
            } else {
                qd_.state().txMode = srcOr;
            }
            if (it.checked) {
                qd_.drawStringAt(static_cast<int16_t>(pr.left + 4), static_cast<int16_t>(y + 12),
                                 std::string(1, static_cast<char>(CHAR_CHECK_MARK)));
            }
            qd_.drawStringAt(static_cast<int16_t>(pr.left + 16), static_cast<int16_t>(y + 12), it.label);
            qd_.state().txMode = srcOr;
            y += 16;
        }
    }
}

void MacDesktop::renderExtensionsManager(const DeskWindow& w) {
    int width = w.rect.width() - 16; // Inset for vertical scrollbar
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {244, 245, 250});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Header band with title & live enabled count
    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, 50, static_cast<int16_t>(width)}, {226, 230, 242});
    else qd_.fillRect({0, 0, 50, static_cast<int16_t>(width)}, QuickDraw::PAT_LTGRAY);
    qd_.moveTo(0, 50); qd_.lineTo(static_cast<int16_t>(width), 50);

    int enabledCount = 0;
    for (const auto& ext : extensions_) {
        if (ext.enabled) enabledCount++;
    }
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(10, 17, "Extensions Manager");
    qd_.state().txFont = FONT_GENEVA;
    char countBuf[48];
    std::snprintf(countBuf, sizeof(countBuf), "%d of %d enabled", enabledCount, static_cast<int>(extensions_.size()));
    int cw = BitmapFonts::stringWidth(FONT_GENEVA, countBuf);
    qd_.drawStringAt(static_cast<int16_t>(std::max(150, width - cw - 10)), 16, countBuf);

    // Preset action buttons row (y = 24..44)
    auto drawPresetBtn = [&](int x0, int x1, const char* lbl) {
        MacRect br = {24, static_cast<int16_t>(x0), 44, static_cast<int16_t>(x1)};
        if (qd_.colorMode()) qd_.fillRectRGB(br, {246, 246, 252});
        else qd_.fillRect(br, QuickDraw::PAT_WHITE);
        qd_.frameRoundRect(br, 6, 6);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawCenteredString(br, lbl);
    };
    drawPresetBtn(10,  136, "Mac OS 7.5.5 All");
    drawPresetBtn(142, 218, "Base Set");
    drawPresetBtn(224, 290, "All Off");
    drawPresetBtn(298, 380, "Restart...");

    // Column header bar (y = 50..66)
    if (qd_.colorMode()) qd_.fillRectRGB({51, 0, 66, static_cast<int16_t>(width)}, {236, 238, 246});
    else qd_.fillRect({51, 0, 66, static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);
    qd_.moveTo(0, 66); qd_.lineTo(static_cast<int16_t>(width), 66);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(8, 61, "On");
    qd_.drawStringAt(34, 61, "Extension / Control Strip Module");
    qd_.drawStringAt(static_cast<int16_t>(std::max(220, width - 118)), 61, "Category");

    // Scrollable checkbox list (y = 67 .. height - 24)
    int listTop = 67;
    int listBot = std::max(listTop + 18, height - 24);
    MacRect listR = {static_cast<int16_t>(listTop), 0, static_cast<int16_t>(listBot), static_cast<int16_t>(width)};
    qd_.fillRect(listR, QuickDraw::PAT_WHITE);

    MacRect prevClip = qd_.state().clipRect;
    MacRect listGlobalClip = {
        static_cast<int16_t>(std::max<int>(prevClip.top, w.rect.top + listTop)),
        prevClip.left,
        static_cast<int16_t>(std::min<int>(prevClip.bottom, w.rect.top + listBot)),
        prevClip.right
    };
    qd_.setClipRect(listGlobalClip);

    for (size_t i = 0; i < extensions_.size(); ++i) {
        int ry = listTop + static_cast<int>(i) * 18 - w.scrollY;
        if (ry + 18 < listTop || ry > listBot) continue;

        const auto& ext = extensions_[i];
        bool sel = (static_cast<int>(i) == extMgrSelected_);
        MacRect rowR = {static_cast<int16_t>(ry), 0, static_cast<int16_t>(ry + 18), static_cast<int16_t>(width)};
        if (sel) {
            if (qd_.colorMode()) qd_.fillRectRGB(rowR, {51, 102, 204});
            else qd_.fillRect(rowR, QuickDraw::PAT_BLACK);
        } else if ((i & 1) == 1 && qd_.colorMode()) {
            qd_.fillRectRGB(rowR, {246, 248, 254});
        }

        // Checkbox at x = 8..20, y = ry + 3..ry + 15
        MacRect cb = {static_cast<int16_t>(ry + 3), 8, static_cast<int16_t>(ry + 15), 20};
        qd_.fillRect(cb, QuickDraw::PAT_WHITE);
        qd_.frameRect(cb);
        if (ext.enabled) {
            qd_.moveTo(10, static_cast<int16_t>(ry + 5)); qd_.lineTo(18, static_cast<int16_t>(ry + 13));
            qd_.moveTo(18, static_cast<int16_t>(ry + 5)); qd_.lineTo(10, static_cast<int16_t>(ry + 13));
        }

        // Category pill color dot
        MacRect dot = {static_cast<int16_t>(ry + 5), 24, static_cast<int16_t>(ry + 13), 30};
        bool isCsm = (ext.category == "Control Strip Module");
        if (qd_.colorMode()) {
            qd_.fillRectRGB(dot, isCsm ? RGBColor{68, 152, 92} : RGBColor{72, 118, 204});
        } else {
            qd_.fillRect(dot, isCsm ? QuickDraw::PAT_GRAY : QuickDraw::PAT_BLACK);
        }
        qd_.frameRect(dot);

        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = sel ? srcBic : srcOr;
        qd_.drawStringAt(34, static_cast<int16_t>(ry + 13), ext.name);
        qd_.drawStringAt(static_cast<int16_t>(std::max(220, width - 118)), static_cast<int16_t>(ry + 13),
                         isCsm ? "Control Strip" : "Extension");
        qd_.state().txMode = srcOr;
    }

    qd_.setClipRect(prevClip);

    // Bottom info / description bar
    MacRect botR = {static_cast<int16_t>(listBot), 0, static_cast<int16_t>(height), static_cast<int16_t>(width)};
    if (qd_.colorMode()) qd_.fillRectRGB(botR, {232, 234, 244});
    else qd_.fillRect(botR, QuickDraw::PAT_LTGRAY);
    qd_.moveTo(0, static_cast<int16_t>(listBot)); qd_.lineTo(static_cast<int16_t>(width), static_cast<int16_t>(listBot));
    qd_.state().txFont = FONT_GENEVA;
    std::string desc = "Hold Shift during startup for Extensions Off.";
    if (extMgrSelected_ >= 0 && extMgrSelected_ < static_cast<int>(extensions_.size())) {
        desc = extensions_[static_cast<size_t>(extMgrSelected_)].description;
    }
    qd_.drawStringAt(8, static_cast<int16_t>(height - 8), desc);
}

void MacDesktop::renderSystemFolder(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);
    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, 18, static_cast<int16_t>(width)}, {232, 236, 246});
    qd_.moveTo(0, 18); qd_.lineTo(static_cast<int16_t>(width), 18);

    int sysEnabled = 0, csmEnabled = 0;
    for (const auto& ext : extensions_) {
        if (ext.enabled) {
            if (ext.category == "Control Strip Module") csmEnabled++;
            else sysEnabled++;
        }
    }
    qd_.state().txFont = FONT_GENEVA;
    char hdr[96];
    std::snprintf(hdr, sizeof(hdr), "4 folders  |  %d Extensions, %d Control Strip Modules active",
                  sysEnabled, csmEnabled);
    qd_.drawCenteredString({0, 0, 18, static_cast<int16_t>(width)}, hdr);

    struct SysSubFolder { const char* name; const char* sub; };
    static const SysSubFolder kFolders[4] = {
        {"Extensions",            "System Extensions"},
        {"Control Strip Modules", "Bottom Bar Tiles"},
        {"Control Panels",        "System Settings"},
        {"Preferences",           "MacVFS Prefs"}
    };
    for (int i = 0; i < 4; ++i) {
        int col = i % 2;
        int row = i / 2;
        int ix = 54 + col * 170;
        int iy = 32 + row * 82;
        bool sel = (systemFolderSelected_ == i);
        if (qd_.colorMode()) qd_.drawColorIcon32(colorArtFolder(), ix, iy, sel);
        else qd_.drawIcon32(iconFolder().img, iconFolder().mask, ix, iy, sel);

        int tw = BitmapFonts::stringWidth(FONT_GENEVA, kFolders[i].name);
        MacRect lr = {static_cast<int16_t>(iy + 35), static_cast<int16_t>(ix + 16 - tw / 2 - 4),
                      static_cast<int16_t>(iy + 48), static_cast<int16_t>(ix + 16 + tw / 2 + 4)};
        if (sel) {
            if (qd_.colorMode()) qd_.fillRectRGB(lr, {51, 102, 204});
            else qd_.fillRect(lr, QuickDraw::PAT_BLACK);
            qd_.state().txMode = srcBic;
        } else {
            qd_.fillRect(lr, QuickDraw::PAT_WHITE);
            qd_.state().txMode = srcOr;
        }
        qd_.drawCenteredString(lr, kFolders[i].name);
        qd_.state().txMode = srcOr;

        int sw2 = BitmapFonts::stringWidth(FONT_GENEVA, kFolders[i].sub);
        qd_.drawStringAt(static_cast<int16_t>(ix + 16 - sw2 / 2), static_cast<int16_t>(iy + 60), kFolders[i].sub);
    }
    if (height >= 200) {
        int16_t r1y0 = static_cast<int16_t>(height - 44);
        int16_t r1y1 = static_cast<int16_t>(height - 26);
        qd_.drawButton({r1y0, 10,  r1y1, 66},  "TCP/IP",   false);
        qd_.drawButton({r1y0, 70,  r1y1, 124}, "Labels",   false);
        qd_.drawButton({r1y0, 128, r1y1, 190}, "Numbers",  false);
        qd_.drawButton({r1y0, 194, r1y1, 250}, "Startup",  false);
        qd_.drawButton({r1y0, 254, r1y1, 308}, "Energy",   false);
        qd_.drawButton({r1y0, 312, r1y1, 368}, "Sharing",  false);
        qd_.drawButton({r1y0, 372, r1y1, 434}, "Patterns", false);
        qd_.drawButton({r1y0, 438, r1y1, static_cast<int16_t>(std::max(490, width - 10))}, "Speech", false);
        int16_t r2y0 = static_cast<int16_t>(height - 22);
        int16_t r2y1 = static_cast<int16_t>(height - 4);
        qd_.drawButton({r2y0, 10,  r2y1, 174}, "Apple Menu Options", false);
        qd_.drawButton({r2y0, 180, r2y1, 326}, "Easy Access", false);
        qd_.drawButton({r2y0, 332, r2y1, static_cast<int16_t>(std::max(490, width - 10))}, "Fonts", false);
    }
}

void MacDesktop::renderControlPanel(const DeskWindow& w) {
    int width = w.rect.width();
    qd_.penNormal();

    // Classic Mac OS 7.5.5 5-Tab Control Panels bar (General | Monitors & Sound | Memory | Views | Date & Time)
    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, 22, static_cast<int16_t>(width)}, {226, 228, 240});
    else qd_.fillRect({0, 0, 22, static_cast<int16_t>(width)}, QuickDraw::PAT_LTGRAY);
    qd_.moveTo(0, 22); qd_.lineTo(static_cast<int16_t>(width), 22);

    struct TabDef { int x0, x1; const char* label; };
    static const TabDef kTabs[5] = {
        {6,   96,  "General"},
        {100, 216, "Monitors & Sound"},
        {220, 294, "Memory"},
        {298, 362, "Views"},
        {366, 440, "Date & Time"}
    };
    for (int t = 0; t < 5; ++t) {
        MacRect tr = {3, static_cast<int16_t>(kTabs[t].x0), 21, static_cast<int16_t>(kTabs[t].x1)};
        bool sel = (controlPanelTab_ == t);
        if (qd_.colorMode()) {
            qd_.fillRectRGB(tr, sel ? RGBColor{255, 255, 255} : RGBColor{212, 214, 228});
        } else {
            qd_.fillRect(tr, sel ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        }
        qd_.frameRect(tr);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = (!qd_.colorMode() && sel) ? srcBic : srcOr;
        qd_.drawCenteredString(tr, kTabs[t].label);
        qd_.state().txMode = srcOr;
    }

    auto drawRadio = [&](int x, int y, const std::string& label, bool on) {
        MacRect cr = {static_cast<int16_t>(y), static_cast<int16_t>(x),
                      static_cast<int16_t>(y + 11), static_cast<int16_t>(x + 11)};
        qd_.fillOval(cr, QuickDraw::PAT_WHITE);
        qd_.frameOval(cr);
        if (on) {
            MacRect dot = {static_cast<int16_t>(y + 3), static_cast<int16_t>(x + 3),
                           static_cast<int16_t>(y + 8), static_cast<int16_t>(x + 8)};
            if (qd_.colorMode()) qd_.fillOval(dot, QuickDraw::PAT_BLACK);
            else qd_.fillOval(dot, QuickDraw::PAT_BLACK);
        }
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = srcOr;
        qd_.drawStringAt(static_cast<int16_t>(x + 16), static_cast<int16_t>(y + 9), label);
    };

    if (controlPanelTab_ == 0) {
        // Tab 0: General Controls (16 Classic System 7.5.5 Presets + Live 8x8 Pattern Editor!)
        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawStringAt(14, 36, "Desktop Pattern Presets:");
        for (int i = 0; i < 16; ++i) {
            int col = i % 8;
            int row = i / 8;
            MacRect r = {static_cast<int16_t>(42 + row * 26), static_cast<int16_t>(14 + col * 36),
                         static_cast<int16_t>(62 + row * 26), static_cast<int16_t>(44 + col * 36)};
            if (qd_.colorMode()) {
                RGBColor fg, bg;
                desktopPatternColors(i, fg, bg);
                qd_.fillPatternColor(r, QuickDraw::pattern(i), fg, bg);
            } else {
                qd_.fillRect(r, QuickDraw::pattern(i));
            }
            qd_.frameRect(r);
            if (!useCustomDesktopPattern_ && !useDesktopPatternPreset_ && i == deskPatternIdx_) {
                qd_.frameRect({static_cast<int16_t>(r.top - 2), static_cast<int16_t>(r.left - 2),
                               static_cast<int16_t>(r.bottom + 2), static_cast<int16_t>(r.right + 2)});
            }
        }

        // Live 8x8 Desktop Pattern Editor (authentic Mac OS 7.5.5 pixel grid + preview + FG/BG colors!)
        qd_.moveTo(10, 96); qd_.lineTo(static_cast<int16_t>(width - 12), 96);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(14, 110, "Edit 8x8:");
        qd_.drawStringAt(110, 110, "Preview:");
        qd_.drawStringAt(196, 110, "Pattern Colors:");

        RGBColor patFg = customPatternPaletteColor(customPatternFgIdx_);
        RGBColor patBg = customPatternPaletteColor(customPatternBgIdx_);

        // 8x8 clickable/draggable magnified pixel grid at (14, 116) size 80x80 (10x10 cells)
        MacRect gridFrame = {115, 13, 197, 95};
        qd_.frameRect(gridFrame);
        for (int r = 0; r < 8; ++r) {
            for (int c = 0; c < 8; ++c) {
                bool bit = (customDesktopPattern_[static_cast<size_t>(r)] & (0x80u >> c)) != 0;
                MacRect cell = {static_cast<int16_t>(116 + r * 10), static_cast<int16_t>(14 + c * 10),
                                static_cast<int16_t>(126 + r * 10), static_cast<int16_t>(24 + c * 10)};
                if (qd_.colorMode()) {
                    qd_.fillRectRGB(cell, bit ? patFg : patBg);
                    qd_.setForeColor({170, 174, 188});
                    qd_.frameRect(cell);
                    qd_.setForeColor({0, 0, 0});
                } else {
                    qd_.fillRect(cell, bit ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
                    qd_.frameRect(cell);
                }
            }
        }

        // Live tiled desktop preview swatch (110..182, 116..176) + Invert / Clear mini buttons
        MacRect prevR = {116, 110, 176, 182};
        if (qd_.colorMode()) qd_.fillPatternColor(prevR, customDesktopPattern_, patFg, patBg);
        else qd_.fillRect(prevR, customDesktopPattern_);
        qd_.frameRect(prevR);
        if (useCustomDesktopPattern_) {
            qd_.frameRect({114, 108, 178, 184});
        }
        auto drawMiniBtn = [&](int x0, int y0, int x1, int y1, const char* lbl) {
            MacRect br = {static_cast<int16_t>(y0), static_cast<int16_t>(x0),
                          static_cast<int16_t>(y1), static_cast<int16_t>(x1)};
            if (qd_.colorMode()) qd_.fillRectRGB(br, {244, 244, 250});
            else qd_.fillRect(br, QuickDraw::PAT_WHITE);
            qd_.frameRect(br);
            qd_.state().txFont = FONT_GENEVA;
            qd_.drawCenteredString(br, lbl);
        };
        drawMiniBtn(110, 180, 145, 196, "Inv");
        drawMiniBtn(147, 180, 182, 196, "Clr");

        // FG & BG 8-color swatches (x = 196..312)
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(196, 128, "FG:");
        for (int i = 0; i < 8; ++i) {
            MacRect sw = {118, static_cast<int16_t>(216 + i * 12), 130, static_cast<int16_t>(227 + i * 12)};
            if (qd_.colorMode()) qd_.fillRectRGB(sw, customPatternPaletteColor(i));
            else qd_.fillRect(sw, (i == customPatternFgIdx_) ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
            qd_.frameRect(sw);
            if (i == customPatternFgIdx_) {
                qd_.frameRect({static_cast<int16_t>(sw.top - 1), static_cast<int16_t>(sw.left - 1),
                               static_cast<int16_t>(sw.bottom + 1), static_cast<int16_t>(sw.right + 1)});
            }
        }
        qd_.drawStringAt(196, 148, "BG:");
        for (int i = 0; i < 8; ++i) {
            MacRect sw = {138, static_cast<int16_t>(216 + i * 12), 150, static_cast<int16_t>(227 + i * 12)};
            if (qd_.colorMode()) qd_.fillRectRGB(sw, customPatternPaletteColor(i));
            else qd_.fillRect(sw, (i == customPatternBgIdx_) ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
            qd_.frameRect(sw);
            if (i == customPatternBgIdx_) {
                qd_.frameRect({static_cast<int16_t>(sw.top - 1), static_cast<int16_t>(sw.left - 1),
                               static_cast<int16_t>(sw.bottom + 1), static_cast<int16_t>(sw.right + 1)});
            }
        }
        qd_.state().txFont = FONT_MONACO;
        qd_.drawStringAt(196, 170, customDesktopPatternHex());
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(196, 188, useDesktopPatternPreset_ ? ("Preset: " + desktopPatternPresetName())
                                 : (useCustomDesktopPattern_ ? "Active: Custom 8x8" : ("Preset #" + std::to_string(deskPatternIdx_ + 1))));
        qd_.drawButton({44, 326, 66, static_cast<int16_t>(std::min(width - 10, 434))}, "Apple Menu...", false);
        qd_.drawButton({70, 326, 92, static_cast<int16_t>(std::min(width - 10, 434))}, "Easy Access...", false);
        qd_.drawButton({130, 326, 152, static_cast<int16_t>(std::min(width - 10, 434))}, "Patterns...", false);
        qd_.drawButton({158, 326, 180, static_cast<int16_t>(std::min(width - 10, 434))}, "Speech...", false);

        qd_.moveTo(10, 204); qd_.lineTo(static_cast<int16_t>(width - 12), 204);
        qd_.drawCheckbox(14, 212, "Color Macintosh", qd_.colorMode());
        qd_.drawCheckbox(156, 212, "HiRes 1024x684", qd_.hiResMode());
        qd_.drawCheckbox(14, 230, "Show Balloon Help", balloonHelpEnabled_);
        qd_.drawButton({226, 178, 245, 312}, "Extensions...", false);
        qd_.drawButton({226, 318, 245, static_cast<int16_t>(std::min(width - 10, 436))}, "Screen Saver...", false);

        qd_.state().txFont = FONT_GENEVA;
        char dispInfo[96];
        std::snprintf(dispInfo, sizeof(dispInfo), "%dx%d %s | 8 MB",
                      qd_.screenWidth(), qd_.screenHeight(),
                      qd_.colorMode() ? "Color" : "Mono");
        qd_.drawStringAt(14, 258, dispInfo);
        qd_.drawButton({246, 148, 263, 200}, "Color...", false);
        qd_.drawButton({246, 204, 263, 280}, "Numbers...", false);
        qd_.drawButton({246, 286, 263, 354}, "TCP/IP...", false);
        qd_.drawButton({246, 360, 263, static_cast<int16_t>(std::min(width - 10, 436))}, "Energy...", false);

        // General Controls: Menu Blinking, Insertion Point Blinking & Launcher at startup
        qd_.moveTo(10, 266); qd_.lineTo(static_cast<int16_t>(width - 12), 266);
        auto drawSeg = [&](int x0, int x1, int y0, const char* lbl, bool sel) {
            MacRect br = {static_cast<int16_t>(y0), static_cast<int16_t>(x0), static_cast<int16_t>(y0 + 16), static_cast<int16_t>(x1)};
            if (qd_.colorMode()) qd_.fillRectRGB(br, sel ? RGBColor{176, 206, 250} : RGBColor{250, 250, 254});
            else qd_.fillRect(br, sel ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
            qd_.frameRect(br);
            qd_.state().txFont = FONT_GENEVA;
            qd_.state().txMode = (!qd_.colorMode() && sel) ? srcBic : srcOr;
            qd_.drawCenteredString(br, lbl);
            qd_.state().txMode = srcOr;
        };
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(14, 285, "Menu Blinking:");
        static const char* kBlink[4] = {"Off", "1", "2", "3"};
        for (int i = 0; i < 4; ++i) drawSeg(96 + i * 26, 120 + i * 26, 274, kBlink[i], menuBlink_ == i);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(214, 285, "Insertion Point:");
        static const char* kRate[3] = {"Slow", "Med", "Fast"};
        for (int i = 0; i < 3; ++i) drawSeg(306 + i * 44, 346 + i * 44, 274, kRate[i], caretBlink_ == i);
        // Live blinking caret sample
        if (caretVisible()) {
            qd_.moveTo(static_cast<int16_t>(std::min(width - 8, 440)), 274);
            qd_.lineTo(static_cast<int16_t>(std::min(width - 8, 440)), 290);
        }
        qd_.drawCheckbox(14, 300, "Show Launcher at system startup", showLauncherAtStartup_);
        qd_.drawButton({296, 214, 314, 294}, "Sharing...", false);
        qd_.drawButton({296, 300, 314, static_cast<int16_t>(std::min(width - 10, 436))}, "Mouse & Keys...", false);
    } else if (controlPanelTab_ == 1) {
        // Tab 1: Monitors & Sound
        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawStringAt(14, 40, "Display Color & Resolution:");
        drawRadio(18, 48, "Color Macintosh (Color QuickDraw / 256c)", qd_.colorMode());
        drawRadio(18, 64, "Black & White (1-bit Monochrome)", !qd_.colorMode());

        qd_.moveTo(10, 82); qd_.lineTo(static_cast<int16_t>(width - 12), 82);
        drawRadio(18, 90, "High-Resolution Desktop (1024 x 684)", qd_.hiResMode());
        drawRadio(18, 106, "Classic Macintosh Plus (512 x 342)", !qd_.hiResMode());
        qd_.drawCheckbox(18, 126, "Force 640x480 256-Color for 68k Apps", force640x480_);

        qd_.moveTo(10, 146); qd_.lineTo(static_cast<int16_t>(width - 12), 146);
        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawStringAt(14, 165, "Alert Sound:");
        qd_.drawButton({152, 112, 172, 220}, "Test Sound", false);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(228, 165, alertSoundDisplayName(alertSound_));

        // Interactive Mac OS 7.5.5 Alert Volume (0..7) stepped slider
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(14, 191, "Alert Volume:");
        MacRect track = {184, 104, 192, 276};
        if (qd_.colorMode()) qd_.fillRectRGB(track, {222, 226, 238});
        else qd_.fillRect(track, QuickDraw::PAT_LTGRAY);
        qd_.frameRect(track);
        // Active fill bar up to current alertVolume_ (0..7)
        int knobX = 108 + (alertVolume_ * 164) / 7;
        if (alertVolume_ > 0) {
            MacRect fill = {185, 105, 191, static_cast<int16_t>(knobX)};
            if (qd_.colorMode()) qd_.fillRectRGB(fill, {68, 128, 220});
            else qd_.fillRect(fill, QuickDraw::PAT_BLACK);
        }
        for (int tick = 0; tick <= 7; ++tick) {
            int tx = 108 + (tick * 164) / 7;
            qd_.moveTo(static_cast<int16_t>(tx), 193);
            qd_.lineTo(static_cast<int16_t>(tx), 196);
        }
        // Slider thumb knob
        MacRect knob = {180, static_cast<int16_t>(knobX - 5), 196, static_cast<int16_t>(knobX + 5)};
        if (qd_.colorMode()) qd_.fillRectRGB(knob, {244, 246, 252});
        else qd_.fillRect(knob, QuickDraw::PAT_WHITE);
        qd_.frameRect(knob);
        char vbuf[16];
        std::snprintf(vbuf, sizeof(vbuf), "%d/7", alertVolume_);
        qd_.drawStringAt(284, 191, vbuf);

        // 6 Classic System 7.5.5 Alert Sound buttons
        struct SoundBtn { const char* id; const char* label; int x0, y0, x1, y1; };
        static const SoundBtn kSounds[6] = {
            {"simple_beep", "Simple Beep", 14,  204, 108, 222},
            {"sosumi",      "Sosumi",      114, 204, 208, 222},
            {"quack",       "Quack",       214, 204, 308, 222},
            {"wild_eep",    "Wild Eep",    14,  226, 108, 244},
            {"droplet",     "Droplet",     114, 226, 208, 244},
            {"indigo",      "Indigo",      214, 226, 308, 244},
        };
        for (const auto& sb : kSounds) {
            MacRect br = {static_cast<int16_t>(sb.y0), static_cast<int16_t>(sb.x0),
                          static_cast<int16_t>(sb.y1), static_cast<int16_t>(sb.x1)};
            bool sel = (alertSound_ == sb.id);
            if (qd_.colorMode()) {
                qd_.fillRectRGB(br, sel ? RGBColor{176, 210, 255} : RGBColor{244, 244, 248});
            } else {
                qd_.fillRect(br, sel ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
            }
            qd_.frameRect(br);
            qd_.state().txFont = FONT_GENEVA;
            qd_.state().txMode = (!qd_.colorMode() && sel) ? srcBic : srcOr;
            qd_.drawCenteredString(br, sb.label);
            qd_.state().txMode = srcOr;
        }
        qd_.drawButton({226, 318, 244, static_cast<int16_t>(std::min(width - 10, 436))}, "Color...", false);
    } else if (controlPanelTab_ == 2) {
        // Tab 2: Memory & Processor (Turbo vs 16 MHz + Auto / PowerPC / 68k)
        MemoryReport rep = computeMemoryReport();
        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawStringAt(14, 40, "Memory & Processor:");
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(14, 54, "Built-in RAM: " + formatWithCommas(rep.builtInK) + " K   |   Unused: " + formatWithCommas(rep.largestUnusedK) + " K");

        qd_.moveTo(10, 62); qd_.lineTo(static_cast<int16_t>(width - 12), 62);
        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawStringAt(14, 78, "68000 / 68020 CPU Speed:");
        drawRadio(18, 86, "Turbo Speed (Uncapped Host Performance)", turboSpeed());
        drawRadio(18, 102, "Classic 16 MHz (Vintage Authentic Timing)", !turboSpeed());

        qd_.moveTo(10, 120); qd_.lineTo(static_cast<int16_t>(width - 12), 120);
        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawStringAt(14, 136, "Fat Binary CPU Architecture:");
        drawRadio(18, 144, "Auto (Prefer PowerPC G3, fallback 68k)", archPref_ == ArchPref::Auto);
        drawRadio(18, 160, "PowerPC Only (PEF / CFM)", archPref_ == ArchPref::PPC);
        drawRadio(18, 176, "Motorola 68000 / 68020 Only", archPref_ == ArchPref::M68k);
    } else if (controlPanelTab_ == 3) {
        // Tab 3: Mac OS 7.5.5 Views Control Panel
        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawStringAt(14, 40, "List Views:");
        qd_.drawCheckbox(18,  48, "Show size",             viewShowSize_);
        qd_.drawCheckbox(18,  66, "Show kind",             viewShowKind_);
        qd_.drawCheckbox(18,  84, "Show label",            viewShowLabel_);
        qd_.drawCheckbox(18, 102, "Show date",             viewShowDate_);
        qd_.drawCheckbox(172, 48, "Calculate folder sizes", viewCalcFolderSizes_);

        qd_.moveTo(10, 124); qd_.lineTo(static_cast<int16_t>(width - 12), 124);
        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawStringAt(14, 140, "Icon Views:");
        qd_.drawCheckbox(18, 150, "Always snap to grid", viewSnapToGrid_);
        qd_.drawCheckbox(172, 150, "Warn before emptying Trash", confirmEmptyTrash_);
        drawRadio(18, 174, "Large Icons (32x32 Classic Finder)", !viewSmallIcons_);
        drawRadio(18, 192, "Small Icons (16x16 Compact Grid)",   viewSmallIcons_);

        qd_.moveTo(10, 214); qd_.lineTo(static_cast<int16_t>(width - 12), 214);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(14, 232, "Changes apply live to open Finder windows.");
        qd_.drawStringAt(14, 248, "Persisted under [views] in classicmac.ini.");
        qd_.drawButton({232, 344, 252, static_cast<int16_t>(std::min(width - 10, 436))}, "Labels...", false);
    } else {
        // Tab 4: Mac OS 7.5.5 Date & Time Control Panel
        MacRect clkBox = {32, 14, 78, static_cast<int16_t>(width - 16)};
        if (qd_.colorMode()) qd_.fillRectRGB(clkBox, {238, 242, 252});
        else qd_.fillRect(clkBox, QuickDraw::PAT_WHITE);
        qd_.frameRect(clkBox);
        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawStringAt(24, 52, "Menu Bar Clock: " + formatMenuBarClock());
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(24, 68, menuBarShowDate_
            ? "Display Mode: Date (click Menu Bar Clock to show Time)"
            : "Display Mode: Time (click Menu Bar Clock to show Date)");

        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawStringAt(14, 96, "Menu Bar Clock Options:");
        qd_.drawCheckbox(18, 104, "24-hour clock (14:30 vs 2:30 PM)", dt24Hour_);
        qd_.drawCheckbox(18, 124, "Show seconds",                     dtShowSeconds_);
        qd_.drawCheckbox(18, 144, "Show day of week",                 dtShowDayOfWeek_);
        qd_.drawCheckbox(18, 164, "Flash time separators",            dtFlashSeparators_);

        qd_.drawButton({190, 18, 212, 224}, "Toggle Time / Date Display", false);

        qd_.moveTo(10, 224); qd_.lineTo(static_cast<int16_t>(width - 12), 224);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(14, 242, "Persisted under [datetime] in classicmac.ini.");
    }
}

MemoryReport MacDesktop::computeMemoryReport() const {
    MemoryReport rep;
    rep.builtInK = RAM_SIZE / 1024u; // 8,192 K
    rep.totalK = RAM_SIZE / 1024u;

    uint32_t heapUsedK = mem_.usedMem() / 1024u;
    uint32_t volK = static_cast<uint32_t>(mountedVolumes_.size()) * 64u;
    uint32_t sysAllocK = 1280u + volK;
    uint32_t sysUsedK = std::clamp<uint32_t>(768u + heapUsedK + static_cast<uint32_t>(mountedVolumes_.size()) * 44u,
                                             512u, sysAllocK - 48u);
    rep.entries.push_back({"System Software", sysAllocK, sysUsedK, true});

    uint32_t finderUsedK = std::clamp<uint32_t>(264u + static_cast<uint32_t>(windows_.size()) * 28u, 256u, 480u);
    rep.entries.push_back({"Finder", 512u, finderUsedK, false});

    auto addUniqueApp = [&](const std::string& name, uint32_t allocK, uint32_t usedK) {
        for (const auto& e : rep.entries) {
            if (e.name == name) return;
        }
        rep.entries.push_back({name, allocK, std::min(usedK, allocK), false});
    };

    auto metaPrefK = [&](const std::string& hdName, uint32_t fallbackK) -> uint32_t {
        std::string key = "HD:" + hdName;
        auto it = itemMeta_.find(key);
        if (it != itemMeta_.end() && it->second.prefMemK >= 128u) return it->second.prefMemK;
        return fallbackK;
    };

    for (const auto& w : windows_) {
        switch (w.kind) {
            case DeskWinKind::WebBrowser:
                addUniqueApp("MacWeb 7.5", metaPrefK("MacWeb 7.5 (OS)", 1536u),
                             1120u + std::min<uint32_t>(320u, static_cast<uint32_t>(tb_.webEngine().loadedImageCount()) * 24u));
                break;
            case DeskWinKind::MacPaint:
                addUniqueApp("MacPaint", metaPrefK("MacPaint", 512u), 340u);
                break;
            case DeskWinKind::TeachText:
                addUniqueApp("SimpleText", metaPrefK("SimpleText", 384u), 224u + static_cast<uint32_t>(textDoc_.size() / 1024u));
                break;
            case DeskWinKind::Stickies:
                addUniqueApp("Stickies", 256u, 148u);
                break;
            case DeskWinKind::FindFile:
                addUniqueApp("Find File", 320u, 192u);
                break;
            case DeskWinKind::ControlPanel:
            case DeskWinKind::ColorCP:
            case DeskWinKind::DesktopPatterns:
            case DeskWinKind::SpeechCP:
            case DeskWinKind::AppleMenuOpt:
            case DeskWinKind::EasyAccessCP:
            case DeskWinKind::NumbersCP:
            case DeskWinKind::EnergySaver:
            case DeskWinKind::SharingSetup:
            case DeskWinKind::TcpIp:
            case DeskWinKind::LabelsCP:
                addUniqueApp("Control Panels", 256u, 144u);
                break;
            case DeskWinKind::Calculator:
            case DeskWinKind::NotePad:
            case DeskWinKind::Puzzle:
                addUniqueApp("Desk Accessories", 256u, 160u);
                break;
            default:
                break;
        }
    }

    if (ppcTb_.isAppRunning()) {
        uint32_t appAlloc = 2048u;
        uint32_t appUsed = std::clamp<uint32_t>(512u + heapUsedK, 512u, appAlloc - 64u);
        addUniqueApp(ppcTb_.currentAppName() + " (PPC)", appAlloc, appUsed);
    } else if (tb_.isAppRunning()) {
        uint32_t appAlloc = 1536u;
        uint32_t appUsed = std::clamp<uint32_t>(384u + heapUsedK, 384u, appAlloc - 64u);
        addUniqueApp(tb_.currentAppName() + " (68k)", appAlloc, appUsed);
    }

    uint32_t sumAlloc = 0;
    for (const auto& e : rep.entries) sumAlloc += e.allocK;
    rep.largestUnusedK = (sumAlloc < rep.totalK) ? (rep.totalK - sumAlloc) : 0u;
    return rep;
}

void MacDesktop::renderAboutMac(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    MemoryReport rep = computeMemoryReport();

    qd_.penNormal();
    qd_.drawMacOSLogo32(16, 12);
    qd_.state().txFont = FONT_CHICAGO;
    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(60, 24, "Mac OS 7.5.5");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(60, 38, "System Software 7.5.5  (ROM-Free 68k + PowerPC HLE)");

    // Authentic System 7.5.5 memory summary block (Built-in / Total / Largest Unused Block)
    qd_.drawStringAt(16, 58, "Built-in Memory:");
    qd_.drawStringAt(154, 58, formatWithCommas(rep.builtInK) + " K");
    qd_.drawStringAt(16, 71, "Total Memory:");
    qd_.drawStringAt(154, 71, formatWithCommas(rep.totalK) + " K");
    qd_.drawStringAt(16, 84, "Largest Unused Block:");
    qd_.drawStringAt(154, 84, formatWithCommas(rep.largestUnusedK) + " K");

    qd_.moveTo(10, 92); qd_.lineTo(static_cast<int16_t>(width - 12), 92);

    // Classic System 7.5.5 memory bar box
    MacRect listBox = {98, 12, static_cast<int16_t>(height - 38), static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(listBox, {250, 250, 255});
    else qd_.fillRect(listBox, QuickDraw::PAT_WHITE);
    qd_.frameRect(listBox);

    int barMaxX = listBox.right - 10;
    int barX = 186;
    int maxBarW = std::max(40, barMaxX - barX);
    int rowY = listBox.top + 8;
    for (const auto& e : rep.entries) {
        if (rowY + 14 > listBox.bottom - 4) break;
        std::string nm = e.name;
        if (nm.size() > 18) nm = nm.substr(0, 17) + ".";
        qd_.drawStringAt(static_cast<int16_t>(listBox.left + 8), static_cast<int16_t>(rowY + 9), nm);
        std::string szStr = formatWithCommas(e.allocK) + " K";
        int sw = BitmapFonts::stringWidth(FONT_GENEVA, szStr);
        qd_.drawStringAt(static_cast<int16_t>(barX - sw - 8), static_cast<int16_t>(rowY + 9), szStr);

        // Bar width proportional to total 8,192 K RAM!
        int allocW = std::clamp<int>(static_cast<int>((static_cast<uint64_t>(e.allocK) * maxBarW) / std::max<uint32_t>(1, rep.totalK)), 10, maxBarW);
        int usedW  = std::clamp<int>(static_cast<int>((static_cast<uint64_t>(e.usedK) * allocW) / std::max<uint32_t>(1, e.allocK)), 4, allocW);

        MacRect outerBar = {static_cast<int16_t>(rowY), static_cast<int16_t>(barX),
                            static_cast<int16_t>(rowY + 11), static_cast<int16_t>(barX + allocW)};
        MacRect usedBar  = {static_cast<int16_t>(rowY + 1), static_cast<int16_t>(barX + 1),
                            static_cast<int16_t>(rowY + 10), static_cast<int16_t>(barX + usedW)};
        if (qd_.colorMode()) {
            RGBColor sysFill = e.isSystem ? RGBColor{44, 92, 192} : RGBColor{52, 150, 108};
            RGBColor sysBg = e.isSystem ? RGBColor{164, 194, 240} : RGBColor{194, 226, 212};
            qd_.fillRectRGB(outerBar, sysBg);
            qd_.fillRectRGB(usedBar, sysFill);
        } else {
            qd_.fillRect(outerBar, QuickDraw::PAT_LTGRAY);
            qd_.fillRect(usedBar, QuickDraw::PAT_BLACK);
        }
        qd_.frameRect(outerBar);
        rowY += 18;
    }

    // Subtle legend footer inside the partition box
    if (listBox.bottom - listBox.top >= 110) {
        int ly = listBox.bottom - 14;
        qd_.state().txFont = FONT_GENEVA;
        if (qd_.colorMode()) {
            qd_.fillRectRGB({static_cast<int16_t>(ly - 7), static_cast<int16_t>(listBox.left + 10),
                             static_cast<int16_t>(ly + 1), static_cast<int16_t>(listBox.left + 20)}, {44, 92, 192});
            qd_.frameRect({static_cast<int16_t>(ly - 7), static_cast<int16_t>(listBox.left + 10),
                           static_cast<int16_t>(ly + 1), static_cast<int16_t>(listBox.left + 20)});
            qd_.drawStringAt(static_cast<int16_t>(listBox.left + 24), static_cast<int16_t>(ly), "In Use");
            qd_.fillRectRGB({static_cast<int16_t>(ly - 7), static_cast<int16_t>(listBox.left + 72),
                             static_cast<int16_t>(ly + 1), static_cast<int16_t>(listBox.left + 82)}, {194, 226, 212});
            qd_.frameRect({static_cast<int16_t>(ly - 7), static_cast<int16_t>(listBox.left + 72),
                           static_cast<int16_t>(ly + 1), static_cast<int16_t>(listBox.left + 82)});
            qd_.drawStringAt(static_cast<int16_t>(listBox.left + 86), static_cast<int16_t>(ly), "Allocated Partition");
        }
    }

    int16_t okL = static_cast<int16_t>((width - 78) / 2);
    int16_t okT = static_cast<int16_t>(height - 29);
    qd_.drawButton({okT, okL, static_cast<int16_t>(okT + 20), static_cast<int16_t>(okL + 78)}, "OK", true);
}

void MacDesktop::renderGetInfo(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    const auto& t = getInfoTarget_;
    uint8_t lbl = itemLabel(t.metaKey);
    bool locked = itemLocked(t.metaKey);

    // Top header: 32x32 icon + bold Chicago item name
    if (t.isDesktopIcon) {
        const char* const* art = (t.desktopIconKind == 0) ? colorArtHardDisk()
                               : (t.desktopIconKind == 1 ? (trashItems_.empty() ? colorArtTrash() : colorArtTrashFull())
                                                         : (t.desktopIconKind == 3 ? colorArtTextClipping() : colorArtFloppy()));
        const Icon32& bmp = (t.desktopIconKind == 0) ? iconHardDisk()
                          : (t.desktopIconKind == 1 ? (trashItems_.empty() ? iconTrash() : iconTrashFull())
                                                    : (t.desktopIconKind == 3 ? iconTextClipping() : iconFloppy()));
        drawTintedColorIcon32(qd_, art, bmp, 16, 10, false, lbl);
    } else {
        const char* const* art = t.isFolder ? colorArtFolder()
                               : (t.iconType == 1) ? colorArtPaintApp()
                               : (t.iconType == 2) ? colorArtDocument()
                               : (t.iconType == 3) ? colorArt68kChip()
                               : colorArtAppDiamond();
        const Icon32& bmp = t.isFolder ? iconFolder()
                          : (t.iconType == 1) ? iconPaintApp()
                          : (t.iconType == 2) ? iconDocument()
                          : (t.iconType == 3) ? icon68kChip()
                          : iconAppDiamond();
        drawTintedColorIcon32(qd_, art, bmp, 16, 10, false, lbl);
    }

    qd_.state().txFont = FONT_CHICAGO;
    qd_.state().txMode = srcOr;
    qd_.drawStringAt(58, 28, t.name.empty() ? "Untitled" : t.name);

    qd_.moveTo(10, 48); qd_.lineTo(static_cast<int16_t>(width - 12), 48);

    // Metadata rows
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(16, 64, "Kind:");
    qd_.drawStringAt(84, 64, t.kind);

    uint32_t totalB = t.dataBytes + t.rsrcBytes;
    std::string sizeDesc = t.isFolder ? "Folder"
        : (formatSizeK(totalB, false) + " (" + formatWithCommas(totalB) + " bytes)");
    qd_.drawStringAt(16, 78, "Size:");
    qd_.drawStringAt(84, 78, sizeDesc);

    qd_.drawStringAt(16, 92, "Where:");
    qd_.drawStringAt(84, 92, t.where);

    std::string typeStr = t.fileType ? fourCCToString(t.fileType) : "----";
    std::string creatStr = t.creator ? fourCCToString(t.creator) : "----";
    qd_.drawStringAt(16, 106, "Type/Creat:");
    qd_.drawStringAt(84, 106, "'" + typeStr + "' / '" + creatStr + "'");

    // Label row + clickable swatch cycle
    qd_.drawStringAt(16, 120, "Label:");
    if (lbl >= 1 && lbl <= 7 && qd_.colorMode()) {
        MacRect sw = {112, 84, 122, 96};
        qd_.fillRectRGB(sw, labelColor(lbl));
        qd_.frameRect(sw);
        qd_.drawStringAt(102, 120, labelName(lbl));
    } else {
        qd_.drawStringAt(84, 120, labelName(lbl));
    }

    qd_.moveTo(10, 129); qd_.lineTo(static_cast<int16_t>(width - 12), 129);

    // Classic Comments box
    qd_.drawStringAt(16, 143, "Comments:");
    MacRect commBox = {147, 16, 179, static_cast<int16_t>(width - 16)};
    qd_.fillRect(commBox, QuickDraw::PAT_WHITE);
    qd_.frameRect(commBox);
    char forkNote[96];
    std::snprintf(forkNote, sizeof(forkNote), "Data: %s B  |  Rsrc: %s B",
                  formatWithCommas(t.dataBytes).c_str(), formatWithCommas(t.rsrcBytes).c_str());
    qd_.drawStringAt(22, 164, forkNote);

    // Memory Requirements box for 'APPL' items (editable Minimum & Preferred KB!)
    if (t.isApp) {
        uint32_t minK = getInfoMinMemK();
        uint32_t prefK = getInfoPrefMemK();
        MacRect memBox = {184, 16, 234, static_cast<int16_t>(width - 16)};
        if (qd_.colorMode()) qd_.fillRectRGB(memBox, {242, 244, 252});
        else qd_.fillRect(memBox, QuickDraw::PAT_WHITE);
        qd_.frameRect(memBox);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(22, 198, "Memory Requirements:");
        qd_.drawStringAt(148, 198, "Suggested: 1,024 K");
        qd_.drawStringAt(22, 220, "Min (K):");
        qd_.drawStringAt(156, 220, "Pref (K):");

        auto drawMemField = [&](int idx, int x0, int x1, uint32_t val) {
            MacRect fr = {208, static_cast<int16_t>(x0), 226, static_cast<int16_t>(x1)};
            qd_.fillRect(fr, QuickDraw::PAT_WHITE);
            qd_.frameRect(fr);
            bool foc = (getInfoFocusField_ == idx);
            if (foc && qd_.colorMode()) {
                qd_.setForeColor({44, 92, 196});
                qd_.frameRect({207, static_cast<int16_t>(x0 - 1), 227, static_cast<int16_t>(x1 + 1)});
                qd_.setForeColor({0, 0, 0});
            }
            std::string shown = foc ? (getInfoMemBuf_ + (caretVisible() ? "|" : "")) : std::to_string(val);
            qd_.drawStringAt(static_cast<int16_t>(x0 + 5), 220, shown);
        };
        drawMemField(0, 74, 146, minK);
        drawMemField(1, 208, static_cast<int16_t>(std::min(width - 24, 282)), prefK);
    }

    // Authentic clickable Locked checkbox at bottom-left
    int16_t lockY = static_cast<int16_t>(height - 22);
    qd_.drawCheckbox(16, lockY, "Locked", locked);
}

void MacDesktop::renderFindFile(const DeskWindow& w, bool active) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    // Header band (Mac OS 7.5.5 Find File platinum look)
    MacRect topBand = {0, 0, 56, static_cast<int16_t>(width)};
    if (qd_.colorMode()) qd_.fillRectRGB(topBand, {232, 234, 244});
    else qd_.fillRect(topBand, QuickDraw::PAT_LTGRAY);
    qd_.moveTo(0, 56); qd_.lineTo(static_cast<int16_t>(width), 56);

    qd_.state().txFont = FONT_GENEVA;
    qd_.state().txMode = srcOr;
    qd_.drawStringAt(12, 16, "Find items on all mounted disks whose name contains:");

    // Editable query input box
    MacRect qBox = {24, 12, 44, static_cast<int16_t>(width - 82)};
    qd_.fillRect(qBox, QuickDraw::PAT_WHITE);
    qd_.frameRect(qBox);
    if (qd_.colorMode()) {
        qd_.setForeColor({44, 92, 196});
        qd_.frameRect({23, 11, 45, static_cast<int16_t>(width - 81)});
        qd_.setForeColor({0, 0, 0});
    }
    std::string shownQ = findQuery_;
    size_t cur = std::min(findQueryCursor_, shownQ.size());
    if (active && caretVisible()) {
        shownQ.insert(cur, 1, '|');
    }
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(18, 38, shownQ);

    // Default Find button
    qd_.drawButton({24, static_cast<int16_t>(width - 74), 44, static_cast<int16_t>(width - 12)}, "Find", true);

    // Results summary line
    qd_.state().txFont = FONT_GENEVA;
    char summary[96];
    if (!findExecuted_) {
        std::snprintf(summary, sizeof(summary), "Type a name and press Return or click Find.");
    } else {
        std::snprintf(summary, sizeof(summary), "Items Found: %zu", findResults_.size());
    }
    qd_.drawStringAt(12, 70, summary);

    // Results list box
    MacRect resBox = {76, 12, static_cast<int16_t>(height - 32), static_cast<int16_t>(width - 12)};
    qd_.fillRect(resBox, QuickDraw::PAT_WHITE);
    qd_.frameRect(resBox);

    MacRect savedClip = qd_.state().clipRect;
    MacRect rClip = {
        static_cast<int16_t>(std::max<int>(savedClip.top, w.rect.top + resBox.top + 1)),
        static_cast<int16_t>(std::max<int>(savedClip.left, w.rect.left + resBox.left + 1)),
        static_cast<int16_t>(std::min<int>(savedClip.bottom, w.rect.top + resBox.bottom - 1)),
        static_cast<int16_t>(std::min<int>(savedClip.right, w.rect.left + resBox.right - 1))
    };
    qd_.setClipRect(rClip);

    for (size_t i = 0; i < findResults_.size(); ++i) {
        int ry = resBox.top + 2 + static_cast<int>(i) * 16 - findScrollY_;
        if (ry + 16 < resBox.top || ry > resBox.bottom) continue;
        const auto& fr = findResults_[i];
        bool sel = (static_cast<int>(i) == findSelectedResult_);
        MacRect rowR = {static_cast<int16_t>(ry), static_cast<int16_t>(resBox.left + 1),
                        static_cast<int16_t>(ry + 15), static_cast<int16_t>(resBox.right - 1)};
        if (sel) {
            if (qd_.colorMode()) qd_.fillRectRGB(rowR, {42, 86, 178});
            else qd_.fillRect(rowR, QuickDraw::PAT_BLACK);
            qd_.state().txMode = srcBic;
        }
        qd_.drawStringAt(static_cast<int16_t>(resBox.left + 8), static_cast<int16_t>(ry + 11), fr.name);
        qd_.drawStringAt(static_cast<int16_t>(resBox.left + 150), static_cast<int16_t>(ry + 11), fr.where);
        qd_.drawStringAt(static_cast<int16_t>(resBox.left + 258), static_cast<int16_t>(ry + 11), fr.kind);
        qd_.state().txMode = srcOr;
    }
    qd_.setClipRect(savedClip);

    // Bottom action buttons: Open & Get Info
    int16_t btnY = static_cast<int16_t>(height - 26);
    qd_.drawButton({btnY, 12, static_cast<int16_t>(btnY + 20), 86}, "Open", false);
    qd_.drawButton({btnY, 94, static_cast<int16_t>(btnY + 20), 178}, "Get Info", false);
}

void MacDesktop::renderEmptyTrashConfirm(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.drawColorIcon32(colorArtTrashFull(), 16, 16, false);
    else qd_.drawIcon32(iconTrashFull().img, iconTrashFull().mask, 16, 16, false);

    uint64_t totalB = 0;
    for (const auto& it : trashItems_) totalB += it.sizeBytes;
    char line1[128];
    std::snprintf(line1, sizeof(line1), "The Trash contains %zu item%s (%s K).",
                  trashItems_.size(), trashItems_.size() == 1 ? "" : "s",
                  formatWithCommas(std::max<uint64_t>(1, (totalB + 1023u) / 1024u)).c_str());

    qd_.state().txFont = FONT_CHICAGO;
    qd_.state().txMode = srcOr;
    qd_.drawStringAt(60, 28, "Empty Trash");
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(60, 46, line1);
    qd_.drawStringAt(60, 60, "Are you sure you want to permanently");
    qd_.drawStringAt(60, 73, "remove the items in the Trash?");

    int16_t btnY = static_cast<int16_t>(height - 28);
    qd_.drawButton({btnY, static_cast<int16_t>(width - 170), static_cast<int16_t>(btnY + 20), static_cast<int16_t>(width - 96)}, "Cancel", false);
    qd_.drawButton({btnY, static_cast<int16_t>(width - 86), static_cast<int16_t>(btnY + 20), static_cast<int16_t>(width - 14)}, "OK", true);
}

void MacDesktop::renderKeyCaps(const DeskWindow& w, bool active) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();
    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {224, 226, 238});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_LTGRAY);

    // Text preview box at top
    MacRect pv = {6, 8, 26, static_cast<int16_t>(width - 134)};
    qd_.fillRect(pv, QuickDraw::PAT_WHITE);
    qd_.frameRect(pv);
    qd_.state().txFont = keyCapsFont_;
    qd_.state().txMode = srcOr;
    std::string shown = keyCapsText_;
    if (active && caretVisible()) shown.push_back('|');
    if (shown.size() > 30) shown = shown.substr(shown.size() - 30);
    qd_.drawStringAt(12, 20, shown);

    // Compact font toggle pills (Chi / Gen / Mon)
    const char* fShort[3] = {"Chi", "Gen", "Mon"};
    const int16_t fIds[3] = {FONT_CHICAGO, FONT_GENEVA, FONT_MONACO};
    for (int i = 0; i < 3; ++i) {
        MacRect fb = {6, static_cast<int16_t>(width - 126 + i * 40), 26, static_cast<int16_t>(width - 90 + i * 40)};
        bool sel = (keyCapsFont_ == fIds[i]);
        qd_.fillRect(fb, sel ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        qd_.frameRect(fb);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = sel ? srcBic : srcOr;
        qd_.drawCenteredString(fb, fShort[i]);
        qd_.state().txMode = srcOr;
    }

    // Classic 5-row Macintosh ADB keyboard layout (live Shift / Option / Shift+Option MacRoman labels)
    static const int kRowLen[4] = {13, 13, 11, 10};
    static const int kRowStartX[4] = {8, 18, 28, 42};
    const int keyW = 24, keyH = 22, gap = 2;

    for (int r = 0; r < 4; ++r) {
        int len = kRowLen[r];
        int y = 34 + r * (keyH + 3);
        for (int c = 0; c < len; ++c) {
            int x = kRowStartX[r] + c * (keyW + gap);
            uint8_t chByte = keyCapsCharAt(r, c);
            bool lit = (keyCapsHighlightChar_ != 0 &&
                        std::tolower(static_cast<unsigned char>(keyCapsHighlightChar_)) ==
                        std::tolower(static_cast<unsigned char>(chByte)));
            MacRect kr = {static_cast<int16_t>(y), static_cast<int16_t>(x),
                          static_cast<int16_t>(y + keyH), static_cast<int16_t>(x + keyW)};
            if (lit) {
                if (qd_.colorMode()) qd_.fillRectRGB(kr, {51, 102, 204});
                else qd_.fillRect(kr, QuickDraw::PAT_BLACK);
                qd_.state().txMode = srcBic;
            } else {
                qd_.fillRect(kr, QuickDraw::PAT_WHITE);
                qd_.state().txMode = srcOr;
            }
            qd_.frameRect(kr);
            qd_.state().txFont = keyCapsFont_;
            qd_.drawCenteredString(kr, std::string(1, static_cast<char>(chByte)));
            qd_.state().txMode = srcOr;
        }
    }

    // Bottom modifier + Spacebar row (y = 136)
    int by = 136;
    auto drawModKey = [&](int x0, int x1, const std::string& lbl, bool lit) {
        MacRect kr = {static_cast<int16_t>(by), static_cast<int16_t>(x0),
                      static_cast<int16_t>(by + 24), static_cast<int16_t>(x1)};
        if (lit) {
            if (qd_.colorMode()) qd_.fillRectRGB(kr, {51, 102, 204});
            else qd_.fillRect(kr, QuickDraw::PAT_BLACK);
            qd_.state().txMode = srcBic;
        } else {
            qd_.fillRect(kr, QuickDraw::PAT_WHITE);
            qd_.state().txMode = srcOr;
        }
        qd_.frameRect(kr);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawCenteredString(kr, lbl);
        qd_.state().txMode = srcOr;
    };
    drawModKey(8, 58, "Shift", keyCapsShift_);
    drawModKey(61, 107, "Option", keyCapsOption_);
    drawModKey(110, 260, "Space", keyCapsHighlightChar_ == ' ');
    drawModKey(264, 308, "Del", false);
    drawModKey(312, 352, "Clr", false);
}

void MacDesktop::renderAlarmClock(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();
    qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    std::time_t now = std::time(nullptr);
    std::tm* lt = std::localtime(&now);
    char timeBuf[32] = "12:00:00 PM";
    char dateBuf[32] = "01/01/96";
    if (lt) {
        int hr = lt->tm_hour % 12;
        if (hr == 0) hr = 12;
        std::snprintf(timeBuf, sizeof(timeBuf), "%d:%02d:%02d %s", hr, lt->tm_min, lt->tm_sec,
                      lt->tm_hour >= 12 ? "PM" : "AM");
        std::snprintf(dateBuf, sizeof(dateBuf), "%02d/%02d/%02d",
                      lt->tm_mon + 1, lt->tm_mday, lt->tm_year % 100);
    }

    // Top live digital clock bar (32px)
    if (alarmRinging_ && ((frameCount_ / 15) & 1) == 0) {
        if (qd_.colorMode()) qd_.fillRectRGB({1, 1, 30, static_cast<int16_t>(width - 26)}, {255, 224, 180});
        else qd_.fillRect({1, 1, 30, static_cast<int16_t>(width - 26)}, QuickDraw::PAT_LTGRAY);
    }
    qd_.state().txFont = FONT_CHICAGO;
    qd_.state().txMode = srcOr;
    qd_.drawStringAt(10, 20, timeBuf);

    // Classic right-side expand/collapse lever button
    MacRect lever = {4, static_cast<int16_t>(width - 24), 26, static_cast<int16_t>(width - 4)};
    if (qd_.colorMode()) qd_.fillRectRGB(lever, {226, 228, 240});
    else qd_.fillRect(lever, QuickDraw::PAT_WHITE);
    qd_.frameRect(lever);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawCenteredString(lever, alarmExpanded_ ? "^" : "v");

    if (alarmExpanded_ && height >= 80) {
        qd_.moveTo(0, 32); qd_.lineTo(static_cast<int16_t>(width), 32);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(8, 46, std::string("Date: ") + dateBuf);

        char almBuf[32];
        int ahr = alarmHour_ % 12;
        if (ahr == 0) ahr = 12;
        std::snprintf(almBuf, sizeof(almBuf), "Alarm: %d:%02d %s", ahr, alarmMinute_,
                      alarmHour_ >= 12 ? "PM" : "AM");
        qd_.drawStringAt(8, 60, almBuf);

        // Mini hour/min adjust + On/Off toggle buttons
        auto drawMini = [&](int x0, int x1, const std::string& lbl, bool lit = false) {
            MacRect br = {66, static_cast<int16_t>(x0), 82, static_cast<int16_t>(x1)};
            if (lit) {
                if (qd_.colorMode()) qd_.fillRectRGB(br, {188, 214, 248});
                else qd_.fillRect(br, QuickDraw::PAT_BLACK);
                qd_.state().txMode = qd_.colorMode() ? srcOr : srcBic;
            } else {
                qd_.fillRect(br, QuickDraw::PAT_WHITE);
                qd_.state().txMode = srcOr;
            }
            qd_.frameRect(br);
            qd_.drawCenteredString(br, lbl);
            qd_.state().txMode = srcOr;
        };
        drawMini(6,  34, "+Hr");
        drawMini(38, 66, "+Min");
        drawMini(70, 112, alarmEnabled_ ? "On" : "Off", alarmEnabled_);
        drawMini(116, 152, "Bell", alarmRinging_);
    }
}

void MacDesktop::renderScrapbook(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {234, 236, 244});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Main clipping viewport frame
    MacRect viewR = {8, 10, static_cast<int16_t>(height - 46), static_cast<int16_t>(width - 10)};
    qd_.fillRect(viewR, QuickDraw::PAT_WHITE);
    qd_.frameRect(viewR);

    MacRect savedClip = qd_.state().clipRect;
    MacRect innerClip = {static_cast<int16_t>(w.rect.top + viewR.top + 2),
                         static_cast<int16_t>(w.rect.left + viewR.left + 2),
                         static_cast<int16_t>(w.rect.top + viewR.bottom - 2),
                         static_cast<int16_t>(w.rect.left + viewR.right - 2)};
    qd_.setClipRect(innerClip);

    if (scrapbookItems_.empty()) {
        qd_.state().txFont = FONT_CHICAGO;
        qd_.state().txMode = srcOr;
        qd_.drawCenteredString(viewR, "(Empty Scrapbook - Paste with Cmd+V)");
    } else {
        scrapbookIndex_ = std::clamp(scrapbookIndex_, 0, static_cast<int>(scrapbookItems_.size()) - 1);
        const auto& item = scrapbookItems_[static_cast<size_t>(scrapbookIndex_)];
        if (item.typeTag == "PICT" && item.pictKind == 1) {
            // Classic Mac OS 7.5.5 Pattern & Graphic Art PICT clipping!
            MacRect mat = {static_cast<int16_t>(viewR.top + 6), static_cast<int16_t>(viewR.left + 6),
                           static_cast<int16_t>(viewR.bottom - 6), static_cast<int16_t>(viewR.right - 6)};
            if (qd_.colorMode()) qd_.fillRectRGB(mat, {244, 247, 254});
            qd_.frameRect(mat);

            // Title banner
            qd_.state().txFont = FONT_CHICAGO;
            qd_.state().txMode = srcOr;
            qd_.drawCenteredString({static_cast<int16_t>(mat.top + 6), mat.left,
                                    static_cast<int16_t>(mat.top + 24), mat.right},
                                   "Mac OS 7.5.5 QuickDraw Gallery");

            // Rainbow Apple emblem + mini icons
            if (qd_.colorMode()) {
                qd_.drawRainbowApple((mat.left + mat.right) / 2 - 6, mat.top + 28);
            }
            drawTintedColorIcon32(qd_, colorArtHardDisk(), iconHardDisk(), mat.left + 26, mat.top + 26, false, 0);
            drawTintedColorIcon32(qd_, colorArtPaintApp(), iconPaintApp(), mat.right - 58, mat.top + 26, false, 0);

            // 8 classic System 7.5.5 Desktop Pattern swatches
            for (int i = 0; i < 8; ++i) {
                int sx = mat.left + 16 + i * 35;
                int sy = mat.top + 72;
                MacRect sw = {static_cast<int16_t>(sy), static_cast<int16_t>(sx),
                              static_cast<int16_t>(sy + 26), static_cast<int16_t>(sx + 28)};
                if (qd_.colorMode()) {
                    RGBColor fg, bg;
                    desktopPatternColors(i, fg, bg);
                    qd_.fillPatternColor(sw, QuickDraw::pattern(i), fg, bg);
                } else {
                    qd_.fillRect(sw, QuickDraw::pattern(i));
                }
                qd_.frameRect(sw);
            }

            // Geometric color primitives strip
            MacRect ovalR = {static_cast<int16_t>(mat.top + 108), static_cast<int16_t>(mat.left + 22),
                             static_cast<int16_t>(mat.top + 144), static_cast<int16_t>(mat.left + 84)};
            if (qd_.colorMode()) qd_.fillOval(ovalR, QuickDraw::PAT_GRAY);
            qd_.frameOval(ovalR);
            MacRect rr = {static_cast<int16_t>(mat.top + 108), static_cast<int16_t>(mat.left + 104),
                          static_cast<int16_t>(mat.top + 144), static_cast<int16_t>(mat.left + 206)};
            if (qd_.colorMode()) qd_.fillRectRGB(rr, {176, 210, 255});
            qd_.frameRoundRect(rr, 10, 10);
            qd_.state().txFont = FONT_GENEVA;
            qd_.drawCenteredString(rr, "Color QuickDraw");

            MacRect boxR = {static_cast<int16_t>(mat.top + 108), static_cast<int16_t>(mat.left + 224),
                            static_cast<int16_t>(mat.top + 144), static_cast<int16_t>(mat.right - 18)};
            if (qd_.colorMode()) qd_.fillRectRGB(boxR, {255, 236, 152});
            qd_.frameRect(boxR);
            qd_.drawCenteredString(boxR, "PICT");
        } else {
            // Title header + cleanly wrapped TEXT clipping (or multi-font specimen!)
            int y = viewR.top + 18;
            qd_.state().txFont = FONT_CHICAGO;
            qd_.state().txMode = srcOr;
            qd_.drawStringAt(static_cast<int16_t>(viewR.left + 10), static_cast<int16_t>(y), item.title);
            qd_.moveTo(static_cast<int16_t>(viewR.left + 8), static_cast<int16_t>(y + 5));
            qd_.lineTo(static_cast<int16_t>(viewR.right - 8), static_cast<int16_t>(y + 5));
            y += 18;

            bool isSpecimen = (item.title.find("Specimen") != std::string::npos);
            int maxX = viewR.right - 10;
            size_t pos = 0;
            while (pos <= item.text.size() && y < viewR.bottom - 6) {
                size_t nl = item.text.find('\n', pos);
                std::string line = (nl == std::string::npos) ? item.text.substr(pos) : item.text.substr(pos, nl - pos);
                int16_t lineFont = FONT_GENEVA;
                if (isSpecimen) {
                    if (line.rfind("Chicago", 0) == 0) lineFont = FONT_CHICAGO;
                    else if (line.rfind("Monaco", 0) == 0) lineFont = FONT_MONACO;
                }
                qd_.state().txFont = lineFont;
                int lh = BitmapFonts::lineHeight(lineFont) + 2;
                int x = viewR.left + 10;
                for (char ch : line) {
                    int cw = BitmapFonts::charWidth(lineFont, static_cast<uint8_t>(ch));
                    if (x + cw > maxX) {
                        x = viewR.left + 10;
                        y += lh;
                        if (y >= viewR.bottom - 6) break;
                    }
                    qd_.moveTo(static_cast<int16_t>(x), static_cast<int16_t>(y));
                    qd_.drawChar(static_cast<uint8_t>(ch));
                    x += cw;
                }
                y += lh;
                if (nl == std::string::npos) break;
                pos = nl + 1;
            }
        }
    }
    qd_.setClipRect(savedClip);

    // Status footer: "Page X of N" on left + type badge ("TEXT" / "PICT") on right
    int footY = height - 30;
    qd_.state().txFont = FONT_GENEVA;
    qd_.state().txMode = srcOr;
    char pbuf[48];
    if (scrapbookItems_.empty()) {
        std::snprintf(pbuf, sizeof(pbuf), "0 of 0");
    } else {
        std::snprintf(pbuf, sizeof(pbuf), "Page %d of %d", scrapbookIndex_ + 1, static_cast<int>(scrapbookItems_.size()));
    }
    qd_.drawStringAt(12, static_cast<int16_t>(footY), pbuf);

    std::string typeTag = scrapbookItems_.empty() ? "NONE" : scrapbookItems_[static_cast<size_t>(scrapbookIndex_)].typeTag;
    MacRect badge = {static_cast<int16_t>(height - 41), static_cast<int16_t>(width - 54),
                     static_cast<int16_t>(height - 25), static_cast<int16_t>(width - 10)};
    if (qd_.colorMode()) {
        qd_.fillRectRGB(badge, (typeTag == "PICT") ? RGBColor{255, 232, 168} : RGBColor{188, 216, 255});
    } else {
        qd_.fillRect(badge, QuickDraw::PAT_WHITE);
    }
    qd_.frameRect(badge);
    qd_.state().txFont = FONT_MONACO;
    qd_.drawCenteredString(badge, typeTag);

    // Classic horizontal "<" / ">" pager scrollbar
    MacRect bar = {static_cast<int16_t>(height - 20), 10,
                   static_cast<int16_t>(height - 4), static_cast<int16_t>(width - 10)};
    int maxPg = std::max(0, static_cast<int>(scrapbookItems_.size()) - 1);
    qd_.drawHScrollBar(bar, scrapbookIndex_, maxPg, 1, true);
}

void MacDesktop::renderChooser(const DeskWindow& w, bool active) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {232, 234, 244});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Left pane: 5 classic Mac OS 7.5.5 Chooser driver icons
    MacRect leftPane = {10, 10, 188, 170};
    qd_.fillRect(leftPane, QuickDraw::PAT_WHITE);
    qd_.frameRect(leftPane);

    static const char* kDrivers[5] = {
        "LaserWriter 8", "StyleWriter II", "ImageWriter", "AppleShare", "MacWeb Proxy"
    };
    static const RGBColor kDriverAccent[5] = {
        {86, 128, 206}, {94, 168, 118}, {182, 138, 76}, {116, 138, 214}, {148, 110, 204}
    };
    qd_.state().txFont = FONT_GENEVA;
    for (int i = 0; i < 5; ++i) {
        int ry = 13 + i * 34;
        MacRect rowR = {static_cast<int16_t>(ry), 12, static_cast<int16_t>(ry + 32), 168};
        bool sel = (chooserDriverIdx_ == i);
        if (sel) {
            if (qd_.colorMode()) qd_.fillRectRGB(rowR, {42, 86, 178});
            else qd_.fillRect(rowR, QuickDraw::PAT_BLACK);
        }
        // Mini 22x22 classic Chooser icon badge
        MacRect icR = {static_cast<int16_t>(ry + 5), 18, static_cast<int16_t>(ry + 27), 40};
        if (qd_.colorMode()) qd_.fillRectRGB(icR, sel ? RGBColor{216, 230, 255} : kDriverAccent[i]);
        else qd_.fillRect(icR, QuickDraw::PAT_WHITE);
        qd_.frameRect(icR);
        // Inner iconic paper/network detail
        MacRect paper = {static_cast<int16_t>(ry + 9), 22, static_cast<int16_t>(ry + 17), 36};
        qd_.fillRect(paper, QuickDraw::PAT_WHITE);
        qd_.frameRect(paper);

        qd_.state().txMode = sel ? srcBic : srcOr;
        qd_.drawStringAt(48, static_cast<int16_t>(ry + 20), kDrivers[i]);
        qd_.state().txMode = srcOr;
    }

    // Right pane: Device / Zone list for selected Chooser driver
    qd_.state().txFont = FONT_CHICAGO;
    static const char* kRightHdr[5] = {
        "Select a PostScript printer:",
        "Select a StyleWriter port:",
        "Select an ImageWriter port:",
        "Select a file server:",
        "Select a MacWeb network:"
    };
    int drv = std::clamp(chooserDriverIdx_, 0, 4);
    qd_.drawStringAt(180, 22, kRightHdr[drv]);

    MacRect rightPane = {28, 178, 166, static_cast<int16_t>(width - 10)};
    qd_.fillRect(rightPane, QuickDraw::PAT_WHITE);
    qd_.frameRect(rightPane);

    auto devices = chooserDevicesForDriver(drv);
    int devSel = std::clamp(chooserDeviceIdx_[static_cast<size_t>(drv)], 0,
                            std::max(0, static_cast<int>(devices.size()) - 1));
    qd_.state().txFont = FONT_GENEVA;
    for (size_t i = 0; i < devices.size(); ++i) {
        int dy = 32 + static_cast<int>(i) * 20;
        MacRect dr = {static_cast<int16_t>(dy), 180, static_cast<int16_t>(dy + 18), static_cast<int16_t>(width - 12)};
        bool sel = (static_cast<int>(i) == devSel);
        if (sel) {
            if (qd_.colorMode()) qd_.fillRectRGB(dr, {42, 86, 178});
            else qd_.fillRect(dr, QuickDraw::PAT_BLACK);
            qd_.state().txMode = srcBic;
        }
        qd_.drawStringAt(186, static_cast<int16_t>(dy + 12), devices[i]);
        qd_.state().txMode = srcOr;
    }

    // Active device readout below right list
    std::string chosenDev = devices.empty() ? "(None)" : devices[static_cast<size_t>(devSel)];
    qd_.drawStringAt(180, 182, "Active: " + chosenDev);

    // Bottom divider & User Name / AppleTalk Active-Inactive controls
    qd_.moveTo(10, 194); qd_.lineTo(static_cast<int16_t>(width - 10), 194);

    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(12, 216, "User Name:");
    MacRect uBox = {204, 84, 222, 226};
    qd_.fillRect(uBox, QuickDraw::PAT_WHITE);
    qd_.frameRect(uBox);
    if (chooserUserFocused_ && qd_.colorMode()) {
        qd_.setForeColor({44, 92, 196});
        qd_.frameRect({203, 83, 223, 227});
        qd_.setForeColor({0, 0, 0});
    }
    qd_.state().txFont = FONT_GENEVA;
    std::string shownUser = chooserUserName_;
    size_t ucur = std::min(chooserUserCursor_, shownUser.size());
    if (chooserUserFocused_ && active && caretVisible()) {
        shownUser.insert(ucur, 1, '|');
    }
    qd_.drawStringAt(88, 216, shownUser);

    // AppleTalk Active / Inactive radio buttons
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(242, 212, "AppleTalk:");
    auto drawRadio = [&](int x, int y, const char* lbl, bool on) {
        MacRect cr = {static_cast<int16_t>(y), static_cast<int16_t>(x),
                      static_cast<int16_t>(y + 11), static_cast<int16_t>(x + 11)};
        qd_.fillOval(cr, QuickDraw::PAT_WHITE);
        qd_.frameOval(cr);
        if (on) {
            qd_.fillOval({static_cast<int16_t>(y + 3), static_cast<int16_t>(x + 3),
                          static_cast<int16_t>(y + 8), static_cast<int16_t>(x + 8)}, QuickDraw::PAT_BLACK);
        }
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(static_cast<int16_t>(x + 15), static_cast<int16_t>(y + 9), lbl);
    };
    drawRadio(244, 218, "Active", appleTalkActive_);
    drawRadio(312, 218, "Inactive", !appleTalkActive_);

    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(12, 250, std::string("Driver: ") + kDrivers[drv] +
                     "  |  AppleTalk: " + (appleTalkActive_ ? "Active" : "Inactive"));
}

void MacDesktop::renderStickyCloseConfirm(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();
    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {242, 242, 248});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Classic Mac OS caution/note icon box on left
    MacRect ic = {16, 16, 48, 48};
    if (qd_.colorMode()) qd_.fillRectRGB(ic, {255, 244, 152});
    else qd_.fillRect(ic, QuickDraw::PAT_WHITE);
    qd_.frameRect(ic);
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawCenteredString(ic, "!");

    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(60, 28, "Do you want to close this note?");
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(60, 46, "Its contents will be lost unless saved");
    qd_.drawStringAt(60, 60, "to SimpleText first.");

    qd_.drawButton({static_cast<int16_t>(height - 34), 16, static_cast<int16_t>(height - 12), 102}, "Save...", false);
    qd_.drawButton({static_cast<int16_t>(height - 34), 114, static_cast<int16_t>(height - 12), 214}, "Don't Save", false);
    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 96),
                    static_cast<int16_t>(height - 12), static_cast<int16_t>(width - 14)}, "Cancel", true);
}

void MacDesktop::renderRestartConfirm(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();
    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {242, 242, 248});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    drawTintedColorIcon32(qd_, colorArtHardDisk(), iconHardDisk(), 16, 18, false, 0);
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(60, 30, "Are you sure you want to restart");
    qd_.drawStringAt(60, 46, "your Macintosh?");
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(60, 64, "All open Desk Accessories will close cleanly.");

    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 190),
                    static_cast<int16_t>(height - 12), static_cast<int16_t>(width - 110)}, "Cancel", false);
    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 98),
                    static_cast<int16_t>(height - 12), static_cast<int16_t>(width - 14)}, "Restart", true);
}

void MacDesktop::renderShutDownConfirm(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();
    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {242, 242, 248});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    drawTintedColorIcon32(qd_, colorArtHardDisk(), iconHardDisk(), 16, 18, false, 0);
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(60, 30, "Are you sure you want to shut down");
    qd_.drawStringAt(60, 46, "your Macintosh now?");
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(60, 64, "You can restart at any time from the Shut Down screen.");

    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 200),
                    static_cast<int16_t>(height - 12), static_cast<int16_t>(width - 120)}, "Cancel", false);
    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 108),
                    static_cast<int16_t>(height - 12), static_cast<int16_t>(width - 14)}, "Shut Down", true);
}

namespace {

struct DeskPatternPreset {
    const char* name;
    uint8_t rows[8][8];
    RGBColor pal[4];
};

// 12 clean-room original Mac OS 7.5.5 style multi-color 8x8 tileable desktop patterns
static const DeskPatternPreset kDeskPatternPresets[12] = {
    {"Classic Blue", {
        {0,1,0,1,2,1,0,1},
        {1,2,1,0,1,2,1,0},
        {0,1,0,1,2,1,0,1},
        {1,0,1,2,1,0,1,2},
        {2,1,0,1,0,1,2,1},
        {1,2,1,0,1,2,1,0},
        {0,1,2,1,0,1,0,1},
        {1,0,1,2,1,0,1,2},
    }, {{84,116,162}, {108,142,188}, {132,164,206}, {68,96,140}}},
    {"Platinum Weave", {
        {0,0,1,1,2,2,1,1},
        {0,1,2,2,1,1,0,0},
        {1,2,2,1,1,0,0,1},
        {2,2,1,1,0,0,1,2},
        {2,1,1,0,0,1,2,2},
        {1,1,0,0,1,2,2,1},
        {1,0,0,1,2,2,1,1},
        {0,0,1,2,2,1,1,0},
    }, {{176,180,192}, {204,208,220}, {228,230,238}, {152,156,170}}},
    {"Teal Plaid", {
        {0,0,1,0,0,2,2,3},
        {0,0,1,0,0,2,2,3},
        {1,1,3,1,1,2,2,3},
        {0,0,1,0,0,2,2,3},
        {0,0,1,0,0,2,2,3},
        {2,2,2,2,2,1,1,2},
        {2,2,2,2,2,1,1,2},
        {3,3,3,3,3,2,2,1},
    }, {{32,102,116}, {82,168,176}, {22,64,82}, {168,218,216}}},
    {"Warm Sandstone", {
        {0,1,0,0,2,0,1,0},
        {0,0,1,0,0,1,0,2},
        {2,0,0,1,0,0,1,0},
        {1,0,2,0,1,0,0,1},
        {0,1,0,0,2,0,1,0},
        {0,2,1,0,0,1,0,0},
        {1,0,0,2,0,0,1,0},
        {0,1,0,0,1,2,0,1},
    }, {{222,202,168}, {238,224,196}, {188,160,124}, {162,132,98}}},
    {"Lavender Tiles", {
        {2,2,2,2,2,2,2,3},
        {2,1,1,1,1,1,0,3},
        {2,1,0,0,0,0,0,3},
        {2,1,0,0,0,0,0,3},
        {2,1,0,0,0,0,0,3},
        {2,1,0,0,0,0,0,3},
        {2,0,0,0,0,0,0,3},
        {3,3,3,3,3,3,3,3},
    }, {{194,178,224}, {224,214,244}, {240,236,252}, {140,122,178}}},
    {"Mint Checker", {
        {0,0,0,0,1,2,1,2},
        {0,0,0,0,2,1,2,1},
        {0,0,0,0,1,2,1,2},
        {0,0,0,0,2,1,2,1},
        {1,2,1,2,0,0,0,0},
        {2,1,2,1,0,0,0,0},
        {1,2,1,2,0,0,0,0},
        {2,1,2,1,0,0,0,0},
    }, {{152,210,180}, {198,236,214}, {114,176,148}, {86,140,118}}},
    {"Sunset Stripes", {
        {0,0,1,1,2,2,3,3},
        {3,0,0,1,1,2,2,3},
        {3,3,0,0,1,1,2,2},
        {2,3,3,0,0,1,1,2},
        {2,2,3,3,0,0,1,1},
        {1,2,2,3,3,0,0,1},
        {1,1,2,2,3,3,0,0},
        {0,1,1,2,2,3,3,0},
    }, {{238,162,126}, {226,120,126}, {162,102,146}, {246,204,148}}},
    {"Midnight Stars", {
        {0,0,0,0,0,0,0,0},
        {0,2,0,0,0,1,0,0},
        {0,0,0,0,1,3,1,0},
        {0,0,0,0,0,1,0,0},
        {0,0,1,0,0,0,0,0},
        {0,0,0,0,0,0,2,0},
        {0,0,0,0,0,0,0,0},
        {0,0,0,1,0,0,0,0},
    }, {{26,34,74}, {98,132,208}, {238,214,116}, {248,250,255}}},
    {"Graphite Grid", {
        {1,1,1,1,1,1,1,1},
        {1,0,0,0,0,0,0,0},
        {1,0,2,0,0,0,2,0},
        {1,0,0,0,0,0,0,0},
        {1,0,0,0,3,0,0,0},
        {1,0,0,0,0,0,0,0},
        {1,0,2,0,0,0,2,0},
        {1,0,0,0,0,0,0,0},
    }, {{78,86,100}, {116,124,140}, {94,102,118}, {148,158,176}}},
    {"Rose Gingham", {
        {0,0,0,0,1,1,1,1},
        {0,0,0,0,1,1,1,1},
        {0,0,0,0,1,1,1,1},
        {0,0,0,0,1,1,1,1},
        {1,1,1,1,2,2,2,2},
        {1,1,1,1,2,2,2,2},
        {1,1,1,1,2,2,2,2},
        {1,1,1,1,2,2,2,2},
    }, {{246,232,236}, {228,174,190}, {204,126,152}, {252,248,250}}},
    {"Ocean Waves", {
        {0,0,0,0,0,0,0,0},
        {0,1,1,0,0,0,0,0},
        {1,2,2,1,0,0,0,0},
        {2,3,3,2,1,1,1,1},
        {0,0,0,0,0,1,1,0},
        {0,0,0,0,1,2,2,1},
        {1,1,1,1,2,3,3,2},
        {0,0,0,0,0,0,0,0},
    }, {{48,118,176}, {78,156,208}, {128,198,236}, {214,240,252}}},
    {"Parchment", {
        {0,0,1,0,0,2,0,0},
        {1,0,0,0,1,0,0,1},
        {0,0,2,0,0,0,1,0},
        {0,1,0,0,0,2,0,0},
        {2,0,0,1,0,0,0,2},
        {0,0,0,0,1,0,1,0},
        {0,1,0,2,0,0,0,0},
        {1,0,0,0,0,1,0,1},
    }, {{240,232,210}, {226,216,188}, {248,244,230}, {198,184,154}}},
};

static Pattern deskPresetToMonoPattern(const DeskPatternPreset& p) {
    Pattern pat{};
    for (int r = 0; r < 8; ++r) {
        uint8_t rowByte = 0;
        for (int c = 0; c < 8; ++c) {
            const RGBColor& col = p.pal[p.rows[r][c] & 3u];
            int lum = (static_cast<int>(col.r) * 3 + static_cast<int>(col.g) * 6 + static_cast<int>(col.b)) / 10;
            if (lum < 145) rowByte |= static_cast<uint8_t>(0x80u >> c);
        }
        pat[static_cast<size_t>(r)] = rowByte;
    }
    return pat;
}

static void fillDeskPatternPreset(QuickDraw& qd, const MacRect& r, const DeskPatternPreset& p) {
    if (!qd.colorMode()) {
        qd.fillRect(r, deskPresetToMonoPattern(p));
        return;
    }
    for (int y = r.top; y < r.bottom; ++y) {
        int py = ((y % 8) + 8) % 8;
        int x = r.left;
        while (x < r.right) {
            int px = ((x % 8) + 8) % 8;
            uint8_t ci = p.rows[py][px] & 3u;
            int runEnd = x + 1;
            while (runEnd < r.right) {
                int rx = ((runEnd % 8) + 8) % 8;
                if ((p.rows[py][rx] & 3u) != ci) break;
                ++runEnd;
            }
            qd.fillRectRGB({static_cast<int16_t>(y), static_cast<int16_t>(x),
                            static_cast<int16_t>(y + 1), static_cast<int16_t>(runEnd)},
                           p.pal[ci]);
            x = runEnd;
        }
    }
}

} // namespace

void MacDesktop::renderDesktopBackground() {
    int16_t scrW = static_cast<int16_t>(qd_.screenWidth());
    int16_t scrH = static_cast<int16_t>(qd_.screenHeight());
    int16_t topY = shutDownScreen_ ? 0 : 20;
    if (useDesktopPatternPreset_) {
        fillDeskPatternPreset(qd_, {topY, 0, scrH, scrW},
                              kDeskPatternPresets[std::clamp(desktopPatternPresetIdx_, 0, 11)]);
        return;
    }
    const Pattern& pat = useCustomDesktopPattern_ ? customDesktopPattern_ : QuickDraw::pattern(deskPatternIdx_);
    if (qd_.colorMode()) {
        RGBColor fg{}, bg{};
        if (useCustomDesktopPattern_) {
            fg = customPatternPaletteColor(customPatternFgIdx_);
            bg = customPatternPaletteColor(customPatternBgIdx_);
        } else {
            desktopPatternColors(deskPatternIdx_, fg, bg);
        }
        qd_.fillPatternColor({topY, 0, scrH, scrW}, pat, fg, bg);
    } else {
        qd_.fillRect({topY, 0, scrH, scrW}, pat);
    }
}

void MacDesktop::renderShutDownScreen() {
    renderDesktopBackground();

    int sw = qd_.screenWidth();
    int sh = qd_.screenHeight();
    int bw = 356, bh = 136;
    int bx = (sw - bw) / 2;
    int by = (sh - bh) / 2;
    MacRect outer = {static_cast<int16_t>(by), static_cast<int16_t>(bx),
                     static_cast<int16_t>(by + bh), static_cast<int16_t>(bx + bw)};

    // Authentic Mac OS 7.5.5 double-framed Shut Down alert box
    qd_.fillRect({static_cast<int16_t>(outer.top + 3), outer.right,
                  static_cast<int16_t>(outer.bottom + 3), static_cast<int16_t>(outer.right + 3)}, QuickDraw::PAT_BLACK);
    qd_.fillRect({outer.bottom, static_cast<int16_t>(outer.left + 3),
                  static_cast<int16_t>(outer.bottom + 3), static_cast<int16_t>(outer.right + 3)}, QuickDraw::PAT_BLACK);
    qd_.fillRect(outer, QuickDraw::PAT_WHITE);
    qd_.frameRect(outer);
    qd_.frameRect({static_cast<int16_t>(outer.top + 3), static_cast<int16_t>(outer.left + 3),
                   static_cast<int16_t>(outer.bottom - 3), static_cast<int16_t>(outer.right - 3)});

    // Mini classic Macintosh computer silhouette on the left
    MacRect macCase = {static_cast<int16_t>(by + 24), static_cast<int16_t>(bx + 22),
                       static_cast<int16_t>(by + 74), static_cast<int16_t>(bx + 62)};
    if (qd_.colorMode()) qd_.fillRectRGB(macCase, {226, 224, 214});
    else qd_.fillRect(macCase, QuickDraw::PAT_WHITE);
    qd_.frameRoundRect(macCase, 6, 6);
    MacRect macScr = {static_cast<int16_t>(by + 30), static_cast<int16_t>(bx + 28),
                      static_cast<int16_t>(by + 54), static_cast<int16_t>(bx + 56)};
    if (qd_.colorMode()) qd_.fillRectRGB(macScr, {62, 68, 82});
    else qd_.fillRect(macScr, QuickDraw::PAT_BLACK);
    qd_.moveTo(static_cast<int16_t>(bx + 36), static_cast<int16_t>(by + 64));
    qd_.lineTo(static_cast<int16_t>(bx + 52), static_cast<int16_t>(by + 64));

    qd_.state().txFont = FONT_CHICAGO;
    qd_.state().txMode = srcOr;
    qd_.drawStringAt(static_cast<int16_t>(bx + 76), static_cast<int16_t>(by + 42), "It is now safe to switch off");
    qd_.drawStringAt(static_cast<int16_t>(bx + 76), static_cast<int16_t>(by + 58), "your Macintosh.");

    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(static_cast<int16_t>(bx + 76), static_cast<int16_t>(by + 78), "Click Restart or press Return to start up again.");

    MacRect rBtn = {static_cast<int16_t>(by + bh - 38), static_cast<int16_t>(bx + (bw - 96) / 2),
                    static_cast<int16_t>(by + bh - 16), static_cast<int16_t>(bx + (bw + 96) / 2)};
    qd_.drawButton(rBtn, "Restart", true);

    qd_.drawDesktopCorners();
}

void MacDesktop::renderWindowDragOutline() {
    qd_.resetClip();
    qd_.setOrigin(0, 0);
    GrafState saved = qd_.state();
    qd_.penNormal();
    qd_.state().penPat = QuickDraw::PAT_GRAY;
    qd_.state().penMode = patXor;

    if (dragWinId_ >= 0 && dragOutlineActive_) {
        if (const auto* w = findWindowById(dragWinId_)) {
            int titleH = (w->kind == DeskWinKind::Calculator) ? 18 : 19;
            MacRect full = {static_cast<int16_t>(dragOutlineRect_.top - titleH),
                            dragOutlineRect_.left,
                            w->shaded ? dragOutlineRect_.top : dragOutlineRect_.bottom,
                            dragOutlineRect_.right};
            qd_.frameRect(full);
            if (!w->shaded) {
                qd_.moveTo(full.left, static_cast<int16_t>(dragOutlineRect_.top - 1));
                qd_.lineTo(static_cast<int16_t>(full.right - 1), static_cast<int16_t>(dragOutlineRect_.top - 1));
            }
        }
    } else if (resizeWinId_ >= 0) {
        if (const auto* w = findWindowById(resizeWinId_)) {
            MacRect full = {static_cast<int16_t>(w->rect.top - 19), w->rect.left, w->rect.bottom, w->rect.right};
            qd_.frameRect(full);
            // Classic System 7.5.5 scrollbar guide lines inside grow frame
            qd_.moveTo(static_cast<int16_t>(w->rect.right - 16), w->rect.top);
            qd_.lineTo(static_cast<int16_t>(w->rect.right - 16), static_cast<int16_t>(w->rect.bottom - 1));
            qd_.moveTo(w->rect.left, static_cast<int16_t>(w->rect.bottom - 16));
            qd_.lineTo(static_cast<int16_t>(w->rect.right - 1), static_cast<int16_t>(w->rect.bottom - 16));
        }
    } else if (dragIconIdx_ >= 0 && dragIconOutlineActive_ &&
               dragIconIdx_ < static_cast<int>(desktopIcons_.size())) {
        // Authentic Mac OS 7.5.5 dotted gray XOR outline for desktop icon dragging!
        MacRect iconBox = {static_cast<int16_t>(dragIconOutlineY_), static_cast<int16_t>(dragIconOutlineX_),
                           static_cast<int16_t>(dragIconOutlineY_ + 32), static_cast<int16_t>(dragIconOutlineX_ + 32)};
        qd_.frameRect(iconBox);
        int lw = BitmapFonts::stringWidth(FONT_GENEVA, desktopIcons_[static_cast<size_t>(dragIconIdx_)].label);
        int lx = dragIconOutlineX_ + 16 - lw / 2;
        MacRect lblBox = {static_cast<int16_t>(dragIconOutlineY_ + 34), static_cast<int16_t>(lx - 3),
                          static_cast<int16_t>(dragIconOutlineY_ + 45), static_cast<int16_t>(lx + lw + 3)};
        qd_.frameRect(lblBox);
    } else if (marqueeWinId_ >= 0 && marqueeActive_) {
        MacRect mr = marqueeRect();
        if (!mr.empty()) {
            qd_.frameRect(mr);
        }
    }
    qd_.state() = saved;
}

void MacDesktop::renderDragPreview() {
    qd_.resetClip();
    qd_.setOrigin(0, 0);
    qd_.penNormal();
    int cx = mousePos_.h - 16;
    int cy = mousePos_.v - 16;
    MacRect r = {static_cast<int16_t>(cy), static_cast<int16_t>(cx),
                 static_cast<int16_t>(cy + 32), static_cast<int16_t>(cx + 32)};
    qd_.state().penPat = QuickDraw::PAT_GRAY;
    qd_.frameRect(r);
    qd_.penNormal();
}

std::string MacDesktop::balloonTextAt(int x, int y) const {
    int sw = qd_.screenWidth();
    if (y < 20) {
        if (x >= sw - 44 && x < sw - 26) return "Help Menu: Turn Mac OS 7.5.5 Balloon Help on or off.";
        if (x >= sw - 25) return "Application Menu: Hide Finder, hide other apps, or switch windows.";
        if (x < 34) return "Apple Menu: Open About This Macintosh, Find File, and Desk Accessories.";
        if (x < 72) return "File Menu: Create folders, open items, Get Info (Cmd+I), or Find (Cmd+F).";
        if (x < 110) return "Edit Menu: Cut, Copy, Paste, Clear, or Select All (Cmd+A).";
        if (x < 154) return "View Menu: View Finder windows by Icon or sorted by Name, Size, Kind, or Label.";
        if (x < 202) return "Label Menu: Tint selected items with 7 classic System 7.5.5 colors.";
        if (x < 262) return "Special Menu: Clean Up Window/Desktop, Empty Trash, or Restart.";
        return "Menu Bar: Click a menu title to see available Mac OS 7.5.5 commands.";
    }

    int stripTop = qd_.screenHeight() - 26;
    if (isControlStripVisible() && y >= stripTop && y < stripTop + 22) {
        int modsCount = static_cast<int>(visibleControlStripModuleIds().size());
        int stripW = controlStripExpanded_ ? std::min(sw - 4, 4 + modsCount * 48 + 22) : 24;
        if (x >= 0 && x < stripW) {
            return "Control Strip: Modular Mac OS 7.5.5 bar with upward popups for Depth, Sound, Resolution, AppleTalk & Extensions.";
        }
    }

    for (int i = static_cast<int>(windows_.size()) - 1; i >= 0; --i) {
        const auto& w = windows_[i];
        if (!w.visible) continue;
        int titleH = (w.kind == DeskWinKind::Calculator) ? 18 : 19;
        MacRect full = {static_cast<int16_t>(w.rect.top - titleH), w.rect.left,
                        w.shaded ? w.rect.top : w.rect.bottom, w.rect.right};
        if (!full.contains(x, y)) continue;
        if (y < w.rect.top) {
            MacRect closeBox = {static_cast<int16_t>(w.rect.top - titleH + 3), static_cast<int16_t>(w.rect.left + 7),
                                static_cast<int16_t>(w.rect.top - 3), static_cast<int16_t>(w.rect.left + 21)};
            MacRect zoomBox  = {static_cast<int16_t>(w.rect.top - titleH + 3), static_cast<int16_t>(w.rect.right - 21),
                                static_cast<int16_t>(w.rect.top - 3), static_cast<int16_t>(w.rect.right - 7)};
            if (w.hasClose && closeBox.contains(x, y)) return "Close Box: Click here to close '" + w.title + "'.";
            if (w.hasZoom && zoomBox.contains(x, y)) return "Zoom Box: Toggle between standard and custom window sizes.";
            return "Title Bar: Drag to move '" + w.title + "', or double-click for WindowShade.";
        }
        if (!w.shaded && windowHasGrowBox(w) && windowGrowRect(w).contains(x, y)) {
            return "Size Box: Drag this corner to resize '" + w.title + "' smoothly.";
        }
        if (!w.shaded && windowHasVScrollBar(w) && windowVScrollRect(w).contains(x, y)) {
            return "Vertical Scroll Bar: Click arrows or drag thumb to scroll vertically.";
        }
        if (!w.shaded && windowHasHScrollBar(w) && windowHScrollRect(w).contains(x, y)) {
            return "Horizontal Scroll Bar: Scroll horizontally to reveal extra columns.";
        }
        if (w.kind == DeskWinKind::FinderHD || w.kind == DeskWinKind::FinderVolume) {
            return "Finder Window: Double-click to open, Cmd+I for Get Info, or drag items to Trash.";
        }
        return w.title + ": Active Mac OS 7.5.5 window.";
    }

    for (const auto& ic : desktopIcons_) {
        MacRect ir = {static_cast<int16_t>(ic.y), static_cast<int16_t>(ic.x - 10),
                      static_cast<int16_t>(ic.y + 46), static_cast<int16_t>(ic.x + 42)};
        if (ir.contains(x, y)) {
            if (ic.iconKind == 0) return "Macintosh HD: Startup disk containing System 7.5.5 apps and documents.";
            if (ic.iconKind == 1) return "Trash: Drag files here to discard, or drag disks here to eject.";
            return ic.label + ": Mounted Classic Mac volume. Double-click to open or drag to Trash to eject.";
        }
    }
    return "Mac OS 7.5.5 Desktop: Press Cmd+F to Find File or Cmd+I for Get Info.";
}

void MacDesktop::renderBalloonHelp() {
    std::string tip = balloonTextAt(mousePos_.h, mousePos_.v);
    if (tip.empty()) return;

    qd_.resetClip();
    qd_.setOrigin(0, 0);
    qd_.penNormal();
    qd_.state().txFont = FONT_GENEVA;

    // Word-wrap into lines <= 220px wide
    std::vector<std::string> lines;
    std::string cur;
    size_t pos = 0;
    while (pos < tip.size()) {
        size_t sp = tip.find(' ', pos);
        std::string word = (sp == std::string::npos) ? tip.substr(pos) : tip.substr(pos, sp - pos);
        std::string cand = cur.empty() ? word : (cur + " " + word);
        if (!cur.empty() && BitmapFonts::stringWidth(FONT_GENEVA, cand) > 216) {
            lines.push_back(cur);
            cur = word;
        } else {
            cur = cand;
        }
        if (sp == std::string::npos) break;
        pos = sp + 1;
    }
    if (!cur.empty()) lines.push_back(cur);

    int maxW = 80;
    for (const auto& ln : lines) maxW = std::max(maxW, BitmapFonts::stringWidth(FONT_GENEVA, ln));
    int bw = maxW + 18;
    int bh = static_cast<int>(lines.size()) * 12 + 12;

    int bx = std::clamp(static_cast<int>(mousePos_.h) + 12, 6, std::max(6, qd_.screenWidth() - bw - 8));
    int by = static_cast<int>(mousePos_.v) + 16;
    if (by + bh > qd_.screenHeight() - 8) by = std::max(22, static_cast<int>(mousePos_.v) - bh - 12);

    MacRect br = {static_cast<int16_t>(by), static_cast<int16_t>(bx),
                  static_cast<int16_t>(by + bh), static_cast<int16_t>(bx + bw)};
    qd_.fillRoundRect({static_cast<int16_t>(br.top + 2), static_cast<int16_t>(br.left + 2),
                       static_cast<int16_t>(br.bottom + 2), static_cast<int16_t>(br.right + 2)}, 10, 10, QuickDraw::PAT_GRAY);
    if (qd_.colorMode()) qd_.fillRoundRect(br, 10, 10, QuickDraw::PAT_WHITE);
    else qd_.fillRoundRect(br, 10, 10, QuickDraw::PAT_WHITE);
    qd_.frameRoundRect(br, 10, 10);

    qd_.state().txMode = srcOr;
    for (size_t i = 0; i < lines.size(); ++i) {
        qd_.drawStringAt(static_cast<int16_t>(br.left + 9), static_cast<int16_t>(br.top + 13 + static_cast<int>(i) * 12), lines[i]);
    }
}

void MacDesktop::executeMenuAction(int menuIdx, int itemIdx) {
    if (menuIdx == 0) { // Apple Menu
        if (itemIdx == 0) openOrFocusWindow(DeskWinKind::AboutMac, "About This Macintosh", defaultRectForKind(DeskWinKind::AboutMac));
        else if (itemIdx == 2) {
            webUrlInput_ = tb_.webEngine().currentUrl();
            openOrFocusWindow(DeskWinKind::WebBrowser, "MacWeb 7.5 (litehtml + QuickJS)", defaultRectForKind(DeskWinKind::WebBrowser));
            recordRecentApp({"MacWeb 7.5 (OS)", "hd", "web_os", -1, -1, -1});
        }
        else if (itemIdx == 3) {
            openOrFocusWindow(DeskWinKind::Calculator, "Calculator", defaultRectForKind(DeskWinKind::Calculator));
            recordRecentApp({"Calculator", "desk_win", "calculator", -1, -1, static_cast<int>(DeskWinKind::Calculator)});
        }
        else if (itemIdx == 4) {
            openOrFocusWindow(DeskWinKind::NotePad, "Note Pad", {84, 150, 266, 356});
            recordRecentApp({"Note Pad", "desk_win", "notepad", -1, -1, static_cast<int>(DeskWinKind::NotePad)});
        }
        else if (itemIdx == 5) {
            openOrFocusWindow(DeskWinKind::Puzzle, "Puzzle", {74, 184, 240, 332});
            recordRecentApp({"Puzzle", "desk_win", "puzzle", -1, -1, static_cast<int>(DeskWinKind::Puzzle)});
        }
        else if (itemIdx == 6) {
            openOrFocusWindow(DeskWinKind::Stickies, "Stickies", {96, 270, 244, 466});
            recordRecentApp({"Stickies", "desk_win", "stickies", -1, -1, static_cast<int>(DeskWinKind::Stickies)});
        }
        else if (itemIdx == 7) {
            openOrFocusWindow(DeskWinKind::TeachText, "SimpleText - " + textDocTitle_, defaultRectForKind(DeskWinKind::TeachText));
            recordRecentApp({"SimpleText", "hd", "teachtext", -1, -1, -1});
        }
        else if (itemIdx == 9) {
            openOrFocusWindow(DeskWinKind::ControlPanel, "Control Panels", defaultRectForKind(DeskWinKind::ControlPanel));
            recordRecentApp({"Control Panels", "desk_win", "controlpanel", -1, -1, static_cast<int>(DeskWinKind::ControlPanel)});
        }
        else if (itemIdx == 10) openFindFile();
        else if (itemIdx == 11) {
            openOrFocusWindow(DeskWinKind::KeyCaps, "Key Caps", defaultRectForKind(DeskWinKind::KeyCaps));
            recordRecentApp({"Key Caps", "desk_win", "keycaps", -1, -1, static_cast<int>(DeskWinKind::KeyCaps)});
        }
        else if (itemIdx == 12) {
            openOrFocusWindow(DeskWinKind::AlarmClock, "Alarm Clock", defaultRectForKind(DeskWinKind::AlarmClock));
            recordRecentApp({"Alarm Clock", "desk_win", "alarmclock", -1, -1, static_cast<int>(DeskWinKind::AlarmClock)});
        }
        else if (itemIdx == 13) {
            openOrFocusWindow(DeskWinKind::Scrapbook, "Scrapbook", defaultRectForKind(DeskWinKind::Scrapbook));
            recordRecentApp({"Scrapbook", "desk_win", "scrapbook", -1, -1, static_cast<int>(DeskWinKind::Scrapbook)});
        }
        else if (itemIdx == 17) {
            openOrFocusWindow(DeskWinKind::Chooser, "Chooser", defaultRectForKind(DeskWinKind::Chooser));
            recordRecentApp({"Chooser", "desk_win", "chooser", -1, -1, static_cast<int>(DeskWinKind::Chooser)});
        }
        else if (itemIdx == 18) {
            openOrFocusWindow(DeskWinKind::ExtensionsManager, "Extensions Manager", defaultRectForKind(DeskWinKind::ExtensionsManager));
            recordRecentApp({"Extensions Manager", "desk_win", "extmgr", -1, -1, static_cast<int>(DeskWinKind::ExtensionsManager)});
        }
        else if (itemIdx == 20) {
            bool nextImmersive = !immersiveMode_;
            if (onRequestImmersiveMode) onRequestImmersiveMode(nextImmersive);
            else setImmersiveMode(nextImmersive);
        }
        else if (itemIdx == 22) {
            openOrFocusWindow(DeskWinKind::AudioCDPlayer, "AppleCD Audio Player", defaultRectForKind(DeskWinKind::AudioCDPlayer));
            recordRecentApp({"AppleCD Audio Player", "desk_win", "cdplayer", -1, -1, static_cast<int>(DeskWinKind::AudioCDPlayer)});
        }
        else if (itemIdx == 23) {
            launchBuiltinPPCApp("graphcalc-ppc");
        }
        else if (itemIdx == 24) {
            openOrFocusWindow(DeskWinKind::JigsawPuzzle, "Jigsaw Puzzle", defaultRectForKind(DeskWinKind::JigsawPuzzle));
            recordRecentApp({"Jigsaw Puzzle", "desk_win", "jigsaw", -1, -1, static_cast<int>(DeskWinKind::JigsawPuzzle)});
        }
        else if (itemIdx == 25) {
            openOrFocusWindow(DeskWinKind::Launcher, "Launcher", defaultRectForKind(DeskWinKind::Launcher));
            recordRecentApp({"Launcher", "desk_win", "launcher", -1, -1, static_cast<int>(DeskWinKind::Launcher)});
        }
        else if (itemIdx == 26) {
            openOrFocusWindow(DeskWinKind::SimpleSound, "SimpleSound", defaultRectForKind(DeskWinKind::SimpleSound));
            recordRecentApp({"SimpleSound", "desk_win", "simplesound", -1, -1, static_cast<int>(DeskWinKind::SimpleSound)});
        }
        else if (itemIdx == 27) {
            openOrFocusWindow(DeskWinKind::DiskFirstAid, "Disk First Aid", defaultRectForKind(DeskWinKind::DiskFirstAid));
            recordRecentApp({"Disk First Aid", "desk_win", "diskfirstaid", -1, -1, static_cast<int>(DeskWinKind::DiskFirstAid)});
        }
        else if (itemIdx == 28) {
            openOrFocusWindow(DeskWinKind::MapDA, "Map", defaultRectForKind(DeskWinKind::MapDA));
            recordRecentApp({"Map", "desk_win", "map", -1, -1, static_cast<int>(DeskWinKind::MapDA)});
        }
        else if (itemIdx == 29) {
            openScriptEditor();
            recordRecentApp({"Script Editor", "desk_win", "scripteditor", -1, -1, static_cast<int>(DeskWinKind::ScriptEditor)});
        }
        else if (itemIdx == 30) {
            openSystemProfiler();
            recordRecentApp({"Apple System Profiler", "desk_win", "sysprofiler", -1, -1, static_cast<int>(DeskWinKind::SystemProfiler)});
        }
    } else if (menuIdx == 1) { // File Menu
        if (itemIdx == 16) {
            openPageSetup();
        } else if (itemIdx == 17) {
            openPrintDialog();
        } else if (itemIdx == 18) {
            putAwaySelectedTrash();
        } else if (itemIdx == 0) {
            textDocTitle_ = "Untitled";
            textDoc_.clear();
            textDocHostPath_.clear();
            textDocVolumeIdx_ = -1;
            textCursor_ = 0;
            textSelAnchor_ = 0;
            openOrFocusWindow(DeskWinKind::TeachText, "SimpleText - Untitled", defaultRectForKind(DeskWinKind::TeachText));
            recordRecentDoc({"Untitled", "hd", "teachtext", -1, -1, -1});
        } else if (itemIdx == 1) {
            createNewFolderInActiveFinder();
        } else if (itemIdx == 2) {
            createNewStickyNote();
        } else if (itemIdx == 3) {
            openSelectedInFinderOrDesktop();
        } else if (itemIdx == 4) {
            if (auto* tw = topWindow()) requestCloseWindow(tw->id);
        } else if (itemIdx == 6) {
            openGetInfoForSelection();
        } else if (itemIdx == 7) {
            duplicateSelectionInActiveFinder();
        } else if (itemIdx == 8) {
            makeAliasForSelectionInActiveFinder();
        } else if (itemIdx == 9) {
            openFindFile();
        } else if (itemIdx == 11) {
            launchBuiltin68kApp("bounce");
        } else if (itemIdx == 12) {
            launchBuiltin68kApp("qd");
        } else if (itemIdx == 13) {
            launchBuiltinPPCApp("browser-ppc");
        } else if (itemIdx == 14) {
            launchBuiltinPPCApp("mandelbrot-ppc");
        }
    } else if (menuIdx == 2) { // Edit Menu
        if (itemIdx == 2) {
            cutToHostClipboard();
        } else if (itemIdx == 3) {
            copyToHostClipboard();
        } else if (itemIdx == 4) {
            pasteFromHostClipboard();
        } else if (itemIdx == 7) { // Select All
            if (auto* tw = topWindow()) {
                if (tw->kind == DeskWinKind::FinderHD || tw->kind == DeskWinKind::FinderVolume ||
                    tw->kind == DeskWinKind::FinderTrash) {
                    tw->selectedAll = true;
                    showToast("Selected all items.");
                } else if (tw->kind == DeskWinKind::TeachText) {
                    textSelAnchor_ = 0;
                    textCursor_ = textDoc_.size();
                } else if (tw->kind == DeskWinKind::Stickies) {
                    if (auto* sn = stickyNoteForWindow(*tw)) {
                        sn->selAnchor = 0;
                        sn->cursor = sn->text.size();
                    }
                } else if (tw->kind == DeskWinKind::NotePad) {
                    noteSelAnchors_[notePage_] = 0;
                    noteCursors_[notePage_] = notePages_[notePage_].size();
                } else if (tw->kind == DeskWinKind::WebBrowser) {
                    tb_.webEngine().selectAllText();
                }
            }
        } else if (itemIdx == 9) { // Create Text Clipping
            createDesktopTextClipping();
        } else if (auto* tw = topWindow()) {
            if (tw->kind == DeskWinKind::MacPaint) {
                if (itemIdx == 0) paintUndoSwap();
                else if (itemIdx == 5) { paintUndo_ = paintCanvas_; std::fill(paintCanvas_.begin(), paintCanvas_.end(), 0); }
            } else if (tw->kind == DeskWinKind::TeachText && itemIdx == 5) {
                textDoc_.clear();
                textCursor_ = 0;
                textSelAnchor_ = 0;
            } else if (tw->kind == DeskWinKind::NotePad && itemIdx == 5) {
                notePages_[notePage_].clear();
                noteCursors_[notePage_] = 0;
                noteSelAnchors_[notePage_] = 0;
            } else if (tw->kind == DeskWinKind::Stickies && itemIdx == 5) {
                if (auto* sn = stickyNoteForWindow(*tw)) {
                    sn->text.clear();
                    sn->cursor = 0;
                    sn->selAnchor = 0;
                }
            } else if (tw->kind == DeskWinKind::Scrapbook && itemIdx == 5) {
                if (!scrapbookItems_.empty()) {
                    scrapbookIndex_ = std::clamp(scrapbookIndex_, 0, static_cast<int>(scrapbookItems_.size()) - 1);
                    scrapbookItems_.erase(scrapbookItems_.begin() + scrapbookIndex_);
                    if (scrapbookIndex_ >= static_cast<int>(scrapbookItems_.size()) && scrapbookIndex_ > 0) {
                        scrapbookIndex_--;
                    }
                    showToast("Cleared Scrapbook page.");
                }
            }
        }
    } else if (menuIdx == 3) { // View Menu
        if (itemIdx == 0 || itemIdx == 1) { // by Small Icon / by Icon
            listView_ = false;
            viewSmallIcons_ = (itemIdx == 0);
        } else if (itemIdx >= 2 && itemIdx <= 6) { // by Name / Size / Kind / Label / Date
            bool wasList = listView_;
            listView_ = true;
            FinderSortCol col = static_cast<FinderSortCol>(itemIdx - 2);
            if (col == FinderSortCol::Date) viewShowDate_ = true;
            if (wasList && finderSortCol_ == col) finderSortAsc_ = !finderSortAsc_;
            else { finderSortCol_ = col; finderSortAsc_ = (col != FinderSortCol::Date); } // Newest first by Date
        } else if (itemIdx == 8) { // Clean Up by Name
            cleanUpActiveFinderByName();
        } else if (itemIdx == 9) { // Clean Up Selection
            cleanUpActiveFinderSelection();
        }
        for (auto& w : windows_) {
            if (w.kind == DeskWinKind::FinderHD || w.kind == DeskWinKind::FinderVolume ||
                w.kind == DeskWinKind::FinderTrash) {
                setWindowScrollY(w, w.scrollY);
                setWindowScrollX(w, w.scrollX);
            }
        }
    } else if (menuIdx == 4) { // Label Menu (7 classic System 7.5.5 tint colors)
        if (itemIdx >= 0 && itemIdx < 8) {
            applyLabelToSelection(static_cast<uint8_t>(itemIdx));
        }
    } else if (menuIdx == 5) { // Special Menu
        if (itemIdx == 10) { // Start Screen Saver
            startScreenSaver();
        } else if (itemIdx == 11) { // Sleep
            enterSleep();
        } else if (itemIdx == 0) { // Clean Up Window
            if (auto* tw = topWindow(); tw && (tw->kind == DeskWinKind::FinderHD ||
                tw->kind == DeskWinKind::FinderVolume || tw->kind == DeskWinKind::FinderTrash)) {
                tw->scrollY = 0;
                tw->scrollX = 0;
                showToast("Window cleaned up.");
            } else {
                showToast("No Finder window active to clean up.");
            }
        } else if (itemIdx == 1) { // Clean Up Desktop
            repositionDesktopIconsForScreen();
            showToast("Desktop cleaned up.");
        } else if (itemIdx == 2) { // Empty Trash...
            requestEmptyTrash();
        } else if (itemIdx == 4) { // Restart...
            openOrFocusWindow(DeskWinKind::RestartConfirm, "Restart", defaultRectForKind(DeskWinKind::RestartConfirm));
        } else if (itemIdx == 5) { // Shut Down...
            openOrFocusWindow(DeskWinKind::ShutDownConfirm, "Shut Down", defaultRectForKind(DeskWinKind::ShutDownConfirm));
        } else if (itemIdx == 7) { // Eject (Cmd+E)
            ejectSelectedDisk();
        } else if (itemIdx == 8) { // Erase Disk...
            requestEraseSelectedDisk();
        }
    } else if (menuIdx == 6) { // Balloon Help (?) Menu
        if (itemIdx == 0) {
            showToast("Mac OS 7.5.5 Balloon Help: Point at any menu, icon, or window control.");
        } else if (itemIdx == 2) {
            balloonHelpEnabled_ = !balloonHelpEnabled_;
            showToast(balloonHelpEnabled_ ? "Balloon Help enabled." : "Balloon Help disabled.");
        } else if (itemIdx == 3) {
            showToast("Shortcuts: Cmd+I Info, Cmd+F Find, Cmd+N Folder, Cmd+O Open, Cmd+A All, Cmd+W Close");
        } else if (itemIdx == 5) {
            openMacintoshGuide();
        }
    } else if (menuIdx == 7) { // Application Menu
        if (itemIdx == 0) {
            setFinderWindowsVisible(finderHidden_);
        } else if (itemIdx == 1) {
            if (auto* tw = topWindow()) hideOtherWindows(tw->id);
        } else if (itemIdx == 2) {
            showAllWindows();
        } else if (itemIdx == 4) {
            setFinderWindowsVisible(true);
            for (int i = static_cast<int>(windows_.size()) - 1; i >= 0; --i) {
                auto k = windows_[i].kind;
                if (k == DeskWinKind::FinderHD || k == DeskWinKind::FinderVolume || k == DeskWinKind::FinderTrash) {
                    windows_[i].visible = true;
                    windows_[i].shaded = false;
                    bringToFront(windows_[i].id);
                    break;
                }
            }
        } else if (itemIdx == 5) {
            hideActiveWindow();
        } else if (itemIdx >= 6) {
            size_t wIdx = 0;
            for (auto& w : windows_) {
                if (w.kind == DeskWinKind::EmptyTrashConfirm) continue;
                if (static_cast<int>(6 + wIdx) == itemIdx) {
                    w.visible = true;
                    w.shaded = false;
                    if (w.kind == DeskWinKind::FinderHD || w.kind == DeskWinKind::FinderVolume ||
                        w.kind == DeskWinKind::FinderTrash) {
                        finderHidden_ = false;
                    }
                    bringToFront(w.id);
                    break;
                }
                wIdx++;
            }
        }
    }
}

static bool parseVolumeAliasTarget(const MacFileRecord& f, std::string& outVolName, std::string& outFileName) {
    static constexpr const char* kPrefix = "CMAC_ALIAS\n";
    if (f.fileType != fourCC("alis") &&
        (f.dataFork.size() < 11 || std::memcmp(f.dataFork.data(), kPrefix, 11) != 0)) {
        return false;
    }
    std::string body(reinterpret_cast<const char*>(f.dataFork.data()),
                     std::min<size_t>(f.dataFork.size(), 1024));
    outVolName.clear();
    outFileName.clear();
    size_t pos = 0;
    while (pos < body.size()) {
        size_t nl = body.find('\n', pos);
        std::string line = (nl == std::string::npos) ? body.substr(pos) : body.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("vol=", 0) == 0) outVolName = line.substr(4);
        else if (line.rfind("file=", 0) == 0) outFileName = line.substr(5);
        if (nl == std::string::npos) break;
        pos = nl + 1;
    }
    return !outFileName.empty();
}

static std::vector<uint8_t> buildVolumeAliasData(const std::string& volName, const std::string& fileName) {
    std::string s = "CMAC_ALIAS\nvol=" + volName + "\nfile=" + fileName + "\n";
    return std::vector<uint8_t>(s.begin(), s.end());
}

void MacDesktop::launchHDItem(const HDItem& item) {
    if (item.isFolder && item.folderId > 0) {
        openUserFolderById(item.folderId, item.name);
        return;
    }
    if (item.isFolder && item.actionId.rfind("folder:", 0) == 0) {
        openUserFolder(item.name);
        return;
    }
    // Resolve alias to its target cleanly!
    if (item.isAlias) {
        if (item.aliasTargetVolIdx >= 0 && item.aliasTargetVolIdx < static_cast<int>(mountedVolumes_.size())) {
            const auto& mv = mountedVolumes_[static_cast<size_t>(item.aliasTargetVolIdx)];
            for (const auto& f : mv.files) {
                if (f.name == item.aliasTargetVolFile) {
                    launchVolumeFile(f, &mv);
                    return;
                }
            }
        }
        if (!item.aliasTargetActionId.empty()) {
            for (const auto& cand : hdItems_) {
                if (!cand.isAlias && cand.actionId == item.aliasTargetActionId) {
                    launchHDItem(cand);
                    return;
                }
            }
            HDItem synthetic = item;
            synthetic.isAlias = false;
            synthetic.name = item.aliasTargetName.empty() ? item.name : item.aliasTargetName;
            synthetic.actionId = item.aliasTargetActionId;
            launchHDItem(synthetic);
            return;
        }
        showToast("The original item for '" + item.name + "' could not be found.");
        return;
    }

    if (item.actionId == "web_os") {
        webUrlInput_ = tb_.webEngine().currentUrl();
        openOrFocusWindow(DeskWinKind::WebBrowser, "MacWeb 7.5 (litehtml + QuickJS)", defaultRectForKind(DeskWinKind::WebBrowser));
        recordRecentApp({item.name, "hd", "web_os", -1, -1, -1});
    } else if (item.actionId == "macpaint") {
        openOrFocusWindow(DeskWinKind::MacPaint, "MacPaint", {52, 66, 266, 412});
        recordRecentApp({item.name, "hd", "macpaint", -1, -1, -1});
    } else if (item.actionId == "teachtext") {
        openOrFocusWindow(DeskWinKind::TeachText, "SimpleText - " + textDocTitle_, defaultRectForKind(DeskWinKind::TeachText));
        recordRecentApp({item.name, "hd", "teachtext", -1, -1, -1});
    } else if (item.actionId == "readme") {
        textDocTitle_ = item.name;
        openOrFocusWindow(DeskWinKind::TeachText, "SimpleText - " + item.name, defaultRectForKind(DeskWinKind::TeachText));
        recordRecentDoc({item.name, "hd", "readme", -1, -1, -1});
    } else if (item.actionId == "stickies") {
        openOrFocusWindow(DeskWinKind::Stickies, "Stickies", {96, 270, 244, 466});
        recordRecentApp({item.name, "hd", "stickies", -1, -1, -1});
    } else if (item.actionId == "controlpanel") {
        openOrFocusWindow(DeskWinKind::ControlPanel, "Control Panels", defaultRectForKind(DeskWinKind::ControlPanel));
        recordRecentApp({item.name, "hd", "controlpanel", -1, -1, -1});
    } else if (item.actionId == "sysfolder") {
        openOrFocusWindow(DeskWinKind::SystemFolder, "System Folder", defaultRectForKind(DeskWinKind::SystemFolder));
        recordRecentApp({item.name, "desk_win", "sysfolder", -1, -1, static_cast<int>(DeskWinKind::SystemFolder)});
    } else if (item.actionId == "launcher") {
        openOrFocusWindow(DeskWinKind::Launcher, "Launcher", defaultRectForKind(DeskWinKind::Launcher));
        recordRecentApp({item.name, "desk_win", "launcher", -1, -1, static_cast<int>(DeskWinKind::Launcher)});
    } else if (item.actionId.rfind("stdoc:", 0) == 0) {
        openSavedSimpleTextDoc(item.actionId.substr(6));
    } else if (item.actionId.rfind("bookmarks:", 0) == 0 && !lastExportedBookmarksHtml_.empty()) {
        openOrFocusWindow(DeskWinKind::WebBrowser, "MacWeb 7.5 (litehtml + QuickJS)", defaultRectForKind(DeskWinKind::WebBrowser));
        openWebGeneratedTab("about:bookmarks", lastExportedBookmarksHtml_);
    } else if (item.actionId.rfind("68k:", 0) == 0) {
        launchBuiltin68kApp(item.actionId.substr(4));
    } else if (item.actionId.rfind("ppc:", 0) == 0) {
        launchBuiltinPPCApp(item.actionId.substr(4));
    }
}

void MacDesktop::launchVolumeFile(const MacFileRecord& f, const MountedVolume* vol) {
    // Resolve volume aliases before app/text launch!
    {
        std::string targetVolName, targetFileName;
        if (parseVolumeAliasTarget(f, targetVolName, targetFileName)) {
            const MountedVolume* targetVol = vol;
            if (!targetVolName.empty()) {
                for (const auto& mv : mountedVolumes_) {
                    if (mv.name == targetVolName) { targetVol = &mv; break; }
                }
            }
            if (targetVol) {
                for (const auto& cand : targetVol->files) {
                    if (cand.name == targetFileName && cand.name != f.name) {
                        std::string dummyV, dummyF;
                        if (!parseVolumeAliasTarget(cand, dummyV, dummyF)) {
                            launchVolumeFile(cand, targetVol);
                            return;
                        }
                    }
                }
            }
            showToast("The original item '" + targetFileName + "' could not be found.");
            return;
        }
    }

    int volIdx = -1;
    int fileIdx = -1;
    if (vol) {
        for (size_t vi = 0; vi < mountedVolumes_.size(); ++vi) {
            if (&mountedVolumes_[vi] == vol || mountedVolumes_[vi].name == vol->name) {
                volIdx = static_cast<int>(vi);
                for (size_t fi = 0; fi < mountedVolumes_[vi].files.size(); ++fi) {
                    if (mountedVolumes_[vi].files[fi].name == f.name) { fileIdx = static_cast<int>(fi); break; }
                }
                break;
            }
        }
    }

    {
        std::string launchMsg;
        if (launchMacAppRecord(f, vol, launchMsg)) {
            recordRecentApp({f.name, "vol_file", f.name, volIdx, fileIdx, -1});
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
            desktopIcons_.push_back({mv.name, qd_.screenWidth() - 56, 98 + idx * 62, 2, idx, -1, false});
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
        textSelAnchor_ = 0;
        openOrFocusWindow(DeskWinKind::TeachText, "SimpleText - " + f.name, defaultRectForKind(DeskWinKind::TeachText));
        recordRecentDoc({f.name, "vol_file", f.name, volIdx, fileIdx, -1});
        return;
    }
    showToast("Cannot open " + f.name + " (no CODE or text data)");
}

int MacDesktop::hitTestFinderItem(const DeskWindow& w, int lx, int ly) const {
    int width = w.rect.width();
    if (!listView_) {
        std::vector<int> order = sortedFinderIndicesForWindow(w);
        int count = static_cast<int>(order.size());
        if (viewSmallIcons_) {
            int cols = std::max(1, (width - 20) / 146);
            for (int d = 0; d < count; ++d) {
                int col = d % cols;
                int row = d / cols;
                int ix = 12 + col * 146;
                int iy = 26 + row * 24 - w.scrollY;
                if (ly >= 20 && lx >= ix && lx <= ix + 140 && ly >= iy && ly <= iy + 20) {
                    return order[static_cast<size_t>(d)];
                }
            }
            return -1;
        }
        int cols = std::max(1, (width - 24) / 92);
        for (int d = 0; d < count; ++d) {
            int col = d % cols;
            int row = d / cols;
            int ix = 32 + col * 92;
            int iy = 30 + row * 64 - w.scrollY;
            if (ly >= 20 && lx >= ix - 20 && lx <= ix + 52 && ly >= iy && ly <= iy + 48) {
                return order[static_cast<size_t>(d)];
            }
        }
    } else if (ly >= 38) {
        auto rows = finderListRows(w);
        int row = (ly - 38 + w.scrollY) / 16;
        if (row >= 0 && row < static_cast<int>(rows.size())) {
            return rows[static_cast<size_t>(row)].itemIndex;
        }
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
                tw->selectedAll = false;
                tw->selectedItems.clear();
                tw->selectedItem = itemIdx;
                tw->selectedItems.insert(itemIdx);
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
            openGetInfoForSelection();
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
    idleTicks_ = 0;
    menuBlinkTicks_ = 0;
    if (sleeping_) {
        mousePos_ = {static_cast<int16_t>(y), static_cast<int16_t>(x)};
        wakeFromSleep();
        return;
    }
    if (screenSaverActive_) { // Any click wakes the Mac without passing the click through
        mousePos_ = {static_cast<int16_t>(y), static_cast<int16_t>(x)};
        stopScreenSaver();
        return;
    }
    mousePos_ = {static_cast<int16_t>(y), static_cast<int16_t>(x)};
    mouseDown_ = true;
    if (renameActive_) commitRename(); // Clicking elsewhere commits the inline rename

    if (shutDownScreen_) {
        int sw = qd_.screenWidth();
        int sh = qd_.screenHeight();
        int bw = 356, bh = 136;
        int bx = (sw - bw) / 2;
        int by = (sh - bh) / 2;
        MacRect rBtn = {static_cast<int16_t>(by + bh - 40), static_cast<int16_t>(bx + (bw - 98) / 2),
                        static_cast<int16_t>(by + bh - 14), static_cast<int16_t>(bx + (bw + 98) / 2)};
        if (rBtn.contains(x, y)) {
            performRestartWithChime();
        }
        return;
    }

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

    // 0.5 If a Control Strip upward popup menu is open, handle click or dismiss it
    if (openStripModuleIdx_ >= 0) {
        if (handleControlStripPopupClick(x, y)) {
            render();
            return;
        }
        if (handleControlStripClick(x, y)) {
            render();
            return;
        }
        openStripModuleIdx_ = -1;
        hoverStripPopupItem_ = -1;
        render();
        return;
    }

    // 0.55 If MacWeb History dropdown is open, handle click or dismiss it
    if (webHistoryOpen_) {
        if (!handleWebHistoryClick(x, y)) {
            webHistoryOpen_ = false;
            webHistoryHover_ = -1;
        }
        render();
        return;
    }

    // 0.6 If MacWeb Bookmarks dropdown is open, handle click or dismiss it
    if (webBookmarksOpen_) {
        if (handleWebBookmarksClick(x, y)) {
            render();
            return;
        }
        webBookmarksOpen_ = false;
        webBookmarkHover_ = -1;
        render();
        return;
    }

    // 1. Check Menu Bar click
    if (y < 20) {
        int sw = qd_.screenWidth();
        if (x >= sw - 44 && x < sw - 26) {
            openMenu_ = (openMenu_ == 6) ? -1 : 6;
            hoverMenuItem_ = -1;
            openSubmenu_ = -1;
            hoverSubmenuItem_ = -1;
            render();
            return;
        }
        if (x >= sw - 25) {
            openMenu_ = (openMenu_ == 7) ? -1 : 7;
            hoverMenuItem_ = -1;
            openSubmenu_ = -1;
            hoverSubmenuItem_ = -1;
            render();
            return;
        }
        // Interactive Mac OS 7.5.5 Menu Bar Clock: click toggles Time <-> Date!
        if (menuBarClockRect().contains(x, y)) {
            menuBarShowDate_ = !menuBarShowDate_;
            openMenu_ = -1;
            hoverMenuItem_ = -1;
            openSubmenu_ = -1;
            hoverSubmenuItem_ = -1;
            showToast(menuBarShowDate_ ? "Menu Bar Clock: showing Date." : "Menu Bar Clock: showing Time.");
            render();
            return;
        }
        auto menus = getMenus();
        int clicked = -1;
        for (size_t i = 0; i < 6 && i < menus.size(); ++i) {
            if (x >= menus[i].x && x < menus[i].x + menus[i].w) {
                clicked = static_cast<int>(i);
                break;
            }
        }
        openMenu_ = (clicked == openMenu_) ? -1 : clicked;
        hoverMenuItem_ = -1;
        openSubmenu_ = -1;
        hoverSubmenuItem_ = -1;
        render();
        return;
    }

    // 2. If a dropdown menu is open, check cascading submenu hit first, then main menu item hit
    if (openMenu_ >= 0) {
        if (openMenu_ == 0 && openSubmenu_ >= 0) {
            MacRect sr = activeSubmenuRect();
            if (!sr.empty() && sr.contains(x, y)) {
                int hitSub = (y - (sr.top + 2)) / 16;
                int chosenSub = openSubmenu_;
                openMenu_ = -1;
                hoverMenuItem_ = -1;
                openSubmenu_ = -1;
                hoverSubmenuItem_ = -1;
                executeSubmenuAction(chosenSub, hitSub);
                render();
                return;
            }
        }
        auto menus = getMenus();
        if (openMenu_ < static_cast<int>(menus.size())) {
            const auto& m = menus[openMenu_];
            MacRect dr = dropdownRectForMenu(m);
            int yy = dr.top + 2;
            int hitItem = -1;
            for (size_t i = 0; i < m.items.size(); ++i) {
                int ih = (m.items[i] == "-") ? 9 : 16;
                if (m.items[i] != "-" && x >= dr.left && x < dr.right && y >= yy && y < yy + ih) {
                    hitItem = static_cast<int>(i);
                    break;
                }
                yy += ih;
            }
            // Clicking Recent Applications / Recent Documents keeps Apple menu + submenu open!
            if (openMenu_ == 0 && (hitItem == 15 || hitItem == 16)) {
                openSubmenu_ = (hitItem == 15) ? 0 : 1;
                hoverMenuItem_ = hitItem;
                hoverSubmenuItem_ = -1;
                render();
                return;
            }
            int chosenMenu = openMenu_;
            openMenu_ = -1;
            hoverMenuItem_ = -1;
            openSubmenu_ = -1;
            hoverSubmenuItem_ = -1;
            if (hitItem >= 0 && menuBlink_ > 0) {
                // General Controls Menu Blinking: flash the chosen item 1..3 times
                int iy = dr.top + 2;
                for (int i = 0; i < hitItem; ++i) iy += (m.items[static_cast<size_t>(i)] == "-") ? 9 : 16;
                menuBlinkRect_ = {static_cast<int16_t>(iy), static_cast<int16_t>(dr.left + 1),
                                  static_cast<int16_t>(iy + 16), static_cast<int16_t>(dr.right - 1)};
                menuBlinkLabel_ = m.items[static_cast<size_t>(hitItem)];
                menuBlinkMenu_ = chosenMenu;
                menuBlinkItem_ = hitItem;
                menuBlinkTicks_ = menuBlink_ * 8;
            }
            if (hitItem >= 0) executeMenuAction(chosenMenu, hitItem);
        } else {
            openMenu_ = -1;
            hoverMenuItem_ = -1;
            openSubmenu_ = -1;
            hoverSubmenuItem_ = -1;
        }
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
                requestCloseWindow(wid);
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
                if (!extensionsOffBoot_ && isExtensionEnabled("windowshade")) {
                    // Iconic Mac OS 7.5.5 WindowShade: double-click title bar to roll up / unroll!
                    fw->shaded = !fw->shaded;
                    windowShadeSoundCount_++;
                    if (windowShadeSoundEnabled_) {
                        if (auto* aud = tb_.audio()) {
                            aud->playTone(fw->shaded ? 420.0f : 240.0f, 0.025f, 0.10f);
                            aud->playTone(fw->shaded ? 240.0f : 420.0f, 0.025f, 0.08f);
                        }
                    }
                    showToast(fw->shaded ? "WindowShade: collapsed window." : "WindowShade: expanded window.");
                } else {
                    showToast("WindowShade extension is disabled.");
                }
            } else {
                dragWinId_ = wid;
                dragOffX_ = x - fw->rect.left;
                dragOffY_ = y - fw->rect.top;
                dragOutlineActive_ = true;
                dragOutlineRect_ = fw->rect;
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
            case DeskWinKind::FinderTrash:
                handleFinderClick(*fw, lx, ly, shift, doubleClick);
                break;
            case DeskWinKind::MacPaint:
                handleMacPaintDown(*fw, lx, ly);
                break;
            case DeskWinKind::TeachText:
                handleTeachTextClick(*fw, lx, ly, shift, doubleClick);
                break;
            case DeskWinKind::Calculator:
                handleCalculatorClick(*fw, lx, ly);
                break;
            case DeskWinKind::Puzzle:
                handlePuzzleClick(*fw, lx, ly);
                break;
            case DeskWinKind::NotePad:
                handleNotePadClick(*fw, lx, ly, shift, doubleClick);
                break;
            case DeskWinKind::Stickies:
                handleStickiesClick(*fw, lx, ly, shift, doubleClick);
                break;
            case DeskWinKind::WebBrowser:
                handleWebBrowserClick(*fw, lx, ly, shift, doubleClick);
                break;
            case DeskWinKind::ControlPanel:
                handleControlPanelClick(*fw, lx, ly);
                break;
            case DeskWinKind::AboutMac:
                handleAboutClick(*fw, lx, ly);
                break;
            case DeskWinKind::GetInfo:
                handleGetInfoClick(*fw, lx, ly);
                break;
            case DeskWinKind::FindFile:
                handleFindFileClick(*fw, lx, ly, doubleClick);
                break;
            case DeskWinKind::EmptyTrashConfirm:
                handleEmptyTrashConfirmClick(*fw, lx, ly);
                break;
            case DeskWinKind::KeyCaps:
                handleKeyCapsClick(*fw, lx, ly);
                break;
            case DeskWinKind::AlarmClock:
                handleAlarmClockClick(*fw, lx, ly);
                break;
            case DeskWinKind::Scrapbook:
                handleScrapbookClick(*fw, lx, ly);
                break;
            case DeskWinKind::Chooser:
                handleChooserClick(*fw, lx, ly);
                break;
            case DeskWinKind::StickyCloseConfirm:
                handleStickyCloseConfirmClick(*fw, lx, ly);
                break;
            case DeskWinKind::RestartConfirm:
                handleRestartConfirmClick(*fw, lx, ly);
                break;
            case DeskWinKind::ShutDownConfirm:
                handleShutDownConfirmClick(*fw, lx, ly);
                break;
            case DeskWinKind::ExtensionsManager:
                handleExtensionsManagerClick(*fw, lx, ly);
                break;
            case DeskWinKind::SystemFolder:
                handleSystemFolderClick(*fw, lx, ly, doubleClick);
                break;
            case DeskWinKind::TextClipping:
                handleTextClippingClick(*fw, lx, ly);
                break;
            case DeskWinKind::AudioCDPlayer:
                handleAudioCDPlayerClick(*fw, lx, ly);
                break;
            case DeskWinKind::EraseDiskConfirm:
                handleEraseDiskConfirmClick(*fw, lx, ly);
                break;
            case DeskWinKind::JigsawPuzzle:
                handleJigsawPuzzleDown(*fw, lx, ly);
                break;
            case DeskWinKind::Launcher:
                handleLauncherClick(*fw, lx, ly);
                break;
            case DeskWinKind::SimpleSound:
                handleSimpleSoundClick(*fw, lx, ly);
                break;
            case DeskWinKind::DiskFirstAid:
                handleDiskFirstAidClick(*fw, lx, ly);
                break;
            case DeskWinKind::MapDA:
                handleMapClick(*fw, lx, ly);
                break;
            case DeskWinKind::MacGuide:
                handleMacGuideClick(*fw, lx, ly);
                break;
            case DeskWinKind::ScreenSaverCP:
                handleScreenSaverCPClick(*fw, lx, ly);
                break;
            case DeskWinKind::FinderFolder:
                handleUserFolderClick(*fw, lx, ly, doubleClick);
                break;
            case DeskWinKind::ScriptEditor:
                handleScriptEditorClick(*fw, lx, ly);
                break;
            case DeskWinKind::ScriptDialog:
                if (ly >= fw->rect.height() - 32) closeWindow(fw->id);
                break;
            case DeskWinKind::PageSetupDialog:
                handlePageSetupClick(*fw, lx, ly);
                break;
            case DeskWinKind::PrintDialog:
                handlePrintDialogClick(*fw, lx, ly);
                break;
            case DeskWinKind::PrintMonitor:
                handlePrintMonitorClick(*fw, lx, ly);
                break;
            case DeskWinKind::MouseKeyboardCP:
                handleMouseKeyboardClick(*fw, lx, ly);
                break;
            case DeskWinKind::SystemProfiler:
                handleSystemProfilerClick(*fw, lx, ly);
                break;
            case DeskWinKind::SharingSetup:
                handleSharingSetupClick(*fw, lx, ly);
                break;
            case DeskWinKind::EnergySaver:
                handleEnergySaverClick(*fw, lx, ly);
                break;
            case DeskWinKind::TcpIp:
                handleTcpIpClick(*fw, lx, ly);
                break;
            case DeskWinKind::LabelsCP:
                handleLabelsPanelClick(*fw, lx, ly);
                break;
            case DeskWinKind::NumbersCP:
                handleNumbersPanelClick(*fw, lx, ly);
                break;
            case DeskWinKind::StartupItems:
                handleStartupItemsClick(*fw, lx, ly);
                break;
            case DeskWinKind::ColorCP:
                handleColorPanelClick(*fw, lx, ly);
                break;
            case DeskWinKind::DesktopPatterns:
                handleDesktopPatternsClick(*fw, lx, ly);
                break;
            case DeskWinKind::SpeechCP:
                handleSpeechPanelClick(*fw, lx, ly);
                break;
            case DeskWinKind::AppleMenuOpt:
                handleAppleMenuOptionsClick(*fw, lx, ly);
                break;
            case DeskWinKind::EasyAccessCP:
                handleEasyAccessPanelClick(*fw, lx, ly);
                break;
            case DeskWinKind::FontSuitcase:
                handleFontSuitcaseClick(*fw, lx, ly);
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
                    openOrFocusWindow(DeskWinKind::FinderHD, "Macintosh HD", defaultRectForKind(DeskWinKind::FinderHD));
                } else if (ic.iconKind == 1) {
                    openOrFocusWindow(DeskWinKind::FinderTrash, "Trash", defaultRectForKind(DeskWinKind::FinderTrash));
                } else if (ic.iconKind == 2 && ic.volumeIndex >= 0 &&
                           ic.volumeIndex < static_cast<int>(mountedVolumes_.size())) {
                    if (mountedVolumes_[ic.volumeIndex].isHostBacked) {
                        std::string err;
                        HostVolume::refresh(mountedVolumes_[ic.volumeIndex], err);
                    }
                    openOrFocusWindow(DeskWinKind::FinderVolume, ic.label,
                                      defaultRectForKind(DeskWinKind::FinderVolume), ic.volumeIndex);
                } else if (ic.iconKind == 3 && ic.clippingId > 0) {
                    if (const auto* clip = findDesktopClipping(ic.clippingId)) {
                        DeskWindow* existing = nullptr;
                        for (auto& win : windows_) {
                            if (win.kind == DeskWinKind::TextClipping && win.clippingId == clip->id) {
                                win.visible = true;
                                win.shaded = false;
                                bringToFront(win.id);
                                existing = topWindow();
                                break;
                            }
                        }
                        if (!existing) {
                            DeskWindow nw;
                            nw.id = nextWinId_++;
                            nw.kind = DeskWinKind::TextClipping;
                            nw.title = clip->name;
                            nw.rect = defaultRectForKind(DeskWinKind::TextClipping);
                            nw.savedRect = nw.rect;
                            nw.visible = true;
                            nw.hasClose = true;
                            nw.clippingId = clip->id;
                            windows_.push_back(nw);
                        }
                    }
                }
            } else {
                dragIconIdx_ = static_cast<int>(i);
                dragOffX_ = x - ic.x;
                dragOffY_ = y - ic.y;
                dragIconStartX_ = x;
                dragIconStartY_ = y;
                dragIconOutlineX_ = ic.x;
                dragIconOutlineY_ = ic.y;
                dragIconOutlineActive_ = false;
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
    idleTicks_ = 0;
    if (sleeping_) return;
    if (screenSaverActive_) {
        int dx = x - screenSaverAnchor_.h;
        int dy = y - screenSaverAnchor_.v;
        if (screenSaverGrace_ > 0 || dx * dx + dy * dy < 16) return; // Ignore sub-4px jitter
        mousePos_ = {static_cast<int16_t>(y), static_cast<int16_t>(x)};
        stopScreenSaver();
        return;
    }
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

    if (webHistoryOpen_) {
        int newHov = webHistoryItemAt(x, y);
        if (newHov != webHistoryHover_) {
            webHistoryHover_ = newHov;
            render();
        }
        return;
    }

    if (webBookmarksOpen_) {
        MacRect br = webBookmarksDropdownRect();
        int newHov = -1;
        if (!br.empty() && br.contains(x, y)) {
            int yy = br.top + 2;
            if (y >= yy && y < yy + 16) {
                newHov = 0;
            } else {
                yy += 16 + 9; // + item 0 + separator
                bool hitBm = false;
                for (size_t i = 0; i < webBookmarks_.size(); ++i) {
                    if (y >= yy && y < yy + 16) {
                        newHov = static_cast<int>(i) + 2;
                        hitBm = true;
                        break;
                    }
                    yy += 16;
                }
                if (!hitBm) {
                    yy += 9; // bottom separator
                    if (y >= yy && y < yy + 16) newHov = 1000;
                    else if (y >= yy + 16 && y < yy + 32) newHov = 1001;
                }
            }
        }
        if (newHov != webBookmarkHover_) {
            webBookmarkHover_ = newHov;
            render();
        }
        return;
    }

    if (openStripModuleIdx_ >= 0) {
        MacRect pr = activeStripPopupRect();
        int newHov = -1;
        if (!pr.empty() && pr.contains(x, y)) {
            auto mods = visibleControlStripModuleIds();
            if (openStripModuleIdx_ < static_cast<int>(mods.size())) {
                auto items = stripPopupItemsForModule(mods[static_cast<size_t>(openStripModuleIdx_)]);
                int yy = pr.top + 2;
                for (size_t i = 0; i < items.size(); ++i) {
                    int ih = items[i].separator ? 9 : 16;
                    if (!items[i].separator && y >= yy && y < yy + ih) {
                        newHov = static_cast<int>(i);
                        break;
                    }
                    yy += ih;
                }
            }
        }
        if (newHov != hoverStripPopupItem_) {
            hoverStripPopupItem_ = newHov;
            render();
        }
        return;
    }

    if (openMenu_ >= 0) {
        if (openMenu_ == 0 && openSubmenu_ >= 0) {
            MacRect sr = activeSubmenuRect();
            if (!sr.empty() && sr.contains(x, y)) {
                auto labels = activeSubmenuLabels();
                int idx = (y - (sr.top + 2)) / 16;
                hoverSubmenuItem_ = (idx >= 0 && idx < static_cast<int>(labels.size())) ? idx : -1;
                render();
                return;
            }
            hoverSubmenuItem_ = -1;
        }
        auto menus = getMenus();
        if (openMenu_ < static_cast<int>(menus.size())) {
            const auto& m = menus[openMenu_];
            MacRect dr = dropdownRectForMenu(m);
            int yy = dr.top + 2;
            hoverMenuItem_ = -1;
            for (size_t i = 0; i < m.items.size(); ++i) {
                int ih = (m.items[i] == "-") ? 9 : 16;
                if (m.items[i] != "-" && x >= dr.left && x < dr.right && y >= yy && y < yy + ih) {
                    hoverMenuItem_ = static_cast<int>(i);
                    break;
                }
                yy += ih;
            }
            if (openMenu_ == 0) {
                if (appleSubmenus_ && hoverMenuItem_ == 15) { openSubmenu_ = 0; hoverSubmenuItem_ = -1; }
                else if (appleSubmenus_ && hoverMenuItem_ == 16) { openSubmenu_ = 1; hoverSubmenuItem_ = -1; }
                else if (dr.contains(x, y)) { openSubmenu_ = -1; hoverSubmenuItem_ = -1; }
            }
        }
        render();
        return;
    }

    if (dragAlertVolSlider_ && buttonDown) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::ControlPanel && controlPanelTab_ == 1) {
            updateControlPanelAlertVolumeAt(x - tw->rect.left);
            render();
        }
        return;
    }

    if (dragSpeechRateSlider_ && buttonDown) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::SpeechCP) {
            updateSpeechRateSliderAt(x - tw->rect.left);
            render();
        }
        return;
    }

    if (dragPatternEditor_ && buttonDown) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::ControlPanel && controlPanelTab_ == 0) {
            int lx = x - tw->rect.left;
            int ly = y - tw->rect.top;
            if (lx >= 14 && lx < 94 && ly >= 116 && ly < 196) {
                int col = (lx - 14) / 10;
                int row = (ly - 116) / 10;
                uint8_t mask = static_cast<uint8_t>(0x80u >> col);
                if (dragPatternDrawBit_) customDesktopPattern_[static_cast<size_t>(row)] |= mask;
                else customDesktopPattern_[static_cast<size_t>(row)] &= static_cast<uint8_t>(~mask);
                useCustomDesktopPattern_ = true;
                useDesktopPatternPreset_ = false;
                mem_.writeBytes(lm::DeskPattern, customDesktopPattern_.data(), 8);
                render();
            }
        }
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
            dragOutlineActive_ = true;
            dragOutlineRect_ = {static_cast<int16_t>(ny), static_cast<int16_t>(nx),
                                static_cast<int16_t>(ny + wh), static_cast<int16_t>(nx + ww)};
            render();
        }
        return;
    }

    if (webUrlSelecting_ && buttonDown) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::WebBrowser && !tw->shaded) {
            int lx = x - tw->rect.left;
            size_t nc = hitTestSingleLineField(webUrlInput_, lx, 8, webUrlViewStart_);
            if (nc != webUrlCursor_) {
                webUrlCursor_ = nc;
                render();
            }
        }
        return;
    }

    if (webFindSelecting_ && buttonDown) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::WebBrowser && !tw->shaded && webFindOpen_) {
            int lx = x - tw->rect.left;
            size_t nc = hitTestSingleLineField(webFindInput_, lx, 40, webFindViewStart_);
            if (nc != webFindCursor_) {
                webFindCursor_ = nc;
                render();
            }
        }
        return;
    }

    if (webSelecting_ && buttonDown) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::WebBrowser && !tw->shaded) {
            int vx = (x - tw->rect.left) - webLastVp_.left;
            int vy = (y - tw->rect.top) - webLastVp_.top;
            if (tb_.webEngine().updateTextSelection(vx, vy)) {
                render();
            }
        }
        return;
    }

    if (textSelecting_ && buttonDown) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::TeachText && !tw->shaded) {
            int lx = x - tw->rect.left;
            int ly = y - tw->rect.top;
            int maxX = tw->rect.width() - 24;
            size_t nc = hitTestTextCursor(textDoc_, lx, ly, textFont_, 24, maxX, tw->scrollY);
            if (nc != textCursor_) {
                textCursor_ = nc;
                render();
            }
        }
        return;
    }

    if (stickySelecting_ && buttonDown) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::Stickies && !tw->shaded) {
            if (auto* sn = stickyNoteForWindow(*tw)) {
                int lx = x - tw->rect.left;
                int ly = y - tw->rect.top;
                int width = tw->rect.width() - 14;
                size_t nc = hitTestTextCursor(sn->text, lx, ly, FONT_GENEVA, 16, width - 8, tw->scrollY);
                if (nc != sn->cursor) {
                    sn->cursor = nc;
                    render();
                }
            }
        }
        return;
    }

    if (marqueeWinId_ >= 0 && buttonDown) {
        if (auto* w = findWindowById(marqueeWinId_)) {
            int lx = std::clamp(x - w->rect.left, 1, std::max(1, w->rect.width() - 17));
            int minLy = listView_ ? 38 : 20;
            int ly = std::clamp(y - w->rect.top, minLy, std::max(minLy, w->rect.height() - 17));
            marqueeCurX_ = lx;
            marqueeCurY_ = ly;
            if (marqueeActive_ || std::abs(lx - marqueeStartX_) + std::abs(ly - marqueeStartY_) >= 3) {
                marqueeActive_ = true;
                updateMarqueeSelection(*w);
                render();
            }
        }
        return;
    }

    if (noteSelecting_ && buttonDown) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::NotePad && !tw->shaded) {
            int lx = x - tw->rect.left;
            int ly = y - tw->rect.top;
            size_t nc = hitTestTextCursor(notePages_[notePage_], lx, ly, FONT_GENEVA, 16, tw->rect.width() - 8, 0);
            if (nc != noteCursors_[notePage_]) {
                noteCursors_[notePage_] = nc;
                render();
            }
        }
        return;
    }

    if (folderDragWin_ >= 0 && folderDragIdx_ >= 0 && buttonDown) {
        int dx = std::abs(x - folderDragStartX_);
        int dy = std::abs(y - folderDragStartY_);
        if (folderDragActive_ || dx + dy >= 6) {
            folderDragActive_ = true;
            render();
        }
        return;
    }

    if (dragFinderWinId_ >= 0 && dragFinderItemIdx_ >= 0 && buttonDown) {
        int dx = std::abs(x - dragFinderStartX_);
        int dy = std::abs(y - dragFinderStartY_);
        if (dragFinderActive_ || dx + dy >= 6) {
            dragFinderActive_ = true;
            render();
        }
        return;
    }

    if (dragIconIdx_ >= 0 && buttonDown && dragIconIdx_ < static_cast<int>(desktopIcons_.size())) {
        int dx = std::abs(x - dragIconStartX_);
        int dy = std::abs(y - dragIconStartY_);
        if (dragIconOutlineActive_ || dx + dy >= 3) {
            dragIconOutlineActive_ = true;
            int rawX = std::clamp(x - dragOffX_, 8, qd_.screenWidth() - 40);
            int rawY = std::clamp(y - dragOffY_, 26, qd_.screenHeight() - 48);
            if (viewSnapToGrid_) {
                rawX = std::clamp(16 + ((rawX - 16 + 32) / 64) * 64, 16, qd_.screenWidth() - 48);
                rawY = std::clamp(34 + ((rawY - 34 + 32) / 64) * 64, 34, qd_.screenHeight() - 60);
            }
            dragIconOutlineX_ = rawX;
            dragIconOutlineY_ = rawY;
            render();
        }
        return;
    }

    if (paintDrawing_ && buttonDown) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::MacPaint) {
            handleMacPaintDrag(*tw, x - tw->rect.left, y - tw->rect.top);
            dirty_ = true;
        }
    }

    if (jigsawDragPieceIdx_ >= 0 && buttonDown) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::JigsawPuzzle && !tw->shaded) {
            handleJigsawPuzzleDrag(*tw, x - tw->rect.left, y - tw->rect.top);
            render();
            return;
        }
    }

    // Embedded MacWeb hover link preview & selectable-text I-beam detection
    if (!buttonDown) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::WebBrowser && !tw->shaded &&
            tw->rect.contains(x, y) && !webLastVp_.empty()) {
            int lx = x - tw->rect.left;
            int ly = y - tw->rect.top;
            if (webLastVp_.contains(lx, ly)) {
                if (tb_.webEngine().handleMouseMove(lx - webLastVp_.left, ly - webLastVp_.top, webLastVp_, false)) {
                    dirty_ = true;
                }
            }
        }
    }

    if (balloonHelpEnabled_) {
        dirty_ = true;
    }
}

void MacDesktop::onMouseUp(int x, int y) {
    idleTicks_ = 0;
    if (sleeping_ || screenSaverActive_) return;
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

    bool needRedraw = false;
    if (dragWinId_ >= 0 && dragOutlineActive_) {
        if (auto* w = findWindowById(dragWinId_)) {
            if (w->rect.left != dragOutlineRect_.left || w->rect.top != dragOutlineRect_.top) {
                w->rect = dragOutlineRect_;
                w->zoomed = false;
            }
        }
        needRedraw = true;
    }
    if (resizeWinId_ >= 0) {
        needRedraw = true;
    }
    if (webSelecting_) {
        tb_.webEngine().endTextSelection();
        webSelecting_ = false;
        needRedraw = true;
    }
    webUrlSelecting_ = false;
    webFindSelecting_ = false;
    textSelecting_ = false;
    stickySelecting_ = false;
    noteSelecting_ = false;

    if (marqueeWinId_ >= 0) {
        if (marqueeActive_) needRedraw = true;
        marqueeWinId_ = -1;
        marqueeActive_ = false;
    }

    if (dragFinderActive_ && dragFinderWinId_ >= 0 && dragFinderItemIdx_ >= 0) {
        // Drop onto an open user folder window, or onto a closed user folder icon in Macintosh HD
        bool filed = false;
        if (auto* src = findWindowById(dragFinderWinId_); src && src->kind == DeskWinKind::FinderHD) {
            const DeskWindow* target = nullptr;
            for (int i = static_cast<int>(windows_.size()) - 1; i >= 0; --i) {
                const auto& cw = windows_[static_cast<size_t>(i)];
                MacRect full = {static_cast<int16_t>(cw.rect.top - 19), cw.rect.left, cw.rect.bottom, cw.rect.right};
                if (cw.visible && !cw.shaded && full.contains(x, y)) { target = &cw; break; }
            }
            if (target && target->kind == DeskWinKind::FinderFolder) {
                filed = moveHDItemIntoFolder(dragFinderItemIdx_, target->volumeIndex);
            } else if (target && target->kind == DeskWinKind::FinderHD && target->id == src->id) {
                int hit = hitTestFinderItem(*src, x - src->rect.left, y - src->rect.top);
                if (hit >= 0 && hit != dragFinderItemIdx_ && hit < static_cast<int>(hdItems_.size()) &&
                    hdItems_[static_cast<size_t>(hit)].folderId > 0) {
                    filed = moveHDItemIntoFolder(dragFinderItemIdx_, hdItems_[static_cast<size_t>(hit)].folderId);
                }
            }
        }
        if (!filed && isPointOverTrash(x, y)) {
            if (auto* w = findWindowById(dragFinderWinId_)) {
                if (selectedFinderItemCount(*w) > 1 && isFinderItemSelected(*w, dragFinderItemIdx_)) {
                    moveSelectedFinderItemsToTrash(*w);
                } else {
                    moveFinderItemToTrash(*w, dragFinderItemIdx_);
                }
            }
        }
        dragFinderWinId_ = -1;
        dragFinderItemIdx_ = -1;
        dragFinderActive_ = false;
        needRedraw = true;
    } else {
        dragFinderWinId_ = -1;
        dragFinderItemIdx_ = -1;
        dragFinderActive_ = false;
    }

    // Nested user folder item drag: drop into Trash, Macintosh HD, another folder, or a folder icon
    if (folderDragWin_ >= 0) {
        if (folderDragActive_) {
            int srcFid = -1;
            if (auto* sw = findWindowById(folderDragWin_)) srcFid = sw->volumeIndex;
            if (srcFid > 0) {
                const DeskWindow* target = nullptr;
                for (int i = static_cast<int>(windows_.size()) - 1; i >= 0; --i) {
                    const auto& cw = windows_[static_cast<size_t>(i)];
                    MacRect full = {static_cast<int16_t>(cw.rect.top - 19), cw.rect.left, cw.rect.bottom, cw.rect.right};
                    if (cw.visible && !cw.shaded && full.contains(x, y)) { target = &cw; break; }
                }
                if (isPointOverTrash(x, y)) {
                    moveFolderItemToTrash(srcFid, folderDragIdx_);
                } else if (target && target->kind == DeskWinKind::FinderHD) {
                    int hit = hitTestFinderItem(*target, x - target->rect.left, y - target->rect.top);
                    int dest = (hit >= 0 && hit < static_cast<int>(hdItems_.size()) && hdItems_[static_cast<size_t>(hit)].folderId > 0)
                                   ? hdItems_[static_cast<size_t>(hit)].folderId : 0;
                    moveFolderItemOut(srcFid, folderDragIdx_, dest);
                } else if (target && target->kind == DeskWinKind::FinderFolder && target->volumeIndex != srcFid) {
                    moveFolderItemOut(srcFid, folderDragIdx_, target->volumeIndex);
                } else if (target && target->kind == DeskWinKind::FinderFolder) {
                    int hit = hitTestUserFolderItem(*target, x - target->rect.left, y - target->rect.top);
                    const auto* items = folderItems(srcFid);
                    if (items && hit >= 0 && hit != folderDragIdx_ && hit < static_cast<int>(items->size()) &&
                        (*items)[static_cast<size_t>(hit)].folderId > 0) {
                        moveFolderItemOut(srcFid, folderDragIdx_, (*items)[static_cast<size_t>(hit)].folderId);
                    }
                }
            }
            needRedraw = true;
        }
        folderDragWin_ = -1;
        folderDragIdx_ = -1;
        folderDragActive_ = false;
    }

    // Classic Mac OS: dropping a desktop icon commits its dotted outline position (or ejects disk / trashes clipping!)
    if (dragIconIdx_ >= 0 && dragIconIdx_ < static_cast<int>(desktopIcons_.size()) && dragIconOutlineActive_ &&
        desktopIcons_[dragIconIdx_].iconKind == 3) {
        // Desktop Text Clipping dropped into an open user folder window -> filed inside the folder
        const DeskWindow* target = nullptr;
        for (int i = static_cast<int>(windows_.size()) - 1; i >= 0; --i) {
            const auto& cw = windows_[static_cast<size_t>(i)];
            MacRect full = {static_cast<int16_t>(cw.rect.top - 19), cw.rect.left, cw.rect.bottom, cw.rect.right};
            if (cw.visible && !cw.shaded && full.contains(x, y)) { target = &cw; break; }
        }
        if (target && target->kind == DeskWinKind::FinderFolder && folderItems(target->volumeIndex)) {
            int clipId = desktopIcons_[dragIconIdx_].clippingId;
            if (const auto* cl = findDesktopClipping(clipId)) {
                HDItem it;
                it.name = cl->name;
                it.iconType = 2;
                it.actionId = "clipping:" + cl->name;
                it.fileType = fourCC("clpt");
                it.creator = fourCC("MACS");
                it.sizeBytes = static_cast<uint32_t>(cl->text.size());
                it.userCreated = true;
                it.clippingText = cl->text;
                folderItems(target->volumeIndex)->push_back(std::move(it));
                windows_.erase(std::remove_if(windows_.begin(), windows_.end(),
                    [clipId](const DeskWindow& win) { return win.kind == DeskWinKind::TextClipping && win.clippingId == clipId; }),
                    windows_.end());
                showToast("Filed clipping '" + cl->name + "' into folder.");
                desktopClippings_.erase(std::remove_if(desktopClippings_.begin(), desktopClippings_.end(),
                    [clipId](const DesktopClipping& c) { return c.id == clipId; }), desktopClippings_.end());
                desktopIcons_.erase(desktopIcons_.begin() + dragIconIdx_);
            }
            dragIconIdx_ = -1;
            dragIconOutlineActive_ = false;
            needRedraw = true;
        }
    }

    // Classic Mac OS: dropping a desktop icon commits its dotted outline position (or ejects disk / trashes clipping!)
    if (dragIconIdx_ >= 0 && dragIconIdx_ < static_cast<int>(desktopIcons_.size())) {
        if (dragIconOutlineActive_) {
            if (desktopIcons_[dragIconIdx_].iconKind == 2 && isPointOverTrash(x, y)) {
                int volIdx = desktopIcons_[dragIconIdx_].volumeIndex;
                dragIconIdx_ = -1;
                dragIconOutlineActive_ = false;
                ejectVolume(volIdx);
                needRedraw = true;
            } else if (desktopIcons_[dragIconIdx_].iconKind == 3 && isPointOverTrash(x, y)) {
                std::string mkey = metaKeyForDesktopIcon(dragIconIdx_);
                if (itemLocked(mkey)) {
                    showToast("Cannot move locked clipping '" + desktopIcons_[dragIconIdx_].label + "' to Trash.");
                } else {
                    int clipId = desktopIcons_[dragIconIdx_].clippingId;
                    std::string clipName = desktopIcons_[dragIconIdx_].label;
                    uint32_t sz = 0;
                    if (const auto* cl = findDesktopClipping(clipId)) {
                        sz = static_cast<uint32_t>(cl->text.size());
                    }
                    TrashedItem ti;
                    ti.name = clipName;
                    ti.iconType = 2;
                    ti.fileType = fourCC("clpt");
                    ti.creator = fourCC("MACS");
                    ti.sizeBytes = sz;
                    ti.origWhere = "Desktop";
                    trashItems_.push_back(std::move(ti));
                    windows_.erase(std::remove_if(windows_.begin(), windows_.end(),
                        [clipId](const DeskWindow& win) {
                            return win.kind == DeskWinKind::TextClipping && win.clippingId == clipId;
                        }), windows_.end());
                    desktopClippings_.erase(std::remove_if(desktopClippings_.begin(), desktopClippings_.end(),
                        [clipId](const DesktopClipping& c) { return c.id == clipId; }), desktopClippings_.end());
                    desktopIcons_.erase(desktopIcons_.begin() + dragIconIdx_);
                    showToast("Moved '" + clipName + "' to Trash.");
                }
                dragIconIdx_ = -1;
                dragIconOutlineActive_ = false;
                needRedraw = true;
            } else {
                desktopIcons_[dragIconIdx_].x = dragIconOutlineX_;
                desktopIcons_[dragIconIdx_].y = dragIconOutlineY_;
                needRedraw = true;
            }
        }
    }

    if (paintDrawing_) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::MacPaint) {
            handleMacPaintUp(*tw, x - tw->rect.left, y - tw->rect.top);
            needRedraw = true;
        }
        paintDrawing_ = false;
    }
    if (jigsawDragPieceIdx_ >= 0) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::JigsawPuzzle) {
            handleJigsawPuzzleUp(*tw, x - tw->rect.left, y - tw->rect.top);
            needRedraw = true;
        }
        jigsawDragPieceIdx_ = -1;
    }
    dragWinId_ = -1;
    dragOffX_ = 0;
    dragOffY_ = 0;
    dragOutlineActive_ = false;
    dragOutlineRect_ = MacRect{};
    resizeWinId_ = -1;
    resizeOffX_ = 0;
    resizeOffY_ = 0;
    dragIconIdx_ = -1;
    dragIconOutlineActive_ = false;
    dragAlertVolSlider_ = false;
    dragSpeechRateSlider_ = false;
    dragPatternEditor_ = false;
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

    if (needRedraw) render();
}

void MacDesktop::onMouseWheel(int deltaY) {
    if (ppcTb_.isAppRunning()) {
        ppcTb_.postMouseWheel(deltaY);
        return;
    }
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
    idleTicks_ = 0;
    menuBlinkTicks_ = 0;
    if (sleeping_) {
        wakeFromSleep();
        return;
    }
    if (screenSaverActive_) {
        stopScreenSaver();
        return;
    }
    if (renameActive_) { // Inline Finder rename captures the keyboard
        if (ascii == '\r' || ascii == '\n' || ascii == 3) commitRename();
        else if (ascii == 27) cancelRename();
        else if (ascii == 8) { if (!renameBuffer_.empty()) renameBuffer_.pop_back(); }
        else if (!cmd && ascii >= 32 && ascii < 127 && ascii != ':' && renameBuffer_.size() < 31) {
            renameBuffer_.push_back(static_cast<char>(ascii));
        }
        render();
        return;
    }
    if (shutDownScreen_) {
        if (ascii == '\r' || ascii == '\n' || ascii == ' ') {
            performRestartWithChime();
        }
        return;
    }

    if (bootPhase_ < 2) {
        if (shift && (ascii == 0 || macKeyCode == 0x38)) {
            extensionsOffBoot_ = true;
            bootExtShownCount_ = 0;
            render();
            return;
        }
        bootPhase_ = 2;
        render();
        return;
    }

    // Easy Access: Sticky Keys latches bare Shift/Cmd and applies to the next keystroke
    if (stickyKeys_) {
        if (ascii == 0 && (macKeyCode == 0x38 || macKeyCode == 0x3C)) {
            stickyShiftLatched_ = !stickyShiftLatched_;
            render();
            return;
        }
        if (ascii == 0 && macKeyCode == 0x37) {
            stickyCmdLatched_ = !stickyCmdLatched_;
            render();
            return;
        }
        if (stickyShiftLatched_ || stickyCmdLatched_) {
            shift = shift || stickyShiftLatched_;
            cmd = cmd || stickyCmdLatched_;
            stickyShiftLatched_ = false;
            stickyCmdLatched_ = false;
        }
    }

    // Easy Access: Slow Keys filters accidental rapid duplicate key bounce
    if (slowKeys_ && ascii != 0) {
        if (slowKeysCooldown_ > 0 && macKeyCode == slowKeysLastCode_) {
            return;
        }
        slowKeysLastCode_ = macKeyCode;
        slowKeysCooldown_ = 4;
    }

    // Easy Access: Mouse Keys moves pointer with numeric keypad keys
    if (mouseKeys_ && !cmd) {
        int step = shift ? 16 : 8;
        int dx = 0, dy = 0;
        bool handled = true;
        if (macKeyCode == 0x5B) dy = -step;
        else if (macKeyCode == 0x54) dy = step;
        else if (macKeyCode == 0x56) dx = -step;
        else if (macKeyCode == 0x58) dx = step;
        else if (macKeyCode == 0x59) { dx = -step; dy = -step; }
        else if (macKeyCode == 0x5C) { dx = step; dy = -step; }
        else if (macKeyCode == 0x53) { dx = -step; dy = step; }
        else if (macKeyCode == 0x55) { dx = step; dy = step; }
        else if (macKeyCode == 0x57) {
            onMouseDown(mousePos_.h, mousePos_.v, shift, false, false);
            onMouseUp(mousePos_.h, mousePos_.v);
            return;
        } else {
            handled = false;
        }
        if (handled) {
            int nx = std::clamp(static_cast<int>(mousePos_.h) + dx, 0, qd_.screenWidth() - 1);
            int ny = std::clamp(static_cast<int>(mousePos_.v) + dy, 0, qd_.screenHeight() - 1);
            onMouseMove(nx, ny, false);
            render();
            return;
        }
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

    if (cmd && (ascii == '`' || ascii == '~')) {
        if (windows_.size() > 1) {
            cycleWindows(!shift);
            render();
        }
        return;
    }
    if (cmd && (ascii == 's' || ascii == 'S') && !shift) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::TeachText && !tw->shaded) {
            if (!textDocHostPath_.empty()) {
                std::string statusMsg;
                saveCurrentTextDocument(statusMsg);
            } else {
                saveSimpleTextToHD();
            }
            render();
            return;
        }
    }
    if (cmd && shift && (ascii == 't' || ascii == 'T')) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::WebBrowser && !tw->shaded) {
            reopenClosedWebTab();
            render();
            return;
        }
    }
    if (cmd && (ascii == 'y' || ascii == 'Y')) {
        putAwaySelectedTrash();
        render();
        return;
    }
    if (cmd && (ascii == 't' || ascii == 'T')) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::WebBrowser && !tw->shaded) {
            newWebTab("about:home");
            webUrlFocused_ = true;
            webUrlSelAnchor_ = 0;
            webUrlCursor_ = webUrlInput_.size();
            render();
            return;
        }
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::Calculator && !tw->shaded) {
            toggleCalculatorTape();
            render();
            return;
        }
    }
    if (cmd && (ascii == ']' || ascii == '[')) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::WebBrowser && !tw->shaded && webTabs_.size() > 1) {
            int n = static_cast<int>(webTabs_.size());
            int nextIdx = (ascii == ']') ? ((activeWebTab_ + 1) % n) : ((activeWebTab_ + n - 1) % n);
            switchWebTab(nextIdx);
            render();
            return;
        }
    }
    if (cmd && (ascii == 'w' || ascii == 'W')) {
        if (auto* tw = topWindow()) {
            if (tw->kind == DeskWinKind::WebBrowser && !tw->shaded && webTabs_.size() > 1) {
                closeWebTab(activeWebTab_);
            } else {
                requestCloseWindow(tw->id);
            }
        }
        render();
        return;
    }
    if (cmd && (ascii == '?' || (ascii == '/' && shift))) {
        openMacintoshGuide();
        render();
        return;
    }
    if (cmd && (ascii == 'u' || ascii == 'U')) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::WebBrowser && !tw->shaded) {
            openWebViewSource();
            render();
            return;
        }
    }
    if (cmd && (ascii == 'p' || ascii == 'P')) {
        openPrintDialog();
        render();
        return;
    }
    if (cmd && shift && (ascii == 'i' || ascii == 'I')) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::WebBrowser && !tw->shaded) {
            setWebLoadImages(!tb_.webEngine().loadImages());
            render();
            return;
        }
    }
    if (cmd && (ascii == 'i' || ascii == 'I')) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::WebBrowser && !tw->shaded) {
            openWebPageInfo();
            render();
            return;
        }
        openGetInfoForSelection();
        render();
        return;
    }
    if (cmd && (ascii == 'z' || ascii == 'Z')) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::MacPaint && !tw->shaded) {
            paintUndoSwap();
            render();
            return;
        }
    }
    if (cmd && (ascii == 'r' || ascii == 'R' || ascii == 'k' || ascii == 'K') && !shift) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::ScriptEditor && !tw->shaded) {
            if (ascii == 'r' || ascii == 'R') runScript();
            else checkScriptSyntax();
            render();
            return;
        }
    }
    if (cmd && (ascii == 'n' || ascii == 'N')) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::FinderFolder && !tw->shaded) {
            createNewFolderInActiveFinder();
            render();
            return;
        }
    }
    if (cmd && (ascii == 'o' || ascii == 'O' || ascii == 8)) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::FinderFolder && !tw->shaded && tw->selectedItem >= 0) {
            int fid = tw->volumeIndex;
            int sel = tw->selectedItem;
            if (ascii == 8) {
                moveFolderItemToTrash(fid, sel);
            } else if (const auto* items = folderItems(fid); items && sel < static_cast<int>(items->size())) {
                HDItem it = (*items)[static_cast<size_t>(sel)];
                if (it.folderId > 0) openUserFolderById(it.folderId, it.name);
                else if (!it.clippingText.empty()) showToast("Clipping '" + it.name + "': " + it.clippingText.substr(0, 60));
                else launchHDItem(it);
            }
            render();
            return;
        }
    }
    if (cmd && (ascii == 'j' || ascii == 'J')) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::TeachText && !tw->shaded) {
            speakSimpleText();
            render();
            return;
        }
    }
    if (cmd && (ascii == 'f' || ascii == 'F')) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::TeachText && !tw->shaded) {
            openTextFind();
            render();
            return;
        }
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::WebBrowser && !tw->shaded) {
            webFindOpen_ = true;
            webFindFocused_ = true;
            webUrlFocused_ = false;
            tb_.webEngine().blurFocusedInput();
            webFindSelAnchor_ = 0;
            webFindCursor_ = webFindInput_.size();
            if (!webFindInput_.empty()) tb_.webEngine().findInPage(webFindInput_);
            render();
            return;
        }
        openFindFile();
        render();
        return;
    }
    if (cmd && (ascii == 'g' || ascii == 'G')) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::TeachText && !tw->shaded && !textFindQuery_.empty()) {
            textFindNext(shift);
            render();
            return;
        }
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::WebBrowser && !tw->shaded) {
            if (shift) tb_.webEngine().findPrev();
            else tb_.webEngine().findNext();
            render();
            return;
        }
    }
    if (cmd && (ascii == 'l' || ascii == 'L')) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::WebBrowser && !tw->shaded) {
            webFindFocused_ = false;
            tb_.webEngine().blurFocusedInput();
            webUrlFocused_ = true;
            webUrlSelAnchor_ = 0;
            webUrlCursor_ = webUrlInput_.size();
            render();
            return;
        }
    }
    if (cmd && (ascii == 'o' || ascii == 'O')) {
        openSelectedInFinderOrDesktop();
        render();
        return;
    }
    if (cmd && (ascii == 'n' || ascii == 'N')) {
        createNewFolderInActiveFinder();
        render();
        return;
    }
    if (cmd && ascii >= '1' && ascii <= '8') {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::WebBrowser && !tw->shaded) {
            int idx = ascii - '1';
            if (idx < static_cast<int>(webTabs_.size())) {
                switchWebTab(idx);
                render();
                return;
            }
        }
    }
    if (cmd && shift && (ascii == 'd' || ascii == 'D')) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::WebBrowser && !tw->shaded) {
            duplicateWebTab();
            render();
            return;
        }
    }
    if (cmd && (ascii == 'd' || ascii == 'D')) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::WebBrowser && !tw->shaded) {
            addCurrentWebBookmark();
            render();
            return;
        }
        duplicateSelectionInActiveFinder();
        render();
        return;
    }
    if (cmd && shift && (ascii == 'r' || ascii == 'R')) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::WebBrowser && !tw->shaded) {
            toggleWebReaderMode();
            render();
            return;
        }
    }
    if (cmd && (ascii == 'm' || ascii == 'M')) {
        makeAliasForSelectionInActiveFinder();
        render();
        return;
    }
    if (cmd && (ascii == 'e' || ascii == 'E')) {
        ejectSelectedDisk();
        render();
        return;
    }
    if (cmd && (ascii == 'a' || ascii == 'A')) {
        if (auto* tw = topWindow(); tw && !tw->shaded) {
            if (tw->kind == DeskWinKind::FinderHD || tw->kind == DeskWinKind::FinderVolume ||
                tw->kind == DeskWinKind::FinderTrash) {
                tw->selectedAll = true;
                render();
                return;
            }
            if (tw->kind == DeskWinKind::TeachText) {
                textSelAnchor_ = 0;
                textCursor_ = textDoc_.size();
                render();
                return;
            }
            if (tw->kind == DeskWinKind::Stickies) {
                if (auto* sn = stickyNoteForWindow(*tw)) {
                    sn->selAnchor = 0;
                    sn->cursor = sn->text.size();
                }
                render();
                return;
            }
            if (tw->kind == DeskWinKind::NotePad) {
                noteSelAnchors_[notePage_] = 0;
                noteCursors_[notePage_] = notePages_[notePage_].size();
                render();
                return;
            }
            if (tw->kind == DeskWinKind::WebBrowser && webUrlFocused_) {
                webUrlSelAnchor_ = 0;
                webUrlCursor_ = webUrlInput_.size();
                render();
                return;
            }
            if (tw->kind == DeskWinKind::WebBrowser && webFindOpen_ && webFindFocused_) {
                webFindSelAnchor_ = 0;
                webFindCursor_ = webFindInput_.size();
                render();
                return;
            }
            if (tw->kind == DeskWinKind::WebBrowser && !webUrlFocused_) {
                tb_.webEngine().selectAllText();
                render();
                return;
            }
        }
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
    if (cmd && (ascii == 'r' || ascii == 'R')) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::WebBrowser && !tw->shaded) {
            webUrlFocused_ = false;
            tb_.webEngine().reload();
            webUrlInput_ = tb_.webEngine().currentUrl();
            showToast("Reloading " + webUrlInput_);
            render();
            return;
        }
    }
    if (!cmd && macKeyCode == 0x60) { // F5 -> Reload active embedded MacWeb page
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::WebBrowser && !tw->shaded) {
            webUrlFocused_ = false;
            tb_.webEngine().reload();
            webUrlInput_ = tb_.webEngine().currentUrl();
            showToast("Reloading " + webUrlInput_);
            render();
            return;
        }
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
    if ((ascii == '\r' || ascii == '\n') && !cmd &&
        (!tw || (tw->kind != DeskWinKind::FinderHD && tw->kind != DeskWinKind::FinderVolume &&
                 tw->kind != DeskWinKind::FinderTrash && tw->kind != DeskWinKind::TeachText &&
                 tw->kind != DeskWinKind::WebBrowser && tw->kind != DeskWinKind::Stickies &&
                 tw->kind != DeskWinKind::NotePad))) {
        for (const auto& ic : desktopIcons_) {
            if (ic.selected && ic.iconKind == 3) {
                if (beginRenameSelection()) { render(); return; }
                break;
            }
        }
    }
    if (!tw || tw->shaded) return;

    auto handleEditableTextKey = [&](std::string& doc, size_t& cursor, size_t& anchor, int16_t fontId, int maxX,
                                     bool hasScroll, int startY, int viewH) {
        cursor = std::min(cursor, doc.size());
        anchor = std::min(anchor, doc.size());
        auto eraseSelected = [&]() -> bool {
            if (anchor == cursor) return false;
            size_t lo = std::min(anchor, cursor);
            size_t hi = std::max(anchor, cursor);
            doc.erase(lo, hi - lo);
            cursor = anchor = lo;
            return true;
        };

        if (ascii == 8) { // Backspace
            if (!eraseSelected() && cursor > 0 && !doc.empty()) {
                doc.erase(cursor - 1, 1);
                cursor--;
                anchor = cursor;
            }
        } else if (ascii == 127) { // Forward Delete
            if (!eraseSelected() && cursor < doc.size()) {
                doc.erase(cursor, 1);
                anchor = cursor;
            }
        } else if (ascii == '\r' || ascii == '\n') {
            eraseSelected();
            doc.insert(cursor, 1, '\n');
            cursor++;
            anchor = cursor;
        } else if (ascii == 28) { // Left arrow
            if (!shift && anchor != cursor) {
                cursor = std::min(anchor, cursor);
            } else if (cursor > 0) {
                cursor--;
            }
            if (!shift) anchor = cursor;
        } else if (ascii == 29) { // Right arrow
            if (!shift && anchor != cursor) {
                cursor = std::max(anchor, cursor);
            } else if (cursor < doc.size()) {
                cursor++;
            }
            if (!shift) anchor = cursor;
        } else if (ascii == 30) { // Up arrow
            cursor = moveTextCursorVertically(doc, cursor, -1, fontId, maxX);
            if (!shift) anchor = cursor;
        } else if (ascii == 31) { // Down arrow
            cursor = moveTextCursorVertically(doc, cursor, +1, fontId, maxX);
            if (!shift) anchor = cursor;
        } else if (ascii == 11) { // Page Up
            if (hasScroll) scrollWindowBy(*tw, -std::max(24, viewH - 20));
            for (int i = 0; i < 6; ++i) cursor = moveTextCursorVertically(doc, cursor, -1, fontId, maxX);
            if (!shift) anchor = cursor;
        } else if (ascii == 12) { // Page Down
            if (hasScroll) scrollWindowBy(*tw, std::max(24, viewH - 20));
            for (int i = 0; i < 6; ++i) cursor = moveTextCursorVertically(doc, cursor, +1, fontId, maxX);
            if (!shift) anchor = cursor;
        } else if (ascii == 1) { // Home
            if (cmd) { cursor = 0; }
            else {
                while (cursor > 0 && doc[cursor - 1] != '\n') cursor--;
            }
            if (!shift) anchor = cursor;
        } else if (ascii == 4) { // End
            if (cmd) { cursor = doc.size(); }
            else {
                while (cursor < doc.size() && doc[cursor] != '\n') cursor++;
            }
            if (!shift) anchor = cursor;
        } else if (ascii >= 32 && ascii < 127) {
            eraseSelected();
            doc.insert(cursor, 1, static_cast<char>(ascii));
            cursor++;
            anchor = cursor;
        }
        if (hasScroll) {
            ensureTextCursorVisible(*tw, doc, cursor, fontId, startY, maxX, viewH);
        }
    };

    if (tw->kind == DeskWinKind::TeachText) {
        if (textFindOpen_ && textFindFocused_ && handleTextFindKey(ascii, shift)) {
            render();
            return;
        }
        int maxX = tw->rect.width() - 24;
        int viewH = std::max(20, tw->rect.height() - 16 - 22);
        handleEditableTextKey(textDoc_, textCursor_, textSelAnchor_, textFont_, maxX, true, 24, viewH);
    } else if (tw->kind == DeskWinKind::NotePad) {
        int maxX = tw->rect.width() - 8;
        handleEditableTextKey(notePages_[notePage_], noteCursors_[notePage_], noteSelAnchors_[notePage_], FONT_GENEVA, maxX, false, 16, 120);
    } else if (tw->kind == DeskWinKind::Stickies) {
        if (auto* sn = stickyNoteForWindow(*tw)) {
            int maxX = tw->rect.width() - 22;
            int viewH = std::max(20, tw->rect.height() - 24);
            handleEditableTextKey(sn->text, sn->cursor, sn->selAnchor, FONT_GENEVA, maxX, true, 16, viewH);
        }
    } else if (tw->kind == DeskWinKind::Chooser) {
        if (ascii == 27) {
            closeWindow(tw->id);
        } else if (chooserUserFocused_) {
            chooserUserCursor_ = std::min(chooserUserCursor_, chooserUserName_.size());
            if (ascii == 8) {
                if (chooserUserCursor_ > 0 && !chooserUserName_.empty()) {
                    chooserUserName_.erase(chooserUserCursor_ - 1, 1);
                    chooserUserCursor_--;
                }
            } else if (ascii == 127) {
                if (chooserUserCursor_ < chooserUserName_.size()) chooserUserName_.erase(chooserUserCursor_, 1);
            } else if (ascii == 28) {
                if (chooserUserCursor_ > 0) chooserUserCursor_--;
            } else if (ascii == 29) {
                if (chooserUserCursor_ < chooserUserName_.size()) chooserUserCursor_++;
            } else if (ascii == '\r' || ascii == '\n') {
                chooserUserFocused_ = false;
            } else if (!cmd && ascii >= 32 && ascii < 127 && chooserUserName_.size() < 32) {
                chooserUserName_.insert(chooserUserCursor_, 1, static_cast<char>(ascii));
                chooserUserCursor_++;
            }
        }
    } else if (tw->kind == DeskWinKind::StickyCloseConfirm) {
        if (ascii == 27 || ascii == '\r' || ascii == '\n') {
            pendingCloseStickyWinId_ = -1;
            closeWindow(tw->id);
        }
    } else if (tw->kind == DeskWinKind::RestartConfirm) {
        if (ascii == '\r' || ascii == '\n') {
            performRestartWithChime();
            return;
        } else if (ascii == 27) {
            closeWindow(tw->id);
        }
    } else if (tw->kind == DeskWinKind::ShutDownConfirm) {
        if (ascii == '\r' || ascii == '\n') {
            performShutDown();
            return;
        } else if (ascii == 27) {
            closeWindow(tw->id);
        }
    } else if (tw->kind == DeskWinKind::EraseDiskConfirm) {
        if (ascii == '\r' || ascii == '\n') {
            confirmEraseDisk();
        } else if (ascii == 27) {
            pendingEraseVolIdx_ = -1;
            closeWindow(tw->id);
        }
    } else if (tw->kind == DeskWinKind::TextClipping) {
        if (ascii == 27) closeWindow(tw->id);
    } else if (tw->kind == DeskWinKind::AudioCDPlayer) {
        if (ascii == 27) closeWindow(tw->id);
        else if (ascii == ' ') {
            if (cdDiscInserted_) {
                if (!cdPlaying_) { cdPlaying_ = true; cdPaused_ = false; }
                else cdPaused_ = !cdPaused_;
            }
        }
    } else if (tw->kind == DeskWinKind::KeyCaps) {
        if (ascii == 27) {
            closeWindow(tw->id);
        } else if (ascii == 8) {
            if (!keyCapsText_.empty()) keyCapsText_.pop_back();
        } else if (ascii >= 32 && ascii < 127) {
            keyCapsText_.push_back(static_cast<char>(ascii));
            keyCapsHighlightChar_ = static_cast<char>(ascii);
            keyCapsHighlightTimer_ = 14;
        }
    } else if (tw->kind == DeskWinKind::AlarmClock) {
        if (ascii == 27) closeWindow(tw->id);
    } else if (tw->kind == DeskWinKind::Scrapbook) {
        if (ascii == 27) {
            closeWindow(tw->id);
        } else if (ascii == 28 && !scrapbookItems_.empty()) { // Left arrow -> prev page
            if (scrapbookIndex_ > 0) scrapbookIndex_--;
        } else if (ascii == 29 && !scrapbookItems_.empty()) { // Right arrow -> next page
            if (scrapbookIndex_ + 1 < static_cast<int>(scrapbookItems_.size())) scrapbookIndex_++;
        } else if ((ascii == 8 || ascii == 127) && !scrapbookItems_.empty()) { // Clear current page
            scrapbookIndex_ = std::clamp(scrapbookIndex_, 0, static_cast<int>(scrapbookItems_.size()) - 1);
            scrapbookItems_.erase(scrapbookItems_.begin() + scrapbookIndex_);
            if (scrapbookIndex_ >= static_cast<int>(scrapbookItems_.size()) && scrapbookIndex_ > 0) scrapbookIndex_--;
            showToast("Cleared Scrapbook page.");
        }
    } else if (tw->kind == DeskWinKind::FinderHD || tw->kind == DeskWinKind::FinderVolume ||
               tw->kind == DeskWinKind::FinderTrash) {
        std::vector<int> order = sortedFinderIndicesForWindow(*tw);
        int count = static_cast<int>(order.size());
        int cols = listView_ ? 1 : std::max(1, (tw->rect.width() - 24) / 92);
        auto ensureDisplayIdxVisible = [&](int dIdx) {
            int viewH = std::max(24, tw->rect.height() - (listView_ ? 53 : 36));
            int itemTop = listView_ ? (dIdx * 16) : (10 + (dIdx / cols) * 64);
            int itemBot = itemTop + (listView_ ? 16 : 52);
            if (itemTop < tw->scrollY) setWindowScrollY(*tw, itemTop);
            else if (itemBot > tw->scrollY + viewH) setWindowScrollY(*tw, itemBot - viewH);
        };
        if (ascii == 11) { // Page Up
            scrollWindowBy(*tw, -std::max(32, tw->rect.height() - 56));
        } else if (ascii == 12) { // Page Down
            scrollWindowBy(*tw, std::max(32, tw->rect.height() - 56));
        } else if (count > 0 && (ascii == 28 || ascii == 29 || ascii == 30 || ascii == 31)) {
            int curPos = -1;
            for (int d = 0; d < count; ++d) {
                if (order[static_cast<size_t>(d)] == tw->selectedItem) { curPos = d; break; }
            }
            if (curPos < 0) curPos = 0;
            else if (ascii == 28) curPos = std::max(0, curPos - 1);
            else if (ascii == 29) curPos = std::min(count - 1, curPos + 1);
            else if (ascii == 30) curPos = std::max(0, curPos - cols);
            else if (ascii == 31) curPos = std::min(count - 1, curPos + cols);
            tw->selectedAll = false;
            tw->selectedItems.clear();
            tw->selectedItem = order[static_cast<size_t>(curPos)];
            tw->selectedItems.insert(tw->selectedItem);
            ensureDisplayIdxVisible(curPos);
        } else if ((ascii == 127 || (cmd && ascii == 8)) &&
                   (tw->kind == DeskWinKind::FinderHD || tw->kind == DeskWinKind::FinderVolume) &&
                   selectedFinderItemCount(*tw) > 0) {
            moveSelectedFinderItemsToTrash(*tw);
        } else if ((ascii == '\r' || ascii == '\n') && tw->selectedItem >= 0) {
            if (tw->kind == DeskWinKind::FinderHD && !tw->selectedAll && isRenamableHDItem(tw->selectedItem)) {
                beginRenameSelection(); // System 7 Finder: Return edits a user item's name
            } else {
                openSelectedInFinderOrDesktop();
            }
        } else if (!cmd && ascii >= 32 && ascii < 127 && count > 0) {
            // Classic Mac OS 7.5.5 Finder type-to-select!
            if (frameCount_ - typeSelectLastTick_ > 60) typeSelectBuf_.clear();
            typeSelectLastTick_ = frameCount_;
            typeSelectBuf_.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ascii))));
            int matchPos = -1;
            for (int d = 0; d < count; ++d) {
                std::string nm = toLowerCopy(finderItemNameAt(*tw, order[static_cast<size_t>(d)]));
                if (nm.rfind(typeSelectBuf_, 0) == 0) { matchPos = d; break; }
            }
            if (matchPos < 0 && typeSelectBuf_.size() > 1) {
                // Retry with just the newly pressed character
                typeSelectBuf_.assign(1, static_cast<char>(std::tolower(static_cast<unsigned char>(ascii))));
                for (int d = 0; d < count; ++d) {
                    std::string nm = toLowerCopy(finderItemNameAt(*tw, order[static_cast<size_t>(d)]));
                    if (nm.rfind(typeSelectBuf_, 0) == 0) { matchPos = d; break; }
                }
            }
            if (matchPos >= 0) {
                tw->selectedAll = false;
                tw->selectedItems.clear();
                tw->selectedItem = order[static_cast<size_t>(matchPos)];
                tw->selectedItems.insert(tw->selectedItem);
                ensureDisplayIdxVisible(matchPos);
            }
        }
    } else if (tw->kind == DeskWinKind::FindFile) {
        findQueryCursor_ = std::min(findQueryCursor_, findQuery_.size());
        if (ascii == 27) {
            closeWindow(tw->id);
        } else if (ascii == '\r' || ascii == '\n') {
            runFindFileSearch();
        } else if (ascii == 8) {
            if (findQueryCursor_ > 0 && !findQuery_.empty()) {
                findQuery_.erase(findQueryCursor_ - 1, 1);
                findQueryCursor_--;
            }
        } else if (ascii == 127) {
            if (findQueryCursor_ < findQuery_.size()) findQuery_.erase(findQueryCursor_, 1);
        } else if (ascii == 28) {
            if (findQueryCursor_ > 0) findQueryCursor_--;
        } else if (ascii == 29) {
            if (findQueryCursor_ < findQuery_.size()) findQueryCursor_++;
        } else if (ascii == 30) { // Up result
            if (!findResults_.empty()) {
                findSelectedResult_ = (findSelectedResult_ <= 0) ? 0 : (findSelectedResult_ - 1);
            }
        } else if (ascii == 31) { // Down result
            if (!findResults_.empty()) {
                findSelectedResult_ = std::min(static_cast<int>(findResults_.size()) - 1, findSelectedResult_ + 1);
            }
        } else if (!cmd && ascii >= 32 && ascii < 127 && findQuery_.size() < 48) {
            findQuery_.insert(findQueryCursor_, 1, static_cast<char>(ascii));
            findQueryCursor_++;
        }
    } else if (tw->kind == DeskWinKind::GetInfo) {
        handleGetInfoKey(ascii);
    } else if (tw->kind == DeskWinKind::EmptyTrashConfirm) {
        if (ascii == '\r' || ascii == '\n') confirmEmptyTrash();
        else if (ascii == 27) closeWindow(tw->id);
    } else if (tw->kind == DeskWinKind::WebBrowser) {
        int pageStep = std::max(40, tw->rect.height() - 16 - (webFindOpen_ ? 92 : 70));
        auto editSingleLineField = [&](std::string& field, size_t& cursor, size_t& anchor, size_t maxLen) -> bool {
            cursor = std::min(cursor, field.size());
            anchor = std::min(anchor, field.size());
            auto eraseSel = [&]() -> bool {
                if (anchor == cursor) return false;
                size_t lo = std::min(anchor, cursor);
                size_t hi = std::max(anchor, cursor);
                field.erase(lo, hi - lo);
                cursor = anchor = lo;
                return true;
            };
            if (ascii == 8) {
                if (!eraseSel() && cursor > 0 && !field.empty()) {
                    field.erase(cursor - 1, 1);
                    cursor--;
                    anchor = cursor;
                }
                return true;
            }
            if (ascii == 127) {
                if (!eraseSel() && cursor < field.size()) {
                    field.erase(cursor, 1);
                    anchor = cursor;
                }
                return true;
            }
            if (ascii == 28) { // Left
                if (!shift && anchor != cursor) cursor = std::min(anchor, cursor);
                else if (cursor > 0) cursor--;
                if (!shift) anchor = cursor;
                return false;
            }
            if (ascii == 29) { // Right
                if (!shift && anchor != cursor) cursor = std::max(anchor, cursor);
                else if (cursor < field.size()) cursor++;
                if (!shift) anchor = cursor;
                return false;
            }
            if (ascii == 1) { // Home
                cursor = 0;
                if (!shift) anchor = cursor;
                return false;
            }
            if (ascii == 4) { // End
                cursor = field.size();
                if (!shift) anchor = cursor;
                return false;
            }
            if (!cmd && ascii >= 32 && ascii < 127 && field.size() < maxLen) {
                eraseSel();
                field.insert(cursor, 1, static_cast<char>(ascii));
                cursor++;
                anchor = cursor;
                return true;
            }
            return false;
        };

        if (webFindOpen_ && webFindFocused_ && !webUrlFocused_) {
            if (ascii == 27) {
                webFindOpen_ = false;
                webFindFocused_ = false;
                tb_.webEngine().clearFind();
            } else if (ascii == '\r' || ascii == '\n') {
                if (shift) tb_.webEngine().findPrev();
                else tb_.webEngine().findNext();
            } else if (editSingleLineField(webFindInput_, webFindCursor_, webFindSelAnchor_, 64)) {
                tb_.webEngine().findInPage(webFindInput_);
            }
        } else if (webUrlFocused_) {
            if (ascii == '\r' || ascii == '\n') {
                webUrlFocused_ = false;
                webUrlSelAnchor_ = webUrlCursor_;
                if (webUrlInput_ == "about:storage") openWebStorageInspector(false);
                else tb_.webEngine().navigate(webUrlInput_);
            } else if (ascii == 27) {
                webUrlFocused_ = false;
                webUrlInput_ = tb_.webEngine().currentUrl();
                webUrlCursor_ = webUrlInput_.size();
                webUrlSelAnchor_ = webUrlCursor_;
            } else {
                editSingleLineField(webUrlInput_, webUrlCursor_, webUrlSelAnchor_, 512);
            }
        } else if (tb_.webEngine().hasFocusedInput()) {
            if (ascii == 11) { tb_.webEngine().scrollBy(-pageStep); }
            else if (ascii == 12) { tb_.webEngine().scrollBy(pageStep); }
            else if (tb_.webEngine().handleKeyDown(ascii, shift, cmd)) {
                webUrlInput_ = tb_.webEngine().currentUrl();
                webUrlCursor_ = webUrlInput_.size();
                webUrlSelAnchor_ = webUrlCursor_;
            }
        } else if (ascii == 30) { tb_.webEngine().scrollBy(-36); }
        else if (ascii == 31) { tb_.webEngine().scrollBy(36); }
        else if (ascii == 11) { tb_.webEngine().scrollBy(-pageStep); }
        else if (ascii == 12) { tb_.webEngine().scrollBy(pageStep); }
        else {
            if (ascii == ' ') tb_.webEngine().scrollBy(shift ? -pageStep : pageStep);
            else if (ascii == 1) tb_.webEngine().scrollTo(0);
            else if (ascii == 4) tb_.webEngine().scrollTo(tb_.webEngine().contentHeight());
        }
    } else if (tw->kind == DeskWinKind::Calculator) {
        handleCalculatorKey(static_cast<char>(ascii));
    } else if (tw->kind == DeskWinKind::MapDA) {
        if (ascii == 27) closeWindow(tw->id);
        else handleMapKey(ascii);
    } else if (tw->kind == DeskWinKind::ScriptEditor) {
        handleScriptEditorKey(ascii);
    } else if (tw->kind == DeskWinKind::ScriptDialog) {
        if (ascii == '\r' || ascii == '\n' || ascii == 27 || ascii == 3) closeWindow(tw->id);
    } else if (tw->kind == DeskWinKind::PageSetupDialog) {
        if (ascii == '\r' || ascii == '\n' || ascii == 3) { showToast("Page Setup saved."); closeWindow(tw->id); }
        else if (ascii == 27) closeWindow(tw->id);
    } else if (tw->kind == DeskWinKind::PrintDialog) {
        if (ascii == '\r' || ascii == '\n' || ascii == 3) submitPrintJob();
        else if (ascii == 27) closeWindow(tw->id);
    } else if (tw->kind == DeskWinKind::MouseKeyboardCP) {
        if (ascii == 8) { if (!keyTestText_.empty()) keyTestText_.pop_back(); }
        else if (ascii == 27) closeWindow(tw->id);
        else if (ascii >= 32 && ascii < 127 && keyTestText_.size() < 48) keyTestText_.push_back(static_cast<char>(ascii));
    } else if (tw->kind == DeskWinKind::SystemProfiler) {
        if (ascii == 27) closeWindow(tw->id);
        else if (ascii >= '1' && ascii <= '4') setSystemProfilerTab(ascii - '1');
        else if (sysProfTab_ == 3 && ascii == 30 && sysProfScroll_ > 0) sysProfScroll_--;
        else if (sysProfTab_ == 3 && ascii == 31) {
            int maxS = std::max(0, static_cast<int>(extensions_.size()) - 10);
            if (sysProfScroll_ < maxS) sysProfScroll_++;
        }
    } else if (tw->kind == DeskWinKind::SharingSetup) {
        handleSharingSetupKey(ascii);
    } else if (tw->kind == DeskWinKind::EnergySaver) {
        if (ascii == 27) closeWindow(tw->id);
    } else if (tw->kind == DeskWinKind::TcpIp) {
        handleTcpIpKey(ascii);
    } else if (tw->kind == DeskWinKind::LabelsCP) {
        handleLabelsPanelKey(ascii);
    } else if (tw->kind == DeskWinKind::NumbersCP || tw->kind == DeskWinKind::StartupItems ||
               tw->kind == DeskWinKind::ColorCP || tw->kind == DeskWinKind::SpeechCP ||
               tw->kind == DeskWinKind::AppleMenuOpt || tw->kind == DeskWinKind::EasyAccessCP) {
        if (ascii == 27) closeWindow(tw->id);
    } else if (tw->kind == DeskWinKind::FontSuitcase) {
        if (macKeyCode == 0x7E || ascii == 30) setFontSuitcaseSelectedIndex(fontSuitcaseSel_ + 6);
        else if (macKeyCode == 0x7D || ascii == 31) setFontSuitcaseSelectedIndex(fontSuitcaseSel_ + 1);
        else if (ascii == 27) closeWindow(tw->id);
    } else if (tw->kind == DeskWinKind::DesktopPatterns) {
        handleDesktopPatternsKey(ascii, macKeyCode);
    } else if (tw->kind == DeskWinKind::FinderFolder) {
        if ((ascii == '\r' || ascii == '\n') && tw->selectedItem >= 0) {
            const auto* items = folderItems(tw->volumeIndex);
            if (items && tw->selectedItem < static_cast<int>(items->size())) {
                renameActive_ = true;
                renameKind_ = 3;
                renameIndex_ = tw->selectedItem;
                renameWinId_ = tw->id;
                renameOriginal_ = (*items)[static_cast<size_t>(tw->selectedItem)].name;
                renameBuffer_ = renameOriginal_;
            }
        } else if (ascii == 127 && tw->selectedItem >= 0) {
            moveFolderItemToTrash(tw->volumeIndex, tw->selectedItem);
        }
    } else if (tw->kind == DeskWinKind::MacGuide) {
        if (ascii == 27) closeWindow(tw->id);
        else handleMacGuideKey(ascii);
    } else if (tw->kind == DeskWinKind::JigsawPuzzle || tw->kind == DeskWinKind::Launcher ||
               tw->kind == DeskWinKind::SimpleSound || tw->kind == DeskWinKind::DiskFirstAid ||
               tw->kind == DeskWinKind::ScreenSaverCP) {
        if (ascii == 27) closeWindow(tw->id);
    } else if (tw->kind == DeskWinKind::AboutMac && (ascii == '\r' || ascii == '\n' || ascii == 27)) {
        closeWindow(tw->id);
    }
    render();
}

void MacDesktop::onKeyUp(uint8_t ascii, uint8_t macKeyCode) {
    if (screenSaverActive_) return;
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
        for (int i = 0; i < n && !ppcCpu_.halted && ppcTb_.isAppRunning(); ++i) {
            ppcCpu_.step();
        }
        return;
    }
    if (tb_.isAppRunning()) {
        for (int i = 0; i < n && !cpu_.halted && tb_.isAppRunning(); ++i) {
            cpu_.step();
        }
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

static std::string extractSelectedSlice(const std::string& doc, size_t anchor, size_t cursor) {
    size_t a = std::min(anchor, doc.size());
    size_t c = std::min(cursor, doc.size());
    if (a == c) return "";
    size_t lo = std::min(a, c);
    size_t hi = std::max(a, c);
    return doc.substr(lo, hi - lo);
}

static void selectWordAtPos(const std::string& doc, size_t pos, size_t& outStart, size_t& outEnd) {
    if (doc.empty()) { outStart = outEnd = 0; return; }
    size_t p = std::min(pos, doc.size() - 1);
    auto isWordChar = [](unsigned char ch) { return std::isalnum(ch) || ch == '_'; };
    if (!isWordChar(static_cast<unsigned char>(doc[p])) && p > 0 &&
        isWordChar(static_cast<unsigned char>(doc[p - 1]))) {
        p--;
    }
    if (!isWordChar(static_cast<unsigned char>(doc[p]))) {
        outStart = p;
        outEnd = std::min(doc.size(), p + 1);
        return;
    }
    size_t s = p;
    while (s > 0 && isWordChar(static_cast<unsigned char>(doc[s - 1]))) s--;
    size_t e = p + 1;
    while (e < doc.size() && isWordChar(static_cast<unsigned char>(doc[e]))) e++;
    outStart = s;
    outEnd = e;
}

std::string MacDesktop::selectedTeachText() const {
    return extractSelectedSlice(textDoc_, textSelAnchor_, textCursor_);
}

std::string MacDesktop::selectedStickiesText() const {
    if (const auto* tw = activeWindow(); tw && tw->kind == DeskWinKind::Stickies) {
        if (const auto* sn = stickyNoteForWindow(*tw)) {
            return extractSelectedSlice(sn->text, sn->selAnchor, sn->cursor);
        }
    }
    if (!stickyNotes_.empty()) {
        const auto& sn = stickyNotes_[0];
        return extractSelectedSlice(sn.text, sn.selAnchor, sn.cursor);
    }
    return "";
}

bool MacDesktop::copyToHostClipboard() {
    if (tb_.isAppRunning() || ppcTb_.isAppRunning()) {
        if (tb_.webEngine().hasFocusedInput()) {
            std::string s = tb_.webEngine().copyFocusedInput();
            if (!s.empty()) {
                tb_.setHostClipboardText(s);
                return true;
            }
        }
        if (tb_.webEngine().hasTextSelection()) {
            std::string s = tb_.webEngine().selectedText();
            if (!s.empty()) {
                tb_.setHostClipboardText(s);
                return true;
            }
        }
        return false;
    }
    DeskWindow* tw = topWindow();
    std::string copied;
    if (tw && !tw->shaded) {
        switch (tw->kind) {
            case DeskWinKind::TeachText: {
                std::string sel = selectedTeachText();
                copied = sel.empty() ? textDoc_ : sel;
                break;
            }
            case DeskWinKind::NotePad: {
                std::string sel = extractSelectedSlice(notePages_[notePage_], noteSelAnchors_[notePage_], noteCursors_[notePage_]);
                copied = sel.empty() ? notePages_[notePage_] : sel;
                break;
            }
            case DeskWinKind::Stickies: {
                if (const auto* sn = stickyNoteForWindow(*tw)) {
                    std::string sel = extractSelectedSlice(sn->text, sn->selAnchor, sn->cursor);
                    copied = sel.empty() ? sn->text : sel;
                }
                break;
            }
            case DeskWinKind::TextClipping: {
                if (const auto* cl = findDesktopClipping(tw->clippingId)) {
                    copied = cl->text;
                }
                break;
            }
            case DeskWinKind::KeyCaps:
                copied = keyCapsText_;
                break;
            case DeskWinKind::Scrapbook:
                if (!scrapbookItems_.empty()) {
                    int idx = std::clamp(scrapbookIndex_, 0, static_cast<int>(scrapbookItems_.size()) - 1);
                    copied = scrapbookItems_[static_cast<size_t>(idx)].text;
                }
                break;
            case DeskWinKind::Calculator:
                copied = calcDisplay_;
                break;
            case DeskWinKind::SystemProfiler:
                copied = buildSystemProfilerReport();
                break;
            case DeskWinKind::WebBrowser:
                if (webUrlFocused_) {
                    std::string sel = selectedWebUrlText();
                    copied = sel.empty() ? webUrlInput_ : sel;
                } else if (webFindOpen_ && webFindFocused_) {
                    std::string sel = selectedWebFindText();
                    copied = sel.empty() ? webFindInput_ : sel;
                } else if (tb_.webEngine().hasFocusedInput()) {
                    copied = tb_.webEngine().copyFocusedInput();
                } else if (tb_.webEngine().hasTextSelection()) {
                    copied = tb_.webEngine().selectedText();
                } else {
                    copied = tb_.webEngine().currentUrl();
                }
                break;
            default:
                break;
        }
    }
    if (copied.empty()) {
        for (const auto& ic : desktopIcons_) {
            if (ic.selected && ic.iconKind == 3) {
                if (const auto* cl = findDesktopClipping(ic.clippingId)) {
                    copied = cl->text;
                    break;
                }
            }
        }
    }
    if (copied.empty()) return false;
    tb_.setHostClipboardText(copied);
    showToast("Copied to host clipboard.");
    return true;
}

bool MacDesktop::cutToHostClipboard() {
    if (tb_.isAppRunning() || ppcTb_.isAppRunning()) {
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

    auto cutSelectedOrAll = [](std::string& doc, size_t& anchor, size_t& cursor) -> std::string {
        size_t a = std::min(anchor, doc.size());
        size_t c = std::min(cursor, doc.size());
        if (a != c) {
            size_t lo = std::min(a, c);
            size_t hi = std::max(a, c);
            std::string out = doc.substr(lo, hi - lo);
            doc.erase(lo, hi - lo);
            anchor = cursor = lo;
            return out;
        }
        std::string out = doc;
        doc.clear();
        anchor = cursor = 0;
        return out;
    };

    std::string cut;
    switch (tw->kind) {
        case DeskWinKind::TeachText:
            cut = cutSelectedOrAll(textDoc_, textSelAnchor_, textCursor_);
            break;
        case DeskWinKind::NotePad:
            cut = cutSelectedOrAll(notePages_[notePage_], noteSelAnchors_[notePage_], noteCursors_[notePage_]);
            break;
        case DeskWinKind::Stickies:
            if (auto* sn = stickyNoteForWindow(*tw)) {
                cut = cutSelectedOrAll(sn->text, sn->selAnchor, sn->cursor);
            }
            break;
        case DeskWinKind::Scrapbook:
            if (!scrapbookItems_.empty()) {
                int idx = std::clamp(scrapbookIndex_, 0, static_cast<int>(scrapbookItems_.size()) - 1);
                cut = scrapbookItems_[static_cast<size_t>(idx)].text;
                scrapbookItems_.erase(scrapbookItems_.begin() + idx);
                if (scrapbookIndex_ >= static_cast<int>(scrapbookItems_.size()) && scrapbookIndex_ > 0) {
                    scrapbookIndex_--;
                }
            }
            break;
        case DeskWinKind::WebBrowser:
            if (webUrlFocused_) {
                cut = cutSelectedOrAll(webUrlInput_, webUrlSelAnchor_, webUrlCursor_);
            } else if (webFindOpen_ && webFindFocused_) {
                cut = cutSelectedOrAll(webFindInput_, webFindSelAnchor_, webFindCursor_);
                tb_.webEngine().findInPage(webFindInput_);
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

    if (tb_.isAppRunning() || ppcTb_.isAppRunning()) {
        if (tb_.webEngine().hasFocusedInput()) {
            return tb_.webEngine().pasteIntoFocusedInput(raw);
        }
        if (tb_.isAppRunning()) {
            // Forward printable text as keyDown events to running 68k app
            std::string clean = sanitizeClipboardText(raw, true);
            for (char ch : clean) {
                tb_.postKeyDown(static_cast<uint8_t>(ch == '\n' ? '\r' : ch), 0, 0);
            }
            return !clean.empty();
        }
        return false;
    }

    DeskWindow* tw = topWindow();
    if (!tw || tw->shaded) return false;

    auto replaceSelection = [](std::string& doc, size_t& anchor, size_t& cursor, const std::string& clean) {
        size_t a = std::min(anchor, doc.size());
        size_t c = std::min(cursor, doc.size());
        if (a != c) {
            size_t lo = std::min(a, c);
            size_t hi = std::max(a, c);
            doc.erase(lo, hi - lo);
            cursor = lo;
        }
        doc.insert(cursor, clean);
        cursor += clean.size();
        anchor = cursor;
    };

    if (tw->kind == DeskWinKind::TeachText) {
        std::string clean = sanitizeClipboardText(raw, true);
        if (clean.empty()) return false;
        replaceSelection(textDoc_, textSelAnchor_, textCursor_, clean);
        int maxX = tw->rect.width() - 24;
        int viewH = std::max(20, tw->rect.height() - 16 - 22);
        ensureTextCursorVisible(*tw, textDoc_, textCursor_, textFont_, 24, maxX, viewH);
        dirty_ = true;
        return true;
    }
    if (tw->kind == DeskWinKind::NotePad) {
        std::string clean = sanitizeClipboardText(raw, true);
        if (clean.empty()) return false;
        replaceSelection(notePages_[notePage_], noteSelAnchors_[notePage_], noteCursors_[notePage_], clean);
        dirty_ = true;
        return true;
    }
    if (tw->kind == DeskWinKind::Stickies) {
        auto* sn = stickyNoteForWindow(*tw);
        if (!sn) return false;
        std::string clean = sanitizeClipboardText(raw, true);
        if (clean.empty()) return false;
        replaceSelection(sn->text, sn->selAnchor, sn->cursor, clean);
        int maxX = tw->rect.width() - 22;
        int viewH = std::max(20, tw->rect.height() - 24);
        ensureTextCursorVisible(*tw, sn->text, sn->cursor, FONT_GENEVA, 16, maxX, viewH);
        dirty_ = true;
        return true;
    }
    if (tw->kind == DeskWinKind::Scrapbook) {
        std::string clean = sanitizeClipboardText(raw, true);
        if (clean.empty()) return false;
        ScrapbookItem item;
        item.title = "Pasted Clipping";
        item.typeTag = "TEXT";
        item.text = clean;
        item.pictKind = 0;
        if (scrapbookItems_.empty()) {
            scrapbookItems_.push_back(std::move(item));
            scrapbookIndex_ = 0;
        } else {
            int ins = std::clamp(scrapbookIndex_ + 1, 0, static_cast<int>(scrapbookItems_.size()));
            scrapbookItems_.insert(scrapbookItems_.begin() + ins, std::move(item));
            scrapbookIndex_ = ins;
        }
        showToast("Pasted clipping into Scrapbook (Page " + std::to_string(scrapbookIndex_ + 1) + ").");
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
            replaceSelection(webUrlInput_, webUrlSelAnchor_, webUrlCursor_, clean);
            dirty_ = true;
            return true;
        }
        if (webFindOpen_ && webFindFocused_) {
            std::string clean = sanitizeClipboardText(raw, false);
            if (clean.empty()) return false;
            replaceSelection(webFindInput_, webFindSelAnchor_, webFindCursor_, clean);
            tb_.webEngine().findInPage(webFindInput_);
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

void MacDesktop::handleFinderClick(DeskWindow& w, int lx, int ly, bool shift, bool dbl) {
    // Click on List View column header bar (y = 20..36) -> sort by Name / Size / Kind / Label!
    if (listView_ && ly >= 20 && ly < 37) {
        int gx = lx + w.scrollX;
        FinderSortCol clicked = FinderSortCol::Name;
        if (viewShowDate_ && gx >= 374) clicked = FinderSortCol::Date;
        else if (gx >= 306) clicked = FinderSortCol::Label;
        else if (gx >= 204) clicked = FinderSortCol::Kind;
        else if (gx >= 148) clicked = FinderSortCol::Size;
        else clicked = FinderSortCol::Name;

        if (finderSortCol_ == clicked) finderSortAsc_ = !finderSortAsc_;
        else { finderSortCol_ = clicked; finderSortAsc_ = true; }
        return;
    }

    // List View disclosure triangle click (> / v) toggles inline subfolder expansion!
    if (listView_ && ly >= 38) {
        auto rows = finderListRows(w);
        int rowIdx = (ly - 38 + w.scrollY) / 16;
        if (rowIdx >= 0 && rowIdx < static_cast<int>(rows.size())) {
            const auto& row = rows[static_cast<size_t>(rowIdx)];
            if (row.isFolder && !row.folderKey.empty()) {
                int triX = 14 + row.depth * 14 - w.scrollX;
                bool clickedTri = (lx >= triX - 4 && lx <= triX + 12);
                if (clickedTri || (dbl && !(w.kind == DeskWinKind::FinderHD && row.itemIndex >= 0 &&
                                            row.itemIndex < static_cast<int>(hdItems_.size()) &&
                                            !hdItems_[static_cast<size_t>(row.itemIndex)].actionId.empty()))) {
                    if (expandedFolders_.count(row.folderKey)) expandedFolders_.erase(row.folderKey);
                    else expandedFolders_.insert(row.folderKey);
                    int sPos = 0, maxS = 0, pageS = 1;
                    getWindowScrollMetrics(w, sPos, maxS, pageS);
                    setWindowScrollY(w, sPos);
                    if (row.itemIndex >= 0) {
                        w.selectedAll = false;
                        w.selectedItems.clear();
                        w.selectedItem = row.itemIndex;
                        w.selectedItems.insert(row.itemIndex);
                    }
                    return;
                }
            }
        }
    }

    int hit = hitTestFinderItem(w, lx, ly);
    if (hit < 0) {
        if (!shift) {
            w.selectedAll = false;
            w.selectedItem = -1;
            w.selectedItems.clear();
        }
        int minBodyY = listView_ ? 38 : 20;
        if (!dbl && ly >= minBodyY && lx < w.rect.width() - 16 && ly < w.rect.height() - 16) {
            marqueeWinId_ = w.id;
            marqueeStartX_ = lx;
            marqueeStartY_ = ly;
            marqueeCurX_ = lx;
            marqueeCurY_ = ly;
            marqueeActive_ = false;
        }
        return;
    }

    if (shift && !dbl) {
        // Classic Mac OS Shift+Click toggles individual items in multi-selection!
        if (w.selectedAll) {
            w.selectedAll = false;
            auto allIdx = sortedFinderIndicesForWindow(w);
            w.selectedItems.clear();
            for (int idx : allIdx) w.selectedItems.insert(idx);
        } else if (w.selectedItem >= 0) {
            w.selectedItems.insert(w.selectedItem);
        }
        if (w.selectedItems.count(hit) > 0) {
            w.selectedItems.erase(hit);
            w.selectedItem = w.selectedItems.empty() ? -1 : *w.selectedItems.begin();
        } else {
            w.selectedItems.insert(hit);
            w.selectedItem = hit;
        }
        return;
    }

    bool alreadyMulti = (!dbl && selectedFinderItemCount(w) > 1 && isFinderItemSelected(w, hit));
    if (!alreadyMulti) {
        w.selectedAll = false;
        w.selectedItems.clear();
        w.selectedItem = hit;
        w.selectedItems.insert(hit);
    } else {
        w.selectedItem = hit;
    }

    if (!dbl && (w.kind == DeskWinKind::FinderHD || w.kind == DeskWinKind::FinderVolume)) {
        dragFinderWinId_ = w.id;
        dragFinderItemIdx_ = hit;
        dragFinderStartX_ = w.rect.left + lx;
        dragFinderStartY_ = w.rect.top + ly;
        dragFinderActive_ = false;
    }

    if (dbl) {
        dragFinderWinId_ = -1;
        dragFinderItemIdx_ = -1;
        dragFinderActive_ = false;
        if (w.kind == DeskWinKind::FinderHD && hit < static_cast<int>(hdItems_.size())) {
            if (hdItems_[hit].isFolder && hdItems_[hit].actionId.empty()) {
                showToast("Folder '" + hdItems_[hit].name + "' is empty.");
            } else {
                launchHDItem(hdItems_[hit]);
            }
        } else if (w.kind == DeskWinKind::FinderVolume && w.volumeIndex >= 0 &&
                   w.volumeIndex < static_cast<int>(mountedVolumes_.size()) &&
                   hit < static_cast<int>(mountedVolumes_[w.volumeIndex].files.size())) {
            const auto& f = mountedVolumes_[w.volumeIndex].files[hit];
            if (f.isFolder) showToast("Folder '" + f.name + "'");
            else launchVolumeFile(f, &mountedVolumes_[w.volumeIndex]);
        } else if (w.kind == DeskWinKind::FinderTrash) {
            showToast("Items in the Trash cannot be opened. Choose Special -> Empty Trash.");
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
    const int brushR = (paintBrushSize_ <= 1) ? 0 : (paintBrushSize_ <= 3 ? 1 : 3);
    const int r = erase ? std::max(2, brushR + 2) : brushR;
    while (true) {
        if ((thick || erase) && r > 0) {
            for (int oy = -r; oy <= r; ++oy)
                for (int ox = -r; ox <= r; ++ox)
                    if (ox * ox + oy * oy <= r * r + r) paintPlot(x0 + ox, y0 + oy, !erase);
        } else {
            paintPlot(x0, y0, !erase);
        }
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 > -dy) { err -= dy; x0 += sx; }
        if (e2 <  dx) { err += dx; y0 += sy; }
    }
}

void MacDesktop::paintFloodFill(int sx, int sy) {
    // Bounded scanline (span) flood fill: fills the 4-connected region sharing the seed's value
    if (sx < 0 || sx >= PAINT_W || sy < 0 || sy >= PAINT_H) return;
    const uint8_t target = paintCanvas_[static_cast<size_t>(sy * PAINT_W + sx)];
    std::vector<uint8_t> done(PAINT_W * PAINT_H, 0);
    auto fillable = [&](int x, int y) {
        size_t idx = static_cast<size_t>(y * PAINT_W + x);
        return !done[idx] && paintCanvas_[idx] == target;
    };
    std::vector<std::pair<int, int>> stack;
    stack.reserve(256);
    stack.push_back({sx, sy});
    while (!stack.empty()) {
        auto [x, y] = stack.back();
        stack.pop_back();
        if (!fillable(x, y)) continue;
        int lx = x, rx = x;
        while (lx > 0 && fillable(lx - 1, y)) --lx;
        while (rx < PAINT_W - 1 && fillable(rx + 1, y)) ++rx;
        for (int fx = lx; fx <= rx; ++fx) {
            done[static_cast<size_t>(y * PAINT_W + fx)] = 1;
            paintPlot(fx, y, true);
        }
        for (int ny : {y - 1, y + 1}) {
            if (ny < 0 || ny >= PAINT_H) continue;
            bool inSpan = false;
            for (int fx = lx; fx <= rx; ++fx) {
                bool f = fillable(fx, ny);
                if (f && !inSpan) { stack.push_back({fx, ny}); inSpan = true; }
                else if (!f) inSpan = false;
            }
        }
    }
}

uint8_t MacDesktop::paintPixel(int x, int y) const {
    if (x < 0 || x >= PAINT_W || y < 0 || y >= PAINT_H) return 0;
    return paintCanvas_[static_cast<size_t>(y * PAINT_W + x)];
}

int MacDesktop::paintCountPixels(uint8_t value) const {
    return static_cast<int>(std::count(paintCanvas_.begin(), paintCanvas_.end(), value));
}

void MacDesktop::paintUndoSwap() {
    std::swap(paintCanvas_, paintUndo_); // Classic MacPaint Undo toggles (Undo / Redo)
    dirty_ = true;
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
    if (lx >= 4 && lx <= 44 && ly >= 122 && ly <= 140) { paintUndoSwap(); return; }
    if (lx >= 4 && lx <= 44 && ly >= 144 && ly <= 162) { paintUndo_ = paintCanvas_; std::fill(paintCanvas_.begin(), paintCanvas_.end(), 0); return; }
    // Brush size buttons (1 / 3 / 6 px)
    if (ly >= 166 && ly <= 182 && lx >= 4 && lx <= 45) {
        static const int kSizes[3] = {1, 3, 6};
        paintBrushSize_ = kSizes[std::clamp((lx - 4) / 14, 0, 2)];
        return;
    }

    // 16-entry Pattern / Color strip click
    if (ly >= 187 && ly <= 207 && lx >= 48 && lx < 48 + 16 * 18) {
        int i = std::clamp((lx - 48) / 18, 0, 15);
        if (qd_.colorMode()) paintColorIdx_ = kPaintPalette16[i];
        else paintPatIdx_ = i;
        return;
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
            int rad = 4 + paintBrushSize_;
            for (int k = 0; k < 18; ++k) {
                uint32_t h = static_cast<uint32_t>(frameCount_ * 2654435761u) ^ static_cast<uint32_t>(k * 40503u + 977u);
                h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
                int ox = static_cast<int>(h % static_cast<uint32_t>(2 * rad + 1)) - rad;
                int oy = static_cast<int>((h >> 12) % static_cast<uint32_t>(2 * rad + 1)) - rad;
                if (ox * ox + oy * oy <= rad * rad) paintPlot(cx + ox, cy + oy, true);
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
        int rad = 5 + paintBrushSize_;
        for (int k = 0; k < 16; ++k) {
            uint32_t h = static_cast<uint32_t>(frameCount_ * 2246822519u) ^ static_cast<uint32_t>(cx * 73856093u) ^
                         static_cast<uint32_t>(cy * 19349663u) ^ static_cast<uint32_t>(k * 83492791u);
            h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
            int ox = static_cast<int>(h % static_cast<uint32_t>(2 * rad + 1)) - rad;
            int oy = static_cast<int>((h >> 12) % static_cast<uint32_t>(2 * rad + 1)) - rad;
            if (ox * ox + oy * oy <= rad * rad) paintPlot(cx + ox, cy + oy, true);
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
    const bool thick = paintBrushSize_ > 1;

    if (paintTool_ == PaintTool::Line) {
        paintLine(paintStartX_, paintStartY_, cx, cy, thick, false);
    } else if (paintTool_ == PaintTool::Rect) {
        paintLine(x0, y0, x1, y0, thick); paintLine(x0, y1, x1, y1, thick);
        paintLine(x0, y0, x0, y1, thick); paintLine(x1, y0, x1, y1, thick);
    } else if (paintTool_ == PaintTool::FillRect) {
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) paintPlot(x, y, true);
    } else if (paintTool_ == PaintTool::Oval || paintTool_ == PaintTool::FillOval) {
        double rx = (x1 - x0) * 0.5, ry = (y1 - y0) * 0.5;
        double mx = x0 + rx, my = y0 + ry;
        double t = std::max(1.0, static_cast<double>(paintBrushSize_));
        if (rx > 0.5 && ry > 0.5) {
            double irx = std::max(0.1, rx - t), iry = std::max(0.1, ry - t);
            for (int y = y0; y <= y1; ++y) {
                for (int x = x0; x <= x1; ++x) {
                    double dx = (x - mx) / rx, dy = (y - my) / ry;
                    double d = dx * dx + dy * dy;
                    if (d > 1.0) continue;
                    if (paintTool_ == PaintTool::FillOval) {
                        paintPlot(x, y, true);
                    } else {
                        double ix = (x - mx) / irx, iy = (y - my) / iry;
                        if (ix * ix + iy * iy >= 1.0) paintPlot(x, y, true);
                    }
                }
            }
        }
    }
    paintDrawing_ = false;
}

void MacDesktop::handleTeachTextClick(const DeskWindow& w, int lx, int ly, bool shift, bool dbl) {
    int width = w.rect.width();
    int height = w.rect.height();
    // Inline Find bar (bottom strip above the 16px scroll strip)
    if (textFindOpen_ && ly >= height - 16 - 22 && ly < height - 16) {
        int top = height - 16 - 22;
        if (ly >= top + 3 && ly <= top + 19) {
            if (lx >= 40 && lx <= 220) { textFindFocused_ = true; return; }
            if (lx >= 226 && lx <= 270) { textFindNext(false); return; }
            if (lx >= 274 && lx <= 318) { textFindNext(true); return; }
            if (lx >= width - 38 && lx <= width - 20) { closeTextFind(); return; }
        }
        textFindFocused_ = true;
        return;
    }
    if (ly < 19) {
        const int16_t fids[3] = {FONT_CHICAGO, FONT_GENEVA, FONT_MONACO};
        for (int i = 0; i < 3; ++i) {
            if (lx >= 6 + i * 62 && lx <= 64 + i * 62) { textFont_ = fids[i]; return; }
        }
        auto inTool = [&](int x0, int x1) { return x1 <= width - 20 && lx >= x0 && lx <= x1; };
        if (inTool(196, 214)) { textFace_ = static_cast<uint8_t>(textFace_ ^ STYLE_BOLD); return; }
        if (inTool(216, 234)) { textFace_ = static_cast<uint8_t>(textFace_ ^ STYLE_ITALIC); return; }
        if (inTool(236, 254)) { textFace_ = static_cast<uint8_t>(textFace_ ^ STYLE_UNDERLINE); return; }
        if (inTool(262, 316)) { speakSimpleText(); return; }
        if (inTool(318, 386)) { setSimpleTextVoice((speechVoice_ + 1) % 4); return; }
        if (inTool(392, 428)) {
            if (textFindOpen_) closeTextFind();
            else openTextFind();
            return;
        }
        if (inTool(432, 468)) {
            if (!textDocHostPath_.empty()) {
                std::string statusMsg;
                saveCurrentTextDocument(statusMsg);
            } else {
                saveSimpleTextToHD();
            }
            return;
        }
    } else {
        textFindFocused_ = false;
        int maxX = w.rect.width() - 24;
        size_t hit = hitTestTextCursor(textDoc_, lx, ly, textFont_, 24, maxX, w.scrollY);
        if (dbl) {
            selectWordAtPos(textDoc_, hit, textSelAnchor_, textCursor_);
            textSelecting_ = false;
        } else {
            textCursor_ = hit;
            if (!shift) textSelAnchor_ = hit;
            textSelecting_ = true;
        }
    }
}

// =========================================================================
// SimpleText PlainTalk Speech, Font/Style & inline Find (Cmd+F / Cmd+G)
// =========================================================================

void MacDesktop::setSimpleTextDocument(const std::string& text) {
    textDoc_ = text;
    textCursor_ = textSelAnchor_ = 0;
    textFindIdx_ = -1;
    for (auto& w : windows_) {
        if (w.kind == DeskWinKind::TeachText) w.scrollY = 0;
    }
    dirty_ = true;
}

const char* MacDesktop::speechVoiceName(int voice) {
    static const char* kVoices[4] = {"Fred", "Victoria", "Zarvox", "Trinoids"};
    return kVoices[std::clamp(voice, 0, 3)];
}

void MacDesktop::setSimpleTextVoice(int voice) {
    speechVoice_ = std::clamp(voice, 0, 3);
    showToast(std::string("PlainTalk voice: ") + speechVoiceName(speechVoice_) + ".");
    dirty_ = true;
}

bool MacDesktop::speakSimpleText() {
    size_t lo = std::min(simpleTextSelStart(), textDoc_.size());
    size_t hi = std::min(simpleTextSelEnd(), textDoc_.size());
    std::string text = (hi > lo) ? textDoc_.substr(lo, hi - lo) : textDoc_;
    size_t s = text.find_first_not_of(" \t\r\n");
    if (s == std::string::npos) {
        showToast("SimpleText: Nothing to speak.");
        return false;
    }
    text = text.substr(s);
    if (text.size() > 2000) text.resize(2000);

    static const double kPitch[4] = {46.0, 62.0, 50.0, 56.0};
    double wpm = static_cast<double>(std::clamp(speechRate_, 100, 260));
    double secs = 0.0;
    if (auto* aud = tb_.audio()) {
        secs = aud->playSpeech(text, speechVoice_, wpm, kPitch[speechVoice_]);
    } else {
        secs = MacAudio::estimateSpeechSeconds(text, wpm);
    }
    speakingTicks_ = std::max(30, static_cast<int>(secs * 60.0));
    lastSpokenText_ = text;
    showToast(std::string("Speaking with ") + speechVoiceName(speechVoice_) + "...");
    dirty_ = true;
    return true;
}

std::vector<size_t> MacDesktop::textFindMatches() const {
    std::vector<size_t> out;
    if (textFindQuery_.empty() || textDoc_.size() < textFindQuery_.size()) return out;
    auto lower = [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); };
    const size_t n = textFindQuery_.size();
    for (size_t i = 0; i + n <= textDoc_.size() && out.size() < 500;) {
        bool hit = true;
        for (size_t k = 0; k < n; ++k) {
            if (lower(textDoc_[i + k]) != lower(textFindQuery_[k])) { hit = false; break; }
        }
        if (hit) { out.push_back(i); i += n; }
        else ++i;
    }
    return out;
}

void MacDesktop::openTextFind() {
    textFindOpen_ = true;
    textFindFocused_ = true;
    size_t lo = simpleTextSelStart(), hi = std::min(simpleTextSelEnd(), textDoc_.size());
    if (hi > lo && hi - lo <= 40) {
        std::string sel = textDoc_.substr(lo, hi - lo);
        if (sel.find('\n') == std::string::npos) textFindQuery_ = sel;
    }
    textFindIdx_ = -1;
    dirty_ = true;
}

void MacDesktop::closeTextFind() {
    textFindOpen_ = false;
    textFindFocused_ = false;
    textFindIdx_ = -1;
    dirty_ = true;
}

bool MacDesktop::textFindNext(bool backwards) {
    auto matches = textFindMatches();
    if (matches.empty()) {
        textFindIdx_ = -1;
        if (!textFindQuery_.empty()) {
            showToast("SimpleText: \"" + textFindQuery_ + "\" not found.");
            if (onBeep) onBeep();
        }
        dirty_ = true;
        return false;
    }
    const size_t n = textFindQuery_.size();
    int idx = -1;
    if (!backwards) {
        size_t from = simpleTextSelEnd();
        for (size_t i = 0; i < matches.size(); ++i) {
            if (matches[i] >= from) { idx = static_cast<int>(i); break; }
        }
        if (idx < 0) idx = 0; // Wrap to top
    } else {
        size_t before = simpleTextSelStart();
        for (int i = static_cast<int>(matches.size()) - 1; i >= 0; --i) {
            if (matches[static_cast<size_t>(i)] < before) { idx = i; break; }
        }
        if (idx < 0) idx = static_cast<int>(matches.size()) - 1; // Wrap to bottom
    }
    size_t m = matches[static_cast<size_t>(idx)];
    textSelAnchor_ = m;
    textCursor_ = m + n;
    textFindIdx_ = idx;
    for (auto& w : windows_) {
        if (w.kind == DeskWinKind::TeachText) {
            int maxX = w.rect.width() - 24;
            int viewH = std::max(20, w.rect.height() - 16 - 22 - (textFindOpen_ ? 22 : 0));
            ensureTextCursorVisible(w, textDoc_, textCursor_, textFont_, 24, maxX, viewH);
        }
    }
    dirty_ = true;
    return true;
}

bool MacDesktop::handleTextFindKey(uint8_t ascii, bool shift) {
    if (ascii == 27) {
        closeTextFind();
    } else if (ascii == '\r' || ascii == '\n' || ascii == 3) {
        textFindNext(shift);
    } else if (ascii == 8) {
        if (!textFindQuery_.empty()) textFindQuery_.pop_back();
        textFindIdx_ = -1;
    } else if (ascii >= 32 && ascii < 127) {
        if (textFindQuery_.size() < 40) textFindQuery_.push_back(static_cast<char>(ascii));
        textFindIdx_ = -1;
    }
    dirty_ = true;
    return true;
}

void MacDesktop::renderTextFindBar(const DeskWindow& w, bool active) {
    int width = w.rect.width();
    int height = w.rect.height();
    int top = height - 16 - 22;
    MacRect bar = {static_cast<int16_t>(top), 0, static_cast<int16_t>(height - 16), static_cast<int16_t>(width - 16)};
    if (qd_.colorMode()) qd_.fillRectRGB(bar, {230, 232, 244});
    else qd_.fillRect(bar, QuickDraw::PAT_WHITE);
    qd_.moveTo(0, static_cast<int16_t>(top)); qd_.lineTo(static_cast<int16_t>(width - 16), static_cast<int16_t>(top));

    qd_.state().txFont = FONT_GENEVA;
    qd_.state().txMode = srcOr;
    qd_.drawStringAt(8, static_cast<int16_t>(top + 15), "Find:");
    MacRect field = {static_cast<int16_t>(top + 3), 40, static_cast<int16_t>(top + 19), 220};
    qd_.fillRect(field, QuickDraw::PAT_WHITE);
    qd_.frameRect(field);
    if (textFindFocused_ && qd_.colorMode()) {
        qd_.setForeColor({44, 92, 196});
        qd_.frameRect({static_cast<int16_t>(field.top - 1), static_cast<int16_t>(field.left - 1),
                       static_cast<int16_t>(field.bottom + 1), static_cast<int16_t>(field.right + 1)});
        qd_.setForeColor({0, 0, 0});
    }
    std::string shownQ = textFindQuery_;
    while (shownQ.size() > 1 && BitmapFonts::stringWidth(FONT_GENEVA, shownQ) > 170) shownQ.erase(0, 1);
    if (active && textFindFocused_ && caretVisible()) shownQ += "|";
    qd_.drawStringAt(45, static_cast<int16_t>(top + 15), shownQ);

    qd_.drawButton({static_cast<int16_t>(top + 3), 226, static_cast<int16_t>(top + 19), 270}, "Next", true);
    qd_.drawButton({static_cast<int16_t>(top + 3), 274, static_cast<int16_t>(top + 19), 318}, "Prev", false);

    std::string status;
    if (!textFindQuery_.empty()) {
        size_t n = textFindMatches().size();
        if (n == 0) status = "Not found";
        else if (textFindIdx_ >= 0) status = std::to_string(textFindIdx_ + 1) + " of " + std::to_string(n);
        else status = std::to_string(n) + (n == 1 ? " match" : " matches");
    }
    if (!status.empty()) {
        if (qd_.colorMode() && status == "Not found") qd_.setForeColor({176, 30, 30});
        qd_.drawStringAt(326, static_cast<int16_t>(top + 15), status);
        qd_.setForeColor({0, 0, 0});
    }
    MacRect closeBox = {static_cast<int16_t>(top + 3), static_cast<int16_t>(width - 38),
                        static_cast<int16_t>(top + 19), static_cast<int16_t>(width - 20)};
    qd_.fillRect(closeBox, QuickDraw::PAT_WHITE);
    qd_.frameRect(closeBox);
    qd_.drawCenteredString(closeBox, "x");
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
            double lhs = calcAcc_;
            char op = calcOp_;
            if (op == '+') calcAcc_ += cur;
            else if (op == '-') calcAcc_ -= cur;
            else if (op == '*') calcAcc_ *= cur;
            else if (op == '/') calcAcc_ = (cur != 0.0) ? (calcAcc_ / cur) : 0.0;
            calcDisplay_ = formatNum(calcAcc_);
            std::string entry = formatNum(lhs) + " " + std::string(1, op) + " " + formatNum(cur) + " = " + calcDisplay_;
            calcTape_.push_back(std::move(entry));
            if (calcTape_.size() > 200) calcTape_.erase(calcTape_.begin());
            int visRows = 10;
            calcTapeScroll_ = std::max(0, static_cast<int>(calcTape_.size()) - visRows);
            dirty_ = true;
        } else {
            calcAcc_ = cur;
        }
        calcOp_ = (ch == '=' || ch == '\r' || ch == '\n') ? 0 : ch;
        calcClearOnNext_ = true;
    }
}

void MacDesktop::handleCalculatorClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();

    // Tape toggle button below keypad
    if (height >= 190 && lx >= 10 && lx <= 116 && ly >= 169 && ly <= 187) {
        toggleCalculatorTape();
        return;
    }

    // Paper Tape panel buttons
    if (calcTapeOpen_ && width >= 220 && lx >= 126 && lx <= width - 8 && ly >= 8 && ly <= height - 8) {
        int panelLeft = 126;
        int panelRight = width - 8;
        int by = (height - 8) - 21;
        if (ly >= by && ly <= by + 16) {
            int maxScroll = std::max(0, static_cast<int>(calcTape_.size()) - 10);
            if (lx >= panelLeft + 5 && lx <= panelLeft + 23) {
                if (calcTapeScroll_ > 0) calcTapeScroll_--;
            } else if (lx >= panelLeft + 26 && lx <= panelLeft + 44) {
                if (calcTapeScroll_ < maxScroll) calcTapeScroll_++;
            } else if (lx >= panelLeft + 48 && lx <= panelLeft + 92) {
                clearCalculatorTape();
            } else if (lx >= panelLeft + 96 && lx <= panelRight - 5) {
                copyCalculatorTape();
            }
        }
        return;
    }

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

void MacDesktop::handleNotePadClick(const DeskWindow& w, int lx, int ly, bool shift, bool dbl) {
    int fy = w.rect.height() - 20;
    if (lx <= 24 && ly >= fy - 24 && ly <= fy) {
        if (lx + (ly - (fy - 22)) < 22) notePage_ = (notePage_ + 7) % 8;
        else notePage_ = (notePage_ + 1) % 8;
        noteCursors_[notePage_] = std::min(noteCursors_[notePage_], notePages_[notePage_].size());
        noteSelAnchors_[notePage_] = noteCursors_[notePage_];
        return;
    }
    if (ly < fy - 4) {
        size_t hit = hitTestTextCursor(notePages_[notePage_], lx, ly, FONT_GENEVA, 16, w.rect.width() - 8, 0);
        if (dbl) {
            selectWordAtPos(notePages_[notePage_], hit, noteSelAnchors_[notePage_], noteCursors_[notePage_]);
            noteSelecting_ = false;
        } else {
            noteCursors_[notePage_] = hit;
            if (!shift) noteSelAnchors_[notePage_] = hit;
            noteSelecting_ = true;
        }
    }
}

void MacDesktop::handleStickiesClick(const DeskWindow& w, int lx, int ly, bool shift, bool dbl) {
    auto* sn = stickyNoteForWindow(w);
    if (!sn) return;
    int width = w.rect.width() - 14;
    int height = w.rect.height();

    // Bottom bar: 6 pastel color swatches (x=6..98), "New" button (x=104..132), "Color" cycle button
    if (ly >= height - 18 && ly <= height - 2) {
        for (int i = 0; i < 6; ++i) {
            if (lx >= 6 + i * 16 && lx <= 18 + i * 16) {
                sn->color = i;
                showToast(std::string("Note color: ") + stickyColorName(i));
                return;
            }
        }
        if (width >= 170 && lx >= 104 && lx <= 132) {
            createNewStickyNote();
            return;
        }
        if (lx >= width - 46 && lx <= width - 4) {
            sn->color = (sn->color + 1) % 6;
            showToast(std::string("Note color: ") + stickyColorName(sn->color));
            return;
        }
        return;
    }
    if (lx < width && ly < height - 18) {
        size_t hit = hitTestTextCursor(sn->text, lx, ly, FONT_GENEVA, 16, width - 8, w.scrollY);
        if (dbl) {
            selectWordAtPos(sn->text, hit, sn->selAnchor, sn->cursor);
            stickySelecting_ = false;
        } else {
            sn->cursor = hit;
            if (!shift) sn->selAnchor = hit;
            stickySelecting_ = true;
        }
    }
}

void MacDesktop::handleWebBrowserClick(const DeskWindow& w, int lx, int ly, bool shift, bool dbl) {
    int vw = w.rect.width() - 16;
    int vh = w.rect.height() - 16;
    auto& web = tb_.webEngine();

    // Row 1 buttons: <, >, Reload, Home, MacRepo, JS Test, JS:On/Off, Up, Dn
    if (ly >= 2 && ly <= 20) {
        webUrlFocused_ = false;
        webFindFocused_ = false;
        if (lx >= 4 && lx <= 20) { web.goBack(); webUrlInput_ = web.currentUrl(); webUrlCursor_ = webUrlSelAnchor_ = webUrlInput_.size(); }
        else if (lx >= 22 && lx <= 38) { web.goForward(); webUrlInput_ = web.currentUrl(); webUrlCursor_ = webUrlSelAnchor_ = webUrlInput_.size(); }
        else if (lx >= 41 && lx <= 81 && activeWebTab_ >= 0 && activeWebTab_ < static_cast<int>(webTabs_.size()) &&
                 !webTabs_[static_cast<size_t>(activeWebTab_)].customHtml.empty()) {
            const auto& gt = webTabs_[static_cast<size_t>(activeWebTab_)];
            web.loadHtml(gt.url, gt.customHtml, false);
            webUrlInput_ = gt.url;
            webUrlCursor_ = webUrlSelAnchor_ = webUrlInput_.size();
        }
        else if (lx >= 41 && lx <= 81) {
            web.reload();
            webUrlInput_ = web.currentUrl();
            webUrlCursor_ = webUrlSelAnchor_ = webUrlInput_.size();
            showToast("Reloading " + webUrlInput_);
        }
        else if (lx >= 84 && lx <= 116) { web.goHome(); webUrlInput_ = web.currentUrl(); webUrlCursor_ = webUrlSelAnchor_ = webUrlInput_.size(); }
        else if (lx >= 119 && lx <= 165) { web.navigate("https://www.macintoshrepository.org/"); webUrlInput_ = web.currentUrl(); webUrlCursor_ = webUrlSelAnchor_ = webUrlInput_.size(); }
        else if (lx >= 168 && lx <= 208) { web.navigate("about:jstest"); webUrlInput_ = web.currentUrl(); webUrlCursor_ = webUrlSelAnchor_ = webUrlInput_.size(); }
        else if (lx >= 211 && lx <= 247) { web.setJsEnabled(!web.jsEnabled()); web.reload(); }
        else if (vw >= 360 && lx >= 250 && lx <= 298) { toggleWebReaderMode(); }
        else if (vw >= 406 && lx >= 301 && lx <= 345) {
            webBookmarksOpen_ = !webBookmarksOpen_;
            webBookmarkHover_ = -1;
            webHistoryOpen_ = false;
        }
        else if (vw >= 436 && lx >= 348 && lx <= 376) { addCurrentWebBookmark(); }
        else if (vw >= 470 && lx >= 379 && lx <= 411) {
            noteWebHistoryVisit();
            webHistoryOpen_ = !webHistoryOpen_;
            webHistoryHover_ = -1;
            webBookmarksOpen_ = false;
        }
        else if (vw >= 506 && lx >= 414 && lx <= 446) { setWebDarkMode(!web.prefersDarkMode()); }
        else if (vw >= 540 && lx >= 449 && lx <= 477) { setWebLoadImages(!web.loadImages()); }
        else if (lx >= vw - 54 && lx <= vw - 30) { web.scrollBy(-64); }
        else if (lx >= vw - 28 && lx <= vw - 4)  { web.scrollBy(64); }
        return;
    }

    // Row 2 URL box / Go button (full click-drag, double-click word select, triple-click select-all!)
    if (ly >= 22 && ly <= 39) {
        webFindFocused_ = false;
        if (lx >= vw - 32 && lx <= vw - 4) {
            webUrlFocused_ = false;
            webUrlSelecting_ = false;
            webUrlSelAnchor_ = webUrlCursor_;
            if (webUrlInput_ == "about:storage") openWebStorageInspector(false);
            else web.navigate(webUrlInput_);
        } else {
            web.blurFocusedInput();
            webUrlFocused_ = true;
            if (dbl) {
                webUrlClickCount_ = 2;
            } else if (webUrlClickCount_ >= 2 && (frameCount_ - webUrlLastClickFrame_) <= 25) {
                webUrlClickCount_ = 3;
            } else {
                webUrlClickCount_ = 1;
            }
            webUrlLastClickFrame_ = frameCount_;

            size_t hit = hitTestSingleLineField(webUrlInput_, lx, 8, webUrlViewStart_);
            if (webUrlClickCount_ >= 3) {
                webUrlSelAnchor_ = 0;
                webUrlCursor_ = webUrlInput_.size();
                webUrlSelecting_ = false;
                webUrlClickCount_ = 0;
            } else if (dbl) {
                selectWordAtPos(webUrlInput_, hit, webUrlSelAnchor_, webUrlCursor_);
                webUrlSelecting_ = false;
            } else {
                webUrlCursor_ = hit;
                if (!shift) webUrlSelAnchor_ = hit;
                webUrlSelecting_ = true;
            }
        }
        return;
    }

    // Optional Row 3 Find-in-Page Bar (y = 43..64 when webFindOpen_)
    int vpTop = 43;
    if (webFindOpen_) {
        vpTop = 65;
        if (ly >= 42 && ly <= 64) {
            webUrlFocused_ = false;
            webFindFocused_ = true;
            if (lx >= vw - 72 && lx <= vw - 52) {
                web.findPrev();
            } else if (lx >= vw - 50 && lx <= vw - 30) {
                web.findNext();
            } else if (lx >= vw - 26 && lx <= vw - 6) {
                webFindOpen_ = false;
                webFindFocused_ = false;
                webFindSelecting_ = false;
                web.clearFind();
            } else {
                if (dbl) {
                    webFindClickCount_ = 2;
                } else if (webFindClickCount_ >= 2 && (frameCount_ - webFindLastClickFrame_) <= 25) {
                    webFindClickCount_ = 3;
                } else {
                    webFindClickCount_ = 1;
                }
                webFindLastClickFrame_ = frameCount_;

                size_t hit = hitTestSingleLineField(webFindInput_, lx, 40, webFindViewStart_);
                if (webFindClickCount_ >= 3) {
                    webFindSelAnchor_ = 0;
                    webFindCursor_ = webFindInput_.size();
                    webFindSelecting_ = false;
                    webFindClickCount_ = 0;
                } else if (dbl) {
                    selectWordAtPos(webFindInput_, hit, webFindSelAnchor_, webFindCursor_);
                    webFindSelecting_ = false;
                } else {
                    webFindCursor_ = hit;
                    if (!shift) webFindSelAnchor_ = hit;
                    webFindSelecting_ = true;
                }
            }
            return;
        }
    }

    // Folder-Tab Strip (y = tabBarTop..tabBarBot right above viewport!)
    int tabBarTop = webFindOpen_ ? 64 : 42;
    int tabBarBot = tabBarTop + 20;
    vpTop = tabBarBot + 1;
    if (ly >= tabBarTop && ly <= tabBarBot) {
        webUrlFocused_ = false;
        webFindFocused_ = false;
        int tCount = std::max(1, static_cast<int>(webTabs_.size()));
        int availW = std::max(60, vw - 30);
        int tabW = std::clamp(availW / tCount, 68, 152);
        int curX = 4;
        for (int ti = 0; ti < tCount; ++ti) {
            int x1 = std::min(vw - 26, curX + tabW - 2);
            if (x1 <= curX + 24) break;
            if (lx >= curX && lx <= x1) {
                if (tCount > 1 && lx >= x1 - 14) {
                    closeWebTab(ti);
                } else {
                    switchWebTab(ti);
                }
                return;
            }
            curX += tabW;
        }
        int plusX = std::min(vw - 22, curX + 2);
        if (lx >= plusX && lx <= plusX + 20) {
            newWebTab("about:home");
        }
        return;
    }

    // Viewport click -> double-click word select, link/form click, or click-drag text selection
    // (including delegating drag-selection directly into focused HTML <input>/<textarea>/contenteditable!)
    webUrlFocused_ = false;
    webFindFocused_ = false;
    MacRect vp = {static_cast<int16_t>(vpTop), 2, static_cast<int16_t>(vh - 16), static_cast<int16_t>(vw - 2)};
    webLastVp_ = vp;
    if (vp.contains(lx, ly)) {
        int vx = lx - vp.left;
        int vy = ly - vp.top;
        if (dbl) {
            if (web.beginTextSelection(vx, vy, vp, false, true)) {
                web.endTextSelection();
                webSelecting_ = false;
                return;
            }
        }
        bool handled = web.handleClick(vx, vy, vp);
        if (handled) {
            webUrlInput_ = web.currentUrl();
            webUrlCursor_ = webUrlSelAnchor_ = webUrlInput_.size();
            // If clicking focused an HTML <input>/<textarea>/contenteditable, immediately arm drag selection!
            webSelecting_ = web.hasFocusedInput()
                ? web.beginTextSelection(vx, vy, vp, false, false)
                : false;
        } else {
            webSelecting_ = web.beginTextSelection(vx, vy, vp, false, false);
        }
    }
}

std::string MacDesktop::selectedWebUrlText() const {
    return extractSelectedSlice(webUrlInput_, webUrlSelAnchor_, webUrlCursor_);
}

std::string MacDesktop::selectedWebFindText() const {
    return extractSelectedSlice(webFindInput_, webFindSelAnchor_, webFindCursor_);
}

bool MacDesktop::isWebUrlAllSelected() const {
    if (!webUrlFocused_ || webUrlInput_.empty()) return false;
    size_t a = std::min(webUrlSelAnchor_, webUrlInput_.size());
    size_t c = std::min(webUrlCursor_, webUrlInput_.size());
    return std::min(a, c) == 0 && std::max(a, c) == webUrlInput_.size();
}

size_t MacDesktop::hitTestSingleLineField(const std::string& text, int clickLocalX, int textStartX, size_t viewStart) const {
    size_t vs = std::min(viewStart, text.size());
    int x = textStartX;
    if (clickLocalX <= x) return vs;
    for (size_t i = vs; i < text.size(); ++i) {
        int cw = BitmapFonts::charWidth(FONT_GENEVA, static_cast<uint8_t>(text[i]));
        if (clickLocalX < x + cw / 2) return i;
        x += cw;
    }
    return text.size();
}

void MacDesktop::renderSingleLineFieldText(const std::string& text, size_t cursor, size_t anchor,
                                           bool focused, bool active, MacRect box, int textX, int baselineY,
                                           size_t& outViewStart) {
    int maxW = std::max(16, box.width() - (textX - box.left) - 4);
    size_t cur = std::min(cursor, text.size());
    size_t anc = std::min(anchor, text.size());
    size_t selLo = std::min(cur, anc);
    size_t selHi = std::max(cur, anc);

    // Keep cursor visible inside box with smooth horizontal scroll offset
    size_t vs = std::min(outViewStart, cur);
    auto rangeWidth = [&](size_t from, size_t to) {
        int w = 0;
        for (size_t i = from; i < to && i < text.size(); ++i) {
            w += BitmapFonts::charWidth(FONT_GENEVA, static_cast<uint8_t>(text[i]));
        }
        return w;
    };
    while (vs < cur && rangeWidth(vs, cur) > maxW - 4) {
        vs++;
    }
    if (rangeWidth(0, text.size()) <= maxW) vs = 0;
    outViewStart = vs;

    MacRect savedClip = qd_.state().clipRect;
    MacRect innerClip = {
        static_cast<int16_t>(qd_.state().origin.v + box.top + 1),
        static_cast<int16_t>(qd_.state().origin.h + box.left + 1),
        static_cast<int16_t>(qd_.state().origin.v + box.bottom - 1),
        static_cast<int16_t>(qd_.state().origin.h + box.right - 1)
    };
    innerClip.top = std::max(innerClip.top, savedClip.top);
    innerClip.left = std::max(innerClip.left, savedClip.left);
    innerClip.bottom = std::min(innerClip.bottom, savedClip.bottom);
    innerClip.right = std::min(innerClip.right, savedClip.right);
    qd_.setClipRect(innerClip);

    qd_.state().txFont = FONT_GENEVA;
    int x = textX;
    for (size_t i = vs; i <= text.size(); ++i) {
        if (focused && active && selLo == selHi && i == cur && caretVisible()) {
            qd_.moveTo(static_cast<int16_t>(x), static_cast<int16_t>(box.top + 2));
            qd_.lineTo(static_cast<int16_t>(x), static_cast<int16_t>(box.bottom - 2));
        }
        if (i == text.size()) break;
        int cw = BitmapFonts::charWidth(FONT_GENEVA, static_cast<uint8_t>(text[i]));
        if (x > box.right) break;
        bool inSel = (focused && selLo < selHi && i >= selLo && i < selHi);
        if (inSel) {
            MacRect hl = {static_cast<int16_t>(box.top + 2), static_cast<int16_t>(x),
                          static_cast<int16_t>(box.bottom - 2), static_cast<int16_t>(x + cw)};
            if (qd_.colorMode()) {
                qd_.fillRectRGB(hl, highlightColorRGB());
                qd_.state().txMode = srcOr;
            } else {
                qd_.fillRect(hl, QuickDraw::PAT_BLACK);
                qd_.state().txMode = srcBic;
            }
        } else {
            qd_.state().txMode = srcOr;
        }
        qd_.moveTo(static_cast<int16_t>(x), static_cast<int16_t>(baselineY));
        qd_.drawChar(static_cast<uint8_t>(text[i]));
        qd_.state().txMode = srcOr;
        x += cw;
    }
    qd_.setClipRect(savedClip);
}

void MacDesktop::executeStripPopupAction(const std::string& modId, const std::string& action) {
    (void)modId;
    if (action == "depth_color") {
        qd_.setColorMode(true);
        showToast("Display depth: Color (24-bit).");
    } else if (action == "depth_mono") {
        qd_.setColorMode(false);
        showToast("Display depth: Black & White (1-bit).");
    } else if (action == "vol_7") {
        setAlertVolume(7); playAlertSound();
    } else if (action == "vol_5") {
        setAlertVolume(5); playAlertSound();
    } else if (action == "vol_3") {
        setAlertVolume(3); playAlertSound();
    } else if (action == "vol_1") {
        setAlertVolume(1); playAlertSound();
    } else if (action == "vol_0") {
        setAlertVolume(0); showToast("Alert Sound muted (0/7).");
    } else if (action == "vol_test") {
        playAlertSound(); showToast("Alert sound tested.");
    } else if (action == "vol_cp") {
        controlPanelTab_ = 1;
        openOrFocusWindow(DeskWinKind::ControlPanel, "Control Panels", defaultRectForKind(DeskWinKind::ControlPanel));
    } else if (action == "sticky_open") {
        openOrFocusWindow(DeskWinKind::Stickies, "Stickies", {96, 270, 244, 466});
    } else if (action == "sticky_new_0") {
        createNewStickyNote("", 0);
    } else if (action == "sticky_new_1") {
        createNewStickyNote("", 1);
    } else if (action == "sticky_new_2") {
        createNewStickyNote("", 2);
    } else if (action == "web_os") {
        webUrlInput_ = tb_.webEngine().currentUrl();
        openOrFocusWindow(DeskWinKind::WebBrowser, "MacWeb 7.5 (litehtml + QuickJS)", defaultRectForKind(DeskWinKind::WebBrowser));
    } else if (action == "web_ppc") {
        launchBuiltinPPCApp("browser-ppc");
    } else if (action == "web_68k") {
        launchBuiltin68kApp("browser");
    } else if (action.rfind("res_", 0) == 0) {
        if (action == "res_immersive") {
            bool nextImm = !immersiveMode_;
            if (onRequestImmersiveMode) onRequestImmersiveMode(nextImm);
            else setImmersiveMode(nextImm);
        } else {
            int rw = 0, rh = 0;
            if (std::sscanf(action.c_str() + 4, "%dx%d", &rw, &rh) == 2 && rw >= 512 && rh >= 342) {
                applyDisplayResolution(rw, rh);
                if (onRequestResolution) onRequestResolution(rw, rh);
            }
        }
    } else if (action == "atalk_on") {
        appleTalkActive_ = true;
        showToast("AppleTalk set to Active.");
    } else if (action == "atalk_off") {
        appleTalkActive_ = false;
        showToast("AppleTalk set to Inactive.");
    } else if (action == "atalk_chooser") {
        openOrFocusWindow(DeskWinKind::Chooser, "Chooser", defaultRectForKind(DeskWinKind::Chooser));
    } else if (action == "cpu_turbo") {
        setTurboSpeed(true);
        showToast("68k CPU speed set to Turbo.");
    } else if (action == "cpu_16mhz") {
        setTurboSpeed(false);
        showToast("68k CPU speed set to Classic 16 MHz.");
    } else if (action == "arch_auto") {
        setArchPref(ArchPref::Auto);
        showToast("CPU architecture preference: Auto (Prefer PPC).");
    } else if (action == "arch_ppc") {
        setArchPref(ArchPref::PPC);
        showToast("CPU architecture preference: PowerPC Only.");
    } else if (action == "arch_68k") {
        setArchPref(ArchPref::M68k);
        showToast("CPU architecture preference: Motorola 68k Only.");
    } else if (action == "ext_open") {
        openOrFocusWindow(DeskWinKind::ExtensionsManager, "Extensions Manager", defaultRectForKind(DeskWinKind::ExtensionsManager));
    } else if (action == "ext_all") {
        applyExtensionPreset(0);
    } else if (action == "ext_base") {
        applyExtensionPreset(1);
    } else if (action == "ext_off") {
        applyExtensionPreset(2);
    }
}

bool MacDesktop::handleControlStripPopupClick(int x, int y) {
    MacRect pr = activeStripPopupRect();
    if (pr.empty() || !pr.contains(x, y)) return false;

    auto mods = visibleControlStripModuleIds();
    if (openStripModuleIdx_ < 0 || openStripModuleIdx_ >= static_cast<int>(mods.size())) return false;
    std::string modId = mods[static_cast<size_t>(openStripModuleIdx_)];
    auto items = stripPopupItemsForModule(modId);

    int yy = pr.top + 2;
    std::string chosenAction;
    for (const auto& it : items) {
        int ih = it.separator ? 9 : 16;
        if (!it.separator && y >= yy && y < yy + ih) {
            chosenAction = it.action;
            break;
        }
        yy += ih;
    }
    openStripModuleIdx_ = -1;
    hoverStripPopupItem_ = -1;
    if (!chosenAction.empty()) {
        executeStripPopupAction(modId, chosenAction);
    }
    return true;
}

bool MacDesktop::handleControlStripClick(int x, int y) {
    if (!isControlStripVisible()) return false;
    auto mods = visibleControlStripModuleIds();
    int total = static_cast<int>(mods.size());
    int sw = qd_.screenWidth();
    int sh = qd_.screenHeight();
    int stripH = 22;
    int top = sh - stripH - 4;
    constexpr int tileStep = 48;
    constexpr int tileW = 44;

    bool needsScroll = controlStripExpanded_ && (4 + total * tileStep + 22 > sw - 16);
    int leftPad = needsScroll ? 20 : 4;
    int rightArrowsW = needsScroll ? 16 : 0;
    int maxVisible = std::max(1, (sw - 16 - leftPad - rightArrowsW - 22) / tileStep);
    int visibleCount = controlStripExpanded_ ? std::min(total, maxVisible) : 0;
    int scrollOff = needsScroll ? std::clamp(controlStripScrollOff_, 0, std::max(0, total - visibleCount)) : 0;

    int stripW = controlStripExpanded_
        ? (leftPad + visibleCount * tileStep + rightArrowsW + 22)
        : 24;
    stripW = std::min(stripW, sw - 4);
    if (x < 0 || x >= stripW || y < top || y >= top + stripH) return false;

    // Right collapse/expand tab
    if (x >= stripW - 18) {
        controlStripExpanded_ = !controlStripExpanded_;
        openStripModuleIdx_ = -1;
        hoverStripPopupItem_ = -1;
        return true;
    }
    if (!controlStripExpanded_) return true;

    // Optional horizontal scroll arrows when strip exceeds screen width
    if (needsScroll) {
        if (x >= 3 && x < 18) {
            controlStripScrollOff_ = std::max(0, scrollOff - 1);
            openStripModuleIdx_ = -1;
            return true;
        }
        int rx = leftPad + visibleCount * tileStep;
        if (x >= rx && x < rx + 15) {
            controlStripScrollOff_ = std::min(std::max(0, total - visibleCount), scrollOff + 1);
            openStripModuleIdx_ = -1;
            return true;
        }
    }

    for (int slot = 0; slot < visibleCount; ++slot) {
        int x0 = leftPad + slot * tileStep;
        if (x >= x0 && x < x0 + tileW) {
            int modIdx = scrollOff + slot;
            const std::string& modId = mods[static_cast<size_t>(modIdx)];
            bool clickedChevron = (x >= x0 + tileW - 12);

            // Preserve legacy one-click actions on the left body of Color, Sticky & Web tiles,
            // while clicking their right '^' chevron (or anywhere on all other modules) opens upward popup!
            if (!clickedChevron && modId == "csm_depth") {
                openStripModuleIdx_ = -1;
                qd_.setColorMode(!qd_.colorMode());
                showToast(qd_.colorMode() ? "Switched to Mac OS 7.5.5 Color mode." : "Switched to 1-bit Monochrome mode.");
                return true;
            }
            if (!clickedChevron && modId == "csm_sticky") {
                openStripModuleIdx_ = -1;
                openOrFocusWindow(DeskWinKind::Stickies, "Stickies", {96, 270, 244, 466});
                return true;
            }
            if (!clickedChevron && modId == "csm_web") {
                openStripModuleIdx_ = -1;
                webUrlInput_ = tb_.webEngine().currentUrl();
                openOrFocusWindow(DeskWinKind::WebBrowser, "MacWeb 7.5 (litehtml + QuickJS)", defaultRectForKind(DeskWinKind::WebBrowser));
                return true;
            }

            // Toggle authentic upward popup menu for this Control Strip module
            openStripModuleIdx_ = (openStripModuleIdx_ == modIdx) ? -1 : modIdx;
            hoverStripPopupItem_ = -1;
            return true;
        }
    }
    return true;
}

void MacDesktop::handleExtensionsManagerClick(const DeskWindow& w, int lx, int ly) {
    int height = w.rect.height();
    // Preset buttons row (y = 24..44)
    if (ly >= 24 && ly <= 44) {
        if (lx >= 10 && lx <= 136) { applyExtensionPreset(0); return; }
        if (lx >= 142 && lx <= 218) { applyExtensionPreset(1); return; }
        if (lx >= 224 && lx <= 290) { applyExtensionPreset(2); return; }
        if (lx >= 298 && lx <= 380) {
            openOrFocusWindow(DeskWinKind::RestartConfirm, "Restart", defaultRectForKind(DeskWinKind::RestartConfirm));
            return;
        }
    }

    int listTop = 67;
    int listBot = std::max(listTop + 18, height - 24);
    if (ly >= listTop && ly < listBot) {
        int idx = (ly - listTop + w.scrollY) / 18;
        if (idx >= 0 && idx < static_cast<int>(extensions_.size())) {
            extMgrSelected_ = idx;
            auto& ext = extensions_[static_cast<size_t>(idx)];
            setExtensionEnabled(ext.id, !ext.enabled);
            showToast(ext.name + (ext.enabled ? " enabled." : " disabled."));
        }
    }
}

void MacDesktop::handleSystemFolderClick(const DeskWindow& w, int lx, int ly, bool dbl) {
    int width = w.rect.width();
    int height = w.rect.height();
    if (height >= 200 && ly >= height - 44 && ly <= height - 26) {
        if (lx >= 10 && lx <= 66) { openTcpIp(); return; }
        if (lx >= 70 && lx <= 124) { openLabelsPanel(); return; }
        if (lx >= 128 && lx <= 190) { openNumbersPanel(); return; }
        if (lx >= 194 && lx <= 250) { openStartupItems(); return; }
        if (lx >= 254 && lx <= 308) { openEnergySaver(); return; }
        if (lx >= 312 && lx <= 368) { openSharingSetup(); return; }
        if (lx >= 372 && lx <= 434) { openDesktopPatterns(); return; }
        if (lx >= 438 && lx <= std::max(490, width - 10)) { openSpeechPanel(); return; }
    }
    if (height >= 200 && ly >= height - 22 && ly <= height - 4) {
        if (lx >= 10 && lx <= 174) { openAppleMenuOptions(); return; }
        if (lx >= 180 && lx <= 326) { openEasyAccessPanel(); return; }
        if (lx >= 332 && lx <= std::max(490, width - 10)) { openFontSuitcase(); return; }
    }
    int hit = -1;
    for (int i = 0; i < 4; ++i) {
        int col = i % 2;
        int row = i / 2;
        int ix = 54 + col * 170;
        int iy = 32 + row * 82;
        if (lx >= ix - 24 && lx <= ix + 56 && ly >= iy && ly <= iy + 62) {
            hit = i;
            break;
        }
    }
    systemFolderSelected_ = hit;
    if (dbl && hit >= 0) {
        if (hit == 0) {
            openOrFocusWindow(DeskWinKind::ExtensionsManager, "Extensions Manager", defaultRectForKind(DeskWinKind::ExtensionsManager));
        } else if (hit == 1) {
            auto* ew = openOrFocusWindow(DeskWinKind::ExtensionsManager, "Extensions Manager", defaultRectForKind(DeskWinKind::ExtensionsManager));
            if (ew) setWindowScrollY(*ew, 180);
        } else if (hit == 2) {
            openOrFocusWindow(DeskWinKind::ControlPanel, "Control Panels", defaultRectForKind(DeskWinKind::ControlPanel));
        } else if (hit == 3) {
            showToast(vfsPersistDir_.empty()
                ? "Preferences: In-memory MacVFS Preferences folder."
                : ("Preferences persisted in " + vfsPersistDir_));
        }
    }
}

void MacDesktop::handleControlPanelClick(const DeskWindow& w, int lx, int ly) {
    (void)w;
    // Tab bar click (y = 0..22)
    if (ly >= 0 && ly <= 22) {
        if (lx >= 6 && lx <= 96) controlPanelTab_ = 0;
        else if (lx >= 100 && lx <= 216) controlPanelTab_ = 1;
        else if (lx >= 220 && lx <= 294) controlPanelTab_ = 2;
        else if (lx >= 298 && lx <= 362) controlPanelTab_ = 3;
        else if (lx >= 366 && lx <= 440) controlPanelTab_ = 4;
        return;
    }

    if (controlPanelTab_ == 0) {
        // 16 Classic Preset Pattern Swatches (y = 42..90)
        for (int i = 0; i < 16; ++i) {
            int col = i % 8, row = i / 8;
            if (lx >= 14 + col * 36 && lx <= 44 + col * 36 && ly >= 42 + row * 26 && ly <= 62 + row * 26) {
                deskPatternIdx_ = i;
                useCustomDesktopPattern_ = false;
                useDesktopPatternPreset_ = false;
                customDesktopPattern_ = QuickDraw::pattern(i);
                mem_.writeBytes(lm::DeskPattern, QuickDraw::pattern(i).data(), 8);
                return;
            }
        }
        // Live 8x8 Magnified Pixel Editor Grid (x = 14..94, y = 116..196, 10x10 cells)
        if (lx >= 14 && lx < 94 && ly >= 116 && ly < 196) {
            int col = (lx - 14) / 10;
            int row = (ly - 116) / 10;
            bool curBit = (customDesktopPattern_[static_cast<size_t>(row)] & (0x80u >> col)) != 0;
            dragPatternDrawBit_ = !curBit;
            dragPatternEditor_ = true;
            toggleCustomDesktopPatternPixel(row, col);
            return;
        }
        // Invert / Clear mini buttons below live preview (y = 180..196)
        if (ly >= 180 && ly <= 196 && lx >= 110 && lx <= 145) {
            for (auto& b : customDesktopPattern_) b = static_cast<uint8_t>(~b);
            useCustomDesktopPattern_ = true;
            mem_.writeBytes(lm::DeskPattern, customDesktopPattern_.data(), 8);
            return;
        }
        if (ly >= 180 && ly <= 196 && lx >= 147 && lx <= 182) {
            customDesktopPattern_.fill(0);
            useCustomDesktopPattern_ = true;
            mem_.writeBytes(lm::DeskPattern, customDesktopPattern_.data(), 8);
            return;
        }
        // Click Live Preview Swatch to activate custom 8x8 pattern directly
        if (lx >= 110 && lx <= 182 && ly >= 116 && ly <= 176) {
            useCustomDesktopPattern_ = true;
            mem_.writeBytes(lm::DeskPattern, customDesktopPattern_.data(), 8);
            showToast("Custom 8x8 desktop pattern activated.");
            return;
        }
        // FG color swatches (y = 118..130, x = 216 + i*12)
        if (ly >= 116 && ly <= 132) {
            for (int i = 0; i < 8; ++i) {
                if (lx >= 216 + i * 12 && lx <= 227 + i * 12) {
                    setCustomPatternColors(i, customPatternBgIdx_);
                    return;
                }
            }
        }
        // BG color swatches (y = 138..150, x = 216 + i*12)
        if (ly >= 136 && ly <= 152) {
            for (int i = 0; i < 8; ++i) {
                if (lx >= 216 + i * 12 && lx <= 227 + i * 12) {
                    setCustomPatternColors(customPatternFgIdx_, i);
                    return;
                }
            }
        }
        // Bottom checkboxes
        if (lx >= 14 && lx <= 150 && ly >= 208 && ly <= 224) {
            qd_.setColorMode(!qd_.colorMode());
            return;
        }
        if (lx >= 156 && lx <= 300 && ly >= 208 && ly <= 224) {
            setHiResMode(!qd_.hiResMode());
            return;
        }
        if (lx >= 14 && lx <= 168 && ly >= 226 && ly <= 244) {
            balloonHelpEnabled_ = !balloonHelpEnabled_;
            showToast(balloonHelpEnabled_ ? "Balloon Help enabled." : "Balloon Help disabled.");
            return;
        }
        if (lx >= 178 && lx <= 312 && ly >= 226 && ly <= 245) {
            openOrFocusWindow(DeskWinKind::ExtensionsManager, "Extensions Manager", defaultRectForKind(DeskWinKind::ExtensionsManager));
            return;
        }
        if (lx >= 318 && lx <= 436 && ly >= 226 && ly <= 245) {
            openScreenSaverControlPanel();
            return;
        }
        if (ly >= 274 && ly <= 290) {
            for (int i = 0; i < 4; ++i) {
                if (lx >= 96 + i * 26 && lx <= 120 + i * 26) { setMenuBlinkCount(i); return; }
            }
            for (int i = 0; i < 3; ++i) {
                if (lx >= 306 + i * 44 && lx <= 346 + i * 44) { setCaretBlinkRate(i); return; }
            }
            return;
        }
        if (lx >= 326 && lx <= 434 && ly >= 44 && ly <= 66) {
            openAppleMenuOptions();
            return;
        }
        if (lx >= 326 && lx <= 434 && ly >= 70 && ly <= 92) {
            openEasyAccessPanel();
            return;
        }
        if (lx >= 326 && lx <= 434 && ly >= 130 && ly <= 152) {
            openDesktopPatterns();
            return;
        }
        if (lx >= 326 && lx <= 434 && ly >= 158 && ly <= 180) {
            openSpeechPanel();
            return;
        }
        if (lx >= 148 && lx <= 200 && ly >= 246 && ly <= 263) {
            openColorPanel();
            return;
        }
        if (lx >= 204 && lx <= 280 && ly >= 246 && ly <= 263) {
            openNumbersPanel();
            return;
        }
        if (lx >= 286 && lx <= 354 && ly >= 246 && ly <= 263) {
            openTcpIp();
            return;
        }
        if (lx >= 360 && lx <= 436 && ly >= 246 && ly <= 263) {
            openEnergySaver();
            return;
        }
        if (lx >= 214 && lx <= 294 && ly >= 296 && ly <= 314) {
            openSharingSetup();
            return;
        }
        if (lx >= 300 && lx <= 436 && ly >= 296 && ly <= 314) {
            openMouseKeyboardPanel();
            return;
        }
        if (lx >= 14 && lx <= 206 && ly >= 296 && ly <= 314) {
            showLauncherAtStartup_ = !showLauncherAtStartup_;
            showToast(showLauncherAtStartup_ ? "Launcher will open at startup." : "Launcher will not open at startup.");
            return;
        }
    } else if (controlPanelTab_ == 1) {
        if (lx >= 16 && lx <= 290 && ly >= 46 && ly <= 61) { qd_.setColorMode(true); return; }
        if (lx >= 16 && lx <= 290 && ly >= 62 && ly <= 77) { qd_.setColorMode(false); return; }
        if (lx >= 16 && lx <= 290 && ly >= 88 && ly <= 103) { setHiResMode(true); return; }
        if (lx >= 16 && lx <= 290 && ly >= 104 && ly <= 119) { setHiResMode(false); return; }
        if (lx >= 16 && lx <= 290 && ly >= 124 && ly <= 142) {
            setForce640x480(!force640x480_);
            showToast(force640x480_ ? "Forced 640x480 256-color mode enabled." : "Forced 640x480 mode disabled.");
            return;
        }
        if (lx >= 112 && lx <= 220 && ly >= 152 && ly <= 172) {
            playAlertSound();
            showToast(std::string(alertSoundDisplayName(alertSound_)) + " alert sound played.");
            return;
        }
        // Alert Volume (0..7) stepped slider click/drag
        if (lx >= 100 && lx <= 282 && ly >= 178 && ly <= 198) {
            dragAlertVolSlider_ = true;
            updateControlPanelAlertVolumeAt(lx);
            playAlertSound();
            return;
        }
        // 6 Classic System 7.5.5 Alert Sound buttons
        struct SoundHit { const char* id; int x0, y0, x1, y1; };
        static const SoundHit kSoundHits[6] = {
            {"simple_beep", 14,  204, 108, 222},
            {"sosumi",      114, 204, 208, 222},
            {"quack",       214, 204, 308, 222},
            {"wild_eep",    14,  226, 108, 244},
            {"droplet",     114, 226, 208, 244},
            {"indigo",      214, 226, 308, 244},
        };
        if (lx >= 318 && lx <= 436 && ly >= 226 && ly <= 244) {
            openColorPanel();
            return;
        }
        for (const auto& sh : kSoundHits) {
            if (lx >= sh.x0 && lx <= sh.x1 && ly >= sh.y0 && ly <= sh.y1) {
                setAlertSound(sh.id);
                playAlertSound();
                showToast(std::string("Alert sound set to ") + alertSoundDisplayName(alertSound_) + ".");
                return;
            }
        }
    } else if (controlPanelTab_ == 2) {
        if (lx >= 16 && lx <= 300 && ly >= 84 && ly <= 99) {
            setTurboSpeed(true);
            showToast("68k CPU speed set to Turbo.");
            return;
        }
        if (lx >= 16 && lx <= 300 && ly >= 100 && ly <= 115) {
            setTurboSpeed(false);
            showToast("68k CPU speed capped to Classic 16 MHz.");
            return;
        }
        if (lx >= 16 && lx <= 300 && ly >= 142 && ly <= 157) {
            setArchPref(ArchPref::Auto);
            showToast("CPU architecture preference: Auto (Prefer PowerPC).");
            return;
        }
        if (lx >= 16 && lx <= 300 && ly >= 158 && ly <= 173) {
            setArchPref(ArchPref::PPC);
            showToast("CPU architecture preference: PowerPC Only.");
            return;
        }
        if (lx >= 16 && lx <= 300 && ly >= 174 && ly <= 189) {
            setArchPref(ArchPref::M68k);
            showToast("CPU architecture preference: Motorola 68000 Only.");
            return;
        }
    } else if (controlPanelTab_ == 3) {
        // Tab 3: Views Control Panel
        if (lx >= 16 && lx <= 150 && ly >= 44 && ly <= 61) {
            viewShowSize_ = !viewShowSize_;
            showToast(viewShowSize_ ? "Views: Show size enabled." : "Views: Show size hidden.");
            return;
        }
        if (lx >= 16 && lx <= 150 && ly >= 62 && ly <= 79) {
            viewShowKind_ = !viewShowKind_;
            showToast(viewShowKind_ ? "Views: Show kind enabled." : "Views: Show kind hidden.");
            return;
        }
        if (lx >= 16 && lx <= 150 && ly >= 80 && ly <= 97) {
            viewShowLabel_ = !viewShowLabel_;
            showToast(viewShowLabel_ ? "Views: Show label enabled." : "Views: Show label hidden.");
            return;
        }
        if (lx >= 16 && lx <= 150 && ly >= 98 && ly <= 116) {
            viewShowDate_ = !viewShowDate_;
            for (auto& win : windows_) {
                if (win.kind == DeskWinKind::FinderHD || win.kind == DeskWinKind::FinderVolume || win.kind == DeskWinKind::FinderTrash) {
                    setWindowScrollX(win, win.scrollX);
                }
            }
            showToast(viewShowDate_ ? "Views: Show date column enabled." : "Views: Show date column hidden.");
            return;
        }
        if (lx >= 168 && lx <= 354 && ly >= 44 && ly <= 62) {
            viewCalcFolderSizes_ = !viewCalcFolderSizes_;
            showToast(viewCalcFolderSizes_ ? "Views: Calculate folder sizes enabled." : "Views: Calculate folder sizes disabled.");
            return;
        }
        if (lx >= 16 && lx <= 165 && ly >= 146 && ly <= 165) {
            viewSnapToGrid_ = !viewSnapToGrid_;
            showToast(viewSnapToGrid_ ? "Views: Always snap to grid enabled." : "Views: Free icon placement enabled.");
            return;
        }
        if (lx >= 168 && lx <= 370 && ly >= 146 && ly <= 165) {
            confirmEmptyTrash_ = !confirmEmptyTrash_;
            showToast(confirmEmptyTrash_ ? "Views: Warn before emptying Trash enabled." : "Views: Empty Trash warning disabled.");
            return;
        }
        if (lx >= 16 && lx <= 280 && ly >= 170 && ly <= 187) {
            viewSmallIcons_ = false;
            showToast("Views: Large Icons (32x32) selected.");
            return;
        }
        if (lx >= 16 && lx <= 280 && ly >= 188 && ly <= 206) {
            viewSmallIcons_ = true;
            showToast("Views: Small Icons (16x16) selected.");
            return;
        }
        if (lx >= 344 && lx <= 436 && ly >= 232 && ly <= 252) {
            openLabelsPanel();
            return;
        }
    } else {
        // Tab 4: Date & Time Control Panel
        if (lx >= 16 && lx <= 290 && ly >= 100 && ly <= 119) {
            dt24Hour_ = !dt24Hour_;
            showToast(dt24Hour_ ? "Clock set to 24-hour format." : "Clock set to 12-hour AM/PM format.");
            return;
        }
        if (lx >= 16 && lx <= 220 && ly >= 120 && ly <= 139) {
            dtShowSeconds_ = !dtShowSeconds_;
            showToast(dtShowSeconds_ ? "Menu Bar Clock: showing seconds." : "Menu Bar Clock: seconds hidden.");
            return;
        }
        if (lx >= 16 && lx <= 220 && ly >= 140 && ly <= 159) {
            dtShowDayOfWeek_ = !dtShowDayOfWeek_;
            showToast(dtShowDayOfWeek_ ? "Menu Bar Clock: showing day of week." : "Menu Bar Clock: day of week hidden.");
            return;
        }
        if (lx >= 16 && lx <= 240 && ly >= 160 && ly <= 179) {
            dtFlashSeparators_ = !dtFlashSeparators_;
            showToast(dtFlashSeparators_ ? "Menu Bar Clock: flashing separators enabled." : "Menu Bar Clock: steady separators.");
            return;
        }
        if (lx >= 18 && lx <= 224 && ly >= 190 && ly <= 212) {
            menuBarShowDate_ = !menuBarShowDate_;
            showToast(menuBarShowDate_ ? "Menu Bar Clock: showing Date." : "Menu Bar Clock: showing Time.");
            return;
        }
    }
}

void MacDesktop::handleKeyCapsClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    // Font buttons
    const int16_t fIds[3] = {FONT_CHICAGO, FONT_GENEVA, FONT_MONACO};
    if (ly >= 6 && ly <= 26) {
        for (int i = 0; i < 3; ++i) {
            int x0 = width - 126 + i * 40;
            if (lx >= x0 && lx <= x0 + 36) { keyCapsFont_ = fIds[i]; return; }
        }
        return;
    }

    // 4 alphanumeric rows
    static const int kRowLen[4] = {13, 13, 11, 10};
    static const int kRowStartX[4] = {8, 18, 28, 42};
    const int keyW = 24, keyH = 22, gap = 2;

    for (int r = 0; r < 4; ++r) {
        int y = 34 + r * (keyH + 3);
        if (ly < y || ly > y + keyH) continue;
        int len = kRowLen[r];
        for (int c = 0; c < len; ++c) {
            int x = kRowStartX[r] + c * (keyW + gap);
            if (lx >= x && lx <= x + keyW) {
                char ch = static_cast<char>(keyCapsCharAt(r, c));
                keyCapsText_.push_back(ch);
                keyCapsHighlightChar_ = ch;
                keyCapsHighlightTimer_ = 14;
                return;
            }
        }
    }

    // Bottom row (Shift / Option / Space / Del / Clr)
    if (ly >= 136 && ly <= 160) {
        if (lx >= 8 && lx <= 58) {
            keyCapsShift_ = !keyCapsShift_;
        } else if (lx >= 61 && lx <= 107) {
            keyCapsOption_ = !keyCapsOption_;
        } else if (lx >= 110 && lx <= 260) {
            keyCapsText_.push_back(' ');
            keyCapsHighlightChar_ = ' ';
            keyCapsHighlightTimer_ = 14;
        } else if (lx >= 264 && lx <= 308) {
            if (!keyCapsText_.empty()) keyCapsText_.pop_back();
        } else if (lx >= 312 && lx <= 352) {
            keyCapsText_.clear();
        }
    }
}

void MacDesktop::handleAlarmClockClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    // Expand/collapse lever at top-right (width - 24 .. width - 4, y = 4..26)
    if (lx >= width - 24 && lx <= width - 4 && ly >= 4 && ly <= 26) {
        alarmExpanded_ = !alarmExpanded_;
        if (auto* mw = findWindowById(w.id)) {
            mw->rect.bottom = static_cast<int16_t>(mw->rect.top + (alarmExpanded_ ? 88 : 32));
        }
        return;
    }

    if (alarmExpanded_ && ly >= 64 && ly <= 84) {
        if (lx >= 6 && lx <= 34) {
            alarmHour_ = (alarmHour_ + 1) % 24;
            alarmRinging_ = false;
        } else if (lx >= 38 && lx <= 66) {
            alarmMinute_ = (alarmMinute_ + 5) % 60;
            alarmRinging_ = false;
        } else if (lx >= 70 && lx <= 112) {
            alarmEnabled_ = !alarmEnabled_;
            if (!alarmEnabled_) alarmRinging_ = false;
            showToast(alarmEnabled_ ? "Alarm Clock enabled." : "Alarm Clock disabled.");
        } else if (lx >= 116 && lx <= 152) {
            alarmRinging_ = !alarmRinging_;
            if (alarmRinging_) {
                playAlertSound();
                showToast("Alarm Clock ringing!");
            }
        }
    }
}

void MacDesktop::handleScrapbookClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();
    if (scrapbookItems_.empty()) return;

    // Horizontal "<" / ">" pager scrollbar at y = height - 20 .. height - 4, x = 10 .. width - 10
    if (ly >= height - 22 && ly <= height - 2 && lx >= 10 && lx <= width - 10) {
        int n = static_cast<int>(scrapbookItems_.size());
        if (lx < 26) {
            if (scrapbookIndex_ > 0) scrapbookIndex_--;
        } else if (lx >= width - 26) {
            if (scrapbookIndex_ + 1 < n) scrapbookIndex_++;
        } else if (n > 1) {
            int trackW = std::max(1, (width - 26) - 26);
            int rel = std::clamp(lx - 26, 0, trackW - 1);
            scrapbookIndex_ = std::clamp((rel * n) / trackW, 0, n - 1);
        }
    }
}

void MacDesktop::handleAboutClick(const DeskWindow& w, int lx, int ly) {
    int okL = (w.rect.width() - 78) / 2;
    int okT = w.rect.height() - 29;
    if (lx >= okL && lx <= okL + 78 && ly >= okT && ly <= okT + 20) {
        closeWindow(w.id);
    }
}

void MacDesktop::handleGetInfoClick(const DeskWindow& w, int lx, int ly) {
    int height = w.rect.height();
    int lockY = height - 22;
    // Memory Requirements fields for 'APPL' items
    if (getInfoTarget_.isApp && ly >= 206 && ly <= 228) {
        if (lx >= 74 && lx <= 146) {
            getInfoFocusField_ = 0;
            getInfoMemBuf_ = std::to_string(getInfoMinMemK());
            return;
        }
        if (lx >= 208 && lx <= std::min(w.rect.width() - 24, 282)) {
            getInfoFocusField_ = 1;
            getInfoMemBuf_ = std::to_string(getInfoPrefMemK());
            return;
        }
    }
    if (getInfoFocusField_ >= 0) {
        handleGetInfoKey('\r');
    }
    // Locked checkbox at bottom-left (16, height - 22)
    if (lx >= 14 && lx <= 120 && ly >= lockY - 4 && ly <= lockY + 18) {
        if (!getInfoTarget_.metaKey.empty()) {
            bool& lk = itemMeta_[getInfoTarget_.metaKey].locked;
            lk = !lk;
            showToast(lk ? ("Locked '" + getInfoTarget_.name + "'.") : ("Unlocked '" + getInfoTarget_.name + "'."));
        }
        return;
    }
    // Click Label row (y=110..126) to cycle through the 7 classic System 7.5.5 label colors!
    if (lx >= 80 && lx <= w.rect.width() - 16 && ly >= 110 && ly <= 126) {
        if (!getInfoTarget_.metaKey.empty()) {
            uint8_t& lb = itemMeta_[getInfoTarget_.metaKey].label;
            lb = static_cast<uint8_t>((lb + 1) % 8);
            showToast(std::string("Label set to: ") + labelName(lb));
        }
    }
}

void MacDesktop::handleFindFileClick(const DeskWindow& w, int lx, int ly, bool dbl) {
    int width = w.rect.width();
    int height = w.rect.height();

    // Find button (width - 74 .. width - 12, y = 24..44)
    if (lx >= width - 74 && lx <= width - 12 && ly >= 24 && ly <= 44) {
        runFindFileSearch();
        return;
    }

    // Query box click -> place cursor at end
    if (lx >= 12 && lx <= width - 82 && ly >= 24 && ly <= 44) {
        findQueryCursor_ = findQuery_.size();
        return;
    }

    // Bottom buttons: Open (12..86) & Get Info (94..178)
    int btnY = height - 26;
    if (ly >= btnY && ly <= btnY + 20) {
        if (lx >= 12 && lx <= 86) {
            if (findSelectedResult_ >= 0) openFindResult(findSelectedResult_);
            return;
        }
        if (lx >= 94 && lx <= 178) {
            if (findSelectedResult_ >= 0 && findSelectedResult_ < static_cast<int>(findResults_.size())) {
                const auto& fr = findResults_[static_cast<size_t>(findSelectedResult_)];
                if (fr.source == FindFileResult::Source::HDItem && fr.itemIndex >= 0 &&
                    fr.itemIndex < static_cast<int>(hdItems_.size())) {
                    const auto& it = hdItems_[static_cast<size_t>(fr.itemIndex)];
                    getInfoTarget_ = GetInfoTarget{};
                    getInfoTarget_.source = GetInfoTarget::Source::HDItem;
                    getInfoTarget_.itemIndex = fr.itemIndex;
                    getInfoTarget_.metaKey = metaKeyForHDItem(fr.itemIndex);
                    getInfoTarget_.name = it.name;
                    getInfoTarget_.kind = fr.kind;
                    getInfoTarget_.where = "Macintosh HD";
                    getInfoTarget_.fileType = it.fileType;
                    getInfoTarget_.creator = it.creator;
                    getInfoTarget_.dataBytes = it.sizeBytes;
                    getInfoTarget_.iconType = it.iconType;
                    getInfoTarget_.isApp = (it.fileType == fourCC("APPL"));
                    getInfoTarget_.isFolder = it.isFolder;
                    openOrFocusWindow(DeskWinKind::GetInfo, it.name + " Info", defaultRectForKind(DeskWinKind::GetInfo));
                } else if (fr.source == FindFileResult::Source::VolumeFile && fr.volumeIndex >= 0 &&
                           fr.volumeIndex < static_cast<int>(mountedVolumes_.size()) &&
                           fr.itemIndex >= 0 && fr.itemIndex < static_cast<int>(mountedVolumes_[fr.volumeIndex].files.size())) {
                    const auto& mv = mountedVolumes_[fr.volumeIndex];
                    const auto& f = mv.files[static_cast<size_t>(fr.itemIndex)];
                    getInfoTarget_ = GetInfoTarget{};
                    getInfoTarget_.source = GetInfoTarget::Source::VolumeFile;
                    getInfoTarget_.volumeIndex = fr.volumeIndex;
                    getInfoTarget_.itemIndex = fr.itemIndex;
                    getInfoTarget_.metaKey = metaKeyForVolumeFile(fr.volumeIndex, fr.itemIndex);
                    getInfoTarget_.name = f.name;
                    getInfoTarget_.kind = fr.kind;
                    getInfoTarget_.where = mv.name;
                    getInfoTarget_.fileType = f.fileType;
                    getInfoTarget_.creator = f.creator;
                    getInfoTarget_.dataBytes = static_cast<uint32_t>(f.dataFork.size());
                    getInfoTarget_.rsrcBytes = static_cast<uint32_t>(f.resourceFork.size());
                    getInfoTarget_.iconType = f.isFolder ? 5 : ((f.executable || f.fileType == fourCC("APPL")) ? 3 : 2);
                    getInfoTarget_.isApp = (!f.isFolder && (f.executable || f.fileType == fourCC("APPL")));
                    getInfoTarget_.isFolder = f.isFolder;
                    openOrFocusWindow(DeskWinKind::GetInfo, f.name + " Info", defaultRectForKind(DeskWinKind::GetInfo));
                }
            }
            return;
        }
    }

    // Results list box (y = 76 .. height - 32)
    if (lx >= 12 && lx <= width - 12 && ly >= 76 && ly <= height - 32) {
        int idx = (ly - 78 + findScrollY_) / 16;
        if (idx >= 0 && idx < static_cast<int>(findResults_.size())) {
            findSelectedResult_ = idx;
            if (dbl) openFindResult(idx);
        }
    }
}

void MacDesktop::handleEmptyTrashConfirmClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int btnY = w.rect.height() - 28;
    if (ly >= btnY && ly <= btnY + 20) {
        if (lx >= width - 170 && lx <= width - 96) {
            closeWindow(w.id);
            showToast("Empty Trash cancelled.");
        } else if (lx >= width - 86 && lx <= width - 14) {
            confirmEmptyTrash();
        }
    }
}

// =========================================================================
// Mac OS 7.5.5 Finder Metadata, Labels, Sorting, Get Info, Find File & Trash
// =========================================================================

std::string MacDesktop::metaKeyForHDItem(int idx) const {
    if (idx < 0 || idx >= static_cast<int>(hdItems_.size())) return "";
    return "HD:" + hdItems_[static_cast<size_t>(idx)].name;
}

std::string MacDesktop::metaKeyForVolumeFile(int volIdx, int fileIdx) const {
    if (volIdx < 0 || volIdx >= static_cast<int>(mountedVolumes_.size())) return "";
    const auto& mv = mountedVolumes_[static_cast<size_t>(volIdx)];
    if (fileIdx < 0 || fileIdx >= static_cast<int>(mv.files.size())) return "";
    return "VOL:" + mv.name + ":" + mv.files[static_cast<size_t>(fileIdx)].name;
}

std::string MacDesktop::metaKeyForDesktopIcon(int iconIdx) const {
    if (iconIdx < 0 || iconIdx >= static_cast<int>(desktopIcons_.size())) return "";
    return "DESK:" + desktopIcons_[static_cast<size_t>(iconIdx)].label;
}

std::string MacDesktop::metaKeyForTrashItem(int idx) const {
    if (idx < 0 || idx >= static_cast<int>(trashItems_.size())) return "";
    return "TRASH:" + trashItems_[static_cast<size_t>(idx)].name;
}

uint8_t MacDesktop::itemLabel(const std::string& metaKey) const {
    auto it = itemMeta_.find(metaKey);
    return (it != itemMeta_.end()) ? it->second.label : 0;
}

bool MacDesktop::itemLocked(const std::string& metaKey) const {
    auto it = itemMeta_.find(metaKey);
    return (it != itemMeta_.end()) ? it->second.locked : false;
}

std::string MacDesktop::finderItemNameAt(const DeskWindow& w, int itemIdx) const {
    if (w.kind == DeskWinKind::FinderHD) {
        if (itemIdx >= 0 && itemIdx < static_cast<int>(hdItems_.size())) return hdItems_[static_cast<size_t>(itemIdx)].name;
    } else if (w.kind == DeskWinKind::FinderTrash) {
        if (itemIdx >= 0 && itemIdx < static_cast<int>(trashItems_.size())) return trashItems_[static_cast<size_t>(itemIdx)].name;
    } else if (w.kind == DeskWinKind::FinderVolume && w.volumeIndex >= 0 &&
               w.volumeIndex < static_cast<int>(mountedVolumes_.size())) {
        const auto& files = mountedVolumes_[static_cast<size_t>(w.volumeIndex)].files;
        if (itemIdx >= 0 && itemIdx < static_cast<int>(files.size())) return files[static_cast<size_t>(itemIdx)].name;
    }
    return "";
}

std::vector<int> MacDesktop::sortedFinderIndicesForWindow(const DeskWindow& w) const {
    int count = 0;
    if (w.kind == DeskWinKind::FinderHD) count = static_cast<int>(hdItems_.size());
    else if (w.kind == DeskWinKind::FinderTrash) count = static_cast<int>(trashItems_.size());
    else if (w.kind == DeskWinKind::FinderVolume && w.volumeIndex >= 0 &&
             w.volumeIndex < static_cast<int>(mountedVolumes_.size())) {
        count = static_cast<int>(mountedVolumes_[static_cast<size_t>(w.volumeIndex)].files.size());
    }

    std::vector<int> order(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) order[static_cast<size_t>(i)] = i;
    if (!listView_ || count <= 1) return order;

    auto getName = [&](int idx) -> std::string { return toLowerCopy(finderItemNameAt(w, idx)); };
    auto getSize = [&](int idx) -> uint32_t {
        if (w.kind == DeskWinKind::FinderHD) return hdItems_[static_cast<size_t>(idx)].sizeBytes;
        if (w.kind == DeskWinKind::FinderTrash) return trashItems_[static_cast<size_t>(idx)].sizeBytes;
        const auto& f = mountedVolumes_[static_cast<size_t>(w.volumeIndex)].files[static_cast<size_t>(idx)];
        return static_cast<uint32_t>(f.dataFork.size() + f.resourceFork.size());
    };
    auto getKind = [&](int idx) -> std::string {
        if (w.kind == DeskWinKind::FinderHD) {
            const auto& it = hdItems_[static_cast<size_t>(idx)];
            if (it.isFolder) return "folder";
            if (it.iconType == 3) return "68000 application";
            if (it.iconType == 2) return "simpletext document";
            return "application";
        }
        if (w.kind == DeskWinKind::FinderTrash) {
            const auto& it = trashItems_[static_cast<size_t>(idx)];
            return it.isFolder ? "folder" : (it.fileType == fourCC("APPL") ? "application" : "document");
        }
        const auto& f = mountedVolumes_[static_cast<size_t>(w.volumeIndex)].files[static_cast<size_t>(idx)];
        if (f.isFolder) return "folder";
        if (f.executable || f.fileType == fourCC("APPL")) return "application";
        return toLowerCopy(fourCCToString(f.fileType));
    };
    auto getLbl = [&](int idx) -> uint8_t {
        if (w.kind == DeskWinKind::FinderHD) return itemLabel(metaKeyForHDItem(idx));
        if (w.kind == DeskWinKind::FinderTrash) return itemLabel(metaKeyForTrashItem(idx));
        return itemLabel(metaKeyForVolumeFile(w.volumeIndex, idx));
    };

    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
        int cmp = 0;
        switch (finderSortCol_) {
            case FinderSortCol::Name: {
                std::string na = getName(a), nb = getName(b);
                cmp = (na < nb) ? -1 : (na > nb ? 1 : 0);
                break;
            }
            case FinderSortCol::Size: {
                uint32_t sa = getSize(a), sb = getSize(b);
                cmp = (sa < sb) ? -1 : (sa > sb ? 1 : 0);
                break;
            }
            case FinderSortCol::Kind: {
                std::string ka = getKind(a), kb = getKind(b);
                cmp = (ka < kb) ? -1 : (ka > kb ? 1 : 0);
                break;
            }
            case FinderSortCol::Label: {
                uint8_t la = getLbl(a), lb = getLbl(b);
                cmp = (la < lb) ? -1 : (la > lb ? 1 : 0);
                break;
            }
            case FinderSortCol::Date: {
                int da = finderModDays(getName(a)), db = finderModDays(getName(b));
                cmp = (da < db) ? -1 : (da > db ? 1 : 0);
                break;
            }
        }
        if (cmp == 0) {
            std::string na = getName(a), nb = getName(b);
            cmp = (na < nb) ? -1 : (na > nb ? 1 : 0);
        }
        return finderSortAsc_ ? (cmp < 0) : (cmp > 0);
    });
    return order;
}

uint8_t MacDesktop::currentSelectionLabel() const {
    if (const auto* tw = activeWindow()) {
        if (tw->kind == DeskWinKind::GetInfo && !getInfoTarget_.metaKey.empty()) {
            return itemLabel(getInfoTarget_.metaKey);
        }
        if (tw->kind == DeskWinKind::FinderHD && tw->selectedItem >= 0) {
            return itemLabel(metaKeyForHDItem(tw->selectedItem));
        }
        if (tw->kind == DeskWinKind::FinderVolume && tw->selectedItem >= 0) {
            return itemLabel(metaKeyForVolumeFile(tw->volumeIndex, tw->selectedItem));
        }
        if (tw->kind == DeskWinKind::FinderTrash && tw->selectedItem >= 0) {
            return itemLabel(metaKeyForTrashItem(tw->selectedItem));
        }
    }
    for (size_t i = 0; i < desktopIcons_.size(); ++i) {
        if (desktopIcons_[i].selected) return itemLabel(metaKeyForDesktopIcon(static_cast<int>(i)));
    }
    return 0;
}

void MacDesktop::applyLabelToSelection(uint8_t labelIdx) {
    if (labelIdx >= 8) return;
    bool applied = false;
    if (auto* tw = topWindow()) {
        if (tw->kind == DeskWinKind::GetInfo && !getInfoTarget_.metaKey.empty()) {
            itemMeta_[getInfoTarget_.metaKey].label = labelIdx;
            applied = true;
        } else if (tw->kind == DeskWinKind::FinderHD) {
            auto sel = selectedFinderItems(*tw);
            for (int idx : sel) {
                if (idx >= 0 && idx < static_cast<int>(hdItems_.size())) {
                    itemMeta_[metaKeyForHDItem(idx)].label = labelIdx;
                    applied = true;
                }
            }
        } else if (tw->kind == DeskWinKind::FinderVolume && tw->volumeIndex >= 0 &&
                   tw->volumeIndex < static_cast<int>(mountedVolumes_.size())) {
            const auto& files = mountedVolumes_[static_cast<size_t>(tw->volumeIndex)].files;
            auto sel = selectedFinderItems(*tw);
            for (int idx : sel) {
                if (idx >= 0 && idx < static_cast<int>(files.size())) {
                    itemMeta_[metaKeyForVolumeFile(tw->volumeIndex, idx)].label = labelIdx;
                    applied = true;
                }
            }
        } else if (tw->kind == DeskWinKind::FinderTrash) {
            auto sel = selectedFinderItems(*tw);
            for (int idx : sel) {
                if (idx >= 0 && idx < static_cast<int>(trashItems_.size())) {
                    itemMeta_[metaKeyForTrashItem(idx)].label = labelIdx;
                    applied = true;
                }
            }
        }
    }
    if (!applied) {
        for (size_t i = 0; i < desktopIcons_.size(); ++i) {
            if (desktopIcons_[i].selected) {
                itemMeta_[metaKeyForDesktopIcon(static_cast<int>(i))].label = labelIdx;
                applied = true;
                break;
            }
        }
    }
    showToast(std::string("Label set to: ") + labelName(labelIdx));
}

bool MacDesktop::openGetInfoForSelection() {
    GetInfoTarget t{};
    bool found = false;

    if (const auto* tw = activeWindow()) {
        if (tw->kind == DeskWinKind::FinderHD && tw->selectedItem >= 0 &&
            tw->selectedItem < static_cast<int>(hdItems_.size())) {
            const auto& it = hdItems_[static_cast<size_t>(tw->selectedItem)];
            t.source = GetInfoTarget::Source::HDItem;
            t.itemIndex = tw->selectedItem;
            t.metaKey = metaKeyForHDItem(tw->selectedItem);
            t.name = it.name;
            t.kind = it.isAlias ? ("alias (" + it.aliasTargetName + ")")
                   : it.isFolder ? "Folder"
                   : (it.actionId.rfind("ppc:", 0) == 0) ? "PowerPC Application"
                   : (it.iconType == 3) ? "68000 Application"
                   : (it.iconType == 2) ? "SimpleText document" : "Application program";
            t.where = "Macintosh HD";
            t.fileType = it.fileType;
            t.creator = it.creator;
            t.dataBytes = it.sizeBytes;
            t.rsrcBytes = (it.fileType == fourCC("APPL")) ? 16384u : 0u;
            t.iconType = it.isFolder ? 5 : it.iconType;
            t.isApp = (it.fileType == fourCC("APPL"));
            t.isFolder = it.isFolder;
            found = true;
        } else if (tw->kind == DeskWinKind::FinderVolume && tw->volumeIndex >= 0 &&
                   tw->volumeIndex < static_cast<int>(mountedVolumes_.size()) &&
                   tw->selectedItem >= 0 && tw->selectedItem < static_cast<int>(mountedVolumes_[tw->volumeIndex].files.size())) {
            const auto& mv = mountedVolumes_[static_cast<size_t>(tw->volumeIndex)];
            const auto& f = mv.files[static_cast<size_t>(tw->selectedItem)];
            bool isApp = !f.isFolder && (f.executable || f.fileType == fourCC("APPL"));
            t.source = GetInfoTarget::Source::VolumeFile;
            t.volumeIndex = tw->volumeIndex;
            t.itemIndex = tw->selectedItem;
            t.metaKey = metaKeyForVolumeFile(tw->volumeIndex, tw->selectedItem);
            t.name = f.name;
            bool fAlias = isVolumeFileAlias(tw->volumeIndex, tw->selectedItem);
            t.kind = fAlias ? "alias" : (f.isFolder ? "Folder" : (isApp ? "Application program" : "Document"));
            t.where = mv.name;
            t.fileType = f.fileType;
            t.creator = f.creator;
            t.dataBytes = static_cast<uint32_t>(f.dataFork.size());
            t.rsrcBytes = static_cast<uint32_t>(f.resourceFork.size());
            t.iconType = f.isFolder ? 5 : (isApp ? 3 : 2);
            t.isApp = isApp;
            t.isFolder = f.isFolder;
            found = true;
        } else if (tw->kind == DeskWinKind::FinderTrash && tw->selectedItem >= 0 &&
                   tw->selectedItem < static_cast<int>(trashItems_.size())) {
            const auto& it = trashItems_[static_cast<size_t>(tw->selectedItem)];
            t.source = GetInfoTarget::Source::TrashItem;
            t.itemIndex = tw->selectedItem;
            t.metaKey = metaKeyForTrashItem(tw->selectedItem);
            t.name = it.name;
            t.kind = it.isFolder ? "Folder" : (it.fileType == fourCC("APPL") ? "Application program" : "Document");
            t.where = "Trash (from " + it.origWhere + ")";
            t.fileType = it.fileType;
            t.creator = it.creator;
            t.dataBytes = it.sizeBytes;
            t.iconType = it.isFolder ? 5 : it.iconType;
            t.isApp = (it.fileType == fourCC("APPL"));
            t.isFolder = it.isFolder;
            found = true;
        }
    }

    if (!found) {
        for (size_t i = 0; i < desktopIcons_.size(); ++i) {
            if (desktopIcons_[i].selected) {
                const auto& ic = desktopIcons_[i];
                t.source = GetInfoTarget::Source::DesktopIcon;
                t.itemIndex = static_cast<int>(i);
                t.volumeIndex = ic.volumeIndex;
                t.metaKey = metaKeyForDesktopIcon(static_cast<int>(i));
                t.name = ic.label;
                t.where = "Desktop";
                t.isDesktopIcon = true;
                t.desktopIconKind = ic.iconKind;
                if (ic.iconKind == 0) {
                    t.kind = "Startup Disk (HFS)";
                    t.fileType = fourCC("DISK");
                    t.creator = fourCC("MACS");
                    t.dataBytes = 8 * 1024 * 1024;
                } else if (ic.iconKind == 1) {
                    t.kind = "Trash";
                    t.fileType = fourCC("TRSH");
                    t.creator = fourCC("MACS");
                    uint32_t tbSum = 0;
                    for (const auto& ti : trashItems_) tbSum += ti.sizeBytes;
                    t.dataBytes = tbSum;
                } else if (ic.iconKind == 3) {
                    t.kind = "clipping";
                    t.fileType = fourCC("clpt");
                    t.creator = fourCC("MACS");
                    t.iconType = 2;
                    if (const auto* cl = findDesktopClipping(ic.clippingId)) {
                        t.dataBytes = static_cast<uint32_t>(cl->text.size());
                    }
                } else if (ic.volumeIndex >= 0 && ic.volumeIndex < static_cast<int>(mountedVolumes_.size())) {
                    const auto& mv = mountedVolumes_[static_cast<size_t>(ic.volumeIndex)];
                    t.kind = "Volume (" + mv.format + ")";
                    t.fileType = fourCC("DISK");
                    t.creator = fourCC("MACS");
                    t.dataBytes = mv.totalBytes;
                }
                found = true;
                break;
            }
        }
    }

    if (!found) {
        // Fallback to Macintosh HD itself
        t.source = GetInfoTarget::Source::DesktopIcon;
        t.itemIndex = 0;
        t.metaKey = "DESK:Macintosh HD";
        t.name = "Macintosh HD";
        t.kind = "Startup Disk (HFS)";
        t.where = "Desktop";
        t.fileType = fourCC("DISK");
        t.creator = fourCC("MACS");
        t.dataBytes = 8 * 1024 * 1024;
        t.isDesktopIcon = true;
        t.desktopIconKind = 0;
    }

    getInfoTarget_ = t;
    openOrFocusWindow(DeskWinKind::GetInfo, t.name + " Info", defaultRectForKind(DeskWinKind::GetInfo));
    return true;
}

void MacDesktop::openFindFile() {
    findQueryCursor_ = findQuery_.size();
    openOrFocusWindow(DeskWinKind::FindFile, "Find File", defaultRectForKind(DeskWinKind::FindFile));
}

void MacDesktop::runFindFileSearch() {
    findResults_.clear();
    findSelectedResult_ = -1;
    findScrollY_ = 0;
    findExecuted_ = true;

    std::string needle = toLowerCopy(findQuery_);

    for (size_t i = 0; i < hdItems_.size(); ++i) {
        const auto& it = hdItems_[i];
        if (needle.empty() || toLowerCopy(it.name).find(needle) != std::string::npos) {
            FindFileResult fr;
            fr.source = FindFileResult::Source::HDItem;
            fr.itemIndex = static_cast<int>(i);
            fr.name = it.name;
            fr.where = "Macintosh HD";
            fr.kind = it.isFolder ? "Folder" : (it.fileType == fourCC("APPL") ? "Application" : "Document");
            fr.iconType = it.isFolder ? 5 : it.iconType;
            findResults_.push_back(std::move(fr));
        }
    }

    for (size_t vi = 0; vi < mountedVolumes_.size(); ++vi) {
        const auto& mv = mountedVolumes_[vi];
        if (needle.empty() || toLowerCopy(mv.name).find(needle) != std::string::npos) {
            FindFileResult vr;
            vr.source = FindFileResult::Source::DesktopVolume;
            vr.volumeIndex = static_cast<int>(vi);
            vr.name = mv.name;
            vr.where = "Desktop";
            vr.kind = "Volume";
            findResults_.push_back(std::move(vr));
        }
        for (size_t fi = 0; fi < mv.files.size(); ++fi) {
            const auto& f = mv.files[fi];
            if (needle.empty() || toLowerCopy(f.name).find(needle) != std::string::npos) {
                FindFileResult fr;
                fr.source = FindFileResult::Source::VolumeFile;
                fr.volumeIndex = static_cast<int>(vi);
                fr.itemIndex = static_cast<int>(fi);
                fr.name = f.name;
                fr.where = mv.name;
                fr.kind = f.isFolder ? "Folder"
                        : ((f.executable || f.fileType == fourCC("APPL")) ? "Application" : "Document");
                fr.iconType = f.isFolder ? 5 : 2;
                findResults_.push_back(std::move(fr));
            }
        }
    }

    if (!findResults_.empty()) findSelectedResult_ = 0;
}

void MacDesktop::openFindResult(int resIdx) {
    if (resIdx < 0 || resIdx >= static_cast<int>(findResults_.size())) return;
    const auto fr = findResults_[static_cast<size_t>(resIdx)];
    if (fr.source == FindFileResult::Source::HDItem && fr.itemIndex >= 0 &&
        fr.itemIndex < static_cast<int>(hdItems_.size())) {
        if (hdItems_[static_cast<size_t>(fr.itemIndex)].isFolder) {
            showToast("Folder '" + fr.name + "' is empty.");
        } else {
            launchHDItem(hdItems_[static_cast<size_t>(fr.itemIndex)]);
        }
    } else if (fr.source == FindFileResult::Source::VolumeFile && fr.volumeIndex >= 0 &&
               fr.volumeIndex < static_cast<int>(mountedVolumes_.size()) &&
               fr.itemIndex >= 0 && fr.itemIndex < static_cast<int>(mountedVolumes_[fr.volumeIndex].files.size())) {
        launchVolumeFile(mountedVolumes_[fr.volumeIndex].files[static_cast<size_t>(fr.itemIndex)],
                         &mountedVolumes_[fr.volumeIndex]);
    } else if (fr.source == FindFileResult::Source::DesktopVolume && fr.volumeIndex >= 0 &&
               fr.volumeIndex < static_cast<int>(mountedVolumes_.size())) {
        openOrFocusWindow(DeskWinKind::FinderVolume, mountedVolumes_[fr.volumeIndex].name,
                          defaultRectForKind(DeskWinKind::FinderVolume), fr.volumeIndex);
    }
}

void MacDesktop::createNewFolderInActiveFinder() {
    DeskWindow* tw = topWindow();
    if (tw && tw->kind == DeskWinKind::FinderFolder && !tw->shaded) {
        if (auto* items = folderItems(tw->volumeIndex)) {
            std::string fname = "untitled folder";
            auto taken = [&](const std::string& nm) {
                for (const auto& it : *items) if (it.name == nm) return true;
                return false;
            };
            for (int n = 2; taken(fname) && n < 999; ++n) fname = "untitled folder " + std::to_string(n);
            HDItem folder;
            folder.name = fname;
            folder.iconType = 5;
            folder.actionId = "folder:" + fname;
            folder.fileType = fourCC("fold");
            folder.creator = fourCC("MACS");
            folder.isFolder = true;
            folder.userCreated = true;
            folder.folderId = nextFolderId_++;
            folderContents_[folder.folderId];
            items->push_back(std::move(folder));
            tw->selectedItem = static_cast<int>(items->size()) - 1;
            showToast("Created '" + fname + "'.");
        }
        return;
    }
    if (!tw || (tw->kind != DeskWinKind::FinderHD && tw->kind != DeskWinKind::FinderVolume)) {
        tw = openOrFocusWindow(DeskWinKind::FinderHD, "Macintosh HD", defaultRectForKind(DeskWinKind::FinderHD));
    }
    if (!tw) return;

    auto makeUniqueName = [&](auto hasNameFn) -> std::string {
        std::string cand = "untitled folder";
        if (!hasNameFn(cand)) return cand;
        for (int n = 2; n < 999; ++n) {
            cand = "untitled folder " + std::to_string(n);
            if (!hasNameFn(cand)) return cand;
        }
        return "untitled folder";
    };

    if (tw->kind == DeskWinKind::FinderHD) {
        std::string fname = makeUniqueName([&](const std::string& nm) {
            for (const auto& it : hdItems_) if (it.name == nm) return true;
            return false;
        });
        HDItem folder;
        folder.name = fname;
        folder.iconType = 5;
        folder.actionId = "folder:" + fname;
        folder.fileType = fourCC("fold");
        folder.creator = fourCC("MACS");
        folder.sizeBytes = 0;
        folder.isFolder = true;
        folder.userCreated = true;
        folder.folderId = nextFolderId_++;
        folderContents_[folder.folderId];
        hdItems_.push_back(std::move(folder));
        tw->selectedAll = false;
        tw->selectedItems.clear();
        tw->selectedItem = static_cast<int>(hdItems_.size()) - 1;
        tw->selectedItems.insert(tw->selectedItem);
        showToast("Created '" + fname + "' in Macintosh HD.");
    } else if (tw->kind == DeskWinKind::FinderVolume && tw->volumeIndex >= 0 &&
               tw->volumeIndex < static_cast<int>(mountedVolumes_.size())) {
        auto& mv = mountedVolumes_[static_cast<size_t>(tw->volumeIndex)];
        std::string fname = makeUniqueName([&](const std::string& nm) {
            for (const auto& f : mv.files) if (f.name == nm) return true;
            return false;
        });
        MacFileRecord rec;
        rec.name = fname;
        rec.fileType = fourCC("fold");
        rec.creator = fourCC("MACS");
        rec.isFolder = true;
        mv.files.push_back(std::move(rec));
        tw->selectedAll = false;
        tw->selectedItems.clear();
        tw->selectedItem = static_cast<int>(mv.files.size()) - 1;
        tw->selectedItems.insert(tw->selectedItem);
        showToast("Created '" + fname + "' in " + mv.name + ".");
    }
}

void MacDesktop::requestEmptyTrash() {
    if (trashItems_.empty()) {
        showToast("The Trash is empty.");
        if (onBeep) onBeep();
        return;
    }
    if (!confirmEmptyTrash_) {
        confirmEmptyTrash();
        return;
    }
    openOrFocusWindow(DeskWinKind::EmptyTrashConfirm, "Empty Trash", defaultRectForKind(DeskWinKind::EmptyTrashConfirm));
}

void MacDesktop::confirmEmptyTrash() {
    size_t count = trashItems_.size();
    trashItems_.clear();
    for (auto& w : windows_) {
        if (w.kind == DeskWinKind::FinderTrash) {
            w.selectedItem = -1;
            w.selectedItems.clear();
            w.selectedAll = false;
            w.scrollY = 0;
        }
    }
    for (int i = static_cast<int>(windows_.size()) - 1; i >= 0; --i) {
        if (windows_[static_cast<size_t>(i)].kind == DeskWinKind::EmptyTrashConfirm) {
            closeWindow(windows_[static_cast<size_t>(i)].id);
        }
    }
    showToast("Emptied Trash (" + std::to_string(count) + " item" + (count == 1 ? "" : "s") + " removed).");
}

bool MacDesktop::isPointOverTrash(int x, int y) const {
    for (const auto& ic : desktopIcons_) {
        if (ic.iconKind == 1) {
            MacRect ir = {static_cast<int16_t>(ic.y - 4), static_cast<int16_t>(ic.x - 12),
                          static_cast<int16_t>(ic.y + 48), static_cast<int16_t>(ic.x + 44)};
            if (ir.contains(x, y)) return true;
        }
    }
    for (const auto& w : windows_) {
        if (w.visible && !w.shaded && w.kind == DeskWinKind::FinderTrash && w.rect.contains(x, y)) {
            return true;
        }
    }
    return false;
}

bool MacDesktop::moveFinderItemToTrash(DeskWindow& w, int itemIdx) {
    if (w.kind == DeskWinKind::FinderHD && itemIdx >= 0 && itemIdx < static_cast<int>(hdItems_.size())) {
        std::string mkey = metaKeyForHDItem(itemIdx);
        if (itemLocked(mkey)) {
            showToast("Cannot move locked item '" + hdItems_[static_cast<size_t>(itemIdx)].name + "' to the Trash.");
            if (onBeep) onBeep();
            return false;
        }
        const auto& it = hdItems_[static_cast<size_t>(itemIdx)];
        TrashedItem ti;
        ti.name = it.name;
        ti.iconType = it.iconType;
        ti.actionId = it.actionId;
        ti.fileType = it.fileType;
        ti.creator = it.creator;
        ti.sizeBytes = it.sizeBytes;
        ti.isFolder = it.isFolder;
        ti.origWhere = "Macintosh HD";
        ti.origVolIdx = -1;
        trashItems_.push_back(std::move(ti));
        std::string movedName = it.name;
        hdItems_.erase(hdItems_.begin() + itemIdx);
        w.selectedItem = -1;
        w.selectedItems.clear();
        w.selectedAll = false;
        showToast("Moved '" + movedName + "' to the Trash.");
        return true;
    }
    if (w.kind == DeskWinKind::FinderVolume && w.volumeIndex >= 0 &&
        w.volumeIndex < static_cast<int>(mountedVolumes_.size())) {
        auto& mv = mountedVolumes_[static_cast<size_t>(w.volumeIndex)];
        if (itemIdx < 0 || itemIdx >= static_cast<int>(mv.files.size())) return false;
        std::string mkey = metaKeyForVolumeFile(w.volumeIndex, itemIdx);
        if (itemLocked(mkey)) {
            showToast("Cannot move locked item '" + mv.files[static_cast<size_t>(itemIdx)].name + "' to the Trash.");
            if (onBeep) onBeep();
            return false;
        }
        const auto& f = mv.files[static_cast<size_t>(itemIdx)];
        TrashedItem ti;
        ti.name = f.name;
        ti.iconType = f.isFolder ? 5 : ((f.executable || f.fileType == fourCC("APPL")) ? 3 : 2);
        ti.fileType = f.fileType;
        ti.creator = f.creator;
        ti.sizeBytes = static_cast<uint32_t>(f.dataFork.size() + f.resourceFork.size());
        ti.isFolder = f.isFolder;
        ti.origWhere = mv.name;
        ti.origVolIdx = w.volumeIndex;
        ti.fileRecord = f;
        trashItems_.push_back(std::move(ti));
        std::string movedName = f.name;
        mv.files.erase(mv.files.begin() + itemIdx);
        w.selectedItem = -1;
        w.selectedItems.clear();
        w.selectedAll = false;
        showToast("Moved '" + movedName + "' to the Trash.");
        return true;
    }
    return false;
}

void MacDesktop::openSelectedInFinderOrDesktop() {
    if (auto* tw = topWindow()) {
        if (tw->kind == DeskWinKind::FinderHD && tw->selectedItem >= 0 &&
            tw->selectedItem < static_cast<int>(hdItems_.size())) {
            const auto& it = hdItems_[static_cast<size_t>(tw->selectedItem)];
            if (it.isFolder && it.actionId.empty()) showToast("Folder '" + it.name + "' is empty.");
            else launchHDItem(it);
            return;
        }
        if (tw->kind == DeskWinKind::FinderVolume && tw->volumeIndex >= 0 &&
            tw->volumeIndex < static_cast<int>(mountedVolumes_.size()) &&
            tw->selectedItem >= 0 && tw->selectedItem < static_cast<int>(mountedVolumes_[tw->volumeIndex].files.size())) {
            launchVolumeFile(mountedVolumes_[tw->volumeIndex].files[static_cast<size_t>(tw->selectedItem)],
                             &mountedVolumes_[tw->volumeIndex]);
            return;
        }
    }
    for (const auto& ic : desktopIcons_) {
        if (!ic.selected) continue;
        if (ic.iconKind == 0) {
            openOrFocusWindow(DeskWinKind::FinderHD, "Macintosh HD", defaultRectForKind(DeskWinKind::FinderHD));
        } else if (ic.iconKind == 1) {
            openOrFocusWindow(DeskWinKind::FinderTrash, "Trash", defaultRectForKind(DeskWinKind::FinderTrash));
        } else if (ic.iconKind == 2 && ic.volumeIndex >= 0 &&
                   ic.volumeIndex < static_cast<int>(mountedVolumes_.size())) {
            openOrFocusWindow(DeskWinKind::FinderVolume, ic.label,
                              defaultRectForKind(DeskWinKind::FinderVolume), ic.volumeIndex);
        } else if (ic.iconKind == 3 && ic.clippingId > 0) {
            if (const auto* cl = findDesktopClipping(ic.clippingId)) {
                DeskWindow nw;
                nw.id = nextWinId_++;
                nw.kind = DeskWinKind::TextClipping;
                nw.title = cl->name;
                nw.rect = defaultRectForKind(DeskWinKind::TextClipping);
                nw.savedRect = nw.rect;
                nw.visible = true;
                nw.hasClose = true;
                nw.clippingId = cl->id;
                windows_.push_back(nw);
            }
        }
        return;
    }
}

void MacDesktop::setFinderWindowsVisible(bool visible) {
    finderHidden_ = !visible;
    for (auto& w : windows_) {
        if (w.kind == DeskWinKind::FinderHD || w.kind == DeskWinKind::FinderVolume ||
            w.kind == DeskWinKind::FinderTrash) {
            w.visible = visible;
        }
    }
    showToast(visible ? "Showing Finder windows." : "Finder hidden.");
}

void MacDesktop::hideOtherWindows(int keepId) {
    for (auto& w : windows_) {
        if (w.id != keepId) w.visible = false;
    }
    // Check if all Finder windows are now hidden
    bool anyFinderVis = false;
    for (const auto& w : windows_) {
        if ((w.kind == DeskWinKind::FinderHD || w.kind == DeskWinKind::FinderVolume ||
             w.kind == DeskWinKind::FinderTrash) && w.visible) {
            anyFinderVis = true;
            break;
        }
    }
    finderHidden_ = !anyFinderVis;
    showToast("Hidden other windows.");
}

void MacDesktop::showAllWindows() {
    finderHidden_ = false;
    for (auto& w : windows_) {
        w.visible = true;
    }
    showToast("Showing all open windows.");
}

// =========================================================================
// Mac OS 7.5.5 Grow Box, Interactive Scrollbar & Text Cursor Navigation Helpers
// =========================================================================

bool MacDesktop::windowHasGrowBox(const DeskWindow& w) const {
    return (w.kind == DeskWinKind::FinderHD || w.kind == DeskWinKind::FinderVolume ||
            w.kind == DeskWinKind::FinderTrash ||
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
            w.kind == DeskWinKind::FinderTrash ||
            w.kind == DeskWinKind::TeachText || w.kind == DeskWinKind::WebBrowser ||
            w.kind == DeskWinKind::Stickies || w.kind == DeskWinKind::ExtensionsManager ||
            w.kind == DeskWinKind::TextClipping);
}

MacRect MacDesktop::windowVScrollRect(const DeskWindow& w) const {
    if (w.kind == DeskWinKind::Stickies) {
        return {w.rect.top, static_cast<int16_t>(w.rect.right - 14),
                w.rect.bottom, w.rect.right};
    }
    if (w.kind == DeskWinKind::ExtensionsManager || w.kind == DeskWinKind::TextClipping) {
        return {w.rect.top, static_cast<int16_t>(w.rect.right - 16),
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
    if ((w.kind == DeskWinKind::FinderHD || w.kind == DeskWinKind::FinderVolume ||
         w.kind == DeskWinKind::FinderTrash) && listView_) {
        pageSize = std::max(24, w.rect.width() - 18);
        int listContentWidth = viewShowDate_ ? 470 : 370;
        maxScroll = std::max(0, listContentWidth - pageSize);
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
        pageSize = std::max(40, (vh - 16) - (webFindOpen_ ? 85 : 63));
        maxScroll = std::max(0, web.contentHeight() - pageSize);
        scrollPos = std::clamp(web.scrollY(), 0, maxScroll);
    } else if (w.kind == DeskWinKind::TeachText) {
        pageSize = std::max(24, w.rect.height() - 16 - 24);
        int contentH = computeWrappedTextHeight(textDoc_, textFont_, w.rect.width() - 24);
        maxScroll = std::max(0, contentH - pageSize);
        scrollPos = std::clamp(w.scrollY, 0, maxScroll);
    } else if (w.kind == DeskWinKind::Stickies) {
        pageSize = std::max(24, w.rect.height() - 24);
        const auto* sn = stickyNoteForWindow(w);
        int contentH = computeWrappedTextHeight(sn ? sn->text : std::string(), FONT_GENEVA, w.rect.width() - 22);
        maxScroll = std::max(0, contentH - pageSize);
        scrollPos = std::clamp(w.scrollY, 0, maxScroll);
    } else if (w.kind == DeskWinKind::ExtensionsManager) {
        pageSize = std::max(36, w.rect.height() - 92);
        int contentH = static_cast<int>(extensions_.size()) * 18 + 6;
        maxScroll = std::max(0, contentH - pageSize);
        scrollPos = std::clamp(w.scrollY, 0, maxScroll);
    } else if (w.kind == DeskWinKind::TextClipping) {
        pageSize = std::max(24, w.rect.height() - 24);
        const auto* cl = findDesktopClipping(w.clippingId);
        int contentH = computeWrappedTextHeight(cl ? cl->text : std::string(), FONT_GENEVA, w.rect.width() - 24);
        maxScroll = std::max(0, contentH - pageSize);
        scrollPos = std::clamp(w.scrollY, 0, maxScroll);
    } else if (w.kind == DeskWinKind::FinderHD || w.kind == DeskWinKind::FinderVolume ||
               w.kind == DeskWinKind::FinderTrash) {
        int count = listView_
            ? static_cast<int>(finderListRows(w).size())
            : ((w.kind == DeskWinKind::FinderHD)
                ? static_cast<int>(hdItems_.size())
                : (w.kind == DeskWinKind::FinderTrash)
                    ? static_cast<int>(trashItems_.size())
                    : (w.volumeIndex >= 0 && w.volumeIndex < static_cast<int>(mountedVolumes_.size())
                       ? static_cast<int>(mountedVolumes_[w.volumeIndex].files.size()) : 0));
        pageSize = std::max(24, w.rect.height() - 16 - (listView_ ? 37 : 20));
        int contentH = 0;
        if (listView_) {
            contentH = count * 16 + 12;
        } else if (viewSmallIcons_) {
            int cols = std::max(1, (w.rect.width() - 20) / 146);
            int rows = (count + cols - 1) / cols;
            contentH = rows * 24 + 12;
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

// =========================================================================
// Sprint 4: Scrapbook, Recent Items, Subfolder Disclosure Triangles,
// Duplicate / Make Alias, and Monitors & Sound Alert Volume / Classic Sounds
// =========================================================================

void MacDesktop::seedScrapbookDefaults() {
    scrapbookItems_.clear();
    scrapbookItems_.push_back({
        "Welcome to Mac OS 7.5.5",
        "TEXT",
        "Welcome to the ClassicMac Scrapbook!\n\n"
        "Use Edit -> Copy (Cmd+C) to copy any clipping to the clipboard, "
        "Edit -> Paste (Cmd+V) to store a new clipping, or Cut / Clear to remove a page.\n\n"
        "Use the < and > arrows below to browse clippings.",
        0
    });
    scrapbookItems_.push_back({
        "Mac OS 7.5.5 Desktop Art",
        "PICT",
        "Mac OS 7.5.5 QuickDraw Gallery (Rainbow Apple, Desktop Patterns & Color Primitives)",
        1
    });
    scrapbookItems_.push_back({
        "Chicago & Geneva Specimen",
        "TEXT",
        "Chicago 12pt: Classic Macintosh System Font 0123456789\n\n"
        "Geneva 9pt: Clean proportional bitmap typography for Finder & dialogs.\n\n"
        "Monaco 9pt: Fixed-width clarity for code, hex dumps & terminal logs.",
        0
    });
    scrapbookItems_.push_back({
        "Mac OS 7.5.5 Shortcuts",
        "TEXT",
        "Finder & Desk Accessory Shortcuts:\n"
        "  Cmd+I   Get Info\n"
        "  Cmd+F   Find File\n"
        "  Cmd+N   New Folder\n"
        "  Cmd+D   Duplicate\n"
        "  Cmd+M   Make Alias\n"
        "  Cmd+A   Select All\n"
        "  Cmd+C/X/V  Copy / Cut / Paste\n"
        "  Cmd+W   Close Active Window",
        0
    });
    scrapbookIndex_ = 0;
}

std::string MacDesktop::scrapbookCurrentText() const {
    if (scrapbookItems_.empty()) return "";
    int idx = std::clamp(scrapbookIndex_, 0, static_cast<int>(scrapbookItems_.size()) - 1);
    return scrapbookItems_[static_cast<size_t>(idx)].text;
}

std::string MacDesktop::scrapbookCurrentType() const {
    if (scrapbookItems_.empty()) return "";
    int idx = std::clamp(scrapbookIndex_, 0, static_cast<int>(scrapbookItems_.size()) - 1);
    return scrapbookItems_[static_cast<size_t>(idx)].typeTag;
}

void MacDesktop::recordRecentApp(const RecentEntry& entry) {
    if (entry.name.empty()) return;
    recentApps_.erase(std::remove_if(recentApps_.begin(), recentApps_.end(),
        [&](const RecentEntry& e) {
            return e.name == entry.name && e.actionKind == entry.actionKind && e.actionId == entry.actionId;
        }), recentApps_.end());
    recentApps_.insert(recentApps_.begin(), entry);
    size_t maxApps = static_cast<size_t>(std::clamp(recentAppsMax_, 1, 20));
    if (recentApps_.size() > maxApps) recentApps_.resize(maxApps);
}

void MacDesktop::recordRecentDoc(const RecentEntry& entry) {
    if (entry.name.empty()) return;
    recentDocs_.erase(std::remove_if(recentDocs_.begin(), recentDocs_.end(),
        [&](const RecentEntry& e) {
            return e.name == entry.name && e.actionKind == entry.actionKind && e.actionId == entry.actionId;
        }), recentDocs_.end());
    recentDocs_.insert(recentDocs_.begin(), entry);
    size_t maxDocs = static_cast<size_t>(std::clamp(recentDocsMax_, 1, 20));
    if (recentDocs_.size() > maxDocs) recentDocs_.resize(maxDocs);
}

std::vector<std::string> MacDesktop::recentApplicationNames() const {
    std::vector<std::string> out;
    out.reserve(recentApps_.size());
    for (const auto& e : recentApps_) out.push_back(e.name);
    return out;
}

std::vector<std::string> MacDesktop::recentDocumentNames() const {
    std::vector<std::string> out;
    out.reserve(recentDocs_.size());
    for (const auto& e : recentDocs_) out.push_back(e.name);
    return out;
}

void MacDesktop::executeSubmenuAction(int submenuIdx, int itemIdx) {
    const auto& list = (submenuIdx == 0) ? recentApps_ : recentDocs_;
    if (itemIdx < 0 || itemIdx >= static_cast<int>(list.size())) return;
    RecentEntry chosen = list[static_cast<size_t>(itemIdx)];
    relaunchRecentEntry(chosen);
}

void MacDesktop::relaunchRecentEntry(const RecentEntry& entry) {
    if (entry.actionKind == "builtin_68k") {
        launchBuiltin68kApp(entry.actionId);
        return;
    }
    if (entry.actionKind == "builtin_ppc") {
        launchBuiltinPPCApp(entry.actionId);
        return;
    }
    if (entry.actionKind == "desk_win") {
        DeskWinKind k = static_cast<DeskWinKind>(entry.deskWinKind);
        if (k == DeskWinKind::Calculator) openOrFocusWindow(k, "Calculator", defaultRectForKind(DeskWinKind::Calculator));
        else if (k == DeskWinKind::NotePad) openOrFocusWindow(k, "Note Pad", {84, 150, 266, 356});
        else if (k == DeskWinKind::Puzzle) openOrFocusWindow(k, "Puzzle", {74, 184, 240, 332});
        else if (k == DeskWinKind::Stickies) openOrFocusWindow(k, "Stickies", {96, 270, 244, 466});
        else if (k == DeskWinKind::ControlPanel) openOrFocusWindow(k, "Control Panels", defaultRectForKind(k));
        else if (k == DeskWinKind::KeyCaps) openOrFocusWindow(k, "Key Caps", defaultRectForKind(k));
        else if (k == DeskWinKind::AlarmClock) openOrFocusWindow(k, "Alarm Clock", defaultRectForKind(k));
        else if (k == DeskWinKind::Scrapbook) openOrFocusWindow(k, "Scrapbook", defaultRectForKind(k));
        else if (k == DeskWinKind::Chooser) openOrFocusWindow(k, "Chooser", defaultRectForKind(k));
        else if (k == DeskWinKind::ExtensionsManager) openOrFocusWindow(k, "Extensions Manager", defaultRectForKind(k));
        else if (k == DeskWinKind::SystemFolder) openOrFocusWindow(k, "System Folder", defaultRectForKind(k));
        else if (k == DeskWinKind::AudioCDPlayer) openOrFocusWindow(k, "AppleCD Audio Player", defaultRectForKind(k));
        else if (k == DeskWinKind::JigsawPuzzle) openOrFocusWindow(k, "Jigsaw Puzzle", defaultRectForKind(k));
        else if (k == DeskWinKind::Launcher) openOrFocusWindow(k, "Launcher", defaultRectForKind(k));
        else if (k == DeskWinKind::SimpleSound) openOrFocusWindow(k, "SimpleSound", defaultRectForKind(k));
        else if (k == DeskWinKind::DiskFirstAid) openOrFocusWindow(k, "Disk First Aid", defaultRectForKind(k));
        else if (k == DeskWinKind::MapDA) openOrFocusWindow(k, "Map", defaultRectForKind(k));
        else if (k == DeskWinKind::MacGuide) openMacintoshGuide();
        else if (k == DeskWinKind::ScriptEditor) openScriptEditor();
        else if (k == DeskWinKind::SystemProfiler) openSystemProfiler();
        recordRecentApp(entry);
        return;
    }
    if (entry.actionKind == "hd") {
        for (const auto& it : hdItems_) {
            if (!it.isAlias && it.actionId == entry.actionId) {
                launchHDItem(it);
                return;
            }
        }
        HDItem synthetic;
        synthetic.name = entry.name;
        synthetic.actionId = entry.actionId;
        launchHDItem(synthetic);
        return;
    }
    if (entry.actionKind == "vol_file" && entry.volumeIndex >= 0 &&
        entry.volumeIndex < static_cast<int>(mountedVolumes_.size())) {
        const auto& mv = mountedVolumes_[static_cast<size_t>(entry.volumeIndex)];
        for (const auto& f : mv.files) {
            if (f.name == entry.actionId) {
                launchVolumeFile(f, &mv);
                return;
            }
        }
        if (entry.fileIndex >= 0 && entry.fileIndex < static_cast<int>(mv.files.size())) {
            launchVolumeFile(mv.files[static_cast<size_t>(entry.fileIndex)], &mv);
            return;
        }
    }
    showToast("Could not reopen recent item: " + entry.name);
}

bool MacDesktop::isHDItemAlias(int idx) const {
    if (idx < 0 || idx >= static_cast<int>(hdItems_.size())) return false;
    return hdItems_[static_cast<size_t>(idx)].isAlias;
}

bool MacDesktop::isVolumeFileAlias(int volIdx, int fileIdx) const {
    if (volIdx < 0 || volIdx >= static_cast<int>(mountedVolumes_.size())) return false;
    const auto& mv = mountedVolumes_[static_cast<size_t>(volIdx)];
    if (fileIdx < 0 || fileIdx >= static_cast<int>(mv.files.size())) return false;
    std::string v, f;
    return parseVolumeAliasTarget(mv.files[static_cast<size_t>(fileIdx)], v, f);
}

std::vector<FinderListRow> MacDesktop::finderListRows(const DeskWindow& w) const {
    std::vector<FinderListRow> rows;

    if (w.kind == DeskWinKind::FinderHD) {
        std::vector<int> order = sortedFinderIndicesForWindow(w);
        for (int idx : order) {
            const auto& it = hdItems_[static_cast<size_t>(idx)];
            FinderListRow r;
            r.displayName = it.name;
            r.itemIndex = idx;
            r.depth = 0;
            r.isFolder = it.isFolder;
            if (it.isFolder) {
                r.folderKey = "HD:" + it.name;
                r.expanded = expandedFolders_.count(r.folderKey) > 0;
            }
            r.isAlias = it.isAlias;
            r.sizeBytes = it.sizeBytes;
            r.kindLabel = it.isAlias ? "alias"
                        : it.isFolder ? "Folder"
                        : (it.actionId.rfind("ppc:", 0) == 0) ? "PowerPC Application"
                        : (it.iconType == 3) ? "68000 Application"
                        : (it.iconType == 2) ? "SimpleText document" : "Application";
            std::string mkey = metaKeyForHDItem(idx);
            r.labelIdx = itemLabel(mkey);
            r.locked = itemLocked(mkey);
            rows.push_back(std::move(r));
        }
        return rows;
    }

    if (w.kind == DeskWinKind::FinderTrash) {
        std::vector<int> order = sortedFinderIndicesForWindow(w);
        for (int idx : order) {
            const auto& it = trashItems_[static_cast<size_t>(idx)];
            FinderListRow r;
            r.displayName = it.name;
            r.itemIndex = idx;
            r.depth = 0;
            r.isFolder = it.isFolder;
            r.sizeBytes = it.sizeBytes;
            r.kindLabel = it.isFolder ? "Folder"
                        : (it.fileType == fourCC("APPL")) ? "Application" : "Document";
            std::string mkey = metaKeyForTrashItem(idx);
            r.labelIdx = itemLabel(mkey);
            r.locked = itemLocked(mkey);
            rows.push_back(std::move(r));
        }
        return rows;
    }

    if (w.kind != DeskWinKind::FinderVolume || w.volumeIndex < 0 ||
        w.volumeIndex >= static_cast<int>(mountedVolumes_.size())) {
        return rows;
    }

    const auto& mv = mountedVolumes_[static_cast<size_t>(w.volumeIndex)];
    struct TreeNode {
        std::string name;
        std::string fullPath;
        int itemIndex = -1;
        bool isFolder = false;
        bool isAlias = false;
        uint32_t sizeBytes = 0;
        std::string kindLabel;
        uint8_t labelIdx = 0;
        bool locked = false;
        std::vector<int> children;
    };
    std::vector<TreeNode> nodes;
    nodes.push_back(TreeNode{}); // index 0 = root

    auto findOrCreateChildFolder = [&](int parentNode, const std::string& seg, const std::string& fullPath) -> int {
        for (int cid : nodes[static_cast<size_t>(parentNode)].children) {
            if (nodes[static_cast<size_t>(cid)].isFolder && nodes[static_cast<size_t>(cid)].name == seg) {
                return cid;
            }
        }
        int nid = static_cast<int>(nodes.size());
        TreeNode tn;
        tn.name = seg;
        tn.fullPath = fullPath;
        tn.isFolder = true;
        tn.kindLabel = "Folder";
        nodes.push_back(std::move(tn));
        nodes[static_cast<size_t>(parentNode)].children.push_back(nid);
        return nid;
    };

    for (size_t fi = 0; fi < mv.files.size(); ++fi) {
        const auto& f = mv.files[fi];
        // Split f.name by '/' into clean path segments
        std::vector<std::string> segs;
        std::string cur;
        for (char c : f.name) {
            if (c == '/' || c == '\\') {
                if (!cur.empty()) { segs.push_back(cur); cur.clear(); }
            } else {
                cur.push_back(c);
            }
        }
        if (!cur.empty()) segs.push_back(cur);
        if (segs.empty()) segs.push_back(f.name);

        int parentNode = 0;
        std::string accPath;
        for (size_t si = 0; si + 1 < segs.size(); ++si) {
            if (!accPath.empty()) accPath.push_back('/');
            accPath += segs[si];
            parentNode = findOrCreateChildFolder(parentNode, segs[si], accPath);
        }

        const std::string& leaf = segs.back();
        if (!accPath.empty()) accPath.push_back('/');
        accPath += leaf;

        std::string mkey = metaKeyForVolumeFile(w.volumeIndex, static_cast<int>(fi));
        bool fAlias = isVolumeFileAlias(w.volumeIndex, static_cast<int>(fi));
        bool isApp = !f.isFolder && !fAlias && (f.executable || (f.fileType == fourCC("APPL")));
        uint32_t sz = static_cast<uint32_t>(f.dataFork.size() + f.resourceFork.size());

        if (f.isFolder) {
            int fid = findOrCreateChildFolder(parentNode, leaf, accPath);
            nodes[static_cast<size_t>(fid)].itemIndex = static_cast<int>(fi);
            nodes[static_cast<size_t>(fid)].labelIdx = itemLabel(mkey);
            nodes[static_cast<size_t>(fid)].locked = itemLocked(mkey);
        } else {
            int nid = static_cast<int>(nodes.size());
            TreeNode tn;
            tn.name = leaf;
            tn.fullPath = accPath;
            tn.itemIndex = static_cast<int>(fi);
            tn.isFolder = false;
            tn.isAlias = fAlias;
            tn.sizeBytes = sz;
            tn.kindLabel = fAlias ? "alias"
                         : isApp ? "Application (+x)"
                         : (f.fileType == fourCC("TEXT") ? "Text Document" : fourCCToString(f.fileType));
            tn.labelIdx = itemLabel(mkey);
            tn.locked = itemLocked(mkey);
            nodes.push_back(std::move(tn));
            nodes[static_cast<size_t>(parentNode)].children.push_back(nid);
        }
    }

    // Recursively sort each folder's children & flatten expanded branches!
    std::function<void(int, int)> emitChildren = [&](int parentIdx, int depth) {
        std::vector<int> kids = nodes[static_cast<size_t>(parentIdx)].children;
        std::stable_sort(kids.begin(), kids.end(), [&](int a, int b) {
            const auto& na = nodes[static_cast<size_t>(a)];
            const auto& nb = nodes[static_cast<size_t>(b)];
            int cmp = 0;
            switch (finderSortCol_) {
                case FinderSortCol::Name: {
                    std::string la = toLowerCopy(na.name), lb = toLowerCopy(nb.name);
                    cmp = (la < lb) ? -1 : (la > lb ? 1 : 0);
                    break;
                }
                case FinderSortCol::Size:
                    cmp = (na.sizeBytes < nb.sizeBytes) ? -1 : (na.sizeBytes > nb.sizeBytes ? 1 : 0);
                    break;
                case FinderSortCol::Kind: {
                    std::string ka = toLowerCopy(na.kindLabel), kb = toLowerCopy(nb.kindLabel);
                    cmp = (ka < kb) ? -1 : (ka > kb ? 1 : 0);
                    break;
                }
                case FinderSortCol::Label:
                    cmp = (na.labelIdx < nb.labelIdx) ? -1 : (na.labelIdx > nb.labelIdx ? 1 : 0);
                    break;
                case FinderSortCol::Date: {
                    int da = finderModDays(na.name), db = finderModDays(nb.name);
                    cmp = (da < db) ? -1 : (da > db ? 1 : 0);
                    break;
                }
            }
            if (cmp == 0) {
                std::string la = toLowerCopy(na.name), lb = toLowerCopy(nb.name);
                cmp = (la < lb) ? -1 : (la > lb ? 1 : 0);
            }
            return finderSortAsc_ ? (cmp < 0) : (cmp > 0);
        });

        for (int cid : kids) {
            const auto& n = nodes[static_cast<size_t>(cid)];
            FinderListRow r;
            r.displayName = n.name;
            r.itemIndex = n.itemIndex;
            r.depth = depth;
            r.isFolder = n.isFolder;
            if (n.isFolder) {
                r.folderKey = "V:" + std::to_string(w.volumeIndex) + ":" + n.fullPath;
                r.expanded = expandedFolders_.count(r.folderKey) > 0;
            }
            r.isAlias = n.isAlias;
            r.sizeBytes = n.sizeBytes;
            r.kindLabel = n.kindLabel;
            r.labelIdx = n.labelIdx;
            r.locked = n.locked;
            rows.push_back(r);
            if (r.isFolder && r.expanded) {
                emitChildren(cid, depth + 1);
            }
        }
    };
    emitChildren(0, 0);
    return rows;
}

bool MacDesktop::duplicateSelectionInActiveFinder() {
    DeskWindow* tw = topWindow();
    if (!tw || tw->shaded) return false;
    auto sel = selectedFinderItems(*tw);
    if (sel.empty()) return false;

    auto makeCopyName = [&](const std::string& orig, auto existsFn) -> std::string {
        std::string cand = orig + " copy";
        if (!existsFn(cand)) return cand;
        for (int n = 2; n < 999; ++n) {
            cand = orig + " copy " + std::to_string(n);
            if (!existsFn(cand)) return cand;
        }
        return orig + " copy";
    };

    if (tw->kind == DeskWinKind::FinderHD) {
        std::vector<int> created;
        std::string lastOrig, lastNew;
        for (int idx : sel) {
            if (idx < 0 || idx >= static_cast<int>(hdItems_.size())) continue;
            HDItem dup = hdItems_[static_cast<size_t>(idx)];
            std::string origName = dup.name;
            dup.name = makeCopyName(origName, [&](const std::string& nm) {
                for (const auto& it : hdItems_) if (it.name == nm) return true;
                return false;
            });
            uint8_t origLbl = itemLabel(metaKeyForHDItem(idx));
            dup.userCreated = true;
            hdItems_.push_back(dup);
            int newIdx = static_cast<int>(hdItems_.size()) - 1;
            if (origLbl != 0) itemMeta_[metaKeyForHDItem(newIdx)].label = origLbl;
            created.push_back(newIdx);
            lastOrig = origName;
            lastNew = dup.name;
        }
        if (created.empty()) return false;
        tw->selectedAll = false;
        tw->selectedItems.clear();
        for (int ni : created) tw->selectedItems.insert(ni);
        tw->selectedItem = created.back();
        if (created.size() == 1) showToast("Duplicated '" + lastOrig + "' -> '" + lastNew + "'.");
        else showToast("Duplicated " + std::to_string(created.size()) + " items.");
        return true;
    }

    if (tw->kind == DeskWinKind::FinderVolume && tw->volumeIndex >= 0 &&
        tw->volumeIndex < static_cast<int>(mountedVolumes_.size())) {
        auto& mv = mountedVolumes_[static_cast<size_t>(tw->volumeIndex)];
        std::vector<std::string> createdNames;
        std::string lastOrig, lastNew;
        // Snapshot copies first so host refresh doesn't invalidate indices mid-loop
        std::vector<MacFileRecord> toDup;
        toDup.reserve(sel.size());
        for (int idx : sel) {
            if (idx >= 0 && idx < static_cast<int>(mv.files.size())) {
                toDup.push_back(mv.files[static_cast<size_t>(idx)]);
            }
        }
        for (auto& dup : toDup) {
            std::string origName = dup.name;
            dup.name = makeCopyName(origName, [&](const std::string& nm) {
                for (const auto& f : mv.files) if (f.name == nm) return true;
                return false;
            });
            dup.hostPath.clear();
            std::string newName = dup.name;
            if (mv.isHostBacked && !dup.isFolder) {
                std::string err;
                if (!HostVolume::saveFile(mv, dup, err)) {
                    showToast(err);
                    continue;
                }
            } else {
                mv.files.push_back(dup);
                mv.totalBytes += static_cast<uint32_t>(dup.dataFork.size() + dup.resourceFork.size());
            }
            createdNames.push_back(newName);
            lastOrig = origName;
            lastNew = newName;
        }
        if (createdNames.empty()) return false;
        tw->selectedAll = false;
        tw->selectedItems.clear();
        int lastIdx = -1;
        for (const auto& cn : createdNames) {
            for (size_t i = 0; i < mv.files.size(); ++i) {
                if (mv.files[i].name == cn) {
                    tw->selectedItems.insert(static_cast<int>(i));
                    lastIdx = static_cast<int>(i);
                    break;
                }
            }
        }
        tw->selectedItem = lastIdx;
        if (createdNames.size() == 1) showToast("Duplicated '" + lastOrig + "' -> '" + lastNew + "'.");
        else showToast("Duplicated " + std::to_string(createdNames.size()) + " items.");
        return true;
    }
    return false;
}

bool MacDesktop::makeAliasForSelectionInActiveFinder() {
    DeskWindow* tw = topWindow();
    if (!tw || tw->shaded || tw->selectedItem < 0) return false;

    auto makeAliasName = [&](const std::string& orig, auto existsFn) -> std::string {
        std::string cand = orig + " alias";
        if (!existsFn(cand)) return cand;
        for (int n = 2; n < 999; ++n) {
            cand = orig + " alias " + std::to_string(n);
            if (!existsFn(cand)) return cand;
        }
        return orig + " alias";
    };

    if (tw->kind == DeskWinKind::FinderHD && tw->selectedItem < static_cast<int>(hdItems_.size())) {
        const auto& orig = hdItems_[static_cast<size_t>(tw->selectedItem)];
        HDItem al;
        al.name = makeAliasName(orig.name, [&](const std::string& nm) {
            for (const auto& it : hdItems_) if (it.name == nm) return true;
            return false;
        });
        al.iconType = orig.isFolder ? 5 : orig.iconType;
        al.actionId = "alias:" + al.name;
        al.fileType = fourCC("alis");
        al.creator = fourCC("MACS");
        al.sizeBytes = 1024;
        al.isFolder = false;
        al.isAlias = true;
        al.userCreated = true;
        al.aliasTargetName = orig.isAlias ? orig.aliasTargetName : orig.name;
        al.aliasTargetActionId = orig.isAlias ? orig.aliasTargetActionId : orig.actionId;
        al.aliasTargetVolIdx = orig.aliasTargetVolIdx;
        al.aliasTargetVolFile = orig.aliasTargetVolFile;
        hdItems_.push_back(al);
        tw->selectedAll = false;
        tw->selectedItems.clear();
        tw->selectedItem = static_cast<int>(hdItems_.size()) - 1;
        tw->selectedItems.insert(tw->selectedItem);
        showToast("Created alias '" + al.name + "'.");
        return true;
    }

    if (tw->kind == DeskWinKind::FinderVolume && tw->volumeIndex >= 0 &&
        tw->volumeIndex < static_cast<int>(mountedVolumes_.size())) {
        auto& mv = mountedVolumes_[static_cast<size_t>(tw->volumeIndex)];
        if (tw->selectedItem >= static_cast<int>(mv.files.size())) return false;
        const auto orig = mv.files[static_cast<size_t>(tw->selectedItem)];
        std::string targetVol = mv.name;
        std::string targetFile = orig.name;
        {
            std::string existingVol, existingFile;
            if (parseVolumeAliasTarget(orig, existingVol, existingFile)) {
                if (!existingVol.empty()) targetVol = existingVol;
                targetFile = existingFile;
            }
        }
        MacFileRecord al;
        al.name = makeAliasName(orig.name, [&](const std::string& nm) {
            for (const auto& f : mv.files) if (f.name == nm) return true;
            return false;
        });
        al.fileType = fourCC("alis");
        al.creator = fourCC("MACS");
        al.executable = false;
        al.isFolder = false;
        al.dataFork = buildVolumeAliasData(targetVol, targetFile);
        std::string aliasName = al.name;

        if (mv.isHostBacked) {
            std::string err;
            if (!HostVolume::saveFile(mv, al, err)) {
                showToast(err);
                return false;
            }
            int newIdx = -1;
            for (size_t i = 0; i < mv.files.size(); ++i) {
                if (mv.files[i].name == aliasName) { newIdx = static_cast<int>(i); break; }
            }
            tw->selectedAll = false;
            tw->selectedItems.clear();
            tw->selectedItem = newIdx;
            if (newIdx >= 0) tw->selectedItems.insert(newIdx);
        } else {
            mv.files.push_back(std::move(al));
            mv.totalBytes += static_cast<uint32_t>(mv.files.back().dataFork.size());
            tw->selectedAll = false;
            tw->selectedItems.clear();
            tw->selectedItem = static_cast<int>(mv.files.size()) - 1;
            tw->selectedItems.insert(tw->selectedItem);
        }
        showToast("Created alias '" + aliasName + "'.");
        return true;
    }
    return false;
}

void MacDesktop::setAlertVolume(int level) {
    alertVolume_ = std::clamp(level, 0, 7);
    if (auto* aud = tb_.audio()) {
        aud->setVolume(static_cast<float>(alertVolume_) / 7.0f);
    }
}

void MacDesktop::setAlertSound(const std::string& soundId) {
    std::string s = toLowerCopy(soundId);
    if (s == "simple beep" || s == "simple_beep" || s == "beep") alertSound_ = "simple_beep";
    else if (s == "sosumi") alertSound_ = "sosumi";
    else if (s == "quack") alertSound_ = "quack";
    else if (s == "wild eep" || s == "wild_eep") alertSound_ = "wild_eep";
    else if (s == "droplet") alertSound_ = "droplet";
    else if (s == "indigo") alertSound_ = "indigo";
    else if (s == "chime") alertSound_ = "chime";
    else {
        for (const auto& entry : simpleSounds_) {
            if (toLowerCopy(entry.id) == s || toLowerCopy(entry.name) == s) {
                alertSound_ = entry.id;
                break;
            }
        }
    }
    for (size_t i = 0; i < simpleSounds_.size(); ++i) {
        if (simpleSounds_[i].id == alertSound_) {
            simpleSoundSel_ = static_cast<int>(i);
            break;
        }
    }
}

const char* MacDesktop::alertSoundDisplayName(const std::string& soundId) {
    if (soundId == "simple_beep") return "Simple Beep";
    if (soundId == "quack") return "Quack";
    if (soundId == "wild_eep") return "Wild Eep";
    if (soundId == "droplet") return "Droplet";
    if (soundId == "indigo") return "Indigo";
    if (soundId == "chime") return "Chime";
    if (soundId.rfind("custom_", 0) == 0) return "Custom Sound";
    return "Sosumi";
}

void MacDesktop::playAlertSound() {
    if (auto* aud = tb_.audio()) {
        float vol = static_cast<float>(alertVolume_) / 7.0f;
        aud->setVolume(vol);
        if (alertVolume_ > 0) {
            if (alertSound_ == "simple_beep") {
                aud->playTone(750.0f, 0.14f, 0.28f);
            } else if (alertSound_ == "quack") {
                aud->playTone(330.0f, 0.13f, 0.26f);
                aud->playTone(495.0f, 0.11f, 0.22f);
                aud->playTone(660.0f, 0.09f, 0.14f);
            } else if (alertSound_ == "wild_eep") {
                aud->playTone(620.0f, 0.08f, 0.22f);
                aud->playTone(1240.0f, 0.14f, 0.24f);
                aud->playTone(1660.0f, 0.10f, 0.16f);
            } else if (alertSound_ == "droplet") {
                aud->playTone(880.0f, 0.16f, 0.22f);
                aud->playTone(1318.5f, 0.12f, 0.18f);
            } else if (alertSound_ == "indigo") {
                aud->playTone(392.00f, 0.18f, 0.22f);
                aud->playTone(493.88f, 0.18f, 0.18f);
                aud->playTone(587.33f, 0.20f, 0.18f);
                aud->playTone(783.99f, 0.22f, 0.16f);
            } else if (alertSound_ == "chime") {
                aud->playStartupChime();
            } else if (alertSound_.rfind("custom_", 0) == 0) {
                for (const auto& entry : simpleSounds_) {
                    if (entry.id == alertSound_) {
                        for (size_t k = 0; k < std::min<size_t>(entry.notesHz.size(), 6u); ++k) {
                            aud->playTone(entry.notesHz[k], 0.14f, 0.18f);
                        }
                        break;
                    }
                }
            } else { // "sosumi"
                aud->playTone(587.33f, 0.22f, 0.24f);
                aud->playTone(1174.66f, 0.18f, 0.18f);
                aud->playTone(1760.0f, 0.12f, 0.12f);
            }
        }
    }
    if (speakAlerts_) {
        static const double kPitch[4] = {46.0, 62.0, 50.0, 56.0};
        if (auto* aud = tb_.audio()) {
            aud->playSpeech("Alert", speechVoice_, static_cast<double>(std::clamp(speechRate_, 100, 260)), kPitch[std::clamp(speechVoice_, 0, 3)]);
        }
        lastSpokenText_ = "Alert";
        spokenAlertCount_++;
        speakingTicks_ = std::max(speakingTicks_, 24);
    }
    if (onBeep) onBeep();
}

void MacDesktop::updateControlPanelAlertVolumeAt(int lx) {
    // Slider spans x = 108 .. 272 (width 164 across 7 intervals)
    int rel = std::clamp(lx - 108, 0, 164);
    int lvl = (rel * 7 + 82) / 164;
    setAlertVolume(lvl);
}

// =========================================================================
// Sprint 5: Chooser Desk Accessory, Finder Marquee / Shift+Click Multi-Select,
// and Stickies 6 Classic Pastel Colors & Multi-Note Management
// =========================================================================

std::vector<std::string> MacDesktop::chooserDevicesForDriver(int driverIdx) {
    std::vector<std::string> out;
    out.reserve(4);
    switch (std::clamp(driverIdx, 0, 4)) {
        case 0: // LaserWriter 8
            out.push_back("LaserWriter Pro 630");
            out.push_back("Color LaserWriter 12/600 PS");
            out.push_back("ClassicMac PostScript PDF");
            break;
        case 1: // StyleWriter II
            out.push_back("StyleWriter II (Printer Port)");
            out.push_back("Color StyleWriter 2400");
            break;
        case 2: // ImageWriter
            out.push_back("ImageWriter II (Modem Port)");
            out.push_back("ImageWriter LQ");
            break;
        case 3: // AppleShare
            out.push_back("Macintosh HD File Server");
            out.push_back("ClassicMac Shared HD");
            out.push_back("Zone: Engineering");
            break;
        case 4: // MacWeb Proxy
            out.push_back("Standalone TLS (Mode 3)");
            out.push_back("Local Proxy 127.0.0.1:8080");
            break;
    }
    return out;
}

std::string MacDesktop::chooserDriverName() const {
    static const char* kDrivers[5] = {
        "LaserWriter 8", "StyleWriter II", "ImageWriter", "AppleShare", "MacWeb Proxy"
    };
    return kDrivers[std::clamp(chooserDriverIdx_, 0, 4)];
}

std::string MacDesktop::chooserSelectedDevice() const {
    int drv = std::clamp(chooserDriverIdx_, 0, 4);
    auto devs = chooserDevicesForDriver(drv);
    if (devs.empty()) return "";
    int idx = std::clamp(chooserDeviceIdx_[static_cast<size_t>(drv)], 0, static_cast<int>(devs.size()) - 1);
    return devs[static_cast<size_t>(idx)];
}

void MacDesktop::handleChooserClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    chooserUserFocused_ = false;

    // Left driver list (x = 12..168, y = 13 + i*34)
    if (lx >= 12 && lx <= 168 && ly >= 13 && ly < 13 + 5 * 34) {
        int drv = (ly - 13) / 34;
        if (drv >= 0 && drv < 5) {
            chooserDriverIdx_ = drv;
            showToast("Chooser driver: " + chooserDriverName());
        }
        return;
    }

    // Right device list (x = 180..width-12, y = 32 + i*20)
    if (lx >= 180 && lx <= width - 12 && ly >= 32 && ly <= 166) {
        int drv = std::clamp(chooserDriverIdx_, 0, 4);
        auto devs = chooserDevicesForDriver(drv);
        int idx = (ly - 32) / 20;
        if (idx >= 0 && idx < static_cast<int>(devs.size())) {
            chooserDeviceIdx_[static_cast<size_t>(drv)] = idx;
            showToast("Selected device: " + devs[static_cast<size_t>(idx)]);
        }
        return;
    }

    // User Name input box (x = 84..226, y = 204..222)
    if (lx >= 84 && lx <= 226 && ly >= 204 && ly <= 222) {
        chooserUserFocused_ = true;
        chooserUserCursor_ = chooserUserName_.size();
        return;
    }

    // AppleTalk Active / Inactive radio buttons (y = 216..232)
    if (ly >= 214 && ly <= 234) {
        if (lx >= 242 && lx <= 306) {
            appleTalkActive_ = true;
            showToast("AppleTalk set to Active.");
            return;
        }
        if (lx >= 310 && lx <= 388) {
            appleTalkActive_ = false;
            showToast("AppleTalk set to Inactive.");
            return;
        }
    }
}

MacDesktop::StickyNote* MacDesktop::stickyNoteForWindow(const DeskWindow& w) {
    for (auto& sn : stickyNotes_) {
        if (sn.id == w.stickyNoteId) return &sn;
    }
    return stickyNotes_.empty() ? nullptr : &stickyNotes_[0];
}

const MacDesktop::StickyNote* MacDesktop::stickyNoteForWindow(const DeskWindow& w) const {
    for (const auto& sn : stickyNotes_) {
        if (sn.id == w.stickyNoteId) return &sn;
    }
    return stickyNotes_.empty() ? nullptr : &stickyNotes_[0];
}

int MacDesktop::activeStickyColor() const {
    if (const auto* tw = activeWindow(); tw && tw->kind == DeskWinKind::Stickies) {
        if (const auto* sn = stickyNoteForWindow(*tw)) return sn->color;
    }
    return stickyNotes_.empty() ? 0 : stickyNotes_[0].color;
}

const char* MacDesktop::stickyColorName(int colorIdx) {
    static const char* kNames[6] = {"Yellow", "Blue", "Green", "Pink", "Purple", "Gray"};
    return kNames[((colorIdx % 6) + 6) % 6];
}

DeskWindow* MacDesktop::createNewStickyNote(const std::string& initialText, int colorIdx) {
    StickyNote sn;
    sn.id = nextStickyNoteId_++;
    sn.text = initialText;
    sn.cursor = sn.text.size();
    sn.selAnchor = sn.cursor;
    sn.color = (colorIdx >= 0) ? (colorIdx % 6) : (static_cast<int>(stickyNotes_.size()) % 6);
    int noteId = sn.id;
    stickyNotes_.push_back(std::move(sn));

    int count = 0;
    for (const auto& w : windows_) {
        if (w.kind == DeskWinKind::Stickies) count++;
    }
    int sw = qd_.screenWidth();
    int sh = qd_.screenHeight();
    int left = std::clamp(270 + (count % 5) * 28, 12, std::max(12, sw - 210));
    int top  = std::clamp(96 + (count % 5) * 24, 42, std::max(42, sh - 170));

    DeskWindow w;
    w.id = nextWinId_++;
    w.kind = DeskWinKind::Stickies;
    w.title = (count == 0) ? "Stickies" : ("Stickies " + std::to_string(noteId));
    w.rect = {static_cast<int16_t>(top), static_cast<int16_t>(left),
              static_cast<int16_t>(top + 148), static_cast<int16_t>(left + 196)};
    w.savedRect = w.rect;
    w.visible = true;
    w.hasClose = true;
    w.hasZoom = false;
    w.stickyNoteId = noteId;
    windows_.push_back(w);
    showToast("Created new " + std::string(stickyColorName(stickyNotes_.back().color)) + " sticky note.");
    return &windows_.back();
}

void MacDesktop::requestCloseWindow(int id) {
    DeskWindow* w = findWindowById(id);
    if (!w) return;
    if (w->kind == DeskWinKind::Stickies) {
        const auto* sn = stickyNoteForWindow(*w);
        if (sn && !sn->text.empty()) {
            pendingCloseStickyWinId_ = id;
            openOrFocusWindow(DeskWinKind::StickyCloseConfirm, "Close Note",
                              defaultRectForKind(DeskWinKind::StickyCloseConfirm));
            return;
        }
        int noteId = w->stickyNoteId;
        closeWindow(id);
        if (stickyNotes_.size() > 1) {
            stickyNotes_.erase(std::remove_if(stickyNotes_.begin(), stickyNotes_.end(),
                [noteId](const StickyNote& n) { return n.id == noteId; }), stickyNotes_.end());
        }
        return;
    }
    closeWindow(id);
}

void MacDesktop::handleStickyCloseConfirmClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();
    if (ly < height - 36 || ly > height - 10) return;

    int targetWinId = pendingCloseStickyWinId_;
    if (lx >= 16 && lx <= 102) {
        // Save... -> save note contents to SimpleText & close sticky note!
        if (const auto* sw = findWindowById(targetWinId)) {
            if (const auto* sn = stickyNoteForWindow(*sw)) {
                textDocTitle_ = sw->title;
                textDoc_ = sn->text;
                textDocHostPath_.clear();
                textDocVolumeIdx_ = -1;
                textCursor_ = textDoc_.size();
                textSelAnchor_ = textCursor_;
            }
            int noteId = sw->stickyNoteId;
            closeWindow(targetWinId);
            if (stickyNotes_.size() > 1) {
                stickyNotes_.erase(std::remove_if(stickyNotes_.begin(), stickyNotes_.end(),
                    [noteId](const StickyNote& n) { return n.id == noteId; }), stickyNotes_.end());
            } else if (!stickyNotes_.empty()) {
                stickyNotes_[0].text.clear();
                stickyNotes_[0].cursor = stickyNotes_[0].selAnchor = 0;
            }
        }
        pendingCloseStickyWinId_ = -1;
        closeWindow(w.id);
        openOrFocusWindow(DeskWinKind::TeachText, "SimpleText - " + textDocTitle_, defaultRectForKind(DeskWinKind::TeachText));
        showToast("Saved sticky note contents to SimpleText.");
    } else if (lx >= 114 && lx <= 214) {
        // Don't Save -> discard and close sticky note!
        if (const auto* sw = findWindowById(targetWinId)) {
            int noteId = sw->stickyNoteId;
            closeWindow(targetWinId);
            if (stickyNotes_.size() > 1) {
                stickyNotes_.erase(std::remove_if(stickyNotes_.begin(), stickyNotes_.end(),
                    [noteId](const StickyNote& n) { return n.id == noteId; }), stickyNotes_.end());
            } else if (!stickyNotes_.empty()) {
                stickyNotes_[0].text.clear();
                stickyNotes_[0].cursor = stickyNotes_[0].selAnchor = 0;
            }
        }
        pendingCloseStickyWinId_ = -1;
        closeWindow(w.id);
        showToast("Closed sticky note.");
    } else if (lx >= width - 96 && lx <= width - 14) {
        // Cancel -> keep note open
        pendingCloseStickyWinId_ = -1;
        closeWindow(w.id);
    }
}

bool MacDesktop::isFinderItemSelected(const DeskWindow& w, int itemIdx) const {
    if (itemIdx < 0) return false;
    if (w.selectedAll) return true;
    if (w.selectedItem == itemIdx) return true;
    return w.selectedItems.count(itemIdx) > 0;
}

std::vector<int> MacDesktop::selectedFinderItems(const DeskWindow& w) const {
    std::vector<int> out;
    int maxCount = 0;
    if (w.kind == DeskWinKind::FinderHD) maxCount = static_cast<int>(hdItems_.size());
    else if (w.kind == DeskWinKind::FinderTrash) maxCount = static_cast<int>(trashItems_.size());
    else if (w.kind == DeskWinKind::FinderVolume && w.volumeIndex >= 0 &&
             w.volumeIndex < static_cast<int>(mountedVolumes_.size())) {
        maxCount = static_cast<int>(mountedVolumes_[static_cast<size_t>(w.volumeIndex)].files.size());
    }
    if (w.selectedAll) {
        out.reserve(static_cast<size_t>(maxCount));
        for (int i = 0; i < maxCount; ++i) out.push_back(i);
        return out;
    }
    std::unordered_set<int> uniq = w.selectedItems;
    if (w.selectedItem >= 0 && w.selectedItem < maxCount) uniq.insert(w.selectedItem);
    out.reserve(uniq.size());
    for (int idx : uniq) {
        if (idx >= 0 && idx < maxCount) out.push_back(idx);
    }
    std::sort(out.begin(), out.end());
    return out;
}

int MacDesktop::selectedFinderItemCount(const DeskWindow& w) const {
    return static_cast<int>(selectedFinderItems(w).size());
}

MacRect MacDesktop::marqueeRect() const {
    if (marqueeWinId_ < 0 || !marqueeActive_) return {0, 0, 0, 0};
    const DeskWindow* w = nullptr;
    for (const auto& win : windows_) {
        if (win.id == marqueeWinId_) { w = &win; break; }
    }
    if (!w) return {0, 0, 0, 0};
    int x0 = std::min(marqueeStartX_, marqueeCurX_);
    int x1 = std::max(marqueeStartX_, marqueeCurX_);
    int y0 = std::min(marqueeStartY_, marqueeCurY_);
    int y1 = std::max(marqueeStartY_, marqueeCurY_);
    return {static_cast<int16_t>(w->rect.top + y0), static_cast<int16_t>(w->rect.left + x0),
            static_cast<int16_t>(w->rect.top + y1), static_cast<int16_t>(w->rect.left + x1)};
}

void MacDesktop::updateMarqueeSelection(DeskWindow& w) {
    int mx0 = std::min(marqueeStartX_, marqueeCurX_);
    int mx1 = std::max(marqueeStartX_, marqueeCurX_);
    int my0 = std::min(marqueeStartY_, marqueeCurY_);
    int my1 = std::max(marqueeStartY_, marqueeCurY_);

    auto intersects = [&](int ax0, int ay0, int ax1, int ay1) {
        return !(ax1 < mx0 || ax0 > mx1 || ay1 < my0 || ay0 > my1);
    };

    w.selectedAll = false;
    w.selectedItems.clear();
    int firstHit = -1;

    if (!listView_) {
        auto order = sortedFinderIndicesForWindow(w);
        int width = w.rect.width();
        int cols = std::max(1, (width - 24) / 92);
        for (int d = 0; d < static_cast<int>(order.size()); ++d) {
            int col = d % cols;
            int row = d / cols;
            int ix = 32 + col * 92;
            int iy = 30 + row * 64 - w.scrollY;
            if (intersects(ix - 12, iy, ix + 44, iy + 46)) {
                int idx = order[static_cast<size_t>(d)];
                w.selectedItems.insert(idx);
                if (firstHit < 0) firstHit = idx;
            }
        }
    } else {
        auto rows = finderListRows(w);
        int width = w.rect.width();
        for (int d = 0; d < static_cast<int>(rows.size()); ++d) {
            int ry = 38 + d * 16 - w.scrollY;
            if (rows[static_cast<size_t>(d)].itemIndex >= 0 &&
                intersects(1, ry, width - 17, ry + 15)) {
                int idx = rows[static_cast<size_t>(d)].itemIndex;
                w.selectedItems.insert(idx);
                if (firstHit < 0) firstHit = idx;
            }
        }
    }
    w.selectedItem = firstHit;
}

bool MacDesktop::moveSelectedFinderItemsToTrash(DeskWindow& w) {
    auto sel = selectedFinderItems(w);
    if (sel.empty()) return false;
    // Erase in descending index order so earlier indices remain valid!
    std::sort(sel.begin(), sel.end(), std::greater<int>());
    int moved = 0;
    for (int idx : sel) {
        if (moveFinderItemToTrash(w, idx)) moved++;
    }
    w.selectedItems.clear();
    w.selectedItem = -1;
    w.selectedAll = false;
    if (moved > 1) {
        showToast("Moved " + std::to_string(moved) + " items to the Trash.");
    }
    return moved > 0;
}

// =========================================================================
// Sprint 6: Live 8x8 Desktop Pattern Editor, Restart / Shut Down Dialogs,
// and Finder View -> Clean Up by Name / Clean Up Selection
// =========================================================================

RGBColor MacDesktop::customPatternPaletteColor(int idx) {
    static const RGBColor kPal[8] = {
        {255, 255, 255}, // 0: White
        {126, 158, 208}, // 1: Classic System 7.5 Sky Blue
        { 56,  86, 146}, // 2: Deep Mac Blue
        { 46,  46,  52}, // 3: Charcoal Black
        { 68, 152, 114}, // 4: Classic Teal Green
        {146, 108, 186}, // 5: System 7 Lavender Purple
        {214, 156,  72}, // 6: Warm Amber Gold
        {188,  76,  92}  // 7: Classic Berry Red
    };
    return kPal[((idx % 8) + 8) % 8];
}

std::string MacDesktop::customDesktopPatternHex() const {
    static const char* kHex = "0123456789ABCDEF";
    std::string out;
    out.reserve(16);
    for (uint8_t b : customDesktopPattern_) {
        out.push_back(kHex[(b >> 4) & 0x0F]);
        out.push_back(kHex[b & 0x0F]);
    }
    return out;
}

bool MacDesktop::setCustomDesktopPatternHex(const std::string& hex) {
    std::string clean;
    for (char c : hex) {
        if (std::isxdigit(static_cast<unsigned char>(c))) {
            clean.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
        }
    }
    if (clean.size() != 16) return false;
    auto hexVal = [](char c) -> uint8_t {
        if (c >= '0' && c <= '9') return static_cast<uint8_t>(c - '0');
        return static_cast<uint8_t>(10 + (c - 'A'));
    };
    for (size_t i = 0; i < 8; ++i) {
        customDesktopPattern_[i] = static_cast<uint8_t>((hexVal(clean[i * 2]) << 4) | hexVal(clean[i * 2 + 1]));
    }
    useCustomDesktopPattern_ = true;
    useDesktopPatternPreset_ = false;
    mem_.writeBytes(lm::DeskPattern, customDesktopPattern_.data(), 8);
    render();
    return true;
}

void MacDesktop::toggleCustomDesktopPatternPixel(int row, int col) {
    if (row < 0 || row >= 8 || col < 0 || col >= 8) return;
    customDesktopPattern_[static_cast<size_t>(row)] ^= static_cast<uint8_t>(0x80u >> col);
    useCustomDesktopPattern_ = true;
    useDesktopPatternPreset_ = false;
    mem_.writeBytes(lm::DeskPattern, customDesktopPattern_.data(), 8);
}

void MacDesktop::setCustomPatternColors(int fgIdx, int bgIdx) {
    customPatternFgIdx_ = ((fgIdx % 8) + 8) % 8;
    customPatternBgIdx_ = ((bgIdx % 8) + 8) % 8;
    useCustomDesktopPattern_ = true;
    useDesktopPatternPreset_ = false;
    mem_.writeBytes(lm::DeskPattern, customDesktopPattern_.data(), 8);
}

void MacDesktop::performRestartWithChime() {
    shutDownScreen_ = false;
    if (auto* aud = tb_.audio()) {
        aud->playStartupChime();
    }
    reset(false);
}

void MacDesktop::performShutDown() {
    if (ppcTb_.isAppRunning()) ppcTb_.stopApplication();
    if (tb_.isAppRunning()) tb_.stopApplication();
    openMenu_ = -1;
    openSubmenu_ = -1;
    contextMenu_.open = false;
    windows_.clear();
    shutDownScreen_ = true;
    render();
}

void MacDesktop::handleRestartConfirmClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();
    if (ly < height - 36 || ly > height - 10) return;
    if (lx >= width - 190 && lx <= width - 110) {
        closeWindow(w.id);
    } else if (lx >= width - 98 && lx <= width - 14) {
        performRestartWithChime();
    }
}

void MacDesktop::handleShutDownConfirmClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();
    if (ly < height - 36 || ly > height - 10) return;
    if (lx >= width - 200 && lx <= width - 120) {
        closeWindow(w.id);
    } else if (lx >= width - 108 && lx <= width - 14) {
        performShutDown();
    }
}

void MacDesktop::cleanUpActiveFinderByName() {
    DeskWindow* tw = topWindow();
    if (!tw || (tw->kind != DeskWinKind::FinderHD && tw->kind != DeskWinKind::FinderVolume &&
                tw->kind != DeskWinKind::FinderTrash)) {
        tw = openOrFocusWindow(DeskWinKind::FinderHD, "Macintosh HD", defaultRectForKind(DeskWinKind::FinderHD));
    }
    if (!tw) return;

    // Remember selected item names so selection stays intact across alphabetical sort!
    std::unordered_set<std::string> selNames;
    for (int idx : selectedFinderItems(*tw)) {
        selNames.insert(finderItemNameAt(*tw, idx));
    }

    listView_ = false;
    finderSortCol_ = FinderSortCol::Name;
    finderSortAsc_ = true;

    if (tw->kind == DeskWinKind::FinderHD) {
        std::stable_sort(hdItems_.begin(), hdItems_.end(), [](const HDItem& a, const HDItem& b) {
            return toLowerCopy(a.name) < toLowerCopy(b.name);
        });
    } else if (tw->kind == DeskWinKind::FinderVolume && tw->volumeIndex >= 0 &&
               tw->volumeIndex < static_cast<int>(mountedVolumes_.size())) {
        auto& files = mountedVolumes_[static_cast<size_t>(tw->volumeIndex)].files;
        std::stable_sort(files.begin(), files.end(), [](const MacFileRecord& a, const MacFileRecord& b) {
            return toLowerCopy(a.name) < toLowerCopy(b.name);
        });
    } else if (tw->kind == DeskWinKind::FinderTrash) {
        std::stable_sort(trashItems_.begin(), trashItems_.end(), [](const TrashedItem& a, const TrashedItem& b) {
            return toLowerCopy(a.name) < toLowerCopy(b.name);
        });
    }

    tw->selectedAll = false;
    tw->selectedItems.clear();
    tw->selectedItem = -1;
    int count = (tw->kind == DeskWinKind::FinderHD) ? static_cast<int>(hdItems_.size())
              : (tw->kind == DeskWinKind::FinderTrash) ? static_cast<int>(trashItems_.size())
              : static_cast<int>(mountedVolumes_[static_cast<size_t>(tw->volumeIndex)].files.size());
    for (int i = 0; i < count; ++i) {
        if (selNames.count(finderItemNameAt(*tw, i)) > 0) {
            tw->selectedItems.insert(i);
            if (tw->selectedItem < 0) tw->selectedItem = i;
        }
    }
    tw->scrollY = 0;
    tw->scrollX = 0;
    showToast("Cleaned up icons by Name.");
}

void MacDesktop::cleanUpActiveFinderSelection() {
    DeskWindow* tw = topWindow();
    if (!tw || (tw->kind != DeskWinKind::FinderHD && tw->kind != DeskWinKind::FinderVolume &&
                tw->kind != DeskWinKind::FinderTrash)) {
        showToast("No Finder selection to clean up.");
        return;
    }
    auto sel = selectedFinderItems(*tw);
    if (sel.empty()) {
        cleanUpActiveFinderByName();
        return;
    }
    listView_ = false;
    // Sort selected items alphabetically within their occupied slot positions!
    if (tw->kind == DeskWinKind::FinderHD) {
        std::vector<HDItem> subset;
        subset.reserve(sel.size());
        for (int idx : sel) subset.push_back(hdItems_[static_cast<size_t>(idx)]);
        std::stable_sort(subset.begin(), subset.end(), [](const HDItem& a, const HDItem& b) {
            return toLowerCopy(a.name) < toLowerCopy(b.name);
        });
        for (size_t k = 0; k < sel.size(); ++k) {
            hdItems_[static_cast<size_t>(sel[k])] = std::move(subset[k]);
        }
    } else if (tw->kind == DeskWinKind::FinderVolume && tw->volumeIndex >= 0 &&
               tw->volumeIndex < static_cast<int>(mountedVolumes_.size())) {
        auto& files = mountedVolumes_[static_cast<size_t>(tw->volumeIndex)].files;
        std::vector<MacFileRecord> subset;
        subset.reserve(sel.size());
        for (int idx : sel) subset.push_back(files[static_cast<size_t>(idx)]);
        std::stable_sort(subset.begin(), subset.end(), [](const MacFileRecord& a, const MacFileRecord& b) {
            return toLowerCopy(a.name) < toLowerCopy(b.name);
        });
        for (size_t k = 0; k < sel.size(); ++k) {
            files[static_cast<size_t>(sel[k])] = std::move(subset[k]);
        }
    }
    tw->scrollX = 0;
    showToast("Cleaned up " + std::to_string(sel.size()) + " selected item" + (sel.size() == 1 ? "." : "s."));
}

// =========================================================================
// Mac OS 7.5.5 Desktop Clipping Files (Text Clipping)
// =========================================================================

const DesktopClipping* MacDesktop::findDesktopClipping(int clippingId) const {
    for (const auto& c : desktopClippings_) {
        if (c.id == clippingId) return &c;
    }
    return nullptr;
}

bool MacDesktop::createDesktopTextClipping(const std::string& overrideText) {
    std::string src = overrideText;
    if (src.empty()) {
        // Priority 1: active window text selection (SimpleText, Stickies, Note Pad, MacWeb)
        if (const DeskWindow* tw = activeWindow(); tw && !tw->shaded) {
            if (tw->kind == DeskWinKind::TeachText) {
                src = selectedTeachText();
            } else if (tw->kind == DeskWinKind::Stickies) {
                src = selectedStickiesText();
            } else if (tw->kind == DeskWinKind::NotePad) {
                src = extractSelectedSlice(notePages_[notePage_], noteSelAnchors_[notePage_], noteCursors_[notePage_]);
            } else if (tw->kind == DeskWinKind::WebBrowser) {
                if (webUrlFocused_) src = selectedWebUrlText();
                else if (webFindOpen_ && webFindFocused_) src = selectedWebFindText();
                else if (tb_.webEngine().hasTextSelection()) src = tb_.webEngine().selectedText();
            }
        }
    }
    if (src.empty()) {
        // Priority 2: host clipboard
        src = tb_.getHostClipboardText();
    }
    if (src.empty()) {
        // Priority 3: active document text if a text DA/app is topmost
        if (const DeskWindow* tw = activeWindow(); tw && !tw->shaded) {
            if (tw->kind == DeskWinKind::TeachText) src = textDoc_;
            else if (tw->kind == DeskWinKind::Stickies) {
                if (const auto* sn = stickyNoteForWindow(*tw)) src = sn->text;
            } else if (tw->kind == DeskWinKind::NotePad) src = notePages_[notePage_];
            else if (tw->kind == DeskWinKind::Scrapbook) src = scrapbookCurrentText();
        }
    }
    if (src.empty()) {
        showToast("Select text or copy to Clipboard before creating a Text Clipping.");
        return false;
    }

    DesktopClipping cl;
    cl.id = nextClippingId_++;
    cl.name = (desktopClippings_.empty() && cl.id == 1)
        ? "Text Clipping"
        : ("Text Clipping " + std::to_string(cl.id));
    cl.text = src;

    int existingClips = 0;
    for (const auto& ic : desktopIcons_) {
        if (ic.iconKind == 3) existingClips++;
    }
    int sw = qd_.screenWidth();
    int cx = std::max(16, sw - 134);
    int cy = 34 + (existingClips % 6) * 64;

    desktopClippings_.push_back(cl);
    DesktopIcon icon;
    icon.label = cl.name;
    icon.x = cx;
    icon.y = cy;
    icon.iconKind = 3;
    icon.volumeIndex = -1;
    icon.clippingId = cl.id;
    icon.selected = true;
    for (auto& other : desktopIcons_) other.selected = false;
    desktopIcons_.push_back(std::move(icon));

    showToast("Created '" + cl.name + "' on Desktop.");
    dirty_ = true;
    return true;
}

void MacDesktop::renderTextClipping(const DeskWindow& w) {
    int width = w.rect.width() - 16;
    int height = w.rect.height();
    qd_.penNormal();

    qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);
    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, 18, static_cast<int16_t>(width)}, {232, 236, 246});
    qd_.moveTo(0, 18); qd_.lineTo(static_cast<int16_t>(width), 18);

    const DesktopClipping* cl = findDesktopClipping(w.clippingId);
    std::string body = cl ? cl->text : std::string("(Clipping deleted)");

    qd_.state().txFont = FONT_GENEVA;
    char hdr[96];
    std::snprintf(hdr, sizeof(hdr), "Text Clipping  -  %u bytes  |  Cmd+C to Copy",
                  static_cast<unsigned>(body.size()));
    qd_.drawCenteredString({0, 0, 18, static_cast<int16_t>(width)}, hdr);

    // Draw wrapped read-only clipping text below info bar
    MacRect prevClip = qd_.state().clipRect;
    MacRect bodyClip = {
        static_cast<int16_t>(std::max<int>(prevClip.top, w.rect.top + 19)),
        prevClip.left, prevClip.bottom, prevClip.right
    };
    qd_.setClipRect(bodyClip);

    int lh = BitmapFonts::lineHeight(FONT_GENEVA) + 1;
    int maxX = std::max(40, width - 8);
    int x = 8;
    int y = 26 - w.scrollY;
    for (char ch : body) {
        if (ch == '\r') continue;
        if (ch == '\n') {
            x = 8;
            y += lh;
            continue;
        }
        int cw = BitmapFonts::charWidth(FONT_GENEVA, static_cast<uint8_t>(ch));
        if (x + cw > maxX) {
            x = 8;
            y += lh;
        }
        if (y + lh >= 18 && y <= height + 4) {
            qd_.moveTo(static_cast<int16_t>(x), static_cast<int16_t>(y + lh - 3));
            qd_.drawChar(static_cast<uint8_t>(ch));
        }
        x += cw;
    }
    qd_.setClipRect(prevClip);
}

void MacDesktop::handleTextClippingClick(const DeskWindow& w, int lx, int ly) {
    (void)w; (void)lx; (void)ly;
}

// =========================================================================
// Mac OS 7.5.5 AppleCD Audio Player Desk Accessory
// =========================================================================

std::string MacDesktop::cdCurrentTrackTitle() const {
    static const char* kTitles[5] = {
        "Classic Mac Theme",
        "Platinum Breeze",
        "PowerPC Pulse",
        "System 7 Chime",
        "Pixel Horizon"
    };
    int idx = std::clamp(cdTrackIdx_, 0, 4);
    return kTitles[idx];
}

void MacDesktop::playAudioCDNote(int trackIdx, int stepIdx) {
    auto* aud = tb_.audio();
    if (!aud || cdVolume_ <= 0) return;

    // Clean-room retro chiptune/ambient melodies (Hz; 0 = brief rest)
    static const float kTracks[5][16] = {
        // Track 1: Classic Mac Theme (warm C-major arpeggio)
        {523.25f, 659.25f, 783.99f, 1046.50f, 783.99f, 659.25f, 587.33f, 783.99f,
         440.00f, 523.25f, 659.25f, 880.00f,  783.99f, 659.25f, 523.25f, 0.0f},
        // Track 2: Platinum Breeze (calm pentatonic ambient)
        {392.00f, 440.00f, 523.25f, 0.0f, 587.33f, 659.25f, 523.25f, 0.0f,
         783.99f, 659.25f, 587.33f, 523.25f, 440.00f, 392.00f, 440.00f, 0.0f},
        // Track 3: PowerPC Pulse (upbeat 1995 synth groove)
        {329.63f, 329.63f, 440.00f, 493.88f, 523.25f, 493.88f, 440.00f, 392.00f,
         349.23f, 440.00f, 523.25f, 659.25f, 587.33f, 523.25f, 493.88f, 392.00f},
        // Track 4: System 7 Chime (ethereal F-major 9th progression)
        {349.23f, 440.00f, 523.25f, 659.25f, 783.99f, 0.0f, 698.46f, 523.25f,
         392.00f, 493.88f, 587.33f, 783.99f, 659.25f, 523.25f, 349.23f, 0.0f},
        // Track 5: Pixel Horizon (lively retro adventure theme)
        {587.33f, 659.25f, 739.99f, 880.00f, 739.99f, 659.25f, 587.33f, 440.00f,
         493.88f, 587.33f, 739.99f, 987.77f, 880.00f, 739.99f, 659.25f, 587.33f}
    };
    int t = std::clamp(trackIdx, 0, 4);
    float freq = kTracks[t][stepIdx & 15];
    if (freq > 0.0f) {
        float gain = (static_cast<float>(cdVolume_) / 7.0f) * 0.16f;
        aud->playTone(freq, 0.16f, gain);
    }
}

void MacDesktop::tickAudioCDPlayer() {
    if (!cdPlaying_ || cdPaused_ || !cdDiscInserted_) return;
    static const int kTrackSecs[5] = {36, 42, 32, 40, 38};

    if ((cdElapsedTicks_ % 12) == 0) {
        playAudioCDNote(cdTrackIdx_, cdNoteStep_++);
    }
    cdElapsedTicks_++;
    int maxTicks = kTrackSecs[std::clamp(cdTrackIdx_, 0, 4)] * 60;
    if (cdElapsedTicks_ >= maxTicks) {
        cdElapsedTicks_ = 0;
        cdNoteStep_ = 0;
        if (cdShuffle_) {
            cdTrackIdx_ = (cdTrackIdx_ + 2 + static_cast<int>(frameCount_ % 3)) % 5;
        } else if (cdTrackIdx_ + 1 < 5) {
            cdTrackIdx_++;
        } else if (cdRepeat_) {
            cdTrackIdx_ = 0;
        } else {
            cdPlaying_ = false;
        }
        dirty_ = true;
    } else if ((cdElapsedTicks_ % 30) == 0) {
        for (const auto& w : windows_) {
            if (w.kind == DeskWinKind::AudioCDPlayer && w.visible && !w.shaded) {
                dirty_ = true;
                break;
            }
        }
    }
}

void MacDesktop::renderAudioCDPlayer(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    // Brushed Mac OS 7.5.5 Platinum AudioCD chassis
    MacRect bg = {0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)};
    if (qd_.colorMode()) qd_.fillRectRGB(bg, {214, 218, 230});
    else qd_.fillRect(bg, QuickDraw::PAT_LTGRAY);

    // Iconic dark teal LCD screen (x=10..206, y=10..68)
    MacRect lcd = {10, 10, 68, 206};
    if (qd_.colorMode()) qd_.fillRectRGB(lcd, {30, 58, 50});
    else qd_.fillRect(lcd, QuickDraw::PAT_BLACK);
    qd_.frameRect(lcd);
    if (qd_.colorMode()) {
        qd_.setForeColor({54, 96, 82});
        qd_.frameRect({11, 11, 67, 205});
        qd_.setForeColor({0, 0, 0});
    }

    // LCD readout in bright sage-green phosphor (or inverted white in 1-bit Mono)
    RGBColor lcdText = {152, 242, 186};
    if (qd_.colorMode()) {
        qd_.setForeColor(lcdText);
        qd_.state().txMode = srcOr;
    } else {
        qd_.state().txMode = srcBic;
    }

    int sec = cdElapsedTicks_ / 60;
    char trkBuf[48];
    if (!cdDiscInserted_) {
        std::snprintf(trkBuf, sizeof(trkBuf), "NO DISC   --:--");
    } else {
        std::snprintf(trkBuf, sizeof(trkBuf), "TRK %02d   %02d:%02d",
                      cdTrackIdx_ + 1, sec / 60, sec % 60);
    }
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(18, 29, trkBuf);

    qd_.state().txFont = FONT_GENEVA;
    std::string modeStr = !cdDiscInserted_ ? "EJECTED"
                        : (cdPlaying_ ? (cdPaused_ ? "PAUSE" : "PLAY") : "STOP");
    if (cdShuffle_) modeStr += "  SHUF";
    if (cdRepeat_)  modeStr += "  RPT";
    qd_.drawStringAt(18, 44, modeStr);
    qd_.drawStringAt(18, 59, cdDiscInserted_ ? cdCurrentTrackTitle() : "Insert Audio CD");

    // Mini 5-bar animated audio level meter on right edge of LCD when playing
    for (int b = 0; b < 5; ++b) {
        int barH = (cdPlaying_ && !cdPaused_ && cdDiscInserted_)
            ? (4 + static_cast<int>(((frameCount_ / 3 + static_cast<uint32_t>(b) * 7u) % 5u)) * 5)
            : 2;
        MacRect br = {static_cast<int16_t>(62 - barH), static_cast<int16_t>(168 + b * 6),
                      62, static_cast<int16_t>(172 + b * 6)};
        if (qd_.colorMode()) qd_.fillRectRGB(br, (b >= 4 && barH > 18) ? RGBColor{242, 188, 72} : lcdText);
        else qd_.fillRect(br, QuickDraw::PAT_WHITE);
    }
    qd_.setForeColor({0, 0, 0});
    qd_.state().txMode = srcOr;

    // Transport buttons cluster (right of LCD)
    auto drawCdBtn = [&](int x0, int y0, int x1, int y1, const char* lbl, bool activeBtn) {
        MacRect br = {static_cast<int16_t>(y0), static_cast<int16_t>(x0),
                      static_cast<int16_t>(y1), static_cast<int16_t>(x1)};
        if (qd_.colorMode()) {
            qd_.fillRectRGB(br, activeBtn ? RGBColor{168, 206, 248} : RGBColor{236, 238, 246});
        } else {
            qd_.fillRect(br, activeBtn ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        }
        qd_.frameRect(br);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = (!qd_.colorMode() && activeBtn) ? srcBic : srcOr;
        qd_.drawCenteredString(br, lbl);
        qd_.state().txMode = srcOr;
    };

    drawCdBtn(214, 10, 258, 36, (cdPlaying_ && !cdPaused_) ? "||" : ">", cdPlaying_ && !cdPaused_);
    drawCdBtn(262, 10, 306, 36, "Stop", false);
    drawCdBtn(214, 40, 258, 66, "|<<",  false);
    drawCdBtn(262, 40, 306, 66, ">>|",  false);

    // Options row: Shuffle, Repeat, Eject, Volume (- / bar / +)
    drawCdBtn(10,  74,  72, 94, "Shuffle", cdShuffle_);
    drawCdBtn(78,  74, 138, 94, "Repeat",  cdRepeat_);
    drawCdBtn(144, 74, 206, 94, cdDiscInserted_ ? "Eject ^" : "Load CD", !cdDiscInserted_);

    drawCdBtn(214, 74, 232, 94, "-", false);
    MacRect volBar = {78, 236, 90, 284};
    qd_.fillRect(volBar, QuickDraw::PAT_WHITE);
    qd_.frameRect(volBar);
    int vf = (cdVolume_ * (volBar.width() - 2)) / 7;
    if (vf > 0) {
        MacRect vfill = {79, 237, 89, static_cast<int16_t>(237 + vf)};
        if (qd_.colorMode()) qd_.fillRectRGB(vfill, {54, 146, 112});
        else qd_.fillRect(vfill, QuickDraw::PAT_BLACK);
    }
    drawCdBtn(288, 74, 306, 94, "+", false);

    // Track selector strip (Tracks 1..5)
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(12, 112, "Audio CD Tracks:");
    for (int t = 0; t < 5; ++t) {
        int tx0 = 10 + t * 59;
        char lbl[16];
        std::snprintf(lbl, sizeof(lbl), "Trk %d", t + 1);
        drawCdBtn(tx0, 118, tx0 + 55, 142, lbl, cdDiscInserted_ && cdTrackIdx_ == t);
    }
}

void MacDesktop::handleAudioCDPlayerClick(const DeskWindow& w, int lx, int ly) {
    (void)w;
    // Play / Pause (214..258, 10..36)
    if (lx >= 214 && lx <= 258 && ly >= 10 && ly <= 36) {
        if (!cdDiscInserted_) {
            showToast("No Audio CD inserted. Click 'Load CD' first.");
            return;
        }
        if (!cdPlaying_) {
            cdPlaying_ = true;
            cdPaused_ = false;
            cdNoteStep_ = 0;
            playAudioCDNote(cdTrackIdx_, cdNoteStep_++);
            showToast("AppleCD Playing: " + cdCurrentTrackTitle());
        } else {
            cdPaused_ = !cdPaused_;
            showToast(cdPaused_ ? "AppleCD Paused." : ("AppleCD Resumed: " + cdCurrentTrackTitle()));
        }
        return;
    }
    // Stop (262..306, 10..36)
    if (lx >= 262 && lx <= 306 && ly >= 10 && ly <= 36) {
        cdPlaying_ = false;
        cdPaused_ = false;
        cdElapsedTicks_ = 0;
        cdNoteStep_ = 0;
        showToast("AppleCD Stopped.");
        return;
    }
    // Prev Track (214..258, 40..66)
    if (lx >= 214 && lx <= 258 && ly >= 40 && ly <= 66) {
        if (!cdDiscInserted_) return;
        cdTrackIdx_ = (cdTrackIdx_ + 4) % 5;
        cdElapsedTicks_ = 0;
        cdNoteStep_ = 0;
        if (cdPlaying_ && !cdPaused_) playAudioCDNote(cdTrackIdx_, cdNoteStep_++);
        return;
    }
    // Next Track (262..306, 40..66)
    if (lx >= 262 && lx <= 306 && ly >= 40 && ly <= 66) {
        if (!cdDiscInserted_) return;
        cdTrackIdx_ = (cdTrackIdx_ + 1) % 5;
        cdElapsedTicks_ = 0;
        cdNoteStep_ = 0;
        if (cdPlaying_ && !cdPaused_) playAudioCDNote(cdTrackIdx_, cdNoteStep_++);
        return;
    }
    // Shuffle / Repeat / Eject / Volume (y = 74..94)
    if (ly >= 74 && ly <= 94) {
        if (lx >= 10 && lx <= 72) {
            cdShuffle_ = !cdShuffle_;
            showToast(cdShuffle_ ? "AppleCD Shuffle ON." : "AppleCD Shuffle OFF.");
        } else if (lx >= 78 && lx <= 138) {
            cdRepeat_ = !cdRepeat_;
            showToast(cdRepeat_ ? "AppleCD Repeat ON." : "AppleCD Repeat OFF.");
        } else if (lx >= 144 && lx <= 206) {
            cdDiscInserted_ = !cdDiscInserted_;
            if (!cdDiscInserted_) {
                cdPlaying_ = false;
                cdPaused_ = false;
                cdElapsedTicks_ = 0;
                showToast("Audio CD ejected.");
            } else {
                showToast("Classic Mac Audio CD inserted (5 tracks).");
            }
        } else if (lx >= 214 && lx <= 232) {
            cdVolume_ = std::max(0, cdVolume_ - 1);
        } else if (lx >= 288 && lx <= 306) {
            cdVolume_ = std::min(7, cdVolume_ + 1);
        }
        return;
    }
    // Track quick buttons 1..5 (y = 118..142)
    if (ly >= 118 && ly <= 142 && cdDiscInserted_) {
        for (int t = 0; t < 5; ++t) {
            int tx0 = 10 + t * 59;
            if (lx >= tx0 && lx <= tx0 + 55) {
                cdTrackIdx_ = t;
                cdElapsedTicks_ = 0;
                cdNoteStep_ = 0;
                cdPlaying_ = true;
                cdPaused_ = false;
                playAudioCDNote(cdTrackIdx_, cdNoteStep_++);
                return;
            }
        }
    }
}

// =========================================================================
// Special -> Eject (Cmd+E) & Erase Disk...
// =========================================================================

int MacDesktop::selectedDiskTarget(bool& isStartupHD) const {
    isStartupHD = false;
    for (const auto& ic : desktopIcons_) {
        if (!ic.selected) continue;
        if (ic.iconKind == 0) { isStartupHD = true; return -1; }
        if (ic.iconKind == 2 && ic.volumeIndex >= 0 &&
            ic.volumeIndex < static_cast<int>(mountedVolumes_.size())) {
            return ic.volumeIndex;
        }
    }
    if (const DeskWindow* tw = activeWindow()) {
        if (tw->kind == DeskWinKind::FinderHD) { isStartupHD = true; return -1; }
        if (tw->kind == DeskWinKind::FinderVolume && tw->volumeIndex >= 0 &&
            tw->volumeIndex < static_cast<int>(mountedVolumes_.size())) {
            return tw->volumeIndex;
        }
    }
    return -1;
}

bool MacDesktop::ejectSelectedDisk() {
    bool isStartup = false;
    int volIdx = selectedDiskTarget(isStartup);
    if (isStartup) {
        showToast("Cannot eject startup disk 'Macintosh HD'.");
        return false;
    }
    if (volIdx < 0) {
        showToast("Select a mounted disk to eject.");
        return false;
    }
    ejectVolume(volIdx);
    return true;
}

bool MacDesktop::requestEraseSelectedDisk() {
    bool isStartup = false;
    int volIdx = selectedDiskTarget(isStartup);
    if (isStartup) {
        showToast("The startup disk 'Macintosh HD' cannot be erased.");
        return false;
    }
    if (volIdx < 0) {
        showToast("Select a mounted disk to erase.");
        return false;
    }
    pendingEraseVolIdx_ = volIdx;
    openOrFocusWindow(DeskWinKind::EraseDiskConfirm, "Erase Disk", defaultRectForKind(DeskWinKind::EraseDiskConfirm));
    return true;
}

void MacDesktop::confirmEraseDisk() {
    if (pendingEraseVolIdx_ >= 0 && pendingEraseVolIdx_ < static_cast<int>(mountedVolumes_.size())) {
        auto& mv = mountedVolumes_[static_cast<size_t>(pendingEraseVolIdx_)];
        std::string vname = mv.name;
        if (mv.isHostBacked) {
            showToast("Protected host folder '" + vname + "' was not erased on host OS.");
        } else {
            mv.files.clear();
            for (auto& w : windows_) {
                if (w.kind == DeskWinKind::FinderVolume && w.volumeIndex == pendingEraseVolIdx_) {
                    w.selectedItem = -1;
                    w.selectedItems.clear();
                    w.selectedAll = false;
                    w.scrollY = 0;
                    w.scrollX = 0;
                }
            }
            showToast("Erased disk '" + vname + "'.");
        }
    }
    pendingEraseVolIdx_ = -1;
    for (int i = static_cast<int>(windows_.size()) - 1; i >= 0; --i) {
        if (windows_[static_cast<size_t>(i)].kind == DeskWinKind::EraseDiskConfirm) {
            closeWindow(windows_[static_cast<size_t>(i)].id);
            break;
        }
    }
}

void MacDesktop::renderEraseDiskConfirm(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();
    qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Classic Mac OS Caution Triangle icon
    MacRect tri = {14, 14, 46, 46};
    if (qd_.colorMode()) qd_.fillRectRGB(tri, {255, 224, 92});
    else qd_.fillRect(tri, QuickDraw::PAT_LTGRAY);
    qd_.frameRect(tri);
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawCenteredString(tri, "!");

    std::string dname = "Untitled Disk";
    size_t fcount = 0;
    if (pendingEraseVolIdx_ >= 0 && pendingEraseVolIdx_ < static_cast<int>(mountedVolumes_.size())) {
        dname = mountedVolumes_[static_cast<size_t>(pendingEraseVolIdx_)].name;
        fcount = mountedVolumes_[static_cast<size_t>(pendingEraseVolIdx_)].files.size();
    }
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(58, 28, "Completely erase disk \"" + dname + "\"?");
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(58, 48, "All " + std::to_string(fcount) + " item(s) on this disk will be permanently");
    qd_.drawStringAt(58, 62, "removed. Startup volume Macintosh HD is protected.");

    qd_.drawButton({static_cast<int16_t>(height - 36), static_cast<int16_t>(width - 196),
                    static_cast<int16_t>(height - 12), static_cast<int16_t>(width - 114)}, "Cancel", false);
    qd_.drawButton({static_cast<int16_t>(height - 36), static_cast<int16_t>(width - 102),
                    static_cast<int16_t>(height - 12), static_cast<int16_t>(width - 14)}, "Erase", true);
}

void MacDesktop::handleEraseDiskConfirmClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();
    if (ly < height - 38 || ly > height - 10) return;
    if (lx >= width - 196 && lx <= width - 114) {
        pendingEraseVolIdx_ = -1;
        closeWindow(w.id);
    } else if (lx >= width - 102 && lx <= width - 14) {
        confirmEraseDisk();
    }
}

// =========================================================================
// Interactive Menu Bar Clock & Date & Time Formatting
// =========================================================================

std::string MacDesktop::formatMenuBarClock() const {
    static const char* kDays[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    static const char* kMonths[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                      "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    std::time_t now = std::time(nullptr);
    std::tm* lt = std::localtime(&now);
    if (!lt) return "12:00 PM";

    char buf[64];
    int dow = std::clamp(lt->tm_wday, 0, 6);
    int mon = std::clamp(lt->tm_mon, 0, 11);
    if (menuBarShowDate_) {
        if (dtShowDayOfWeek_) {
            std::snprintf(buf, sizeof(buf), "%s, %s %d, %d",
                          kDays[dow], kMonths[mon], lt->tm_mday, 1900 + lt->tm_year);
        } else {
            std::snprintf(buf, sizeof(buf), "%s %d, %d",
                          kMonths[mon], lt->tm_mday, 1900 + lt->tm_year);
        }
        return buf;
    }

    char sep = (dtFlashSeparators_ && ((frameCount_ / 30) & 1u)) ? ' ' : ':';
    std::string prefix = dtShowDayOfWeek_ ? (std::string(kDays[dow]) + " ") : "";
    if (dt24Hour_) {
        if (dtShowSeconds_) {
            std::snprintf(buf, sizeof(buf), "%s%02d%c%02d%c%02d",
                          prefix.c_str(), lt->tm_hour, sep, lt->tm_min, sep, lt->tm_sec);
        } else {
            std::snprintf(buf, sizeof(buf), "%s%02d%c%02d",
                          prefix.c_str(), lt->tm_hour, sep, lt->tm_min);
        }
    } else {
        int hr = lt->tm_hour % 12;
        if (hr == 0) hr = 12;
        const char* ampm = (lt->tm_hour >= 12) ? "PM" : "AM";
        if (dtShowSeconds_) {
            std::snprintf(buf, sizeof(buf), "%s%d%c%02d%c%02d %s",
                          prefix.c_str(), hr, sep, lt->tm_min, sep, lt->tm_sec, ampm);
        } else {
            std::snprintf(buf, sizeof(buf), "%s%d%c%02d %s",
                          prefix.c_str(), hr, sep, lt->tm_min, ampm);
        }
    }
    return buf;
}

MacRect MacDesktop::menuBarClockRect() const {
    int sw = qd_.screenWidth();
    std::string clk = formatMenuBarClock();
    int tw = BitmapFonts::stringWidth(FONT_CHICAGO, clk);
    int right = sw - 46;
    int left = std::max(268, right - tw - 4);
    return {0, static_cast<int16_t>(left), 19, static_cast<int16_t>(right)};
}

// =========================================================================
// Embedded MacWeb 7.5 Multi-Tab Browsing
// =========================================================================

static std::string deriveWebTabTitle(const std::string& pageTitle, const std::string& url) {
    if (!pageTitle.empty()) return pageTitle;
    if (url == "about:home" || url.empty()) return "Home";
    if (url == "about:jstest") return "JS Test";
    size_t pos = url.find("://");
    std::string host = (pos != std::string::npos) ? url.substr(pos + 3) : url;
    size_t sl = host.find('/');
    if (sl != std::string::npos && sl > 0) host = host.substr(0, sl);
    return host.empty() ? "Tab" : host;
}

void MacDesktop::syncActiveWebTabFromEngine() {
    if (webTabs_.empty()) {
        webTabs_.push_back(WebBrowserTab{"about:home", "Home", 0, {}});
        activeWebTab_ = 0;
    }
    activeWebTab_ = std::clamp(activeWebTab_, 0, static_cast<int>(webTabs_.size()) - 1);
    auto& tab = webTabs_[static_cast<size_t>(activeWebTab_)];
    const auto& web = tb_.webEngine();
    if (!web.currentUrl().empty()) {
        if (web.currentUrl() != tab.url) tab.customHtml.clear(); // Navigated away from generated page
        tab.url = web.currentUrl();
    }
    tab.title = deriveWebTabTitle(web.pageTitle(), tab.url);
    tab.scrollY = web.scrollY();
    noteWebHistoryVisit();
}

int MacDesktop::newWebTab(const std::string& url) {
    syncActiveWebTabFromEngine();
    if (webTabs_.size() >= 8) {
        showToast("Maximum of 8 MacWeb tabs reached.");
        return activeWebTab_;
    }
    std::string target = url.empty() ? "about:home" : url;
    WebBrowserTab nt;
    nt.url = target;
    nt.title = deriveWebTabTitle("", target);
    nt.scrollY = 0;
    webTabs_.push_back(std::move(nt));
    activeWebTab_ = static_cast<int>(webTabs_.size()) - 1;
    auto& web = tb_.webEngine();
    web.navigate(target);
    web.scrollTo(0);
    webUrlInput_ = web.currentUrl().empty() ? target : web.currentUrl();
    webUrlCursor_ = webUrlSelAnchor_ = webUrlInput_.size();
    syncActiveWebTabFromEngine();
    dirty_ = true;
    return activeWebTab_;
}

bool MacDesktop::switchWebTab(int index) {
    if (index < 0 || index >= static_cast<int>(webTabs_.size())) return false;
    syncActiveWebTabFromEngine();
    if (index == activeWebTab_) return true;
    activeWebTab_ = index;
    const auto tab = webTabs_[static_cast<size_t>(activeWebTab_)];
    auto& web = tb_.webEngine();
    if (!tab.customHtml.empty()) {
        web.loadHtml(tab.url, tab.customHtml, false);
        if (!webLastVp_.empty()) {
            web.render(webLastVp_);
        }
    } else if (web.currentUrl() != tab.url) {
        web.navigate(tab.url);
        if (!webLastVp_.empty()) {
            web.render(webLastVp_);
        }
    }
    web.scrollTo(tab.scrollY);
    webUrlInput_ = tab.url;
    webUrlCursor_ = webUrlSelAnchor_ = webUrlInput_.size();
    dirty_ = true;
    return true;
}

bool MacDesktop::closeWebTab(int index) {
    if (webTabs_.size() <= 1 || index < 0 || index >= static_cast<int>(webTabs_.size())) return false;
    syncActiveWebTabFromEngine();
    webClosedTabs_.push_back(webTabs_[static_cast<size_t>(index)]);
    if (webClosedTabs_.size() > 10) webClosedTabs_.erase(webClosedTabs_.begin());
    webTabs_.erase(webTabs_.begin() + index);
    if (activeWebTab_ >= static_cast<int>(webTabs_.size())) {
        activeWebTab_ = static_cast<int>(webTabs_.size()) - 1;
    } else if (index < activeWebTab_) {
        activeWebTab_--;
    }
    const auto tab = webTabs_[static_cast<size_t>(activeWebTab_)];
    auto& web = tb_.webEngine();
    if (!tab.customHtml.empty()) {
        web.loadHtml(tab.url, tab.customHtml, false);
        if (!webLastVp_.empty()) {
            web.render(webLastVp_);
        }
    } else if (web.currentUrl() != tab.url) {
        web.navigate(tab.url);
        if (!webLastVp_.empty()) {
            web.render(webLastVp_);
        }
    }
    web.scrollTo(tab.scrollY);
    webUrlInput_ = tab.url;
    webUrlCursor_ = webUrlSelAnchor_ = webUrlInput_.size();
    dirty_ = true;
    return true;
}

// =========================================================================
// Mac OS 7.5.5 Jigsaw Puzzle Desk Accessory
// =========================================================================

static RGBColor jigsawArtColor(int picIdx, int u, int v) {
    // Procedural 180x180 clean-room artwork for Classic Mac OS 7.5.5 Jigsaw Puzzle
    if (picIdx == 0) {
        // Classic World Map (Iconic Mac OS 7.5 Jigsaw Puzzle default!)
        RGBColor ocean = ((u % 30 == 0) || (v % 30 == 0)) ? RGBColor{52, 128, 186} : RGBColor{66, 152, 212};
        auto inEllipse = [&](int cx, int cy, int rx, int ry) {
            int dx = u - cx, dy = v - cy;
            return (dx * dx * ry * ry + dy * dy * rx * rx) <= (rx * rx * ry * ry);
        };
        bool land = inEllipse(42, 62, 26, 22)   // North America
                 || inEllipse(58, 122, 16, 30)  // South America
                 || inEllipse(66, 30, 12, 8)    // Greenland
                 || inEllipse(104, 52, 18, 14)  // Europe
                 || inEllipse(106, 102, 20, 28) // Africa
                 || inEllipse(142, 64, 30, 22)  // Asia
                 || inEllipse(152, 134, 16, 12);// Australia
        if (land) {
            return ((u + v) & 4) ? RGBColor{84, 178, 86} : RGBColor{104, 196, 98};
        }
        return ocean;
    }
    if (picIdx == 1) {
        // Rainbow Macintosh
        static const RGBColor kStripes[6] = {
            {96, 186, 68}, {248, 204, 38}, {244, 128, 36},
            {224, 54, 54}, {152, 68, 182}, {52, 132, 220}
        };
        RGBColor bg = kStripes[std::clamp(v / 30, 0, 5)];
        // Centered beige Macintosh Plus silhouette (u=52..128, v=34..146)
        if (u >= 52 && u <= 128 && v >= 34 && v <= 146) {
            if (u == 52 || u == 128 || v == 34 || v == 146) return {32, 32, 36};
            if (u >= 64 && u <= 116 && v >= 46 && v <= 96) {
                if (u == 64 || u == 116 || v == 46 || v == 96) return {32, 32, 36};
                // Happy Mac smile inside screen!
                if ((v >= 60 && v <= 66 && ((u >= 78 && u <= 82) || (u >= 98 && u <= 102))) ||
                    (v >= 78 && v <= 82 && u >= 80 && u <= 100)) {
                    return {24, 36, 62};
                }
                return {196, 222, 246};
            }
            if (v >= 112 && v <= 116 && u >= 92 && u <= 116) return {42, 42, 48}; // Floppy slot
            return {236, 228, 204}; // Warm Platinum beige
        }
        return bg;
    }
    // Pic 2: Geometric Sunset over mountains & lake
    if (v < 110) {
        int dx = u - 90, dy = v - 82;
        if (dx * dx + dy * dy <= 28 * 28) return {254, 214, 72}; // Golden sun
        if (v < 36) return {44, 48, 118};
        if (v < 72) return {146, 56, 134};
        return {234, 114, 64};
    }
    // Mountain peaks along horizon (v = 84..128)
    int m1 = 118 - std::max(0, 38 - std::abs(u - 48));
    int m2 = 118 - std::max(0, 44 - std::abs(u - 134));
    if (v >= std::min(m1, m2) && v <= 124) return {64, 44, 96};
    // Checkered lake reflection
    return (((u / 12) + (v / 8)) & 1) ? RGBColor{48, 84, 152} : RGBColor{84, 128, 194};
}

int MacDesktop::jigsawPlacedCount() const {
    int n = 0;
    for (const auto& p : jigsawPieces_) {
        if (p.placed) n++;
    }
    return n;
}

void MacDesktop::initJigsawPuzzle(int gridSize, int picIdx) {
    jigsawGrid_ = std::clamp(gridSize, 2, 4);
    jigsawPic_ = ((picIdx % 3) + 3) % 3;
    jigsawPieces_.clear();
    int total = jigsawGrid_ * jigsawGrid_;
    jigsawPieces_.reserve(static_cast<size_t>(total));
    jigsawDragPieceIdx_ = -1;
    jigsawSolved_ = false;

    int cell = 180 / jigsawGrid_;
    int idx = 0;
    for (int r = 0; r < jigsawGrid_; ++r) {
        for (int c = 0; c < jigsawGrid_; ++c) {
            JigsawPiece p;
            p.id = idx;
            p.targetRow = r;
            p.targetCol = c;
            // Deterministic scatter in right-side staging area (x=204..352, y=56..232)
            int s = (idx * 5 + 3) % total;
            int sc = s % std::max(2, jigsawGrid_ - 1);
            int sr = s / std::max(2, jigsawGrid_ - 1);
            p.x = std::clamp(206 + sc * std::max(24, (144 - cell) / std::max(1, jigsawGrid_ - 1)) + ((idx & 1) ? 8 : 0),
                             202, std::max(202, 356 - cell));
            p.y = std::clamp(58 + sr * std::max(22, (176 - cell) / std::max(1, total / 2)) + ((idx & 2) ? 6 : 0),
                             56, std::max(56, 236 - cell));
            p.placed = false;
            jigsawPieces_.push_back(p);
            idx++;
        }
    }
    dirty_ = true;
}

void MacDesktop::solveJigsawPuzzle() {
    int cell = 180 / std::max(2, jigsawGrid_);
    for (auto& p : jigsawPieces_) {
        p.x = 12 + p.targetCol * cell;
        p.y = 56 + p.targetRow * cell;
        p.placed = true;
    }
    jigsawDragPieceIdx_ = -1;
    jigsawSolved_ = true;
    if (auto* aud = tb_.audio()) aud->playStartupChime();
    showToast("Jigsaw Puzzle solved!");
    dirty_ = true;
}

void MacDesktop::renderJigsawPuzzle(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {222, 226, 238});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Top control strip (y = 0..48)
    auto drawBtn = [&](int x0, int y0, int x1, int y1, const char* lbl, bool activeBtn) {
        MacRect br = {static_cast<int16_t>(y0), static_cast<int16_t>(x0),
                      static_cast<int16_t>(y1), static_cast<int16_t>(x1)};
        if (qd_.colorMode()) {
            qd_.fillRectRGB(br, activeBtn ? RGBColor{172, 206, 248} : RGBColor{244, 246, 252});
        } else {
            qd_.fillRect(br, activeBtn ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        }
        qd_.frameRect(br);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = (!qd_.colorMode() && activeBtn) ? srcBic : srcOr;
        qd_.drawCenteredString(br, lbl);
        qd_.state().txMode = srcOr;
    };

    drawBtn(8,   4, 44,  22, "2x2", jigsawGrid_ == 2);
    drawBtn(48,  4, 84,  22, "3x3", jigsawGrid_ == 3);
    drawBtn(88,  4, 124, 22, "4x4", jigsawGrid_ == 4);
    drawBtn(138, 4, 222, 22, "New Puzzle", false);
    drawBtn(228, 4, 286, 22, "Solve", false);

    char cntBuf[24];
    std::snprintf(cntBuf, sizeof(cntBuf), "%d/%d", jigsawPlacedCount(), static_cast<int>(jigsawPieces_.size()));
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(300, 17, cntBuf);

    drawBtn(8,   26, 100, 44, "World Map",   jigsawPic_ == 0);
    drawBtn(106, 26, 210, 44, "Rainbow Mac", jigsawPic_ == 1);
    drawBtn(216, 26, 294, 44, "Sunset",      jigsawPic_ == 2);

    // Recessed puzzle board (12, 56, 192, 236)
    MacRect board = {56, 12, 236, 192};
    if (qd_.colorMode()) qd_.fillRectRGB(board, {194, 198, 214});
    else qd_.fillRect(board, QuickDraw::PAT_LTGRAY);
    qd_.frameRect(board);

    int cell = 180 / std::max(2, jigsawGrid_);
    if (qd_.colorMode()) qd_.setForeColor({158, 164, 184});
    for (int i = 1; i < jigsawGrid_; ++i) {
        qd_.moveTo(static_cast<int16_t>(12 + i * cell), 56);
        qd_.lineTo(static_cast<int16_t>(12 + i * cell), 236);
        qd_.moveTo(12, static_cast<int16_t>(56 + i * cell));
        qd_.lineTo(192, static_cast<int16_t>(56 + i * cell));
    }
    qd_.setForeColor({0, 0, 0});

    // Right staging tray outline
    MacRect tray = {56, 200, 236, static_cast<int16_t>(width - 10)};
    if (qd_.colorMode()) qd_.fillRectRGB(tray, {236, 238, 246});
    else qd_.fillRect(tray, QuickDraw::PAT_WHITE);
    qd_.frameRect(tray);

    auto drawPiece = [&](const JigsawPiece& p) {
        int u0 = p.targetCol * cell;
        int v0 = p.targetRow * cell;
        int step = 3; // Crisp 3x3 pixel blocks for snappy software rendering
        for (int dy = 0; dy < cell; dy += step) {
            int bh = std::min(step, cell - dy);
            for (int dx = 0; dx < cell; dx += step) {
                int bw = std::min(step, cell - dx);
                RGBColor c = jigsawArtColor(jigsawPic_, u0 + dx, v0 + dy);
                MacRect pr = {static_cast<int16_t>(p.y + dy), static_cast<int16_t>(p.x + dx),
                              static_cast<int16_t>(p.y + dy + bh), static_cast<int16_t>(p.x + dx + bw)};
                if (qd_.colorMode()) qd_.fillRectRGB(pr, c);
                else qd_.fillRect(pr, ((c.r + c.g + c.b) < 380) ? QuickDraw::PAT_GRAY : QuickDraw::PAT_WHITE);
            }
        }
        // Interlocking jigsaw tab knobs on right/bottom interior edges!
        int tabR = std::max(4, cell / 7);
        if (p.targetCol + 1 < jigsawGrid_ && ((p.targetRow + p.targetCol) & 1) == 0) {
            MacRect knob = {static_cast<int16_t>(p.y + cell / 2 - tabR), static_cast<int16_t>(p.x + cell - 1),
                            static_cast<int16_t>(p.y + cell / 2 + tabR), static_cast<int16_t>(p.x + cell + tabR)};
            RGBColor kc = jigsawArtColor(jigsawPic_, std::min(179, u0 + cell - 2), v0 + cell / 2);
            if (qd_.colorMode()) qd_.fillRectRGB(knob, kc);
            else qd_.fillRect(knob, QuickDraw::PAT_WHITE);
            qd_.frameRect(knob);
        }
        if (p.targetRow + 1 < jigsawGrid_ && ((p.targetRow + p.targetCol) & 1) == 1) {
            MacRect knob = {static_cast<int16_t>(p.y + cell - 1), static_cast<int16_t>(p.x + cell / 2 - tabR),
                            static_cast<int16_t>(p.y + cell + tabR), static_cast<int16_t>(p.x + cell / 2 + tabR)};
            RGBColor kc = jigsawArtColor(jigsawPic_, u0 + cell / 2, std::min(179, v0 + cell - 2));
            if (qd_.colorMode()) qd_.fillRectRGB(knob, kc);
            else qd_.fillRect(knob, QuickDraw::PAT_WHITE);
            qd_.frameRect(knob);
        }
        qd_.frameRect({static_cast<int16_t>(p.y), static_cast<int16_t>(p.x),
                       static_cast<int16_t>(p.y + cell), static_cast<int16_t>(p.x + cell)});
    };

    // Draw placed pieces first, then unplaced pieces on top!
    for (const auto& p : jigsawPieces_) {
        if (p.placed) drawPiece(p);
    }
    for (const auto& p : jigsawPieces_) {
        if (!p.placed) drawPiece(p);
    }

    // Bottom status banner
    MacRect footer = {244, 12, static_cast<int16_t>(height - 8), static_cast<int16_t>(width - 10)};
    if (jigsawSolved_) {
        if (qd_.colorMode()) qd_.fillRectRGB(footer, {196, 240, 206});
        else qd_.fillRect(footer, QuickDraw::PAT_WHITE);
        qd_.frameRect(footer);
        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawCenteredString(footer, "Puzzle Complete! Click 'New Puzzle' to play again.");
    } else {
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(14, static_cast<int16_t>(height - 16),
                         "Drag pieces onto the left board - pieces snap into place!");
    }
}

void MacDesktop::handleJigsawPuzzleDown(const DeskWindow& w, int lx, int ly) {
    (void)w;
    // Row 1 buttons (y = 4..22)
    if (ly >= 4 && ly <= 22) {
        if (lx >= 8 && lx <= 44)   { initJigsawPuzzle(2, jigsawPic_); return; }
        if (lx >= 48 && lx <= 84)  { initJigsawPuzzle(3, jigsawPic_); return; }
        if (lx >= 88 && lx <= 124) { initJigsawPuzzle(4, jigsawPic_); return; }
        if (lx >= 138 && lx <= 222){ initJigsawPuzzle(jigsawGrid_, jigsawPic_); return; }
        if (lx >= 228 && lx <= 286){ solveJigsawPuzzle(); return; }
        return;
    }
    // Row 2 picture presets (y = 26..44)
    if (ly >= 26 && ly <= 44) {
        if (lx >= 8 && lx <= 100)   { initJigsawPuzzle(jigsawGrid_, 0); return; }
        if (lx >= 106 && lx <= 210) { initJigsawPuzzle(jigsawGrid_, 1); return; }
        if (lx >= 216 && lx <= 294) { initJigsawPuzzle(jigsawGrid_, 2); return; }
        return;
    }

    // Hit-test unplaced pieces top-to-bottom
    int cell = 180 / std::max(2, jigsawGrid_);
    for (int i = static_cast<int>(jigsawPieces_.size()) - 1; i >= 0; --i) {
        const auto& p = jigsawPieces_[static_cast<size_t>(i)];
        if (p.placed) continue;
        if (lx >= p.x && lx <= p.x + cell && ly >= p.y && ly <= p.y + cell) {
            JigsawPiece picked = p;
            jigsawPieces_.erase(jigsawPieces_.begin() + i);
            jigsawPieces_.push_back(picked);
            jigsawDragPieceIdx_ = static_cast<int>(jigsawPieces_.size()) - 1;
            jigsawDragOffX_ = lx - picked.x;
            jigsawDragOffY_ = ly - picked.y;
            return;
        }
    }
}

void MacDesktop::handleJigsawPuzzleDrag(const DeskWindow& w, int lx, int ly) {
    if (jigsawDragPieceIdx_ < 0 || jigsawDragPieceIdx_ >= static_cast<int>(jigsawPieces_.size())) return;
    int cell = 180 / std::max(2, jigsawGrid_);
    auto& p = jigsawPieces_[static_cast<size_t>(jigsawDragPieceIdx_)];
    p.x = std::clamp(lx - jigsawDragOffX_, 4, std::max(4, w.rect.width() - cell - 6));
    p.y = std::clamp(ly - jigsawDragOffY_, 50, std::max(50, w.rect.height() - cell - 24));
}

void MacDesktop::handleJigsawPuzzleUp(const DeskWindow& w, int lx, int ly) {
    (void)w; (void)lx; (void)ly;
    if (jigsawDragPieceIdx_ < 0 || jigsawDragPieceIdx_ >= static_cast<int>(jigsawPieces_.size())) return;
    int cell = 180 / std::max(2, jigsawGrid_);
    auto& p = jigsawPieces_[static_cast<size_t>(jigsawDragPieceIdx_)];
    int targetX = 12 + p.targetCol * cell;
    int targetY = 56 + p.targetRow * cell;
    if (std::abs(p.x - targetX) <= 24 && std::abs(p.y - targetY) <= 24) {
        p.x = targetX;
        p.y = targetY;
        p.placed = true;
        if (auto* aud = tb_.audio()) aud->playTone(880.0f, 0.08f, 0.14f);
        if (jigsawPlacedCount() == static_cast<int>(jigsawPieces_.size())) {
            jigsawSolved_ = true;
            if (auto* aud = tb_.audio()) aud->playStartupChime();
            showToast("Jigsaw Puzzle complete!");
        }
    }
    jigsawDragPieceIdx_ = -1;
}

// =========================================================================
// Mac OS 7.5.5 1-Click Floating Launcher Palette
// =========================================================================

struct LauncherTileSpec {
    const char* label;
    const char* action;
    int iconKind; // 0=App, 1=Paint, 2=Doc, 3=PPC/68k, 4=Folder, 5=HD
};

static std::vector<LauncherTileSpec> launcherTilesForTab(int tab) {
    std::vector<LauncherTileSpec> out;
    out.reserve(6);
    if (tab == 0) { // Applications
        out.push_back({"MacWeb 7.5",     "web_os",       0});
        out.push_back({"SimpleText",     "teachtext",    2});
        out.push_back({"MacPaint",       "macpaint",     1});
        out.push_back({"Stickies",       "stickies",     2});
        out.push_back({"AppleCD Player", "cdplayer",     0});
        out.push_back({"Jigsaw Puzzle",  "jigsaw",       1});
    } else if (tab == 1) { // Internet
        out.push_back({"MacWeb 7.5",     "web_os",       0});
        out.push_back({"MacWeb (PPC)",   "ppc:browser",  3});
        out.push_back({"MacWeb (68k)",   "68k:browser",  3});
        out.push_back({"Chooser",        "chooser",      0});
    } else if (tab == 2) { // PowerPC
        out.push_back({"Graphing Calc",  "ppc:graphcalc",  3});
        out.push_back({"Mandelbrot",     "ppc:mandelbrot", 3});
        out.push_back({"QuickDraw PPC",  "ppc:quickdraw",  3});
        out.push_back({"MacWeb (PPC)",   "ppc:browser",    3});
        out.push_back({"Raytracer",      "ppc:raytrace",   3});
        out.push_back({"Synth (PPC)",    "ppc:synth",      3});
        out.push_back({"Life (PPC)",     "ppc:life",       3});
        out.push_back({"3D Solid (PPC)", "ppc:cube3d",     3});
        out.push_back({"Plasma & Fire",  "ppc:plasma",     3});
        out.push_back({"Particles",      "ppc:particles",  3});
        out.push_back({"3D Maze (PPC)",  "ppc:maze3d",     3});
    } else { // Utilities
        out.push_back({"Control Panels", "controlpanel", 0});
        out.push_back({"Extensions Mgr", "extmgr",       0});
        out.push_back({"Find File",      "findfile",     0});
        out.push_back({"System Folder",  "sysfolder",    4});
        out.push_back({"Calculator",     "calculator",   0});
        out.push_back({"Disk First Aid", "diskfirstaid", 0});
        out.push_back({"Map",            "map",          0});
        out.push_back({"Script Editor",  "scripteditor", 2});
        out.push_back({"System Profiler","sysprofiler",  0});
    }
    return out;
}

void MacDesktop::renderLauncher(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    // Classic Mac OS 7.5.5 Launcher brushed Platinum background
    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {212, 216, 228});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_LTGRAY);

    // Top Category Tabs bar (y = 6..28)
    static const char* kCatNames[4] = {"Applications", "Internet", "PowerPC", "Utilities"};
    int catW = (width - 20) / 4;
    for (int t = 0; t < 4; ++t) {
        int x0 = 8 + t * (catW + 1);
        MacRect cr = {6, static_cast<int16_t>(x0), 28, static_cast<int16_t>(x0 + catW - 2)};
        bool sel = (launcherTab_ == t);
        if (qd_.colorMode()) {
            qd_.fillRectRGB(cr, sel ? RGBColor{66, 114, 206} : RGBColor{236, 238, 246});
        } else {
            qd_.fillRect(cr, sel ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        }
        qd_.frameRoundRect(cr, 6, 6);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = sel ? srcBic : srcOr;
        qd_.drawCenteredString(cr, kCatNames[t]);
        qd_.state().txMode = srcOr;
    }

    // Recessed tile bay (y = 34..height-10)
    MacRect bay = {34, 8, static_cast<int16_t>(height - 8), static_cast<int16_t>(width - 8)};
    if (qd_.colorMode()) qd_.fillRectRGB(bay, {236, 238, 246});
    else qd_.fillRect(bay, QuickDraw::PAT_WHITE);
    qd_.frameRect(bay);

    auto tiles = launcherTilesForTab(launcherTab_);
    const int cols = 3;
    const int startX = 16;
    const int stepX = 114;
    const int tileW = 106;
    for (size_t i = 0; i < tiles.size(); ++i) {
        int col = static_cast<int>(i % cols);
        int row = static_cast<int>(i / cols);
        int tx = startX + col * stepX;
        int ty = 44 + row * 86;
        MacRect tr = {static_cast<int16_t>(ty), static_cast<int16_t>(tx),
                      static_cast<int16_t>(ty + 78), static_cast<int16_t>(tx + tileW)};
        if (qd_.colorMode()) qd_.fillRectRGB(tr, {246, 248, 254});
        else qd_.fillRect(tr, QuickDraw::PAT_WHITE);
        qd_.frameRoundRect(tr, 8, 8);

        int ik = tiles[i].iconKind;
        const char* const* art = (ik == 4) ? colorArtFolder()
                               : (ik == 3) ? colorArt68kChip()
                               : (ik == 1) ? colorArtPaintApp()
                               : (ik == 2) ? colorArtDocument()
                               : colorArtAppDiamond();
        const Icon32& bmp = (ik == 4) ? iconFolder()
                          : (ik == 3) ? icon68kChip()
                          : (ik == 1) ? iconPaintApp()
                          : (ik == 2) ? iconDocument()
                          : iconAppDiamond();
        if (qd_.colorMode()) qd_.drawColorIcon32(art, tx + 37, ty + 10);
        else qd_.drawIcon32(bmp.img, bmp.mask, tx + 37, ty + 10);

        qd_.state().txFont = FONT_GENEVA;
        qd_.drawCenteredString({static_cast<int16_t>(ty + 48), static_cast<int16_t>(tx + 2),
                                static_cast<int16_t>(ty + 72), static_cast<int16_t>(tx + tileW - 2)},
                               tiles[i].label);
    }
}

void MacDesktop::handleLauncherClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    if (ly >= 6 && ly <= 28) {
        int catW = (width - 20) / 4;
        for (int t = 0; t < 4; ++t) {
            int x0 = 8 + t * (catW + 1);
            if (lx >= x0 && lx <= x0 + catW - 2) {
                launcherTab_ = t;
                return;
            }
        }
        return;
    }

    auto tiles = launcherTilesForTab(launcherTab_);
    const int cols = 3;
    const int startX = 16;
    const int stepX = 114;
    const int tileW = 106;
    for (size_t i = 0; i < tiles.size(); ++i) {
        int col = static_cast<int>(i % cols);
        int row = static_cast<int>(i / cols);
        int tx = startX + col * stepX;
        int ty = 44 + row * 86;
        if (lx >= tx && lx <= tx + tileW && ly >= ty && ly <= ty + 78) {
            std::string act = tiles[i].action;
            if (act == "web_os") {
                webUrlInput_ = tb_.webEngine().currentUrl();
                openOrFocusWindow(DeskWinKind::WebBrowser, "MacWeb 7.5 (litehtml + QuickJS)", defaultRectForKind(DeskWinKind::WebBrowser));
            } else if (act == "teachtext") {
                openOrFocusWindow(DeskWinKind::TeachText, "SimpleText - " + textDocTitle_, defaultRectForKind(DeskWinKind::TeachText));
            } else if (act == "macpaint") {
                openOrFocusWindow(DeskWinKind::MacPaint, "MacPaint", {52, 66, 266, 412});
            } else if (act == "stickies") {
                openOrFocusWindow(DeskWinKind::Stickies, "Stickies", {96, 270, 244, 466});
            } else if (act == "cdplayer") {
                openOrFocusWindow(DeskWinKind::AudioCDPlayer, "AppleCD Audio Player", defaultRectForKind(DeskWinKind::AudioCDPlayer));
            } else if (act == "jigsaw") {
                openOrFocusWindow(DeskWinKind::JigsawPuzzle, "Jigsaw Puzzle", defaultRectForKind(DeskWinKind::JigsawPuzzle));
            } else if (act == "chooser") {
                openOrFocusWindow(DeskWinKind::Chooser, "Chooser", defaultRectForKind(DeskWinKind::Chooser));
            } else if (act == "controlpanel") {
                openOrFocusWindow(DeskWinKind::ControlPanel, "Control Panels", defaultRectForKind(DeskWinKind::ControlPanel));
            } else if (act == "extmgr") {
                openOrFocusWindow(DeskWinKind::ExtensionsManager, "Extensions Manager", defaultRectForKind(DeskWinKind::ExtensionsManager));
            } else if (act == "findfile") {
                openFindFile();
            } else if (act == "sysfolder") {
                openOrFocusWindow(DeskWinKind::SystemFolder, "System Folder", defaultRectForKind(DeskWinKind::SystemFolder));
            } else if (act == "calculator") {
                openOrFocusWindow(DeskWinKind::Calculator, "Calculator", defaultRectForKind(DeskWinKind::Calculator));
            } else if (act == "keycaps") {
                openOrFocusWindow(DeskWinKind::KeyCaps, "Key Caps", defaultRectForKind(DeskWinKind::KeyCaps));
            } else if (act == "diskfirstaid") {
                openOrFocusWindow(DeskWinKind::DiskFirstAid, "Disk First Aid", defaultRectForKind(DeskWinKind::DiskFirstAid));
            } else if (act == "map") {
                openOrFocusWindow(DeskWinKind::MapDA, "Map", defaultRectForKind(DeskWinKind::MapDA));
            } else if (act == "scripteditor") {
                openScriptEditor();
            } else if (act == "sysprofiler") {
                openSystemProfiler();
            } else if (act.rfind("ppc:", 0) == 0) {
                launchBuiltinPPCApp(act.substr(4));
            } else if (act.rfind("68k:", 0) == 0) {
                launchBuiltin68kApp(act.substr(4));
            }
            return;
        }
    }
}

// =========================================================================
// Embedded MacWeb 7.5 Reader Mode & Bookmarks Dropdown
// =========================================================================

bool MacDesktop::toggleWebReaderMode() {
    bool nowOn = tb_.webEngine().toggleReaderMode();
    showToast(nowOn ? "MacWeb Reader Mode enabled." : "MacWeb Reader Mode disabled.");
    dirty_ = true;
    return nowOn;
}

void MacDesktop::seedDefaultBookmarks() {
    webBookmarks_.clear();
    webBookmarks_.reserve(8);
    webBookmarks_.push_back({"MacWeb Home",          "about:home"});
    webBookmarks_.push_back({"QuickJS Demo",         "about:jstest"});
    webBookmarks_.push_back({"Macintosh Repository", "https://www.macintoshrepository.org/"});
}

void MacDesktop::addWebBookmark(const std::string& title, const std::string& url) {
    if (url.empty()) return;
    std::string cleanTitle = title.empty() ? deriveWebTabTitle("", url) : title;
    for (auto& bm : webBookmarks_) {
        if (bm.url == url) {
            bm.title = cleanTitle;
            dirty_ = true;
            return;
        }
    }
    webBookmarks_.push_back({cleanTitle, url});
    dirty_ = true;
}

bool MacDesktop::addCurrentWebBookmark() {
    const auto& web = tb_.webEngine();
    std::string url = web.currentUrl().empty() ? webUrlInput_ : web.currentUrl();
    if (url.empty()) return false;
    std::string rawTitle = web.pageTitle();
    if (rawTitle.rfind("Reader: ", 0) == 0 && rawTitle.size() > 8) {
        rawTitle = rawTitle.substr(8);
    }
    std::string title = deriveWebTabTitle(rawTitle, url);
    addWebBookmark(title, url);
    showToast("Bookmarked: " + title);
    return true;
}

void MacDesktop::setWebBookmarks(const std::vector<std::pair<std::string, std::string>>& items) {
    webBookmarks_.clear();
    webBookmarks_.reserve(items.size());
    for (const auto& kv : items) {
        if (!kv.second.empty()) {
            webBookmarks_.push_back({kv.first.empty() ? kv.second : kv.first, kv.second});
        }
    }
    dirty_ = true;
}

std::vector<std::pair<std::string, std::string>> MacDesktop::exportWebBookmarks() const {
    std::vector<std::pair<std::string, std::string>> out;
    out.reserve(webBookmarks_.size());
    for (const auto& bm : webBookmarks_) {
        out.emplace_back(bm.title, bm.url);
    }
    return out;
}

MacRect MacDesktop::webBookmarksDropdownRect() const {
    if (!webBookmarksOpen_) return {0, 0, 0, 0};
    const DeskWindow* wb = nullptr;
    for (int i = static_cast<int>(windows_.size()) - 1; i >= 0; --i) {
        if (windows_[static_cast<size_t>(i)].kind == DeskWinKind::WebBrowser &&
            windows_[static_cast<size_t>(i)].visible && !windows_[static_cast<size_t>(i)].shaded) {
            wb = &windows_[static_cast<size_t>(i)];
            break;
        }
    }
    if (!wb) return {0, 0, 0, 0};
    int popW = 196;
    for (const auto& bm : webBookmarks_) {
        popW = std::max(popW, std::min(300, BitmapFonts::stringWidth(FONT_CHICAGO, bm.title) + 28));
    }
    int totalH = 4 + 16 + 9 + static_cast<int>(webBookmarks_.size()) * 16 + 9 + 2 * 16;
    int left = std::clamp<int>(wb->rect.left + 301, 4, std::max(4, qd_.screenWidth() - popW - 4));
    int top = wb->rect.top + 20;
    return {static_cast<int16_t>(top), static_cast<int16_t>(left),
            static_cast<int16_t>(std::min(qd_.screenHeight() - 4, top + totalH)),
            static_cast<int16_t>(left + popW)};
}

void MacDesktop::renderWebBookmarksDropdown() {
    MacRect r = webBookmarksDropdownRect();
    if (r.empty()) return;

    qd_.resetClip();
    qd_.setOrigin(0, 0);
    qd_.penNormal();

    qd_.fillRect({static_cast<int16_t>(r.top + 2), r.right, static_cast<int16_t>(r.bottom + 2), static_cast<int16_t>(r.right + 2)}, QuickDraw::PAT_BLACK);
    qd_.fillRect({r.bottom, static_cast<int16_t>(r.left + 2), static_cast<int16_t>(r.bottom + 2), static_cast<int16_t>(r.right + 2)}, QuickDraw::PAT_BLACK);
    qd_.fillRect(r, QuickDraw::PAT_WHITE);
    qd_.frameRect(r);

    qd_.state().txFont = FONT_CHICAGO;
    int y = r.top + 2;
    auto drawRow = [&](int idx, const std::string& lbl) {
        MacRect ir = {static_cast<int16_t>(y), static_cast<int16_t>(r.left + 1),
                      static_cast<int16_t>(y + 16), static_cast<int16_t>(r.right - 1)};
        bool hov = (webBookmarkHover_ == idx);
        if (hov) {
            if (qd_.colorMode()) qd_.fillRectRGB(ir, {51, 102, 204});
            else qd_.fillRect(ir, QuickDraw::PAT_BLACK);
            qd_.state().txMode = srcBic;
        } else {
            qd_.state().txMode = srcOr;
        }
        std::string shown = lbl;
        int maxW = (r.right - r.left) - 18;
        while (shown.size() > 3 && BitmapFonts::stringWidth(FONT_CHICAGO, shown) > maxW) {
            shown.pop_back();
        }
        qd_.drawStringAt(static_cast<int16_t>(r.left + 10), static_cast<int16_t>(y + 12), shown);
        qd_.state().txMode = srcOr;
        y += 16;
    };

    drawRow(0, "+ Add Bookmark (Cmd+D)");
    qd_.fillRect({static_cast<int16_t>(y + 4), static_cast<int16_t>(r.left + 1),
                  static_cast<int16_t>(y + 5), static_cast<int16_t>(r.right - 1)}, QuickDraw::PAT_GRAY);
    y += 9;
    for (size_t i = 0; i < webBookmarks_.size(); ++i) {
        if (y + 16 > r.bottom) break;
        drawRow(static_cast<int>(i) + 2, webBookmarks_[i].title);
    }
    if (y + 9 + 32 <= r.bottom) {
        qd_.fillRect({static_cast<int16_t>(y + 4), static_cast<int16_t>(r.left + 1),
                      static_cast<int16_t>(y + 5), static_cast<int16_t>(r.right - 1)}, QuickDraw::PAT_GRAY);
        y += 9;
        drawRow(1000, "Cookies & Storage");
        drawRow(1001, "Export Bookmarks HTML");
    }
}

bool MacDesktop::handleWebBookmarksClick(int x, int y) {
    MacRect r = webBookmarksDropdownRect();
    if (r.empty() || !r.contains(x, y)) return false;

    int yy = r.top + 2;
    if (y >= yy && y < yy + 16) {
        webBookmarksOpen_ = false;
        webBookmarkHover_ = -1;
        addCurrentWebBookmark();
        return true;
    }
    yy += 16 + 9;
    for (size_t i = 0; i < webBookmarks_.size(); ++i) {
        if (y >= yy && y < yy + 16) {
            std::string url = webBookmarks_[i].url;
            webBookmarksOpen_ = false;
            webBookmarkHover_ = -1;
            tb_.webEngine().navigate(url);
            webUrlInput_ = url;
            webUrlCursor_ = webUrlSelAnchor_ = webUrlInput_.size();
            syncActiveWebTabFromEngine();
            showToast("Opened bookmark: " + webBookmarks_[i].title);
            return true;
        }
        yy += 16;
    }
    yy += 9; // bottom separator
    if (y >= yy && y < yy + 16) {
        webBookmarksOpen_ = false;
        webBookmarkHover_ = -1;
        openWebStorageInspector(true);
        return true;
    }
    yy += 16;
    if (y >= yy && y < yy + 16) {
        webBookmarksOpen_ = false;
        webBookmarkHover_ = -1;
        exportWebBookmarksToHD();
        return true;
    }
    webBookmarksOpen_ = false;
    webBookmarkHover_ = -1;
    return true;
}

// =========================================================================
// Mac OS 7.5.5 SimpleSound Alert Selector & 8-Key Synth Recorder
// =========================================================================

void MacDesktop::seedSimpleSounds() {
    simpleSounds_.clear();
    simpleSounds_.reserve(10);
    auto add = [&](const char* id, const char* name, std::initializer_list<float> notes) {
        AlertSoundEntry e;
        e.id = id;
        e.name = name;
        e.notesHz.assign(notes.begin(), notes.end());
        e.custom = false;
        simpleSounds_.push_back(std::move(e));
    };
    add("simple_beep", "Simple Beep", {750.0f});
    add("sosumi",      "Sosumi",      {587.33f, 1174.66f, 1760.0f});
    add("wild_eep",    "Wild Eep",    {620.0f, 1240.0f, 1660.0f});
    add("indigo",      "Indigo",      {392.00f, 493.88f, 587.33f, 783.99f});
    add("quack",       "Quack",       {330.0f, 495.0f, 660.0f});
    add("droplet",     "Droplet",     {880.0f, 1318.5f});
    add("chime",       "Chime",       {349.23f, 440.0f, 523.25f, 659.25f});
}

bool MacDesktop::addRecordedSoundToAlerts(const std::string& customName) {
    if (soundRecordedNotes_.empty()) {
        showToast("Record notes on the 8-key pad before adding to Alerts.");
        return false;
    }
    AlertSoundEntry e;
    e.id = "custom_" + std::to_string(customSoundSeq_);
    e.name = customName.empty() ? ("Custom Sound " + std::to_string(customSoundSeq_)) : customName;
    customSoundSeq_++;
    e.notesHz = soundRecordedNotes_;
    e.custom = true;
    simpleSounds_.push_back(std::move(e));
    simpleSoundSel_ = static_cast<int>(simpleSounds_.size()) - 1;
    alertSound_ = simpleSounds_.back().id;
    soundRecording_ = false;
    playAlertSound();
    showToast("Added '" + simpleSounds_.back().name + "' to Alert Sounds.");
    dirty_ = true;
    return true;
}

void MacDesktop::renderSimpleSound(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {226, 228, 240});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(12, 18, "Alert Sounds:");
    qd_.drawStringAt(182, 18, "Waveform Preview:");

    // Left Alert Sounds list (x=12..172, y=24..148)
    MacRect listR = {24, 12, 148, 172};
    qd_.fillRect(listR, QuickDraw::PAT_WHITE);
    qd_.frameRect(listR);
    int maxShow = 7;
    int startIdx = std::max(0, simpleSoundSel_ - maxShow + 1);
    qd_.state().txFont = FONT_GENEVA;
    for (int row = 0; row < maxShow; ++row) {
        int idx = startIdx + row;
        if (idx >= static_cast<int>(simpleSounds_.size())) break;
        const auto& s = simpleSounds_[static_cast<size_t>(idx)];
        int ry = 26 + row * 17;
        bool sel = (idx == simpleSoundSel_);
        MacRect rr = {static_cast<int16_t>(ry), 13, static_cast<int16_t>(ry + 17), 171};
        if (sel) {
            if (qd_.colorMode()) qd_.fillRectRGB(rr, {51, 102, 204});
            else qd_.fillRect(rr, QuickDraw::PAT_BLACK);
            qd_.state().txMode = srcBic;
        }
        if (s.id == alertSound_) {
            qd_.drawStringAt(16, static_cast<int16_t>(ry + 12), std::string(1, static_cast<char>(CHAR_CHECK_MARK)));
        }
        qd_.drawStringAt(28, static_cast<int16_t>(ry + 12), s.name);
        qd_.state().txMode = srcOr;
    }

    // Top-right Live Waveform Oscilloscope (x=182..372, y=24..114)
    MacRect scope = {24, 182, 114, 372};
    if (qd_.colorMode()) qd_.fillRectRGB(scope, {22, 46, 38});
    else qd_.fillRect(scope, QuickDraw::PAT_BLACK);
    qd_.frameRect(scope);

    // Center zero line
    int midY = (scope.top + scope.bottom) / 2;
    if (qd_.colorMode()) qd_.setForeColor({46, 86, 70});
    qd_.moveTo(static_cast<int16_t>(scope.left + 2), static_cast<int16_t>(midY));
    qd_.lineTo(static_cast<int16_t>(scope.right - 2), static_cast<int16_t>(midY));

    // Synthesized waveform plot from active sound's harmonic frequencies
    std::vector<float> freqs = {587.33f};
    if (soundRecording_ && !soundRecordedNotes_.empty()) {
        freqs = soundRecordedNotes_;
    } else if (simpleSoundSel_ >= 0 && simpleSoundSel_ < static_cast<int>(simpleSounds_.size())) {
        freqs = simpleSounds_[static_cast<size_t>(simpleSoundSel_)].notesHz;
    }
    if (qd_.colorMode()) qd_.setForeColor({132, 244, 172});
    int sw = scope.width() - 8;
    int prevX = scope.left + 4;
    int prevY = midY;
    for (int px = 0; px < sw; ++px) {
        float t = static_cast<float>(px) / static_cast<float>(std::max(1, sw));
        float env = std::sin(t * 3.1415926f) * (1.0f - 0.35f * t);
        float sample = 0.0f;
        for (size_t k = 0; k < std::min<size_t>(freqs.size(), 4u); ++k) {
            float cyc = (freqs[k] / 140.0f) * 6.283185f;
            sample += std::sin(t * cyc + static_cast<float>(k) * 0.7f);
        }
        sample /= static_cast<float>(std::max<size_t>(1u, std::min<size_t>(freqs.size(), 4u)));
        int gx = scope.left + 4 + px;
        int gy = std::clamp(midY - static_cast<int>(sample * env * 34.0f),
                            static_cast<int>(scope.top + 4), static_cast<int>(scope.bottom - 4));
        if (px > 0) {
            if (qd_.colorMode()) {
                qd_.moveTo(static_cast<int16_t>(prevX), static_cast<int16_t>(prevY));
                qd_.lineTo(static_cast<int16_t>(gx), static_cast<int16_t>(gy));
            } else {
                qd_.plotPixelLocal(gx, gy, QuickDraw::PAT_WHITE, patCopy);
            }
        }
        prevX = gx;
        prevY = gy;
    }
    qd_.setForeColor({0, 0, 0});

    // Right action buttons (y=122..144)
    auto drawBtn = [&](int x0, int y0, int x1, int y1, const char* lbl, bool lit, bool redLit = false) {
        MacRect br = {static_cast<int16_t>(y0), static_cast<int16_t>(x0),
                      static_cast<int16_t>(y1), static_cast<int16_t>(x1)};
        if (qd_.colorMode()) {
            qd_.fillRectRGB(br, redLit ? RGBColor{242, 136, 136}
                                       : (lit ? RGBColor{174, 208, 248} : RGBColor{244, 246, 252}));
        } else {
            qd_.fillRect(br, (lit || redLit) ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        }
        qd_.frameRoundRect(br, 6, 6);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = (!qd_.colorMode() && (lit || redLit)) ? srcBic : srcOr;
        qd_.drawCenteredString(br, lbl);
        qd_.state().txMode = srcOr;
    };
    drawBtn(182, 122, 236, 144, "Play", false);
    drawBtn(242, 122, 314, 144, "Set Alert", false);
    drawBtn(320, 122, 372, 144, "Remove", false);

    // Bottom Mini 8-Key Synth Recorder (C4..C5)
    qd_.moveTo(10, 154); qd_.lineTo(static_cast<int16_t>(width - 10), 154);
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(12, 170, "8-Key Synth Pad (C4..C5):");
    qd_.state().txFont = FONT_GENEVA;
    char recBuf[48];
    std::snprintf(recBuf, sizeof(recBuf), soundRecording_ ? "REC: %u notes" : "Buffer: %u notes",
                  static_cast<unsigned>(soundRecordedNotes_.size()));
    if (soundRecording_ && qd_.colorMode()) qd_.setForeColor({188, 32, 32});
    qd_.drawStringAt(262, 169, recBuf);
    qd_.setForeColor({0, 0, 0});

    static const char* kKeyNames[8] = {"C4", "D4", "E4", "F4", "G4", "A4", "B4", "C5"};
    for (int k = 0; k < 8; ++k) {
        int kx = 12 + k * 45;
        MacRect kr = {178, static_cast<int16_t>(kx), 232, static_cast<int16_t>(kx + 42)};
        bool flash = (soundLastKeyIdx_ == k);
        if (qd_.colorMode()) qd_.fillRectRGB(kr, flash ? RGBColor{166, 206, 250} : RGBColor{252, 252, 255});
        else qd_.fillRect(kr, flash ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        qd_.frameRect(kr);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = (!qd_.colorMode() && flash) ? srcBic : srcOr;
        qd_.drawCenteredString({212, static_cast<int16_t>(kx), 230, static_cast<int16_t>(kx + 42)}, kKeyNames[k]);
        qd_.state().txMode = srcOr;
    }

    // Recorder transport buttons (y=242..266)
    drawBtn(12,  242, 84,  266, soundRecording_ ? "Rec..." : "Record", false, soundRecording_);
    drawBtn(90,  242, 146, 266, "Stop", false);
    drawBtn(152, 242, 230, 266, "Play Rec", false);
    drawBtn(236, 242, 372, 266, "Add to Alerts", !soundRecordedNotes_.empty());
}

void MacDesktop::handleSimpleSoundClick(const DeskWindow& w, int lx, int ly) {
    (void)w;
    // Left Alert Sounds list (x=12..172, y=26..145)
    if (lx >= 12 && lx <= 172 && ly >= 26 && ly <= 145) {
        int maxShow = 7;
        int startIdx = std::max(0, simpleSoundSel_ - maxShow + 1);
        int row = (ly - 26) / 17;
        int idx = startIdx + row;
        if (idx >= 0 && idx < static_cast<int>(simpleSounds_.size())) {
            simpleSoundSel_ = idx;
            setAlertSound(simpleSounds_[static_cast<size_t>(idx)].id);
            playAlertSound();
        }
        return;
    }
    // Right action buttons (y=122..144)
    if (ly >= 122 && ly <= 144) {
        if (lx >= 182 && lx <= 236) {
            if (simpleSoundSel_ >= 0 && simpleSoundSel_ < static_cast<int>(simpleSounds_.size())) {
                std::string prev = alertSound_;
                alertSound_ = simpleSounds_[static_cast<size_t>(simpleSoundSel_)].id;
                playAlertSound();
                alertSound_ = prev;
            }
        } else if (lx >= 242 && lx <= 314) {
            if (simpleSoundSel_ >= 0 && simpleSoundSel_ < static_cast<int>(simpleSounds_.size())) {
                setAlertSound(simpleSounds_[static_cast<size_t>(simpleSoundSel_)].id);
                playAlertSound();
                showToast("Alert sound set to " + simpleSounds_[static_cast<size_t>(simpleSoundSel_)].name + ".");
            }
        } else if (lx >= 320 && lx <= 372) {
            if (simpleSoundSel_ >= 0 && simpleSoundSel_ < static_cast<int>(simpleSounds_.size()) &&
                simpleSounds_[static_cast<size_t>(simpleSoundSel_)].custom) {
                std::string rmName = simpleSounds_[static_cast<size_t>(simpleSoundSel_)].name;
                simpleSounds_.erase(simpleSounds_.begin() + simpleSoundSel_);
                simpleSoundSel_ = std::max(0, simpleSoundSel_ - 1);
                if (simpleSoundSel_ < static_cast<int>(simpleSounds_.size())) {
                    alertSound_ = simpleSounds_[static_cast<size_t>(simpleSoundSel_)].id;
                }
                showToast("Removed custom sound '" + rmName + "'.");
            } else {
                showToast("Built-in System 7.5.5 sounds cannot be removed.");
            }
        }
        return;
    }
    // 8-Key Synth Pad (y=178..232, x=12 + k*45)
    if (ly >= 178 && ly <= 232) {
        static const float kKeyFreqs[8] = {261.63f, 293.66f, 329.63f, 349.23f, 392.00f, 440.00f, 493.88f, 523.25f};
        for (int k = 0; k < 8; ++k) {
            int kx = 12 + k * 45;
            if (lx >= kx && lx <= kx + 42) {
                soundLastKeyIdx_ = k;
                soundKeyFlashTimer_ = 12;
                if (auto* aud = tb_.audio()) aud->playTone(kKeyFreqs[k], 0.16f, 0.22f);
                if (soundRecording_ && soundRecordedNotes_.size() < 16) {
                    soundRecordedNotes_.push_back(kKeyFreqs[k]);
                }
                return;
            }
        }
        return;
    }
    // Recorder transport (y=242..266)
    if (ly >= 242 && ly <= 266) {
        if (lx >= 12 && lx <= 84) {
            soundRecording_ = true;
            soundRecordedNotes_.clear();
            showToast("Recording... Tap C4..C5 synth keys!");
        } else if (lx >= 90 && lx <= 146) {
            soundRecording_ = false;
            showToast("Recording stopped (" + std::to_string(soundRecordedNotes_.size()) + " notes).");
        } else if (lx >= 152 && lx <= 230) {
            if (auto* aud = tb_.audio()) {
                for (size_t i = 0; i < std::min<size_t>(soundRecordedNotes_.size(), 8u); ++i) {
                    aud->playTone(soundRecordedNotes_[i], 0.14f, 0.20f);
                }
            }
            if (onBeep && !soundRecordedNotes_.empty()) onBeep();
        } else if (lx >= 236 && lx <= 372) {
            addRecordedSoundToAlerts();
        }
    }
}

// =========================================================================
// Mac OS 7.5.5 Disk First Aid HFS Volume Verifier & Repair Utility
// =========================================================================

void MacDesktop::runDiskFirstAid(bool repair) {
    dfaLog_.clear();
    dfaLogScroll_ = 0;

    int totalVols = 1 + static_cast<int>(mountedVolumes_.size());
    dfaSelectedVol_ = std::clamp(dfaSelectedVol_, 0, std::max(0, totalVols - 1));

    if (dfaSelectedVol_ == 0) {
        // Real recursive MacVFS catalog inspection on Macintosh HD!
        int vfsDirs = 0;
        int vfsFiles = 0;
        int vfsForks = 0;
        uint64_t totalBytes = 0;

        std::vector<int32_t> stack;
        stack.push_back(MacVFS::ROOT_DIR_ID);
        std::unordered_set<int32_t> visited;
        while (!stack.empty()) {
            int32_t dirId = stack.back();
            stack.pop_back();
            if (!visited.insert(dirId).second) continue;
            auto children = tb_.vfs().listChildren(dirId);
            for (const auto* node : children) {
                if (!node) continue;
                if (node->isDir) {
                    vfsDirs++;
                    stack.push_back(node->id);
                } else {
                    vfsFiles++;
                    if (!node->dataFork.empty()) { vfsForks++; totalBytes += node->dataFork.size(); }
                    size_t rSz = !node->resFork.empty() ? node->resFork.size() : node->resForkSizeHint;
                    if (rSz > 0) { vfsForks++; totalBytes += rSz; }
                }
            }
        }
        for (const auto& item : hdItems_) {
            if (item.isFolder) vfsDirs++;
            else { vfsFiles++; vfsForks++; totalBytes += item.sizeBytes; }
        }
        uint64_t totalKB = std::max<uint64_t>(1, (totalBytes + 1023u) / 1024u);

        dfaLog_.push_back(repair ? "Checking & Repairing \"Macintosh HD\"..." : "Verifying volume \"Macintosh HD\"...");
        dfaLog_.push_back("Checking Extents B-Tree... OK");
        dfaLog_.push_back("Checking Catalog B-Tree... OK");
        dfaLog_.push_back("Checking Catalog Hierarchy... (" + std::to_string(vfsDirs) + " folders, " +
                          std::to_string(vfsFiles) + " files, " + std::to_string(vfsForks) + " forks)");
        dfaLog_.push_back("Checking Volume Bit Map... (" + formatWithCommas(totalKB) + " KB allocated)");
        dfaLog_.push_back("Checking Volume Info & Desktop Database... OK");
        if (repair) {
            repositionDesktopIconsForScreen();
            dfaLog_.push_back("Rebuilt Desktop catalog indices & verified Master Directory Block.");
            dfaStatus_ = "Repaired OK";
            showToast("Disk First Aid: Macintosh HD repaired cleanly.");
        } else {
            dfaStatus_ = "Verified OK";
            showToast("Disk First Aid: Macintosh HD appears to be OK.");
        }
        dfaLog_.push_back("The volume \"Macintosh HD\" appears to be OK.");
    } else {
        int volIdx = dfaSelectedVol_ - 1;
        auto& mv = mountedVolumes_[static_cast<size_t>(volIdx)];
        if (repair && mv.isHostBacked) {
            std::string err;
            HostVolume::refresh(mv, err);
        }
        int dirs = 0, files = 0, forks = 0;
        uint64_t bytes = 0;
        for (const auto& f : mv.files) {
            if (f.isFolder) {
                dirs++;
            } else {
                files++;
                if (!f.dataFork.empty()) { forks++; bytes += f.dataFork.size(); }
                if (!f.resourceFork.empty()) { forks++; bytes += f.resourceFork.size(); }
            }
        }
        uint64_t kb = std::max<uint64_t>(1, (bytes + 1023u) / 1024u);

        dfaLog_.push_back((repair ? "Checking & Repairing \"" : "Verifying volume \"") + mv.name + "\"...");
        dfaLog_.push_back("Volume Format: " + mv.format + (mv.isHostBacked ? " (Host Shared Folder)" : " (HFS/MFS Image)"));
        dfaLog_.push_back("Checking Extents B-Tree... OK");
        dfaLog_.push_back("Checking Catalog B-Tree... OK");
        dfaLog_.push_back("Checking Catalog Hierarchy... (" + std::to_string(dirs) + " folders, " +
                          std::to_string(files) + " files, " + std::to_string(forks) + " forks)");
        dfaLog_.push_back("Checking Allocation Blocks... (" + formatWithCommas(kb) + " KB verified)");
        if (repair) {
            dfaLog_.push_back("Verified fork integrity & refreshed volume directory cache.");
            dfaStatus_ = "Repaired OK";
            showToast("Disk First Aid: " + mv.name + " repaired cleanly.");
        } else {
            dfaStatus_ = "Verified OK";
            showToast("Disk First Aid: " + mv.name + " appears to be OK.");
        }
        dfaLog_.push_back("The volume \"" + mv.name + "\" appears to be OK.");
    }
    dirty_ = true;
}

void MacDesktop::renderDiskFirstAid(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {226, 228, 240});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(12, 16, "Click a volume to verify or repair its HFS catalog & forks:");

    // Volume icon selection strip (x=12..width-12, y=24..88)
    MacRect volBay = {24, 12, 88, static_cast<int16_t>(width - 12)};
    qd_.fillRect(volBay, QuickDraw::PAT_WHITE);
    qd_.frameRect(volBay);

    int totalVols = 1 + static_cast<int>(mountedVolumes_.size());
    dfaSelectedVol_ = std::clamp(dfaSelectedVol_, 0, std::max(0, totalVols - 1));
    for (int i = 0; i < totalVols && i < 4; ++i) {
        int vx = 20 + i * 96;
        bool sel = (i == dfaSelectedVol_);
        std::string vname = (i == 0) ? "Macintosh HD" : mountedVolumes_[static_cast<size_t>(i - 1)].name;
        if (vname.size() > 14) vname = vname.substr(0, 13) + ".";

        MacRect card = {28, static_cast<int16_t>(vx), 84, static_cast<int16_t>(vx + 88)};
        if (sel) {
            if (qd_.colorMode()) qd_.fillRectRGB(card, {212, 226, 250});
            else qd_.fillRect(card, QuickDraw::PAT_LTGRAY);
            qd_.frameRect(card);
        }
        const char* const* art = (i == 0) ? colorArtHardDisk() : colorArtFloppy();
        const Icon32& bmp = (i == 0) ? iconHardDisk() : iconFloppy();
        if (qd_.colorMode()) qd_.drawColorIcon32(art, vx + 28, 32, sel);
        else qd_.drawIcon32(bmp.img, bmp.mask, vx + 28, 32, sel);

        qd_.state().txFont = FONT_GENEVA;
        qd_.drawCenteredString({66, static_cast<int16_t>(vx + 2), 82, static_cast<int16_t>(vx + 86)}, vname);
    }

    // Action buttons (y=96..118)
    qd_.drawButton({96, 12, 118, 106}, "Verify", true);
    qd_.drawButton({96, 114, 118, 208}, "Repair", false);
    qd_.drawButton({96, 216, 118, 298}, "Clear Log", false);

    MacRect pill = {97, 306, 117, static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) {
        bool ok = (dfaStatus_.find("OK") != std::string::npos);
        qd_.fillRectRGB(pill, ok ? RGBColor{198, 240, 208} : RGBColor{240, 242, 248});
    } else {
        qd_.fillRect(pill, QuickDraw::PAT_WHITE);
    }
    qd_.frameRect(pill);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawCenteredString(pill, dfaStatus_);

    // Scrolling HFS diagnostic log pane (x=12..width-12, y=126..height-12)
    MacRect logR = {126, 12, static_cast<int16_t>(height - 12), static_cast<int16_t>(width - 12)};
    qd_.fillRect(logR, QuickDraw::PAT_WHITE);
    qd_.frameRect(logR);

    qd_.state().txFont = FONT_MONACO;
    if (dfaLog_.empty()) {
        qd_.drawStringAt(20, 144, "Disk First Aid 7.5.5 ready.");
        qd_.drawStringAt(20, 160, "Click Verify or Repair to inspect volume catalog.");
    } else {
        int lineH = 15;
        int maxLines = std::max(1, (logR.height() - 12) / lineH);
        int start = std::max(0, static_cast<int>(dfaLog_.size()) - maxLines);
        for (int i = 0; i < maxLines && (start + i) < static_cast<int>(dfaLog_.size()); ++i) {
            std::string ln = dfaLog_[static_cast<size_t>(start + i)];
            int maxPx = logR.width() - 14;
            while (ln.size() > 4 && BitmapFonts::stringWidth(FONT_MONACO, ln) > maxPx) {
                ln.pop_back();
            }
            if (ln.find("appears to be OK") != std::string::npos && qd_.colorMode()) {
                qd_.setForeColor({24, 116, 52});
            }
            qd_.drawStringAt(18, static_cast<int16_t>(142 + i * lineH), ln);
            qd_.setForeColor({0, 0, 0});
        }
    }
}

void MacDesktop::handleDiskFirstAidClick(const DeskWindow& w, int lx, int ly) {
    (void)w;
    // Volume icon selection strip (y=24..88)
    if (ly >= 24 && ly <= 88) {
        int totalVols = 1 + static_cast<int>(mountedVolumes_.size());
        for (int i = 0; i < totalVols && i < 4; ++i) {
            int vx = 20 + i * 96;
            if (lx >= vx && lx <= vx + 88) {
                dfaSelectedVol_ = i;
                return;
            }
        }
        return;
    }
    // Action buttons (y=96..118)
    if (ly >= 96 && ly <= 118) {
        if (lx >= 12 && lx <= 106) {
            runDiskFirstAid(false);
        } else if (lx >= 114 && lx <= 208) {
            runDiskFirstAid(true);
        } else if (lx >= 216 && lx <= 298) {
            dfaLog_.clear();
            dfaStatus_ = "Ready";
        }
    }
}

// =========================================================================
// Embedded MacWeb 7.5 View Page Source (Cmd+U), Page Info (Cmd+I) & History
// =========================================================================

void MacDesktop::noteWebHistoryVisit() {
    const auto& web = tb_.webEngine();
    const std::string& url = web.currentUrl();
    if (url.empty() || url.rfind("view-source:", 0) == 0 || url.rfind("about:pageinfo", 0) == 0 || url == "about:storage") return;
    std::string title = web.pageTitle();
    if (title.rfind("Reader: ", 0) == 0 && title.size() > 8) title = title.substr(8);
    title = deriveWebTabTitle(title == url ? std::string() : title, url);

    if (!webHistory_.empty() && webHistory_.front().url == url) {
        if (webHistory_.front().title != title) {
            webHistory_.front().title = title;
            dirty_ = true;
        }
        return;
    }
    webHistory_.erase(std::remove_if(webHistory_.begin(), webHistory_.end(),
                                     [&](const WebBookmark& h) { return h.url == url; }),
                      webHistory_.end());
    webHistory_.insert(webHistory_.begin(), WebBookmark{title, url});
    if (webHistory_.size() > 15) webHistory_.resize(15);
    dirty_ = true;
}

bool MacDesktop::openWebGeneratedTab(const std::string& url, const std::string& html) {
    syncActiveWebTabFromEngine();
    if (webTabs_.size() >= 8) {
        showToast("Maximum of 8 MacWeb tabs reached.");
        return false;
    }
    WebBrowserTab nt;
    nt.url = url;
    nt.customHtml = html;
    nt.scrollY = 0;
    webTabs_.push_back(std::move(nt));
    activeWebTab_ = static_cast<int>(webTabs_.size()) - 1;

    auto& web = tb_.webEngine();
    web.loadHtml(url, html, false);
    if (!webLastVp_.empty()) {
        web.render(webLastVp_);
    }
    web.scrollTo(0);
    webUrlFocused_ = false;
    webFindFocused_ = false;
    webBookmarksOpen_ = false;
    webHistoryOpen_ = false;
    webUrlInput_ = url;
    webUrlCursor_ = webUrlSelAnchor_ = webUrlInput_.size();
    syncActiveWebTabFromEngine();
    dirty_ = true;
    return true;
}

bool MacDesktop::openWebViewSource() {
    auto& web = tb_.webEngine();
    std::string src = web.currentUrl();
    if (src.rfind("view-source:", 0) == 0 || src.rfind("about:pageinfo", 0) == 0 || src == "about:storage") {
        showToast("Page source is not available for generated pages.");
        return false;
    }
    std::string html = web.buildViewSourceHtml();
    bool ok = openWebGeneratedTab("view-source:" + src, html);
    if (ok) showToast("View Page Source: " + src);
    return ok;
}

bool MacDesktop::openWebPageInfo() {
    auto& web = tb_.webEngine();
    std::string src = web.currentUrl();
    if (src.rfind("view-source:", 0) == 0 || src.rfind("about:pageinfo", 0) == 0 || src == "about:storage") {
        showToast("Page Info is not available for generated pages.");
        return false;
    }
    std::string html = web.buildPageInfoHtml();
    bool ok = openWebGeneratedTab("about:pageinfo?" + src, html);
    if (ok) showToast("Page Info: " + src);
    return ok;
}

MacRect MacDesktop::webHistoryDropdownRect() const {
    if (!webHistoryOpen_) return {0, 0, 0, 0};
    const DeskWindow* wb = nullptr;
    for (int i = static_cast<int>(windows_.size()) - 1; i >= 0; --i) {
        const auto& cw = windows_[static_cast<size_t>(i)];
        if (cw.kind == DeskWinKind::WebBrowser && cw.visible && !cw.shaded) {
            wb = &cw;
            break;
        }
    }
    if (!wb) return {0, 0, 0, 0};
    int popW = 220;
    size_t shown = std::min<size_t>(webHistory_.size(), 12u);
    for (size_t i = 0; i < shown; ++i) {
        popW = std::max(popW, std::min(320, BitmapFonts::stringWidth(FONT_CHICAGO, webHistory_[i].title) + 28));
    }
    int rows = std::max<int>(1, static_cast<int>(shown));
    int totalH = 4 + rows * 16 + 9 + 16;
    int left = std::clamp<int>(wb->rect.left + 379, 4, std::max(4, qd_.screenWidth() - popW - 4));
    int top = wb->rect.top + 20;
    return {static_cast<int16_t>(top), static_cast<int16_t>(left),
            static_cast<int16_t>(std::min(qd_.screenHeight() - 4, top + totalH)),
            static_cast<int16_t>(left + popW)};
}

int MacDesktop::webHistoryItemAt(int x, int y) const {
    MacRect r = webHistoryDropdownRect();
    if (r.empty() || !r.contains(x, y)) return -1;
    size_t shown = std::min<size_t>(webHistory_.size(), 12u);
    int yy = r.top + 2;
    for (size_t i = 0; i < shown; ++i) {
        if (y >= yy && y < yy + 16) return static_cast<int>(i);
        yy += 16;
    }
    if (shown == 0) yy += 16; // "(No pages visited yet)" placeholder row
    yy += 9;                  // Separator
    if (y >= yy && y < yy + 16) return 1000; // "Clear History"
    return -1;
}

void MacDesktop::renderWebHistoryDropdown() {
    MacRect r = webHistoryDropdownRect();
    if (r.empty()) return;

    qd_.resetClip();
    qd_.setOrigin(0, 0);
    qd_.penNormal();

    qd_.fillRect({static_cast<int16_t>(r.top + 2), r.right, static_cast<int16_t>(r.bottom + 2), static_cast<int16_t>(r.right + 2)}, QuickDraw::PAT_BLACK);
    qd_.fillRect({r.bottom, static_cast<int16_t>(r.left + 2), static_cast<int16_t>(r.bottom + 2), static_cast<int16_t>(r.right + 2)}, QuickDraw::PAT_BLACK);
    qd_.fillRect(r, QuickDraw::PAT_WHITE);
    qd_.frameRect(r);

    qd_.state().txFont = FONT_CHICAGO;
    int y = r.top + 2;
    auto drawRow = [&](int idx, const std::string& lbl, bool enabled) {
        MacRect ir = {static_cast<int16_t>(y), static_cast<int16_t>(r.left + 1),
                      static_cast<int16_t>(y + 16), static_cast<int16_t>(r.right - 1)};
        bool hov = enabled && (webHistoryHover_ == idx);
        if (hov) {
            if (qd_.colorMode()) qd_.fillRectRGB(ir, {51, 102, 204});
            else qd_.fillRect(ir, QuickDraw::PAT_BLACK);
            qd_.state().txMode = srcBic;
        } else {
            qd_.state().txMode = srcOr;
            if (!enabled && qd_.colorMode()) qd_.setForeColor({140, 140, 150});
        }
        std::string shownLbl = lbl;
        int maxW = (r.right - r.left) - 18;
        while (shownLbl.size() > 3 && BitmapFonts::stringWidth(FONT_CHICAGO, shownLbl) > maxW) {
            shownLbl.pop_back();
        }
        qd_.drawStringAt(static_cast<int16_t>(r.left + 10), static_cast<int16_t>(y + 12), shownLbl);
        qd_.setForeColor({0, 0, 0});
        qd_.state().txMode = srcOr;
        y += 16;
    };

    size_t shown = std::min<size_t>(webHistory_.size(), 12u);
    for (size_t i = 0; i < shown; ++i) {
        drawRow(static_cast<int>(i), webHistory_[i].title, true);
    }
    if (shown == 0) drawRow(-2, "(No pages visited yet)", false);
    qd_.fillRect({static_cast<int16_t>(y + 4), static_cast<int16_t>(r.left + 1),
                  static_cast<int16_t>(y + 5), static_cast<int16_t>(r.right - 1)}, QuickDraw::PAT_GRAY);
    y += 9;
    drawRow(1000, "Clear History", !webHistory_.empty());
}

bool MacDesktop::handleWebHistoryClick(int x, int y) {
    MacRect r = webHistoryDropdownRect();
    if (r.empty() || !r.contains(x, y)) return false;
    int idx = webHistoryItemAt(x, y);
    webHistoryOpen_ = false;
    webHistoryHover_ = -1;
    if (idx >= 0 && idx < static_cast<int>(webHistory_.size()) && idx < 12) {
        WebBookmark h = webHistory_[static_cast<size_t>(idx)];
        auto& web = tb_.webEngine();
        web.navigate(h.url);
        webUrlInput_ = h.url;
        webUrlCursor_ = webUrlSelAnchor_ = webUrlInput_.size();
        syncActiveWebTabFromEngine();
        showToast("Revisited: " + h.title);
    } else if (idx == 1000) {
        webHistory_.clear();
        showToast("MacWeb history cleared.");
    }
    dirty_ = true;
    return true;
}

// =========================================================================
// Classic Mac Map Desk Accessory (cities, lat/long, time zones, distance)
// =========================================================================

namespace {

struct MapCityDef {
    const char* name;
    double lat;
    double lon;
    int tz;
};

const MapCityDef kMapCities[] = {
    {"Cupertino",     37.3230, -122.0322, -8},
    {"San Francisco", 37.7749, -122.4194, -8},
    {"New York",      40.7128,  -74.0060, -5},
    {"London",        51.5074,   -0.1278,  0},
    {"Paris",         48.8566,    2.3522,  1},
    {"Tokyo",         35.6895,  139.6917,  9},
    {"Sydney",       -33.8688,  151.2093, 10},
    {"Toronto",       43.6532,  -79.3832, -5},
    {"Berlin",        52.5200,   13.4050,  1},
    {"Singapore",      1.3521,  103.8198,  8},
    {"Seoul",         37.5665,  126.9780,  9},
    {"Sao Paulo",    -23.5505,  -46.6333, -3},
};
constexpr int kMapCityCount = static_cast<int>(sizeof(kMapCities) / sizeof(kMapCities[0]));

// Map DA world view geometry (equirectangular, local window coordinates)
constexpr int kMapX = 12;
constexpr int kMapY = 10;
constexpr int kMapW = 400;
constexpr int kMapH = 200;

int mapLonToX(double lon) { return kMapX + static_cast<int>(std::lround((lon + 180.0) / 360.0 * kMapW)); }
int mapLatToY(double lat) { return kMapY + static_cast<int>(std::lround((90.0 - lat) / 180.0 * kMapH)); }

bool mapIsLand(double lat, double lon) {
    struct Blob { double lon, lat, rx, ry; };
    static const Blob kLand[] = {
        {-100, 47, 30, 20}, {-85, 30, 15, 10}, {-92, 16, 8, 8}, {-152, 63, 14, 7},
        {-95, 64, 30, 10},  {-42, 72, 12, 8},                          // North America + Greenland
        {-60, -12, 17, 22}, {-68, -40, 8, 14},                         // South America
        {15, 50, 18, 9},    {18, 63, 8, 7},   {-2, 54, 3, 5},          // Europe + Scandinavia + UK
        {20, 2, 20, 28},    {12, 20, 24, 12}, {47, 24, 9, 8},          // Africa + Arabia
        {90, 50, 50, 17},   {78, 20, 10, 10}, {105, 15, 10, 10},       // Asia, India, SE Asia
        {140, 62, 22, 9},   {138, 37, 3, 6},  {115, -3, 14, 4},        // Siberia, Japan, Indonesia
        {134, -25, 16, 11}, {172, -42, 3, 6},                          // Australia, New Zealand
    };
    if (lat < -72.0) return true; // Antarctica
    for (const auto& b : kLand) {
        double dx = (lon - b.lon) / b.rx;
        double dy = (lat - b.lat) / b.ry;
        if (dx * dx + dy * dy <= 1.0) return true;
    }
    return false;
}

double haversineDistance(double lat1, double lon1, double lat2, double lon2, double radius) {
    constexpr double kPi = 3.14159265358979323846;
    auto rad = [](double d) { return d * kPi / 180.0; };
    double dLat = rad(lat2 - lat1);
    double dLon = rad(lon2 - lon1);
    double a = std::sin(dLat / 2) * std::sin(dLat / 2) +
               std::cos(rad(lat1)) * std::cos(rad(lat2)) * std::sin(dLon / 2) * std::sin(dLon / 2);
    double c = 2.0 * std::atan2(std::sqrt(a), std::sqrt(std::max(0.0, 1.0 - a)));
    return radius * c;
}

std::string mapNormalizeQuery(const std::string& q) {
    std::string out;
    out.reserve(q.size());
    for (size_t i = 0; i < q.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(q[i]);
        if (c == 0xC3 && i + 1 < q.size()) {
            unsigned char n = static_cast<unsigned char>(q[i + 1]);
            if (n == 0xA3 || n == 0xA1 || n == 0xA0 || n == 0xA2) { out.push_back('a'); ++i; continue; } // a-tilde/acute/grave/circumflex
            if (n == 0xA9 || n == 0xA8) { out.push_back('e'); ++i; continue; }
        }
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    size_t s = out.find_first_not_of(' ');
    size_t e = out.find_last_not_of(' ');
    return (s == std::string::npos) ? std::string() : out.substr(s, e - s + 1);
}

std::string mapFormatCoord(double v, char pos, char neg) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.2f %c", std::fabs(v), v >= 0.0 ? pos : neg);
    return buf;
}

} // namespace

int MacDesktop::mapCityCount() const { return kMapCityCount; }

std::string MacDesktop::mapCityName(int idx) const {
    if (idx < 0 || idx >= kMapCityCount) return "";
    return kMapCities[idx].name;
}

void MacDesktop::mapSelectCity(int idx) {
    idx = std::clamp(idx, 0, kMapCityCount - 1);
    const auto& c = kMapCities[idx];
    mapCityIdx_ = idx;
    mapLat_ = c.lat;
    mapLon_ = c.lon;
    mapTzOffset_ = c.tz;
    mapLocName_ = c.name;
    dirty_ = true;
}

bool MacDesktop::mapFindCity(const std::string& query) {
    std::string q = mapNormalizeQuery(query);
    if (q.empty()) {
        showToast("Map: Type a city name, then click Find.");
        return false;
    }
    int found = -1;
    for (int pass = 0; pass < 2 && found < 0; ++pass) {
        for (int i = 0; i < kMapCityCount; ++i) {
            std::string nm = mapNormalizeQuery(kMapCities[i].name);
            bool hit = (pass == 0) ? (nm.rfind(q, 0) == 0) : (nm.find(q) != std::string::npos);
            if (hit) { found = i; break; }
        }
    }
    if (found < 0) {
        showToast("Map: \"" + query + "\" was not found.");
        return false;
    }
    mapSelectCity(found);
    mapQuery_ = kMapCities[found].name;
    showToast(std::string("Map: Found ") + kMapCities[found].name + ".");
    return true;
}

void MacDesktop::mapSetHomeToSelected() {
    if (mapCityIdx_ < 0 || mapCityIdx_ >= kMapCityCount) {
        showToast("Map: Select a known city to set as Home.");
        return;
    }
    mapHomeIdx_ = mapCityIdx_;
    showToast(std::string("Map: Home city set to ") + kMapCities[mapHomeIdx_].name + ".");
    dirty_ = true;
}

double MacDesktop::mapDistanceFromHome(bool km) const {
    int h = std::clamp(mapHomeIdx_, 0, kMapCityCount - 1);
    return haversineDistance(kMapCities[h].lat, kMapCities[h].lon, mapLat_, mapLon_, km ? 6371.0 : 3958.8);
}

std::string MacDesktop::mapLocalTimeString() const {
    std::time_t now = std::time(nullptr) + static_cast<std::time_t>(mapTzOffset_) * 3600;
    std::tm* g = std::gmtime(&now);
    if (!g) return "--:--";
    static const char* kDays[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    const char* day = kDays[std::clamp(g->tm_wday, 0, 6)];
    char buf[32];
    if (dt24Hour_) {
        std::snprintf(buf, sizeof(buf), "%s %02d:%02d", day, g->tm_hour, g->tm_min);
    } else {
        int h12 = g->tm_hour % 12;
        if (h12 == 0) h12 = 12;
        std::snprintf(buf, sizeof(buf), "%s %d:%02d %s", day, h12, g->tm_min, g->tm_hour < 12 ? "AM" : "PM");
    }
    return buf;
}

void MacDesktop::renderMapDA(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {226, 228, 240});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // 1. Iconic pixel world map (100 x 50 blocks of 4x4 px)
    MacRect mapR = {kMapY, kMapX, kMapY + kMapH, kMapX + kMapW};
    if (qd_.colorMode()) qd_.fillRectRGB(mapR, {58, 132, 196});
    else qd_.fillRect(mapR, QuickDraw::PAT_WHITE);
    if (qd_.colorMode()) {
        // Graticule every 30 degrees
        for (int lon = -150; lon <= 150; lon += 30) {
            int gx = mapLonToX(lon);
            qd_.fillRectRGB({kMapY, static_cast<int16_t>(gx), kMapY + kMapH, static_cast<int16_t>(gx + 1)}, {84, 154, 212});
        }
        for (int lat = -60; lat <= 60; lat += 30) {
            int gy = mapLatToY(lat);
            qd_.fillRectRGB({static_cast<int16_t>(gy), kMapX, static_cast<int16_t>(gy + 1), kMapX + kMapW}, {84, 154, 212});
        }
    }
    for (int v = 0; v < kMapH / 4; ++v) {
        double lat = 90.0 - (v + 0.5) * (180.0 / (kMapH / 4));
        for (int u = 0; u < kMapW / 4; ++u) {
            double lon = -180.0 + (u + 0.5) * (360.0 / (kMapW / 4));
            if (!mapIsLand(lat, lon)) continue;
            MacRect cell = {static_cast<int16_t>(kMapY + v * 4), static_cast<int16_t>(kMapX + u * 4),
                            static_cast<int16_t>(kMapY + v * 4 + 4), static_cast<int16_t>(kMapX + u * 4 + 4)};
            if (qd_.colorMode()) {
                RGBColor c = (lat < -66.0) ? RGBColor{236, 240, 246}
                           : (((u + v) & 1) ? RGBColor{92, 176, 84} : RGBColor{104, 188, 94});
                qd_.fillRectRGB(cell, c);
            } else {
                qd_.fillRect(cell, QuickDraw::PAT_GRAY);
            }
        }
    }
    qd_.frameRect(mapR);

    // City dots, Home marker, and blinking selection crosshair
    for (int i = 0; i < kMapCityCount; ++i) {
        int cx = mapLonToX(kMapCities[i].lon);
        int cy = mapLatToY(kMapCities[i].lat);
        MacRect dot = {static_cast<int16_t>(cy - 1), static_cast<int16_t>(cx - 1),
                       static_cast<int16_t>(cy + 2), static_cast<int16_t>(cx + 2)};
        if (qd_.colorMode()) qd_.fillRectRGB(dot, {28, 28, 36});
        else qd_.fillRect(dot, QuickDraw::PAT_BLACK);
        if (i == mapHomeIdx_) {
            MacRect home = {static_cast<int16_t>(cy - 4), static_cast<int16_t>(cx - 4),
                            static_cast<int16_t>(cy + 5), static_cast<int16_t>(cx + 5)};
            if (qd_.colorMode()) qd_.setForeColor({252, 220, 64});
            qd_.frameRect(home);
            qd_.setForeColor({0, 0, 0});
        }
    }
    bool blinkOn = ((frameCount_ / 15) & 1) == 0;
    if (blinkOn) {
        int sx = mapLonToX(mapLon_);
        int sy = mapLatToY(mapLat_);
        if (qd_.colorMode()) qd_.setForeColor({232, 36, 36});
        qd_.moveTo(static_cast<int16_t>(std::max(kMapX + 1, sx - 9)), static_cast<int16_t>(sy));
        qd_.lineTo(static_cast<int16_t>(std::min(kMapX + kMapW - 2, sx + 9)), static_cast<int16_t>(sy));
        qd_.moveTo(static_cast<int16_t>(sx), static_cast<int16_t>(std::max(kMapY + 1, sy - 9)));
        qd_.lineTo(static_cast<int16_t>(sx), static_cast<int16_t>(std::min(kMapY + kMapH - 2, sy + 9)));
        qd_.frameOval({static_cast<int16_t>(sy - 5), static_cast<int16_t>(sx - 5),
                       static_cast<int16_t>(sy + 6), static_cast<int16_t>(sx + 6)});
        qd_.setForeColor({0, 0, 0});
    }

    // 2. City search field + Find / Set Home / unit toggle (y = 218..236)
    qd_.state().txFont = FONT_GENEVA;
    qd_.state().txMode = srcOr;
    qd_.drawStringAt(12, 231, "City:");
    MacRect field = {218, 50, 236, 230};
    qd_.fillRect(field, QuickDraw::PAT_WHITE);
    qd_.frameRect(field);
    std::string shownQ = mapQuery_;
    const DeskWindow* top = nullptr;
    for (int i = static_cast<int>(windows_.size()) - 1; i >= 0; --i) {
        if (windows_[static_cast<size_t>(i)].visible) { top = &windows_[static_cast<size_t>(i)]; break; }
    }
    if (top && top->id == w.id && caretVisible()) shownQ += "|";
    qd_.drawStringAt(55, 231, shownQ);
    qd_.drawButton({218, 236, 236, 290}, "Find", true);
    qd_.drawButton({218, 296, 236, 374}, "Set Home", false);
    qd_.drawButton({218, 380, 236, 412}, mapUseKm_ ? "km" : "mi", false);

    // 3. Location info panel (y = 244..324)
    MacRect info = {244, 12, 324, 412};
    if (qd_.colorMode()) qd_.fillRectRGB(info, {246, 248, 254});
    else qd_.fillRect(info, QuickDraw::PAT_WHITE);
    qd_.frameRect(info);
    qd_.moveTo(212, 250); qd_.lineTo(212, 318);

    char tzBuf[24];
    std::snprintf(tzBuf, sizeof(tzBuf), "UTC%s%d", mapTzOffset_ >= 0 ? "+" : "-", std::abs(mapTzOffset_));
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(22, 262, mapLocName_);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(22, 280, "Latitude:   " + mapFormatCoord(mapLat_, 'N', 'S'));
    qd_.drawStringAt(22, 296, "Longitude: " + mapFormatCoord(mapLon_, 'E', 'W'));
    qd_.drawStringAt(22, 312, std::string("Time Zone: ") + tzBuf);

    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(222, 262, mapLocalTimeString());
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(222, 280, "Home City: " + mapHomeCityName());
    qd_.drawStringAt(222, 296, "Distance from Home:");
    double mi = mapDistanceFromHome(false);
    double km = mapDistanceFromHome(true);
    std::string miStr = formatWithCommas(static_cast<uint64_t>(std::llround(mi))) + " mi";
    std::string kmStr = formatWithCommas(static_cast<uint64_t>(std::llround(km))) + " km";
    if (qd_.colorMode()) qd_.setForeColor({28, 84, 168});
    qd_.drawStringAt(222, 312, mapUseKm_ ? (kmStr + "  (" + miStr + ")") : (miStr + "  (" + kmStr + ")"));
    qd_.setForeColor({0, 0, 0});
}

void MacDesktop::handleMapClick(const DeskWindow& w, int lx, int ly) {
    (void)w;
    // World map area: select nearest city (within 8 px) or an arbitrary Lat/Long point
    if (lx >= kMapX && lx < kMapX + kMapW && ly >= kMapY && ly < kMapY + kMapH) {
        int best = -1;
        int bestD2 = 8 * 8 + 1;
        for (int i = 0; i < kMapCityCount; ++i) {
            int dx = mapLonToX(kMapCities[i].lon) - lx;
            int dy = mapLatToY(kMapCities[i].lat) - ly;
            int d2 = dx * dx + dy * dy;
            if (d2 < bestD2) { bestD2 = d2; best = i; }
        }
        if (best >= 0) {
            mapSelectCity(best);
            mapQuery_ = kMapCities[best].name;
        } else {
            mapCityIdx_ = -1;
            mapLon_ = std::clamp(-180.0 + (lx - kMapX + 0.5) * 360.0 / kMapW, -180.0, 180.0);
            mapLat_ = std::clamp(90.0 - (ly - kMapY + 0.5) * 180.0 / kMapH, -90.0, 90.0);
            mapTzOffset_ = std::clamp(static_cast<int>(std::lround(mapLon_ / 15.0)), -12, 12);
            mapLocName_ = "Lat/Long Point";
        }
        dirty_ = true;
        return;
    }
    if (ly >= 218 && ly <= 236) {
        if (lx >= 236 && lx <= 290) mapFindCity(mapQuery_);
        else if (lx >= 296 && lx <= 374) mapSetHomeToSelected();
        else if (lx >= 380 && lx <= 412) mapUseKm_ = !mapUseKm_;
    }
}

void MacDesktop::handleMapKey(uint8_t ascii) {
    if (ascii == 8) {
        if (!mapQuery_.empty()) mapQuery_.pop_back();
    } else if (ascii == '\r' || ascii == '\n' || ascii == 3) {
        mapFindCity(mapQuery_);
    } else if (ascii >= 32 && ascii < 127 && mapQuery_.size() < 24) {
        mapQuery_.push_back(static_cast<char>(ascii));
    }
    dirty_ = true;
}

// =========================================================================
// Mac OS 7.5.5 Macintosh Guide (Apple Guide) Interactive Help Viewer
// =========================================================================

namespace {

const char* const kGuideTopics[5] = {
    "Finder & Desktop",
    "Extensions & Control Strip",
    "PowerPC & 68k Software",
    "MacWeb Browser & Shortcuts",
    "Display Resolutions & Immersive Mode",
};

struct GuideArticleDef {
    int topic;
    const char* title;
    const char* body;   // '\n'-separated, pre-wrapped ASCII lines
    const char* action; // "Show Me" target
};

const GuideArticleDef kGuideArticles[] = {
    {0, "How do I open a disk or folder?",
     "Disks and folders open into Finder windows.\n"
     "Double-click the Macintosh HD icon at the top\n"
     "right of the desktop, then double-click any\n"
     "folder inside. Press Cmd+O to open a selection.", "finder_hd"},
    {0, "How do I find a file?",
     "Find File searches Macintosh HD and every\n"
     "mounted disk by name.\n"
     "Choose Find... from the File menu or press\n"
     "Cmd+F, type part of a name, then press Return.", "findfile"},
    {0, "How do I empty the Trash?",
     "Drag unwanted icons onto the Trash at the\n"
     "bottom right of the desktop.\n"
     "Choose Empty Trash... from the Special menu and\n"
     "click OK to permanently delete the items.", "trash"},
    {1, "How do I turn extensions on or off?",
     "Extensions Manager lists every System Extension\n"
     "and Control Strip Module. Click a checkbox or\n"
     "pick a preset set, then restart.\n"
     "Hold Shift during startup for Extensions Off.", "extmgr"},
    {1, "How do I use the Control Strip?",
     "The Control Strip floats at the bottom left of\n"
     "the screen. Click any tile to open its popup for\n"
     "color depth, volume, resolution, AppleTalk, and\n"
     "CPU speed. Click the end tab to collapse it.", "controlstrip"},
    {2, "How do I run PowerPC software?",
     "ClassicMac runs native PowerPC PEF/CFM apps and\n"
     "classic 68k apps side by side.\n"
     "Open the Launcher, click the PowerPC tab, then\n"
     "click a tile such as Raytracer or Graphing Calc.", "launcher_ppc"},
    {2, "How do I choose 68k or PowerPC?",
     "Fat binaries contain both 68k and PowerPC code.\n"
     "Open Control Panels and click the Memory tab to\n"
     "choose Auto, PowerPC Only, or 68k Only, and to\n"
     "switch between Turbo and Classic 16 MHz.", "cp_memory"},
    {3, "How do I browse the Web?",
     "MacWeb 7.5 renders modern pages with litehtml\n"
     "and QuickJS.\n"
     "Type an address in the URL bar and press Return.\n"
     "Press Cmd+T for a new tab and Cmd+W to close it.", "web"},
    {3, "What are the MacWeb shortcuts?",
     "Cmd+L focus URL bar, Cmd+F find in page.\n"
     "Cmd+D add bookmark, Cmd+U view page source.\n"
     "Cmd+I page info, Cmd+Shift+R Reader Mode.\n"
     "Click Bkmk for bookmarks or Hist for history.", "web"},
    {4, "How do I change screen resolution?",
     "Open Control Panels and click Monitors & Sound\n"
     "to switch Color or Black & White, and HiRes\n"
     "1024x684 or Classic 512x342. The Res tile on the\n"
     "Control Strip offers 640x480 up to 1920x1080.", "cp_monitors"},
    {4, "How do I use Immersive Mode?",
     "Immersive Mode fills the whole host display with\n"
     "the Mac OS desktop, without a bezel.\n"
     "Choose Enter Immersive Mode from the Apple menu\n"
     "or the Res Control Strip tile to toggle it.", "controlstrip"},
};
constexpr int kGuideArticleCount = static_cast<int>(sizeof(kGuideArticles) / sizeof(kGuideArticles[0]));

struct GuideIndexDef {
    const char* term;
    int article;
};

const GuideIndexDef kGuideIndex[] = {
    {"68k vs PowerPC",      6},
    {"Bookmarks",           8},
    {"Control Strip",       4},
    {"Disks, opening",      0},
    {"Extensions",          3},
    {"Find File",           1},
    {"Folders, opening",    0},
    {"Immersive Mode",     10},
    {"Keyboard shortcuts",  8},
    {"PowerPC software",    5},
    {"Resolution, screen",  9},
    {"Trash, emptying",     2},
    {"Web browsing",        7},
};
constexpr int kGuideIndexCount = static_cast<int>(sizeof(kGuideIndex) / sizeof(kGuideIndex[0]));

std::vector<std::string> guideSplitLines(const char* body) {
    std::vector<std::string> out;
    std::string cur;
    for (const char* p = body; *p; ++p) {
        if (*p == '\n') { out.push_back(cur); cur.clear(); }
        else cur.push_back(*p);
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

std::string guideLower(const std::string& s) {
    std::string out(s);
    for (auto& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::vector<int> guideArticlesForTopic(int topic) {
    std::vector<int> out;
    for (int i = 0; i < kGuideArticleCount; ++i) {
        if (kGuideArticles[i].topic == topic) out.push_back(i);
    }
    return out;
}

} // namespace

void MacDesktop::openMacintoshGuide() {
    openOrFocusWindow(DeskWinKind::MacGuide, "Macintosh Guide", defaultRectForKind(DeskWinKind::MacGuide));
    guideArticle_ = -1;
    dirty_ = true;
}

int MacDesktop::guideArticleCount() const { return kGuideArticleCount; }

std::string MacDesktop::guideArticleTitle(int idx) const {
    if (idx < 0 || idx >= kGuideArticleCount) return "";
    return kGuideArticles[idx].title;
}

std::vector<int> MacDesktop::guideSearchResults() const {
    std::vector<int> out;
    std::string q = guideLower(guideQuery_);
    size_t s = q.find_first_not_of(' ');
    if (s == std::string::npos) return out;
    q = q.substr(s, q.find_last_not_of(' ') - s + 1);
    std::vector<bool> hit(static_cast<size_t>(kGuideArticleCount), false);
    for (int i = 0; i < kGuideArticleCount; ++i) {
        if (guideLower(kGuideArticles[i].title).find(q) != std::string::npos ||
            guideLower(kGuideArticles[i].body).find(q) != std::string::npos) {
            hit[static_cast<size_t>(i)] = true;
        }
    }
    for (int i = 0; i < kGuideIndexCount; ++i) {
        if (guideLower(kGuideIndex[i].term).find(q) != std::string::npos) {
            hit[static_cast<size_t>(kGuideIndex[i].article)] = true;
        }
    }
    for (int i = 0; i < kGuideArticleCount; ++i) {
        if (hit[static_cast<size_t>(i)]) out.push_back(i);
    }
    return out;
}

bool MacDesktop::guideShowMe() {
    if (guideArticle_ < 0 || guideArticle_ >= kGuideArticleCount) return false;
    std::string act = kGuideArticles[guideArticle_].action;
    int sw = qd_.screenWidth();
    int sh = qd_.screenHeight();

    if (act == "finder_hd") {
        openOrFocusWindow(DeskWinKind::FinderHD, "Macintosh HD", defaultRectForKind(DeskWinKind::FinderHD));
    } else if (act == "findfile") {
        openFindFile();
    } else if (act == "trash") {
        openOrFocusWindow(DeskWinKind::FinderTrash, "Trash", defaultRectForKind(DeskWinKind::FinderTrash));
    } else if (act == "extmgr") {
        openOrFocusWindow(DeskWinKind::ExtensionsManager, "Extensions Manager", defaultRectForKind(DeskWinKind::ExtensionsManager));
    } else if (act == "launcher_ppc") {
        launcherTab_ = 2;
        openOrFocusWindow(DeskWinKind::Launcher, "Launcher", defaultRectForKind(DeskWinKind::Launcher));
    } else if (act == "cp_memory" || act == "cp_monitors") {
        controlPanelTab_ = (act == "cp_memory") ? 2 : 1;
        openOrFocusWindow(DeskWinKind::ControlPanel, "Control Panels", defaultRectForKind(DeskWinKind::ControlPanel));
    } else if (act == "web") {
        webUrlInput_ = tb_.webEngine().currentUrl();
        webUrlCursor_ = webUrlSelAnchor_ = webUrlInput_.size();
        openOrFocusWindow(DeskWinKind::WebBrowser, "MacWeb 7.5 (litehtml + QuickJS)", defaultRectForKind(DeskWinKind::WebBrowser));
    } else if (act == "controlstrip") {
        controlStripExpanded_ = true;
    }

    // Classic Apple Guide red coach mark circling the relevant UI element
    if (act == "controlstrip") {
        int mods = static_cast<int>(visibleControlStripModuleIds().size());
        int right = std::min(sw - 2, 4 + mods * 48 + 40);
        guideCoachRect_ = {static_cast<int16_t>(sh - 36), 2, static_cast<int16_t>(sh - 1), static_cast<int16_t>(right)};
    } else if (const DeskWindow* tw = topWindow()) {
        int cx = (tw->rect.left + tw->rect.right) / 2;
        int halfW = std::min(150, std::max(60, tw->rect.width() / 2 - 10));
        int ty = tw->rect.top - 10; // Title bar center
        guideCoachRect_ = {static_cast<int16_t>(std::max(20, ty - 18)), static_cast<int16_t>(std::max(2, cx - halfW)),
                           static_cast<int16_t>(ty + 18), static_cast<int16_t>(std::min(sw - 2, cx + halfW))};
    }
    guideCoachTimer_ = 150;
    showToast("Macintosh Guide: Look for the red coach mark.");
    dirty_ = true;
    return true;
}

void MacDesktop::renderGuideCoachMark() {
    if (guideCoachRect_.empty()) return;
    qd_.resetClip();
    qd_.setOrigin(0, 0);
    qd_.penNormal();
    if (qd_.colorMode()) qd_.setForeColor({214, 28, 36});
    int rings = (guideCoachTimer_ > 120 || ((guideCoachTimer_ / 10) & 1) == 0) ? 3 : 2;
    for (int i = 0; i < rings; ++i) {
        qd_.frameOval({static_cast<int16_t>(guideCoachRect_.top - i), static_cast<int16_t>(guideCoachRect_.left - i),
                       static_cast<int16_t>(guideCoachRect_.bottom + i), static_cast<int16_t>(guideCoachRect_.right + i)});
    }
    qd_.setForeColor({0, 0, 0});
}

void MacDesktop::renderMacGuide(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {232, 232, 242});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Topics | Index | Look For tabs (y = 6..26)
    static const char* kTabs[3] = {"Topics", "Index", "Look For"};
    for (int t = 0; t < 3; ++t) {
        int x0 = 8 + t * 120;
        MacRect tr = {6, static_cast<int16_t>(x0), 26, static_cast<int16_t>(std::min(width - 8, x0 + 116))};
        bool sel = (guideTab_ == t);
        if (qd_.colorMode()) qd_.fillRectRGB(tr, sel ? RGBColor{255, 255, 255} : RGBColor{208, 210, 226});
        else qd_.fillRect(tr, sel ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        qd_.frameRoundRect(tr, 6, 6);
        qd_.state().txFont = FONT_CHICAGO;
        qd_.state().txMode = (!qd_.colorMode() && sel) ? srcBic : srcOr;
        qd_.drawCenteredString(tr, kTabs[t]);
        qd_.state().txMode = srcOr;
    }

    auto drawListRow = [&](int y, int h, const std::string& label, bool sel) {
        MacRect rr = {static_cast<int16_t>(y), 11, static_cast<int16_t>(y + h), static_cast<int16_t>(width - 11)};
        if (sel) {
            if (qd_.colorMode()) qd_.fillRectRGB(rr, {51, 102, 204});
            else qd_.fillRect(rr, QuickDraw::PAT_BLACK);
            qd_.state().txMode = srcBic;
        }
        qd_.state().txFont = FONT_GENEVA;
        std::string shown = label;
        while (shown.size() > 3 && BitmapFonts::stringWidth(FONT_GENEVA, shown) > width - 40) shown.pop_back();
        qd_.drawStringAt(20, static_cast<int16_t>(y + h - 5), shown);
        qd_.state().txMode = srcOr;
    };

    if (guideArticle_ >= 0 && guideArticle_ < kGuideArticleCount) {
        const auto& art = kGuideArticles[guideArticle_];
        MacRect card = {32, 10, static_cast<int16_t>(height - 44), static_cast<int16_t>(width - 10)};
        qd_.fillRect(card, QuickDraw::PAT_WHITE);
        qd_.frameRect(card);
        qd_.state().txFont = FONT_GENEVA;
        if (qd_.colorMode()) qd_.setForeColor({90, 96, 120});
        qd_.drawStringAt(20, 46, kGuideTopics[std::clamp(art.topic, 0, 4)]);
        qd_.setForeColor({0, 0, 0});
        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawStringAt(20, 64, art.title);
        qd_.moveTo(18, 71); qd_.lineTo(static_cast<int16_t>(width - 18), 71);
        qd_.state().txFont = FONT_GENEVA;
        auto lines = guideSplitLines(art.body);
        for (size_t i = 0; i < lines.size(); ++i) {
            qd_.drawStringAt(20, static_cast<int16_t>(90 + static_cast<int>(i) * 16), lines[i]);
        }
        if (qd_.colorMode()) qd_.setForeColor({170, 24, 32});
        qd_.drawStringAt(20, static_cast<int16_t>(height - 56), "Click Show Me to see it on your screen.");
        qd_.setForeColor({0, 0, 0});
        qd_.drawButton({static_cast<int16_t>(height - 36), 12, static_cast<int16_t>(height - 12), 112}, "Topics", false);
        qd_.drawButton({static_cast<int16_t>(height - 36), static_cast<int16_t>(width - 122),
                        static_cast<int16_t>(height - 12), static_cast<int16_t>(width - 12)}, "Show Me", true);
        return;
    }

    if (guideTab_ == 0) {
        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawStringAt(14, 46, "Topic Areas:");
        MacRect topicBox = {52, 10, 146, static_cast<int16_t>(width - 10)};
        qd_.fillRect(topicBox, QuickDraw::PAT_WHITE);
        qd_.frameRect(topicBox);
        for (int i = 0; i < 5; ++i) drawListRow(54 + i * 18, 18, kGuideTopics[i], i == guideTopic_);

        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawStringAt(14, 166, "Questions:");
        MacRect qBox = {172, 10, static_cast<int16_t>(height - 12), static_cast<int16_t>(width - 10)};
        qd_.fillRect(qBox, QuickDraw::PAT_WHITE);
        qd_.frameRect(qBox);
        auto arts = guideArticlesForTopic(guideTopic_);
        for (size_t j = 0; j < arts.size(); ++j) {
            drawListRow(174 + static_cast<int>(j) * 18, 18, kGuideArticles[arts[j]].title, false);
        }
    } else if (guideTab_ == 1) {
        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawStringAt(14, 46, "Index:");
        MacRect idxBox = {52, 10, static_cast<int16_t>(height - 12), static_cast<int16_t>(width - 10)};
        qd_.fillRect(idxBox, QuickDraw::PAT_WHITE);
        qd_.frameRect(idxBox);
        for (int i = 0; i < kGuideIndexCount; ++i) {
            int ry = 54 + i * 16;
            if (ry + 16 > height - 12) break;
            drawListRow(ry, 16, kGuideIndex[i].term, false);
        }
    } else {
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(14, 51, "Look for:");
        MacRect field = {38, 72, 56, 280};
        qd_.fillRect(field, QuickDraw::PAT_WHITE);
        qd_.frameRect(field);
        std::string shownQ = guideQuery_;
        if (caretVisible()) shownQ += "|";
        qd_.drawStringAt(77, 51, shownQ);
        qd_.drawButton({37, 288, 57, static_cast<int16_t>(width - 12)}, "Search", true);

        MacRect resBox = {66, 10, static_cast<int16_t>(height - 12), static_cast<int16_t>(width - 10)};
        qd_.fillRect(resBox, QuickDraw::PAT_WHITE);
        qd_.frameRect(resBox);
        if (!guideSearched_) {
            qd_.drawStringAt(20, 86, "Type a word or phrase, then click Search.");
        } else {
            auto res = guideSearchResults();
            if (res.empty()) {
                qd_.drawStringAt(20, 86, "No articles match \"" + guideQuery_ + "\".");
            }
            for (size_t i = 0; i < res.size(); ++i) {
                int ry = 68 + static_cast<int>(i) * 18;
                if (ry + 18 > height - 12) break;
                drawListRow(ry, 18, kGuideArticles[res[i]].title, false);
            }
        }
    }
}

void MacDesktop::handleMacGuideClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();
    if (ly >= 6 && ly <= 26) {
        for (int t = 0; t < 3; ++t) {
            int x0 = 8 + t * 120;
            if (lx >= x0 && lx <= std::min(width - 8, x0 + 116)) {
                guideTab_ = t;
                guideArticle_ = -1;
                return;
            }
        }
        return;
    }
    if (guideArticle_ >= 0) {
        if (ly >= height - 36 && ly <= height - 12) {
            if (lx >= 12 && lx <= 112) guideArticle_ = -1;
            else if (lx >= width - 122 && lx <= width - 12) guideShowMe();
        }
        return;
    }
    if (lx < 10 || lx > width - 10) return;
    if (guideTab_ == 0) {
        if (ly >= 54 && ly < 54 + 5 * 18) {
            guideTopic_ = (ly - 54) / 18;
        } else if (ly >= 174) {
            auto arts = guideArticlesForTopic(guideTopic_);
            int j = (ly - 174) / 18;
            if (j >= 0 && j < static_cast<int>(arts.size())) guideArticle_ = arts[static_cast<size_t>(j)];
        }
    } else if (guideTab_ == 1) {
        if (ly >= 54) {
            int i = (ly - 54) / 16;
            if (i >= 0 && i < kGuideIndexCount) {
                guideArticle_ = kGuideIndex[i].article;
                guideTopic_ = kGuideArticles[guideArticle_].topic;
            }
        }
    } else {
        if (ly >= 37 && ly <= 57 && lx >= 288) {
            guideSearched_ = true;
        } else if (ly >= 68 && guideSearched_) {
            auto res = guideSearchResults();
            int i = (ly - 68) / 18;
            if (i >= 0 && i < static_cast<int>(res.size())) {
                guideArticle_ = res[static_cast<size_t>(i)];
                guideTopic_ = kGuideArticles[guideArticle_].topic;
            }
        }
    }
}

void MacDesktop::handleMacGuideKey(uint8_t ascii) {
    if (guideArticle_ >= 0) {
        if (ascii == '\r' || ascii == '\n' || ascii == 3) guideShowMe();
        else if (ascii == 8) guideArticle_ = -1;
        dirty_ = true;
        return;
    }
    if (guideTab_ != 2) return;
    if (ascii == 8) {
        if (!guideQuery_.empty()) guideQuery_.pop_back();
        guideSearched_ = false;
    } else if (ascii == '\r' || ascii == '\n' || ascii == 3) {
        guideSearched_ = true;
    } else if (ascii >= 32 && ascii < 127 && guideQuery_.size() < 30) {
        guideQuery_.push_back(static_cast<char>(ascii));
        guideSearched_ = false;
    }
    dirty_ = true;
}

// =========================================================================
// Classic Mac Screen Saver (original procedural modules: Paper Planes,
// Starfield Warp, Bouncing Macs) + Screen Saver control panel
// =========================================================================

namespace {

uint32_t ssHash(uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352dU;
    x ^= x >> 15; x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

double ssUnit(uint32_t h) { return static_cast<double>(h & 0xFFFFu) / 65535.0; }

double ssTriangle(double t, double len) {
    if (len <= 1.0) return 0.0;
    double m = std::fmod(t, 2.0 * len);
    if (m < 0) m += 2.0 * len;
    return len - std::fabs(m - len);
}

} // namespace

const char* MacDesktop::screenSaverModeName(int mode) {
    static const char* kNames[3] = {"Paper Planes", "Starfield Warp", "Bouncing Macs"};
    return kNames[std::clamp(mode, 0, 2)];
}

const char* MacDesktop::screenSaverModeId(int mode) {
    static const char* kIds[3] = {"paper_planes", "starfield", "bouncing_macs"};
    return kIds[std::clamp(mode, 0, 2)];
}

bool MacDesktop::setScreenSaverModeById(const std::string& id) {
    for (int m = 0; m < 3; ++m) {
        if (id == screenSaverModeId(m)) {
            setScreenSaverMode(m);
            return true;
        }
    }
    return false;
}

void MacDesktop::setScreenSaverMode(int mode) {
    screenSaverMode_ = std::clamp(mode, 0, 2);
    dirty_ = true;
}

void MacDesktop::setScreenSaverTimeoutMin(int minutes) {
    screenSaverTimeoutMin_ = std::clamp(minutes, 0, 120);
    idleTicks_ = 0;
    dirty_ = true;
}

void MacDesktop::startScreenSaver() {
    if (screenSaverActive_ || tb_.isAppRunning() || ppcTb_.isAppRunning() || bootPhase_ < 2) return;
    screenSaverActive_ = true;
    screenSaverFrame_ = 0;
    screenSaverGrace_ = 20;
    screenSaverAnchor_ = mousePos_;
    openMenu_ = -1;
    hoverMenuItem_ = -1;
    openSubmenu_ = -1;
    dirty_ = true;
}

void MacDesktop::stopScreenSaver() {
    if (!screenSaverActive_) return;
    screenSaverActive_ = false;
    idleTicks_ = 0;
    dirty_ = true;
}

void MacDesktop::openScreenSaverControlPanel() {
    openOrFocusWindow(DeskWinKind::ScreenSaverCP, "Screen Saver", defaultRectForKind(DeskWinKind::ScreenSaverCP));
}

int MacDesktop::finderItemModDays(const std::string& name) { return finderModDays(name); }
std::string MacDesktop::finderItemModDate(const std::string& name) { return finderModDateString(name); }

void MacDesktop::renderScreenSaverScene(const MacRect& area, int frame, int mode, double scale) {
    const bool color = qd_.colorMode();
    const int L = area.left, T = area.top;
    const int W = std::max(1, area.width()), H = std::max(1, area.height());
    const double s = std::max(0.25, scale);

    auto rect = [&](int x0, int y0, int x1, int y1, RGBColor c) {
        if (x1 <= x0 || y1 <= y0) return;
        MacRect r = {static_cast<int16_t>(y0), static_cast<int16_t>(x0), static_cast<int16_t>(y1), static_cast<int16_t>(x1)};
        if (color) qd_.fillRectRGB(r, c);
        else qd_.fillRect(r, (c.r + c.g + c.b) >= 300 ? QuickDraw::PAT_WHITE
                             : ((c.r + c.g + c.b) >= 150 ? QuickDraw::PAT_GRAY : QuickDraw::PAT_BLACK));
    };
    auto plot = [&](int x, int y, RGBColor c) { rect(x, y, x + 1, y + 1, c); };
    auto line = [&](double x0, double y0, double x1, double y1, RGBColor c) {
        int steps = static_cast<int>(std::max(std::fabs(x1 - x0), std::fabs(y1 - y0))) + 1;
        steps = std::min(steps, 400);
        for (int k = 0; k <= steps; ++k) {
            double t = static_cast<double>(k) / steps;
            plot(static_cast<int>(std::lround(x0 + (x1 - x0) * t)), static_cast<int>(std::lround(y0 + (y1 - y0) * t)), c);
        }
    };
    auto fillTri = [&](double ax, double ay, double bx, double by, double cx, double cy, RGBColor c) {
        if (ay > by) { std::swap(ax, bx); std::swap(ay, by); }
        if (ay > cy) { std::swap(ax, cx); std::swap(ay, cy); }
        if (by > cy) { std::swap(bx, cx); std::swap(by, cy); }
        int y0 = static_cast<int>(std::ceil(ay)), y2 = static_cast<int>(std::floor(cy));
        for (int y = y0; y <= y2; ++y) {
            double yc = y + 0.0;
            double xa = (cy != ay) ? ax + (cx - ax) * (yc - ay) / (cy - ay) : ax;
            double xb;
            if (yc < by) xb = (by != ay) ? ax + (bx - ax) * (yc - ay) / (by - ay) : ax;
            else xb = (cy != by) ? bx + (cx - bx) * (yc - by) / (cy - by) : bx;
            if (xa > xb) std::swap(xa, xb);
            rect(static_cast<int>(std::lround(xa)), y, static_cast<int>(std::lround(xb)) + 1, y + 1, c);
        }
    };
    auto disc = [&](double cx, double cy, double r, RGBColor c) {
        for (int dy = static_cast<int>(-r); dy <= static_cast<int>(r); ++dy) {
            double hw = std::sqrt(std::max(0.0, r * r - dy * dy));
            rect(static_cast<int>(std::lround(cx - hw)), static_cast<int>(std::lround(cy)) + dy,
                 static_cast<int>(std::lround(cx + hw)) + 1, static_cast<int>(std::lround(cy)) + dy + 1, c);
        }
    };
    auto stars = [&](int count, uint32_t seed, bool twinkle) {
        for (int i = 0; i < count; ++i) {
            uint32_t h = ssHash(seed + static_cast<uint32_t>(i) * 2654435761u);
            int x = L + static_cast<int>(ssUnit(h) * (W - 1));
            int y = T + static_cast<int>(ssUnit(h >> 16) * (H - 1));
            double b = twinkle ? 0.55 + 0.45 * std::sin(frame * 0.09 + i * 1.3) : 1.0;
            uint8_t v = static_cast<uint8_t>(110 + 140 * b);
            plot(x, y, {v, v, static_cast<uint8_t>(std::min(255, v + 20))});
            if ((h & 7) == 0 && s >= 0.9) plot(x + 1, y, {v, v, v});
        }
    };

    if (mode == 0) {
        // --- Paper Planes: origami gliders drifting through a moonlit night sky ---
        if (color) {
            for (int band = 0; band < H; band += 8) {
                double t = static_cast<double>(band) / H;
                rect(L, T + band, L + W, T + std::min(H, band + 8),
                     {static_cast<uint8_t>(14 + 26 * t), static_cast<uint8_t>(20 + 34 * t), static_cast<uint8_t>(52 + 56 * t)});
            }
        } else {
            rect(L, T, L + W, T + H, {0, 0, 0});
        }
        stars(static_cast<int>(70 * s * s) + 20, 0x51A7u, true);
        double mx = L + W * 0.82, my = T + H * 0.18, mr = 22.0 * s;
        disc(mx, my, mr, {244, 236, 200});
        disc(mx - mr * 0.35, my - mr * 0.2, mr * 0.18, {214, 204, 168});
        disc(mx + mr * 0.3, my + mr * 0.3, mr * 0.12, {220, 210, 176});

        static const RGBColor kPaper[4] = {{248, 248, 252}, {255, 244, 200}, {255, 224, 232}, {214, 236, 255}};
        const int planes = 8;
        for (int i = 0; i < planes; ++i) {
            uint32_t h = ssHash(0xC0FFEEu + static_cast<uint32_t>(i) * 977u);
            double speed = (0.8 + 1.4 * ssUnit(h)) * s;
            double span = W + 120.0 * s;
            double x = L - 60.0 * s + std::fmod(ssUnit(h >> 8) * span + frame * speed, span);
            double baseY = T + H * (0.12 + 0.76 * ssUnit(h >> 16));
            double phase = frame * 0.04 + i * 1.7;
            double y = baseY + std::sin(phase) * 14.0 * s;
            double tilt = std::cos(phase) * 0.18;
            double len = (22.0 + static_cast<double>((h >> 4) % 14)) * s;
            RGBColor paper = kPaper[i % 4];
            RGBColor shade = {static_cast<uint8_t>(paper.r * 0.72), static_cast<uint8_t>(paper.g * 0.76), static_cast<uint8_t>(paper.b * 0.86)};

            // Fading dotted contrail
            for (int k = 1; k <= 6; ++k) {
                uint8_t v = static_cast<uint8_t>(150 - k * 18);
                plot(static_cast<int>(x - k * 6 * s), static_cast<int>(y + tilt * k * 4 * s), {v, v, static_cast<uint8_t>(v + 30)});
            }
            double nx = x + len, ny = y + tilt * len;
            double tx = x, ty = y - 0.42 * len;
            double bx = x + 0.12 * len, by = y + 0.22 * len;
            double fx = x + 0.2 * len, fy = y + 0.05 * len + tilt * 0.2 * len;
            fillTri(nx, ny, tx, ty, fx, fy, paper);          // Upper wing
            fillTri(nx, ny, fx, fy, bx, by, shade);          // Keel
            line(nx, ny, fx, fy, {120, 134, 168});            // Center fold
        }
    } else if (mode == 1) {
        // --- Starfield Warp: streaking stars rushing out from the center ---
        rect(L, T, L + W, T + H, {0, 0, 0});
        double cx = L + W / 2.0, cy = T + H / 2.0;
        int count = static_cast<int>(150 * s) + 30;
        const double speed = 0.011;
        for (int i = 0; i < count; ++i) {
            uint32_t h = ssHash(0x5EEDu + static_cast<uint32_t>(i) * 7919u);
            double sx = ssUnit(h) * 2.0 - 1.0;
            double sy = ssUnit(h >> 16) * 2.0 - 1.0;
            double z0 = ssUnit(ssHash(h));
            double z = std::fmod(z0 - frame * speed + 100.0, 1.0) * 0.97 + 0.03;
            double zp = std::min(1.0, z + speed * 4.0);
            double px = cx + sx / z * W * 0.18, py = cy + sy / z * H * 0.18;
            double qx = cx + sx / zp * W * 0.18, qy = cy + sy / zp * H * 0.18;
            if (px < L || px >= L + W || py < T || py >= T + H) continue;
            double b = 1.0 - z;
            RGBColor c = {static_cast<uint8_t>(150 + 105 * b), static_cast<uint8_t>(160 + 95 * b), 255};
            line(qx, qy, px, py, c);
            if (z < 0.25) rect(static_cast<int>(px) - 1, static_cast<int>(py) - 1, static_cast<int>(px) + 1, static_cast<int>(py) + 1, {255, 255, 255});
        }
    } else {
        // --- Bouncing Macs: little smiling compact computers ricocheting around ---
        rect(L, T, L + W, T + H, color ? RGBColor{18, 34, 52} : RGBColor{0, 0, 0});
        stars(static_cast<int>(30 * s) + 10, 0xBEEFu, false);
        static const RGBColor kScreens[5] = {{40, 128, 148}, {52, 84, 176}, {112, 72, 164}, {48, 136, 84}, {176, 96, 52}};
        int cw = static_cast<int>(30 * s), ch = static_cast<int>(38 * s);
        for (int i = 0; i < 5; ++i) {
            uint32_t h = ssHash(0xFACEu + static_cast<uint32_t>(i) * 131u);
            double vx = (1.3 + i * 0.37) * s, vy = (1.0 + i * 0.29) * s;
            int x = L + static_cast<int>(ssTriangle(ssUnit(h) * 1000.0 + frame * vx, std::max(1, W - cw)));
            int y = T + static_cast<int>(ssTriangle(ssUnit(h >> 16) * 1000.0 + frame * vy, std::max(1, H - ch)));
            int bodyB = y + ch * 4 / 5;
            rect(x, y, x + cw, bodyB, {224, 216, 192});                                   // Case
            rect(x + 3, bodyB, x + cw - 3, y + ch, {196, 186, 160});                      // Foot
            int si = std::max(2, static_cast<int>(4 * s));
            int screenB = y + ch / 2;
            rect(x + si, y + si, x + cw - si, screenB, color ? kScreens[i] : RGBColor{0, 0, 0}); // Screen
            RGBColor face = {232, 250, 240};
            int fx = x + cw / 2, fy = y + si + (screenB - y - si) / 2;
            int e = std::max(1, static_cast<int>(2 * s));
            rect(fx - 4 * e, fy - 3 * e, fx - 3 * e, fy - 2 * e, face);                   // Eyes
            rect(fx + 3 * e, fy - 3 * e, fx + 4 * e, fy - 2 * e, face);
            rect(fx - 3 * e, fy + e, fx - 2 * e, fy + 2 * e, face);                       // Smile
            rect(fx - 2 * e, fy + 2 * e, fx + 2 * e, fy + 3 * e, face);
            rect(fx + 2 * e, fy + e, fx + 3 * e, fy + 2 * e, face);
            int slotY = y + ch * 3 / 5;
            rect(x + cw / 2, slotY, x + cw - si, slotY + std::max(1, e / 2 + 1), {96, 88, 72}); // Disk slot
            if (!color) {
                qd_.frameRect({static_cast<int16_t>(y), static_cast<int16_t>(x), static_cast<int16_t>(bodyB), static_cast<int16_t>(x + cw)});
            }
        }
    }
}

void MacDesktop::renderScreenSaverCP(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();
    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {232, 232, 242});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    qd_.state().txFont = FONT_CHICAGO;
    qd_.state().txMode = srcOr;
    qd_.drawStringAt(14, 22, "Screen Saver Modules:");
    for (int m = 0; m < 3; ++m) {
        int ry = 30 + m * 20;
        MacRect cr = {static_cast<int16_t>(ry), 18, static_cast<int16_t>(ry + 11), 29};
        qd_.fillOval(cr, QuickDraw::PAT_WHITE);
        qd_.frameOval(cr);
        if (m == screenSaverMode_) {
            qd_.fillOval({static_cast<int16_t>(ry + 3), 21, static_cast<int16_t>(ry + 8), 26}, QuickDraw::PAT_BLACK);
        }
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(34, static_cast<int16_t>(ry + 9), screenSaverModeName(m));
    }

    // Live animated preview monitor (x = 206..386, y = 28..148)
    MacRect prev = {28, 206, 148, static_cast<int16_t>(std::min(width - 14, 386))};
    qd_.frameRect({static_cast<int16_t>(prev.top - 3), static_cast<int16_t>(prev.left - 3),
                   static_cast<int16_t>(prev.bottom + 3), static_cast<int16_t>(prev.right + 3)});
    MacRect savedClip = qd_.state().clipRect;
    MacRect pClip = {
        static_cast<int16_t>(std::max<int>(savedClip.top, w.rect.top + prev.top)),
        static_cast<int16_t>(std::max<int>(savedClip.left, w.rect.left + prev.left)),
        static_cast<int16_t>(std::min<int>(savedClip.bottom, w.rect.top + prev.bottom)),
        static_cast<int16_t>(std::min<int>(savedClip.right, w.rect.left + prev.right))
    };
    qd_.setClipRect(pClip);
    renderScreenSaverScene(prev, frameCount_, screenSaverMode_, 0.5);
    qd_.setClipRect(savedClip);
    qd_.frameRect(prev);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawCenteredString({152, prev.left, 166, prev.right}, std::string("Preview: ") + screenSaverModeName(screenSaverMode_));

    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(14, 104, "Start after idle:");
    struct TOpt { int minutes; int x0, x1; const char* lbl; };
    static const TOpt kOpts[5] = {{0, 14, 62, "Never"}, {1, 66, 94, "1"}, {5, 98, 126, "5"}, {10, 130, 162, "10"}, {30, 166, 198, "30"}};
    for (const auto& o : kOpts) {
        MacRect br = {112, static_cast<int16_t>(o.x0), 130, static_cast<int16_t>(o.x1)};
        bool sel = (screenSaverTimeoutMin_ == o.minutes);
        if (qd_.colorMode()) qd_.fillRectRGB(br, sel ? RGBColor{176, 206, 250} : RGBColor{250, 250, 254});
        else qd_.fillRect(br, sel ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        qd_.frameRect(br);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = (!qd_.colorMode() && sel) ? srcBic : srcOr;
        qd_.drawCenteredString(br, o.lbl);
        qd_.state().txMode = srcOr;
    }
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(14, 146, "minutes of inactivity");

    qd_.moveTo(10, 176); qd_.lineTo(static_cast<int16_t>(width - 12), 176);
    qd_.drawStringAt(14, 196, "Move the mouse, click, or press any key to wake.");
    qd_.drawStringAt(14, 212, "Saved under [screensaver] in classicmac.ini.");
    qd_.drawButton({static_cast<int16_t>(height - 36), 14, static_cast<int16_t>(height - 14), 120}, "Test", true);
    qd_.drawButton({static_cast<int16_t>(height - 36), 128, static_cast<int16_t>(height - 14), 234}, "Done", false);
}

void MacDesktop::handleScreenSaverCPClick(const DeskWindow& w, int lx, int ly) {
    int height = w.rect.height();
    if (lx >= 14 && lx <= 200 && ly >= 28 && ly < 88) {
        setScreenSaverMode((ly - 28) / 20);
        return;
    }
    if (lx >= 206 && lx <= 386 && ly >= 28 && ly <= 148) {
        startScreenSaver();
        return;
    }
    if (ly >= 112 && ly <= 130) {
        static const int kMin[5] = {0, 1, 5, 10, 30};
        static const int kX0[5] = {14, 66, 98, 130, 166};
        static const int kX1[5] = {62, 94, 126, 162, 198};
        for (int i = 0; i < 5; ++i) {
            if (lx >= kX0[i] && lx <= kX1[i]) {
                setScreenSaverTimeoutMin(kMin[i]);
                return;
            }
        }
        return;
    }
    if (ly >= height - 36 && ly <= height - 14) {
        if (lx >= 14 && lx <= 120) startScreenSaver();
        else if (lx >= 128 && lx <= 234) closeWindow(w.id);
    }
}

// =========================================================================
// Finder inline rename, user folder windows & embedded MacWeb Dark Mode
// =========================================================================

bool MacDesktop::isRenamableHDItem(int idx) const {
    if (idx < 0 || idx >= static_cast<int>(hdItems_.size())) return false;
    const auto& it = hdItems_[static_cast<size_t>(idx)];
    return it.userCreated || it.isAlias || it.actionId.rfind("folder:", 0) == 0;
}

bool MacDesktop::beginRenameSelection() {
    if (renameActive_) return true;
    DeskWindow* tw = topWindow();
    if (tw && tw->kind == DeskWinKind::FinderHD && !tw->shaded && tw->selectedItem >= 0) {
        if (!isRenamableHDItem(tw->selectedItem)) {
            showToast("System items cannot be renamed.");
            if (onBeep) onBeep();
            return false;
        }
        renameActive_ = true;
        renameKind_ = 1;
        renameIndex_ = tw->selectedItem;
        renameWinId_ = tw->id;
        renameOriginal_ = hdItems_[static_cast<size_t>(renameIndex_)].name;
        renameBuffer_ = renameOriginal_;
        dirty_ = true;
        return true;
    }
    for (const auto& ic : desktopIcons_) {
        if (!ic.selected || ic.iconKind != 3) continue;
        for (size_t i = 0; i < desktopClippings_.size(); ++i) {
            if (desktopClippings_[i].id == ic.clippingId) {
                renameActive_ = true;
                renameKind_ = 2;
                renameIndex_ = static_cast<int>(i);
                renameWinId_ = -1;
                renameOriginal_ = desktopClippings_[i].name;
                renameBuffer_ = renameOriginal_;
                dirty_ = true;
                return true;
            }
        }
    }
    return false;
}

void MacDesktop::cancelRename() {
    renameActive_ = false;
    renameKind_ = 0;
    renameIndex_ = -1;
    renameWinId_ = -1;
    renameBuffer_.clear();
    dirty_ = true;
}

bool MacDesktop::commitRename() {
    if (!renameActive_) return false;
    std::string nm = renameBuffer_;
    size_t s = nm.find_first_not_of(' ');
    size_t e = nm.find_last_not_of(' ');
    nm = (s == std::string::npos) ? std::string() : nm.substr(s, e - s + 1);
    bool ok = false;
    if (nm.empty() || nm == renameOriginal_) {
        cancelRename();
        return false;
    }
    if (renameKind_ == 1 && renameIndex_ >= 0 && renameIndex_ < static_cast<int>(hdItems_.size())) {
        bool taken = false;
        for (size_t i = 0; i < hdItems_.size(); ++i) {
            if (static_cast<int>(i) != renameIndex_ && hdItems_[i].name == nm) { taken = true; break; }
        }
        if (taken) {
            showToast("The name \"" + nm + "\" is already taken. Please use a different name.");
            if (onBeep) onBeep();
            cancelRename();
            return false;
        }
        auto& it = hdItems_[static_cast<size_t>(renameIndex_)];
        std::string oldKey = "HD:" + it.name;
        it.name = nm;
        if (it.folderId > 0) {
            for (auto& w : windows_) {
                if (w.kind == DeskWinKind::FinderFolder && w.volumeIndex == it.folderId) w.title = nm;
            }
        }
        if (it.actionId.rfind("folder:", 0) == 0) it.actionId = "folder:" + nm;
        else if (it.isAlias) it.actionId = "alias:" + nm;
        auto mit = itemMeta_.find(oldKey);
        if (mit != itemMeta_.end()) {
            itemMeta_["HD:" + nm] = mit->second;
            itemMeta_.erase(oldKey);
        }
        for (auto& w : windows_) {
            if (w.kind == DeskWinKind::FinderFolder && userFolderName_ == renameOriginal_) w.title = nm;
        }
        if (userFolderName_ == renameOriginal_) userFolderName_ = nm;
        ok = true;
    } else if (renameKind_ == 3) {
        const DeskWindow* fw = findWindowById(renameWinId_);
        auto* items = fw ? folderItems(fw->volumeIndex) : nullptr;
        if (items && renameIndex_ >= 0 && renameIndex_ < static_cast<int>(items->size())) {
            for (size_t i = 0; i < items->size(); ++i) {
                if (static_cast<int>(i) != renameIndex_ && (*items)[i].name == nm) {
                    showToast("The name \"" + nm + "\" is already taken. Please use a different name.");
                    if (onBeep) onBeep();
                    cancelRename();
                    return false;
                }
            }
            auto& it = (*items)[static_cast<size_t>(renameIndex_)];
            it.name = nm;
            if (it.folderId > 0) {
                it.actionId = "folder:" + nm;
                for (auto& w : windows_) {
                    if (w.kind == DeskWinKind::FinderFolder && w.volumeIndex == it.folderId) w.title = nm;
                }
            }
            ok = true;
        }
    } else if (renameKind_ == 2 && renameIndex_ >= 0 && renameIndex_ < static_cast<int>(desktopClippings_.size())) {
        auto& clip = desktopClippings_[static_cast<size_t>(renameIndex_)];
        std::string oldKey = "DESK:" + clip.name;
        clip.name = nm;
        for (auto& ic : desktopIcons_) {
            if (ic.iconKind == 3 && ic.clippingId == clip.id) ic.label = nm;
        }
        auto mit = itemMeta_.find(oldKey);
        if (mit != itemMeta_.end()) {
            itemMeta_["DESK:" + nm] = mit->second;
            itemMeta_.erase(oldKey);
        }
        ok = true;
    }
    if (ok) showToast("Renamed '" + renameOriginal_ + "' to '" + nm + "'.");
    cancelRename();
    return ok;
}

void MacDesktop::renderRenameOverlay() {
    MacRect box{};
    if (renameKind_ == 1) {
        const DeskWindow* w = findWindowById(renameWinId_);
        if (!w || !w->visible || w->shaded || w->kind != DeskWinKind::FinderHD) return;
        int width = w->rect.width();
        int textW = BitmapFonts::stringWidth(FONT_GENEVA, renameBuffer_) + 10;
        if (!listView_) {
            auto order = sortedFinderIndicesForWindow(*w);
            int d = -1;
            for (size_t i = 0; i < order.size(); ++i) {
                if (order[i] == renameIndex_) { d = static_cast<int>(i); break; }
            }
            if (d < 0) return;
            if (viewSmallIcons_) {
                int cols = std::max(1, (width - 20) / 146);
                int ix = 12 + (d % cols) * 146;
                int iy = 26 + (d / cols) * 24 - w->scrollY;
                box = {static_cast<int16_t>(iy + 2), static_cast<int16_t>(ix + 18),
                       static_cast<int16_t>(iy + 18), static_cast<int16_t>(ix + 18 + std::max(60, textW))};
            } else {
                int cols = std::max(1, (width - 24) / 92);
                int ix = 32 + (d % cols) * 92;
                int iy = 30 + (d / cols) * 64 - w->scrollY;
                int bw = std::max(64, textW);
                box = {static_cast<int16_t>(iy + 34), static_cast<int16_t>(ix + 16 - bw / 2),
                       static_cast<int16_t>(iy + 49), static_cast<int16_t>(ix + 16 + bw / 2)};
            }
        } else {
            auto rows = finderListRows(*w);
            int r = -1;
            for (size_t i = 0; i < rows.size(); ++i) {
                if (rows[i].itemIndex == renameIndex_) { r = static_cast<int>(i); break; }
            }
            if (r < 0) return;
            int ry = 38 + r * 16 - w->scrollY;
            box = {static_cast<int16_t>(ry), 28, static_cast<int16_t>(ry + 16), static_cast<int16_t>(28 + std::max(90, textW))};
        }
        box = {static_cast<int16_t>(box.top + w->rect.top), static_cast<int16_t>(box.left + w->rect.left),
               static_cast<int16_t>(box.bottom + w->rect.top), static_cast<int16_t>(box.right + w->rect.left)};
        if (box.top < w->rect.top + 20 || box.bottom > w->rect.bottom) return; // Scrolled out of view
        qd_.resetClip();
        qd_.setOrigin(0, 0);
        qd_.setClipRect({w->rect.top, w->rect.left, w->rect.bottom, static_cast<int16_t>(w->rect.right - 16)});
    } else if (renameKind_ == 3) {
        const DeskWindow* w = findWindowById(renameWinId_);
        if (!w || !w->visible || w->shaded || w->kind != DeskWinKind::FinderFolder) return;
        int cols = std::max(1, (w->rect.width() - 24) / 92);
        int ix = 32 + (renameIndex_ % cols) * 92;
        int iy = 30 + (renameIndex_ / cols) * 64 - w->scrollY;
        int bw = std::max(64, BitmapFonts::stringWidth(FONT_GENEVA, renameBuffer_) + 10);
        box = {static_cast<int16_t>(w->rect.top + iy + 34), static_cast<int16_t>(w->rect.left + ix + 16 - bw / 2),
               static_cast<int16_t>(w->rect.top + iy + 49), static_cast<int16_t>(w->rect.left + ix + 16 + bw / 2)};
        qd_.resetClip();
        qd_.setOrigin(0, 0);
        qd_.setClipRect(w->rect);
    } else if (renameKind_ == 2) {
        const DesktopIcon* icon = nullptr;
        if (renameIndex_ >= 0 && renameIndex_ < static_cast<int>(desktopClippings_.size())) {
            for (const auto& ic : desktopIcons_) {
                if (ic.iconKind == 3 && ic.clippingId == desktopClippings_[static_cast<size_t>(renameIndex_)].id) { icon = &ic; break; }
            }
        }
        if (!icon) return;
        int bw = std::max(64, BitmapFonts::stringWidth(FONT_GENEVA, renameBuffer_) + 10);
        box = {static_cast<int16_t>(icon->y + 34), static_cast<int16_t>(icon->x + 16 - bw / 2),
               static_cast<int16_t>(icon->y + 49), static_cast<int16_t>(icon->x + 16 + bw / 2)};
        qd_.resetClip();
        qd_.setOrigin(0, 0);
    } else {
        return;
    }
    qd_.penNormal();
    qd_.fillRect(box, QuickDraw::PAT_WHITE);
    qd_.frameRect(box);
    if (qd_.colorMode()) {
        qd_.setForeColor({44, 92, 196});
        qd_.frameRect({static_cast<int16_t>(box.top - 1), static_cast<int16_t>(box.left - 1),
                       static_cast<int16_t>(box.bottom + 1), static_cast<int16_t>(box.right + 1)});
        qd_.setForeColor({0, 0, 0});
    }
    qd_.state().txFont = FONT_GENEVA;
    qd_.state().txMode = srcOr;
    std::string shown = renameBuffer_;
    if (caretVisible()) shown += "|";
    qd_.drawStringAt(static_cast<int16_t>(box.left + 4), static_cast<int16_t>(box.bottom - 4), shown);
    qd_.resetClip();
}

void MacDesktop::openUserFolder(const std::string& name) {
    int fid = userFolderIdByName(name);
    if (fid > 0) {
        openUserFolderById(fid, name);
        return;
    }
    userFolderName_ = name;
    openOrFocusWindow(DeskWinKind::FinderFolder, name, defaultRectForKind(DeskWinKind::FinderFolder));
}


// =========================================================================
// Real nested user folders: contents, drag into / out of folders
// =========================================================================

std::vector<MacDesktop::HDItem>* MacDesktop::folderItems(int folderId) {
    auto it = folderContents_.find(folderId);
    return (it == folderContents_.end()) ? nullptr : &it->second;
}

const std::vector<MacDesktop::HDItem>* MacDesktop::folderItems(int folderId) const {
    auto it = folderContents_.find(folderId);
    return (it == folderContents_.end()) ? nullptr : &it->second;
}

bool MacDesktop::userFolderExists(int folderId) const {
    if (folderId <= 0) return false;
    for (const auto& it : hdItems_) if (it.folderId == folderId) return true;
    for (const auto& kv : folderContents_) {
        for (const auto& it : kv.second) if (it.folderId == folderId) return true;
    }
    return false;
}

int MacDesktop::userFolderIdByName(const std::string& name) const {
    for (const auto& it : hdItems_) if (it.folderId > 0 && it.name == name) return it.folderId;
    for (const auto& kv : folderContents_) {
        for (const auto& it : kv.second) if (it.folderId > 0 && it.name == name) return it.folderId;
    }
    return 0;
}

std::vector<std::string> MacDesktop::userFolderItemNames(int folderId) const {
    std::vector<std::string> out;
    if (const auto* items = folderItems(folderId)) {
        for (const auto& it : *items) out.push_back(it.name);
    }
    return out;
}

int MacDesktop::userFolderItemCount(int folderId) const {
    const auto* items = folderItems(folderId);
    return items ? static_cast<int>(items->size()) : 0;
}

bool MacDesktop::folderContainsFolder(int ancestorId, int folderId) const {
    const auto* items = folderItems(ancestorId);
    if (!items) return false;
    for (const auto& it : *items) {
        if (it.folderId <= 0) continue;
        if (it.folderId == folderId || folderContainsFolder(it.folderId, folderId)) return true;
    }
    return false;
}

void MacDesktop::openUserFolderById(int folderId, const std::string& name) {
    userFolderName_ = name;
    folderContents_[folderId];
    MacRect r = defaultRectForKind(DeskWinKind::FinderFolder);
    int off = ((folderId - 1) % 6) * 20;
    r = {static_cast<int16_t>(r.top + off), static_cast<int16_t>(r.left + off),
         static_cast<int16_t>(r.bottom + off), static_cast<int16_t>(r.right + off)};
    openOrFocusWindow(DeskWinKind::FinderFolder, name, r, folderId);
}

bool MacDesktop::moveHDItemIntoFolder(int hdIdx, int folderId) {
    if (hdIdx < 0 || hdIdx >= static_cast<int>(hdItems_.size())) return false;
    auto* dest = folderItems(folderId);
    if (!dest) return false;
    const HDItem& it = hdItems_[static_cast<size_t>(hdIdx)];
    if (!isRenamableHDItem(hdIdx) && it.clippingText.empty()) {
        showToast("'" + it.name + "' is a system item and cannot be moved.");
        if (onBeep) onBeep();
        return false;
    }
    if (it.folderId > 0 && (it.folderId == folderId || folderContainsFolder(it.folderId, folderId))) {
        showToast("A folder cannot be moved into itself.");
        if (onBeep) onBeep();
        return false;
    }
    for (const auto& d : *dest) {
        if (d.name == it.name) {
            showToast("An item named '" + it.name + "' already exists in that folder.");
            if (onBeep) onBeep();
            return false;
        }
    }
    std::string movedName = it.name;
    dest->push_back(it);
    hdItems_.erase(hdItems_.begin() + hdIdx);
    for (auto& w : windows_) {
        if (w.kind == DeskWinKind::FinderHD) {
            w.selectedItem = -1;
            w.selectedItems.clear();
            w.selectedAll = false;
        }
    }
    std::string fname;
    for (const auto& w : windows_) if (w.kind == DeskWinKind::FinderFolder && w.volumeIndex == folderId) fname = w.title;
    showToast("Moved '" + movedName + "' into " + (fname.empty() ? std::string("folder") : ("'" + fname + "'")) + ".");
    dirty_ = true;
    return true;
}

bool MacDesktop::moveFolderItemOut(int folderId, int itemIdx, int destFolderId) {
    auto* src = folderItems(folderId);
    if (!src || itemIdx < 0 || itemIdx >= static_cast<int>(src->size())) return false;
    if (destFolderId == folderId) return false;
    HDItem it = (*src)[static_cast<size_t>(itemIdx)];
    if (destFolderId > 0) {
        auto* dest = folderItems(destFolderId);
        if (!dest) return false;
        if (it.folderId > 0 && (it.folderId == destFolderId || folderContainsFolder(it.folderId, destFolderId))) {
            showToast("A folder cannot be moved into itself.");
            if (onBeep) onBeep();
            return false;
        }
        for (const auto& d : *dest) {
            if (d.name == it.name) {
                showToast("An item named '" + it.name + "' already exists in that folder.");
                if (onBeep) onBeep();
                return false;
            }
        }
        src->erase(src->begin() + itemIdx);
        folderItems(destFolderId)->push_back(it);
    } else {
        for (const auto& h : hdItems_) {
            if (h.name == it.name) {
                showToast("An item named '" + it.name + "' already exists on Macintosh HD.");
                if (onBeep) onBeep();
                return false;
            }
        }
        src->erase(src->begin() + itemIdx);
        hdItems_.push_back(it);
    }
    for (auto& w : windows_) {
        if (w.kind == DeskWinKind::FinderFolder && w.volumeIndex == folderId) w.selectedItem = -1;
    }
    showToast("Moved '" + it.name + "' out of the folder.");
    dirty_ = true;
    return true;
}

bool MacDesktop::moveFolderItemToTrash(int folderId, int itemIdx) {
    auto* src = folderItems(folderId);
    if (!src || itemIdx < 0 || itemIdx >= static_cast<int>(src->size())) return false;
    const HDItem& it = (*src)[static_cast<size_t>(itemIdx)];
    TrashedItem ti;
    ti.name = it.name;
    ti.iconType = it.iconType;
    ti.actionId = it.actionId;
    ti.fileType = it.fileType;
    ti.creator = it.creator;
    ti.sizeBytes = it.sizeBytes;
    ti.isFolder = it.isFolder;
    ti.origWhere = "Macintosh HD";
    for (const auto& w : windows_) if (w.kind == DeskWinKind::FinderFolder && w.volumeIndex == folderId) ti.origWhere = w.title;
    trashItems_.push_back(std::move(ti));
    std::string movedName = it.name;
    src->erase(src->begin() + itemIdx);
    for (auto& w : windows_) {
        if (w.kind == DeskWinKind::FinderFolder && w.volumeIndex == folderId) w.selectedItem = -1;
    }
    showToast("Moved '" + movedName + "' to the Trash.");
    dirty_ = true;
    return true;
}

int MacDesktop::hitTestUserFolderItem(const DeskWindow& w, int lx, int ly) const {
    const auto* items = folderItems(w.volumeIndex);
    if (!items || ly < 22) return -1;
    int cols = std::max(1, (w.rect.width() - 24) / 92);
    for (int d = 0; d < static_cast<int>(items->size()); ++d) {
        int ix = 32 + (d % cols) * 92;
        int iy = 30 + (d / cols) * 64 - w.scrollY;
        if (lx >= ix - 20 && lx <= ix + 52 && ly >= iy && ly <= iy + 48) return d;
    }
    return -1;
}

void MacDesktop::handleUserFolderClick(DeskWindow& w, int lx, int ly, bool dbl) {
    int hit = hitTestUserFolderItem(w, lx, ly);
    w.selectedItem = hit;
    if (hit < 0) return;
    if (dbl) {
        folderDragWin_ = -1;
        folderDragIdx_ = -1;
        folderDragActive_ = false;
        const auto* items = folderItems(w.volumeIndex);
        if (!items) return;
        HDItem it = (*items)[static_cast<size_t>(hit)];
        if (it.folderId > 0) openUserFolderById(it.folderId, it.name);
        else if (!it.clippingText.empty()) showToast("Clipping '" + it.name + "': " + it.clippingText.substr(0, 60));
        else launchHDItem(it);
        return;
    }
    folderDragWin_ = w.id;
    folderDragIdx_ = hit;
    folderDragStartX_ = w.rect.left + lx;
    folderDragStartY_ = w.rect.top + ly;
    folderDragActive_ = false;
}

void MacDesktop::renderUserFolder(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();
    qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    const auto* items = (w.volumeIndex > 0) ? folderItems(w.volumeIndex) : nullptr;
    bool exists = (w.volumeIndex > 0) ? userFolderExists(w.volumeIndex) : false;
    if (w.volumeIndex <= 0) {
        for (const auto& it : hdItems_) if (it.isFolder && it.name == userFolderName_) exists = true;
    }
    int count = items ? static_cast<int>(items->size()) : 0;

    // Classic Finder info bar: accurate item count + disk usage
    MacRect info = {0, 0, 19, static_cast<int16_t>(width)};
    if (qd_.colorMode()) qd_.fillRectRGB(info, {236, 238, 246});
    qd_.moveTo(0, 19); qd_.lineTo(static_cast<int16_t>(width), 19);
    qd_.moveTo(0, 21); qd_.lineTo(static_cast<int16_t>(width), 21);
    qd_.state().txFont = FONT_GENEVA;
    qd_.state().txMode = srcOr;
    std::string infoStr = std::to_string(count) + (count == 1 ? " item" : " items") +
                          "         2,366 K in disk         6,912 K available";
    qd_.drawCenteredString(info, infoStr);

    if (count == 0) {
        if (qd_.colorMode()) qd_.drawColorIcon32(colorArtFolder(), width / 2 - 16, height / 2 - 40, false);
        else qd_.drawIcon32(iconFolder().img, iconFolder().mask, width / 2 - 16, height / 2 - 40, false);
        if (qd_.colorMode()) qd_.setForeColor({128, 132, 148});
        qd_.drawCenteredString({static_cast<int16_t>(height / 2), 0, static_cast<int16_t>(height / 2 + 16), static_cast<int16_t>(width)},
                               exists ? "This folder is empty." : "This folder has been moved to the Trash.");
        qd_.setForeColor({0, 0, 0});
        return;
    }

    MacRect savedClip = qd_.state().clipRect;
    MacRect body = savedClip;
    body.top = std::max(body.top, static_cast<int16_t>(w.rect.top + 22));
    qd_.setClipRect(body);
    int cols = std::max(1, (width - 24) / 92);
    for (int d = 0; d < count; ++d) {
        const auto& it = (*items)[static_cast<size_t>(d)];
        int ix = 32 + (d % cols) * 92;
        int iy = 30 + (d / cols) * 64 - w.scrollY;
        bool sel = (w.selectedItem == d);
        const char* const* art = it.isFolder ? colorArtFolder()
                               : (!it.clippingText.empty()) ? colorArtTextClipping()
                               : (it.iconType == 1) ? colorArtPaintApp()
                               : (it.iconType == 2) ? colorArtDocument()
                               : (it.iconType == 3) ? colorArt68kChip()
                               : colorArtAppDiamond();
        const Icon32& bmp = it.isFolder ? iconFolder()
                          : (!it.clippingText.empty()) ? iconTextClipping()
                          : (it.iconType == 1) ? iconPaintApp()
                          : (it.iconType == 2) ? iconDocument()
                          : (it.iconType == 3) ? icon68kChip()
                          : iconAppDiamond();
        if (qd_.colorMode()) qd_.drawColorIcon32(art, ix, iy, sel);
        else qd_.drawIcon32(bmp.img, bmp.mask, ix, iy, sel);

        std::string label = it.name;
        while (label.size() > 4 && BitmapFonts::stringWidth(FONT_GENEVA, label) > 86) label.pop_back();
        int tw = BitmapFonts::stringWidth(FONT_GENEVA, label);
        MacRect lr = {static_cast<int16_t>(iy + 35), static_cast<int16_t>(ix + 16 - tw / 2 - 3),
                      static_cast<int16_t>(iy + 48), static_cast<int16_t>(ix + 16 + tw / 2 + 3)};
        if (sel) {
            if (qd_.colorMode()) qd_.fillRectRGB(lr, {51, 102, 204});
            else qd_.fillRect(lr, QuickDraw::PAT_BLACK);
            qd_.state().txMode = srcBic;
        }
        qd_.state().txFace = it.isAlias ? STYLE_ITALIC : STYLE_PLAIN;
        qd_.drawCenteredString(lr, label);
        qd_.state().txFace = STYLE_PLAIN;
        qd_.state().txMode = srcOr;
    }
    qd_.setClipRect(savedClip);
}

void MacDesktop::renderMenuBlink() {
    if (menuBlinkRect_.empty()) return;
    qd_.resetClip();
    qd_.setOrigin(0, 0);
    qd_.penNormal();
    MacRect r = menuBlinkRect_;
    qd_.fillRect({static_cast<int16_t>(r.top + 2), r.right, static_cast<int16_t>(r.bottom + 2), static_cast<int16_t>(r.right + 2)}, QuickDraw::PAT_BLACK);
    qd_.fillRect({r.bottom, static_cast<int16_t>(r.left + 2), static_cast<int16_t>(r.bottom + 2), static_cast<int16_t>(r.right + 2)}, QuickDraw::PAT_BLACK);
    bool lit = ((menuBlinkTicks_ / 4) & 1) == 0;
    if (lit) {
        if (qd_.colorMode()) qd_.fillRectRGB(r, {51, 102, 204});
        else qd_.fillRect(r, QuickDraw::PAT_BLACK);
    } else {
        qd_.fillRect(r, QuickDraw::PAT_WHITE);
    }
    qd_.frameRect({static_cast<int16_t>(r.top - 1), static_cast<int16_t>(r.left - 1),
                   static_cast<int16_t>(r.bottom + 1), static_cast<int16_t>(r.right + 1)});
    qd_.state().txFont = FONT_CHICAGO;
    qd_.state().txMode = lit ? srcBic : srcOr;
    qd_.drawStringAt(static_cast<int16_t>(r.left + 15), static_cast<int16_t>(r.top + 12), menuBlinkLabel_);
    qd_.state().txMode = srcOr;
}

// =========================================================================
// Mac OS 7.5.5 Script Editor: clean-room mini AppleScript interpreter
// =========================================================================

namespace {

struct ASValue {
    enum Type { Num, Str, Bool } type = Num;
    double num = 0.0;
    std::string str;
    bool b = false;
    static ASValue number(double v) { ASValue x; x.type = Num; x.num = v; return x; }
    static ASValue string(const std::string& s) { ASValue x; x.type = Str; x.str = s; return x; }
    static ASValue boolean(bool v) { ASValue x; x.type = Bool; x.b = v; return x; }
};

std::string asNumberText(double v) {
    char buf[48];
    if (std::fabs(v - std::round(v)) < 1e-9 && std::fabs(v) < 1e15) {
        std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(std::llround(v)));
    } else {
        std::snprintf(buf, sizeof(buf), "%.10g", v);
    }
    return buf;
}

std::string asToText(const ASValue& v) {
    if (v.type == ASValue::Num) return asNumberText(v.num);
    if (v.type == ASValue::Bool) return v.b ? "true" : "false";
    return v.str;
}

std::string asDisplay(const ASValue& v) {
    return (v.type == ASValue::Str) ? ("\"" + v.str + "\"") : asToText(v);
}

bool asToNumber(const ASValue& v, double& out) {
    if (v.type == ASValue::Num) { out = v.num; return true; }
    if (v.type == ASValue::Bool) return false;
    const char* s = v.str.c_str();
    char* end = nullptr;
    out = std::strtod(s, &end);
    if (end == s) return false;
    while (*end == ' ') ++end;
    return *end == '\0';
}

std::string asLower(const std::string& s) {
    std::string o(s);
    for (auto& c : o) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return o;
}

struct ASToken {
    enum Kind { Word, Number, String, Op } kind = Word;
    std::string text;   // Word: lower-cased; Op: operator; String: contents
    double num = 0.0;
};

bool asTokenize(const std::string& line, std::vector<ASToken>& out, std::string& err) {
    size_t i = 0;
    while (i < line.size()) {
        char c = line[i];
        if (c == ' ' || c == '\t' || c == '\r') { ++i; continue; }
        if (c == '-' && i + 1 < line.size() && line[i + 1] == '-') break; // Comment
        if (c == '#') break;                                               // Comment
        if (c == '"') {
            size_t e = line.find('"', i + 1);
            if (e == std::string::npos) { err = "Expected '\"' but found end of line."; return false; }
            ASToken t; t.kind = ASToken::String; t.text = line.substr(i + 1, e - i - 1);
            out.push_back(t);
            i = e + 1;
            continue;
        }
        if (std::isdigit(static_cast<unsigned char>(c)) || (c == '.' && i + 1 < line.size() && std::isdigit(static_cast<unsigned char>(line[i + 1])))) {
            size_t e = i;
            while (e < line.size() && (std::isdigit(static_cast<unsigned char>(line[e])) || line[e] == '.')) ++e;
            ASToken t; t.kind = ASToken::Number; t.text = line.substr(i, e - i); t.num = std::atof(t.text.c_str());
            out.push_back(t);
            i = e;
            continue;
        }
        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
            size_t e = i;
            while (e < line.size() && (std::isalnum(static_cast<unsigned char>(line[e])) || line[e] == '_')) ++e;
            ASToken t; t.kind = ASToken::Word; t.text = asLower(line.substr(i, e - i));
            out.push_back(t);
            i = e;
            continue;
        }
        if ((c == '<' || c == '>') && i + 1 < line.size() && line[i + 1] == '=') {
            ASToken t; t.kind = ASToken::Op; t.text = line.substr(i, 2); out.push_back(t); i += 2; continue;
        }
        if (std::string("+-*/&()=<>,").find(c) != std::string::npos) {
            ASToken t; t.kind = ASToken::Op; t.text = std::string(1, c); out.push_back(t); ++i; continue;
        }
        err = std::string("Unknown token \"") + c + "\".";
        return false;
    }
    return true;
}

enum class EK { Num, Str, Bool, Var, Neg, Not, Bin, CountItems };

struct ASExpr {
    EK k = EK::Num;
    double num = 0.0;
    std::string s;
    std::string op;
    std::unique_ptr<ASExpr> a, b;
};

enum class SK { Beep, Say, Dialog, Set, Repeat, RepeatWith, If, Return, Expr,
                FinderOpenWindow, FinderNewFolder, FinderScreenSaver, FinderEmptyTrash, OpenLocation };

struct ASStmt {
    SK k = SK::Expr;
    int line = 0;
    std::string var;
    std::string target; // tell target for logging
    std::unique_ptr<ASExpr> e1, e2, e3;
    std::vector<ASStmt> body, elseBody;
};

const char* const kASReserved[] = {"tell", "end", "repeat", "times", "with", "from", "to", "if", "then", "else",
                                   "set", "return", "display", "dialog", "say", "using", "beep", "application",
                                   "and", "or", "not", "is", "mod", "div", "true", "false", "open", "location"};

bool asIsReserved(const std::string& w) {
    for (const char* r : kASReserved) if (w == r) return true;
    return false;
}

class ASParser {
public:
    explicit ASParser(const std::string& src) {
        size_t pos = 0;
        int no = 1;
        while (pos <= src.size()) {
            size_t nl = src.find('\n', pos);
            std::string ln = src.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
            rawLines_.push_back(ln);
            lineNo_.push_back(no++);
            if (nl == std::string::npos) break;
            pos = nl + 1;
        }
    }

    bool parse(std::vector<ASStmt>& out, std::string& err, int& errLine) {
        lines_.clear();
        for (size_t i = 0; i < rawLines_.size(); ++i) {
            std::vector<ASToken> toks;
            std::string terr;
            if (!asTokenize(rawLines_[i], toks, terr)) { err = terr; errLine = lineNo_[i]; return false; }
            lines_.push_back(std::move(toks));
        }
        li_ = 0;
        std::string term;
        if (!parseBlock(out, {}, term)) { err = err_; errLine = errLine_; return false; }
        return true;
    }

private:
    std::vector<std::string> rawLines_;
    std::vector<int> lineNo_;
    std::vector<std::vector<ASToken>> lines_;
    size_t li_ = 0;
    const std::vector<ASToken>* toks_ = nullptr;
    size_t ti_ = 0;
    std::string tell_;
    std::string err_;
    int errLine_ = 0;

    bool fail(const std::string& msg) {
        if (err_.empty()) {
            err_ = msg;
            errLine_ = (li_ < lineNo_.size()) ? lineNo_[li_] : (lineNo_.empty() ? 1 : lineNo_.back());
        }
        return false;
    }
    bool atEnd() const { return !toks_ || ti_ >= toks_->size(); }
    const ASToken* peek(size_t ahead = 0) const {
        return (toks_ && ti_ + ahead < toks_->size()) ? &(*toks_)[ti_ + ahead] : nullptr;
    }
    bool isWord(const char* w, size_t ahead = 0) const {
        const ASToken* t = peek(ahead);
        return t && t->kind == ASToken::Word && t->text == w;
    }
    bool isOp(const char* o) const {
        const ASToken* t = peek();
        return t && t->kind == ASToken::Op && t->text == o;
    }
    std::string describe(const ASToken* t) const {
        if (!t) return "end of line";
        if (t->kind == ASToken::String) return "\"" + t->text + "\"";
        return "\"" + t->text + "\"";
    }
    bool expectWord(const char* w) {
        if (isWord(w)) { ++ti_; return true; }
        return fail(std::string("Expected \"") + w + "\" but found " + describe(peek()) + ".");
    }

    // Parses lines until a terminator line ("end ..." / "else") listed in `terms` (or end of script).
    bool parseBlock(std::vector<ASStmt>& out, const std::vector<std::string>& terms, std::string& foundTerm) {
        while (li_ < lines_.size()) {
            toks_ = &lines_[li_];
            ti_ = 0;
            if (toks_->empty()) { ++li_; continue; }
            const ASToken& first = (*toks_)[0];
            if (first.kind == ASToken::Word && (first.text == "end" || first.text == "else")) {
                std::string t = first.text;
                if (t == "end" && toks_->size() > 1 && (*toks_)[1].kind == ASToken::Word) t += " " + (*toks_)[1].text;
                for (const auto& want : terms) {
                    if (t == want || (first.text == "end" && toks_->size() == 1 && want.rfind("end", 0) == 0) ||
                        (first.text == "else" && want == "else")) {
                        foundTerm = (first.text == "else") ? "else" : want;
                        if (first.text == "else") ti_ = 1; else ti_ = toks_->size();
                        ++li_;
                        return true;
                    }
                }
                return fail("Expected " + (terms.empty() ? std::string("end of script") : ("\"" + terms[0] + "\"")) +
                            " but found \"" + t + "\".");
            }
            ASStmt st;
            if (!parseStatement(st)) return false;
            out.push_back(std::move(st));
        }
        if (!terms.empty()) {
            li_ = lines_.empty() ? 0 : lines_.size() - 1;
            return fail("Expected \"" + terms[0] + "\" but found end of script.");
        }
        return true;
    }

    bool requireLineEnd() {
        if (!atEnd()) return fail("Expected end of line but found " + describe(peek()) + ".");
        return true;
    }

    // Parses a statement starting at the current token; consumes its line (and nested block lines).
    bool parseStatement(ASStmt& st) {
        st.line = lineNo_[li_];
        st.target = tell_;
        bool single = parseSimpleOrBlockHead(st);
        if (!single) return false;
        return true;
    }

    bool parseSimpleOrBlockHead(ASStmt& st) {
        size_t myLine = li_;
        if (isWord("repeat")) {
            ++ti_;
            if (isWord("with")) {
                ++ti_;
                const ASToken* v = peek();
                if (!v || v->kind != ASToken::Word || asIsReserved(v->text)) return fail("Expected variable name but found " + describe(v) + ".");
                st.var = v->text; ++ti_;
                if (!expectWord("from")) return false;
                st.e1 = parseExpr(); if (!st.e1) return false;
                if (!expectWord("to")) return false;
                st.e2 = parseExpr(); if (!st.e2) return false;
                st.k = SK::RepeatWith;
            } else {
                st.e1 = parseExpr(); if (!st.e1) return false;
                if (!expectWord("times")) return false;
                st.k = SK::Repeat;
            }
            if (!requireLineEnd()) return false;
            li_ = myLine + 1;
            std::string term;
            return parseBlock(st.body, {"end repeat"}, term);
        }
        if (isWord("if")) {
            ++ti_;
            st.k = SK::If;
            st.e1 = parseExpr(); if (!st.e1) return false;
            if (!expectWord("then")) return false;
            if (!atEnd()) { // Single-line "if cond then statement"
                ASStmt inner;
                inner.line = st.line;
                inner.target = tell_;
                if (!parseInline(inner)) return false;
                st.body.push_back(std::move(inner));
                li_ = myLine + 1;
                return true;
            }
            li_ = myLine + 1;
            std::string term;
            if (!parseBlock(st.body, {"end if", "else"}, term)) return false;
            if (term == "else") {
                std::string term2;
                if (!parseBlock(st.elseBody, {"end if"}, term2)) return false;
            }
            return true;
        }
        if (isWord("tell")) {
            ++ti_;
            if (!expectWord("application")) return false;
            const ASToken* app = peek();
            if (!app || app->kind != ASToken::String) return fail("Expected application name but found " + describe(app) + ".");
            std::string an = asLower(app->text);
            ++ti_;
            std::string target;
            if (an == "finder") target = "Finder";
            else if (an == "macweb" || an == "macweb 7.5") target = "MacWeb";
            else return fail("Can't find application \"" + app->text + "\".");
            std::string saved = tell_;
            if (isWord("to")) { // tell application "X" to <command>
                ++ti_;
                tell_ = target;
                st.target = target;
                bool ok = parseInline(st);
                tell_ = saved;
                li_ = myLine + 1;
                return ok;
            }
            if (!requireLineEnd()) return false;
            li_ = myLine + 1;
            tell_ = target;
            // Represent the tell block as an always-true If containing the body
            st.k = SK::If;
            st.e1 = std::make_unique<ASExpr>();
            st.e1->k = EK::Bool;
            st.e1->num = 1.0;
            std::string term;
            bool ok = parseBlock(st.body, {"end tell"}, term);
            tell_ = saved;
            return ok;
        }
        bool ok = parseInline(st);
        li_ = myLine + 1;
        return ok;
    }

    // Single-line statements (no nested blocks)
    bool parseInline(ASStmt& st) {
        if (isWord("beep")) {
            ++ti_;
            st.k = SK::Beep;
            if (!atEnd()) { st.e1 = parseExpr(); if (!st.e1) return false; }
            return requireLineEnd();
        }
        if (isWord("say")) {
            ++ti_;
            st.k = SK::Say;
            st.e1 = parseExpr(); if (!st.e1) return false;
            if (isWord("using")) { ++ti_; st.e2 = parseExpr(); if (!st.e2) return false; }
            return requireLineEnd();
        }
        if (isWord("display")) {
            ++ti_;
            if (!expectWord("dialog")) return false;
            st.k = SK::Dialog;
            st.e1 = parseExpr(); if (!st.e1) return false;
            return requireLineEnd();
        }
        if (isWord("set")) {
            ++ti_;
            const ASToken* v = peek();
            if (!v || v->kind != ASToken::Word || asIsReserved(v->text)) return fail("Expected variable name but found " + describe(v) + ".");
            st.var = v->text; ++ti_;
            if (!expectWord("to")) return false;
            st.k = SK::Set;
            st.e1 = parseExpr(); if (!st.e1) return false;
            return requireLineEnd();
        }
        if (isWord("return")) {
            ++ti_;
            st.k = SK::Return;
            if (!atEnd()) { st.e1 = parseExpr(); if (!st.e1) return false; }
            return requireLineEnd();
        }
        if (isWord("open") && isWord("location", 1)) {
            ti_ += 2;
            st.k = SK::OpenLocation;
            st.e1 = parseExpr(); if (!st.e1) return false;
            return requireLineEnd();
        }
        if (tell_ == "Finder") {
            if (isWord("open") && isWord("window", 1)) {
                ti_ += 2;
                st.k = SK::FinderOpenWindow;
                if (!atEnd()) { st.e1 = parseExpr(); if (!st.e1) return false; }
                return requireLineEnd();
            }
            if (isWord("open") && isWord("startup", 1) && isWord("disk", 2)) {
                ti_ += 3;
                st.k = SK::FinderOpenWindow;
                return requireLineEnd();
            }
            if ((isWord("make") && isWord("new", 1) && isWord("folder", 2)) || (isWord("new") && isWord("folder", 1))) {
                ti_ += isWord("make") ? 3 : 2;
                st.k = SK::FinderNewFolder;
                return requireLineEnd();
            }
            if (isWord("start") && isWord("screen", 1) && isWord("saver", 2)) {
                ti_ += 3;
                st.k = SK::FinderScreenSaver;
                return requireLineEnd();
            }
            if (isWord("empty") && isWord("trash", 1)) {
                ti_ += 2;
                st.k = SK::FinderEmptyTrash;
                return requireLineEnd();
            }
        }
        if (isWord("tell") || isWord("repeat") || isWord("if")) {
            return fail("Expected end of line but found " + describe(peek()) + ".");
        }
        st.k = SK::Expr;
        st.e1 = parseExpr(); if (!st.e1) return false;
        return requireLineEnd();
    }

    std::unique_ptr<ASExpr> bin(const std::string& op, std::unique_ptr<ASExpr> a, std::unique_ptr<ASExpr> b) {
        auto e = std::make_unique<ASExpr>();
        e->k = EK::Bin; e->op = op; e->a = std::move(a); e->b = std::move(b);
        return e;
    }

    std::unique_ptr<ASExpr> parseExpr() { return parseOr(); }

    std::unique_ptr<ASExpr> parseOr() {
        auto l = parseAnd(); if (!l) return nullptr;
        while (isWord("or")) { ++ti_; auto r = parseAnd(); if (!r) return nullptr; l = bin("or", std::move(l), std::move(r)); }
        return l;
    }
    std::unique_ptr<ASExpr> parseAnd() {
        auto l = parseNot(); if (!l) return nullptr;
        while (isWord("and")) { ++ti_; auto r = parseNot(); if (!r) return nullptr; l = bin("and", std::move(l), std::move(r)); }
        return l;
    }
    std::unique_ptr<ASExpr> parseNot() {
        if (isWord("not")) {
            ++ti_;
            auto a = parseNot(); if (!a) return nullptr;
            auto e = std::make_unique<ASExpr>(); e->k = EK::Not; e->a = std::move(a);
            return e;
        }
        return parseCmp();
    }
    std::unique_ptr<ASExpr> parseCmp() {
        auto l = parseConcat(); if (!l) return nullptr;
        std::string op;
        if (isOp("=")) { ++ti_; op = "="; }
        else if (isOp("<")) { ++ti_; op = "<"; }
        else if (isOp(">")) { ++ti_; op = ">"; }
        else if (isOp("<=")) { ++ti_; op = "<="; }
        else if (isOp(">=")) { ++ti_; op = ">="; }
        else if (isWord("is")) {
            ++ti_;
            if (isWord("not")) { ++ti_; op = "!="; }
            else if (isWord("greater") && isWord("than", 1)) { ti_ += 2; op = ">"; }
            else if (isWord("less") && isWord("than", 1)) { ti_ += 2; op = "<"; }
            else if (isWord("equal") && isWord("to", 1)) { ti_ += 2; op = "="; }
            else op = "=";
        }
        if (op.empty()) return l;
        auto r = parseConcat(); if (!r) return nullptr;
        return bin(op, std::move(l), std::move(r));
    }
    std::unique_ptr<ASExpr> parseConcat() {
        auto l = parseAdd(); if (!l) return nullptr;
        while (isOp("&")) { ++ti_; auto r = parseAdd(); if (!r) return nullptr; l = bin("&", std::move(l), std::move(r)); }
        return l;
    }
    std::unique_ptr<ASExpr> parseAdd() {
        auto l = parseMul(); if (!l) return nullptr;
        while (isOp("+") || isOp("-")) {
            std::string op = peek()->text; ++ti_;
            auto r = parseMul(); if (!r) return nullptr;
            l = bin(op, std::move(l), std::move(r));
        }
        return l;
    }
    std::unique_ptr<ASExpr> parseMul() {
        auto l = parseUnary(); if (!l) return nullptr;
        while (isOp("*") || isOp("/") || isWord("mod") || isWord("div")) {
            std::string op = peek()->text; ++ti_;
            auto r = parseUnary(); if (!r) return nullptr;
            l = bin(op, std::move(l), std::move(r));
        }
        return l;
    }
    std::unique_ptr<ASExpr> parseUnary() {
        if (isOp("-")) {
            ++ti_;
            auto a = parseUnary(); if (!a) return nullptr;
            auto e = std::make_unique<ASExpr>(); e->k = EK::Neg; e->a = std::move(a);
            return e;
        }
        return parsePrimary();
    }
    std::unique_ptr<ASExpr> parsePrimary() {
        const ASToken* t = peek();
        if (!t) { fail("Expected expression but found end of line."); return nullptr; }
        auto e = std::make_unique<ASExpr>();
        if (t->kind == ASToken::Number) { e->k = EK::Num; e->num = t->num; ++ti_; return e; }
        if (t->kind == ASToken::String) { e->k = EK::Str; e->s = t->text; ++ti_; return e; }
        if (t->kind == ASToken::Op && t->text == "(") {
            ++ti_;
            auto inner = parseExpr(); if (!inner) return nullptr;
            if (!isOp(")")) { fail("Expected \")\" but found " + describe(peek()) + "."); return nullptr; }
            ++ti_;
            return inner;
        }
        if (t->kind == ASToken::Word) {
            if (t->text == "true" || t->text == "false") { e->k = EK::Bool; e->num = (t->text == "true") ? 1.0 : 0.0; ++ti_; return e; }
            if (t->text == "count" && (isWord("items", 1) || (isWord("of", 1) && isWord("items", 2)))) {
                if (tell_ != "Finder") { fail("\"count items\" must be inside tell application \"Finder\"."); return nullptr; }
                ti_ += isWord("of", 1) ? 3 : 2;
                e->k = EK::CountItems;
                return e;
            }
            if (!asIsReserved(t->text)) { e->k = EK::Var; e->s = t->text; ++ti_; return e; }
        }
        fail("Expected expression but found " + describe(t) + ".");
        return nullptr;
    }
};

struct ASHost {
    std::function<void(int)> beep;
    std::function<void(const std::string&, const std::string&)> say;
    std::function<void(const std::string&)> dialog;
    std::function<bool(const std::string&, std::string&)> openWindow;
    std::function<std::string()> newFolder;
    std::function<void()> screenSaver;
    std::function<void()> emptyTrash;
    std::function<int()> countItems;
    std::function<void(const std::string&)> openLocation;
    std::function<void(const std::string&)> log;
};

class ASInterp {
public:
    explicit ASInterp(ASHost& h) : host_(h) {}
    std::vector<std::pair<std::string, ASValue>> vars;

    bool run(const std::vector<ASStmt>& prog, ASValue& result, bool& hasResult, std::string& err, int& errLine) {
        bool ret = false;
        hasResult_ = false;
        bool ok = exec(prog, ret);
        result = last_;
        hasResult = hasResult_;
        if (!ok) { err = err_; errLine = errLine_; }
        return ok;
    }

private:
    ASHost& host_;
    int steps_ = 0;
    int line_ = 0;
    std::string err_;
    int errLine_ = 0;
    ASValue last_;
    bool hasResult_ = false;

    bool fail(const std::string& m) { if (err_.empty()) { err_ = m; errLine_ = line_; } return false; }

    ASValue* lookup(const std::string& n) {
        for (auto& kv : vars) if (kv.first == n) return &kv.second;
        return nullptr;
    }
    void assign(const std::string& n, const ASValue& v) {
        if (ASValue* p = lookup(n)) *p = v;
        else vars.emplace_back(n, v);
    }

    bool toText(const ASExpr& e, std::string& out) {
        ASValue v;
        if (!eval(e, v)) return false;
        out = asToText(v);
        return true;
    }

    bool exec(const std::vector<ASStmt>& block, bool& ret) {
        for (const auto& st : block) {
            line_ = st.line;
            if (++steps_ > 20000) return fail("Script stopped: too many steps (possible endless loop).");
            switch (st.k) {
                case SK::Beep: {
                    int n = 1;
                    if (st.e1) {
                        ASValue v; double d = 0;
                        if (!eval(*st.e1, v)) return false;
                        if (!asToNumber(v, d)) return fail("Can't make " + asDisplay(v) + " into type number.");
                        n = std::clamp(static_cast<int>(d), 0, 10);
                    }
                    host_.log(n == 1 ? "beep" : ("beep " + std::to_string(n)));
                    host_.beep(n);
                    break;
                }
                case SK::Say: {
                    std::string text, voice;
                    if (!toText(*st.e1, text)) return false;
                    if (st.e2 && !toText(*st.e2, voice)) return false;
                    host_.log("say \"" + text + "\"" + (voice.empty() ? "" : (" using \"" + voice + "\"")));
                    host_.say(text, voice);
                    break;
                }
                case SK::Dialog: {
                    std::string text;
                    if (!toText(*st.e1, text)) return false;
                    host_.log("display dialog \"" + text + "\"");
                    host_.dialog(text);
                    last_ = ASValue::string("OK");
                    hasResult_ = true;
                    break;
                }
                case SK::Set: {
                    ASValue v;
                    if (!eval(*st.e1, v)) return false;
                    assign(st.var, v);
                    last_ = v;
                    hasResult_ = true;
                    break;
                }
                case SK::Repeat: {
                    ASValue v; double d = 0;
                    if (!eval(*st.e1, v)) return false;
                    if (!asToNumber(v, d)) return fail("Can't make " + asDisplay(v) + " into type number.");
                    int n = std::clamp(static_cast<int>(d), 0, 10000);
                    for (int i = 0; i < n; ++i) {
                        if (!exec(st.body, ret)) return false;
                        if (ret) return true;
                    }
                    break;
                }
                case SK::RepeatWith: {
                    ASValue a, b; double from = 0, to = 0;
                    if (!eval(*st.e1, a) || !eval(*st.e2, b)) return false;
                    if (!asToNumber(a, from)) return fail("Can't make " + asDisplay(a) + " into type number.");
                    if (!asToNumber(b, to)) return fail("Can't make " + asDisplay(b) + " into type number.");
                    long long f = std::llround(from), t = std::llround(to);
                    if (t - f > 10000) t = f + 10000;
                    for (long long i = f; i <= t; ++i) {
                        assign(st.var, ASValue::number(static_cast<double>(i)));
                        if (!exec(st.body, ret)) return false;
                        if (ret) return true;
                    }
                    break;
                }
                case SK::If: {
                    ASValue c;
                    if (!eval(*st.e1, c)) return false;
                    bool truth = (c.type == ASValue::Bool) ? c.b : (c.type == ASValue::Num ? c.num != 0.0 : !c.str.empty());
                    if (c.type == ASValue::Str) return fail("Can't make " + asDisplay(c) + " into type boolean.");
                    if (!exec(truth ? st.body : st.elseBody, ret)) return false;
                    if (ret) return true;
                    break;
                }
                case SK::Return: {
                    if (st.e1) {
                        ASValue v;
                        if (!eval(*st.e1, v)) return false;
                        last_ = v;
                        hasResult_ = true;
                    }
                    ret = true;
                    return true;
                }
                case SK::Expr: {
                    ASValue v;
                    if (!eval(*st.e1, v)) return false;
                    last_ = v;
                    hasResult_ = true;
                    break;
                }
                case SK::FinderOpenWindow: {
                    std::string name = "Macintosh HD";
                    if (st.e1 && !toText(*st.e1, name)) return false;
                    host_.log("tell application \"Finder\": open window \"" + name + "\"");
                    std::string e;
                    if (!host_.openWindow(name, e)) return fail(e);
                    break;
                }
                case SK::FinderNewFolder: {
                    host_.log("tell application \"Finder\": make new folder");
                    last_ = ASValue::string(host_.newFolder());
                    hasResult_ = true;
                    break;
                }
                case SK::FinderScreenSaver:
                    host_.log("tell application \"Finder\": start screen saver");
                    host_.screenSaver();
                    break;
                case SK::FinderEmptyTrash:
                    host_.log("tell application \"Finder\": empty trash");
                    host_.emptyTrash();
                    break;
                case SK::OpenLocation: {
                    std::string url;
                    if (!toText(*st.e1, url)) return false;
                    host_.log("tell application \"MacWeb\": open location \"" + url + "\"");
                    host_.openLocation(url);
                    break;
                }
            }
        }
        return true;
    }

    bool eval(const ASExpr& e, ASValue& out) {
        switch (e.k) {
            case EK::Num: out = ASValue::number(e.num); return true;
            case EK::Str: out = ASValue::string(e.s); return true;
            case EK::Bool: out = ASValue::boolean(e.num != 0.0); return true;
            case EK::CountItems: out = ASValue::number(host_.countItems()); return true;
            case EK::Var: {
                ASValue* v = lookup(e.s);
                if (!v) return fail("The variable " + e.s + " is not defined.");
                out = *v;
                return true;
            }
            case EK::Neg: {
                ASValue a; double d = 0;
                if (!eval(*e.a, a)) return false;
                if (!asToNumber(a, d)) return fail("Can't make " + asDisplay(a) + " into type number.");
                out = ASValue::number(-d);
                return true;
            }
            case EK::Not: {
                ASValue a;
                if (!eval(*e.a, a)) return false;
                if (a.type != ASValue::Bool) return fail("Can't make " + asDisplay(a) + " into type boolean.");
                out = ASValue::boolean(!a.b);
                return true;
            }
            case EK::Bin: {
                ASValue a, b;
                if (!eval(*e.a, a) || !eval(*e.b, b)) return false;
                const std::string& op = e.op;
                if (op == "&") { out = ASValue::string(asToText(a) + asToText(b)); return true; }
                if (op == "and" || op == "or") {
                    if (a.type != ASValue::Bool || b.type != ASValue::Bool) return fail("Can't make value into type boolean.");
                    out = ASValue::boolean(op == "and" ? (a.b && b.b) : (a.b || b.b));
                    return true;
                }
                double x = 0, y = 0;
                bool nx = asToNumber(a, x), ny = asToNumber(b, y);
                if (op == "=" || op == "!=" || op == "<" || op == ">" || op == "<=" || op == ">=") {
                    int cmp = 0;
                    if (nx && ny) cmp = (x < y) ? -1 : (x > y ? 1 : 0);
                    else if (a.type == ASValue::Bool && b.type == ASValue::Bool) cmp = (a.b == b.b) ? 0 : 1;
                    else {
                        std::string sa = asLower(asToText(a)), sb = asLower(asToText(b));
                        cmp = (sa < sb) ? -1 : (sa > sb ? 1 : 0);
                    }
                    bool r = (op == "=") ? cmp == 0 : (op == "!=") ? cmp != 0 : (op == "<") ? cmp < 0
                           : (op == ">") ? cmp > 0 : (op == "<=") ? cmp <= 0 : cmp >= 0;
                    out = ASValue::boolean(r);
                    return true;
                }
                if (!nx) return fail("Can't make " + asDisplay(a) + " into type number.");
                if (!ny) return fail("Can't make " + asDisplay(b) + " into type number.");
                if (op == "+") out = ASValue::number(x + y);
                else if (op == "-") out = ASValue::number(x - y);
                else if (op == "*") out = ASValue::number(x * y);
                else if (op == "/" || op == "div" || op == "mod") {
                    if (y == 0.0) return fail("Can't divide " + asNumberText(x) + " by zero.");
                    if (op == "/") out = ASValue::number(x / y);
                    else if (op == "div") out = ASValue::number(std::trunc(x / y));
                    else out = ASValue::number(std::fmod(x, y));
                } else {
                    return fail("Unknown operator \"" + op + "\".");
                }
                return true;
            }
        }
        return fail("Unknown expression.");
    }
};

struct ScriptPresetDef {
    const char* name;
    const char* source;
};

const ScriptPresetDef kScriptPresets[] = {
    {"Hello Mac",
     "-- Greet the user the System 7 way\n"
     "set greeting to \"Hello from Mac OS 7.5.5\"\n"
     "display dialog greeting\n"
     "return greeting & \"!\"\n"},
    {"Countdown",
     "-- Beep three times, then announce it\n"
     "set total to 0\n"
     "repeat with i from 1 to 3\n"
     "  beep\n"
     "  set total to total + i\n"
     "end repeat\n"
     "say \"Countdown complete\" using \"Victoria\"\n"
     "return total\n"},
    {"Finder Tour",
     "tell application \"Finder\"\n"
     "  open window \"Macintosh HD\"\n"
     "  make new folder\n"
     "  set n to count items\n"
     "end tell\n"
     "return \"Items on disk: \" & n\n"},
    {"Web Trip",
     "tell application \"MacWeb\"\n"
     "  open location \"about:jstest\"\n"
     "end tell\n"
     "return \"Opened the QuickJS demo\"\n"},
    {"Math & Logic",
     "set x to 6 * 7\n"
     "if x > 40 then\n"
     "  set verdict to \"big\"\n"
     "else\n"
     "  set verdict to \"small\"\n"
     "end if\n"
     "return verdict & \" \" & x\n"},
};
constexpr int kScriptPresetCount = static_cast<int>(sizeof(kScriptPresets) / sizeof(kScriptPresets[0]));

} // namespace

int MacDesktop::scriptPresetCount() { return kScriptPresetCount; }

void MacDesktop::loadScriptPreset(int idx) {
    scriptPreset_ = ((idx % kScriptPresetCount) + kScriptPresetCount) % kScriptPresetCount;
    scriptSource_ = kScriptPresets[scriptPreset_].source;
    scriptCursor_ = scriptSource_.size();
    scriptScrollLine_ = 0;
    scriptErrorLine_ = 0;
    scriptError_.clear();
    scriptStatus_ = std::string("Loaded sample: ") + kScriptPresets[scriptPreset_].name;
    dirty_ = true;
}

void MacDesktop::openScriptEditor() {
    openOrFocusWindow(DeskWinKind::ScriptEditor, "Script Editor", defaultRectForKind(DeskWinKind::ScriptEditor));
}

void MacDesktop::setScriptSource(const std::string& src) {
    scriptSource_ = src;
    scriptCursor_ = scriptSource_.size();
    scriptScrollLine_ = 0;
    scriptErrorLine_ = 0;
    scriptError_.clear();
    dirty_ = true;
}

bool MacDesktop::checkScriptSyntax() {
    ASParser parser(scriptSource_);
    std::vector<ASStmt> prog;
    std::string err;
    int line = 0;
    scriptError_.clear();
    scriptErrorLine_ = 0;
    if (!parser.parse(prog, err, line)) {
        scriptError_ = "Syntax Error (line " + std::to_string(line) + "): " + err;
        scriptErrorLine_ = line;
        scriptStatus_ = "Syntax error";
        if (onBeep) onBeep();
        dirty_ = true;
        return false;
    }
    scriptStatus_ = "Syntax OK";
    dirty_ = true;
    return true;
}

bool MacDesktop::runScript() {
    scriptLog_.clear();
    scriptResult_.clear();
    scriptVars_.clear();
    if (!checkScriptSyntax()) return false;
    ASParser parser(scriptSource_);
    std::vector<ASStmt> prog;
    std::string perr;
    int pline = 0;
    parser.parse(prog, perr, pline);

    ASHost host;
    host.log = [this](const std::string& l) { if (scriptLog_.size() < 200) scriptLog_.push_back(l); };
    host.beep = [this](int n) {
        scriptBeeps_ += n;
        for (int i = 0; i < std::min(n, 10); ++i) playAlertSound();
    };
    host.say = [this](const std::string& text, const std::string& voice) {
        int v = speechVoice_;
        std::string lv = asLower(voice);
        for (int i = 0; i < 4; ++i) if (lv == asLower(speechVoiceName(i))) v = i;
        static const double kWpm[4] = {180.0, 170.0, 150.0, 160.0};
        static const double kPitch[4] = {46.0, 62.0, 50.0, 56.0};
        if (auto* aud = tb_.audio()) aud->playSpeech(text, v, kWpm[v], kPitch[v]);
        scriptLastSpeech_ = text;
    };
    host.dialog = [this](const std::string& msg) {
        scriptLastDialog_ = msg;
        openOrFocusWindow(DeskWinKind::ScriptDialog, "Script Editor", defaultRectForKind(DeskWinKind::ScriptDialog));
    };
    host.openWindow = [this](const std::string& name, std::string& err) {
        std::string ln = asLower(name);
        if (ln == "macintosh hd" || ln == "startup disk") {
            openOrFocusWindow(DeskWinKind::FinderHD, "Macintosh HD", defaultRectForKind(DeskWinKind::FinderHD));
            return true;
        }
        if (ln == "trash") {
            openOrFocusWindow(DeskWinKind::FinderTrash, "Trash", defaultRectForKind(DeskWinKind::FinderTrash));
            return true;
        }
        int fid = userFolderIdByName(name);
        if (fid > 0) {
            openUserFolderById(fid, name);
            return true;
        }
        err = "Finder got an error: Can't get window \"" + name + "\".";
        return false;
    };
    host.newFolder = [this]() {
        openOrFocusWindow(DeskWinKind::FinderHD, "Macintosh HD", defaultRectForKind(DeskWinKind::FinderHD));
        createNewFolderInActiveFinder();
        std::string nm = hdItems_.empty() ? std::string("untitled folder") : hdItems_.back().name;
        return "folder \"" + nm + "\" of startup disk";
    };
    host.screenSaver = [this]() { startScreenSaver(); };
    host.emptyTrash = [this]() { if (!trashItems_.empty()) confirmEmptyTrash(); };
    host.countItems = [this]() { return static_cast<int>(hdItems_.size()); };
    host.openLocation = [this](const std::string& url) {
        webUrlInput_ = url;
        openOrFocusWindow(DeskWinKind::WebBrowser, "MacWeb 7.5 (litehtml + QuickJS)", defaultRectForKind(DeskWinKind::WebBrowser));
        tb_.webEngine().navigate(url);
        webUrlInput_ = tb_.webEngine().currentUrl().empty() ? url : tb_.webEngine().currentUrl();
        webUrlCursor_ = webUrlSelAnchor_ = webUrlInput_.size();
        syncActiveWebTabFromEngine();
    };

    ASInterp interp(host);
    ASValue result;
    bool hasResult = false;
    std::string err;
    int eline = 0;
    bool ok = interp.run(prog, result, hasResult, err, eline);
    for (const auto& kv : interp.vars) scriptVars_.emplace_back(kv.first, asDisplay(kv.second));
    if (!ok) {
        scriptError_ = "Execution Error (line " + std::to_string(eline) + "): " + err;
        scriptErrorLine_ = eline;
        scriptStatus_ = "Execution error";
        if (onBeep) onBeep();
        dirty_ = true;
        return false;
    }
    scriptResult_ = hasResult ? asDisplay(result) : std::string();
    scriptStatus_ = "Script ran successfully";
    dirty_ = true;
    return true;
}

void MacDesktop::stopScript() {
    scriptStatus_ = "Stopped";
    dirty_ = true;
}

std::string MacDesktop::scriptVariable(const std::string& name) const {
    std::string ln = asLower(name);
    for (const auto& kv : scriptVars_) if (kv.first == ln) return kv.second;
    return "";
}

void MacDesktop::renderScriptEditor(const DeskWindow& w, bool active) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();
    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {226, 228, 240});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Toolbar: Check Syntax | Run | Stop | Clear | Sample preset
    qd_.drawButton({4, 8, 24, 106}, "Check Syntax", false);
    qd_.drawButton({4, 112, 24, 158}, "Run", true);
    qd_.drawButton({4, 164, 24, 210}, "Stop", false);
    qd_.drawButton({4, 216, 24, 262}, "Clear", false);
    qd_.drawButton({4, 270, 24, static_cast<int16_t>(width - 8)},
                   std::string("Sample: ") + kScriptPresets[scriptPreset_].name, false);

    // Source pane with AppleScript syntax coloring
    MacRect src = {30, 8, static_cast<int16_t>(height - 118), static_cast<int16_t>(width - 8)};
    qd_.fillRect(src, QuickDraw::PAT_WHITE);
    qd_.frameRect(src);
    const int cw = BitmapFonts::charWidth(FONT_MONACO, 'm');
    const int lh = BitmapFonts::lineHeight(FONT_MONACO) + 1;
    const int asc = BitmapFonts::fontAscent(FONT_MONACO);
    int visLines = std::max(1, (src.height() - 6) / lh);

    std::vector<std::string> lines;
    {
        size_t pos = 0;
        while (true) {
            size_t nl = scriptSource_.find('\n', pos);
            lines.push_back(scriptSource_.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos));
            if (nl == std::string::npos) break;
            pos = nl + 1;
        }
    }
    size_t cur = std::min(scriptCursor_, scriptSource_.size());
    int curLine = 0, curCol = 0;
    for (size_t i = 0; i < cur; ++i) {
        if (scriptSource_[i] == '\n') { ++curLine; curCol = 0; } else ++curCol;
    }

    MacRect savedClip = qd_.state().clipRect;
    MacRect sClip = {
        static_cast<int16_t>(std::max<int>(savedClip.top, w.rect.top + src.top + 1)),
        static_cast<int16_t>(std::max<int>(savedClip.left, w.rect.left + src.left + 1)),
        static_cast<int16_t>(std::min<int>(savedClip.bottom, w.rect.top + src.bottom - 1)),
        static_cast<int16_t>(std::min<int>(savedClip.right, w.rect.left + src.right - 1))
    };
    qd_.setClipRect(sClip);
    qd_.state().txFont = FONT_MONACO;
    qd_.state().txMode = srcOr;
    static const char* const kKeywords[] = {"tell", "end", "repeat", "times", "with", "from", "to", "if", "then",
                                            "else", "set", "return", "display", "dialog", "say", "using", "beep",
                                            "application", "and", "or", "not", "is", "mod", "div", "true", "false",
                                            "open", "location", "window", "make", "new", "folder", "start", "screen",
                                            "saver", "count", "items", "of", "empty", "trash", "startup", "disk"};
    auto isKeyword = [&](const std::string& wd) {
        std::string lw = asLower(wd);
        for (const char* k : kKeywords) if (lw == k) return true;
        return false;
    };
    for (int vi = 0; vi < visLines; ++vi) {
        int lnIdx = scriptScrollLine_ + vi;
        if (lnIdx >= static_cast<int>(lines.size())) break;
        int y = src.top + 4 + vi * lh;
        if (lnIdx + 1 == scriptErrorLine_ && qd_.colorMode()) {
            qd_.fillRectRGB({static_cast<int16_t>(y), static_cast<int16_t>(src.left + 1),
                             static_cast<int16_t>(y + lh), static_cast<int16_t>(src.right - 1)}, {255, 222, 222});
        }
        const std::string& ln = lines[static_cast<size_t>(lnIdx)];
        size_t i = 0;
        while (i < ln.size()) {
            size_t j = i;
            RGBColor col = {0, 0, 0};
            uint8_t face = STYLE_PLAIN;
            if (ln[i] == '-' && i + 1 < ln.size() && ln[i + 1] == '-') {
                j = ln.size();
                col = {62, 130, 72};
                face = STYLE_ITALIC;
            } else if (ln[i] == '"') {
                size_t e = ln.find('"', i + 1);
                j = (e == std::string::npos) ? ln.size() : e + 1;
                col = {168, 40, 40};
            } else if (std::isalpha(static_cast<unsigned char>(ln[i]))) {
                while (j < ln.size() && (std::isalnum(static_cast<unsigned char>(ln[j])) || ln[j] == '_')) ++j;
                if (isKeyword(ln.substr(i, j - i))) { col = {24, 48, 196}; face = qd_.colorMode() ? STYLE_PLAIN : STYLE_UNDERLINE; }
            } else if (std::isdigit(static_cast<unsigned char>(ln[i]))) {
                while (j < ln.size() && (std::isdigit(static_cast<unsigned char>(ln[j])) || ln[j] == '.')) ++j;
                col = {136, 52, 168};
            } else {
                ++j;
            }
            if (qd_.colorMode()) qd_.setForeColor(col);
            qd_.state().txFace = face;
            qd_.drawStringAt(static_cast<int16_t>(src.left + 6 + static_cast<int>(i) * cw), static_cast<int16_t>(y + asc),
                             ln.substr(i, j - i));
            qd_.state().txFace = STYLE_PLAIN;
            i = j;
        }
        qd_.setForeColor({0, 0, 0});
    }
    if (active && caretVisible() && curLine >= scriptScrollLine_ && curLine < scriptScrollLine_ + visLines) {
        int cx = src.left + 6 + curCol * cw;
        int cy = src.top + 4 + (curLine - scriptScrollLine_) * lh;
        qd_.moveTo(static_cast<int16_t>(cx), static_cast<int16_t>(cy));
        qd_.lineTo(static_cast<int16_t>(cx), static_cast<int16_t>(cy + lh - 1));
    }
    qd_.setClipRect(savedClip);

    // Status line + Result pane
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(10, static_cast<int16_t>(height - 104), scriptStatus_);
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(10, static_cast<int16_t>(height - 90), "Result");
    MacRect res = {static_cast<int16_t>(height - 84), 8, static_cast<int16_t>(height - 8), static_cast<int16_t>(width - 8)};
    qd_.fillRect(res, QuickDraw::PAT_WHITE);
    qd_.frameRect(res);
    MacRect rClip = {
        static_cast<int16_t>(std::max<int>(savedClip.top, w.rect.top + res.top + 1)),
        static_cast<int16_t>(std::max<int>(savedClip.left, w.rect.left + res.left + 1)),
        static_cast<int16_t>(std::min<int>(savedClip.bottom, w.rect.top + res.bottom - 1)),
        static_cast<int16_t>(std::min<int>(savedClip.right, w.rect.left + res.right - 1))
    };
    qd_.setClipRect(rClip);
    qd_.state().txFont = FONT_MONACO;
    int ry = res.top + 4 + asc;
    if (!scriptError_.empty()) {
        if (qd_.colorMode()) qd_.setForeColor({190, 30, 30});
        qd_.drawStringAt(14, static_cast<int16_t>(ry), scriptError_);
        qd_.setForeColor({0, 0, 0});
        ry += lh;
    } else if (!scriptResult_.empty()) {
        qd_.drawStringAt(14, static_cast<int16_t>(ry), "--> " + scriptResult_);
        ry += lh;
    }
    if (qd_.colorMode()) qd_.setForeColor({96, 100, 120});
    size_t startLog = scriptLog_.size() > 4 ? scriptLog_.size() - 4 : 0;
    for (size_t i = startLog; i < scriptLog_.size() && ry < res.bottom; ++i) {
        qd_.drawStringAt(14, static_cast<int16_t>(ry), scriptLog_[i]);
        ry += lh;
    }
    qd_.setForeColor({0, 0, 0});
    qd_.setClipRect(savedClip);
}

void MacDesktop::handleScriptEditorClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();
    if (ly >= 4 && ly <= 24) {
        if (lx >= 8 && lx <= 106) checkScriptSyntax();
        else if (lx >= 112 && lx <= 158) runScript();
        else if (lx >= 164 && lx <= 210) stopScript();
        else if (lx >= 216 && lx <= 262) { scriptResult_.clear(); scriptError_.clear(); scriptLog_.clear(); scriptErrorLine_ = 0; scriptStatus_ = "Cleared"; }
        else if (lx >= 270 && lx <= width - 8) loadScriptPreset(scriptPreset_ + 1);
        return;
    }
    if (ly >= 30 && ly <= height - 118) {
        const int cw = std::max(1, BitmapFonts::charWidth(FONT_MONACO, 'm'));
        const int lh = BitmapFonts::lineHeight(FONT_MONACO) + 1;
        int line = scriptScrollLine_ + std::max(0, (ly - 34) / lh);
        int col = std::max(0, (lx - 14 + cw / 2) / cw);
        size_t pos = 0;
        int cl = 0;
        while (cl < line && pos < scriptSource_.size()) {
            if (scriptSource_[pos] == '\n') ++cl;
            ++pos;
        }
        int c = 0;
        while (c < col && pos < scriptSource_.size() && scriptSource_[pos] != '\n') { ++pos; ++c; }
        scriptCursor_ = pos;
    }
}

void MacDesktop::handleScriptEditorKey(uint8_t ascii) {
    size_t& cur = scriptCursor_;
    cur = std::min(cur, scriptSource_.size());
    auto lineStart = [&](size_t p) { while (p > 0 && scriptSource_[p - 1] != '\n') --p; return p; };
    if (ascii == 8) {
        if (cur > 0) { scriptSource_.erase(cur - 1, 1); --cur; }
    } else if (ascii == 127) {
        if (cur < scriptSource_.size()) scriptSource_.erase(cur, 1);
    } else if (ascii == '\r' || ascii == '\n') {
        size_t ls = lineStart(cur);
        std::string indent;
        while (ls + indent.size() < scriptSource_.size() && scriptSource_[ls + indent.size()] == ' ') indent.push_back(' ');
        scriptSource_.insert(cur, "\n" + indent);
        cur += 1 + indent.size();
    } else if (ascii == 9) {
        scriptSource_.insert(cur, "  ");
        cur += 2;
    } else if (ascii == 28) {
        if (cur > 0) --cur;
    } else if (ascii == 29) {
        if (cur < scriptSource_.size()) ++cur;
    } else if (ascii == 30 || ascii == 31) {
        size_t ls = lineStart(cur);
        size_t col = cur - ls;
        if (ascii == 30) {
            if (ls == 0) { cur = 0; }
            else {
                size_t pls = lineStart(ls - 1);
                cur = std::min(pls + col, ls - 1);
            }
        } else {
            size_t nl = scriptSource_.find('\n', cur);
            if (nl == std::string::npos) { cur = scriptSource_.size(); }
            else {
                size_t nls = nl + 1;
                size_t nle = scriptSource_.find('\n', nls);
                if (nle == std::string::npos) nle = scriptSource_.size();
                cur = std::min(nls + col, nle);
            }
        }
    } else if (ascii >= 32 && ascii < 127) {
        scriptSource_.insert(cur, 1, static_cast<char>(ascii));
        ++cur;
    } else {
        return;
    }
    scriptErrorLine_ = 0;
    // Keep the caret line visible
    int curLine = 0;
    for (size_t i = 0; i < cur; ++i) if (scriptSource_[i] == '\n') ++curLine;
    if (const DeskWindow* w = topWindow()) {
        int lh = BitmapFonts::lineHeight(FONT_MONACO) + 1;
        int visLines = std::max(1, (w->rect.height() - 118 - 30 - 6) / lh);
        if (curLine < scriptScrollLine_) scriptScrollLine_ = curLine;
        else if (curLine >= scriptScrollLine_ + visLines) scriptScrollLine_ = curLine - visLines + 1;
    }
    dirty_ = true;
}

void MacDesktop::renderScriptDialog(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();
    qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);
    // Original "speech bubble" script badge
    MacRect badge = {16, 16, 48, 48};
    if (qd_.colorMode()) qd_.fillRectRGB(badge, {72, 118, 204});
    else qd_.fillRect(badge, QuickDraw::PAT_BLACK);
    qd_.frameRect(badge);
    qd_.state().txFont = FONT_CHICAGO;
    qd_.state().txMode = srcBic;
    qd_.drawCenteredString(badge, "AS");
    qd_.state().txMode = srcOr;

    qd_.state().txFont = FONT_GENEVA;
    std::string msg = scriptLastDialog_;
    int y = 26;
    while (!msg.empty() && y < height - 36) {
        size_t take = msg.size();
        while (take > 1 && BitmapFonts::stringWidth(FONT_GENEVA, msg.substr(0, take)) > width - 80) {
            size_t sp = msg.rfind(' ', take - 1);
            take = (sp == std::string::npos || sp == 0) ? take - 1 : sp;
        }
        qd_.drawStringAt(62, static_cast<int16_t>(y), msg.substr(0, take));
        msg = (take < msg.size()) ? msg.substr(take + (msg[take] == ' ' ? 1 : 0)) : std::string();
        y += 14;
    }
    qd_.drawButton({static_cast<int16_t>(height - 30), static_cast<int16_t>(width - 84),
                    static_cast<int16_t>(height - 10), static_cast<int16_t>(width - 14)}, "OK", true);
}


// =========================================================================
// Page Setup, Print & PrintMonitor background spooler
// =========================================================================

bool MacDesktop::printableSourceForTopWindow(std::string& docName, std::string& source, int& pages) const {
    const DeskWindow* tw = nullptr;
    for (int i = static_cast<int>(windows_.size()) - 1; i >= 0; --i) {
        const auto& w = windows_[static_cast<size_t>(i)];
        if (!w.visible) continue;
        if (w.kind == DeskWinKind::PageSetupDialog || w.kind == DeskWinKind::PrintDialog ||
            w.kind == DeskWinKind::PrintMonitor) continue;
        tw = &w;
        break;
    }
    if (!tw || tw->shaded) return false;
    switch (tw->kind) {
        case DeskWinKind::TeachText: {
            docName = textDocTitle_.empty() ? std::string("Untitled") : textDocTitle_;
            source = "SimpleText";
            int lines = 1 + static_cast<int>(std::count(textDoc_.begin(), textDoc_.end(), '\n'));
            pages = std::max(1, (lines + 49) / 50);
            return true;
        }
        case DeskWinKind::NotePad: {
            docName = "Note Pad";
            source = "Note Pad";
            pages = 0;
            for (const auto& pg : notePages_) if (!pg.empty()) ++pages;
            pages = std::max(1, pages);
            return true;
        }
        case DeskWinKind::MacPaint:
            docName = "untitled painting";
            source = "MacPaint";
            pages = 1;
            return true;
        case DeskWinKind::Stickies: {
            const StickyNote* sn = stickyNoteForWindow(*tw);
            docName = "Sticky Note " + std::to_string(sn ? sn->id : 1);
            source = "Stickies";
            pages = 1;
            return true;
        }
        case DeskWinKind::WebBrowser: {
            const auto& web = tb_.webEngine();
            docName = web.pageTitle().empty() ? web.currentUrl() : web.pageTitle();
            source = "MacWeb";
            pages = std::max(1, web.contentHeight() / 700 + 1);
            return true;
        }
        default:
            return false;
    }
}

void MacDesktop::openPageSetup() {
    openOrFocusWindow(DeskWinKind::PageSetupDialog, "Page Setup", defaultRectForKind(DeskWinKind::PageSetupDialog));
}

bool MacDesktop::openPrintDialog() {
    std::string doc, src;
    int pages = 1;
    if (!printableSourceForTopWindow(doc, src, pages)) {
        showToast("There is nothing to print in the active window.");
        if (onBeep) onBeep();
        return false;
    }
    printDocName_ = doc;
    printSource_ = src;
    printDocPages_ = pages;
    printAllPages_ = true;
    printFrom_ = 1;
    printTo_ = pages;
    openOrFocusWindow(DeskWinKind::PrintDialog, "Print", defaultRectForKind(DeskWinKind::PrintDialog));
    return true;
}

bool MacDesktop::submitPrintJob() {
    if (printDocName_.empty()) return false;
    PrintJobInfo job;
    job.docName = printDocName_;
    job.source = printSource_;
    job.pages = printAllPages_ ? printDocPages_ : std::max(1, std::min(printTo_, printDocPages_) - printFrom_ + 1);
    job.copies = printCopies_;
    job.totalSheets = job.pages * job.copies;
    job.toFile = printToFile_;
    printQueue_.push_back(job);
    for (int i = static_cast<int>(windows_.size()) - 1; i >= 0; --i) {
        if (windows_[static_cast<size_t>(i)].kind == DeskWinKind::PrintDialog) closeWindow(windows_[static_cast<size_t>(i)].id);
    }
    openOrFocusWindow(DeskWinKind::PrintMonitor, "PrintMonitor", defaultRectForKind(DeskWinKind::PrintMonitor));
    showToast("Printing '" + job.docName + "' in the background...");
    dirty_ = true;
    return true;
}

bool MacDesktop::cancelCurrentPrintJob() {
    if (printQueue_.empty()) return false;
    std::string nm = printQueue_.front().docName;
    printQueue_.erase(printQueue_.begin());
    printJobsCancelled_++;
    showToast("Printing of '" + nm + "' was cancelled.");
    dirty_ = true;
    return true;
}

void MacDesktop::tickPrintMonitor() {
    if (printQueue_.empty()) return;
    auto& j = printQueue_.front();
    if (++j.tickInSheet >= kTicksPerPrintedSheet) {
        j.tickInSheet = 0;
        j.sheetsDone++;
    }
    if ((frameCount_ % 3) == 0) dirty_ = true; // Animate PrintMonitor progress stripes
    if (j.sheetsDone < j.totalSheets) return;
    PrintJobInfo done = j;
    printQueue_.erase(printQueue_.begin());
    printJobsCompleted_++;
    if (done.toFile) {
        std::string base = done.docName + ".ps";
        std::string nm = base;
        auto taken = [&](const std::string& n) { for (const auto& it : hdItems_) if (it.name == n) return true; return false; };
        for (int k = 2; taken(nm) && k < 999; ++k) nm = done.docName + " " + std::to_string(k) + ".ps";
        HDItem ps;
        ps.name = nm;
        ps.iconType = 2;
        ps.actionId = "ps:" + nm;
        ps.fileType = fourCC("TEXT");
        ps.creator = fourCC("ttxt");
        ps.sizeBytes = static_cast<uint32_t>(done.pages) * 14336u;
        ps.userCreated = true;
        hdItems_.push_back(std::move(ps));
        showToast("Saved PostScript file '" + nm + "' to Macintosh HD.");
    } else {
        showToast("'" + done.docName + "' finished printing.");
    }
    dirty_ = true;
}

void MacDesktop::renderPageSetup(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();
    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {236, 236, 244});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);
    auto radio = [&](int x, int y, const std::string& lbl, bool on) {
        MacRect cr = {static_cast<int16_t>(y), static_cast<int16_t>(x), static_cast<int16_t>(y + 11), static_cast<int16_t>(x + 11)};
        qd_.fillOval(cr, QuickDraw::PAT_WHITE);
        qd_.frameOval(cr);
        if (on) qd_.fillOval({static_cast<int16_t>(y + 3), static_cast<int16_t>(x + 3), static_cast<int16_t>(y + 8), static_cast<int16_t>(x + 8)}, QuickDraw::PAT_BLACK);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(static_cast<int16_t>(x + 16), static_cast<int16_t>(y + 9), lbl);
    };
    qd_.state().txFont = FONT_CHICAGO;
    qd_.state().txMode = srcOr;
    qd_.drawStringAt(14, 20, chooserDriverName() + " Page Setup");
    qd_.moveTo(10, 26); qd_.lineTo(static_cast<int16_t>(width - 10), 26);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(14, 42, "Paper:");
    static const char* kPaper[3] = {"US Letter (8.5 x 11 in)", "A4 (210 x 297 mm)", "US Legal (8.5 x 14 in)"};
    for (int i = 0; i < 3; ++i) radio(20, 48 + i * 18, kPaper[i], paperSize_ == i);

    qd_.drawStringAt(214, 42, "Orientation:");
    MacRect por = {48, 214, 104, 264};
    MacRect lan = {56, 276, 96, 346};
    for (int i = 0; i < 2; ++i) {
        MacRect r = (i == 0) ? por : lan;
        bool sel = (pageLandscape_ == (i == 1));
        MacRect frame = {static_cast<int16_t>(r.top - 3), static_cast<int16_t>(r.left - 3), static_cast<int16_t>(r.bottom + 3), static_cast<int16_t>(r.right + 3)};
        if (sel) {
            if (qd_.colorMode()) qd_.fillRectRGB(frame, {176, 206, 250});
            else qd_.fillRect(frame, QuickDraw::PAT_LTGRAY);
        }
        qd_.fillRect(r, QuickDraw::PAT_WHITE);
        qd_.frameRect(r);
        // Little text lines on the page thumbnail
        for (int ln = 0; ln < 4; ++ln) {
            int ly = r.top + 8 + ln * 7;
            if (ly > r.bottom - 6) break;
            qd_.moveTo(static_cast<int16_t>(r.left + 6), static_cast<int16_t>(ly));
            qd_.lineTo(static_cast<int16_t>(r.right - 6 - (ln == 3 ? 12 : 0)), static_cast<int16_t>(ly));
        }
    }
    qd_.drawCenteredString({108, 210, 122, 268}, "Portrait");
    qd_.drawCenteredString({108, 272, 122, 350}, "Landscape");

    qd_.drawStringAt(20, 116, "Scale:");
    qd_.drawButton({104, 70, 122, 92}, "-", false);
    char sbuf[16];
    std::snprintf(sbuf, sizeof(sbuf), "%d %%", printScale_);
    qd_.drawCenteredString({104, 94, 122, 138}, sbuf);
    qd_.drawButton({104, 140, 122, 162}, "+", false);

    static const char* kPaperShort[3] = {"US Letter", "A4", "US Legal"};
    std::string summary = std::string(kPaperShort[paperSize_]) + ", " + (pageLandscape_ ? "Landscape" : "Portrait");
    qd_.drawStringAt(20, 146, summary);
    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 180), static_cast<int16_t>(height - 12), static_cast<int16_t>(width - 100)}, "Cancel", false);
    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 90), static_cast<int16_t>(height - 12), static_cast<int16_t>(width - 14)}, "OK", true);
}

void MacDesktop::handlePageSetupClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();
    if (lx >= 16 && lx <= 200 && ly >= 46 && ly < 46 + 3 * 18) { paperSize_ = std::clamp((ly - 46) / 18, 0, 2); return; }
    if (ly >= 44 && ly <= 108) {
        if (lx >= 210 && lx <= 268) { pageLandscape_ = false; return; }
        if (lx >= 272 && lx <= 350) { pageLandscape_ = true; return; }
    }
    if (ly >= 104 && ly <= 122) {
        if (lx >= 70 && lx <= 92) { printScale_ = std::max(25, printScale_ - 25); return; }
        if (lx >= 140 && lx <= 162) { printScale_ = std::min(400, printScale_ + 25); return; }
    }
    if (ly >= height - 34 && ly <= height - 12) {
        if (lx >= width - 180 && lx <= width - 100) { closeWindow(w.id); return; }
        if (lx >= width - 90 && lx <= width - 14) { showToast("Page Setup saved."); closeWindow(w.id); return; }
    }
}

void MacDesktop::renderPrintDialog(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();
    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {236, 236, 244});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);
    auto radio = [&](int x, int y, const std::string& lbl, bool on) {
        MacRect cr = {static_cast<int16_t>(y), static_cast<int16_t>(x), static_cast<int16_t>(y + 11), static_cast<int16_t>(x + 11)};
        qd_.fillOval(cr, QuickDraw::PAT_WHITE);
        qd_.frameOval(cr);
        if (on) qd_.fillOval({static_cast<int16_t>(y + 3), static_cast<int16_t>(x + 3), static_cast<int16_t>(y + 8), static_cast<int16_t>(x + 8)}, QuickDraw::PAT_BLACK);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(static_cast<int16_t>(x + 16), static_cast<int16_t>(y + 9), lbl);
    };
    auto stepper = [&](int x, int y, int value) {
        qd_.drawButton({static_cast<int16_t>(y), static_cast<int16_t>(x), static_cast<int16_t>(y + 16), static_cast<int16_t>(x + 18)}, "-", false);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawCenteredString({static_cast<int16_t>(y), static_cast<int16_t>(x + 18), static_cast<int16_t>(y + 16), static_cast<int16_t>(x + 46)}, std::to_string(value));
        qd_.drawButton({static_cast<int16_t>(y), static_cast<int16_t>(x + 46), static_cast<int16_t>(y + 16), static_cast<int16_t>(x + 64)}, "+", false);
    };
    qd_.state().txFont = FONT_CHICAGO;
    qd_.state().txMode = srcOr;
    qd_.drawStringAt(14, 20, chooserDriverName() + "  (" + chooserSelectedDevice() + ")");
    qd_.state().txFont = FONT_GENEVA;
    std::string doc = printSource_ + ": " + printDocName_;
    while (doc.size() > 4 && BitmapFonts::stringWidth(FONT_GENEVA, doc) > width - 30) doc.pop_back();
    qd_.drawStringAt(14, 36, doc);
    qd_.moveTo(10, 44); qd_.lineTo(static_cast<int16_t>(width - 10), 44);

    qd_.drawStringAt(20, 64, "Copies:");
    stepper(80, 52, printCopies_);
    qd_.drawStringAt(20, 88, "Pages:");
    radio(70, 78, "All", printAllPages_);
    radio(70, 98, "From", !printAllPages_);
    stepper(130, 96, printFrom_);
    qd_.drawStringAt(202, 108, "to");
    stepper(218, 96, printTo_);
    qd_.drawStringAt(290, 108, "of " + std::to_string(printDocPages_));
    qd_.drawStringAt(20, 136, "Destination:");
    radio(100, 126, "Printer", !printToFile_);
    radio(180, 126, "PostScript File", printToFile_);
    static const char* kPaperShort[3] = {"US Letter", "A4", "US Legal"};
    qd_.drawStringAt(20, 160, std::string("Paper: ") + kPaperShort[paperSize_] + ", " + (pageLandscape_ ? "Landscape" : "Portrait") +
                                  ", " + std::to_string(printScale_) + "%");
    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 180), static_cast<int16_t>(height - 12), static_cast<int16_t>(width - 100)}, "Cancel", false);
    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 90), static_cast<int16_t>(height - 12), static_cast<int16_t>(width - 14)}, "Print", true);
}

void MacDesktop::handlePrintDialogClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();
    auto inStep = [&](int x, int y, int& value, int lo, int hi) {
        if (ly < y || ly > y + 16) return false;
        if (lx >= x && lx <= x + 18) { value = std::max(lo, value - 1); return true; }
        if (lx >= x + 46 && lx <= x + 64) { value = std::min(hi, value + 1); return true; }
        return false;
    };
    if (inStep(80, 52, printCopies_, 1, 99)) return;
    if (inStep(130, 96, printFrom_, 1, printDocPages_)) { printAllPages_ = false; printTo_ = std::max(printTo_, printFrom_); return; }
    if (inStep(218, 96, printTo_, 1, printDocPages_)) { printAllPages_ = false; printFrom_ = std::min(printFrom_, printTo_); return; }
    if (lx >= 66 && lx <= 120 && ly >= 76 && ly <= 92) { printAllPages_ = true; return; }
    if (lx >= 66 && lx <= 126 && ly >= 96 && ly <= 112) { printAllPages_ = false; return; }
    if (ly >= 124 && ly <= 140) {
        if (lx >= 96 && lx <= 170) { printToFile_ = false; return; }
        if (lx >= 176 && lx <= 300) { printToFile_ = true; return; }
    }
    if (ly >= height - 34 && ly <= height - 12) {
        if (lx >= width - 180 && lx <= width - 100) { closeWindow(w.id); return; }
        if (lx >= width - 90 && lx <= width - 14) { submitPrintJob(); return; }
    }
}

void MacDesktop::renderPrintMonitor(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();
    qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);
    qd_.state().txFont = FONT_CHICAGO;
    qd_.state().txMode = srcOr;
    qd_.drawStringAt(14, 22, "Printing");
    qd_.state().txFont = FONT_GENEVA;
    if (printQueue_.empty()) {
        qd_.drawStringAt(24, 44, "No documents are waiting to be printed.");
        qd_.drawStringAt(24, 60, "Printer: " + chooserDriverName());
    } else {
        const auto& j = printQueue_.front();
        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawStringAt(24, 44, j.docName);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(24, 60, std::string("Printer: ") + (j.toFile ? "PostScript File" : chooserDriverName()) + "   Source: " + j.source);
        int sheet = std::min(j.totalSheets, j.sheetsDone + 1);
        int page = ((sheet - 1) % std::max(1, j.pages)) + 1;
        int copy = ((sheet - 1) / std::max(1, j.pages)) + 1;
        char st[96];
        std::snprintf(st, sizeof(st), "Status: printing page %d of %d (copy %d of %d)", page, j.pages, copy, j.copies);
        qd_.drawStringAt(24, 76, st);
        MacRect bar = {86, 24, 102, static_cast<int16_t>(width - 24)};
        qd_.fillRect(bar, QuickDraw::PAT_WHITE);
        double frac = (j.sheetsDone + static_cast<double>(j.tickInSheet) / kTicksPerPrintedSheet) / std::max(1, j.totalSheets);
        int fillW = static_cast<int>((bar.width() - 2) * std::clamp(frac, 0.0, 1.0));
        MacRect fill = {static_cast<int16_t>(bar.top + 1), static_cast<int16_t>(bar.left + 1),
                        static_cast<int16_t>(bar.bottom - 1), static_cast<int16_t>(bar.left + 1 + fillW)};
        if (qd_.colorMode()) qd_.fillRectRGB(fill, {72, 118, 204});
        else qd_.fillRect(fill, QuickDraw::PAT_DKGRAY);
        // Moving barber-pole stripes over the filled part
        int phase = static_cast<int>(frameCount_ % 16);
        for (int x = fill.left - 16 + phase; x < fill.right; x += 16) {
            for (int k = 0; k < 6; ++k) {
                int sx = x + k;
                if (sx < fill.left || sx >= fill.right) continue;
                MacRect stripe = {fill.top, static_cast<int16_t>(sx), fill.bottom, static_cast<int16_t>(sx + 1)};
                if (qd_.colorMode()) qd_.fillRectRGB(stripe, {120, 160, 228});
                else qd_.fillRect(stripe, QuickDraw::PAT_GRAY);
            }
        }
        qd_.frameRect(bar);
        qd_.drawButton({112, 24, 134, 150}, "Cancel Printing", false);
    }
    qd_.moveTo(10, 146); qd_.lineTo(static_cast<int16_t>(width - 10), 146);
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(14, 164, "Waiting");
    qd_.state().txFont = FONT_GENEVA;
    if (printQueue_.size() <= 1) {
        qd_.drawStringAt(24, 182, "None");
    } else {
        for (size_t i = 1; i < printQueue_.size() && i <= 3; ++i) {
            const auto& j = printQueue_[i];
            std::string row = std::to_string(i) + ".  " + j.docName + "  (" + std::to_string(j.pages) + " page" +
                              (j.pages == 1 ? "" : "s") + " x " + std::to_string(j.copies) + ")";
            qd_.drawStringAt(24, static_cast<int16_t>(168 + static_cast<int>(i) * 14), row);
        }
    }
    char foot[64];
    std::snprintf(foot, sizeof(foot), "Completed: %d   Cancelled: %d", printJobsCompleted_, printJobsCancelled_);
    qd_.drawStringAt(14, static_cast<int16_t>(height - 8), foot);
}

void MacDesktop::handlePrintMonitorClick(const DeskWindow& w, int lx, int ly) {
    (void)w;
    if (!printQueue_.empty() && lx >= 24 && lx <= 150 && ly >= 112 && ly <= 134) cancelCurrentPrintJob();
}

// =========================================================================
// Mouse & Keyboard control panel
// =========================================================================

void MacDesktop::openMouseKeyboardPanel() {
    openOrFocusWindow(DeskWinKind::MouseKeyboardCP, "Mouse & Keyboard", defaultRectForKind(DeskWinKind::MouseKeyboardCP));
}

bool MacDesktop::registerClickAndCheckDouble(int x, int y) {
    bool dbl = lastClickValid_ && (frameCount_ - lastClickFrame_) <= static_cast<uint32_t>(doubleClickTicks()) &&
               std::abs(x - lastClickX_) <= 4 && std::abs(y - lastClickY_) <= 4;
    if (dbl) {
        lastClickValid_ = false;
    } else {
        lastClickValid_ = true;
        lastClickFrame_ = frameCount_;
        lastClickX_ = x;
        lastClickY_ = y;
    }
    return dbl;
}

void MacDesktop::renderMouseKeyboard(const DeskWindow& w, bool active) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();
    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {232, 232, 242});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);
    auto seg = [&](int x0, int x1, int y0, const char* lbl, bool sel) {
        MacRect br = {static_cast<int16_t>(y0), static_cast<int16_t>(x0), static_cast<int16_t>(y0 + 18), static_cast<int16_t>(x1)};
        if (qd_.colorMode()) qd_.fillRectRGB(br, sel ? RGBColor{176, 206, 250} : RGBColor{250, 250, 254});
        else qd_.fillRect(br, sel ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        qd_.frameRect(br);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = (!qd_.colorMode() && sel) ? srcBic : srcOr;
        qd_.drawCenteredString(br, lbl);
        qd_.state().txMode = srcOr;
    };
    static const int kX0[3] = {14, 84, 154};
    static const int kX1[3] = {80, 150, 220};
    qd_.state().txFont = FONT_CHICAGO;
    qd_.state().txMode = srcOr;
    qd_.drawStringAt(14, 22, "Mouse");
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(14, 42, "Double-Click Speed:");
    static const char* kSpeed[3] = {"Slow", "Medium", "Fast"};
    for (int i = 0; i < 3; ++i) seg(kX0[i], kX1[i], 48, kSpeed[i], dblClickSpeed_ == i);
    qd_.drawStringAt(14, 84, std::to_string(doubleClickTicks()) + " ticks between clicks");

    MacRect target = {40, 240, 104, static_cast<int16_t>(width - 14)};
    if (dblTestFlash_ > 0) {
        if (qd_.colorMode()) qd_.fillRectRGB(target, {198, 240, 208});
        else qd_.fillRect(target, QuickDraw::PAT_LTGRAY);
    } else {
        qd_.fillRect(target, QuickDraw::PAT_WHITE);
    }
    qd_.frameRect(target);
    qd_.drawCenteredString({static_cast<int16_t>(target.top + 8), target.left, static_cast<int16_t>(target.top + 30), target.right},
                           dblTestFlash_ > 0 ? "Double-click!" : "Double-click here");
    qd_.drawCenteredString({static_cast<int16_t>(target.top + 34), target.left, static_cast<int16_t>(target.top + 56), target.right},
                           "Detected: " + std::to_string(dblTestCount_));

    qd_.moveTo(10, 120); qd_.lineTo(static_cast<int16_t>(width - 10), 120);
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(14, 140, "Keyboard");
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(14, 160, "Key Repeat Rate:");
    for (int i = 0; i < 3; ++i) seg(kX0[i], kX1[i], 166, kSpeed[i], keyRepeatRate_ == i);
    qd_.drawStringAt(232, 179, std::to_string(keyRepeatIntervalMs()) + " ms");
    qd_.drawStringAt(14, 204, "Delay Until Repeat:");
    static const char* kDelay[3] = {"Long", "Medium", "Short"};
    for (int i = 0; i < 3; ++i) seg(kX0[i], kX1[i], 210, kDelay[i], keyRepeatDelay_ == i);
    qd_.drawStringAt(232, 223, std::to_string(keyRepeatDelayMs()) + " ms");
    qd_.drawStringAt(14, 248, "Type here to test:");
    MacRect field = {254, 14, 272, static_cast<int16_t>(width - 14)};
    qd_.fillRect(field, QuickDraw::PAT_WHITE);
    qd_.frameRect(field);
    std::string shown = keyTestText_;
    if (active && caretVisible()) shown += "|";
    qd_.drawStringAt(19, 267, shown);
}

void MacDesktop::handleMouseKeyboardClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    static const int kX0[3] = {14, 84, 154};
    static const int kX1[3] = {80, 150, 220};
    for (int i = 0; i < 3; ++i) {
        if (lx < kX0[i] || lx > kX1[i]) continue;
        if (ly >= 48 && ly <= 66) { setDoubleClickSpeed(i); return; }
        if (ly >= 166 && ly <= 184) { setKeyRepeatRate(i); return; }
        if (ly >= 210 && ly <= 228) { setKeyRepeatDelay(i); return; }
    }
    if (lx >= 240 && lx <= width - 14 && ly >= 40 && ly <= 104) {
        if (registerClickAndCheckDouble(w.rect.left + lx, w.rect.top + ly)) {
            dblTestCount_++;
            dblTestFlash_ = 30;
        }
    }
}

void MacDesktop::setWebLoadImages(bool on) {
    auto& web = tb_.webEngine();
    if (web.loadImages() == on) return;
    web.setLoadImages(on);
    if (!webLastVp_.empty()) web.render(webLastVp_);
    showToast(on ? "MacWeb: Images on." : "MacWeb: Images off (Text-Only mode).");
    dirty_ = true;
}

void MacDesktop::setWebDarkMode(bool on) {
    auto& web = tb_.webEngine();
    if (web.prefersDarkMode() == on) return;
    web.setPrefersDarkMode(on);
    if (!webLastVp_.empty()) web.render(webLastVp_);
    showToast(on ? "MacWeb: Prefer Dark Mode on (prefers-color-scheme: dark)."
                 : "MacWeb: Prefer Dark Mode off (light).");
    dirty_ = true;
}

// =========================================================================
// Sprint 16: Calculator Paper Tape, Key Caps MacRoman, MacWeb Storage/Export
// & Apple System Profiler
// =========================================================================

void MacDesktop::setCalculatorTapeOpen(bool on) {
    if (calcTapeOpen_ == on) return;
    calcTapeOpen_ = on;
    for (auto& w : windows_) {
        if (w.kind == DeskWinKind::Calculator) {
            int newW = on ? 312 : 126;
            int maxR = std::max(newW + 4, qd_.screenWidth() - 4);
            int left = w.rect.left;
            if (left + newW > maxR) left = std::max(4, maxR - newW);
            w.rect.left = static_cast<int16_t>(left);
            w.rect.right = static_cast<int16_t>(left + newW);
            if (w.rect.height() < 194) w.rect.bottom = static_cast<int16_t>(w.rect.top + 194);
        }
    }
    if (on) {
        calcTapeScroll_ = std::max(0, static_cast<int>(calcTape_.size()) - 10);
    }
    dirty_ = true;
}

bool MacDesktop::copyCalculatorTape() {
    if (calcTape_.empty()) {
        showToast("Paper Tape is empty.");
        return false;
    }
    std::string out;
    for (const auto& line : calcTape_) {
        out += line;
        out.push_back('\n');
    }
    tb_.setHostClipboardText(out);
    showToast("Paper Tape copied to clipboard.");
    return true;
}

uint8_t MacDesktop::keyCapsCharAt(int row, int col) const {
    if (row < 0 || row >= 4 || col < 0) return ' ';
    static const int kRowLen[4] = {13, 13, 11, 10};
    if (col >= kRowLen[row]) return ' ';

    // All MacRoman extended codes below are verified present in src/fonts.cpp.
    static const char* kBase[4] = {
        "`1234567890-=",
        "qwertyuiop[]\\",
        "asdfghjkl;'",
        "zxcvbnm,./"
    };
    static const char* kShift[4] = {
        "~!@#$%^&*()_+",
        "QWERTYUIOP{}|",
        "ASDFGHJKL:\"",
        "ZXCVBNM<>?"
    };
    static const uint8_t kOpt[4][13] = {
        {0xE1, 0xC1, 0xAA, 0xA3, 0xA2, 0xB0, 0xA4, 0xA6, 0xA5, 0xC7, 0xC8, 0xD0, 0xAD},
        {0xCF, 0x8B, 0x8E, 0xA8, 0xA0, 0xB4, 0x9F, 0x94, 0xBF, 0xB9, 0xD2, 0xD3, 0xC7},
        {0x8C, 0xA7, 0x87, 0x88, 0xA9, 0x89, 0x92, 0x93, 0x95, 0xC9, 0xBE, 0, 0},
        {0x9C, 0xC5, 0x8D, 0xC3, 0x9A, 0x96, 0xB5, 0xB2, 0xB3, 0xD6, 0, 0, 0}
    };
    static const uint8_t kShiftOpt[4][13] = {
        {0xE1, 0xC0, 0xDB, 0xA3, 0xA2, 0xB0, 0xA4, 0xA6, 0xA1, 0xD2, 0xD3, 0xD1, 0xB1},
        {0xCE, 0x8B, 0x83, 0xA8, 0xE9, 0xB4, 0x86, 0xEB, 0xAF, 0xB9, 0xD4, 0xD5, 0xC8},
        {0x81, 0xA7, 0xE7, 0xCB, 0xA9, 0xE5, 0xEA, 0xF0, 0xEC, 0x97, 0xAE, 0, 0},
        {0xF2, 0xC5, 0x82, 0xD7, 0x85, 0x84, 0xB5, 0xD8, 0xD9, 0xC0, 0, 0, 0}
    };

    if (keyCapsOption_ && keyCapsShift_) return kShiftOpt[row][col];
    if (keyCapsOption_) return kOpt[row][col];
    if (keyCapsShift_) return static_cast<uint8_t>(kShift[row][col]);
    return static_cast<uint8_t>(kBase[row][col]);
}

bool MacDesktop::openWebStorageInspector(bool newTab) {
    auto& web = tb_.webEngine();
    std::string html = web.buildStorageInspectorHtml();
    if (newTab) {
        // Reuse existing about:storage tab if already open, else open new tab
        for (size_t i = 0; i < webTabs_.size(); ++i) {
            if (webTabs_[i].url == "about:storage") {
                activeWebTab_ = static_cast<int>(i);
                webTabs_[i].customHtml = html;
                webTabs_[i].scrollY = 0;
                web.loadHtml("about:storage", html, false);
                if (!webLastVp_.empty()) web.render(webLastVp_);
                web.scrollTo(0);
                webUrlInput_ = "about:storage";
                webUrlCursor_ = webUrlSelAnchor_ = webUrlInput_.size();
                webUrlFocused_ = false;
                webFindFocused_ = false;
                syncActiveWebTabFromEngine();
                showToast("Cookies & Storage refreshed.");
                dirty_ = true;
                return true;
            }
        }
        bool ok = openWebGeneratedTab("about:storage", html);
        if (ok) showToast("Opened Cookies & Storage inspector.");
        return ok;
    }
    web.loadHtml("about:storage", html, false);
    if (!webLastVp_.empty()) web.render(webLastVp_);
    web.scrollTo(0);
    if (activeWebTab_ >= 0 && activeWebTab_ < static_cast<int>(webTabs_.size())) {
        webTabs_[static_cast<size_t>(activeWebTab_)].url = "about:storage";
        webTabs_[static_cast<size_t>(activeWebTab_)].customHtml = html;
        webTabs_[static_cast<size_t>(activeWebTab_)].scrollY = 0;
    }
    webUrlInput_ = "about:storage";
    webUrlCursor_ = webUrlSelAnchor_ = webUrlInput_.size();
    webUrlFocused_ = false;
    webFindFocused_ = false;
    syncActiveWebTabFromEngine();
    showToast("Opened Cookies & Storage inspector.");
    dirty_ = true;
    return true;
}

std::string MacDesktop::exportWebBookmarksToHD() {
    auto pairs = exportWebBookmarks();
    std::string html = WebEngine::buildBookmarksHtml(pairs);
    lastExportedBookmarksHtml_ = html;

    std::string base = "Bookmarks.html";
    std::string nm = base;
    auto taken = [&](const std::string& n) {
        for (const auto& it : hdItems_) if (it.name == n) return true;
        return false;
    };
    for (int k = 2; taken(nm) && k < 999; ++k) {
        nm = "Bookmarks " + std::to_string(k) + ".html";
    }

    HDItem item;
    item.name = nm;
    item.iconType = 2;
    item.actionId = "bookmarks:" + nm;
    item.fileType = fourCC("TEXT");
    item.creator = fourCC("ttxt");
    item.sizeBytes = static_cast<uint32_t>(html.size());
    item.userCreated = true;
    hdItems_.push_back(std::move(item));

    // Also store in root MacVFS so Disk First Aid / filesystem inspection sees the real file bytes
    int32_t vfsId = 0;
    if (tb_.vfs().createFile(-1, MacVFS::ROOT_DIR_ID, nm, fourCC("TEXT"), fourCC("ttxt"), &vfsId) == 0 && vfsId > 0) {
        if (auto* node = tb_.vfs().findNodeById(vfsId)) {
            node->dataFork.assign(html.begin(), html.end());
        }
    }

    showToast("Exported " + std::to_string(pairs.size()) + " bookmarks to '" + nm + "'.");
    dirty_ = true;
    return nm;
}

void MacDesktop::openSystemProfiler() {
    openOrFocusWindow(DeskWinKind::SystemProfiler, "Apple System Profiler", defaultRectForKind(DeskWinKind::SystemProfiler));
}

std::string MacDesktop::buildSystemProfilerReport() const {
    MemoryReport rep = computeMemoryReport();
    int sw = qd_.screenWidth();
    int sh = qd_.screenHeight();
    std::string depthStr = qd_.colorMode() ? "Color (RGB / 8-bit VRAM)" : "Black & White (1-bit)";
    std::string archPrefStr = (archPref_ == ArchPref::PPC) ? "PowerPC Only (PEF)"
                            : (archPref_ == ArchPref::M68k) ? "Motorola 68k Only"
                            : "Auto (Prefer PPC)";
    std::string cpuRunStr = ppcTb_.isAppRunning() ? "PowerPC 603e/G3 (PEF/CFM active)"
                          : tb_.isAppRunning() ? "Motorola 68000/68020 (active)"
                          : "Dual 68k + PowerPC Ready";
    std::string speedStr = tb_.turboSpeed() ? "Turbo" : "Classic 16 MHz";

    int extTotal = static_cast<int>(extensions_.size());
    int extOn = 0;
    for (const auto& e : extensions_) if (e.enabled) extOn++;

    // Macintosh HD recursive MacVFS stats
    int hdDirs = 0, hdFiles = 0;
    uint64_t hdBytes = 0;
    std::vector<int32_t> stack{MacVFS::ROOT_DIR_ID};
    std::unordered_set<int32_t> visited;
    while (!stack.empty()) {
        int32_t dirId = stack.back();
        stack.pop_back();
        if (!visited.insert(dirId).second) continue;
        for (const auto* node : tb_.vfs().listChildren(dirId)) {
            if (!node) continue;
            if (node->isDir) { hdDirs++; stack.push_back(node->id); }
            else {
                hdFiles++;
                hdBytes += node->dataFork.size();
                hdBytes += !node->resFork.empty() ? node->resFork.size() : node->resForkSizeHint;
            }
        }
    }
    for (const auto& it : hdItems_) {
        if (it.isFolder) hdDirs++;
        else { hdFiles++; hdBytes += it.sizeBytes; }
    }
    uint64_t hdKB = std::max<uint64_t>(1, (hdBytes + 1023u) / 1024u);

    static const char* kPapers[3] = {"US Letter", "A4", "US Legal"};
    std::string paperStr = kPapers[std::clamp(paperSize_, 0, 2)];

    std::string out;
    out += "=== Apple System Profiler Report ===\n";
    out += "System Software: Mac OS 7.5.5 (ROM-Free 68k + PowerPC HLE)\n";
    out += "Macintosh Name: " + sharingMacName_ + "\n";
    out += "Owner Name: " + chooserUserName_ + "\n";
    out += "File Sharing: " + std::string(fileSharingActive_ ? "On (Active)" : "Off") + "\n";
    out += "Program Linking: " + std::string(programLinkingActive_ ? "On (Active)" : "Off") + "\n";
    out += "CPU Architecture: " + archPrefStr + "\n";
    out += "Active Engine: " + cpuRunStr + "\n";
    out += "CPU Speed Mode: " + speedStr + "\n";
    out += "Double-Click Threshold: " + std::to_string(doubleClickTicks()) + " ticks\n";
    out += "Key Repeat: " + std::to_string(keyRepeatIntervalMs()) + " ms (delay " + std::to_string(keyRepeatDelayMs()) + " ms)\n";
    out += "\n[Memory & Display]\n";
    out += "Built-in Memory: " + formatWithCommas(rep.builtInK) + " K\n";
    out += "Total Memory: " + formatWithCommas(rep.totalK) + " K\n";
    out += "Largest Unused Block: " + formatWithCommas(rep.largestUnusedK) + " K\n";
    out += "Color VRAM: " + formatWithCommas(mem_.vramSize() / 1024u) + " K (base $900000)\n";
    out += "Display Resolution: " + std::to_string(sw) + " x " + std::to_string(sh) + "\n";
    out += "Color Depth: " + depthStr + "\n";
    out += "Number Format: " + numFormatRegion_ + " (" + formatLocalizedCurrency(1234.56) + ", " +
           (numMetricUnits_ ? "Metric" : "U.S.") + ")\n";
    out += "\n[Volumes & Printers]\n";
    out += "Volume: Macintosh HD - " + formatWithCommas(hdKB) + " KB (" + std::to_string(hdDirs) + " folders, " + std::to_string(hdFiles) + " files)\n";
    for (const auto& mv : mountedVolumes_) {
        int dirs = 0, files = 0;
        uint64_t bytes = 0;
        for (const auto& f : mv.files) {
            if (f.isFolder) dirs++;
            else { files++; bytes += f.dataFork.size() + f.resourceFork.size(); }
        }
        uint64_t kb = std::max<uint64_t>(1, (bytes + 1023u) / 1024u);
        out += "Volume: " + mv.name + " [" + mv.format + "] - " + formatWithCommas(kb) + " KB (" +
               std::to_string(dirs) + " folders, " + std::to_string(files) + " files)\n";
    }
    out += "Active Printer: " + chooserDriverName() + " (" + chooserSelectedDevice() + ")\n";
    out += "AppleTalk: " + std::string(appleTalkActive_ ? "Active" : "Inactive") + "\n";
    out += "Page Setup: " + paperStr + ", " + (pageLandscape_ ? "Landscape" : "Portrait") + ", " + std::to_string(printScale_) + "%\n";
    out += "PrintMonitor: " + std::to_string(printQueue_.size()) + " queued, " + std::to_string(printJobsCompleted_) + " completed\n";
    out += "\n[System Extensions]\n";
    out += "Enabled: " + std::to_string(extOn) + " of " + std::to_string(extTotal) +
           " (Disabled: " + std::to_string(extTotal - extOn) + ")\n";
    for (const auto& e : extensions_) {
        out += std::string(e.enabled ? "  [ON]  " : "  [OFF] ") + e.name + " (" + e.category + ")\n";
    }
    return out;
}

bool MacDesktop::copySystemProfilerReport() {
    tb_.setHostClipboardText(buildSystemProfilerReport());
    showToast("System report copied to clipboard.");
    return true;
}

void MacDesktop::renderSystemProfiler(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {224, 226, 238});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Header banner
    qd_.drawMacOSLogo32(14, 7);
    qd_.state().txFont = FONT_CHICAGO;
    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(54, 20, "Apple System Profiler");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(54, 34, "Live Hardware, Memory, Volumes & Extensions Diagnostic");

    // 4 folder tabs across y=44..64
    static const char* kTabs[4] = {"System Overview", "Memory & Display", "Volumes & Printers", "Extensions"};
    int tabW = (width - 28) / 4;
    for (int t = 0; t < 4; ++t) {
        int x0 = 12 + t * (tabW + 1);
        int x1 = (t == 3) ? (width - 12) : (x0 + tabW - 1);
        bool sel = (sysProfTab_ == t);
        MacRect tr = {static_cast<int16_t>(sel ? 44 : 47), static_cast<int16_t>(x0),
                      static_cast<int16_t>(sel ? 65 : 64), static_cast<int16_t>(x1)};
        if (qd_.colorMode()) qd_.fillRectRGB(tr, sel ? RGBColor{252, 252, 255} : RGBColor{208, 212, 226});
        else qd_.fillRect(tr, sel ? QuickDraw::PAT_WHITE : QuickDraw::PAT_LTGRAY);
        qd_.moveTo(tr.left, 64); qd_.lineTo(tr.left, tr.top);
        qd_.lineTo(tr.right, tr.top); qd_.lineTo(tr.right, 64);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawCenteredString(tr, kTabs[t]);
    }

    // Main white content card
    MacRect box = {64, 12, static_cast<int16_t>(height - 36), static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(box, {252, 252, 255});
    else qd_.fillRect(box, QuickDraw::PAT_WHITE);
    qd_.frameRect(box);

    auto drawKV = [&](int y, const std::string& k, const std::string& v) {
        if (y + 6 > box.bottom - 4) return;
        qd_.state().txFont = FONT_GENEVA;
        if (qd_.colorMode()) qd_.setForeColor({44, 72, 136});
        qd_.drawStringAt(static_cast<int16_t>(box.left + 10), static_cast<int16_t>(y), k);
        qd_.setForeColor({0, 0, 0});
        std::string shown = v;
        int maxW = (box.right - box.left) - 160;
        while (shown.size() > 4 && BitmapFonts::stringWidth(FONT_GENEVA, shown) > maxW) shown.pop_back();
        qd_.drawStringAt(static_cast<int16_t>(box.left + 150), static_cast<int16_t>(y), shown);
        if (qd_.colorMode()) {
            qd_.setForeColor({228, 232, 244});
            qd_.moveTo(static_cast<int16_t>(box.left + 8), static_cast<int16_t>(y + 5));
            qd_.lineTo(static_cast<int16_t>(box.right - 8), static_cast<int16_t>(y + 5));
            qd_.setForeColor({0, 0, 0});
        }
    };

    int extTotal = static_cast<int>(extensions_.size());
    int extOn = 0;
    for (const auto& e : extensions_) if (e.enabled) extOn++;

    if (sysProfTab_ == 0) {
        std::string archPrefStr = (archPref_ == ArchPref::PPC) ? "PowerPC Only (PEF)"
                                : (archPref_ == ArchPref::M68k) ? "Motorola 68k Only"
                                : "Auto (Prefer PPC)";
        std::string cpuRunStr = ppcTb_.isAppRunning() ? "PowerPC 603e/G3 Active"
                              : tb_.isAppRunning() ? "Motorola 68000/68020 Active"
                              : "Dual 68k + PowerPC Ready";
        int y = box.top + 16;
        drawKV(y, "System Software:", "Mac OS 7.5.5 (ROM-Free HLE)"); y += 18;
        drawKV(y, "CPU Architecture:", archPrefStr); y += 18;
        drawKV(y, "Active Engine:", cpuRunStr); y += 18;
        drawKV(y, "CPU Speed Mode:", tb_.turboSpeed() ? "Turbo" : "Classic 16 MHz"); y += 18;
        drawKV(y, "Display Mode:", std::to_string(qd_.screenWidth()) + " x " + std::to_string(qd_.screenHeight()) +
               (qd_.colorMode() ? "  (Color)" : "  (1-bit B&W)")); y += 18;
        drawKV(y, "Macintosh Name:", sharingMacName_); y += 18;
        drawKV(y, "Owner Name:", chooserUserName_); y += 18;
        drawKV(y, "File Sharing:", std::string(fileSharingActive_ ? "On (Active)" : "Off") +
               (programLinkingActive_ ? "  + Linking" : "")); y += 18;
        drawKV(y, "Active Printer:", chooserDriverName() + " / " + chooserSelectedDevice()); y += 18;
        drawKV(y, "System Extensions:", std::to_string(extOn) + " enabled / " + std::to_string(extTotal) + " total"); y += 18;
        drawKV(y, "Input Timing:", "DblClick " + std::to_string(doubleClickTicks()) + "t  Repeat " + std::to_string(keyRepeatIntervalMs()) + "ms");
    } else if (sysProfTab_ == 1) {
        MemoryReport rep = computeMemoryReport();
        int y = box.top + 18;
        drawKV(y, "Built-in Memory:", formatWithCommas(rep.builtInK) + " K"); y += 18;
        drawKV(y, "Total Memory:", formatWithCommas(rep.totalK) + " K"); y += 18;
        drawKV(y, "Largest Unused:", formatWithCommas(rep.largestUnusedK) + " K"); y += 18;
        drawKV(y, "Color VRAM:", formatWithCommas(mem_.vramSize() / 1024u) + " K  (mapped at $900000)"); y += 18;
        drawKV(y, "Resolution:", std::to_string(qd_.screenWidth()) + " x " + std::to_string(qd_.screenHeight()) +
               (qd_.hiResMode() ? "  (Hi-Res)" : "  (Classic 512x342)")); y += 18;
        drawKV(y, "Color Depth:", qd_.colorMode() ? "Color (RGB / 8-bit VRAM)" : "Black & White (1-bit)"); y += 22;

        qd_.state().txFont = FONT_GENEVA;
        if (qd_.colorMode()) qd_.setForeColor({44, 72, 136});
        qd_.drawStringAt(static_cast<int16_t>(box.left + 10), static_cast<int16_t>(y), "Live Memory Partitions:");
        qd_.setForeColor({0, 0, 0});
        y += 10;
        int barX = box.left + 160;
        int maxBarW = std::max(60, box.right - barX - 14);
        for (const auto& e : rep.entries) {
            if (y + 16 > box.bottom - 6) break;
            qd_.drawStringAt(static_cast<int16_t>(box.left + 14), static_cast<int16_t>(y + 9), e.name);
            int allocW = std::clamp<int>(static_cast<int>((static_cast<uint64_t>(e.allocK) * maxBarW) / std::max<uint32_t>(1, rep.totalK)), 10, maxBarW);
            int usedW = std::clamp<int>(static_cast<int>((static_cast<uint64_t>(e.usedK) * allocW) / std::max<uint32_t>(1, e.allocK)), 4, allocW);
            MacRect outer = {static_cast<int16_t>(y), static_cast<int16_t>(barX),
                             static_cast<int16_t>(y + 11), static_cast<int16_t>(barX + allocW)};
            MacRect inner = {static_cast<int16_t>(y + 1), static_cast<int16_t>(barX + 1),
                             static_cast<int16_t>(y + 10), static_cast<int16_t>(barX + usedW)};
            if (qd_.colorMode()) {
                qd_.fillRectRGB(outer, {188, 212, 244});
                qd_.fillRectRGB(inner, e.isSystem ? RGBColor{44, 92, 192} : RGBColor{64, 138, 92});
            } else {
                qd_.fillRect(outer, QuickDraw::PAT_LTGRAY);
                qd_.fillRect(inner, QuickDraw::PAT_BLACK);
            }
            qd_.frameRect(outer);
            y += 16;
        }
    } else if (sysProfTab_ == 2) {
        int hdDirs = 0, hdFiles = 0;
        uint64_t hdBytes = 0;
        std::vector<int32_t> stack{MacVFS::ROOT_DIR_ID};
        std::unordered_set<int32_t> visited;
        while (!stack.empty()) {
            int32_t dirId = stack.back();
            stack.pop_back();
            if (!visited.insert(dirId).second) continue;
            for (const auto* node : tb_.vfs().listChildren(dirId)) {
                if (!node) continue;
                if (node->isDir) { hdDirs++; stack.push_back(node->id); }
                else {
                    hdFiles++;
                    hdBytes += node->dataFork.size();
                    hdBytes += !node->resFork.empty() ? node->resFork.size() : node->resForkSizeHint;
                }
            }
        }
        for (const auto& it : hdItems_) {
            if (it.isFolder) hdDirs++;
            else { hdFiles++; hdBytes += it.sizeBytes; }
        }
        uint64_t hdKB = std::max<uint64_t>(1, (hdBytes + 1023u) / 1024u);

        int y = box.top + 18;
        drawKV(y, "Macintosh HD:", formatWithCommas(hdKB) + " KB  (" + std::to_string(hdDirs) + " folders, " + std::to_string(hdFiles) + " files)"); y += 20;
        for (size_t i = 0; i < mountedVolumes_.size() && i < 4; ++i) {
            const auto& mv = mountedVolumes_[i];
            int files = 0;
            uint64_t bytes = 0;
            for (const auto& f : mv.files) {
                if (!f.isFolder) { files++; bytes += f.dataFork.size() + f.resourceFork.size(); }
            }
            uint64_t kb = std::max<uint64_t>(1, (bytes + 1023u) / 1024u);
            drawKV(y, mv.name + ":", formatWithCommas(kb) + " KB  [" + mv.format + "]  (" + std::to_string(files) + " files)");
            y += 18;
        }
        y += 8;
        static const char* kPapers[3] = {"US Letter", "A4", "US Legal"};
        drawKV(y, "Chooser Printer:", chooserDriverName()); y += 20;
        drawKV(y, "Selected Device:", chooserSelectedDevice()); y += 20;
        drawKV(y, "AppleTalk:", appleTalkActive_ ? "Active" : "Inactive"); y += 18;
        drawKV(y, "File Sharing:", std::string(fileSharingActive_ ? "On (Active)" : "Off") +
               "  |  Linking: " + (programLinkingActive_ ? "On" : "Off")); y += 18;
        drawKV(y, "Page Setup:", std::string(kPapers[std::clamp(paperSize_, 0, 2)]) + " / " +
               (pageLandscape_ ? "Landscape" : "Portrait") + " / " + std::to_string(printScale_) + "%"); y += 18;
        drawKV(y, "PrintMonitor:", std::to_string(printQueue_.size()) + " queued, " + std::to_string(printJobsCompleted_) + " completed");
    } else {
        int y = box.top + 16;
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(static_cast<int16_t>(box.left + 10), static_cast<int16_t>(y),
                         "Enabled: " + std::to_string(extOn) + " of " + std::to_string(extTotal) +
                         "   (Disabled: " + std::to_string(extTotal - extOn) + ")");
        if (extTotal > 10) {
            qd_.drawButton({static_cast<int16_t>(box.top + 4), static_cast<int16_t>(box.right - 68),
                            static_cast<int16_t>(box.top + 20), static_cast<int16_t>(box.right - 40)}, "Up", false);
            qd_.drawButton({static_cast<int16_t>(box.top + 4), static_cast<int16_t>(box.right - 36),
                            static_cast<int16_t>(box.top + 20), static_cast<int16_t>(box.right - 8)}, "Dn", false);
        }
        int rowTop = box.top + 26;
        int rowH = 17;
        int visRows = std::max(1, (box.bottom - 6 - rowTop) / rowH);
        int maxS = std::max(0, extTotal - visRows);
        int scroll = std::clamp(sysProfScroll_, 0, maxS);
        for (int i = 0; i < visRows && (scroll + i) < extTotal; ++i) {
            const auto& e = extensions_[static_cast<size_t>(scroll + i)];
            int ry = rowTop + i * rowH;
            if ((i & 1) == 1 && qd_.colorMode()) {
                qd_.fillRectRGB({static_cast<int16_t>(ry), static_cast<int16_t>(box.left + 2),
                                 static_cast<int16_t>(ry + rowH), static_cast<int16_t>(box.right - 2)}, {242, 244, 252});
            }
            if (qd_.colorMode()) qd_.setForeColor(e.enabled ? RGBColor{32, 128, 56} : RGBColor{140, 140, 152});
            qd_.drawStringAt(static_cast<int16_t>(box.left + 10), static_cast<int16_t>(ry + 12), e.enabled ? "[ON]" : "[OFF]");
            qd_.setForeColor({0, 0, 0});
            qd_.drawStringAt(static_cast<int16_t>(box.left + 50), static_cast<int16_t>(ry + 12), e.name);
            int cw = BitmapFonts::stringWidth(FONT_GENEVA, e.category);
            if (qd_.colorMode()) qd_.setForeColor({100, 106, 124});
            qd_.drawStringAt(static_cast<int16_t>(box.right - cw - 10), static_cast<int16_t>(ry + 12), e.category);
            qd_.setForeColor({0, 0, 0});
        }
    }

    // Footer buttons
    int btnY = height - 29;
    qd_.drawButton({static_cast<int16_t>(btnY), 12, static_cast<int16_t>(btnY + 20), 112}, "Copy Report", false);
    qd_.drawButton({static_cast<int16_t>(btnY), 120, static_cast<int16_t>(btnY + 20), 186}, "Refresh", false);
    qd_.drawButton({static_cast<int16_t>(btnY), static_cast<int16_t>(width - 90),
                    static_cast<int16_t>(btnY + 20), static_cast<int16_t>(width - 12)}, "OK", true);
}

void MacDesktop::handleSystemProfilerClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();

    // Tab strip y=44..64
    if (ly >= 44 && ly <= 64) {
        int tabW = (width - 28) / 4;
        for (int t = 0; t < 4; ++t) {
            int x0 = 12 + t * (tabW + 1);
            int x1 = (t == 3) ? (width - 12) : (x0 + tabW - 1);
            if (lx >= x0 && lx <= x1) {
                setSystemProfilerTab(t);
                return;
            }
        }
    }

    // Extensions tab Up/Dn buttons
    if (sysProfTab_ == 3 && ly >= 68 && ly <= 84) {
        int right = width - 12;
        if (lx >= right - 68 && lx <= right - 40 && sysProfScroll_ > 0) {
            sysProfScroll_--;
            dirty_ = true;
            return;
        }
        if (lx >= right - 36 && lx <= right - 8) {
            int visRows = std::max(1, ((height - 36) - 6 - (64 + 26)) / 17);
            int maxS = std::max(0, static_cast<int>(extensions_.size()) - visRows);
            if (sysProfScroll_ < maxS) sysProfScroll_++;
            dirty_ = true;
            return;
        }
    }

    // Footer buttons
    int btnY = height - 29;
    if (ly >= btnY && ly <= btnY + 20) {
        if (lx >= 12 && lx <= 112) {
            copySystemProfilerReport();
        } else if (lx >= 120 && lx <= 186) {
            dirty_ = true;
            showToast("System Profiler refreshed.");
        } else if (lx >= width - 90 && lx <= width - 12) {
            closeWindow(w.id);
        }
    }
}

// =========================================================================
// Sprint 17: Sharing Setup, Live CSS Cursors & Window Cycling (Cmd+` / ~)
// =========================================================================

std::string MacDesktop::webCursorName() const {
    if (bootPhase_ < 2 || ppcTb_.isAppRunning() || tb_.isAppRunning()) return {};
    const auto* w = activeWindow();
    if (!w || w->shaded || w->kind != DeskWinKind::WebBrowser) return {};
    if (!w->rect.contains(mousePos_.h, mousePos_.v) || webLastVp_.empty()) return {};
    int lx = mousePos_.h - w->rect.left;
    int ly = mousePos_.v - w->rect.top;
    if (!webLastVp_.contains(lx, ly)) return {};
    return tb_.webEngine().cursorAt(lx - webLastVp_.left, ly - webLastVp_.top);
}

const MacCursor* MacDesktop::activeCustomCursor() const {
    if (ppcTb_.isAppRunning()) return ppcTb_.activeCustomCursor();
    if (tb_.isAppRunning()) return tb_.activeCustomCursor();

    // Original clean-room 16x16 Classic Mac cursors for CSS pointer / move / not-allowed
    static const MacCursor kHandCursor = {
        {0x0C00, 0x0C00, 0x0C00, 0x0C00, 0x0C00, 0x0DB0, 0x0FFE, 0x0FFF,
         0x6FFF, 0x7FFF, 0x3FFE, 0x3FFE, 0x1FFC, 0x1FFC, 0x0FF8, 0x07F0},
        {0x1E00, 0x1E00, 0x1E00, 0x1E00, 0x1FB8, 0x1FFC, 0x1FFE, 0xF7FF,
         0xFFFF, 0xFFFF, 0x7FFF, 0x7FFF, 0x3FFE, 0x3FFE, 0x1FFC, 0x0FF8},
        0, 5
    };
    static const MacCursor kMoveCursor = {
        {0x0100, 0x0380, 0x07C0, 0x0100, 0x0100, 0x1110, 0x3118, 0x7FFC,
         0x3118, 0x1110, 0x0100, 0x0100, 0x07C0, 0x0380, 0x0100, 0x0000},
        {0x0380, 0x07C0, 0x0FE0, 0x0FE0, 0x1390, 0x3938, 0x7FFE, 0xFFFF,
         0x7FFE, 0x3938, 0x1390, 0x0FE0, 0x0FE0, 0x07C0, 0x0380, 0x0100},
        7, 7
    };
    static const MacCursor kNotAllowedCursor = {
        {0x07C0, 0x1830, 0x2008, 0x4C04, 0x4604, 0x8302, 0x8182, 0x80C2,
         0x8062, 0x8032, 0x401C, 0x4004, 0x2008, 0x1830, 0x07C0, 0x0000},
        {0x0FE0, 0x3FF8, 0x7FFC, 0xFE3E, 0xFF0E, 0xFF86, 0xFFC6, 0xFFE6,
         0xFFF6, 0xFFFE, 0x7FFE, 0x7FFE, 0x3FFC, 0x1FF8, 0x0FE0, 0x0000},
        7, 7
    };

    std::string cur = webCursorName();
    if (cur == "pointer") return &kHandCursor;
    if (cur == "move" || cur == "grab" || cur == "grabbing") return &kMoveCursor;
    if (cur == "not-allowed") return &kNotAllowedCursor;
    return nullptr;
}

int MacDesktop::cycleWindows(bool forward) {
    if (windows_.empty()) return -1;
    if (windows_.size() == 1) return windows_.back().id;
    if (forward) {
        // Move front window to back so next window rises to front
        DeskWindow front = std::move(windows_.back());
        windows_.pop_back();
        windows_.insert(windows_.begin(), std::move(front));
    } else {
        // Bring back window to front
        DeskWindow back = std::move(windows_.front());
        windows_.erase(windows_.begin());
        windows_.push_back(std::move(back));
    }
    dirty_ = true;
    return windows_.back().id;
}

void MacDesktop::openSharingSetup() {
    openOrFocusWindow(DeskWinKind::SharingSetup, "Sharing Setup", defaultRectForKind(DeskWinKind::SharingSetup));
}

void MacDesktop::setOwnerName(const std::string& name) {
    chooserUserName_ = name;
    chooserUserCursor_ = chooserUserName_.size();
    dirty_ = true;
}

void MacDesktop::setMacintoshName(const std::string& name) {
    sharingMacName_ = name;
    dirty_ = true;
}

void MacDesktop::setFileSharingActive(bool on) {
    fileSharingActive_ = on;
    if (auto* aud = tb_.audio()) aud->playTone(on ? 520.0f : 330.0f, 0.04f, 0.12f);
    showToast(on ? ("File Sharing is now on for '" + sharingMacName_ + "'.")
                 : "File Sharing has been stopped.");
    dirty_ = true;
}

void MacDesktop::setProgramLinkingActive(bool on) {
    programLinkingActive_ = on;
    showToast(on ? "Program Linking is now on." : "Program Linking has been stopped.");
    dirty_ = true;
}

void MacDesktop::renderSharingSetup(const DeskWindow& w, bool active) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {224, 226, 238});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Header badge + title
    if (qd_.colorMode()) qd_.drawColorIcon32(colorArtFolder(), 14, 7, false);
    else qd_.drawIcon32(iconFolder().img, iconFolder().mask, 14, 7, false);
    qd_.state().txFont = FONT_CHICAGO;
    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(54, 20, "Sharing Setup");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(54, 34, "Network Identity, File Sharing & Program Linking");

    // 1. Network Identity card (y=46..136)
    MacRect idBox = {46, 12, 136, static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(idBox, {248, 249, 255});
    else qd_.fillRect(idBox, QuickDraw::PAT_WHITE);
    qd_.frameRect(idBox);

    auto drawField = [&](int idx, int y, const char* label, const std::string& val, bool masked) {
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(22, static_cast<int16_t>(y + 12), label);
        MacRect fr = {static_cast<int16_t>(y), 134, static_cast<int16_t>(y + 18), static_cast<int16_t>(width - 22)};
        qd_.fillRect(fr, QuickDraw::PAT_WHITE);
        qd_.frameRect(fr);
        bool foc = active && (sharingFocusField_ == idx);
        if (foc && qd_.colorMode()) {
            qd_.setForeColor({44, 92, 196});
            qd_.frameRect({static_cast<int16_t>(fr.top - 1), static_cast<int16_t>(fr.left - 1),
                           static_cast<int16_t>(fr.bottom + 1), static_cast<int16_t>(fr.right + 1)});
            qd_.setForeColor({0, 0, 0});
        }
        std::string shown = masked ? std::string(val.size(), static_cast<char>(0xA5)) : val;
        if (foc && caretVisible()) shown.push_back('|');
        int maxW = (fr.right - fr.left) - 10;
        while (shown.size() > 3 && BitmapFonts::stringWidth(FONT_GENEVA, shown) > maxW) shown.erase(shown.begin());
        qd_.drawStringAt(static_cast<int16_t>(fr.left + 5), static_cast<int16_t>(y + 12), shown);
    };

    drawField(0, 56,  "Owner Name:",     chooserUserName_,     false);
    drawField(1, 82,  "Owner Password:", sharingOwnerPassword_, true);
    drawField(2, 108, "Macintosh Name:", sharingMacName_,       false);

    // 2. File Sharing card (y=146..210)
    MacRect fsBox = {146, 12, 210, static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(fsBox, {248, 249, 255});
    else qd_.fillRect(fsBox, QuickDraw::PAT_WHITE);
    qd_.frameRect(fsBox);
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(22, 164, "File Sharing");
    MacRect fsDot = {174, 22, 184, 32};
    if (qd_.colorMode()) {
        qd_.setForeColor(fileSharingActive_ ? RGBColor{40, 176, 72} : RGBColor{164, 168, 178});
        qd_.fillOval(fsDot, QuickDraw::PAT_BLACK);
        qd_.setForeColor({0, 0, 0});
    } else {
        qd_.fillOval(fsDot, fileSharingActive_ ? QuickDraw::PAT_BLACK : QuickDraw::PAT_LTGRAY);
    }
    qd_.frameOval(fsDot);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(38, 183, fileSharingActive_
        ? "File sharing is on. Others can access shared items."
        : "File sharing is off. Click Start to enable sharing.");
    qd_.drawButton({168, static_cast<int16_t>(width - 98), 188, static_cast<int16_t>(width - 22)},
                   fileSharingActive_ ? "Stop" : "Start", false);

    // 3. Program Linking card (y=220..284)
    MacRect plBox = {220, 12, 284, static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(plBox, {248, 249, 255});
    else qd_.fillRect(plBox, QuickDraw::PAT_WHITE);
    qd_.frameRect(plBox);
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(22, 238, "Program Linking");
    MacRect plDot = {248, 22, 258, 32};
    if (qd_.colorMode()) {
        qd_.setForeColor(programLinkingActive_ ? RGBColor{40, 176, 72} : RGBColor{164, 168, 178});
        qd_.fillOval(plDot, QuickDraw::PAT_BLACK);
        qd_.setForeColor({0, 0, 0});
    } else {
        qd_.fillOval(plDot, programLinkingActive_ ? QuickDraw::PAT_BLACK : QuickDraw::PAT_LTGRAY);
    }
    qd_.frameOval(plDot);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(38, 257, programLinkingActive_
        ? "Program linking is on. Remote apps can link."
        : "Program linking is off.");
    qd_.drawButton({242, static_cast<int16_t>(width - 98), 262, static_cast<int16_t>(width - 22)},
                   programLinkingActive_ ? "Stop" : "Start", false);
}

void MacDesktop::handleSharingSetupClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    if (lx >= 134 && lx <= width - 22) {
        if (ly >= 56 && ly <= 74) { sharingFocusField_ = 0; return; }
        if (ly >= 82 && ly <= 100) { sharingFocusField_ = 1; return; }
        if (ly >= 108 && ly <= 126) { sharingFocusField_ = 2; return; }
    }
    if (lx >= width - 98 && lx <= width - 22) {
        if (ly >= 168 && ly <= 188) {
            setFileSharingActive(!fileSharingActive_);
            return;
        }
        if (ly >= 242 && ly <= 262) {
            setProgramLinkingActive(!programLinkingActive_);
            return;
        }
    }
}

void MacDesktop::handleSharingSetupKey(uint8_t ascii) {
    if (ascii == 27) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::SharingSetup) closeWindow(tw->id);
        return;
    }
    if (ascii == '\t' || ascii == '\r' || ascii == '\n') {
        sharingFocusField_ = (sharingFocusField_ + 1) % 3;
        dirty_ = true;
        return;
    }
    std::string* target = (sharingFocusField_ == 0) ? &chooserUserName_
                        : (sharingFocusField_ == 1) ? &sharingOwnerPassword_
                        : &sharingMacName_;
    if (ascii == 8) {
        if (!target->empty()) target->pop_back();
    } else if (ascii >= 32 && ascii < 127 && target->size() < 31) {
        target->push_back(static_cast<char>(ascii));
    }
    if (sharingFocusField_ == 0) chooserUserCursor_ = chooserUserName_.size();
    dirty_ = true;
}

// =========================================================================
// Sprint 18: Energy Saver, Sleep Screen, SimpleText Save & App Menu Hide
// =========================================================================

bool MacDesktop::hideActiveWindow() {
    auto isFinderKind = [](DeskWinKind k) {
        return k == DeskWinKind::FinderHD || k == DeskWinKind::FinderVolume || k == DeskWinKind::FinderTrash;
    };
    DeskWindow* tw = topWindow();
    if (!tw || isFinderKind(tw->kind)) {
        setFinderWindowsVisible(finderHidden_);
        return true;
    }
    tw->visible = false;
    showToast("Hidden: " + tw->title);
    dirty_ = true;
    return true;
}

void MacDesktop::openEnergySaver() {
    openOrFocusWindow(DeskWinKind::EnergySaver, "Energy Saver", defaultRectForKind(DeskWinKind::EnergySaver));
}

void MacDesktop::setSystemSleepMin(int m) {
    static constexpr int kSteps[5] = {0, 5, 15, 30, 60};
    int best = kSteps[0];
    int bestDiff = std::abs(m - best);
    for (int s : kSteps) {
        if (std::abs(m - s) < bestDiff) { best = s; bestDiff = std::abs(m - s); }
    }
    sysSleepMin_ = best;
    if (!separateDispSleep_) dispSleepMin_ = best;
    dirty_ = true;
}

void MacDesktop::setDisplaySleepMin(int m) {
    static constexpr int kSteps[5] = {0, 5, 15, 30, 60};
    int best = kSteps[0];
    int bestDiff = std::abs(m - best);
    for (int s : kSteps) {
        if (std::abs(m - s) < bestDiff) { best = s; bestDiff = std::abs(m - s); }
    }
    dispSleepMin_ = best;
    dirty_ = true;
}

void MacDesktop::setSeparateDisplaySleep(bool on) {
    separateDispSleep_ = on;
    if (!on) dispSleepMin_ = sysSleepMin_;
    dirty_ = true;
}

void MacDesktop::enterSleep() {
    if (sleeping_ || shutDownScreen_ || tb_.isAppRunning() || ppcTb_.isAppRunning()) return;
    screenSaverActive_ = false;
    sleeping_ = true;
    sleepFrame_ = 0;
    openMenu_ = -1;
    openSubmenu_ = -1;
    if (auto* aud = tb_.audio()) aud->playTone(330.0f, 0.05f, 0.10f);
    dirty_ = true;
    render();
}

void MacDesktop::wakeFromSleep() {
    if (!sleeping_) return;
    sleeping_ = false;
    sleepFrame_ = 0;
    idleTicks_ = 0;
    if (auto* aud = tb_.audio()) aud->playTone(520.0f, 0.05f, 0.10f);
    showToast("Macintosh woke from sleep.");
    dirty_ = true;
    render();
}

void MacDesktop::renderSleepScreen() {
    int sw = qd_.screenWidth();
    int sh = qd_.screenHeight();
    qd_.resetClip();
    qd_.setOrigin(0, 0);
    qd_.penNormal();
    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(sh), static_cast<int16_t>(sw)}, {6, 8, 12});
    else qd_.fillRect({0, 0, static_cast<int16_t>(sh), static_cast<int16_t>(sw)}, QuickDraw::PAT_BLACK);

    // Subtle breathing power LED in bottom-right corner
    double phase = 0.5 + 0.5 * std::sin(static_cast<double>(sleepFrame_) * 0.08);
    int16_t cx = static_cast<int16_t>(sw - 26);
    int16_t cy = static_cast<int16_t>(sh - 22);
    MacRect led = {static_cast<int16_t>(cy - 5), static_cast<int16_t>(cx - 5),
                   static_cast<int16_t>(cy + 5), static_cast<int16_t>(cx + 5)};
    if (qd_.colorMode()) {
        uint8_t g = static_cast<uint8_t>(48 + phase * 192.0);
        uint8_t r = static_cast<uint8_t>(12 + phase * 36.0);
        qd_.setForeColor({r, g, static_cast<uint8_t>(r + 24)});
        qd_.fillOval(led, QuickDraw::PAT_BLACK);
        qd_.setForeColor({92, 100, 118});
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawCenteredString({static_cast<int16_t>(sh / 2 - 10), 0, static_cast<int16_t>(sh / 2 + 12), static_cast<int16_t>(sw)},
                               "System Sleeping  -  Press any key or click to wake");
        qd_.setForeColor({0, 0, 0});
    } else {
        if (phase > 0.35) qd_.fillOval(led, QuickDraw::PAT_WHITE);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = srcBic;
        qd_.drawCenteredString({static_cast<int16_t>(sh / 2 - 10), 0, static_cast<int16_t>(sh / 2 + 12), static_cast<int16_t>(sw)},
                               "System Sleeping  -  Press any key or click to wake");
        qd_.state().txMode = srcOr;
    }
}

void MacDesktop::renderEnergySaver(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {224, 226, 238});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Header badge: glowing green energy circle
    MacRect badge = {10, 16, 36, 42};
    if (qd_.colorMode()) {
        qd_.setForeColor({44, 152, 76});
        qd_.fillOval(badge, QuickDraw::PAT_BLACK);
        qd_.setForeColor({0, 0, 0});
    } else {
        qd_.fillOval(badge, QuickDraw::PAT_BLACK);
    }
    qd_.frameOval(badge);
    qd_.state().txFont = FONT_CHICAGO;
    if (qd_.colorMode()) qd_.setForeColor({255, 255, 255});
    else qd_.state().txMode = srcBic;
    qd_.drawCenteredString(badge, "E");
    qd_.state().txMode = srcOr;
    qd_.setForeColor({0, 0, 0});

    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(52, 22, "Energy Saver");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(52, 36, "System & Display Sleep Schedule");

    static constexpr int kSteps[5] = {0, 5, 15, 30, 60};
    static const char* kLabels[5] = {"Never", "5 min", "15 min", "30 min", "1 hr"};
    auto stepIdx = [&](int mins) {
        for (int i = 0; i < 5; ++i) if (kSteps[i] == mins) return i;
        return 0;
    };

    auto drawSlider = [&](int topY, const char* title, int mins, bool enabled) {
        int idx = stepIdx(mins);
        qd_.state().txFont = FONT_CHICAGO;
        if (!enabled && qd_.colorMode()) qd_.setForeColor({132, 136, 148});
        qd_.drawStringAt(20, static_cast<int16_t>(topY + 12), title);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(static_cast<int16_t>(width - 70), static_cast<int16_t>(topY + 12), kLabels[idx]);

        int x0 = 24;
        int x1 = width - 84;
        int trackY = topY + 26;
        MacRect track = {static_cast<int16_t>(trackY - 3), static_cast<int16_t>(x0),
                         static_cast<int16_t>(trackY + 3), static_cast<int16_t>(x1)};
        if (qd_.colorMode()) qd_.fillRectRGB(track, enabled ? RGBColor{202, 206, 222} : RGBColor{228, 230, 236});
        else qd_.fillRect(track, QuickDraw::PAT_LTGRAY);
        qd_.frameRect(track);

        for (int i = 0; i < 5; ++i) {
            int tx = x0 + (i * (x1 - x0)) / 4;
            qd_.moveTo(static_cast<int16_t>(tx), static_cast<int16_t>(trackY + 5));
            qd_.lineTo(static_cast<int16_t>(tx), static_cast<int16_t>(trackY + 9));
            int lw = BitmapFonts::stringWidth(FONT_GENEVA, kLabels[i]);
            int lx = std::clamp(tx - lw / 2, 16, width - 16 - lw);
            qd_.drawStringAt(static_cast<int16_t>(lx), static_cast<int16_t>(trackY + 19), kLabels[i]);
        }

        int kx = x0 + (idx * (x1 - x0)) / 4;
        MacRect knob = {static_cast<int16_t>(trackY - 8), static_cast<int16_t>(kx - 6),
                        static_cast<int16_t>(trackY + 8), static_cast<int16_t>(kx + 6)};
        if (qd_.colorMode()) qd_.fillRectRGB(knob, enabled ? RGBColor{66, 114, 206} : RGBColor{180, 184, 196});
        else qd_.fillRect(knob, enabled ? QuickDraw::PAT_BLACK : QuickDraw::PAT_LTGRAY);
        qd_.frameRect(knob);
        qd_.setForeColor({0, 0, 0});
    };

    MacRect card = {48, 12, static_cast<int16_t>(height - 44), static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(card, {248, 249, 255});
    else qd_.fillRect(card, QuickDraw::PAT_WHITE);
    qd_.frameRect(card);

    drawSlider(60, "System Sleep:", sysSleepMin_, true);
    qd_.drawCheckbox(22, 122, "Separate timing for display sleep", separateDispSleep_);
    drawSlider(146, "Display Sleep:", separateDispSleep_ ? dispSleepMin_ : sysSleepMin_, separateDispSleep_);

    // Footer status + Sleep Now default button
    qd_.state().txFont = FONT_GENEVA;
    std::string summary = (sysSleepMin_ == 0 && (!separateDispSleep_ || dispSleepMin_ == 0))
        ? "Auto-sleep: Never"
        : ("System: " + std::string(kLabels[stepIdx(sysSleepMin_)]) +
           "  |  Display: " + std::string(kLabels[stepIdx(separateDispSleep_ ? dispSleepMin_ : sysSleepMin_)]));
    qd_.drawStringAt(16, static_cast<int16_t>(height - 19), summary);
    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 114),
                    static_cast<int16_t>(height - 12), static_cast<int16_t>(width - 16)}, "Sleep Now", true);
}

void MacDesktop::handleEnergySaverClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();
    static constexpr int kSteps[5] = {0, 5, 15, 30, 60};
    int x0 = 24;
    int x1 = width - 84;
    auto pickStep = [&](int px) {
        int span = std::max(1, x1 - x0);
        int t = std::clamp(static_cast<int>(std::lround(static_cast<double>(px - x0) * 4.0 / span)), 0, 4);
        return kSteps[t];
    };

    // System Sleep slider (y = 74..108)
    if (lx >= x0 - 10 && lx <= x1 + 10 && ly >= 74 && ly <= 108) {
        setSystemSleepMin(pickStep(lx));
        return;
    }
    // Separate display sleep checkbox (y = 118..138)
    if (lx >= 18 && lx <= width - 20 && ly >= 118 && ly <= 138) {
        setSeparateDisplaySleep(!separateDispSleep_);
        return;
    }
    // Display Sleep slider (y = 160..194)
    if (separateDispSleep_ && lx >= x0 - 10 && lx <= x1 + 10 && ly >= 160 && ly <= 194) {
        setDisplaySleepMin(pickStep(lx));
        return;
    }
    // Sleep Now button
    if (ly >= height - 34 && ly <= height - 12 && lx >= width - 114 && lx <= width - 16) {
        enterSleep();
    }
}

std::string MacDesktop::saveSimpleTextToHD(const std::string& requestedName) {
    std::string nm = requestedName;
    if (nm.empty()) {
        if (!textDocTitle_.empty() && textDocTitle_ != "Untitled") {
            nm = textDocTitle_;
        } else {
            nm = "Untitled Note";
            auto taken = [&](const std::string& n) {
                for (const auto& it : hdItems_) if (it.name == n) return true;
                return false;
            };
            for (int k = 2; taken(nm) && k < 999; ++k) {
                nm = "Untitled Note " + std::to_string(k);
            }
        }
    }

    textDocTitle_ = nm;
    for (auto& w : windows_) {
        if (w.kind == DeskWinKind::TeachText) w.title = "SimpleText - " + nm;
    }

    SavedTextDoc doc;
    doc.name = nm;
    doc.text = textDoc_;
    doc.fontId = textFont_;
    doc.face = textFace_;
    savedTextDocs_[nm] = doc;

    bool existsHD = false;
    for (auto& it : hdItems_) {
        if (it.actionId == "stdoc:" + nm || it.name == nm) {
            it.name = nm;
            it.actionId = "stdoc:" + nm;
            it.sizeBytes = static_cast<uint32_t>(std::max<size_t>(1, textDoc_.size()));
            existsHD = true;
            break;
        }
    }
    if (!existsHD) {
        HDItem item;
        item.name = nm;
        item.iconType = 2;
        item.actionId = "stdoc:" + nm;
        item.fileType = fourCC("TEXT");
        item.creator = fourCC("ttxt");
        item.sizeBytes = static_cast<uint32_t>(std::max<size_t>(1, textDoc_.size()));
        item.userCreated = true;
        hdItems_.push_back(std::move(item));
    }

    // Mirror bytes into root MacVFS so Disk First Aid / filesystem callers see the saved file
    if (auto* existing = tb_.vfs().resolveNode(-1, MacVFS::ROOT_DIR_ID, nm)) {
        existing->dataFork.assign(textDoc_.begin(), textDoc_.end());
    } else {
        int32_t vfsId = 0;
        if (tb_.vfs().createFile(-1, MacVFS::ROOT_DIR_ID, nm, fourCC("TEXT"), fourCC("ttxt"), &vfsId) == 0 && vfsId > 0) {
            if (auto* node = tb_.vfs().findNodeById(vfsId)) {
                node->dataFork.assign(textDoc_.begin(), textDoc_.end());
            }
        }
    }

    showToast("Saved '" + nm + "' to Macintosh HD.");
    dirty_ = true;
    return nm;
}

bool MacDesktop::openSavedSimpleTextDoc(const std::string& name) {
    auto it = savedTextDocs_.find(name);
    if (it == savedTextDocs_.end()) return false;
    const auto& doc = it->second;
    textDocTitle_ = doc.name;
    textDoc_ = doc.text;
    textFont_ = doc.fontId;
    textFace_ = doc.face;
    textCursor_ = textSelAnchor_ = 0;
    textFindIdx_ = -1;
    auto* w = openOrFocusWindow(DeskWinKind::TeachText, "SimpleText - " + doc.name,
                                defaultRectForKind(DeskWinKind::TeachText));
    if (w) {
        w->title = "SimpleText - " + doc.name;
        w->scrollY = 0;
    }
    recordRecentDoc({doc.name, "hd", "stdoc:" + doc.name, -1, -1, -1});
    dirty_ = true;
    return true;
}

// =========================================================================
// Sprint 19: TCP/IP Control Panel, Labels Control Panel, Get Info Memory,
// MacWeb Duplicate Tab (Cmd+Shift+D) & Recent Files
// =========================================================================

void MacDesktop::openTcpIp() {
    openOrFocusWindow(DeskWinKind::TcpIp, "TCP/IP", defaultRectForKind(DeskWinKind::TcpIp));
}

static bool isValidIPv4(const std::string& ip) {
    int parts = 0;
    size_t i = 0;
    while (i < ip.size()) {
        if (!std::isdigit(static_cast<unsigned char>(ip[i]))) return false;
        int val = 0, digits = 0;
        while (i < ip.size() && std::isdigit(static_cast<unsigned char>(ip[i]))) {
            val = val * 10 + (ip[i++] - '0');
            if (++digits > 3 || val > 255) return false;
        }
        parts++;
        if (i < ip.size()) {
            if (ip[i++] != '.' || i == ip.size()) return false;
        }
    }
    return parts == 4;
}

std::string MacDesktop::testTcpIpConnection() {
    if (tcpConfigure_ == "Manually" && !isValidIPv4(tcpIpAddress_)) {
        tcpStatusMsg_ = "Error: Invalid manual IPv4 address '" + tcpIpAddress_ + "'.";
    } else if (tcpConfigure_ == "Manually" && !isValidIPv4(tcpSubnetMask_)) {
        tcpStatusMsg_ = "Error: Invalid subnet mask '" + tcpSubnetMask_ + "'.";
    } else {
        std::string shownIp = tcpIpAddress_.empty() ? "192.168.1.42" : tcpIpAddress_;
        tcpStatusMsg_ = "Connected via " + tcpConnectVia_ + " (" + tcpConfigure_ + ") - " + shownIp + " [Online]";
    }
    showToast(tcpStatusMsg_);
    dirty_ = true;
    return tcpStatusMsg_;
}

void MacDesktop::renderTcpIp(const DeskWindow& w, bool active) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {224, 226, 238});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Header badge
    MacRect badge = {10, 14, 36, 42};
    if (qd_.colorMode()) {
        qd_.setForeColor({42, 102, 186});
        qd_.fillRoundRect(badge, 6, 6, QuickDraw::PAT_BLACK);
        qd_.setForeColor({255, 255, 255});
    } else {
        qd_.fillRoundRect(badge, 6, 6, QuickDraw::PAT_BLACK);
        qd_.state().txMode = srcBic;
    }
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawCenteredString(badge, "IP");
    qd_.state().txMode = srcOr;
    qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(52, 22, "TCP/IP  (Open Transport)");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(52, 36, "Network Interface, Addressing & Diagnostics");

    MacRect card = {46, 12, static_cast<int16_t>(height - 46), static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(card, {248, 249, 255});
    else qd_.fillRect(card, QuickDraw::PAT_WHITE);
    qd_.frameRect(card);

    // Connect via & Configure selectors (pop-up style buttons)
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(22, 70, "Connect via:");
    qd_.drawButton({56, 142, 76, static_cast<int16_t>(width - 26)}, tcpConnectVia_ + "  v", false);

    qd_.drawStringAt(22, 98, "Configure:");
    qd_.drawButton({84, 142, 104, static_cast<int16_t>(width - 26)}, tcpConfigure_ + "  v", false);

    qd_.moveTo(20, 114); qd_.lineTo(static_cast<int16_t>(width - 22), 114);

    auto drawField = [&](int idx, int y, const char* lbl, const std::string& val) {
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(22, static_cast<int16_t>(y + 13), lbl);
        MacRect fr = {static_cast<int16_t>(y), 142, static_cast<int16_t>(y + 19), static_cast<int16_t>(width - 26)};
        qd_.fillRect(fr, QuickDraw::PAT_WHITE);
        qd_.frameRect(fr);
        bool foc = active && (tcpFocusField_ == idx);
        if (foc && qd_.colorMode()) {
            qd_.setForeColor({44, 92, 196});
            qd_.frameRect({static_cast<int16_t>(fr.top - 1), static_cast<int16_t>(fr.left - 1),
                           static_cast<int16_t>(fr.bottom + 1), static_cast<int16_t>(fr.right + 1)});
            qd_.setForeColor({0, 0, 0});
        }
        std::string shown = val + ((foc && caretVisible()) ? "|" : "");
        qd_.drawStringAt(static_cast<int16_t>(fr.left + 6), static_cast<int16_t>(y + 13), shown);
    };

    drawField(0, 124, "IP Address:",       tcpIpAddress_);
    drawField(1, 150, "Subnet Mask:",      tcpSubnetMask_);
    drawField(2, 176, "Router Address:",   tcpRouter_);
    drawField(3, 202, "Name Server Addr:", tcpNameServers_);

    // Live status readout strip
    MacRect stBox = {230, 22, 252, static_cast<int16_t>(width - 24)};
    if (qd_.colorMode()) qd_.fillRectRGB(stBox, {236, 240, 250});
    else qd_.fillRect(stBox, QuickDraw::PAT_WHITE);
    qd_.frameRect(stBox);
    std::string statusShown = tcpStatusMsg_;
    int maxSW = (stBox.right - stBox.left) - 12;
    while (statusShown.size() > 6 && BitmapFonts::stringWidth(FONT_GENEVA, statusShown) > maxSW) statusShown.pop_back();
    qd_.drawStringAt(28, 244, statusShown);

    // Footer buttons
    qd_.drawButton({static_cast<int16_t>(height - 34), 14, static_cast<int16_t>(height - 12), 146}, "Test Connection", false);
    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 96), static_cast<int16_t>(height - 12), static_cast<int16_t>(width - 14)}, "OK", true);
}

void MacDesktop::handleTcpIpClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();

    if (lx >= 142 && lx <= width - 26) {
        if (ly >= 56 && ly <= 76) {
            setTcpConnectVia(tcpConnectVia_ == "Ethernet" ? "PPP" : "Ethernet");
            return;
        }
        if (ly >= 84 && ly <= 104) {
            setTcpConfigure(tcpConfigure_ == "Using DHCP Server" ? "Manually" : "Using DHCP Server");
            return;
        }
        if (ly >= 124 && ly <= 143) { tcpFocusField_ = 0; return; }
        if (ly >= 150 && ly <= 169) { tcpFocusField_ = 1; return; }
        if (ly >= 176 && ly <= 195) { tcpFocusField_ = 2; return; }
        if (ly >= 202 && ly <= 221) { tcpFocusField_ = 3; return; }
    }
    if (ly >= height - 34 && ly <= height - 12) {
        if (lx >= 14 && lx <= 146) { testTcpIpConnection(); return; }
        if (lx >= width - 96 && lx <= width - 14) { closeWindow(w.id); return; }
    }
}

void MacDesktop::handleTcpIpKey(uint8_t ascii) {
    if (ascii == 27) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::TcpIp) closeWindow(tw->id);
        return;
    }
    if (ascii == '\t' || ascii == '\r' || ascii == '\n') {
        tcpFocusField_ = (tcpFocusField_ + 1) % 4;
        dirty_ = true;
        return;
    }
    std::string* target = (tcpFocusField_ == 0) ? &tcpIpAddress_
                        : (tcpFocusField_ == 1) ? &tcpSubnetMask_
                        : (tcpFocusField_ == 2) ? &tcpRouter_
                        : &tcpNameServers_;
    if (ascii == 8) {
        if (!target->empty()) target->pop_back();
    } else if (ascii >= 32 && ascii < 127 && target->size() < 40) {
        target->push_back(static_cast<char>(ascii));
    }
    dirty_ = true;
}

void MacDesktop::openLabelsPanel() {
    openOrFocusWindow(DeskWinKind::LabelsCP, "Labels", defaultRectForKind(DeskWinKind::LabelsCP));
}

std::string MacDesktop::customLabelName(int idx) const {
    if (idx < 0 || idx >= 7) return "None";
    return labelNames_[static_cast<size_t>(idx)];
}

void MacDesktop::setCustomLabelName(int idx, const std::string& name) {
    if (idx < 0 || idx >= 7 || name.empty()) return;
    labelNames_[static_cast<size_t>(idx)] = name;
    gLiveLabelNames[static_cast<size_t>(idx)] = name;
    dirty_ = true;
}

uint8_t MacDesktop::customLabelColorIdx(int idx) const {
    if (idx < 0 || idx >= 7) return 0;
    return labelColorIdx_[static_cast<size_t>(idx)];
}

void MacDesktop::setCustomLabelColorIdx(int idx, uint8_t colorIdx) {
    if (idx < 0 || idx >= 7) return;
    uint8_t c = static_cast<uint8_t>(colorIdx & 7u);
    labelColorIdx_[static_cast<size_t>(idx)] = c;
    gLiveLabelColors[static_cast<size_t>(idx)] = c;
    dirty_ = true;
}

void MacDesktop::renderLabelsPanel(const DeskWindow& w, bool active) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {224, 226, 238});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    qd_.state().txFont = FONT_CHICAGO;
    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(16, 20, "Labels");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(16, 34, "Click a swatch to cycle colors, or click text to rename:");

    MacRect card = {44, 12, static_cast<int16_t>(height - 40), static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(card, {248, 249, 255});
    else qd_.fillRect(card, QuickDraw::PAT_WHITE);
    qd_.frameRect(card);

    for (int i = 0; i < 7; ++i) {
        int ry = 54 + i * 29;
        // Color swatch
        MacRect sw = {static_cast<int16_t>(ry), 22, static_cast<int16_t>(ry + 18), 54};
        if (qd_.colorMode()) qd_.fillRectRGB(sw, kLabelSwatchPalette[labelColorIdx_[static_cast<size_t>(i)] & 7u]);
        else qd_.fillRect(sw, QuickDraw::PAT_DKGRAY);
        qd_.frameRect(sw);

        // Editable name box
        MacRect nr = {static_cast<int16_t>(ry), 64, static_cast<int16_t>(ry + 18), static_cast<int16_t>(width - 24)};
        qd_.fillRect(nr, QuickDraw::PAT_WHITE);
        qd_.frameRect(nr);
        bool foc = active && (labelsFocusIdx_ == i);
        if (foc && qd_.colorMode()) {
            qd_.setForeColor({44, 92, 196});
            qd_.frameRect({static_cast<int16_t>(nr.top - 1), static_cast<int16_t>(nr.left - 1),
                           static_cast<int16_t>(nr.bottom + 1), static_cast<int16_t>(nr.right + 1)});
            qd_.setForeColor({0, 0, 0});
        }
        std::string shown = labelNames_[static_cast<size_t>(i)] + ((foc && caretVisible()) ? "|" : "");
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(70, static_cast<int16_t>(ry + 13), shown);
    }

    qd_.drawButton({static_cast<int16_t>(height - 32), 14, static_cast<int16_t>(height - 10), 126}, "Reset Defaults", false);
    qd_.drawButton({static_cast<int16_t>(height - 32), static_cast<int16_t>(width - 88), static_cast<int16_t>(height - 10), static_cast<int16_t>(width - 14)}, "OK", true);
}

void MacDesktop::handleLabelsPanelClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();

    for (int i = 0; i < 7; ++i) {
        int ry = 54 + i * 29;
        if (ly >= ry && ly <= ry + 18) {
            if (lx >= 22 && lx <= 54) {
                setCustomLabelColorIdx(i, static_cast<uint8_t>((labelColorIdx_[static_cast<size_t>(i)] + 1) & 7u));
                return;
            }
            if (lx >= 64 && lx <= width - 24) {
                labelsFocusIdx_ = i;
                return;
            }
        }
    }
    if (ly >= height - 32 && ly <= height - 10) {
        if (lx >= 14 && lx <= 126) {
            static const char* kDefs[7] = {"Essential", "Hot", "In Progress", "Cool", "Personal", "Project 1", "Project 2"};
            for (int i = 0; i < 7; ++i) {
                setCustomLabelName(i, kDefs[i]);
                setCustomLabelColorIdx(i, static_cast<uint8_t>(i));
            }
            showToast("Labels reset to Mac OS 7.5.5 defaults.");
            return;
        }
        if (lx >= width - 88 && lx <= width - 14) {
            closeWindow(w.id);
        }
    }
}

void MacDesktop::handleLabelsPanelKey(uint8_t ascii) {
    if (ascii == 27) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::LabelsCP) closeWindow(tw->id);
        return;
    }
    if (ascii == '\t' || ascii == '\r' || ascii == '\n') {
        labelsFocusIdx_ = (labelsFocusIdx_ < 0) ? 0 : ((labelsFocusIdx_ + 1) % 7);
        dirty_ = true;
        return;
    }
    if (labelsFocusIdx_ < 0 || labelsFocusIdx_ >= 7) return;
    std::string cur = labelNames_[static_cast<size_t>(labelsFocusIdx_)];
    if (ascii == 8) {
        if (!cur.empty()) cur.pop_back();
    } else if (ascii >= 32 && ascii < 127 && cur.size() < 20) {
        cur.push_back(static_cast<char>(ascii));
    }
    labelNames_[static_cast<size_t>(labelsFocusIdx_)] = cur;
    gLiveLabelNames[static_cast<size_t>(labelsFocusIdx_)] = cur.empty() ? "Label" : cur;
    dirty_ = true;
}

uint32_t MacDesktop::getInfoMinMemK() const {
    if (getInfoTarget_.metaKey.empty()) return 512u;
    auto it = itemMeta_.find(getInfoTarget_.metaKey);
    return (it != itemMeta_.end() && it->second.minMemK > 0) ? it->second.minMemK : 512u;
}

uint32_t MacDesktop::getInfoPrefMemK() const {
    if (getInfoTarget_.metaKey.empty()) return 1024u;
    auto it = itemMeta_.find(getInfoTarget_.metaKey);
    return (it != itemMeta_.end() && it->second.prefMemK > 0) ? it->second.prefMemK : 1024u;
}

void MacDesktop::setGetInfoMemory(uint32_t minK, uint32_t prefK) {
    if (getInfoTarget_.metaKey.empty()) return;
    uint32_t mn = std::clamp<uint32_t>(minK, 128u, 65536u);
    uint32_t pf = std::clamp<uint32_t>(std::max(prefK, mn), 128u, 65536u);
    auto& meta = itemMeta_[getInfoTarget_.metaKey];
    meta.minMemK = mn;
    meta.prefMemK = pf;
    dirty_ = true;
}

void MacDesktop::handleGetInfoKey(uint8_t ascii) {
    if (ascii == 27) {
        if (getInfoFocusField_ >= 0) {
            getInfoFocusField_ = -1;
            getInfoMemBuf_.clear();
            dirty_ = true;
        } else if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::GetInfo) {
            closeWindow(tw->id);
        }
        return;
    }
    if (getInfoFocusField_ < 0 || !getInfoTarget_.isApp) return;
    if (ascii == '\r' || ascii == '\n' || ascii == '\t') {
        uint32_t v = static_cast<uint32_t>(std::max(128, std::atoi(getInfoMemBuf_.c_str())));
        if (getInfoFocusField_ == 0) setGetInfoMemory(v, getInfoPrefMemK());
        else setGetInfoMemory(getInfoMinMemK(), v);
        if (ascii == '\t') {
            getInfoFocusField_ = (getInfoFocusField_ == 0) ? 1 : 0;
            getInfoMemBuf_ = std::to_string(getInfoFocusField_ == 0 ? getInfoMinMemK() : getInfoPrefMemK());
        } else {
            getInfoFocusField_ = -1;
            getInfoMemBuf_.clear();
        }
        dirty_ = true;
        return;
    }
    if (ascii == 8) {
        if (!getInfoMemBuf_.empty()) getInfoMemBuf_.pop_back();
    } else if (ascii >= '0' && ascii <= '9' && getInfoMemBuf_.size() < 6) {
        getInfoMemBuf_.push_back(static_cast<char>(ascii));
    }
    dirty_ = true;
}

bool MacDesktop::duplicateWebTab() {
    syncActiveWebTabFromEngine();
    if (webTabs_.size() >= 8) {
        showToast("Maximum of 8 MacWeb tabs reached.");
        return false;
    }
    if (activeWebTab_ < 0 || activeWebTab_ >= static_cast<int>(webTabs_.size())) return false;
    WebBrowserTab copy = webTabs_[static_cast<size_t>(activeWebTab_)];
    webTabs_.push_back(copy);
    activeWebTab_ = static_cast<int>(webTabs_.size()) - 1;
    switchWebTab(activeWebTab_);
    showToast("Duplicated tab: " + copy.url);
    dirty_ = true;
    return true;
}

void MacDesktop::addRecentFile(const std::string& path) {
    if (path.empty()) return;
    recentFiles_.erase(std::remove(recentFiles_.begin(), recentFiles_.end(), path), recentFiles_.end());
    recentFiles_.insert(recentFiles_.begin(), path);
    if (recentFiles_.size() > 8) recentFiles_.resize(8);
    dirty_ = true;
}

void MacDesktop::setRecentFiles(const std::vector<std::string>& files) {
    recentFiles_.clear();
    for (const auto& f : files) {
        if (!f.empty() && recentFiles_.size() < 8) recentFiles_.push_back(f);
    }
    dirty_ = true;
}

// =========================================================================
// Sprint 20: Numbers Control Panel, Startup Items Manager, Put Away (Cmd+Y)
// & MacWeb Reopen Closed Tab (Cmd+Shift+T)
// =========================================================================

void MacDesktop::openNumbersPanel() {
    openOrFocusWindow(DeskWinKind::NumbersCP, "Numbers", defaultRectForKind(DeskWinKind::NumbersCP));
}

void MacDesktop::applyNumberRegionPreset(const std::string& region) {
    numFormatRegion_ = region;
    if (region == "U.S.") {
        numDecimalSep_ = '.'; numThousandsSep_ = ','; numCurrencySym_ = "$"; numCurrencyPrefix_ = true; numMetricUnits_ = false;
    } else if (region == "U.K.") {
        numDecimalSep_ = '.'; numThousandsSep_ = ','; numCurrencySym_ = "\xA3"; numCurrencyPrefix_ = true; numMetricUnits_ = true;
    } else if (region == "France") {
        numDecimalSep_ = ','; numThousandsSep_ = ' '; numCurrencySym_ = "\xDB"; numCurrencyPrefix_ = false; numMetricUnits_ = true;
    } else if (region == "Germany") {
        numDecimalSep_ = ','; numThousandsSep_ = '.'; numCurrencySym_ = "\xDB"; numCurrencyPrefix_ = false; numMetricUnits_ = true;
    } else if (region == "Japan") {
        numDecimalSep_ = '.'; numThousandsSep_ = ','; numCurrencySym_ = "\xB4"; numCurrencyPrefix_ = true; numMetricUnits_ = true;
    }
    dirty_ = true;
}

void MacDesktop::setNumberFormat(const std::string& region, char decSep, char thouSep,
                                 const std::string& currSym, bool prefix, bool metric) {
    numFormatRegion_ = region.empty() ? "Custom" : region;
    numDecimalSep_ = decSep;
    numThousandsSep_ = thouSep;
    numCurrencySym_ = currSym.empty() ? "$" : currSym;
    numCurrencyPrefix_ = prefix;
    numMetricUnits_ = metric;
    dirty_ = true;
}

std::string MacDesktop::formatLocalizedNumber(double value, int decimals) const {
    bool neg = value < 0.0;
    double absV = std::fabs(value);
    decimals = std::clamp(decimals, 0, 6);
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.*f", decimals, absV);
    std::string raw(buf);
    size_t dot = raw.find('.');
    std::string intPart = (dot == std::string::npos) ? raw : raw.substr(0, dot);
    std::string fracPart = (dot == std::string::npos) ? std::string() : raw.substr(dot + 1);

    std::string grouped;
    int cnt = 0;
    for (int i = static_cast<int>(intPart.size()) - 1; i >= 0; --i) {
        if (cnt > 0 && (cnt % 3) == 0 && numThousandsSep_ != '\0') {
            grouped.push_back(numThousandsSep_);
        }
        grouped.push_back(intPart[static_cast<size_t>(i)]);
        cnt++;
    }
    std::reverse(grouped.begin(), grouped.end());
    std::string out = neg ? "-" : "";
    out += grouped;
    if (!fracPart.empty()) {
        out.push_back(numDecimalSep_);
        out += fracPart;
    }
    return out;
}

std::string MacDesktop::formatLocalizedCurrency(double value) const {
    std::string num = formatLocalizedNumber(std::fabs(value), 2);
    std::string neg = (value < 0.0) ? "-" : "";
    if (numCurrencyPrefix_) return neg + numCurrencySym_ + num;
    return neg + num + " " + numCurrencySym_;
}

std::string MacDesktop::formatCalcDisplayLocalized() const {
    if (calcDisplay_.empty()) return "0";
    bool neg = (!calcDisplay_.empty() && calcDisplay_[0] == '-');
    std::string body = neg ? calcDisplay_.substr(1) : calcDisplay_;
    size_t dot = body.find('.');
    std::string intPart = (dot == std::string::npos) ? body : body.substr(0, dot);
    std::string fracPart = (dot == std::string::npos) ? std::string() : body.substr(dot + 1);
    bool trailingDot = (dot != std::string::npos && fracPart.empty());
    // Format integer grouping only when all digits
    bool allDigits = !intPart.empty();
    for (char c : intPart) if (!std::isdigit(static_cast<unsigned char>(c))) allDigits = false;
    if (!allDigits) return calcDisplay_;

    std::string grouped;
    int cnt = 0;
    for (int i = static_cast<int>(intPart.size()) - 1; i >= 0; --i) {
        if (cnt > 0 && (cnt % 3) == 0 && numThousandsSep_ != '\0') grouped.push_back(numThousandsSep_);
        grouped.push_back(intPart[static_cast<size_t>(i)]);
        cnt++;
    }
    std::reverse(grouped.begin(), grouped.end());
    std::string out = (neg ? "-" : "") + grouped;
    if (trailingDot) out.push_back(numDecimalSep_);
    else if (!fracPart.empty()) { out.push_back(numDecimalSep_); out += fracPart; }
    return out;
}

void MacDesktop::renderNumbersPanel(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {224, 226, 238});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    qd_.state().txFont = FONT_CHICAGO;
    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(16, 20, "Numbers");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(16, 34, "Region, Separators, Currency & Measurement Units");

    MacRect card = {44, 12, static_cast<int16_t>(height - 40), static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(card, {248, 249, 255});
    else qd_.fillRect(card, QuickDraw::PAT_WHITE);
    qd_.frameRect(card);

    // Region preset buttons (6 pills across row)
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(20, 62, "Region:");
    static const char* kRegions[6] = {"U.S.", "U.K.", "France", "Germany", "Japan", "Custom"};
    int rw = (width - 102) / 6;
    for (int i = 0; i < 6; ++i) {
        int x0 = 80 + i * rw;
        int x1 = x0 + rw - 4;
        bool sel = (numFormatRegion_ == kRegions[i]);
        MacRect rb = {49, static_cast<int16_t>(x0), 67, static_cast<int16_t>(x1)};
        if (qd_.colorMode()) qd_.fillRectRGB(rb, sel ? RGBColor{176, 206, 250} : RGBColor{250, 250, 254});
        else qd_.fillRect(rb, sel ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        qd_.frameRect(rb);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = (!qd_.colorMode() && sel) ? srcBic : srcOr;
        qd_.drawCenteredString(rb, kRegions[i]);
        qd_.state().txMode = srcOr;
    }

    auto drawSeg = [&](int x0, int x1, int y0, const std::string& lbl, bool sel) {
        MacRect br = {static_cast<int16_t>(y0), static_cast<int16_t>(x0),
                      static_cast<int16_t>(y0 + 18), static_cast<int16_t>(x1)};
        if (qd_.colorMode()) qd_.fillRectRGB(br, sel ? RGBColor{176, 206, 250} : RGBColor{250, 250, 254});
        else qd_.fillRect(br, sel ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        qd_.frameRect(br);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = (!qd_.colorMode() && sel) ? srcBic : srcOr;
        qd_.drawCenteredString(br, lbl);
        qd_.state().txMode = srcOr;
    };

    // Separators
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(20, 94, "Decimal:");
    drawSeg(92, 134, 80, ".", numDecimalSep_ == '.');
    drawSeg(138, 180, 80, ",", numDecimalSep_ == ',');

    qd_.drawStringAt(208, 94, "Thousands:");
    drawSeg(278, 314, 80, ",", numThousandsSep_ == ',');
    drawSeg(318, 354, 80, ".", numThousandsSep_ == '.');
    drawSeg(358, 404, 80, "Space", numThousandsSep_ == ' ');

    // Currency symbol & placement
    qd_.drawStringAt(20, 124, "Currency:");
    static const char* kCurrSyms[4] = {"$", "\xA3", "\xDB", "\xB4"};
    for (int i = 0; i < 4; ++i) {
        drawSeg(92 + i * 38, 126 + i * 38, 110, kCurrSyms[i], numCurrencySym_ == kCurrSyms[i]);
    }
    drawSeg(266, 332, 110, "Prefix", numCurrencyPrefix_);
    drawSeg(336, 404, 110, "Suffix", !numCurrencyPrefix_);

    // Measurement units
    qd_.drawStringAt(20, 154, "Units:");
    drawSeg(92, 200, 140, "U.S. (mi / F)", !numMetricUnits_);
    drawSeg(208, 326, 140, "Metric (km / C)", numMetricUnits_);

    // Live formatted preview card
    MacRect pv = {178, 22, 250, static_cast<int16_t>(width - 22)};
    if (qd_.colorMode()) qd_.fillRectRGB(pv, {236, 240, 252});
    else qd_.fillRect(pv, QuickDraw::PAT_WHITE);
    qd_.frameRect(pv);
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(32, 196, "Live Preview:");
    qd_.drawStringAt(32, 218, "Number:   " + formatLocalizedNumber(1234567.89, 2));
    qd_.drawStringAt(32, 238, "Currency: " + formatLocalizedCurrency(1234.56));

    qd_.drawButton({static_cast<int16_t>(height - 32), static_cast<int16_t>(width - 88),
                    static_cast<int16_t>(height - 10), static_cast<int16_t>(width - 14)}, "OK", true);
}

void MacDesktop::handleNumbersPanelClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();

    if (ly >= 49 && ly <= 67) {
        static const char* kRegions[6] = {"U.S.", "U.K.", "France", "Germany", "Japan", "Custom"};
        int rw = (width - 102) / 6;
        for (int i = 0; i < 6; ++i) {
            int x0 = 80 + i * rw;
            int x1 = x0 + rw - 4;
            if (lx >= x0 && lx <= x1) { applyNumberRegionPreset(kRegions[i]); return; }
        }
    }
    if (ly >= 80 && ly <= 98) {
        if (lx >= 92 && lx <= 134) { numDecimalSep_ = '.'; numFormatRegion_ = "Custom"; return; }
        if (lx >= 138 && lx <= 180) { numDecimalSep_ = ','; numFormatRegion_ = "Custom"; return; }
        if (lx >= 278 && lx <= 314) { numThousandsSep_ = ','; numFormatRegion_ = "Custom"; return; }
        if (lx >= 318 && lx <= 354) { numThousandsSep_ = '.'; numFormatRegion_ = "Custom"; return; }
        if (lx >= 358 && lx <= 404) { numThousandsSep_ = ' '; numFormatRegion_ = "Custom"; return; }
    }
    if (ly >= 110 && ly <= 128) {
        static const char* kCurrSyms[4] = {"$", "\xA3", "\xDB", "\xB4"};
        for (int i = 0; i < 4; ++i) {
            if (lx >= 92 + i * 38 && lx <= 126 + i * 38) { numCurrencySym_ = kCurrSyms[i]; numFormatRegion_ = "Custom"; return; }
        }
        if (lx >= 266 && lx <= 332) { numCurrencyPrefix_ = true; numFormatRegion_ = "Custom"; return; }
        if (lx >= 336 && lx <= 404) { numCurrencyPrefix_ = false; numFormatRegion_ = "Custom"; return; }
    }
    if (ly >= 140 && ly <= 158) {
        if (lx >= 92 && lx <= 200) { numMetricUnits_ = false; return; }
        if (lx >= 208 && lx <= 326) { numMetricUnits_ = true; return; }
    }
    if (ly >= height - 32 && ly <= height - 10 && lx >= width - 88 && lx <= width - 14) {
        closeWindow(w.id);
    }
}

static const std::vector<std::string>& startupCatalog() {
    static const std::vector<std::string> kItems = {
        "Launcher", "Stickies", "Calculator", "AppleCD Audio Player", "SimpleText"
    };
    return kItems;
}

void MacDesktop::openStartupItems() {
    openOrFocusWindow(DeskWinKind::StartupItems, "Startup Items", defaultRectForKind(DeskWinKind::StartupItems));
}

void MacDesktop::setStartupItems(const std::vector<std::string>& items) {
    startupItems_ = items;
    dirty_ = true;
}

bool MacDesktop::isStartupItemEnabled(const std::string& name) const {
    return std::find(startupItems_.begin(), startupItems_.end(), name) != startupItems_.end();
}

void MacDesktop::setStartupItemEnabled(const std::string& name, bool enabled) {
    auto it = std::find(startupItems_.begin(), startupItems_.end(), name);
    if (enabled && it == startupItems_.end()) startupItems_.push_back(name);
    else if (!enabled && it != startupItems_.end()) startupItems_.erase(it);
    dirty_ = true;
}

int MacDesktop::runStartupItemsIfAllowed() {
    if (extensionsOffBoot_) return 0; // Shift held at boot skips Startup Items!
    int launched = 0;
    for (const auto& name : startupItems_) {
        if (name == "Launcher") {
            openOrFocusWindow(DeskWinKind::Launcher, "Launcher", defaultRectForKind(DeskWinKind::Launcher));
            launched++;
        } else if (name == "Stickies") {
            openOrFocusWindow(DeskWinKind::Stickies, "Stickies", {96, 270, 244, 466});
            launched++;
        } else if (name == "Calculator") {
            openOrFocusWindow(DeskWinKind::Calculator, "Calculator", defaultRectForKind(DeskWinKind::Calculator));
            launched++;
        } else if (name == "AppleCD Audio Player") {
            openOrFocusWindow(DeskWinKind::AudioCDPlayer, "AppleCD Audio Player", defaultRectForKind(DeskWinKind::AudioCDPlayer));
            launched++;
        } else if (name == "SimpleText") {
            openOrFocusWindow(DeskWinKind::TeachText, "SimpleText - " + textDocTitle_, defaultRectForKind(DeskWinKind::TeachText));
            launched++;
        }
    }
    return launched;
}

void MacDesktop::renderStartupItems(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {224, 226, 238});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    if (qd_.colorMode()) qd_.drawColorIcon32(colorArtFolder(), 14, 7, false);
    else qd_.drawIcon32(iconFolder().img, iconFolder().mask, 14, 7, false);
    qd_.state().txFont = FONT_CHICAGO;
    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(54, 20, "Startup Items");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(54, 34, "Checked items auto-launch on normal boot (Shift skips).");

    MacRect card = {46, 12, static_cast<int16_t>(height - 40), static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(card, {248, 249, 255});
    else qd_.fillRect(card, QuickDraw::PAT_WHITE);
    qd_.frameRect(card);

    const auto& cat = startupCatalog();
    for (size_t i = 0; i < cat.size(); ++i) {
        int ry = 60 + static_cast<int>(i) * 32;
        qd_.drawCheckbox(24, ry, cat[i], isStartupItemEnabled(cat[i]));
        if (i + 1 < cat.size() && qd_.colorMode()) {
            qd_.setForeColor({226, 230, 242});
            qd_.moveTo(20, static_cast<int16_t>(ry + 22));
            qd_.lineTo(static_cast<int16_t>(width - 22), static_cast<int16_t>(ry + 22));
            qd_.setForeColor({0, 0, 0});
        }
    }

    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(16, static_cast<int16_t>(height - 17),
                     std::to_string(startupItems_.size()) + " item(s) enabled");
    qd_.drawButton({static_cast<int16_t>(height - 32), static_cast<int16_t>(width - 88),
                    static_cast<int16_t>(height - 10), static_cast<int16_t>(width - 14)}, "OK", true);
}

void MacDesktop::handleStartupItemsClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();
    const auto& cat = startupCatalog();
    for (size_t i = 0; i < cat.size(); ++i) {
        int ry = 60 + static_cast<int>(i) * 32;
        if (lx >= 20 && lx <= width - 20 && ly >= ry - 4 && ly <= ry + 18) {
            setStartupItemEnabled(cat[i], !isStartupItemEnabled(cat[i]));
            return;
        }
    }
    if (ly >= height - 32 && ly <= height - 10 && lx >= width - 88 && lx <= width - 14) {
        closeWindow(w.id);
    }
}

bool MacDesktop::putAwaySelectedTrash() {
    DeskWindow* tw = nullptr;
    for (int i = static_cast<int>(windows_.size()) - 1; i >= 0; --i) {
        if (windows_[static_cast<size_t>(i)].kind == DeskWinKind::FinderTrash &&
            windows_[static_cast<size_t>(i)].visible) {
            tw = &windows_[static_cast<size_t>(i)];
            break;
        }
    }
    if (!tw || trashItems_.empty()) return false;
    int idx = (tw->selectedItem >= 0 && tw->selectedItem < static_cast<int>(trashItems_.size()))
        ? tw->selectedItem : -1;
    if (idx < 0) return false;

    TrashedItem t = std::move(trashItems_[static_cast<size_t>(idx)]);
    trashItems_.erase(trashItems_.begin() + idx);
    tw->selectedItem = -1;
    tw->selectedItems.clear();

    if (t.origVolIdx >= 0 && t.origVolIdx < static_cast<int>(mountedVolumes_.size()) && !t.fileRecord.name.empty()) {
        mountedVolumes_[static_cast<size_t>(t.origVolIdx)].files.push_back(t.fileRecord);
    } else {
        HDItem restored;
        restored.name = t.name;
        restored.iconType = t.iconType;
        restored.actionId = t.actionId;
        restored.fileType = t.fileType;
        restored.creator = t.creator;
        restored.sizeBytes = t.sizeBytes;
        restored.isFolder = t.isFolder;
        restored.userCreated = true;
        int fid = userFolderIdByName(t.origWhere);
        if (fid > 0) folderContents_[fid].push_back(std::move(restored));
        else hdItems_.push_back(std::move(restored));
    }
    showToast("Put Away '" + t.name + "' to " + (t.origWhere.empty() ? "Macintosh HD" : t.origWhere) + ".");
    dirty_ = true;
    return true;
}

bool MacDesktop::reopenClosedWebTab() {
    if (webClosedTabs_.empty()) return false;
    if (webTabs_.size() >= 8) {
        showToast("Maximum of 8 MacWeb tabs reached.");
        return false;
    }
    syncActiveWebTabFromEngine();
    WebBrowserTab restored = std::move(webClosedTabs_.back());
    webClosedTabs_.pop_back();
    webTabs_.push_back(restored);
    activeWebTab_ = static_cast<int>(webTabs_.size()) - 1;
    auto& web = tb_.webEngine();
    if (!restored.customHtml.empty()) web.loadHtml(restored.url, restored.customHtml, false);
    else web.navigate(restored.url);
    if (!webLastVp_.empty()) web.render(webLastVp_);
    web.scrollTo(restored.scrollY);
    webUrlInput_ = restored.url;
    webUrlCursor_ = webUrlSelAnchor_ = webUrlInput_.size();
    syncActiveWebTabFromEngine();
    showToast("Reopened tab: " + restored.title);
    dirty_ = true;
    return true;
}

// =========================================================================
// Sprint 21: Color Control Panel (Highlight & Window Tint + WindowShade Sound)
// =========================================================================

struct NamedRGB { const char* name; RGBColor rgb; };

static const NamedRGB kHighlightColors[6] = {
    {"Sky Blue",  {176, 210, 255}},
    {"Lavender",  {214, 192, 255}},
    {"Gold",      {255, 228, 146}},
    {"Mint",      {174, 238, 198}},
    {"Rose",      {255, 192, 208}},
    {"Graphite",  {202, 206, 214}},
};

static const NamedRGB kWindowColors[5] = {
    {"Platinum",     {224, 226, 238}},
    {"Classic Blue", {194, 212, 242}},
    {"Sage",         {198, 224, 204}},
    {"Warm Gold",    {238, 226, 194}},
    {"Lilac",        {224, 208, 242}},
};

void MacDesktop::openColorPanel() {
    openOrFocusWindow(DeskWinKind::ColorCP, "Color", defaultRectForKind(DeskWinKind::ColorCP));
}

void MacDesktop::setHighlightColorName(const std::string& name) {
    for (const auto& c : kHighlightColors) {
        if (name == c.name) { highlightColorName_ = c.name; dirty_ = true; return; }
    }
}

RGBColor MacDesktop::highlightColorRGB() const {
    for (const auto& c : kHighlightColors) {
        if (highlightColorName_ == c.name) return c.rgb;
    }
    return kHighlightColors[0].rgb;
}

void MacDesktop::setWindowColorName(const std::string& name) {
    for (const auto& c : kWindowColors) {
        if (name == c.name) { windowColorName_ = c.name; dirty_ = true; return; }
    }
}

RGBColor MacDesktop::windowColorRGB() const {
    for (const auto& c : kWindowColors) {
        if (windowColorName_ == c.name) return c.rgb;
    }
    return kWindowColors[0].rgb;
}

void MacDesktop::renderColorPanel(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, windowColorRGB());
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Header rainbow badge
    for (int i = 0; i < 6; ++i) {
        MacRect stripe = {static_cast<int16_t>(10 + i * 4), 14, static_cast<int16_t>(14 + i * 4), 42};
        if (qd_.colorMode()) qd_.fillRectRGB(stripe, kHighlightColors[i].rgb);
        else qd_.fillRect(stripe, (i & 1) ? QuickDraw::PAT_BLACK : QuickDraw::PAT_LTGRAY);
    }
    qd_.frameRect({10, 14, 34, 42});
    qd_.state().txFont = FONT_CHICAGO;
    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(52, 22, "Color");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(52, 35, "Highlight Color, Window Tint & WindowShade Sound");

    MacRect card = {44, 12, static_cast<int16_t>(height - 40), static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(card, {250, 251, 255});
    else qd_.fillRect(card, QuickDraw::PAT_WHITE);
    qd_.frameRect(card);

    // 1. Highlight Color swatches (6)
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(22, 62, "Highlight Color:  " + highlightColorName_);
    int hw = (width - 54) / 6;
    for (int i = 0; i < 6; ++i) {
        int x0 = 22 + i * (hw + 2);
        MacRect sw = {70, static_cast<int16_t>(x0), 96, static_cast<int16_t>(x0 + hw - 2)};
        if (qd_.colorMode()) qd_.fillRectRGB(sw, kHighlightColors[i].rgb);
        else qd_.fillRect(sw, QuickDraw::PAT_LTGRAY);
        bool sel = (highlightColorName_ == kHighlightColors[i].name);
        qd_.frameRect(sw);
        if (sel) {
            qd_.frameRect({68, static_cast<int16_t>(x0 - 2), 98, static_cast<int16_t>(x0 + hw)});
        }
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawCenteredString({98, static_cast<int16_t>(x0 - 4), 112, static_cast<int16_t>(x0 + hw + 2)}, kHighlightColors[i].name);
    }

    // 2. Window Color tint swatches (5)
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(22, 130, "Window Color:  " + windowColorName_);
    int ww = (width - 52) / 5;
    for (int i = 0; i < 5; ++i) {
        int x0 = 22 + i * (ww + 2);
        MacRect sw = {138, static_cast<int16_t>(x0), 162, static_cast<int16_t>(x0 + ww - 2)};
        if (qd_.colorMode()) qd_.fillRectRGB(sw, kWindowColors[i].rgb);
        else qd_.fillRect(sw, QuickDraw::PAT_WHITE);
        bool sel = (windowColorName_ == kWindowColors[i].name);
        qd_.frameRect(sw);
        if (sel) {
            qd_.frameRect({136, static_cast<int16_t>(x0 - 2), 164, static_cast<int16_t>(x0 + ww)});
        }
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawCenteredString({164, static_cast<int16_t>(x0 - 4), 178, static_cast<int16_t>(x0 + ww + 2)}, kWindowColors[i].name);
    }

    // 3. Live Sample Text Highlight & Mini Window Bar Preview
    MacRect pv = {184, 22, 232, static_cast<int16_t>(width - 22)};
    if (qd_.colorMode()) qd_.fillRectRGB(pv, windowColorRGB());
    else qd_.fillRect(pv, QuickDraw::PAT_LTGRAY);
    qd_.frameRect(pv);
    // Mini titlebar strip
    qd_.fillRect({185, 23, 198, static_cast<int16_t>(width - 23)}, QuickDraw::PAT_WHITE);
    for (int yy = 187; yy <= 195; yy += 2) {
        qd_.moveTo(26, static_cast<int16_t>(yy)); qd_.lineTo(static_cast<int16_t>(width - 26), static_cast<int16_t>(yy));
    }
    MacRect hlSample = {204, 34, 222, static_cast<int16_t>(width - 34)};
    qd_.fillRect(hlSample, QuickDraw::PAT_WHITE);
    qd_.frameRect(hlSample);
    const char* samplePrefix = "Sample:  ";
    const char* sampleMid = "Highlighted classic text";
    int sx0 = 40 + BitmapFonts::stringWidth(FONT_GENEVA, samplePrefix) - 1;
    int sx1 = sx0 + BitmapFonts::stringWidth(FONT_GENEVA, sampleMid) + 2;
    MacRect selBand = {206, static_cast<int16_t>(sx0), 220, static_cast<int16_t>(sx1)};
    if (qd_.colorMode()) qd_.fillRectRGB(selBand, highlightColorRGB());
    else qd_.fillRect(selBand, QuickDraw::PAT_LTGRAY);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(40, 217, "Sample:  Highlighted classic text  preview");

    // 4. WindowShade mechanical sound toggle
    qd_.drawCheckbox(22, 246, "Play sound on WindowShade collapse/expand", windowShadeSoundEnabled_);

    qd_.drawButton({static_cast<int16_t>(height - 32), static_cast<int16_t>(width - 88),
                    static_cast<int16_t>(height - 10), static_cast<int16_t>(width - 14)}, "OK", true);
}

void MacDesktop::handleColorPanelClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();

    if (ly >= 68 && ly <= 112) {
        int hw = (width - 54) / 6;
        for (int i = 0; i < 6; ++i) {
            int x0 = 22 + i * (hw + 2);
            if (lx >= x0 && lx <= x0 + hw - 2) {
                setHighlightColorName(kHighlightColors[i].name);
                return;
            }
        }
    }
    if (ly >= 136 && ly <= 178) {
        int ww = (width - 52) / 5;
        for (int i = 0; i < 5; ++i) {
            int x0 = 22 + i * (ww + 2);
            if (lx >= x0 && lx <= x0 + ww - 2) {
                setWindowColorName(kWindowColors[i].name);
                return;
            }
        }
    }
    if (ly >= 242 && ly <= 262 && lx >= 18 && lx <= width - 20) {
        setWindowShadeSoundEnabled(!windowShadeSoundEnabled_);
        return;
    }
    if (ly >= height - 32 && ly <= height - 10 && lx >= width - 88 && lx <= width - 14) {
        closeWindow(w.id);
    }
}

// =========================================================================
// Sprint 22: Desktop Patterns Gallery (12 multi-color 8x8 tiles) & Speech CP
// =========================================================================

void MacDesktop::openDesktopPatterns() {
    patternBrowserIdx_ = std::clamp(desktopPatternPresetIdx_, 0, 11);
    openOrFocusWindow(DeskWinKind::DesktopPatterns, "Desktop Patterns", defaultRectForKind(DeskWinKind::DesktopPatterns));
}

const char* MacDesktop::desktopPatternPresetNameAt(int idx) {
    return kDeskPatternPresets[std::clamp(idx, 0, 11)].name;
}

std::string MacDesktop::desktopPatternPresetName() const {
    return kDeskPatternPresets[std::clamp(desktopPatternPresetIdx_, 0, 11)].name;
}

void MacDesktop::setDesktopPatternPreset(int idx) {
    desktopPatternPresetIdx_ = ((idx % 12) + 12) % 12;
    patternBrowserIdx_ = desktopPatternPresetIdx_;
    useDesktopPatternPreset_ = true;
    useCustomDesktopPattern_ = false;
    dirty_ = true;
    render();
}

bool MacDesktop::setDesktopPatternPresetByName(const std::string& name) {
    std::string target = toLowerCopy(name);
    for (int i = 0; i < 12; ++i) {
        if (toLowerCopy(kDeskPatternPresets[i].name) == target) {
            setDesktopPatternPreset(i);
            return true;
        }
    }
    return false;
}

void MacDesktop::renderDesktopPatterns(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, windowColorRGB());
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Header swatch icon + title
    const DeskPatternPreset& cur = kDeskPatternPresets[std::clamp(patternBrowserIdx_, 0, 11)];
    MacRect iconR = {10, 14, 34, 42};
    fillDeskPatternPreset(qd_, iconR, cur);
    qd_.frameRect(iconR);
    qd_.state().txFont = FONT_CHICAGO;
    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(52, 22, "Desktop Patterns");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(52, 35, "12 Classic Color 8x8 Tileable Patterns");

    // Outer white card
    MacRect card = {44, 12, static_cast<int16_t>(height - 42), static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(card, {250, 251, 255});
    else qd_.fillRect(card, QuickDraw::PAT_WHITE);
    qd_.frameRect(card);

    // Large live tiled preview swatch
    MacRect prev = {54, 22, 206, static_cast<int16_t>(width - 22)};
    fillDeskPatternPreset(qd_, prev, cur);
    qd_.frameRect(prev);
    qd_.frameRect({52, 20, 208, static_cast<int16_t>(width - 20)});

    // Prev / Counter + Name / Next bar
    qd_.drawButton({216, 22, 238, 86}, "< Prev", false);
    qd_.drawButton({216, static_cast<int16_t>(width - 86), 238, static_cast<int16_t>(width - 22)}, "Next >", false);
    char labelBuf[96];
    std::snprintf(labelBuf, sizeof(labelBuf), "%d of 12  -  %s", patternBrowserIdx_ + 1, cur.name);
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawCenteredString({216, 90, 238, static_cast<int16_t>(width - 90)}, labelBuf);

    // 12 clickable thumbnail swatches
    for (int i = 0; i < 12; ++i) {
        int sx0 = 22 + i * 32;
        MacRect sw = {248, static_cast<int16_t>(sx0), 270, static_cast<int16_t>(sx0 + 28)};
        fillDeskPatternPreset(qd_, sw, kDeskPatternPresets[i]);
        qd_.frameRect(sw);
        if (i == patternBrowserIdx_) {
            qd_.frameRect({246, static_cast<int16_t>(sx0 - 2), 272, static_cast<int16_t>(sx0 + 30)});
        }
        if (useDesktopPatternPreset_ && i == desktopPatternPresetIdx_) {
            MacRect dot = {265, static_cast<int16_t>(sx0 + 11), 269, static_cast<int16_t>(sx0 + 17)};
            if (qd_.colorMode()) qd_.fillRectRGB(dot, {255, 255, 255});
            else qd_.fillRect(dot, QuickDraw::PAT_WHITE);
            qd_.frameRect(dot);
        }
    }

    // Bottom status + Close + Set Desktop Pattern default button
    qd_.state().txFont = FONT_GENEVA;
    std::string activeLbl = useDesktopPatternPreset_ ? ("Active: " + desktopPatternPresetName())
                          : (useCustomDesktopPattern_ ? "Active: Custom 8x8" : ("Active: Classic #" + std::to_string(deskPatternIdx_ + 1)));
    qd_.drawStringAt(14, static_cast<int16_t>(height - 17), activeLbl);
    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 252),
                    static_cast<int16_t>(height - 10), static_cast<int16_t>(width - 186)}, "Close", false);
    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 178),
                    static_cast<int16_t>(height - 10), static_cast<int16_t>(width - 14)}, "Set Desktop Pattern", true);
}

void MacDesktop::handleDesktopPatternsClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();

    if (ly >= 216 && ly <= 238) {
        if (lx >= 22 && lx <= 86) {
            patternBrowserIdx_ = (patternBrowserIdx_ + 11) % 12;
            dirty_ = true;
            return;
        }
        if (lx >= width - 86 && lx <= width - 22) {
            patternBrowserIdx_ = (patternBrowserIdx_ + 1) % 12;
            dirty_ = true;
            return;
        }
    }
    if (ly >= 246 && ly <= 272) {
        for (int i = 0; i < 12; ++i) {
            int sx0 = 22 + i * 32;
            if (lx >= sx0 - 1 && lx <= sx0 + 29) {
                patternBrowserIdx_ = i;
                dirty_ = true;
                return;
            }
        }
    }
    if (ly >= height - 34 && ly <= height - 10) {
        if (lx >= width - 252 && lx <= width - 186) {
            closeWindow(w.id);
            return;
        }
        if (lx >= width - 178 && lx <= width - 14) {
            setDesktopPatternPreset(patternBrowserIdx_);
            showToast(std::string("Desktop pattern set to ") + desktopPatternPresetName() + ".");
            return;
        }
    }
}

void MacDesktop::handleDesktopPatternsKey(uint8_t ascii, int keyCode) {
    if (keyCode == 0x7B || ascii == 28) {
        patternBrowserIdx_ = (patternBrowserIdx_ + 11) % 12;
        dirty_ = true;
    } else if (keyCode == 0x7C || ascii == 29) {
        patternBrowserIdx_ = (patternBrowserIdx_ + 1) % 12;
        dirty_ = true;
    } else if (ascii == '\r' || ascii == '\n') {
        setDesktopPatternPreset(patternBrowserIdx_);
        showToast(std::string("Desktop pattern set to ") + desktopPatternPresetName() + ".");
    } else if (ascii == 27) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::DesktopPatterns) closeWindow(tw->id);
    }
}

void MacDesktop::openSpeechPanel() {
    openOrFocusWindow(DeskWinKind::SpeechCP, "Speech", defaultRectForKind(DeskWinKind::SpeechCP));
}

void MacDesktop::setSpeechRateWpm(int wpm) {
    speechRate_ = std::clamp(wpm, 100, 260);
    dirty_ = true;
}

void MacDesktop::setSimpleTextVoiceByName(const std::string& name) {
    std::string target = toLowerCopy(name);
    for (int i = 0; i < 4; ++i) {
        if (toLowerCopy(speechVoiceName(i)) == target) {
            setSimpleTextVoice(i);
            return;
        }
    }
}

bool MacDesktop::testSpeechVoice() {
    static const double kPitch[4] = {46.0, 62.0, 50.0, 56.0};
    const std::string sample = "Hello from Mac OS 7.5.5 PlainTalk.";
    double wpm = static_cast<double>(std::clamp(speechRate_, 100, 260));
    double secs = 0.0;
    if (auto* aud = tb_.audio()) {
        secs = aud->playSpeech(sample, speechVoice_, wpm, kPitch[std::clamp(speechVoice_, 0, 3)]);
    } else {
        secs = MacAudio::estimateSpeechSeconds(sample, wpm);
    }
    speakingTicks_ = std::max(30, static_cast<int>(secs * 60.0));
    lastSpokenText_ = sample;
    showToast(std::string("Testing voice: ") + speechVoiceName(speechVoice_) + " (" + std::to_string(speechRate_) + " wpm)");
    dirty_ = true;
    return true;
}

void MacDesktop::updateSpeechRateSliderAt(int lx) {
    int rel = std::clamp(lx - 96, 0, 208);
    speechRate_ = 100 + (rel * 160 + 104) / 208;
    dirty_ = true;
}

void MacDesktop::renderSpeechPanel(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, windowColorRGB());
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Header badge + speaker icon
    MacRect badge = {10, 14, 34, 42};
    if (qd_.colorMode()) qd_.fillRectRGB(badge, {238, 244, 255});
    else qd_.fillRect(badge, QuickDraw::PAT_WHITE);
    qd_.frameRect(badge);
    qd_.fillRect({18, 19, 26, 25}, QuickDraw::PAT_BLACK);
    qd_.moveTo(25, 18); qd_.lineTo(30, 14); qd_.lineTo(30, 30); qd_.lineTo(25, 26);
    qd_.moveTo(33, 18); qd_.lineTo(35, 22); qd_.lineTo(33, 26);
    qd_.moveTo(36, 15); qd_.lineTo(39, 22); qd_.lineTo(36, 29);

    qd_.state().txFont = FONT_CHICAGO;
    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(52, 22, "Speech");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(52, 35, "PlainTalk Voice, Rate & Talking Alerts");

    MacRect card = {46, 12, static_cast<int16_t>(height - 44), static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(card, {250, 251, 255});
    else qd_.fillRect(card, QuickDraw::PAT_WHITE);
    qd_.frameRect(card);

    auto drawRadio = [&](int x, int y, const std::string& label, bool on) {
        MacRect cr = {static_cast<int16_t>(y), static_cast<int16_t>(x),
                      static_cast<int16_t>(y + 11), static_cast<int16_t>(x + 11)};
        qd_.fillOval(cr, QuickDraw::PAT_WHITE);
        qd_.frameOval(cr);
        if (on) {
            MacRect dot = {static_cast<int16_t>(y + 3), static_cast<int16_t>(x + 3),
                           static_cast<int16_t>(y + 8), static_cast<int16_t>(x + 8)};
            qd_.fillOval(dot, QuickDraw::PAT_BLACK);
        }
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(static_cast<int16_t>(x + 16), static_cast<int16_t>(y + 9), label);
    };

    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(24, 64, std::string("Voice:  ") + speechVoiceName(speechVoice_));
    drawRadio(24,  74, "Fred (Classic Male)",     speechVoice_ == 0);
    drawRadio(206, 74, "Victoria (Clear Female)", speechVoice_ == 1);
    drawRadio(24,  96, "Zarvox (Robot Synth)",    speechVoice_ == 2);
    drawRadio(206, 96, "Trinoids (Sci-Fi Buzz)",  speechVoice_ == 3);

    qd_.moveTo(22, 120); qd_.lineTo(static_cast<int16_t>(width - 22), 120);

    // Speaking Rate slider (100..260 wpm)
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(24, 138, "Speaking Rate:");
    MacRect ratePill = {126, static_cast<int16_t>(width - 96), 144, static_cast<int16_t>(width - 24)};
    if (qd_.colorMode()) qd_.fillRectRGB(ratePill, {232, 238, 252});
    else qd_.fillRect(ratePill, QuickDraw::PAT_WHITE);
    qd_.frameRect(ratePill);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawCenteredString(ratePill, std::to_string(speechRate_) + " wpm");

    qd_.drawStringAt(24, 165, "Slow (100)");
    qd_.drawStringAt(312, 165, "Fast (260)");
    MacRect track = {158, 96, 164, 304};
    if (qd_.colorMode()) qd_.fillRectRGB(track, {212, 218, 232});
    else qd_.fillRect(track, QuickDraw::PAT_LTGRAY);
    qd_.frameRect(track);
    int thumbX = 96 + ((speechRate_ - 100) * 208) / 160;
    MacRect thumb = {151, static_cast<int16_t>(thumbX - 6), 171, static_cast<int16_t>(thumbX + 6)};
    if (qd_.colorMode()) qd_.fillRectRGB(thumb, {244, 246, 252});
    else qd_.fillRect(thumb, QuickDraw::PAT_WHITE);
    qd_.frameRect(thumb);
    qd_.moveTo(static_cast<int16_t>(thumbX), 154); qd_.lineTo(static_cast<int16_t>(thumbX), 168);

    qd_.moveTo(22, 182); qd_.lineTo(static_cast<int16_t>(width - 22), 182);

    // Talking Alerts
    qd_.drawCheckbox(24, 194, "Speak the alert text", speakAlerts_);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(40, 222, "Reads system alerts aloud with the active voice.");
    qd_.drawStringAt(40, 236, "Synced live with SimpleText PlainTalk Speech.");

    // Bottom buttons
    qd_.drawButton({static_cast<int16_t>(height - 34), 14,
                    static_cast<int16_t>(height - 10), 120}, "Test Voice", false);
    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 90),
                    static_cast<int16_t>(height - 10), static_cast<int16_t>(width - 14)}, "OK", true);
}

void MacDesktop::handleSpeechPanelClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();

    if (ly >= 70 && ly <= 90) {
        if (lx >= 20 && lx <= 198) { setSimpleTextVoice(0); return; }
        if (lx >= 202 && lx <= width - 16) { setSimpleTextVoice(1); return; }
    }
    if (ly >= 92 && ly <= 112) {
        if (lx >= 20 && lx <= 198) { setSimpleTextVoice(2); return; }
        if (lx >= 202 && lx <= width - 16) { setSimpleTextVoice(3); return; }
    }
    if (ly >= 146 && ly <= 176 && lx >= 88 && lx <= 312) {
        dragSpeechRateSlider_ = true;
        updateSpeechRateSliderAt(lx);
        return;
    }
    if (ly >= 190 && ly <= 212 && lx >= 20 && lx <= width - 20) {
        speakAlerts_ = !speakAlerts_;
        showToast(speakAlerts_ ? "Talking Alerts enabled." : "Talking Alerts disabled.");
        dirty_ = true;
        return;
    }
    if (ly >= height - 34 && ly <= height - 10) {
        if (lx >= 14 && lx <= 120) {
            testSpeechVoice();
            return;
        }
        if (lx >= width - 90 && lx <= width - 14) {
            closeWindow(w.id);
            return;
        }
    }
}

// =========================================================================
// Sprint 23: Apple Menu Options, Easy Access, CloseView 2x & Font Suitcase
// =========================================================================

void MacDesktop::openAppleMenuOptions() {
    openOrFocusWindow(DeskWinKind::AppleMenuOpt, "Apple Menu Options", defaultRectForKind(DeskWinKind::AppleMenuOpt));
}

void MacDesktop::setAppleSubmenusEnabled(bool on) {
    appleSubmenus_ = on;
    if (!on) { openSubmenu_ = -1; hoverSubmenuItem_ = -1; }
    dirty_ = true;
}

void MacDesktop::setRecentAppsMax(int maxItems) {
    recentAppsMax_ = std::clamp(maxItems, 5, 20);
    if (recentApps_.size() > static_cast<size_t>(recentAppsMax_)) {
        recentApps_.resize(static_cast<size_t>(recentAppsMax_));
    }
    dirty_ = true;
}

void MacDesktop::setRecentDocsMax(int maxItems) {
    recentDocsMax_ = std::clamp(maxItems, 5, 20);
    if (recentDocs_.size() > static_cast<size_t>(recentDocsMax_)) {
        recentDocs_.resize(static_cast<size_t>(recentDocsMax_));
    }
    dirty_ = true;
}

void MacDesktop::renderAppleMenuOptions(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, windowColorRGB());
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    MacRect badge = {10, 14, 34, 42};
    if (qd_.colorMode()) qd_.fillRectRGB(badge, {250, 251, 255});
    else qd_.fillRect(badge, QuickDraw::PAT_WHITE);
    qd_.frameRect(badge);
    if (qd_.colorMode()) qd_.drawRainbowApple(22, 16);
    else qd_.drawStringAt(23, 27, "A");

    qd_.state().txFont = FONT_CHICAGO;
    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(52, 22, "Apple Menu Options");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(52, 35, "Submenus & Recently Used Items");

    MacRect card = {46, 12, static_cast<int16_t>(height - 44), static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(card, {250, 251, 255});
    else qd_.fillRect(card, QuickDraw::PAT_WHITE);
    qd_.frameRect(card);

    auto drawRadio = [&](int x, int y, const std::string& label, bool on) {
        MacRect cr = {static_cast<int16_t>(y), static_cast<int16_t>(x),
                      static_cast<int16_t>(y + 11), static_cast<int16_t>(x + 11)};
        qd_.fillOval(cr, QuickDraw::PAT_WHITE);
        qd_.frameOval(cr);
        if (on) {
            qd_.fillOval({static_cast<int16_t>(y + 3), static_cast<int16_t>(x + 3),
                          static_cast<int16_t>(y + 8), static_cast<int16_t>(x + 8)}, QuickDraw::PAT_BLACK);
        }
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(static_cast<int16_t>(x + 16), static_cast<int16_t>(y + 9), label);
    };

    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(24, 66, "Submenus:");
    drawRadio(24, 76, "On  (Cascading menus in Apple menu)", appleSubmenus_);
    drawRadio(24, 96, "Off (Flat Apple menu list)", !appleSubmenus_);

    qd_.moveTo(22, 118); qd_.lineTo(static_cast<int16_t>(width - 22), 118);

    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(24, 136, "Remember recently used items:");
    auto drawSeg = [&](int x0, int x1, int y0, const char* lbl, bool sel) {
        MacRect br = {static_cast<int16_t>(y0), static_cast<int16_t>(x0),
                      static_cast<int16_t>(y0 + 20), static_cast<int16_t>(x1)};
        if (qd_.colorMode()) qd_.fillRectRGB(br, sel ? highlightColorRGB() : RGBColor{246, 248, 252});
        else qd_.fillRect(br, sel ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        qd_.frameRect(br);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = (!qd_.colorMode() && sel) ? srcBic : srcOr;
        qd_.drawCenteredString(br, lbl);
        qd_.state().txMode = srcOr;
    };

    static const int kLimits[4] = {5, 10, 15, 20};
    static const char* kLimitLbls[4] = {"5", "10", "15", "20"};
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(24, 160, "Applications:");
    for (int i = 0; i < 4; ++i) {
        drawSeg(116 + i * 48, 158 + i * 48, 146, kLimitLbls[i], recentAppsMax_ == kLimits[i]);
    }
    qd_.drawStringAt(24, 190, "Documents:");
    for (int i = 0; i < 4; ++i) {
        drawSeg(116 + i * 48, 158 + i * 48, 176, kLimitLbls[i], recentDocsMax_ == kLimits[i]);
    }

    char summary[96];
    std::snprintf(summary, sizeof(summary), "Tracking %zu/%d apps, %zu/%d docs (MRU).",
                  recentApps_.size(), recentAppsMax_, recentDocs_.size(), recentDocsMax_);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(24, 222, summary);

    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 90),
                    static_cast<int16_t>(height - 10), static_cast<int16_t>(width - 14)}, "OK", true);
}

void MacDesktop::handleAppleMenuOptionsClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();

    if (lx >= 20 && lx <= width - 20 && ly >= 72 && ly <= 92) { setAppleSubmenusEnabled(true); return; }
    if (lx >= 20 && lx <= width - 20 && ly >= 92 && ly <= 112) { setAppleSubmenusEnabled(false); return; }

    static const int kLimits[4] = {5, 10, 15, 20};
    if (ly >= 146 && ly <= 166) {
        for (int i = 0; i < 4; ++i) {
            if (lx >= 116 + i * 48 && lx <= 158 + i * 48) { setRecentAppsMax(kLimits[i]); return; }
        }
    }
    if (ly >= 176 && ly <= 196) {
        for (int i = 0; i < 4; ++i) {
            if (lx >= 116 + i * 48 && lx <= 158 + i * 48) { setRecentDocsMax(kLimits[i]); return; }
        }
    }
    if (ly >= height - 34 && ly <= height - 10 && lx >= width - 90 && lx <= width - 14) {
        closeWindow(w.id);
    }
}

void MacDesktop::openEasyAccessPanel() {
    openOrFocusWindow(DeskWinKind::EasyAccessCP, "Easy Access", defaultRectForKind(DeskWinKind::EasyAccessCP));
}

void MacDesktop::setStickyKeysEnabled(bool on) {
    stickyKeys_ = on;
    if (!on) { stickyShiftLatched_ = false; stickyCmdLatched_ = false; }
    dirty_ = true;
}

void MacDesktop::renderEasyAccessPanel(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, windowColorRGB());
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    MacRect badge = {10, 14, 34, 42};
    if (qd_.colorMode()) qd_.fillRectRGB(badge, {236, 246, 236});
    else qd_.fillRect(badge, QuickDraw::PAT_WHITE);
    qd_.frameRect(badge);
    qd_.frameRect({16, 18, 28, 38});
    qd_.moveTo(21, 20); qd_.lineTo(25, 20);
    qd_.moveTo(28, 20); qd_.lineTo(35, 20);
    qd_.moveTo(21, 24); qd_.lineTo(35, 24);

    qd_.state().txFont = FONT_CHICAGO;
    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(52, 22, "Easy Access");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(52, 35, "Sticky Keys, Slow Keys, Mouse Keys & CloseView");

    MacRect card = {46, 12, static_cast<int16_t>(height - 44), static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(card, {250, 251, 255});
    else qd_.fillRect(card, QuickDraw::PAT_WHITE);
    qd_.frameRect(card);

    qd_.drawCheckbox(24, 62, "Sticky Keys (latch Shift / Cmd)", stickyKeys_);
    std::string latchStr = !stickyKeys_ ? "Off"
                         : (stickyShiftLatched_ && stickyCmdLatched_) ? "Shift+Cmd Latched"
                         : stickyShiftLatched_ ? "Shift Latched"
                         : stickyCmdLatched_ ? "Cmd Latched"
                         : "Ready";
    MacRect latchPill = {59, static_cast<int16_t>(width - 118), 77, static_cast<int16_t>(width - 22)};
    if (qd_.colorMode()) qd_.fillRectRGB(latchPill, (stickyShiftLatched_ || stickyCmdLatched_) ? RGBColor{255, 224, 112} : RGBColor{232, 238, 250});
    else qd_.fillRect(latchPill, QuickDraw::PAT_WHITE);
    qd_.frameRect(latchPill);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawCenteredString(latchPill, latchStr);
    qd_.drawStringAt(40, 90, "Press Shift or Cmd once to latch for the next key.");

    qd_.drawCheckbox(24, 108, "Slow Keys (filter accidental bounce)", slowKeys_);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(40, 134, "Ignores rapid duplicate taps on the same key.");

    qd_.drawCheckbox(24, 152, "Mouse Keys (keypad moves pointer)", mouseKeys_);
    char posBuf[64];
    std::snprintf(posBuf, sizeof(posBuf), "Numpad 1-9 steer/click. Pointer: (%d, %d)",
                  static_cast<int>(mousePos_.h), static_cast<int>(mousePos_.v));
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(40, 178, posBuf);

    qd_.moveTo(22, 194); qd_.lineTo(static_cast<int16_t>(width - 22), 194);

    qd_.drawCheckbox(24, 206, "CloseView 2x Magnifier Lens", closeView2x_);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(40, 234, "Shows a live 2x pixel loupe centered on cursor.");

    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 90),
                    static_cast<int16_t>(height - 10), static_cast<int16_t>(width - 14)}, "OK", true);
}

void MacDesktop::handleEasyAccessPanelClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();

    if (ly >= 58 && ly <= 80 && lx >= 20 && lx <= width - 20) {
        setStickyKeysEnabled(!stickyKeys_);
        showToast(stickyKeys_ ? "Easy Access: Sticky Keys enabled." : "Easy Access: Sticky Keys disabled.");
        return;
    }
    if (ly >= 104 && ly <= 126 && lx >= 20 && lx <= width - 20) {
        slowKeys_ = !slowKeys_;
        showToast(slowKeys_ ? "Easy Access: Slow Keys enabled." : "Easy Access: Slow Keys disabled.");
        dirty_ = true;
        return;
    }
    if (ly >= 148 && ly <= 170 && lx >= 20 && lx <= width - 20) {
        mouseKeys_ = !mouseKeys_;
        showToast(mouseKeys_ ? "Easy Access: Mouse Keys enabled." : "Easy Access: Mouse Keys disabled.");
        dirty_ = true;
        return;
    }
    if (ly >= 202 && ly <= 224 && lx >= 20 && lx <= width - 20) {
        closeView2x_ = !closeView2x_;
        showToast(closeView2x_ ? "Easy Access: CloseView 2x Lens enabled." : "Easy Access: CloseView 2x Lens disabled.");
        dirty_ = true;
        return;
    }
    if (ly >= height - 34 && ly <= height - 10 && lx >= width - 90 && lx <= width - 14) {
        closeWindow(w.id);
    }
}

void MacDesktop::renderCloseViewLens() {
    if (!qd_.colorMode()) return;
    int sw = qd_.screenWidth();
    int sh = qd_.screenHeight();
    if (sw < 180 || sh < 140) return;

    const int srcW = 80, srcH = 50;
    const int dstW = srcW * 2, dstH = srcH * 2;
    int sx0 = std::clamp(static_cast<int>(mousePos_.h) - srcW / 2, 0, sw - srcW);
    int sy0 = std::clamp(static_cast<int>(mousePos_.v) - srcH / 2, 0, sh - srcH);

    const uint8_t* fb = qd_.colorFramebuffer();
    std::vector<RGBColor> snap(static_cast<size_t>(srcW * srcH));
    for (int y = 0; y < srcH; ++y) {
        for (int x = 0; x < srcW; ++x) {
            size_t idx = static_cast<size_t>(((sy0 + y) * sw + (sx0 + x)) * 3);
            snap[static_cast<size_t>(y * srcW + x)] = {fb[idx + 0], fb[idx + 1], fb[idx + 2]};
        }
    }

    int dx0 = sw - dstW - 14;
    int dy0 = sh - dstH - 34;
    if (mousePos_.h >= dx0 - 16 && mousePos_.v >= dy0 - 16) {
        dx0 = 12;
        dy0 = 28;
    }
    qd_.penNormal();
    qd_.fillRect({static_cast<int16_t>(dy0 - 12), static_cast<int16_t>(dx0 - 2),
                  static_cast<int16_t>(dy0 + dstH + 2), static_cast<int16_t>(dx0 + dstW + 2)}, QuickDraw::PAT_WHITE);
    qd_.frameRect({static_cast<int16_t>(dy0 - 14), static_cast<int16_t>(dx0 - 2),
                   static_cast<int16_t>(dy0 + dstH + 2), static_cast<int16_t>(dx0 + dstW + 2)});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(static_cast<int16_t>(dx0 + 2), static_cast<int16_t>(dy0 - 4), "CloseView 2x");

    for (int y = 0; y < srcH; ++y) {
        for (int x = 0; x < srcW; ++x) {
            const RGBColor& c = snap[static_cast<size_t>(y * srcW + x)];
            qd_.fillRectRGB({static_cast<int16_t>(dy0 + y * 2), static_cast<int16_t>(dx0 + x * 2),
                             static_cast<int16_t>(dy0 + y * 2 + 2), static_cast<int16_t>(dx0 + x * 2 + 2)}, c);
        }
    }
    // Crosshair over magnified cursor position
    int cx = dx0 + (static_cast<int>(mousePos_.h) - sx0) * 2;
    int cy = dy0 + (static_cast<int>(mousePos_.v) - sy0) * 2;
    qd_.setForeColor({255, 48, 48});
    qd_.moveTo(static_cast<int16_t>(std::max(dx0, cx - 6)), static_cast<int16_t>(cy));
    qd_.lineTo(static_cast<int16_t>(std::min(dx0 + dstW - 1, cx + 6)), static_cast<int16_t>(cy));
    qd_.moveTo(static_cast<int16_t>(cx), static_cast<int16_t>(std::max(dy0, cy - 6)));
    qd_.lineTo(static_cast<int16_t>(cx), static_cast<int16_t>(std::min(dy0 + dstH - 1, cy + 6)));
    qd_.setForeColor({0, 0, 0});
}

namespace {
struct FontSuitcaseEntry {
    const char* name;
    const char* kind;
    int16_t bitmapId;
    bool isTT;
    TTFontFamily ttFam;
    bool isSymbol;
};

static const FontSuitcaseEntry kFontSuitcaseEntries[7] = {
    {"Chicago 12", "Bitmap - System UI", FONT_CHICAGO, false, TTFontFamily::Sans,    false},
    {"Geneva 9",   "Bitmap - Proportional", FONT_GENEVA, false, TTFontFamily::Verdana, false},
    {"Monaco 9",   "Bitmap - Monospace", FONT_MONACO,  false, TTFontFamily::Mono,    false},
    {"Times",      "TrueType - Serif",   FONT_GENEVA,  true,  TTFontFamily::Serif,   false},
    {"Helvetica",  "TrueType - Sans",    FONT_CHICAGO, true,  TTFontFamily::Sans,    false},
    {"Courier",    "TrueType - Mono",    FONT_MONACO,  true,  TTFontFamily::Mono,    false},
    {"Symbol",     "Classic Math/Greek", FONT_GENEVA,  false, TTFontFamily::Serif,   true},
};
} // namespace

void MacDesktop::openFontSuitcase() {
    openOrFocusWindow(DeskWinKind::FontSuitcase, "Fonts", defaultRectForKind(DeskWinKind::FontSuitcase));
}

void MacDesktop::setFontSuitcaseSelectedIndex(int idx) {
    fontSuitcaseSel_ = ((idx % 7) + 7) % 7;
    dirty_ = true;
}

const char* MacDesktop::fontSuitcaseNameAt(int idx) {
    return kFontSuitcaseEntries[std::clamp(idx, 0, 6)].name;
}

void MacDesktop::renderFontSuitcase(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, windowColorRGB());
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Header
    MacRect iconR = {8, 12, 32, 36};
    if (qd_.colorMode()) qd_.fillRectRGB(iconR, {255, 250, 224});
    else qd_.fillRect(iconR, QuickDraw::PAT_WHITE);
    qd_.frameRect(iconR);
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawCenteredString(iconR, "Aa");
    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(44, 21, "Fonts");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(44, 33, "7 installed Classic Mac fonts  -  Live specimen preview");

    // Left list pane
    int listW = 132;
    MacRect listR = {42, 12, static_cast<int16_t>(height - 14), static_cast<int16_t>(12 + listW)};
    qd_.fillRect(listR, QuickDraw::PAT_WHITE);
    qd_.frameRect(listR);
    for (int i = 0; i < 7; ++i) {
        int ry = 46 + i * 26;
        bool sel = (i == fontSuitcaseSel_);
        MacRect rowR = {static_cast<int16_t>(ry), 14, static_cast<int16_t>(ry + 24), static_cast<int16_t>(10 + listW)};
        if (sel) {
            if (qd_.colorMode()) qd_.fillRectRGB(rowR, highlightColorRGB());
            else qd_.fillRect(rowR, QuickDraw::PAT_BLACK);
        }
        qd_.state().txFont = kFontSuitcaseEntries[i].bitmapId;
        qd_.state().txMode = (!qd_.colorMode() && sel) ? srcBic : srcOr;
        qd_.drawStringAt(22, static_cast<int16_t>(ry + 16), kFontSuitcaseEntries[i].name);
        qd_.state().txMode = srcOr;
    }

    // Right specimen card
    MacRect pv = {42, static_cast<int16_t>(22 + listW), static_cast<int16_t>(height - 14), static_cast<int16_t>(width - 12)};
    qd_.fillRect(pv, QuickDraw::PAT_WHITE);
    qd_.frameRect(pv);

    const FontSuitcaseEntry& e = kFontSuitcaseEntries[std::clamp(fontSuitcaseSel_, 0, 6)];
    int px = pv.left + 14;
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(static_cast<int16_t>(px), 62, e.name);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(static_cast<int16_t>(px + 110), 62, e.kind);
    qd_.moveTo(static_cast<int16_t>(px), 70); qd_.lineTo(static_cast<int16_t>(pv.right - 14), 70);

    const std::string pangram = "The quick brown fox jumps over the lazy dog 0123456789";
    if (e.isSymbol) {
        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawStringAt(static_cast<int16_t>(px), 98, "Symbol / MacRoman Glyph Specimen:");
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(static_cast<int16_t>(px), 124, "\xA3 \xDB \xB4 \xA9 \xAA \xA5 \xB0 \xB1 \xB2 \xB3 \xB5 \xF0");
        qd_.drawStringAt(static_cast<int16_t>(px), 148, "+ - * / = < > ( ) [ ] { } % & @ # $");
        qd_.drawStringAt(static_cast<int16_t>(px), 174, "Verified baked in src/fonts.cpp MacRoman table.");
    } else if (e.isTT && TrueTypeFonts::instance().available()) {
        auto& tt = TrueTypeFonts::instance();
        TTFontSpec sp12{e.ttFam, 13.0f, false, false, 0.0f, 0.0f};
        TTFontSpec sp18{e.ttFam, 18.0f, false, false, 0.0f, 0.0f};
        TTFontSpec sp22b{e.ttFam, 22.0f, true, false, 0.0f, 0.0f};
        std::string head = std::string("Aa Bb Cc 0123456789  -  ") + e.name;
        tt.drawText(qd_, sp22b, head.c_str(), head.size(), static_cast<float>(px), 98.0f, {24, 28, 36});
        tt.drawText(qd_, sp18, "The quick brown fox jumps over", 30, static_cast<float>(px), 128.0f, {0, 0, 0});
        tt.drawText(qd_, sp18, "the lazy dog 0123456789", 23, static_cast<float>(px), 152.0f, {0, 0, 0});
        tt.drawText(qd_, sp12, pangram.c_str(), pangram.size(), static_cast<float>(px), 182.0f, {64, 70, 86});
    } else {
        qd_.state().txFont = e.bitmapId;
        qd_.state().txFace = STYLE_PLAIN;
        qd_.drawStringAt(static_cast<int16_t>(px), 96, "Plain: " + pangram.substr(0, 34));
        qd_.drawStringAt(static_cast<int16_t>(px), 112, "       " + pangram.substr(34));
        qd_.state().txFace = STYLE_BOLD;
        qd_.drawStringAt(static_cast<int16_t>(px), 136, "Bold:  The quick brown fox jumps 0123456789");
        qd_.state().txFace = STYLE_ITALIC;
        qd_.drawStringAt(static_cast<int16_t>(px), 158, "Ital:  The quick brown fox jumps 0123456789");
        qd_.state().txFace = STYLE_UNDERLINE;
        qd_.drawStringAt(static_cast<int16_t>(px), 180, "Undl:  The quick brown fox jumps 0123456789");
        qd_.state().txFace = STYLE_PLAIN;
    }

    qd_.moveTo(static_cast<int16_t>(px), 198); qd_.lineTo(static_cast<int16_t>(pv.right - 14), 198);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(static_cast<int16_t>(px), 216, "ABCDEFGHIJKLMNOPQRSTUVWXYZ  abcdefghijklmnopqrstuvwxyz");
    qd_.drawStringAt(static_cast<int16_t>(px), 232, "0123456789  !@#$%&*()-+=[]{}|;:',.<>?/");
    char idxBuf[48];
    std::snprintf(idxBuf, sizeof(idxBuf), "%d of 7 fonts", fontSuitcaseSel_ + 1);
    qd_.drawStringAt(static_cast<int16_t>(px), static_cast<int16_t>(pv.bottom - 10), idxBuf);
}

void MacDesktop::handleFontSuitcaseClick(const DeskWindow& w, int lx, int ly) {
    (void)w;
    if (lx >= 14 && lx <= 142 && ly >= 46 && ly <= 46 + 7 * 26) {
        int idx = (ly - 46) / 26;
        if (idx >= 0 && idx < 7) setFontSuitcaseSelectedIndex(idx);
    }
}

} // namespace mac
