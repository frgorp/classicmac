// Clean-room offline sprite & texture atlas baker for Iron Crusade: Sector 40K.
// Reads clean-room pre-rendered 3D isometric sprite sheets (Iron Crusade, Chitin Swarm,
// and Solar Guard), performs flood-fill chroma-keying with zero-halo despill,
// premultiplied-alpha Mitchell downscale, k-means-refined 256-color quantization,
// and emits apps/iron_crusade/src/iron_crusade_atlas.h plus a contact-sheet PNG.

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#define STB_IMAGE_RESIZE_IMPLEMENTATION
#include "stb_image_resize2.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <queue>
#include <string>
#include <vector>

namespace {

struct RGBA {
    uint8_t r, g, b, a;
};

struct Image {
    int w = 0;
    int h = 0;
    std::vector<RGBA> px;

    RGBA& at(int x, int y) { return px[static_cast<size_t>(y) * w + x]; }
    const RGBA& at(int x, int y) const { return px[static_cast<size_t>(y) * w + x]; }
};

Image loadImage(const std::string& path) {
    int w = 0, h = 0, comp = 0;
    unsigned char* data = stbi_load(path.c_str(), &w, &h, &comp, 4);
    if (!data) {
        std::fprintf(stderr, "ERROR: Failed to load %s\n", path.c_str());
        std::exit(1);
    }
    Image img;
    img.w = w;
    img.h = h;
    img.px.resize(static_cast<size_t>(w) * h);
    for (size_t i = 0; i < img.px.size(); ++i) {
        img.px[i] = {data[i * 4 + 0], data[i * 4 + 1], data[i * 4 + 2], 255};
    }
    stbi_image_free(data);
    return img;
}

Image cropImage(const Image& src, int x0, int y0, int cw, int ch) {
    Image out;
    out.w = cw;
    out.h = ch;
    out.px.resize(static_cast<size_t>(cw) * ch);
    for (int y = 0; y < ch; ++y) {
        for (int x = 0; x < cw; ++x) {
            int sx = std::clamp(x0 + x, 0, src.w - 1);
            int sy = std::clamp(y0 + y, 0, src.h - 1);
            out.at(x, y) = src.at(sx, sy);
        }
    }
    return out;
}

enum KeyMode { kKeyGreen = 0, kKeyMagenta = 1 };

bool isStrictKey(const RGBA& c, KeyMode mode) {
    if (mode == kKeyGreen) {
        int mx = std::max<int>(c.r, c.b);
        return (c.g > 110 && (static_cast<int>(c.g) - mx) > 36);
    } else {
        int mn = std::min<int>(c.r, c.b);
        return (c.r > 115 && c.b > 115 && (mn - static_cast<int>(c.g)) > 36);
    }
}

bool isHaloKey(const RGBA& c, KeyMode mode) {
    if (mode == kKeyGreen) {
        int mx = std::max<int>(c.r, c.b);
        return (c.g > 75 && (static_cast<int>(c.g) - mx) > 16);
    } else {
        int mn = std::min<int>(c.r, c.b);
        return (c.r > 85 && c.b > 85 && (mn - static_cast<int>(c.g)) > 18);
    }
}

Image extractAndDownscaleSprite(const Image& sheet, int gx, int gy, int cols, int rows,
                                KeyMode keyMode, int maxW, int maxH,
                                bool keepSmallRocks = false) {
    int cellW = sheet.w / cols;
    int cellH = sheet.h / rows;
    Image cell = cropImage(sheet, gx * cellW, gy * cellH, cellW, cellH);

    // 1. Flood-fill background from all 4 cell borders.
    std::vector<uint8_t> bg(static_cast<size_t>(cellW) * cellH, 0);
    std::queue<std::pair<int, int>> q;
    auto pushIfBg = [&](int x, int y) {
        size_t idx = static_cast<size_t>(y) * cellW + x;
        if (bg[idx]) return;
        if (isStrictKey(cell.px[idx], keyMode)) {
            bg[idx] = 1;
            q.push({x, y});
        }
    };
    for (int x = 0; x < cellW; ++x) {
        pushIfBg(x, 0);
        pushIfBg(x, cellH - 1);
    }
    for (int y = 0; y < cellH; ++y) {
        pushIfBg(0, y);
        pushIfBg(cellW - 1, y);
    }
    static constexpr int dx4[4] = {1, -1, 0, 0};
    static constexpr int dy4[4] = {0, 0, 1, -1};
    while (!q.empty()) {
        auto [cx, cy] = q.front();
        q.pop();
        for (int d = 0; d < 4; ++d) {
            int nx = cx + dx4[d];
            int ny = cy + dy4[d];
            if (nx < 0 || ny < 0 || nx >= cellW || ny >= cellH) continue;
            pushIfBg(nx, ny);
        }
    }

    // Catch enclosed interior pure-key holes (between legs, crane beams, gun frames).
    for (int y = 1; y < cellH - 1; ++y) {
        for (int x = 1; x < cellW - 1; ++x) {
            size_t idx = static_cast<size_t>(y) * cellW + x;
            if (!bg[idx] && isStrictKey(cell.px[idx], keyMode)) {
                const RGBA& c = cell.px[idx];
                bool ultraPure = (keyMode == kKeyGreen)
                                     ? (c.g > 180 && c.r < 95 && c.b < 95)
                                     : (c.r > 185 && c.b > 185 && c.g < 85);
                if (ultraPure) {
                    bg[idx] = 1;
                    q.push({x, y});
                }
            }
        }
    }
    while (!q.empty()) {
        auto [cx, cy] = q.front();
        q.pop();
        for (int d = 0; d < 4; ++d) {
            int nx = cx + dx4[d];
            int ny = cy + dy4[d];
            if (nx < 0 || ny < 0 || nx >= cellW || ny >= cellH) continue;
            pushIfBg(nx, ny);
        }
    }

    // 2. Two-pass JPEG halo peel along background boundary.
    for (int pass = 0; pass < 2; ++pass) {
        std::vector<uint8_t> nextBg = bg;
        for (int y = 0; y < cellH; ++y) {
            for (int x = 0; x < cellW; ++x) {
                size_t idx = static_cast<size_t>(y) * cellW + x;
                if (bg[idx]) continue;
                bool adjBg = false;
                for (int d = 0; d < 4; ++d) {
                    int nx = x + dx4[d], ny = y + dy4[d];
                    if (nx < 0 || ny < 0 || nx >= cellW || ny >= cellH ||
                        bg[static_cast<size_t>(ny) * cellW + nx]) {
                        adjBg = true;
                        break;
                    }
                }
                if (adjBg && isHaloKey(cell.px[idx], keyMode)) {
                    nextBg[idx] = 1;
                }
            }
        }
        bg.swap(nextBg);
    }

    // 3. Connected-component filter on foreground to drop stray specks.
    std::vector<int> compId(static_cast<size_t>(cellW) * cellH, -1);
    std::vector<int> compSize;
    int maxComp = -1;
    int maxCompSz = 0;
    for (int y = 0; y < cellH; ++y) {
        for (int x = 0; x < cellW; ++x) {
            size_t idx = static_cast<size_t>(y) * cellW + x;
            if (bg[idx] || compId[idx] >= 0) continue;
            int id = static_cast<int>(compSize.size());
            int cnt = 0;
            std::queue<std::pair<int, int>> cq;
            compId[idx] = id;
            cq.push({x, y});
            while (!cq.empty()) {
                auto [cx, cy] = cq.front();
                cq.pop();
                ++cnt;
                for (int d = 0; d < 4; ++d) {
                    int nx = cx + dx4[d], ny = cy + dy4[d];
                    if (nx < 0 || ny < 0 || nx >= cellW || ny >= cellH) continue;
                    size_t ni = static_cast<size_t>(ny) * cellW + nx;
                    if (!bg[ni] && compId[ni] < 0) {
                        compId[ni] = id;
                        cq.push({nx, ny});
                    }
                }
            }
            compSize.push_back(cnt);
            if (cnt > maxCompSz) {
                maxCompSz = cnt;
                maxComp = id;
            }
        }
    }
    int minKeep = keepSmallRocks ? std::max(40, maxCompSz / 250) : std::max(120, maxCompSz / 30);
    for (size_t i = 0; i < bg.size(); ++i) {
        if (!bg[i] && compId[i] != maxComp && compSize[compId[i]] < minKeep) {
            bg[i] = 1;
        }
    }

    // 4. Distance to background (0..4) for border chroma despill.
    std::vector<uint8_t> dist(static_cast<size_t>(cellW) * cellH, 255);
    std::queue<std::pair<int, int>> dq;
    for (int y = 0; y < cellH; ++y) {
        for (int x = 0; x < cellW; ++x) {
            size_t idx = static_cast<size_t>(y) * cellW + x;
            if (bg[idx]) {
                dist[idx] = 0;
                dq.push({x, y});
            }
        }
    }
    while (!dq.empty()) {
        auto [cx, cy] = dq.front();
        dq.pop();
        uint8_t nd = dist[static_cast<size_t>(cy) * cellW + cx] + 1;
        if (nd > 5) continue;
        for (int d = 0; d < 4; ++d) {
            int nx = cx + dx4[d], ny = cy + dy4[d];
            if (nx < 0 || ny < 0 || nx >= cellW || ny >= cellH) continue;
            size_t ni = static_cast<size_t>(ny) * cellW + nx;
            if (dist[ni] > nd) {
                dist[ni] = nd;
                dq.push({nx, ny});
            }
        }
    }

    int minX = cellW, minY = cellH, maxX = -1, maxY = -1;
    for (int y = 0; y < cellH; ++y) {
        for (int x = 0; x < cellW; ++x) {
            size_t idx = static_cast<size_t>(y) * cellW + x;
            if (bg[idx]) {
                cell.px[idx] = {0, 0, 0, 0};
            } else {
                minX = std::min(minX, x);
                minY = std::min(minY, y);
                maxX = std::max(maxX, x);
                maxY = std::max(maxY, y);
                RGBA& c = cell.px[idx];
                if (dist[idx] <= 4) {
                    if (keyMode == kKeyGreen) {
                        uint8_t cap = std::max(c.r, c.b);
                        if (c.g > cap) c.g = cap;
                    } else {
                        if (c.r > c.g + 24 && c.b > c.g + 24) {
                            int excess = std::min<int>(c.r - c.g, c.b - c.g) - 18;
                            if (excess > 0) {
                                int sub = (excess * (5 - dist[idx])) / 4;
                                c.r = static_cast<uint8_t>(std::max(0, static_cast<int>(c.r) - sub));
                                c.b = static_cast<uint8_t>(std::max(0, static_cast<int>(c.b) - sub));
                            }
                        }
                    }
                    if (dist[idx] == 1) {
                        c.r = static_cast<uint8_t>((c.r * 3) / 4);
                        c.g = static_cast<uint8_t>((c.g * 3) / 4);
                        c.b = static_cast<uint8_t>((c.b * 3) / 4);
                    }
                }
                c.a = 255;
            }
        }
    }

    if (maxX < minX || maxY < minY) {
        std::fprintf(stderr, "ERROR: Empty sprite cell (%d,%d)\n", gx, gy);
        std::exit(1);
    }

    int pad = 4;
    minX = std::max(0, minX - pad);
    minY = std::max(0, minY - pad);
    maxX = std::min(cellW - 1, maxX + pad);
    maxY = std::min(cellH - 1, maxY + pad);
    int bw = maxX - minX + 1;
    int bh = maxY - minY + 1;

    Image tight = cropImage(cell, minX, minY, bw, bh);

    double scale = std::min(static_cast<double>(maxW) / bw, static_cast<double>(maxH) / bh);
    int dstW = std::max(8, static_cast<int>(std::lround(bw * scale)));
    int dstH = std::max(8, static_cast<int>(std::lround(bh * scale)));

    std::vector<uint8_t> srcBytes(static_cast<size_t>(bw) * bh * 4);
    for (size_t i = 0; i < tight.px.size(); ++i) {
        const RGBA& p = tight.px[i];
        srcBytes[i * 4 + 0] = p.a ? p.r : 0;
        srcBytes[i * 4 + 1] = p.a ? p.g : 0;
        srcBytes[i * 4 + 2] = p.a ? p.b : 0;
        srcBytes[i * 4 + 3] = p.a;
    }
    std::vector<uint8_t> dstBytes(static_cast<size_t>(dstW) * dstH * 4, 0);
    stbir_resize(srcBytes.data(), bw, bh, bw * 4,
                 dstBytes.data(), dstW, dstH, dstW * 4,
                 STBIR_RGBA_PM, STBIR_TYPE_UINT8_SRGB,
                 STBIR_EDGE_CLAMP, STBIR_FILTER_MITCHELL);

    Image out;
    out.w = dstW;
    out.h = dstH;
    out.px.resize(static_cast<size_t>(dstW) * dstH);
    for (size_t i = 0; i < out.px.size(); ++i) {
        uint8_t a = dstBytes[i * 4 + 3];
        if (a < 115) {
            out.px[i] = {0, 0, 0, 0};
        } else {
            int r = std::min(255, (static_cast<int>(dstBytes[i * 4 + 0]) * 255) / a);
            int g = std::min(255, (static_cast<int>(dstBytes[i * 4 + 1]) * 255) / a);
            int b = std::min(255, (static_cast<int>(dstBytes[i * 4 + 2]) * 255) / a);
            if (a < 235) {
                if (keyMode == kKeyGreen && g > std::max(r, b)) {
                    g = std::max(r, b);
                }
                r = (r * (a + 45)) / 300;
                g = (g * (a + 45)) / 300;
                b = (b * (a + 45)) / 300;
            }
            out.px[i] = {static_cast<uint8_t>(std::clamp(r, 0, 255)),
                         static_cast<uint8_t>(std::clamp(g, 0, 255)),
                         static_cast<uint8_t>(std::clamp(b, 0, 255)), 255};
        }
    }
    return out;
}

Image downscaleOpaque(const Image& src, int dstW, int dstH, bool wrapEdge = false) {
    std::vector<uint8_t> srcBytes(static_cast<size_t>(src.w) * src.h * 4);
    for (size_t i = 0; i < src.px.size(); ++i) {
        srcBytes[i * 4 + 0] = src.px[i].r;
        srcBytes[i * 4 + 1] = src.px[i].g;
        srcBytes[i * 4 + 2] = src.px[i].b;
        srcBytes[i * 4 + 3] = 255;
    }
    std::vector<uint8_t> dstBytes(static_cast<size_t>(dstW) * dstH * 4, 255);
    stbir_resize(srcBytes.data(), src.w, src.h, src.w * 4,
                 dstBytes.data(), dstW, dstH, dstW * 4,
                 STBIR_RGBA, STBIR_TYPE_UINT8_SRGB,
                 wrapEdge ? STBIR_EDGE_WRAP : STBIR_EDGE_CLAMP,
                 STBIR_FILTER_MITCHELL);
    Image out;
    out.w = dstW;
    out.h = dstH;
    out.px.resize(static_cast<size_t>(dstW) * dstH);
    for (size_t i = 0; i < out.px.size(); ++i) {
        out.px[i] = {dstBytes[i * 4 + 0], dstBytes[i * 4 + 1], dstBytes[i * 4 + 2], 255};
    }
    return out;
}

struct RGB {
    uint8_t r, g, b;
};

struct WeightedSample {
    int r, g, b;
    int w;
};

std::vector<RGB> buildPalette(const std::vector<WeightedSample>& samples, int numColors) {
    struct Box {
        std::vector<int> idxs;
        int rMin = 255, rMax = 0, gMin = 255, gMax = 0, bMin = 255, bMax = 0;
        int64_t totalW = 0;
        void recompute(const std::vector<WeightedSample>& s) {
            rMin = gMin = bMin = 255;
            rMax = gMax = bMax = 0;
            totalW = 0;
            for (int id : idxs) {
                const auto& p = s[id];
                rMin = std::min(rMin, p.r); rMax = std::max(rMax, p.r);
                gMin = std::min(gMin, p.g); gMax = std::max(gMax, p.g);
                bMin = std::min(bMin, p.b); bMax = std::max(bMax, p.b);
                totalW += p.w;
            }
        }
        int64_t score() const {
            int span = std::max({rMax - rMin, gMax - gMin, bMax - bMin});
            return static_cast<int64_t>(span) * span * std::max<int64_t>(1, totalW);
        }
    };

    Box init;
    init.idxs.resize(samples.size());
    for (size_t i = 0; i < samples.size(); ++i) init.idxs[i] = static_cast<int>(i);
    init.recompute(samples);
    std::vector<Box> boxes;
    boxes.push_back(std::move(init));

    while (static_cast<int>(boxes.size()) < numColors) {
        int best = -1;
        int64_t bestScore = 0;
        for (int i = 0; i < static_cast<int>(boxes.size()); ++i) {
            if (boxes[i].idxs.size() < 2) continue;
            int64_t sc = boxes[i].score();
            if (sc > bestScore) {
                bestScore = sc;
                best = i;
            }
        }
        if (best < 0) break;
        Box b = std::move(boxes[best]);
        boxes.erase(boxes.begin() + best);
        int dr = b.rMax - b.rMin;
        int dg = b.gMax - b.gMin;
        int db = b.bMax - b.bMin;
        int axis = (dr >= dg && dr >= db) ? 0 : (dg >= db ? 1 : 2);
        std::sort(b.idxs.begin(), b.idxs.end(), [&](int a, int c) {
            if (axis == 0) return samples[a].r < samples[c].r;
            if (axis == 1) return samples[a].g < samples[c].g;
            return samples[a].b < samples[c].b;
        });
        int64_t halfW = b.totalW / 2;
        int64_t acc = 0;
        size_t split = 1;
        for (size_t i = 0; i + 1 < b.idxs.size(); ++i) {
            acc += samples[b.idxs[i]].w;
            if (acc >= halfW) {
                split = i + 1;
                break;
            }
        }
        Box b1, b2;
        b1.idxs.assign(b.idxs.begin(), b.idxs.begin() + split);
        b2.idxs.assign(b.idxs.begin() + split, b.idxs.end());
        b1.recompute(samples);
        b2.recompute(samples);
        boxes.push_back(std::move(b1));
        boxes.push_back(std::move(b2));
    }

    std::vector<std::array<double, 3>> cents;
    for (const auto& b : boxes) {
        double sr = 0, sg = 0, sb = 0, sw = 0;
        for (int id : b.idxs) {
            sr += samples[id].r * samples[id].w;
            sg += samples[id].g * samples[id].w;
            sb += samples[id].b * samples[id].w;
            sw += samples[id].w;
        }
        if (sw <= 0) sw = 1;
        cents.push_back({sr / sw, sg / sw, sb / sw});
    }
    while (static_cast<int>(cents.size()) < numColors) cents.push_back({0, 0, 0});

    for (int iter = 0; iter < 10; ++iter) {
        std::vector<std::array<double, 4>> sum(numColors, {0, 0, 0, 0});
        for (const auto& s : samples) {
            int best = 0;
            double bestD = 1e30;
            for (int c = 0; c < numColors; ++c) {
                double dr = s.r - cents[c][0];
                double dg = s.g - cents[c][1];
                double db = s.b - cents[c][2];
                double d = 2.0 * dr * dr + 4.0 * dg * dg + 3.0 * db * db;
                if (d < bestD) {
                    bestD = d;
                    best = c;
                }
            }
            sum[best][0] += s.r * s.w;
            sum[best][1] += s.g * s.w;
            sum[best][2] += s.b * s.w;
            sum[best][3] += s.w;
        }
        for (int c = 0; c < numColors; ++c) {
            if (sum[c][3] > 0) {
                cents[c][0] = sum[c][0] / sum[c][3];
                cents[c][1] = sum[c][1] / sum[c][3];
                cents[c][2] = sum[c][2] / sum[c][3];
            }
        }
    }

    std::vector<RGB> pal(numColors);
    for (int c = 0; c < numColors; ++c) {
        pal[c] = {static_cast<uint8_t>(std::clamp(std::lround(cents[c][0]), 0L, 255L)),
                  static_cast<uint8_t>(std::clamp(std::lround(cents[c][1]), 0L, 255L)),
                  static_cast<uint8_t>(std::clamp(std::lround(cents[c][2]), 0L, 255L))};
    }
    return pal;
}

uint8_t nearestColor(const std::vector<RGB>& pal, int startIdx, int count, int r, int g, int b) {
    int best = startIdx;
    int bestD = 0x7FFFFFFF;
    for (int i = startIdx; i < startIdx + count; ++i) {
        int dr = r - pal[i].r;
        int dg = g - pal[i].g;
        int db = b - pal[i].b;
        int d = 2 * dr * dr + 4 * dg * dg + 3 * db * db;
        if (d < bestD) {
            bestD = d;
            best = i;
        }
    }
    return static_cast<uint8_t>(best);
}

void writeHexArray(FILE* f, const char* typeName, const char* name,
                   const std::vector<uint8_t>& data) {
    std::fprintf(f, "inline constexpr %s %s[%zu] = {\n", typeName, name, data.size());
    for (size_t i = 0; i < data.size(); ++i) {
        if ((i % 16) == 0) std::fprintf(f, "    ");
        std::fprintf(f, "0x%02X%s", data[i], (i + 1 < data.size()) ? "," : "");
        if ((i % 16) == 15 || i + 1 == data.size()) std::fprintf(f, "\n");
    }
    std::fprintf(f, "};\n\n");
}

void writePaletteArray(FILE* f, const char* name, const std::vector<RGB>& pal) {
    std::fprintf(f, "inline constexpr uint32_t %s[256] = {\n", name);
    for (size_t i = 0; i < 256; ++i) {
        uint32_t v = (i < pal.size())
                         ? ((static_cast<uint32_t>(pal[i].r) << 16) |
                            (static_cast<uint32_t>(pal[i].g) << 8) |
                            static_cast<uint32_t>(pal[i].b))
                         : 0u;
        if ((i % 8) == 0) std::fprintf(f, "    ");
        std::fprintf(f, "0x%06Xu%s", v, (i + 1 < 256) ? ", " : "");
        if ((i % 8) == 7) std::fprintf(f, "\n");
    }
    std::fprintf(f, "};\n\n");
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 15) {
        std::fprintf(stderr,
            "Usage: %s <bldg> <alien_bldg> <infantry> <mechs> <alien_units> "
            "<portraits> <terrain> <creep> <guard_bldg> <guard_inf> <guard_armor> "
            "<guard_portraits> <out_header.h> <out_preview.png>\n",
            argv[0]);
        return 1;
    }

    Image imgBldg          = loadImage(argv[1]);
    Image imgAlienBldg     = loadImage(argv[2]);
    Image imgInfantry      = loadImage(argv[3]);
    Image imgMechs         = loadImage(argv[4]);
    Image imgAliens        = loadImage(argv[5]);
    Image imgPortraits     = loadImage(argv[6]);
    Image imgTerrain       = loadImage(argv[7]);
    Image imgCreep         = loadImage(argv[8]);
    Image imgGuardBldg     = loadImage(argv[9]);
    Image imgGuardInf      = loadImage(argv[10]);
    Image imgGuardArmor    = loadImage(argv[11]);
    Image imgGuardPort     = loadImage(argv[12]);
    const char* outHeaderPath  = argv[13];
    const char* outPreviewPath = argv[14];

    struct SpriteDef {
        const char* name;
        Image img;
        int footOffsetBottom;
        uint8_t palGroup; // 0 = kPalSprites (Crusade+Swarm), 1 = kPalGuard (Solar Guard)
    };

    std::vector<SpriteDef> sprites;
    // Iron Crusade & Chitin Swarm Buildings & Resource Props (palGroup 0)
    sprites.push_back({"kSprBastion",      extractAndDownscaleSprite(imgBldg,      0, 0, 2, 2, kKeyGreen,   96, 82), 16, 0});
    sprites.push_back({"kSprDropChapel",   extractAndDownscaleSprite(imgBldg,      1, 0, 2, 2, kKeyGreen,   82, 70), 14, 0});
    sprites.push_back({"kSprAutoTurret",   extractAndDownscaleSprite(imgBldg,      0, 1, 2, 2, kKeyGreen,   50, 48), 9,  0});
    sprites.push_back({"kSprHiveSpire",    extractAndDownscaleSprite(imgAlienBldg, 0, 0, 2, 2, kKeyMagenta, 96, 82), 16, 0});
    sprites.push_back({"kSprSporeNest",    extractAndDownscaleSprite(imgAlienBldg, 1, 0, 2, 2, kKeyMagenta, 74, 62), 12, 0});
    sprites.push_back({"kSprCrystal",      extractAndDownscaleSprite(imgAlienBldg, 0, 1, 2, 2, kKeyMagenta, 48, 44, true), 8,  0});
    sprites.push_back({"kSprGeyser",       extractAndDownscaleSprite(imgAlienBldg, 1, 1, 2, 2, kKeyMagenta, 54, 42, true), 12, 0});
    // Iron Crusade Units (SE & NE pairs, palGroup 0)
    sprites.push_back({"kSprTrooperSE",    extractAndDownscaleSprite(imgInfantry,  0, 0, 2, 2, kKeyGreen,   34, 36), 4,  0});
    sprites.push_back({"kSprTrooperNE",    extractAndDownscaleSprite(imgInfantry,  1, 0, 2, 2, kKeyGreen,   34, 36), 4,  0});
    sprites.push_back({"kSprVanguardSE",   extractAndDownscaleSprite(imgInfantry,  0, 1, 2, 2, kKeyGreen,   38, 40), 4,  0});
    sprites.push_back({"kSprVanguardNE",   extractAndDownscaleSprite(imgInfantry,  1, 1, 2, 2, kKeyGreen,   38, 40), 4,  0});
    sprites.push_back({"kSprDreadMechSE",  extractAndDownscaleSprite(imgMechs,     0, 0, 2, 2, kKeyGreen,   54, 54), 6,  0});
    sprites.push_back({"kSprDreadMechNE",  extractAndDownscaleSprite(imgMechs,     1, 0, 2, 2, kKeyGreen,   54, 54), 6,  0});
    sprites.push_back({"kSprServitorSE",   extractAndDownscaleSprite(imgMechs,     0, 1, 2, 2, kKeyGreen,   38, 38), 5,  0});
    sprites.push_back({"kSprServitorNE",   extractAndDownscaleSprite(imgMechs,     1, 1, 2, 2, kKeyGreen,   38, 38), 5,  0});
    // Chitin Swarm Units (SE & NE pairs, palGroup 0)
    sprites.push_back({"kSprBioRipperSE",    extractAndDownscaleSprite(imgAliens,  0, 0, 2, 3, kKeyGreen,   44, 36), 4,  0});
    sprites.push_back({"kSprBioRipperNE",    extractAndDownscaleSprite(imgAliens,  1, 0, 2, 3, kKeyGreen,   44, 36), 4,  0});
    sprites.push_back({"kSprVenomSpitterSE", extractAndDownscaleSprite(imgAliens,  0, 1, 2, 3, kKeyGreen,   42, 44), 5,  0});
    sprites.push_back({"kSprVenomSpitterNE", extractAndDownscaleSprite(imgAliens,  1, 1, 2, 3, kKeyGreen,   42, 44), 5,  0});
    sprites.push_back({"kSprBehemothSE",     extractAndDownscaleSprite(imgAliens,  0, 2, 2, 3, kKeyGreen,   64, 58), 8,  0});
    sprites.push_back({"kSprBehemothNE",     extractAndDownscaleSprite(imgAliens,  1, 2, 2, 3, kKeyGreen,   64, 58), 8,  0});
    // Solar Guard Buildings & Units (dedicated palGroup 1 -> zero olive/tan color loss!)
    sprites.push_back({"kSprGuardBunker",    extractAndDownscaleSprite(imgGuardBldg,  0, 0, 2, 2, kKeyGreen, 94, 80), 15, 1});
    sprites.push_back({"kSprMotorPool",      extractAndDownscaleSprite(imgGuardBldg,  1, 0, 2, 2, kKeyGreen, 92, 76), 14, 1});
    sprites.push_back({"kSprFieldBunker",    extractAndDownscaleSprite(imgGuardBldg,  0, 1, 2, 2, kKeyGreen, 52, 48), 9,  1});
    sprites.push_back({"kSprGuardRifleSE",   extractAndDownscaleSprite(imgGuardInf,   0, 0, 2, 2, kKeyGreen, 32, 34), 4,  1});
    sprites.push_back({"kSprGuardRifleNE",   extractAndDownscaleSprite(imgGuardInf,   1, 0, 2, 2, kKeyGreen, 32, 34), 4,  1});
    sprites.push_back({"kSprOfficerSE",      extractAndDownscaleSprite(imgGuardInf,   0, 1, 2, 2, kKeyGreen, 36, 38), 4,  1});
    sprites.push_back({"kSprOfficerNE",      extractAndDownscaleSprite(imgGuardInf,   1, 1, 2, 2, kKeyGreen, 36, 38), 4,  1});
    sprites.push_back({"kSprBattleTankSE",   extractAndDownscaleSprite(imgGuardArmor, 0, 0, 2, 2, kKeyGreen, 62, 52), 9,  1});
    sprites.push_back({"kSprBattleTankNE",   extractAndDownscaleSprite(imgGuardArmor, 1, 0, 2, 2, kKeyGreen, 62, 52), 9,  1});
    sprites.push_back({"kSprArtillerySE",    extractAndDownscaleSprite(imgGuardArmor, 0, 1, 2, 2, kKeyGreen, 64, 56), 9,  1});
    sprites.push_back({"kSprArtilleryNE",    extractAndDownscaleSprite(imgGuardArmor, 1, 1, 2, 2, kKeyGreen, 64, 56), 9,  1});

    // Subtle specular contrast boost on Chitin Swarm units so crimson/bone pops over dark violet creep.
    for (size_t s = 15; s <= 20; ++s) {
        for (auto& p : sprites[s].img.px) {
            if (!p.a) continue;
            p.r = static_cast<uint8_t>(std::min(255, (static_cast<int>(p.r) * 116) / 100));
            p.g = static_cast<uint8_t>(std::min(255, (static_cast<int>(p.g) * 108) / 100));
            p.b = static_cast<uint8_t>(std::min(255, (static_cast<int>(p.b) * 104) / 100));
        }
    }
    // Slight warm highlight lift on Solar Guard units so olive/khaki stands out sharply over dark ash.
    for (size_t s = 24; s < sprites.size(); ++s) {
        for (auto& p : sprites[s].img.px) {
            if (!p.a) continue;
            p.r = static_cast<uint8_t>(std::min(255, (static_cast<int>(p.r) * 112) / 100));
            p.g = static_cast<uint8_t>(std::min(255, (static_cast<int>(p.g) * 112) / 100));
            p.b = static_cast<uint8_t>(std::min(255, (static_cast<int>(p.b) * 108) / 100));
        }
    }

    // Build two dedicated 255-color sprite palettes (palGroup 0 = Crusade+Swarm, palGroup 1 = Solar Guard).
    std::vector<WeightedSample> sprSamples[2];
    for (size_t s = 0; s < sprites.size(); ++s) {
        int grp = sprites[s].palGroup;
        int baseW = ((grp == 0 && s >= 7) || (grp == 1 && s >= 24)) ? 4 : 1;
        for (const auto& p : sprites[s].img.px) {
            if (!p.a) continue;
            int sat = std::max({p.r, p.g, p.b}) - std::min({p.r, p.g, p.b});
            int w = baseW + (sat > 90 ? 2 : 0);
            sprSamples[grp].push_back({p.r, p.g, p.b, w});
        }
    }
    std::vector<RGB> palSpritesCore = buildPalette(sprSamples[0], 255);
    std::vector<RGB> palGuardCore   = buildPalette(sprSamples[1], 255);
    std::vector<RGB> palSprites(256, {0, 0, 0});
    std::vector<RGB> palGuard(256, {0, 0, 0});
    for (int i = 0; i < 255; ++i) {
        palSprites[i + 1] = palSpritesCore[i];
        palGuard[i + 1]   = palGuardCore[i];
    }

    // Row-span RLE encode all 32 sprites.
    struct EncodedSprite {
        uint16_t w, h, footX, footY;
        uint32_t offset;
        uint8_t palGroup;
    };
    std::vector<EncodedSprite> sprMeta;
    std::vector<uint8_t> sprRle;
    for (const auto& sp : sprites) {
        EncodedSprite m;
        m.w = static_cast<uint16_t>(sp.img.w);
        m.h = static_cast<uint16_t>(sp.img.h);
        m.footX = static_cast<uint16_t>(sp.img.w / 2);
        m.footY = static_cast<uint16_t>(std::max(1, sp.img.h - sp.footOffsetBottom));
        m.offset = static_cast<uint32_t>(sprRle.size());
        m.palGroup = sp.palGroup;
        sprMeta.push_back(m);

        const auto& pal = (sp.palGroup == 1) ? palGuard : palSprites;
        for (int y = 0; y < sp.img.h; ++y) {
            int x = 0;
            while (x < sp.img.w) {
                int skip = 0;
                while (x < sp.img.w && sp.img.at(x, y).a == 0 && skip < 250) {
                    ++skip;
                    ++x;
                }
                if (x >= sp.img.w) break;
                int runStart = x;
                int len = 0;
                while (x < sp.img.w && sp.img.at(x, y).a != 0 && len < 250) {
                    ++len;
                    ++x;
                }
                sprRle.push_back(static_cast<uint8_t>(skip));
                sprRle.push_back(static_cast<uint8_t>(len));
                for (int k = 0; k < len; ++k) {
                    const RGBA& p = sp.img.at(runStart + k, y);
                    sprRle.push_back(nearestColor(pal, 1, 255, p.r, p.g, p.b));
                }
            }
            sprRle.push_back(0xFFu);
        }
    }

    // Portraits (8 x 64x58): 0..3 Crusade/Swarm (kPalPortraits), 4..7 Solar Guard (kPalPortraitsGuard).
    constexpr int kPortW = 64;
    constexpr int kPortH = 58;
    Image portImgs[8];
    portImgs[0] = downscaleOpaque(cropImage(imgPortraits, 0,   0,   512, 512), kPortW, kPortH);
    portImgs[1] = downscaleOpaque(cropImage(imgPortraits, 512, 0,   512, 512), kPortW, kPortH);
    portImgs[2] = downscaleOpaque(cropImage(imgPortraits, 0,   512, 512, 512), kPortW, kPortH);
    portImgs[3] = downscaleOpaque(cropImage(imgPortraits, 512, 512, 512, 512), kPortW, kPortH);
    portImgs[4] = downscaleOpaque(cropImage(imgGuardPort, 0,   0,   512, 512), kPortW, kPortH);
    portImgs[5] = downscaleOpaque(cropImage(imgGuardPort, 512, 0,   512, 512), kPortW, kPortH);
    portImgs[6] = downscaleOpaque(cropImage(imgGuardPort, 0,   512, 512, 512), kPortW, kPortH);
    portImgs[7] = downscaleOpaque(cropImage(imgGuardPort, 512, 512, 512, 512), kPortW, kPortH);

    std::vector<WeightedSample> portSamples0, portSamples1;
    for (int i = 0; i < 4; ++i) {
        for (const auto& p : portImgs[i].px) {
            int sat = std::max({p.r, p.g, p.b}) - std::min({p.r, p.g, p.b});
            portSamples0.push_back({p.r, p.g, p.b, 1 + (sat > 80 ? 1 : 0)});
        }
    }
    for (int i = 4; i < 8; ++i) {
        for (const auto& p : portImgs[i].px) {
            int sat = std::max({p.r, p.g, p.b}) - std::min({p.r, p.g, p.b});
            portSamples1.push_back({p.r, p.g, p.b, 1 + (sat > 80 ? 1 : 0)});
        }
    }
    std::vector<RGB> palPortraits      = buildPalette(portSamples0, 256);
    std::vector<RGB> palPortraitsGuard = buildPalette(portSamples1, 256);
    static constexpr int bayer2[2][2] = {{-2, 2}, {3, -1}};
    std::vector<uint8_t> portData;
    portData.reserve(8 * kPortW * kPortH);
    for (int i = 0; i < 8; ++i) {
        const auto& pal = (i >= 4) ? palPortraitsGuard : palPortraits;
        for (int y = 0; y < kPortH; ++y) {
            for (int x = 0; x < kPortW; ++x) {
                const RGBA& p = portImgs[i].at(x, y);
                int d = bayer2[y & 1][x & 1];
                int r = std::clamp(static_cast<int>(p.r) + d, 0, 255);
                int g = std::clamp(static_cast<int>(p.g) + d, 0, 255);
                int b = std::clamp(static_cast<int>(p.b) + d, 0, 255);
                portData.push_back(nearestColor(pal, 0, 256, r, g, b));
            }
        }
    }

    // Terrain textures: 128x128 Badlands Ash + 96x96 Bio-Creep.
    constexpr int kAshSz = 128;
    constexpr int kCreepSz = 96;
    Image ashTile = downscaleOpaque(imgTerrain, kAshSz, kAshSz, true);
    Image creepTile = downscaleOpaque(imgCreep, kCreepSz, kCreepSz, true);

    for (auto& p : ashTile.px) {
        p.r = static_cast<uint8_t>((p.r * 86) / 100);
        p.g = static_cast<uint8_t>((p.g * 84) / 100);
        p.b = static_cast<uint8_t>((p.b * 82) / 100);
    }
    for (auto& p : creepTile.px) {
        p.r = static_cast<uint8_t>((p.r * 66) / 100);
        p.g = static_cast<uint8_t>((p.g * 62) / 100);
        p.b = static_cast<uint8_t>((p.b * 78) / 100);
    }

    std::vector<WeightedSample> ashSamples, creepSamples;
    for (const auto& p : ashTile.px) ashSamples.push_back({p.r, p.g, p.b, 1});
    for (const auto& p : creepTile.px) creepSamples.push_back({p.r, p.g, p.b, 1});
    std::vector<RGB> palAsh = buildPalette(ashSamples, 128);
    std::vector<RGB> palCreep = buildPalette(creepSamples, 128);
    std::vector<RGB> palTerrain(256);
    for (int i = 0; i < 128; ++i) palTerrain[i] = palAsh[i];
    for (int i = 0; i < 128; ++i) palTerrain[128 + i] = palCreep[i];

    std::vector<uint8_t> ashData(kAshSz * kAshSz);
    for (int y = 0; y < kAshSz; ++y) {
        for (int x = 0; x < kAshSz; ++x) {
            const RGBA& p = ashTile.at(x, y);
            int d = bayer2[y & 1][x & 1];
            ashData[y * kAshSz + x] = nearestColor(
                palTerrain, 0, 128,
                std::clamp(static_cast<int>(p.r) + d, 0, 255),
                std::clamp(static_cast<int>(p.g) + d, 0, 255),
                std::clamp(static_cast<int>(p.b) + d, 0, 255));
        }
    }
    std::vector<uint8_t> creepData(kCreepSz * kCreepSz);
    for (int y = 0; y < kCreepSz; ++y) {
        for (int x = 0; x < kCreepSz; ++x) {
            const RGBA& p = creepTile.at(x, y);
            int d = bayer2[y & 1][x & 1];
            creepData[y * kCreepSz + x] = nearestColor(
                palTerrain, 128, 128,
                std::clamp(static_cast<int>(p.r) + d, 0, 255),
                std::clamp(static_cast<int>(p.g) + d, 0, 255),
                std::clamp(static_cast<int>(p.b) + d, 0, 255));
        }
    }

    // Emit apps/iron_crusade/src/iron_crusade_atlas.h
    FILE* hf = std::fopen(outHeaderPath, "wb");
    if (!hf) {
        std::fprintf(stderr, "ERROR: Cannot open %s for writing\n", outHeaderPath);
        return 1;
    }
    std::fprintf(hf, "#pragma once\n");
    std::fprintf(hf, "// Auto-generated by apps/iron_crusade/tools/bake_atlas.cpp -- DO NOT EDIT BY HAND.\n");
    std::fprintf(hf, "// Clean-room 1998 pre-rendered 3D isometric sprite, terrain & HUD portrait atlas\n");
    std::fprintf(hf, "// for Iron Crusade: Sector 40K (Iron Crusade + Solar Guard + Chitin Swarm).\n\n");
    std::fprintf(hf, "#include <stdint.h>\n\n");
    std::fprintf(hf, "namespace iron_crusade {\nnamespace atlas {\n\n");
    std::fprintf(hf, "enum SpriteId : uint8_t {\n");
    for (size_t i = 0; i < sprites.size(); ++i) {
        std::fprintf(hf, "    %s = %zu,\n", sprites[i].name, i);
    }
    std::fprintf(hf, "    kSprCount = %zu\n};\n\n", sprites.size());

    std::fprintf(hf, "enum PortraitId : uint8_t {\n");
    std::fprintf(hf, "    kPortTrooper = 0,\n    kPortDreadMech = 1,\n");
    std::fprintf(hf, "    kPortServitor = 2,\n    kPortSwarm = 3,\n");
    std::fprintf(hf, "    kPortGuardSgt = 4,\n    kPortOfficer = 5,\n");
    std::fprintf(hf, "    kPortTankCmdr = 6,\n    kPortArtillery = 7,\n");
    std::fprintf(hf, "    kPortCount = 8\n};\n\n");

    std::fprintf(hf, "inline constexpr int kPortW = %d;\n", kPortW);
    std::fprintf(hf, "inline constexpr int kPortH = %d;\n", kPortH);
    std::fprintf(hf, "inline constexpr int kAshSz = %d;\n", kAshSz);
    std::fprintf(hf, "inline constexpr int kCreepSz = %d;\n\n", kCreepSz);

    std::fprintf(hf, "struct SpriteMeta {\n");
    std::fprintf(hf, "    uint16_t w;\n    uint16_t h;\n");
    std::fprintf(hf, "    uint16_t footX;\n    uint16_t footY;\n");
    std::fprintf(hf, "    uint32_t rleOffset;\n");
    std::fprintf(hf, "    uint8_t palGroup; // 0=kPalSprites, 1=kPalGuard\n};\n\n");

    std::fprintf(hf, "inline constexpr SpriteMeta kSprites[kSprCount] = {\n");
    for (size_t i = 0; i < sprMeta.size(); ++i) {
        const auto& m = sprMeta[i];
        std::fprintf(hf, "    {%u, %u, %u, %u, %uu, %u}, // %s\n",
                     m.w, m.h, m.footX, m.footY, m.offset, m.palGroup, sprites[i].name);
    }
    std::fprintf(hf, "};\n\n");

    writePaletteArray(hf, "kPalSprites", palSprites);
    writePaletteArray(hf, "kPalGuard", palGuard);
    writePaletteArray(hf, "kPalPortraits", palPortraits);
    writePaletteArray(hf, "kPalPortraitsGuard", palPortraitsGuard);
    writePaletteArray(hf, "kPalTerrain", palTerrain);
    writeHexArray(hf, "uint8_t", "kSpriteRle", sprRle);
    writeHexArray(hf, "uint8_t", "kPortraits", portData);
    writeHexArray(hf, "uint8_t", "kAshTex", ashData);
    writeHexArray(hf, "uint8_t", "kCreepTex", creepData);

    std::fprintf(hf, "} // namespace atlas\n} // namespace iron_crusade\n");
    std::fclose(hf);

    // Emit Solar Guard + Combined visual contact sheet PNG directly from RLE atlas!
    constexpr int pvW = 760, pvH = 440;
    std::vector<uint8_t> pv(pvW * pvH * 3, 0);
    auto setPv = [&](int x, int y, uint8_t r, uint8_t g, uint8_t b) {
        if (x < 0 || y < 0 || x >= pvW || y >= pvH) return;
        size_t o = (static_cast<size_t>(y) * pvW + x) * 3;
        pv[o + 0] = r; pv[o + 1] = g; pv[o + 2] = b;
    };
    auto blendShadow = [&](int cx, int cy, int rx, int ry) {
        for (int dy = -ry; dy <= ry; ++dy) {
            for (int dx = -rx; dx <= rx; ++dx) {
                if (dx * dx * ry * ry + dy * dy * rx * rx > rx * rx * ry * ry) continue;
                int px = cx + dx, py = cy + dy;
                if (px < 0 || py < 0 || px >= pvW || py >= pvH) continue;
                size_t o = (static_cast<size_t>(py) * pvW + px) * 3;
                pv[o + 0] = pv[o + 0] / 2;
                pv[o + 1] = pv[o + 1] / 2;
                pv[o + 2] = pv[o + 2] / 2;
            }
        }
    };
    for (int y = 0; y < pvH; ++y) {
        for (int x = 0; x < pvW; ++x) {
            if (y >= 340) {
                setPv(x, y, 22, 26, 32);
            } else {
                uint8_t idx = ashData[(y % kAshSz) * kAshSz + (x % kAshSz)];
                setPv(x, y, palTerrain[idx].r, palTerrain[idx].g, palTerrain[idx].b);
            }
        }
    }
    auto blitRle = [&](int id, int footX, int footY, bool flipX = false) {
        const auto& m = sprMeta[id];
        const auto& pal = (m.palGroup == 1) ? palGuard : palSprites;
        blendShadow(footX, footY, m.w * 38 / 100, std::max(5, m.h * 16 / 100));
        int x0 = footX - m.footX;
        int y0 = footY - m.footY;
        const uint8_t* p = sprRle.data() + m.offset;
        for (int row = 0; row < m.h; ++row) {
            int col = 0;
            while (*p != 0xFFu) {
                col += *p++;
                int len = *p++;
                for (int k = 0; k < len; ++k) {
                    uint8_t ci = *p++;
                    int dx = flipX ? (x0 + (m.w - 1 - (col + k))) : (x0 + col + k);
                    setPv(dx, y0 + row, pal[ci].r, pal[ci].g, pal[ci].b);
                }
                col += len;
            }
            ++p;
        }
    };

    // Row 1: Solar Guard Buildings alongside Iron Crusade Bastion for scale check
    blitRle(21, 90,  110); // Guard Bunker
    blitRle(22, 210, 110); // Motor Pool
    blitRle(23, 315, 105); // Field Bunker
    blitRle(0,  440, 110); // Iron Crusade Bastion (scale compare)
    blitRle(3,  580, 110); // Hive Spire (scale compare)
    // Row 2: Solar Guard Units (SE & NE pairs)
    blitRle(24, 55,  220); // Guard Rifle SE
    blitRle(25, 105, 220); // Guard Rifle NE
    blitRle(26, 165, 220); // Officer SE
    blitRle(27, 220, 220); // Officer NE
    blitRle(28, 305, 225); // Battle Tank SE
    blitRle(29, 390, 225); // Battle Tank NE
    blitRle(30, 480, 225); // Artillery SE
    blitRle(31, 570, 225); // Artillery NE
    // Row 3: Flipped SW facing + Iron Trooper/Dread-Mech scale compare
    blitRle(7,  60,  305);        // Trooper SE
    blitRle(11, 130, 310);        // Dread-Mech SE
    blitRle(24, 210, 305, true);  // Guard Rifle SW
    blitRle(26, 270, 305, true);  // Officer SW
    blitRle(28, 360, 310, true);  // Battle Tank SW
    blitRle(30, 455, 310, true);  // Artillery SW
    blitRle(19, 575, 312, true);  // Siege Behemoth SW
    // Bottom strip: 4 NEW Solar Guard HUD Portraits
    for (int i = 0; i < 4; ++i) {
        int px0 = 24 + i * 184;
        int py0 = 356;
        for (int y = 0; y < kPortH; ++y) {
            for (int x = 0; x < kPortW; ++x) {
                uint8_t ci = portData[(4 + i) * kPortW * kPortH + y * kPortW + x];
                setPv(px0 + x, py0 + y, palPortraitsGuard[ci].r, palPortraitsGuard[ci].g, palPortraitsGuard[ci].b);
            }
        }
    }

    stbi_write_png(outPreviewPath, pvW, pvH, 3, pv.data(), pvW * 3);

    size_t totalBytes = sprRle.size() + portData.size() + ashData.size() + creepData.size() + 5 * 256 * 4;
    std::printf("ATLAS_BAKED_OK: sprites=32 rle=%zu B, portraits=8 (%zu B), ash=%zu B, creep=%zu B, total=%.1f KB\n",
                sprRle.size(), portData.size(), ashData.size(), creepData.size(),
                static_cast<double>(totalBytes) / 1024.0);
    return 0;
}
