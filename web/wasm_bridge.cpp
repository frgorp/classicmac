#include "memory.h"
#include "m68k.h"
#include "quickdraw.h"
#include "toolbox.h"
#include "mac_desktop.h"
#include "mac_audio.h"
#include "sdl_app.h"

#include <emscripten/emscripten.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace mac {
namespace {

void getWasmPhosphorColors(PhosphorMode m, uint8_t& wr, uint8_t& wg, uint8_t& wb,
                           uint8_t& br, uint8_t& bg, uint8_t& bb) {
    switch (m) {
        case PhosphorMode::PureBW:
            wr = 255; wg = 255; wb = 255; br = 0; bg = 0; bb = 0; break;
        case PhosphorMode::WarmPaper:
            wr = 247; wg = 243; wb = 230; br = 24; bg = 22; bb = 18; break;
        case PhosphorMode::ClassicCRT:
        default:
            wr = 236; wg = 242; wb = 248; br = 18; bg = 22; bb = 28; break;
    }
}

const MacCursor* resolveWasmCursor(const MacDesktop& desktop, const Toolbox& tb,
                                   const PPCColorCursor** outColorCursor) {
    if (outColorCursor) *outColorCursor = nullptr;
    if (desktop.isBooting() || desktop.isCursorHidden()) return nullptr;
    if (desktop.isRunningPPCApp()) {
        if (const PPCColorCursor* cc = desktop.ppcToolbox().activeColorCursor()) {
            if (outColorCursor) *outColorCursor = cc;
        }
        if (const MacCursor* custom = desktop.ppcToolbox().activeCustomCursor()) return custom;
        if (const MacCursor* custom = desktop.activeCustomCursor()) return custom;
        if (desktop.ppcToolbox().isOverSelectableText()) {
            return &QuickDraw::standardCursor(CURSOR_IBEAM);
        }
        return &QuickDraw::standardCursor(CURSOR_ARROW);
    }
    if (const MacCursor* custom = desktop.activeCustomCursor()) return custom;
    CursorType ct = desktop.activeCursor();
    if (ct == CURSOR_ARROW) {
        bool webContext = tb.isAppRunning();
        if (!webContext) {
            if (const DeskWindow* aw = desktop.activeWindow()) {
                webContext = (!aw->shaded && aw->kind == DeskWinKind::WebBrowser);
            }
        }
        if (webContext && tb.webEngine().isOverSelectableText()) {
            return &QuickDraw::standardCursor(CURSOR_IBEAM);
        }
    }
    return &QuickDraw::standardCursor(ct);
}

void buildWasmRGBAFramebuffer(const Memory& mem, const QuickDraw& qd, PhosphorMode phosphor,
                              const MacCursor* cursor, MacPoint cursorPos,
                              std::vector<uint32_t>& outRGBA,
                              const PPCColorCursor* colorCursor) {
    const int sw = static_cast<int>(mem.screenWidth());
    const int sh = static_cast<int>(mem.screenHeight());
    const int rowBytes = static_cast<int>(mem.screenRowBytes());
    outRGBA.resize(static_cast<size_t>(sw) * static_cast<size_t>(sh));

    if (mem.indexedColorMode()) {
        qd.renderIndexedToRGBA(outRGBA.data());
    } else if (qd.colorMode()) {
        const uint8_t* cfb = qd.colorFramebuffer();
        if (cfb) {
            const size_t n = static_cast<size_t>(sw) * static_cast<size_t>(sh);
            uint32_t* dst = outRGBA.data();
            size_t i = 0;
            for (; i + 4u <= n; i += 4u) {
                dst[0] = detail::packRGBA(cfb[0], cfb[1], cfb[2]);
                dst[1] = detail::packRGBA(cfb[3], cfb[4], cfb[5]);
                dst[2] = detail::packRGBA(cfb[6], cfb[7], cfb[8]);
                dst[3] = detail::packRGBA(cfb[9], cfb[10], cfb[11]);
                dst += 4;
                cfb += 12;
            }
            for (; i < n; ++i) {
                *dst++ = detail::packRGBA(cfb[0], cfb[1], cfb[2]);
                cfb += 3;
            }
        } else {
            std::fill(outRGBA.begin(), outRGBA.end(), detail::packRGBA(255, 255, 255));
        }
    } else {
        uint8_t wr, wg, wb, br, bg, bb;
        getWasmPhosphorColors(phosphor, wr, wg, wb, br, bg, bb);
        const uint32_t whitePx = detail::packRGBA(wr, wg, wb);
        const uint32_t blackPx = detail::packRGBA(br, bg, bb);
        const uint8_t* fb = mem.framebuffer();
        const int fullBytes = sw >> 3;
        for (int y = 0; y < sh; ++y) {
            const uint8_t* srcRow = fb + static_cast<size_t>(y) * static_cast<size_t>(rowBytes);
            uint32_t* dstRow = outRGBA.data() + static_cast<size_t>(y) * static_cast<size_t>(sw);
            for (int bx = 0; bx < fullBytes; ++bx) {
                const uint8_t b = srcRow[bx];
                uint32_t* p = dstRow + (bx << 3);
                p[0] = (b & 0x80u) ? blackPx : whitePx;
                p[1] = (b & 0x40u) ? blackPx : whitePx;
                p[2] = (b & 0x20u) ? blackPx : whitePx;
                p[3] = (b & 0x10u) ? blackPx : whitePx;
                p[4] = (b & 0x08u) ? blackPx : whitePx;
                p[5] = (b & 0x04u) ? blackPx : whitePx;
                p[6] = (b & 0x02u) ? blackPx : whitePx;
                p[7] = (b & 0x01u) ? blackPx : whitePx;
            }
            for (int x = fullBytes << 3; x < sw; ++x) {
                const bool black = (srcRow[x >> 3] & (0x80u >> (x & 7))) != 0;
                dstRow[x] = black ? blackPx : whitePx;
            }
        }
    }

    if (colorCursor) {
        const int baseX = cursorPos.h - colorCursor->hotH;
        const int baseY = cursorPos.v - colorCursor->hotV;
        for (int r = 0; r < 16; ++r) {
            const int gy = baseY + r;
            if (gy < 0 || gy >= sh) continue;
            uint32_t* dstRow = outRGBA.data() + static_cast<size_t>(gy) * static_cast<size_t>(sw);
            for (int c = 0; c < 16; ++c) {
                const int gx = baseX + c;
                if (gx < 0 || gx >= sw) continue;
                const uint32_t px = colorCursor->rgba[static_cast<size_t>(r * 16 + c)];
                if ((px & 0xFF000000u) == 0u) continue;
                dstRow[gx] = detail::packRGBA(
                    static_cast<uint8_t>((px >> 16) & 0xFFu),
                    static_cast<uint8_t>((px >> 8) & 0xFFu),
                    static_cast<uint8_t>(px & 0xFFu));
            }
        }
    } else if (cursor) {
        const uint32_t blackPx = detail::packRGBA(0, 0, 0);
        const uint32_t whitePx = detail::packRGBA(255, 255, 255);
        const int baseX = cursorPos.h - cursor->hotH;
        const int baseY = cursorPos.v - cursor->hotV;
        for (int r = 0; r < 16; ++r) {
            const int gy = baseY + r;
            if (gy < 0 || gy >= sh) continue;
            const uint16_t dRow = cursor->data[r];
            const uint16_t mRow = cursor->mask[r];
            uint32_t* dstRow = outRGBA.data() + static_cast<size_t>(gy) * static_cast<size_t>(sw);
            for (int c = 0; c < 16; ++c) {
                const int gx = baseX + c;
                if (gx < 0 || gx >= sw) continue;
                const uint16_t bit = static_cast<uint16_t>(0x8000u >> c);
                const bool d = (dRow & bit) != 0;
                const bool m = (mRow & bit) != 0;
                if (!m && !d) continue;
                dstRow[gx] = d ? blackPx : whitePx;
            }
        }
    }
}

struct WasmClassicMac {
    Memory mem;
    M68kCPU cpu;
    QuickDraw qd;
    Toolbox tb;
    MacDesktop desktop;
    MacAudio audio;
    CursorFlickerGuard cursorGuard;
    PhosphorMode phosphor = PhosphorMode::ClassicCRT;
    std::vector<uint32_t> rgbaBuf;
    bool softwareCursor = true;
    uint32_t frameSeq = 0;
    bool forceRebuild = true;
    std::array<uint8_t, 16 * 16 * 4> cursorRgba{};
    int cursorHotX = 0;
    int cursorHotY = 0;
    bool cursorVisible = false;
    uint64_t cursorHash = 0;
    uint32_t cursorGen = 1;
    MacPoint lastSoftCursorPos{-9999, -9999};
    uint32_t lastSoftCursorGen = 0;
    const MacCursor* cachedCur = nullptr;
    const PPCColorCursor* cachedColorCur = nullptr;
    std::string clipboardText;
    std::string lastStatus;
    std::string lastActiveApp;
    std::string lastExitedAppName;
    bool singleAppExited = false;
    int lastAlertVolume = 5;
    double mipsWindowStartSec = 0.0;
    uint64_t mipsWindowInsns = 0;
    double liveMips = 0.0;

    WasmClassicMac()
        : cpu(mem), qd(mem), tb(mem, cpu, qd), desktop(mem, cpu, qd, tb) {
        audio.init();
        tb.setAudio(&audio);
        desktop.ppcToolbox().setAudio(&audio);
        desktop.ppcToolbox().setWebEngine(&tb.webEngine());
        desktop.onBeep = [this]() { audio.playBeep(); };
        tb.onGetClipboard = [this]() -> std::string { return clipboardText; };
        tb.onSetClipboard = [this](const std::string& text) { clipboardText = text; };
        desktop.ppcToolbox().onGetClipboard = tb.onGetClipboard;
        desktop.ppcToolbox().onSetClipboard = tb.onSetClipboard;
        desktop.setTurboSpeed(true);
        desktop.setWallpapersDir("/wallpapers");
        desktop.setExternalAppsDir("/mac_apps");
        desktop.onRequestResolution = [this](int w, int h) {
            int cw = std::clamp(w & ~1, 512, static_cast<int>(MAX_DISPLAY_WIDTH));
            int ch = std::clamp(h, 342, static_cast<int>(MAX_DISPLAY_HEIGHT));
            desktop.applyDisplayResolution(cw, ch);
        };
        desktop.onSingleAppExit = [this]() {
            std::string name = desktop.activeAppName();
            if (name.empty()) name = lastActiveApp;
            if (name.empty()) name = "App";
            lastExitedAppName = name;
            singleAppExited = true;
        };
    }

    void init(int width, int height, bool colorMode, bool fastBoot) {
        singleAppExited = false;
        lastExitedAppName.clear();
        desktop.setSingleAppMode(false);
        qd.setColorMode(colorMode);
        qd.setHiResMode(width > static_cast<int>(SCREEN_WIDTH) || height > static_cast<int>(SCREEN_HEIGHT));
        desktop.reset(fastBoot);
        // Disable 1 Hz clock-colon repaint by default in browser so idle desktop does 0 repaints/sec
        desktop.setClockFlashSeparators(false);
        if (width >= 512 && height >= 342) {
            int cw = std::clamp(width & ~1, 512, static_cast<int>(MAX_DISPLAY_WIDTH));
            int ch = std::clamp(height, 342, static_cast<int>(MAX_DISPLAY_HEIGHT));
            desktop.applyDisplayResolution(cw, ch);
        }
        lastAlertVolume = desktop.alertVolume();
        if (!fastBoot && desktop.playBootChimeEnabled()) {
            audio.playStartupChime();
        }
        lastActiveApp = desktop.activeAppName();
        forceRebuild = true;
        renderNow();
    }

    void initStandalone(int width, int height, bool colorMode) {
        singleAppExited = false;
        lastExitedAppName.clear();
        lastActiveApp.clear();
        const int targetW = (width >= 512) ? width : 640;
        const int targetH = (height >= 342) ? height : 500;
        qd.setColorMode(colorMode);
        qd.setHiResMode(targetW > static_cast<int>(SCREEN_WIDTH) || targetH > static_cast<int>(SCREEN_HEIGHT));
        desktop.setSingleAppMode(true);
        desktop.reset(true);
        desktop.setClockFlashSeparators(false);
        const int cw = std::clamp(targetW & ~1, 512, static_cast<int>(MAX_DISPLAY_WIDTH));
        const int ch = std::clamp(targetH, 342, static_cast<int>(MAX_DISPLAY_HEIGHT));
        desktop.applyDisplayResolution(cw, ch);
        lastAlertVolume = desktop.alertVolume();
        lastStatus = "Ready to launch app directly (no VM boot required).";
        forceRebuild = true;
        renderNow();
    }

    void updateCursorSnapshot() {
        const PPCColorCursor* rawColorCur = nullptr;
        const MacCursor* rawCur = resolveWasmCursor(desktop, tb, &rawColorCur);
        const PPCColorCursor* colorCur = nullptr;
        const MacCursor* cur = cursorGuard.filter(desktop.isBooting(), desktop.isCursorHidden(),
                                                  rawCur, rawColorCur, &colorCur);
        cachedCur = cur;
        cachedColorCur = colorCur;

        std::array<uint8_t, 16 * 16 * 4> tmp{};
        bool vis = false;
        int hx = 0, hy = 0;
        if (colorCur) {
            vis = true;
            hx = std::clamp<int>(colorCur->hotH, 0, 15);
            hy = std::clamp<int>(colorCur->hotV, 0, 15);
            for (int i = 0; i < 256; ++i) {
                uint32_t px = colorCur->rgba[static_cast<size_t>(i)];
                uint8_t a = static_cast<uint8_t>((px >> 24) & 0xFFu);
                if (a == 0u) continue;
                tmp[static_cast<size_t>(i * 4 + 0)] = static_cast<uint8_t>((px >> 16) & 0xFFu);
                tmp[static_cast<size_t>(i * 4 + 1)] = static_cast<uint8_t>((px >> 8) & 0xFFu);
                tmp[static_cast<size_t>(i * 4 + 2)] = static_cast<uint8_t>(px & 0xFFu);
                tmp[static_cast<size_t>(i * 4 + 3)] = 255u;
            }
        } else if (cur) {
            vis = true;
            hx = std::clamp<int>(cur->hotH, 0, 15);
            hy = std::clamp<int>(cur->hotV, 0, 15);
            for (int r = 0; r < 16; ++r) {
                uint16_t dRow = cur->data[r];
                uint16_t mRow = cur->mask[r];
                for (int c = 0; c < 16; ++c) {
                    uint16_t bit = static_cast<uint16_t>(0x8000u >> c);
                    bool d = (dRow & bit) != 0;
                    bool m = (mRow & bit) != 0;
                    if (!m && !d) continue;
                    size_t o = static_cast<size_t>((r * 16 + c) * 4);
                    uint8_t v = d ? 0u : 255u;
                    tmp[o + 0] = v;
                    tmp[o + 1] = v;
                    tmp[o + 2] = v;
                    tmp[o + 3] = 255u;
                }
            }
        }

        uint64_t h = 14695981039346656037ULL;
        auto mix = [&](uint8_t b) { h ^= b; h *= 1099511628211ULL; };
        mix(vis ? 1u : 0u);
        mix(static_cast<uint8_t>(hx));
        mix(static_cast<uint8_t>(hy));
        for (uint8_t b : tmp) mix(b);
        if (h != cursorHash || vis != cursorVisible || hx != cursorHotX || hy != cursorHotY) {
            cursorHash = h;
            cursorRgba = tmp;
            cursorVisible = vis;
            cursorHotX = hx;
            cursorHotY = hy;
            ++cursorGen;
        }
    }

    void rebuildFrameIfNeeded(bool forceDesktopRender) {
        if (forceDesktopRender) {
            desktop.render();
            forceRebuild = true;
        }
        updateCursorSnapshot();
        const size_t expectedPixels = static_cast<size_t>(mem.screenWidth()) * static_cast<size_t>(mem.screenHeight());
        const bool appNeedsDirectFB = tb.isAppRunning() && !mem.indexedColorMode();
        const MacPoint curPos = desktop.cursorPos();
        const bool softCursorChanged = softwareCursor && (curPos.h != lastSoftCursorPos.h ||
                                                          curPos.v != lastSoftCursorPos.v ||
                                                          cursorGen != lastSoftCursorGen);
        if (!forceRebuild && !mem.displayDirty() && !appNeedsDirectFB && !softCursorChanged &&
            rgbaBuf.size() == expectedPixels) {
            return;
        }
        buildWasmRGBAFramebuffer(mem, qd, phosphor,
                                 softwareCursor ? cachedCur : nullptr,
                                 curPos, rgbaBuf,
                                 softwareCursor ? cachedColorCur : nullptr);
        mem.clearDisplayDirty();
        forceRebuild = false;
        lastSoftCursorPos = curPos;
        lastSoftCursorGen = cursorGen;
        ++frameSeq;
    }

    void renderNow() {
        rebuildFrameIfNeeded(true);
    }

    void tick() {
        desktop.tick();
        if (desktop.alertVolume() != lastAlertVolume) {
            lastAlertVolume = desktop.alertVolume();
            audio.setVolume(std::clamp(static_cast<float>(lastAlertVolume) / 7.0f, 0.0f, 1.0f));
        }
        // Only rebuild RGBA framebuffer when display/VRAM actually changed (0% work on idle desktop!)
        rebuildFrameIfNeeded(false);

        const double nowSec = std::chrono::duration<double>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        const uint64_t totalInsns = cpu.totalInstructions + desktop.ppcCpu().totalInstructions;
        if (mipsWindowStartSec <= 0.0 || totalInsns < mipsWindowInsns) {
            mipsWindowStartSec = nowSec;
            mipsWindowInsns = totalInsns;
            liveMips = 0.0;
        } else if (nowSec - mipsWindowStartSec >= 0.35) {
            const double dt = nowSec - mipsWindowStartSec;
            liveMips = static_cast<double>(totalInsns - mipsWindowInsns) / (dt * 1e6);
            mipsWindowStartSec = nowSec;
            mipsWindowInsns = totalInsns;
        }
        lastStatus = desktop.statusText();
        lastActiveApp = desktop.activeAppName();
    }
};

std::unique_ptr<WasmClassicMac> gApp;

WasmClassicMac* app() {
    if (!gApp) {
        gApp = std::make_unique<WasmClassicMac>();
    }
    return gApp.get();
}

} // namespace
} // namespace mac

extern "C" {

EMSCRIPTEN_KEEPALIVE
int cm_init(int width, int height, int colorMode, int fastBoot) {
    mac::app()->init(width, height, colorMode != 0, fastBoot != 0);
    return 1;
}

EMSCRIPTEN_KEEPALIVE
int cm_init_standalone(int width, int height, int colorMode) {
    mac::app()->initStandalone(width, height, colorMode != 0);
    return 1;
}

EMSCRIPTEN_KEEPALIVE
void cm_set_single_app_mode(int enabled) {
    auto* a = mac::app();
    a->desktop.setSingleAppMode(enabled != 0);
    if (enabled == 0) {
        a->singleAppExited = false;
    }
}

EMSCRIPTEN_KEEPALIVE
int cm_is_single_app_mode() {
    return mac::app()->desktop.singleAppMode() ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE
int cm_did_single_app_exit() {
    return mac::app()->singleAppExited ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE
void cm_clear_single_app_exit() {
    auto* a = mac::app();
    a->singleAppExited = false;
    a->lastExitedAppName.clear();
}

EMSCRIPTEN_KEEPALIVE
const char* cm_get_last_exited_app() {
    return mac::app()->lastExitedAppName.c_str();
}

EMSCRIPTEN_KEEPALIVE
int cm_is_fullscreen_app() {
    auto* a = mac::app();
    if (a->mem.indexedColorMode()) return 1;
    if (a->desktop.isRunningPPCApp() || a->tb.isAppRunning()) return 1;
    return 0;
}

EMSCRIPTEN_KEEPALIVE
void cm_get_app_crop_rect(int* out4) {
    if (!out4) return;
    auto* a = mac::app();
    out4[0] = 0;
    out4[1] = 0;
    out4[2] = static_cast<int>(a->mem.screenWidth());
    out4[3] = static_cast<int>(a->mem.screenHeight());
}

EMSCRIPTEN_KEEPALIVE
void cm_tick() {
    mac::app()->tick();
}

EMSCRIPTEN_KEEPALIVE
const uint8_t* cm_fb_ptr() {
    auto* a = mac::app();
    return a->rgbaBuf.empty() ? nullptr : reinterpret_cast<const uint8_t*>(a->rgbaBuf.data());
}

EMSCRIPTEN_KEEPALIVE
int cm_fb_width() {
    return static_cast<int>(mac::app()->mem.screenWidth());
}

EMSCRIPTEN_KEEPALIVE
int cm_fb_height() {
    return static_cast<int>(mac::app()->mem.screenHeight());
}

EMSCRIPTEN_KEEPALIVE
uint32_t cm_frame_seq() {
    return mac::app()->frameSeq;
}

EMSCRIPTEN_KEEPALIVE
void cm_set_software_cursor(int enabled) {
    auto* a = mac::app();
    bool next = (enabled != 0);
    if (a->softwareCursor != next) {
        a->softwareCursor = next;
        a->forceRebuild = true;
        a->rebuildFrameIfNeeded(false);
    }
}

EMSCRIPTEN_KEEPALIVE
uint32_t cm_cursor_gen() {
    return mac::app()->cursorGen;
}

EMSCRIPTEN_KEEPALIVE
int cm_cursor_visible() {
    return mac::app()->cursorVisible ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE
const uint8_t* cm_cursor_rgba_ptr() {
    return mac::app()->cursorRgba.data();
}

EMSCRIPTEN_KEEPALIVE
int cm_cursor_hot_x() {
    return mac::app()->cursorHotX;
}

EMSCRIPTEN_KEEPALIVE
int cm_cursor_hot_y() {
    return mac::app()->cursorHotY;
}

EMSCRIPTEN_KEEPALIVE
int cm_audio_is_active() {
    return mac::app()->audio.hasActiveAudio() ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE
void cm_audio_mix(float* out, int numSamples) {
    if (!out || numSamples <= 0) return;
    mac::app()->audio.mixSamples(out, numSamples);
}

EMSCRIPTEN_KEEPALIVE
void cm_audio_set_muted(int muted) {
    mac::app()->audio.setMuted(muted != 0);
}

EMSCRIPTEN_KEEPALIVE
void cm_audio_set_volume(float vol) {
    mac::app()->audio.setVolume(vol);
}

EMSCRIPTEN_KEEPALIVE
void cm_play_chime() {
    mac::app()->audio.playStartupChime();
}

EMSCRIPTEN_KEEPALIVE
void cm_mouse_down(int x, int y, int shift, int cmd, int dblClick) {
    mac::app()->desktop.onMouseDown(x, y, shift != 0, cmd != 0, dblClick != 0);
}

EMSCRIPTEN_KEEPALIVE
void cm_mouse_right_click(int x, int y) {
    mac::app()->desktop.onRightClick(x, y);
}

EMSCRIPTEN_KEEPALIVE
void cm_mouse_move(int x, int y, int buttonDown) {
    auto* a = mac::app();
    a->desktop.onMouseMove(x, y, buttonDown != 0);
    a->updateCursorSnapshot();
}

EMSCRIPTEN_KEEPALIVE
void cm_mouse_up(int x, int y) {
    mac::app()->desktop.onMouseUp(x, y);
}

EMSCRIPTEN_KEEPALIVE
void cm_mouse_wheel(int deltaY) {
    mac::app()->desktop.onMouseWheel(deltaY);
}

EMSCRIPTEN_KEEPALIVE
void cm_key_down(int ascii, int macVk, int shift, int cmd) {
    mac::app()->desktop.onKeyDown(static_cast<uint8_t>(ascii & 0xFF),
                                  static_cast<uint8_t>(macVk & 0xFF),
                                  shift != 0, cmd != 0);
}

EMSCRIPTEN_KEEPALIVE
void cm_key_up(int ascii, int macVk) {
    mac::app()->desktop.onKeyUp(static_cast<uint8_t>(ascii & 0xFF),
                                static_cast<uint8_t>(macVk & 0xFF));
}

EMSCRIPTEN_KEEPALIVE
void cm_set_key_map_bit(int macVk, int down) {
    if (macVk < 0 || macVk > 127) return;
    mac::app()->desktop.setKeyMapBit(static_cast<uint8_t>(macVk), down != 0);
}

EMSCRIPTEN_KEEPALIVE
int cm_mount_file(const char* path, int autoLaunch) {
    if (!path || !*path) return 0;
    auto* a = mac::app();
    std::string p(path);
    std::error_code ec;
    bool isDir = std::filesystem::is_directory(p, ec);
    mac::DropAction act = mac::classifyDropAction(p, isDir);
    if (act == mac::DropAction::SetWallpaper) {
        if (a->desktop.setWallpaper(p)) {
            a->lastStatus = "Applied wallpaper: " + std::filesystem::path(p).filename().string();
            return 1;
        }
        a->lastStatus = "Failed to load wallpaper image.";
        return 0;
    }
    if (act == mac::DropAction::MountDirectory) {
        std::string msg;
        std::string name = std::filesystem::path(p).filename().string();
        bool ok = a->desktop.mountHostDirectory(p, name.empty() ? "Dropped Folder" : name, msg, true);
        a->lastStatus = msg;
        return ok ? 1 : 0;
    }
    std::string msg;
    a->singleAppExited = false;
    a->lastExitedAppName.clear();
    bool ok = a->desktop.mountExternalFile(p, msg, autoLaunch != 0);
    a->lastStatus = msg;
    if (ok) a->lastActiveApp = a->desktop.activeAppName();
    a->forceRebuild = true;
    a->rebuildFrameIfNeeded(false);
    return ok ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE
int cm_launch_ppc_demo(const char* name) {
    if (!name || !*name) return 0;
    auto* a = mac::app();
    a->singleAppExited = false;
    a->lastExitedAppName.clear();
    if (a->desktop.isRunningPPCApp()) a->desktop.ppcToolbox().stopApplication();
    if (a->tb.isAppRunning()) a->tb.stopApplication();
    a->cursorGuard.reset();
    std::string demo(name);
    if (demo == "browser-ppc" || demo == "macweb-ppc") {
        bool ok = a->desktop.launchBuiltinPPCApp("browser-ppc");
        a->lastStatus = ok ? "Launched MacWeb (PPC)" : "Failed to launch MacWeb (PPC)";
        if (ok) a->lastActiveApp = a->desktop.activeAppName();
        a->forceRebuild = true;
        a->rebuildFrameIfNeeded(false);
        return ok ? 1 : 0;
    }
    a->desktop.ppcToolbox().setAudio(&a->audio);
    a->desktop.ppcToolbox().setWebEngine(&a->tb.webEngine());
    if (!a->desktop.vfsPersistDir().empty()) {
        a->desktop.ppcToolbox().vfs().setHostPersistDir(a->desktop.vfsPersistDir());
    }
    std::string err;
    bool ok = a->desktop.ppcToolbox().launchDemo(demo, err);
    a->lastStatus = ok ? ("Launched " + demo) : ("Launch failed: " + err);
    if (ok) a->lastActiveApp = a->desktop.activeAppName();
    a->forceRebuild = true;
    a->rebuildFrameIfNeeded(false);
    return ok ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE
int cm_launch_68k_app(const char* name) {
    if (!name || !*name) return 0;
    auto* a = mac::app();
    a->singleAppExited = false;
    a->lastExitedAppName.clear();
    if (a->desktop.isRunningPPCApp()) a->desktop.ppcToolbox().stopApplication();
    if (a->tb.isAppRunning()) a->tb.stopApplication();
    a->cursorGuard.reset();
    bool ok = a->desktop.launchBuiltin68kApp(name);
    a->lastStatus = ok ? (std::string("Launched ") + name) : "Failed to launch 68k app";
    if (ok) a->lastActiveApp = a->desktop.activeAppName();
    a->forceRebuild = true;
    a->rebuildFrameIfNeeded(false);
    return ok ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE
void cm_stop_app() {
    auto* a = mac::app();
    a->desktop.flushAllSaves();
    const bool wasRunning = a->desktop.isRunningPPCApp() || a->tb.isAppRunning();
    const std::string runningName = a->desktop.activeAppName();
    if (!runningName.empty()) {
        a->lastExitedAppName = runningName;
    } else if (!a->lastActiveApp.empty()) {
        a->lastExitedAppName = a->lastActiveApp;
    }
    if (wasRunning) {
        a->desktop.forceQuitApp();
    } else if (a->desktop.singleAppMode()) {
        a->singleAppExited = true;
    }
    a->cursorGuard.reset();
    a->lastActiveApp.clear();
    a->lastStatus = a->desktop.singleAppMode()
        ? "Exited app."
        : "Returned to Mac OS 7.5.5 Finder";
    a->forceRebuild = true;
    a->rebuildFrameIfNeeded(!a->desktop.singleAppMode());
}

EMSCRIPTEN_KEEPALIVE
void cm_reset(int fastBoot, int extensionsOff) {
    auto* a = mac::app();
    a->cursorGuard.reset();
    a->desktop.reset(fastBoot != 0, extensionsOff != 0);
    a->desktop.setClockFlashSeparators(false);
    if (!fastBoot && a->desktop.playBootChimeEnabled()) {
        a->audio.playStartupChime();
    }
    a->renderNow();
}

EMSCRIPTEN_KEEPALIVE
void cm_set_resolution(int w, int h) {
    auto* a = mac::app();
    int cw = std::clamp(w & ~1, 512, static_cast<int>(mac::MAX_DISPLAY_WIDTH));
    int ch = std::clamp(h, 342, static_cast<int>(mac::MAX_DISPLAY_HEIGHT));
    a->desktop.applyDisplayResolution(cw, ch);
    a->renderNow();
}

EMSCRIPTEN_KEEPALIVE
void cm_set_color_mode(int color) {
    auto* a = mac::app();
    a->desktop.setColorMode(color != 0);
    a->renderNow();
}

EMSCRIPTEN_KEEPALIVE
void cm_set_phosphor(int mode) {
    auto* a = mac::app();
    if (mode == 1) a->phosphor = mac::PhosphorMode::PureBW;
    else if (mode == 2) a->phosphor = mac::PhosphorMode::WarmPaper;
    else a->phosphor = mac::PhosphorMode::ClassicCRT;
    a->renderNow();
}

EMSCRIPTEN_KEEPALIVE
void cm_set_turbo(int turbo) {
    mac::app()->desktop.setTurboSpeed(turbo != 0);
}

EMSCRIPTEN_KEEPALIVE
void cm_set_arch_pref(int pref) {
    auto* a = mac::app();
    if (pref == 1) a->desktop.setArchPref(mac::ArchPref::PPC);
    else if (pref == 2) a->desktop.setArchPref(mac::ArchPref::M68k);
    else a->desktop.setArchPref(mac::ArchPref::Auto);
}

EMSCRIPTEN_KEEPALIVE
void cm_set_vfs_persist_dir(const char* dir) {
    if (!dir) return;
    mac::app()->desktop.setVfsPersistDir(dir);
}

EMSCRIPTEN_KEEPALIVE
uint32_t cm_persist_seq() {
    return mac::app()->desktop.totalPersistSeq();
}

EMSCRIPTEN_KEEPALIVE
uint32_t cm_flush_saves() {
    auto* a = mac::app();
    a->desktop.flushAllSaves();
    return a->desktop.totalPersistSeq();
}

EMSCRIPTEN_KEEPALIVE
int cm_mount_persist_volume(const char* dir, const char* volumeName, int openWindow) {
    if (!dir || !*dir) return 0;
    auto* a = mac::app();
    std::string msg;
    std::string vname = (volumeName && *volumeName) ? std::string(volumeName) : std::string("Saved Files");
    bool ok = a->desktop.mountHostDirectory(dir, vname, msg, openWindow != 0);
    if (ok) {
        a->forceRebuild = true;
        a->rebuildFrameIfNeeded(false);
    }
    return ok ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE
void cm_rediscover_apps() {
    auto* a = mac::app();
    a->desktop.setWallpapersDir("/wallpapers");
    a->desktop.setExternalAppsDir("/mac_apps");
    if (!a->desktop.isRunningPPCApp() && !a->tb.isAppRunning()) {
        a->desktop.discoverExternalApps();
        a->renderNow();
    }
}

EMSCRIPTEN_KEEPALIVE
void cm_clipboard_set(const char* text) {
    mac::app()->clipboardText = text ? text : "";
}

EMSCRIPTEN_KEEPALIVE
const char* cm_clipboard_get() {
    return mac::app()->clipboardText.c_str();
}

EMSCRIPTEN_KEEPALIVE
int cm_is_app_running() {
    auto* a = mac::app();
    if (a->desktop.isRunningPPCApp()) return 2;
    if (a->tb.isAppRunning()) return 1;
    return 0;
}

EMSCRIPTEN_KEEPALIVE
int cm_is_indexed_color() {
    return mac::app()->mem.indexedColorMode() ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE
int cm_is_cursor_hidden() {
    auto* a = mac::app();
    return (a->desktop.isBooting() || a->desktop.isCursorHidden()) ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE
const char* cm_get_status() {
    return mac::app()->lastStatus.c_str();
}

EMSCRIPTEN_KEEPALIVE
const char* cm_get_active_app() {
    return mac::app()->lastActiveApp.c_str();
}

EMSCRIPTEN_KEEPALIVE
double cm_get_mips() {
    return mac::app()->liveMips;
}

EMSCRIPTEN_KEEPALIVE
uint32_t cm_get_ram_mb() {
    return mac::app()->mem.totalLogicalRamBytes() / (1024u * 1024u);
}

} // extern "C"
