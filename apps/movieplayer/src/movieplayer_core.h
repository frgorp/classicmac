#pragma once

#include "../../macpaint/src/macpaint_core.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace movieplayer_app {

enum class ClipKind : int {
    BoingGlobe = 0,
    PlasmaWave = 1,
    StarfieldWarp = 2,
    Count
};

enum class Quality : int {
    Normal = 0,
    High = 1,
    Best = 2,
};

inline const char* clipTitle(ClipKind k) {
    switch (k) {
        case ClipKind::BoingGlobe:    return "BOING GLOBE.MOV";
        case ClipKind::PlasmaWave:    return "PLASMA WAVE.MOV";
        case ClipKind::StarfieldWarp: return "STARFIELD WARP.MOV";
        default:                      return "BOING GLOBE.MOV";
    }
}

inline const char* qualityLabel(Quality q) {
    switch (q) {
        case Quality::Normal: return "NORMAL";
        case Quality::High:   return "HIGH";
        case Quality::Best:   return "BEST";
        default:              return "BEST";
    }
}

class MoviePlayerEngine {
public:
    static constexpr int kVideoW = 448;
    static constexpr int kVideoH = 264;
    static constexpr int kTotalFrames = 120;
    static constexpr int kFps = 24;
    static constexpr int kWinW = 480;
    static constexpr int kWinH = 398;

    MoviePlayerEngine() = default;

    ClipKind clip() const { return clip_; }
    void setClip(ClipKind c) { clip_ = c; }
    Quality quality() const { return quality_; }
    void setQuality(Quality q) { quality_ = q; }
    bool isPlaying() const { return playing_; }
    void setPlaying(bool p) { playing_ = p; }
    void togglePlay() { playing_ = !playing_; }
    bool loop() const { return loop_; }
    void setLoop(bool l) { loop_ = l; }
    void toggleLoop() { loop_ = !loop_; }
    int frame() const { return frame_; }
    int totalFrames() const { return kTotalFrames; }

    void setFrame(int f) {
        if (loop_) {
            frame_ = ((f % kTotalFrames) + kTotalFrames) % kTotalFrames;
        } else {
            frame_ = std::clamp(f, 0, kTotalFrames - 1);
        }
    }

    void stepForward() { setFrame(frame_ + 1); }
    void stepBack() { setFrame(frame_ - 1); }

    void seekFraction(double frac) {
        frac = std::clamp(frac, 0.0, 1.0);
        setFrame(static_cast<int>(std::lround(frac * (kTotalFrames - 1))));
    }

    void advanceFrame() {
        if (!playing_) return;
        if (frame_ + 1 >= kTotalFrames) {
            if (loop_) frame_ = 0;
            else { frame_ = kTotalFrames - 1; playing_ = false; }
        } else {
            ++frame_;
        }
    }

    void populateDemoState() {
        clip_ = ClipKind::BoingGlobe;
        quality_ = Quality::Best;
        playing_ = true;
        loop_ = true;
        frame_ = 38; // Dynamic airborne arc with vivid rotated checkered globe!
    }

    // Procedural clean-room RGB24 video frame generator
    void renderVideoFrame(std::vector<uint8_t>& outRGB, int& outW, int& outH) const {
        outW = kVideoW;
        outH = kVideoH;
        outRGB.assign(static_cast<size_t>(kVideoW * kVideoH * 3), 0u);
        int step = (quality_ == Quality::Normal) ? 2 : 1;
        double t = static_cast<double>(frame_) / static_cast<double>(kTotalFrames);
        double ang = t * 6.28318530718;

        auto put = [&](int x, int y, uint8_t r, uint8_t g, uint8_t b) {
            for (int dy = 0; dy < step && y + dy < kVideoH; ++dy) {
                for (int dx = 0; dx < step && x + dx < kVideoW; ++dx) {
                    size_t o = static_cast<size_t>(((y + dy) * kVideoW + (x + dx)) * 3);
                    outRGB[o + 0] = r; outRGB[o + 1] = g; outRGB[o + 2] = b;
                }
            }
        };

        if (clip_ == ClipKind::BoingGlobe) {
            // Classic sunlit studio room + perspective magenta/slate floor grid + 3D checkered Boing globe!
            double bx = kVideoW * 0.5 + std::sin(ang) * 92.0;
            double bounce = std::fabs(std::sin(ang * 2.0));
            double by = 178.0 - bounce * 76.0;
            double rad = 64.0;
            double spin = ang * 2.0;
            double shadowScale = 1.0 - bounce * 0.35;

            for (int y = 0; y < kVideoH; y += step) {
                for (int x = 0; x < kVideoW; x += step) {
                    // Subtle backdrop wall gradient & perspective grid
                    uint8_t rr = 0, gg = 0, bb = 0;
                    if (y < 188) {
                        double gy = y / 188.0;
                        rr = static_cast<uint8_t>(26 + gy * 28);
                        gg = static_cast<uint8_t>(30 + gy * 34);
                        bb = static_cast<uint8_t>(52 + gy * 56);
                        if ((x % 32 == 0) || (y % 28 == 0)) {
                            rr = static_cast<uint8_t>(std::min(255, rr + 48));
                            gg = static_cast<uint8_t>(std::min(255, gg + 18));
                            bb = static_cast<uint8_t>(std::min(255, bb + 72));
                        }
                    } else {
                        double fy = (y - 188.0) / (kVideoH - 188.0);
                        int gx = static_cast<int>(std::floor((x - kVideoW * 0.5) / (0.35 + fy * 1.15) / 28.0));
                        int gz = static_cast<int>(std::floor(fy * 6.0));
                        bool light = ((gx + gz) & 1) == 0;
                        rr = light ? static_cast<uint8_t>(96 + fy * 34) : static_cast<uint8_t>(42 + fy * 20);
                        gg = light ? static_cast<uint8_t>(56 + fy * 24) : static_cast<uint8_t>(26 + fy * 14);
                        bb = light ? static_cast<uint8_t>(118 + fy * 32) : static_cast<uint8_t>(68 + fy * 24);
                        // Soft elliptical shadow under bouncing globe
                        double sdx = (x - (bx + 18.0)) / (rad * 1.05 * shadowScale);
                        double sdy = (y - 222.0) / (18.0 * shadowScale);
                        if (sdx * sdx + sdy * sdy < 1.0) {
                            rr = static_cast<uint8_t>(rr * 0.35);
                            gg = static_cast<uint8_t>(gg * 0.35);
                            bb = static_cast<uint8_t>(bb * 0.42);
                        }
                    }

                    // Ray-sphere intersection for 3D specular checkered globe
                    double dx = x - bx, dy = y - by;
                    double d2 = dx * dx + dy * dy;
                    if (d2 <= rad * rad) {
                        double nz = std::sqrt(std::max(0.0, 1.0 - d2 / (rad * rad)));
                        double nx = dx / rad;
                        double ny = dy / rad;
                        // Tilt spin axis slightly for classic diagonal roll
                        double tx = nx * 0.94 - ny * 0.34;
                        double ty = nx * 0.34 + ny * 0.94;
                        double tz = nz;
                        double lon = std::atan2(tx, tz) + spin;
                        double lat = std::asin(std::clamp(ty, -1.0, 1.0));
                        int u = static_cast<int>(std::floor((lon / 3.14159265359 + 2.0) * 4.0));
                        int v = static_cast<int>(std::floor((lat / 3.14159265359 + 0.5) * 6.0));
                        bool coral = ((u + v) & 1) == 0;
                        double br = coral ? 236.0 : 246.0;
                        double bg = coral ?  54.0 : 244.0;
                        double bgb = coral ?  62.0 : 240.0;
                        // Lambert + Blinn-Phong specular highlight
                        double lx = -0.45, ly = -0.58, lz = 0.68;
                        double diff = std::max(0.16, nx * lx + ny * ly + nz * lz);
                        double hx = lx, hy = ly, hz = lz + 1.0;
                        double hLen = std::sqrt(hx * hx + hy * hy + hz * hz);
                        double spec = std::pow(std::max(0.0, (nx * hx + ny * hy + nz * hz) / hLen),
                                               (quality_ == Quality::Best) ? 28.0 : 18.0);
                        double rim = std::pow(1.0 - nz, 3.0) * 0.28;
                        rr = static_cast<uint8_t>(std::clamp(br * diff + spec * 240.0 + rim * 90.0, 0.0, 255.0));
                        gg = static_cast<uint8_t>(std::clamp(bg * diff + spec * 240.0 + rim * 140.0, 0.0, 255.0));
                        bb = static_cast<uint8_t>(std::clamp(bgb * diff + spec * 240.0 + rim * 220.0, 0.0, 255.0));
                    }
                    put(x, y, rr, gg, bb);
                }
            }
        } else if (clip_ == ClipKind::PlasmaWave) {
            for (int y = 0; y < kVideoH; y += step) {
                for (int x = 0; x < kVideoW; x += step) {
                    double fx = x / 42.0, fy = y / 38.0;
                    double v = std::sin(fx + ang * 2.0)
                             + std::sin(fy - ang)
                             + std::sin((fx + fy) * 0.7 + ang)
                             + std::sin(std::sqrt((fx - 5.3) * (fx - 5.3) + (fy - 3.4) * (fy - 3.4)) - ang * 2.0);
                    v *= 0.25;
                    uint8_t rr = static_cast<uint8_t>(128 + 127 * std::sin(v * 3.14159 + 0.0));
                    uint8_t gg = static_cast<uint8_t>(128 + 127 * std::sin(v * 3.14159 + 2.094));
                    uint8_t bb = static_cast<uint8_t>(128 + 127 * std::sin(v * 3.14159 + 4.188));
                    put(x, y, rr, gg, bb);
                }
            }
        } else {
            // Starfield Warp
            for (int y = 0; y < kVideoH; ++y) {
                for (int x = 0; x < kVideoW; ++x) {
                    size_t o = static_cast<size_t>((y * kVideoW + x) * 3);
                    outRGB[o + 0] = 6; outRGB[o + 1] = 10; outRGB[o + 2] = 24;
                }
            }
            uint32_t seed = 0x51A7F00Du;
            for (int s = 0; s < 140; ++s) {
                seed = seed * 1664525u + 1013904223u;
                double sx = (static_cast<double>(seed & 0xFFFFu) / 32768.0 - 1.0) * 1.4;
                seed = seed * 1664525u + 1013904223u;
                double sy = (static_cast<double>(seed & 0xFFFFu) / 32768.0 - 1.0) * 1.0;
                seed = seed * 1664525u + 1013904223u;
                double z0 = static_cast<double>(seed & 0xFFFFu) / 65536.0;
                double z = std::fmod(z0 + (1.0 - t), 1.0);
                if (z < 0.06) z = 0.06;
                int px = static_cast<int>(kVideoW * 0.5 + sx / z * 120.0);
                int py = static_cast<int>(kVideoH * 0.5 + sy / z * 110.0);
                int px0 = static_cast<int>(kVideoW * 0.5 + sx / (z + 0.06) * 120.0);
                int py0 = static_cast<int>(kVideoH * 0.5 + sy / (z + 0.06) * 110.0);
                uint8_t bright = static_cast<uint8_t>(std::clamp((1.0 - z) * 255.0, 60.0, 255.0));
                int steps = std::max(1, std::max(std::abs(px - px0), std::abs(py - py0)));
                for (int k = 0; k <= steps; ++k) {
                    int lx = px0 + (px - px0) * k / steps;
                    int ly = py0 + (py - py0) * k / steps;
                    if (lx >= 0 && ly >= 0 && lx < kVideoW && ly < kVideoH) {
                        uint8_t c = static_cast<uint8_t>(bright * k / steps);
                        size_t o = static_cast<size_t>((ly * kVideoW + lx) * 3);
                        outRGB[o + 0] = std::max(outRGB[o + 0], static_cast<uint8_t>(c * 0.78));
                        outRGB[o + 1] = std::max(outRGB[o + 1], static_cast<uint8_t>(c * 0.92));
                        outRGB[o + 2] = std::max(outRGB[o + 2], c);
                    }
                }
            }
        }
    }

    // Full QuickTime 2.5 MoviePlayer window UI (RGBA32)
    void renderUI(std::vector<uint8_t>& outRGBA, int& outW, int& outH) const {
        outW = kWinW;
        outH = kWinH;
        outRGBA.assign(static_cast<size_t>(outW * outH * 4), 255u);
        auto put = [&](int x, int y, uint8_t r, uint8_t g, uint8_t b) {
            if (x < 0 || y < 0 || x >= outW || y >= outH) return;
            size_t o = static_cast<size_t>((y * outW + x) * 4);
            outRGBA[o + 0] = r; outRGBA[o + 1] = g; outRGBA[o + 2] = b; outRGBA[o + 3] = 255;
        };
        auto fillR = [&](int x, int y, int rw, int rh, uint8_t r, uint8_t g, uint8_t b) {
            for (int yy = y; yy < y + rh; ++yy)
                for (int xx = x; xx < x + rw; ++xx) put(xx, yy, r, g, b);
        };
        auto frameR = [&](int x, int y, int rw, int rh, uint8_t r, uint8_t g, uint8_t b) {
            fillR(x, y, rw, 1, r, g, b);
            fillR(x, y + rh - 1, rw, 1, r, g, b);
            fillR(x, y, 1, rh, r, g, b);
            fillR(x + rw - 1, y, 1, rh, r, g, b);
        };
        auto drawTxt = [&](int x, int y, const std::string& s, uint8_t r, uint8_t g, uint8_t b) {
            int cx = x;
            for (char c : s) {
                const uint8_t* g5 = macpaint_app::detail::glyph5x7(c);
                for (int row = 0; row < 7; ++row) {
                    for (int col = 0; col < 5; ++col) {
                        if ((g5[row] >> (4 - col)) & 1u) put(cx + col, y + row, r, g, b);
                    }
                }
                cx += 6;
            }
        };

        // Menu bar & Platinum striped title bar
        fillR(0, 0, outW, 20, 240, 240, 240);
        fillR(0, 19, outW, 1, 0, 0, 0);
        drawTxt(14, 6, "FILE  EDIT  MOVIE  QUALITY  HELP", 0, 0, 0);

        fillR(0, 20, outW, 20, 232, 232, 238);
        for (int s = 0; s < 6; ++s) fillR(6, 24 + s * 2, outW - 12, 1, 130, 130, 140);
        fillR(8, 24, 12, 12, 255, 255, 255);
        frameR(8, 24, 12, 12, 0, 0, 0);
        std::string title = std::string(clipTitle(clip_)) + " - MOVIEPLAYER 2.5";
        int tw = static_cast<int>(title.size()) * 6 + 16;
        fillR((outW - tw) / 2, 22, tw, 16, 232, 232, 238);
        drawTxt((outW - tw) / 2 + 8, 26, title, 0, 0, 0);
        fillR(0, 39, outW, 1, 0, 0, 0);

        // Backdrop & video frame
        fillR(0, 40, outW, outH - 40, 188, 192, 204);
        int vx = 16, vy = 52;
        frameR(vx - 2, vy - 2, kVideoW + 4, kVideoH + 4, 40, 40, 50);
        frameR(vx - 1, vy - 1, kVideoW + 2, kVideoH + 2, 0, 0, 0);
        std::vector<uint8_t> rgb;
        int vw = 0, vh = 0;
        renderVideoFrame(rgb, vw, vh);
        for (int y = 0; y < vh; ++y) {
            for (int x = 0; x < vw; ++x) {
                size_t o = static_cast<size_t>((y * vw + x) * 3);
                put(vx + x, vy + y, rgb[o + 0], rgb[o + 1], rgb[o + 2]);
            }
        }

        // Authentic QuickTime 2.5 controller bar
        int cy = vy + kVideoH + 8;
        fillR(vx, cy, kVideoW, 28, 220, 222, 230);
        fillR(vx + 1, cy + 1, kVideoW - 2, 1, 250, 250, 255);
        frameR(vx, cy, kVideoW, 28, 0, 0, 0);

        // Play / Pause button
        fillR(vx + 4, cy + 4, 24, 20, 238, 240, 246);
        frameR(vx + 4, cy + 4, 24, 20, 0, 0, 0);
        if (playing_) {
            fillR(vx + 11, cy + 8, 4, 12, 0, 0, 0);
            fillR(vx + 18, cy + 8, 4, 12, 0, 0, 0);
        } else {
            for (int k = 0; k < 7; ++k) fillR(vx + 12 + k, cy + 8 + k, 1, 13 - k * 2, 0, 0, 0);
        }

        // Scrubber timeline track + progress + diamond thumb
        int sx0 = vx + 36, sx1 = vx + kVideoW - 58, sy = cy + 10;
        fillR(sx0, sy, sx1 - sx0, 8, 120, 124, 136);
        frameR(sx0, sy, sx1 - sx0, 8, 0, 0, 0);
        double frac = static_cast<double>(frame_) / std::max(1, kTotalFrames - 1);
        int tx = sx0 + static_cast<int>(std::lround(frac * (sx1 - sx0 - 10)));
        fillR(sx0 + 1, sy + 1, std::max(0, tx - sx0), 6, 48, 118, 214);
        fillR(tx, sy - 2, 10, 12, 248, 248, 252);
        frameR(tx, sy - 2, 10, 12, 0, 0, 0);

        // Step Back & Step Forward buttons
        fillR(vx + kVideoW - 50, cy + 4, 21, 20, 238, 240, 246);
        frameR(vx + kVideoW - 50, cy + 4, 21, 20, 0, 0, 0);
        drawTxt(vx + kVideoW - 43, cy + 10, "-", 0, 0, 0);
        fillR(vx + kVideoW - 25, cy + 4, 21, 20, 238, 240, 246);
        frameR(vx + kVideoW - 25, cy + 4, 21, 20, 0, 0, 0);
        drawTxt(vx + kVideoW - 18, cy + 10, "+", 0, 0, 0);

        // Lower strip: Clip selector tabs + Loop + Quality + Timecode
        int ly = cy + 36;
        const char* tabNames[3] = {"1:BOING", "2:PLASMA", "3:WARP"};
        for (int i = 0; i < 3; ++i) {
            bool active = (static_cast<int>(clip_) == i);
            int bx = vx + i * 74;
            fillR(bx, ly, 68, 22, active ? 42 : 232, active ? 82 : 234, active ? 176 : 240);
            frameR(bx, ly, 68, 22, 0, 0, 0);
            drawTxt(bx + 8, ly + 7, tabNames[i], active ? 255 : 0, active ? 255 : 0, active ? 255 : 0);
        }
        // Loop badge
        int lx = vx + 228;
        fillR(lx, ly, 52, 22, loop_ ? 46 : 232, loop_ ? 158 : 234, loop_ ? 82 : 240);
        frameR(lx, ly, 52, 22, 0, 0, 0);
        drawTxt(lx + 14, ly + 7, "LOOP", loop_ ? 255 : 0, loop_ ? 255 : 0, loop_ ? 255 : 0);
        // Quality badge
        int qx = vx + 286;
        fillR(qx, ly, 58, 22, 232, 234, 240);
        frameR(qx, ly, 58, 22, 0, 0, 0);
        drawTxt(qx + 10, ly + 7, qualityLabel(quality_), 0, 0, 0);
        // Timecode readout
        int sec = frame_ / kFps;
        int sub = frame_ % kFps;
        char tc[32];
        std::snprintf(tc, sizeof(tc), "%02d:%02d.%02d", sec / 60, sec % 60, sub);
        drawTxt(vx + 362, ly + 7, std::string(tc) + " (" + std::to_string(frame_) + ")", 0, 0, 0);
    }

    bool handleUIClick(int ux, int uy) {
        int vx = 16, vy = 52;
        int cy = vy + kVideoH + 8;
        if (uy >= cy && uy < cy + 28) {
            if (ux >= vx + 4 && ux < vx + 28) { togglePlay(); return true; }
            int sx0 = vx + 36, sx1 = vx + kVideoW - 58;
            if (ux >= sx0 && ux <= sx1) {
                seekFraction(static_cast<double>(ux - sx0) / std::max(1, sx1 - sx0));
                return true;
            }
            if (ux >= vx + kVideoW - 50 && ux < vx + kVideoW - 29) { stepBack(); return true; }
            if (ux >= vx + kVideoW - 25 && ux < vx + kVideoW - 4)  { stepForward(); return true; }
        }
        int ly = cy + 36;
        if (uy >= ly && uy < ly + 22) {
            for (int i = 0; i < 3; ++i) {
                int bx = vx + i * 74;
                if (ux >= bx && ux < bx + 68) { clip_ = static_cast<ClipKind>(i); return true; }
            }
            if (ux >= vx + 228 && ux < vx + 280) { toggleLoop(); return true; }
            if (ux >= vx + 286 && ux < vx + 344) {
                quality_ = static_cast<Quality>((static_cast<int>(quality_) + 1) % 3);
                return true;
            }
        }
        return false;
    }

    bool exportUIScreenshotPNG(const std::string& path) const {
        std::vector<uint8_t> rgba;
        int uw = 0, uh = 0;
        renderUI(rgba, uw, uh);
        std::vector<uint8_t> rgb(static_cast<size_t>(uw * uh * 3));
        for (int i = 0; i < uw * uh; ++i) {
            rgb[static_cast<size_t>(i * 3 + 0)] = rgba[static_cast<size_t>(i * 4 + 0)];
            rgb[static_cast<size_t>(i * 3 + 1)] = rgba[static_cast<size_t>(i * 4 + 1)];
            rgb[static_cast<size_t>(i * 3 + 2)] = rgba[static_cast<size_t>(i * 4 + 2)];
        }
        return macpaint_app::detail::writePngRGB(path, rgb.data(), uw, uh);
    }

private:
    ClipKind clip_ = ClipKind::BoingGlobe;
    Quality quality_ = Quality::Best;
    bool playing_ = true;
    bool loop_ = true;
    int frame_ = 0;
};

} // namespace movieplayer_app
