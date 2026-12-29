#pragma once
// Iron Crusade: Sector 40K -- 100% Clean-Room 1998 Grimdark Gothic RTS Engine
// Pre-rendered 3D isometric sprite, seamless terrain & 3D HUD portrait edition
// targeting PowerPC (native Joy!peff PEF/HFS + Real Mac OS) and Native Host (Linux x64 / Win64).

#include <stdint.h>

namespace iron_crusade {

constexpr int kScreenW = 640;
constexpr int kScreenH = 480;
constexpr int kTopBarH = 0;        // Full-height StarCraft-style battlefield; floating HUD counters
constexpr int kConsoleTop = 364;   // 116 px riveted 4-zone steel command console (364..480)
constexpr int kViewH = kConsoleTop - kTopBarH; // 364 px battlefield viewport
constexpr int kMapCols = 44;
constexpr int kMapRows = 32;
constexpr int kTileSz = 32;
constexpr int kMapW = kMapCols * kTileSz; // 1408
constexpr int kMapH = kMapRows * kTileSz; // 1024

constexpr int kMaxUnits = 96;
constexpr int kMaxResources = 28;
constexpr int kMaxProjectiles = 64;
constexpr int kMaxParticles = 128;
constexpr int kMaxScorches = 48;
constexpr int kMaxSelection = 12;

enum UnitKind : uint8_t {
    kUnitNone = 0,
    // Iron Crusade (Player, Faction 0)
    kBastion,
    kDropChapel,
    kAutoTurret,
    kServitor,
    kIronTrooper,
    kVanguard,
    kDreadMech,
    // Chitin Swarm (Enemy AI, Faction 1)
    kHiveSpire,
    kSporeNest,
    kBioRipper,
    kVenomSpitter,
    kSiegeBehemoth
};

enum OrderKind : uint8_t {
    kOrderIdle = 0,
    kOrderMove,
    kOrderAttackMove,
    kOrderAttackTarget,
    kOrderHold,
    kOrderHarvest,
    kOrderReturnOre
};

enum CommandMode : uint8_t {
    kCmdNormal = 0,
    kCmdAttackMove,
    kCmdMove,
    kCmdOrbital,
    kCmdBuildChapel
};

struct Unit {
    uint8_t active;
    uint8_t faction; // 0 = Iron Crusade, 1 = Chitin Swarm
    uint8_t kind;
    uint8_t order;
    uint8_t selected;
    uint8_t carryingOre;
    uint8_t facing;      // bit0: flipX (west), bit1: NE (north) vs SE (south)
    uint8_t trainKind;   // building queue
    int16_t radius;
    int16_t hp;
    int16_t maxHp;
    int16_t armor;
    int16_t dmg;
    int16_t range;
    int16_t speed;       // fixed-point 1/4 px per tick
    int16_t cd;          // weapon cooldown ticks
    int16_t maxCd;
    int16_t flash;       // hit flash timer
    int16_t trainTimer;
    int16_t trainTotal;
    int16_t kills;
    int16_t targetIdx;   // unit idx or resource idx (-1 none)
    int32_t x;           // fixed-point << 2 (quarter-pixels)
    int32_t y;
    int32_t tx;
    int32_t ty;
};

struct ResourceNode {
    uint8_t active;
    uint8_t isFuel; // 0 = Cyan Crystal, 1 = Emerald Promethium Geyser
    int16_t amount;
    int16_t x;
    int16_t y;
};

struct Projectile {
    uint8_t active;
    uint8_t kind; // 0=bolter, 1=plasma, 2=acid, 3=turret
    uint8_t faction;
    uint8_t life;
    int16_t dmg;
    int32_t x;
    int32_t y;
    int32_t vx;
    int32_t vy;
    int32_t sx;
    int32_t sy;
};

struct Particle {
    uint8_t active;
    uint8_t kind; // 0=spark, 1=smoke, 2=ring, 3=ichor, 4=ore
    uint8_t life;
    uint8_t maxLife;
    int16_t x;
    int16_t y;
    int16_t vx;
    int16_t vy;
    uint32_t color;
};

struct Scorch {
    uint8_t active;
    uint8_t radius;
    int16_t x;
    int16_t y;
    uint8_t isIchor;
};

struct InputState {
    int16_t mouseX;
    int16_t mouseY;
    uint8_t mouseDown;
    uint8_t rightDown;
    uint8_t keyLeft;
    uint8_t keyRight;
    uint8_t keyUp;
    uint8_t keyDown;
    uint8_t keyPressed;
};

struct GameState {
    uint32_t tick;
    uint32_t rng;
    int32_t camX;
    int32_t camY;
    int32_t ore;
    int32_t fuel;
    int16_t wave;
    int16_t waveTimer;
    int16_t orbitalCd;
    int16_t orbitalX;
    int16_t orbitalY;
    int16_t orbitalTimer;
    uint8_t autoCmd;
    uint8_t outcome; // 0=playing, 1=victory, 2=defeat
    uint8_t cmdMode;
    uint8_t dragging;
    uint8_t prevMouseDown;
    uint8_t prevRightDown;
    int16_t dragStartX;
    int16_t dragStartY;
    int16_t dragCurX;
    int16_t dragCurY;
    int16_t markerX;
    int16_t markerY;
    uint8_t markerTimer;
    uint8_t markerColor; // 0=green, 1=red, 2=gold
    int16_t alertTimer;
    int16_t selectedCount;
    int16_t primarySel;
    int16_t enemyKills;
    uint8_t fog[kMapRows * kMapCols];   // 0=unseen, 1=explored, 2=visible
    uint8_t creep[kMapRows * kMapCols]; // 0=ash, 1=bio-creep
    Unit units[kMaxUnits];
    ResourceNode resources[kMaxResources];
    Projectile projectiles[kMaxProjectiles];
    Particle particles[kMaxParticles];
    Scorch scorches[kMaxScorches];
    uint32_t framebuffer[kScreenW * kScreenH]; // 0x00RRGGBB
};

void initGame(GameState* st, uint32_t seed, bool startInClash = true);
void stepGame(GameState* st, const InputState& in);
void renderGame(GameState* st);
int16_t supplyUsed(const GameState* st, uint8_t faction);
int16_t supplyCap(const GameState* st, uint8_t faction);
int16_t countFactionUnits(const GameState* st, uint8_t faction, bool includeBuildings = true);
void triggerOrbitalStrike(GameState* st, int16_t wx, int16_t wy);
void selectSingleUnitKind(GameState* st, uint8_t kind);

} // namespace iron_crusade
