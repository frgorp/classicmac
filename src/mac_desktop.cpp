#include "mac_desktop.h"
#include "archive_extractor.h"
#include "host_volume.h"
#include "m68k_asm.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <queue>


namespace mac {

namespace desk_internal {

// Clean-room 32x32 1-bit Classic Macintosh pixel-art icons (128 bytes each = 32 rows * 4 bytes)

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
const Icon32& iconHappyMac() {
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

const Icon32& iconHardDisk() {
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

const Icon32& iconFloppy() {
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

const Icon32& iconTrash() {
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

const Icon32& iconAppDiamond() {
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

const Icon32& iconPaintApp() {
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

const Icon32& icon68kChip() {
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

const Icon32& iconDocument() {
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

const Icon32& iconFolder() {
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

const Icon32& iconTrashFull() {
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
const char* const* colorArtHappyMac() {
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

const char* const* colorArtHardDisk() {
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

const char* const* colorArtFloppy() {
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

const char* const* colorArtTrash() {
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

const char* const* colorArtPaintApp() {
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

const char* const* colorArt68kChip() {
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

const char* const* colorArtAppDiamond() {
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

const char* const* colorArtDocument() {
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

const char* const* colorArtFolder() {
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

const char* const* colorArtTrashFull() {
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

const Icon32& iconTextClipping() {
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

const char* const* colorArtTextClipping() {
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

std::string toLowerCopy(const std::string& s) {
    std::string out = s;
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::string formatWithCommas(uint64_t v) {
    std::string raw = std::to_string(v);
    std::string out;
    int len = static_cast<int>(raw.size());
    for (int i = 0; i < len; ++i) {
        if (i > 0 && ((len - i) % 3) == 0) out.push_back(',');
        out.push_back(raw[static_cast<size_t>(i)]);
    }
    return out;
}

std::string formatSizeK(uint32_t bytes, bool isFolder, bool calcFolderSizes) {
    if (isFolder && !calcFolderSizes) return "--";
    uint32_t eff = (isFolder && bytes == 0) ? 4096u : bytes;
    uint32_t k = std::max<uint32_t>(1, (eff + 1023u) / 1024u);
    return formatWithCommas(k) + " K";
}

// Upgraded Color MacPaint 16-swatch palette (QuickDraw::macColor indices; 0 = white)
extern const int kPaintPalette16[16] = {1, 8, 7, 6, 5, 3, 10, 2, 9, 4, 13, 11, 12, 14, 15, 0};

// Deterministic per-item Finder "Date Modified" (days since Jan 1, 1993 -> spans 1993..1996)
int finderModDays(const std::string& name) {
    uint32_t h = 2166136261u;
    for (char c : name) {
        h ^= static_cast<uint8_t>(std::tolower(static_cast<unsigned char>(c)));
        h *= 16777619u;
    }
    return static_cast<int>(h % (4u * 365u + 280u));
}

std::string finderModDateString(const std::string& name) {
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
void desktopPatternColors(int idx, RGBColor& fg, RGBColor& bg) {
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

} // namespace desk_internal
using namespace desk_internal;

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
        restoreDesktopColors();
        if (singleAppMode_ && !switchingApp_ && onSingleAppExit) onSingleAppExit();
    };
    ppcTb_.onExitToShell = [this]() {
        tb_.stopApplication();
        showToast("Returned to Finder.");
        restoreDesktopColors();
        if (singleAppMode_ && !switchingApp_ && onSingleAppExit) onSingleAppExit();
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
    qtScrubDragging_ = false;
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
    wsEnabled_ = true;
    wsClickCount_ = 2;
    wsLastWinId_ = -1;
    wsClickStreak_ = 0;
    wsLastClickFrame_ = 0;
    qtAutoPlay_ = true;
    qtPlaying_ = false;
    qtLoopMovies_ = false;
    qtMuted_ = false;
    qtQuality_ = 2;
    qtClipIdx_ = 0;
    qtFrame_ = 0;
    qtScrubDragging_ = false;
    modemPort_ = "Modem Port";
    modemBaud_ = 28800;
    modemSpeaker_ = true;
    modemToneDial_ = true;
    modemDialStage_ = 0;
    modemDialTicks_ = 0;
    textBehavior_ = "U.S.";
    smartQuotes_ = false;
    tabWidthSpaces_ = 4;
    pcExchangeEnabled_ = true;
    pcMappings_ = {
        {".TXT",  "ttxt", "TEXT", true},
        {".HTM",  "MW75", "TEXT", true},
        {".HTML", "MW75", "TEXT", true},
        {".PNG",  "MPNT", "PICT", true},
        {".MOV",  "TVOD", "MooV", true},
        {".SIT",  "SIT!", "SITD", true},
    };
    pcSelectedIdx_ = 0;
    pcNextPresetIdx_ = 0;
    appleTalkZone_ = "ClassicNet";
    appleTalkPort_ = "Ethernet";
    ramDiskEnabled_ = false;
    startupVolume_ = "Macintosh HD";
    playBootChime_ = true;
    guestAccessEnabled_ = true;
    extraUsers_.clear();
    usersSelectedIdx_ = -2;
    nextUserNum_ = 1;
    fsDisconnectedUsers_.clear();
    fsSelectedUserIdx_ = 0;
    fsActivityBars_ = {8, 12, 18, 14, 24, 20, 16, 28, 34, 22, 18, 30, 26, 20, 14, 22};
    fsActivityTick_ = 0;
    qtAudioCDAutoPlay_ = true;
    qtCdRomAutoPlay_ = true;
    qtMusicSynth_ = "QuickTime Musical Instruments";
    useDesktopPatternPreset_ = false;
    desktopPatternPresetIdx_ = 0;
    patternBrowserIdx_ = 0;
    patternsTab_ = 0;
    wallpaperBrowserIdx_ = 0;
    wallpaper_.clear();
    wallpaperMode_ = "fill";
    wallpaperCache_.clear();
    wallpaperCacheKey_.clear();
    wallpaperCacheW_ = 0;
    wallpaperCacheH_ = 0;
    customWallpaperRGB_.clear();
    customWallpaperW_ = 0;
    customWallpaperH_ = 0;
    customWallpaperPath_.clear();
    wallpapersScanned_ = false;
    wallpaperListScroll_ = 0;
    appDisplaySaved_ = false;
    savedAppDisplayW_ = qd_.screenWidth();
    savedAppDisplayH_ = qd_.screenHeight();
    savedAppColorMode_ = qd_.colorMode();
    protectSystemFolder_ = false;
    protectAppsFolder_ = false;
    warnImproperShutdown_ = false;
    showDesktopInBackground_ = true;
    keyboardLayout_ = "U.S.";
    kbRepeatRate_ = 3;
    kbRepeatDelay_ = 2;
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
    qtScrubDragging_ = false;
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
    hdItems_.push_back(mkHD("Brick Breaker (PPC)",    3, "ppc:breakout",  fourCC("APPL"), fourCC("BRKT"), 131072, false));
    hdItems_.push_back(mkHD("Falling Blocks (PPC)",   3, "ppc:blocks",    fourCC("APPL"), fourCC("BLKS"), 131072, false));
    hdItems_.push_back(mkHD("Space Rocks (PPC)",      3, "ppc:asteroids", fourCC("APPL"), fourCC("ASTR"), 131072, false));
    hdItems_.push_back(mkHD("Reversi AI (PPC)",       3, "ppc:reversi",   fourCC("APPL"), fourCC("RVRS"), 131072, false));
    hdItems_.push_back(mkHD("Neon Snake (PPC)",       3, "ppc:snake",     fourCC("APPL"), fourCC("SNKE"), 131072, false));
    hdItems_.push_back(mkHD("MoviePlayer",            0, "movieplayer",   fourCC("APPL"), fourCC("TVOD"),  98304, false));
    discoverExternalApps();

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
    webSnapNavSeq_ = tb_.webEngine().navigationSeq();
    webThrobberPulseFrames_ = 0;
    webThrobberTickAccum_ = 0;
    webThrobberPhase_ = 0;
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
    if (bootPhase_ >= 2 && !singleAppMode_) {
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
            return hi ? MacRect{52, 120, 404, 566} : MacRect{24, 32, 336, 478};
        case DeskWinKind::JigsawPuzzle:
            return hi ? MacRect{80, 440, 376, 808} : MacRect{34, 72, 316, 440};
        case DeskWinKind::Launcher:
            return hi ? MacRect{64, 480, 626, 852} : MacRect{26, 70, 336, 442};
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
            return hi ? MacRect{64, 48, 420, 508} : MacRect{14, 28, 330, 468};
        case DeskWinKind::SpeechCP:
            return hi ? MacRect{96, 496, 386, 896} : MacRect{32, 56, 322, 456};
        case DeskWinKind::AppleMenuOpt:
            return hi ? MacRect{76, 36, 362, 436} : MacRect{32, 36, 318, 436};
        case DeskWinKind::EasyAccessCP:
            return hi ? MacRect{76, 464, 382, 864} : MacRect{26, 56, 332, 456};
        case DeskWinKind::FontSuitcase:
            return hi ? MacRect{400, 120, 668, 700} : MacRect{42, 16, 310, 496};
        case DeskWinKind::WindowShadeCP:
            return hi ? MacRect{64, 520, 324, 920} : MacRect{36, 56, 296, 456};
        case DeskWinKind::MoviePlayer:
            return hi ? MacRect{64, 84, 376, 484} : MacRect{26, 56, 338, 456};
        case DeskWinKind::ModemCP:
            return hi ? MacRect{64, 34, 380, 446} : MacRect{28, 36, 336, 448};
        case DeskWinKind::TextCP:
            return hi ? MacRect{64, 468, 344, 868} : MacRect{32, 56, 312, 456};
        case DeskWinKind::ShowClipboard:
            return hi ? MacRect{400, 140, 628, 720} : MacRect{110, 48, 326, 464};
        case DeskWinKind::PCExchangeCP:
            return hi ? MacRect{64, 34, 384, 466} : MacRect{26, 26, 336, 458};
        case DeskWinKind::AppleTalkCP:
            return hi ? MacRect{64, 488, 360, 888} : MacRect{32, 56, 328, 456};
        case DeskWinKind::StartupDiskCP:
            return hi ? MacRect{64, 34, 376, 444} : MacRect{30, 36, 336, 446};
        case DeskWinKind::UsersGroupsCP:
            return hi ? MacRect{64, 466, 380, 886} : MacRect{28, 46, 338, 466};
        case DeskWinKind::FileSharingMon:
            return hi ? MacRect{64, 34, 396, 474} : MacRect{26, 26, 336, 466};
        case DeskWinKind::QuickTimeCP:
            return hi ? MacRect{64, 496, 384, 896} : MacRect{28, 56, 338, 456};
        case DeskWinKind::KeyboardCP:
            return hi ? MacRect{72, 120, 356, 540} : MacRect{42, 60, 310, 450};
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
            return hi ? MacRect{96, 48, 386, 572} : MacRect{62, 6, 338, 506};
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
            int maxH = std::max(96, sh - 68);
            int ww = std::min(w.rect.width(), maxW);
            int wh = std::min(w.rect.height(), maxH);
            int nx = std::clamp<int>(w.rect.left, 4, std::max(4, sw - ww - 4));
            int ny = std::clamp<int>(w.rect.top, 40, std::max(40, sh - wh - 26));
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
    wallpaperCacheKey_.clear();
    if (isUsingWallpaper()) rebuildWallpaperCacheIfNeeded();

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
                  PEFLoader::isPEF(f.dataFork.data(), f.dataFork.size()) ||
                  PEFLoader::isELF32PPC(f.dataFork.data(), f.dataFork.size());

    bool tryPPC = hasPPC && (archPref_ == ArchPref::PPC || (archPref_ == ArchPref::Auto));
    bool try68k = has68k && (archPref_ == ArchPref::M68k || !tryPPC);

    if (tryPPC) {
        if (tb_.isAppRunning()) tb_.stopApplication();
        saveAppDisplayMode();
        ppcTb_.setAudio(tb_.audio());
        if (!vfsPersistDir_.empty()) {
            ppcTb_.vfs().setHostPersistDir(vfsPersistDir_);
        }
        std::string launchErr;
        if (ppcTb_.launchApplication(f.name, f.dataFork, rf, launchErr, vol)) {
            const bool isRawPPC = PEFLoader::isPEF(f.dataFork.data(), f.dataFork.size()) ||
                                  PEFLoader::isELF32PPC(f.dataFork.data(), f.dataFork.size());
            if (isRawPPC && !hasRF && (qd_.screenWidth() < 640 || qd_.screenHeight() < 500)) {
                qd_.setDisplayMode(std::max(640, qd_.screenWidth()),
                                   std::max(500, qd_.screenHeight()),
                                   mem_.indexedColorMode() ? 8 : 24);
            }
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
        saveAppDisplayMode();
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

bool MacDesktop::mountExternalFile(const std::string& path, std::string& statusMsg, bool autoLaunchApp) {
    MountedVolume vol;
    std::string err;

    // 1. Check raw PowerPC PEF ('Joy!peff') or ELF32 PowerPC binaries first
    bool loadedRawPPC = false;
    {
        std::ifstream ifs(path, std::ios::binary | std::ios::ate);
        if (ifs.is_open()) {
            std::streamsize sz = ifs.tellg();
            if (sz >= 16 && sz <= 128 * 1024 * 1024) {
                ifs.seekg(0, std::ios::beg);
                std::vector<uint8_t> raw(static_cast<size_t>(sz));
                if (ifs.read(reinterpret_cast<char*>(raw.data()), sz)) {
                    bool isPef = PEFLoader::isPEF(raw.data(), raw.size());
                    bool isElf = PEFLoader::isELF32PPC(raw.data(), raw.size());
                    if (isPef || isElf) {
                        size_t sl = path.find_last_of("/\\");
                        std::string fname = (sl == std::string::npos) ? path : path.substr(sl + 1);
                        vol.name = fname;
                        vol.sourcePath = path;
                        vol.format = isPef ? "PowerPC PEF" : "PowerPC ELF32";
                        vol.totalBytes = static_cast<uint32_t>(raw.size());
                        MacFileRecord rec;
                        rec.name = fname;
                        rec.fileType = fourCC("APPL");
                        rec.creator = fourCC("????");
                        rec.executable = true;
                        rec.dataFork = std::move(raw);
                        vol.files.push_back(std::move(rec));
                        loadedRawPPC = true;
                    }
                }
            }
        }
    }

    if (!loadedRawPPC && !DiskLoader::loadFile(path, vol, err)) {
        statusMsg = err;
        return false;
    }

    int idx = static_cast<int>(mountedVolumes_.size());
    mountedVolumes_.push_back(std::move(vol));
    const auto& mv = mountedVolumes_.back();

    // Add floppy/disk icon to desktop
    desktopIcons_.push_back({mv.name, qd_.screenWidth() - 56, 98 + idx * 62, 2, idx, -1, false});

    // Smart primary-APPL auto-launch across ALL formats (archives, MacBinary, rsrc, HFS/MFS/DC42, PEF/ELF32)
    if (autoLaunchApp) {
        const MacFileRecord* bestApp = nullptr;
        int64_t bestScore = -1000000;
        uint64_t bestSize = 0;

        for (const auto& f : mv.files) {
            if (f.isFolder) continue;
            bool isRawPPC = PEFLoader::isPEF(f.dataFork.data(), f.dataFork.size()) ||
                            PEFLoader::isELF32PPC(f.dataFork.data(), f.dataFork.size());
            bool has68k = false;
            bool hasPPC = isRawPPC;
            if (!f.resourceFork.empty()) {
                ResourceFork rf;
                if (rf.parse(f.resourceFork)) {
                    has68k = (rf.find(fourCC("CODE"), 0) != nullptr);
                    CfrgMember cfrg{};
                    if (!hasPPC) hasPPC = PEFLoader::findPowerPCApp(rf, cfrg);
                }
            }
            if (!has68k && !hasPPC) continue;

            int64_t score = 0;
            if (f.fileType == fourCC("APPL")) score += 1000;
            if (f.executable) score += 250;
            if (hasPPC && has68k) score += 500;
            if (archPref_ == ArchPref::PPC && hasPPC) score += 400;
            else if (archPref_ == ArchPref::M68k && has68k) score += 400;
            else if (archPref_ == ArchPref::Auto && hasPPC) score += 200;

            std::string low = toLowerCopy(f.name);
            auto leafOf = [](const std::string& p) -> std::string {
                size_t sl = p.find_last_of("/:");
                return (sl == std::string::npos) ? p : p.substr(sl + 1);
            };
            auto normAlnum = [](const std::string& s) -> std::string {
                std::string out;
                out.reserve(s.size());
                for (unsigned char ch : s) {
                    if (std::isalnum(ch)) out.push_back(static_cast<char>(std::tolower(ch)));
                }
                return out;
            };
            auto stripKnownExt = [](const std::string& s) -> std::string {
                static const char* const kExts[] = {
                    ".sit.zip", ".hqx.zip", ".img.zip", ".dsk.zip", ".bin.zip", ".toast.zip",
                    ".sit.bin", ".img.bin", ".dsk.img", ".sit.hqx", ".smi.bin", ".smi.hqx",
                    ".zip", ".sit", ".hqx", ".sea", ".bin", ".img", ".dsk",
                    ".toast", ".iso", ".smi", ".hfv", ".dc42", ".moof", ".image", ".pef", ".elf", ".rsrc"
                };
                std::string ls = toLowerCopy(s);
                for (const char* ext : kExts) {
                    size_t el = std::strlen(ext);
                    if (ls.size() > el && ls.compare(ls.size() - el, el, ext) == 0) {
                        return s.substr(0, s.size() - el);
                    }
                }
                return s;
            };
            std::string leafLow = toLowerCopy(leafOf(f.name));
            if (low.find("system folder/") != std::string::npos ||
                low.find("system folder:") != std::string::npos) {
                score -= 900;
            }
            if (low.find("printmonitor") != std::string::npos ||
                low.find("/finder") != std::string::npos || low == "finder") {
                score -= 600;
            }
            if (low.find("read me") != std::string::npos || low.find("readme") != std::string::npos ||
                low.find("helper") != std::string::npos || low.find("installer") != std::string::npos ||
                low.find("uninstaller") != std::string::npos || low.find("updater") != std::string::npos ||
                low.find("setup") != std::string::npos || low.find("registration") != std::string::npos ||
                low.find("register") != std::string::npos || low.find("editor") != std::string::npos ||
                low.find("manual") != std::string::npos || low.find("help") != std::string::npos ||
                low.find("patch") != std::string::npos || low.find("simpletext") != std::string::npos ||
                low.find("teach") != std::string::npos) {
                score -= 600;
            }
            std::string volKey = normAlnum(stripKnownExt(mv.name));
            std::string appKey = normAlnum(leafLow);
            if (!volKey.empty() && !appKey.empty()) {
                if (appKey == volKey) {
                    score += 800;
                } else if (appKey.size() >= 4 && volKey.size() >= 4 &&
                           (appKey.find(volKey) != std::string::npos ||
                            volKey.find(appKey) != std::string::npos)) {
                    score += 500;
                }
            }
            uint64_t totalSz = static_cast<uint64_t>(f.dataFork.size()) + static_cast<uint64_t>(f.resourceFork.size());
            if (!bestApp || score > bestScore || (score == bestScore && totalSz > bestSize)) {
                bestApp = &f;
                bestScore = score;
                bestSize = totalSz;
            }
        }

        if (bestApp) {
            // Cleanly stop any currently running 68k or PPC app without triggering single-app process exit
            if (ppcTb_.isAppRunning() || tb_.isAppRunning()) {
                switchingApp_ = true;
                if (ppcTb_.isAppRunning()) ppcTb_.stopApplication();
                if (tb_.isAppRunning()) tb_.stopApplication();
                restoreDesktopColors();
                switchingApp_ = false;
            }
            std::string launchMsg;
            bootPhase_ = 2;
            if (launchMacAppRecord(*bestApp, &mv, launchMsg)) {
                statusMsg = launchMsg;
                showToast(statusMsg);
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
        ++hostPersistSeq_;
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
            ++hostPersistSeq_;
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
        id == "maze3d-ppc" || id == "maze-ppc" || id == "maze3d" ||
        id == "breakout-ppc" || id == "breakout" ||
        id == "blocks-ppc" || id == "blocks" ||
        id == "asteroids-ppc" || id == "asteroids" ||
        id == "reversi-ppc" || id == "reversi" ||
        id == "snake-ppc" || id == "snake") {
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
    saveAppDisplayMode();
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
    if (id == "breakout-ppc" || id == "breakout") {
        lastPPCRequest_ = "breakout-ppc";
        bootPhase_ = 2;
        if (tb_.isAppRunning()) tb_.stopApplication();
        ppcTb_.setAudio(tb_.audio());
        ppcTb_.setWebEngine(&tb_.webEngine());
        if (!vfsPersistDir_.empty()) {
            ppcTb_.vfs().setHostPersistDir(vfsPersistDir_);
        }
        std::string err;
        bool ok = ppcTb_.launchDemo("breakout-ppc", err);
        if (ok) {
            recordRecentApp({"Brick Breaker (PPC)", "builtin_ppc", "breakout-ppc", -1, -1, -1});
            showToast("Launched PowerPC native 32-bit Brick Breaker (PPC).");
        } else {
            showToast(err.empty() ? "Failed to launch Brick Breaker (PPC)." : ("Brick Breaker (PPC): " + err));
        }
        return ok;
    }
    if (id == "blocks-ppc" || id == "blocks") {
        lastPPCRequest_ = "blocks-ppc";
        bootPhase_ = 2;
        if (tb_.isAppRunning()) tb_.stopApplication();
        ppcTb_.setAudio(tb_.audio());
        ppcTb_.setWebEngine(&tb_.webEngine());
        if (!vfsPersistDir_.empty()) {
            ppcTb_.vfs().setHostPersistDir(vfsPersistDir_);
        }
        std::string err;
        bool ok = ppcTb_.launchDemo("blocks-ppc", err);
        if (ok) {
            recordRecentApp({"Falling Blocks (PPC)", "builtin_ppc", "blocks-ppc", -1, -1, -1});
            showToast("Launched PowerPC native 32-bit Falling Blocks (PPC).");
        } else {
            showToast(err.empty() ? "Failed to launch Falling Blocks (PPC)." : ("Falling Blocks (PPC): " + err));
        }
        return ok;
    }
    if (id == "asteroids-ppc" || id == "asteroids") {
        lastPPCRequest_ = "asteroids-ppc";
        bootPhase_ = 2;
        if (tb_.isAppRunning()) tb_.stopApplication();
        ppcTb_.setAudio(tb_.audio());
        ppcTb_.setWebEngine(&tb_.webEngine());
        if (!vfsPersistDir_.empty()) {
            ppcTb_.vfs().setHostPersistDir(vfsPersistDir_);
        }
        std::string err;
        bool ok = ppcTb_.launchDemo("asteroids-ppc", err);
        if (ok) {
            recordRecentApp({"Space Rocks (PPC)", "builtin_ppc", "asteroids-ppc", -1, -1, -1});
            showToast("Launched PowerPC native 32-bit Space Rocks (PPC).");
        } else {
            showToast(err.empty() ? "Failed to launch Space Rocks (PPC)." : ("Space Rocks (PPC): " + err));
        }
        return ok;
    }
    if (id == "reversi-ppc" || id == "reversi") {
        lastPPCRequest_ = "reversi-ppc";
        bootPhase_ = 2;
        if (tb_.isAppRunning()) tb_.stopApplication();
        ppcTb_.setAudio(tb_.audio());
        ppcTb_.setWebEngine(&tb_.webEngine());
        if (!vfsPersistDir_.empty()) {
            ppcTb_.vfs().setHostPersistDir(vfsPersistDir_);
        }
        std::string err;
        bool ok = ppcTb_.launchDemo("reversi-ppc", err);
        if (ok) {
            recordRecentApp({"Reversi AI (PPC)", "builtin_ppc", "reversi-ppc", -1, -1, -1});
            showToast("Launched PowerPC native 32-bit Reversi AI (PPC).");
        } else {
            showToast(err.empty() ? "Failed to launch Reversi AI (PPC)." : ("Reversi AI (PPC): " + err));
        }
        return ok;
    }
    if (id == "snake-ppc" || id == "snake") {
        lastPPCRequest_ = "snake-ppc";
        bootPhase_ = 2;
        if (tb_.isAppRunning()) tb_.stopApplication();
        ppcTb_.setAudio(tb_.audio());
        ppcTb_.setWebEngine(&tb_.webEngine());
        if (!vfsPersistDir_.empty()) {
            ppcTb_.vfs().setHostPersistDir(vfsPersistDir_);
        }
        std::string err;
        bool ok = ppcTb_.launchDemo("snake-ppc", err);
        if (ok) {
            recordRecentApp({"Neon Snake (PPC)", "builtin_ppc", "snake-ppc", -1, -1, -1});
            showToast("Launched PowerPC native 32-bit Neon Snake (PPC).");
        } else {
            showToast(err.empty() ? "Failed to launch Neon Snake (PPC)." : ("Neon Snake (PPC): " + err));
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
        saveAppDisplayMode();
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
#ifdef CLASSICMAC_WITH_PPC_DEMOS
        built = buildMacWebPPCApp(dataFork, rf);
#endif
    } else if (id == "mandelbrot-ppc" || id == "mandelbrot") {
        appName = "Mandelbrot (PPC)";
        canonicalId = "mandelbrot-ppc";
#ifdef CLASSICMAC_WITH_PPC_DEMOS
        built = buildMandelbrotPPCApp(dataFork, rf);
#endif
    } else if (id == "quickdraw-ppc" || id == "qd-ppc" || id == "quickdraw") {
        appName = "QuickDraw (PPC)";
        canonicalId = "quickdraw-ppc";
#ifdef CLASSICMAC_WITH_PPC_DEMOS
        built = buildQuickDrawPPCApp(dataFork, rf);
#endif
    } else if (id == "bounce-ppc" || id == "bounce") {
        appName = "Bounce (PPC)";
        canonicalId = "bounce-ppc";
#ifdef CLASSICMAC_WITH_PPC_DEMOS
        built = buildBouncePPCApp(dataFork, rf);
#endif
    } else {
        return false;
    }
#ifndef CLASSICMAC_WITH_PPC_DEMOS
    if (!built) {
        showToast(appName + ": built-in PPC demos disabled (-DCLASSICMAC_WITH_PPC_DEMOS=OFF).");
        return false;
    }
#endif

    bootPhase_ = 2;
    if (tb_.isAppRunning()) tb_.stopApplication();
    saveAppDisplayMode();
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

void MacDesktop::saveAppDisplayMode() {
    if (!appDisplaySaved_) {
        appDisplaySaved_ = true;
        savedAppDisplayW_ = qd_.screenWidth();
        savedAppDisplayH_ = qd_.screenHeight();
        savedAppColorMode_ = qd_.colorMode();
    }
}

void MacDesktop::restoreDesktopColors() {
    int sw = qd_.screenWidth();
    int sh = qd_.screenHeight();
    bool wantColor = qd_.colorMode();
    if (appDisplaySaved_) {
        sw = savedAppDisplayW_;
        sh = savedAppDisplayH_;
        wantColor = savedAppColorMode_;
        appDisplaySaved_ = false;
    }
    int depth = wantColor ? 24 : 1;
    qd_.setDisplayMode(sw, sh, depth);
    qd_.setColorMode(wantColor);
    qd_.setOrigin(0, 0);
    qd_.resetClip();
    qd_.setForeColor({0, 0, 0});
    qd_.setBackColor({255, 255, 255});
    qd_.penNormal();
    repositionDesktopIconsForScreen();
    render();
    if (onAppExited) onAppExited();
}

void MacDesktop::setSingleAppMode(bool enabled) {
    singleAppMode_ = enabled;
    if (enabled && bootPhase_ < 2) bootPhase_ = 2;
}

std::string MacDesktop::activeAppName() const {
    if (ppcTb_.isAppRunning()) return ppcTb_.currentAppName();
    if (tb_.isAppRunning()) return tb_.currentAppName();
    return "";
}

void MacDesktop::flushAllSaves() {
    tb_.vfs().flushDirtyNodes(&mem_);
    ppcTb_.vfs().flushDirtyNodes(&mem_);
}

void MacDesktop::forceQuitApp() {
    flushAllSaves();
    if (ppcTb_.isAppRunning()) {
        ppcTb_.stopApplication();
        showToast("Force quit PowerPC application.");
        restoreDesktopColors();
        if (singleAppMode_ && !switchingApp_ && onSingleAppExit) onSingleAppExit();
        return;
    }
    if (tb_.isAppRunning()) {
        tb_.stopApplication();
        showToast("Force quit 68k application.");
        restoreDesktopColors();
        if (singleAppMode_ && !switchingApp_ && onSingleAppExit) onSingleAppExit();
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
                if (ly >= 46 && ly <= 65 && lx >= 66 && lx <= w->rect.width() - 52) return CURSOR_IBEAM;
                if (webFindOpen_ && ly >= 91 && ly <= 109 && lx >= 36 && lx <= w->rect.width() - 150) return CURSOR_IBEAM;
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

MacPoint MacDesktop::centeredWindowPos(int w, int h, int cascadeIdx) const {
    const int sw = qd_.screenWidth();
    const int sh = qd_.screenHeight();
    const int menuBarH = 20;
    const int titleBarH = 20;
    const int stripH = 26;
    const int usableTop = menuBarH + titleBarH;
    const int usableBottom = std::max(usableTop + 40, sh - stripH);
    const int usableH = usableBottom - usableTop;
    const int usableW = std::max(80, sw - 16);

    int cx = (sw - w) / 2;
    int cy = usableTop + (usableH - h) / 2;
    if (cascadeIdx > 0) {
        int off = (cascadeIdx % 6) * 20;
        cx += off;
        cy += off;
    }
    int maxX = std::max(4, sw - w - 4);
    int maxY = std::max(usableTop, usableBottom - h - 4);
    if (w > usableW) cx = 4;
    else cx = std::clamp(cx, 4, maxX);
    if (h > usableH) cy = usableTop;
    else cy = std::clamp(cy, usableTop, maxY);
    return {static_cast<int16_t>(cy), static_cast<int16_t>(cx)};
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
    bool isModal = (kind == DeskWinKind::EmptyTrashConfirm || kind == DeskWinKind::StickyCloseConfirm ||
                    kind == DeskWinKind::RestartConfirm || kind == DeskWinKind::ShutDownConfirm ||
                    kind == DeskWinKind::EraseDiskConfirm || kind == DeskWinKind::ScriptDialog ||
                    kind == DeskWinKind::PageSetupDialog || kind == DeskWinKind::PrintDialog);
    int sw = qd_.screenWidth();
    int sh = qd_.screenHeight();
    int rw = rect.width();
    int rh = rect.height();
    if (!isModal && (sw > static_cast<int>(SCREEN_WIDTH) || sh > static_cast<int>(SCREEN_HEIGHT)) &&
        rw > 0 && rh > 0 && rw < sw - 24 && rh < sh - 50) {
        MacPoint pos = centeredWindowPos(rw, rh, static_cast<int>(windows_.size()));
        rect = {pos.v, pos.h, static_cast<int16_t>(pos.v + rh), static_cast<int16_t>(pos.h + rw)};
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
#if defined(__EMSCRIPTEN__)
        // Keep single-threaded WebAssembly frame slices comfortably within 60 Hz budgets
        ppcTb_.tickFrame(1000000u);
#else
        ppcTb_.tickFrame(2000000u);
#endif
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
        uint32_t curNavSeq = web.navigationSeq();
        if (curNavSeq != webSnapNavSeq_) {
            webSnapNavSeq_ = curNavSeq;
            if (hasVisibleWeb) {
                webThrobberPulseFrames_ = 42; // ~0.7s classic Netscape meteor burst even on instant/cached/WASM loads
                webThrobberTickAccum_ = 0;
                stateChanged = true;
            }
        }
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
        bool webTransferring = web.isTransferring();
        if (hasVisibleWeb && (webTransferring || webThrobberPulseFrames_ > 0)) {
            if (webTransferring) {
                if (webThrobberPulseFrames_ < 12) webThrobberPulseFrames_ = 12;
            } else if (webThrobberPulseFrames_ > 0) {
                --webThrobberPulseFrames_;
            }
            if (++webThrobberTickAccum_ >= 3) { // ~20 FPS smooth Netscape meteor-shower cadence at 60 Hz
                webThrobberTickAccum_ = 0;
                webThrobberPhase_ = (webThrobberPhase_ + 1) & 15;
                dirty_ = true;
            }
            if (!webTransferring && webThrobberPulseFrames_ == 0) {
                webThrobberPhase_ = 0;
                webThrobberTickAccum_ = 0;
                dirty_ = true;
            }
        } else if (!hasVisibleWeb && webThrobberPulseFrames_ > 0) {
            webThrobberPulseFrames_ = 0;
            webThrobberPhase_ = 0;
            webThrobberTickAccum_ = 0;
        }
        if (web.isHoldingScrollbar() && web.tickScrollbarHold(16)) {
            dirty_ = true;
        }
    }

    if (slowKeysCooldown_ > 0) slowKeysCooldown_--;

    if (++fsActivityTick_ >= 6) {
        fsActivityTick_ = 0;
        if (fsActivityBars_.size() == 16) {
            fsActivityBars_.erase(fsActivityBars_.begin());
            bool active = fileSharingActive_ && !connectedFileSharingUsers().empty();
            int nextBar = active ? (14 + static_cast<int>((frameCount_ * 7 + connectedFileSharingUsers().size() * 13) % 34)) : 2;
            fsActivityBars_.push_back(nextBar);
        }
    }

    if (modemDialStage_ > 0 && modemDialStage_ < 4) {
        modemDialTicks_++;
        if (modemDialTicks_ >= 8) {
            modemDialTicks_ = 0;
            modemDialStage_++;
            if (modemSpeaker_) {
                if (auto* aud = tb_.audio()) {
                    if (modemDialStage_ == 3) aud->playTone(modemToneDial_ ? 770.0f : 440.0f, 0.08f, 0.14f);
                    else if (modemDialStage_ == 4) aud->playTone(1200.0f, 0.12f, 0.14f);
                }
            }
            dirty_ = true;
        }
    }

    if (qtPlaying_ && !sleeping_ && !screenSaverActive_) {
        bool hasMovie = false;
        for (const auto& w : windows_) {
            if (w.kind == DeskWinKind::MoviePlayer && w.visible && !w.shaded) { hasMovie = true; break; }
        }
        if (hasMovie) {
            if (qtFrame_ + 1 < movieTotalFrames()) {
                qtFrame_++;
            } else if (qtLoopMovies_) {
                qtFrame_ = 0;
            } else {
                qtPlaying_ = false;
            }
            dirty_ = true;
        }
    }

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
    mem_.markDisplayDirty();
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

namespace desk_internal {
extern const RGBColor kLabelSwatchPalette[8] = {
    {255, 100,   2}, // 0: Orange
    {221,   9,   7}, // 1: Red
    {242,   8, 132}, // 2: Magenta
    {  2, 171, 234}, // 3: Cyan
    {  0,   0, 212}, // 4: Blue
    { 31, 183,  20}, // 5: Green
    {112,  62,  16}, // 6: Brown
    {132,  42, 198}, // 7: Purple
};
std::array<std::string, 7> gLiveLabelNames = {
    "Essential", "Hot", "In Progress", "Cool", "Personal", "Project 1", "Project 2"
};
std::array<uint8_t, 7> gLiveLabelColors = {0, 1, 2, 3, 4, 5, 6};
} // namespace desk_internal

RGBColor MacDesktop::labelColor(uint8_t labelIdx) {
    if (labelIdx == 0 || labelIdx > 7) return {0, 0, 0};
    return kLabelSwatchPalette[gLiveLabelColors[static_cast<size_t>(labelIdx - 1)] & 7u];
}

const char* MacDesktop::labelName(uint8_t labelIdx) {
    if (labelIdx == 0 || labelIdx > 7) return "None";
    return gLiveLabelNames[static_cast<size_t>(labelIdx - 1)].c_str();
}

namespace desk_internal {
void drawTintedColorIcon32(QuickDraw& qd, const char* const* art, const Icon32& mono,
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
} // namespace desk_internal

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
        {apple,     8,  26, {"About This Macintosh...", "-", "MacWeb 7.5 Browser", "Calculator", "Note Pad", "Puzzle", "Stickies", "SimpleText", "-", "Control Panels", "Find File...", "Key Caps", "Alarm Clock", "Scrapbook", "-", "Recent Applications", "Recent Documents", "Chooser", "Extensions Manager", "-", immersiveMode_ ? "Exit Immersive Mode" : "Enter Immersive Mode", "-", "AppleCD Audio Player", "Graphing Calculator", "Jigsaw Puzzle", "Launcher", "SimpleSound", "Disk First Aid", "Map", "Script Editor", "Apple System Profiler", "MoviePlayer"}, false},
        {"File",    36, 36, {"New SimpleText Doc", "New Folder", "New Sticky Note", "Open Selected", "Close Window", "-", "Get Info", "Duplicate", "Make Alias", "Find...", "-", "Launch Bounce (68k)", "Launch QuickDraw (68k)", "Launch MacWeb (PPC)", "Launch Mandelbrot (PPC)", "-", "Page Setup...", "Print...", "Put Away"}, false},
        {"Edit",    74, 36, {"Undo", "-", "Cut", "Copy", "Paste", "Clear", "-", "Select All", "-", "Create Text Clipping", "Show Clipboard"}, false},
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
    bool draggingDesktopMovable = (dragIconIdx_ >= 0 && dragIconIdx_ < static_cast<int>(desktopIcons_.size()) &&
                                   (desktopIcons_[dragIconIdx_].iconKind == 2 ||
                                    desktopIcons_[dragIconIdx_].iconKind == 3 ||
                                    desktopIcons_[dragIconIdx_].iconKind == 4));
    bool draggingAnyItem = dragFinderActive_ || folderDragActive_ || draggingDesktopMovable;
    bool trashHover = draggingAnyItem && isPointOverTrash(mousePos_.h, mousePos_.v);
    bool hdHover = (folderDragActive_ ||
                    (dragFinderActive_ && dragFinderWinId_ >= 0 && [&]() {
                        const auto* sw = findWindowById(dragFinderWinId_);
                        return sw && sw->kind == DeskWinKind::FinderVolume;
                    }()) ||
                    (dragIconIdx_ >= 0 && dragIconIdx_ < static_cast<int>(desktopIcons_.size()) &&
                     (desktopIcons_[dragIconIdx_].iconKind == 3 ||
                      desktopIcons_[dragIconIdx_].iconKind == 4))) &&
                   isPointOverHDIcon(mousePos_.h, mousePos_.v);
    for (size_t i = 0; i < desktopIcons_.size(); ++i) {
        const auto& ic = desktopIcons_[i];
        bool isHD = (ic.iconKind == 0);
        bool isTrash = (ic.iconKind == 1);
        bool isClip = (ic.iconKind == 3);
        bool isFinderDesk = (ic.iconKind == 4);
        bool fullTrash = isTrash && !trashItems_.empty();
        bool folderDropHover = isFinderDesk && ic.finderItem.folderId > 0 &&
                               draggingAnyItem && dragIconIdx_ != static_cast<int>(i) &&
                               mousePos_.h >= ic.x - 10 && mousePos_.h <= ic.x + 42 &&
                               mousePos_.v >= ic.y && mousePos_.v <= ic.y + 46;
        bool hi = ic.selected || (isTrash && trashHover) || (isHD && hdHover) || folderDropHover;
        uint8_t lbl = itemLabel(metaKeyForDesktopIcon(static_cast<int>(i)));

        const char* const* art = nullptr;
        const Icon32* bmpPtr = nullptr;
        if (isFinderDesk) {
            int itype = ic.finderItem.isFolder ? 5 : ic.finderItem.iconType;
            art = (itype == 5) ? colorArtFolder()
                : (itype == 1) ? colorArtPaintApp()
                : (itype == 2) ? colorArtDocument()
                : (itype == 3) ? colorArt68kChip()
                               : colorArtAppDiamond();
            bmpPtr = (itype == 5) ? &iconFolder()
                   : (itype == 1) ? &iconPaintApp()
                   : (itype == 2) ? &iconDocument()
                   : (itype == 3) ? &icon68kChip()
                                  : &iconAppDiamond();
        } else {
            art = isHD ? colorArtHardDisk()
                : (isTrash ? (fullTrash ? colorArtTrashFull() : colorArtTrash())
                           : (isClip ? colorArtTextClipping() : colorArtFloppy()));
            bmpPtr = isHD ? &iconHardDisk()
                   : (isTrash ? (fullTrash ? &iconTrashFull() : &iconTrash())
                              : (isClip ? &iconTextClipping() : &iconFloppy()));
        }
        drawTintedColorIcon32(qd_, art, *bmpPtr, ic.x, ic.y, hi, lbl);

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
        case DeskWinKind::WindowShadeCP:
            renderWindowShadePanel(w);
            break;
        case DeskWinKind::MoviePlayer:
            renderMoviePlayer(w);
            break;
        case DeskWinKind::ModemCP:
            renderModemPanel(w);
            break;
        case DeskWinKind::TextCP:
            renderTextPanel(w);
            break;
        case DeskWinKind::ShowClipboard:
            renderShowClipboard(w);
            break;
        case DeskWinKind::PCExchangeCP:
            renderPCExchangePanel(w);
            break;
        case DeskWinKind::AppleTalkCP:
            renderAppleTalkPanel(w);
            break;
        case DeskWinKind::StartupDiskCP:
            renderStartupDiskPanel(w);
            break;
        case DeskWinKind::UsersGroupsCP:
            renderUsersGroupsPanel(w);
            break;
        case DeskWinKind::FileSharingMon:
            renderFileSharingMonitor(w);
            break;
        case DeskWinKind::QuickTimeCP:
            renderQuickTimeSettings(w);
            break;
        case DeskWinKind::KeyboardCP:
            renderKeyboardPanel(w);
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

void MacDesktop::renderWebBrowser(const DeskWindow& w, bool active) {
    int vw = w.rect.width() - 16;
    int vh = w.rect.height() - 16;
    auto& web = tb_.webEngine();

    auto drawBevel3D = [&](MacRect r, RGBColor fill, bool sunken, bool outerBlack) {
        if (qd_.colorMode()) {
            qd_.fillRectRGB(r, fill);
            RGBColor hi = sunken ? RGBColor{112, 112, 112} : RGBColor{255, 255, 255};
            RGBColor lo = sunken ? RGBColor{255, 255, 255} : RGBColor{112, 112, 112};
            int16_t off = outerBlack ? 1 : 0;
            qd_.setForeColor(hi);
            qd_.moveTo(static_cast<int16_t>(r.left + off), static_cast<int16_t>(r.top + off));
            qd_.lineTo(static_cast<int16_t>(r.right - 1 - off), static_cast<int16_t>(r.top + off));
            qd_.moveTo(static_cast<int16_t>(r.left + off), static_cast<int16_t>(r.top + off));
            qd_.lineTo(static_cast<int16_t>(r.left + off), static_cast<int16_t>(r.bottom - 1 - off));
            qd_.setForeColor(lo);
            qd_.moveTo(static_cast<int16_t>(r.left + off), static_cast<int16_t>(r.bottom - 1 - off));
            qd_.lineTo(static_cast<int16_t>(r.right - 1 - off), static_cast<int16_t>(r.bottom - 1 - off));
            qd_.moveTo(static_cast<int16_t>(r.right - 1 - off), static_cast<int16_t>(r.top + off));
            qd_.lineTo(static_cast<int16_t>(r.right - 1 - off), static_cast<int16_t>(r.bottom - 1 - off));
            qd_.setForeColor({0, 0, 0});
        } else {
            qd_.fillRect(r, QuickDraw::PAT_WHITE);
        }
        if (outerBlack) qd_.frameRect(r);
    };

    // Clean-room 16x16 palette-indexed pixel-art icons for 1996 Navigator 3.0 toolbar
    static constexpr const char* kNavBack16[16] = {
        "................",
        "................",
        ".......kk.......",
        "......kbk.......",
        ".....kcck.......",
        "....kccbk.......",
        "...kccbkkkkkkkk.",
        "..kccbbccccbbbk.",
        "..kbbbbbbbbbbbk.",
        "...kbnbbbbbbbbk.",
        "....kbnbkkkkkkk.",
        ".....kbk........",
        "......kk........",
        "................",
        "................",
        "................"
    };
    static constexpr const char* kNavFwd16[16] = {
        "................",
        "................",
        ".......kk.......",
        ".......kbk......",
        ".......kcck.....",
        ".......kccbk....",
        ".kkkkkkkkccbk...",
        ".kccccbbccbbk...",
        ".kbbbbbbbbbbk...",
        ".kbbbbbbbbnbk...",
        ".kkkkkkkbnbbk...",
        "........kbk.....",
        ".......kk.......",
        "................",
        "................",
        "................"
    };
    static constexpr const char* kNavHome16[16] = {
        "................",
        ".......kk.......",
        "......krrk......",
        ".....krorrk.....",
        "....krororrk....",
        "...krorororrk...",
        "..krrokkkkorrk..",
        ".krrrkwwwwkrrrk.",
        "..kkkwbccwkskk..",
        "...kwkwwwwkwk...",
        "...kwkwoowkwk...",
        "...kwkwoowkwk...",
        ".ggkkkkkkkkkkgg.",
        "gggggggggggggggg",
        "................",
        "................"
    };
    static constexpr const char* kNavReload16[16] = {
        "................",
        ".....kkkkkk.....",
        "...kkgttttgkk...",
        "..kgttwwwwttgk..",
        ".kgttkk..kk.kg..",
        ".kgtk......kkk..",
        ".kgk.......ktk..",
        ".kgtk..g........",
        "..kgg.kgk...kk..",
        "..kkkkkgtkkgtk..",
        "...kttwwwwttgk..",
        "....kggttggkk...",
        ".....kkkkkk.....",
        "................",
        "................",
        "................"
    };
    static constexpr const char* kNavImages16[16] = {
        "................",
        ".kkkkkkkkkkkkkk.",
        ".kccbbbbbccyyyk.",
        ".kccbbbbcccyyyk.",
        ".kcccccbbbbcyck.",
        ".kbbbccbbbbbbbk.",
        ".kbbppbbbbggbbk.",
        ".kbppppbbgggggk.",
        ".kpppppgggggggk.",
        ".kggggggggggggk.",
        ".kggttttggggggk.",
        ".kssssssssssssk.",
        ".kkkkkkkkkkkkkk.",
        "................",
        "................",
        "................"
    };
    static constexpr const char* kNavBkmks16[16] = {
        "................",
        "..kkkkkkkkkkk...",
        ".krrkwwwwwwwwk..",
        ".krrkwssswsswk..",
        ".krrkwwwwwwwwk..",
        ".krrkwssswrswk..",
        ".krrkwwwwwrrwk..",
        ".krrkwssswrrwk..",
        ".krrkwwwwwrrwk..",
        ".krrkwwwwwrrwk..",
        ".krrkwssssrswk..",
        ".krrkwwwwwrkwk..",
        "..kkkkkkkkkkk...",
        "................",
        "................",
        "................"
    };
    static constexpr const char* kNavFind16[16] = {
        "................",
        "....kkkkkk......",
        "..kksssssskk....",
        ".ksswwccccssk...",
        ".kswcwbbbbcsbk..",
        ".ksccbbbbbbssk..",
        ".kscbbbbbbbssk..",
        ".kssbbbbbbsssk..",
        "..kkssssssskk...",
        "....kkkkkkkok...",
        "..........koork.",
        "...........koork",
        "............kook",
        ".............kk.",
        "................",
        "................"
    };
    static constexpr const char* kNavStop16[16] = {
        "................",
        ".....kkkkkk.....",
        "....kwwwwwwk....",
        "...kwrrrrrrwk...",
        "..kwrrororrrwk..",
        ".kwrrorrrrrrrwk.",
        ".kwrrrrrrwwrrwk.",
        ".kwrrrrrrrrrrwk.",
        ".kwrrrrrrrrrrwk.",
        ".kwrrddddddrrwk.",
        "..kwddddddddwk..",
        "...kwddddddwk...",
        "....kwwwwwwk....",
        ".....kkkkkk.....",
        "................",
        "................"
    };

    auto navColor = [](char ch) -> RGBColor {
        switch (ch) {
            case 'k': return {28, 32, 42};
            case 'w': return {252, 252, 255};
            case 's': return {192, 198, 210};
            case 'r': return {214, 52, 48};
            case 'd': return {148, 24, 24};
            case 'o': return {232, 138, 44};
            case 'y': return {248, 212, 64};
            case 'g': return {46, 154, 68};
            case 't': return {44, 178, 172};
            case 'c': return {124, 210, 248};
            case 'b': return {42, 108, 214};
            case 'n': return {22, 54, 128};
            case 'p': return {128, 76, 168};
            default:  return {204, 204, 204};
        }
    };
    auto drawNavIcon16 = [&](const char* const rows[16], int ix, int iy) {
        if (qd_.colorMode()) {
            for (int r = 0; r < 16; ++r) {
                for (int c = 0; c < 16; ++c) {
                    char ch = rows[r][c];
                    if (ch == '.') continue;
                    RGBColor col = navColor(ch);
                    qd_.fillRectRGB({static_cast<int16_t>(iy + r), static_cast<int16_t>(ix + c),
                                     static_cast<int16_t>(iy + r + 1), static_cast<int16_t>(ix + c + 1)}, col);
                }
            }
        } else {
            for (int r = 0; r < 16; ++r) {
                for (int c = 0; c < 16; ++c) {
                    char ch = rows[r][c];
                    if (ch == '.' || ch == 'w') continue;
                    qd_.fillRect({static_cast<int16_t>(iy + r), static_cast<int16_t>(ix + c),
                                  static_cast<int16_t>(iy + r + 1), static_cast<int16_t>(ix + c + 1)},
                                 QuickDraw::PAT_BLACK);
                }
            }
        }
    };

    qd_.penNormal();
    // Classic 1996 Navigator 3.0 platinum chrome (#CCCCCC), 89px tall (Rows 1+2+3)
    const int chromeH = 89;
    if (qd_.colorMode()) {
        qd_.fillRectRGB({0, 0, static_cast<int16_t>(chromeH), static_cast<int16_t>(vw)}, {204, 204, 204});
        // Row 1 top highlight & bottom groove at y=43
        qd_.setForeColor({255, 255, 255});
        qd_.moveTo(0, 0); qd_.lineTo(static_cast<int16_t>(vw - 1), 0);
        qd_.moveTo(0, 0); qd_.lineTo(0, 42);
        qd_.setForeColor({128, 128, 128});
        qd_.moveTo(0, 43); qd_.lineTo(static_cast<int16_t>(vw - 1), 43);
        // Row 2 highlight & bottom groove at y=67
        qd_.setForeColor({255, 255, 255});
        qd_.moveTo(0, 44); qd_.lineTo(static_cast<int16_t>(vw - 1), 44);
        qd_.setForeColor({128, 128, 128});
        qd_.moveTo(0, 67); qd_.lineTo(static_cast<int16_t>(vw - 1), 67);
        // Row 3 highlight & bottom groove at y=88
        qd_.setForeColor({255, 255, 255});
        qd_.moveTo(0, 68); qd_.lineTo(static_cast<int16_t>(vw - 1), 68);
        qd_.setForeColor({112, 112, 112});
        qd_.moveTo(0, 88); qd_.lineTo(static_cast<int16_t>(vw - 1), 88);
        qd_.setForeColor({0, 0, 0});
    } else {
        qd_.fillRect({0, 0, static_cast<int16_t>(chromeH), static_cast<int16_t>(vw)}, QuickDraw::PAT_LTGRAY);
        qd_.moveTo(0, 43); qd_.lineTo(static_cast<int16_t>(vw), 43);
        qd_.moveTo(0, 67); qd_.lineTo(static_cast<int16_t>(vw), 67);
        qd_.moveTo(0, 88); qd_.lineTo(static_cast<int16_t>(vw), 88);
    }

    // Big 36x36 starry midnight-navy Throbber (clean-room compass star + "M" crest, no trademarked N!)
    // Animates with a classic 1996 Netscape meteor shower, pulsing planet horizon & sparkling rays while navigating!
    bool throbberAnimating = web.isTransferring() || webThrobberPulseFrames_ > 0 ||
                             (web.navigationSeq() != webSnapNavSeq_);
    int throbPhase = throbberAnimating ? (webThrobberPhase_ & 15) : 0;
    int throbLeft = vw - 40;
    if (vw >= 120) {
        MacRect throbFrame = {3, static_cast<int16_t>(throbLeft), 39, static_cast<int16_t>(vw - 4)};
        drawBevel3D(throbFrame, {12, 20, 52}, true, true);
        MacRect sky = {static_cast<int16_t>(throbFrame.top + 2), static_cast<int16_t>(throbFrame.left + 2),
                       static_cast<int16_t>(throbFrame.bottom - 2), static_cast<int16_t>(throbFrame.right - 2)};
        static constexpr const char* kCrestM[9] = {
            "kk.......kk",
            "kfk.....kfk",
            "kffk...kffk",
            "kfgtk.ktgfk",
            "kfk.kgk.kfk",
            "kfk..k..kfk",
            "kfk.....kfk",
            "kfk.....kfk",
            "kkk.....kkk"
        };
        const int skyW = std::max(1, sky.right - sky.left);
        const int skyH = std::max(1, sky.bottom - sky.top);
        const int cx = sky.left + skyW / 2;
        const int cy = sky.top + (skyH / 2) - 2;
        if (qd_.colorMode()) {
            auto putPx = [&](int px, int py, RGBColor c) {
                if (px >= sky.left && px < sky.right && py >= sky.top && py < sky.bottom) {
                    qd_.fillRectRGB({static_cast<int16_t>(py), static_cast<int16_t>(px),
                                     static_cast<int16_t>(py + 1), static_cast<int16_t>(px + 1)}, c);
                }
            };
            const int pulse = throbberAnimating ? (4 - std::abs((throbPhase & 7) - 4)) : 0;

            // 1. Midnight-indigo cosmos + curved glowing cyan/teal planet horizon (pulses while navigating)
            for (int ry = 0; ry < skyH; ++ry) {
                for (int rx = 0; rx < skyW; ++rx) {
                    int dx = rx - (skyW / 2);
                    int horizonY = (skyH - 9) + (dx * dx) / 40;
                    RGBColor rc;
                    if (ry < horizonY - 1) {
                        rc = {
                            static_cast<uint8_t>(std::min(255, 4 + (ry * 6) / 24)),
                            static_cast<uint8_t>(std::min(255, 10 + (ry * 22) / 24 + (throbberAnimating ? pulse * 2 : 0))),
                            static_cast<uint8_t>(std::min(255, 34 + (ry * 42) / 24 + (throbberAnimating ? pulse * 3 : 0)))
                        };
                    } else if (ry == horizonY - 1) {
                        rc = {
                            static_cast<uint8_t>(std::min(255, throbberAnimating ? (34 + pulse * 12) : 16)),
                            static_cast<uint8_t>(std::min(255, throbberAnimating ? (96 + pulse * 18) : 64)),
                            static_cast<uint8_t>(std::min(255, throbberAnimating ? (162 + pulse * 16) : 122))
                        };
                    } else if (ry == horizonY) {
                        rc = {
                            static_cast<uint8_t>(std::min(255, throbberAnimating ? (96 + pulse * 26) : 56)),
                            static_cast<uint8_t>(std::min(255, throbberAnimating ? (196 + pulse * 14) : 158)),
                            static_cast<uint8_t>(std::min(255, throbberAnimating ? (242 + pulse * 3) : 206))
                        };
                    } else {
                        int depth = ry - horizonY;
                        rc = {
                            static_cast<uint8_t>(std::max(8, (throbberAnimating ? (26 + pulse * 4) : 14) - depth * 2)),
                            static_cast<uint8_t>(std::max(28, (throbberAnimating ? (104 + pulse * 8) : 74) - depth * 8)),
                            static_cast<uint8_t>(std::max(56, (throbberAnimating ? (156 + pulse * 8) : 122) - depth * 9))
                        };
                    }
                    putPx(sky.left + rx, sky.top + ry, rc);
                }
            }

            // 2. Sparkling starfield
            static constexpr int kStars[12][2] = {
                {3, 3}, {10, 5}, {21, 3}, {28, 5}, {5, 11}, {27, 10},
                {3, 19}, {28, 18}, {8, 22}, {24, 21}, {15, 2}, {19, 6}
            };
            for (int si = 0; si < 12; ++si) {
                int sx = sky.left + kStars[si][0];
                int sy = sky.top + kStars[si][1];
                bool flash = throbberAnimating && (((si * 3 + throbPhase) % 5) == 0);
                if (flash) {
                    putPx(sx, sy, {255, 252, 212});
                    putPx(sx - 1, sy, {118, 198, 252});
                    putPx(sx + 1, sy, {118, 198, 252});
                    putPx(sx, sy - 1, {118, 198, 252});
                    putPx(sx, sy + 1, {118, 198, 252});
                } else {
                    bool hi = ((si & 1) == 0);
                    putPx(sx, sy, hi ? RGBColor{232, 242, 255} : RGBColor{140, 174, 222});
                }
            }

            // 3. Classic Netscape diagonal meteor shower streaking top-right -> bottom-left while navigating
            if (throbberAnimating) {
                struct MeteorDef { int startX; int startY; int phaseOff; int tailLen; bool warm; };
                static constexpr MeteorDef kMeteors[5] = {
                    {31, -2,  0, 9, true},
                    {36,  4,  3, 8, false},
                    {26, -4,  6, 8, true},
                    {38, 11, 10, 7, false},
                    {33,  1, 13, 9, true}
                };
                for (const auto& m : kMeteors) {
                    int step = (throbPhase + m.phaseOff) & 15;
                    int hx = sky.left + m.startX - step * 3;
                    int hy = sky.top + m.startY + (step * 3) / 2;
                    putPx(hx, hy, {255, 255, 236});
                    RGBColor headGlow = m.warm ? RGBColor{255, 238, 160} : RGBColor{196, 246, 255};
                    putPx(hx + 1, hy, headGlow);
                    putPx(hx, hy - 1, headGlow);
                    for (int t = 1; t <= m.tailLen; ++t) {
                        int tx = hx + t;
                        int ty = hy - (t / 2);
                        RGBColor tc;
                        if (t <= 2) tc = m.warm ? RGBColor{255, 228, 128} : RGBColor{172, 238, 255};
                        else if (t <= 4) tc = m.warm ? RGBColor{246, 186, 88} : RGBColor{104, 212, 255};
                        else if (t <= 6) tc = {64, 158, 234};
                        else tc = {36, 98, 182};
                        putPx(tx, ty, tc);
                        if (t <= 3) putPx(tx, ty - 1, m.warm ? RGBColor{180, 146, 84} : RGBColor{76, 164, 224});
                    }
                }
            }

            // 4. Clean-room compass burst + expanding energy pulse ring behind the "M" crest
            if (throbberAnimating) {
                int rad = 6 + (throbPhase & 7);
                RGBColor ringC = (rad <= 10) ? RGBColor{118, 218, 255} : RGBColor{74, 162, 224};
                for (int dy = -rad; dy <= rad; ++dy) {
                    for (int dx = -rad; dx <= rad; ++dx) {
                        int err = std::abs(dx * dx + dy * dy - rad * rad);
                        if (err <= rad && (((dx + dy + throbPhase) & 1) == 0)) {
                            putPx(cx + dx, cy + dy, ringC);
                        }
                    }
                }
                bool cardFlare = ((throbPhase & 1) == 0);
                int cardLen = cardFlare ? 12 : 8;
                int diagLen = cardFlare ? 5 : 9;
                for (int d = -cardLen; d <= cardLen; ++d) {
                    RGBColor ray = (std::abs(d) <= 5) ? RGBColor{255, 232, 136} : RGBColor{136, 226, 255};
                    putPx(cx + d, cy, ray);
                    putPx(cx, cy + d, ray);
                }
                for (int d = -diagLen; d <= diagLen; ++d) {
                    RGBColor ray = (std::abs(d) <= 3) ? RGBColor{255, 228, 128} : RGBColor{146, 224, 255};
                    putPx(cx + d, cy + d, ray);
                    putPx(cx + d, cy - d, ray);
                }
            } else {
                for (int d = -9; d <= 9; ++d) {
                    RGBColor ray = (std::abs(d) <= 4) ? RGBColor{244, 216, 122} : RGBColor{116, 202, 246};
                    putPx(cx + d, cy, ray);
                    putPx(cx, cy + d, ray);
                }
                for (int d = -5; d <= 5; ++d) {
                    putPx(cx + d, cy + d, {158, 198, 236});
                    putPx(cx + d, cy - d, {158, 198, 236});
                }
            }

            // 5. Bold silver-white & gold "M" crest (11x9) with animated specular sheen when navigating
            RGBColor mShadow = {16, 28, 72};
            RGBColor mFace = {244, 246, 252};
            RGBColor mTrim = throbberAnimating ? RGBColor{255, 226, 108} : RGBColor{248, 206, 84};
            int sheenBand = (throbPhase * 2) % 20;
            int mx0 = cx - 5;
            int my0 = cy - 4;
            for (int r = 0; r < 9; ++r) {
                for (int c = 0; c < 11; ++c) {
                    char ch = kCrestM[r][c];
                    if (ch == '.') continue;
                    RGBColor mc;
                    if (ch == 'k') mc = mShadow;
                    else if (ch == 'f') {
                        bool glint = throbberAnimating && (std::abs((c + r) - sheenBand) <= 1);
                        mc = glint ? RGBColor{255, 252, 224} : mFace;
                    } else if (ch == 'g') mc = mTrim;
                    else mc = {140, 218, 255};
                    putPx(mx0 + c, my0 + r, mc);
                }
            }
            qd_.setForeColor({0, 0, 0});
        } else {
            // 1-bit monochrome fallback: black cosmos, white horizon arc, animated meteors & crisp "M" crest
            qd_.fillRect(sky, QuickDraw::PAT_BLACK);
            auto putMono = [&](int px, int py) {
                if (px >= sky.left && px < sky.right && py >= sky.top && py < sky.bottom) {
                    qd_.fillRect({static_cast<int16_t>(py), static_cast<int16_t>(px),
                                  static_cast<int16_t>(py + 1), static_cast<int16_t>(px + 1)},
                                 QuickDraw::PAT_WHITE);
                }
            };
            for (int rx = 0; rx < skyW; ++rx) {
                int dx = rx - (skyW / 2);
                int hy = (skyH - 8) + (dx * dx) / 42;
                putMono(sky.left + rx, sky.top + hy);
            }
            if (throbberAnimating) {
                for (int mi = 0; mi < 3; ++mi) {
                    int step = (throbPhase + mi * 5) & 15;
                    int hx = sky.left + 30 - step * 3;
                    int hy = sky.top + (mi * 7 - 2) + (step * 3) / 2;
                    for (int t = 0; t < 6; ++t) putMono(hx + t, hy - (t / 2));
                }
            }
            int mx0 = cx - 5;
            int my0 = cy - 4;
            for (int r = 0; r < 9; ++r) {
                for (int c = 0; c < 11; ++c) {
                    char ch = kCrestM[r][c];
                    if (ch == 'f' || ch == 'g' || ch == 't') putMono(mx0 + c, my0 + r);
                }
            }
        }
    }

    // Row 1 (y=3..40): 8 sculpted 3D bevel Icon+Label buttons
    auto drawIconBtn = [&](int x0, int x1, const char* const icon[16], const std::string& lbl, bool pressed = false) {
        if (x1 > throbLeft - 4) return;
        MacRect br = {3, static_cast<int16_t>(x0), 40, static_cast<int16_t>(x1)};
        drawBevel3D(br, pressed ? RGBColor{182, 198, 224} : RGBColor{212, 212, 212}, pressed, true);
        int ix = (x0 + x1 - 16) / 2 + (pressed ? 1 : 0);
        int iy = 6 + (pressed ? 1 : 0);
        drawNavIcon16(icon, ix, iy);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = srcOr;
        MacRect lr = {static_cast<int16_t>(25 + (pressed ? 1 : 0)), static_cast<int16_t>(x0 + 1),
                      static_cast<int16_t>(39 + (pressed ? 1 : 0)), static_cast<int16_t>(x1 - 1)};
        qd_.drawCenteredString(lr, lbl);
    };
    drawIconBtn(4,   52,  kNavBack16,   "Back",      false);
    drawIconBtn(54,  102, kNavFwd16,    "Forward",   false);
    drawIconBtn(104, 152, kNavHome16,   "Home",      false);
    drawIconBtn(154, 202, kNavReload16, "Reload",    false);
    drawIconBtn(204, 252, kNavImages16, "Images",    web.loadImages());
    drawIconBtn(254, 312, kNavBkmks16,  "Bookmarks", webBookmarksOpen_);
    drawIconBtn(314, 362, kNavFind16,   "Find",      webFindOpen_);
    drawIconBtn(364, 412, kNavStop16,   "Stop",      false);

    // Row 2 (y=44..67): "Location:" label + mini globe/page badge + double-inset URL box + Go
    qd_.state().txFont = FONT_GENEVA;
    qd_.state().txMode = srcOr;
    qd_.drawStringAt(6, 59, "Location:");
    // Tiny page/globe badge inside x=51..63, y=50..62
    if (qd_.colorMode()) {
        qd_.fillRectRGB({51, 51, 62, 61}, {255, 255, 255});
        qd_.frameRect({50, 50, 62, 62});
        qd_.fillRectRGB({53, 53, 59, 59}, {72, 148, 224});
        qd_.fillRectRGB({54, 54, 57, 56}, {92, 196, 112});
        qd_.fillRectRGB({57, 56, 59, 58}, {92, 196, 112});
    } else {
        qd_.frameRect({50, 50, 62, 62});
    }

    MacRect urlBox = {47, 66, 64, static_cast<int16_t>(vw - 36)};
    qd_.fillRect(urlBox, QuickDraw::PAT_WHITE);
    if (qd_.colorMode()) {
        qd_.setForeColor({120, 120, 120});
        qd_.moveTo(urlBox.left, urlBox.top); qd_.lineTo(urlBox.right, urlBox.top);
        qd_.moveTo(urlBox.left, urlBox.top); qd_.lineTo(urlBox.left, urlBox.bottom);
        qd_.setForeColor({64, 64, 64});
        qd_.moveTo(static_cast<int16_t>(urlBox.left + 1), static_cast<int16_t>(urlBox.top + 1));
        qd_.lineTo(static_cast<int16_t>(urlBox.right - 1), static_cast<int16_t>(urlBox.top + 1));
        qd_.moveTo(static_cast<int16_t>(urlBox.left + 1), static_cast<int16_t>(urlBox.top + 1));
        qd_.lineTo(static_cast<int16_t>(urlBox.left + 1), static_cast<int16_t>(urlBox.bottom - 1));
        qd_.setForeColor({255, 255, 255});
        qd_.moveTo(urlBox.left, urlBox.bottom); qd_.lineTo(urlBox.right, urlBox.bottom);
        qd_.moveTo(urlBox.right, urlBox.top); qd_.lineTo(urlBox.right, urlBox.bottom);
        qd_.setForeColor({216, 216, 216});
        qd_.moveTo(static_cast<int16_t>(urlBox.left + 1), static_cast<int16_t>(urlBox.bottom - 1));
        qd_.lineTo(static_cast<int16_t>(urlBox.right - 1), static_cast<int16_t>(urlBox.bottom - 1));
        qd_.moveTo(static_cast<int16_t>(urlBox.right - 1), static_cast<int16_t>(urlBox.top + 1));
        qd_.lineTo(static_cast<int16_t>(urlBox.right - 1), static_cast<int16_t>(urlBox.bottom - 1));
        qd_.setForeColor({0, 0, 0});
    } else {
        qd_.frameRect(urlBox);
    }
    if (webUrlFocused_ && qd_.colorMode()) {
        qd_.setForeColor({44, 92, 196});
        qd_.frameRect({46, 65, 65, static_cast<int16_t>(vw - 35)});
        qd_.setForeColor({0, 0, 0});
    }
    const_cast<MacDesktop*>(this)->renderSingleLineFieldText(
        webUrlInput_, webUrlCursor_, webUrlSelAnchor_, webUrlFocused_, active,
        urlBox, 70, 59, const_cast<MacDesktop*>(this)->webUrlViewStart_);

    MacRect goBtn = {47, static_cast<int16_t>(vw - 32), 64, static_cast<int16_t>(vw - 4)};
    drawBevel3D(goBtn, {204, 218, 240}, false, true);
    qd_.drawCenteredString(goBtn, "Go");

    // Row 3 (y=68..88): Slim Directory/Tools bar + right-aligned Up/Dn scroll pills
    auto drawDirBtn = [&](int x0, int x1, const std::string& lbl, bool lit = false) {
        if (x1 > vw - 60) return;
        MacRect br = {70, static_cast<int16_t>(x0), 86, static_cast<int16_t>(x1)};
        drawBevel3D(br, lit ? RGBColor{184, 206, 238} : RGBColor{216, 216, 216}, lit, true);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = srcOr;
        qd_.drawCenteredString(br, lbl);
    };
    drawDirBtn(4,   56,  "MacRepo", false);
    drawDirBtn(59,  103, "JS Test", false);
    drawDirBtn(106, 150, web.jsEnabled() ? "JS:On" : "JS:Off", web.jsEnabled());
    drawDirBtn(153, 197, "Reader", web.isReaderMode());
    drawDirBtn(200, 236, "+Add", false);
    drawDirBtn(239, 283, "History", webHistoryOpen_);
    drawDirBtn(286, 322, "Dark", web.prefersDarkMode());
    drawDirBtn(325, 361, "Print", false);
    drawBevel3D({70, static_cast<int16_t>(vw - 54), 86, static_cast<int16_t>(vw - 30)}, {216, 216, 216}, false, true);
    qd_.drawCenteredString({70, static_cast<int16_t>(vw - 54), 86, static_cast<int16_t>(vw - 30)}, "Up");
    drawBevel3D({70, static_cast<int16_t>(vw - 28), 86, static_cast<int16_t>(vw - 4)}, {216, 216, 216}, false, true);
    qd_.drawCenteredString({70, static_cast<int16_t>(vw - 28), 86, static_cast<int16_t>(vw - 4)}, "Dn");

    // Optional Row 4: Inline Find bar (y=89..111 when webFindOpen_)
    if (webFindOpen_) {
        MacRect findBar = {89, 0, 111, static_cast<int16_t>(vw)};
        if (qd_.colorMode()) qd_.fillRectRGB(findBar, {230, 234, 244});
        else qd_.fillRect(findBar, QuickDraw::PAT_WHITE);
        qd_.moveTo(0, 111); qd_.lineTo(static_cast<int16_t>(vw), 111);

        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(6, 103, "Find:");

        int inputRight = std::max(100, vw - 134);
        MacRect findBox = {92, 36, 108, static_cast<int16_t>(inputRight)};
        qd_.fillRect(findBox, QuickDraw::PAT_WHITE);
        qd_.frameRect(findBox);
        if (webFindFocused_ && !webUrlFocused_ && qd_.colorMode()) {
            qd_.setForeColor({44, 92, 196});
            qd_.frameRect({91, 35, 109, static_cast<int16_t>(inputRight + 1)});
            qd_.setForeColor({0, 0, 0});
        }
        const_cast<MacDesktop*>(this)->renderSingleLineFieldText(
            webFindInput_, webFindCursor_, webFindSelAnchor_, webFindFocused_ && !webUrlFocused_, active,
            findBox, 40, 103, const_cast<MacDesktop*>(this)->webFindViewStart_);

        int mc = web.findMatchCount();
        int ci = web.findCurrentIndex();
        char cntBuf[32];
        if (webFindInput_.empty()) cntBuf[0] = '\0';
        else if (mc > 0) std::snprintf(cntBuf, sizeof(cntBuf), "%d/%d", ci + 1, mc);
        else std::snprintf(cntBuf, sizeof(cntBuf), "0/0");
        MacRect cntR = {92, static_cast<int16_t>(inputRight + 4), 108, static_cast<int16_t>(vw - 74)};
        qd_.drawCenteredString(cntR, cntBuf);

        auto drawFindBtn = [&](int x0, int x1, const char* lbl) {
            MacRect br = {92, static_cast<int16_t>(x0), 108, static_cast<int16_t>(x1)};
            drawBevel3D(br, {224, 226, 234}, false, true);
            qd_.drawCenteredString(br, lbl);
        };
        drawFindBtn(vw - 72, vw - 52, "<");
        drawFindBtn(vw - 50, vw - 30, ">");
        drawFindBtn(vw - 26, vw - 6,  "X");
    }

    // Classic Mac OS 7.5.5 Folder-Tab Strip (right above page viewport!)
    const_cast<MacDesktop*>(this)->syncActiveWebTabFromEngine();
    int tabBarTop = webFindOpen_ ? 111 : 89;
    int tabBarBot = tabBarTop + 20;
    int vpTop = tabBarBot + 1; // 110 (closed Find) or 132 (open Find)
    MacRect tabBg = {static_cast<int16_t>(tabBarTop), 0, static_cast<int16_t>(tabBarBot), static_cast<int16_t>(vw)};
    if (qd_.colorMode()) qd_.fillRectRGB(tabBg, {208, 212, 224});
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
            qd_.fillRectRGB(tr, isAct ? RGBColor{255, 255, 255} : RGBColor{222, 226, 238});
        } else {
            qd_.fillRect(tr, isAct ? QuickDraw::PAT_WHITE : QuickDraw::PAT_LTGRAY);
        }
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

        if (tCount > 1) {
            MacRect xr = {static_cast<int16_t>(tabBarTop + 5), static_cast<int16_t>(x1 - 13),
                          static_cast<int16_t>(tabBarTop + 16), static_cast<int16_t>(x1 - 3)};
            qd_.drawCenteredString(xr, "x");
        }
        curX += tabW;
    }
    int plusX = std::min(vw - 22, curX + 2);
    MacRect plusR = {static_cast<int16_t>(tabBarTop + 3), static_cast<int16_t>(plusX),
                     static_cast<int16_t>(tabBarBot - 2), static_cast<int16_t>(plusX + 18)};
    drawBevel3D(plusR, {236, 240, 248}, false, true);
    qd_.drawCenteredString(plusR, "+");

    // Page viewport (vpTop .. vh - 21)
    MacRect vp = {static_cast<int16_t>(vpTop), 2, static_cast<int16_t>(vh - 21), static_cast<int16_t>(vw - 2)};
    const_cast<MacDesktop*>(this)->webLastVp_ = vp;
    web.render(vp);

    // Bottom 20px recessed Navigator 3.0 status bar with Security Key well, Status well, Progress well
    MacRect stR = {static_cast<int16_t>(vh - 20), 0, static_cast<int16_t>(vh), static_cast<int16_t>(vw)};
    if (qd_.colorMode()) {
        qd_.fillRectRGB(stR, {204, 204, 204});
        qd_.setForeColor({128, 128, 128});
        qd_.moveTo(0, static_cast<int16_t>(vh - 20)); qd_.lineTo(static_cast<int16_t>(vw - 1), static_cast<int16_t>(vh - 20));
        qd_.setForeColor({255, 255, 255});
        qd_.moveTo(0, static_cast<int16_t>(vh - 19)); qd_.lineTo(static_cast<int16_t>(vw - 1), static_cast<int16_t>(vh - 19));
        qd_.setForeColor({0, 0, 0});
    } else {
        qd_.fillRect(stR, QuickDraw::PAT_WHITE);
        qd_.moveTo(0, static_cast<int16_t>(vh - 20)); qd_.lineTo(static_cast<int16_t>(vw), static_cast<int16_t>(vh - 20));
    }

    // 1. Far-left sunken Security Key well (golden brass key on navy for https://, broken gray otherwise)
    bool isHttps = (web.currentUrl().rfind("https://", 0) == 0);
    MacRect keyWell = {static_cast<int16_t>(vh - 17), 3, static_cast<int16_t>(vh - 2), 25};
    drawBevel3D(keyWell, isHttps ? RGBColor{16, 28, 68} : RGBColor{192, 192, 192}, true, false);
    int ky = vh - 12;
    if (qd_.colorMode()) {
        RGBColor kCol = isHttps ? RGBColor{244, 198, 56} : RGBColor{116, 120, 130};
        qd_.fillRectRGB({static_cast<int16_t>(ky - 1), 6, static_cast<int16_t>(ky + 5), 11}, kCol);
        qd_.fillRectRGB({static_cast<int16_t>(ky + 1), 8, static_cast<int16_t>(ky + 3), 9},
                        isHttps ? RGBColor{16, 28, 68} : RGBColor{192, 192, 192});
        if (isHttps) {
            qd_.fillRectRGB({static_cast<int16_t>(ky + 1), 11, static_cast<int16_t>(ky + 3), 21}, kCol);
            qd_.fillRectRGB({static_cast<int16_t>(ky + 3), 16, static_cast<int16_t>(ky + 5), 18}, kCol);
            qd_.fillRectRGB({static_cast<int16_t>(ky + 3), 19, static_cast<int16_t>(ky + 5), 20}, kCol);
        } else {
            qd_.fillRectRGB({static_cast<int16_t>(ky + 1), 14, static_cast<int16_t>(ky + 3), 21}, kCol);
            qd_.fillRectRGB({static_cast<int16_t>(ky + 3), 18, static_cast<int16_t>(ky + 5), 20}, kCol);
        }
    } else {
        qd_.frameRect({static_cast<int16_t>(ky - 1), 6, static_cast<int16_t>(ky + 5), 11});
        qd_.moveTo(isHttps ? 11 : 14, static_cast<int16_t>(ky + 2));
        qd_.lineTo(20, static_cast<int16_t>(ky + 2));
    }

    // 2. Right sunken navy progress bar well
    int progW = std::min(100, std::max(44, vw / 5));
    int progLeft = std::max(60, vw - progW - 3);
    MacRect progWell = {static_cast<int16_t>(vh - 17), static_cast<int16_t>(progLeft),
                        static_cast<int16_t>(vh - 2), static_cast<int16_t>(vw - 3)};
    drawBevel3D(progWell, {204, 204, 204}, true, false);
    if (qd_.colorMode() && throbberAnimating) {
        int innerW = std::max(4, progWell.right - progWell.left - 4);
        int fillPct = web.isTransferring()
            ? (18 + ((throbPhase * 7) % 82))
            : std::clamp((42 - webThrobberPulseFrames_) * 100 / 42, 20, 100);
        int fillW = std::max(8, innerW * fillPct / 100);
        qd_.fillRectRGB({static_cast<int16_t>(progWell.top + 2), static_cast<int16_t>(progWell.left + 2),
                         static_cast<int16_t>(progWell.bottom - 2),
                         static_cast<int16_t>(progWell.left + 2 + fillW)}, {36, 72, 168});
    }

    // 3. Center sunken status message well
    MacRect msgWell = {static_cast<int16_t>(vh - 17), 28,
                       static_cast<int16_t>(vh - 2), static_cast<int16_t>(progLeft - 3)};
    drawBevel3D(msgWell, {204, 204, 204}, true, false);
    qd_.state().txFont = FONT_GENEVA;
    qd_.state().txMode = srcOr;
    const std::string& hovUrl = web.hoveredUrl();
    std::string statusLbl = hovUrl.empty() ? ("Document: " + web.statusText()) : hovUrl;
    int maxMsgPx = std::max(24, msgWell.right - msgWell.left - 10);
    while (statusLbl.size() > 4 && BitmapFonts::stringWidth(FONT_GENEVA, statusLbl) > maxMsgPx) {
        statusLbl.pop_back();
    }
    qd_.drawStringAt(33, static_cast<int16_t>(vh - 6), statusLbl);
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
        int16_t r1y0 = static_cast<int16_t>(height - 88);
        int16_t r1y1 = static_cast<int16_t>(height - 70);
        qd_.drawButton({r1y0, 10,  r1y1, 66},  "TCP/IP",   false);
        qd_.drawButton({r1y0, 70,  r1y1, 124}, "Labels",   false);
        qd_.drawButton({r1y0, 128, r1y1, 190}, "Numbers",  false);
        qd_.drawButton({r1y0, 194, r1y1, 250}, "Startup",  false);
        qd_.drawButton({r1y0, 254, r1y1, 308}, "Energy",   false);
        qd_.drawButton({r1y0, 312, r1y1, 368}, "Sharing",  false);
        qd_.drawButton({r1y0, 372, r1y1, 434}, "Patterns", false);
        qd_.drawButton({r1y0, 438, r1y1, static_cast<int16_t>(std::max(490, width - 10))}, "Speech", false);
        int16_t r2y0 = static_cast<int16_t>(height - 66);
        int16_t r2y1 = static_cast<int16_t>(height - 48);
        qd_.drawButton({r2y0, 10,  r2y1, 114}, "Apple Menu", false);
        qd_.drawButton({r2y0, 118, r2y1, 218}, "Easy Access", false);
        qd_.drawButton({r2y0, 222, r2y1, 326}, "WindowShade", false);
        qd_.drawButton({r2y0, 330, r2y1, 396}, "Fonts", false);
        qd_.drawButton({r2y0, 400, r2y1, static_cast<int16_t>(std::max(490, width - 10))}, "MoviePlayer", false);
        int16_t r3y0 = static_cast<int16_t>(height - 44);
        int16_t r3y1 = static_cast<int16_t>(height - 26);
        qd_.drawButton({r3y0, 10,  r3y1, 90},  "Modem", false);
        qd_.drawButton({r3y0, 94,  r3y1, 152}, "Text", false);
        qd_.drawButton({r3y0, 156, r3y1, 266}, "Show Clipboard", false);
        qd_.drawButton({r3y0, 270, r3y1, 382}, "PC Exchange", false);
        qd_.drawButton({r3y0, 386, r3y1, static_cast<int16_t>(std::max(490, width - 10))}, "AppleTalk", false);
        int16_t r4y0 = static_cast<int16_t>(height - 22);
        int16_t r4y1 = static_cast<int16_t>(height - 4);
        qd_.drawButton({r4y0, 10,  r4y1, 110}, "Startup Disk", false);
        qd_.drawButton({r4y0, 114, r4y1, 228}, "Users & Groups", false);
        qd_.drawButton({r4y0, 232, r4y1, 322}, "FS Monitor", false);
        qd_.drawButton({r4y0, 326, r4y1, 406}, "QuickTime", false);
        qd_.drawButton({r4y0, 410, r4y1, static_cast<int16_t>(std::max(490, width - 10))}, "Keyboard", false);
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
            case DeskWinKind::WindowShadeCP:
            case DeskWinKind::ModemCP:
            case DeskWinKind::TextCP:
            case DeskWinKind::PCExchangeCP:
            case DeskWinKind::AppleTalkCP:
            case DeskWinKind::StartupDiskCP:
            case DeskWinKind::UsersGroupsCP:
            case DeskWinKind::FileSharingMon:
            case DeskWinKind::QuickTimeCP:
            case DeskWinKind::KeyboardCP:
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
            case DeskWinKind::MoviePlayer:
                addUniqueApp("MoviePlayer", 512u, 320u);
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
    if (t.isDesktopIcon && t.desktopIconKind != 4) {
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
        for (const auto& modId : visibleControlStripModuleIds()) {
            MacRect tr{};
            if (controlStripTileRect(modId, tr) && tr.contains(x, y)) {
                if (modId == "csm_depth")     return "Monitor Depth Module: Switch between Color QuickDraw and 1-bit Black & White.";
                if (modId == "csm_sound")     return "Sound Volume Module: Adjust alert volume, mute audio, or play a test sound.";
                if (modId == "csm_sticky")    return "Stickies Module: Open Stickies or create a new pastel desktop note.";
                if (modId == "csm_web")       return "MacWeb Module: Launch MacWeb 7.5 (OS, PowerPC native, or 68k edition).";
                if (modId == "csm_res")       return "Resolution Module: Switch desktop resolution or toggle Immersive Mode.";
                if (modId == "csm_appletalk") return "AppleTalk Module: Toggle AppleTalk networking or open the Chooser.";
                if (modId == "csm_cpu")       return "CPU Speed Module: Switch between Turbo speed and Classic 16 MHz timing.";
                if (modId == "csm_arch")      return "Architecture Module: Choose Auto, PowerPC, or 68k app launch preference.";
                if (modId == "csm_ext")       return "Extensions Module: Open Extensions Manager or switch extension sets.";
            }
        }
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
        if (w.kind == DeskWinKind::DesktopPatterns) {
            return patternsTab_ == 1
                ? "Desktop Wallpapers: Pick a clean-room picture or custom image, choose Fill/Fit/Center/Tile, and click Apply Wallpaper."
                : "Desktop Patterns: Browse 12 classic 8x8 multi-color tileable patterns and click Set Desktop Pattern.";
        }
        if (w.kind == DeskWinKind::FileSharingMon) {
            return "File Sharing Monitor: View shared items, connected users, live network activity, and disconnect users.";
        }
        if (w.kind == DeskWinKind::QuickTimeCP) {
            return "QuickTime Settings: Configure Audio CD/CD-ROM AutoPlay, music synthesizer, playback quality, and loop mode.";
        }
        if (w.kind == DeskWinKind::StartupDiskCP) {
            return "Startup Disk: Choose which volume boots next and toggle the classic Macintosh startup chime.";
        }
        if (w.kind == DeskWinKind::UsersGroupsCP) {
            return "Users & Groups: Manage Owner name, Guest access, and additional File Sharing user accounts.";
        }
        if (w.kind == DeskWinKind::KeyboardCP) {
            return "Keyboard Control Panel: Choose a keyboard layout (synced with Key Caps), repeat rate, and delay until repeat.";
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
        else if (itemIdx == 31) {
            openMoviePlayer();
            recordRecentApp({"MoviePlayer", "desk_win", "movieplayer", -1, -1, static_cast<int>(DeskWinKind::MoviePlayer)});
        }
    } else if (menuIdx == 1) { // File Menu
        if (itemIdx == 16) {
            openPageSetup();
        } else if (itemIdx == 17) {
            openPrintDialog();
        } else if (itemIdx == 18) {
            if (!putAwaySelectedDesktopIcon()) putAwaySelectedTrash();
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
        } else if (itemIdx == 10) { // Show Clipboard
            openShowClipboard();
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
    } else if (item.actionId == "movieplayer") {
        openMoviePlayer();
        recordRecentApp({"MoviePlayer", "desk_win", "movieplayer", -1, -1, static_cast<int>(DeskWinKind::MoviePlayer)});
    } else if (item.actionId.rfind("stdoc:", 0) == 0) {
        openSavedSimpleTextDoc(item.actionId.substr(6));
    } else if (item.actionId.rfind("bookmarks:", 0) == 0 && !lastExportedBookmarksHtml_.empty()) {
        openOrFocusWindow(DeskWinKind::WebBrowser, "MacWeb 7.5 (litehtml + QuickJS)", defaultRectForKind(DeskWinKind::WebBrowser));
        openWebGeneratedTab("about:bookmarks", lastExportedBookmarksHtml_);
    } else if (item.actionId.rfind("68k:", 0) == 0) {
        launchBuiltin68kApp(item.actionId.substr(4));
    } else if (item.actionId.rfind("ppc:", 0) == 0) {
        launchBuiltinPPCApp(item.actionId.substr(4));
    } else if (item.actionId.rfind("extapp:", 0) == 0) {
        std::string status;
        if (!mountExternalFile(item.actionId.substr(7), status, /*autoLaunchApp=*/true)) {
            showToast(status.empty() ? ("Could not launch " + item.name) : status);
        }
        recordRecentApp({item.name, "hd", item.actionId, -1, -1, -1});
    } else if (item.actionId == "volcopy" && item.hasCopiedFile) {
        launchVolumeFile(item.copiedFile, nullptr);
    } else if (item.actionId.rfind("clipping:", 0) == 0) {
        textDocTitle_ = item.name;
        textDoc_ = item.clippingText;
        textDocHostPath_.clear();
        textDocVolumeIdx_ = -1;
        textCursor_ = textSelAnchor_ = 0;
        openOrFocusWindow(DeskWinKind::TeachText, "SimpleText - " + item.name, defaultRectForKind(DeskWinKind::TeachText));
    } else if (item.isFolder && item.folderId > 0) {
        openUserFolderById(item.folderId, item.name);
    }
}

void MacDesktop::setExternalAppsDir(const std::string& dir) {
    externalAppsDir_ = dir;
    discoverExternalApps();
}

void MacDesktop::discoverExternalApps() {
    namespace fs = std::filesystem;

    // Remove any previously discovered external apps so repeated calls are idempotent.
    hdItems_.erase(std::remove_if(hdItems_.begin(), hdItems_.end(),
                                  [](const HDItem& it) {
                                      return it.actionId.rfind("extapp:", 0) == 0;
                                  }),
                   hdItems_.end());

    auto extPriority = [](const std::string& extLower) -> int {
        if (extLower == ".pef") return 0;
        if (extLower == ".dsk" || extLower == ".img") return 1;
        return 2;
    };
    auto isExternalAppExt = [](const std::string& extLower) -> bool {
        return extLower == ".pef" || extLower == ".dsk" || extLower == ".img" ||
               extLower == ".bin" || extLower == ".sit" || extLower == ".zip" ||
               extLower == ".hqx";
    };
    auto formatDisplayName = [](const std::string& stem, const std::string& extLower) -> std::string {
        std::string out;
        out.reserve(stem.size() + 8);
        char prev = 0;
        for (char rawC : stem) {
            char c = (rawC == '_' || rawC == '-') ? ' ' : rawC;
            if (c == ' ') {
                if (!out.empty() && out.back() != ' ') out.push_back(' ');
                prev = ' ';
                continue;
            }
            if (prev != 0 && prev != ' ' &&
                std::islower(static_cast<unsigned char>(prev)) &&
                std::isupper(static_cast<unsigned char>(c))) {
                out.push_back(' ');
            }
            out.push_back(c);
            prev = c;
        }
        while (!out.empty() && out.back() == ' ') out.pop_back();
        if (out.empty()) out = stem;
        if (extLower == ".pef" && toLowerCopy(out).find("ppc") == std::string::npos) {
            out += " (PPC)";
        }
        return out;
    };

    std::vector<std::string> candidates;
    if (!externalAppsDir_.empty()) candidates.push_back(externalAppsDir_);
    candidates.push_back("mac_apps");
    candidates.push_back("../mac_apps");
    candidates.push_back("apps/iron_crusade/dist");
    candidates.push_back("../apps/iron_crusade/dist");

    std::unordered_set<std::string> seenStems;
    std::vector<HDItem> discovered;
    for (const auto& dir : candidates) {
        std::error_code ec;
        if (!fs::exists(dir, ec) || !fs::is_directory(dir, ec)) continue;
        std::vector<fs::directory_entry> entries;
        for (const auto& entry : fs::directory_iterator(dir, ec)) {
            if (ec) break;
            if (!entry.is_regular_file(ec)) continue;
            std::string extLower = toLowerCopy(entry.path().extension().string());
            if (!isExternalAppExt(extLower)) continue;
            entries.push_back(entry);
        }
        std::sort(entries.begin(), entries.end(), [&](const fs::directory_entry& a, const fs::directory_entry& b) {
            int pa = extPriority(toLowerCopy(a.path().extension().string()));
            int pb = extPriority(toLowerCopy(b.path().extension().string()));
            if (pa != pb) return pa < pb;
            return toLowerCopy(a.path().filename().string()) < toLowerCopy(b.path().filename().string());
        });
        for (const auto& entry : entries) {
            std::string stem = entry.path().stem().string();
            std::string stemKey = toLowerCopy(stem);
            if (!seenStems.insert(stemKey).second) continue;
            std::string extLower = toLowerCopy(entry.path().extension().string());
            std::error_code szEc;
            uint64_t fsz = entry.file_size(szEc);
            if (szEc) fsz = 0;

            HDItem it;
            it.name = formatDisplayName(stem, extLower);
            it.iconType = 3;
            it.actionId = "extapp:" + entry.path().string();
            it.fileType = fourCC("APPL");
            it.creator = fourCC("APPL");
            it.sizeBytes = static_cast<uint32_t>(std::min<uint64_t>(fsz, 0xFFFFFFFFu));
            it.isFolder = false;
            discovered.push_back(std::move(it));
        }
    }

    if (!discovered.empty()) {
        size_t insertPos = std::min<size_t>(3, hdItems_.size());
        hdItems_.insert(hdItems_.begin() + static_cast<ptrdiff_t>(insertPos),
                        std::make_move_iterator(discovered.begin()),
                        std::make_move_iterator(discovered.end()));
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
            saveAppDisplayMode();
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
            saveAppDisplayMode();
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
                contextMenu_.items.push_back({"Extract Archive (.zip/.sit/.hqx)...", "extract_host", true, false});
                contextMenu_.items.push_back({"Mount Host Folder...", "mount_host_dir", true, true});
                contextMenu_.items.push_back({"Open Mac App or Disk...", "open_host", true, false});
            }
        } else {
            contextMenu_.items.push_back({"Extract Archive (.zip/.sit/.hqx)...", "extract_host", true, false});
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
        } else if (hitIcon >= 0 && desktopIcons_[hitIcon].iconKind == 4) {
            for (auto& ic : desktopIcons_) ic.selected = false;
            desktopIcons_[hitIcon].selected = true;
            contextMenu_.targetFileIdx = hitIcon;
            contextMenu_.items.push_back({"Open", "open_desk_item", true, false});
            contextMenu_.items.push_back({"Put Away", "put_away_desk", true, true});
            contextMenu_.items.push_back({"Move to Trash", "trash_desk_item", true, true});
            contextMenu_.items.push_back({"Get Info", "get_info_desktop", true, false});
        } else {
            bool hiDesktop = (qd_.screenWidth() > static_cast<int>(SCREEN_WIDTH) ||
                              qd_.screenHeight() > static_cast<int>(SCREEN_HEIGHT));
            if (hiDesktop) {
                contextMenu_.items.push_back({"Change Desktop Background...", "change_wallpaper", true, true});
                contextMenu_.items.push_back({"New Folder", "new_folder", true, false});
                contextMenu_.items.push_back({"Clean Up Desktop", "cleanup", true, true});
                contextMenu_.items.push_back({"Get Info", "get_info_desktop", true, false});
                contextMenu_.items.push_back({"Desktop Preferences...", "desktop_prefs", true, true});
                contextMenu_.items.push_back({"Extract Archive (.zip/.sit/.hqx)...", "extract_host", true, false});
                contextMenu_.items.push_back({"Mount Host Folder...", "mount_host_dir", true, false});
                contextMenu_.items.push_back({"Open Mac App or Disk...", "open_host", true, false});
            } else {
                // Classic 512x342 keeps Extract Archive at slot 0 for legacy workflow compatibility
                contextMenu_.items.push_back({"Extract Archive (.zip/.sit/.hqx)...", "extract_host", true, false});
                contextMenu_.items.push_back({"Mount Host Folder...", "mount_host_dir", true, false});
                contextMenu_.items.push_back({"Open Mac App or Disk...", "open_host", true, true});
                contextMenu_.items.push_back({"Change Desktop Background...", "change_wallpaper", true, false});
                contextMenu_.items.push_back({"New Folder", "new_folder", true, false});
                contextMenu_.items.push_back({"Clean Up Desktop", "cleanup", true, false});
                contextMenu_.items.push_back({"Get Info", "get_info_desktop", true, false});
                contextMenu_.items.push_back({"Desktop Preferences...", "desktop_prefs", true, false});
            }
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
                ++hostPersistSeq_;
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
                if (HostVolume::saveFile(mountedVolumes_[hIdx], f, err)) {
                    ++hostPersistSeq_;
                    saved++;
                }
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
    } else if (item.action == "open_desk_item") {
        if (contextMenu_.targetFileIdx >= 0 &&
            contextMenu_.targetFileIdx < static_cast<int>(desktopIcons_.size()) &&
            desktopIcons_[static_cast<size_t>(contextMenu_.targetFileIdx)].iconKind == 4) {
            launchHDItem(desktopIcons_[static_cast<size_t>(contextMenu_.targetFileIdx)].finderItem);
        }
    } else if (item.action == "put_away_desk") {
        if (contextMenu_.targetFileIdx >= 0 &&
            contextMenu_.targetFileIdx < static_cast<int>(desktopIcons_.size())) {
            for (auto& ic : desktopIcons_) ic.selected = false;
            desktopIcons_[static_cast<size_t>(contextMenu_.targetFileIdx)].selected = true;
            putAwaySelectedDesktopIcon();
        }
    } else if (item.action == "trash_desk_item") {
        moveDesktopItemToTrash(contextMenu_.targetFileIdx);
    } else if (item.action == "extract_host") {
        if (onRequestExtractArchive) onRequestExtractArchive();
    } else if (item.action == "mount_host_dir") {
        if (onRequestMountHostFolder) onRequestMountHostFolder();
    } else if (item.action == "open_host") {
        if (onRequestOpenFile) onRequestOpenFile();
    } else if (item.action == "cleanup") {
        repositionDesktopIconsForScreen();
        showToast("Desktop icons cleaned up.");
    } else if (item.action == "change_wallpaper") {
        openDesktopPatterns();
        setDesktopPatternsTab(1);
    } else if (item.action == "new_folder") {
        createNewFolderInActiveFinder();
    } else if (item.action == "get_info_desktop") {
        bool anySel = false;
        for (const auto& ic : desktopIcons_) if (ic.selected) { anySel = true; break; }
        if (!anySel && !desktopIcons_.empty()) desktopIcons_[0].selected = true;
        openGetInfoForSelection();
    } else if (item.action == "desktop_prefs") {
        controlPanelTab_ = 0;
        openOrFocusWindow(DeskWinKind::ControlPanel, "Control Panels", defaultRectForKind(DeskWinKind::ControlPanel));
    }
}

std::vector<std::string> MacDesktop::contextMenuLabels() const {
    std::vector<std::string> out;
    out.reserve(contextMenu_.items.size());
    for (const auto& it : contextMenu_.items) out.push_back(it.label);
    return out;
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
            } else if (fw->kind != DeskWinKind::Calculator) {
                bool wsTriggered = false;
                if (wsLastWinId_ == wid && (frameCount_ - wsLastClickFrame_ <= 45)) {
                    wsClickStreak_++;
                } else {
                    wsLastWinId_ = wid;
                    wsClickStreak_ = doubleClick ? 2 : 1;
                }
                wsLastClickFrame_ = frameCount_;
                if (doubleClick && wsClickStreak_ < 2) wsClickStreak_ = 2;
                if (wsClickCount_ == 2 && (doubleClick || wsClickStreak_ >= 2)) wsTriggered = true;
                else if (wsClickCount_ == 3 && wsClickStreak_ >= 3) wsTriggered = true;

                if (wsTriggered) {
                    wsClickStreak_ = 0;
                    if (!wsEnabled_) {
                        showToast("WindowShade is disabled in WindowShade control panel.");
                    } else if (!extensionsOffBoot_ && isExtensionEnabled("windowshade")) {
                        // Iconic Mac OS 7.5.5 WindowShade: double/triple-click title bar to roll up / unroll!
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
            case DeskWinKind::WindowShadeCP:
                handleWindowShadePanelClick(*fw, lx, ly);
                break;
            case DeskWinKind::MoviePlayer:
                handleMoviePlayerClick(*fw, lx, ly);
                break;
            case DeskWinKind::ModemCP:
                handleModemPanelClick(*fw, lx, ly);
                break;
            case DeskWinKind::TextCP:
                handleTextPanelClick(*fw, lx, ly);
                break;
            case DeskWinKind::ShowClipboard:
                break;
            case DeskWinKind::PCExchangeCP:
                handlePCExchangePanelClick(*fw, lx, ly);
                break;
            case DeskWinKind::AppleTalkCP:
                handleAppleTalkPanelClick(*fw, lx, ly);
                break;
            case DeskWinKind::StartupDiskCP:
                handleStartupDiskPanelClick(*fw, lx, ly);
                break;
            case DeskWinKind::UsersGroupsCP:
                handleUsersGroupsPanelClick(*fw, lx, ly);
                break;
            case DeskWinKind::FileSharingMon:
                handleFileSharingMonitorClick(*fw, lx, ly);
                break;
            case DeskWinKind::QuickTimeCP:
                handleQuickTimeSettingsClick(*fw, lx, ly);
                break;
            case DeskWinKind::KeyboardCP:
                handleKeyboardPanelClick(*fw, lx, ly);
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
                } else if (ic.iconKind == 4) {
                    if (ic.finderItem.isFolder && ic.finderItem.folderId > 0) {
                        openUserFolderById(ic.finderItem.folderId, ic.finderItem.name);
                    } else if (ic.finderItem.isFolder && ic.finderItem.actionId.empty()) {
                        showToast("Folder '" + ic.finderItem.name + "' is empty.");
                    } else {
                        launchHDItem(ic.finderItem);
                    }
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

    if (qtScrubDragging_ && buttonDown) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::MoviePlayer) {
            updateMovieScrubberAt(x - tw->rect.left, tw->rect.width());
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
            size_t nc = hitTestSingleLineField(webUrlInput_, lx, 70, webUrlViewStart_);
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
        auto* src = findWindowById(dragFinderWinId_);
        const DeskWindow* target = nullptr;
        for (int i = static_cast<int>(windows_.size()) - 1; i >= 0; --i) {
            const auto& cw = windows_[static_cast<size_t>(i)];
            MacRect full = {static_cast<int16_t>(cw.rect.top - 19), cw.rect.left, cw.rect.bottom, cw.rect.right};
            if (cw.visible && !cw.shaded && full.contains(x, y)) { target = &cw; break; }
        }
        bool overTrash = isPointOverTrash(x, y);
        bool overHDIcon = isPointOverHDIcon(x, y);
        bool handled = false;
        if (overTrash && src) {
            if (selectedFinderItemCount(*src) > 1 && isFinderItemSelected(*src, dragFinderItemIdx_)) {
                moveSelectedFinderItemsToTrash(*src);
            } else {
                moveFinderItemToTrash(*src, dragFinderItemIdx_);
            }
            handled = true;
        } else if (src && src->kind == DeskWinKind::FinderHD) {
            if (target && target->kind == DeskWinKind::FinderFolder) {
                handled = moveHDItemIntoFolder(dragFinderItemIdx_, target->volumeIndex);
            } else if (target && target->kind == DeskWinKind::FinderHD && target->id == src->id) {
                int hit = hitTestFinderItem(*src, x - src->rect.left, y - src->rect.top);
                if (hit >= 0 && hit != dragFinderItemIdx_ && hit < static_cast<int>(hdItems_.size()) &&
                    hdItems_[static_cast<size_t>(hit)].folderId > 0) {
                    handled = moveHDItemIntoFolder(dragFinderItemIdx_, hdItems_[static_cast<size_t>(hit)].folderId);
                }
            } else if (!target) {
                for (size_t di = 0; di < desktopIcons_.size(); ++di) {
                    const auto& dic = desktopIcons_[di];
                    MacRect ir = {static_cast<int16_t>(dic.y), static_cast<int16_t>(dic.x - 10),
                                  static_cast<int16_t>(dic.y + 46), static_cast<int16_t>(dic.x + 42)};
                    if (dic.iconKind == 4 && dic.finderItem.folderId > 0 && ir.contains(x, y)) {
                        handled = moveHDItemIntoFolder(dragFinderItemIdx_, dic.finderItem.folderId);
                        break;
                    }
                }
                if (!handled && !overHDIcon) {
                    std::vector<int> indices;
                    if (selectedFinderItemCount(*src) > 1 && isFinderItemSelected(*src, dragFinderItemIdx_)) {
                        for (int idx = static_cast<int>(hdItems_.size()) - 1; idx >= 0; --idx) {
                            if (isFinderItemSelected(*src, idx)) indices.push_back(idx);
                        }
                    } else if (dragFinderItemIdx_ >= 0 && dragFinderItemIdx_ < static_cast<int>(hdItems_.size())) {
                        indices.push_back(dragFinderItemIdx_);
                    }
                    std::sort(indices.begin(), indices.end(), std::greater<int>());
                    int placed = 0;
                    for (int idx : indices) {
                        const auto& checkIt = hdItems_[static_cast<size_t>(idx)];
                        if (protectSystemFolder_ && (checkIt.name == "System Folder" || checkIt.actionId == "sysfolder")) {
                            showToast("The item 'System Folder' is protected by General Controls.");
                            if (onBeep) onBeep();
                            continue;
                        }
                        if (protectAppsFolder_ && (checkIt.name == "Applications" || checkIt.name == "Applications Folder")) {
                            showToast("The item '" + checkIt.name + "' is protected by General Controls.");
                            if (onBeep) onBeep();
                            continue;
                        }
                        HDItem moved = hdItems_[static_cast<size_t>(idx)];
                        hdItems_.erase(hdItems_.begin() + idx);
                        placeItemOnDesktop(std::move(moved), x - 16 + placed * 20, y - 16 + placed * 14,
                                           0, "Macintosh HD", -1);
                        placed++;
                    }
                    if (placed > 0) {
                        src->selectedItem = -1;
                        src->selectedItems.clear();
                        src->selectedAll = false;
                        showToast(placed == 1 ? "Moved item to Desktop." : ("Moved " + std::to_string(placed) + " items to Desktop."));
                        handled = true;
                    }
                }
            }
        } else if (src && src->kind == DeskWinKind::FinderVolume &&
                   src->volumeIndex >= 0 && src->volumeIndex < static_cast<int>(mountedVolumes_.size())) {
            if (overHDIcon) {
                handled = copyVolumeFileToHD(src->volumeIndex, dragFinderItemIdx_, 0);
            } else if (target && target->kind == DeskWinKind::FinderHD) {
                int hit = hitTestFinderItem(*target, x - target->rect.left, y - target->rect.top);
                int dest = (hit >= 0 && hit < static_cast<int>(hdItems_.size()) && hdItems_[static_cast<size_t>(hit)].folderId > 0)
                               ? hdItems_[static_cast<size_t>(hit)].folderId : 0;
                handled = copyVolumeFileToHD(src->volumeIndex, dragFinderItemIdx_, dest);
            } else if (target && target->kind == DeskWinKind::FinderFolder) {
                handled = copyVolumeFileToHD(src->volumeIndex, dragFinderItemIdx_, target->volumeIndex);
            } else if (!target) {
                for (size_t di = 0; di < desktopIcons_.size(); ++di) {
                    const auto& dic = desktopIcons_[di];
                    MacRect ir = {static_cast<int16_t>(dic.y), static_cast<int16_t>(dic.x - 10),
                                  static_cast<int16_t>(dic.y + 46), static_cast<int16_t>(dic.x + 42)};
                    if (dic.iconKind == 4 && dic.finderItem.folderId > 0 && ir.contains(x, y)) {
                        handled = copyVolumeFileToHD(src->volumeIndex, dragFinderItemIdx_, dic.finderItem.folderId);
                        break;
                    }
                }
                if (!handled) {
                    const auto& mv = mountedVolumes_[static_cast<size_t>(src->volumeIndex)];
                    if (dragFinderItemIdx_ >= 0 && dragFinderItemIdx_ < static_cast<int>(mv.files.size())) {
                        HDItem copied = makeHDItemFromVolumeFile(mv.files[static_cast<size_t>(dragFinderItemIdx_)]);
                        std::string nm = copied.name;
                        placeItemOnDesktop(std::move(copied), x - 16, y - 16, -2, mv.name, src->volumeIndex);
                        showToast("Copied '" + nm + "' to Desktop.");
                        handled = true;
                    }
                }
            }
        }
        (void)handled;
        dragFinderWinId_ = -1;
        dragFinderItemIdx_ = -1;
        dragFinderActive_ = false;
        needRedraw = true;
    } else {
        dragFinderWinId_ = -1;
        dragFinderItemIdx_ = -1;
        dragFinderActive_ = false;
    }

    // Nested user folder item drag: drop into Trash, Macintosh HD, another folder, folder icon, or Desktop
    if (folderDragWin_ >= 0) {
        if (folderDragActive_) {
            int srcFid = -1;
            std::string srcFolderTitle = "Folder";
            if (auto* sw = findWindowById(folderDragWin_)) {
                srcFid = sw->volumeIndex;
                srcFolderTitle = sw->title;
            }
            if (srcFid > 0) {
                const DeskWindow* target = nullptr;
                for (int i = static_cast<int>(windows_.size()) - 1; i >= 0; --i) {
                    const auto& cw = windows_[static_cast<size_t>(i)];
                    MacRect full = {static_cast<int16_t>(cw.rect.top - 19), cw.rect.left, cw.rect.bottom, cw.rect.right};
                    if (cw.visible && !cw.shaded && full.contains(x, y)) { target = &cw; break; }
                }
                if (isPointOverTrash(x, y)) {
                    moveFolderItemToTrash(srcFid, folderDragIdx_);
                } else if (isPointOverHDIcon(x, y)) {
                    moveFolderItemOut(srcFid, folderDragIdx_, 0);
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
                } else if (!target) {
                    auto* items = folderItems(srcFid);
                    if (items && folderDragIdx_ >= 0 && folderDragIdx_ < static_cast<int>(items->size())) {
                        HDItem moved = (*items)[static_cast<size_t>(folderDragIdx_)];
                        items->erase(items->begin() + folderDragIdx_);
                        std::string nm = moved.name;
                        placeItemOnDesktop(std::move(moved), x - 16, y - 16, srcFid, srcFolderTitle, -1);
                        showToast("Moved '" + nm + "' to Desktop.");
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
            } else if (desktopIcons_[dragIconIdx_].iconKind == 4) {
                const DeskWindow* target = nullptr;
                for (int i = static_cast<int>(windows_.size()) - 1; i >= 0; --i) {
                    const auto& cw = windows_[static_cast<size_t>(i)];
                    MacRect full = {static_cast<int16_t>(cw.rect.top - 19), cw.rect.left, cw.rect.bottom, cw.rect.right};
                    if (cw.visible && !cw.shaded && full.contains(x, y)) { target = &cw; break; }
                }
                bool consumed = false;
                if (isPointOverTrash(x, y)) {
                    consumed = moveDesktopItemToTrash(dragIconIdx_);
                } else if (isPointOverHDIcon(x, y)) {
                    consumed = moveDesktopItemToHD(dragIconIdx_, 0);
                } else if (target && target->kind == DeskWinKind::FinderHD) {
                    int hit = hitTestFinderItem(*target, x - target->rect.left, y - target->rect.top);
                    int dest = (hit >= 0 && hit < static_cast<int>(hdItems_.size()) &&
                                hdItems_[static_cast<size_t>(hit)].folderId > 0)
                                   ? hdItems_[static_cast<size_t>(hit)].folderId : 0;
                    consumed = moveDesktopItemToHD(dragIconIdx_, dest);
                } else if (target && target->kind == DeskWinKind::FinderFolder) {
                    consumed = moveDesktopItemToHD(dragIconIdx_, target->volumeIndex);
                } else if (!target) {
                    for (size_t di = 0; di < desktopIcons_.size(); ++di) {
                        if (static_cast<int>(di) == dragIconIdx_) continue;
                        const auto& dic = desktopIcons_[di];
                        MacRect ir = {static_cast<int16_t>(dic.y), static_cast<int16_t>(dic.x - 10),
                                      static_cast<int16_t>(dic.y + 46), static_cast<int16_t>(dic.x + 42)};
                        if (dic.iconKind == 4 && dic.finderItem.folderId > 0 && ir.contains(x, y)) {
                            consumed = moveDesktopItemToHD(dragIconIdx_, dic.finderItem.folderId);
                            break;
                        }
                    }
                }
                if (!consumed) {
                    MacPoint p = clampDesktopDropPos(dragIconOutlineX_, dragIconOutlineY_);
                    desktopIcons_[dragIconIdx_].x = p.h;
                    desktopIcons_[dragIconIdx_].y = p.v;
                }
                dragIconIdx_ = -1;
                dragIconOutlineActive_ = false;
                needRedraw = true;
            } else {
                int dropX = dragIconOutlineX_;
                int dropY = dragIconOutlineY_;
                if (viewSnapToGrid_) {
                    dropX = std::clamp(16 + ((dropX - 16 + 32) / 64) * 64, 16, std::max(16, qd_.screenWidth() - 48));
                    dropY = std::clamp(34 + ((dropY - 34 + 32) / 64) * 64, 34, std::max(34, qd_.screenHeight() - 60));
                }
                desktopIcons_[dragIconIdx_].x = dropX;
                desktopIcons_[dragIconIdx_].y = dropY;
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
    qtScrubDragging_ = false;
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
        if (!putAwaySelectedDesktopIcon()) putAwaySelectedTrash();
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
    if (cmd && (ascii == 'q' || ascii == 'Q')) {
        if (singleAppMode_ && onSingleAppExit) {
            onSingleAppExit();
            return;
        }
        showToast("Already in Finder (use Special -> Shut Down to quit).");
        render();
        return;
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
        } else if (ascii == '\t') {
            eraseSelected();
            std::string spaces(static_cast<size_t>(std::clamp(tabWidthSpaces_, 2, 8)), ' ');
            doc.insert(cursor, spaces);
            cursor += spaces.size();
            anchor = cursor;
        } else if (ascii >= 32 && ascii < 127) {
            eraseSelected();
            char outCh = static_cast<char>(ascii);
            if (smartQuotes_ && (ascii == '"' || ascii == '\'')) {
                bool open = (cursor == 0);
                if (!open) {
                    char prev = doc[cursor - 1];
                    open = (prev == ' ' || prev == '\n' || prev == '\t' || prev == '(' || prev == '[' || prev == '{');
                }
                if (ascii == '"') outCh = static_cast<char>(open ? 0xD2 : 0xD3);
                else outCh = static_cast<char>(open ? 0xD4 : 0xD5);
            }
            doc.insert(cursor, 1, outCh);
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
               tw->kind == DeskWinKind::AppleMenuOpt || tw->kind == DeskWinKind::EasyAccessCP ||
               tw->kind == DeskWinKind::WindowShadeCP || tw->kind == DeskWinKind::ModemCP ||
               tw->kind == DeskWinKind::TextCP || tw->kind == DeskWinKind::ShowClipboard ||
               tw->kind == DeskWinKind::PCExchangeCP || tw->kind == DeskWinKind::AppleTalkCP ||
               tw->kind == DeskWinKind::StartupDiskCP || tw->kind == DeskWinKind::UsersGroupsCP ||
               tw->kind == DeskWinKind::FileSharingMon || tw->kind == DeskWinKind::QuickTimeCP ||
               tw->kind == DeskWinKind::AboutMac || tw->kind == DeskWinKind::GetInfo ||
               tw->kind == DeskWinKind::FindFile || tw->kind == DeskWinKind::ControlPanel ||
               tw->kind == DeskWinKind::ExtensionsManager || tw->kind == DeskWinKind::AudioCDPlayer ||
               tw->kind == DeskWinKind::AlarmClock || tw->kind == DeskWinKind::Scrapbook ||
               tw->kind == DeskWinKind::Chooser || tw->kind == DeskWinKind::Calculator ||
               tw->kind == DeskWinKind::Puzzle || tw->kind == DeskWinKind::PrintMonitor ||
               tw->kind == DeskWinKind::EmptyTrashConfirm || tw->kind == DeskWinKind::RestartConfirm ||
               tw->kind == DeskWinKind::ShutDownConfirm || tw->kind == DeskWinKind::EraseDiskConfirm ||
               tw->kind == DeskWinKind::StickyCloseConfirm) {
        if (ascii == 27) closeWindow(tw->id);
    } else if (tw->kind == DeskWinKind::MoviePlayer) {
        handleMoviePlayerKey(ascii, macKeyCode);
    } else if (tw->kind == DeskWinKind::FontSuitcase) {
        if (macKeyCode == 0x7E || ascii == 30) setFontSuitcaseSelectedIndex(fontSuitcaseSel_ + 6);
        else if (macKeyCode == 0x7D || ascii == 31) setFontSuitcaseSelectedIndex(fontSuitcaseSel_ + 1);
        else if (ascii == 27) closeWindow(tw->id);
    } else if (tw->kind == DeskWinKind::DesktopPatterns) {
        handleDesktopPatternsKey(ascii, macKeyCode);
    } else if (tw->kind == DeskWinKind::KeyboardCP) {
        handleKeyboardPanelKey(ascii, macKeyCode);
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

namespace desk_internal {
void selectWordAtPos(const std::string& doc, size_t pos, size_t& outStart, size_t& outEnd) {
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
} // namespace desk_internal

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
        else if (viewShowLabel_ && gx >= 306) clicked = FinderSortCol::Label;
        else if (viewShowKind_ && gx >= 204) clicked = FinderSortCol::Kind;
        else if (viewShowSize_ && gx >= 148) clicked = FinderSortCol::Size;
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

void MacDesktop::handleWebBrowserClick(const DeskWindow& w, int lx, int ly, bool shift, bool dbl) {
    int vw = w.rect.width() - 16;
    int vh = w.rect.height() - 16;
    auto& web = tb_.webEngine();
    int throbLeft = vw - 40;

    // Row 1 (y=3..40): Back, Forward, Home, Reload, Images, Bookmarks, Find, Stop
    if (ly >= 2 && ly <= 42) {
        webUrlFocused_ = false;
        webFindFocused_ = false;
        if (lx >= 4 && lx <= 52 && 52 <= throbLeft - 4) { web.goBack(); webUrlInput_ = web.currentUrl(); webUrlCursor_ = webUrlSelAnchor_ = webUrlInput_.size(); }
        else if (lx >= 54 && lx <= 102 && 102 <= throbLeft - 4) { web.goForward(); webUrlInput_ = web.currentUrl(); webUrlCursor_ = webUrlSelAnchor_ = webUrlInput_.size(); }
        else if (lx >= 104 && lx <= 152 && 152 <= throbLeft - 4) { web.goHome(); webUrlInput_ = web.currentUrl(); webUrlCursor_ = webUrlSelAnchor_ = webUrlInput_.size(); }
        else if (lx >= 154 && lx <= 202 && 202 <= throbLeft - 4 && activeWebTab_ >= 0 &&
                 activeWebTab_ < static_cast<int>(webTabs_.size()) &&
                 !webTabs_[static_cast<size_t>(activeWebTab_)].customHtml.empty()) {
            const auto& gt = webTabs_[static_cast<size_t>(activeWebTab_)];
            web.loadHtml(gt.url, gt.customHtml, false);
            webUrlInput_ = gt.url;
            webUrlCursor_ = webUrlSelAnchor_ = webUrlInput_.size();
        }
        else if (lx >= 154 && lx <= 202 && 202 <= throbLeft - 4) {
            web.reload();
            webUrlInput_ = web.currentUrl();
            webUrlCursor_ = webUrlSelAnchor_ = webUrlInput_.size();
            showToast("Reloading " + webUrlInput_);
        }
        else if (lx >= 204 && lx <= 252 && 252 <= throbLeft - 4) { setWebLoadImages(!web.loadImages()); }
        else if (lx >= 254 && lx <= 312 && 312 <= throbLeft - 4) {
            webBookmarksOpen_ = !webBookmarksOpen_;
            webBookmarkHover_ = -1;
            webHistoryOpen_ = false;
        }
        else if (lx >= 314 && lx <= 362 && 362 <= throbLeft - 4) {
            webFindOpen_ = !webFindOpen_;
            if (webFindOpen_) {
                webFindFocused_ = true;
                webFindCursor_ = webFindSelAnchor_ = webFindInput_.size();
            } else {
                webFindFocused_ = false;
                webFindSelecting_ = false;
                web.clearFind();
            }
        }
        else if (lx >= 364 && lx <= 412 && 412 <= throbLeft - 4) {
            web.stopAllMedia();
            webThrobberPulseFrames_ = 0;
            webThrobberPhase_ = 0;
            webThrobberTickAccum_ = 0;
            dirty_ = true;
            showToast("Stopped.");
        }
        else if (vw >= 120 && lx >= throbLeft && lx <= vw - 4) {
            web.goHome();
            webUrlInput_ = web.currentUrl();
            webUrlCursor_ = webUrlSelAnchor_ = webUrlInput_.size();
        }
        return;
    }

    // Row 2 (y=44..67): URL box / Go button (full click-drag, double-click word select, triple-click select-all!)
    if (ly >= 44 && ly <= 67) {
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

            size_t hit = hitTestSingleLineField(webUrlInput_, lx, 70, webUrlViewStart_);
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

    // Row 3 (y=68..88): Slim Directory/Tools bar + right-aligned Up/Dn scroll pills
    if (ly >= 68 && ly <= 88) {
        webUrlFocused_ = false;
        webFindFocused_ = false;
        if (lx >= 4 && lx <= 56 && 56 <= vw - 60) {
            web.navigate("https://www.macintoshrepository.org/");
            webUrlInput_ = web.currentUrl();
            webUrlCursor_ = webUrlSelAnchor_ = webUrlInput_.size();
        } else if (lx >= 59 && lx <= 103 && 103 <= vw - 60) {
            web.navigate("about:jstest");
            webUrlInput_ = web.currentUrl();
            webUrlCursor_ = webUrlSelAnchor_ = webUrlInput_.size();
        } else if (lx >= 106 && lx <= 150 && 150 <= vw - 60) {
            web.setJsEnabled(!web.jsEnabled());
            web.reload();
        } else if (lx >= 153 && lx <= 197 && 197 <= vw - 60) {
            toggleWebReaderMode();
        } else if (lx >= 200 && lx <= 236 && 236 <= vw - 60) {
            addCurrentWebBookmark();
        } else if (lx >= 239 && lx <= 283 && 283 <= vw - 60) {
            noteWebHistoryVisit();
            webHistoryOpen_ = !webHistoryOpen_;
            webHistoryHover_ = -1;
            webBookmarksOpen_ = false;
        } else if (lx >= 286 && lx <= 322 && 322 <= vw - 60) {
            setWebDarkMode(!web.prefersDarkMode());
        } else if (lx >= 325 && lx <= 361 && 361 <= vw - 60) {
            openPrintDialog();
        } else if (lx >= vw - 54 && lx <= vw - 30) {
            web.scrollBy(-64);
        } else if (lx >= vw - 28 && lx <= vw - 4) {
            web.scrollBy(64);
        }
        return;
    }

    // Optional Row 4 Find-in-Page Bar (y = 89..111 when webFindOpen_)
    if (webFindOpen_) {
        if (ly >= 89 && ly <= 111) {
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
    int tabBarTop = webFindOpen_ ? 111 : 89;
    int tabBarBot = tabBarTop + 20;
    int vpTop = tabBarBot + 1;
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
    MacRect vp = {static_cast<int16_t>(vpTop), 2, static_cast<int16_t>(vh - 21), static_cast<int16_t>(vw - 2)};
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

void MacDesktop::handleSystemFolderClick(const DeskWindow& w, int lx, int ly, bool dbl) {
    int width = w.rect.width();
    int height = w.rect.height();
    if (height >= 200 && ly >= height - 88 && ly <= height - 70) {
        if (lx >= 10 && lx <= 66) { openTcpIp(); return; }
        if (lx >= 70 && lx <= 124) { openLabelsPanel(); return; }
        if (lx >= 128 && lx <= 190) { openNumbersPanel(); return; }
        if (lx >= 194 && lx <= 250) { openStartupItems(); return; }
        if (lx >= 254 && lx <= 308) { openEnergySaver(); return; }
        if (lx >= 312 && lx <= 368) { openSharingSetup(); return; }
        if (lx >= 372 && lx <= 434) { openDesktopPatterns(); return; }
        if (lx >= 438 && lx <= std::max(490, width - 10)) { openSpeechPanel(); return; }
    }
    if (height >= 200 && ly >= height - 66 && ly <= height - 48) {
        if (lx >= 10 && lx <= 114) { openAppleMenuOptions(); return; }
        if (lx >= 118 && lx <= 218) { openEasyAccessPanel(); return; }
        if (lx >= 222 && lx <= 326) { openWindowShadePanel(); return; }
        if (lx >= 330 && lx <= 396) { openFontSuitcase(); return; }
        if (lx >= 400 && lx <= std::max(490, width - 10)) { openMoviePlayer(); return; }
    }
    if (height >= 200 && ly >= height - 44 && ly <= height - 26) {
        if (lx >= 10 && lx <= 90) { openModemPanel(); return; }
        if (lx >= 94 && lx <= 152) { openTextPanel(); return; }
        if (lx >= 156 && lx <= 266) { openShowClipboard(); return; }
        if (lx >= 270 && lx <= 382) { openPCExchangePanel(); return; }
        if (lx >= 386 && lx <= std::max(490, width - 10)) { openAppleTalkPanel(); return; }
    }
    if (height >= 200 && ly >= height - 22 && ly <= height - 4) {
        if (lx >= 10 && lx <= 110) { openStartupDiskPanel(); return; }
        if (lx >= 114 && lx <= 228) { openUsersGroupsPanel(); return; }
        if (lx >= 232 && lx <= 322) { openFileSharingMonitor(); return; }
        if (lx >= 326 && lx <= 406) { openQuickTimeSettings(); return; }
        if (lx >= 410 && lx <= std::max(490, width - 10)) { openKeyboardPanel(); return; }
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
            auto extAppKind = [&](const std::string& aid) -> const char* {
                std::string low = toLowerCopy(aid);
                return (low.size() >= 4 && low.compare(low.size() - 4, 4, ".pef") == 0)
                    ? "PowerPC Application" : "Classic Mac Package";
            };
            t.kind = it.isAlias ? ("alias (" + it.aliasTargetName + ")")
                   : it.isFolder ? "Folder"
                   : (it.actionId.rfind("ppc:", 0) == 0) ? "PowerPC Application"
                   : (it.actionId.rfind("extapp:", 0) == 0) ? extAppKind(it.actionId)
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
                } else if (ic.iconKind == 4) {
                    const auto& fi = ic.finderItem;
                    t.isFolder = fi.isFolder;
                    t.iconType = fi.isFolder ? 5 : fi.iconType;
                    t.kind = fi.isFolder ? "folder"
                           : (fi.actionId.rfind("extapp:", 0) == 0 ? "PowerPC Application"
                           : (fi.iconType == 3 ? "68000 application"
                           : (fi.iconType == 2 ? "document" : "application")));
                    t.fileType = fi.fileType;
                    t.creator = fi.creator;
                    t.dataBytes = fi.sizeBytes;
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

bool MacDesktop::isPointOverHDIcon(int x, int y) const {
    for (const auto& ic : desktopIcons_) {
        if (ic.iconKind == 0) {
            MacRect ir = {static_cast<int16_t>(ic.y - 4), static_cast<int16_t>(ic.x - 12),
                          static_cast<int16_t>(ic.y + 48), static_cast<int16_t>(ic.x + 44)};
            if (ir.contains(x, y)) return true;
        }
    }
    return false;
}

MacPoint MacDesktop::clampDesktopDropPos(int x, int y) const {
    int px = std::clamp(x, 8, std::max(8, qd_.screenWidth() - 40));
    int py = std::clamp(y, 26, std::max(26, qd_.screenHeight() - 48));
    if (viewSnapToGrid_) {
        px = std::clamp(16 + ((px - 16 + 32) / 64) * 64, 16, std::max(16, qd_.screenWidth() - 48));
        py = std::clamp(34 + ((py - 34 + 32) / 64) * 64, 34, std::max(34, qd_.screenHeight() - 60));
    }
    return {static_cast<int16_t>(py), static_cast<int16_t>(px)};
}

MacDesktop::HDItem MacDesktop::makeHDItemFromVolumeFile(const MacFileRecord& f) const {
    HDItem it;
    size_t sl = f.name.find_last_of("/:");
    it.name = (sl == std::string::npos) ? f.name : f.name.substr(sl + 1);
    it.isFolder = f.isFolder;
    it.fileType = f.fileType;
    it.creator = f.creator;
    it.sizeBytes = static_cast<uint32_t>(f.dataFork.size() + f.resourceFork.size());
    it.iconType = f.isFolder ? 5 : ((f.executable || f.fileType == fourCC("APPL")) ? 3 : 2);
    it.actionId = "volcopy";
    it.userCreated = true;
    it.hasCopiedFile = true;
    it.copiedFile = f;
    return it;
}

void MacDesktop::placeItemOnDesktop(HDItem item, int x, int y, int origFolderId,
                                    const std::string& origWhere, int origVolIdx) {
    MacPoint p = clampDesktopDropPos(x, y);
    for (auto& other : desktopIcons_) other.selected = false;
    DesktopIcon ic;
    ic.label = item.name;
    ic.x = p.h;
    ic.y = p.v;
    ic.iconKind = 4;
    ic.selected = true;
    ic.finderItem = std::move(item);
    ic.origFolderId = origFolderId;
    ic.origVolIdx = origVolIdx;
    ic.origWhere = origWhere.empty() ? "Macintosh HD" : origWhere;
    desktopIcons_.push_back(std::move(ic));
    dirty_ = true;
}

bool MacDesktop::moveDesktopItemToTrash(int iconIdx) {
    if (iconIdx < 0 || iconIdx >= static_cast<int>(desktopIcons_.size())) return false;
    const auto& ic = desktopIcons_[static_cast<size_t>(iconIdx)];
    if (ic.iconKind != 4) return false;
    const auto& fi = ic.finderItem;
    if (protectSystemFolder_ && (fi.name == "System Folder" || fi.actionId == "sysfolder")) {
        showToast("The item 'System Folder' is protected by General Controls and cannot be moved to the Trash.");
        if (onBeep) onBeep();
        return false;
    }
    if (protectAppsFolder_ && (fi.name == "Applications" || fi.name == "Applications Folder")) {
        showToast("The item '" + fi.name + "' is protected by General Controls and cannot be moved to the Trash.");
        if (onBeep) onBeep();
        return false;
    }
    if (itemLocked(metaKeyForDesktopIcon(iconIdx))) {
        showToast("Cannot move locked item '" + fi.name + "' to the Trash.");
        if (onBeep) onBeep();
        return false;
    }
    TrashedItem ti;
    ti.name = fi.name;
    ti.iconType = fi.isFolder ? 5 : fi.iconType;
    ti.actionId = fi.actionId;
    ti.fileType = fi.fileType;
    ti.creator = fi.creator;
    ti.sizeBytes = fi.sizeBytes;
    ti.isFolder = fi.isFolder;
    ti.origWhere = "Desktop";
    ti.origVolIdx = -1;
    if (fi.hasCopiedFile) ti.fileRecord = fi.copiedFile;
    trashItems_.push_back(std::move(ti));
    std::string movedName = fi.name;
    desktopIcons_.erase(desktopIcons_.begin() + iconIdx);
    showToast("Moved '" + movedName + "' to the Trash.");
    dirty_ = true;
    return true;
}

bool MacDesktop::moveDesktopItemToHD(int iconIdx, int destFolderId) {
    if (iconIdx < 0 || iconIdx >= static_cast<int>(desktopIcons_.size())) return false;
    auto& ic = desktopIcons_[static_cast<size_t>(iconIdx)];
    if (ic.iconKind != 4) return false;
    if (destFolderId > 0 && ic.finderItem.folderId == destFolderId) return false;
    HDItem it = std::move(ic.finderItem);
    std::string movedName = it.name;
    desktopIcons_.erase(desktopIcons_.begin() + iconIdx);
    if (destFolderId > 0) {
        if (auto* list = folderItems(destFolderId)) {
            list->push_back(std::move(it));
            showToast("Moved '" + movedName + "' into folder.");
            dirty_ = true;
            return true;
        }
    }
    hdItems_.push_back(std::move(it));
    showToast("Moved '" + movedName + "' to Macintosh HD.");
    dirty_ = true;
    return true;
}

bool MacDesktop::copyVolumeFileToHD(int volIdx, int fileIdx, int destFolderId) {
    if (volIdx < 0 || volIdx >= static_cast<int>(mountedVolumes_.size())) return false;
    const auto& mv = mountedVolumes_[static_cast<size_t>(volIdx)];
    if (fileIdx < 0 || fileIdx >= static_cast<int>(mv.files.size())) return false;
    HDItem copied = makeHDItemFromVolumeFile(mv.files[static_cast<size_t>(fileIdx)]);
    std::string nm = copied.name;
    if (destFolderId > 0) {
        if (auto* list = folderItems(destFolderId)) {
            list->push_back(std::move(copied));
            showToast("Copied '" + nm + "' into folder.");
            dirty_ = true;
            return true;
        }
    }
    hdItems_.push_back(std::move(copied));
    showToast("Copied '" + nm + "' to Macintosh HD.");
    dirty_ = true;
    return true;
}

bool MacDesktop::putAwaySelectedDesktopIcon() {
    for (size_t i = 0; i < desktopIcons_.size(); ++i) {
        if (!desktopIcons_[i].selected) continue;
        if (desktopIcons_[i].iconKind == 4) {
            int dest = (desktopIcons_[i].origFolderId > 0 && folderItems(desktopIcons_[i].origFolderId))
                           ? desktopIcons_[i].origFolderId : 0;
            std::string nm = desktopIcons_[i].label;
            std::string where = desktopIcons_[i].origWhere.empty() ? "Macintosh HD" : desktopIcons_[i].origWhere;
            bool ok = moveDesktopItemToHD(static_cast<int>(i), dest);
            if (ok) showToast("Put Away '" + nm + "' to " + (dest > 0 ? where : "Macintosh HD") + ".");
            return ok;
        }
    }
    return false;
}

bool MacDesktop::moveFinderItemToTrash(DeskWindow& w, int itemIdx) {
    if (w.kind == DeskWinKind::FinderHD && itemIdx >= 0 && itemIdx < static_cast<int>(hdItems_.size())) {
        const auto& checkIt = hdItems_[static_cast<size_t>(itemIdx)];
        if (protectSystemFolder_ && (checkIt.name == "System Folder" || checkIt.actionId == "sysfolder")) {
            showToast("The item 'System Folder' is protected by General Controls and cannot be moved to the Trash.");
            if (onBeep) onBeep();
            return false;
        }
        if (protectAppsFolder_ && (checkIt.name == "Applications" || checkIt.name == "Applications Folder")) {
            showToast("The item '" + checkIt.name + "' is protected by General Controls and cannot be moved to the Trash.");
            if (onBeep) onBeep();
            return false;
        }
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
        const auto& checkF = mv.files[static_cast<size_t>(itemIdx)];
        if (protectSystemFolder_ && checkF.isFolder && checkF.name == "System Folder") {
            showToast("The item 'System Folder' is protected by General Controls and cannot be moved to the Trash.");
            if (onBeep) onBeep();
            return false;
        }
        if (protectAppsFolder_ && checkF.isFolder &&
            (checkF.name == "Applications" || checkF.name == "Applications Folder")) {
            showToast("The item '" + checkF.name + "' is protected by General Controls and cannot be moved to the Trash.");
            if (onBeep) onBeep();
            return false;
        }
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
        } else if (ic.iconKind == 4) {
            if (ic.finderItem.isFolder && ic.finderItem.folderId > 0) {
                openUserFolderById(ic.finderItem.folderId, ic.finderItem.name);
            } else {
                launchHDItem(ic.finderItem);
            }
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
        pageSize = std::max(40, (vh - 21) - (webFindOpen_ ? 132 : 110));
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
            auto extAppKind = [&](const std::string& aid) -> const char* {
                std::string low = toLowerCopy(aid);
                return (low.size() >= 4 && low.compare(low.size() - 4, 4, ".pef") == 0)
                    ? "PowerPC Application" : "Classic Mac Package";
            };
            r.kindLabel = it.isAlias ? "alias"
                        : it.isFolder ? "Folder"
                        : (it.actionId.rfind("ppc:", 0) == 0) ? "PowerPC Application"
                        : (it.actionId.rfind("extapp:", 0) == 0) ? extAppKind(it.actionId)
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

void MacDesktop::performRestartWithChime() {
    shutDownScreen_ = false;
    if (playBootChime_) {
        if (auto* aud = tb_.audio()) {
            aud->playStartupChime();
        }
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
    int left = std::clamp<int>(wb->rect.left + 254, 4, std::max(4, qd_.screenWidth() - popW - 4));
    int top = wb->rect.top + 41;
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
    int left = std::clamp<int>(wb->rect.left + 239, 4, std::max(4, qd_.screenWidth() - popW - 4));
    int top = wb->rect.top + 87;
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

int MacDesktop::finderItemModDays(const std::string& name) { return finderModDays(name); }
std::string MacDesktop::finderItemModDate(const std::string& name) { return finderModDateString(name); }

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
} // namespace mac
