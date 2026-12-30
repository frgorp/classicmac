#include "mac_vfs.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <unordered_set>

namespace mac {

namespace {

uint32_t nowMacSeconds() {
    std::time_t t = std::time(nullptr);
    if (t < 0) t = 0;
    return static_cast<uint32_t>(t) + 2082844800u;
}

bool macNameEq(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

std::string sanitizeHostFilename(const std::string& name) {
    std::string out;
    out.reserve(name.size());
    for (char c : name) {
        if (c == '/' || c == '\\' || c == ':' || c == '\0' ||
            c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') {
            out.push_back('_');
        } else {
            out.push_back(c);
        }
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '.')) out.pop_back();
    return out.empty() ? "unnamed" : out;
}

} // namespace

MacVFS::MacVFS() {
    reset();
}

void MacVFS::reset() {
    nodes_.clear();
    wds_.clear();
    openFiles_.clear();
    openResFiles_.clear();

    nextNodeId_ = 100;
    nextWdRefNum_ = -32764;
    nextFileRefNum_ = 10;
    appDirID_ = APP_DIR_ID;
    appNodeID_ = 0;
    curVRefNum_ = APP_WD_REFNUM;
    curDirID_ = APP_DIR_ID;
    curResFile_ = APP_RES_REFNUM;
    resErr_ = noErr;

    // Standard Classic Mac OS 7.5.5 virtual volume directory tree
    addDirNode(1, volumeName_, ROOT_DIR_ID);
    addDirNode(ROOT_DIR_ID, "System Folder", SYS_DIR_ID);
    addDirNode(SYS_DIR_ID, "Preferences", PREFS_DIR_ID);
    addDirNode(ROOT_DIR_ID, "Temporary Items", TEMP_DIR_ID);
    addDirNode(ROOT_DIR_ID, "Trash", TRASH_DIR_ID);
    addDirNode(ROOT_DIR_ID, "Desktop Folder", DESKTOP_DIR_ID);
    addDirNode(SYS_DIR_ID, "Fonts", FONTS_DIR_ID);
    addDirNode(SYS_DIR_ID, "Extensions", EXT_DIR_ID);
    addDirNode(SYS_DIR_ID, "Control Panels", CTRL_DIR_ID);
    addDirNode(SYS_DIR_ID, "Apple Menu Items");
    addDirNode(SYS_DIR_ID, "Startup Items");
    addDirNode(SYS_DIR_ID, "Shutdown Items");
    addDirNode(SYS_DIR_ID, "PrintMonitor Documents");
    addDirNode(SYS_DIR_ID, "Application Support");
    addDirNode(SYS_DIR_ID, "Contextual Menu Items");
    addDirNode(ROOT_DIR_ID, "Applications", APP_DIR_ID);

    // Built-in Mac OS 7.5.5 System file (refNum = 1) at the bottom of the Resource Manager search chain
    {
        VfsNode sysNode;
        sysNode.id = SYS_FILE_NODE_ID;
        sysNode.parentId = SYS_DIR_ID;
        sysNode.name = "System";
        sysNode.isDir = false;
        sysNode.fileType = fourCC("zsys");
        sysNode.creator = fourCC("MACS");
        sysNode.locked = true;
        nodes_[SYS_FILE_NODE_ID] = std::move(sysNode);

        OpenResFile sysRf;
        sysRf.refNum = SYS_RES_REFNUM;
        sysRf.nodeId = SYS_FILE_NODE_ID;
        sysRf.fork = buildSystemResourceFork();
        sysRf.dirty = false;
        sysRf.attrs = 0x0080u; // mapReadOnly
        openResFiles_.push_back(std::move(sysRf));

        OpenFile sysFcb;
        sysFcb.refNum = SYS_RES_REFNUM;
        sysFcb.nodeId = SYS_FILE_NODE_ID;
        sysFcb.isResFork = true;
        sysFcb.perm = 1; // fsRdPerm
        sysFcb.pos = 0;
        openFiles_.push_back(sysFcb);
        curResFile_ = SYS_RES_REFNUM;
    }

    // Pre-populated Working Directories (matches _SysEnvirons sysVRefNum and default app dir)
    wds_.push_back({SYS_WD_REFNUM, DEFAULT_VREFNUM, SYS_DIR_ID, fourCC("ERIK")});
    wds_.push_back({APP_WD_REFNUM, DEFAULT_VREFNUM, APP_DIR_ID, fourCC("APPL")});
    wds_.push_back({PREFS_WD_REFNUM, DEFAULT_VREFNUM, PREFS_DIR_ID, fourCC("PREF")});

    loadPersistedPrefsIfEnabled();
}

ResourceFork MacVFS::buildSystemResourceFork() {
    ResourceFork rf;

    auto push16 = [](std::vector<uint8_t>& v, uint16_t w) {
        v.push_back(static_cast<uint8_t>((w >> 8) & 0xFFu));
        v.push_back(static_cast<uint8_t>(w & 0xFFu));
    };
    auto push32 = [&](std::vector<uint8_t>& v, uint32_t d) {
        push16(v, static_cast<uint16_t>((d >> 16) & 0xFFFFu));
        push16(v, static_cast<uint16_t>(d & 0xFFFFu));
    };

    // 1. Standard System 7.5.5 CURS 1..4 (I-Beam, Cross, Plus, Watch — 68 bytes each)
    auto makeCurs = [&](const uint16_t data[16], const uint16_t mask[16], int16_t hotV, int16_t hotH) {
        std::vector<uint8_t> b;
        b.reserve(68);
        for (int i = 0; i < 16; ++i) push16(b, data[i]);
        for (int i = 0; i < 16; ++i) push16(b, mask[i]);
        push16(b, static_cast<uint16_t>(hotV));
        push16(b, static_cast<uint16_t>(hotH));
        return b;
    };
    static const uint16_t kIBeamD[16] = {
        0x39C0,0x0800,0x0800,0x0800,0x0800,0x0800,0x0800,0x0800,
        0x0800,0x0800,0x0800,0x0800,0x0800,0x0800,0x39C0,0x0000
    };
    static const uint16_t kIBeamM[16] = {
        0x39C0,0x1C00,0x0800,0x0800,0x0800,0x0800,0x0800,0x0800,
        0x0800,0x0800,0x0800,0x0800,0x0800,0x1C00,0x39C0,0x0000
    };
    static const uint16_t kCrossD[16] = {
        0x0400,0x0400,0x0400,0x0400,0x0400,0xFFE0,0x0400,0x0400,
        0x0400,0x0400,0x0400,0x0000,0x0000,0x0000,0x0000,0x0000
    };
    static const uint16_t kCrossM[16] = {
        0x0E00,0x0E00,0x0E00,0x0E00,0xFFF0,0xFFF0,0xFFF0,0x0E00,
        0x0E00,0x0E00,0x0E00,0x0000,0x0000,0x0000,0x0000,0x0000
    };
    static const uint16_t kPlusD[16] = {
        0x07E0,0x0420,0x0420,0x0420,0xFC3F,0x8001,0x8001,0x8001,
        0x8001,0xFC3F,0x0420,0x0420,0x0420,0x07E0,0x0000,0x0000
    };
    static const uint16_t kPlusM[16] = {
        0x07E0,0x07E0,0x07E0,0x07E0,0xFFFF,0xFFFF,0xFFFF,0xFFFF,
        0xFFFF,0xFFFF,0x07E0,0x07E0,0x07E0,0x07E0,0x0000,0x0000
    };
    static const uint16_t kWatchD[16] = {
        0x3F00,0x3F00,0x3F00,0x4080,0x8440,0x8440,0x8460,0x9C60,
        0x8040,0x8040,0x4080,0x3F00,0x3F00,0x3F00,0x0000,0x0000
    };
    static const uint16_t kWatchM[16] = {
        0x3F00,0x3F00,0x7F80,0xFFC0,0xFFC0,0xFFC0,0xFFE0,0xFFE0,
        0xFFC0,0xFFC0,0x7F80,0x3F00,0x3F00,0x3F00,0x0000,0x0000
    };
    rf.addResource(fourCC("CURS"), 1, makeCurs(kIBeamD, kIBeamM, 7, 4), "iBeamCursor");
    rf.addResource(fourCC("CURS"), 2, makeCurs(kCrossD, kCrossM, 5, 5), "crossCursor");
    rf.addResource(fourCC("CURS"), 3, makeCurs(kPlusD,  kPlusM,  7, 7), "plusCursor");
    rf.addResource(fourCC("CURS"), 4, makeCurs(kWatchD, kWatchM, 7, 5), "watchCursor");

    // 2. Classic Mac System 7.5.5 PAT# 0 (38 authentic QuickDraw 8x8 patterns)
    static const uint8_t kSysPatterns[38][8] = {
        {0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF}, // 1: Black
        {0xDD,0xFF,0x77,0xFF,0xDD,0xFF,0x77,0xFF}, // 2: Very Dark Gray
        {0x77,0xDD,0x77,0xDD,0x77,0xDD,0x77,0xDD}, // 3: Dark Gray
        {0xAA,0x55,0xAA,0x55,0xAA,0x55,0xAA,0x55}, // 4: Gray
        {0x55,0xFF,0x55,0xFF,0x55,0xFF,0x55,0xFF}, // 5: Dense Horizontal
        {0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA}, // 6: Vertical Stripes
        {0xEE,0xDD,0xBB,0x77,0xEE,0xDD,0xBB,0x77}, // 7: Dark Diagonal
        {0x88,0x88,0x88,0x88,0x88,0x88,0x88,0x88}, // 8: Wide Vertical
        {0xB1,0x30,0x03,0x1B,0xD8,0xC0,0x0C,0x8D}, // 9: Herringbone
        {0x80,0x10,0x02,0x20,0x01,0x08,0x40,0x04}, // 10: Random Dots
        {0xFF,0x88,0x88,0x88,0xFF,0x88,0x88,0x88}, // 11: Grid
        {0xFF,0x80,0x80,0x80,0xFF,0x08,0x08,0x08}, // 12: Bricks
        {0x80,0x00,0x00,0x00,0x00,0x00,0x00,0x00}, // 13: Sparse Dot
        {0x80,0x40,0x20,0x00,0x02,0x04,0x08,0x00}, // 14: Broken Diagonal
        {0x82,0x44,0x39,0x44,0x82,0x01,0x01,0x01}, // 15: Scales
        {0xF8,0x74,0x22,0x47,0x8F,0x17,0x22,0x71}, // 16: Basket Weave
        {0x55,0xA0,0x40,0x40,0x55,0x0A,0x04,0x04}, // 17: Shingles
        {0x20,0x50,0x88,0x88,0x88,0x88,0x05,0x02}, // 18: Roof Tiles
        {0xBF,0x00,0xBF,0xBF,0xB0,0xB0,0xB0,0xB0}, // 19: Blocks
        {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}, // 20: White
        {0x80,0x00,0x08,0x00,0x80,0x00,0x08,0x00}, // 21: Very Light Gray
        {0x88,0x00,0x22,0x00,0x88,0x00,0x22,0x00}, // 22: Light Gray
        {0x88,0x22,0x88,0x22,0x88,0x22,0x88,0x22}, // 23: Medium Light Gray
        {0xAA,0x00,0xAA,0x00,0xAA,0x00,0xAA,0x00}, // 24: Dotted Rows
        {0xFF,0x00,0xFF,0x00,0xFF,0x00,0xFF,0x00}, // 25: Horizontal Stripes
        {0x11,0x22,0x44,0x88,0x11,0x22,0x44,0x88}, // 26: Diagonal Right
        {0xFF,0x00,0x00,0x00,0xFF,0x00,0x00,0x00}, // 27: Wide Horizontal
        {0x01,0x02,0x04,0x08,0x10,0x20,0x40,0x80}, // 28: Thin Diagonal
        {0xAA,0x00,0x80,0x00,0x88,0x00,0x80,0x00}, // 29: Crosshatch Light
        {0xFF,0x80,0x80,0x80,0x80,0x80,0x80,0x80}, // 30: Large Grid
        {0x08,0x1C,0x22,0xC1,0x80,0x01,0x02,0x04}, // 31: Diamonds
        {0x88,0x14,0x22,0x41,0x88,0x00,0xAA,0x00}, // 32: Zigzag
        {0x40,0xA0,0x00,0x00,0x04,0x0A,0x00,0x00}, // 33: Stars
        {0x03,0x84,0x48,0x30,0x0C,0x02,0x01,0x01}, // 34: Waves
        {0x80,0x80,0x41,0x3E,0x08,0x08,0x14,0xE3}, // 35: Fish Scales
        {0x10,0x20,0x54,0xAA,0xFF,0x02,0x04,0x08}, // 36: Trellis
        {0x77,0x89,0x8F,0x8F,0x77,0x98,0xF8,0xF8}, // 37: Pebbles
        {0x00,0x08,0x14,0x2A,0x55,0x2A,0x14,0x08}  // 38: Checkered Diamonds
    };
    {
        std::vector<uint8_t> patList;
        patList.reserve(2 + 38 * 8);
        push16(patList, 38);
        for (int i = 0; i < 38; ++i) {
            patList.insert(patList.end(), kSysPatterns[i], kSysPatterns[i] + 8);
        }
        rf.addResource(fourCC("PAT#"), 0, patList, "SystemPatterns");
    }

    // 3. Authentic 32x32 1-bit System 7.5.5 Alert Icons: ICON 0 (Stop), ICON 1 (Note), ICON 2 (Caution)
    auto makeIcon32 = [&](const char* const rows[32]) {
        std::vector<uint8_t> bits(128, 0);
        for (int y = 0; y < 32; ++y) {
            for (int x = 0; x < 32 && rows[y][x]; ++x) {
                if (rows[y][x] == '#') {
                    bits[static_cast<size_t>(y * 4 + (x >> 3))] |= static_cast<uint8_t>(0x80u >> (x & 7));
                }
            }
        }
        return bits;
    };
    static const char* const kStopIcon[32] = {
        "         ##############         ",
        "        ################        ",
        "       ##..............##       ",
        "      ##..############..##      ",
        "     ##..##############..##     ",
        "    ##..####..##..######..##    ",
        "   ##..###..##..##..#####..##   ",
        "  ##..####..##..##..######..##  ",
        " ##..###..#..#..#..#..#####..## ",
        "##..####..#..#..#..#..######..##",
        "##..####..#..#..#..#..######..##",
        "##..####..#..#..#..#..######..##",
        "##..####..#..#..#..#..#..###..##",
        "##..####..#..#..#..#..#..###..##",
        "##..####..............#..###..##",
        "##..####...............#####..##",
        "##..####...............#####..##",
        "##..####...............#####..##",
        "##..####..............######..##",
        "##..#####............#######..##",
        "##..######..........########..##",
        "##..#######........#########..##",
        "##..########......##########..##",
        " ##..########....##########..## ",
        "  ##..####################..##  ",
        "   ##..##################..##   ",
        "    ##..################..##    ",
        "     ##..##############..##     ",
        "      ##..############..##      ",
        "       ##..............##       ",
        "        ################        ",
        "         ##############         "
    };
    static const char* const kNoteIcon[32] = {
        "         ################       ",
        "       ##................##     ",
        "      #....................#    ",
        "     #....##############....#   ",
        "     #......................#   ",
        "     #....############......#   ",
        "     #......................#   ",
        "     #....##########........#   ",
        "      #....................#    ",
        "       ##......############     ",
        "         #....#                 ",
        "   ######.#..#                  ",
        "  #........##                   ",
        "  #..####....####..#            ",
        "  #..#..#....#..#..#            ",
        "  #..#..#....#..#..#            ",
        "  #................#            ",
        "  #.......##.......#            ",
        "  #.......##.......#            ",
        "  #......###.......#            ",
        "  #................#            ",
        "  #....#......#....#            ",
        "  #.....######.....#            ",
        "  #................#            ",
        "  #................#            ",
        "   ################             ",
        "    #............#              ",
        "    #....####....#              ",
        "    #............#              ",
        "     ############               ",
        "                                ",
        "                                "
    };
    static const char* const kCautionIcon[32] = {
        "               ##               ",
        "              ####              ",
        "             ##..##             ",
        "            ##....##            ",
        "            ##....##            ",
        "           ##......##           ",
        "          ##........##          ",
        "          ##........##          ",
        "         ##....##....##         ",
        "        ##....####....##        ",
        "        ##....####....##        ",
        "       ##.....####.....##       ",
        "      ##......####......##      ",
        "      ##......####......##      ",
        "     ##.......####.......##     ",
        "    ##........####........##    ",
        "    ##........####........##    ",
        "   ##..........##..........##   ",
        "  ##...........##...........##  ",
        "  ##...........##...........##  ",
        " ##..........................## ",
        " ##............##............## ",
        "##............####............##",
        "##............####............##",
        "##.............##.............##",
        "##............................##",
        "##............................##",
        " ##..........................## ",
        "  ############################  ",
        "   ##########################   ",
        "                                ",
        "                                "
    };
    rf.addResource(fourCC("ICON"), 0, makeIcon32(kStopIcon),    "stopIcon");
    rf.addResource(fourCC("ICON"), 1, makeIcon32(kNoteIcon),    "noteIcon");
    rf.addResource(fourCC("ICON"), 2, makeIcon32(kCautionIcon), "cautionIcon");

    // 4. STR# -16395 (System 7.5.5 standard Finder/System strings)
    {
        static const char* const kSysStrings[] = {
            "Macintosh HD", "System Folder", "Preferences", "Application",
            "Document", "Untitled", "OK", "Cancel"
        };
        std::vector<uint8_t> strList;
        push16(strList, static_cast<uint16_t>(sizeof(kSysStrings) / sizeof(kSysStrings[0])));
        for (const char* s : kSysStrings) {
            size_t len = std::strlen(s);
            strList.push_back(static_cast<uint8_t>(len));
            strList.insert(strList.end(), s, s + len);
        }
        rf.addResource(fourCC("STR#"), static_cast<int16_t>(-16395), strList, "SystemStrings");
    }

    // 5. Authentic Apple System Color Tables: clut 1 (2-color), clut 4 (16-color), clut 8 (256-color)
    auto addClutEntry = [&](std::vector<uint8_t>& v, uint16_t idx, uint8_t r, uint8_t g, uint8_t b) {
        push16(v, idx);
        push16(v, static_cast<uint16_t>(r) * 0x0101u);
        push16(v, static_cast<uint16_t>(g) * 0x0101u);
        push16(v, static_cast<uint16_t>(b) * 0x0101u);
    };
    {
        // clut 1 (2 entries: white, black)
        std::vector<uint8_t> c1;
        c1.reserve(8 + 2 * 8);
        push32(c1, 1); push16(c1, 0); push16(c1, 1);
        addClutEntry(c1, 0, 0xFF, 0xFF, 0xFF);
        addClutEntry(c1, 1, 0x00, 0x00, 0x00);
        rf.addResource(fourCC("clut"), 1, c1, "SystemCLUT1");
    }
    {
        // clut 4 (16 entries: Apple Standard 4-bit Mac II palette)
        static const uint8_t kClut4[16][3] = {
            {0xFF,0xFF,0xFF}, {0xFC,0xF3,0x05}, {0xFF,0x64,0x02}, {0xDD,0x08,0x06},
            {0xF2,0x08,0x84}, {0x46,0x00,0xA5}, {0x00,0x00,0xD4}, {0x02,0xAB,0xEA},
            {0x1F,0xB7,0x14}, {0x00,0x64,0x11}, {0x56,0x2C,0x05}, {0x90,0x71,0x3A},
            {0xC0,0xC0,0xC0}, {0x80,0x80,0x80}, {0x40,0x40,0x40}, {0x00,0x00,0x00}
        };
        std::vector<uint8_t> c4;
        c4.reserve(8 + 16 * 8);
        push32(c4, 4); push16(c4, 0); push16(c4, 15);
        for (uint16_t i = 0; i < 16; ++i) addClutEntry(c4, i, kClut4[i][0], kClut4[i][1], kClut4[i][2]);
        rf.addResource(fourCC("clut"), 4, c4, "SystemCLUT4");
    }
    {
        // clut 8 (256 entries: Apple Standard 8-bit System CLUT matching Memory::initDefaultSystemClut)
        std::vector<uint8_t> c8;
        c8.reserve(8 + 256 * 8);
        push32(c8, 8); push16(c8, 0); push16(c8, 255);
        static const uint8_t kCube[6] = {0xFF, 0xCC, 0x99, 0x66, 0x33, 0x00};
        uint16_t idx = 0;
        for (int r = 0; r < 6; ++r) {
            for (int g = 0; g < 6; ++g) {
                for (int b = 0; b < 6; ++b) {
                    if (r == 5 && g == 5 && b == 5) continue; // black is at 255
                    addClutEntry(c8, idx++, kCube[r], kCube[g], kCube[b]);
                }
            }
        }
        static const uint8_t kRamp[10] = {0xEE, 0xDD, 0xBB, 0xAA, 0x88, 0x77, 0x55, 0x44, 0x22, 0x11};
        for (int i = 0; i < 10; ++i) addClutEntry(c8, static_cast<uint16_t>(215 + i), kRamp[i], 0, 0);
        for (int i = 0; i < 10; ++i) addClutEntry(c8, static_cast<uint16_t>(225 + i), 0, kRamp[i], 0);
        for (int i = 0; i < 10; ++i) addClutEntry(c8, static_cast<uint16_t>(235 + i), 0, 0, kRamp[i]);
        for (int i = 0; i < 10; ++i) addClutEntry(c8, static_cast<uint16_t>(245 + i), kRamp[i], kRamp[i], kRamp[i]);
        addClutEntry(c8, 255, 0, 0, 0);
        rf.addResource(fourCC("clut"), 8, c8, "SystemCLUT8");
    }

    return rf;
}

void MacVFS::setHostPersistDir(const std::string& dirPath) {
    hostPersistDir_ = dirPath;
    if (!hostPersistDir_.empty()) {
        loadPersistedPrefsIfEnabled();
    }
}

int32_t MacVFS::addDirNode(int32_t parentId, const std::string& name, int32_t forcedId) {
    int32_t id = (forcedId > 0) ? forcedId : nextNodeId_++;
    uint32_t now = nowMacSeconds();
    VfsNode node;
    node.id = id;
    node.parentId = parentId;
    node.name = name;
    node.isDir = true;
    node.createDate = now;
    node.modDate = now;
    nodes_[id] = std::move(node);
    if (VfsNode* parent = findNodeById(parentId)) {
        parent->modDate = now;
    }
    return id;
}

MacVFS::VfsNode* MacVFS::findNodeById(int32_t id) {
    auto it = nodes_.find(id);
    return (it != nodes_.end()) ? &it->second : nullptr;
}

const MacVFS::VfsNode* MacVFS::findNodeById(int32_t id) const {
    auto it = nodes_.find(id);
    return (it != nodes_.end()) ? &it->second : nullptr;
}

MacVFS::VfsNode* MacVFS::findChild(int32_t parentId, const std::string& name) {
    for (auto& [id, node] : nodes_) {
        if (node.parentId == parentId && macNameEq(node.name, name)) {
            return &node;
        }
    }
    return nullptr;
}

const MacVFS::VfsNode* MacVFS::findChild(int32_t parentId, const std::string& name) const {
    for (const auto& [id, node] : nodes_) {
        if (node.parentId == parentId && macNameEq(node.name, name)) {
            return &node;
        }
    }
    return nullptr;
}

std::vector<const MacVFS::VfsNode*> MacVFS::listChildren(int32_t parentId) const {
    std::vector<const VfsNode*> out;
    for (const auto& [id, node] : nodes_) {
        if (node.parentId == parentId) out.push_back(&node);
    }
    std::sort(out.begin(), out.end(), [](const VfsNode* a, const VfsNode* b) {
        return a->id < b->id;
    });
    return out;
}

int32_t MacVFS::ensureSubdirChain(int32_t baseDirId, const std::string& slashPath, std::string& outLeafName) {
    int32_t dirId = baseDirId;
    size_t start = 0;
    while (start < slashPath.size()) {
        size_t sep = slashPath.find('/', start);
        if (sep == std::string::npos) {
            outLeafName = slashPath.substr(start);
            return dirId;
        }
        std::string comp = slashPath.substr(start, sep - start);
        start = sep + 1;
        if (comp.empty()) continue;
        VfsNode* child = findChild(dirId, comp);
        if (child && child->isDir) {
            dirId = child->id;
        } else if (!child) {
            dirId = addDirNode(dirId, comp);
        }
    }
    outLeafName.clear();
    return dirId;
}

void MacVFS::initApplication(const std::string& appName, const ResourceFork& appRsrc,
                             const std::vector<uint8_t>& appDataFork, uint32_t creator) {
    reset();

    std::string leafName = appName.empty() ? "Application" : appName;
    int32_t targetDir = APP_DIR_ID;
    if (leafName.find('/') != std::string::npos) {
        std::string parsedLeaf;
        targetDir = ensureSubdirChain(APP_DIR_ID, leafName, parsedLeaf);
        if (!parsedLeaf.empty()) leafName = parsedLeaf;
    }

    appDirID_ = targetDir;
    curDirID_ = appDirID_;
    curVRefNum_ = APP_WD_REFNUM;
    for (auto& wd : wds_) {
        if (wd.wdRefNum == APP_WD_REFNUM) {
            wd.dirID = appDirID_;
            break;
        }
    }

    // Create the VFS node for the launched application file
    VfsNode appNode;
    appNode.id = nextNodeId_++;
    appNode.parentId = appDirID_;
    appNode.name = leafName;
    appNode.isDir = false;
    appNode.fileType = fourCC("APPL");
    appNode.creator = creator ? creator : fourCC("CMAC");
    appNode.dataFork = appDataFork;

    // Fast byte-size hint without eagerly serializing multi-megabyte resource forks
    uint32_t hint = 286;
    for (const auto& e : appRsrc.entries()) {
        hint += static_cast<uint32_t>(4 + e.data.size() + 12 + e.name.size() + 1);
    }
    appNode.resForkSizeHint = hint;

    appNodeID_ = appNode.id;
    nodes_[appNodeID_] = std::move(appNode);

    // Open the application's ResourceFork as APP_RES_REFNUM (2) and register an FCB for PBGetFCBInfo(2)
    OpenResFile rf;
    rf.refNum = APP_RES_REFNUM;
    rf.nodeId = appNodeID_;
    rf.fork = appRsrc;
    rf.dirty = false;
    rf.attrs = 0;
    openResFiles_.push_back(std::move(rf));
    curResFile_ = APP_RES_REFNUM;

    OpenFile fcb;
    fcb.refNum = APP_RES_REFNUM;
    fcb.nodeId = appNodeID_;
    fcb.isResFork = true;
    fcb.perm = 1; // read
    fcb.pos = 0;
    openFiles_.push_back(fcb);
}

void MacVFS::mountVolume(const MountedVolume& vol, int32_t targetDirId) {
    if (!findNodeById(targetDirId)) targetDirId = APP_DIR_ID;
    for (const auto& rec : vol.files) {
        if (rec.name.empty()) continue;
        std::string leaf;
        int32_t parentDir = ensureSubdirChain(targetDirId, rec.name, leaf);
        if (leaf.empty()) continue;
        if (rec.isFolder) {
            if (!findChild(parentDir, leaf)) {
                addDirNode(parentDir, leaf);
            }
            continue;
        }
        VfsNode* existing = findChild(parentDir, leaf);
        if (existing) {
            // Preserve the already-mounted launched app node while filling any missing fork/metadata
            if (existing->id == appNodeID_) {
                if (existing->creator == fourCC("CMAC") && rec.creator != 0) existing->creator = rec.creator;
                if (existing->dataFork.empty() && !rec.dataFork.empty()) existing->dataFork = rec.dataFork;
                if (existing->resFork.empty() && !rec.resourceFork.empty()) existing->resFork = rec.resourceFork;
            }
            continue;
        }
        VfsNode node;
        node.id = nextNodeId_++;
        node.parentId = parentDir;
        node.name = leaf;
        node.isDir = false;
        node.fileType = rec.fileType;
        node.creator = rec.creator;
        node.dataFork = rec.dataFork;
        node.resFork = rec.resourceFork;
        nodes_[node.id] = std::move(node);
    }
}

ResourceFork* MacVFS::appResourceFork() {
    OpenResFile* rf = findOpenResFile(APP_RES_REFNUM);
    return rf ? &rf->fork : nullptr;
}

const ResourceFork* MacVFS::appResourceFork() const {
    const OpenResFile* rf = findOpenResFile(APP_RES_REFNUM);
    return rf ? &rf->fork : nullptr;
}

void MacVFS::setResErr(int16_t err, Memory* mem) {
    resErr_ = err;
    if (mem) {
        mem->write16(lm::ResErr, static_cast<uint16_t>(err));
    }
}

bool MacVFS::resolveWD(int16_t vRefNumOrWD, int16_t& outVRefNum, int32_t& outDirID, uint32_t* outProcID) const {
    for (const auto& wd : wds_) {
        if (wd.wdRefNum == vRefNumOrWD) {
            outVRefNum = wd.vRefNum;
            outDirID = wd.dirID;
            if (outProcID) *outProcID = wd.procID;
            return true;
        }
    }
    if (vRefNumOrWD == 0) {
        outVRefNum = DEFAULT_VREFNUM;
        outDirID = curDirID_;
        if (outProcID) *outProcID = 0;
        return true;
    }
    if (vRefNumOrWD == DEFAULT_VREFNUM) {
        outVRefNum = DEFAULT_VREFNUM;
        outDirID = ROOT_DIR_ID;
        if (outProcID) *outProcID = 0;
        return true;
    }
    return false;
}

int16_t MacVFS::openWD(int16_t vRefNum, int32_t dirID, uint32_t procID, int16_t& outWDRefNum) {
    int16_t realVol = DEFAULT_VREFNUM;
    int32_t baseDir = ROOT_DIR_ID;
    if (!resolveWD(vRefNum, realVol, baseDir)) {
        return nsvErr;
    }
    int32_t targetDir = (dirID > 0) ? dirID : baseDir;
    const VfsNode* dn = findNodeById(targetDir);
    if (!dn || !dn->isDir) return dirNFErr;

    // Return existing matching WD if already open
    for (const auto& wd : wds_) {
        if (wd.vRefNum == realVol && wd.dirID == targetDir && wd.procID == procID) {
            outWDRefNum = wd.wdRefNum;
            return noErr;
        }
    }
    if (nextWdRefNum_ >= -100) return tmwdoErr;
    int16_t ref = nextWdRefNum_++;
    wds_.push_back({ref, realVol, targetDir, procID});
    outWDRefNum = ref;
    return noErr;
}

int16_t MacVFS::closeWD(int16_t wdRefNum) {
    // Never fail closing a volume refNum or pre-created system WD
    if (wdRefNum == DEFAULT_VREFNUM || wdRefNum == 0) return noErr;
    if (wdRefNum == SYS_WD_REFNUM || wdRefNum == APP_WD_REFNUM || wdRefNum == PREFS_WD_REFNUM) {
        return noErr;
    }
    auto it = std::remove_if(wds_.begin(), wds_.end(),
                             [wdRefNum](const WorkingDir& w) { return w.wdRefNum == wdRefNum; });
    if (it != wds_.end()) {
        wds_.erase(it, wds_.end());
    }
    return noErr;
}

int16_t MacVFS::findFolder(int16_t vRefNum, uint32_t folderType, bool createFolder,
                           int16_t& outVRefNum, int32_t& outDirID) {
    // kOnSystemDisk = -32768 (0x8000), -32767, -1, 0 all refer to Macintosh HD
    (void)vRefNum;
    outVRefNum = DEFAULT_VREFNUM;

    auto findOrCreateSysSubdir = [&](const char* name) -> int16_t {
        if (VfsNode* existing = findChild(SYS_DIR_ID, name); existing && existing->isDir) {
            outDirID = existing->id;
            return noErr;
        }
        if (createFolder) {
            outDirID = addDirNode(SYS_DIR_ID, name);
            return noErr;
        }
        return fnfErr;
    };

    switch (folderType) {
        case 0x6D616373u: // 'macs' (kSystemFolderType)
        case 0x73797374u: // 'syst'
            outDirID = SYS_DIR_ID;
            return noErr;
        case 0x70726566u: // 'pref' (kPreferencesFolderType)
            outDirID = PREFS_DIR_ID;
            return noErr;
        case 0x74656D70u: // 'temp' (kTemporaryFolderType)
            outDirID = TEMP_DIR_ID;
            return noErr;
        case 0x74727368u: // 'trsh' (kTrashFolderType)
            outDirID = TRASH_DIR_ID;
            return noErr;
        case 0x6465736Bu: // 'desk' (kDesktopFolderType)
            outDirID = DESKTOP_DIR_ID;
            return noErr;
        case 0x666F6E74u: // 'font' (kFontsFolderType)
            outDirID = FONTS_DIR_ID;
            return noErr;
        case 0x6578746Eu: // 'extn' (kExtensionFolderType)
            outDirID = EXT_DIR_ID;
            return noErr;
        case 0x6374726Cu: // 'ctrl' (kControlPanelFolderType)
            outDirID = CTRL_DIR_ID;
            return noErr;
        case 0x616D6E75u: // 'amnu' (kAppleMenuFolderType)
            return findOrCreateSysSubdir("Apple Menu Items");
        case 0x73747274u: // 'strt' (kStartupFolderType)
            return findOrCreateSysSubdir("Startup Items");
        case 0x73686466u: // 'shdf' (kShutdownFolderType)
            return findOrCreateSysSubdir("Shutdown Items");
        case 0x70726E74u: // 'prnt' (kPrintMonitorDocsFolderType)
            return findOrCreateSysSubdir("PrintMonitor Documents");
        case 0x61737570u: // 'asup' (kApplicationSupportFolderType)
            return findOrCreateSysSubdir("Application Support");
        case 0x636F6E74u: // 'cont' (requested alias for Contextual Menu Items)
        case 0x636D6E75u: // 'cmnu' (kContextualMenuItemsFolderType)
            return findOrCreateSysSubdir("Contextual Menu Items");
        case 0x656D7074u: // 'empt' (kWhereToEmptyTrashFolderType)
            outDirID = TRASH_DIR_ID;
            return noErr;
        case 0x6170706Cu: // 'appl'
            outDirID = APP_DIR_ID;
            return noErr;
        default: {
            // Dynamically create requested subfolder under System Folder if createFolder is set
            std::string name = fourCCToString(folderType);
            VfsNode* existing = findChild(SYS_DIR_ID, name);
            if (existing && existing->isDir) {
                outDirID = existing->id;
                return noErr;
            }
            if (createFolder) {
                outDirID = addDirNode(SYS_DIR_ID, name);
                return noErr;
            }
            return fnfErr;
        }
    }
}

int16_t MacVFS::resolveParentAndName(int16_t vRefNum, int32_t dirID, const std::string& macPath,
                                     int32_t& outParentDirId, std::string& outLeafName) const {
    int16_t realVol = DEFAULT_VREFNUM;
    int32_t baseDir = ROOT_DIR_ID;
    bool wdOk = resolveWD(vRefNum, realVol, baseDir);
    if (wdOk && dirID > 0) baseDir = dirID;

    // Strip trailing colons (directory syntax like ":Levels:", "Demo Data:", or "Macintosh HD:Preferences:")
    std::string p = macPath;
    while (p.size() > 1 && p.back() == ':') p.pop_back();

    bool hasColon = (p.find(':') != std::string::npos);
    bool startsWithColon = !p.empty() && p[0] == ':';

    if (macPath.empty()) {
        if (!wdOk) return nsvErr;
        const VfsNode* n = findNodeById(baseDir);
        if (!n) return dirNFErr;
        outParentDirId = n->parentId;
        outLeafName = n->name;
        return noErr;
    }

    if (!hasColon) {
        if (!wdOk) return nsvErr;
        if (!macPath.empty() && macPath.back() == ':' && macNameEq(p, volumeName_)) {
            outParentDirId = 1;
            outLeafName = volumeName_;
            return noErr;
        }
        const VfsNode* baseNode = findNodeById(baseDir);
        if (!baseNode || !baseNode->isDir) return dirNFErr;
        outParentDirId = baseDir;
        outLeafName = p;
        return noErr;
    }

    int32_t curDir = baseDir;
    size_t pos = 0;

    if (!startsWithColon) {
        size_t firstColon = p.find(':');
        std::string firstComp = p.substr(0, firstColon);
        if (macNameEq(firstComp, volumeName_)) {
            // Full volume pathname: "Macintosh HD:Dir1:Dir2:Leaf"
            curDir = ROOT_DIR_ID;
            pos = firstColon + 1;
            if (pos >= p.size()) {
                outParentDirId = 1;
                outLeafName = volumeName_;
                return noErr;
            }
        } else {
            // Relative colon pathname without leading ':' (e.g. "sub:file" or "Demo Data:Levels:1")
            if (!wdOk) return nsvErr;
            const VfsNode* baseNode = findNodeById(baseDir);
            if (!baseNode || !baseNode->isDir) return dirNFErr;
            curDir = baseDir;
            pos = 0;
        }
    } else {
        // Relative path starting with ':' (extra colons ascend to parent)
        if (!wdOk) return nsvErr;
        pos = 1;
        while (pos < p.size() && p[pos] == ':') {
            const VfsNode* cn = findNodeById(curDir);
            if (cn && cn->parentId >= ROOT_DIR_ID) {
                curDir = cn->parentId;
            }
            pos++;
        }
        if (pos >= p.size()) {
            const VfsNode* cn = findNodeById(curDir);
            if (!cn) return dirNFErr;
            outParentDirId = cn->parentId;
            outLeafName = cn->name;
            return noErr;
        }
    }

    // Walk components until the last component
    while (pos < p.size()) {
        size_t nextColon = p.find(':', pos);
        if (nextColon == std::string::npos) {
            outParentDirId = curDir;
            outLeafName = p.substr(pos);
            return noErr;
        }
        std::string comp = p.substr(pos, nextColon - pos);
        pos = nextColon + 1;
        if (comp.empty()) {
            // Double colon '::' in middle of path -> move up to parent
            const VfsNode* cn = findNodeById(curDir);
            if (cn && cn->parentId >= ROOT_DIR_ID) curDir = cn->parentId;
            continue;
        }
        const VfsNode* child = findChild(curDir, comp);
        if (!child || !child->isDir) return dirNFErr;
        curDir = child->id;
    }

    const VfsNode* cn = findNodeById(curDir);
    if (!cn) return dirNFErr;
    outParentDirId = cn->parentId;
    outLeafName = cn->name;
    return noErr;
}

const MacVFS::VfsNode* MacVFS::resolveNode(int16_t vRefNum, int32_t dirID, const std::string& macPath,
                                           int16_t* outErr) const {
    if (macPath.empty()) {
        int16_t realVol = DEFAULT_VREFNUM;
        int32_t baseDir = ROOT_DIR_ID;
        if (!resolveWD(vRefNum, realVol, baseDir)) {
            if (outErr) *outErr = nsvErr;
            return nullptr;
        }
        int32_t target = (dirID > 0) ? dirID : baseDir;
        const VfsNode* n = findNodeById(target);
        if (outErr) *outErr = n ? noErr : dirNFErr;
        return n;
    }

    int32_t parentId = 0;
    std::string leaf;
    int16_t err = resolveParentAndName(vRefNum, dirID, macPath, parentId, leaf);
    if (err != noErr) {
        if (outErr) *outErr = err;
        return nullptr;
    }
    if (parentId == 1 && macNameEq(leaf, volumeName_)) {
        if (outErr) *outErr = noErr;
        return findNodeById(ROOT_DIR_ID);
    }
    const VfsNode* found = findChild(parentId, leaf);
    if (outErr) *outErr = found ? noErr : fnfErr;
    return found;
}

MacVFS::VfsNode* MacVFS::resolveNode(int16_t vRefNum, int32_t dirID, const std::string& macPath,
                                     int16_t* outErr) {
    const VfsNode* cn = static_cast<const MacVFS*>(this)->resolveNode(vRefNum, dirID, macPath, outErr);
    return cn ? findNodeById(cn->id) : nullptr;
}

int16_t MacVFS::createFile(int16_t vRefNum, int32_t dirID, const std::string& macPath,
                           uint32_t fileType, uint32_t creator, int32_t* outFileId) {
    int32_t parentId = 0;
    std::string leaf;
    int16_t err = resolveParentAndName(vRefNum, dirID, macPath, parentId, leaf);
    if (err != noErr) return err;
    if (leaf.empty() || leaf.size() > 31 || leaf.find(':') != std::string::npos) return bdNamErr;

    VfsNode* parent = findNodeById(parentId);
    if (!parent || !parent->isDir) return dirNFErr;
    if (findChild(parentId, leaf)) return dupFNErr;

    uint32_t now = nowMacSeconds();
    VfsNode node;
    node.id = nextNodeId_++;
    node.parentId = parentId;
    node.name = leaf;
    node.isDir = false;
    node.fileType = fileType;
    node.creator = creator;
    node.createDate = now;
    node.modDate = now;
    node.userOwned = true;
    int32_t id = node.id;
    nodes_[id] = std::move(node);
    parent->modDate = now;
    persistNodeIfEnabled(nodes_[id]);
    if (outFileId) *outFileId = id;
    return noErr;
}

int16_t MacVFS::createDir(int16_t vRefNum, int32_t dirID, const std::string& macPath, int32_t& outDirID) {
    int32_t parentId = 0;
    std::string leaf;
    int16_t err = resolveParentAndName(vRefNum, dirID, macPath, parentId, leaf);
    if (err != noErr) return err;
    if (leaf.empty() || leaf.size() > 31 || leaf.find(':') != std::string::npos) return bdNamErr;

    VfsNode* parent = findNodeById(parentId);
    if (!parent || !parent->isDir) return dirNFErr;
    if (findChild(parentId, leaf)) return dupFNErr;

    outDirID = addDirNode(parentId, leaf);
    if (VfsNode* created = findNodeById(outDirID)) {
        created->userOwned = true;
    }
    return noErr;
}

int16_t MacVFS::deleteItem(int16_t vRefNum, int32_t dirID, const std::string& macPath) {
    int16_t err = noErr;
    VfsNode* node = resolveNode(vRefNum, dirID, macPath, &err);
    if (!node) return err;
    if (node->id == ROOT_DIR_ID || node->locked) return fLckdErr;
    if (node->isDir && !listChildren(node->id).empty()) return fBsyErr;
    for (const auto& f : openFiles_) {
        if (f.nodeId == node->id) return fBsyErr;
    }
    for (const auto& rf : openResFiles_) {
        if (rf.nodeId == node->id && rf.refNum != SYS_RES_REFNUM) return fBsyErr;
    }
    int32_t parentId = node->parentId;
    if (node->userOwned) removePersistedNodeIfEnabled(*node);
    nodes_.erase(node->id);
    if (VfsNode* parent = findNodeById(parentId)) {
        parent->modDate = nowMacSeconds();
    }
    return noErr;
}

int16_t MacVFS::renameItem(int16_t vRefNum, int32_t dirID, const std::string& oldPath, const std::string& newName) {
    int16_t err = noErr;
    VfsNode* node = resolveNode(vRefNum, dirID, oldPath, &err);
    if (!node) return err;
    if (node->locked) return fLckdErr;
    if (newName.empty()) return bdNamErr;

    // Strip any trailing colons and leading path prefix from newName if caller passed a colon path
    std::string leaf = newName;
    while (leaf.size() > 1 && leaf.back() == ':') leaf.pop_back();
    size_t lastColon = leaf.find_last_of(':');
    if (lastColon != std::string::npos) leaf = leaf.substr(lastColon + 1);
    if (leaf.empty() || leaf.size() > 31) return bdNamErr;

    if (node->id == ROOT_DIR_ID) {
        volumeName_ = leaf;
        node->name = leaf;
        node->modDate = nowMacSeconds();
        return noErr;
    }

    VfsNode* conflict = findChild(node->parentId, leaf);
    if (conflict && conflict->id != node->id) return dupFNErr;

    if (node->userOwned) removePersistedNodeIfEnabled(*node);
    uint32_t now = nowMacSeconds();
    node->name = leaf;
    node->modDate = now;
    if (VfsNode* parent = findNodeById(node->parentId)) {
        parent->modDate = now;
    }
    if (node->userOwned) persistNodeIfEnabled(*node);
    return noErr;
}

MacVFS::OpenFile* MacVFS::findOpenFile(int16_t refNum) {
    for (auto& f : openFiles_) {
        if (f.refNum == refNum) return &f;
    }
    return nullptr;
}

const MacVFS::OpenFile* MacVFS::findOpenFile(int16_t refNum) const {
    for (const auto& f : openFiles_) {
        if (f.refNum == refNum) return &f;
    }
    return nullptr;
}

MacVFS::OpenResFile* MacVFS::findOpenResFile(int16_t refNum) {
    for (auto& rf : openResFiles_) {
        if (rf.refNum == refNum) return &rf;
    }
    return nullptr;
}

const MacVFS::OpenResFile* MacVFS::findOpenResFile(int16_t refNum) const {
    for (const auto& rf : openResFiles_) {
        if (rf.refNum == refNum) return &rf;
    }
    return nullptr;
}

MacVFS::OpenResFile* MacVFS::findOpenResFileByNode(int32_t nodeId) {
    for (auto& rf : openResFiles_) {
        if (rf.nodeId == nodeId) return &rf;
    }
    return nullptr;
}

int MacVFS::findResFileIndex(int16_t refNum) const {
    for (size_t i = 0; i < openResFiles_.size(); ++i) {
        if (openResFiles_[i].refNum == refNum) return static_cast<int>(i);
    }
    return -1;
}

uint32_t MacVFS::nodeResForkLength(const VfsNode& node) const {
    if (!node.resFork.empty()) return static_cast<uint32_t>(node.resFork.size());
    return node.resForkSizeHint;
}

int16_t MacVFS::openFork(int16_t vRefNum, int32_t dirID, const std::string& macPath,
                         bool resFork, uint8_t perm, int16_t& outRefNum) {
    int16_t err = noErr;
    VfsNode* node = resolveNode(vRefNum, dirID, macPath, &err);
    if (!node) return err;
    if (node->isDir) return fnfErr;
    if (resFork && node->resFork.empty() && node->id == appNodeID_) {
        if (auto* rf = appResourceFork()) node->resFork = rf->serialize();
    }

    OpenFile f;
    f.refNum = nextFileRefNum_;
    nextFileRefNum_ += 2;
    f.nodeId = node->id;
    f.isResFork = resFork;
    f.perm = perm;
    f.pos = 0;
    outRefNum = f.refNum;
    openFiles_.push_back(f);
    return noErr;
}

int16_t MacVFS::closeFork(int16_t refNum) {
    auto it = std::find_if(openFiles_.begin(), openFiles_.end(),
                           [refNum](const OpenFile& f) { return f.refNum == refNum; });
    if (it == openFiles_.end()) return fnOpnErr;
    VfsNode* node = findNodeById(it->nodeId);
    if (node) persistNodeIfEnabled(*node);
    openFiles_.erase(it);
    return noErr;
}

int16_t MacVFS::setFPos(int16_t refNum, uint16_t posMode, int32_t posOffset, uint32_t& outNewPos) {
    OpenFile* f = findOpenFile(refNum);
    if (!f) return fnOpnErr;
    VfsNode* node = findNodeById(f->nodeId);
    if (!node) return fnOpnErr;

    const auto& buf = f->isResFork ? node->resFork : node->dataFork;
    int64_t base = 0;
    uint16_t mode = posMode & 0x0003u;
    switch (mode) {
        case 0: // fsAtMark
            outNewPos = f->pos;
            return noErr;
        case 1: // fsFromStart
            base = 0;
            break;
        case 2: // fsFromLEOF
            base = static_cast<int64_t>(buf.size());
            break;
        case 3: // fsFromMark
            base = static_cast<int64_t>(f->pos);
            break;
        default:
            base = 0;
            break;
    }

    int64_t target = base + posOffset;
    if (target < 0) {
        f->pos = 0;
        outNewPos = 0;
        return posErr;
    }
    if (target > static_cast<int64_t>(buf.size())) {
        f->pos = static_cast<uint32_t>(buf.size());
        outNewPos = f->pos;
        return eofErr;
    }
    f->pos = static_cast<uint32_t>(target);
    outNewPos = f->pos;
    return noErr;
}

int16_t MacVFS::getFPos(int16_t refNum, uint32_t& outPos) {
    OpenFile* f = findOpenFile(refNum);
    if (!f) return fnOpnErr;
    outPos = f->pos;
    return noErr;
}

int16_t MacVFS::getEOF(int16_t refNum, uint32_t& outEOF) {
    OpenFile* f = findOpenFile(refNum);
    if (!f) return fnOpnErr;
    VfsNode* node = findNodeById(f->nodeId);
    if (!node) return fnOpnErr;
    outEOF = f->isResFork ? nodeResForkLength(*node) : static_cast<uint32_t>(node->dataFork.size());
    return noErr;
}

int16_t MacVFS::setEOF(int16_t refNum, uint32_t newEOF) {
    OpenFile* f = findOpenFile(refNum);
    if (!f) return fnOpnErr;
    VfsNode* node = findNodeById(f->nodeId);
    if (!node) return fnOpnErr;
    if (node->locked) return fLckdErr;
    auto& buf = f->isResFork ? node->resFork : node->dataFork;
    buf.resize(newEOF, 0);
    if (f->isResFork) node->resForkSizeHint = newEOF;
    if (f->pos > newEOF) f->pos = newEOF;
    node->modDate = nowMacSeconds();
    if (node->id != appNodeID_) {
        node->userOwned = true;
        node->persistDirty = true;
    }
    return noErr;
}

int16_t MacVFS::readFork(int16_t refNum, uint8_t* dst, uint32_t reqCount, uint16_t posMode,
                         int32_t posOffset, uint32_t& outActCount, uint32_t& outNewPos) {
    outActCount = 0;
    OpenFile* f = findOpenFile(refNum);
    if (!f) return fnOpnErr;
    VfsNode* node = findNodeById(f->nodeId);
    if (!node) return fnOpnErr;

    if ((posMode & 0x0003u) != 0) {
        uint32_t dummyPos = 0;
        int16_t perr = setFPos(refNum, posMode, posOffset, dummyPos);
        if (perr != noErr && perr != eofErr) {
            outNewPos = f->pos;
            return perr;
        }
    }

    auto& buf = f->isResFork ? node->resFork : node->dataFork;
    if (f->isResFork && buf.empty() && node->id == appNodeID_) {
        if (auto* rf = appResourceFork()) buf = rf->serialize();
    }

    size_t avail = (f->pos < buf.size()) ? (buf.size() - f->pos) : 0;
    size_t toRead = std::min<size_t>(reqCount, avail);
    if (toRead > 0 && dst) {
        std::memcpy(dst, buf.data() + f->pos, toRead);
    }
    f->pos += static_cast<uint32_t>(toRead);
    outActCount = static_cast<uint32_t>(toRead);
    outNewPos = f->pos;
    return (toRead < reqCount) ? eofErr : noErr;
}

int16_t MacVFS::writeFork(int16_t refNum, const uint8_t* src, uint32_t reqCount, uint16_t posMode,
                          int32_t posOffset, uint32_t& outActCount, uint32_t& outNewPos) {
    outActCount = 0;
    OpenFile* f = findOpenFile(refNum);
    if (!f) return fnOpnErr;
    VfsNode* node = findNodeById(f->nodeId);
    if (!node) return fnOpnErr;
    if (node->locked) return fLckdErr;

    if ((posMode & 0x0003u) != 0) {
        uint32_t dummyPos = 0;
        int16_t perr = setFPos(refNum, posMode, posOffset, dummyPos);
        if (perr != noErr && perr != eofErr) {
            outNewPos = f->pos;
            return perr;
        }
    }

    auto& buf = f->isResFork ? node->resFork : node->dataFork;
    if (f->pos + reqCount > buf.size()) {
        buf.resize(f->pos + reqCount, 0);
    }
    if (reqCount > 0 && src) {
        std::memcpy(buf.data() + f->pos, src, reqCount);
    }
    f->pos += reqCount;
    outActCount = reqCount;
    outNewPos = f->pos;
    if (f->isResFork) node->resForkSizeHint = static_cast<uint32_t>(buf.size());
    node->modDate = nowMacSeconds();
    if (node->id != appNodeID_) {
        node->userOwned = true;
        node->persistDirty = true;
    }
    return noErr;
}

// =========================================================================
// Multi-File Resource Manager Implementation
// =========================================================================

int16_t MacVFS::hOpenResFile(int16_t vRefNum, int32_t dirID, const std::string& macPath,
                             int8_t perm, Memory* mem) {
    int16_t err = noErr;
    VfsNode* node = resolveNode(vRefNum, dirID, macPath, &err);
    if (!node || node->isDir) {
        setResErr(fnfErr, mem);
        return -1;
    }

    // If already open, switch CurResFile to it and return existing refNum
    if (OpenResFile* existing = findOpenResFileByNode(node->id)) {
        curResFile_ = existing->refNum;
        if (mem) mem->write16(lm::CurMap, static_cast<uint16_t>(curResFile_));
        setResErr(noErr, mem);
        return existing->refNum;
    }

    ResourceFork parsed;
    if (!parsed.parse(node->resFork)) {
        // Corrupt or non-resource file -> eofErr (-39)
        setResErr(eofErr, mem);
        return -1;
    }

    int16_t refNum = nextFileRefNum_;
    nextFileRefNum_ += 2;

    OpenResFile rf;
    rf.refNum = refNum;
    rf.nodeId = node->id;
    rf.fork = std::move(parsed);
    rf.dirty = false;
    rf.attrs = (perm == 1 /*fsRdPerm*/ || node->locked) ? 0x0080u : 0u;
    openResFiles_.push_back(std::move(rf));

    OpenFile fcb;
    fcb.refNum = refNum;
    fcb.nodeId = node->id;
    fcb.isResFork = true;
    fcb.perm = static_cast<uint8_t>(perm);
    fcb.pos = 0;
    openFiles_.push_back(fcb);

    curResFile_ = refNum;
    if (mem) mem->write16(lm::CurMap, static_cast<uint16_t>(curResFile_));
    setResErr(noErr, mem);
    return refNum;
}

int16_t MacVFS::openRFPerm(const std::string& macPath, int16_t vRefNum, int8_t perm, Memory* mem) {
    return hOpenResFile(vRefNum, 0, macPath, perm, mem);
}

int16_t MacVFS::openResFile(const std::string& macPath, Memory* mem) {
    return hOpenResFile(0, 0, macPath, 0, mem);
}

void MacVFS::hCreateResFile(int16_t vRefNum, int32_t dirID, const std::string& macPath, Memory* mem) {
    int32_t parentId = 0;
    std::string leaf;
    int16_t err = resolveParentAndName(vRefNum, dirID, macPath, parentId, leaf);
    if (err != noErr || leaf.empty()) {
        setResErr(err != noErr ? err : bdNamErr, mem);
        return;
    }
    VfsNode* parent = findNodeById(parentId);
    if (!parent || !parent->isDir) {
        setResErr(dirNFErr, mem);
        return;
    }

    VfsNode* existing = findChild(parentId, leaf);
    if (existing) {
        if (existing->isDir || !existing->resFork.empty()) {
            setResErr(dupFNErr, mem);
            return;
        }
        existing->resFork = ResourceFork::createEmpty().serialize();
        if (existing->id != appNodeID_) existing->userOwned = true;
        persistNodeIfEnabled(*existing);
        setResErr(noErr, mem);
        return;
    }

    VfsNode node;
    node.id = nextNodeId_++;
    node.parentId = parentId;
    node.name = leaf;
    node.isDir = false;
    node.fileType = fourCC("rsrc");
    node.creator = fourCC("CMAC");
    node.userOwned = true;
    node.resFork = ResourceFork::createEmpty().serialize();
    int32_t id = node.id;
    nodes_[id] = std::move(node);
    persistNodeIfEnabled(nodes_[id]);
    setResErr(noErr, mem);
}

void MacVFS::createResFile(const std::string& macPath, Memory* mem) {
    hCreateResFile(0, 0, macPath, mem);
}

void MacVFS::useResFile(int16_t refNum, Memory* mem) {
    if (refNum == 0) {
        curResFile_ = openResFiles_.empty() ? APP_RES_REFNUM : openResFiles_.front().refNum;
        if (mem) mem->write16(lm::CurMap, static_cast<uint16_t>(curResFile_));
        setResErr(noErr, mem);
        return;
    }
    if (!findOpenResFile(refNum)) {
        setResErr(resFNotFound, mem);
        return;
    }
    curResFile_ = refNum;
    if (mem) mem->write16(lm::CurMap, static_cast<uint16_t>(curResFile_));
    setResErr(noErr, mem);
}

int16_t MacVFS::homeResFile(uint32_t handle, Memory* mem) {
    uint32_t h = mem ? mem->maskAddr(handle) : (handle & 0x00FFFFFFu);
    if (h == 0) {
        setResErr(resNotFound, mem);
        return -1;
    }
    for (int i = static_cast<int>(openResFiles_.size()) - 1; i >= 0; --i) {
        if (openResFiles_[static_cast<size_t>(i)].fork.findByHandle(h)) {
            setResErr(noErr, mem);
            return openResFiles_[static_cast<size_t>(i)].refNum;
        }
    }
    setResErr(resNotFound, mem);
    return -1;
}

void MacVFS::updateResFile(int16_t refNum, Memory* mem) {
    if (refNum == 0) refNum = SYS_RES_REFNUM;
    OpenResFile* rf = findOpenResFile(refNum);
    if (!rf) {
        setResErr(resFNotFound, mem);
        return;
    }
    if ((rf->attrs & 0x0080u) != 0 || rf->refNum == SYS_RES_REFNUM) {
        // Read-only resource map (e.g. System Resource File): no-op with noErr
        setResErr(noErr, mem);
        return;
    }
    if (mem) {
        for (auto& e : rf->fork.entries()) {
            if (e.handle != 0 && (e.attrs & 0x02u)) { // resChanged
                syncHandleToEntry(*mem, e);
                e.attrs &= static_cast<uint8_t>(~0x02u);
                rf->dirty = true;
            }
        }
    }
    if (rf->dirty) {
        if (VfsNode* node = findNodeById(rf->nodeId)) {
            node->resFork = rf->fork.serialize();
            node->resForkSizeHint = static_cast<uint32_t>(node->resFork.size());
            if (node->id != appNodeID_) node->userOwned = true;
            persistNodeIfEnabled(*node);
        }
        rf->dirty = false;
    }
    setResErr(noErr, mem);
}

void MacVFS::closeResFile(int16_t refNum, Memory* mem) {
    if (refNum == 0 || refNum == SYS_RES_REFNUM) {
        setResErr(noErr, mem);
        return;
    }
    int idx = findResFileIndex(refNum);
    if (idx < 0) {
        setResErr(resFNotFound, mem);
        return;
    }

    updateResFile(refNum, mem);

    // Do not close the primary app resource file accidentally unless explicitly requested;
    // still flush & clean up any secondary open resource files completely.
    openResFiles_.erase(openResFiles_.begin() + idx);
    openFiles_.erase(std::remove_if(openFiles_.begin(), openFiles_.end(),
                                    [refNum](const OpenFile& f) { return f.refNum == refNum; }),
                     openFiles_.end());

    if (curResFile_ == refNum) {
        curResFile_ = openResFiles_.empty() ? 0 : openResFiles_.back().refNum;
        if (mem) mem->write16(lm::CurMap, static_cast<uint16_t>(curResFile_));
    }
    setResErr(noErr, mem);
}

uint32_t MacVFS::materializeHandle(Memory& mem, ResourceEntry& entry, bool resLoad) {
    if (entry.handle != 0) {
        if (resLoad && mem.derefHandle(entry.handle) == 0) {
            if (mem.setHandleSize(entry.handle, static_cast<uint32_t>(entry.data.size()))) {
                uint32_t ptr = mem.derefHandle(entry.handle);
                if (ptr && !entry.data.empty()) {
                    mem.writeBytes(ptr, entry.data.data(), static_cast<uint32_t>(entry.data.size()));
                }
            }
        }
        return entry.handle;
    }

    uint32_t h = 0;
    if (resLoad) {
        h = mem.newHandle(static_cast<uint32_t>(entry.data.size()), false);
        if (h != 0) {
            uint32_t ptr = mem.derefHandle(h);
            if (ptr && !entry.data.empty()) {
                mem.writeBytes(ptr, entry.data.data(), static_cast<uint32_t>(entry.data.size()));
            }
            mem.hSetState(h, mem.hGetState(h) | 0x20u); // Mark resource handle bit
        }
    } else {
        h = mem.newEmptyHandle();
        if (h != 0) {
            mem.hSetState(h, mem.hGetState(h) | 0x20u);
        }
    }
    entry.handle = h;
    return h;
}

void MacVFS::syncHandleToEntry(const Memory& mem, ResourceEntry& entry) {
    if (entry.handle == 0) return;
    uint32_t ptr = mem.derefHandle(entry.handle);
    uint32_t sz  = mem.getHandleSize(entry.handle);
    if (ptr == 0 && sz > 0) return;
    entry.data.resize(sz);
    if (sz > 0) {
        mem.readBytes(ptr, entry.data.data(), sz);
    }
}

uint32_t MacVFS::loadResourceHandle(Memory& mem, uint32_t type, int16_t id,
                                    bool oneFileOnly, bool resLoad) {
    int startIdx = findResFileIndex(curResFile_);
    if (startIdx < 0) startIdx = static_cast<int>(openResFiles_.size()) - 1;

    if (oneFileOnly) {
        if (startIdx >= 0) {
            ResourceEntry* e = openResFiles_[static_cast<size_t>(startIdx)].fork.find(type, id);
            if (e) {
                uint32_t h = materializeHandle(mem, *e, resLoad);
                setResErr(h ? noErr : resNotFound, &mem);
                return h;
            }
        }
        setResErr(resNotFound, &mem);
        return 0;
    }

    for (int i = startIdx; i >= 0; --i) {
        ResourceEntry* e = openResFiles_[static_cast<size_t>(i)].fork.find(type, id);
        if (e) {
            uint32_t h = materializeHandle(mem, *e, resLoad);
            setResErr(h ? noErr : resNotFound, &mem);
            return h;
        }
    }
    setResErr(resNotFound, &mem);
    return 0;
}

uint32_t MacVFS::loadNamedResourceHandle(Memory& mem, uint32_t type, const std::string& name,
                                         bool oneFileOnly, bool resLoad) {
    int startIdx = findResFileIndex(curResFile_);
    if (startIdx < 0) startIdx = static_cast<int>(openResFiles_.size()) - 1;

    int minIdx = oneFileOnly ? startIdx : 0;
    for (int i = startIdx; i >= minIdx && i >= 0; --i) {
        ResourceEntry* e = openResFiles_[static_cast<size_t>(i)].fork.findNamedIgnoreCase(type, name);
        if (e) {
            uint32_t h = materializeHandle(mem, *e, resLoad);
            setResErr(h ? noErr : resNotFound, &mem);
            return h;
        }
    }
    setResErr(resNotFound, &mem);
    return 0;
}

int16_t MacVFS::countResources(uint32_t type, bool oneFileOnly) const {
    int startIdx = findResFileIndex(curResFile_);
    if (startIdx < 0) startIdx = static_cast<int>(openResFiles_.size()) - 1;
    if (startIdx < 0) return 0;

    if (oneFileOnly) {
        return static_cast<int16_t>(openResFiles_[static_cast<size_t>(startIdx)].fork.countResources(type));
    }
    size_t total = 0;
    for (int i = startIdx; i >= 0; --i) {
        total += openResFiles_[static_cast<size_t>(i)].fork.countResources(type);
    }
    return static_cast<int16_t>(total);
}

uint32_t MacVFS::getIndResourceHandle(Memory& mem, uint32_t type, int16_t index1Based,
                                      bool oneFileOnly, bool resLoad) {
    if (index1Based < 1) {
        setResErr(resNotFound, &mem);
        return 0;
    }
    int startIdx = findResFileIndex(curResFile_);
    if (startIdx < 0) startIdx = static_cast<int>(openResFiles_.size()) - 1;
    int minIdx = oneFileOnly ? startIdx : 0;

    int32_t rem = index1Based;
    for (int i = startIdx; i >= minIdx && i >= 0; --i) {
        auto& rf = openResFiles_[static_cast<size_t>(i)];
        int32_t cnt = static_cast<int32_t>(rf.fork.countResources(type));
        if (rem <= cnt) {
            ResourceEntry* e = rf.fork.getIndResource(type, static_cast<int16_t>(rem));
            if (e) {
                uint32_t h = materializeHandle(mem, *e, resLoad);
                setResErr(noErr, &mem);
                return h;
            }
        }
        rem -= cnt;
    }
    setResErr(resNotFound, &mem);
    return 0;
}

int16_t MacVFS::countTypes(bool oneFileOnly) const {
    int startIdx = findResFileIndex(curResFile_);
    if (startIdx < 0) startIdx = static_cast<int>(openResFiles_.size()) - 1;
    if (startIdx < 0) return 0;

    if (oneFileOnly) {
        return static_cast<int16_t>(openResFiles_[static_cast<size_t>(startIdx)].fork.countTypes());
    }
    std::unordered_set<uint32_t> seen;
    for (int i = startIdx; i >= 0; --i) {
        const auto& fork = openResFiles_[static_cast<size_t>(i)].fork;
        size_t n = fork.countTypes();
        for (size_t k = 1; k <= n; ++k) {
            seen.insert(fork.getIndType(static_cast<int16_t>(k)));
        }
    }
    return static_cast<int16_t>(seen.size());
}

uint32_t MacVFS::getIndType(int16_t index1Based, bool oneFileOnly) const {
    if (index1Based < 1) return 0;
    int startIdx = findResFileIndex(curResFile_);
    if (startIdx < 0) startIdx = static_cast<int>(openResFiles_.size()) - 1;
    if (startIdx < 0) return 0;

    if (oneFileOnly) {
        return openResFiles_[static_cast<size_t>(startIdx)].fork.getIndType(index1Based);
    }
    std::vector<uint32_t> ordered;
    std::unordered_set<uint32_t> seen;
    for (int i = startIdx; i >= 0; --i) {
        const auto& fork = openResFiles_[static_cast<size_t>(i)].fork;
        size_t n = fork.countTypes();
        for (size_t k = 1; k <= n; ++k) {
            uint32_t t = fork.getIndType(static_cast<int16_t>(k));
            if (seen.insert(t).second) ordered.push_back(t);
        }
    }
    size_t pos = static_cast<size_t>(index1Based - 1);
    return (pos < ordered.size()) ? ordered[pos] : 0;
}

void MacVFS::addResource(Memory& mem, uint32_t handle, uint32_t type, int16_t id, const std::string& name) {
    uint32_t h = mem.maskAddr(handle);
    OpenResFile* rf = findOpenResFile(curResFile_);
    if (!rf || h == 0) {
        setResErr(addResFailed, &mem);
        return;
    }
    if ((rf->attrs & 0x0080u) != 0 || rf->refNum == SYS_RES_REFNUM) {
        setResErr(mapReadOnly, &mem);
        return;
    }
    uint32_t ptr = mem.derefHandle(h);
    uint32_t sz  = mem.getHandleSize(h);
    std::vector<uint8_t> data(sz);
    if (sz > 0 && ptr != 0) {
        mem.readBytes(ptr, data.data(), sz);
    }
    ResourceEntry& e = rf->fork.addOrReplaceResource(type, id, data, name, 0x02u /* resChanged */, h);
    e.handle = h;
    mem.hSetState(h, mem.hGetState(h) | 0x20u);
    rf->dirty = true;
    setResErr(noErr, &mem);
}

void MacVFS::changedResource(Memory& mem, uint32_t handle) {
    uint32_t h = mem.maskAddr(handle);
    if (h == 0) {
        setResErr(resNotFound, &mem);
        return;
    }
    for (int i = static_cast<int>(openResFiles_.size()) - 1; i >= 0; --i) {
        auto& rf = openResFiles_[static_cast<size_t>(i)];
        if (ResourceEntry* e = rf.fork.findByHandle(h)) {
            if ((rf.attrs & 0x0080u) != 0 || rf.refNum == SYS_RES_REFNUM) {
                setResErr(mapReadOnly, &mem);
                return;
            }
            if ((e->attrs & 0x08u) != 0) { // resProtected
                setResErr(resAttrErr, &mem);
                return;
            }
            syncHandleToEntry(mem, *e);
            e->attrs |= 0x02u; // resChanged
            rf.dirty = true;
            setResErr(noErr, &mem);
            return;
        }
    }
    setResErr(resNotFound, &mem);
}

void MacVFS::writeResource(Memory& mem, uint32_t handle) {
    uint32_t h = mem.maskAddr(handle);
    if (h == 0) {
        setResErr(resNotFound, &mem);
        return;
    }
    for (int i = static_cast<int>(openResFiles_.size()) - 1; i >= 0; --i) {
        auto& rf = openResFiles_[static_cast<size_t>(i)];
        if (ResourceEntry* e = rf.fork.findByHandle(h)) {
            if ((rf.attrs & 0x0080u) != 0 || rf.refNum == SYS_RES_REFNUM) {
                setResErr(mapReadOnly, &mem);
                return;
            }
            // Inside Macintosh: WriteResource is a no-op if resChanged is clear or data is unloaded/purged
            if ((e->attrs & 0x02u) == 0 || mem.derefHandle(h) == 0) {
                setResErr(noErr, &mem);
                return;
            }
            syncHandleToEntry(mem, *e);
            e->attrs &= static_cast<uint8_t>(~0x02u);
            rf.dirty = true;
            // Persist this file's serialized resource fork cleanly (keeping any other dirty flags synced)
            if (VfsNode* node = findNodeById(rf.nodeId)) {
                node->resFork = rf.fork.serialize();
                node->resForkSizeHint = static_cast<uint32_t>(node->resFork.size());
                if (node->id != appNodeID_) node->userOwned = true;
                persistNodeIfEnabled(*node);
            }
            setResErr(noErr, &mem);
            return;
        }
    }
    setResErr(resNotFound, &mem);
}

void MacVFS::rmveResource(Memory& mem, uint32_t handle) {
    uint32_t h = mem.maskAddr(handle);
    if (h == 0) {
        setResErr(rmvResFailed, &mem);
        return;
    }
    // RmveResource searches current resource file first, then chain
    auto tryRemoveFrom = [&](OpenResFile& rf) -> bool {
        if (ResourceEntry* e = rf.fork.findByHandle(h)) {
            if ((rf.attrs & 0x0080u) != 0 || rf.refNum == SYS_RES_REFNUM) {
                setResErr(mapReadOnly, &mem);
                return true;
            }
            if ((e->attrs & 0x08u) != 0) { // resProtected
                setResErr(rmvResFailed, &mem);
                return true;
            }
            uint32_t type = e->type;
            int16_t id = e->id;
            rf.fork.removeResource(type, id);
            rf.dirty = true;
            mem.hSetState(h, mem.hGetState(h) & static_cast<uint8_t>(~0x20u));
            setResErr(noErr, &mem);
            return true;
        }
        return false;
    };
    if (OpenResFile* cur = findOpenResFile(curResFile_); cur && tryRemoveFrom(*cur)) return;
    for (int i = static_cast<int>(openResFiles_.size()) - 1; i >= 0; --i) {
        if (tryRemoveFrom(openResFiles_[static_cast<size_t>(i)])) return;
    }
    setResErr(rmvResFailed, &mem);
}

void MacVFS::detachResource(Memory& mem, uint32_t handle) {
    uint32_t h = mem.maskAddr(handle);
    if (h == 0) {
        setResErr(resNotFound, &mem);
        return;
    }
    bool found = false;
    for (int i = static_cast<int>(openResFiles_.size()) - 1; i >= 0; --i) {
        if (ResourceEntry* e = openResFiles_[static_cast<size_t>(i)].fork.findByHandle(h)) {
            e->handle = 0;
            found = true;
            break;
        }
    }
    if (!found) {
        setResErr(resNotFound, &mem);
        return;
    }
    mem.hSetState(h, mem.hGetState(h) & static_cast<uint8_t>(~0x20u));
    setResErr(noErr, &mem);
}

void MacVFS::releaseResource(Memory& mem, uint32_t handle) {
    uint32_t h = mem.maskAddr(handle);
    if (h == 0) {
        setResErr(resNotFound, &mem);
        return;
    }
    for (int i = static_cast<int>(openResFiles_.size()) - 1; i >= 0; --i) {
        if (ResourceEntry* e = openResFiles_[static_cast<size_t>(i)].fork.findByHandle(h)) {
            e->handle = 0;
            break;
        }
    }
    mem.disposeHandle(h);
    setResErr(noErr, &mem);
}

void MacVFS::loadResource(Memory& mem, uint32_t handle) {
    uint32_t h = mem.maskAddr(handle);
    if (h == 0) {
        setResErr(resNotFound, &mem);
        return;
    }
    for (int i = static_cast<int>(openResFiles_.size()) - 1; i >= 0; --i) {
        if (ResourceEntry* e = openResFiles_[static_cast<size_t>(i)].fork.findByHandle(h)) {
            if (mem.derefHandle(h) == 0) {
                if (mem.setHandleSize(h, static_cast<uint32_t>(e->data.size()))) {
                    uint32_t ptr = mem.derefHandle(h);
                    if (ptr && !e->data.empty()) {
                        mem.writeBytes(ptr, e->data.data(), static_cast<uint32_t>(e->data.size()));
                    }
                }
            }
            setResErr(noErr, &mem);
            return;
        }
    }
    setResErr(resNotFound, &mem);
}

int32_t MacVFS::sizeResource(Memory& mem, uint32_t handle) {
    uint32_t h = mem.maskAddr(handle);
    if (h == 0) {
        setResErr(resNotFound, &mem);
        return -1;
    }
    for (int i = static_cast<int>(openResFiles_.size()) - 1; i >= 0; --i) {
        if (const ResourceEntry* e = openResFiles_[static_cast<size_t>(i)].fork.findByHandle(h)) {
            setResErr(noErr, &mem);
            return static_cast<int32_t>(e->data.size());
        }
    }
    setResErr(noErr, &mem);
    return static_cast<int32_t>(mem.getHandleSize(h));
}

uint16_t MacVFS::getResAttrs(uint32_t handle, Memory* mem) {
    uint32_t h = mem ? mem->maskAddr(handle) : (handle & 0x00FFFFFFu);
    if (h != 0) {
        for (int i = static_cast<int>(openResFiles_.size()) - 1; i >= 0; --i) {
            if (const ResourceEntry* e = openResFiles_[static_cast<size_t>(i)].fork.findByHandle(h)) {
                setResErr(noErr, mem);
                return e->attrs;
            }
        }
    }
    setResErr(resNotFound, mem);
    return 0;
}

void MacVFS::setResAttrs(uint32_t handle, uint16_t attrs, Memory* mem) {
    uint32_t h = mem ? mem->maskAddr(handle) : (handle & 0x00FFFFFFu);
    if (h != 0) {
        for (int i = static_cast<int>(openResFiles_.size()) - 1; i >= 0; --i) {
            auto& rf = openResFiles_[static_cast<size_t>(i)];
            if (ResourceEntry* e = rf.fork.findByHandle(h)) {
                if ((rf.attrs & 0x0080u) != 0 || rf.refNum == SYS_RES_REFNUM) {
                    setResErr(mapReadOnly, mem);
                    return;
                }
                // Inside Macintosh: SetResAttrs never modifies the resChanged (0x02) bit directly!
                uint8_t keepChanged = static_cast<uint8_t>(e->attrs & 0x02u);
                e->attrs = static_cast<uint8_t>((attrs & 0xFDu) | keepChanged);
                rf.dirty = true;
                setResErr(noErr, mem);
                return;
            }
        }
    }
    setResErr(resNotFound, mem);
}

bool MacVFS::getResInfo(uint32_t handle, int16_t& outId, uint32_t& outType, std::string& outName, Memory* mem) {
    uint32_t h = mem ? mem->maskAddr(handle) : (handle & 0x00FFFFFFu);
    if (h != 0) {
        for (int i = static_cast<int>(openResFiles_.size()) - 1; i >= 0; --i) {
            if (const ResourceEntry* e = openResFiles_[static_cast<size_t>(i)].fork.findByHandle(h)) {
                outId = e->id;
                outType = e->type;
                outName = e->name;
                setResErr(noErr, mem);
                return true;
            }
        }
    }
    setResErr(resNotFound, mem);
    return false;
}

void MacVFS::setResInfo(uint32_t handle, int16_t newId, const std::string& newName, Memory* mem) {
    uint32_t h = mem ? mem->maskAddr(handle) : (handle & 0x00FFFFFFu);
    if (h != 0) {
        for (int i = static_cast<int>(openResFiles_.size()) - 1; i >= 0; --i) {
            auto& rf = openResFiles_[static_cast<size_t>(i)];
            if (ResourceEntry* e = rf.fork.findByHandle(h)) {
                if ((rf.attrs & 0x0080u) != 0 || rf.refNum == SYS_RES_REFNUM) {
                    setResErr(mapReadOnly, mem);
                    return;
                }
                if ((e->attrs & 0x08u) != 0) { // resProtected
                    setResErr(resAttrErr, mem);
                    return;
                }
                if (newId != e->id) {
                    if (ResourceEntry* collision = rf.fork.find(e->type, newId); collision && collision != e) {
                        setResErr(addResFailed, mem);
                        return;
                    }
                }
                e->id = newId;
                e->name = newName;
                rf.fork.rebuildIndex();
                rf.dirty = true;
                setResErr(noErr, mem);
                return;
            }
        }
    }
    setResErr(resNotFound, mem);
}

int16_t MacVFS::uniqueID(uint32_t type, bool oneFileOnly) const {
    if (openResFiles_.empty()) return 128;
    if (oneFileOnly) {
        int startIdx = findResFileIndex(curResFile_);
        if (startIdx < 0) startIdx = static_cast<int>(openResFiles_.size()) - 1;
        return openResFiles_[static_cast<size_t>(startIdx)].fork.uniqueID(type);
    }
    // UniqueID searches ALL currently open resource files (Inside Macintosh: More Macintosh Toolbox)
    for (int32_t id = 128; id <= 32767; ++id) {
        bool used = false;
        for (int i = static_cast<int>(openResFiles_.size()) - 1; i >= 0; --i) {
            if (openResFiles_[static_cast<size_t>(i)].fork.find(type, static_cast<int16_t>(id))) {
                used = true;
                break;
            }
        }
        if (!used) return static_cast<int16_t>(id);
    }
    return 128;
}

uint16_t MacVFS::getResFileAttrs(int16_t refNum, Memory* mem) {
    OpenResFile* rf = findOpenResFile(refNum == 0 ? curResFile_ : refNum);
    if (!rf) {
        setResErr(resFNotFound, mem);
        return 0;
    }
    setResErr(noErr, mem);
    return rf->attrs;
}

void MacVFS::setResFileAttrs(int16_t refNum, uint16_t attrs, Memory* mem) {
    OpenResFile* rf = findOpenResFile(refNum == 0 ? curResFile_ : refNum);
    if (!rf) {
        setResErr(resFNotFound, mem);
        return;
    }
    rf->attrs = (rf->refNum == SYS_RES_REFNUM) ? static_cast<uint16_t>(attrs | 0x0080u) : attrs;
    setResErr(noErr, mem);
}

// =========================================================================
// Optional Host Persistence for User Files & Preferences (Disabled by Default)
// =========================================================================

std::string MacVFS::buildNodeRelDir(int32_t parentId) const {
    if (parentId == ROOT_DIR_ID) return "_root";
    std::vector<std::string> parts;
    int32_t cur = parentId;
    int guard = 0;
    while (cur > ROOT_DIR_ID && guard++ < 32) {
        const VfsNode* dn = findNodeById(cur);
        if (!dn || !dn->isDir) break;
        parts.push_back(sanitizeHostFilename(dn->name));
        cur = dn->parentId;
    }
    std::string rel;
    for (auto it = parts.rbegin(); it != parts.rend(); ++it) {
        if (!rel.empty()) rel.push_back('/');
        rel += *it;
    }
    return rel;
}

void MacVFS::flushDirtyNodes(Memory* mem) {
    if (hostPersistDir_.empty()) return;
    // 1. Flush any open non-system, non-app resource files with pending changes
    for (auto& rf : openResFiles_) {
        if (rf.refNum == SYS_RES_REFNUM || rf.nodeId == appNodeID_) continue;
        if ((rf.attrs & 0x0080u) != 0) continue;
        bool hasChangedHandle = false;
        if (mem) {
            for (const auto& e : rf.fork.entries()) {
                if (e.handle != 0 && (e.attrs & 0x02u)) {
                    hasChangedHandle = true;
                    break;
                }
            }
        }
        if (rf.dirty || hasChangedHandle) {
            updateResFile(rf.refNum, mem);
        }
    }
    // 2. Flush any user-owned files written via writeFork/setEOF that are still open
    for (auto& [id, node] : nodes_) {
        if (!node.isDir && node.userOwned && node.persistDirty && node.id != appNodeID_) {
            persistNodeIfEnabled(node);
            node.persistDirty = false;
        }
    }
}

void MacVFS::persistNodeIfEnabled(const VfsNode& node) {
    if (hostPersistDir_.empty() || node.isDir || !node.userOwned || node.id == appNodeID_) return;
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path dirPath(hostPersistDir_);
    std::string relDir = buildNodeRelDir(node.parentId);
    if (!relDir.empty()) dirPath /= fs::path(relDir);
    fs::create_directories(dirPath, ec);

    std::string safe = sanitizeHostFilename(node.name);
    fs::path rsrcPath = dirPath / (safe + ".rsrc");
    fs::path dataPath = dirPath / (safe + ".data");
    fs::path metaPath = dirPath / (safe + ".meta");

    if (!node.resFork.empty()) {
        std::ofstream out(rsrcPath, std::ios::binary | std::ios::trunc);
        if (out) out.write(reinterpret_cast<const char*>(node.resFork.data()),
                           static_cast<std::streamsize>(node.resFork.size()));
    } else {
        fs::remove(rsrcPath, ec);
    }

    if (!node.dataFork.empty()) {
        std::ofstream out(dataPath, std::ios::binary | std::ios::trunc);
        if (out) out.write(reinterpret_cast<const char*>(node.dataFork.data()),
                           static_cast<std::streamsize>(node.dataFork.size()));
    } else {
        fs::remove(dataPath, ec);
    }

    // 12-byte big-endian Finder metadata header + original Mac filename
    uint16_t nameLen = static_cast<uint16_t>(std::min<size_t>(node.name.size(), 255u));
    std::vector<uint8_t> meta(12u + nameLen, 0);
    meta[0]  = static_cast<uint8_t>(node.fileType >> 24);
    meta[1]  = static_cast<uint8_t>(node.fileType >> 16);
    meta[2]  = static_cast<uint8_t>(node.fileType >> 8);
    meta[3]  = static_cast<uint8_t>(node.fileType & 0xFF);
    meta[4]  = static_cast<uint8_t>(node.creator >> 24);
    meta[5]  = static_cast<uint8_t>(node.creator >> 16);
    meta[6]  = static_cast<uint8_t>(node.creator >> 8);
    meta[7]  = static_cast<uint8_t>(node.creator & 0xFF);
    meta[8]  = static_cast<uint8_t>(node.finderFlags >> 8);
    meta[9]  = static_cast<uint8_t>(node.finderFlags & 0xFF);
    meta[10] = static_cast<uint8_t>(nameLen >> 8);
    meta[11] = static_cast<uint8_t>(nameLen & 0xFF);
    if (nameLen > 0) std::memcpy(&meta[12], node.name.data(), nameLen);
    std::ofstream mout(metaPath, std::ios::binary | std::ios::trunc);
    if (mout) mout.write(reinterpret_cast<const char*>(meta.data()),
                         static_cast<std::streamsize>(meta.size()));
    if (VfsNode* mut = findNodeById(node.id)) {
        mut->persistDirty = false;
    }
    ++persistSeq_;
}

void MacVFS::removePersistedNodeIfEnabled(const VfsNode& node) {
    if (hostPersistDir_.empty() || node.isDir) return;
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path dirPath(hostPersistDir_);
    std::string relDir = buildNodeRelDir(node.parentId);
    if (!relDir.empty()) dirPath /= fs::path(relDir);
    std::string safe = sanitizeHostFilename(node.name);
    fs::remove(dirPath / (safe + ".rsrc"), ec);
    fs::remove(dirPath / (safe + ".data"), ec);
    fs::remove(dirPath / (safe + ".meta"), ec);
    ++persistSeq_;
}

void MacVFS::loadPersistedPrefsIfEnabled() {
    if (hostPersistDir_.empty()) return;
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path rootPath(hostPersistDir_);
    if (!fs::is_directory(rootPath, ec)) return;

    struct PendingItem {
        int32_t parentId = PREFS_DIR_ID;
        std::string keyName;
        std::string macName;
        bool hasMeta = false;
        uint32_t fileType = 0;
        uint32_t creator = 0;
        uint16_t finderFlags = 0;
        bool hasData = false;
        bool hasRsrc = false;
        std::vector<uint8_t> dataFork;
        std::vector<uint8_t> resFork;
    };
    std::unordered_map<std::string, PendingItem> items;

    for (const auto& entry : fs::recursive_directory_iterator(rootPath, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        std::string fname = entry.path().filename().string();
        if (fname.size() <= 5) continue;
        std::string ext = fname.substr(fname.size() - 5);
        if (ext != ".rsrc" && ext != ".data" && ext != ".meta") continue;
        std::string baseName = fname.substr(0, fname.size() - 5);

        fs::path relParent = fs::relative(entry.path().parent_path(), rootPath, ec);
        std::string relStr = ec ? "" : relParent.generic_string();
        if (relStr == ".") relStr.clear();

        int32_t parentId = PREFS_DIR_ID;
        if (relStr == "_root") {
            parentId = ROOT_DIR_ID;
        } else if (!relStr.empty()) {
            std::string dummyLeaf;
            parentId = ensureSubdirChain(ROOT_DIR_ID, relStr + "/", dummyLeaf);
        }

        std::string mapKey = std::to_string(parentId) + "/" + baseName;
        PendingItem& item = items[mapKey];
        if (item.keyName.empty()) {
            item.parentId = parentId;
            item.keyName = baseName;
            item.macName = baseName;
        }

        std::ifstream in(entry.path(), std::ios::binary);
        if (!in) continue;
        std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());

        if (ext == ".meta") {
            if (bytes.size() >= 12) {
                item.hasMeta = true;
                item.fileType = (static_cast<uint32_t>(bytes[0]) << 24) |
                                (static_cast<uint32_t>(bytes[1]) << 16) |
                                (static_cast<uint32_t>(bytes[2]) << 8)  | bytes[3];
                item.creator  = (static_cast<uint32_t>(bytes[4]) << 24) |
                                (static_cast<uint32_t>(bytes[5]) << 16) |
                                (static_cast<uint32_t>(bytes[6]) << 8)  | bytes[7];
                item.finderFlags = static_cast<uint16_t>((static_cast<uint16_t>(bytes[8]) << 8) | bytes[9]);
                uint16_t nlen = static_cast<uint16_t>((static_cast<uint16_t>(bytes[10]) << 8) | bytes[11]);
                if (nlen > 0 && 12u + nlen <= bytes.size()) {
                    item.macName.assign(reinterpret_cast<const char*>(bytes.data() + 12), nlen);
                }
            }
        } else if (ext == ".rsrc") {
            item.hasRsrc = true;
            item.resFork = std::move(bytes);
        } else if (ext == ".data") {
            item.hasData = true;
            item.dataFork = std::move(bytes);
        }
    }

    for (auto& [k, item] : items) {
        VfsNode* node = findChild(item.parentId, item.macName);
        if (node && node->id == appNodeID_) continue; // Never overwrite launched app binary
        if (!node) {
            VfsNode n;
            n.id = nextNodeId_++;
            n.parentId = item.parentId;
            n.name = item.macName;
            n.isDir = false;
            n.fileType = item.hasMeta ? item.fileType
                                      : (item.parentId == PREFS_DIR_ID ? fourCC("PREF") : fourCC("TEXT"));
            n.creator = item.hasMeta ? item.creator : fourCC("CMAC");
            n.finderFlags = item.finderFlags;
            n.userOwned = true;
            int32_t id = n.id;
            nodes_[id] = std::move(n);
            node = &nodes_[id];
        } else {
            node->userOwned = true;
            if (item.hasMeta) {
                node->fileType = item.fileType;
                node->creator = item.creator;
                node->finderFlags = item.finderFlags;
            }
        }
        if (item.hasRsrc) {
            node->resFork = std::move(item.resFork);
            node->resForkSizeHint = static_cast<uint32_t>(node->resFork.size());
        }
        if (item.hasData) {
            node->dataFork = std::move(item.dataFork);
        }
    }
}

// =========================================================================
// 68k File Manager / HFS Parameter Block Trap Dispatchers
// =========================================================================

int16_t MacVFS::pbOpenWD(uint32_t pb, Memory& mem) {
    int16_t vRefNum = static_cast<int16_t>(mem.read16(pb + 22));
    uint32_t procID = mem.read32(pb + 28);
    int32_t dirID   = static_cast<int32_t>(mem.read32(pb + 48));
    uint32_t namePtr = mem.maskAddr(mem.read32(pb + 18));
    if (namePtr) {
        std::string path = mem.readPString(namePtr);
        if (!path.empty()) {
            int16_t err = noErr;
            const VfsNode* n = resolveNode(vRefNum, dirID, path, &err);
            if ((!n || !n->isDir) && vRefNum == DEFAULT_VREFNUM && dirID == 0) {
                n = resolveNode(0, 0, path, &err);
            }
            if (!n || !n->isDir) return dirNFErr;
            dirID = n->id;
        }
    }
    int16_t outWD = 0;
    int16_t err = openWD(vRefNum, dirID, procID, outWD);
    if (err == noErr) {
        mem.write16(pb + 22, static_cast<uint16_t>(outWD));
    }
    return err;
}

int16_t MacVFS::pbCloseWD(uint32_t pb, Memory& mem) {
    int16_t wdRefNum = static_cast<int16_t>(mem.read16(pb + 22));
    return closeWD(wdRefNum);
}

int16_t MacVFS::pbGetWDInfo(uint32_t pb, Memory& mem) {
    uint32_t namePtr = mem.maskAddr(mem.read32(pb + 18));
    int16_t vRefNum  = static_cast<int16_t>(mem.read16(pb + 22));
    int16_t wdIndex  = static_cast<int16_t>(mem.read16(pb + 26));
    uint32_t procID  = mem.read32(pb + 28);

    const WorkingDir* match = nullptr;
    if (wdIndex > 0) {
        int seen = 0;
        for (const auto& wd : wds_) {
            if (vRefNum != 0 && wd.vRefNum != vRefNum && wd.wdRefNum != vRefNum) continue;
            if (procID != 0 && wd.procID != procID) continue;
            if (++seen == wdIndex) {
                match = &wd;
                break;
            }
        }
        if (!match) return nsvErr;
        mem.write16(pb + 22, static_cast<uint16_t>(match->wdRefNum));
        mem.write32(pb + 28, match->procID);
        mem.write16(pb + 32, static_cast<uint16_t>(match->vRefNum));
        mem.write32(pb + 48, static_cast<uint32_t>(match->dirID));
        if (namePtr) mem.writePString(namePtr, volumeName_, 27);
        return noErr;
    }

    int16_t realVol = DEFAULT_VREFNUM;
    int32_t dirID = ROOT_DIR_ID;
    uint32_t outProc = 0;
    if (!resolveWD(vRefNum, realVol, dirID, &outProc)) {
        return nsvErr;
    }
    mem.write32(pb + 28, outProc);
    mem.write16(pb + 32, static_cast<uint16_t>(realVol));
    mem.write32(pb + 48, static_cast<uint32_t>(dirID));
    if (namePtr) mem.writePString(namePtr, volumeName_, 27);
    return noErr;
}

int16_t MacVFS::pbDirCreate(uint32_t pb, Memory& mem) {
    uint32_t namePtr = mem.maskAddr(mem.read32(pb + 18));
    int16_t vRefNum  = static_cast<int16_t>(mem.read16(pb + 22));
    int32_t dirID    = static_cast<int32_t>(mem.read32(pb + 48));
    std::string path = namePtr ? mem.readPString(namePtr) : "";
    int32_t newDirID = 0;
    int16_t err = createDir(vRefNum, dirID, path, newDirID);
    if (err == noErr) {
        mem.write32(pb + 48, static_cast<uint32_t>(newDirID));
    }
    return err;
}

int16_t MacVFS::pbGetFCBInfo(uint32_t pb, Memory& mem) {
    uint32_t namePtr = mem.maskAddr(mem.read32(pb + 18));
    int16_t refNum   = static_cast<int16_t>(mem.read16(pb + 24));
    int16_t fcbIndx  = static_cast<int16_t>(mem.read16(pb + 28));

    const OpenFile* f = nullptr;
    if (fcbIndx > 0) {
        size_t idx = static_cast<size_t>(fcbIndx - 1);
        if (idx >= openFiles_.size()) return fnfErr;
        f = &openFiles_[idx];
        mem.write16(pb + 24, static_cast<uint16_t>(f->refNum));
    } else {
        f = findOpenFile(refNum);
        if (!f) return fnOpnErr;
    }

    const VfsNode* node = findNodeById(f->nodeId);
    if (!node) return fnfErr;

    uint32_t eof = f->isResFork ? nodeResForkLength(*node) : static_cast<uint32_t>(node->dataFork.size());
    uint32_t plen = (eof + 511u) & ~511u;
    uint16_t flags = (f->isResFork ? 0x0200u : 0x0000u) | ((f->perm != 1) ? 0x0100u : 0x0000u);

    if (namePtr) mem.writePString(namePtr, node->name, 31);
    mem.write32(pb + 32, static_cast<uint32_t>(node->id));        // ioFCBFlNm
    mem.write16(pb + 36, flags);                                  // ioFCBFlags
    mem.write16(pb + 38, 1);                                      // ioFCBStBlk
    mem.write32(pb + 40, eof);                                    // ioFCBEOF
    mem.write32(pb + 44, plen);                                   // ioFCBPLen
    mem.write32(pb + 48, f->pos);                                 // ioFCBCrPs
    mem.write16(pb + 52, static_cast<uint16_t>(DEFAULT_VREFNUM)); // ioFCBVRefNum
    mem.write32(pb + 54, 4096);                                   // ioFCBClpSiz
    mem.write32(pb + 58, static_cast<uint32_t>(node->parentId));  // ioFCBParID
    return noErr;
}

int16_t MacVFS::pbGetCatInfo(uint32_t pb, Memory& mem) {
    uint32_t namePtr  = mem.maskAddr(mem.read32(pb + 18));
    int16_t vRefNum   = static_cast<int16_t>(mem.read16(pb + 22));
    int16_t dirIndex  = static_cast<int16_t>(mem.read16(pb + 28));
    int32_t dirID     = static_cast<int32_t>(mem.read32(pb + 48));

    const VfsNode* node = nullptr;
    if (dirIndex < 0) {
        // Information about the directory itself (ignore ioNamePtr)
        int16_t realVol = DEFAULT_VREFNUM;
        int32_t baseDir = ROOT_DIR_ID;
        if (!resolveWD(vRefNum, realVol, baseDir)) return nsvErr;
        int32_t targetId = (dirID > 0) ? dirID : baseDir;
        node = findNodeById(targetId);
        if (!node) return dirNFErr;
    } else if (dirIndex > 0) {
        // 1-based child lookup inside dirID
        int16_t realVol = DEFAULT_VREFNUM;
        int32_t baseDir = ROOT_DIR_ID;
        if (!resolveWD(vRefNum, realVol, baseDir)) return nsvErr;
        int32_t parentId = (dirID > 0) ? dirID : baseDir;
        const VfsNode* parentNode = findNodeById(parentId);
        if (!parentNode || !parentNode->isDir) return dirNFErr;
        auto children = listChildren(parentId);
        size_t idx = static_cast<size_t>(dirIndex - 1);
        if (idx >= children.size()) return fnfErr;
        node = children[idx];
    } else {
        // dirIndex == 0: lookup by path in ioNamePtr
        std::string path = namePtr ? mem.readPString(namePtr) : "";
        int16_t err = noErr;
        node = resolveNode(vRefNum, dirID, path, &err);
        if (!node) return err;
    }

    if (dirIndex != 0 && namePtr) {
        mem.writePString(namePtr, node->name, 31);
    }
    // Preserve Working Directory refNums (< -1) across repeated indexed PBGetCatInfo loops!
    if (vRefNum == 0) {
        mem.write16(pb + 22, static_cast<uint16_t>(DEFAULT_VREFNUM));
    }
    mem.write8(pb + 31, 0); // ioACUser

    if (node->isDir) {
        mem.write8(pb + 30, 0x10u); // ioFlAttrib: bit 4 = directory
        mem.zeroBytes(pb + 32, 16); // ioDrUsrWds
        mem.write32(pb + 48, static_cast<uint32_t>(node->id));
        mem.write16(pb + 52, static_cast<uint16_t>(listChildren(node->id).size())); // ioDrNmFls
        mem.zeroBytes(pb + 54, 18); // filler3[9]
        mem.write32(pb + 72, node->createDate);
        mem.write32(pb + 76, node->modDate);
        mem.write32(pb + 80, 0);
        mem.zeroBytes(pb + 84, 16);
        mem.write32(pb + 100, static_cast<uint32_t>(node->parentId)); // ioDrParID
    } else {
        uint8_t attrib = node->locked ? 0x01u : 0x00u;
        bool dataOpen = false, resOpen = false;
        for (const auto& f : openFiles_) {
            if (f.nodeId == node->id) {
                if (f.isResFork) resOpen = true;
                else dataOpen = true;
            }
        }
        if (resOpen)  attrib |= 0x04u;
        if (dataOpen) attrib |= 0x08u;
        if (resOpen || dataOpen) attrib |= 0x80u;
        mem.write8(pb + 30, attrib); // ioFlAttrib: file + open-fork bits
        mem.write32(pb + 32, node->fileType);
        mem.write32(pb + 36, node->creator);
        mem.write16(pb + 40, node->finderFlags);
        mem.write32(pb + 42, 0);
        mem.write16(pb + 46, 0);
        mem.write32(pb + 48, static_cast<uint32_t>(node->id)); // ioDirID = fileID
        uint32_t dLen = static_cast<uint32_t>(node->dataFork.size());
        uint32_t rLen = nodeResForkLength(*node);
        mem.write16(pb + 52, dLen ? 1u : 0u);
        mem.write32(pb + 54, dLen);
        mem.write32(pb + 58, (dLen + 511u) & ~511u);
        mem.write16(pb + 62, rLen ? 1u : 0u);
        mem.write32(pb + 64, rLen);
        mem.write32(pb + 68, (rLen + 511u) & ~511u);
        mem.write32(pb + 72, node->createDate);
        mem.write32(pb + 76, node->modDate);
        mem.write32(pb + 80, 0);
        mem.zeroBytes(pb + 84, 16);
        mem.write32(pb + 100, static_cast<uint32_t>(node->parentId)); // ioFlParID
        mem.write32(pb + 104, 0);                                     // ioFlClpSiz
    }
    return noErr;
}

int16_t MacVFS::pbSetCatInfo(uint32_t pb, Memory& mem) {
    uint32_t namePtr = mem.maskAddr(mem.read32(pb + 18));
    int16_t vRefNum  = static_cast<int16_t>(mem.read16(pb + 22));
    int32_t dirID    = static_cast<int32_t>(mem.read32(pb + 48));
    std::string path = namePtr ? mem.readPString(namePtr) : "";

    int16_t err = noErr;
    VfsNode* node = resolveNode(vRefNum, dirID, path, &err);
    if (!node) return err;

    if (!node->isDir) {
        node->fileType    = mem.read32(pb + 32);
        node->creator     = mem.read32(pb + 36);
        node->finderFlags = mem.read16(pb + 40);
    }
    node->createDate = mem.read32(pb + 72);
    node->modDate    = mem.read32(pb + 76);
    if (!node->isDir && node->userOwned) persistNodeIfEnabled(*node);
    return noErr;
}

int16_t MacVFS::pbCatMove(uint32_t pb, Memory& mem) {
    uint32_t namePtr    = mem.maskAddr(mem.read32(pb + 18));
    int16_t vRefNum     = static_cast<int16_t>(mem.read16(pb + 22));
    uint32_t newNamePtr = mem.maskAddr(mem.read32(pb + 28));
    int32_t newDirID    = static_cast<int32_t>(mem.read32(pb + 36));
    int32_t dirID       = static_cast<int32_t>(mem.read32(pb + 48));
    return catMove(vRefNum, dirID, namePtr ? mem.readPString(namePtr) : "", newDirID,
                   newNamePtr ? mem.readPString(newNamePtr) : "");
}

int16_t MacVFS::pbCatSearch(uint32_t pb, Memory& mem) {
    uint32_t matchPtr    = mem.maskAddr(mem.read32(pb + 24));
    int32_t  reqMatches  = static_cast<int32_t>(mem.read32(pb + 28));
    uint32_t searchBits  = mem.read32(pb + 36);
    uint32_t info1       = mem.maskAddr(mem.read32(pb + 40));
    uint32_t info2       = mem.maskAddr(mem.read32(pb + 44));
    uint32_t catInit     = mem.read32(pb + 52);
    uint32_t startIdx    = (catInit != 0) ? mem.read32(pb + 56) : 0u;

    mem.write32(pb + 32, 0); // ioActMatchCount
    if (!info1 || reqMatches < 0 || (reqMatches > 0 && !matchPtr)) {
        return paramErr;
    }

    auto toLowerAscii = [](const std::string& s) {
        std::string out = s;
        for (char& c : out) {
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        }
        return out;
    };

    std::string targetName;
    if (searchBits & (1u | 2u)) { // fsSBPartialName | fsSBFullName
        uint32_t np = mem.maskAddr(mem.read32(info1 + 18));
        targetName = np ? toLowerAscii(mem.readPString(np)) : "";
    }

    // Deterministic node order by id so ioCatPosition resumes cleanly across calls
    std::vector<const VfsNode*> sorted;
    sorted.reserve(nodes_.size());
    for (const auto& [id, node] : nodes_) {
        if (id == ROOT_DIR_ID) continue;
        sorted.push_back(&node);
    }
    std::sort(sorted.begin(), sorted.end(),
              [](const VfsNode* a, const VfsNode* b) { return a->id < b->id; });

    auto matchesNode = [&](const VfsNode& n) -> bool {
        bool ok = true;
        std::string lowerName;
        if (searchBits & (1u | 2u)) lowerName = toLowerAscii(n.name);

        if (ok && (searchBits & 1u)) { // fsSBPartialName
            ok = (lowerName.find(targetName) != std::string::npos);
        }
        if (ok && (searchBits & 2u)) { // fsSBFullName
            ok = (lowerName == targetName);
        }
        if (ok && (searchBits & 4u)) { // fsSBFlAttrib (masked compare via info2)
            uint8_t attrib = n.isDir ? 0x10u : (n.locked ? 0x01u : 0x00u);
            if (!n.isDir) {
                bool dOpen = false, rOpen = false;
                for (const auto& f : openFiles_) {
                    if (f.nodeId == n.id) {
                        if (f.isResFork) rOpen = true;
                        else dOpen = true;
                    }
                }
                if (rOpen) attrib |= 0x04u;
                if (dOpen) attrib |= 0x08u;
                if (rOpen || dOpen) attrib |= 0x80u;
            }
            uint8_t want = mem.read8(info1 + 30);
            uint8_t mask = info2 ? mem.read8(info2 + 30) : 0xFFu;
            ok = ((attrib & mask) == (want & mask));
        }
        if (ok && (searchBits & 8u)) { // fsSBFlFndrInfo / fsSBDrUsrWds (16B masked compare at +32)
            if (n.isDir) {
                ok = false;
            } else {
                uint8_t fndr[16] = {};
                auto put32 = [&](size_t o, uint32_t v) {
                    fndr[o]     = static_cast<uint8_t>((v >> 24) & 0xFFu);
                    fndr[o + 1] = static_cast<uint8_t>((v >> 16) & 0xFFu);
                    fndr[o + 2] = static_cast<uint8_t>((v >> 8) & 0xFFu);
                    fndr[o + 3] = static_cast<uint8_t>(v & 0xFFu);
                };
                put32(0, n.fileType);
                put32(4, n.creator);
                fndr[8] = static_cast<uint8_t>((n.finderFlags >> 8) & 0xFFu);
                fndr[9] = static_cast<uint8_t>(n.finderFlags & 0xFFu);
                for (size_t i = 0; i < 16; ++i) {
                    uint8_t want = mem.read8(info1 + 32 + static_cast<uint32_t>(i));
                    uint8_t mask = info2 ? mem.read8(info2 + 32 + static_cast<uint32_t>(i)) : 0xFFu;
                    if ((fndr[i] & mask) != (want & mask)) { ok = false; break; }
                }
            }
        }
        auto inRange = [&](uint32_t val, uint32_t off) -> bool {
            uint32_t lo = mem.read32(info1 + off);
            uint32_t hi = info2 ? mem.read32(info2 + off) : 0xFFFFFFFFu;
            return val >= lo && val <= hi;
        };
        uint32_t dLen = n.isDir ? 0u : static_cast<uint32_t>(n.dataFork.size());
        uint32_t rLen = n.isDir ? 0u : nodeResForkLength(n);
        if (ok && (searchBits & 32u))   ok = !n.isDir && inRange(dLen, 54);                       // fsSBFlLgLen
        if (ok && (searchBits & 64u))   ok = !n.isDir && inRange((dLen + 511u) & ~511u, 58);      // fsSBFlPyLen
        if (ok && (searchBits & 128u))  ok = !n.isDir && inRange(rLen, 64);                       // fsSBFlRLgLen
        if (ok && (searchBits & 256u))  ok = !n.isDir && inRange((rLen + 511u) & ~511u, 68);      // fsSBFlRPyLen
        if (ok && (searchBits & 512u))  ok = inRange(n.createDate, 72);                           // fsSBFlCrDat
        if (ok && (searchBits & 1024u)) ok = inRange(n.modDate, 76);                              // fsSBFlMdDat
        if (ok && (searchBits & 8192u)) ok = inRange(static_cast<uint32_t>(n.parentId), 100);     // fsSBFlParID

        if (searchBits & 16384u) ok = !ok; // fsSBNegate
        return ok;
    };

    uint32_t actCount = 0;
    size_t idx = startIdx;
    for (; idx < sorted.size() && static_cast<int32_t>(actCount) < reqMatches; ++idx) {
        const VfsNode* n = sorted[idx];
        if (!matchesNode(*n)) continue;
        uint32_t dst = matchPtr + actCount * 70u; // sizeof(FSSpec) = 2 + 4 + 64
        if (!mem.rawWritableSlice(dst, 70u)) break;
        mem.write16(dst + 0, static_cast<uint16_t>(DEFAULT_VREFNUM));
        mem.write32(dst + 2, static_cast<uint32_t>(n->parentId));
        mem.writePString(dst + 6, n->name, 63);
        actCount++;
    }

    mem.write32(pb + 32, actCount);
    if (idx < sorted.size() && static_cast<int32_t>(actCount) == reqMatches) {
        mem.write32(pb + 52, 1u);                        // ioCatPosition.initialize != 0
        mem.write32(pb + 56, static_cast<uint32_t>(idx)); // priv[0] = resume index
        return noErr;
    }
    mem.write32(pb + 52, 0u);
    mem.write32(pb + 56, 0u);
    return eofErr; // Entire catalog scanned
}

int16_t MacVFS::exchangeFiles(int16_t vRef1, int32_t dir1, const std::string& path1,
                              int16_t vRef2, int32_t dir2, const std::string& path2) {
    int16_t err = noErr;
    VfsNode* a = resolveNode(vRef1, dir1, path1, &err);
    if (!a) return err != noErr ? err : fnfErr;
    VfsNode* b = resolveNode(vRef2, dir2, path2, &err);
    if (!b) return err != noErr ? err : fnfErr;
    if (a->isDir || b->isDir) return -1302; // notAFileErr
    if (a == b) return noErr;
    for (const auto& rf : openResFiles_) {  // cached resource maps can't follow a swap
        if (rf.nodeId == a->id || rf.nodeId == b->id) return fBsyErr;
    }
    std::swap(a->dataFork, b->dataFork);
    std::swap(a->resFork, b->resFork);
    std::swap(a->resForkSizeHint, b->resForkSizeHint);
    std::swap(a->modDate, b->modDate);
    for (auto& f : openFiles_) {           // FCBs follow the data they were reading
        if (f.nodeId == a->id) f.nodeId = b->id;
        else if (f.nodeId == b->id) f.nodeId = a->id;
    }
    if (a->userOwned) persistNodeIfEnabled(*a);
    if (b->userOwned) persistNodeIfEnabled(*b);
    return noErr;
}

int16_t MacVFS::catMove(int16_t vRefNum, int32_t dirID, const std::string& srcPath, int32_t newDirID,
                        const std::string& dstPath) {
    int16_t err = noErr;
    VfsNode* src = resolveNode(vRefNum, dirID, srcPath, &err);
    if (!src) return err;
    if (src->id == ROOT_DIR_ID) return badMovErr;

    VfsNode* dstDir = resolveNode(vRefNum, newDirID, dstPath, &err);
    if (!dstDir || !dstDir->isDir) return dirNFErr;

    if (src->isDir) {
        int32_t cur = dstDir->id;
        for (int hop = 0; hop < 256 && cur >= ROOT_DIR_ID; ++hop) {
            if (cur == src->id) return badMovErr;
            const VfsNode* anc = findNodeById(cur);
            if (!anc) break;
            cur = anc->parentId;
        }
    }

    if (src->parentId == dstDir->id) return noErr;
    if (findChild(dstDir->id, src->name)) return dupFNErr;

    int32_t oldParentId = src->parentId;
    if (src->userOwned) removePersistedNodeIfEnabled(*src);
    uint32_t now = nowMacSeconds();
    src->parentId = dstDir->id;
    src->modDate = now;
    dstDir->modDate = now;
    if (VfsNode* oldParent = findNodeById(oldParentId)) oldParent->modDate = now;
    if (src->userOwned) persistNodeIfEnabled(*src);
    return noErr;
}

int16_t MacVFS::pbOpenFork(uint32_t pb, bool isHFS, bool isResFork, Memory& mem) {
    uint32_t namePtr = mem.maskAddr(mem.read32(pb + 18));
    int16_t vRefNum  = static_cast<int16_t>(mem.read16(pb + 22));
    uint8_t perm     = mem.read8(pb + 27);
    int32_t dirID    = isHFS ? static_cast<int32_t>(mem.read32(pb + 48)) : 0;
    std::string path = namePtr ? mem.readPString(namePtr) : "";

    int16_t refNum = 0;
    int16_t err = openFork(vRefNum, dirID, path, isResFork, perm, refNum);
    if (err == noErr) {
        mem.write16(pb + 24, static_cast<uint16_t>(refNum));
    }
    return err;
}

int16_t MacVFS::pbGetVolParms(uint32_t pb, Memory& mem) {
    uint32_t bufPtr = mem.maskAddr(mem.read32(pb + 32));
    uint32_t reqCnt = mem.read32(pb + 36);
    uint32_t act = std::min<uint32_t>(reqCnt, 20u);
    if (bufPtr && act > 0) {
        uint8_t info[20]{};
        // vMVersion = 2 (big-endian), vMAttrib = 0, local volume (vMServerAdr = 0)
        info[0] = 0x00;
        info[1] = 0x02;
        mem.writeBytes(bufPtr, info, act);
    }
    mem.write32(pb + 40, act);
    return noErr;
}

int16_t MacVFS::pbMakeFSSpec(uint32_t pb, Memory& mem) {
    uint32_t namePtr = mem.maskAddr(mem.read32(pb + 18));
    int16_t vRefNum  = static_cast<int16_t>(mem.read16(pb + 22));
    uint32_t specPtr = mem.maskAddr(mem.read32(pb + 28)); // ioMisc -> FSSpec*
    int32_t dirID    = static_cast<int32_t>(mem.read32(pb + 48));
    std::string path = namePtr ? mem.readPString(namePtr) : "";

    int32_t parentId = 0;
    std::string leaf;
    int16_t err = resolveParentAndName(vRefNum, dirID, path, parentId, leaf);
    if (err != noErr) return err;

    if (specPtr) {
        mem.write16(specPtr + 0, static_cast<uint16_t>(DEFAULT_VREFNUM));
        mem.write32(specPtr + 2, static_cast<uint32_t>(parentId));
        mem.writePString(specPtr + 6, leaf, 63);
    }
    const VfsNode* existing = (parentId == 1 && macNameEq(leaf, volumeName_))
                              ? findNodeById(ROOT_DIR_ID)
                              : findChild(parentId, leaf);
    return existing ? noErr : fnfErr;
}

int16_t MacVFS::pbGetFileInfo(uint32_t pb, bool isHFS, Memory& mem) {
    uint32_t namePtr = mem.maskAddr(mem.read32(pb + 18));
    int16_t vRefNum  = static_cast<int16_t>(mem.read16(pb + 22));
    int16_t dirIndex = static_cast<int16_t>(mem.read16(pb + 28));
    int32_t dirID    = isHFS ? static_cast<int32_t>(mem.read32(pb + 48)) : 0;

    const VfsNode* node = nullptr;
    if (dirIndex > 0) {
        int16_t realVol = DEFAULT_VREFNUM;
        int32_t baseDir = ROOT_DIR_ID;
        if (!resolveWD(vRefNum, realVol, baseDir)) return nsvErr;
        int32_t parentId = (dirID > 0) ? dirID : baseDir;
        std::vector<const VfsNode*> files;
        for (const VfsNode* c : listChildren(parentId)) {
            if (!c->isDir) files.push_back(c);
        }
        size_t idx = static_cast<size_t>(dirIndex - 1);
        if (idx >= files.size()) return fnfErr;
        node = files[idx];
        if (namePtr) mem.writePString(namePtr, node->name, 31);
    } else {
        std::string path = namePtr ? mem.readPString(namePtr) : "";
        int16_t err = noErr;
        node = resolveNode(vRefNum, dirID, path, &err);
        if (!node || node->isDir) return fnfErr;
    }

    mem.write8(pb + 30, node->locked ? 0x01u : 0x00u);
    mem.write32(pb + 32, node->fileType);
    mem.write32(pb + 36, node->creator);
    mem.write16(pb + 40, node->finderFlags);
    mem.write32(pb + 42, 0);
    mem.write16(pb + 46, 0);
    mem.write32(pb + 48, static_cast<uint32_t>(node->id));
    uint32_t dLen = static_cast<uint32_t>(node->dataFork.size());
    uint32_t rLen = nodeResForkLength(*node);
    mem.write16(pb + 52, 1);
    mem.write32(pb + 54, dLen);
    mem.write32(pb + 58, (dLen + 511u) & ~511u);
    mem.write16(pb + 62, 1);
    mem.write32(pb + 64, rLen);
    mem.write32(pb + 68, (rLen + 511u) & ~511u);
    mem.write32(pb + 72, node->createDate);
    mem.write32(pb + 76, node->modDate);
    return noErr;
}

int16_t MacVFS::pbSetFileInfo(uint32_t pb, bool isHFS, Memory& mem) {
    uint32_t namePtr = mem.maskAddr(mem.read32(pb + 18));
    int16_t vRefNum  = static_cast<int16_t>(mem.read16(pb + 22));
    int32_t dirID    = isHFS ? static_cast<int32_t>(mem.read32(pb + 48)) : 0;
    std::string path = namePtr ? mem.readPString(namePtr) : "";

    int16_t err = noErr;
    VfsNode* node = resolveNode(vRefNum, dirID, path, &err);
    if (!node || node->isDir) return fnfErr;

    node->fileType    = mem.read32(pb + 32);
    node->creator     = mem.read32(pb + 36);
    node->finderFlags = mem.read16(pb + 40);
    node->createDate  = mem.read32(pb + 72);
    node->modDate     = mem.read32(pb + 76);
    if (node->userOwned) persistNodeIfEnabled(*node);
    return noErr;
}

int16_t MacVFS::pbGetVInfo(uint32_t pb, bool isHFS, Memory& mem) {
    uint32_t namePtr = mem.maskAddr(mem.read32(pb + 18));
    int16_t vRefNum  = static_cast<int16_t>(mem.read16(pb + 22));
    int16_t volIdx   = static_cast<int16_t>(mem.read16(pb + 28));
    if (volIdx > 1) return nsvErr;
    if (volIdx < 0 && namePtr) {
        std::string reqName = mem.readPString(namePtr);
        while (reqName.size() > 1 && reqName.back() == ':') reqName.pop_back();
        if (!reqName.empty() && !macNameEq(reqName, volumeName_)) return nsvErr;
    } else if (volIdx == 0) {
        int16_t realVol = DEFAULT_VREFNUM;
        int32_t baseDir = ROOT_DIR_ID;
        if (!resolveWD(vRefNum, realVol, baseDir)) return nsvErr;
    }

    uint32_t totalFiles = 0;
    uint32_t totalDirs = 0;
    uint64_t usedBytes = 0;
    uint16_t rootFiles = 0;
    for (const auto& [id, n] : nodes_) {
        if (n.isDir) {
            if (n.id != ROOT_DIR_ID) totalDirs++;
        } else {
            totalFiles++;
            if (n.parentId == ROOT_DIR_ID) rootFiles++;
            usedBytes += n.dataFork.size() + nodeResForkLength(n);
        }
    }
    uint32_t totalBlks = 32768u;
    uint32_t usedBlks  = static_cast<uint32_t>((usedBytes + 511u) / 512u);
    uint16_t freeBlks  = static_cast<uint16_t>(usedBlks < totalBlks ? (totalBlks - usedBlks) : 0u);
    const VfsNode* rootNode = findNodeById(ROOT_DIR_ID);
    uint32_t crDate = rootNode ? rootNode->createDate : 0xA8B00000u;
    uint32_t mdDate = rootNode ? rootNode->modDate    : 0xA8B00000u;

    if (namePtr) mem.writePString(namePtr, volumeName_, 27);
    mem.write16(pb + 22, static_cast<uint16_t>(DEFAULT_VREFNUM));
    mem.write32(pb + 30, crDate);      // ioVCrDate
    mem.write32(pb + 34, mdDate);      // ioVLsMod
    mem.write16(pb + 38, 0);           // ioVAtrb
    mem.write16(pb + 40, rootFiles);   // ioVNmFls (files in root directory)
    mem.write16(pb + 42, 3);           // ioVBitMap
    mem.write16(pb + 44, 0);           // ioAllocPtr
    mem.write16(pb + 46, static_cast<uint16_t>(totalBlks)); // ioVNmAlBlks (16 MB volume)
    mem.write32(pb + 48, 512);         // ioVAlBlkSiz
    mem.write32(pb + 52, 4096);        // ioVClpSiz
    mem.write16(pb + 56, 8);           // ioAlBlSt
    mem.write32(pb + 58, static_cast<uint32_t>(nextNodeId_)); // ioVNxtCNID
    mem.write16(pb + 62, freeBlks);    // ioVFrBlk
    if (isHFS) {
        mem.write16(pb + 64, 0x4244u); // ioVSigWord = 'BD' (HFS)
        mem.write16(pb + 66, 1);       // ioVDrvInfo
        mem.write16(pb + 68, static_cast<uint16_t>(-5)); // ioVDRefNum
        mem.write16(pb + 70, 0);       // ioVFSID
        mem.write32(pb + 72, 0);       // ioVBkUp
        mem.write16(pb + 76, 0);       // ioVSeqNum
        mem.write32(pb + 78, 1);       // ioVWrCnt
        mem.write32(pb + 82, totalFiles); // ioVFilCnt
        mem.write32(pb + 86, totalDirs);  // ioVDirCnt
        mem.zeroBytes(pb + 90, 32);       // ioVFndrInfo[8]
        mem.write32(pb + 90, static_cast<uint32_t>(SYS_DIR_ID)); // Blessed System Folder dirID
    }
    return noErr;
}

int16_t MacVFS::pbGetVol(uint32_t pb, bool isHFS, Memory& mem) {
    uint32_t namePtr = mem.maskAddr(mem.read32(pb + 18));
    if (namePtr) mem.writePString(namePtr, volumeName_, 27);
    mem.write16(pb + 22, static_cast<uint16_t>(curVRefNum_));
    if (isHFS) {
        mem.write16(pb + 32, static_cast<uint16_t>(DEFAULT_VREFNUM)); // ioWDVRefNum
        mem.write32(pb + 48, static_cast<uint32_t>(curDirID_));       // ioWDDirID
    }
    return noErr;
}

int16_t MacVFS::pbSetVol(uint32_t pb, bool isHFS, Memory& mem) {
    uint32_t namePtr = mem.maskAddr(mem.read32(pb + 18));
    int16_t vRefNum  = static_cast<int16_t>(mem.read16(pb + 22));
    int32_t dirID    = isHFS ? static_cast<int32_t>(mem.read32(pb + 48)) : 0;
    std::string path = namePtr ? mem.readPString(namePtr) : "";

    // Classic Mac OS PBGetVol returns (volName without ':', wdRefNum). Passing that pair
    // back to PBSetVol/PBHSetVol (as ResEdit 2.1.3 does) must select the WD's dirID (or
    // ROOT_DIR_ID for the real volume refNum) rather than failing fnfErr (-43).
    if (!path.empty()) {
        std::string trimmed = path;
        while (trimmed.size() > 1 && trimmed.back() == ':') trimmed.pop_back();
        if (macNameEq(trimmed, volumeName_)) {
            int16_t realVol = DEFAULT_VREFNUM;
            int32_t baseDir = ROOT_DIR_ID;
            if (resolveWD(vRefNum, realVol, baseDir)) {
                int32_t checkDir = (dirID > 0) ? dirID : baseDir;
                if (!findChild(checkDir, trimmed)) {
                    path.clear();
                }
            }
        }
    }

    int16_t err = noErr;
    const VfsNode* n = resolveNode(vRefNum, dirID, path, &err);
    if (!n || !n->isDir) return (err != noErr) ? err : dirNFErr;

    curDirID_ = n->id;
    // Update curVRefNum_ to a matching WD if one exists, otherwise keep real volume refNum
    curVRefNum_ = DEFAULT_VREFNUM;
    for (const auto& wd : wds_) {
        if (wd.dirID == curDirID_) {
            curVRefNum_ = wd.wdRefNum;
            break;
        }
    }
    return noErr;
}

int16_t MacVFS::handleHFSDispatch(M68kCPU& cpu, Memory& mem, bool isHFS) {
    uint32_t pb = mem.maskAddr(cpu.a[0]);
    if (!pb) return paramErr;
    uint16_t sel = static_cast<uint16_t>(cpu.d[0] & 0xFFFFu);

    switch (sel) {
        case 0x0001: return pbOpenWD(pb, mem);
        case 0x0002: return pbCloseWD(pb, mem);
        case 0x0005: return pbCatMove(pb, mem);
        case 0x0006: return pbDirCreate(pb, mem);
        case 0x0007: return pbGetWDInfo(pb, mem);
        case 0x0008: return pbGetFCBInfo(pb, mem);
        case 0x0009: return pbGetCatInfo(pb, mem);
        case 0x000A: return pbSetCatInfo(pb, mem);
        case 0x000B: return noErr; // PBSetVolInfo
        case 0x0010: // PBLockRange
        case 0x0011: { // PBUnlockRange
            mem.write32(pb + 40, mem.read32(pb + 36)); // ioActCount = ioReqCount
            return noErr;
        }
        case 0x001A: return pbOpenFork(pb, isHFS, false, mem); // PBOpenDF (0xA060) vs PBHOpenDF (0xA260)
        case 0x0018: return pbCatSearch(pb, mem);             // PBCatSearch
        case 0x001B: return pbMakeFSSpec(pb, mem);            // FSMakeFSSpec
        case 0x0030: return pbGetVolParms(pb, mem);           // PBHGetVolParms
        case 0x0060: return pbOpenFork(pb, true, false, mem); // PBHOpenDeny
        case 0x0061: return pbOpenFork(pb, true, true, mem);  // PBHOpenRFDeny
        default:     return paramErr;
    }
}

bool MacVFS::handleOSTrap(uint16_t op, M68kCPU& cpu, Memory& mem) {
    // Strip async bit (0x0400); check HFS bit (0x0200)
    bool isHFS = (op & 0x0200u) != 0;
    uint16_t base = op & 0xF9FFu; // Clears bits 9 (HFS) and 10 (async)
    uint32_t pb = mem.maskAddr(cpu.a[0]);

    auto finish = [&](int16_t err) -> bool {
        if (pb) mem.write16(pb + 16, static_cast<uint16_t>(err)); // ioResult
        cpu.d[0] = static_cast<uint32_t>(static_cast<int32_t>(err));
        cpu.setNZ(cpu.d[0], 2);
        return true;
    };

    switch (base) {
        case 0xA000: { // _Open / _HOpen
            // Pass Device Manager driver opens ('.'-prefixed names like ".Sound") back to Toolbox
            if (!isHFS && pb) {
                uint32_t namePtr = mem.maskAddr(mem.read32(pb + 18));
                if (namePtr && mem.read8(namePtr) > 0 && mem.read8(namePtr + 1) == '.') {
                    return false;
                }
            }
            return finish(pb ? pbOpenFork(pb, isHFS, false, mem) : paramErr);
        }
        case 0xA001: { // _Close
            if (!pb) return finish(paramErr);
            int16_t refNum = static_cast<int16_t>(mem.read16(pb + 24));
            if (refNum < 0) return false; // Device Manager driver refNum (e.g. -4 = .Sound)
            return finish(closeFork(refNum));
        }
        case 0xA002: { // _Read
            if (!pb) return finish(paramErr);
            int16_t refNum   = static_cast<int16_t>(mem.read16(pb + 24));
            if (refNum < 0) return false; // Device Manager driver refNum
            uint32_t bufPtr  = mem.maskAddr(mem.read32(pb + 32));
            uint32_t reqCnt  = mem.read32(pb + 36);
            uint16_t posMode = mem.read16(pb + 44);
            int32_t  posOff  = static_cast<int32_t>(mem.read32(pb + 46));
            std::vector<uint8_t> tmp(reqCnt);
            uint32_t act = 0, newPos = 0;
            int16_t err = readFork(refNum, tmp.data(), reqCnt, posMode, posOff, act, newPos);
            if (act > 0 && bufPtr) mem.writeBytes(bufPtr, tmp.data(), act);
            mem.write32(pb + 40, act);
            mem.write32(pb + 46, newPos);
            return finish(err);
        }
        case 0xA003: { // _Write
            if (!pb) return finish(paramErr);
            int16_t refNum   = static_cast<int16_t>(mem.read16(pb + 24));
            if (refNum < 0) return false; // Device Manager driver refNum (e.g. -4 = .Sound StartSound)
            uint32_t bufPtr  = mem.maskAddr(mem.read32(pb + 32));
            uint32_t reqCnt  = mem.read32(pb + 36);
            uint16_t posMode = mem.read16(pb + 44);
            int32_t  posOff  = static_cast<int32_t>(mem.read32(pb + 46));
            std::vector<uint8_t> tmp(reqCnt);
            if (reqCnt > 0 && bufPtr) mem.readBytes(bufPtr, tmp.data(), reqCnt);
            uint32_t act = 0, newPos = 0;
            int16_t err = writeFork(refNum, tmp.data(), reqCnt, posMode, posOff, act, newPos);
            mem.write32(pb + 40, act);
            mem.write32(pb + 46, newPos);
            return finish(err);
        }
        case 0xA007: // _GetVInfo / _HGetVInfo
            return finish(pb ? pbGetVInfo(pb, isHFS, mem) : paramErr);
        case 0xA008: { // _Create / _HCreate
            if (!pb) return finish(paramErr);
            uint32_t namePtr = mem.maskAddr(mem.read32(pb + 18));
            int16_t vRefNum  = static_cast<int16_t>(mem.read16(pb + 22));
            int32_t dirID    = isHFS ? static_cast<int32_t>(mem.read32(pb + 48)) : 0;
            std::string path = namePtr ? mem.readPString(namePtr) : "";
            return finish(createFile(vRefNum, dirID, path));
        }
        case 0xA009: { // _Delete / _HDelete
            if (!pb) return finish(paramErr);
            uint32_t namePtr = mem.maskAddr(mem.read32(pb + 18));
            int16_t vRefNum  = static_cast<int16_t>(mem.read16(pb + 22));
            int32_t dirID    = isHFS ? static_cast<int32_t>(mem.read32(pb + 48)) : 0;
            std::string path = namePtr ? mem.readPString(namePtr) : "";
            return finish(deleteItem(vRefNum, dirID, path));
        }
        case 0xA00A: // _OpenRF / _HOpenRF
            return finish(pb ? pbOpenFork(pb, isHFS, true, mem) : paramErr);
        case 0xA00B: { // _Rename / _HRename
            if (!pb) return finish(paramErr);
            uint32_t namePtr = mem.maskAddr(mem.read32(pb + 18));
            int16_t vRefNum  = static_cast<int16_t>(mem.read16(pb + 22));
            uint32_t newPtr  = mem.maskAddr(mem.read32(pb + 28)); // ioMisc = new name
            int32_t dirID    = isHFS ? static_cast<int32_t>(mem.read32(pb + 48)) : 0;
            std::string oldP = namePtr ? mem.readPString(namePtr) : "";
            std::string newP = newPtr ? mem.readPString(newPtr) : "";
            return finish(renameItem(vRefNum, dirID, oldP, newP));
        }
        case 0xA00C: // _GetFileInfo / _HGetFileInfo
            return finish(pb ? pbGetFileInfo(pb, isHFS, mem) : paramErr);
        case 0xA00D: // _SetFileInfo / _HSetFileInfo
            return finish(pb ? pbSetFileInfo(pb, isHFS, mem) : paramErr);
        case 0xA00E: // _UnmountVol
        case 0xA010: // _Allocate
            return finish(noErr);
        case 0xA013: // _FlushVol
            if (!hostPersistDir_.empty()) {
                for (const auto& [nid, n] : nodes_) {
                    if (n.userOwned) persistNodeIfEnabled(n);
                }
            }
            return finish(noErr);
        case 0xA011: { // _GetEOF
            if (!pb) return finish(paramErr);
            int16_t refNum = static_cast<int16_t>(mem.read16(pb + 24));
            uint32_t eof = 0;
            int16_t err = getEOF(refNum, eof);
            if (err == noErr) mem.write32(pb + 28, eof); // ioMisc = LEOF
            return finish(err);
        }
        case 0xA012: { // _SetEOF
            if (!pb) return finish(paramErr);
            int16_t refNum = static_cast<int16_t>(mem.read16(pb + 24));
            uint32_t newEof = mem.read32(pb + 28); // ioMisc = new LEOF
            return finish(setEOF(refNum, newEof));
        }
        case 0xA014: // _GetVol / _HGetVol
            return finish(pb ? pbGetVol(pb, isHFS, mem) : paramErr);
        case 0xA015: // _SetVol / _HSetVol
            return finish(pb ? pbSetVol(pb, isHFS, mem) : paramErr);
        case 0xA018: { // _GetFPos
            if (!pb) return finish(paramErr);
            int16_t refNum = static_cast<int16_t>(mem.read16(pb + 24));
            uint32_t pos = 0;
            int16_t err = getFPos(refNum, pos);
            if (err == noErr) mem.write32(pb + 46, pos);
            return finish(err);
        }
        case 0xA041: // _SetFilLock / _HSetFilLock
        case 0xA042: { // _RstFilLock / _HRstFilLock
            if (!pb) return finish(paramErr);
            uint32_t namePtr = mem.maskAddr(mem.read32(pb + 18));
            int16_t vRefNum  = static_cast<int16_t>(mem.read16(pb + 22));
            int32_t dirID    = isHFS ? static_cast<int32_t>(mem.read32(pb + 48)) : 0;
            int16_t err = noErr;
            VfsNode* n = resolveNode(vRefNum, dirID, namePtr ? mem.readPString(namePtr) : "", &err);
            if (!n) return finish(err);
            n->locked = (base == 0xA041);
            return finish(noErr);
        }
        case 0xA044: { // _SetFPos
            if (!pb) return finish(paramErr);
            int16_t refNum   = static_cast<int16_t>(mem.read16(pb + 24));
            uint16_t posMode = mem.read16(pb + 44);
            int32_t posOff   = static_cast<int32_t>(mem.read32(pb + 46));
            uint32_t newPos = 0;
            int16_t err = setFPos(refNum, posMode, posOff, newPos);
            mem.write32(pb + 46, newPos);
            return finish(err);
        }
        case 0xA060: // _HFSDispatch / _FSDispatch
            return finish(handleHFSDispatch(cpu, mem, isHFS));
        default:
            return false;
    }
}

// =========================================================================
// 68k Multi-File Resource Manager Trap Dispatcher
// =========================================================================

bool MacVFS::handleResourceTrap(uint16_t op, M68kCPU& cpu, Memory& mem, bool& resLoadEnabled) {
    switch (op) {
        case 0xA994: { // _CurResFile() -> int16
            mem.write16(cpu.a[7], static_cast<uint16_t>(curResFile_));
            return true;
        }
        case 0xA997: { // _OpenResFile(fileName: Str255) -> int16
            uint32_t namePtr = mem.maskAddr(cpu.pop32());
            std::string path = namePtr ? mem.readPString(namePtr) : "";
            int16_t ref = openResFile(path, &mem);
            mem.write16(cpu.a[7], static_cast<uint16_t>(ref));
            return true;
        }
        case 0xA9C4: { // _OpenRFPerm(fileName: Str255, vRefNum: int16, perm: SignedByte) -> int16
            uint16_t permWord = cpu.pop16();
            int16_t vRefNum   = static_cast<int16_t>(cpu.pop16());
            uint32_t namePtr  = mem.maskAddr(cpu.pop32());
            int8_t perm = static_cast<int8_t>((permWord >> 8) ? (permWord >> 8) : (permWord & 0xFF));
            std::string path = namePtr ? mem.readPString(namePtr) : "";
            int16_t ref = openRFPerm(path, vRefNum, perm, &mem);
            mem.write16(cpu.a[7], static_cast<uint16_t>(ref));
            return true;
        }
        case 0xA81A: { // _HOpenResFile(vRefNum: int16, dirID: int32, fileName: Str255, perm: SignedByte) -> int16
            uint16_t permWord = cpu.pop16();
            uint32_t namePtr  = mem.maskAddr(cpu.pop32());
            int32_t dirID     = static_cast<int32_t>(cpu.pop32());
            int16_t vRefNum   = static_cast<int16_t>(cpu.pop16());
            int8_t perm = static_cast<int8_t>((permWord >> 8) ? (permWord >> 8) : (permWord & 0xFF));
            std::string path = namePtr ? mem.readPString(namePtr) : "";
            int16_t ref = hOpenResFile(vRefNum, dirID, path, perm, &mem);
            mem.write16(cpu.a[7], static_cast<uint16_t>(ref));
            return true;
        }
        case 0xA9B1: { // _CreateResFile(fileName: Str255)
            uint32_t namePtr = mem.maskAddr(cpu.pop32());
            createResFile(namePtr ? mem.readPString(namePtr) : "", &mem);
            return true;
        }
        case 0xA81B: { // _HCreateResFile(vRefNum: int16, dirID: int32, fileName: Str255)
            uint32_t namePtr = mem.maskAddr(cpu.pop32());
            int32_t dirID    = static_cast<int32_t>(cpu.pop32());
            int16_t vRefNum  = static_cast<int16_t>(cpu.pop16());
            hCreateResFile(vRefNum, dirID, namePtr ? mem.readPString(namePtr) : "", &mem);
            return true;
        }
        case 0xA998: { // _UseResFile(refNum: int16)
            int16_t refNum = static_cast<int16_t>(cpu.pop16());
            useResFile(refNum, &mem);
            return true;
        }
        case 0xA999: { // _UpdateResFile(refNum: int16)
            int16_t refNum = static_cast<int16_t>(cpu.pop16());
            updateResFile(refNum, &mem);
            return true;
        }
        case 0xA99A: { // _CloseResFile(refNum: int16)
            int16_t refNum = static_cast<int16_t>(cpu.pop16());
            closeResFile(refNum, &mem);
            return true;
        }
        case 0xA99B: { // _SetResLoad(load: Boolean)
            uint16_t b = cpu.pop16();
            resLoadEnabled = ((b & 0xFF00u) != 0) || ((b & 0x00FFu) != 0);
            setResErr(noErr, &mem);
            return true;
        }
        case 0xA99C: // _CountResources(theType) -> int16
        case 0xA80D: { // _Count1Resources(theType) -> int16
            uint32_t type = cpu.pop32();
            int16_t cnt = countResources(type, op == 0xA80D);
            setResErr(noErr, &mem);
            mem.write16(cpu.a[7], static_cast<uint16_t>(cnt));
            return true;
        }
        case 0xA99D: // _GetIndResource(theType, index) -> Handle
        case 0xA80E: { // _Get1IndResource(theType, index) -> Handle
            int16_t idx = static_cast<int16_t>(cpu.pop16());
            uint32_t type = cpu.pop32();
            uint32_t h = getIndResourceHandle(mem, type, idx, op == 0xA80E, resLoadEnabled);
            mem.write32(cpu.a[7], h);
            return true;
        }
        case 0xA99E: // _CountTypes() -> int16
        case 0xA81C: { // _Count1Types() -> int16
            int16_t cnt = countTypes(op == 0xA81C);
            setResErr(noErr, &mem);
            mem.write16(cpu.a[7], static_cast<uint16_t>(cnt));
            return true;
        }
        case 0xA99F: // _GetIndType(VAR theType, index)
        case 0xA80F: { // _Get1IndType(VAR theType, index)
            int16_t idx = static_cast<int16_t>(cpu.pop16());
            uint32_t typePtr = mem.maskAddr(cpu.pop32());
            uint32_t t = getIndType(idx, op == 0xA80F);
            if (typePtr) mem.write32(typePtr, t);
            setResErr(t ? noErr : resNotFound, &mem);
            return true;
        }
        case 0xA9A0: // _GetResource(theType, theID) -> Handle
        case 0xA81F: { // _Get1Resource(theType, theID) -> Handle
            int16_t id = static_cast<int16_t>(cpu.pop16());
            uint32_t type = cpu.pop32();
            uint32_t h = loadResourceHandle(mem, type, id, op == 0xA81F, resLoadEnabled);
            mem.write32(cpu.a[7], h);
            return true;
        }
        case 0xA9A1: // _GetNamedResource(theType, name) -> Handle
        case 0xA820: { // _Get1NamedResource(theType, name) -> Handle
            uint32_t namePtr = mem.maskAddr(cpu.pop32());
            uint32_t type = cpu.pop32();
            std::string name = namePtr ? mem.readPString(namePtr) : "";
            uint32_t h = loadNamedResourceHandle(mem, type, name, op == 0xA820, resLoadEnabled);
            mem.write32(cpu.a[7], h);
            return true;
        }
        case 0xA9A2: { // _LoadResource(theResource)
            uint32_t h = cpu.pop32();
            loadResource(mem, h);
            return true;
        }
        case 0xA9A3: { // _ReleaseResource(theResource)
            uint32_t h = cpu.pop32();
            releaseResource(mem, h);
            return true;
        }
        case 0xA9A4: { // _HomeResFile(theResource) -> int16
            uint32_t h = cpu.pop32();
            int16_t ref = homeResFile(h, &mem);
            mem.write16(cpu.a[7], static_cast<uint16_t>(ref));
            return true;
        }
        case 0xA9A5: { // _SizeResource(theResource) -> long
            uint32_t h = cpu.pop32();
            int32_t sz = sizeResource(mem, h);
            mem.write32(cpu.a[7], static_cast<uint32_t>(sz));
            return true;
        }
        case 0xA821: { // _GetMaxResourceSize(theResource) -> long (resNotFound / -1 if not in open map)
            uint32_t h = cpu.pop32();
            int16_t home = homeResFile(h, &mem);
            int32_t sz = (home != -1) ? sizeResource(mem, h) : -1;
            mem.write32(cpu.a[7], static_cast<uint32_t>(sz));
            return true;
        }
        case 0xA9A6: { // _GetResAttrs(theResource) -> int16
            uint32_t h = cpu.pop32();
            mem.write16(cpu.a[7], getResAttrs(h, &mem));
            return true;
        }
        case 0xA9A7: { // _SetResAttrs(theResource, attrs)
            uint16_t attrs = cpu.pop16();
            uint32_t h = cpu.pop32();
            setResAttrs(h, attrs, &mem);
            return true;
        }
        case 0xA9A8: { // _GetResInfo(theResource, VAR theID, VAR theType, VAR name)
            uint32_t namePtr = mem.maskAddr(cpu.pop32());
            uint32_t typePtr = mem.maskAddr(cpu.pop32());
            uint32_t idPtr   = mem.maskAddr(cpu.pop32());
            uint32_t h       = cpu.pop32();
            int16_t id = 0;
            uint32_t type = 0;
            std::string name;
            if (getResInfo(h, id, type, name, &mem)) {
                if (idPtr) mem.write16(idPtr, static_cast<uint16_t>(id));
                if (typePtr) mem.write32(typePtr, type);
                if (namePtr) mem.writePString(namePtr, name);
            }
            return true;
        }
        case 0xA9A9: { // _SetResInfo(theResource, theID, name)
            uint32_t namePtr = mem.maskAddr(cpu.pop32());
            int16_t id = static_cast<int16_t>(cpu.pop16());
            uint32_t h = cpu.pop32();
            std::string newName;
            if (namePtr) {
                newName = mem.readPString(namePtr);
            } else {
                int16_t curId = 0;
                uint32_t curType = 0;
                getResInfo(h, curId, curType, newName, &mem);
            }
            setResInfo(h, id, newName, &mem);
            return true;
        }
        case 0xA9AA: { // _ChangedResource(theResource)
            uint32_t h = cpu.pop32();
            changedResource(mem, h);
            return true;
        }
        case 0xA9AB: { // _AddResource(theData, theType, theID, name)
            uint32_t namePtr = mem.maskAddr(cpu.pop32());
            int16_t id = static_cast<int16_t>(cpu.pop16());
            uint32_t type = cpu.pop32();
            uint32_t h = cpu.pop32();
            addResource(mem, h, type, id, namePtr ? mem.readPString(namePtr) : "");
            return true;
        }
        case 0xA9AC: // legacy alias in older code
        case 0xA9AD: { // _RmveResource(theResource)
            uint32_t h = cpu.pop32();
            rmveResource(mem, h);
            return true;
        }
        case 0xA9AF: { // _ResError() -> int16
            mem.write16(cpu.a[7], mem.read16(lm::ResErr));
            return true;
        }
        case 0xA9B0: { // _WriteResource(theResource)
            uint32_t h = cpu.pop32();
            writeResource(mem, h);
            return true;
        }
        case 0xA992: { // _DetachResource(theResource)
            uint32_t h = cpu.pop32();
            detachResource(mem, h);
            return true;
        }
        case 0xA9C1: // _UniqueID(theType) -> int16
        case 0xA810: { // _Unique1ID(theType) -> int16
            uint32_t type = cpu.pop32();
            int16_t id = uniqueID(type, op == 0xA810);
            setResErr(noErr, &mem);
            mem.write16(cpu.a[7], static_cast<uint16_t>(id));
            return true;
        }
        case 0xA9F6: { // _GetResFileAttrs(refNum) -> int16
            int16_t ref = static_cast<int16_t>(cpu.pop16());
            mem.write16(cpu.a[7], getResFileAttrs(ref, &mem));
            return true;
        }
        case 0xA9F7: { // _SetResFileAttrs(refNum, attrs)
            uint16_t attrs = cpu.pop16();
            int16_t ref = static_cast<int16_t>(cpu.pop16());
            setResFileAttrs(ref, attrs, &mem);
            return true;
        }
        default:
            return false;
    }
}

} // namespace mac
