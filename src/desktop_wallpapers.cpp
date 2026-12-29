#include "mac_desktop.h"
#include "archive_extractor.h"
#include "host_volume.h"
#include "m68k_asm.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <queue>

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
#endif
#ifndef STBI_NO_STDIO
#define STBI_NO_STDIO
#endif
#include <stb_image.h>
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

namespace mac {
using namespace desk_internal;

// --- lines 7004..7207 ---
namespace {
// Uses desk_internal::DeskPatternPreset declared in mac_desktop.h.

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

const DeskPatternPreset& deskPatternPresetAtImpl(int idx) {
    return kDeskPatternPresets[std::clamp(idx, 0, 11)];
}

void fillDeskPatternPresetImpl(QuickDraw& qd, const MacRect& r, const DeskPatternPreset& p) {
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

namespace desk_internal {
const DeskPatternPreset& deskPatternPresetAt(int idx) {
    return deskPatternPresetAtImpl(idx);
}
void fillDeskPatternPreset(QuickDraw& qd, const MacRect& r, const DeskPatternPreset& p) {
    fillDeskPatternPresetImpl(qd, r, p);
}
} // namespace desk_internal

void MacDesktop::renderDesktopBackground() {
    int16_t scrW = static_cast<int16_t>(qd_.screenWidth());
    int16_t scrH = static_cast<int16_t>(qd_.screenHeight());
    int16_t topY = shutDownScreen_ ? 0 : 20;
    if (isUsingWallpaper()) {
        rebuildWallpaperCacheIfNeeded();
        if (!wallpaperCache_.empty() && wallpaperCacheW_ == scrW && wallpaperCacheH_ == scrH) {
            renderWallpaperBackground(topY);
            return;
        }
    }
    if (useDesktopPatternPreset_) {
        desk_internal::fillDeskPatternPreset(qd_, {topY, 0, scrH, scrW},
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


// --- lines 15174..15242 ---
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
    wallpaper_.clear();
    wallpaperCacheKey_.clear();
    mem_.writeBytes(lm::DeskPattern, customDesktopPattern_.data(), 8);
    render();
    return true;
}

void MacDesktop::toggleCustomDesktopPatternPixel(int row, int col) {
    if (row < 0 || row >= 8 || col < 0 || col >= 8) return;
    customDesktopPattern_[static_cast<size_t>(row)] ^= static_cast<uint8_t>(0x80u >> col);
    useCustomDesktopPattern_ = true;
    useDesktopPatternPreset_ = false;
    wallpaper_.clear();
    wallpaperCacheKey_.clear();
    mem_.writeBytes(lm::DeskPattern, customDesktopPattern_.data(), 8);
}

void MacDesktop::setCustomPatternColors(int fgIdx, int bgIdx) {
    customPatternFgIdx_ = ((fgIdx % 8) + 8) % 8;
    customPatternBgIdx_ = ((bgIdx % 8) + 8) % 8;
    useCustomDesktopPattern_ = true;
    useDesktopPatternPreset_ = false;
    wallpaper_.clear();
    wallpaperCacheKey_.clear();
    mem_.writeBytes(lm::DeskPattern, customDesktopPattern_.data(), 8);
}


// --- lines 22857..23897 ---
// =========================================================================

namespace {

struct WallpaperPresetInfo {
    const char* id;
    const char* name;
};

static const WallpaperPresetInfo kWallpaperPresets[9] = {
    {"none",          "None (Pattern)"},
    {"retro_stripes", "Retro Stripes"},
    {"platinum_grid", "Platinum Grid"},
    {"sierra_sunset", "Sierra Sunset"},
    {"tahoe_ripples", "Tahoe Ripples"},
    {"deep_space",    "Deep Space"},
    {"happy_mosaic",  "Happy Mosaic"},
    {"bondi_wave",    "Bondi Wave"},
    {"vintage_linen", "Vintage Linen"},
};

static const char* kWallpaperModeIds[4] = {"fill", "fit", "center", "tile"};
static const char* kWallpaperModeLabels[4] = {"Fill", "Fit", "Center", "Tile"};

static std::string normalizeWallpaperModeStr(const std::string& mode) {
    std::string m;
    m.reserve(mode.size());
    for (char c : mode) {
        if (!std::isspace(static_cast<unsigned char>(c))) {
            m.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        }
    }
    if (m == "fit" || m == "center" || m == "tile") return m;
    return "fill";
}

static int findWallpaperPresetIndex(const std::string& idOrName) {
    std::string k;
    k.reserve(idOrName.size());
    for (char c : idOrName) k.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    if (k.empty() || k == "none") return 0;
    for (int i = 0; i < 9; ++i) {
        if (k == kWallpaperPresets[i].id) return i;
        std::string nm;
        for (const char* p = kWallpaperPresets[i].name; *p; ++p) {
            nm.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(*p))));
        }
        if (k == nm) return i;
    }
    return -1;
}

static inline uint8_t clampU8(int v) {
    return static_cast<uint8_t>(std::clamp(v, 0, 255));
}

static inline RGBColor lerpRGB(RGBColor a, RGBColor b, float t) {
    float s = std::clamp(t, 0.0f, 1.0f);
    return {
        clampU8(static_cast<int>(a.r + (b.r - a.r) * s + 0.5f)),
        clampU8(static_cast<int>(a.g + (b.g - a.g) * s + 0.5f)),
        clampU8(static_cast<int>(a.b + (b.b - a.b) * s + 0.5f))
    };
}

static inline uint32_t wpHash(uint32_t x, uint32_t y) {
    uint32_t h = x * 374761393u + y * 668265263u;
    h = (h ^ (h >> 13u)) * 1274126177u;
    return h ^ (h >> 16u);
}

static RGBColor evalProceduralWallpaper(int presetIdx, int x, int y, int w, int h) {
    float u = (w > 1) ? static_cast<float>(x) / static_cast<float>(w - 1) : 0.0f;
    float v = (h > 1) ? static_cast<float>(y) / static_cast<float>(h - 1) : 0.0f;

    switch (presetIdx) {
        case 1: { // Retro Stripes: diagonal pastel rainbow bands on warm vintage cream
            static const RGBColor bands[6] = {
                {59, 130, 196}, {47, 164, 169}, {114, 196, 140},
                {240, 214, 122}, {232, 140, 90}, {166, 99, 184}
            };
            RGBColor cream{244, 239, 228};
            float diag = u * 0.72f + v * 0.92f;
            float stripePos = (diag - 0.34f) * 8.2f;
            int idx = static_cast<int>(std::floor(stripePos));
            float frac = stripePos - std::floor(stripePos);
            RGBColor c = cream;
            if (idx >= 0 && idx < 6) {
                float edge = std::min(frac, 1.0f - frac);
                float alpha = std::clamp(edge * 18.0f, 0.0f, 1.0f);
                c = lerpRGB(cream, bands[idx], alpha);
            } else {
                // Soft warm vignette across the cream field
                float vig = (u - 0.5f) * (u - 0.5f) + (v - 0.5f) * (v - 0.5f);
                c = lerpRGB(cream, {218, 210, 194}, vig * 1.15f);
            }
            if ((y & 1) == 1) {
                c.r = clampU8(c.r - 4);
                c.g = clampU8(c.g - 4);
                c.b = clampU8(c.b - 4);
            }
            return c;
        }
        case 2: { // Platinum Grid: architectural drafting grid with glowing nodes
            RGBColor topC{68, 94, 128};
            RGBColor midC{44, 64, 92};
            RGBColor botC{26, 38, 58};
            RGBColor base = (v < 0.60f) ? lerpRGB(topC, midC, v / 0.60f)
                                        : lerpRGB(midC, botC, (v - 0.60f) / 0.40f);
            float hGlow = std::exp(-((v - 0.60f) * (v - 0.60f)) * 42.0f);
            base = lerpRGB(base, {118, 168, 212}, hGlow * 0.35f);
            bool majX = (x % 128 == 0);
            bool majY = (y % 128 == 0);
            bool minX = (x % 32 == 0);
            bool minY = (y % 32 == 0);
            if (majX && majY) return {198, 232, 255};
            if (majX || majY) return lerpRGB(base, {158, 196, 230}, 0.55f);
            if (minX || minY) return lerpRGB(base, {126, 158, 192}, 0.22f);
            return base;
        }
        case 3: { // Sierra Sunset: warm horizon sky, striped sun, layered mountain ridges
            RGBColor sky;
            if (v < 0.32f) sky = lerpRGB({34, 24, 78}, {118, 48, 118}, v / 0.32f);
            else if (v < 0.58f) sky = lerpRGB({118, 48, 118}, {228, 96, 86}, (v - 0.32f) / 0.26f);
            else sky = lerpRGB({228, 96, 86}, {252, 194, 108}, (v - 0.58f) / 0.42f);

            // Setting sun disk with crisp retro horizontal slices
            float aspect = static_cast<float>(w) / static_cast<float>(std::max(1, h));
            float sx = (u - 0.50f) * aspect;
            float sy = v - 0.50f;
            float sr = std::sqrt(sx * sx + sy * sy);
            const float sunR = 0.19f;
            if (sr < sunR) {
                float sunT = std::clamp((v - (0.50f - sunR)) / (sunR * 2.0f), 0.0f, 1.0f);
                bool sliceGap = (v > 0.49f) && ((static_cast<int>((v - 0.49f) * 95.0f) % 3) == 1);
                if (!sliceGap) {
                    sky = lerpRGB({255, 244, 156}, {244, 104, 88}, sunT);
                }
            } else if (sr < sunR + 0.16f) {
                float halo = 1.0f - (sr - sunR) / 0.16f;
                sky = lerpRGB(sky, {255, 198, 128}, halo * halo * 0.28f);
            }

            // Three deterministic mountain ridge silhouettes
            float r1 = 0.62f - 0.12f * std::fabs(std::sin(u * 4.4f + 0.5f))
                             - 0.05f * std::fabs(std::sin(u * 11.2f + 1.8f));
            float r2 = 0.72f - 0.11f * std::fabs(std::sin(u * 3.5f + 2.1f))
                             - 0.04f * std::fabs(std::sin(u * 9.3f + 0.2f));
            float r3 = 0.83f - 0.09f * std::fabs(std::sin(u * 5.2f + 1.1f))
                             - 0.03f * std::fabs(std::sin(u * 14.0f + 2.7f));
            if (v >= 0.86f) {
                float wt = (v - 0.86f) / 0.14f;
                RGBColor lake = lerpRGB({46, 30, 74}, {18, 14, 38}, wt);
                float rip = std::sin(v * 210.0f) * 0.5f + 0.5f;
                if (std::fabs(u - 0.50f) < 0.14f * (1.0f - wt * 0.45f) && rip > 0.65f) {
                    lake = lerpRGB(lake, {248, 174, 106}, 0.50f * (1.0f - wt * 0.5f));
                }
                return lake;
            }
            if (v >= r3) return lerpRGB({32, 20, 52}, {16, 12, 30}, (v - r3) * 5.0f);
            if (v >= r2) return lerpRGB({72, 42, 92}, {40, 24, 62}, (v - r2) * 5.0f);
            if (v >= r1) return lerpRGB({122, 62, 114}, {76, 40, 88}, (v - r1) * 5.0f);
            return sky;
        }
        case 4: { // Tahoe Ripples: alpine sky, distant ridge, sunlit concentric water ripples
            const float hor = 0.44f;
            float ridge = hor - 0.055f * std::fabs(std::sin(u * 4.8f + 0.4f))
                              - 0.025f * std::fabs(std::sin(u * 12.1f + 1.3f));
            if (v < hor) {
                if (v >= ridge) return lerpRGB({122, 152, 178}, {86, 116, 146}, (v - ridge) * 14.0f);
                return lerpRGB({76, 154, 214}, {212, 236, 248}, v / hor);
            }
            float wt = (v - hor) / (1.0f - hor);
            RGBColor water = lerpRGB({72, 166, 198}, {16, 56, 106}, wt);
            float dx = (u - 0.50f) * 2.2f;
            float dy = (v - 0.72f) * 6.5f;
            float dist = std::sqrt(dx * dx + dy * dy);
            float ring = std::sin(dist * 16.0f) * 0.5f + 0.5f;
            float ringEnv = std::exp(-dist * 1.15f);
            water = lerpRGB(water, {178, 234, 246}, ring * ringEnv * 0.28f);
            float sunBand = std::exp(-dx * dx * 14.0f) * (0.45f + 0.55f * (std::sin(v * 180.0f + u * 22.0f) * 0.5f + 0.5f));
            water = lerpRGB(water, {244, 248, 224}, sunBand * (1.0f - wt * 0.55f) * 0.36f);
            return water;
        }
        case 5: { // Deep Space: midnight nebula, starfield, ringed gas giant
            RGBColor c = lerpRGB({8, 12, 32}, {20, 22, 56}, v);
            float neb1 = std::sin(u * 4.5f + v * 2.8f) * std::cos(v * 3.8f - u * 1.9f);
            float neb2 = std::sin(u * 3.1f - v * 5.2f + 1.2f);
            if (neb1 > 0.1f) c = lerpRGB(c, {118, 42, 134}, (neb1 - 0.1f) * 0.42f);
            if (neb2 > 0.2f) c = lerpRGB(c, {24, 118, 148}, (neb2 - 0.2f) * 0.38f);

            // Ringed planet at (0.27, 0.35)
            float aspect = static_cast<float>(w) / static_cast<float>(std::max(1, h));
            float px = (u - 0.27f) * aspect;
            float py = v - 0.35f;
            float pd = std::sqrt(px * px + py * py);
            const float pr = 0.135f;
            // Rotated ellipse for ring plane
            float rx = px * 0.92f + py * 0.39f;
            float ry = (-px * 0.39f + py * 0.92f) * 3.2f;
            float rd = std::sqrt(rx * rx + ry * ry);
            bool inRing = (rd > pr * 1.26f && rd < pr * 2.08f);
            bool ringFront = inRing && (ry > 0.0f);

            if (inRing && !ringFront) {
                float band = 0.65f + 0.35f * std::sin(rd * 95.0f);
                c = lerpRGB(c, {206, 186, 152}, 0.55f * band);
            }
            if (pd < pr) {
                float nx = px / pr;
                float ny = py / pr;
                float nz = std::sqrt(std::max(0.0f, 1.0f - nx * nx - ny * ny));
                float light = std::clamp(nx * 0.55f - ny * 0.45f + nz * 0.72f, 0.12f, 1.0f);
                float stripe = 0.5f + 0.5f * std::sin((ny + nx * 0.15f) * 18.0f);
                RGBColor pCol = lerpRGB({188, 134, 96}, {236, 206, 166}, stripe);
                c = {clampU8(static_cast<int>(pCol.r * light)),
                     clampU8(static_cast<int>(pCol.g * light)),
                     clampU8(static_cast<int>(pCol.b * light))};
            }
            if (ringFront) {
                float band = 0.70f + 0.30f * std::sin(rd * 95.0f);
                c = lerpRGB(c, {226, 206, 174}, 0.68f * band);
            }
            if (pd >= pr && !inRing) {
                uint32_t hv = wpHash(static_cast<uint32_t>(x), static_cast<uint32_t>(y));
                if ((hv & 0x3FFu) == 0u) {
                    int tone = static_cast<int>((hv >> 10u) & 3u);
                    if (tone == 0) return {255, 255, 255};
                    if (tone == 1) return {198, 228, 255};
                    if (tone == 2) return {255, 236, 184};
                    return {232, 206, 255};
                }
                if (((wpHash(static_cast<uint32_t>(x + 1), static_cast<uint32_t>(y)) & 0xFFFu) == 0u) ||
                    ((wpHash(static_cast<uint32_t>(x - 1), static_cast<uint32_t>(y)) & 0xFFFu) == 0u) ||
                    ((wpHash(static_cast<uint32_t>(x), static_cast<uint32_t>(y + 1)) & 0xFFFu) == 0u) ||
                    ((wpHash(static_cast<uint32_t>(x), static_cast<uint32_t>(y - 1)) & 0xFFFu) == 0u)) {
                    return lerpRGB(c, {236, 244, 255}, 0.70f);
                }
            }
            return c;
        }
        case 6: { // Happy Mosaic: playful mid-century geometric pastel tiles
            static const RGBColor pal[7] = {
                {108, 199, 168}, {107, 181, 232}, {246, 216, 107},
                {242, 149, 114}, {180, 154, 226}, {60, 80, 107}, {251, 246, 234}
            };
            const int tile = 64;
            int tx = x / tile;
            int ty = y / tile;
            int lx = x % tile;
            int ly = y % tile;
            if (lx == 0 || ly == 0) return {228, 222, 210};
            uint32_t h0 = wpHash(static_cast<uint32_t>(tx), static_cast<uint32_t>(ty));
            RGBColor bg = pal[h0 % 7u];
            RGBColor fg = pal[(h0 / 7u + 1u + (h0 % 5u)) % 7u];
            int shape = static_cast<int>((h0 >> 8u) & 3u);
            if (shape == 0) { // Quarter circle from corner
                int dx = (h0 & 16u) ? lx : (tile - lx);
                int dy = (h0 & 32u) ? ly : (tile - ly);
                if (dx * dx + dy * dy < (tile - 4) * (tile - 4)) return fg;
            } else if (shape == 1) { // Diagonal split
                if (((h0 & 16u) ? (lx + ly) : (lx + (tile - ly))) < tile) return fg;
            } else if (shape == 2) { // Concentric circle / dot
                int cx = lx - tile / 2;
                int cy = ly - tile / 2;
                int d2 = cx * cx + cy * cy;
                if (d2 < 12 * 12) return pal[(h0 >> 4u) % 7u];
                if (d2 < 23 * 23) return fg;
            } else { // Rounded half stripe
                if (ly > tile / 2) return fg;
                int cx = lx - tile / 2;
                int cy = ly - tile / 4;
                if (cx * cx + cy * cy < 10 * 10) return fg;
            }
            return bg;
        }
        case 7: { // Bondi Wave: luminous translucent cyan-blue layered waves
            RGBColor bg = lerpRGB({6, 46, 88}, {22, 146, 182}, v * 0.82f + u * 0.18f);
            float glow = std::exp(-((u - 0.68f) * (u - 0.68f) * 3.5f + (v - 0.28f) * (v - 0.28f) * 5.0f));
            bg = lerpRGB(bg, {120, 232, 244}, glow * 0.35f);
            struct WaveDef { float base; float amp; float freq; float phase; RGBColor fill; RGBColor crest; float alpha; };
            static const WaveDef kWaves[4] = {
                {0.44f, 0.085f, 3.8f, 0.3f,  {16, 134, 176}, {168, 242, 250}, 0.52f},
                {0.58f, 0.095f, 3.2f, 1.8f,  {14, 108, 156}, {140, 228, 246}, 0.58f},
                {0.72f, 0.080f, 4.4f, 3.1f,  {10, 82,  134}, {116, 214, 240}, 0.66f},
                {0.84f, 0.060f, 5.1f, 0.9f,  {6,  52,  98},  {102, 200, 234}, 0.78f},
            };
            for (const auto& wv : kWaves) {
                float wy = wv.base + wv.amp * std::sin(u * wv.freq + wv.phase)
                                   + 0.024f * std::cos(u * (wv.freq * 1.9f) - wv.phase);
                if (v >= wy) {
                    float depthT = std::clamp((v - wy) / 0.24f, 0.0f, 1.0f);
                    RGBColor wCol = lerpRGB(wv.crest, wv.fill, std::clamp(depthT * 1.6f, 0.0f, 1.0f));
                    bg = lerpRGB(bg, wCol, wv.alpha);
                }
                float crestDist = std::fabs(v - wy);
                if (crestDist < 0.022f) {
                    float highlight = 1.0f - crestDist / 0.022f;
                    bg = lerpRGB(bg, {236, 252, 255}, highlight * highlight * 0.62f);
                }
            }
            return bg;
        }
        case 8: { // Vintage Linen: warm oatmeal woven textile with warp/weft grain
            RGBColor base{224, 212, 188};
            int wx = x & 3;
            int wy = y & 3;
            bool over = (((x >> 2) + (y >> 2)) & 1) == 0;
            int warp = static_cast<int>(wpHash(static_cast<uint32_t>(x >> 1), static_cast<uint32_t>(y >> 3)) & 15u) - 7;
            int weft = static_cast<int>(wpHash(static_cast<uint32_t>(x >> 3), static_cast<uint32_t>(y >> 1)) & 15u) - 7;
            int delta = 0;
            if (over) {
                delta = (wx == 0 ? -9 : (wx == 2 ? 7 : 2)) + warp / 2;
                if (wy == 0) delta -= 5;
            } else {
                delta = (wy == 0 ? -9 : (wy == 2 ? 7 : 2)) + weft / 2;
                if (wx == 0) delta -= 5;
            }
            float vig = (u - 0.5f) * (u - 0.5f) + (v - 0.5f) * (v - 0.5f);
            RGBColor c = lerpRGB(base, {190, 174, 148}, std::clamp(vig * 0.85f, 0.0f, 0.45f));
            return {clampU8(static_cast<int>(c.r) + delta),
                    clampU8(static_cast<int>(c.g) + delta),
                    clampU8(static_cast<int>(c.b) + delta - 1)};
        }
        default:
            return {192, 200, 212};
    }
}

static void renderScaledImageIntoBuffer(const uint8_t* src, int srcW, int srcH,
                                        std::vector<uint8_t>& dst, int dstW, int dstH,
                                        const std::string& mode, RGBColor backdrop) {
    dst.resize(static_cast<size_t>(dstW) * dstH * 3);
    if (!src || srcW <= 0 || srcH <= 0 || dstW <= 0 || dstH <= 0) {
        for (int i = 0; i < dstW * dstH; ++i) {
            dst[static_cast<size_t>(i) * 3 + 0] = backdrop.r;
            dst[static_cast<size_t>(i) * 3 + 1] = backdrop.g;
            dst[static_cast<size_t>(i) * 3 + 2] = backdrop.b;
        }
        return;
    }

    auto sampleSrc = [&](int sx, int sy) -> RGBColor {
        int cx = std::clamp(sx, 0, srcW - 1);
        int cy = std::clamp(sy, 0, srcH - 1);
        size_t o = (static_cast<size_t>(cy) * srcW + cx) * 3;
        return {src[o + 0], src[o + 1], src[o + 2]};
    };

    if (mode == "tile") {
        for (int y = 0; y < dstH; ++y) {
            int sy = y % srcH;
            for (int x = 0; x < dstW; ++x) {
                RGBColor c = sampleSrc(x % srcW, sy);
                size_t o = (static_cast<size_t>(y) * dstW + x) * 3;
                dst[o + 0] = c.r; dst[o + 1] = c.g; dst[o + 2] = c.b;
            }
        }
        return;
    }

    if (mode == "center") {
        int offX = (dstW - srcW) / 2;
        int offY = (dstH - srcH) / 2;
        for (int y = 0; y < dstH; ++y) {
            int sy = y - offY;
            for (int x = 0; x < dstW; ++x) {
                int sx = x - offX;
                RGBColor c = (sx >= 0 && sx < srcW && sy >= 0 && sy < srcH) ? sampleSrc(sx, sy) : backdrop;
                size_t o = (static_cast<size_t>(y) * dstW + x) * 3;
                dst[o + 0] = c.r; dst[o + 1] = c.g; dst[o + 2] = c.b;
            }
        }
        return;
    }

    double srcAspect = static_cast<double>(srcW) / static_cast<double>(srcH);
    double dstAspect = static_cast<double>(dstW) / static_cast<double>(dstH);

    if (mode == "fit") {
        int drawW = dstW;
        int drawH = dstH;
        if (srcAspect > dstAspect) {
            drawH = std::max(1, static_cast<int>(dstW / srcAspect + 0.5));
        } else {
            drawW = std::max(1, static_cast<int>(dstH * srcAspect + 0.5));
        }
        int offX = (dstW - drawW) / 2;
        int offY = (dstH - drawH) / 2;
        for (int y = 0; y < dstH; ++y) {
            int ly = y - offY;
            int sy = (ly >= 0 && ly < drawH) ? (ly * srcH) / drawH : -1;
            for (int x = 0; x < dstW; ++x) {
                int lx = x - offX;
                RGBColor c = (sy >= 0 && lx >= 0 && lx < drawW)
                    ? sampleSrc((lx * srcW) / drawW, sy)
                    : backdrop;
                size_t o = (static_cast<size_t>(y) * dstW + x) * 3;
                dst[o + 0] = c.r; dst[o + 1] = c.g; dst[o + 2] = c.b;
            }
        }
        return;
    }

    // Default: "fill" (cover + center-crop)
    double scale = std::max(static_cast<double>(dstW) / srcW, static_cast<double>(dstH) / srcH);
    double cropW = dstW / scale;
    double cropH = dstH / scale;
    double srcX0 = (srcW - cropW) * 0.5;
    double srcY0 = (srcH - cropH) * 0.5;
    for (int y = 0; y < dstH; ++y) {
        int sy = static_cast<int>(srcY0 + (y + 0.5) * cropH / dstH);
        for (int x = 0; x < dstW; ++x) {
            int sx = static_cast<int>(srcX0 + (x + 0.5) * cropW / dstW);
            RGBColor c = sampleSrc(sx, sy);
            size_t o = (static_cast<size_t>(y) * dstW + x) * 3;
            dst[o + 0] = c.r; dst[o + 1] = c.g; dst[o + 2] = c.b;
        }
    }
}

static void renderRGBBufferRunBatched(QuickDraw& qd, const uint8_t* rgb, int bufW, int bufH,
                                      int dstX, int dstY, int startRow) {
    static const uint8_t kBayer4[4][4] = {
        { 0,  8,  2, 10},
        {12,  4, 14,  6},
        { 3, 11,  1,  9},
        {15,  7, 13,  5}
    };
    if (!qd.colorMode()) {
        for (int y = startRow; y < bufH; ++y) {
            const uint8_t* row = rgb + static_cast<size_t>(y) * bufW * 3;
            int x = 0;
            while (x < bufW) {
                int lum = (row[x * 3 + 0] * 3 + row[x * 3 + 1] * 6 + row[x * 3 + 2]) / 10;
                bool black = (lum < static_cast<int>(kBayer4[y & 3][x & 3]) * 16 + 8);
                int runEnd = x + 1;
                while (runEnd < bufW) {
                    int l2 = (row[runEnd * 3 + 0] * 3 + row[runEnd * 3 + 1] * 6 + row[runEnd * 3 + 2]) / 10;
                    bool b2 = (l2 < static_cast<int>(kBayer4[y & 3][runEnd & 3]) * 16 + 8);
                    if (b2 != black) break;
                    ++runEnd;
                }
                qd.fillRect({static_cast<int16_t>(dstY + y), static_cast<int16_t>(dstX + x),
                             static_cast<int16_t>(dstY + y + 1), static_cast<int16_t>(dstX + runEnd)},
                            black ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
                x = runEnd;
            }
        }
        return;
    }

    for (int y = startRow; y < bufH; ++y) {
        const uint8_t* row = rgb + static_cast<size_t>(y) * bufW * 3;
        int x = 0;
        while (x < bufW) {
            RGBColor c{row[x * 3 + 0], row[x * 3 + 1], row[x * 3 + 2]};
            int runEnd = x + 1;
            while (runEnd < bufW) {
                int dr = std::abs(static_cast<int>(row[runEnd * 3 + 0]) - static_cast<int>(c.r));
                int dg = std::abs(static_cast<int>(row[runEnd * 3 + 1]) - static_cast<int>(c.g));
                int db = std::abs(static_cast<int>(row[runEnd * 3 + 2]) - static_cast<int>(c.b));
                if (dr > 2 || dg > 2 || db > 2) break;
                ++runEnd;
            }
            qd.fillRectRGB({static_cast<int16_t>(dstY + y), static_cast<int16_t>(dstX + x),
                            static_cast<int16_t>(dstY + y + 1), static_cast<int16_t>(dstX + runEnd)}, c);
            x = runEnd;
        }
    }
}

} // namespace

const char* MacDesktop::wallpaperPresetIdAt(int idx) {
    return kWallpaperPresets[std::clamp(idx, 0, 8)].id;
}

const char* MacDesktop::wallpaperPresetNameAt(int idx) {
    return kWallpaperPresets[std::clamp(idx, 0, 8)].name;
}

bool MacDesktop::loadCustomWallpaperImage(const std::string& path) {
    std::ifstream ifs(path, std::ios::binary | std::ios::ate);
    if (!ifs.is_open()) return false;
    std::streamsize sz = ifs.tellg();
    if (sz <= 0 || sz > 64 * 1024 * 1024) return false;
    ifs.seekg(0, std::ios::beg);
    std::vector<uint8_t> raw(static_cast<size_t>(sz));
    if (!ifs.read(reinterpret_cast<char*>(raw.data()), sz)) return false;

    int w = 0, h = 0, comp = 0;
    stbi_uc* pixels = stbi_load_from_memory(raw.data(), static_cast<int>(raw.size()), &w, &h, &comp, 3);
    if (!pixels || w <= 0 || h <= 0) {
        if (pixels) stbi_image_free(pixels);
        return false;
    }
    customWallpaperRGB_.assign(pixels, pixels + static_cast<size_t>(w) * h * 3);
    customWallpaperW_ = w;
    customWallpaperH_ = h;
    customWallpaperPath_ = path;
    stbi_image_free(pixels);
    return true;
}

void MacDesktop::rebuildWallpaperCacheIfNeeded() {
    int sw = qd_.screenWidth();
    int sh = qd_.screenHeight();
    if (!isUsingWallpaper() || sw <= 0 || sh <= 0) {
        wallpaperCache_.clear();
        wallpaperCacheKey_.clear();
        wallpaperCacheW_ = 0;
        wallpaperCacheH_ = 0;
        return;
    }
    int presetIdx = findWallpaperPresetIndex(wallpaper_);
    bool isCustom = (presetIdx < 0);
    if (isCustom && customWallpaperPath_ != wallpaper_) {
        if (!loadCustomWallpaperImage(wallpaper_)) {
            customWallpaperRGB_.clear();
            customWallpaperW_ = 0;
            customWallpaperH_ = 0;
            customWallpaperPath_.clear();
            wallpaperCache_.clear();
            wallpaperCacheKey_.clear();
            return;
        }
    }
    std::string key = wallpaper_ + "|" + wallpaperMode_ + "|" + std::to_string(sw) + "x" + std::to_string(sh) +
                      (isCustom ? ("|" + std::to_string(customWallpaperW_) + "x" + std::to_string(customWallpaperH_)) : "|proc");
    if (key == wallpaperCacheKey_ && wallpaperCacheW_ == sw && wallpaperCacheH_ == sh &&
        wallpaperCache_.size() == static_cast<size_t>(sw) * sh * 3) {
        return;
    }
    if (isCustom) {
        renderScaledImageIntoBuffer(customWallpaperRGB_.data(), customWallpaperW_, customWallpaperH_,
                                    wallpaperCache_, sw, sh, wallpaperMode_, {24, 30, 44});
    } else {
        // Compute procedural wallpaper directly at target dimensions for razor-sharp output
        if (wallpaperMode_ == "tile") {
            const int tw = 256, th = 256;
            std::vector<uint8_t> tile(static_cast<size_t>(tw) * th * 3);
            for (int y = 0; y < th; ++y) {
                for (int x = 0; x < tw; ++x) {
                    RGBColor c = evalProceduralWallpaper(presetIdx, x, y, tw, th);
                    size_t o = (static_cast<size_t>(y) * tw + x) * 3;
                    tile[o + 0] = c.r; tile[o + 1] = c.g; tile[o + 2] = c.b;
                }
            }
            renderScaledImageIntoBuffer(tile.data(), tw, th, wallpaperCache_, sw, sh, "tile", {24, 30, 44});
        } else if (wallpaperMode_ == "fit" || wallpaperMode_ == "center") {
            int pw = (wallpaperMode_ == "center") ? std::min(sw, 640) : 640;
            int ph = (wallpaperMode_ == "center") ? std::min(sh, 400) : 400;
            std::vector<uint8_t> src(static_cast<size_t>(pw) * ph * 3);
            for (int y = 0; y < ph; ++y) {
                for (int x = 0; x < pw; ++x) {
                    RGBColor c = evalProceduralWallpaper(presetIdx, x, y, pw, ph);
                    size_t o = (static_cast<size_t>(y) * pw + x) * 3;
                    src[o + 0] = c.r; src[o + 1] = c.g; src[o + 2] = c.b;
                }
            }
            renderScaledImageIntoBuffer(src.data(), pw, ph, wallpaperCache_, sw, sh, wallpaperMode_, {24, 30, 44});
        } else {
            wallpaperCache_.resize(static_cast<size_t>(sw) * sh * 3);
            for (int y = 0; y < sh; ++y) {
                for (int x = 0; x < sw; ++x) {
                    RGBColor c = evalProceduralWallpaper(presetIdx, x, y, sw, sh);
                    size_t o = (static_cast<size_t>(y) * sw + x) * 3;
                    wallpaperCache_[o + 0] = c.r;
                    wallpaperCache_[o + 1] = c.g;
                    wallpaperCache_[o + 2] = c.b;
                }
            }
        }
    }
    wallpaperCacheKey_ = key;
    wallpaperCacheW_ = sw;
    wallpaperCacheH_ = sh;
}

void MacDesktop::renderWallpaperBackground(int16_t topY) {
    renderRGBBufferRunBatched(qd_, wallpaperCache_.data(), wallpaperCacheW_, wallpaperCacheH_, 0, 0, topY);
}

void MacDesktop::renderWallpaperPreview(const MacRect& rect, int presetIdx, const std::string& mode) {
    int pw = rect.width();
    int ph = rect.height();
    if (pw <= 0 || ph <= 0) return;
    if (presetIdx == 0) {
        if (useDesktopPatternPreset_) {
            desk_internal::fillDeskPatternPreset(qd_, rect, kDeskPatternPresets[std::clamp(desktopPatternPresetIdx_, 0, 11)]);
        } else {
            const Pattern& pat = useCustomDesktopPattern_ ? customDesktopPattern_ : QuickDraw::pattern(deskPatternIdx_);
            if (qd_.colorMode()) {
                RGBColor fg{}, bg{};
                if (useCustomDesktopPattern_) {
                    fg = customPatternPaletteColor(customPatternFgIdx_);
                    bg = customPatternPaletteColor(customPatternBgIdx_);
                } else {
                    desktopPatternColors(deskPatternIdx_, fg, bg);
                }
                qd_.fillPatternColor(rect, pat, fg, bg);
            } else {
                qd_.fillRect(rect, pat);
            }
        }
        return;
    }
    std::vector<uint8_t> prevBuf;
    if (presetIdx >= 9) {
        size_t di = static_cast<size_t>(presetIdx - 9);
        if (di < discoveredWallpaperPaths_.size()) {
            const std::string& p = discoveredWallpaperPaths_[di];
            if (customWallpaperPath_ != p) {
                const_cast<MacDesktop*>(this)->loadCustomWallpaperImage(p);
            }
            if (customWallpaperPath_ == p && !customWallpaperRGB_.empty()) {
                renderScaledImageIntoBuffer(customWallpaperRGB_.data(), customWallpaperW_, customWallpaperH_,
                                            prevBuf, pw, ph, mode, {24, 30, 44});
            }
        }
    } else if (presetIdx < 0 && !customWallpaperRGB_.empty()) {
        renderScaledImageIntoBuffer(customWallpaperRGB_.data(), customWallpaperW_, customWallpaperH_,
                                    prevBuf, pw, ph, mode, {24, 30, 44});
    } else if (mode == "tile") {
        const int tw = 80, th = 60;
        std::vector<uint8_t> tile(static_cast<size_t>(tw) * th * 3);
        for (int y = 0; y < th; ++y) {
            for (int x = 0; x < tw; ++x) {
                RGBColor c = evalProceduralWallpaper(presetIdx, x, y, tw, th);
                size_t o = (static_cast<size_t>(y) * tw + x) * 3;
                tile[o + 0] = c.r; tile[o + 1] = c.g; tile[o + 2] = c.b;
            }
        }
        renderScaledImageIntoBuffer(tile.data(), tw, th, prevBuf, pw, ph, "tile", {24, 30, 44});
    } else if (mode == "fit" || mode == "center") {
        int sw = (mode == "center") ? std::min(pw, 160) : 160;
        int sh = (mode == "center") ? std::min(ph, 100) : 100;
        std::vector<uint8_t> src(static_cast<size_t>(sw) * sh * 3);
        for (int y = 0; y < sh; ++y) {
            for (int x = 0; x < sw; ++x) {
                RGBColor c = evalProceduralWallpaper(presetIdx, x, y, sw, sh);
                size_t o = (static_cast<size_t>(y) * sw + x) * 3;
                src[o + 0] = c.r; src[o + 1] = c.g; src[o + 2] = c.b;
            }
        }
        renderScaledImageIntoBuffer(src.data(), sw, sh, prevBuf, pw, ph, mode, {24, 30, 44});
    } else {
        prevBuf.resize(static_cast<size_t>(pw) * ph * 3);
        for (int y = 0; y < ph; ++y) {
            for (int x = 0; x < pw; ++x) {
                RGBColor c = evalProceduralWallpaper(presetIdx, x, y, pw, ph);
                size_t o = (static_cast<size_t>(y) * pw + x) * 3;
                prevBuf[o + 0] = c.r; prevBuf[o + 1] = c.g; prevBuf[o + 2] = c.b;
            }
        }
    }
    renderRGBBufferRunBatched(qd_, prevBuf.data(), pw, ph, rect.left, rect.top, 0);
}

bool MacDesktop::setWallpaper(const std::string& idOrPath) {
    int pIdx = findWallpaperPresetIndex(idOrPath);
    if (pIdx == 0) {
        clearWallpaper();
        return true;
    }
    if (pIdx > 0) {
        wallpaper_ = kWallpaperPresets[pIdx].id;
        wallpaperBrowserIdx_ = pIdx;
        wallpaperCacheKey_.clear();
        dirty_ = true;
        render();
        return true;
    }
    if (!loadCustomWallpaperImage(idOrPath)) {
        return false;
    }
    wallpaper_ = idOrPath;
    wallpaperBrowserIdx_ = -1;
    wallpaperCacheKey_.clear();
    dirty_ = true;
    render();
    return true;
}

void MacDesktop::setWallpaperMode(const std::string& mode) {
    wallpaperMode_ = normalizeWallpaperModeStr(mode);
    wallpaperCacheKey_.clear();
    dirty_ = true;
    render();
}

void MacDesktop::clearWallpaper() {
    wallpaper_.clear();
    wallpaperBrowserIdx_ = 0;
    wallpaperCache_.clear();
    wallpaperCacheKey_.clear();
    wallpaperCacheW_ = 0;
    wallpaperCacheH_ = 0;
    dirty_ = true;
    render();
}

void MacDesktop::setDesktopPatternsTab(int tab) {
    patternsTab_ = (tab == 1) ? 1 : 0;
    dirty_ = true;
}

void MacDesktop::setWallpapersDir(const std::string& dir) {
    wallpapersDir_ = dir;
    wallpapersScanned_ = false;
    refreshDiscoveredWallpapers();
}

void MacDesktop::refreshDiscoveredWallpapers() {
    namespace fs = std::filesystem;
    discoveredWallpaperPaths_.clear();
    discoveredWallpaperNames_.clear();
    wallpapersScanned_ = true;

    std::vector<std::string> candidates;
    if (!wallpapersDir_.empty()) candidates.push_back(wallpapersDir_);
    candidates.push_back("wallpapers");
    candidates.push_back("../wallpapers");
    candidates.push_back("../../wallpapers");

    auto isImageExt = [](const std::string& extRaw) -> bool {
        std::string e;
        e.reserve(extRaw.size());
        for (char c : extRaw) e.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        return e == ".jpg" || e == ".jpeg" || e == ".png" || e == ".bmp";
    };

    for (const auto& dir : candidates) {
        std::error_code ec;
        if (!fs::exists(dir, ec) || !fs::is_directory(dir, ec)) continue;
        std::vector<std::pair<std::string, std::string>> found;
        for (const auto& entry : fs::directory_iterator(dir, ec)) {
            if (ec) break;
            if (!entry.is_regular_file(ec)) continue;
            std::string ext = entry.path().extension().string();
            if (!isImageExt(ext)) continue;
            found.emplace_back(entry.path().stem().string(), entry.path().string());
        }
        if (!found.empty()) {
            std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) {
                return toLowerCopy(a.first) < toLowerCopy(b.first);
            });
            for (auto& kv : found) {
                discoveredWallpaperNames_.push_back(std::move(kv.first));
                discoveredWallpaperPaths_.push_back(std::move(kv.second));
            }
            break;
        }
    }
    int total = 9 + static_cast<int>(discoveredWallpaperPaths_.size());
    wallpaperListScroll_ = std::clamp(wallpaperListScroll_, 0, std::max(0, total - 9));
}

void MacDesktop::openDesktopPatterns() {
    patternBrowserIdx_ = std::clamp(desktopPatternPresetIdx_, 0, 11);
    if (!wallpapersScanned_) refreshDiscoveredWallpapers();
    int pIdx = findWallpaperPresetIndex(wallpaper_);
    if (pIdx >= 0) {
        wallpaperBrowserIdx_ = pIdx;
    } else {
        int foundIdx = -1;
        for (size_t i = 0; i < discoveredWallpaperPaths_.size(); ++i) {
            if (discoveredWallpaperPaths_[i] == wallpaper_) {
                foundIdx = 9 + static_cast<int>(i);
                break;
            }
        }
        wallpaperBrowserIdx_ = foundIdx;
    }
    if (wallpaperBrowserIdx_ >= 0) {
        if (wallpaperBrowserIdx_ < wallpaperListScroll_) wallpaperListScroll_ = wallpaperBrowserIdx_;
        if (wallpaperBrowserIdx_ >= wallpaperListScroll_ + 9) wallpaperListScroll_ = wallpaperBrowserIdx_ - 8;
    }
    openOrFocusWindow(DeskWinKind::DesktopPatterns, "Desktop Patterns & Pictures", defaultRectForKind(DeskWinKind::DesktopPatterns));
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
    wallpaper_.clear();
    wallpaperCacheKey_.clear();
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
    if (patternsTab_ == 1) {
        renderWallpaperPreview(iconR, wallpaperBrowserIdx_, wallpaperMode_);
    } else {
        desk_internal::fillDeskPatternPreset(qd_, iconR, cur);
    }
    qd_.frameRect(iconR);
    qd_.state().txFont = FONT_CHICAGO;
    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(52, 22, "Desktop Patterns & Pictures");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(52, 35, patternsTab_ == 1 ? "Procedural & Custom Wallpapers"
                                                : "12 Classic Color 8x8 Tileable Patterns");

    // Top-right segmented tab bar: Patterns | Wallpapers
    MacRect tab0 = {10, static_cast<int16_t>(width - 178), 32, static_cast<int16_t>(width - 98)};
    MacRect tab1 = {10, static_cast<int16_t>(width - 96),  32, static_cast<int16_t>(width - 14)};
    qd_.drawButton(tab0, "Patterns", patternsTab_ == 0);
    qd_.drawButton(tab1, "Wallpapers", patternsTab_ == 1);

    // Outer white card
    MacRect card = {44, 12, static_cast<int16_t>(height - 42), static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(card, {250, 251, 255});
    else qd_.fillRect(card, QuickDraw::PAT_WHITE);
    qd_.frameRect(card);

    if (patternsTab_ == 0) {
        // Large live tiled preview swatch
        MacRect prev = {54, 22, 206, static_cast<int16_t>(width - 22)};
        desk_internal::fillDeskPatternPreset(qd_, prev, cur);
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
            desk_internal::fillDeskPatternPreset(qd_, sw, kDeskPatternPresets[i]);
            qd_.frameRect(sw);
            if (i == patternBrowserIdx_) {
                qd_.frameRect({246, static_cast<int16_t>(sx0 - 2), 272, static_cast<int16_t>(sx0 + 30)});
            }
            if (!isUsingWallpaper() && useDesktopPatternPreset_ && i == desktopPatternPresetIdx_) {
                MacRect dot = {265, static_cast<int16_t>(sx0 + 11), 269, static_cast<int16_t>(sx0 + 17)};
                if (qd_.colorMode()) qd_.fillRectRGB(dot, {255, 255, 255});
                else qd_.fillRect(dot, QuickDraw::PAT_WHITE);
                qd_.frameRect(dot);
            }
        }

        // Bottom status + Close + Set Desktop Pattern default button
        qd_.state().txFont = FONT_GENEVA;
        std::string activeLbl = isUsingWallpaper() ? "Active: Wallpaper"
                              : (useDesktopPatternPreset_ ? ("Active: " + desktopPatternPresetName())
                              : (useCustomDesktopPattern_ ? "Active: Custom 8x8" : ("Active: Classic #" + std::to_string(deskPatternIdx_ + 1))));
        qd_.drawStringAt(14, static_cast<int16_t>(height - 17), activeLbl);
        qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 252),
                        static_cast<int16_t>(height - 10), static_cast<int16_t>(width - 186)}, "Close", false);
        qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 178),
                        static_cast<int16_t>(height - 10), static_cast<int16_t>(width - 14)}, "Set Desktop Pattern", true);
        return;
    }

    // Wallpapers tab (9 built-in + discovered wallpapers/ images, scrollable list)
    int totalWpItems = 9 + static_cast<int>(discoveredWallpaperPaths_.size());
    bool hasWpScroll = (totalWpItems > 9);
    int maxWpScroll = std::max(0, totalWpItems - 9);
    int scrollOff = std::clamp(wallpaperListScroll_, 0, maxWpScroll);
    int listRight = hasWpScroll ? 166 : 182;

    MacRect listBox = {54, 22, 226, 182};
    if (qd_.colorMode()) qd_.fillRectRGB(listBox, {255, 255, 255});
    else qd_.fillRect(listBox, QuickDraw::PAT_WHITE);
    qd_.frameRect(listBox);

    int activePresetIdx = isUsingWallpaper() ? findWallpaperPresetIndex(wallpaper_) : 0;
    if (activePresetIdx < 0) {
        for (size_t di = 0; di < discoveredWallpaperPaths_.size(); ++di) {
            if (discoveredWallpaperPaths_[di] == wallpaper_) {
                activePresetIdx = 9 + static_cast<int>(di);
                break;
            }
        }
    }
    for (int row = 0; row < 9; ++row) {
        int idx = scrollOff + row;
        if (idx >= totalWpItems) break;
        int ry0 = 54 + row * 19;
        MacRect rowR = {static_cast<int16_t>(ry0 + 1), 23, static_cast<int16_t>(ry0 + 18), static_cast<int16_t>(listRight - 1)};
        bool sel = (idx == wallpaperBrowserIdx_);
        if (sel) {
            if (qd_.colorMode()) qd_.fillRectRGB(rowR, highlightColorRGB());
            else qd_.fillRect(rowR, QuickDraw::PAT_BLACK);
            qd_.setForeColor(qd_.colorMode() ? RGBColor{0, 0, 0} : RGBColor{255, 255, 255});
        } else {
            qd_.setForeColor({0, 0, 0});
        }
        qd_.state().txFont = FONT_GENEVA;
        std::string nm = (idx < 9) ? std::string(kWallpaperPresets[idx].name)
                                   : discoveredWallpaperNames_[static_cast<size_t>(idx - 9)];
        if (nm.size() > 19) nm = nm.substr(0, 17) + "..";
        if (idx == activePresetIdx) nm += " *";
        qd_.drawStringAt(28, static_cast<int16_t>(ry0 + 14), nm);
    }
    qd_.setForeColor({0, 0, 0});
    if (hasWpScroll) {
        // Classic Mac OS 7.5.5 scrollbar with Up/Down arrows and proportional thumb
        MacRect sb = {54, 166, 226, 182};
        qd_.fillRect(sb, QuickDraw::PAT_LTGRAY);
        qd_.frameRect(sb);
        MacRect upBtn = {54, 166, 72, 182};
        MacRect dnBtn = {208, 166, 226, 182};
        qd_.fillRect(upBtn, QuickDraw::PAT_WHITE); qd_.frameRect(upBtn);
        qd_.fillRect(dnBtn, QuickDraw::PAT_WHITE); qd_.frameRect(dnBtn);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawCenteredString(upBtn, "^");
        qd_.drawCenteredString(dnBtn, "v");
        int trackH = 208 - 72;
        int thumbH = std::max(16, (trackH * 9) / totalWpItems);
        int thumbY = 72 + ((trackH - thumbH) * scrollOff) / std::max(1, maxWpScroll);
        MacRect thumb = {static_cast<int16_t>(thumbY), 167, static_cast<int16_t>(thumbY + thumbH), 181};
        qd_.fillRect(thumb, QuickDraw::PAT_WHITE);
        qd_.frameRect(thumb);
    }

    // Live scaled preview thumbnail
    MacRect prev = {54, 194, 194, static_cast<int16_t>(width - 22)};
    renderWallpaperPreview(prev, wallpaperBrowserIdx_, wallpaperMode_);
    qd_.frameRect(prev);
    qd_.frameRect({52, 192, 196, static_cast<int16_t>(width - 20)});

    // Scaling mode selector buttons: Fill | Fit | Center | Tile
    int modeAreaW = (width - 22) - 194;
    int btnGap = 4;
    int btnW = (modeAreaW - btnGap * 3) / 4;
    for (int m = 0; m < 4; ++m) {
        int bx0 = 194 + m * (btnW + btnGap);
        int bx1 = (m == 3) ? (width - 22) : (bx0 + btnW);
        bool isCur = (wallpaperMode_ == kWallpaperModeIds[m]);
        qd_.drawButton({202, static_cast<int16_t>(bx0), 224, static_cast<int16_t>(bx1)},
                       kWallpaperModeLabels[m], isCur);
    }

    // Action row: Choose Image... | Clear | selected custom filename
    qd_.drawButton({234, 22, 258, 148}, "Choose Image...", false);
    qd_.drawButton({234, 156, 258, 216}, "Clear", false);
    qd_.state().txFont = FONT_GENEVA;
    std::string note = "Built-in clean-room artwork";
    if (wallpaperBrowserIdx_ >= 9 && static_cast<size_t>(wallpaperBrowserIdx_ - 9) < discoveredWallpaperNames_.size()) {
        note = discoveredWallpaperNames_[static_cast<size_t>(wallpaperBrowserIdx_ - 9)] + " (" + wallpaperMode_ + ")";
    } else if (wallpaperBrowserIdx_ < 0 && !customWallpaperPath_.empty()) {
        size_t sl = customWallpaperPath_.find_last_of("/\\");
        note = "Image: " + (sl == std::string::npos ? customWallpaperPath_ : customWallpaperPath_.substr(sl + 1));
    } else if (wallpaperBrowserIdx_ > 0) {
        note = std::string(kWallpaperPresets[wallpaperBrowserIdx_].name) + " (" + wallpaperMode_ + ")";
    } else if (wallpaperBrowserIdx_ == 0) {
        note = "Uses active Desktop Pattern";
    }
    if (note.size() > 30) note = note.substr(0, 27) + "...";
    qd_.drawStringAt(226, 250, note);

    // Bottom status + Close + Apply Wallpaper default button
    std::string activeLbl = "Active: None";
    if (isUsingWallpaper()) {
        int ai = findWallpaperPresetIndex(wallpaper_);
        if (ai > 0) activeLbl = std::string("Active: ") + kWallpaperPresets[ai].name + " (" + wallpaperMode_ + ")";
        else {
            std::string disp = "Custom Image";
            for (size_t di = 0; di < discoveredWallpaperPaths_.size(); ++di) {
                if (discoveredWallpaperPaths_[di] == wallpaper_) {
                    disp = discoveredWallpaperNames_[di];
                    break;
                }
            }
            activeLbl = "Active: " + disp + " (" + wallpaperMode_ + ")";
        }
    }
    if (activeLbl.size() > 34) activeLbl = activeLbl.substr(0, 31) + "...";
    qd_.drawStringAt(14, static_cast<int16_t>(height - 17), activeLbl);
    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 246),
                    static_cast<int16_t>(height - 10), static_cast<int16_t>(width - 180)}, "Close", false);
    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 172),
                    static_cast<int16_t>(height - 10), static_cast<int16_t>(width - 14)}, "Apply Wallpaper", true);
}

void MacDesktop::handleDesktopPatternsClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();

    // Segmented tab bar: Patterns | Wallpapers
    if (ly >= 10 && ly <= 32) {
        if (lx >= width - 178 && lx <= width - 98) {
            patternsTab_ = 0;
            dirty_ = true;
            return;
        }
        if (lx >= width - 96 && lx <= width - 14) {
            patternsTab_ = 1;
            dirty_ = true;
            return;
        }
    }

    if (patternsTab_ == 0) {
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
        return;
    }

    // Wallpapers tab clicks (with scrollbar support for discovered wallpapers/ images)
    int totalWpItems = 9 + static_cast<int>(discoveredWallpaperPaths_.size());
    bool hasWpScroll = (totalWpItems > 9);
    int maxWpScroll = std::max(0, totalWpItems - 9);
    if (hasWpScroll && lx >= 166 && lx <= 182 && ly >= 54 && ly <= 226) {
        if (ly < 72) wallpaperListScroll_ = std::max(0, wallpaperListScroll_ - 1);
        else if (ly >= 208) wallpaperListScroll_ = std::min(maxWpScroll, wallpaperListScroll_ + 1);
        else if (ly < 140) wallpaperListScroll_ = std::max(0, wallpaperListScroll_ - 3);
        else wallpaperListScroll_ = std::min(maxWpScroll, wallpaperListScroll_ + 3);
        dirty_ = true;
        return;
    }
    if (lx >= 22 && lx <= (hasWpScroll ? 165 : 182) && ly >= 54 && ly < 54 + 9 * 19) {
        int picked = std::clamp(wallpaperListScroll_, 0, maxWpScroll) + (ly - 54) / 19;
        if (picked < totalWpItems) {
            wallpaperBrowserIdx_ = picked;
            dirty_ = true;
        }
        return;
    }
    if (ly >= 202 && ly <= 224) {
        int modeAreaW = (width - 22) - 194;
        int btnGap = 4;
        int btnW = (modeAreaW - btnGap * 3) / 4;
        for (int m = 0; m < 4; ++m) {
            int bx0 = 194 + m * (btnW + btnGap);
            int bx1 = (m == 3) ? (width - 22) : (bx0 + btnW);
            if (lx >= bx0 && lx <= bx1) {
                setWallpaperMode(kWallpaperModeIds[m]);
                return;
            }
        }
    }
    if (ly >= 234 && ly <= 258) {
        if (lx >= 22 && lx <= 148) {
            if (onBrowseWallpaperImage) {
                std::string chosen = onBrowseWallpaperImage();
                if (!chosen.empty()) {
                    if (setWallpaper(chosen)) {
                        showToast("Desktop picture applied.");
                    } else {
                        showToast("Could not load wallpaper image.");
                    }
                }
            } else {
                showToast("Image picker not available in headless mode.");
            }
            return;
        }
        if (lx >= 156 && lx <= 216) {
            clearWallpaper();
            showToast("Wallpaper cleared.");
            return;
        }
    }
    if (ly >= height - 34 && ly <= height - 10) {
        if (lx >= width - 246 && lx <= width - 180) {
            closeWindow(w.id);
            return;
        }
        if (lx >= width - 172 && lx <= width - 14) {
            if (wallpaperBrowserIdx_ == 0) {
                clearWallpaper();
                showToast("Wallpaper cleared.");
            } else if (wallpaperBrowserIdx_ > 0 && wallpaperBrowserIdx_ < 9) {
                setWallpaper(kWallpaperPresets[wallpaperBrowserIdx_].id);
                showToast(std::string("Wallpaper set to ") + kWallpaperPresets[wallpaperBrowserIdx_].name + ".");
            } else if (wallpaperBrowserIdx_ >= 9 &&
                       static_cast<size_t>(wallpaperBrowserIdx_ - 9) < discoveredWallpaperPaths_.size()) {
                size_t di = static_cast<size_t>(wallpaperBrowserIdx_ - 9);
                if (setWallpaper(discoveredWallpaperPaths_[di])) {
                    showToast("Wallpaper set to " + discoveredWallpaperNames_[di] + ".");
                } else {
                    showToast("Could not load wallpaper image.");
                }
            } else if (!customWallpaperPath_.empty()) {
                setWallpaper(customWallpaperPath_);
                showToast("Desktop picture applied.");
            }
            return;
        }
    }
}

void MacDesktop::handleDesktopPatternsKey(uint8_t ascii, int keyCode) {
    if (patternsTab_ == 1) {
        int totalWpItems = 9 + static_cast<int>(discoveredWallpaperPaths_.size());
        int maxWpScroll = std::max(0, totalWpItems - 9);
        if (keyCode == 0x7E || ascii == 30) {
            int cur = (wallpaperBrowserIdx_ < 0) ? 0 : wallpaperBrowserIdx_;
            wallpaperBrowserIdx_ = (cur + totalWpItems - 1) % totalWpItems;
            if (wallpaperBrowserIdx_ < wallpaperListScroll_) wallpaperListScroll_ = wallpaperBrowserIdx_;
            if (wallpaperBrowserIdx_ >= wallpaperListScroll_ + 9) wallpaperListScroll_ = wallpaperBrowserIdx_ - 8;
            wallpaperListScroll_ = std::clamp(wallpaperListScroll_, 0, maxWpScroll);
            dirty_ = true;
        } else if (keyCode == 0x7D || ascii == 31) {
            int cur = (wallpaperBrowserIdx_ < 0) ? 0 : wallpaperBrowserIdx_;
            wallpaperBrowserIdx_ = (cur + 1) % totalWpItems;
            if (wallpaperBrowserIdx_ < wallpaperListScroll_) wallpaperListScroll_ = wallpaperBrowserIdx_;
            if (wallpaperBrowserIdx_ >= wallpaperListScroll_ + 9) wallpaperListScroll_ = wallpaperBrowserIdx_ - 8;
            wallpaperListScroll_ = std::clamp(wallpaperListScroll_, 0, maxWpScroll);
            dirty_ = true;
        } else if (ascii == '\r' || ascii == '\n') {
            if (wallpaperBrowserIdx_ == 0) clearWallpaper();
            else if (wallpaperBrowserIdx_ > 0 && wallpaperBrowserIdx_ < 9) {
                setWallpaper(kWallpaperPresets[wallpaperBrowserIdx_].id);
                showToast(std::string("Wallpaper set to ") + kWallpaperPresets[wallpaperBrowserIdx_].name + ".");
            } else if (wallpaperBrowserIdx_ >= 9 &&
                       static_cast<size_t>(wallpaperBrowserIdx_ - 9) < discoveredWallpaperPaths_.size()) {
                size_t di = static_cast<size_t>(wallpaperBrowserIdx_ - 9);
                if (setWallpaper(discoveredWallpaperPaths_[di])) {
                    showToast("Wallpaper set to " + discoveredWallpaperNames_[di] + ".");
                }
            }
        } else if (ascii == 27) {
            if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::DesktopPatterns) closeWindow(tw->id);
        }
        return;
    }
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


} // namespace mac
