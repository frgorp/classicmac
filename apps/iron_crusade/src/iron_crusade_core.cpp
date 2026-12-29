#include "iron_crusade_core.h"
#include "iron_crusade_atlas.h"
#include "iron_crusade_sfx.h"
#include <stddef.h>

namespace iron_crusade {

namespace {

inline int32_t icAbs(int32_t v) { return v < 0 ? -v : v; }
inline int32_t icMin(int32_t a, int32_t b) { return a < b ? a : b; }
inline int32_t icMax(int32_t a, int32_t b) { return a > b ? a : b; }
inline int32_t icClamp(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : (v > hi ? hi : v); }

inline uint32_t nextRng(GameState* st) {
    uint32_t x = st->rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    st->rng = x ? x : 0xA3C59AC3u;
    return st->rng;
}

inline int32_t icSqrt(uint32_t n) {
    uint32_t res = 0u;
    uint32_t bit = 1u << 30;
    while (bit > n) bit >>= 2;
    while (bit != 0u) {
        if (n >= res + bit) {
            n -= res + bit;
            res = (res >> 1) + bit;
        } else {
            res >>= 1;
        }
        bit >>= 2;
    }
    return static_cast<int32_t>(res);
}

inline uint32_t packRGB(uint8_t r, uint8_t g, uint8_t b) {
    return (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | static_cast<uint32_t>(b);
}

inline uint32_t blendRGB(uint32_t dst, uint32_t src, uint32_t alpha255) {
    uint32_t inv = 255u - alpha255;
    uint32_t r = (((dst >> 16) & 0xFFu) * inv + ((src >> 16) & 0xFFu) * alpha255) >> 8;
    uint32_t g = (((dst >> 8) & 0xFFu) * inv + ((src >> 8) & 0xFFu) * alpha255) >> 8;
    uint32_t b = ((dst & 0xFFu) * inv + (src & 0xFFu) * alpha255) >> 8;
    return (r << 16) | (g << 8) | b;
}

inline uint32_t brightenRGB(uint32_t c, int dr, int dg, int db) {
    int r = icMin(255, static_cast<int>((c >> 16) & 0xFFu) + dr);
    int g = icMin(255, static_cast<int>((c >> 8) & 0xFFu) + dg);
    int b = icMin(255, static_cast<int>(c & 0xFFu) + db);
    return (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | static_cast<uint32_t>(b);
}

inline uint32_t dimRGB(uint32_t c, uint32_t num, uint32_t den) {
    uint32_t r = (((c >> 16) & 0xFFu) * num) / den;
    uint32_t g = (((c >> 8) & 0xFFu) * num) / den;
    uint32_t b = ((c & 0xFFu) * num) / den;
    return (r << 16) | (g << 8) | b;
}

inline void putPx(uint32_t* fb, int x, int y, uint32_t col) {
    if (x >= 0 && x < kScreenW && y >= 0 && y < kScreenH) fb[y * kScreenW + x] = col;
}

inline void putPxClip(uint32_t* fb, int x, int y, uint32_t col, int minY, int maxY) {
    if (x >= 0 && x < kScreenW && y >= minY && y < maxY) fb[y * kScreenW + x] = col;
}

inline void putPxClipBlend(uint32_t* fb, int x, int y, uint32_t col, uint32_t a, int minY, int maxY) {
    if (x >= 0 && x < kScreenW && y >= minY && y < maxY) {
        uint32_t& p = fb[y * kScreenW + x];
        p = blendRGB(p, col, a);
    }
}

void fillRectClip(uint32_t* fb, int x0, int y0, int w, int h, uint32_t col, int minY = 0, int maxY = kScreenH) {
    int x1 = icMin(kScreenW, x0 + w);
    int y1 = icMin(maxY, y0 + h);
    if (x0 < 0) x0 = 0;
    if (y0 < minY) y0 = minY;
    for (int y = y0; y < y1; ++y) {
        uint32_t* row = fb + y * kScreenW;
        for (int x = x0; x < x1; ++x) row[x] = col;
    }
}

void fillRectBlend(uint32_t* fb, int x0, int y0, int w, int h, uint32_t col, uint32_t a, int minY = 0, int maxY = kScreenH) {
    int x1 = icMin(kScreenW, x0 + w);
    int y1 = icMin(maxY, y0 + h);
    if (x0 < 0) x0 = 0;
    if (y0 < minY) y0 = minY;
    for (int y = y0; y < y1; ++y) {
        uint32_t* row = fb + y * kScreenW;
        for (int x = x0; x < x1; ++x) row[x] = blendRGB(row[x], col, a);
    }
}

void frameRect(uint32_t* fb, int x, int y, int w, int h, uint32_t col, int minY = 0, int maxY = kScreenH) {
    fillRectClip(fb, x, y, w, 1, col, minY, maxY);
    fillRectClip(fb, x, y + h - 1, w, 1, col, minY, maxY);
    fillRectClip(fb, x, y, 1, h, col, minY, maxY);
    fillRectClip(fb, x + w - 1, y, 1, h, col, minY, maxY);
}

void drawBevelPanel(uint32_t* fb, int x, int y, int w, int h, uint32_t fill, uint32_t hi, uint32_t lo) {
    fillRectClip(fb, x, y, w, h, fill);
    fillRectClip(fb, x, y, w, 1, hi);
    fillRectClip(fb, x, y, 1, h, hi);
    fillRectClip(fb, x, y + h - 1, w, 1, lo);
    fillRectClip(fb, x + w - 1, y, 1, h, lo);
}

void fillCircleClip(uint32_t* fb, int cx, int cy, int r, uint32_t col, int minY = 0, int maxY = kScreenH) {
    int r2 = r * r;
    for (int dy = -r; dy <= r; ++dy) {
        int py = cy + dy;
        if (py < minY || py >= maxY) continue;
        for (int dx = -r; dx <= r; ++dx) {
            if (dx * dx + dy * dy <= r2) {
                int px = cx + dx;
                if (px >= 0 && px < kScreenW) fb[py * kScreenW + px] = col;
            }
        }
    }
}

void fillCircleBlend(uint32_t* fb, int cx, int cy, int r, uint32_t col, uint32_t a, int minY = 0, int maxY = kScreenH) {
    int r2 = r * r;
    for (int dy = -r; dy <= r; ++dy) {
        int py = cy + dy;
        if (py < minY || py >= maxY) continue;
        for (int dx = -r; dx <= r; ++dx) {
            if (dx * dx + dy * dy <= r2) putPxClipBlend(fb, cx + dx, py, col, a, minY, maxY);
        }
    }
}

void fillEllipseBlend(uint32_t* fb, int cx, int cy, int rx, int ry, uint32_t col, uint32_t a, int minY, int maxY) {
    if (rx < 1 || ry < 1) return;
    int rx2 = rx * rx;
    int ry2 = ry * ry;
    int rhs = rx2 * ry2;
    for (int dy = -ry; dy <= ry; ++dy) {
        int py = cy + dy;
        if (py < minY || py >= maxY) continue;
        int dyTerm = dy * dy * rx2;
        for (int dx = -rx; dx <= rx; ++dx) {
            if (dx * dx * ry2 + dyTerm <= rhs) putPxClipBlend(fb, cx + dx, py, col, a, minY, maxY);
        }
    }
}

void drawEllipseOutline(uint32_t* fb, int cx, int cy, int rx, int ry, uint32_t col, int minY, int maxY) {
    if (rx < 1 || ry < 1) return;
    int64_t rx2 = static_cast<int64_t>(rx) * rx;
    int64_t ry2 = static_cast<int64_t>(ry) * ry;
    int64_t x = 0, y = ry;
    int64_t dx = 0, dy = 2 * rx2 * y;
    int64_t d1 = ry2 - rx2 * ry + rx2 / 4;
    auto plot4 = [&](int px, int py) {
        putPxClip(fb, cx + px, cy + py, col, minY, maxY);
        putPxClip(fb, cx - px, cy + py, col, minY, maxY);
        putPxClip(fb, cx + px, cy - py, col, minY, maxY);
        putPxClip(fb, cx - px, cy - py, col, minY, maxY);
    };
    while (dx < dy) {
        plot4(static_cast<int>(x), static_cast<int>(y));
        ++x;
        dx += 2 * ry2;
        if (d1 < 0) d1 += dx + ry2;
        else { --y; dy -= 2 * rx2; d1 += dx - dy + ry2; }
    }
    int64_t d2 = ry2 * (x * 2 + 1) * (x * 2 + 1) / 4 + rx2 * (y - 1) * (y - 1) - rx2 * ry2;
    while (y >= 0) {
        plot4(static_cast<int>(x), static_cast<int>(y));
        --y;
        dy -= 2 * rx2;
        if (d2 > 0) d2 += rx2 - dy;
        else { ++x; dx += 2 * ry2; d2 += dx - dy + rx2; }
    }
}

void drawLineClip(uint32_t* fb, int x0, int y0, int x1, int y1, uint32_t col, int minY = 0, int maxY = kScreenH) {
    int dx = icAbs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -icAbs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        putPxClip(fb, x0, y0, col, minY, maxY);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

// Inline 5x7 uppercase bitmap font (zero external font tables!)
uint8_t glyphRow(char ch, int row) {
    if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - 'a' + 'A');
    switch (ch) {
        case 'A': return row == 0 ? 0x0E : (row == 3 ? 0x1F : 0x11);
        case 'B': return (row == 0 || row == 3 || row == 6) ? 0x1E : 0x11;
        case 'C': return (row == 0 || row == 6) ? 0x0E : (row == 1 || row == 5 ? 0x11 : 0x10);
        case 'D': return (row == 0 || row == 6) ? 0x1E : 0x11;
        case 'E': return (row == 0 || row == 6) ? 0x1F : (row == 3 ? 0x1E : 0x10);
        case 'F': return row == 0 ? 0x1F : (row == 3 ? 0x1E : 0x10);
        case 'G': return row == 0 || row == 6 ? 0x0E : (row == 1 ? 0x10 : (row == 3 ? 0x17 : (row == 2 ? 0x10 : 0x11)));
        case 'H': return row == 3 ? 0x1F : 0x11;
        case 'I': return (row == 0 || row == 6) ? 0x0E : 0x04;
        case 'J': return row == 6 ? 0x0C : (row == 5 ? 0x12 : (row == 0 ? 0x07 : 0x02));
        case 'K': return (row == 0 || row == 6) ? 0x11 : ((row == 1 || row == 5) ? 0x12 : ((row == 2 || row == 4) ? 0x14 : 0x18));
        case 'L': return row == 6 ? 0x1F : 0x10;
        case 'M': return row == 0 ? 0x11 : (row == 1 ? 0x1B : (row == 2 ? 0x15 : 0x11));
        case 'N': return row == 0 || row == 6 ? 0x11 : (row == 1 ? 0x19 : (row == 2 ? 0x15 : (row == 3 ? 0x13 : 0x11)));
        case 'O': return (row == 0 || row == 6) ? 0x0E : 0x11;
        case 'P': return (row == 0 || row == 3) ? 0x1E : (row < 3 ? 0x11 : 0x10);
        case 'Q': return row == 0 ? 0x0E : (row == 5 ? 0x12 : (row == 6 ? 0x0D : (row == 4 ? 0x15 : 0x11)));
        case 'R': return (row == 0 || row == 3) ? 0x1E : (row < 3 ? 0x11 : (row == 4 ? 0x14 : (row == 5 ? 0x12 : 0x11)));
        case 'S': return row == 0 || row == 6 ? 0x0F : (row == 3 ? 0x0E : (row < 3 ? 0x10 : 0x01));
        case 'T': return row == 0 ? 0x1F : 0x04;
        case 'U': return row == 6 ? 0x0E : 0x11;
        case 'V': return row < 5 ? 0x11 : (row == 5 ? 0x0A : 0x04);
        case 'W': return row < 4 ? 0x11 : (row == 4 ? 0x15 : (row == 5 ? 0x1B : 0x11));
        case 'X': return (row == 0 || row == 6) ? 0x11 : ((row == 1 || row == 5) ? 0x0A : (row == 3 ? 0x04 : 0x0A));
        case 'Y': return row == 0 ? 0x11 : (row == 1 ? 0x0A : (row == 2 ? 0x04 : 0x04));
        case 'Z': return (row == 0 || row == 6) ? 0x1F : (1 << row);
        case '0': return (row == 0 || row == 6) ? 0x0E : (row == 2 ? 0x13 : (row == 3 ? 0x15 : (row == 4 ? 0x19 : 0x11)));
        case '1': return row == 0 ? 0x04 : (row == 1 ? 0x0C : (row == 6 ? 0x0E : 0x04));
        case '2': return row == 0 ? 0x0E : (row == 1 ? 0x11 : (row == 2 ? 0x02 : (row == 3 ? 0x04 : (row == 4 ? 0x08 : (row == 5 ? 0x10 : 0x1F)))));
        case '3': return (row == 0 || row == 6) ? 0x1E : (row == 3 ? 0x0C : 0x01);
        case '4': return row == 4 ? 0x1F : (row < 4 ? (0x02 | (row == 0 ? 0x02 : (row == 1 ? 0x06 : (row == 2 ? 0x0A : 0x12)))) : 0x02);
        case '5': return row == 0 ? 0x1F : (row < 3 ? 0x10 : (row == 3 ? 0x1E : (row == 6 ? 0x1E : 0x01)));
        case '6': return row == 0 || row == 6 ? 0x0E : (row == 3 ? 0x1E : (row < 3 ? 0x10 : 0x11));
        case '7': return row == 0 ? 0x1F : (row == 1 ? 0x01 : (row == 2 ? 0x02 : (row == 3 ? 0x04 : 0x08)));
        case '8': return (row == 0 || row == 3 || row == 6) ? 0x0E : 0x11;
        case '9': return (row == 0 || row == 3 || row == 6) ? 0x0E : (row < 3 ? 0x11 : 0x01);
        case ':': return (row == 2 || row == 5) ? 0x04 : 0;
        case '/': return row == 1 ? 0x01 : (row == 2 ? 0x02 : (row == 3 ? 0x04 : (row == 4 ? 0x08 : (row == 5 ? 0x10 : 0))));
        case '-': return row == 3 ? 0x0E : 0;
        case '+': return row == 3 ? 0x0E : (row >= 2 && row <= 4 ? 0x04 : 0);
        case '[': return (row == 0 || row == 6) ? 0x0C : 0x08;
        case ']': return (row == 0 || row == 6) ? 0x0C : 0x04;
        case '.': return row == 6 ? 0x04 : 0;
        case '!': return row == 5 ? 0 : 0x04;
        default: return 0;
    }
}

void drawChar(uint32_t* fb, int x, int y, char ch, uint32_t col, int scale = 1) {
    for (int r = 0; r < 7; ++r) {
        uint8_t bits = glyphRow(ch, r);
        if (!bits) continue;
        for (int c = 0; c < 5; ++c) {
            if (bits & (0x10u >> c)) fillRectClip(fb, x + c * scale, y + r * scale, scale, scale, col);
        }
    }
}

void drawText(uint32_t* fb, int x, int y, const char* s, uint32_t col, int scale = 1) {
    for (int i = 0; s[i]; ++i) drawChar(fb, x + i * 6 * scale, y, s[i], col, scale);
}

void drawTextShadow(uint32_t* fb, int x, int y, const char* s, uint32_t col, int scale = 1) {
    drawText(fb, x + 1, y + 1, s, packRGB(6, 8, 10), scale);
    drawText(fb, x, y, s, col, scale);
}

int drawInt(uint32_t* fb, int x, int y, int32_t val, uint32_t col, int scale = 1) {
    char buf[16];
    int len = 0;
    bool neg = false;
    if (val < 0) { neg = true; val = -val; }
    if (val == 0) buf[len++] = '0';
    while (val > 0 && len < 14) { buf[len++] = static_cast<char>('0' + (val % 10)); val /= 10; }
    if (neg) buf[len++] = '-';
    for (int i = 0; i < len; ++i) drawChar(fb, x + i * 6 * scale, y, buf[len - 1 - i], col, scale);
    return x + len * 6 * scale;
}

int drawIntShadow(uint32_t* fb, int x, int y, int32_t val, uint32_t col) {
    drawInt(fb, x + 1, y + 1, val, packRGB(6, 8, 10));
    return drawInt(fb, x, y, val, col);
}

bool isBuilding(uint8_t kind) {
    return kind == kBastion || kind == kDropChapel || kind == kAutoTurret ||
           kind == kGuardBunker || kind == kMotorPool || kind == kFieldBunker ||
           kind == kHiveSpire || kind == kSporeNest;
}

bool isGuardKind(uint8_t kind) {
    return kind == kGuardBunker || kind == kMotorPool || kind == kFieldBunker ||
           kind == kGuardRifle || kind == kOfficer || kind == kBattleTank || kind == kArtillery;
}

bool isGuardContext(const GameState* st) {
    if (st->primarySel >= 0 && st->units[st->primarySel].active) {
        return isGuardKind(st->units[st->primarySel].kind);
    }
    return st->armyMode == kArmyGuard;
}

int16_t unitSupply(uint8_t kind) {
    switch (kind) {
        case kServitor: return 1;
        case kIronTrooper: return 1;
        case kVanguard: return 2;
        case kDreadMech: return 4;
        case kGuardRifle: return 1;
        case kOfficer: return 2;
        case kBattleTank: return 4;
        case kArtillery: return 4;
        case kBioRipper: return 1;
        case kVenomSpitter: return 2;
        case kSiegeBehemoth: return 6;
        default: return 0;
    }
}

int16_t unitOreCost(uint8_t kind) {
    switch (kind) {
        case kServitor: return 50;
        case kIronTrooper: return 50;
        case kVanguard: return 75;
        case kDreadMech: return 150;
        case kDropChapel: return 150;
        case kGuardRifle: return 50; // spawns 2!
        case kOfficer: return 90;
        case kBattleTank: return 160;
        case kArtillery: return 175;
        case kMotorPool: return 150;
        default: return 0;
    }
}

int16_t unitSightTiles(uint8_t kind) {
    switch (kind) {
        case kBastion:
        case kGuardBunker: return 10;
        case kDropChapel:
        case kMotorPool:
        case kAutoTurret:
        case kFieldBunker: return 8;
        case kArtillery: return 11;
        case kDreadMech:
        case kBattleTank:
        case kOfficer: return 9;
        default: return 7;
    }
}

uint8_t unitSpriteId(uint8_t kind, uint8_t facing, bool& outFlipX) {
    outFlipX = ((facing & 1u) != 0u);
    bool north = ((facing & 2u) != 0u);
    switch (kind) {
        case kBastion:       outFlipX = false; return atlas::kSprBastion;
        case kDropChapel:    outFlipX = false; return atlas::kSprDropChapel;
        case kAutoTurret:    outFlipX = false; return atlas::kSprAutoTurret;
        case kGuardBunker:   outFlipX = false; return atlas::kSprGuardBunker;
        case kMotorPool:     outFlipX = false; return atlas::kSprMotorPool;
        case kFieldBunker:   outFlipX = false; return atlas::kSprFieldBunker;
        case kHiveSpire:     outFlipX = false; return atlas::kSprHiveSpire;
        case kSporeNest:     outFlipX = false; return atlas::kSprSporeNest;
        case kServitor:      return north ? atlas::kSprServitorNE : atlas::kSprServitorSE;
        case kIronTrooper:   return north ? atlas::kSprTrooperNE : atlas::kSprTrooperSE;
        case kVanguard:      return north ? atlas::kSprVanguardNE : atlas::kSprVanguardSE;
        case kDreadMech:     return north ? atlas::kSprDreadMechNE : atlas::kSprDreadMechSE;
        case kGuardRifle:    return north ? atlas::kSprGuardRifleNE : atlas::kSprGuardRifleSE;
        case kOfficer:       return north ? atlas::kSprOfficerNE : atlas::kSprOfficerSE;
        case kBattleTank:    return north ? atlas::kSprBattleTankNE : atlas::kSprBattleTankSE;
        case kArtillery:     return north ? atlas::kSprArtilleryNE : atlas::kSprArtillerySE;
        case kBioRipper:     return north ? atlas::kSprBioRipperNE : atlas::kSprBioRipperSE;
        case kVenomSpitter:  return north ? atlas::kSprVenomSpitterNE : atlas::kSprVenomSpitterSE;
        case kSiegeBehemoth: return north ? atlas::kSprBehemothNE : atlas::kSprBehemothSE;
        default:             return atlas::kSprTrooperSE;
    }
}

uint8_t unitPortraitId(uint8_t kind, uint8_t faction) {
    if (faction == 1) return atlas::kPortSwarm;
    switch (kind) {
        case kDreadMech:   return atlas::kPortDreadMech;
        case kServitor:    return atlas::kPortServitor;
        case kGuardBunker:
        case kFieldBunker:
        case kGuardRifle:  return atlas::kPortGuardSgt;
        case kOfficer:     return atlas::kPortOfficer;
        case kMotorPool:
        case kBattleTank:  return atlas::kPortTankCmdr;
        case kArtillery:   return atlas::kPortArtillery;
        default:           return atlas::kPortTrooper;
    }
}

void writeUnitName(uint8_t kind, char out[20]) {
    const char* s = "UNIT";
    switch (kind) {
        case kBastion:       s = "COMMAND BASTION"; break;
        case kDropChapel:    s = "DROP CHAPEL"; break;
        case kAutoTurret:    s = "AUTO TURRET"; break;
        case kServitor:      s = "SERVITOR RIG"; break;
        case kIronTrooper:   s = "IRON TROOPER"; break;
        case kVanguard:      s = "ASSAULT VANGUARD"; break;
        case kDreadMech:     s = "IRON DREAD-MECH"; break;
        case kGuardBunker:   s = "COMMAND BUNKER"; break;
        case kMotorPool:     s = "MOTOR POOL"; break;
        case kFieldBunker:   s = "FIELD BUNKER"; break;
        case kGuardRifle:    s = "GUARD RIFLEMAN"; break;
        case kOfficer:       s = "REGIMENT OFFICER"; break;
        case kBattleTank:    s = "IRONCLAD TANK"; break;
        case kArtillery:     s = "EARTHSHAKER ARTY"; break;
        case kHiveSpire:     s = "HIVE SPIRE"; break;
        case kSporeNest:     s = "SPORE NEST"; break;
        case kBioRipper:     s = "BIO-RIPPER"; break;
        case kVenomSpitter:  s = "VENOM SPITTER"; break;
        case kSiegeBehemoth: s = "SIEGE BEHEMOTH"; break;
        default: break;
    }
    int i = 0;
    while (i < 19 && s[i]) { out[i] = s[i]; ++i; }
    out[i] = 0;
}

void writeUnitRank(const Unit& u, char out[18]) {
    const char* s = "BATTLE-BROTHER";
    if (u.faction == 1) s = "HIVE BROOD";
    else if (u.kind == kOfficer) s = "HOLD THE LINE!";
    else if (isGuardKind(u.kind)) {
        if (isBuilding(u.kind)) s = "SOLAR GUARD HQ";
        else if (u.kills >= 4) s = "GUARD VETERAN";
        else s = "SOLAR GUARD";
    } else if (isBuilding(u.kind)) s = "IRON STRUCTURE";
    else if (u.kind == kServitor) s = "TECH-SERVITOR";
    else if (u.kills >= 4) s = "CHAMPION";
    else if (u.kills >= 2) s = "VETERAN";
    int i = 0;
    while (i < 17 && s[i]) { out[i] = s[i]; ++i; }
    out[i] = 0;
}

void blitRleSprite(uint32_t* fb, uint8_t sprId, int footX, int footY, bool flipX, bool hitFlash) {
    if (sprId >= atlas::kSprCount) return;
    const atlas::SpriteMeta& m = atlas::kSprites[sprId];
    const uint32_t* pal = (m.palGroup == 1) ? atlas::kPalGuard : atlas::kPalSprites;
    int x0 = footX - m.footX;
    int y0 = footY - m.footY;
    const uint8_t* p = atlas::kSpriteRle + m.rleOffset;
    for (int row = 0; row < m.h; ++row) {
        int dy = y0 + row;
        bool rowVis = (dy >= kTopBarH && dy < kConsoleTop);
        int col = 0;
        while (*p != 0xFFu) {
            col += *p++;
            int len = *p++;
            if (rowVis) {
                uint32_t* dstRow = fb + dy * kScreenW;
                for (int k = 0; k < len; ++k) {
                    uint8_t ci = p[k];
                    int dx = flipX ? (x0 + (m.w - 1 - (col + k))) : (x0 + col + k);
                    if (dx >= 0 && dx < kScreenW) {
                        uint32_t rgb = pal[ci];
                        if (hitFlash) rgb = brightenRGB(rgb, 110, 95, 72);
                        dstRow[dx] = rgb;
                    }
                }
            }
            p += len;
            col += len;
        }
        ++p;
    }
}

void drawRleWireframe(uint32_t* fb, uint8_t sprId, int cx, int cy, int boxW, int boxH,
                      int hp, int maxHp, bool scanlined) {
    constexpr int kMaxMaskW = 96;
    constexpr int kMaxMaskH = 84;
    if (sprId >= atlas::kSprCount) return;
    const atlas::SpriteMeta& m = atlas::kSprites[sprId];
    int sw = icMin(kMaxMaskW, static_cast<int>(m.w));
    int sh = icMin(kMaxMaskH, static_cast<int>(m.h));
    uint8_t mask[kMaxMaskH * kMaxMaskW];
    for (int i = 0; i < sw * sh; ++i) mask[i] = 0u;

    const uint8_t* p = atlas::kSpriteRle + m.rleOffset;
    for (int row = 0; row < m.h; ++row) {
        int col = 0;
        while (*p != 0xFFu) {
            col += *p++;
            int len = *p++;
            if (row < sh) {
                for (int k = 0; k < len; ++k) {
                    int px = col + k;
                    if (px < sw) mask[row * sw + px] = 1u;
                }
            }
            p += len;
            col += len;
        }
        ++p;
    }

    uint32_t edgeCol = (hp * 3 > maxHp * 2) ? packRGB(48, 248, 72)
                     : (hp * 3 > maxHp ? packRGB(244, 216, 48) : packRGB(244, 58, 56));
    uint32_t fillCol = (hp * 3 > maxHp * 2) ? packRGB(12, 58, 22)
                     : (hp * 3 > maxHp ? packRGB(64, 52, 10) : packRGB(68, 16, 16));

    int dw = boxW, dh = (sh * boxW) / icMax(1, sw);
    if (dh > boxH) { dh = boxH; dw = (sw * boxH) / icMax(1, sh); }
    int ox = cx - dw / 2;
    int oy = cy - dh / 2;
    for (int y = 0; y < dh; ++y) {
        int sy = (y * sh) / icMax(1, dh);
        bool scanDim = scanlined && ((y & 1) == 1);
        for (int x = 0; x < dw; ++x) {
            int sx = (x * sw) / icMax(1, dw);
            if (!mask[sy * sw + sx]) continue;
            bool edge = (sx == 0 || sx + 1 >= sw || sy == 0 || sy + 1 >= sh ||
                         !mask[sy * sw + sx - 1] || !mask[sy * sw + sx + 1] ||
                         !mask[(sy - 1) * sw + sx] || !mask[(sy + 1) * sw + sx]);
            uint32_t c = edge ? edgeCol : (scanDim ? dimRGB(fillCol, 6, 10) : fillCol);
            putPx(fb, ox + x, oy + y, c);
        }
    }
}

void drawPortrait64x58(uint32_t* fb, int x0, int y0, uint8_t portId, uint32_t tick) {
    if (portId >= atlas::kPortCount) portId = 0;
    const uint32_t* pal = (portId >= 4) ? atlas::kPalPortraitsGuard : atlas::kPalPortraits;
    const uint8_t* src = atlas::kPortraits + static_cast<size_t>(portId) * atlas::kPortW * atlas::kPortH;
    int sweepY = static_cast<int>((tick * 2u) % static_cast<uint32_t>(atlas::kPortH));
    for (int y = 0; y < atlas::kPortH; ++y) {
        int dy = y0 + y;
        if (dy < 0 || dy >= kScreenH) continue;
        bool scan = ((y & 1) == 1);
        bool sweep = (y == sweepY);
        const uint8_t* srow = src + y * atlas::kPortW;
        uint32_t* drow = fb + dy * kScreenW + x0;
        for (int x = 0; x < atlas::kPortW; ++x) {
            uint32_t c = pal[srow[x]];
            if (scan) c = dimRGB(c, 8, 10);
            if (sweep) c = brightenRGB(c, 16, 36, 18);
            drow[x] = c;
        }
    }
}

void paintCreepFromStructures(GameState* st) {
    for (int i = 0; i < kMapRows * kMapCols; ++i) st->creep[i] = 0u;
    for (int r = 0; r < kMapRows; ++r) {
        for (int c = 0; c < kMapCols; ++c) {
            int wx = c * kTileSz + 16, wy = r * kTileSz + 16;
            if (wx >= 816) st->creep[r * kMapCols + c] = 1u;
            for (int i = 0; i < kMaxUnits; ++i) {
                const Unit& u = st->units[i];
                if (!u.active || u.faction != 1 || !isBuilding(u.kind)) continue;
                int cr = (u.kind == kHiveSpire) ? 176 : 112;
                int dx = wx - (u.x >> 2), dy = wy - (u.y >> 2);
                if (dx * dx + dy * dy <= cr * cr) st->creep[r * kMapCols + c] = 1u;
            }
        }
    }
}

int spawnUnit(GameState* st, uint8_t faction, uint8_t kind, int32_t wx, int32_t wy) {
    int slot = -1;
    for (int i = 0; i < kMaxUnits; ++i) {
        if (!st->units[i].active) { slot = i; break; }
    }
    if (slot < 0) return -1;
    Unit& u = st->units[slot];
    u.active = 1;
    u.faction = faction;
    u.kind = kind;
    u.order = kOrderIdle;
    u.selected = 0;
    u.carryingOre = 0;
    u.facing = faction == 0 ? 0 : 1;
    u.trainKind = kUnitNone;
    u.cd = 0; u.flash = 0; u.trainTimer = 0; u.trainTotal = 0; u.kills = 0;
    u.targetIdx = -1;
    u.x = wx << 2;
    u.y = wy << 2;
    u.tx = u.x;
    u.ty = u.y;
    switch (kind) {
        // Iron Crusade
        case kBastion:       u.radius = 34; u.maxHp = 1200; u.armor = 2; u.dmg = 0;  u.range = 0;   u.speed = 0;  u.maxCd = 0;  break;
        case kDropChapel:    u.radius = 28; u.maxHp = 650;  u.armor = 1; u.dmg = 0;  u.range = 0;   u.speed = 0;  u.maxCd = 0;  break;
        case kAutoTurret:    u.radius = 16; u.maxHp = 260;  u.armor = 2; u.dmg = 12; u.range = 195; u.speed = 0;  u.maxCd = 14; break;
        case kServitor:      u.radius = 11; u.maxHp = 55;   u.armor = 0; u.dmg = 4;  u.range = 20;  u.speed = 8;  u.maxCd = 20; break;
        case kIronTrooper:   u.radius = 11; u.maxHp = 65;   u.armor = 1; u.dmg = 9;  u.range = 148; u.speed = 7;  u.maxCd = 14; break;
        case kVanguard:      u.radius = 12; u.maxHp = 95;   u.armor = 1; u.dmg = 14; u.range = 124; u.speed = 11; u.maxCd = 13; break;
        case kDreadMech:     u.radius = 18; u.maxHp = 260;  u.armor = 3; u.dmg = 28; u.range = 200; u.speed = 5;  u.maxCd = 26; break;
        // Solar Guard Regiment
        case kGuardBunker:   u.radius = 32; u.maxHp = 1000; u.armor = 2; u.dmg = 8;  u.range = 175; u.speed = 0;  u.maxCd = 18; break;
        case kMotorPool:     u.radius = 30; u.maxHp = 750;  u.armor = 2; u.dmg = 0;  u.range = 0;   u.speed = 0;  u.maxCd = 0;  break;
        case kFieldBunker:   u.radius = 18; u.maxHp = 320;  u.armor = 2; u.dmg = 11; u.range = 185; u.speed = 0;  u.maxCd = 13; break;
        case kGuardRifle:    u.radius = 9;  u.maxHp = 38;   u.armor = 0; u.dmg = 7;  u.range = 152; u.speed = 8;  u.maxCd = 12; break;
        case kOfficer:       u.radius = 11; u.maxHp = 90;   u.armor = 1; u.dmg = 15; u.range = 34;  u.speed = 9;  u.maxCd = 14; break;
        case kBattleTank:    u.radius = 22; u.maxHp = 320;  u.armor = 3; u.dmg = 34; u.range = 220; u.speed = 5;  u.maxCd = 32; break;
        case kArtillery:     u.radius = 24; u.maxHp = 220;  u.armor = 2; u.dmg = 52; u.range = 290; u.speed = 4;  u.maxCd = 52; break;
        // Chitin Swarm
        case kHiveSpire:     u.radius = 34; u.maxHp = 1100; u.armor = 1; u.dmg = 0;  u.range = 0;   u.speed = 0;  u.maxCd = 0;  break;
        case kSporeNest:     u.radius = 24; u.maxHp = 420;  u.armor = 1; u.dmg = 10; u.range = 160; u.speed = 0;  u.maxCd = 28; break;
        case kBioRipper:     u.radius = 11; u.maxHp = 46;   u.armor = 0; u.dmg = 7;  u.range = 22;  u.speed = 10; u.maxCd = 13; break;
        case kVenomSpitter:  u.radius = 13; u.maxHp = 84;   u.armor = 0; u.dmg = 12; u.range = 155; u.speed = 7;  u.maxCd = 24; break;
        case kSiegeBehemoth: u.radius = 22; u.maxHp = 420;  u.armor = 2; u.dmg = 24; u.range = 38;  u.speed = 5;  u.maxCd = 26; break;
        default:             u.radius = 10; u.maxHp = 40;   u.armor = 0; u.dmg = 5;  u.range = 20;  u.speed = 6;  u.maxCd = 20; break;
    }
    u.hp = u.maxHp;
    return slot;
}

void spawnParticle(GameState* st, uint8_t kind, int x, int y, int vx, int vy, uint8_t life, uint32_t col) {
    for (int i = 0; i < kMaxParticles; ++i) {
        if (!st->particles[i].active) {
            Particle& p = st->particles[i];
            p.active = 1; p.kind = kind; p.life = life; p.maxLife = life;
            p.x = static_cast<int16_t>(x); p.y = static_cast<int16_t>(y);
            p.vx = static_cast<int16_t>(vx); p.vy = static_cast<int16_t>(vy);
            p.color = col;
            return;
        }
    }
}

void spawnScorch(GameState* st, int x, int y, uint8_t r, uint8_t ichor) {
    int slot = st->tick % kMaxScorches;
    for (int i = 0; i < kMaxScorches; ++i) {
        if (!st->scorches[i].active) { slot = i; break; }
    }
    st->scorches[slot] = {1, r, static_cast<int16_t>(x), static_cast<int16_t>(y), ichor};
}

void spawnExplosion(GameState* st, int wx, int wy, int big, uint8_t ichor) {
    spawnScorch(st, wx, wy, static_cast<uint8_t>(big ? 20 : 11), ichor);
    spawnParticle(st, 2, wx, wy, 0, 0, static_cast<uint8_t>(big ? 18 : 12),
                  ichor ? packRGB(192, 52, 82) : packRGB(255, 168, 48));
    st->sfxFlags |= kSfxBitExplosion;
    int n = big ? 16 : 8;
    for (int i = 0; i < n; ++i) {
        int vx = static_cast<int>((nextRng(st) % 9u) - 4u);
        int vy = static_cast<int>((nextRng(st) % 9u) - 4u);
        uint32_t col = ichor
            ? ((i & 1) ? packRGB(188, 32, 56) : packRGB(142, 224, 62))
            : ((i & 1) ? packRGB(255, 228, 96) : packRGB(244, 112, 32));
        spawnParticle(st, ichor ? 3 : 0, wx, wy, vx, vy, static_cast<uint8_t>(10 + (nextRng(st) % 10u)), col);
    }
}

void spawnProjectile(GameState* st, uint8_t faction, uint8_t kind, int32_t sx, int32_t sy, int32_t tx, int32_t ty, int16_t dmg) {
    for (int i = 0; i < kMaxProjectiles; ++i) {
        if (!st->projectiles[i].active) {
            int32_t dx = tx - sx, dy = ty - sy;
            int32_t dist = icSqrt(static_cast<uint32_t>(dx * dx + dy * dy));
            if (dist < 1) dist = 1;
            int32_t spd = (kind == 0 || kind == 3) ? 46 : (kind == 4 ? 64 : (kind == 1 ? 30 : (kind == 5 ? 32 : (kind == 6 ? 22 : 24))));
            Projectile& p = st->projectiles[i];
            p.active = 1; p.kind = kind; p.faction = faction;
            p.dmg = dmg;
            p.x = sx; p.y = sy; p.sx = sx; p.sy = sy;
            p.vx = (dx * spd) / dist;
            p.vy = (dy * spd) / dist;
            p.life = static_cast<uint8_t>(icClamp(dist / spd + 2, 4, 38));
            if (kind == 0 || kind == 3) st->sfxFlags |= kSfxBitBolter;
            else if (kind == 4) st->sfxFlags |= kSfxBitLasgun;
            else if (kind == 5 || kind == 6) st->sfxFlags |= kSfxBitCannon;
            else if (kind == 1) st->sfxFlags |= kSfxBitPlasma;
            else if (kind == 2) st->sfxFlags |= kSfxBitAcid;
            return;
        }
    }
}

void revealFog(GameState* st) {
    for (int i = 0; i < kMapRows * kMapCols; ++i) {
        if (st->fog[i] == 2) st->fog[i] = 1;
    }
    for (int i = 0; i < kMaxUnits; ++i) {
        const Unit& u = st->units[i];
        if (!u.active || u.faction != 0) continue;
        int cx = (u.x >> 2) / kTileSz, cy = (u.y >> 2) / kTileSz;
        int r = unitSightTiles(u.kind);
        int r2 = r * r;
        for (int dy = -r; dy <= r; ++dy) {
            int ty = cy + dy;
            if (ty < 0 || ty >= kMapRows) continue;
            for (int dx = -r; dx <= r; ++dx) {
                int tx = cx + dx;
                if (tx < 0 || tx >= kMapCols) continue;
                if (dx * dx + dy * dy <= r2) st->fog[ty * kMapCols + tx] = 2;
            }
        }
    }
}

bool hasOfficerAura(const GameState* st, const Unit& u) {
    if (u.faction != 0 || !isGuardKind(u.kind) || isBuilding(u.kind) || u.kind == kOfficer) return false;
    int32_t ux = u.x >> 2, uy = u.y >> 2;
    for (int i = 0; i < kMaxUnits; ++i) {
        const Unit& o = st->units[i];
        if (!o.active || o.faction != 0 || o.kind != kOfficer) continue;
        int32_t dx = ux - (o.x >> 2), dy = uy - (o.y >> 2);
        if (dx * dx + dy * dy <= 110 * 110) return true;
    }
    return false;
}

void applyDamage(GameState* st, int targetIdx, int attackerIdx, int dmg) {
    if (targetIdx < 0 || targetIdx >= kMaxUnits || !st->units[targetIdx].active) return;
    Unit& t = st->units[targetIdx];
    int real = dmg - t.armor;
    if (real < 2) real = 2;
    t.hp = static_cast<int16_t>(t.hp - real);
    t.flash = 5;
    if (t.hp <= 0) {
        int wx = t.x >> 2, wy = t.y >> 2;
        bool big = isBuilding(t.kind) || t.kind == kDreadMech || t.kind == kBattleTank ||
                   t.kind == kArtillery || t.kind == kSiegeBehemoth;
        spawnExplosion(st, wx, wy, big ? 1 : 0, t.faction == 1 ? 1 : 0);
        if (attackerIdx >= 0 && attackerIdx < kMaxUnits && st->units[attackerIdx].active) {
            ++st->units[attackerIdx].kills;
        }
        if (t.faction == 1) ++st->enemyKills;
        t.active = 0;
        t.selected = 0;
        if (isBuilding(t.kind) && t.faction == 1) paintCreepFromStructures(st);
    }
}

void applySplashDamage(GameState* st, uint8_t attackerFaction, int wx, int wy, int radius, int dmg) {
    int r2 = radius * radius;
    for (int i = 0; i < kMaxUnits; ++i) {
        Unit& u = st->units[i];
        if (!u.active || u.faction == attackerFaction) continue;
        int32_t dx = (u.x >> 2) - wx, dy = (u.y >> 2) - wy;
        if (dx * dx + dy * dy <= r2) applyDamage(st, i, -1, dmg);
    }
}

int findNearestResource(const GameState* st, int32_t x, int32_t y) {
    int best = -1;
    int32_t bestD = 0x7FFFFFFF;
    for (int i = 0; i < kMaxResources; ++i) {
        const ResourceNode& r = st->resources[i];
        if (!r.active || r.amount <= 0) continue;
        int32_t dx = (x >> 2) - r.x, dy = (y >> 2) - r.y;
        int32_t d = dx * dx + dy * dy;
        if (d < bestD) { bestD = d; best = i; }
    }
    return best;
}

int findNearestHQ(const GameState* st, int32_t x, int32_t y) {
    int best = -1;
    int32_t bestD = 0x7FFFFFFF;
    for (int i = 0; i < kMaxUnits; ++i) {
        const Unit& u = st->units[i];
        if (!u.active || u.faction != 0 || (u.kind != kBastion && u.kind != kGuardBunker)) continue;
        int32_t dx = (x - u.x) >> 2, dy = (y - u.y) >> 2;
        int32_t d = dx * dx + dy * dy;
        if (d < bestD) { bestD = d; best = i; }
    }
    return best;
}

int findNearestEnemy(const GameState* st, uint8_t myFaction, int32_t x, int32_t y, int32_t maxDist) {
    int best = -1;
    int32_t bestD = maxDist * maxDist;
    for (int i = 0; i < kMaxUnits; ++i) {
        const Unit& u = st->units[i];
        if (!u.active || u.faction == myFaction) continue;
        int32_t dx = (u.x - x) >> 2, dy = (u.y - y) >> 2;
        int32_t d = dx * dx + dy * dy;
        if (d <= bestD) { bestD = d; best = i; }
    }
    return best;
}

void updateSelectionSummary(GameState* st) {
    int cnt = 0, first = -1;
    for (int i = 0; i < kMaxUnits; ++i) {
        if (st->units[i].active && st->units[i].selected) {
            if (first < 0) first = i;
            ++cnt;
        }
    }
    st->selectedCount = static_cast<int16_t>(cnt);
    st->primarySel = static_cast<int16_t>(first);
}

void clearSelection(GameState* st) {
    for (int i = 0; i < kMaxUnits; ++i) st->units[i].selected = 0;
    st->selectedCount = 0;
    st->primarySel = -1;
}

void issueTrainCommand(GameState* st, uint8_t kind) {
    int16_t cost = unitOreCost(kind);
    if (st->ore < cost) return;
    int16_t sup = (kind == kGuardRifle) ? 2 : unitSupply(kind);
    if (supplyUsed(st, 0) + sup > supplyCap(st, 0)) return;
    uint8_t prodA = kDropChapel, prodB = kDropChapel;
    if (kind == kServitor) { prodA = kBastion; prodB = kGuardBunker; }
    else if (kind == kGuardRifle || kind == kOfficer) { prodA = kGuardBunker; prodB = kGuardBunker; }
    else if (kind == kBattleTank || kind == kArtillery) { prodA = kMotorPool; prodB = kMotorPool; }
    for (int i = 0; i < kMaxUnits; ++i) {
        Unit& u = st->units[i];
        if (u.active && u.faction == 0 && (u.kind == prodA || u.kind == prodB) && u.trainKind == kUnitNone) {
            st->ore -= cost;
            u.trainKind = kind;
            u.trainTotal = static_cast<int16_t>((kind == kDreadMech || kind == kBattleTank || kind == kArtillery) ? 170 : 90);
            u.trainTimer = u.trainTotal;
            st->sfxFlags |= kSfxBitOrder;
            return;
        }
    }
}

void spawnEnemyWave(GameState* st) {
    ++st->wave;
    int sx = 900, sy = 250;
    for (int i = 0; i < kMaxUnits; ++i) {
        if (st->units[i].active && st->units[i].faction == 1 && st->units[i].kind == kHiveSpire) {
            sx = (st->units[i].x >> 2) - 54;
            sy = (st->units[i].y >> 2) + 20;
            break;
        }
    }
    int rippers = icMin(9, 4 + st->wave);
    int spitters = icMin(4, 1 + st->wave / 2);
    for (int i = 0; i < rippers; ++i) {
        int idx = spawnUnit(st, 1, kBioRipper, sx + static_cast<int>(nextRng(st) % 60u) - 30,
                            sy + static_cast<int>(nextRng(st) % 60u) - 30);
        if (idx >= 0) {
            st->units[idx].order = kOrderAttackMove;
            st->units[idx].tx = 320 << 2;
            st->units[idx].ty = 230 << 2;
        }
    }
    for (int i = 0; i < spitters; ++i) {
        int idx = spawnUnit(st, 1, kVenomSpitter, sx + 16 + i * 24, sy - 20 + (i & 1) * 32);
        if (idx >= 0) {
            st->units[idx].order = kOrderAttackMove;
            st->units[idx].tx = 320 << 2;
            st->units[idx].ty = 230 << 2;
        }
    }
    if (st->wave >= 2) {
        int idx = spawnUnit(st, 1, kSiegeBehemoth, sx - 10, sy + 18);
        if (idx >= 0) {
            st->units[idx].order = kOrderAttackMove;
            st->units[idx].tx = 320 << 2;
            st->units[idx].ty = 230 << 2;
        }
    }
    st->alertTimer = 110;
}

void drawCmdIcon(uint32_t* fb, int idx, int bx, int by, bool guardCard) {
    int cx = bx + 26, cy = by + 13;
    uint32_t gold = packRGB(248, 232, 56);
    uint32_t cyan = packRGB(96, 224, 255);
    uint32_t red  = packRGB(248, 84, 72);
    uint32_t olv  = packRGB(156, 188, 96);
    switch (idx) {
        case 0: // Move
            fillRectClip(fb, cx - 8, cy - 2, 11, 4, gold);
            drawLineClip(fb, cx + 1, cy - 6, cx + 8, cy, gold);
            drawLineClip(fb, cx + 1, cy + 6, cx + 8, cy, gold);
            break;
        case 1: // Attack
            drawEllipseOutline(fb, cx, cy, 6, 6, gold, 0, kScreenH);
            drawLineClip(fb, cx - 9, cy, cx + 9, cy, red);
            drawLineClip(fb, cx, cy - 9, cx, cy + 9, red);
            break;
        case 2: // Hold
            fillRectClip(fb, cx - 5, cy - 6, 10, 9, gold);
            drawLineClip(fb, cx - 5, cy + 3, cx, cy + 7, gold);
            drawLineClip(fb, cx + 5, cy + 3, cx, cy + 7, gold);
            fillRectClip(fb, cx - 3, cy - 4, 6, 6, packRGB(18, 26, 36));
            break;
        case 3: // Stop
            fillCircleClip(fb, cx, cy, 6, red);
            fillRectClip(fb, cx - 4, cy - 1, 8, 2, packRGB(255, 255, 255));
            break;
        case 4: // Build Drop Chapel / Motor Pool
            fillRectClip(fb, cx - 8, cy - 3, 16, 10, guardCard ? olv : gold);
            fillRectClip(fb, cx - 9, cy - 6, 18, 3, cyan);
            fillRectClip(fb, cx - 3, cy + 1, 6, 6, packRGB(18, 22, 28));
            break;
        case 5: // Train Trooper / Guard Rifle x2
            if (guardCard) {
                fillRectClip(fb, cx - 8, cy - 3, 6, 7, olv);
                fillRectClip(fb, cx + 2, cy - 3, 6, 7, olv);
                fillRectClip(fb, cx - 7, cy - 7, 4, 4, gold);
                fillRectClip(fb, cx + 3, cy - 7, 4, 4, gold);
            } else {
                fillRectClip(fb, cx - 6, cy - 1, 12, 7, gold);
                fillRectClip(fb, cx - 3, cy - 7, 6, 6, gold);
                fillRectClip(fb, cx - 2, cy - 5, 4, 2, cyan);
            }
            break;
        case 6: // Train Dread-Mech / Battle Tank
            if (guardCard) {
                fillRectClip(fb, cx - 9, cy, 18, 7, olv);
                fillRectClip(fb, cx - 5, cy - 5, 10, 6, gold);
                fillRectClip(fb, cx + 4, cy - 4, 8, 2, cyan);
            } else {
                fillRectClip(fb, cx - 7, cy - 5, 14, 10, gold);
                fillRectClip(fb, cx - 11, cy - 3, 4, 7, cyan);
                fillRectClip(fb, cx + 7, cy - 3, 4, 7, cyan);
            }
            break;
        case 7: // Train Servitor / Earthshaker Artillery
            if (guardCard) {
                fillRectClip(fb, cx - 9, cy + 1, 18, 6, olv);
                drawLineClip(fb, cx - 3, cy + 1, cx + 7, cy - 7, gold);
                drawLineClip(fb, cx - 2, cy + 2, cx + 8, cy - 6, gold);
            } else {
                fillRectClip(fb, cx - 6, cy - 2, 12, 7, gold);
                fillRectClip(fb, cx - 3, cy - 8, 6, 5, cyan);
            }
            break;
        case 8: // Orbital Strike / Artillery Barrage
            fillRectClip(fb, cx - 3, cy - 9, 6, 16, guardCard ? red : gold);
            fillRectClip(fb, cx - 1, cy - 9, 2, 16, packRGB(255, 255, 255));
            fillCircleClip(fb, cx, cy + 5, 5, packRGB(255, 128, 32));
            break;
        default: break;
    }
}

void cmdHotkeyChar(int idx, bool guardCard, char& outCh) {
    static const char kCrusade[9] = {'M','A','H','S','B','T','D','V','O'};
    static const char kGuard[9]   = {'M','A','H','S','B','R','K','E','O'};
    outCh = (idx >= 0 && idx < 9) ? (guardCard ? kGuard[idx] : kCrusade[idx]) : ' ';
}

} // namespace

int16_t supplyUsed(const GameState* st, uint8_t faction) {
    int16_t total = 0;
    for (int i = 0; i < kMaxUnits; ++i) {
        if (st->units[i].active && st->units[i].faction == faction) {
            total = static_cast<int16_t>(total + unitSupply(st->units[i].kind));
        }
    }
    return total;
}

int16_t supplyCap(const GameState* st, uint8_t faction) {
    int16_t cap = 16;
    for (int i = 0; i < kMaxUnits; ++i) {
        const Unit& u = st->units[i];
        if (!u.active || u.faction != faction) continue;
        if (u.kind == kBastion || u.kind == kGuardBunker) cap = static_cast<int16_t>(cap + 12);
        if (u.kind == kDropChapel || u.kind == kMotorPool) cap = static_cast<int16_t>(cap + 8);
    }
    return static_cast<int16_t>(icMin(cap, 60));
}

int16_t countFactionUnits(const GameState* st, uint8_t faction, bool includeBuildings) {
    int16_t cnt = 0;
    for (int i = 0; i < kMaxUnits; ++i) {
        const Unit& u = st->units[i];
        if (!u.active || u.faction != faction) continue;
        if (!includeBuildings && isBuilding(u.kind)) continue;
        ++cnt;
    }
    return cnt;
}

void selectSingleUnitKind(GameState* st, uint8_t kind) {
    clearSelection(st);
    for (int i = 0; i < kMaxUnits; ++i) {
        if (st->units[i].active && st->units[i].kind == kind) {
            st->units[i].selected = 1;
            break;
        }
    }
    updateSelectionSummary(st);
}

void triggerOrbitalStrike(GameState* st, int16_t wx, int16_t wy) {
    if (st->orbitalCd > 0) return;
    st->orbitalCd = 360;
    st->orbitalX = wx;
    st->orbitalY = wy;
    st->orbitalTimer = 28;
    st->sfxFlags |= kSfxBitOrbital;
    spawnExplosion(st, wx, wy, 1, 0);
    applySplashDamage(st, 0, wx, wy, 80, 145);
}

void initGame(GameState* st, uint32_t seed, bool startInClash, uint8_t armyMode) {
    uint8_t* raw = reinterpret_cast<uint8_t*>(st);
    for (size_t i = 0; i < sizeof(GameState); ++i) raw[i] = 0;
    st->rng = seed ? seed : 0x40C01998u;
    st->armyMode = (armyMode <= kArmyCrusade) ? armyMode : static_cast<uint8_t>(kArmyAllied);
    st->ore = 480;
    st->fuel = 160;
    st->wave = 1;
    st->waveTimer = 460;
    st->autoCmd = 1;
    st->primarySel = -1;

    // Cyan Crystal arc (left base) + bubbling Emerald Promethium Geyser
    st->resources[0] = {1, 0, 1200,  64, 118};
    st->resources[1] = {1, 0, 1200,  54, 166};
    st->resources[2] = {1, 0, 1200,  58, 214};
    st->resources[3] = {1, 0, 1200,  72, 260};
    st->resources[4] = {1, 0, 1200,  94, 304};
    st->resources[5] = {1, 1, 1800, 134, 344};
    st->resources[6] = {1, 0, 1000, 1060, 280};
    st->resources[7] = {1, 0, 1000, 1086, 326};

    if (st->armyMode == kArmyAllied) {
        // Upper-left: Iron Crusade Outpost
        spawnUnit(st, 0, kBastion, 174, 146);
        spawnUnit(st, 0, kDropChapel, 272, 108);
        spawnUnit(st, 0, kAutoTurret, 332, 142);
        // Lower-left: Solar Guard Regiment Perimeter
        spawnUnit(st, 0, kGuardBunker, 176, 268);
        spawnUnit(st, 0, kMotorPool, 266, 322);
        spawnUnit(st, 0, kFieldBunker, 336, 294);
        // Servitors harvesting crystals
        for (int i = 0; i < 2; ++i) {
            int sv = spawnUnit(st, 0, kServitor, 112 + i * 12, 166 + i * 64);
            if (sv >= 0) { st->units[sv].order = kOrderHarvest; st->units[sv].targetIdx = static_cast<int16_t>(i + 1); }
        }
        // Combined Arms Line: Upper = Crusade, Lower = Solar Guard!
        int d1 = spawnUnit(st, 0, kDreadMech, 392, 152);
        int t1 = spawnUnit(st, 0, kIronTrooper, 444, 126);
        int t2 = spawnUnit(st, 0, kIronTrooper, 456, 164);
        int v1 = spawnUnit(st, 0, kVanguard, 476, 142);
        int off = spawnUnit(st, 0, kOfficer, 424, 240);
        int tk = spawnUnit(st, 0, kBattleTank, 396, 266);
        int ar = spawnUnit(st, 0, kArtillery, 344, 334);
        static const int16_t kGrdPos[4][2] = {{458,214},{468,244},{458,274},{446,304}};
        for (int i = 0; i < 4; ++i) {
            int g = spawnUnit(st, 0, kGuardRifle, kGrdPos[i][0], kGrdPos[i][1]);
            if (g >= 0) {
                st->units[g].order = kOrderAttackMove;
                st->units[g].tx = 590 << 2; st->units[g].ty = 236 << 2;
                st->units[g].selected = (i < 2) ? 1 : 0;
            }
        }
        if (d1 >= 0) { st->units[d1].selected = 1; st->units[d1].order = kOrderAttackMove; st->units[d1].tx = 580 << 2; st->units[d1].ty = 190 << 2; }
        if (t1 >= 0) { st->units[t1].selected = 1; st->units[t1].order = kOrderAttackMove; st->units[t1].tx = 580 << 2; st->units[t1].ty = 180 << 2; }
        if (t2 >= 0) { st->units[t2].order = kOrderAttackMove; st->units[t2].tx = 580 << 2; st->units[t2].ty = 196 << 2; }
        if (v1 >= 0) { st->units[v1].order = kOrderAttackMove; st->units[v1].tx = 580 << 2; st->units[v1].ty = 188 << 2; }
        if (off >= 0) { st->units[off].selected = 1; st->units[off].order = kOrderAttackMove; st->units[off].tx = 520 << 2; st->units[off].ty = 240 << 2; }
        if (tk >= 0) { st->units[tk].selected = 1; st->units[tk].order = kOrderAttackMove; st->units[tk].tx = 560 << 2; st->units[tk].ty = 258 << 2; }
        if (ar >= 0) { st->units[ar].order = kOrderHold; }
    } else if (st->armyMode == kArmyGuard) {
        // Pure Solar Guard Regiment!
        spawnUnit(st, 0, kGuardBunker, 184, 212);
        spawnUnit(st, 0, kMotorPool, 266, 128);
        spawnUnit(st, 0, kFieldBunker, 336, 162);
        spawnUnit(st, 0, kFieldBunker, 326, 286);
        for (int i = 0; i < 2; ++i) {
            int sv = spawnUnit(st, 0, kServitor, 114 + i * 12, 166 + i * 64);
            if (sv >= 0) { st->units[sv].order = kOrderHarvest; st->units[sv].targetIdx = static_cast<int16_t>(i + 1); }
        }
        int tk1 = spawnUnit(st, 0, kBattleTank, 396, 198);
        int tk2 = spawnUnit(st, 0, kBattleTank, 386, 272);
        int ar  = spawnUnit(st, 0, kArtillery, 316, 224);
        int off = spawnUnit(st, 0, kOfficer, 434, 232);
        static const int16_t kGrdPos[6][2] = {{456,158},{468,188},{472,218},{470,248},{462,278},{448,308}};
        for (int i = 0; i < 6; ++i) {
            int g = spawnUnit(st, 0, kGuardRifle, kGrdPos[i][0], kGrdPos[i][1]);
            if (g >= 0) {
                st->units[g].order = kOrderAttackMove;
                st->units[g].tx = 590 << 2; st->units[g].ty = 232 << 2;
                st->units[g].selected = (i < 3) ? 1 : 0;
            }
        }
        if (tk1 >= 0) { st->units[tk1].selected = 1; st->units[tk1].order = kOrderAttackMove; st->units[tk1].tx = 570 << 2; st->units[tk1].ty = 212 << 2; }
        if (tk2 >= 0) { st->units[tk2].selected = 1; st->units[tk2].order = kOrderAttackMove; st->units[tk2].tx = 570 << 2; st->units[tk2].ty = 266 << 2; }
        if (off >= 0) { st->units[off].selected = 1; st->units[off].order = kOrderAttackMove; st->units[off].tx = 520 << 2; st->units[off].ty = 232 << 2; }
        if (ar >= 0) { st->units[ar].order = kOrderHold; }
    } else {
        // Pure Iron Crusade
        spawnUnit(st, 0, kBastion, 198, 224);
        spawnUnit(st, 0, kDropChapel, 276, 128);
        spawnUnit(st, 0, kAutoTurret, 342, 168);
        spawnUnit(st, 0, kAutoTurret, 314, 286);
        for (int i = 0; i < 3; ++i) {
            int sv = spawnUnit(st, 0, kServitor, 124 + (i & 1) * 14, 154 + i * 48);
            if (sv >= 0) { st->units[sv].order = kOrderHarvest; st->units[sv].targetIdx = static_cast<int16_t>(i + 1); }
        }
        int d1 = spawnUnit(st, 0, kDreadMech, 398, 206);
        int d2 = spawnUnit(st, 0, kDreadMech, 390, 282);
        static const int16_t kTrooperPos[5][2] = {{446,162},{458,200},{462,238},{454,274},{442,312}};
        for (int i = 0; i < 5; ++i) {
            int tr = spawnUnit(st, 0, kIronTrooper, kTrooperPos[i][0], kTrooperPos[i][1]);
            if (tr >= 0) {
                st->units[tr].selected = (i < 4) ? 1 : 0;
                st->units[tr].order = kOrderAttackMove;
                st->units[tr].tx = 590 << 2; st->units[tr].ty = 232 << 2;
            }
        }
        spawnUnit(st, 0, kVanguard, 488, 178);
        spawnUnit(st, 0, kVanguard, 482, 294);
        if (d1 >= 0) { st->units[d1].selected = 1; st->units[d1].order = kOrderAttackMove; st->units[d1].tx = 580 << 2; st->units[d1].ty = 216 << 2; }
        if (d2 >= 0) { st->units[d2].selected = 1; st->units[d2].order = kOrderAttackMove; st->units[d2].tx = 580 << 2; st->units[d2].ty = 266 << 2; }
    }

    // Chitin Swarm base + forward Spore Nest on violet Bio-Creep!
    spawnUnit(st, 1, kHiveSpire, 960, 256);
    spawnUnit(st, 1, kSporeNest, 636, 166);
    spawnUnit(st, 1, kSporeNest, 860, 340);

    if (startInClash) {
        static const int16_t kRipperPos[6][2] = {{562,172},{578,206},{558,240},{584,274},{606,192},{598,298}};
        for (int i = 0; i < 6; ++i) {
            int br = spawnUnit(st, 1, kBioRipper, kRipperPos[i][0], kRipperPos[i][1]);
            if (br >= 0) {
                st->units[br].order = kOrderAttackMove;
                st->units[br].facing = (i & 1) ? 3 : 1;
                st->units[br].tx = 420 << 2; st->units[br].ty = 232 << 2;
            }
        }
        static const int16_t kSpitterPos[2][2] = {{630,248},{624,302}};
        for (int i = 0; i < 2; ++i) {
            int vs = spawnUnit(st, 1, kVenomSpitter, kSpitterPos[i][0], kSpitterPos[i][1]);
            if (vs >= 0) {
                st->units[vs].order = kOrderAttackMove;
                st->units[vs].facing = 1;
                st->units[vs].tx = 420 << 2; st->units[vs].ty = 246 << 2;
            }
        }
        int bh = spawnUnit(st, 1, kSiegeBehemoth, 608, 256);
        if (bh >= 0) {
            st->units[bh].order = kOrderAttackMove;
            st->units[bh].facing = 1;
            st->units[bh].tx = 420 << 2; st->units[bh].ty = 248 << 2;
        }
        st->camX = 32;
        st->camY = 20;
    } else {
        st->camX = 24;
        st->camY = 20;
    }

    paintCreepFromStructures(st);
    revealFog(st);
    updateSelectionSummary(st);
}

void stepGame(GameState* st, const InputState& in) {
    ++st->tick;
    st->sfxFlags = 0u;
    if (st->orbitalCd > 0) --st->orbitalCd;
    if (st->orbitalTimer > 0) --st->orbitalTimer;
    if (st->markerTimer > 0) --st->markerTimer;
    if (st->alertTimer > 0) --st->alertTimer;

    if (in.keyLeft)  st->camX -= 8;
    if (in.keyRight) st->camX += 8;
    if (in.keyUp)    st->camY -= 8;
    if (in.keyDown)  st->camY += 8;
    st->camX = icClamp(st->camX, 0, kMapW - kScreenW);
    st->camY = icClamp(st->camY, 0, kMapH - kViewH);

    bool guardCtx = isGuardContext(st);
    char kp = in.keyPressed;
    if (kp >= 'a' && kp <= 'z') kp = static_cast<char>(kp - 'a' + 'A');
    if (kp == '1') { initGame(st, st->rng + 11u, true, kArmyAllied); return; }
    if (kp == '2') { initGame(st, st->rng + 22u, true, kArmyGuard); return; }
    if (kp == '3') { initGame(st, st->rng + 33u, true, kArmyCrusade); return; }
    if (kp == 'M') st->cmdMode = kCmdMove;
    else if (kp == 'A') st->cmdMode = kCmdAttackMove;
    else if (kp == 'H') { for (int i = 0; i < kMaxUnits; ++i) if (st->units[i].selected) st->units[i].order = kOrderHold; st->sfxFlags |= kSfxBitOrder; }
    else if (kp == 'S') { for (int i = 0; i < kMaxUnits; ++i) if (st->units[i].selected) st->units[i].order = kOrderIdle; st->sfxFlags |= kSfxBitOrder; }
    else if (kp == 'B') st->cmdMode = guardCtx ? kCmdBuildPool : kCmdBuildChapel;
    else if (kp == 'T') issueTrainCommand(st, kIronTrooper);
    else if (kp == 'D') issueTrainCommand(st, kDreadMech);
    else if (kp == 'V') issueTrainCommand(st, kServitor);
    else if (kp == 'R') issueTrainCommand(st, kGuardRifle);
    else if (kp == 'C') issueTrainCommand(st, kOfficer);
    else if (kp == 'K') issueTrainCommand(st, kBattleTank);
    else if (kp == 'E') issueTrainCommand(st, kArtillery);
    else if (kp == 'O') st->cmdMode = kCmdOrbital;

    bool clickDown = in.mouseDown && !st->prevMouseDown;
    bool clickUp   = !in.mouseDown && st->prevMouseDown;
    bool rClick    = in.rightDown && !st->prevRightDown;

    // Floating top-left [ALLIED/GUARD/CRUSADE] / [AUTO:1] / [RESET] buttons
    if (clickDown && in.mouseY >= 4 && in.mouseY <= 22) {
        if (in.mouseX >= 104 && in.mouseX <= 162) {
            uint8_t nextMode = static_cast<uint8_t>((st->armyMode + 1u) % 3u);
            initGame(st, st->rng + 131u, true, nextMode);
            return;
        }
        if (in.mouseX >= 166 && in.mouseX <= 218) { st->autoCmd = static_cast<uint8_t>(!st->autoCmd); st->sfxFlags |= kSfxBitOrder; }
        else if (in.mouseX >= 222 && in.mouseX <= 270) { initGame(st, st->rng + 1337u, true, st->armyMode); return; }
    }

    // Zone 1 Minimap click -> jump camera
    const int mmX = 6, mmY = kConsoleTop + 16, mmW = 124, mmH = 94;
    if (in.mouseDown && in.mouseX >= mmX && in.mouseX < mmX + mmW && in.mouseY >= mmY && in.mouseY < mmY + mmH) {
        int wx = ((in.mouseX - mmX) * kMapW) / mmW;
        int wy = ((in.mouseY - mmY) * kMapH) / mmH;
        st->camX = icClamp(wx - kScreenW / 2, 0, kMapW - kScreenW);
        st->camY = icClamp(wy - kViewH / 2, 0, kMapH - kViewH);
    }

    // Zone 4 3x3 Tactical Command Card clicks
    const int cardX = 474, cardY = kConsoleTop + 5;
    if (clickDown && in.mouseX >= cardX && in.mouseX < cardX + 162 && in.mouseY >= cardY && in.mouseY < cardY + 108) {
        int col = (in.mouseX - cardX) / 54;
        int row = (in.mouseY - cardY) / 36;
        int idx = row * 3 + col;
        if (idx == 0) st->cmdMode = kCmdMove;
        else if (idx == 1) st->cmdMode = kCmdAttackMove;
        else if (idx == 2) { for (int i = 0; i < kMaxUnits; ++i) if (st->units[i].selected) st->units[i].order = kOrderHold; st->sfxFlags |= kSfxBitOrder; }
        else if (idx == 3) { for (int i = 0; i < kMaxUnits; ++i) if (st->units[i].selected) st->units[i].order = kOrderIdle; st->sfxFlags |= kSfxBitOrder; }
        else if (idx == 4) st->cmdMode = guardCtx ? kCmdBuildPool : kCmdBuildChapel;
        else if (idx == 5) issueTrainCommand(st, guardCtx ? kGuardRifle : kIronTrooper);
        else if (idx == 6) issueTrainCommand(st, guardCtx ? kBattleTank : kDreadMech);
        else if (idx == 7) issueTrainCommand(st, guardCtx ? kArtillery : kServitor);
        else if (idx == 8) st->cmdMode = kCmdOrbital;
    }

    // Battlefield mouse selection & command dispatch
    if (in.mouseY >= kTopBarH && in.mouseY < kConsoleTop && !(in.mouseY <= 22 && in.mouseX <= 274)) {
        int wx = st->camX + in.mouseX;
        int wy = st->camY + (in.mouseY - kTopBarH);

        if (clickDown) {
            if (st->cmdMode == kCmdOrbital) {
                triggerOrbitalStrike(st, static_cast<int16_t>(wx), static_cast<int16_t>(wy));
                st->cmdMode = kCmdNormal;
            } else if (st->cmdMode == kCmdBuildChapel || st->cmdMode == kCmdBuildPool) {
                if (st->ore >= 150) {
                    st->ore -= 150;
                    spawnUnit(st, 0, st->cmdMode == kCmdBuildPool ? kMotorPool : kDropChapel, wx, wy);
                    st->sfxFlags |= kSfxBitOrder;
                }
                st->cmdMode = kCmdNormal;
            } else if (st->cmdMode == kCmdMove || st->cmdMode == kCmdAttackMove) {
                uint8_t ord = (st->cmdMode == kCmdAttackMove) ? kOrderAttackMove : kOrderMove;
                for (int i = 0; i < kMaxUnits; ++i) {
                    if (st->units[i].active && st->units[i].selected && st->units[i].faction == 0 && !isBuilding(st->units[i].kind)) {
                        st->units[i].order = ord;
                        st->units[i].tx = (wx + (i % 3) * 16 - 16) << 2;
                        st->units[i].ty = (wy + ((i / 3) % 3) * 16 - 16) << 2;
                    }
                }
                st->markerX = static_cast<int16_t>(wx);
                st->markerY = static_cast<int16_t>(wy);
                st->markerTimer = 24;
                st->markerColor = (ord == kOrderAttackMove) ? 1 : 0;
                st->sfxFlags |= kSfxBitOrder;
                st->cmdMode = kCmdNormal;
            } else {
                st->dragging = 1;
                st->dragStartX = in.mouseX;
                st->dragStartY = in.mouseY;
                st->dragCurX = in.mouseX;
                st->dragCurY = in.mouseY;
            }
        }
        if (st->dragging) { st->dragCurX = in.mouseX; st->dragCurY = in.mouseY; }
        if (rClick) {
            int hitEnemy = -1;
            for (int i = 0; i < kMaxUnits; ++i) {
                const Unit& u = st->units[i];
                if (!u.active || u.faction != 1) continue;
                int dx = (u.x >> 2) - wx, dy = (u.y >> 2) - wy;
                if (dx * dx + dy * dy <= (u.radius + 10) * (u.radius + 10)) { hitEnemy = i; break; }
            }
            for (int i = 0; i < kMaxUnits; ++i) {
                Unit& u = st->units[i];
                if (!u.active || !u.selected || u.faction != 0 || isBuilding(u.kind)) continue;
                if (hitEnemy >= 0) { u.order = kOrderAttackTarget; u.targetIdx = static_cast<int16_t>(hitEnemy); }
                else {
                    u.order = kOrderMove;
                    u.tx = (wx + (i % 3) * 16 - 16) << 2;
                    u.ty = (wy + ((i / 3) % 3) * 16 - 16) << 2;
                }
            }
            st->markerX = static_cast<int16_t>(wx);
            st->markerY = static_cast<int16_t>(wy);
            st->markerTimer = 22;
            st->markerColor = hitEnemy >= 0 ? 1 : 0;
            st->sfxFlags |= kSfxBitOrder;
        }
    }

    if (clickUp && st->dragging) {
        st->dragging = 0;
        int x0 = icMin(st->dragStartX, st->dragCurX) + st->camX;
        int x1 = icMax(st->dragStartX, st->dragCurX) + st->camX;
        int y0 = icMin(st->dragStartY, st->dragCurY) - kTopBarH + st->camY;
        int y1 = icMax(st->dragStartY, st->dragCurY) - kTopBarH + st->camY;
        clearSelection(st);
        if (x1 - x0 < 8 && y1 - y0 < 8) {
            for (int i = 0; i < kMaxUnits; ++i) {
                Unit& u = st->units[i];
                if (!u.active) continue;
                int dx = (u.x >> 2) - x0, dy = (u.y >> 2) - y0;
                if (dx * dx + dy * dy <= (u.radius + 8) * (u.radius + 8)) { u.selected = 1; break; }
            }
        } else {
            int picked = 0;
            for (int i = 0; i < kMaxUnits && picked < kMaxSelection; ++i) {
                Unit& u = st->units[i];
                if (!u.active || u.faction != 0 || isBuilding(u.kind)) continue;
                int ux = u.x >> 2, uy = u.y >> 2;
                if (ux >= x0 && ux <= x1 && uy >= y0 && uy <= y1) { u.selected = 1; ++picked; }
            }
        }
        updateSelectionSummary(st);
    }
    st->prevMouseDown = in.mouseDown;
    st->prevRightDown = in.rightDown;

    if (st->autoCmd && st->outcome == 0 && (st->tick % 96u) == 48u) {
        if (countFactionUnits(st, 0, false) < 18) {
            if (st->armyMode == kArmyGuard) issueTrainCommand(st, ((st->tick / 96u) & 1u) ? kBattleTank : kGuardRifle);
            else if (st->armyMode == kArmyAllied) issueTrainCommand(st, ((st->tick / 96u) % 3u == 0u) ? kBattleTank : (((st->tick / 96u) % 3u == 1u) ? kGuardRifle : kIronTrooper));
            else issueTrainCommand(st, ((st->tick / 96u) % 3u == 0u) ? kDreadMech : kIronTrooper);
        }
        if (st->orbitalCd == 0 && st->tick > 180u) {
            int target = findNearestEnemy(st, 0, 580 << 2, 240 << 2, 480);
            if (target >= 0) {
                triggerOrbitalStrike(st, static_cast<int16_t>(st->units[target].x >> 2),
                                     static_cast<int16_t>(st->units[target].y >> 2));
            }
        }
    }

    if (st->outcome == 0 && --st->waveTimer <= 0) {
        spawnEnemyWave(st);
        st->waveTimer = 540;
    }

    for (int i = 0; i < kMaxUnits; ++i) {
        Unit& u = st->units[i];
        if (!u.active) continue;
        if (u.cd > 0) --u.cd;
        if (u.flash > 0) --u.flash;

        if (u.trainKind != kUnitNone) {
            if (--u.trainTimer <= 0) {
                int count = (u.trainKind == kGuardRifle) ? 2 : 1;
                for (int n = 0; n < count; ++n) {
                    int sp = spawnUnit(st, u.faction, u.trainKind, (u.x >> 2) + 42 + n * 16, (u.y >> 2) + 28);
                    if (sp >= 0) {
                        if (u.trainKind == kServitor) {
                            st->units[sp].order = kOrderHarvest;
                            st->units[sp].targetIdx = static_cast<int16_t>(findNearestResource(st, u.x, u.y));
                        } else {
                            st->units[sp].order = kOrderAttackMove;
                            st->units[sp].tx = 580 << 2;
                            st->units[sp].ty = 240 << 2;
                        }
                    }
                }
                st->sfxFlags |= kSfxBitTrainReady;
                u.trainKind = kUnitNone;
            }
        }

        if (u.kind == kServitor && (u.order == kOrderHarvest || u.order == kOrderReturnOre)) {
            if (u.order == kOrderHarvest) {
                int ri = u.targetIdx;
                if (ri < 0 || ri >= kMaxResources || !st->resources[ri].active) {
                    ri = findNearestResource(st, u.x, u.y);
                    u.targetIdx = static_cast<int16_t>(ri);
                }
                if (ri >= 0) {
                    int32_t tx = st->resources[ri].x << 2, ty = st->resources[ri].y << 2;
                    int32_t dx = tx - u.x, dy = ty - u.y;
                    int32_t dist = icSqrt(static_cast<uint32_t>((dx >> 2) * (dx >> 2) + (dy >> 2) * (dy >> 2)));
                    u.facing = static_cast<uint8_t>((dx < 0 ? 1u : 0u) | (dy < 0 ? 2u : 0u));
                    if (dist < 26) {
                        if ((st->tick & 7u) == 0u) spawnParticle(st, 4, st->resources[ri].x, st->resources[ri].y - 10, 0, -1, 10, packRGB(118, 232, 255));
                        if (u.cd == 0) {
                            u.carryingOre = 1;
                            st->resources[ri].amount = static_cast<int16_t>(icMax(0, st->resources[ri].amount - 8));
                            if (st->resources[ri].amount == 0) st->resources[ri].active = 0;
                            u.order = kOrderReturnOre;
                            u.cd = 18;
                        }
                    } else { u.x += (dx * u.speed) / (dist << 2); u.y += (dy * u.speed) / (dist << 2); }
                }
            } else {
                int bi = findNearestHQ(st, u.x, u.y);
                if (bi >= 0) {
                    int32_t dx = st->units[bi].x - u.x, dy = st->units[bi].y - u.y;
                    int32_t dist = icSqrt(static_cast<uint32_t>((dx >> 2) * (dx >> 2) + (dy >> 2) * (dy >> 2)));
                    u.facing = static_cast<uint8_t>((dx < 0 ? 1u : 0u) | (dy < 0 ? 2u : 0u));
                    if (dist < 44) { u.carryingOre = 0; st->ore += 12; st->fuel += 4; u.order = kOrderHarvest; }
                    else { u.x += (dx * u.speed) / (dist << 2); u.y += (dy * u.speed) / (dist << 2); }
                }
            }
            continue;
        }

        if (u.dmg > 0) {
            int tgt = -1;
            if (u.order == kOrderAttackTarget && u.targetIdx >= 0 && u.targetIdx < kMaxUnits &&
                st->units[u.targetIdx].active && st->units[u.targetIdx].faction != u.faction) {
                tgt = u.targetIdx;
            } else {
                tgt = findNearestEnemy(st, u.faction, u.x, u.y, u.range + 110);
            }
            if (tgt >= 0) {
                Unit& e = st->units[tgt];
                int32_t dx = (e.x - u.x) >> 2, dy = (e.y - u.y) >> 2;
                int32_t dist = icSqrt(static_cast<uint32_t>(dx * dx + dy * dy));
                u.facing = static_cast<uint8_t>((dx < 0 ? 1u : 0u) | (dy < 0 ? 2u : 0u));
                if (dist <= u.range + e.radius) {
                    if (u.cd == 0) {
                        int16_t cd = hasOfficerAura(st, u) ? static_cast<int16_t>((u.maxCd * 65) / 100) : u.maxCd;
                        u.cd = cd < 5 ? 5 : cd;
                        if (u.range <= 44) {
                            applyDamage(st, tgt, i, u.dmg);
                            spawnParticle(st, 3, e.x >> 2, (e.y >> 2) - 10, 0, -1, 8,
                                          e.faction == 1 ? packRGB(196, 36, 58) : packRGB(255, 208, 86));
                        } else {
                            uint8_t pk = 0;
                            if (u.kind == kDreadMech) pk = 1;
                            else if (u.faction == 1) pk = 2;
                            else if (u.kind == kAutoTurret || u.kind == kFieldBunker || u.kind == kGuardBunker) pk = (u.kind == kAutoTurret ? 3 : 4);
                            else if (u.kind == kGuardRifle) pk = 4;
                            else if (u.kind == kBattleTank) pk = 5;
                            else if (u.kind == kArtillery) pk = 6;
                            int32_t ox = (dx < 0 ? -12 : 12) << 2;
                            int32_t oy = (u.kind == kDreadMech || u.kind == kBattleTank || u.kind == kArtillery ? -24 : -18) << 2;
                            spawnProjectile(st, u.faction, pk, u.x + ox, u.y + oy, e.x, e.y - (14 << 2), u.dmg);
                        }
                    }
                    continue;
                } else if (!isBuilding(u.kind) && u.order != kOrderHold && u.order != kOrderMove) {
                    u.x += (dx * u.speed) / icMax(1, dist);
                    u.y += (dy * u.speed) / icMax(1, dist);
                    continue;
                }
            }
        }

        if (!isBuilding(u.kind) && (u.order == kOrderMove || u.order == kOrderAttackMove)) {
            int32_t dx = (u.tx - u.x) >> 2, dy = (u.ty - u.y) >> 2;
            int32_t dist = icSqrt(static_cast<uint32_t>(dx * dx + dy * dy));
            if (dist < 10) u.order = kOrderIdle;
            else {
                u.facing = static_cast<uint8_t>((dx < 0 ? 1u : 0u) | (dy < 0 ? 2u : 0u));
                u.x += (dx * u.speed) / dist;
                u.y += (dy * u.speed) / dist;
            }
        }
    }

    for (int i = 0; i < kMaxUnits; ++i) {
        Unit& a = st->units[i];
        if (!a.active || isBuilding(a.kind)) continue;
        for (int j = i + 1; j < kMaxUnits; ++j) {
            Unit& b = st->units[j];
            if (!b.active || isBuilding(b.kind)) continue;
            int32_t dx = (b.x - a.x) >> 2, dy = (b.y - a.y) >> 2;
            int32_t minD = a.radius + b.radius + 2;
            if (icAbs(dx) < minD && icAbs(dy) < minD && dx * dx + dy * dy < minD * minD) {
                int32_t px = (dx == 0 && dy == 0) ? 2 : (dx > 0 ? 1 : -1);
                int32_t py = (dy > 0 ? 1 : -1);
                a.x -= px; a.y -= py;
                b.x += px; b.y += py;
            }
        }
        a.x = icClamp(a.x, 24 << 2, (kMapW - 24) << 2);
        a.y = icClamp(a.y, 24 << 2, (kMapH - 24) << 2);
    }

    for (int i = 0; i < kMaxProjectiles; ++i) {
        Projectile& p = st->projectiles[i];
        if (!p.active) continue;
        p.sx = p.x; p.sy = p.y;
        p.x += p.vx; p.y += p.vy;
        if (--p.life == 0) { p.active = 0; continue; }
        int px = p.x >> 2, py = p.y >> 2;
        for (int u = 0; u < kMaxUnits; ++u) {
            Unit& tu = st->units[u];
            if (!tu.active || tu.faction == p.faction) continue;
            int dx = (tu.x >> 2) - px, dy = ((tu.y >> 2) - 12) - py;
            if (dx * dx + dy * dy <= (tu.radius + 6) * (tu.radius + 6)) {
                if (p.kind == 5) {
                    applySplashDamage(st, p.faction, px, py, 36, p.dmg);
                    spawnExplosion(st, px, py, 0, 0);
                } else if (p.kind == 6) {
                    applySplashDamage(st, p.faction, px, py, 56, p.dmg);
                    spawnExplosion(st, px, py, 1, 0);
                } else {
                    applyDamage(st, u, -1, p.dmg);
                    if (p.kind == 1) spawnExplosion(st, px, py, 0, 0);
                    else spawnParticle(st, 0, px, py, 0, -1, 7,
                                       p.kind == 2 ? packRGB(140, 248, 64) : (p.kind == 4 ? packRGB(255, 64, 52) : packRGB(255, 228, 108)));
                }
                p.active = 0;
                break;
            }
        }
    }

    for (int i = 0; i < kMaxParticles; ++i) {
        Particle& p = st->particles[i];
        if (!p.active) continue;
        p.x = static_cast<int16_t>(p.x + p.vx);
        p.y = static_cast<int16_t>(p.y + p.vy);
        if (--p.life == 0) p.active = 0;
    }

    if ((st->tick & 3u) == 0u) revealFog(st);
    updateSelectionSummary(st);

    if (st->outcome == 0) {
        if (countFactionUnits(st, 1, true) == 0) st->outcome = 1;
        else if (countFactionUnits(st, 0, true) == 0) st->outcome = 2;
    }
}

void renderGame(GameState* st) {
    uint32_t* fb = st->framebuffer;

    // 1. Full-height seamless pre-rendered 3D terrain + organic wave-rippled Bio-Creep
    const uint32_t fogBlack = packRGB(8, 9, 12);
    const uint32_t creepRimOuter = packRGB(34, 12, 32);
    const uint32_t creepRimInner = packRGB(78, 30, 64);
    struct CreepAnchor { int16_t x, y, r; };
    CreepAnchor anchors[16];
    int nAnchors = 0;
    for (int i = 0; i < kMaxUnits && nAnchors < 16; ++i) {
        const Unit& u = st->units[i];
        if (!u.active || u.faction != 1 || !isBuilding(u.kind)) continue;
        anchors[nAnchors++] = {static_cast<int16_t>(u.x >> 2), static_cast<int16_t>(u.y >> 2),
                               static_cast<int16_t>(u.kind == kHiveSpire ? 176 : 112)};
    }
    for (int sy = 0; sy < kViewH; ++sy) {
        int wy = st->camY + sy;
        int tr = wy >> 5;
        int ashRow = (wy & 127) << 7;
        int creepRow = (wy % atlas::kCreepSz) * atlas::kCreepSz;
        uint32_t* dstRow = fb + (kTopBarH + sy) * kScreenW;
        for (int sx = 0; sx < kScreenW; ++sx) {
            int wx = st->camX + sx;
            int tc = wx >> 5;
            if (tc < 0 || tc >= kMapCols || tr < 0 || tr >= kMapRows) { dstRow[sx] = fogBlack; continue; }
            uint8_t fog = st->fog[tr * kMapCols + tc];
            if (fog == 0) { dstRow[sx] = fogBlack; continue; }
            int ripple = (((wx + wy * 2) & 15) < 8 ? ((wx + wy * 2) & 7) : (7 - ((wx + wy * 2) & 7)))
                       + (((wx * 3 - wy) & 15) < 8 ? 3 : -2);
            bool isCreep = false, isRimOuter = false, isRimInner = false;
            int heartX = 816 + ripple * 3;
            if (wx >= heartX) {
                isCreep = true;
                if (wx < heartX + 3) isRimOuter = true;
                else if (wx < heartX + 7) isRimInner = true;
            }
            for (int a = 0; a < nAnchors; ++a) {
                int dx = wx - anchors[a].x;
                int dy = ((wy - anchors[a].y) * 5) / 4;
                int rad = anchors[a].r + ripple;
                int d2 = dx * dx + dy * dy;
                if (d2 <= rad * rad) {
                    isCreep = true;
                    int rIn = rad - 6, rOut = rad - 3;
                    if (d2 >= rOut * rOut && !isRimInner) isRimOuter = true;
                    else if (d2 >= rIn * rIn) isRimInner = true;
                }
            }
            uint32_t col = isCreep
                ? atlas::kPalTerrain[atlas::kCreepTex[creepRow + (wx % atlas::kCreepSz)]]
                : atlas::kPalTerrain[atlas::kAshTex[ashRow + (wx & 127)]];
            if (isRimInner) col = blendRGB(col, creepRimInner, 130);
            else if (isRimOuter) col = blendRGB(col, creepRimOuter, 190);
            if (fog == 1) col = dimRGB(col, 9, 20);
            dstRow[sx] = col;
        }
    }

    // 2. Scorch & ichor decals
    for (int i = 0; i < kMaxScorches; ++i) {
        const Scorch& s = st->scorches[i];
        if (!s.active) continue;
        fillEllipseBlend(fb, s.x - st->camX, kTopBarH + s.y - st->camY, s.radius, s.radius * 2 / 3,
                         s.isIchor ? packRGB(76, 16, 42) : packRGB(18, 16, 16), 140, kTopBarH, kConsoleTop);
    }

    // 3. Collect & Y-sort all visible resources + units
    struct RenderItem { int16_t footY; uint8_t isResource; uint8_t idx; };
    RenderItem items[kMaxUnits + kMaxResources];
    int itemCount = 0;
    for (int i = 0; i < kMaxResources; ++i) {
        const ResourceNode& rn = st->resources[i];
        if (!rn.active) continue;
        int tc = rn.x >> 5, tr = rn.y >> 5;
        if (tc >= 0 && tc < kMapCols && tr >= 0 && tr < kMapRows && st->fog[tr * kMapCols + tc] == 0) continue;
        int sx = rn.x - st->camX, sy = rn.y - st->camY;
        if (sx < -60 || sx > kScreenW + 60 || sy < -60 || sy > kViewH + 60) continue;
        items[itemCount++] = {static_cast<int16_t>(rn.y), 1, static_cast<uint8_t>(i)};
    }
    for (int i = 0; i < kMaxUnits; ++i) {
        const Unit& u = st->units[i];
        if (!u.active) continue;
        int wx = u.x >> 2, wy = u.y >> 2;
        int tc = wx >> 5, tr = wy >> 5;
        if (u.faction == 1 && tc >= 0 && tc < kMapCols && tr >= 0 && tr < kMapRows && st->fog[tr * kMapCols + tc] < 2) continue;
        int sx = wx - st->camX, sy = wy - st->camY;
        if (sx < -80 || sx > kScreenW + 80 || sy < -80 || sy > kViewH + 80) continue;
        items[itemCount++] = {static_cast<int16_t>(wy), 0, static_cast<uint8_t>(i)};
    }
    for (int i = 1; i < itemCount; ++i) {
        RenderItem key = items[i];
        int j = i - 1;
        while (j >= 0 && items[j].footY > key.footY) { items[j + 1] = items[j]; --j; }
        items[j + 1] = key;
    }

    // 3a. Ground shadows, Officer gold aura rings & neon selection ellipses
    for (int i = 0; i < itemCount; ++i) {
        const RenderItem& it = items[i];
        if (it.isResource) {
            const ResourceNode& rn = st->resources[it.idx];
            fillEllipseBlend(fb, rn.x - st->camX, kTopBarH + rn.y - st->camY,
                             rn.isFuel ? 22 : 18, rn.isFuel ? 10 : 8, packRGB(6, 6, 8), 115, kTopBarH, kConsoleTop);
        } else {
            const Unit& u = st->units[it.idx];
            int sx = (u.x >> 2) - st->camX, sy = kTopBarH + (u.y >> 2) - st->camY;
            if (u.kind == kOfficer) {
                uint32_t auraCol = ((st->tick / 8u) & 1u) ? packRGB(238, 198, 68) : packRGB(186, 148, 42);
                drawEllipseOutline(fb, sx, sy, 68, 36, auraCol, kTopBarH, kConsoleTop);
            }
            fillEllipseBlend(fb, sx, sy, u.radius + 2, icMax(6, (u.radius * 45) / 100), packRGB(6, 6, 8), 118, kTopBarH, kConsoleTop);
            if (u.selected) {
                uint32_t sc = (u.faction == 0) ? packRGB(40, 232, 80) : packRGB(240, 56, 56);
                drawEllipseOutline(fb, sx, sy, u.radius + 4, icMax(8, (u.radius * 52) / 100), sc, kTopBarH, kConsoleTop);
                drawEllipseOutline(fb, sx, sy, u.radius + 3, icMax(7, (u.radius * 50) / 100), sc, kTopBarH, kConsoleTop);
            }
        }
    }

    // 3b. Pre-rendered 3D isometric RLE sprites (back-to-front!)
    for (int i = 0; i < itemCount; ++i) {
        const RenderItem& it = items[i];
        if (it.isResource) {
            const ResourceNode& rn = st->resources[it.idx];
            int sx = rn.x - st->camX, sy = kTopBarH + rn.y - st->camY;
            blitRleSprite(fb, rn.isFuel ? atlas::kSprGeyser : atlas::kSprCrystal, sx, sy, false, false);
            if (rn.isFuel) {
                int fy = sy - 10 - static_cast<int>((st->tick / 2u) % 14u);
                fillCircleBlend(fb, sx + static_cast<int>((st->tick % 5u) - 2), fy, 4, packRGB(96, 255, 148), 90, kTopBarH, kConsoleTop);
            }
        } else {
            const Unit& u = st->units[it.idx];
            int sx = (u.x >> 2) - st->camX, sy = kTopBarH + (u.y >> 2) - st->camY;
            bool moving = (!isBuilding(u.kind) && (u.order == kOrderMove || u.order == kOrderAttackMove || u.order == kOrderHarvest || u.order == kOrderReturnOre));
            int bob = moving ? static_cast<int>((st->tick / 4u) & 1u) : 0;
            bool flipX = false;
            uint8_t sprId = unitSpriteId(u.kind, u.facing, flipX);
            blitRleSprite(fb, sprId, sx, sy - bob, flipX, u.flash > 0);
            if (u.kind == kServitor && u.carryingOre) {
                fillRectClip(fb, sx - 3, sy - 24, 6, 5, packRGB(88, 224, 255), kTopBarH, kConsoleTop);
                fillRectClip(fb, sx - 1, sy - 26, 2, 7, packRGB(208, 248, 255), kTopBarH, kConsoleTop);
            }
            if (u.cd > u.maxCd - 3 && u.dmg > 0 && u.range > 44) {
                int mx = sx + ((u.facing & 1u) ? -14 : 14);
                int my = sy - (u.kind == kDreadMech || u.kind == kBattleTank || u.kind == kArtillery ? 24 : 18);
                uint32_t fc = (u.kind == kDreadMech) ? packRGB(112, 232, 255)
                            : (u.kind == kGuardRifle || u.kind == kFieldBunker || u.kind == kGuardBunker) ? packRGB(255, 68, 52)
                            : (u.faction == 1 ? packRGB(152, 248, 72) : packRGB(255, 236, 128));
                fillCircleBlend(fb, mx, my, (u.kind == kDreadMech || u.kind == kBattleTank || u.kind == kArtillery) ? 7 : 4, fc, 190, kTopBarH, kConsoleTop);
            }
            if (u.selected || u.hp < u.maxHp) {
                const atlas::SpriteMeta& sm = atlas::kSprites[sprId];
                int bw = isBuilding(u.kind) ? 46 : icMax(22, u.radius + 8);
                int bx = sx - bw / 2;
                int by = sy - sm.footY - 7;
                if (by < 2) by = 2;
                fillRectClip(fb, bx - 1, by - 1, bw + 2, 5, packRGB(8, 10, 12), kTopBarH, kConsoleTop);
                int fill = (bw * icMax(0, u.hp)) / icMax(1, u.maxHp);
                uint32_t hpCol = (u.hp * 3 > u.maxHp * 2) ? packRGB(48, 232, 72)
                               : (u.hp * 3 > u.maxHp ? packRGB(244, 208, 44) : packRGB(240, 48, 48));
                fillRectClip(fb, bx, by, fill, 3, hpCol, kTopBarH, kConsoleTop);
                for (int seg = 6; seg < bw; seg += 6) fillRectClip(fb, bx + seg, by, 1, 3, packRGB(12, 16, 18), kTopBarH, kConsoleTop);
            }
            if (u.trainKind != kUnitNone && u.trainTotal > 0) {
                int bw = 42, bx = sx - bw / 2, by = sy + 6;
                fillRectClip(fb, bx - 1, by - 1, bw + 2, 5, packRGB(8, 12, 18), kTopBarH, kConsoleTop);
                fillRectClip(fb, bx, by, (bw * (u.trainTotal - u.trainTimer)) / u.trainTotal, 3, packRGB(72, 198, 255), kTopBarH, kConsoleTop);
            }
        }
    }

    // 4. Projectiles (bolter, plasma, acid, crimson lasgun beam, cannon & Earthshaker shells!)
    for (int i = 0; i < kMaxProjectiles; ++i) {
        const Projectile& p = st->projectiles[i];
        if (!p.active) continue;
        int x0 = (p.sx >> 2) - st->camX, y0 = kTopBarH + (p.sy >> 2) - st->camY;
        int x1 = (p.x >> 2) - st->camX, y1 = kTopBarH + (p.y >> 2) - st->camY;
        if (p.kind == 0 || p.kind == 3) {
            drawLineClip(fb, x0, y0, x1, y1, packRGB(255, 224, 102), kTopBarH, kConsoleTop);
            putPxClip(fb, x1, y1, packRGB(255, 255, 255), kTopBarH, kConsoleTop);
        } else if (p.kind == 4) {
            // Bright crimson Solar Guard las-rifle beam!
            drawLineClip(fb, x0, y0, x1, y1, packRGB(255, 42, 36), kTopBarH, kConsoleTop);
            drawLineClip(fb, x0, y0 - 1, x1, y1 - 1, packRGB(255, 168, 148), kTopBarH, kConsoleTop);
        } else if (p.kind == 5 || p.kind == 6) {
            int r = (p.kind == 6) ? 6 : 4;
            fillCircleBlend(fb, x1, y1, r + 3, packRGB(255, 152, 42), 140, kTopBarH, kConsoleTop);
            fillCircleClip(fb, x1, y1, r, packRGB(255, 232, 132), kTopBarH, kConsoleTop);
        } else if (p.kind == 1) {
            fillCircleBlend(fb, x1, y1, 7, packRGB(64, 208, 255), 145, kTopBarH, kConsoleTop);
            fillCircleClip(fb, x1, y1, 3, packRGB(224, 252, 255), kTopBarH, kConsoleTop);
        } else {
            fillCircleBlend(fb, x1, y1, 5, packRGB(128, 248, 56), 130, kTopBarH, kConsoleTop);
            fillCircleClip(fb, x1, y1, 3, packRGB(210, 255, 132), kTopBarH, kConsoleTop);
        }
    }
    if (st->orbitalTimer > 0) {
        int ox = st->orbitalX - st->camX, oy = kTopBarH + st->orbitalY - st->camY;
        int bw = st->orbitalTimer > 14 ? 26 : st->orbitalTimer * 2;
        fillRectBlend(fb, ox - bw / 2, kTopBarH, bw, oy - kTopBarH, packRGB(255, 206, 84), 190, kTopBarH, kConsoleTop);
        fillRectClip(fb, ox - icMax(2, bw / 4), kTopBarH, icMax(4, bw / 2), oy - kTopBarH, packRGB(255, 255, 232), kTopBarH, kConsoleTop);
        fillEllipseBlend(fb, ox, oy, 50 - st->orbitalTimer, 24 - st->orbitalTimer / 2, packRGB(255, 152, 42), 115, kTopBarH, kConsoleTop);
    }

    // 5. Particles & fiery explosion rings
    for (int i = 0; i < kMaxParticles; ++i) {
        const Particle& p = st->particles[i];
        if (!p.active) continue;
        int sx = p.x - st->camX, sy = kTopBarH + p.y - st->camY;
        if (p.kind == 2) {
            int r = 7 + (p.maxLife - p.life) * 2;
            fillEllipseBlend(fb, sx, sy, icMax(3, r - 3), icMax(2, (r - 3) * 2 / 3), p.color, 95, kTopBarH, kConsoleTop);
            if (p.life > p.maxLife / 2) fillEllipseBlend(fb, sx, sy, icMax(2, r / 2), icMax(2, r / 3), packRGB(255, 244, 168), 160, kTopBarH, kConsoleTop);
            drawEllipseOutline(fb, sx, sy, r, r * 2 / 3, p.color, kTopBarH, kConsoleTop);
        } else {
            fillRectClip(fb, sx - 1, sy - 1, 3, 3, p.color, kTopBarH, kConsoleTop);
        }
    }

    if (st->markerTimer > 0) {
        int r = st->markerTimer / 2 + 2;
        drawEllipseOutline(fb, st->markerX - st->camX, kTopBarH + st->markerY - st->camY, r, r * 2 / 3,
                           st->markerColor == 1 ? packRGB(248, 64, 64) : packRGB(56, 238, 92), kTopBarH, kConsoleTop);
    }
    if (st->dragging) {
        int x0 = icMin(st->dragStartX, st->dragCurX);
        int y0 = icMax(kTopBarH, icMin(st->dragStartY, st->dragCurY));
        frameRect(fb, x0, y0, icAbs(st->dragCurX - st->dragStartX), icAbs(st->dragCurY - st->dragStartY),
                  packRGB(48, 244, 88), kTopBarH, kConsoleTop);
    }

    // 6. Floating Top-Right Resource Counters & Top-Left Mode / Auto / Reset Steel Pills
    fillRectBlend(fb, 412, 3, 224, 19, packRGB(6, 10, 14), 178, 0, kConsoleTop);
    frameRect(fb, 412, 3, 224, 19, packRGB(76, 86, 98), 0, kConsoleTop);
    fillRectClip(fb, 420, 7, 7, 10, packRGB(62, 194, 255));
    fillRectClip(fb, 422, 5, 3, 14, packRGB(210, 248, 255));
    drawIntShadow(fb, 432, 9, st->ore, packRGB(128, 228, 255));
    fillRectClip(fb, 488, 6, 8, 12, packRGB(48, 228, 112));
    fillRectClip(fb, 490, 8, 4, 8, packRGB(168, 255, 196));
    drawIntShadow(fb, 501, 9, st->fuel, packRGB(132, 248, 168));
    fillRectClip(fb, 558, 7, 8, 9, packRGB(232, 188, 56));
    fillRectClip(fb, 560, 9, 4, 2, packRGB(255, 92, 68));
    int px = drawIntShadow(fb, 571, 9, supplyUsed(st, 0), packRGB(255, 224, 104));
    drawTextShadow(fb, px, 9, "/", packRGB(196, 184, 142));
    drawIntShadow(fb, px + 7, 9, supplyCap(st, 0), packRGB(255, 224, 104));

    fillRectBlend(fb, 4, 3, 96, 19, packRGB(6, 10, 14), 178, 0, kConsoleTop);
    frameRect(fb, 4, 3, 96, 19, packRGB(76, 86, 98), 0, kConsoleTop);
    drawTextShadow(fb, 10, 9, "W", packRGB(240, 96, 88));
    drawIntShadow(fb, 18, 9, st->wave, packRGB(255, 228, 212));
    drawTextShadow(fb, 42, 9, "KO", packRGB(224, 196, 108));
    drawIntShadow(fb, 58, 9, st->enemyKills, packRGB(255, 232, 152));
    const char* modeLbl = (st->armyMode == kArmyGuard) ? "GUARD" : (st->armyMode == kArmyCrusade ? "CRUSADE" : "ALLIED");
    uint32_t modeBg = (st->armyMode == kArmyGuard) ? packRGB(62, 74, 42) : (st->armyMode == kArmyCrusade ? packRGB(34, 60, 104) : packRGB(52, 64, 72));
    drawBevelPanel(fb, 104, 4, 58, 17, modeBg, packRGB(142, 152, 118), packRGB(12, 14, 18));
    drawTextShadow(fb, 111, 9, modeLbl, packRGB(248, 236, 184));
    drawBevelPanel(fb, 166, 4, 52, 17, st->autoCmd ? packRGB(34, 68, 112) : packRGB(42, 46, 54),
                   packRGB(122, 134, 148), packRGB(12, 14, 18));
    drawTextShadow(fb, 173, 9, st->autoCmd ? "AUTO:1" : "AUTO:0", packRGB(244, 232, 188));
    drawBevelPanel(fb, 222, 4, 48, 17, packRGB(68, 32, 34), packRGB(132, 102, 96), packRGB(12, 10, 12));
    drawTextShadow(fb, 231, 9, "RESET", packRGB(255, 224, 212));

    // 7. Authentic 1998 StarCraft 4-Zone Riveted Steel Bottom Console (y = 364..480)
    drawBevelPanel(fb, 0, kConsoleTop, kScreenW, kScreenH - kConsoleTop,
                   packRGB(46, 52, 60), packRGB(132, 140, 152), packRGB(14, 16, 20));
    fillRectClip(fb, 137, kConsoleTop, 3, 116, packRGB(24, 28, 34));
    fillRectClip(fb, 389, kConsoleTop, 3, 116, packRGB(24, 28, 34));
    fillRectClip(fb, 467, kConsoleTop, 3, 116, packRGB(24, 28, 34));
    for (int rx = 3; rx < kScreenW; rx += 134) {
        fillRectClip(fb, rx, kConsoleTop + 2, 3, 3, packRGB(178, 186, 198));
        fillRectClip(fb, rx, kScreenH - 5, 3, 3, packRGB(178, 186, 198));
    }

    // ZONE 1: Hazard Stripes + Tactical Minimap
    for (int y = 0; y < 10; ++y) {
        for (int x = 0; x < 128; ++x) {
            putPx(fb, 4 + x, kConsoleTop + 4 + y, (((x + y) / 6) & 1) == 0 ? packRGB(216, 174, 34) : packRGB(22, 24, 26));
        }
    }
    frameRect(fb, 4, kConsoleTop + 4, 128, 10, packRGB(14, 16, 20));
    const int mmX = 6, mmY = kConsoleTop + 16, mmW = 124, mmH = 94;
    drawBevelPanel(fb, mmX - 2, mmY - 2, mmW + 4, mmH + 4, packRGB(8, 9, 12), packRGB(108, 116, 128), packRGB(12, 14, 16));
    for (int y = 0; y < mmH; ++y) {
        int tr = ((y * kMapH) / mmH) >> 5;
        for (int x = 0; x < mmW; ++x) {
            int tc = ((x * kMapW) / mmW) >> 5;
            uint8_t fog = st->fog[tr * kMapCols + tc];
            if (fog == 0) continue;
            uint32_t col = st->creep[tr * kMapCols + tc] ? packRGB(82, 32, 72) : packRGB(64, 56, 48);
            if (fog == 1) col = dimRGB(col, 5, 10);
            putPx(fb, mmX + x, mmY + y, col);
        }
    }
    for (int i = 0; i < kMaxResources; ++i) {
        if (!st->resources[i].active) continue;
        fillRectClip(fb, mmX + (st->resources[i].x * mmW) / kMapW - 1, mmY + (st->resources[i].y * mmH) / kMapH - 1,
                     3, 3, st->resources[i].isFuel ? packRGB(52, 238, 116) : packRGB(72, 212, 255));
    }
    for (int i = 0; i < kMaxUnits; ++i) {
        const Unit& u = st->units[i];
        if (!u.active) continue;
        int sz = isBuilding(u.kind) ? 4 : 2;
        uint32_t pc = u.faction == 1 ? packRGB(244, 56, 62) : (isGuardKind(u.kind) ? packRGB(168, 214, 96) : packRGB(82, 184, 255));
        fillRectClip(fb, mmX + ((u.x >> 2) * mmW) / kMapW - 1, mmY + ((u.y >> 2) * mmH) / kMapH - 1, sz, sz, pc);
    }
    frameRect(fb, mmX + (st->camX * mmW) / kMapW, mmY + (st->camY * mmH) / kMapH,
              (kScreenW * mmW) / kMapW, (kViewH * mmH) / kMapH, packRGB(248, 248, 252));

    // ZONE 2: CRT Unit Wireframe / 2x6 Squad Grid
    drawBevelPanel(fb, 142, kConsoleTop + 5, 244, 106, packRGB(4, 6, 8), packRGB(98, 106, 118), packRGB(12, 14, 18));
    if (st->selectedCount > 1) {
        int slot = 0;
        for (int i = 0; i < kMaxUnits && slot < 12; ++i) {
            const Unit& u = st->units[i];
            if (!u.active || !u.selected) continue;
            int cx = 148 + (slot % 6) * 39;
            int cy = kConsoleTop + 10 + (slot / 6) * 48;
            drawBevelPanel(fb, cx, cy, 36, 44, packRGB(6, 10, 14), packRGB(62, 128, 198), packRGB(24, 52, 92));
            bool fl = false;
            drawRleWireframe(fb, unitSpriteId(u.kind, 0, fl), cx + 18, cy + 19, 28, 28, u.hp, u.maxHp, true);
            int bw = 28;
            fillRectClip(fb, cx + 4, cy + 36, bw, 4, packRGB(16, 18, 22));
            fillRectClip(fb, cx + 4, cy + 36, (bw * icMax(0, u.hp)) / icMax(1, u.maxHp), 4,
                         u.hp * 3 > u.maxHp * 2 ? packRGB(48, 238, 72) : (u.hp * 3 > u.maxHp ? packRGB(244, 212, 44) : packRGB(240, 52, 52)));
            ++slot;
        }
    } else if (st->primarySel >= 0 && st->units[st->primarySel].active) {
        const Unit& u = st->units[st->primarySel];
        bool fl = false;
        drawRleWireframe(fb, unitSpriteId(u.kind, 0, fl), 184, kConsoleTop + 48, 66, 66, u.hp, u.maxHp, true);
        uint32_t hpCol = (u.hp * 3 > u.maxHp * 2) ? packRGB(52, 244, 80)
                       : (u.hp * 3 > u.maxHp ? packRGB(244, 216, 48) : packRGB(244, 62, 58));
        int hx = drawInt(fb, 156, kConsoleTop + 94, u.hp, hpCol);
        drawText(fb, hx, kConsoleTop + 94, "/", packRGB(140, 156, 148));
        drawInt(fb, hx + 7, kConsoleTop + 94, u.maxHp, hpCol);

        char nm[20], rk[18];
        writeUnitName(u.kind, nm);
        writeUnitRank(u, rk);
        drawText(fb, 234, kConsoleTop + 14, nm, packRGB(248, 248, 255));
        drawText(fb, 234, kConsoleTop + 28, rk, u.faction == 1 ? packRGB(244, 102, 112) : (isGuardKind(u.kind) ? packRGB(178, 224, 108) : packRGB(132, 206, 255)));
        drawText(fb, 234, kConsoleTop + 46, "KILLS", packRGB(168, 178, 190));
        drawInt(fb, 272, kConsoleTop + 46, u.kills, packRGB(248, 216, 84));
        drawBevelPanel(fb, 234, kConsoleTop + 62, 68, 36, packRGB(12, 22, 34), packRGB(76, 148, 226), packRGB(22, 48, 86));
        drawText(fb, 246, kConsoleTop + 68, "ARM", packRGB(132, 204, 255));
        drawInt(fb, 258, kConsoleTop + 82, u.armor, packRGB(248, 248, 255));
        drawBevelPanel(fb, 308, kConsoleTop + 62, 68, 36, packRGB(12, 22, 34), packRGB(76, 148, 226), packRGB(22, 48, 86));
        drawText(fb, 320, kConsoleTop + 68, "DMG", packRGB(255, 196, 112));
        drawInt(fb, 332, kConsoleTop + 82, u.dmg, packRGB(248, 248, 255));
    } else {
        drawText(fb, 186, kConsoleTop + 42, "SECTOR 40K ONLINE", packRGB(244, 212, 82));
        drawText(fb, 174, kConsoleTop + 58, "KEYS 1/2/3: SWITCH ARMY", packRGB(148, 168, 184));
        drawText(fb, 168, kConsoleTop + 72, "RIGHT-CLICK: MOVE/ATTACK", packRGB(148, 168, 184));
    }

    // ZONE 3: Riveted MENU Header + ALWAYS-VISIBLE 64x58 Pre-Rendered 3D Portrait!
    drawBevelPanel(fb, 394, kConsoleTop + 4, 70, 14, packRGB(58, 66, 76), packRGB(152, 162, 176), packRGB(16, 18, 22));
    drawText(fb, 412, kConsoleTop + 8, "MENU", packRGB(238, 224, 152));
    fillRectClip(fb, 398, kConsoleTop + 9, 4, 4, ((st->tick / 10u) & 1u) ? packRGB(56, 244, 96) : packRGB(24, 96, 42));
    fillRectClip(fb, 456, kConsoleTop + 9, 4, 4, ((st->tick / 14u) & 1u) ? packRGB(248, 176, 44) : packRGB(96, 62, 18));
    drawBevelPanel(fb, 394, kConsoleTop + 20, 70, 64, packRGB(8, 10, 14), packRGB(118, 126, 138), packRGB(16, 18, 22));
    uint8_t portId = (st->armyMode == kArmyGuard) ? atlas::kPortGuardSgt : atlas::kPortTrooper;
    if (st->primarySel >= 0 && st->units[st->primarySel].active) {
        const Unit& pu = st->units[st->primarySel];
        portId = unitPortraitId(pu.kind, pu.faction);
    }
    drawPortrait64x58(fb, 397, kConsoleTop + 23, portId, st->tick);
    drawBevelPanel(fb, 394, kConsoleTop + 88, 70, 22, packRGB(22, 26, 32), packRGB(108, 116, 128), packRGB(12, 14, 18));
    drawText(fb, 402, kConsoleTop + 95, "COM-LINK", packRGB(96, 232, 136));

    // ZONE 4: Contextual 3x3 Tactical Command Card (Crusade / Solar Guard!)
    bool guardCard = isGuardContext(st);
    for (int i = 0; i < 9; ++i) {
        int col = i % 3, row = i / 3;
        int bx = 474 + col * 54, by = kConsoleTop + 5 + row * 36;
        bool active = (i == 0 && st->cmdMode == kCmdMove) ||
                      (i == 1 && st->cmdMode == kCmdAttackMove) ||
                      (i == 4 && (st->cmdMode == kCmdBuildChapel || st->cmdMode == kCmdBuildPool)) ||
                      (i == 8 && st->cmdMode == kCmdOrbital);
        uint32_t bg = active ? packRGB(34, 62, 92) : packRGB(10, 12, 16);
        if (i == 8 && st->orbitalCd > 0) bg = packRGB(36, 16, 18);
        drawBevelPanel(fb, bx, by, 52, 34, bg, active ? packRGB(255, 232, 88) : packRGB(124, 132, 144), packRGB(20, 24, 30));
        drawCmdIcon(fb, i, bx, by, guardCard);
        char hk = ' ';
        cmdHotkeyChar(i, guardCard, hk);
        drawChar(fb, bx + 4, by + 24, hk, (i == 8 && st->orbitalCd > 0) ? packRGB(142, 102, 102) : packRGB(248, 232, 68));
    }

    if (st->outcome == 1) {
        drawBevelPanel(fb, 170, 140, 300, 74, packRGB(16, 34, 62), packRGB(244, 212, 84), packRGB(10, 14, 20));
        drawText(fb, 232, 158, "VICTORY!", packRGB(255, 232, 112), 2);
        drawText(fb, 210, 186, "SECTOR 40K PURGED", packRGB(168, 224, 255));
    } else if (st->outcome == 2) {
        drawBevelPanel(fb, 170, 140, 300, 74, packRGB(64, 18, 24), packRGB(244, 96, 84), packRGB(16, 10, 12));
        drawText(fb, 242, 158, "DEFEAT!", packRGB(255, 112, 96), 2);
        drawText(fb, 218, 186, "BASTION OVERRUN", packRGB(248, 208, 200));
    } else if (st->alertTimer > 0 && ((st->tick / 6u) & 1u) == 0u) {
        drawBevelPanel(fb, 210, 28, 220, 20, packRGB(88, 18, 24), packRGB(248, 112, 96), packRGB(24, 10, 12));
        drawText(fb, 226, 35, "SWARM WAVE INCOMING!", packRGB(255, 232, 144));
    }
}

} // namespace iron_crusade
