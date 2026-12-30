#include "sdl_app.h"
#include "app_icon.h"
#include "file_dialog.h"
#include "mem_inspector.h"

#include <SDL.h>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include <GL/gl.h>

#include "imgui.h"
#include "imgui_impl_sdl2.h"
#include "imgui_impl_opengl2.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace mac {

namespace {

// Compile-time verification that SDL2 USB HID scancode constants match sdlScancodeToMacKeyCode()
static_assert(SDL_SCANCODE_A == 4 && SDL_SCANCODE_Z == 29, "SDL_SCANCODE_A..Z mismatch");
static_assert(SDL_SCANCODE_1 == 30 && SDL_SCANCODE_0 == 39, "SDL_SCANCODE_1..0 mismatch");
static_assert(SDL_SCANCODE_RETURN == 40 && SDL_SCANCODE_ESCAPE == 41 && SDL_SCANCODE_SPACE == 44, "SDL control scancode mismatch");
static_assert(SDL_SCANCODE_RIGHT == 79 && SDL_SCANCODE_LEFT == 80 && SDL_SCANCODE_DOWN == 81 && SDL_SCANCODE_UP == 82, "SDL arrow scancode mismatch");
static_assert(SDL_SCANCODE_LCTRL == 224 && SDL_SCANCODE_LSHIFT == 225 && SDL_SCANCODE_LALT == 226 && SDL_SCANCODE_LGUI == 227, "SDL modifier scancode mismatch");

std::string resolveDefaultVfsPersistDir(const std::string& configPath, const std::string& optConfigFile) {
    namespace fs = std::filesystem;
    if (!optConfigFile.empty() && optConfigFile != "classicmac.ini") {
        fs::path parent = fs::path(configPath).parent_path();
        return (parent.empty() ? fs::path("classicmac_vfs") : (parent / "classicmac_vfs")).string();
    }
#ifdef _WIN32
    if (const char* appData = std::getenv("APPDATA"); appData && *appData) {
        return (fs::path(appData) / "ClassicMac" / "vfs").string();
    }
    return "classicmac_vfs";
#else
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg) {
        return (fs::path(xdg) / "classicmac" / "vfs").string();
    }
    if (const char* home = std::getenv("HOME"); home && *home) {
        return (fs::path(home) / ".config" / "classicmac" / "vfs").string();
    }
    return "classicmac_vfs";
#endif
}

// Self-contained OpenGL 2.0+ shader function pointers (resolved via SDL_GL_GetProcAddress — zero GLEW/GLAD!)
#ifndef GL_FRAGMENT_SHADER
#define GL_FRAGMENT_SHADER 0x8B30
#endif
#ifndef GL_VERTEX_SHADER
#define GL_VERTEX_SHADER 0x8B31
#endif
#ifndef GL_COMPILE_STATUS
#define GL_COMPILE_STATUS 0x8B81
#endif
#ifndef GL_LINK_STATUS
#define GL_LINK_STATUS 0x8B82
#endif
#ifndef GL_INFO_LOG_LENGTH
#define GL_INFO_LOG_LENGTH 0x8B84
#endif
#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif

#ifdef _WIN32
#define CM_APIENTRY APIENTRY
#else
#define CM_APIENTRY
#endif

using PFN_glCreateShader      = GLuint (CM_APIENTRY*)(GLenum);
using PFN_glShaderSource      = void   (CM_APIENTRY*)(GLuint, GLsizei, const char* const*, const GLint*);
using PFN_glCompileShader     = void   (CM_APIENTRY*)(GLuint);
using PFN_glGetShaderiv       = void   (CM_APIENTRY*)(GLuint, GLenum, GLint*);
using PFN_glGetShaderInfoLog  = void   (CM_APIENTRY*)(GLuint, GLsizei, GLsizei*, char*);
using PFN_glDeleteShader      = void   (CM_APIENTRY*)(GLuint);
using PFN_glCreateProgram     = GLuint (CM_APIENTRY*)();
using PFN_glAttachShader      = void   (CM_APIENTRY*)(GLuint, GLuint);
using PFN_glLinkProgram       = void   (CM_APIENTRY*)(GLuint);
using PFN_glGetProgramiv      = void   (CM_APIENTRY*)(GLuint, GLenum, GLint*);
using PFN_glGetProgramInfoLog = void   (CM_APIENTRY*)(GLuint, GLsizei, GLsizei*, char*);
using PFN_glDeleteProgram     = void   (CM_APIENTRY*)(GLuint);
using PFN_glUseProgram        = void   (CM_APIENTRY*)(GLuint);
using PFN_glGetUniformLoc     = GLint  (CM_APIENTRY*)(GLuint, const char*);
using PFN_glUniform1i         = void   (CM_APIENTRY*)(GLint, GLint);
using PFN_glUniform1f         = void   (CM_APIENTRY*)(GLint, GLfloat);
using PFN_glUniform2f         = void   (CM_APIENTRY*)(GLint, GLfloat, GLfloat);
using PFN_glUniform1iv        = void   (CM_APIENTRY*)(GLint, GLsizei, const GLint*);
using PFN_glUniform1fv        = void   (CM_APIENTRY*)(GLint, GLsizei, const GLfloat*);

struct GLShaderFuncs {
    PFN_glCreateShader      CreateShader = nullptr;
    PFN_glShaderSource      ShaderSource = nullptr;
    PFN_glCompileShader     CompileShader = nullptr;
    PFN_glGetShaderiv       GetShaderiv = nullptr;
    PFN_glGetShaderInfoLog  GetShaderInfoLog = nullptr;
    PFN_glDeleteShader      DeleteShader = nullptr;
    PFN_glCreateProgram     CreateProgram = nullptr;
    PFN_glAttachShader      AttachShader = nullptr;
    PFN_glLinkProgram       LinkProgram = nullptr;
    PFN_glGetProgramiv      GetProgramiv = nullptr;
    PFN_glGetProgramInfoLog GetProgramInfoLog = nullptr;
    PFN_glDeleteProgram     DeleteProgram = nullptr;
    PFN_glUseProgram        UseProgram = nullptr;
    PFN_glGetUniformLoc     GetUniformLocation = nullptr;
    PFN_glUniform1i         Uniform1i = nullptr;
    PFN_glUniform1f         Uniform1f = nullptr;
    PFN_glUniform2f         Uniform2f = nullptr;
    PFN_glUniform1iv        Uniform1iv = nullptr;
    PFN_glUniform1fv        Uniform1fv = nullptr;
    bool loaded = false;

    bool load() {
        if (loaded) return CreateShader && CreateProgram && UseProgram;
        loaded = true;
        CreateShader      = reinterpret_cast<PFN_glCreateShader>(SDL_GL_GetProcAddress("glCreateShader"));
        ShaderSource      = reinterpret_cast<PFN_glShaderSource>(SDL_GL_GetProcAddress("glShaderSource"));
        CompileShader     = reinterpret_cast<PFN_glCompileShader>(SDL_GL_GetProcAddress("glCompileShader"));
        GetShaderiv       = reinterpret_cast<PFN_glGetShaderiv>(SDL_GL_GetProcAddress("glGetShaderiv"));
        GetShaderInfoLog  = reinterpret_cast<PFN_glGetShaderInfoLog>(SDL_GL_GetProcAddress("glGetShaderInfoLog"));
        DeleteShader      = reinterpret_cast<PFN_glDeleteShader>(SDL_GL_GetProcAddress("glDeleteShader"));
        CreateProgram     = reinterpret_cast<PFN_glCreateProgram>(SDL_GL_GetProcAddress("glCreateProgram"));
        AttachShader      = reinterpret_cast<PFN_glAttachShader>(SDL_GL_GetProcAddress("glAttachShader"));
        LinkProgram       = reinterpret_cast<PFN_glLinkProgram>(SDL_GL_GetProcAddress("glLinkProgram"));
        GetProgramiv      = reinterpret_cast<PFN_glGetProgramiv>(SDL_GL_GetProcAddress("glGetProgramiv"));
        GetProgramInfoLog = reinterpret_cast<PFN_glGetProgramInfoLog>(SDL_GL_GetProcAddress("glGetProgramInfoLog"));
        DeleteProgram     = reinterpret_cast<PFN_glDeleteProgram>(SDL_GL_GetProcAddress("glDeleteProgram"));
        UseProgram        = reinterpret_cast<PFN_glUseProgram>(SDL_GL_GetProcAddress("glUseProgram"));
        GetUniformLocation= reinterpret_cast<PFN_glGetUniformLoc>(SDL_GL_GetProcAddress("glGetUniformLocation"));
        Uniform1i         = reinterpret_cast<PFN_glUniform1i>(SDL_GL_GetProcAddress("glUniform1i"));
        Uniform1f         = reinterpret_cast<PFN_glUniform1f>(SDL_GL_GetProcAddress("glUniform1f"));
        Uniform2f         = reinterpret_cast<PFN_glUniform2f>(SDL_GL_GetProcAddress("glUniform2f"));
        Uniform1iv        = reinterpret_cast<PFN_glUniform1iv>(SDL_GL_GetProcAddress("glUniform1iv"));
        Uniform1fv        = reinterpret_cast<PFN_glUniform1fv>(SDL_GL_GetProcAddress("glUniform1fv"));
        return CreateShader && ShaderSource && CompileShader && GetShaderiv &&
               CreateProgram && AttachShader && LinkProgram && GetProgramiv &&
               UseProgram && GetUniformLocation && Uniform1i && Uniform1f &&
               Uniform2f && Uniform1iv && Uniform1fv;
    }
};

static GLShaderFuncs gGL;

void getPhosphorColors(PhosphorMode m, uint8_t& wr, uint8_t& wg, uint8_t& wb,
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

const MacCursor* resolveActiveCursor(const MacDesktop& desktop, const Toolbox& tb,
                                     const PPCColorCursor** outColorCursor = nullptr) {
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

void buildRGBFramebuffer(const Memory& mem, const QuickDraw& qd, PhosphorMode phosphor,
                         const MacCursor* cursor, MacPoint cursorPos, std::vector<uint8_t>& outRGB,
                         const PPCColorCursor* colorCursor = nullptr) {
    int sw = static_cast<int>(mem.screenWidth());
    int sh = static_cast<int>(mem.screenHeight());
    int rowBytes = static_cast<int>(mem.screenRowBytes());
    outRGB.resize(static_cast<size_t>(sw) * sh * 3);
    if (mem.indexedColorMode()) {
        qd.renderIndexedToRGB(outRGB.data());
    } else if (qd.colorMode()) {
        const uint8_t* cfb = qd.colorFramebuffer();
        if (cfb) {
            std::memcpy(outRGB.data(), cfb, outRGB.size());
        }
    } else {
        uint8_t wr, wg, wb, br, bg, bb;
        getPhosphorColors(phosphor, wr, wg, wb, br, bg, bb);
        const uint8_t* fb = mem.framebuffer();
        for (int y = 0; y < sh; ++y) {
            for (int x = 0; x < sw; ++x) {
                bool black = (fb[y * rowBytes + (x >> 3)] & (0x80u >> (x & 7))) != 0;
                size_t dst = static_cast<size_t>((y * sw + x) * 3);
                outRGB[dst + 0] = black ? br : wr;
                outRGB[dst + 1] = black ? bg : wg;
                outRGB[dst + 2] = black ? bb : wb;
            }
        }
    }

    if (colorCursor) {
        int baseX = cursorPos.h - colorCursor->hotH;
        int baseY = cursorPos.v - colorCursor->hotV;
        for (int r = 0; r < 16; ++r) {
            int gy = baseY + r;
            if (gy < 0 || gy >= sh) continue;
            for (int c = 0; c < 16; ++c) {
                int gx = baseX + c;
                if (gx < 0 || gx >= sw) continue;
                uint32_t px = colorCursor->rgba[static_cast<size_t>(r * 16 + c)];
                if ((px & 0xFF000000u) == 0u) continue;
                size_t dst = static_cast<size_t>((gy * sw + gx) * 3);
                outRGB[dst + 0] = static_cast<uint8_t>((px >> 16) & 0xFFu);
                outRGB[dst + 1] = static_cast<uint8_t>((px >> 8)  & 0xFFu);
                outRGB[dst + 2] = static_cast<uint8_t>(px & 0xFFu);
            }
        }
    } else if (cursor) {
        int baseX = cursorPos.h - cursor->hotH;
        int baseY = cursorPos.v - cursor->hotV;
        for (int r = 0; r < 16; ++r) {
            int gy = baseY + r;
            if (gy < 0 || gy >= sh) continue;
            uint16_t dRow = cursor->data[r];
            uint16_t mRow = cursor->mask[r];
            for (int c = 0; c < 16; ++c) {
                int gx = baseX + c;
                if (gx < 0 || gx >= sw) continue;
                uint16_t bit = static_cast<uint16_t>(0x8000u >> c);
                bool d = (dRow & bit) != 0;
                bool m = (mRow & bit) != 0;
                if (!m && !d) continue;
                size_t dst = static_cast<size_t>((gy * sw + gx) * 3);
                if (d) {
                    outRGB[dst + 0] = 0; outRGB[dst + 1] = 0; outRGB[dst + 2] = 0;
                } else {
                    outRGB[dst + 0] = 255; outRGB[dst + 1] = 255; outRGB[dst + 2] = 255;
                }
            }
        }
    }
}

void buildRGBAFramebuffer(const Memory& mem, const QuickDraw& qd, PhosphorMode phosphor,
                          const MacCursor* cursor, MacPoint cursorPos, std::vector<uint32_t>& outRGBA,
                          const PPCColorCursor* colorCursor = nullptr) {
    int sw = static_cast<int>(mem.screenWidth());
    int sh = static_cast<int>(mem.screenHeight());
    int rowBytes = static_cast<int>(mem.screenRowBytes());
    outRGBA.resize(static_cast<size_t>(sw) * sh);

    if (mem.indexedColorMode()) {
        qd.renderIndexedToRGBA(outRGBA.data());
    } else if (qd.colorMode()) {
        const uint8_t* cfb = qd.colorFramebuffer();
        if (cfb) {
            const size_t n = static_cast<size_t>(sw) * sh;
            uint32_t* dst = outRGBA.data();
            for (size_t i = 0; i < n; ++i) {
                dst[i] = detail::packRGBA(cfb[0], cfb[1], cfb[2]);
                cfb += 3;
            }
        } else {
            std::fill(outRGBA.begin(), outRGBA.end(), detail::packRGBA(255, 255, 255));
        }
    } else {
        uint8_t wr, wg, wb, br, bg, bb;
        getPhosphorColors(phosphor, wr, wg, wb, br, bg, bb);
        const uint32_t whitePx = detail::packRGBA(wr, wg, wb);
        const uint32_t blackPx = detail::packRGBA(br, bg, bb);
        const uint8_t* fb = mem.framebuffer();
        const int fullBytes = sw >> 3;
        for (int y = 0; y < sh; ++y) {
            const uint8_t* srcRow = fb + static_cast<size_t>(y) * rowBytes;
            uint32_t* dstRow = outRGBA.data() + static_cast<size_t>(y) * sw;
            for (int bx = 0; bx < fullBytes; ++bx) {
                uint8_t b = srcRow[bx];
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
                bool black = (srcRow[x >> 3] & (0x80u >> (x & 7))) != 0;
                dstRow[x] = black ? blackPx : whitePx;
            }
        }
    }

    if (colorCursor) {
        int baseX = cursorPos.h - colorCursor->hotH;
        int baseY = cursorPos.v - colorCursor->hotV;
        for (int r = 0; r < 16; ++r) {
            int gy = baseY + r;
            if (gy < 0 || gy >= sh) continue;
            uint32_t* dstRow = outRGBA.data() + static_cast<size_t>(gy) * sw;
            for (int c = 0; c < 16; ++c) {
                int gx = baseX + c;
                if (gx < 0 || gx >= sw) continue;
                uint32_t px = colorCursor->rgba[static_cast<size_t>(r * 16 + c)];
                if ((px & 0xFF000000u) == 0u) continue;
                dstRow[gx] = detail::packRGBA(
                    static_cast<uint8_t>((px >> 16) & 0xFFu),
                    static_cast<uint8_t>((px >> 8)  & 0xFFu),
                    static_cast<uint8_t>(px & 0xFFu));
            }
        }
    } else if (cursor) {
        const uint32_t blackPx = detail::packRGBA(0, 0, 0);
        const uint32_t whitePx = detail::packRGBA(255, 255, 255);
        int baseX = cursorPos.h - cursor->hotH;
        int baseY = cursorPos.v - cursor->hotV;
        for (int r = 0; r < 16; ++r) {
            int gy = baseY + r;
            if (gy < 0 || gy >= sh) continue;
            uint16_t dRow = cursor->data[r];
            uint16_t mRow = cursor->mask[r];
            uint32_t* dstRow = outRGBA.data() + static_cast<size_t>(gy) * sw;
            for (int c = 0; c < 16; ++c) {
                int gx = baseX + c;
                if (gx < 0 || gx >= sw) continue;
                uint16_t bit = static_cast<uint16_t>(0x8000u >> c);
                bool d = (dRow & bit) != 0;
                bool m = (mRow & bit) != 0;
                if (!m && !d) continue;
                dstRow[gx] = d ? blackPx : whitePx;
            }
        }
    }
}

} // namespace

bool saveFramebufferPPM(const Memory& mem, const QuickDraw& qd, const std::string& path,
                        int scale, PhosphorMode phosphor, bool scanlines,
                        const MacCursor* cursor, MacPoint cursorPos) {
    scale = std::clamp(scale, 1, 4);
    int sw = static_cast<int>(mem.screenWidth());
    int sh = static_cast<int>(mem.screenHeight());
    std::vector<uint8_t> src;
    buildRGBFramebuffer(mem, qd, phosphor, cursor, cursorPos, src);

    int outW = sw * scale;
    int outH = sh * scale;
    std::vector<uint8_t> out(static_cast<size_t>(outW * outH * 3));

    for (int y = 0; y < outH; ++y) {
        int sy = y / scale;
        bool dim = scanlines && scale >= 2 && ((y % scale) == scale - 1);
        for (int x = 0; x < outW; ++x) {
            int sx = x / scale;
            size_t si = static_cast<size_t>((sy * sw + sx) * 3);
            size_t di = static_cast<size_t>((y * outW + x) * 3);
            uint8_t r = src[si + 0], g = src[si + 1], b = src[si + 2];
            if (dim) {
                r = static_cast<uint8_t>((r * 86) / 100);
                g = static_cast<uint8_t>((g * 86) / 100);
                b = static_cast<uint8_t>((b * 86) / 100);
            }
            out[di + 0] = r; out[di + 1] = g; out[di + 2] = b;
        }
    }

    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    f << "P6\n" << outW << " " << outH << "\n255\n";
    f.write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size()));
    return f.good();
}

namespace {

uint32_t pngCrc32(const uint8_t* data, size_t len) {
    static uint32_t table[256];
    static bool init = false;
    if (!init) {
        for (uint32_t i = 0; i < 256u; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            table[i] = c;
        }
        init = true;
    }
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) c = table[(c ^ data[i]) & 0xFFu] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

bool writeRGBToPNGFile(const std::string& path, int w, int h, const uint8_t* rgb) {
    if (w <= 0 || h <= 0 || !rgb) return false;
    const size_t stride = static_cast<size_t>(w) * 3u;
    std::vector<uint8_t> raw;
    raw.reserve(static_cast<size_t>(h) * (stride + 1u));
    uint32_t s1 = 1u, s2 = 0u;
    for (int y = 0; y < h; ++y) {
        raw.push_back(0u); // PNG filter type 0 (None)
        s1 = (s1 + 0u) % 65521u;
        s2 = (s2 + s1) % 65521u;
        const uint8_t* row = rgb + static_cast<size_t>(y) * stride;
        raw.insert(raw.end(), row, row + stride);
        for (size_t i = 0; i < stride; ++i) {
            s1 += row[i];
            if (s1 >= 65521u) s1 -= 65521u;
            s2 += s1;
            if (s2 >= 65521u) s2 -= 65521u;
        }
    }
    // RFC 1950 + RFC 1951 valid uncompressed deflate stream (zero external deps on all OSes!)
    std::vector<uint8_t> zbuf;
    zbuf.reserve(raw.size() + (raw.size() / 65535u + 1u) * 5u + 6u);
    zbuf.push_back(0x78u);
    zbuf.push_back(0x01u);
    size_t pos = 0;
    while (pos < raw.size()) {
        size_t chunk = std::min<size_t>(65535u, raw.size() - pos);
        bool finalBlk = (pos + chunk >= raw.size());
        uint16_t len16 = static_cast<uint16_t>(chunk);
        uint16_t nlen16 = static_cast<uint16_t>(~len16);
        zbuf.push_back(finalBlk ? 0x01u : 0x00u);
        zbuf.push_back(static_cast<uint8_t>(len16 & 0xFFu));
        zbuf.push_back(static_cast<uint8_t>((len16 >> 8) & 0xFFu));
        zbuf.push_back(static_cast<uint8_t>(nlen16 & 0xFFu));
        zbuf.push_back(static_cast<uint8_t>((nlen16 >> 8) & 0xFFu));
        zbuf.insert(zbuf.end(), raw.begin() + static_cast<ptrdiff_t>(pos),
                    raw.begin() + static_cast<ptrdiff_t>(pos + chunk));
        pos += chunk;
    }
    uint32_t adler = (s2 << 16) | s1;
    zbuf.push_back(static_cast<uint8_t>((adler >> 24) & 0xFFu));
    zbuf.push_back(static_cast<uint8_t>((adler >> 16) & 0xFFu));
    zbuf.push_back(static_cast<uint8_t>((adler >> 8)  & 0xFFu));
    zbuf.push_back(static_cast<uint8_t>(adler & 0xFFu));

    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    static constexpr uint8_t kSig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    f.write(reinterpret_cast<const char*>(kSig), 8);

    auto writeChunk = [&](const char tag[4], const uint8_t* body, size_t len) {
        uint8_t lenBE[4] = {
            static_cast<uint8_t>((len >> 24) & 0xFFu),
            static_cast<uint8_t>((len >> 16) & 0xFFu),
            static_cast<uint8_t>((len >> 8)  & 0xFFu),
            static_cast<uint8_t>(len & 0xFFu)
        };
        std::vector<uint8_t> crcBuf(4u + len);
        std::memcpy(crcBuf.data(), tag, 4u);
        if (len > 0 && body) std::memcpy(crcBuf.data() + 4u, body, len);
        uint32_t crc = pngCrc32(crcBuf.data(), crcBuf.size());
        uint8_t crcBE[4] = {
            static_cast<uint8_t>((crc >> 24) & 0xFFu),
            static_cast<uint8_t>((crc >> 16) & 0xFFu),
            static_cast<uint8_t>((crc >> 8)  & 0xFFu),
            static_cast<uint8_t>(crc & 0xFFu)
        };
        f.write(reinterpret_cast<const char*>(lenBE), 4);
        f.write(reinterpret_cast<const char*>(crcBuf.data()), static_cast<std::streamsize>(crcBuf.size()));
        f.write(reinterpret_cast<const char*>(crcBE), 4);
    };

    uint8_t ihdr[13] = {
        static_cast<uint8_t>((w >> 24) & 0xFFu), static_cast<uint8_t>((w >> 16) & 0xFFu),
        static_cast<uint8_t>((w >> 8)  & 0xFFu), static_cast<uint8_t>(w & 0xFFu),
        static_cast<uint8_t>((h >> 24) & 0xFFu), static_cast<uint8_t>((h >> 16) & 0xFFu),
        static_cast<uint8_t>((h >> 8)  & 0xFFu), static_cast<uint8_t>(h & 0xFFu),
        8u, 2u, 0u, 0u, 0u
    };
    writeChunk("IHDR", ihdr, sizeof(ihdr));
    writeChunk("IDAT", zbuf.data(), zbuf.size());
    writeChunk("IEND", nullptr, 0);
    return f.good();
}

} // namespace

// =========================================================================
// ClassicMacApp (SDL2 + OpenGL 2.0 + Dear ImGui)
// =========================================================================

ClassicMacApp::ClassicMacApp(const LaunchOptions& opts)
    : opts_(opts), cpu_(mem_), qd_(mem_), tb_(mem_, cpu_, qd_),
      desktop_(mem_, cpu_, qd_, tb_),
      scale_(std::clamp(opts.scale, 1, 3)),
      bezel_(opts.bezel),
      srcRGBA_(SCREEN_WIDTH * SCREEN_HEIGHT, 0xFFFFFFFFu),
      configPath_(opts.configFile.empty() ? "classicmac.ini" : opts.configFile) {
    tb_.setAudio(&audio_);
    desktop_.setTurboSpeed(opts_.turboSpeed);
    desktop_.setForce640x480(opts_.force640x480);
    desktop_.onBeep = [this]() { audio_.playBeep(); };
    desktop_.onRequestExtractArchive = [this]() { triggerExtractArchive(); };
    desktop_.onRequestOpenFile = [this]() { triggerOpenMacFile(); };
    desktop_.onRequestMountHostFolder = [this]() { triggerMountHostFolder(); };
    tb_.onGetClipboard = []() -> std::string {
        char* raw = SDL_GetClipboardText();
        if (!raw) return {};
        std::string text(raw);
        SDL_free(raw);
        return text;
    };
    tb_.onSetClipboard = [](const std::string& text) {
        SDL_SetClipboardText(text.c_str());
    };
    desktop_.ppcToolbox().setWebEngine(&tb_.webEngine());
    desktop_.ppcToolbox().onGetClipboard = tb_.onGetClipboard;
    desktop_.ppcToolbox().onSetClipboard = tb_.onSetClipboard;

    // Load persisted user settings from classicmac.ini (if present), then apply explicit CLI overrides
    EmulatorConfig cfg;
    if (cfg.loadFromFile(configPath_)) {
        if (!opts_.cliSetFastBoot)     opts_.fastBoot     = cfg.fastBoot;
        if (!opts_.cliSetColorMode)    opts_.colorMode    = cfg.colorMode;
        if (!opts_.cliSetHiResMode)    opts_.hiResMode    = cfg.hiResMode;
        if (!opts_.cliSetTurboSpeed)   opts_.turboSpeed   = cfg.turboSpeed;
        if (!opts_.cliSetForce640x480) opts_.force640x480 = cfg.force640x480;
        if (!opts_.cliSetDisplayRes && cfg.display_width >= 512 && cfg.display_height >= 342) {
            opts_.displayWidth  = cfg.display_width;
            opts_.displayHeight = cfg.display_height;
        }
        if (!opts_.cliSetAutoFitRes) autoFitResolution_ = cfg.auto_fit_resolution;
        if (!opts_.cliSetImmersive)  immersiveMode_     = cfg.immersive_mode;
        if (!MacDesktop::defaultArchPrefFromCli()) {
            if (cfg.cpuArch == "ppc")      desktop_.setArchPref(ArchPref::PPC);
            else if (cfg.cpuArch == "68k") desktop_.setArchPref(ArchPref::M68k);
            else                           desktop_.setArchPref(ArchPref::Auto);
        }
        if (!opts_.cliSetScale)     scale_          = std::clamp(cfg.scale, 1, 3);
        if (!opts_.cliSetBezel)     bezel_          = cfg.bezel;
        if (!opts_.cliSetCrtPreset) opts_.crtPreset = cfg.crtPreset;
        if (!opts_.cliSetScanlines) opts_.scanlines = cfg.scanlines;
        if (!opts_.cliSetMuteAudio) opts_.muteAudio = cfg.muteAudio;
        if (opts_.customShaderFile.empty() && !cfg.customShaderFile.empty()) {
            opts_.customShaderFile = cfg.customShaderFile;
        }
        dynamicScale_ = cfg.dynamicScale;
        sharpScale_   = cfg.sharpScale;
        smoothFilter_ = cfg.smoothFilter;
        if (cfg.phosphor == "pure_bw") phosphor_ = PhosphorMode::PureBW;
        else if (cfg.phosphor == "warm_paper") phosphor_ = PhosphorMode::WarmPaper;
        else phosphor_ = PhosphorMode::ClassicCRT;
        audio_.setVolume(cfg.volume);
        desktop_.setDesktopPattern(cfg.desktopPattern);
        hostVolumeDir_  = cfg.hostVolumeDir;
        hostVolumeName_ = cfg.hostVolumeName;
    }
    if (opts_.cliSetAutoFitRes) autoFitResolution_ = opts_.autoFitResolution;
    if (opts_.cliSetImmersive)  immersiveMode_     = opts_.immersiveMode;
    singleAppMode_ = opts_.singleAppMode;
    if (singleAppMode_) {
        showHostChrome_ = false;
        menuBarH_ = 0;
        statusBarH_ = 0;
        bezel_ = false;
    }
    desktop_.setSingleAppMode(singleAppMode_);
    desktop_.onSingleAppExit = [this]() { running_ = false; };
    desktop_.setTurboSpeed(opts_.turboSpeed);
    desktop_.setForce640x480(opts_.force640x480);
    desktop_.onRequestResolution = [this](int w, int h) {
        autoFitResolution_ = false;
        applyDisplayResolution(w, h, /*resizeWindow=*/!immersiveMode_, /*persist=*/true);
    };
    desktop_.onRequestImmersiveMode = [this](bool active) {
        setImmersiveMode(active);
    };
    desktop_.onBrowseWallpaperImage = []() -> std::string {
        auto res = nativeOpenFileDialog("Choose Classic Mac Desktop Wallpaper Image",
                                        "Images", "*.png *.jpg *.jpeg *.bmp");
        return (res.nativeAvailable && res.accepted) ? res.path : std::string{};
    };
    desktop_.onAppExited = [this]() {
        texDirty_ = true;
        lastAutoFitW_ = 0;
        lastAutoFitH_ = 0;
        if (window_ && autoFitResolution_ && !immersiveMode_) {
            int cw = 0, ch = 0;
            SDL_GetWindowSize(window_, &cw, &ch);
            syncAutoFitResolution(cw, ch, /*force=*/true);
        }
    };
    if (!opts_.sharedDir.empty()) {
        hostVolumeDir_ = opts_.sharedDir;
    }

    audio_.setMuted(opts_.muteAudio);
    // Wire WebEngine <video>/<audio> decoded stereo PCM16 into MacAudio channel 3000
    // (shared by embedded MacWeb 7.5 (OS), MacWeb (68k), and MacWeb (PPC)!).
    tb_.webEngine().onAudioPcm = [this](const int16_t* samples, size_t sampleCount, int sampleRate, int channels) {
        if (!samples || sampleCount == 0 || audio_.isMuted()) return;
        int ch = std::clamp(channels, 1, 2);
        size_t numFrames = sampleCount / static_cast<size_t>(ch);
        if (numFrames == 0) return;
        if (audio_.queuedStreamFrames(3000) > 44100u) return; // Cap queue latency at ~1s
        const size_t totalSamples = numFrames * static_cast<size_t>(ch);
        std::vector<uint8_t> bePcm(totalSamples * 2u);
        for (size_t i = 0; i < totalSamples; ++i) {
            uint16_t u = static_cast<uint16_t>(samples[i]);
            bePcm[i * 2u + 0u] = static_cast<uint8_t>((u >> 8) & 0xFFu);
            bePcm[i * 2u + 1u] = static_cast<uint8_t>(u & 0xFFu);
        }
        audio_.enqueueStreamPcm(3000, bePcm.data(), numFrames, ch, 16, static_cast<double>(sampleRate));
    };
    qd_.setColorMode(opts_.colorMode);
    qd_.setHiResMode(opts_.hiResMode);
    if (opts_.crtPreset) shaders_.applyClassicCRTPreset();
    if (opts_.scanlines) shaders_.setEnabled("scanlines", true);
    if (!opts_.customShaderFile.empty()) {
        std::string err;
        if (shaders_.loadCustomFragmentFile(opts_.customShaderFile, err)) {
            customShaderPath_ = opts_.customShaderFile;
        }
    }
    // [general] menu blink / caret blink / Launcher-at-startup (before reset so the Launcher can open at boot)
    desktop_.setMenuBlinkCount(cfg.menu_blink);
    desktop_.setCaretBlinkRate(cfg.caret_blink);
    desktop_.setShowLauncherAtStartup(cfg.show_launcher_at_startup);
    desktop_.setProtectSystemFolder(cfg.protectSystemFolder);
    desktop_.setProtectAppsFolder(cfg.protectAppsFolder);
    desktop_.setWarnImproperShutdown(cfg.warnImproperShutdown);
    desktop_.setShowDesktopInBackground(cfg.showDesktopInBackground);
    // [input] Mouse & Keyboard control panel: double-click speed, key repeat rate / delay
    desktop_.setDoubleClickSpeed(cfg.double_click_speed);
    desktop_.setKeyRepeatRate(cfg.key_repeat_rate);
    desktop_.setKeyRepeatDelay(cfg.key_repeat_delay);
    // [keyboard] Mac OS 7.5.5 Keyboard control panel
    desktop_.setKeyboardLayout(cfg.keyboardLayout);
    desktop_.setKbRepeatRate(cfg.keyRepeatRate);
    desktop_.setKbRepeatDelay(cfg.keyRepeatDelay);
    // [sharing] Sharing Setup control panel: Owner Name, Macintosh Name, File Sharing, Program Linking
    desktop_.setOwnerName(cfg.owner_name);
    desktop_.setMacintoshName(cfg.macintosh_name);
    desktop_.setFileSharingActive(cfg.file_sharing);
    desktop_.setProgramLinkingActive(cfg.program_linking);
    // [energy] Energy Saver control panel: System sleep, display sleep, separate display sleep
    desktop_.setSystemSleepMin(cfg.system_sleep_min);
    desktop_.setDisplaySleepMin(cfg.display_sleep_min);
    desktop_.setSeparateDisplaySleep(cfg.separate_display_sleep);
    // [network] TCP/IP control panel (Open Transport)
    desktop_.setTcpConnectVia(cfg.tcpConnectVia);
    desktop_.setTcpConfigure(cfg.tcpConfigure);
    desktop_.setTcpIpAddress(cfg.tcpIpAddress);
    desktop_.setTcpSubnetMask(cfg.tcpSubnetMask);
    desktop_.setTcpRouter(cfg.tcpRouter);
    desktop_.setTcpNameServers(cfg.tcpNameServers);
    // [labels] Finder Labels control panel
    for (int i = 0; i < 7; ++i) {
        desktop_.setCustomLabelName(i, cfg.labelNames[static_cast<size_t>(i)]);
        desktop_.setCustomLabelColorIdx(i, cfg.labelColorIdx[static_cast<size_t>(i)]);
    }
    // [recent] File -> Open Recent list
    desktop_.setRecentFiles(cfg.recentFiles);
    // [numbers] Numbers control panel (region, separators, currency, units)
    desktop_.setNumberFormat(cfg.numFormatRegion, cfg.numDecimalSep, cfg.numThousandsSep,
                             cfg.numCurrencySym, cfg.numCurrencyPrefix, cfg.numMetricUnits);
    // [startup] Startup Items auto-launch list
    desktop_.setStartupItems(cfg.startupItems);
    // [sound] Alert sound + [appearance] Highlight / Window tint / WindowShade sound
    desktop_.setAlertSound(cfg.alertSoundName);
    desktop_.setHighlightColorName(cfg.highlightColorName);
    desktop_.setWindowColorName(cfg.windowColorName);
    desktop_.setWindowShadeSoundEnabled(cfg.windowShadeSound);
    // [desktop] Desktop Patterns preset, snap to grid, Trash warning
    desktop_.setDesktopPatternPresetByName(cfg.patternPreset);
    desktop_.setViewSnapToGrid(cfg.snapToGrid);
    desktop_.setConfirmEmptyTrashEnabled(cfg.confirmEmptyTrash);
    // [speech] PlainTalk Speech voice, rate (wpm), talking alerts
    desktop_.setSimpleTextVoiceByName(cfg.defaultVoice);
    desktop_.setSpeechRateWpm(cfg.speechRate);
    desktop_.setSpeakAlertsEnabled(cfg.speakAlerts);
    // [accessibility] Easy Access & CloseView 2x magnifier
    desktop_.setStickyKeysEnabled(cfg.stickyKeys);
    desktop_.setSlowKeysEnabled(cfg.slowKeys);
    desktop_.setMouseKeysEnabled(cfg.mouseKeys);
    desktop_.setCloseView2xEnabled(cfg.closeView2x);
    // [applemenu] Apple Menu Options submenus & recent limits
    desktop_.setAppleSubmenusEnabled(cfg.appleSubmenus);
    desktop_.setRecentAppsMax(cfg.recentAppsMax);
    desktop_.setRecentDocsMax(cfg.recentDocsMax);
    // [quicktime] MoviePlayer defaults, QuickTime Settings & [windowshade] collapse behavior
    desktop_.setMovieAutoPlayEnabled(cfg.qtAutoPlay);
    desktop_.setMovieLoopEnabled(cfg.qtLoopMovies);
    desktop_.setMovieQuality(cfg.qtPlaybackQuality);
    desktop_.setQtAudioCDAutoPlayEnabled(cfg.qtAudioCDAutoPlay);
    desktop_.setQtCdRomAutoPlayEnabled(cfg.qtCdRomAutoPlay);
    desktop_.setQtMusicSynth(cfg.qtMusicSynth);
    desktop_.setWindowShadeEnabled(cfg.wsEnabled);
    desktop_.setWindowShadeClickCount(cfg.wsClickCount);
    desktop_.setWindowShadeSoundEnabled(cfg.wsPlaySound);
    // [text] Text control panel & [modem] Modem control panel
    desktop_.setTextBehavior(cfg.textBehavior);
    desktop_.setSmartQuotesEnabled(cfg.smartQuotes);
    desktop_.setTabWidthSpaces(cfg.tabWidthSpaces);
    desktop_.setModemPort(cfg.modemPort);
    desktop_.setModemBaud(cfg.modemBaud);
    desktop_.setModemSpeakerEnabled(cfg.modemSpeaker);
    desktop_.setModemToneDialEnabled(cfg.modemToneDial);
    // [fileexchange] PC Exchange & [appletalk] AppleTalk control panels
    desktop_.setPCExchangeEnabled(cfg.pcExchangeEnabled);
    desktop_.setAppleTalkActive(cfg.appleTalkActive);
    desktop_.setAppleTalkZone(cfg.appleTalkZone);
    desktop_.setAppleTalkPort(cfg.appleTalkPort);
    // [startupdisk] Startup Disk & [users] Users & Groups control panels
    desktop_.setStartupVolume(cfg.startupVolume);
    desktop_.setPlayBootChimeEnabled(cfg.playBootChime);
    desktop_.setGuestAccessEnabled(cfg.guestAccessEnabled);
    desktop_.setExtraUsers(cfg.extraUsers);
    // [desktop] Classic Mac wallpapers & scaling mode
    if (char* basePath = SDL_GetBasePath()) {
        desktop_.setWallpapersDir(std::string(basePath) + "wallpapers");
        desktop_.setExternalAppsDir(std::string(basePath) + "mac_apps");
        SDL_free(basePath);
    }
    if (!cfg.wallpaper.empty()) desktop_.setWallpaper(cfg.wallpaper);
    if (!cfg.wallpaperMode.empty()) desktop_.setWallpaperMode(cfg.wallpaperMode);
    desktop_.reset(opts_.fastBoot);
    lastAlertVolume_ = desktop_.alertVolume();
    // Classic Mac Screen Saver preferences ([screensaver] in classicmac.ini; defaults when absent)
    desktop_.setScreenSaverModeById(cfg.screensaver_mode);
    desktop_.setScreenSaverTimeoutMin(cfg.screensaver_timeout_min);
    // MacWeb prefers-color-scheme preference ([macweb] prefer_dark_mode)
    desktop_.setWebDarkMode(cfg.prefer_dark_mode);

    // Apply arbitrary configured or --res WxH dynamic resolution on startup
    if (opts_.cliSetDisplayRes && opts_.displayWidth >= 512 && opts_.displayHeight >= 342) {
        desktop_.applyDisplayResolution(opts_.displayWidth, opts_.displayHeight);
    } else if (!opts_.cliSetHiResMode && opts_.displayWidth >= 512 && opts_.displayHeight >= 342 &&
               (opts_.displayWidth != static_cast<int>(mem_.screenWidth()) ||
                opts_.displayHeight != static_cast<int>(mem_.screenHeight()))) {
        desktop_.applyDisplayResolution(opts_.displayWidth, opts_.displayHeight);
    }
    if (immersiveMode_) {
        desktop_.setImmersiveMode(true);
    }

    // Enable host-backed VFS persistence in interactive mode (kept off in headless/test runs!)
    if (opts_.headlessScreenshot.empty()) {
        std::string vfsDir = resolveDefaultVfsPersistDir(configPath_, opts_.configFile);
        if (!vfsDir.empty()) {
            desktop_.setVfsPersistDir(vfsDir);
        }
    }

    // Auto-mount persistent host directory volume if configured in classicmac.ini or --shared-dir
    if (!hostVolumeDir_.empty()) {
        std::string msg;
        if (!desktop_.mountHostDirectory(hostVolumeDir_, hostVolumeName_, msg, false)) {
            alertMsg_ = msg;
        }
    }

    if (!opts_.openFile.empty()) {
        std::string msg;
        desktop_.mountExternalFile(opts_.openFile, msg);
    }
    if (!opts_.runDemo.empty()) {
        if (opts_.runDemo == "browser-ppc" || opts_.runDemo == "macweb-ppc") {
            desktop_.launchBuiltinPPCApp("browser-ppc");
        } else if (opts_.runDemo == "graphcalc-ppc" || opts_.runDemo == "graphcalc") {
            launchBuiltinPPCDemo("graphcalc-ppc");
        } else if (opts_.runDemo == "mandelbrot-ppc" || opts_.runDemo == "mandelbrot") {
            launchBuiltinPPCDemo("mandelbrot-ppc");
        } else if (opts_.runDemo == "quickdraw-ppc" || opts_.runDemo == "qd-ppc") {
            launchBuiltinPPCDemo("quickdraw-ppc");
        } else if (opts_.runDemo == "bounce-ppc") {
            launchBuiltinPPCDemo("bounce-ppc");
        } else if (opts_.runDemo == "raytrace-ppc" || opts_.runDemo == "raytracer-ppc") {
            launchBuiltinPPCDemo("raytrace-ppc");
        } else if (opts_.runDemo == "synth-ppc" || opts_.runDemo == "synth") {
            launchBuiltinPPCDemo("synth-ppc");
        } else if (opts_.runDemo == "life-ppc" || opts_.runDemo == "life") {
            launchBuiltinPPCDemo("life-ppc");
        } else if (opts_.runDemo == "cube3d-ppc" || opts_.runDemo == "3d-ppc" || opts_.runDemo == "cube3d") {
            launchBuiltinPPCDemo("cube3d-ppc");
        } else if (opts_.runDemo == "plasma-ppc" || opts_.runDemo == "plasma" || opts_.runDemo == "fire-ppc") {
            launchBuiltinPPCDemo("plasma-ppc");
        } else if (opts_.runDemo == "particles-ppc" || opts_.runDemo == "particles") {
            launchBuiltinPPCDemo("particles-ppc");
        } else if (opts_.runDemo == "maze3d-ppc" || opts_.runDemo == "maze-ppc" || opts_.runDemo == "maze3d") {
            launchBuiltinPPCDemo("maze3d-ppc");
        } else if (opts_.runDemo == "breakout-ppc" || opts_.runDemo == "breakout") {
            launchBuiltinPPCDemo("breakout-ppc");
        } else if (opts_.runDemo == "blocks-ppc" || opts_.runDemo == "blocks") {
            launchBuiltinPPCDemo("blocks-ppc");
        } else if (opts_.runDemo == "asteroids-ppc" || opts_.runDemo == "asteroids") {
            launchBuiltinPPCDemo("asteroids-ppc");
        } else if (opts_.runDemo == "reversi-ppc" || opts_.runDemo == "reversi") {
            launchBuiltinPPCDemo("reversi-ppc");
        } else if (opts_.runDemo == "snake-ppc" || opts_.runDemo == "snake" || opts_.runDemo == "nibbles-ppc") {
            launchBuiltinPPCDemo("snake-ppc");
        } else {
            desktop_.launchBuiltin68kApp(opts_.runDemo);
        }
    }
}

bool ClassicMacApp::launchBuiltinPPCDemo(const std::string& name) {
    if (name == "browser-ppc" || name == "macweb-ppc") {
        return desktop_.launchBuiltinPPCApp("browser-ppc");
    }
    if (tb_.isAppRunning()) tb_.stopApplication();
    desktop_.ppcToolbox().setAudio(&audio_);
    desktop_.ppcToolbox().setWebEngine(&tb_.webEngine());
    std::string err;
    if (!desktop_.ppcToolbox().launchDemo(name, err)) {
        alertMsg_ = name + " launch failed: " + err;
        return false;
    }
    texDirty_ = true;
    return true;
}

ClassicMacApp::~ClassicMacApp() {
    desktop_.onRequestResolution = nullptr;
    desktop_.onRequestImmersiveMode = nullptr;
    tb_.webEngine().onAudioPcm = nullptr;
    audio_.stopStream(3000);
    tb_.setAudio(nullptr);
    desktop_.ppcToolbox().setAudio(nullptr);
    audio_.shutdown();
    shutdownGL();
    if (glContext_) {
        SDL_GL_DeleteContext(glContext_);
        glContext_ = nullptr;
    }
    if (window_) {
        SDL_DestroyWindow(window_);
        window_ = nullptr;
    }
    if (SDL_WasInit(0) != 0) {
        SDL_Quit();
    }
}

bool ClassicMacApp::initGL() {
    const char* rend = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    const char* ver  = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    glRendererInfo_ = std::string(rend ? rend : "OpenGL") + " (" + (ver ? ver : "?") + ")";

    glGenTextures(1, &texId_);
    glBindTexture(GL_TEXTURE_2D, texId_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    lastTexFilter_ = GL_NEAREST;
    texW_ = static_cast<int>(mem_.screenWidth());
    texH_ = static_cast<int>(mem_.screenHeight());
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, texW_, texH_, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    texDirty_ = true;

    glslReady_ = gGL.load();
    ensureShaderProgram();
    return true;
}

void ClassicMacApp::shutdownGL() {
    if (shaderProg_ && gGL.DeleteProgram) {
        gGL.DeleteProgram(shaderProg_);
        shaderProg_ = 0;
    }
    locTex_ = locMac_ = locRes_ = locSrc_ = locOut_ = locTim_ = locSharp_ = locEn_ = locInt_ = -1;
    if (texId_) {
        GLuint t = texId_;
        glDeleteTextures(1, &t);
        texId_ = 0;
    }
}

void ClassicMacApp::ensureShaderProgram() {
    if (!glslReady_) return;
    if (shaderProg_ != 0 && compiledShaderVersion_ == shaders_.sourceVersion()) return;

    if (shaderProg_ && gGL.DeleteProgram) {
        gGL.DeleteProgram(shaderProg_);
        shaderProg_ = 0;
    }
    locTex_ = locMac_ = locRes_ = locSrc_ = locOut_ = locTim_ = locSharp_ = locEn_ = locInt_ = -1;
    lastShaderError_.clear();

    std::string vsSrc = shaders_.generateVertexShader();
    std::string fsSrc = shaders_.generateFragmentShader();

    auto compile = [&](GLenum type, const std::string& src) -> GLuint {
        GLuint sh = gGL.CreateShader(type);
        const char* p = src.c_str();
        gGL.ShaderSource(sh, 1, &p, nullptr);
        gGL.CompileShader(sh);
        GLint ok = 0;
        gGL.GetShaderiv(sh, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            char log[1024] = {};
            gGL.GetShaderInfoLog(sh, sizeof(log) - 1, nullptr, log);
            lastShaderError_ = log;
            gGL.DeleteShader(sh);
            return 0;
        }
        return sh;
    };

    GLuint vs = compile(GL_VERTEX_SHADER, vsSrc);
    if (!vs) return;
    GLuint fs = compile(GL_FRAGMENT_SHADER, fsSrc);
    if (!fs) { gGL.DeleteShader(vs); return; }

    GLuint prog = gGL.CreateProgram();
    gGL.AttachShader(prog, vs);
    gGL.AttachShader(prog, fs);
    gGL.LinkProgram(prog);
    gGL.DeleteShader(vs);
    gGL.DeleteShader(fs);

    GLint ok = 0;
    gGL.GetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024] = {};
        gGL.GetProgramInfoLog(prog, sizeof(log) - 1, nullptr, log);
        lastShaderError_ = log;
        gGL.DeleteProgram(prog);
        return;
    }

    shaderProg_ = prog;
    compiledShaderVersion_ = shaders_.sourceVersion();
    locTex_   = gGL.GetUniformLocation(shaderProg_, "uTex");
    locMac_   = gGL.GetUniformLocation(shaderProg_, "uMacSize");
    locRes_   = gGL.GetUniformLocation(shaderProg_, "uResolution");
    locSrc_   = gGL.GetUniformLocation(shaderProg_, "uSrcSize");
    locOut_   = gGL.GetUniformLocation(shaderProg_, "uOutSize");
    locTim_   = gGL.GetUniformLocation(shaderProg_, "uTime");
    locSharp_ = gGL.GetUniformLocation(shaderProg_, "uSharpScale");
    locEn_    = gGL.GetUniformLocation(shaderProg_, "uModEnabled");
    locInt_   = gGL.GetUniformLocation(shaderProg_, "uModIntensity");
}

void ClassicMacApp::uploadFramebufferTexture(bool useLinear) {
    const PPCColorCursor* rawColorCurPtr = nullptr;
    const MacCursor* rawCurPtr = resolveActiveCursor(desktop_, tb_, &rawColorCurPtr);
    const PPCColorCursor* colorCurPtr = nullptr;
    const MacCursor* curPtr = cursorGuard_.filter(desktop_.isBooting(), desktop_.isCursorHidden(),
                                                  rawCurPtr, rawColorCurPtr, &colorCurPtr);
    const MacPoint curPos = desktop_.cursorPos();
    const int sw = static_cast<int>(mem_.screenWidth());
    const int sh = static_cast<int>(mem_.screenHeight());
    const bool colorMode = qd_.colorMode();
    const bool indexedMode = mem_.indexedColorMode();

    bool cursorChanged = (curPtr != lastUploadedCursor_) || (colorCurPtr != lastUploadedColorCursor_);
    if (!cursorChanged && (curPtr != nullptr || colorCurPtr != nullptr)) {
        if (curPos.h != lastUploadedCursorPos_.h || curPos.v != lastUploadedCursorPos_.v) {
            cursorChanged = true;
        } else if (colorCurPtr != nullptr &&
                   std::memcmp(&lastUploadedColorCursorData_, colorCurPtr, sizeof(PPCColorCursor)) != 0) {
            cursorChanged = true;
        } else if (curPtr == desktop_.activeCustomCursor() &&
                   std::memcmp(&lastUploadedCursorData_, curPtr, sizeof(MacCursor)) != 0) {
            cursorChanged = true;
        }
    }

    uint64_t totalCpuInsns = cpu_.totalInstructions + desktop_.ppcCpu().totalInstructions;
    bool cpuDirectRamChanged = (!indexedMode && desktop_.isRunning68kApp() &&
                                totalCpuInsns != lastUploadedCpuInsns_);
    bool needUpload = texDirty_ || mem_.displayDirty() ||
                      sw != texW_ || sh != texH_ ||
                      colorMode != lastUploadedColor_ ||
                      indexedMode != lastUploadedIndexed_ ||
                      phosphor_ != lastUploadedPhosphor_ ||
                      cursorChanged || cpuDirectRamChanged;

    glBindTexture(GL_TEXTURE_2D, texId_);
    GLint filt = useLinear ? GL_LINEAR : GL_NEAREST;
    if (filt != lastTexFilter_) {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filt);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filt);
        lastTexFilter_ = filt;
    }

    if (!needUpload) return;

    buildRGBAFramebuffer(mem_, qd_, phosphor_, curPtr, curPos, srcRGBA_, colorCurPtr);

    if (sw != texW_ || sh != texH_) {
        texW_ = sw;
        texH_ = sh;
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, texW_, texH_, 0, GL_RGBA, GL_UNSIGNED_BYTE, srcRGBA_.data());
    } else {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, texW_, texH_, GL_RGBA, GL_UNSIGNED_BYTE, srcRGBA_.data());
    }

    texDirty_ = false;
    mem_.clearDisplayDirty();
    lastUploadedColor_ = colorMode;
    lastUploadedIndexed_ = indexedMode;
    lastUploadedPhosphor_ = phosphor_;
    lastUploadedCursor_ = curPtr;
    if (curPtr) lastUploadedCursorData_ = *curPtr;
    lastUploadedColorCursor_ = colorCurPtr;
    if (colorCurPtr) lastUploadedColorCursorData_ = *colorCurPtr;
    lastUploadedCursorPos_ = curPos;
    lastUploadedCpuInsns_ = totalCpuInsns;
}

void ClassicMacApp::computeDisplayRect(int winW, int winH, int fbW, int fbH) {
    int srcW = std::max(1, static_cast<int>(mem_.screenWidth()));
    int srcH = std::max(1, static_cast<int>(mem_.screenHeight()));

    if (immersiveMode_) {
        // Fullscreen Immersive Mode: zero bezel, zero host menu/status bar!
        // Desktop matches monitor 1:1 edge-to-edge; fixed-res legacy apps scale maximally with black bars.
        double sx = static_cast<double>(winW) / static_cast<double>(srcW);
        double sy = static_cast<double>(winH) / static_cast<double>(srcH);
        double s = std::max(0.25, std::min(sx, sy));
        dispW_ = std::min(winW, static_cast<int>(std::round(srcW * s)));
        dispH_ = std::min(winH, static_cast<int>(std::round(srcH * s)));
        dispX_ = (winW - dispW_) / 2;
        dispY_ = (winH - dispH_) / 2;
        return;
    }

    int pad = bezel_ ? 24 : 0;
    int areaTop = menuBarH_;
    int areaH = std::max(64, winH - menuBarH_ - statusBarH_);
    int aw = std::max(64, winW - pad);
    int ah = std::max(64, areaH - pad);

    double dpiX = (winW > 0) ? (static_cast<double>(fbW) / static_cast<double>(winW)) : 1.0;
    double dpiY = (winH > 0) ? (static_cast<double>(fbH) / static_cast<double>(winH)) : 1.0;

    if (dynamicScale_) {
        // Fit active Mac framebuffer aspect ratio (512:342 Classic/HiRes OR 4:3 for 640x480 Mac II!)
        double sx = static_cast<double>(aw) / static_cast<double>(srcW);
        double sy = static_cast<double>(ah) / static_cast<double>(srcH);
        double s = std::max(0.25, std::min(sx, sy));
        dispW_ = static_cast<int>(std::round(srcW * s));
        dispH_ = static_cast<int>(std::round(srcH * s));

        // Snap to exact 1:1 or integer physical pixels whenever we're within ~3.5% of an integer
        // multiple of the active Mac framebuffer (prevents 1.008x shimmer on 1px bitmap fonts!).
        if (sharpScale_) {
            double physW = dispW_ * dpiX;
            double physH = dispH_ * dpiY;
            int intK = std::max(1, static_cast<int>(std::round(physW / srcW)));
            double targetPhysW = static_cast<double>(srcW * intK);
            double targetPhysH = static_cast<double>(srcH * intK);
            if (std::abs(physW - targetPhysW) / targetPhysW < 0.035 &&
                std::abs(physH - targetPhysH) / targetPhysH < 0.035 &&
                targetPhysW <= aw * dpiX + 1.0 && targetPhysH <= ah * dpiY + 1.0) {
                dispW_ = static_cast<int>(std::round(targetPhysW / dpiX));
                dispH_ = static_cast<int>(std::round(targetPhysH / dpiY));
            }
        }
    } else if (srcW == static_cast<int>(SCREEN_WIDTH) ||
               (srcW == static_cast<int>(HIRES_SCREEN_WIDTH) && srcH == static_cast<int>(HIRES_SCREEN_HEIGHT))) {
        dispW_ = static_cast<int>(SCREEN_WIDTH) * scale_;
        dispH_ = static_cast<int>(SCREEN_HEIGHT) * scale_;
    } else {
        dispW_ = srcW * scale_;
        dispH_ = srcH * scale_;
    }
    dispX_ = (winW - dispW_) / 2;
    dispY_ = areaTop + (areaH - dispH_) / 2;
}

void ClassicMacApp::renderMacDisplayGL(int winW, int winH, int fbW, int fbH) {
    computeDisplayRect(winW, winH, fbW, fbH);
    ensureShaderProgram();

    int srcW = static_cast<int>(mem_.screenWidth());
    int srcH = static_cast<int>(mem_.screenHeight());
    int physDispW = (winW > 0) ? static_cast<int>(std::round(static_cast<double>(dispW_) * fbW / winW)) : dispW_;
    int physDispH = (winH > 0) ? static_cast<int>(std::round(static_cast<double>(dispH_) * fbH / winH)) : dispH_;
    bool exactInteger = (physDispW >= srcW && physDispH >= srcH &&
                         (physDispW % srcW) == 0 && (physDispH % srcH) == 0);

    bool anyMod = shaders_.hasCustomFragment();
    for (const auto& m : shaders_.modifiers()) if (m.enabled) anyMod = true;
    bool needSharpShader = sharpScale_ && !smoothFilter_ && !exactInteger && !shaders_.hasCustomFragment();
    bool useGLSL = glslReady_ && shaderProg_ != 0 && (anyMod || needSharpShader);
    bool useLinearTex = smoothFilter_ || needSharpShader;

    uploadFramebufferTexture(useLinearTex);

    glViewport(0, 0, fbW, fbH);
    const bool drawBezel = bezel_ && !immersiveMode_;
    if (immersiveMode_) {
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    } else if (drawBezel) {
        glClearColor(0.847f, 0.831f, 0.784f, 1.0f); // Classic Platinum Macintosh putty beige
    } else {
        glClearColor(0.08f, 0.08f, 0.09f, 1.0f);
    }
    glClear(GL_COLOR_BUFFER_BIT);

    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, winW, winH, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    if (drawBezel) {
        glDisable(GL_TEXTURE_2D);
        if (glslReady_ && gGL.UseProgram) gGL.UseProgram(0);
        // Subtle recessed CRT bezel frame
        glColor3ub(120, 116, 108);
        glBegin(GL_QUADS);
        glVertex2i(dispX_ - 8, dispY_ - 8);
        glVertex2i(dispX_ + dispW_ + 8, dispY_ - 8);
        glVertex2i(dispX_ + dispW_ + 8, dispY_ + dispH_ + 8);
        glVertex2i(dispX_ - 8, dispY_ + dispH_ + 8);
        glEnd();

        glColor3ub(26, 26, 28);
        glBegin(GL_QUADS);
        glVertex2i(dispX_ - 4, dispY_ - 4);
        glVertex2i(dispX_ + dispW_ + 4, dispY_ - 4);
        glVertex2i(dispX_ + dispW_ + 4, dispY_ + dispH_ + 4);
        glVertex2i(dispX_ - 4, dispY_ + dispH_ + 4);
        glEnd();
    }

    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, texId_);
    glColor3f(1.0f, 1.0f, 1.0f);

    if (useGLSL) {
        gGL.UseProgram(shaderProg_);
        if (locTex_ >= 0)   gGL.Uniform1i(locTex_, 0);
        if (locMac_ >= 0)   gGL.Uniform2f(locMac_, static_cast<float>(srcW), static_cast<float>(srcH));
        if (locRes_ >= 0)   gGL.Uniform2f(locRes_, static_cast<float>(physDispW), static_cast<float>(physDispH));
        if (locSrc_ >= 0)   gGL.Uniform2f(locSrc_, static_cast<float>(srcW), static_cast<float>(srcH));
        if (locOut_ >= 0)   gGL.Uniform2f(locOut_, static_cast<float>(physDispW), static_cast<float>(physDispH));
        if (locSharp_ >= 0) gGL.Uniform1i(locSharp_, needSharpShader ? 1 : 0);
        if (locTim_ >= 0) {
            double nowSec = std::chrono::duration<double>(
                std::chrono::steady_clock::now().time_since_epoch()).count();
            gGL.Uniform1f(locTim_, static_cast<float>(nowSec - startTimeSec_));
        }

        const auto& mods = shaders_.modifiers();
        int n = static_cast<int>(std::min<size_t>(mods.size(), ShaderPipeline::MAX_MODIFIERS));
        GLint enArr[ShaderPipeline::MAX_MODIFIERS] = {};
        GLfloat intArr[ShaderPipeline::MAX_MODIFIERS] = {};
        for (int i = 0; i < n; ++i) {
            enArr[i] = mods[i].enabled ? 1 : 0;
            intArr[i] = mods[i].intensity;
        }
        if (locEn_ >= 0) gGL.Uniform1iv(locEn_, n, enArr);
        if (locInt_ >= 0) gGL.Uniform1fv(locInt_, n, intArr);
    } else if (glslReady_ && gGL.UseProgram) {
        gGL.UseProgram(0);
    }

    glBegin(GL_QUADS);
    glTexCoord2f(0.0f, 0.0f); glVertex2i(dispX_, dispY_);
    glTexCoord2f(1.0f, 0.0f); glVertex2i(dispX_ + dispW_, dispY_);
    glTexCoord2f(1.0f, 1.0f); glVertex2i(dispX_ + dispW_, dispY_ + dispH_);
    glTexCoord2f(0.0f, 1.0f); glVertex2i(dispX_, dispY_ + dispH_);
    glEnd();

    if (useGLSL && gGL.UseProgram) gGL.UseProgram(0);
    glDisable(GL_TEXTURE_2D);
}

bool ClassicMacApp::windowToMacCoords(int wx, int wy, int& mx, int& my) const {
    int sw = static_cast<int>(mem_.screenWidth());
    int sh = static_cast<int>(mem_.screenHeight());
    bool inside = (wx >= dispX_ && wx < dispX_ + dispW_ && wy >= dispY_ && wy < dispY_ + dispH_);
    // Sample at the OpenGL pixel center (wx + 0.5, wy + 0.5) so fractional scales map
    // to the exact Mac pixel rendered under the pointer (zero 1px left/up bias!).
    mx = static_cast<int>(std::floor(((static_cast<double>(wx - dispX_) + 0.5) * sw) / std::max(1, dispW_)));
    my = static_cast<int>(std::floor(((static_cast<double>(wy - dispY_) + 0.5) * sh) / std::max(1, dispH_)));
    mx = std::clamp(mx, 0, sw - 1);
    my = std::clamp(my, 0, sh - 1);
    return inside;
}

void ClassicMacApp::snapWindowToScale(int s) {
    scale_ = std::clamp(s, 1, 3);
    int pad = bezel_ ? 24 : 0;
    int baseW = mem_.indexedColorMode() ? static_cast<int>(mem_.screenWidth()) : static_cast<int>(SCREEN_WIDTH);
    int baseH = mem_.indexedColorMode() ? static_cast<int>(mem_.screenHeight()) : static_cast<int>(SCREEN_HEIGHT);
    int w = baseW * scale_ + pad;
    int h = baseH * scale_ + pad + menuBarH_ + statusBarH_;
    if (window_) SDL_SetWindowSize(window_, w, h);
}

void ClassicMacApp::zoomWindowBy(double factor) {
    if (!window_) return;
    int curW = 1024, curH = 720;
    SDL_GetWindowSize(window_, &curW, &curH);
    int pad = bezel_ ? 24 : 0;
    int srcW = std::max(1, static_cast<int>(mem_.screenWidth()));
    int srcH = std::max(1, static_cast<int>(mem_.screenHeight()));
    int newContentW = std::clamp(static_cast<int>(std::round(std::max(256, curW - pad) * factor)), 512, 3840);
    int newContentH = static_cast<int>(std::round(newContentW * (static_cast<double>(srcH) / srcW)));
    SDL_SetWindowSize(window_, newContentW + pad, newContentH + pad + menuBarH_ + statusBarH_);
}

void ClassicMacApp::applyDisplayResolution(int width, int height, bool resizeWindow, bool persist) {
    int w = std::clamp(width & ~1, 512, static_cast<int>(MAX_DISPLAY_WIDTH));
    int h = std::clamp(height, 342, static_cast<int>(MAX_DISPLAY_HEIGHT));
    desktop_.applyDisplayResolution(w, h);
    lastAutoFitW_ = w;
    lastAutoFitH_ = h;
    texDirty_ = true;

    if (resizeWindow && window_ && !immersiveMode_) {
        int pad = bezel_ ? 24 : 0;
        int wantW = w + pad;
        int wantH = h + pad + menuBarH_ + statusBarH_;
        int dispIdx = SDL_GetWindowDisplayIndex(window_);
        SDL_Rect usable{};
        if (dispIdx >= 0 && SDL_GetDisplayUsableBounds(dispIdx, &usable) == 0 &&
            usable.w > 512 && usable.h > 390) {
            wantW = std::min(wantW, usable.w - 32);
            wantH = std::min(wantH, usable.h - 48);
        }
        SDL_SetWindowSize(window_, std::max(512, wantW), std::max(390, wantH));
    }
    if (persist) {
        saveConfigNow(false);
    }
}

bool ClassicMacApp::currentAppNeedsAspectLock() const {
    return desktop_.isRunning68kApp() || desktop_.isRunningPPCApp();
}

void ClassicMacApp::syncAutoFitResolution(int winW, int winH, bool force) {
    if (!autoFitResolution_ || immersiveMode_) return;
    if (!force && currentAppNeedsAspectLock()) return;
    int pad = bezel_ ? 24 : 0;
    int targetW = std::clamp((winW - pad) & ~1, 512, static_cast<int>(MAX_DISPLAY_WIDTH));
    int targetH = std::clamp(winH - menuBarH_ - statusBarH_ - pad, 342, static_cast<int>(MAX_DISPLAY_HEIGHT));
    if (targetW == static_cast<int>(mem_.screenWidth()) &&
        targetH == static_cast<int>(mem_.screenHeight())) {
        lastAutoFitW_ = targetW;
        lastAutoFitH_ = targetH;
        return;
    }
    if (targetW == lastAutoFitW_ && targetH == lastAutoFitH_) return;
    lastAutoFitW_ = targetW;
    lastAutoFitH_ = targetH;
    desktop_.applyDisplayResolution(targetW, targetH);
    texDirty_ = true;
}

void ClassicMacApp::setImmersiveMode(bool active) {
    if (active) {
        if (!hasPreImmState_) {
            preImmMacW_    = static_cast<int>(mem_.screenWidth());
            preImmMacH_    = static_cast<int>(mem_.screenHeight());
            preImmAutoFit_ = autoFitResolution_;
            if (window_) {
                SDL_GetWindowPosition(window_, &preImmWinX_, &preImmWinY_);
                SDL_GetWindowSize(window_, &preImmWinW_, &preImmWinH_);
            }
            hasPreImmState_ = true;
        }
        immersiveMode_ = true;
        desktop_.setImmersiveMode(true);
        if (window_) {
            SDL_SetWindowFullscreen(window_, SDL_WINDOW_FULLSCREEN_DESKTOP);
            int fsW = 0, fsH = 0;
            SDL_GetWindowSize(window_, &fsW, &fsH);
            if (fsW < 512 || fsH < 342) {
                int dispIdx = SDL_GetWindowDisplayIndex(window_);
                SDL_DisplayMode dm{};
                if (dispIdx >= 0 && SDL_GetCurrentDisplayMode(dispIdx, &dm) == 0 && dm.w >= 512 && dm.h >= 342) {
                    fsW = dm.w;
                    fsH = dm.h;
                }
            }
            if (fsW >= 512 && fsH >= 342 && !desktop_.isRunning68kApp() && !desktop_.isRunningPPCApp()) {
                int targetW = std::clamp(fsW & ~1, 512, static_cast<int>(MAX_DISPLAY_WIDTH));
                int targetH = std::clamp(fsH, 342, static_cast<int>(MAX_DISPLAY_HEIGHT));
                desktop_.applyDisplayResolution(targetW, targetH);
            }
        }
        texDirty_ = true;
        return;
    }

    immersiveMode_ = false;
    desktop_.setImmersiveMode(false);
    if (window_) {
        SDL_SetWindowFullscreen(window_, 0);
        if (hasPreImmState_ && preImmWinW_ >= 512 && preImmWinH_ >= 390) {
            SDL_SetWindowSize(window_, preImmWinW_, preImmWinH_);
            SDL_SetWindowPosition(window_, preImmWinX_, preImmWinY_);
        }
    }
    if (hasPreImmState_) {
        autoFitResolution_ = preImmAutoFit_;
        if (!desktop_.isRunning68kApp() && !desktop_.isRunningPPCApp() &&
            preImmMacW_ >= 512 && preImmMacH_ >= 342) {
            desktop_.applyDisplayResolution(preImmMacW_, preImmMacH_);
        }
        hasPreImmState_ = false;
    }
    texDirty_ = true;
}

void ClassicMacApp::triggerOpenMacFile() {
    auto res = nativeOpenFileDialog("Open Classic Mac App, Archive (.zip, .sit, .hqx, .bin) or Disk Image (.dsk, .img)",
                                    "Classic Mac Files", "*.zip *.sit *.hqx *.sea *.bin *.dsk *.img *.toast *.smi *.hfv *.image *.moof *.pef *.rsrc");
    if (res.nativeAvailable) {
        if (res.accepted) executeFileAction(0, res.path);
        return;
    }
    fileModalMode_ = 0;
    fileModalPath_[0] = '\0';
    fileModalError_.clear();
    showFileModal_ = true;
}

void ClassicMacApp::triggerExtractArchive() {
    auto res = nativeOpenFileDialog("Extract Classic Mac Archive (.zip, .sit, .hqx, .sea, .bin)",
                                    "Classic Mac Archives", "*.zip *.sit *.hqx *.sea *.bin");
    if (res.nativeAvailable) {
        if (res.accepted) executeFileAction(0, res.path);
        return;
    }
    fileModalMode_ = 0;
    fileModalPath_[0] = '\0';
    fileModalError_.clear();
    showFileModal_ = true;
}

void ClassicMacApp::triggerMountHostFolder() {
    auto res = nativeSelectFolderDialog("Select Host Folder to Mount as Persistent Mac Volume");
    if (res.nativeAvailable) {
        if (res.accepted) executeFileAction(3, res.path);
        return;
    }
    fileModalMode_ = 3;
    std::strncpy(fileModalPath_, hostVolumeDir_.empty() ? "./shared" : hostVolumeDir_.c_str(),
                 sizeof(fileModalPath_) - 1);
    fileModalError_.clear();
    showFileModal_ = true;
}

void ClassicMacApp::saveConfigNow(bool showNotice) {
    EmulatorConfig cfg;
    cfg.loadFromFile(configPath_); // Preserve Extensions Manager, Pattern Editor & Chooser settings!
    cfg.colorMode = desktop_.colorMode();
    cfg.hiResMode = desktop_.hiResMode();
    cfg.force640x480 = tb_.force640x480();
    cfg.display_width = hasPreImmState_ ? preImmMacW_ : static_cast<int>(mem_.screenWidth());
    cfg.display_height = hasPreImmState_ ? preImmMacH_ : static_cast<int>(mem_.screenHeight());
    cfg.auto_fit_resolution = hasPreImmState_ ? preImmAutoFit_ : autoFitResolution_;
    cfg.immersive_mode = immersiveMode_;
    cfg.scale = scale_;
    cfg.dynamicScale = dynamicScale_;
    cfg.sharpScale = sharpScale_;
    cfg.smoothFilter = smoothFilter_;
    cfg.bezel = bezel_;
    cfg.phosphor = (phosphor_ == PhosphorMode::PureBW) ? "pure_bw"
                 : (phosphor_ == PhosphorMode::WarmPaper) ? "warm_paper"
                                                          : "classic_crt";
    cfg.desktopPattern = desktop_.desktopPattern();
    const auto* scanMod = shaders_.findModifier("scanlines");
    const auto* curvMod = shaders_.findModifier("curvature");
    cfg.scanlines = scanMod && scanMod->enabled;
    cfg.crtPreset = curvMod && curvMod->enabled;
    cfg.customShaderFile = customShaderPath_;
    cfg.turboSpeed = desktop_.turboSpeed();
    cfg.cpuArch = (desktop_.archPref() == ArchPref::PPC)  ? "ppc"
                : (desktop_.archPref() == ArchPref::M68k) ? "68k"
                                                          : "auto";
    cfg.muteAudio = audio_.isMuted();
    cfg.volume = audio_.volume();
    cfg.fastBoot = opts_.fastBoot;
    cfg.hostVolumeDir = hostVolumeDir_;
    cfg.hostVolumeName = hostVolumeName_;
    if (const char* ssId = MacDesktop::screenSaverModeId(desktop_.screenSaverMode())) {
        cfg.screensaver_mode = ssId;
    }
    cfg.screensaver_timeout_min = desktop_.screenSaverTimeoutMin();
    cfg.prefer_dark_mode = desktop_.isWebDarkMode();
    cfg.menu_blink = desktop_.menuBlinkCount();
    cfg.caret_blink = desktop_.caretBlinkRate();
    cfg.show_launcher_at_startup = desktop_.showLauncherAtStartup();
    cfg.protectSystemFolder = desktop_.protectSystemFolder();
    cfg.protectAppsFolder = desktop_.protectAppsFolder();
    cfg.warnImproperShutdown = desktop_.warnImproperShutdown();
    cfg.showDesktopInBackground = desktop_.showDesktopInBackground();
    cfg.double_click_speed = desktop_.doubleClickSpeed();
    cfg.key_repeat_rate = desktop_.keyRepeatRate();
    cfg.key_repeat_delay = desktop_.keyRepeatDelay();
    cfg.owner_name = desktop_.ownerName();
    cfg.macintosh_name = desktop_.macintoshName();
    cfg.file_sharing = desktop_.isFileSharingActive();
    cfg.program_linking = desktop_.isProgramLinkingActive();
    cfg.system_sleep_min = desktop_.systemSleepMin();
    cfg.display_sleep_min = desktop_.displaySleepMin();
    cfg.separate_display_sleep = desktop_.separateDisplaySleep();
    cfg.tcpConnectVia = desktop_.tcpConnectVia();
    cfg.tcpConfigure = desktop_.tcpConfigure();
    cfg.tcpIpAddress = desktop_.tcpIpAddress();
    cfg.tcpSubnetMask = desktop_.tcpSubnetMask();
    cfg.tcpRouter = desktop_.tcpRouter();
    cfg.tcpNameServers = desktop_.tcpNameServers();
    {
        const auto& ln = desktop_.labelNames();
        const auto& lc = desktop_.labelColorIndices();
        for (int i = 0; i < 7; ++i) {
            cfg.labelNames[static_cast<size_t>(i)] = ln[static_cast<size_t>(i)];
            cfg.labelColorIdx[static_cast<size_t>(i)] = lc[static_cast<size_t>(i)];
        }
    }
    cfg.recentFiles = desktop_.recentFiles();
    cfg.numFormatRegion = desktop_.numFormatRegion();
    cfg.numDecimalSep = desktop_.numDecimalSep();
    cfg.numThousandsSep = desktop_.numThousandsSep();
    cfg.numCurrencySym = desktop_.numCurrencySym();
    cfg.numCurrencyPrefix = desktop_.numCurrencyPrefix();
    cfg.numMetricUnits = desktop_.numMetricUnits();
    cfg.startupItems = desktop_.startupItems();
    cfg.alertSoundName = desktop_.alertSound();
    cfg.highlightColorName = desktop_.highlightColorName();
    cfg.windowColorName = desktop_.windowColorName();
    cfg.windowShadeSound = desktop_.windowShadeSoundEnabled();
    cfg.patternPreset = desktop_.desktopPatternPresetName();
    cfg.snapToGrid = desktop_.viewSnapToGrid();
    cfg.confirmEmptyTrash = desktop_.confirmEmptyTrashEnabled();
    cfg.defaultVoice = MacDesktop::speechVoiceName(desktop_.simpleTextVoice());
    cfg.speechRate = desktop_.speechRateWpm();
    cfg.speakAlerts = desktop_.speakAlertsEnabled();
    cfg.stickyKeys = desktop_.stickyKeysEnabled();
    cfg.slowKeys = desktop_.slowKeysEnabled();
    cfg.mouseKeys = desktop_.mouseKeysEnabled();
    cfg.closeView2x = desktop_.closeView2xEnabled();
    cfg.appleSubmenus = desktop_.appleSubmenusEnabled();
    cfg.recentAppsMax = desktop_.recentAppsMax();
    cfg.recentDocsMax = desktop_.recentDocsMax();
    cfg.qtAutoPlay = desktop_.movieAutoPlayEnabled();
    cfg.qtLoopMovies = desktop_.movieLoopEnabled();
    cfg.qtPlaybackQuality = desktop_.movieQuality();
    cfg.qtAudioCDAutoPlay = desktop_.qtAudioCDAutoPlayEnabled();
    cfg.qtCdRomAutoPlay = desktop_.qtCdRomAutoPlayEnabled();
    cfg.qtMusicSynth = desktop_.qtMusicSynth();
    cfg.wsEnabled = desktop_.windowShadeEnabled();
    cfg.wsClickCount = desktop_.windowShadeClickCount();
    cfg.wsPlaySound = desktop_.windowShadeSoundEnabled();
    cfg.textBehavior = desktop_.textBehavior();
    cfg.smartQuotes = desktop_.smartQuotesEnabled();
    cfg.tabWidthSpaces = desktop_.tabWidthSpaces();
    cfg.modemPort = desktop_.modemPort();
    cfg.modemBaud = desktop_.modemBaud();
    cfg.modemSpeaker = desktop_.modemSpeakerEnabled();
    cfg.modemToneDial = desktop_.modemToneDialEnabled();
    cfg.pcExchangeEnabled = desktop_.pcExchangeEnabled();
    cfg.appleTalkActive = desktop_.appleTalkActive();
    cfg.appleTalkZone = desktop_.appleTalkZone();
    cfg.appleTalkPort = desktop_.appleTalkPort();
    cfg.startupVolume = desktop_.startupVolume();
    cfg.playBootChime = desktop_.playBootChimeEnabled();
    cfg.guestAccessEnabled = desktop_.guestAccessEnabled();
    cfg.extraUsers = desktop_.extraUsers();
    cfg.keyboardLayout = desktop_.keyboardLayout();
    cfg.keyRepeatRate = desktop_.kbRepeatRate();
    cfg.keyRepeatDelay = desktop_.kbRepeatDelay();
    cfg.wallpaper = desktop_.wallpaper();
    cfg.wallpaperMode = desktop_.wallpaperMode();

    if (cfg.saveToFile(configPath_)) {
        if (showNotice) alertMsg_ = "Saved settings to " + configPath_;
    } else if (showNotice) {
        alertMsg_ = "Failed to save settings to " + configPath_;
    }
}

void ClassicMacApp::triggerLoadShaderFile() {
    auto res = nativeOpenFileDialog("Load Custom GLSL Fragment Shader",
                                    "GLSL Shaders", "*.frag *.glsl *.fs");
    if (res.nativeAvailable) {
        if (res.accepted) executeFileAction(1, res.path);
        return;
    }
    fileModalMode_ = 1;
    std::strncpy(fileModalPath_, "shaders/example_night_phosphor.frag", sizeof(fileModalPath_) - 1);
    fileModalError_.clear();
    showFileModal_ = true;
}

void ClassicMacApp::triggerSaveScreenshot() {
    auto res = nativeSaveFileDialog("Save Screenshot (PNG/PPM)", "classicmac.png", "PNG Images", "*.png");
    if (res.nativeAvailable) {
        if (res.accepted) executeFileAction(2, res.path);
        return;
    }
    fileModalMode_ = 2;
    std::strncpy(fileModalPath_, "classicmac.png", sizeof(fileModalPath_) - 1);
    fileModalError_.clear();
    showFileModal_ = true;
}

std::string ClassicMacApp::build68kTraceReport() {
    std::string rep;
    char b[320];
    std::snprintf(b, sizeof(b),
                  "ClassicMac 68000 Debugger Trace Export\n"
                  "======================================\n"
                  "App: %s\nPC=$%06X  SR=$%04X  USP=$%06X  SSP=$%06X  Instrs=%llu\nError: %s\n\n",
                  tb_.currentAppName().c_str(), cpu_.pc & 0x00FFFFFFu, cpu_.sr,
                  cpu_.usp & 0x00FFFFFFu, cpu_.ssp & 0x00FFFFFFu,
                  static_cast<unsigned long long>(cpu_.totalInstructions),
                  cpu_.lastError.empty() ? "(none)" : cpu_.lastError.c_str());
    rep += b;
    rep += "Registers:\n";
    for (int i = 0; i < 8; ++i) {
        std::snprintf(b, sizeof(b), "  D%d=$%08X   A%d=$%08X\n", i, cpu_.d[i], i, cpu_.a[i]);
        rep += b;
    }
    rep += "\nDisassembly @ PC:\n";
    uint32_t dpc = cpu_.pc & 0x00FFFFFEu;
    for (int i = 0; i < 16 && dpc < ROM_BASE + ROM_SIZE - 4; ++i) {
        uint32_t nextPc = dpc + 2;
        std::string ins = cpu_.disassemble(dpc, &nextPc);
        std::snprintf(b, sizeof(b), "%s $%06X: %s%s\n", i == 0 ? ">" : " ", dpc, ins.c_str(),
                      cpu_.hasBreakpoint(dpc) ? "   [BP]" : "");
        rep += b;
        dpc = (nextPc > dpc) ? nextPc : (dpc + 2);
    }
    rep += "\nRecent instruction trace (oldest -> newest):\n" + cpu_.formatRecentTrace(16) + "\n";
    rep += "\nToolbox trap log (most recent first):\n";
    const auto& tlog = tb_.trapLog();
    int shown = 0;
    for (auto it = tlog.rbegin(); it != tlog.rend() && shown < 64; ++it, ++shown) {
        std::snprintf(b, sizeof(b), "  $%06X [$%04X] %-24s x%-4u %s\n", it->pc & 0x00FFFFFFu, it->trap,
                      it->name.c_str(), it->count, it->detail.c_str());
        rep += b;
    }
    rep += "\n" + tb_.formatCrashDiagnostics() + "\n";
    return rep;
}

std::string ClassicMacApp::buildPPCTraceReport() {
    PPCCPU& ppc = desktop_.ppcCpu();
    PPCToolbox& ppcTb = desktop_.ppcToolbox();
    std::string rep;
    char b[320];
    std::snprintf(b, sizeof(b),
                  "ClassicMac PowerPC Debugger Trace Export\n"
                  "========================================\n"
                  "App: %s\nPC=$%08X  LR=$%08X  CTR=$%08X  CR=$%08X  XER=$%08X  FPSCR=$%08X  MSR=$%08X\n"
                  "Instrs=%llu  Error: %s\n\n",
                  ppcTb.currentAppName().c_str(), ppc.pc, ppc.lr, ppc.ctr, ppc.cr, ppc.xer, ppc.fpscr, ppc.msr,
                  static_cast<unsigned long long>(ppc.totalInstructions),
                  ppc.lastError.empty() ? "(none)" : ppc.lastError.c_str());
    rep += b;
    rep += "GPRs:\n";
    for (int i = 0; i < 16; ++i) {
        std::snprintf(b, sizeof(b), "  r%-2d=$%08X   r%-2d=$%08X\n", i, ppc.gpr[i], i + 16, ppc.gpr[i + 16]);
        rep += b;
    }
    rep += "FPRs:\n";
    for (int i = 0; i < 32; i += 2) {
        std::snprintf(b, sizeof(b), "  f%-2d=%-16.9g [$%016llX]   f%-2d=%-16.9g [$%016llX]\n",
                      i, ppc.fpr[i], static_cast<unsigned long long>(ppc.fprBits(static_cast<uint32_t>(i))),
                      i + 1, ppc.fpr[i + 1], static_cast<unsigned long long>(ppc.fprBits(static_cast<uint32_t>(i + 1))));
        rep += b;
    }
    rep += "\nDisassembly @ PC:\n";
    uint32_t curPc = ppc.pc & 0x00FFFFFCu;
    uint32_t start = (curPc >= 16u) ? (curPc - 16u) : 0u;
    for (int i = 0; i < 16; ++i) {
        uint32_t addr = start + static_cast<uint32_t>(i * 4);
        if (addr >= ROM_BASE + ROM_SIZE - 4u) break;
        uint32_t w = mem_.read32(addr);
        std::snprintf(b, sizeof(b), "%s $%06X: %08X  %s%s\n", addr == curPc ? ">" : " ", addr, w,
                      PPCCPU::disassemble(w, addr).c_str(), ppc.hasBreakpoint(addr) ? "   [BP]" : "");
        rep += b;
    }
    rep += "\nRecent instruction trace:\n" + ppc.formatRecentTrace(32) + "\n";
    rep += "\nCFM import call log (most recent first):\n";
    const auto& clog = ppcTb.callLog();
    int shown = 0;
    for (auto it = clog.rbegin(); it != clog.rend() && shown < 64; ++it, ++shown) {
        std::snprintf(b, sizeof(b), "  PC=$%08X LR=$%08X %s::%s x%u%s\n", it->pc, it->lr, it->library.c_str(),
                      it->symbol.c_str(), it->count, it->idle ? " (idle)" : "");
        rep += b;
    }
    rep += "\n" + ppcTb.formatDiagnostics() + "\n";
    return rep;
}

bool ClassicMacApp::exportTraceReport(const char* archTag, const std::string& text, std::string& outPath) const {
    std::time_t nowT = std::time(nullptr);
    std::tm tmBuf{};
#ifdef _WIN32
    localtime_s(&tmBuf, &nowT);
#else
    localtime_r(&nowT, &tmBuf);
#endif
    char fname[112];
    std::snprintf(fname, sizeof(fname), "classicmac_%s_trace_%04d%02d%02d_%02d%02d%02d.txt", archTag,
                  tmBuf.tm_year + 1900, tmBuf.tm_mon + 1, tmBuf.tm_mday,
                  tmBuf.tm_hour, tmBuf.tm_min, tmBuf.tm_sec);
    outPath = fname;
    std::FILE* f = std::fopen(fname, "wb");
    if (!f) return false;
    size_t wrote = std::fwrite(text.data(), 1, text.size(), f);
    bool ok = (std::fclose(f) == 0) && wrote == text.size();
    return ok;
}

bool ClassicMacApp::saveQuickScreenshotPNG() {
    std::time_t nowT = std::time(nullptr);
    std::tm tmBuf{};
#ifdef _WIN32
    localtime_s(&tmBuf, &nowT);
#else
    localtime_r(&nowT, &tmBuf);
#endif
    char fname[96];
    std::snprintf(fname, sizeof(fname), "classicmac_screenshot_%04d%02d%02d_%02d%02d%02d.png",
                  tmBuf.tm_year + 1900, tmBuf.tm_mon + 1, tmBuf.tm_mday,
                  tmBuf.tm_hour, tmBuf.tm_min, tmBuf.tm_sec);
    const PPCColorCursor* colCur = nullptr;
    const MacCursor* curPtr = resolveActiveCursor(desktop_, tb_, &colCur);
    std::vector<uint8_t> rgb;
    buildRGBFramebuffer(mem_, qd_, phosphor_, curPtr, desktop_.cursorPos(), rgb, colCur);
    int sw = static_cast<int>(mem_.screenWidth());
    int sh = static_cast<int>(mem_.screenHeight());
    if (writeRGBToPNGFile(fname, sw, sh, rgb.data())) {
        screenshotNotice_ = std::string("Saved ") + fname;
        screenshotNoticeUntilMs_ = static_cast<uint64_t>(SDL_GetTicks64()) + 4000u;
        return true;
    }
    alertMsg_ = std::string("Failed to save screenshot to ") + fname;
    return false;
}

void ClassicMacApp::executeFileAction(int mode, const std::string& path) {
    if (path.empty()) return;
    if (mode == 0) {
        std::string msg;
        if (desktop_.mountExternalFile(path, msg)) {
            desktop_.addRecentFile(path);
            saveConfigNow(false);
            screenshotNotice_ = "Opened " + std::filesystem::path(path).filename().string();
            screenshotNoticeUntilMs_ = static_cast<uint64_t>(SDL_GetTicks64()) + 4000u;
        } else {
            alertMsg_ = msg;
        }
    } else if (mode == 1) {
        std::string err;
        if (shaders_.loadCustomFragmentFile(path, err)) {
            customShaderPath_ = path;
            screenshotNotice_ = "Shader " + std::filesystem::path(path).filename().string();
            screenshotNoticeUntilMs_ = static_cast<uint64_t>(SDL_GetTicks64()) + 4000u;
        } else {
            alertMsg_ = err;
        }
    } else if (mode == 2) {
        const PPCColorCursor* colCur = nullptr;
        const MacCursor* curPtr = resolveActiveCursor(desktop_, tb_, &colCur);
        bool isPng = (path.size() >= 4 &&
                      (path.substr(path.size() - 4) == ".png" || path.substr(path.size() - 4) == ".PNG"));
        bool ok = false;
        if (isPng) {
            std::vector<uint8_t> rgb;
            buildRGBFramebuffer(mem_, qd_, phosphor_, curPtr, desktop_.cursorPos(), rgb, colCur);
            ok = writeRGBToPNGFile(path, static_cast<int>(mem_.screenWidth()),
                                   static_cast<int>(mem_.screenHeight()), rgb.data());
        } else {
            const auto* scanMod = shaders_.findModifier("scanlines");
            bool scanOn = scanMod && scanMod->enabled;
            ok = saveFramebufferPPM(mem_, qd_, path, scale_, phosphor_, scanOn, curPtr, desktop_.cursorPos());
        }
        if (ok) {
            screenshotNotice_ = "Saved " + path;
            screenshotNoticeUntilMs_ = static_cast<uint64_t>(SDL_GetTicks64()) + 4000u;
        } else {
            alertMsg_ = "Failed to save screenshot to " + path;
        }
    } else if (mode == 3) {
        std::string msg;
        if (desktop_.mountHostDirectory(path, hostVolumeName_, msg, true)) {
            hostVolumeDir_ = path;
            desktop_.addRecentFile(path);
            saveConfigNow(false);
            screenshotNotice_ = "Mounted folder " + std::filesystem::path(path).filename().string();
            screenshotNoticeUntilMs_ = static_cast<uint64_t>(SDL_GetTicks64()) + 4000u;
        } else {
            alertMsg_ = msg;
        }
    }
}

void ClassicMacApp::handleSDLEvent(const void* sdlEventPtr) {
    const auto& ev = *static_cast<const SDL_Event*>(sdlEventPtr);
    ImGui_ImplSDL2_ProcessEvent(&ev);
    ImGuiIO& io = ImGui::GetIO();

    if (ev.type == SDL_QUIT) {
        running_ = false;
        return;
    }
    if (ev.type == SDL_WINDOWEVENT && window_ && ev.window.windowID == SDL_GetWindowID(window_)) {
        if (ev.window.event == SDL_WINDOWEVENT_CLOSE) {
            running_ = false;
            return;
        }
        if ((ev.window.event == SDL_WINDOWEVENT_RESIZED ||
             ev.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) &&
            autoFitResolution_ && !immersiveMode_) {
            syncAutoFitResolution(ev.window.data1, ev.window.data2);
        }
        if (ev.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
            if (macMouseCaptured_) {
                SDL_CaptureMouse(SDL_FALSE);
                macMouseCaptured_ = false;
                desktop_.onMouseUp(desktop_.cursorPos().h, desktop_.cursorPos().v);
                texDirty_ = true;
            }
            for (int vk = 0; vk < 128; ++vk) {
                if (heldMacKeys_[vk]) {
                    heldMacKeys_[vk] = false;
                    desktop_.setKeyMapBit(static_cast<uint8_t>(vk), false);
                }
            }
            lastKeyDownMacVk_ = -1;
        }
    }

    // Native drag-and-drop (folder, wallpaper image, .frag/.glsl shader, or Mac app/archive/disk/PEF/ELF!)
    if (ev.type == SDL_DROPFILE && ev.drop.file) {
        std::string dropped = ev.drop.file;
        SDL_free(ev.drop.file);
        std::string fname = std::filesystem::path(dropped).filename().string();
        std::error_code ec;
        DropAction act = classifyDropAction(dropped, std::filesystem::is_directory(dropped, ec));
        if (act == DropAction::MountDirectory) {
            executeFileAction(3, dropped);
        } else if (act == DropAction::LoadShader) {
            executeFileAction(1, dropped);
        } else if (act == DropAction::SetWallpaper) {
            desktop_.setWallpaper(dropped);
            saveConfigNow(false);
            screenshotNotice_ = "Set wallpaper " + fname;
            screenshotNoticeUntilMs_ = static_cast<uint64_t>(SDL_GetTicks64()) + 4000u;
            texDirty_ = true;
        } else {
            executeFileAction(0, dropped);
            texDirty_ = true;
        }
        return;
    }

    // Only route mouse/keyboard to the emulated Mac when targeted at our main window
    uint32_t mainId = window_ ? SDL_GetWindowID(window_) : 0;

    if (ev.type == SDL_KEYDOWN) {
        SDL_Keycode sym = ev.key.keysym.sym;
        Uint16 mod = ev.key.keysym.mod;
        bool ctrl  = (mod & KMOD_CTRL) != 0;
        bool alt   = (mod & KMOD_ALT) != 0;
        bool shift = (mod & KMOD_SHIFT) != 0;
        bool gui   = (mod & KMOD_GUI) != 0;

        // Browser DevTools toggle (F12 or Ctrl+Shift+I works globally, even from console input!)
        if (sym == SDLK_F12 || (ctrl && shift && !alt && sym == SDLK_i)) {
            showDevToolsWin_ = !showDevToolsWin_;
            if (showDevToolsWin_) focusDevToolsWin_ = true;
            return;
        }
        // Keyboard Shortcuts cheat sheet (F1 when not typing in a text field)
        if (sym == SDLK_F1 && !io.WantTextInput) {
            showShortcutsWin_ = !showShortcutsWin_;
            return;
        }
        // Toggle host menu/status bar in single-app mode (Ctrl+Shift+M)
        if (ctrl && shift && !alt && sym == SDLK_m) {
            showHostChrome_ = !showHostChrome_;
            menuBarH_ = showHostChrome_ ? 22 : 0;
            statusBarH_ = showHostChrome_ ? 22 : 0;
            texDirty_ = true;
            return;
        }
        // Fullscreen Immersive Mode toggle (Ctrl+Shift+F works globally!)
        if (ctrl && shift && !alt && sym == SDLK_f) {
            setImmersiveMode(!immersiveMode_);
            return;
        }
        // Quick PNG Screenshot (Ctrl+Shift+S works globally!)
        if (ctrl && shift && !alt && sym == SDLK_s) {
            saveQuickScreenshotPNG();
            return;
        }

        // Global Host & Debug Shortcuts (active from ANY window — main or popped-out tool window —
        // whenever not typing inside an ImGui text input!)
        if (!io.WantTextInput) {
            if (ctrl && !alt) {
                if (sym == SDLK_o) { triggerOpenMacFile(); return; }
                if (sym == SDLK_q) { running_ = false; return; }
                if (sym == SDLK_k) { desktop_.forceQuitApp(); cpuPaused_ = false; return; }
                if (sym == SDLK_r) { desktop_.reset(false); cpuPaused_ = false; audio_.playStartupChime(); return; }
                if (sym == SDLK_m) {
                    desktop_.setColorMode(!desktop_.colorMode());
                    if (desktop_.isRunning68kApp()) tb_.drawAppChrome();
                    return;
                }
                if (sym == SDLK_h) {
                    if (!desktop_.isRunning68kApp()) desktop_.setHiResMode(!desktop_.hiResMode());
                    return;
                }
                if (sym == SDLK_g) { showShaderWin_ = !showShaderWin_; if (showShaderWin_) focusShaderWin_ = true; return; }
                if (sym == SDLK_d) { showDebugWin_ = !showDebugWin_; if (showDebugWin_) focusDebugWin_ = true; return; }
                if (sym == SDLK_p) {
                    if (!showDebugWin_ || debugArchTab_ != 1) {
                        showDebugWin_ = true;
                        debugArchTab_ = 1;
                        debugRequestTabSwitch_ = true;
                        focusDebugWin_ = true;
                    } else {
                        showDebugWin_ = false;
                    }
                    return;
                }
                if (sym == SDLK_e) { showMemWin_ = !showMemWin_; if (showMemWin_) focusMemWin_ = true; return; }
                if (sym == SDLK_EQUALS || sym == SDLK_PLUS || sym == SDLK_KP_PLUS) { zoomWindowBy(1.25); return; }
                if (sym == SDLK_MINUS || sym == SDLK_KP_MINUS) { zoomWindowBy(0.8); return; }
            }
            if (sym == SDLK_F5) {
                if (cpuPaused_) {
                    if (desktop_.isRunningPPCApp()) snapshotPPCDbgRegs();
                    else if (tb_.isAppRunning())    snapshot68kDbgRegs();
                }
                cpuPaused_ = !cpuPaused_;
                return;
            }
            if (showDebugWin_ && (desktop_.isRunning68kApp() || desktop_.isRunningPPCApp())) {
                if (desktop_.isRunningPPCApp()) {
                    auto& ppc = desktop_.ppcCpu();
                    if (sym == SDLK_F8) {
                        cpuPaused_ = true;
                        if (!ppc.halted) {
                            snapshotPPCDbgRegs();
                            if (mod & KMOD_SHIFT) ppc.stepOut();
                            else ppc.stepOver();
                            texDirty_ = true;
                        }
                        return;
                    }
                    if (sym == SDLK_F10) {
                        cpuPaused_ = true;
                        if (!ppc.halted) { snapshotPPCDbgRegs(); ppc.step(); texDirty_ = true; }
                        return;
                    }
                    if (sym == SDLK_F11) {
                        cpuPaused_ = true;
                        snapshotPPCDbgRegs();
                        for (int si = 0; si < 10 && !ppc.halted; ++si) {
                            ppc.step();
                            if (si > 0 && (ppc.hitBreakpoint || ppc.hitWatchpoint)) break;
                        }
                        texDirty_ = true;
                        return;
                    }
                } else if (tb_.isAppRunning()) {
                    if (sym == SDLK_F10) {
                        cpuPaused_ = true;
                        snapshot68kDbgRegs();
                        if (!cpu_.halted) cpu_.step();
                        qd_.drawDesktopCorners();
                        texDirty_ = true;
                        return;
                    }
                    if (sym == SDLK_F11) {
                        cpuPaused_ = true;
                        snapshot68kDbgRegs();
                        for (int si = 0; si < 10 && !cpu_.halted && tb_.isAppRunning(); ++si) {
                            cpu_.step();
                            if (si > 0 && (cpu_.hitBreakpoint || cpu_.hitWatchpoint)) break;
                        }
                        qd_.drawDesktopCorners();
                        texDirty_ = true;
                        return;
                    }
                }
            }
        }

        if (ev.key.windowID != mainId) return;
        if (io.WantCaptureKeyboard) return;

        // Pace host auto-repeat with the Mouse & Keyboard control panel (delay before repeat, repeat interval)
        {
            uint32_t now = SDL_GetTicks();
            if (ev.key.repeat == 0) {
                keyFirstDownMs_ = now;
                keyLastRepeatMs_ = now;
                dropTextRepeat_ = false;
            } else {
                bool ok = (now - keyFirstDownMs_) >= static_cast<uint32_t>(desktop_.keyRepeatDelayMs()) &&
                          (now - keyLastRepeatMs_) >= static_cast<uint32_t>(desktop_.keyRepeatIntervalMs());
                dropTextRepeat_ = !ok;
                if (!ok) return;
                keyLastRepeatMs_ = now;
            }
        }

        // Drive live Apple ADB KeyMap immediately for EVERY key (Space, WASD, arrows, modifiers, numpad!)
        int macVk = sdlScancodeToMacKeyCode(static_cast<int>(ev.key.keysym.scancode));
        lastKeyDownMacVk_ = macVk;
        if (macVk >= 0 && macVk < 128) {
            heldMacKeys_[macVk] = true;
            desktop_.setKeyMapBit(static_cast<uint8_t>(macVk), true);
        }
        uint8_t macKeyCode = (macVk >= 0 && macVk < 128) ? static_cast<uint8_t>(macVk) : 0xFFu;

        // Special & navigation keys -> exact Classic Macintosh ASCII codes!
        uint8_t ascii = 0;
        switch (sym) {
            case SDLK_BACKSPACE: ascii = 8; break;
            case SDLK_DELETE:    ascii = 127; break;
            case SDLK_RETURN:
            case SDLK_KP_ENTER:  ascii = '\r'; break;
            case SDLK_ESCAPE:    ascii = 27; break;
            case SDLK_TAB:       ascii = '\t'; break;
            case SDLK_HOME:      ascii = 1; break;
            case SDLK_END:       ascii = 4; break;
            case SDLK_PAGEUP:    ascii = 11; break;
            case SDLK_PAGEDOWN:  ascii = 12; break;
            case SDLK_LEFT:      ascii = 28; break;
            case SDLK_RIGHT:     ascii = 29; break;
            case SDLK_UP:        ascii = 30; break;
            case SDLK_DOWN:      ascii = 31; break;
            default:
                // Forward Cmd/Ctrl/Alt+letter shortcuts (e.g. Cmd+N, Ctrl+C/X/V/W) since SDL_TEXTINPUT won't fire
                if ((ctrl || gui || alt) && sym >= 32 && sym < 127) {
                    ascii = static_cast<uint8_t>(sym);
                }
                break;
        }
        if (ascii != 0) {
            desktop_.onKeyDown(ascii, macKeyCode, shift, gui || alt || ctrl);
        }
        return;
    }

    if (ev.type == SDL_TEXTINPUT && ev.text.windowID == mainId) {
        if (io.WantCaptureKeyboard) return;
        if (dropTextRepeat_) { dropTextRepeat_ = false; return; } // auto-repeat paced out above
        bool shift = (SDL_GetModState() & KMOD_SHIFT) != 0;
        for (const char* p = ev.text.text; *p; ++p) {
            uint8_t ch = static_cast<uint8_t>(*p);
            if (ch >= 32 && ch < 127) {
                // Only attach the real ADB keycode when that key is actively held (so SDL_KEYUP will clear it);
                // otherwise pass 0xFF so IME/synthetic text commits never leave a KeyMap bit stuck or touch bit 0!
                uint8_t vk = (lastKeyDownMacVk_ >= 0 && lastKeyDownMacVk_ < 128 && heldMacKeys_[lastKeyDownMacVk_])
                                 ? static_cast<uint8_t>(lastKeyDownMacVk_)
                                 : 0xFFu;
                desktop_.onKeyDown(ch, vk, shift, false);
            }
        }
        return;
    }

    if (ev.type == SDL_KEYUP) {
        int macVk = sdlScancodeToMacKeyCode(static_cast<int>(ev.key.keysym.scancode));
        if (macVk >= 0 && macVk < 128) {
            heldMacKeys_[macVk] = false;
            desktop_.setKeyMapBit(static_cast<uint8_t>(macVk), false);
        }
        if (lastKeyDownMacVk_ == macVk) lastKeyDownMacVk_ = -1;
        if (ev.key.windowID != mainId || io.WantCaptureKeyboard) return;
        SDL_Keycode sym = ev.key.keysym.sym;
        uint8_t ch = (sym >= 32 && sym < 127) ? static_cast<uint8_t>(sym) : 0;
        uint8_t macKeyCode = (macVk >= 0 && macVk < 128) ? static_cast<uint8_t>(macVk) : 0xFFu;
        desktop_.onKeyUp(ch, macKeyCode);
        return;
    }

    auto eventWindowCoords = [&](uint32_t evWinId, int rawX, int rawY, int& outWx, int& outWy) {
        if (evWinId == mainId || !window_) {
            outWx = rawX;
            outWy = rawY;
            return;
        }
        // When dragging with mouse capture across a secondary viewport / outside the main window,
        // map global mouse coordinates back into main-window coordinates.
        int gx = 0, gy = 0, winX = 0, winY = 0;
        SDL_GetGlobalMouseState(&gx, &gy);
        SDL_GetWindowPosition(window_, &winX, &winY);
        outWx = gx - winX;
        outWy = gy - winY;
    };

    if (ev.type == SDL_MOUSEMOTION && (ev.motion.windowID == mainId || macMouseCaptured_)) {
        int wx = 0, wy = 0, mx = 0, my = 0;
        eventWindowCoords(ev.motion.windowID, ev.motion.x, ev.motion.y, wx, wy);
        windowToMacCoords(wx, wy, mx, my);
        if (macMouseCaptured_ || !io.WantCaptureMouse) {
            bool down = macMouseCaptured_ || ((ev.motion.state & SDL_BUTTON_LMASK) != 0);
            desktop_.onMouseMove(mx, my, down);
            if (down) texDirty_ = true;
        }
        return;
    }

    if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.windowID == mainId && ev.button.button == SDL_BUTTON_LEFT) {
        if (io.WantCaptureMouse) return;
        int mx = 0, my = 0;
        if (!windowToMacCoords(ev.button.x, ev.button.y, mx, my)) return;
        macMouseCaptured_ = true;
        SDL_CaptureMouse(SDL_TRUE);
        texDirty_ = true;
        SDL_Keymod mod = SDL_GetModState();
        bool shift = (mod & KMOD_SHIFT) != 0;
        bool cmd   = (mod & (KMOD_CTRL | KMOD_GUI | KMOD_ALT)) != 0;
        bool dbl   = desktop_.registerClickAndCheckDouble(mx, my); // live Mouse control panel threshold
        desktop_.onMouseDown(mx, my, shift, cmd, dbl);
        return;
    }

    if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.windowID == mainId && ev.button.button == SDL_BUTTON_RIGHT) {
        if (io.WantCaptureMouse) return;
        int mx = 0, my = 0;
        if (!windowToMacCoords(ev.button.x, ev.button.y, mx, my)) return;
        texDirty_ = true;
        desktop_.onRightClick(mx, my);
        return;
    }

    if (ev.type == SDL_MOUSEBUTTONUP && ev.button.button == SDL_BUTTON_LEFT &&
        (ev.button.windowID == mainId || macMouseCaptured_)) {
        bool wasCaptured = macMouseCaptured_;
        if (macMouseCaptured_) {
            SDL_CaptureMouse(SDL_FALSE);
            macMouseCaptured_ = false;
        }
        if (!wasCaptured && io.WantCaptureMouse) return;
        int wx = 0, wy = 0, mx = 0, my = 0;
        eventWindowCoords(ev.button.windowID, ev.button.x, ev.button.y, wx, wy);
        windowToMacCoords(wx, wy, mx, my);
        texDirty_ = true;
        desktop_.onMouseUp(mx, my);
        return;
    }

    if (ev.type == SDL_MOUSEWHEEL && ev.wheel.windowID == mainId) {
        if (io.WantCaptureMouse) return;
        int dy = ev.wheel.y;
        if (ev.wheel.direction == SDL_MOUSEWHEEL_FLIPPED) dy = -dy;
        // Positive dy in SDL2 is scroll UP; desktop_.onMouseWheel expects positive = scroll DOWN
        texDirty_ = true;
        desktop_.onMouseWheel(-dy);
        return;
    }
}

// =========================================================================
// Dear ImGui Menu Bar, Status Bar, and Multi-Viewport Tool Windows
// =========================================================================

void ClassicMacApp::renderMainMenuBar() {
    // Sync Control Strip / Monitors & Sound alert volume (0..7) live to SDL2 audio output
    if (int av = desktop_.alertVolume(); lastAlertVolume_ >= 0 && av != lastAlertVolume_) {
        lastAlertVolume_ = av;
        audio_.setMuted(av <= 0);
        audio_.setVolume(static_cast<float>(std::clamp(av, 0, 7)) / 7.0f);
    }
    if (!ImGui::BeginMainMenuBar()) return;
    menuBarH_ = static_cast<int>(ImGui::GetWindowHeight());

    if (ImGui::BeginMenu("File")) {
        if (ImGui::MenuItem("Open Mac App or Disk Image...", "Ctrl+O")) triggerOpenMacFile();
        if (ImGui::BeginMenu("Open Recent", !desktop_.recentFiles().empty())) {
            const auto rec = desktop_.recentFiles();
            for (size_t i = 0; i < rec.size() && i < 8u; ++i) {
                std::string label = std::filesystem::path(rec[i]).filename().string();
                if (label.empty()) label = rec[i];
                label += "##recent" + std::to_string(i);
                if (ImGui::MenuItem(label.c_str())) {
                    cpuPaused_ = false;
                    std::error_code ec;
                    executeFileAction(std::filesystem::is_directory(rec[i], ec) ? 3 : 0, rec[i]);
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", rec[i].c_str());
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Clear Recent")) {
                desktop_.setRecentFiles({});
                saveConfigNow(false);
            }
            ImGui::EndMenu();
        }
        if (ImGui::MenuItem("Extract Archive (.sit, .hqx)...")) triggerExtractArchive();
        if (ImGui::MenuItem("Mount Host Folder as Volume...")) triggerMountHostFolder();
        ImGui::Separator();
        if (ImGui::MenuItem("Save Screenshot...", "Ctrl+Shift+S")) saveQuickScreenshotPNG();
        if (ImGui::MenuItem("Save Screenshot As (PNG/PPM)...")) triggerSaveScreenshot();
        ImGui::Separator();
        if (ImGui::MenuItem("Save Settings (classicmac.ini)")) saveConfigNow(true);
        ImGui::Separator();
        if (ImGui::MenuItem("Quit", "Ctrl+Q")) running_ = false;
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Emulator")) {
        if (ImGui::MenuItem("Open Mac App or Disk Image...", "Ctrl+O")) triggerOpenMacFile();
        if (ImGui::MenuItem("Extract Archive (.sit, .hqx)...")) triggerExtractArchive();
        if (ImGui::MenuItem("Mount Host Folder as Volume...")) triggerMountHostFolder();
        if (ImGui::MenuItem("Save Settings (classicmac.ini)")) saveConfigNow(true);
        ImGui::Separator();
        if (ImGui::BeginMenu("Launch PPC Demo")) {
            if (ImGui::MenuItem("Graphing Calculator (PPC)")) { cpuPaused_ = false; launchBuiltinPPCDemo("graphcalc-ppc"); }
            if (ImGui::MenuItem("MacWeb (PPC)")) { cpuPaused_ = false; desktop_.launchBuiltinPPCApp("browser-ppc"); }
            if (ImGui::MenuItem("Mandelbrot (PPC)")) { cpuPaused_ = false; launchBuiltinPPCDemo("mandelbrot-ppc"); }
            if (ImGui::MenuItem("QuickDraw (PPC)")) { cpuPaused_ = false; launchBuiltinPPCDemo("quickdraw-ppc"); }
            if (ImGui::MenuItem("Bounce (PPC)")) { cpuPaused_ = false; launchBuiltinPPCDemo("bounce-ppc"); }
            if (ImGui::MenuItem("Raytracer (PPC)")) { cpuPaused_ = false; launchBuiltinPPCDemo("raytrace-ppc"); }
            if (ImGui::MenuItem("Synth (PPC)")) { cpuPaused_ = false; launchBuiltinPPCDemo("synth-ppc"); }
            if (ImGui::MenuItem("Life (PPC)")) { cpuPaused_ = false; launchBuiltinPPCDemo("life-ppc"); }
            if (ImGui::MenuItem("3D Solid (PPC)")) { cpuPaused_ = false; launchBuiltinPPCDemo("cube3d-ppc"); }
            if (ImGui::MenuItem("Plasma & Fire (PPC)")) { cpuPaused_ = false; launchBuiltinPPCDemo("plasma-ppc"); }
            if (ImGui::MenuItem("Particle Physics (PPC)")) { cpuPaused_ = false; launchBuiltinPPCDemo("particles-ppc"); }
            if (ImGui::MenuItem("3D Maze (PPC)")) { cpuPaused_ = false; launchBuiltinPPCDemo("maze3d-ppc"); }
            if (ImGui::MenuItem("Brick Breaker (PPC)")) { cpuPaused_ = false; launchBuiltinPPCDemo("breakout-ppc"); }
            if (ImGui::MenuItem("Falling Blocks (PPC)")) { cpuPaused_ = false; launchBuiltinPPCDemo("blocks-ppc"); }
            if (ImGui::MenuItem("Space Rocks (PPC)")) { cpuPaused_ = false; launchBuiltinPPCDemo("asteroids-ppc"); }
            if (ImGui::MenuItem("Reversi AI (PPC)")) { cpuPaused_ = false; launchBuiltinPPCDemo("reversi-ppc"); }
            if (ImGui::MenuItem("Neon Snake (PPC)")) { cpuPaused_ = false; launchBuiltinPPCDemo("snake-ppc"); }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Launch 68k Demo")) {
            if (ImGui::MenuItem("MacWeb Browser (68000)")) { cpuPaused_ = false; desktop_.launchBuiltin68kApp("browser"); }
            if (ImGui::MenuItem("Bounce (68000)")) { cpuPaused_ = false; desktop_.launchBuiltin68kApp("bounce"); }
            if (ImGui::MenuItem("QuickDraw Showcase (68000)")) { cpuPaused_ = false; desktop_.launchBuiltin68kApp("qd"); }
            if (ImGui::MenuItem("Moire Art (68000)")) { cpuPaused_ = false; desktop_.launchBuiltin68kApp("moire"); }
            if (ImGui::MenuItem("Hello Macintosh (68000)")) { cpuPaused_ = false; desktop_.launchBuiltin68kApp("hello"); }
            ImGui::EndMenu();
        }
        if (ImGui::MenuItem("Force Quit Running App", "Ctrl+K", false, desktop_.isRunning68kApp())) {
            desktop_.forceQuitApp();
        }
        if (ImGui::MenuItem("Reset Macintosh", "Ctrl+R")) {
            desktop_.reset(false);
            cpuPaused_ = false;
            audio_.playStartupChime();
        }
        bool turbo = desktop_.turboSpeed();
        if (ImGui::MenuItem("Turbo 68k CPU (Full Speed)", nullptr, &turbo)) {
            desktop_.setTurboSpeed(turbo);
            saveConfigNow(false);
        }
        if (ImGui::BeginMenu("CPU Architecture (Fat Apps)")) {
            ArchPref ap = desktop_.archPref();
            if (ImGui::MenuItem("Auto (Prefer PowerPC)", nullptr, ap == ArchPref::Auto)) {
                desktop_.setArchPref(ArchPref::Auto);
                saveConfigNow(false);
            }
            if (ImGui::MenuItem("PowerPC (G3 / PEF)", nullptr, ap == ArchPref::PPC)) {
                desktop_.setArchPref(ArchPref::PPC);
                saveConfigNow(false);
            }
            if (ImGui::MenuItem("Motorola 68000 / 68020", nullptr, ap == ArchPref::M68k)) {
                desktop_.setArchPref(ArchPref::M68k);
                saveConfigNow(false);
            }
            ImGui::EndMenu();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Copy to Host Clipboard", "Ctrl+C")) desktop_.copyToHostClipboard();
        if (ImGui::MenuItem("Cut to Host Clipboard", "Ctrl+X")) desktop_.cutToHostClipboard();
        if (ImGui::MenuItem("Paste from Host Clipboard", "Ctrl+V")) desktop_.pasteFromHostClipboard();
        ImGui::Separator();
        if (ImGui::MenuItem("Save Screenshot (PNG)...", "Ctrl+Shift+S")) saveQuickScreenshotPNG();
        ImGui::Separator();
        if (ImGui::MenuItem("Quit", "Ctrl+Q")) running_ = false;
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("View")) {
        bool color = desktop_.colorMode();
        if (ImGui::MenuItem("Color Mac OS 7.5.5 (Color QuickDraw)", "Ctrl+M", &color)) {
            desktop_.setColorMode(color);
            if (desktop_.isRunning68kApp()) tb_.drawAppChrome();
        }
        bool hiRes = desktop_.hiResMode();
        if (ImGui::MenuItem("High-Resolution Mode (1024x684 Daily Driver)", "Ctrl+H", &hiRes, !desktop_.isRunning68kApp())) {
            desktop_.setHiResMode(hiRes);
        }
        bool force640 = tb_.force640x480();
        if (ImGui::MenuItem("Force 640x480 256-Color Mode (Mac II)", nullptr, &force640)) {
            desktop_.setForce640x480(force640);
            saveConfigNow(false);
        }
        if (ImGui::BeginMenu("Display Resolution")) {
            bool autoFit = autoFitResolution_;
            if (ImGui::MenuItem("Auto-Fit Window", nullptr, &autoFit, !immersiveMode_)) {
                autoFitResolution_ = autoFit;
                if (autoFitResolution_ && window_) {
                    int cw = 0, ch = 0;
                    SDL_GetWindowSize(window_, &cw, &ch);
                    syncAutoFitResolution(cw, ch);
                }
                saveConfigNow(false);
            }
            ImGui::Separator();
            struct ResPreset { const char* label; int w; int h; };
            static constexpr ResPreset kPresets[] = {
                {"512x342 (Classic Mac Plus)", 512, 342},
                {"640x480 (Macintosh II)",     640, 480},
                {"800x600 (SVGA)",             800, 600},
                {"1024x684 (Daily Driver)",   1024, 684},
                {"1280x800 (WXGA)",           1280, 800},
                {"1440x900 (Widescreen)",     1440, 900},
                {"1920x1080 (Full HD)",       1920, 1080},
                {"2560x1440 (QHD)",           2560, 1440},
            };
            const int curW = static_cast<int>(mem_.screenWidth());
            const int curH = static_cast<int>(mem_.screenHeight());
            const bool canChange = !desktop_.isRunning68kApp() && !desktop_.isRunningPPCApp();
            for (const auto& p : kPresets) {
                bool sel = (!autoFitResolution_ && curW == p.w && curH == p.h);
                if (ImGui::MenuItem(p.label, nullptr, sel, canChange)) {
                    autoFitResolution_ = false;
                    applyDisplayResolution(p.w, p.h, /*resizeWindow=*/!immersiveMode_, /*persist=*/true);
                }
            }
            ImGui::EndMenu();
        }
        bool imm = immersiveMode_;
        if (ImGui::MenuItem("Immersive Mode (Fullscreen)", "Ctrl+Shift+F", &imm)) {
            setImmersiveMode(imm);
        }
        ImGui::Separator();
        if (ImGui::MenuItem("GPU Shader Modifiers...", "Ctrl+G", &showShaderWin_) && showShaderWin_) {
            focusShaderWin_ = true;
        }
        if (ImGui::MenuItem("PowerPC Debugger...", "Ctrl+P")) {
            showDebugWin_ = true;
            debugArchTab_ = 1;
            debugRequestTabSwitch_ = true;
            focusDebugWin_ = true;
        }
        if (ImGui::MenuItem("Browser DevTools...", "F12", &showDevToolsWin_) && showDevToolsWin_) {
            focusDevToolsWin_ = true;
        }
        if (ImGui::MenuItem("Classic CRT Shader Preset")) shaders_.applyClassicCRTPreset();
        if (ImGui::MenuItem("Clean (No Shaders)")) shaders_.resetAll();
        ImGui::Separator();
        ImGui::MenuItem("Dynamic Scale (Fit Window)", nullptr, &dynamicScale_);
        ImGui::MenuItem("Sharp Pixel Scaling (1:1 Snap + Anti-Shimmer)", nullptr, &sharpScale_);
        ImGui::MenuItem("GPU Linear Filtering (Soft Blur)", nullptr, &smoothFilter_);
        if (ImGui::MenuItem("Zoom In (+25%)", "Ctrl+=")) zoomWindowBy(1.25);
        if (ImGui::MenuItem("Zoom Out (-20%)", "Ctrl+-")) zoomWindowBy(0.8);
        ImGui::Separator();
        if (ImGui::MenuItem("Snap to 1x (512x342)")) snapWindowToScale(1);
        if (ImGui::MenuItem("Snap to 2x (1024x684)")) snapWindowToScale(2);
        if (ImGui::MenuItem("Snap to 3x (1536x1026)")) snapWindowToScale(3);
        ImGui::Separator();
        ImGui::MenuItem("Performance HUD (FPS / MIPS / Sparkline)", nullptr, &showPerfHud_);
        ImGui::Separator();
        ImGui::MenuItem("Classic Platinum Bezel", nullptr, &bezel_);
        if (ImGui::BeginMenu("Monochrome Phosphor")) {
            if (ImGui::MenuItem("Classic P4 CRT (Cool White)", nullptr, phosphor_ == PhosphorMode::ClassicCRT))
                phosphor_ = PhosphorMode::ClassicCRT;
            if (ImGui::MenuItem("Pure Black & White", nullptr, phosphor_ == PhosphorMode::PureBW))
                phosphor_ = PhosphorMode::PureBW;
            if (ImGui::MenuItem("Warm Vintage Paper", nullptr, phosphor_ == PhosphorMode::WarmPaper))
                phosphor_ = PhosphorMode::WarmPaper;
            ImGui::EndMenu();
        }
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Audio")) {
        bool muted = audio_.isMuted();
        if (ImGui::MenuItem("Mute Sound", nullptr, &muted)) {
            audio_.setMuted(muted);
            int av = muted ? 0 : std::max(1, static_cast<int>(std::lround(audio_.volume() * 7.0f)));
            desktop_.setAlertVolume(av);
            lastAlertVolume_ = desktop_.alertVolume();
        }
        float vol = audio_.volume();
        ImGui::SetNextItemWidth(140.0f);
        if (ImGui::SliderFloat("Volume", &vol, 0.0f, 1.0f, "%.2f")) {
            audio_.setVolume(vol);
            audio_.setMuted(vol <= 0.001f);
            desktop_.setAlertVolume(std::clamp(static_cast<int>(std::lround(vol * 7.0f)), 0, 7));
            lastAlertVolume_ = desktop_.alertVolume();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Play Mac Startup Chime")) audio_.playStartupChime();
        if (ImGui::MenuItem("Test SysBeep")) audio_.playBeep();
        ImGui::Separator();
        ImGui::TextDisabled("Driver: %s", audio_.driverName().c_str());
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Debug")) {
        if (ImGui::MenuItem("68000 / PowerPC CPU Debugger...", "Ctrl+D", &showDebugWin_) && showDebugWin_) {
            focusDebugWin_ = true;
        }
        if (ImGui::MenuItem("PowerPC G3/604 Debugger...", "Ctrl+P")) {
            showDebugWin_ = true;
            debugArchTab_ = 1;
            debugRequestTabSwitch_ = true;
            focusDebugWin_ = true;
        }
        if (ImGui::MenuItem("Main Memory Viewer & Editor...", "Ctrl+E", &showMemWin_) && showMemWin_) {
            focusMemWin_ = true;
        }
        if (ImGui::MenuItem("Browser DevTools...", "F12", &showDevToolsWin_) && showDevToolsWin_) {
            focusDevToolsWin_ = true;
        }
        ImGui::Separator();
        ImGui::MenuItem("Pause Guest CPU", "F5", &cpuPaused_);
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Help")) {
        if (ImGui::MenuItem("Keyboard Shortcuts...", "F1")) showShortcutsWin_ = true;
        ImGui::Separator();
        ImGui::MenuItem("Performance HUD Overlay", nullptr, &showPerfHud_);
        ImGui::EndMenu();
    }

    ImGui::EndMainMenuBar();
}

void ClassicMacApp::renderStatusBar(int winW, int winH) {
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x, vp->Pos.y + static_cast<float>(winH - statusBarH_)));
    ImGui::SetNextWindowSize(ImVec2(static_cast<float>(winW), static_cast<float>(statusBarH_)));
    ImGui::SetNextWindowViewport(vp->ID);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings |
                             ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNav;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 3.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    if (ImGui::Begin("##StatusBar", nullptr, flags)) {
        if (!screenshotNotice_.empty() && static_cast<uint64_t>(SDL_GetTicks64()) < screenshotNoticeUntilMs_) {
            ImGui::TextColored(ImVec4(0.35f, 0.95f, 0.55f, 1.0f), "%s", screenshotNotice_.c_str());
        } else {
            ImGui::TextUnformatted(desktop_.statusText().c_str());
        }
        ImGui::SameLine(std::max(280.0f, static_cast<float>(winW) - 240.0f));
        ImGui::TextDisabled("SDL2+GL | Audio: %s", audio_.isMuted() ? "Muted" : audio_.driverName().c_str());
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

void ClassicMacApp::renderShaderWindow() {
    if (!showShaderWin_) return;
    ImGuiViewport* vp = ImGui::GetMainViewport();
    float initW = std::min(500.0f, std::max(360.0f, vp->Size.x - 48.0f));
    float initH = std::min(400.0f, std::max(280.0f, vp->Size.y - 72.0f));
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + 28.0f, vp->Pos.y + 38.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(initW, initH), ImGuiCond_FirstUseEver);
    if (focusShaderWin_) {
        ImGui::SetNextWindowFocus();
        focusShaderWin_ = false;
    }
    if (!ImGui::Begin("GPU Shader Modifiers (OpenGL GLSL)", &showShaderWin_)) {
        ImGui::End();
        return;
    }

    ImGui::Text("GPU: %s  [%s]", glRendererInfo_.c_str(),
                (glslReady_ && shaderProg_ != 0) ? "GLSL Active" : "Fixed-Function");
    ImGui::Separator();

    if (ImGui::Button("Clean (Off)")) shaders_.resetAll();
    ImGui::SameLine();
    if (ImGui::Button("Classic CRT")) shaders_.applyClassicCRTPreset();
    ImGui::SameLine();
    if (ImGui::Button("Amber P3")) {
        shaders_.resetAll();
        shaders_.setEnabled("curvature", true);
        shaders_.setEnabled("scanlines", true);
        shaders_.setEnabled("bloom", true);
        shaders_.setEnabled("amber", true);
        shaders_.setEnabled("vignette", true);
    }
    ImGui::SameLine();
    if (ImGui::Button("Load .frag...")) triggerLoadShaderFile();
    ImGui::SameLine();
    if (ImGui::Button("Clear Custom")) shaders_.clearCustomFragment();

    ImGui::Separator();
    const auto& mods = shaders_.modifiers();
    for (size_t i = 0; i < mods.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        bool en = mods[i].enabled;
        if (ImGui::Checkbox(mods[i].name.c_str(), &en)) {
            shaders_.setEnabled(mods[i].id, en);
        }
        ImGui::SameLine(200.0f);
        float inten = mods[i].intensity;
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::SliderFloat("##int", &inten, 0.0f, 1.0f, "%.2f")) {
            shaders_.setIntensity(mods[i].id, inten);
        }
        ImGui::PopID();
    }

    ImGui::Separator();
    if (!lastShaderError_.empty()) {
        ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "GLSL Error: %s", lastShaderError_.c_str());
    } else if (shaders_.hasCustomFragment()) {
        ImGui::TextColored(ImVec4(0.4f, 0.9f, 0.5f, 1.0f), "Custom Shader Active: %s", shaders_.customFragmentName().c_str());
    } else {
        ImGui::TextWrapped("Stack modifiers live on GPU, drag this window outside for a separate OS window, or load a custom .frag file.");
    }
    ImGui::End();
}

void ClassicMacApp::renderDebuggerWindow() {
    if (!showDebugWin_) {
        if (ppcAutoTraceActive_ && !ppcUserTraceOverride_) {
            desktop_.ppcCpu().traceEnabled = false;
            ppcAutoTraceActive_ = false;
        }
        return;
    }
    ImGuiViewport* vp = ImGui::GetMainViewport();
    float initW = std::min(920.0f, std::max(540.0f, vp->Size.x - 48.0f));
    float initH = std::min(620.0f, std::max(360.0f, vp->Size.y - 72.0f));
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + 24.0f, vp->Pos.y + 36.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(initW, initH), ImGuiCond_FirstUseEver);
    if (focusDebugWin_) {
        ImGui::SetNextWindowFocus();
        focusDebugWin_ = false;
    }
    if (!ImGui::Begin("CPU Debugger (Motorola 68000 & PowerPC G3/604)", &showDebugWin_)) {
        if (ppcAutoTraceActive_ && !ppcUserTraceOverride_) {
            desktop_.ppcCpu().traceEnabled = false;
            ppcAutoTraceActive_ = false;
        }
        ImGui::End();
        return;
    }

    const bool ppcRunning  = desktop_.isRunningPPCApp();
    const bool m68kRunning = tb_.isAppRunning();
    if (ppcRunning && !lastSawPPCActive_) {
        debugArchTab_ = 1;
        debugRequestTabSwitch_ = true;
    }
    lastSawPPCActive_ = ppcRunning;

    // Update rolling live PowerPC & 68000 MIPS every 0.25s
    {
        double nowSec = ImGui::GetTime();
        uint64_t curPpc = desktop_.ppcCpu().totalInstructions;
        if (ppcMipsLastSec_ <= 0.0 || curPpc < ppcMipsLastInsns_) {
            ppcMipsLastSec_ = nowSec;
            ppcMipsLastInsns_ = curPpc;
            ppcLiveMips_ = 0.0;
        } else if (nowSec - ppcMipsLastSec_ >= 0.25) {
            double dt = nowSec - ppcMipsLastSec_;
            ppcLiveMips_ = static_cast<double>(curPpc - ppcMipsLastInsns_) / (dt * 1e6);
            ppcMipsLastSec_ = nowSec;
            ppcMipsLastInsns_ = curPpc;
        }
        uint64_t cur68k = cpu_.totalInstructions;
        if (m68kMipsLastSec_ <= 0.0 || cur68k < m68kMipsLastInsns_) {
            m68kMipsLastSec_ = nowSec;
            m68kMipsLastInsns_ = cur68k;
            m68kLiveMips_ = 0.0;
        } else if (nowSec - m68kMipsLastSec_ >= 0.25) {
            double dt = nowSec - m68kMipsLastSec_;
            m68kLiveMips_ = static_cast<double>(cur68k - m68kMipsLastInsns_) / (dt * 1e6);
            m68kMipsLastSec_ = nowSec;
            m68kMipsLastInsns_ = cur68k;
        }
    }

    if (ImGui::BeginTabBar("##CpuArchTabs")) {
        ImGuiTabItemFlags f68k = (debugRequestTabSwitch_ && debugArchTab_ == 0) ? ImGuiTabItemFlags_SetSelected : 0;
        ImGuiTabItemFlags fPpc = (debugRequestTabSwitch_ && debugArchTab_ == 1) ? ImGuiTabItemFlags_SetSelected : 0;
        debugRequestTabSwitch_ = false;

        // =====================================================================
        // TAB 1: MOTOROLA 68000 DEBUGGER
        // =====================================================================
        if (ImGui::BeginTabItem("Motorola 68000", nullptr, f68k)) {
            debugArchTab_ = 0;
            if (ppcAutoTraceActive_ && !ppcUserTraceOverride_) {
                desktop_.ppcCpu().traceEnabled = false;
                ppcAutoTraceActive_ = false;
            }
            if (!m68kRunning) {
                ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.35f, 1.0f), "%s",
                                   ppcRunning ? "PowerPC app active (68000 CPU is idle — switch to PowerPC tab)."
                                              : "Mac OS 7.5.5 HLE Desktop active (68000 CPU is idle until a 68k app runs).");
                if (ImGui::SmallButton("Launch Bounce")) { cpuPaused_ = false; desktop_.launchBuiltin68kApp("bounce"); }
                ImGui::SameLine();
                if (ImGui::SmallButton("Launch MacWeb (68k)")) { cpuPaused_ = false; desktop_.launchBuiltin68kApp("browser"); }
                ImGui::SameLine();
                if (ImGui::SmallButton("Launch QuickDraw")) { cpuPaused_ = false; desktop_.launchBuiltin68kApp("qd"); }
                ImGui::SameLine();
                if (ImGui::SmallButton("Launch Moire")) { cpuPaused_ = false; desktop_.launchBuiltin68kApp("moire"); }
                ImGui::SameLine();
                if (ImGui::SmallButton("Launch Hello")) { cpuPaused_ = false; desktop_.launchBuiltin68kApp("hello"); }
                ImGui::Separator();
            }

            auto step68kN = [&](int n) {
                cpuPaused_ = true;
                if (!m68kRunning) return;
                snapshot68kDbgRegs();
                for (int i = 0; i < n && !cpu_.halted && tb_.isAppRunning(); ++i) {
                    if (i > 0 && cpu_.hasBreakpoint(cpu_.pc)) {
                        cpu_.hitBreakpoint = true;
                        cpu_.lastBreakpointPc = cpu_.pc & 0x00FFFFFFu;
                        break;
                    }
                    cpu_.step();
                    if (cpu_.hitWatchpoint) break;
                }
                qd_.drawDesktopCorners();
                texDirty_ = true;
            };

            if (ImGui::Button(cpuPaused_ ? "Resume (F5)" : "Pause (F5)")) {
                if (cpuPaused_) snapshot68kDbgRegs();
                cpuPaused_ = !cpuPaused_;
            }
            ImGui::SameLine();
            if (ImGui::Button("Step 1 (F10)")) step68kN(1);
            ImGui::SameLine();
            if (ImGui::Button("Step 10 (F11)")) step68kN(10);
            ImGui::SameLine();
            if (ImGui::Button("Step 100")) step68kN(100);
            ImGui::SameLine();
            if (ImGui::Button("Next Trap")) {
                cpuPaused_ = true;
                if (m68kRunning && !cpu_.halted) {
                    snapshot68kDbgRegs();
                    const auto& logRef = tb_.trapLog();
                    uint64_t beforeSeq = logRef.empty() ? 0u : logRef.back().seq;
                    for (int i = 0; i < 4096 && !cpu_.halted && tb_.isAppRunning(); ++i) {
                        cpu_.step();
                        const auto& curLog = tb_.trapLog();
                        if (!curLog.empty() && curLog.back().seq != beforeSeq) break;
                        if (cpu_.hitWatchpoint) break;
                    }
                    qd_.drawDesktopCorners();
                    texDirty_ = true;
                }
            }
            ImGui::SameLine();
            {
                bool boe68 = tb_.breakOnEvent();
                if (boe68) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.78f, 0.2f, 1.0f));
                if (ImGui::Checkbox("Break on Event", &boe68)) {
                    tb_.setBreakOnEvent(boe68);
                    regEditStatus_ = boe68 ? "Armed: click/type in Mac window to break in live 68k handler!"
                                           : "Break on Event disarmed";
                }
                if (boe68) ImGui::PopStyleColor();
            }
            ImGui::SameLine();
            if (ImGui::Button("Force Quit App")) { desktop_.forceQuitApp(); cpuPaused_ = false; }
            ImGui::SameLine();
            if (ImGui::Button("Mem @ PC")) {
                memViewAddr_ = (cpu_.pc & 0x00FFFFFFu) & ~0xFu;
                std::snprintf(memJumpHex_, sizeof(memJumpHex_), "%06X", memViewAddr_);
                showMemWin_ = true;
                focusMemWin_ = true;
            }
            ImGui::SameLine();
            if (ImGui::Button("Clear Log")) tb_.clearTrapLog();

            static const char* kRegNames[] = {
                "D0","D1","D2","D3","D4","D5","D6","D7",
                "A0","A1","A2","A3","A4","A5","A6","A7","PC","SR"
            };
            ImGui::SetNextItemWidth(70.0f);
            ImGui::Combo("Reg", &editRegIdx_, kRegNames, 18);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(110.0f);
            bool regEnter = ImGui::InputText("Hex", editRegHex_, sizeof(editRegHex_), ImGuiInputTextFlags_EnterReturnsTrue);
            ImGui::SameLine();
            if (ImGui::Button("Set Reg") || regEnter) {
                uint32_t v = 0;
                if (MemInspector::parseHexU32(editRegHex_, v)) {
                    if (editRegIdx_ < 8) cpu_.d[editRegIdx_] = v;
                    else if (editRegIdx_ < 16) cpu_.a[editRegIdx_ - 8] = v;
                    else if (editRegIdx_ == 16) cpu_.pc = v & 0x00FFFFFFu;
                    else if (editRegIdx_ == 17) cpu_.sr = static_cast<uint16_t>(v & 0xFFFFu);
                    char msg[64];
                    std::snprintf(msg, sizeof(msg), "Set %s = $%08X", kRegNames[editRegIdx_], v);
                    regEditStatus_ = msg;
                } else {
                    regEditStatus_ = "Invalid hex value";
                }
            }
            if (!regEditStatus_.empty()) {
                ImGui::SameLine();
                ImGui::TextDisabled("%s", regEditStatus_.c_str());
            }
            ImGui::SameLine();
            if (ImGui::Button("Copy Debug Report")) {
                std::string rep;
                char b[256];
                std::snprintf(b, sizeof(b), "App: %s | PC=$%06X SR=$%04X | Error: %s\n",
                              tb_.currentAppName().c_str(), cpu_.pc & 0x00FFFFFFu, cpu_.sr,
                              cpu_.lastError.empty() ? "(none)" : cpu_.lastError.c_str());
                rep += b;
                for (int i = 0; i < 8; ++i) {
                    std::snprintf(b, sizeof(b), "D%d=$%08X  A%d=$%08X\n", i, cpu_.d[i], i, cpu_.a[i]);
                    rep += b;
                }
                rep += "Recent: " + cpu_.formatRecentTrace(16) + "\nTraps (recent first):\n";
                const auto& tlog = tb_.trapLog();
                int shown = 0;
                for (auto it = tlog.rbegin(); it != tlog.rend() && shown < 30; ++it, ++shown) {
                    std::snprintf(b, sizeof(b), "  $%06X [$%04X] %s %s\n",
                                  it->pc & 0x00FFFFFFu, it->trap, it->name.c_str(), it->detail.c_str());
                    rep += b;
                }
                rep += tb_.formatCrashDiagnostics();
                SDL_SetClipboardText(rep.c_str());
                regEditStatus_ = "Copied debug report to clipboard";
            }
            ImGui::SameLine();
            if (ImGui::Button("Export Trace...##68")) {
                std::string outPath;
                if (exportTraceReport("68k", build68kTraceReport(), outPath)) regEditStatus_ = "Exported trace to " + outPath;
                else regEditStatus_ = "Failed to write trace file " + outPath;
            }
            if (!cpu_.lastError.empty()) {
                ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "CPU Notice: %s", cpu_.lastError.c_str());
            }
            ImGui::Separator();

            ImGui::BeginChild("##DbgLeft68k", ImVec2(ImGui::GetContentRegionAvail().x * 0.52f, 0), true);
            const char* stateStr = !m68kRunning ? (ppcRunning ? "IDLE (PowerPC app active)" : "IDLE (HLE Desktop)")
                                 : (cpuPaused_ ? "PAUSED" : (cpu_.halted ? "HALTED" : "RUNNING"));
            if (m68kRunning && !cpuPaused_ && !cpu_.halted) {
                ImGui::Text("State: %s (+%llu insns/f) | Live: %.2f MIPS",
                            stateStr, static_cast<unsigned long long>(m68kFrameInsnsDelta_), m68kLiveMips_);
                ImGui::TextDisabled("Total Instrs: %llu", static_cast<unsigned long long>(cpu_.totalInstructions));
            } else {
                ImGui::Text("State: %s   |   Instrs: %llu",
                            stateStr, static_cast<unsigned long long>(cpu_.totalInstructions));
            }
            if (m68kRunning) {
                const char* clockStr = tb_.isSpeedUnlocked() ? "HRES Unlocked"
                                     : (tb_.turboSpeed() ? "Turbo (Full Speed)" : "16 MHz Classic");
                ImGui::TextDisabled("App: %s  |  Clock: %s", tb_.currentAppName().c_str(), clockStr);
                if (!cpuPaused_ && !cpu_.halted && tb_.isIdleEventLoop()) {
                    ImGui::TextColored(ImVec4(1.0f, 0.82f, 0.32f, 1.0f),
                                       "Event Loop Idle — enable 'Break on Event' then click/type to catch live handler PC/ASM!");
                }
            }
            const ImVec4 kAmber68k(1.0f, 0.74f, 0.18f, 1.0f);
            uint32_t curPc68 = cpu_.pc & 0x00FFFFFFu;
            if (m68kPrevValid_ && curPc68 != m68kPrevPc_) {
                ImGui::TextColored(kAmber68k, "PC = $%06X", curPc68);
            } else {
                ImGui::Text("PC = $%06X", curPc68);
            }
            ImGui::SameLine();
            if (m68kPrevValid_ && cpu_.sr != m68kPrevSr_) {
                ImGui::TextColored(kAmber68k, "  SR = $%04X  [%c%c%c%c%c%c]",
                                   cpu_.sr,
                                   (cpu_.sr & sr::S) ? 'S' : 'U',
                                   (cpu_.sr & sr::X) ? 'X' : '-', (cpu_.sr & sr::N) ? 'N' : '-',
                                   (cpu_.sr & sr::Z) ? 'Z' : '-', (cpu_.sr & sr::V) ? 'V' : '-',
                                   (cpu_.sr & sr::C) ? 'C' : '-');
            } else {
                ImGui::Text("  SR = $%04X  [%c%c%c%c%c%c]",
                            cpu_.sr,
                            (cpu_.sr & sr::S) ? 'S' : 'U',
                            (cpu_.sr & sr::X) ? 'X' : '-', (cpu_.sr & sr::N) ? 'N' : '-',
                            (cpu_.sr & sr::Z) ? 'Z' : '-', (cpu_.sr & sr::V) ? 'V' : '-',
                            (cpu_.sr & sr::C) ? 'C' : '-');
            }
            uint32_t curUsp = cpu_.usp & 0x00FFFFFFu;
            uint32_t curSsp = cpu_.ssp & 0x00FFFFFFu;
            if (m68kPrevValid_ && curUsp != m68kPrevUsp_) ImGui::TextColored(kAmber68k, "USP= $%06X", curUsp);
            else ImGui::Text("USP= $%06X", curUsp);
            ImGui::SameLine();
            if (m68kPrevValid_ && curSsp != m68kPrevSsp_) ImGui::TextColored(kAmber68k, "  SSP= $%06X", curSsp);
            else ImGui::Text("  SSP= $%06X", curSsp);
            ImGui::Separator();
            for (int i = 0; i < 8; ++i) {
                bool chD = m68kPrevValid_ && (cpu_.d[i] != m68kPrevD_[static_cast<size_t>(i)]);
                bool chA = m68kPrevValid_ && (cpu_.a[i] != m68kPrevA_[static_cast<size_t>(i)]);
                if (chD) ImGui::TextColored(kAmber68k, "D%d = $%08X", i, cpu_.d[i]);
                else     ImGui::Text("D%d = $%08X", i, cpu_.d[i]);
                ImGui::SameLine(155.0f);
                if (chA) ImGui::TextColored(kAmber68k, "A%d = $%08X", i, cpu_.a[i]);
                else     ImGui::Text("A%d = $%08X", i, cpu_.a[i]);
            }
            ImGui::Separator();
            ImGui::SetNextItemWidth(92.0f);
            bool bp68Enter = ImGui::InputText("##bp68hex", m68kBpAddrHex_, sizeof(m68kBpAddrHex_),
                                              ImGuiInputTextFlags_EnterReturnsTrue);
            ImGui::SameLine();
            if (ImGui::SmallButton("Toggle BP##68") || bp68Enter) {
                uint32_t addr = 0;
                if (MemInspector::parseHexU32(m68kBpAddrHex_, addr)) {
                    cpu_.toggleBreakpoint(addr);
                    char msg[64];
                    std::snprintf(msg, sizeof(msg), "%s 68k BP @ $%06X",
                                  cpu_.hasBreakpoint(addr) ? "Set" : "Cleared", addr & 0x00FFFFFEu);
                    regEditStatus_ = msg;
                }
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("Clear BPs##68")) {
                cpu_.clearBreakpoints();
                regEditStatus_ = "Cleared all 68k breakpoints";
            }
            ImGui::SameLine();
            ImGui::TextDisabled("BPs: %zu", cpu_.breakpoints().size());
            if (m68kDisasmPin_) {
                ImGui::TextColored(ImVec4(0.45f, 0.85f, 1.0f, 1.0f), "Pinned Disassembly @ $%06X", m68kDisasmAddr_);
                ImGui::SameLine();
                if (ImGui::SmallButton("Follow PC##68")) m68kDisasmPin_ = false;
            } else {
                ImGui::TextDisabled("Live 68k Disassembly (@ PC — click . / B to toggle BP):");
            }
            uint32_t livePc68 = cpu_.pc & 0x00FFFFFFu;
            uint32_t dpc = m68kDisasmPin_ ? (m68kDisasmAddr_ & 0x00FFFFFEu) : livePc68;
            for (int i = 0; i < 12 && dpc < ROM_BASE + ROM_SIZE - 4; ++i) {
                uint32_t nextPc = dpc + 2;
                std::string ins = cpu_.disassemble(dpc, &nextPc);
                bool hasBp = cpu_.hasBreakpoint(dpc);
                ImGui::PushID(static_cast<int>(0x68000000u ^ dpc));
                if (hasBp) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.3f, 0.3f, 1.0f));
                if (ImGui::SmallButton(hasBp ? "B" : ".")) {
                    cpu_.toggleBreakpoint(dpc);
                }
                if (hasBp) ImGui::PopStyleColor();
                ImGui::SameLine(0.0f, 2.0f);
                bool isRunTo68 = (cpu_.tempBreakpoint() == dpc);
                if (isRunTo68) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.45f, 0.85f, 1.0f, 1.0f));
                if (ImGui::SmallButton("RunTo") && m68kRunning) {
                    cpu_.setTempBreakpoint(dpc);
                    cpuPaused_ = false;
                    char msg[64];
                    std::snprintf(msg, sizeof(msg), "Running to cursor $%06X...", dpc);
                    regEditStatus_ = msg;
                }
                if (isRunTo68) ImGui::PopStyleColor();
                ImGui::PopID();
                ImGui::SameLine();
                if (dpc == livePc68) ImGui::TextColored(ImVec4(1.0f, 0.9f, 0.35f, 1.0f), "> $%06X: %s", dpc, ins.c_str());
                else if (m68kDisasmPin_ && i == 0) ImGui::TextColored(ImVec4(0.45f, 0.85f, 1.0f, 1.0f), "* $%06X: %s", dpc, ins.c_str());
                else ImGui::Text("  $%06X: %s", dpc, ins.c_str());
                dpc = (nextPc > dpc) ? nextPc : (dpc + 2);
            }
            ImGui::EndChild();

            ImGui::SameLine();
            ImGui::BeginChild("##DbgRight68k", ImVec2(0, 0), true);
            if (ImGui::BeginTabBar("##DbgRight68kTabs")) {
                if (ImGui::BeginTabItem("Trap Log & Trace")) {
                    ImGui::TextDisabled("Recent Executed Instructions:");
                    std::string traceStr = cpu_.formatRecentTrace(8);
                    ImGui::TextWrapped("%s", traceStr.empty() ? "(none)" : traceStr.c_str());
                    ImGui::Separator();
                    ImGui::TextDisabled("A-Line Macintosh Toolbox Trap Log (recent first):");
                    if (tb_.lastActiveTrapPC() != 0u) {
                        ImGui::TextDisabled("Last active non-idle trap: $%06X [$%04X] %s",
                                            tb_.lastActiveTrapPC() & 0x00FFFFFFu, tb_.lastActiveTrapOp(),
                                            Toolbox::trapName(tb_.lastActiveTrapOp()));
                    }
                    ImGui::Separator();
                    const auto& log = tb_.trapLog();
                    for (auto it = log.rbegin(); it != log.rend(); ++it) {
                        if (it->detail.empty()) {
                            ImGui::Text("$%06X  [$%04X]  %s", it->pc & 0x00FFFFFFu, it->trap, it->name.c_str());
                        } else {
                            ImGui::Text("$%06X  [$%04X]  %s  %s", it->pc & 0x00FFFFFFu, it->trap, it->name.c_str(), it->detail.c_str());
                        }
                    }
                    ImGui::EndTabItem();
                }

                if (ImGui::BeginTabItem("Call Stack (A6/A7)")) {
                    ImGui::TextDisabled("Motorola 68000 Call Stack (walking A6 LINK/UNLK frame chain):");
                    ImGui::Separator();
                    uint32_t pc0 = cpu_.pc & 0x00FFFFFFu;
                    uint32_t next0 = pc0 + 2;
                    ImGui::TextColored(ImVec4(1.0f, 0.9f, 0.35f, 1.0f),
                                       "#0  PC=$%06X  %s", pc0, cpu_.disassemble(pc0, &next0).c_str());
                    int frameCount = 0;
                    uint32_t fp = cpu_.a[6] & 0x00FFFFFFu;
                    for (int depth = 1; depth < 20 && fp >= 0x1000u && (fp & 1u) == 0u && fp + 8u <= RAM_SIZE; ++depth) {
                        uint32_t retPc  = mem_.read32(fp + 4u) & 0x00FFFFFFu;
                        uint32_t nextFp = mem_.read32(fp) & 0x00FFFFFFu;
                        if (retPc == 0u || (retPc & 1u) != 0u || retPc >= RAM_SIZE + ROM_SIZE - 4u) break;
                        uint32_t nxt = retPc + 2;
                        ImGui::Text("#%-2d A6=$%06X -> Ret=$%06X  %s",
                                    depth, fp, retPc, cpu_.disassemble(retPc, &nxt).c_str());
                        ++frameCount;
                        if (nextFp <= fp || nextFp == 0u || (nextFp & 1u) != 0u || nextFp + 8u > RAM_SIZE) break;
                        fp = nextFp;
                    }
                    if (frameCount == 0) {
                        ImGui::Separator();
                        ImGui::TextDisabled("Flat/Leaf Frame — Return Candidates on A7 Stack ($%06X):",
                                            cpu_.a[7] & 0x00FFFFFFu);
                        uint32_t sp = cpu_.a[7] & 0x00FFFFFFu;
                        int shown = 0;
                        for (int off = 0; off < 64 && shown < 10 && sp + static_cast<uint32_t>(off) + 4u <= RAM_SIZE; off += 2) {
                            uint32_t cand = mem_.read32(sp + static_cast<uint32_t>(off)) & 0x00FFFFFFu;
                            bool inCode = (cand >= HEAP_BASE && cand < HEAP_END && (cand & 1u) == 0u) ||
                                          (cand >= ROM_BASE  && cand < ROM_BASE + ROM_SIZE - 4u && (cand & 1u) == 0u);
                            if (inCode) {
                                uint32_t nxt = cand + 2;
                                ImGui::Text("SP+$%02X -> $%06X  %s", off, cand, cpu_.disassemble(cand, &nxt).c_str());
                                ++shown;
                            }
                        }
                        if (shown == 0) ImGui::TextDisabled("(no code return addresses on stack)");
                    }
                    ImGui::EndTabItem();
                }

                if (ImGui::BeginTabItem("Watchpoints##68")) {
                    ImGui::TextDisabled("Break when 32-bit emulated RAM word changes (0 overhead when empty):");
                    ImGui::SetNextItemWidth(100.0f);
                    bool wp68Enter = ImGui::InputText("##wp68hex", m68kWpAddrHex_, sizeof(m68kWpAddrHex_),
                                                      ImGuiInputTextFlags_EnterReturnsTrue);
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Add WP##68") || wp68Enter) {
                        uint32_t addr = 0;
                        if (MemInspector::parseHexU32(m68kWpAddrHex_, addr)) {
                            cpu_.addWatchpoint(addr);
                            char msg[64];
                            std::snprintf(msg, sizeof(msg), "Added 68k watchpoint @ $%06X", addr & 0x00FFFFFEu);
                            regEditStatus_ = msg;
                        }
                    }
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Clear WPs##68")) {
                        cpu_.clearWatchpoints();
                        regEditStatus_ = "Cleared all 68k watchpoints";
                    }
                    ImGui::Separator();
                    uint32_t removeAddr = 0xFFFFFFFFu;
                    const auto& wps = cpu_.watchpoints();
                    if (wps.empty()) {
                        ImGui::TextDisabled("(no active 68k data watchpoints)");
                    }
                    for (size_t wi = 0; wi < wps.size(); ++wi) {
                        const auto& wp = wps[wi];
                        uint32_t curV = mem_.read32(wp.addr);
                        ImGui::PushID(static_cast<int>(0x68100000u + wi));
                        if (ImGui::SmallButton("X")) removeAddr = wp.addr;
                        ImGui::SameLine();
                        if (ImGui::SmallButton("Mem")) jumpMemoryTo(wp.addr);
                        ImGui::SameLine();
                        ImGui::Text("$%06X = $%08X", wp.addr, curV);
                        ImGui::PopID();
                    }
                    if (removeAddr != 0xFFFFFFFFu) cpu_.removeWatchpoint(removeAddr);
                    ImGui::EndTabItem();
                }

                if (ImGui::BeginTabItem("Hotspots##68")) {
                    bool prof68 = cpu_.profilerEnabled();
                    if (ImGui::Checkbox("Enable Profiler (0% overhead when off)##68", &prof68)) {
                        cpu_.setProfilerEnabled(prof68);
                    }
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Reset##prof68")) cpu_.clearProfileSamples();
                    ImGui::SameLine();
                    ImGui::TextDisabled("Samples: %llu", static_cast<unsigned long long>(cpu_.profileTotalSamples()));
                    ImGui::Separator();
                    auto spots = cpu_.topHotspots(15);
                    uint64_t totalS = std::max<uint64_t>(1u, cpu_.profileTotalSamples());
                    if (spots.empty()) {
                        ImGui::TextDisabled(prof68 ? "(waiting for 68k execution samples...)" : "(enable profiler above to record top 15 hotspots)");
                    } else if (ImGui::BeginTable("##Hotspots68Tbl", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp)) {
                        ImGui::TableSetupColumn("PC", ImGuiTableColumnFlags_WidthFixed, 68.0f);
                        ImGui::TableSetupColumn("Instruction / Trap", ImGuiTableColumnFlags_WidthStretch, 1.4f);
                        ImGui::TableSetupColumn("Samples", ImGuiTableColumnFlags_WidthFixed, 64.0f);
                        ImGui::TableSetupColumn("%", ImGuiTableColumnFlags_WidthFixed, 84.0f);
                        ImGui::TableSetupColumn("Act", ImGuiTableColumnFlags_WidthFixed, 44.0f);
                        ImGui::TableHeadersRow();
                        for (size_t hi = 0; hi < spots.size(); ++hi) {
                            uint32_t hpc = spots[hi].first;
                            uint64_t hcnt = spots[hi].second;
                            float frac = static_cast<float>(static_cast<double>(hcnt) / static_cast<double>(totalS));
                            uint16_t op = mem_.read16(hpc);
                            std::string sym = ((op & 0xF000u) == 0xA000u)
                                                  ? Toolbox::trapName(op)
                                                  : cpu_.disassemble(hpc);
                            ImGui::TableNextRow();
                            ImGui::TableSetColumnIndex(0); ImGui::Text("$%06X", hpc);
                            ImGui::TableSetColumnIndex(1); ImGui::TextUnformatted(sym.c_str());
                            ImGui::TableSetColumnIndex(2); ImGui::Text("%llu", static_cast<unsigned long long>(hcnt));
                            ImGui::TableSetColumnIndex(3);
                            char pbuf[24];
                            std::snprintf(pbuf, sizeof(pbuf), "%.1f%%", frac * 100.0f);
                            ImGui::ProgressBar(frac, ImVec2(-1.0f, 0.0f), pbuf);
                            ImGui::TableSetColumnIndex(4);
                            ImGui::PushID(static_cast<int>(0x68900000u + hi));
                            if (ImGui::SmallButton("Jump")) {
                                m68kDisasmPin_ = true;
                                m68kDisasmAddr_ = hpc;
                            }
                            ImGui::PopID();
                        }
                        ImGui::EndTable();
                    }
                    ImGui::EndTabItem();
                }
                ImGui::EndTabBar();
            }
            ImGui::EndChild();
            ImGui::EndTabItem();
        }

        // =====================================================================
        // TAB 2: POWERPC G3 / 604 INTERACTIVE DEBUGGER
        // =====================================================================
        if (ImGui::BeginTabItem("PowerPC (G3 / 604)", nullptr, fPpc)) {
            debugArchTab_ = 1;
            auto& ppc   = desktop_.ppcCpu();
            auto& ppcTb = desktop_.ppcToolbox();
            // Auto-enable PPC instruction trace while PowerPC Debugger tab is visible!
            if (!ppc.traceEnabled && !ppcUserTraceOverride_) {
                ppc.traceEnabled = true;
                ppcAutoTraceActive_ = true;
            }

            // Quick-launch PowerPC Showcase Bar
            ImGui::TextDisabled("Quick-Launch PowerPC PEF/CFM:");
            ImGui::SameLine();
            if (ImGui::SmallButton("GraphCalc (PPC)"))  { cpuPaused_ = false; launchBuiltinPPCDemo("graphcalc-ppc"); }
            ImGui::SameLine();
            if (ImGui::SmallButton("MacWeb (PPC)"))     { cpuPaused_ = false; launchBuiltinPPCDemo("browser-ppc"); }
            ImGui::SameLine();
            if (ImGui::SmallButton("Mandelbrot (PPC)")) { cpuPaused_ = false; launchBuiltinPPCDemo("mandelbrot-ppc"); }
            ImGui::SameLine();
            if (ImGui::SmallButton("Bounce (PPC)"))     { cpuPaused_ = false; launchBuiltinPPCDemo("bounce-ppc"); }
            ImGui::SameLine();
            if (ImGui::SmallButton("QuickDraw (PPC)"))  { cpuPaused_ = false; launchBuiltinPPCDemo("quickdraw-ppc"); }
            ImGui::SameLine();
            if (ImGui::SmallButton("Raytracer (PPC)"))  { cpuPaused_ = false; launchBuiltinPPCDemo("raytrace-ppc"); }
            ImGui::SameLine();
            if (ImGui::SmallButton("Synth (PPC)"))      { cpuPaused_ = false; launchBuiltinPPCDemo("synth-ppc"); }
            ImGui::SameLine();
            if (ImGui::SmallButton("Life (PPC)"))       { cpuPaused_ = false; launchBuiltinPPCDemo("life-ppc"); }
            ImGui::SameLine();
            if (ImGui::SmallButton("3D Solid (PPC)"))   { cpuPaused_ = false; launchBuiltinPPCDemo("cube3d-ppc"); }
            ImGui::SameLine();
            if (ImGui::SmallButton("Plasma (PPC)"))     { cpuPaused_ = false; launchBuiltinPPCDemo("plasma-ppc"); }
            ImGui::SameLine();
            if (ImGui::SmallButton("Particles (PPC)"))  { cpuPaused_ = false; launchBuiltinPPCDemo("particles-ppc"); }
            ImGui::SameLine();
            if (ImGui::SmallButton("3D Maze (PPC)"))    { cpuPaused_ = false; launchBuiltinPPCDemo("maze3d-ppc"); }
            ImGui::SameLine();
            if (ImGui::SmallButton("Breakout (PPC)"))   { cpuPaused_ = false; launchBuiltinPPCDemo("breakout-ppc"); }
            ImGui::SameLine();
            if (ImGui::SmallButton("Blocks (PPC)"))     { cpuPaused_ = false; launchBuiltinPPCDemo("blocks-ppc"); }
            ImGui::SameLine();
            if (ImGui::SmallButton("Asteroids (PPC)"))  { cpuPaused_ = false; launchBuiltinPPCDemo("asteroids-ppc"); }
            ImGui::SameLine();
            if (ImGui::SmallButton("Reversi (PPC)"))    { cpuPaused_ = false; launchBuiltinPPCDemo("reversi-ppc"); }
            ImGui::SameLine();
            if (ImGui::SmallButton("Snake (PPC)"))      { cpuPaused_ = false; launchBuiltinPPCDemo("snake-ppc"); }
            ImGui::Separator();

            // Execution Control Toolbar
            if (ImGui::Button(cpuPaused_ ? "Run (F5)##ppc" : "Pause (F5)##ppc")) {
                if (cpuPaused_) snapshotPPCDbgRegs();
                cpuPaused_ = !cpuPaused_;
            }
            ImGui::SameLine();
            if (ImGui::Button("Step 1 (F10)##ppc")) {
                cpuPaused_ = true;
                if (ppcRunning && !ppc.halted) { snapshotPPCDbgRegs(); ppc.step(); texDirty_ = true; }
            }
            ImGui::SameLine();
            if (ImGui::Button("Step 10 (F11)##ppc")) {
                cpuPaused_ = true;
                if (ppcRunning && !ppc.halted) {
                    snapshotPPCDbgRegs();
                    for (int i = 0; i < 10 && !ppc.halted; ++i) {
                        ppc.step();
                        if (i > 0 && (ppc.hitBreakpoint || ppc.hitWatchpoint)) break;
                    }
                    texDirty_ = true;
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Step Over (F8)##ppc")) {
                cpuPaused_ = true;
                if (ppcRunning && !ppc.halted) { snapshotPPCDbgRegs(); ppc.stepOver(); texDirty_ = true; }
            }
            ImGui::SameLine();
            if (ImGui::Button("Step Out (Shift+F8)##ppc")) {
                cpuPaused_ = true;
                if (ppcRunning && !ppc.halted) { snapshotPPCDbgRegs(); ppc.stepOut(); texDirty_ = true; }
            }
            ImGui::SameLine();
            if (ImGui::Button("Reset PPC")) {
                ppcTb.stopApplication();
                ppc.reset();
                ppcPrevValid_ = false;
                cpuPaused_ = false;
                ppcDbgStatus_ = "PowerPC CPU reset";
            }
            ImGui::SameLine();
            if (ImGui::Checkbox("Trace", &ppc.traceEnabled)) {
                ppcUserTraceOverride_ = true;
                ppcAutoTraceActive_ = false;
            }
            ImGui::SameLine();
            {
                bool boePpc = ppcTb.breakOnEvent();
                if (boePpc) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.78f, 0.2f, 1.0f));
                if (ImGui::Checkbox("Break on Event##ppc", &boePpc)) {
                    ppcTb.setBreakOnEvent(boePpc);
                    ppcDbgStatus_ = boePpc ? "Armed: click/type in Mac window to break inside live PPC handler!"
                                           : "Break on Event disarmed";
                }
                if (boePpc) ImGui::PopStyleColor();
            }
            ImGui::SameLine();
            if (ImGui::Button("Copy Report##ppc")) {
                std::string rep;
                char b[256];
                std::snprintf(b, sizeof(b),
                              "PowerPC App: %s | PC=$%08X LR=$%08X CTR=$%08X CR=$%08X XER=$%08X FPSCR=$%08X MSR=$%08X | Instrs=%llu\n",
                              ppcTb.currentAppName().c_str(), ppc.pc, ppc.lr, ppc.ctr, ppc.cr,
                              ppc.xer, ppc.fpscr, ppc.msr, static_cast<unsigned long long>(ppc.totalInstructions));
                rep += b;
                for (int i = 0; i < 16; ++i) {
                    std::snprintf(b, sizeof(b), "r%-2d=$%08X  r%-2d=$%08X\n", i, ppc.gpr[i], i + 16, ppc.gpr[i + 16]);
                    rep += b;
                }
                rep += ppcTb.formatDiagnostics() + "\nRecent:\n" + ppc.formatRecentTrace(24);
                SDL_SetClipboardText(rep.c_str());
                ppcDbgStatus_ = "Copied PowerPC debug report";
            }
            ImGui::SameLine();
            if (ImGui::Button("Export Trace...##ppc")) {
                std::string outPath;
                if (exportTraceReport("ppc", buildPPCTraceReport(), outPath)) ppcDbgStatus_ = "Exported trace to " + outPath;
                else ppcDbgStatus_ = "Failed to write trace file " + outPath;
            }

            // Quick Jump-to-Memory Bar for PC, r1 (sp), r2 (rtoc), r3 (arg0/ret)
            ImGui::TextDisabled("Jump Memory:");
            ImGui::SameLine();
            if (ImGui::SmallButton("PC##jmppc"))     jumpMemoryTo(ppc.pc);
            ImGui::SameLine();
            if (ImGui::SmallButton("r1 (sp)##jmpr1"))   jumpMemoryTo(ppc.gpr[1]);
            ImGui::SameLine();
            if (ImGui::SmallButton("r2 (rtoc)##jmpr2")) jumpMemoryTo(ppc.gpr[2]);
            ImGui::SameLine();
            if (ImGui::SmallButton("r3##jmpr3"))        jumpMemoryTo(ppc.gpr[3]);

            // Live SPR & Decoded CR/XER Banner
            const char* ppcState = !ppcRunning ? (m68kRunning ? "IDLE (68000 app active)" : "IDLE")
                                 : (cpuPaused_ ? "PAUSED" : (ppc.halted ? "HALTED" : "RUNNING"));
            if (ppcRunning && !cpuPaused_ && !ppc.halted) {
                ImGui::Text("State: %s (+%llu insns/f) | App: %s | Instrs: %llu | Live: %.1f MIPS",
                            ppcState, static_cast<unsigned long long>(ppcFrameInsnsDelta_),
                            ppcTb.currentAppName().c_str(),
                            static_cast<unsigned long long>(ppc.totalInstructions), ppcLiveMips_);
                if (ppcTb.isIdleInEventLoop()) {
                    ImGui::TextColored(ImVec4(1.0f, 0.82f, 0.32f, 1.0f),
                                       "Event Loop Idle (waiting at WaitNextEvent) — enable 'Break on Event' then click/type to catch live handler PC/ASM!");
                }
            } else {
                ImGui::Text("State: %s | App: %s | Instrs: %llu | Live: %.1f MIPS",
                            ppcState, ppcRunning ? ppcTb.currentAppName().c_str() : "(none)",
                            static_cast<unsigned long long>(ppc.totalInstructions), ppcLiveMips_);
            }
            if (!ppc.lastError.empty()) {
                ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "PPC Fault: %s", ppc.lastError.c_str());
            } else if (!ppcDbgStatus_.empty()) {
                ImGui::TextColored(ImVec4(0.55f, 0.85f, 1.0f, 1.0f), "%s", ppcDbgStatus_.c_str());
            }

            const ImVec4 kAmber(1.0f, 0.74f, 0.18f, 1.0f);
            auto sprText = [&](const char* fmt, bool changed, uint32_t val) {
                if (ppcPrevValid_ && changed) ImGui::TextColored(kAmber, fmt, val);
                else ImGui::Text(fmt, val);
            };
            sprText("PC=$%08X",  ppc.pc  != ppcPrevPc_,  ppc.pc);  ImGui::SameLine();
            sprText(" LR=$%08X", ppc.lr  != ppcPrevLr_,  ppc.lr);  ImGui::SameLine();
            sprText(" CTR=$%08X", ppc.ctr != ppcPrevCtr_, ppc.ctr); ImGui::SameLine();
            ImGui::Text(" MSR=$%08X  FPSCR=$%08X", ppc.msr, ppc.fpscr);

            if (ppcPrevValid_ && ppc.xer != ppcPrevXer_) {
                ImGui::TextColored(kAmber, "XER=$%08X [%s%s%s]",
                                   ppc.xer,
                                   (ppc.xer & ppc_xer::SO) ? "SO " : "-- ",
                                   (ppc.xer & ppc_xer::OV) ? "OV " : "-- ",
                                   (ppc.xer & ppc_xer::CA) ? "CA"  : "--");
            } else {
                ImGui::Text("XER=$%08X [%s%s%s]",
                            ppc.xer,
                            (ppc.xer & ppc_xer::SO) ? "SO " : "-- ",
                            (ppc.xer & ppc_xer::OV) ? "OV " : "-- ",
                            (ppc.xer & ppc_xer::CA) ? "CA"  : "--");
            }
            ImGui::SameLine();
            sprText("   CR=$%08X", ppc.cr != ppcPrevCr_, ppc.cr);
            // Clickable CR0..CR7 bit toggles (LT / GT / EQ / SO) -- click a bit to flip it live!
            for (uint32_t cf = 0; cf < 8u; ++cf) {
                if (cf != 0u && cf != 4u) ImGui::SameLine(0.0f, 10.0f);
                uint32_t v = ppc.getCRField(cf);
                ImGui::TextDisabled("CR%u", cf);
                static const char kCrBitNames[4] = {'L', 'G', 'E', 'S'};
                for (uint32_t bit = 0; bit < 4u; ++bit) {
                    ImGui::SameLine(0.0f, 2.0f);
                    bool set = (v & (8u >> bit)) != 0u;
                    char lbl[16];
                    std::snprintf(lbl, sizeof(lbl), "%c##cr%u_%u", set ? kCrBitNames[bit] : '.', cf, bit);
                    if (set) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.85f, 0.55f, 0.10f, 1.0f));
                    if (ImGui::SmallButton(lbl)) {
                        ppc.cr ^= (1u << (31u - (cf * 4u + bit)));
                        char msg[64];
                        std::snprintf(msg, sizeof(msg), "Toggled CR%u.%c -> CR=$%08X", cf, kCrBitNames[bit], ppc.cr);
                        ppcDbgStatus_ = msg;
                    }
                    if (set) ImGui::PopStyleColor();
                }
            }
            ImGui::Separator();

            // Split panes: Left (Registers + Disassembly/Breakpoints), Right (Call Stack + PEF/Imports + Trace)
            ImGui::BeginChild("##PpcLeft", ImVec2(ImGui::GetContentRegionAvail().x * 0.56f, 0), true);
            if (ImGui::BeginTabBar("##PpcLeftTabs")) {
                ImGuiTabItemFlags disFlags = ppcFocusDisasmTab_ ? ImGuiTabItemFlags_SetSelected : 0;
                ppcFocusDisasmTab_ = false;
                if (ImGui::BeginTabItem("Disassembly & Breakpoints", nullptr, disFlags)) {
                    // Breakpoint address bar
                    ImGui::SetNextItemWidth(100.0f);
                    bool bpEnter = ImGui::InputText("##bphex", ppcBpAddrHex_, sizeof(ppcBpAddrHex_),
                                                    ImGuiInputTextFlags_EnterReturnsTrue);
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Toggle BP") || bpEnter) {
                        uint32_t addr = 0;
                        if (MemInspector::parseHexU32(ppcBpAddrHex_, addr)) {
                            ppc.toggleBreakpoint(addr & ~3u);
                            char msg[64];
                            std::snprintf(msg, sizeof(msg), "%s breakpoint at $%08X",
                                          ppc.hasBreakpoint(addr) ? "Set" : "Cleared", addr & ~3u);
                            ppcDbgStatus_ = msg;
                        }
                    }
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Clear All BPs")) {
                        ppc.clearBreakpoints();
                        ppcDbgStatus_ = "Cleared all PowerPC breakpoints";
                    }
                    ImGui::SameLine();
                    ImGui::TextDisabled("Active BPs: %zu", ppc.breakpoints().size());
                    ImGui::Separator();

                    // Build CFM import symbol lookup table for live disassembler annotations
                    const auto& frag = ppcTb.loadedFragment();
                    std::unordered_map<uint32_t, std::string> symByAddr;
                    std::unordered_map<uint32_t, std::string> symById;
                    symByAddr.reserve(frag.importedSymbols.size() * 2u + 2u);
                    if (frag.entryCodeAddr) symByAddr[frag.entryCodeAddr & 0x00FFFFFFu] = frag.name + "::main";
                    for (const auto& imp : frag.importedSymbols) {
                        std::string label = imp.libraryName + "::" + imp.symbolName;
                        if (imp.stubAddr) symByAddr[imp.stubAddr & 0x00FFFFFFu] = label;
                        if (imp.tvecAddr) symByAddr[imp.tvecAddr & 0x00FFFFFFu] = label;
                        if (imp.stubId)   symById[imp.stubId] = label;
                    }
                    auto annotatePpcInsn = [&](uint32_t addr, uint32_t w) -> std::string {
                        auto direct = symByAddr.find(addr & 0x00FFFFFFu);
                        if (direct != symByAddr.end()) return " ; " + direct->second;
                        uint32_t op = w >> 26;
                        // Direct branch (b/bl/ba/bla): resolve target address against CFM stubs/entry
                        if (op == 18u) {
                            int32_t li = static_cast<int32_t>((w & 0x03FFFFFCu) << 6) >> 6;
                            uint32_t tgt = ((w & 2u) ? static_cast<uint32_t>(li) : (addr + static_cast<uint32_t>(li))) & 0x00FFFFFFu;
                            auto it = symByAddr.find(tgt);
                            if (it != symByAddr.end()) return " ; -> " + it->second;
                            // Check if target is a Classic Mac CFM glue stub (lwz r12, d(r2) ... bctr)
                            if (tgt + 8u < RAM_SIZE + ROM_SIZE) {
                                uint32_t gw = mem_.read32(tgt);
                                if ((gw >> 26) == 32u && ((gw >> 21) & 31u) == 12u && ((gw >> 16) & 31u) == 2u) {
                                    int16_t d = static_cast<int16_t>(gw & 0xFFFFu);
                                    uint32_t slot = (ppc.gpr[2] + static_cast<int32_t>(d)) & 0x00FFFFFFu;
                                    uint32_t tv = (slot + 4u <= RAM_SIZE) ? mem_.read32(slot) : 0u;
                                    auto it2 = symByAddr.find(tv & 0x00FFFFFFu);
                                    if (it2 != symByAddr.end()) return " ; -> " + it2->second;
                                }
                            }
                        } else if (op == 32u && ((w >> 21) & 31u) == 12u && ((w >> 16) & 31u) == 2u) {
                            // lwz r12, d(r2): CFM TVector load from TOC!
                            int16_t d = static_cast<int16_t>(w & 0xFFFFu);
                            uint32_t slot = (ppc.gpr[2] + static_cast<int32_t>(d)) & 0x00FFFFFFu;
                            uint32_t tv = (slot + 4u <= RAM_SIZE) ? mem_.read32(slot) : 0u;
                            auto it = symByAddr.find(tv & 0x00FFFFFFu);
                            if (it != symByAddr.end()) return " ; TVec " + it->second;
                        } else if (op == 17u && addr + 16u <= RAM_SIZE + ROM_SIZE &&
                                   mem_.read32(addr + 8u) == PPCCPU::STUB_MAGIC) {
                            uint32_t sid = mem_.read32(addr + 12u);
                            auto it = symById.find(sid);
                            if (it != symById.end()) return " ; CFM " + it->second;
                        }
                        return {};
                    };

                    uint32_t curPc = ppc.pc & 0x00FFFFFCu;
                    uint32_t focusPc = ppcDisasmPin_ ? (ppcDisasmAddr_ & 0x00FFFFFCu) : curPc;
                    if (ppcDisasmPin_) {
                        ImGui::TextColored(ImVec4(0.45f, 0.85f, 1.0f, 1.0f), "Pinned @ $%06X", focusPc);
                        ImGui::SameLine();
                        if (ImGui::SmallButton("Follow PC##ppc")) ppcDisasmPin_ = false;
                    }
                    uint32_t startAddr = (focusPc >= 16u) ? (focusPc - 16u) : 0u;
                    for (int i = 0; i < 18; ++i) {
                        uint32_t addr = startAddr + static_cast<uint32_t>(i * 4);
                        if (addr >= ROM_BASE + ROM_SIZE - 4u) break;
                        bool isPc = (addr == curPc);
                        bool isPinned = ppcDisasmPin_ && (addr == focusPc);
                        bool hasBp = ppc.hasBreakpoint(addr);
                        ImGui::PushID(static_cast<int>(addr));
                        if (hasBp) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.3f, 0.3f, 1.0f));
                        if (ImGui::SmallButton(hasBp ? "B" : ".")) {
                            ppc.toggleBreakpoint(addr);
                        }
                        if (hasBp) ImGui::PopStyleColor();
                        ImGui::SameLine(0.0f, 2.0f);
                        bool isRunToPpc = (ppc.tempBreakpoint() == addr);
                        if (isRunToPpc) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.45f, 0.85f, 1.0f, 1.0f));
                        if (ImGui::SmallButton("RunTo") && ppcRunning) {
                            ppc.setTempBreakpoint(addr);
                            cpuPaused_ = false;
                            char msg[64];
                            std::snprintf(msg, sizeof(msg), "Running to cursor $%08X...", addr);
                            ppcDbgStatus_ = msg;
                        }
                        if (isRunToPpc) ImGui::PopStyleColor();
                        ImGui::PopID();
                        ImGui::SameLine();
                        uint32_t w = mem_.read32(addr);
                        std::string dis;
                        if (w == PPCCPU::STUB_MAGIC && addr + 8u <= RAM_SIZE + ROM_SIZE) {
                            uint32_t sid = mem_.read32(addr + 4u);
                            auto sit = symById.find(sid);
                            dis = (sit != symById.end()) ? ("[CFM Stub: " + sit->second + "]") : "[CFM Stub Magic 'STUB']";
                        } else if (addr >= 4u && mem_.read32(addr - 4u) == PPCCPU::STUB_MAGIC) {
                            auto sit = symById.find(w);
                            dis = (sit != symById.end()) ? ("[CFM Stub ID #" + std::to_string(w) + ": " + sit->second + "]")
                                                         : ("[CFM Stub ID #" + std::to_string(w) + "]");
                        } else {
                            dis = PPCCPU::disassemble(w, addr) + annotatePpcInsn(addr, w);
                        }
                        if (isPc) {
                            ImGui::TextColored(ImVec4(1.0f, 0.92f, 0.32f, 1.0f),
                                               "> $%06X: %08X  %s", addr, w, dis.c_str());
                        } else if (isPinned) {
                            ImGui::TextColored(ImVec4(0.45f, 0.85f, 1.0f, 1.0f),
                                               "* $%06X: %08X  %s", addr, w, dis.c_str());
                        } else {
                            ImGui::Text("  $%06X: %08X  %s", addr, w, dis.c_str());
                        }
                    }
                    ImGui::EndTabItem();
                }

                if (ImGui::BeginTabItem("GPRs (r0-r31)")) {
                    static const char* const kGprAbi[32] = {
                        "r0",      "r1/sp",   "r2/toc",  "r3/a0",   "r4/a1",  "r5/a2",  "r6/a3",  "r7/a4",
                        "r8/a5",   "r9/a6",   "r10/a7",  "r11/env", "r12/tv", "r13",    "r14",    "r15",
                        "r16",     "r17",     "r18",     "r19",     "r20",    "r21",    "r22",    "r23",
                        "r24",     "r25",     "r26",     "r27",     "r28",    "r29",    "r30",    "r31"
                    };
                    ImGui::SetNextItemWidth(85.0f);
                    ImGui::Combo("##gpred", &ppcEditGprIdx_, kGprAbi, 32);
                    ImGui::SameLine();
                    ImGui::SetNextItemWidth(105.0f);
                    bool enterG = ImGui::InputText("##gprhex", ppcEditGprHex_, sizeof(ppcEditGprHex_),
                                                   ImGuiInputTextFlags_EnterReturnsTrue);
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Set GPR") || enterG) {
                        uint32_t val = 0;
                        if (MemInspector::parseHexU32(ppcEditGprHex_, val)) {
                            ppc.gpr[ppcEditGprIdx_ & 31] = val;
                            char msg[64];
                            std::snprintf(msg, sizeof(msg), "Set %s = $%08X", kGprAbi[ppcEditGprIdx_ & 31], val);
                            ppcDbgStatus_ = msg;
                        }
                    }
                    ImGui::Separator();
                    for (int i = 0; i < 16; ++i) {
                        bool chL = ppcPrevValid_ && (ppc.gpr[i] != ppcPrevGpr_[static_cast<size_t>(i)]);
                        bool chR = ppcPrevValid_ && (ppc.gpr[i + 16] != ppcPrevGpr_[static_cast<size_t>(i + 16)]);
                        if (chL) ImGui::TextColored(kAmber, "%-7s=$%08X", kGprAbi[i], ppc.gpr[i]);
                        else     ImGui::Text("%-7s=$%08X", kGprAbi[i], ppc.gpr[i]);
                        ImGui::SameLine(175.0f);
                        if (chR) ImGui::TextColored(kAmber, "%-7s=$%08X", kGprAbi[i + 16], ppc.gpr[i + 16]);
                        else     ImGui::Text("%-7s=$%08X", kGprAbi[i + 16], ppc.gpr[i + 16]);
                    }
                    ImGui::EndTabItem();
                }

                if (ImGui::BeginTabItem("FPRs (f0-f31)")) {
                    static const char* const kFprNames[32] = {
                        "f0","f1","f2","f3","f4","f5","f6","f7","f8","f9","f10","f11","f12","f13","f14","f15",
                        "f16","f17","f18","f19","f20","f21","f22","f23","f24","f25","f26","f27","f28","f29","f30","f31"
                    };
                    ImGui::SetNextItemWidth(64.0f);
                    ImGui::Combo("##fpred", &ppcEditFprIdx_, kFprNames, 32);
                    ImGui::SameLine();
                    ImGui::SetNextItemWidth(120.0f);
                    bool enterF = ImGui::InputText("##fprval", ppcEditFprVal_, sizeof(ppcEditFprVal_),
                                                   ImGuiInputTextFlags_EnterReturnsTrue);
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Set FPR") || enterF) {
                        char* ep = nullptr;
                        double dv = std::strtod(ppcEditFprVal_, &ep);
                        if (ep && ep != ppcEditFprVal_) {
                            ppc.fpr[ppcEditFprIdx_ & 31] = dv;
                            char msg[64];
                            std::snprintf(msg, sizeof(msg), "Set f%d = %.6g", ppcEditFprIdx_ & 31, dv);
                            ppcDbgStatus_ = msg;
                        }
                    }
                    ImGui::Separator();
                    ImGui::TextDisabled("View:");
                    ImGui::SameLine(); ImGui::RadioButton("Double##fprv", &ppcFprViewMode_, 0);
                    ImGui::SameLine(); ImGui::RadioButton("Float##fprv",  &ppcFprViewMode_, 1);
                    ImGui::SameLine(); ImGui::RadioButton("Raw Hex##fprv", &ppcFprViewMode_, 2);
                    ImGui::SameLine(); ImGui::TextDisabled("  FPSCR=$%08X%s%s", ppc.fpscr,
                                                           (ppc.fpscr & ppc_fpscr::VXSQRT) ? " VXSQRT" : "",
                                                           (ppc.fpscr & ppc_fpscr::VXSNAN) ? " VXSNAN" : "");
                    ImGui::Separator();
                    for (int i = 0; i < 32; ++i) {
                        uint64_t bits = ppc.fprBits(static_cast<uint32_t>(i));
                        bool chF = ppcPrevValid_ && (bits != ppcPrevFprBits_[static_cast<size_t>(i)]);
                        char line[96];
                        if (ppcFprViewMode_ == 1) {
                            float fv = static_cast<float>(ppc.fpr[i]);
                            uint32_t fb = 0;
                            std::memcpy(&fb, &fv, sizeof(fb));
                            std::snprintf(line, sizeof(line), "f%-2d = %-14.7g  [single $%08X]", i,
                                          static_cast<double>(fv), fb);
                        } else if (ppcFprViewMode_ == 2) {
                            std::snprintf(line, sizeof(line), "f%-2d = $%08X_%08X", i,
                                          static_cast<unsigned>(bits >> 32),
                                          static_cast<unsigned>(bits & 0xFFFFFFFFu));
                        } else {
                            std::snprintf(line, sizeof(line), "f%-2d = %-14.6g  [$%016llX]", i, ppc.fpr[i],
                                          static_cast<unsigned long long>(bits));
                        }
                        if (chF) ImGui::TextColored(kAmber, "%s", line);
                        else     ImGui::TextUnformatted(line);
                    }
                    ImGui::EndTabItem();
                }
                ImGui::EndTabBar();
            }
            ImGui::EndChild();

            ImGui::SameLine();
            ImGui::BeginChild("##PpcRight", ImVec2(0, 0), true);
            if (ImGui::BeginTabBar("##PpcRightTabs")) {
                if (ImGui::BeginTabItem("CFM Calls")) {
                    const auto& clog = ppcTb.callLog();
                    ImGui::TextDisabled("Recent CFM Import Calls (%zu / %zu, live xN idle counter):",
                                        clog.size(), PPCToolbox::kCallLogCap);
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Clear##cfmlog")) ppcTb.clearCallLog();
                    ImGui::Separator();
                    if (clog.empty()) {
                        ImGui::TextDisabled("(no CFM calls recorded yet)");
                    }
                    for (auto it = clog.rbegin(); it != clog.rend(); ++it) {
                        if (it->idle) {
                            if (it->count > 1u) {
                                ImGui::TextDisabled("#%-5llu LR=$%06X  %s::%s (x%u)",
                                                    static_cast<unsigned long long>(it->seq),
                                                    it->lr & 0x00FFFFFFu,
                                                    it->library.c_str(), it->symbol.c_str(), it->count);
                            } else {
                                ImGui::TextDisabled("#%-5llu LR=$%06X  %s::%s",
                                                    static_cast<unsigned long long>(it->seq),
                                                    it->lr & 0x00FFFFFFu,
                                                    it->library.c_str(), it->symbol.c_str());
                            }
                        } else {
                            ImGui::TextColored(ImVec4(0.55f, 0.92f, 1.0f, 1.0f),
                                               "#%-5llu LR=$%06X  %s::%s",
                                               static_cast<unsigned long long>(it->seq),
                                               it->lr & 0x00FFFFFFu,
                                               it->library.c_str(), it->symbol.c_str());
                        }
                    }
                    ImGui::EndTabItem();
                }

                if (ImGui::BeginTabItem("Call Stack")) {
                    ImGui::TextDisabled("PowerPC ABI Backchain (walking r1 -> saved LR):");
                    ImGui::Separator();
                    uint32_t curPc = ppc.pc & 0x00FFFFFCu;
                    ImGui::TextColored(ImVec4(1.0f, 0.9f, 0.35f, 1.0f),
                                       "#0  PC=$%06X  %s", curPc, PPCCPU::disassemble(mem_.read32(curPc), curPc).c_str());
                    if (ppc.lr >= 4u && ppc.lr < RAM_SIZE + ROM_SIZE) {
                        ImGui::Text("#1  LR=$%06X  (return addr)", ppc.lr & 0x00FFFFFFu);
                    }
                    uint32_t sp = ppc.gpr[1] & 0x00FFFFFFu;
                    for (int depth = 2; depth < 24 && sp >= 0x100u && sp + 12u < RAM_SIZE; ++depth) {
                        uint32_t nextSp = mem_.read32(sp) & 0x00FFFFFFu;
                        if (nextSp <= sp || nextSp == 0u || nextSp + 12u >= RAM_SIZE) break;
                        uint32_t savedLr = mem_.read32(nextSp + 8u) & 0x00FFFFFFu;
                        if (savedLr == 0u) break;
                        ImGui::Text("#%-2d SP=$%06X -> LR=$%06X", depth, nextSp, savedLr);
                        sp = nextSp;
                    }
                    ImGui::EndTabItem();
                }

                if (ImGui::BeginTabItem("PEF & Imports")) {
                    const auto& frag = ppcTb.loadedFragment();
                    ImGui::Text("Fragment: %s", frag.name.empty() ? "(none)" : frag.name.c_str());
                    ImGui::Text("Entry Code: $%06X | TOC: $%06X | MainTV: $%06X",
                                frag.entryCodeAddr, frag.entryTocAddr, frag.mainTVectorAddr);
                    ImGui::Text("Stack Top: $%06X | Stubs: $%06X", frag.stackTop, frag.stubBlockAddr);
                    for (size_t si = 0; si < frag.sections.size(); ++si) {
                        const auto& s = frag.sections[si];
                        ImGui::TextDisabled("  Sec %zu: kind=%u addr=$%06X size=%u B",
                                            si, static_cast<unsigned>(s.sectionKind), s.loadedAddr, s.totalSize);
                    }
                    ImGui::Separator();
                    ImGui::SetNextItemWidth(160.0f);
                    ImGui::InputText("Filter", ppcImportFilter_, sizeof(ppcImportFilter_));
                    ImGui::Separator();
                    auto imps = ppcTb.loadedImports();
                    std::string flt(ppcImportFilter_);
                    for (auto& ch : flt) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                    for (const auto& imp : imps) {
                        if (!flt.empty()) {
                            std::string low = imp.symbol;
                            for (auto& ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                            if (low.find(flt) == std::string::npos) continue;
                        }
                        if (imp.missing) {
                            ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f),
                                               "[MISS] %s::%s (%llu)", imp.library.c_str(), imp.symbol.c_str(),
                                               static_cast<unsigned long long>(imp.callCount));
                        } else {
                            ImGui::Text("%s::%s (%llu)", imp.library.c_str(), imp.symbol.c_str(),
                                        static_cast<unsigned long long>(imp.callCount));
                        }
                    }
                    ImGui::EndTabItem();
                }

                if (ImGui::BeginTabItem("Watchpoints")) {
                    ImGui::TextDisabled("Break when 32-bit emulated RAM word changes (0 overhead when empty):");
                    ImGui::SetNextItemWidth(100.0f);
                    bool wpEnter = ImGui::InputText("##wphex", ppcWpAddrHex_, sizeof(ppcWpAddrHex_),
                                                    ImGuiInputTextFlags_EnterReturnsTrue);
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Add WP") || wpEnter) {
                        uint32_t addr = 0;
                        if (MemInspector::parseHexU32(ppcWpAddrHex_, addr)) {
                            ppc.addWatchpoint(addr);
                            char msg[64];
                            std::snprintf(msg, sizeof(msg), "Added watchpoint at $%06X", addr & 0x00FFFFFCu);
                            ppcDbgStatus_ = msg;
                        }
                    }
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Clear WPs")) {
                        ppc.clearWatchpoints();
                        ppcDbgStatus_ = "Cleared all PowerPC watchpoints";
                    }
                    ImGui::Separator();
                    uint32_t removeAddr = 0xFFFFFFFFu;
                    const auto& wps = ppc.watchpoints();
                    if (wps.empty()) {
                        ImGui::TextDisabled("(no active data watchpoints)");
                    }
                    for (size_t wi = 0; wi < wps.size(); ++wi) {
                        const auto& wp = wps[wi];
                        uint32_t curV = mem_.read32(wp.addr);
                        ImGui::PushID(static_cast<int>(wi));
                        if (ImGui::SmallButton("X")) removeAddr = wp.addr;
                        ImGui::SameLine();
                        if (ImGui::SmallButton("Mem")) jumpMemoryTo(wp.addr);
                        ImGui::SameLine();
                        ImGui::Text("$%06X = $%08X", wp.addr, curV);
                        ImGui::PopID();
                    }
                    if (removeAddr != 0xFFFFFFFFu) ppc.removeWatchpoint(removeAddr);
                    ImGui::EndTabItem();
                }

                if (ImGui::BeginTabItem("Hotspots##ppc")) {
                    bool profPpc = ppc.profilerEnabled();
                    if (ImGui::Checkbox("Enable Profiler (0% overhead when off)##ppc", &profPpc)) {
                        ppc.setProfilerEnabled(profPpc);
                    }
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Reset##profppc")) ppc.clearProfileSamples();
                    ImGui::SameLine();
                    ImGui::TextDisabled("Samples: %llu", static_cast<unsigned long long>(ppc.profileTotalSamples()));
                    ImGui::Separator();
                    const auto& frag = ppcTb.loadedFragment();
                    auto resolvePpcSym = [&](uint32_t addr) -> std::string {
                        if (frag.entryCodeAddr && addr == (frag.entryCodeAddr & 0x00FFFFFFu)) {
                            return frag.name + "::main";
                        }
                        for (const auto& imp : frag.importedSymbols) {
                            if (imp.stubAddr && addr >= (imp.stubAddr & 0x00FFFFFFu) &&
                                addr < (imp.stubAddr & 0x00FFFFFFu) + 8u) {
                                return imp.libraryName + "::" + imp.symbolName;
                            }
                        }
                        return PPCCPU::disassemble(mem_.read32(addr), addr);
                    };
                    auto spots = ppc.topHotspots(15);
                    uint64_t totalS = std::max<uint64_t>(1u, ppc.profileTotalSamples());
                    if (spots.empty()) {
                        ImGui::TextDisabled(profPpc ? "(waiting for PowerPC execution samples...)" : "(enable profiler above to record top 15 hotspots)");
                    } else if (ImGui::BeginTable("##HotspotsPpcTbl", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp)) {
                        ImGui::TableSetupColumn("PC", ImGuiTableColumnFlags_WidthFixed, 68.0f);
                        ImGui::TableSetupColumn("Symbol / Instruction", ImGuiTableColumnFlags_WidthStretch, 1.4f);
                        ImGui::TableSetupColumn("Samples", ImGuiTableColumnFlags_WidthFixed, 64.0f);
                        ImGui::TableSetupColumn("%", ImGuiTableColumnFlags_WidthFixed, 84.0f);
                        ImGui::TableSetupColumn("Act", ImGuiTableColumnFlags_WidthFixed, 44.0f);
                        ImGui::TableHeadersRow();
                        for (size_t hi = 0; hi < spots.size(); ++hi) {
                            uint32_t hpc = spots[hi].first;
                            uint64_t hcnt = spots[hi].second;
                            float frac = static_cast<float>(static_cast<double>(hcnt) / static_cast<double>(totalS));
                            std::string sym = resolvePpcSym(hpc);
                            ImGui::TableNextRow();
                            ImGui::TableSetColumnIndex(0); ImGui::Text("$%06X", hpc);
                            ImGui::TableSetColumnIndex(1); ImGui::TextUnformatted(sym.c_str());
                            ImGui::TableSetColumnIndex(2); ImGui::Text("%llu", static_cast<unsigned long long>(hcnt));
                            ImGui::TableSetColumnIndex(3);
                            char pbuf[24];
                            std::snprintf(pbuf, sizeof(pbuf), "%.1f%%", frac * 100.0f);
                            ImGui::ProgressBar(frac, ImVec2(-1.0f, 0.0f), pbuf);
                            ImGui::TableSetColumnIndex(4);
                            ImGui::PushID(static_cast<int>(0x70900000u + hi));
                            if (ImGui::SmallButton("Jump")) {
                                ppcDisasmPin_ = true;
                                ppcDisasmAddr_ = hpc;
                                ppcFocusDisasmTab_ = true;
                            }
                            ImGui::PopID();
                        }
                        ImGui::EndTable();
                    }
                    ImGui::EndTabItem();
                }

                if (ImGui::BeginTabItem("Trace")) {
                    if (!ppc.traceEnabled) {
                        ImGui::TextDisabled("Enable 'Trace' checkbox above to record every PPC instruction during Run().");
                    }
                    std::string tr = ppc.formatRecentTrace(32);
                    ImGui::TextUnformatted(tr.empty() ? "(empty)" : tr.c_str());
                    ImGui::EndTabItem();
                }
                ImGui::EndTabBar();
            }
            ImGui::EndChild();
            ImGui::EndTabItem();
        }

        ImGui::EndTabBar();
    }

    ImGui::End();
}

void ClassicMacApp::renderMemoryWindow() {
    if (!showMemWin_) return;
    ImGuiViewport* vp = ImGui::GetMainViewport();
    float initW = std::min(780.0f, std::max(480.0f, vp->Size.x - 48.0f));
    float initH = std::min(520.0f, std::max(320.0f, vp->Size.y - 72.0f));
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + 44.0f, vp->Pos.y + 52.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(initW, initH), ImGuiCond_FirstUseEver);
    if (focusMemWin_) {
        ImGui::SetNextWindowFocus();
        focusMemWin_ = false;
    }
    if (!ImGui::Begin("Main Memory Viewer & Live Editor (8 MB Mac RAM)", &showMemWin_)) {
        ImGui::End();
        return;
    }

    auto jumpTo = [&](uint32_t addr) {
        if ((addr >= ROM_BASE && addr < ROM_BASE + ROM_SIZE) ||
            (addr >= COLOR_VRAM_BASE && addr < COLOR_VRAM_BASE + COLOR_VRAM_SIZE)) {
            memViewAddr_ = addr & ~0xFu;
        } else {
            memViewAddr_ = (addr & 0x00FFFFFFu) % RAM_SIZE & ~0xFu;
        }
        std::snprintf(memJumpHex_, sizeof(memJumpHex_), "%06X", memViewAddr_);
    };

    ImGui::SetNextItemWidth(90.0f);
    bool jumpEnter = ImGui::InputText("Addr $", memJumpHex_, sizeof(memJumpHex_), ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    if (ImGui::Button("Go") || jumpEnter) {
        uint32_t a = 0;
        if (MemInspector::parseHexAddress(memJumpHex_, a)) jumpTo(a);
        else memStatus_ = "Invalid hex address.";
    }
    ImGui::SameLine();
    if (ImGui::Button("< Prev")) {
        uint32_t step = 20 * 16;
        jumpTo(memViewAddr_ >= step ? memViewAddr_ - step : 0);
    }
    ImGui::SameLine();
    if (ImGui::Button("Next >")) jumpTo(memViewAddr_ + 20 * 16);
    ImGui::SameLine();
    if (ImGui::Button("LowMem")) jumpTo(0x000000);
    ImGui::SameLine();
    if (ImGui::Button("Heap")) jumpTo(HEAP_BASE);
    ImGui::SameLine();
    if (ImGui::Button("PC")) jumpTo(cpu_.pc);
    ImGui::SameLine();
    if (ImGui::Button("SP")) jumpTo(cpu_.a[7]);
    ImGui::SameLine();
    if (ImGui::Button("A5")) jumpTo(cpu_.a[5]);
    ImGui::SameLine();
    if (ImGui::Button("ScrnBase")) jumpTo(mem_.activeScreenBase());
    ImGui::SameLine();
    if (ImGui::Button("ROM")) jumpTo(ROM_BASE);
    ImGui::SameLine();
    if (ImGui::Button("VRAM")) jumpTo(COLOR_VRAM_BASE);

    // 1-click Quick-Jump bar (zones resolved live from low-memory globals + current CPU stacks)
    ImGui::TextDisabled("Quick-Jump:");
    for (const auto& qj : mem_.quickJumpTargets(cpu_.a[7], cpu_.a[5], desktop_.ppcCpu().gpr[1])) {
        ImGui::SameLine();
        char lbl[48];
        std::snprintf(lbl, sizeof(lbl), "%s##qj", qj.label);
        if (ImGui::SmallButton(lbl)) jumpTo(qj.addr);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s\n$%06X", qj.tip, static_cast<unsigned>(qj.addr));
    }

    // Search row
    ImGui::SetNextItemWidth(220.0f);
    ImGui::InputText("Search", memSearchBuf_, sizeof(memSearchBuf_));
    ImGui::SameLine();
    auto doSearch = [&](bool asHex) {
        std::string q = memSearchBuf_;
        std::vector<uint8_t> pat;
        if (asHex) {
            if (!MemInspector::parseHexBytes(q, pat)) { memStatus_ = "Invalid hex pattern."; return; }
        } else {
            if (q.empty()) { memStatus_ = "Enter ASCII text to search."; return; }
            pat.assign(q.begin(), q.end());
        }
        uint32_t found = 0;
        uint32_t start = (memViewAddr_ + 1) < RAM_SIZE ? (memViewAddr_ + 1) : 0;
        bool hit = MemInspector::findBytes(mem_, start, pat, found) ||
                   (start > 0 && MemInspector::findBytes(mem_, 0, pat, found));
        if (hit) {
            jumpTo(found);
            char msg[96];
            std::snprintf(msg, sizeof(msg), "Match found at $%06X (%zu bytes).", found, pat.size());
            memStatus_ = msg;
        } else {
            memStatus_ = "Pattern not found in 8 MB RAM.";
        }
    };
    if (ImGui::Button("Find ASCII")) doSearch(false);
    ImGui::SameLine();
    if (ImGui::Button("Find Hex")) doSearch(true);

    // Live Memory Dump
    ImGui::BeginChild("##MemDump", ImVec2(0, -82.0f), true);
    std::string dump = MemInspector::formatHexDump(mem_, memViewAddr_, 22, 16);
    ImGui::TextUnformatted(dump.c_str());
    ImGui::EndChild();

    // Live Write Bar
    ImGui::SetNextItemWidth(85.0f);
    ImGui::InputText("Write $", memWriteAddr_, sizeof(memWriteAddr_));
    ImGui::SameLine();
    static const char* kWriteKinds[] = {"Hex Bytes", "uint8", "uint16 BE", "uint32 BE", "ASCII"};
    ImGui::SetNextItemWidth(105.0f);
    ImGui::Combo("##WKind", &memWriteKind_, kWriteKinds, 5);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(220.0f);
    bool writeEnter = ImGui::InputText("Value", memWriteVal_, sizeof(memWriteVal_), ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    if (ImGui::Button("Write Memory") || writeEnter) {
        uint32_t addr = 0;
        if (!MemInspector::parseHexAddress(memWriteAddr_, addr)) {
            memStatus_ = "Invalid write address.";
        } else {
            std::string msg;
            auto kind = static_cast<MemWriteKind>(std::clamp(memWriteKind_, 0, 4));
            size_t n = MemInspector::writeMemory(mem_, addr, kind, memWriteVal_, msg);
            memStatus_ = msg;
            if (n > 0) {
                // Mirror direct writes into ScrnBase RAM onto the Color QuickDraw buffer too
                // so live framebuffer edits appear immediately in Color mode!
                uint32_t fbStart = mem_.screenBase();
                uint32_t fbEnd = fbStart + mem_.screenSize();
                uint32_t rowBytes = mem_.screenRowBytes();
                for (size_t i = 0; i < n; ++i) {
                    uint32_t curA = (addr + static_cast<uint32_t>(i)) & 0x00FFFFFFu;
                    if (curA >= fbStart && curA < fbEnd && rowBytes > 0) {
                        uint32_t off = curA - fbStart;
                        int y = static_cast<int>(off / rowBytes);
                        int xBase = static_cast<int>((off % rowBytes) * 8);
                        uint8_t byteVal = mem_.read8(curA);
                        for (int bit = 0; bit < 8; ++bit) {
                            bool black = (byteVal & (0x80u >> bit)) != 0;
                            qd_.setPixelRGBGlobal(xBase + bit, y, black ? RGBColor{0, 0, 0} : RGBColor{255, 255, 255});
                        }
                    }
                }
                if (addr < memViewAddr_ || addr >= memViewAddr_ + 22 * 16) {
                    jumpTo(addr);
                }
                mem_.markDisplayDirty();
                texDirty_ = true;
            }
        }
    }
    ImGui::TextDisabled("%s", memStatus_.c_str());
    ImGui::End();
}

void ClassicMacApp::renderDevToolsWindow() {
    if (!showDevToolsWin_) return;
    ImGuiViewport* vp = ImGui::GetMainViewport();
    float initW = std::min(760.0f, std::max(480.0f, vp->Size.x - 48.0f));
    float initH = std::min(460.0f, std::max(300.0f, vp->Size.y - 72.0f));
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + 48.0f, vp->Pos.y + 64.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(initW, initH), ImGuiCond_FirstUseEver);
    if (focusDevToolsWin_) {
        ImGui::SetNextWindowFocus();
        focusDevToolsWin_ = false;
    }
    if (!ImGui::Begin("Browser DevTools (MacWeb)", &showDevToolsWin_)) {
        ImGui::End();
        return;
    }

    WebEngine& web = tb_.webEngine();

    // Top summary bar (URL, title, JS toggle, reload)
    if (ImGui::SmallButton("Reload")) {
        web.reload();
        devCachedDomUrl_.clear();
    }
    ImGui::SameLine();
    bool jsOn = web.jsEnabled();
    if (ImGui::Checkbox("JS", &jsOn)) {
        web.setJsEnabled(jsOn);
    }
    ImGui::SameLine();
    if (web.isLoading()) {
        ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.35f, 1.0f), "[Loading]");
        ImGui::SameLine();
    }
    ImGui::TextDisabled("%s", web.currentUrl().c_str());
    ImGui::Separator();

    const auto& consoleList = web.consoleEntries();
    std::vector<WebEngine::NetworkEntry> netList = web.networkEntries();

    int errCount = 0;
    for (const auto& ce : consoleList) {
        if (ce.level == WebEngine::ConsoleEntry::Level::Error) ++errCount;
    }

    char consoleTabLabel[64];
    if (errCount > 0) {
        std::snprintf(consoleTabLabel, sizeof(consoleTabLabel), "Console (%zu, %d err)###ConsoleTab",
                      consoleList.size(), errCount);
    } else {
        std::snprintf(consoleTabLabel, sizeof(consoleTabLabel), "Console (%zu)###ConsoleTab",
                      consoleList.size());
    }
    char netTabLabel[64];
    std::snprintf(netTabLabel, sizeof(netTabLabel), "Network (%zu)###NetworkTab", netList.size());

    if (ImGui::BeginTabBar("##DevToolsTabs")) {
        // =====================================================================
        // Tab 1: Console (color-coded output, filter, and live QuickJS REPL)
        // =====================================================================
        if (ImGui::BeginTabItem(consoleTabLabel)) {
            if (ImGui::SmallButton("Clear")) {
                web.clearConsole();
                devLastConsoleCount_ = 0;
            }
            ImGui::SameLine();
            ImGui::SetNextItemWidth(180.0f);
            ImGui::InputTextWithHint("##ConFilter", "Filter...", devConsoleFilter_, sizeof(devConsoleFilter_));
            ImGui::SameLine();
            ImGui::Checkbox("Log", &devShowLog_);
            ImGui::SameLine();
            ImGui::Checkbox("Warn", &devShowWarn_);
            ImGui::SameLine();
            ImGui::Checkbox("Err", &devShowErr_);
            ImGui::SameLine();
            ImGui::Checkbox("Auto-scroll", &devAutoScroll_);

            // Case-insensitive filter helper
            std::string filterLower(devConsoleFilter_);
            for (char& ch : filterLower) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));

            float footerH = ImGui::GetFrameHeightWithSpacing() + 6.0f;
            ImGui::BeginChild("##ConsoleScroll", ImVec2(0.0f, -footerH), true,
                              ImGuiWindowFlags_HorizontalScrollbar);

            if (ImGui::BeginPopupContextWindow("##ConsoleCtx")) {
                if (ImGui::MenuItem("Copy All Console Text")) {
                    std::string dump;
                    for (const auto& ce : consoleList) {
                        dump += ce.text;
                        dump.push_back('\n');
                    }
                    SDL_SetClipboardText(dump.c_str());
                }
                if (ImGui::MenuItem("Clear Console")) {
                    web.clearConsole();
                    devLastConsoleCount_ = 0;
                }
                ImGui::EndPopup();
            }

            for (size_t i = 0; i < consoleList.size(); ++i) {
                const auto& ce = consoleList[i];
                using Lvl = WebEngine::ConsoleEntry::Level;
                if ((ce.level == Lvl::Log || ce.level == Lvl::Info) && !devShowLog_) continue;
                if (ce.level == Lvl::Warn && !devShowWarn_) continue;
                if (ce.level == Lvl::Error && !devShowErr_) continue;

                if (!filterLower.empty()) {
                    std::string low = ce.text;
                    for (char& ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                    if (low.find(filterLower) == std::string::npos) continue;
                }

                ImVec4 col(0.92f, 0.92f, 0.95f, 1.0f);
                const char* prefix = "";
                switch (ce.level) {
                    case Lvl::Log:    col = ImVec4(0.92f, 0.92f, 0.95f, 1.0f); break;
                    case Lvl::Info:   col = ImVec4(0.55f, 0.82f, 1.00f, 1.0f); prefix = "[info] "; break;
                    case Lvl::Warn:   col = ImVec4(1.00f, 0.84f, 0.35f, 1.0f); prefix = "[warn] "; break;
                    case Lvl::Error:  col = ImVec4(1.00f, 0.42f, 0.42f, 1.0f); prefix = "[err] ";  break;
                    case Lvl::Input:  col = ImVec4(0.50f, 0.95f, 0.85f, 1.0f); break;
                    case Lvl::Result: col = ImVec4(0.62f, 0.95f, 0.62f, 1.0f); prefix = "<- ";     break;
                }
                ImGui::PushStyleColor(ImGuiCol_Text, col);
                if (prefix[0] != '\0') {
                    ImGui::TextUnformatted(prefix);
                    ImGui::SameLine(0.0f, 0.0f);
                }
                ImGui::TextUnformatted(ce.text.c_str());
                ImGui::PopStyleColor();
            }

            if (devAutoScroll_ && consoleList.size() != devLastConsoleCount_) {
                ImGui::SetScrollHereY(1.0f);
            }
            devLastConsoleCount_ = consoleList.size();
            ImGui::EndChild();

            // Live QuickJS REPL input with Up/Down history recall
            ImGui::TextColored(ImVec4(0.45f, 0.85f, 1.0f, 1.0f), ">");
            ImGui::SameLine();
            if (devRefocusRepl_) {
                ImGui::SetKeyboardFocusHere();
                devRefocusRepl_ = false;
            }
            struct ReplHistCtx {
                std::vector<std::string>* hist;
                int* idx;
            } histCtx{&devReplHistory_, &devReplHistIdx_};

            auto histCb = [](ImGuiInputTextCallbackData* data) -> int {
                auto* ctx = static_cast<ReplHistCtx*>(data->UserData);
                if (!ctx || ctx->hist->empty()) return 0;
                int n = static_cast<int>(ctx->hist->size());
                if (data->EventKey == ImGuiKey_UpArrow) {
                    if (*ctx->idx < 0) *ctx->idx = n - 1;
                    else if (*ctx->idx > 0) --(*ctx->idx);
                } else if (data->EventKey == ImGuiKey_DownArrow) {
                    if (*ctx->idx >= 0) {
                        if (*ctx->idx + 1 < n) ++(*ctx->idx);
                        else *ctx->idx = -1;
                    }
                } else {
                    return 0;
                }
                const char* src = (*ctx->idx >= 0 && *ctx->idx < n) ? (*ctx->hist)[static_cast<size_t>(*ctx->idx)].c_str() : "";
                data->DeleteChars(0, data->BufTextLen);
                data->InsertChars(0, src);
                return 0;
            };

            ImGui::SetNextItemWidth(-56.0f);
            bool submitRepl = ImGui::InputTextWithHint(
                "##DevReplInput", "Evaluate QuickJS (e.g. document.title, 1 + 2)...",
                devConsoleInput_, sizeof(devConsoleInput_),
                ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackHistory,
                histCb, &histCtx);
            ImGui::SameLine();
            if (ImGui::Button("Run", ImVec2(48.0f, 0.0f))) submitRepl = true;

            if (submitRepl && devConsoleInput_[0] != '\0') {
                std::string expr(devConsoleInput_);
                if (devReplHistory_.empty() || devReplHistory_.back() != expr) {
                    devReplHistory_.push_back(expr);
                    if (devReplHistory_.size() > 64u) devReplHistory_.erase(devReplHistory_.begin());
                }
                devReplHistIdx_ = -1;
                web.evalConsole(expr);
                devConsoleInput_[0] = '\0';
                devRefocusRepl_ = true;
            }
            ImGui::EndTabItem();
        }

        // =====================================================================
        // Tab 2: Network (sortable request waterfall table)
        // =====================================================================
        if (ImGui::BeginTabItem(netTabLabel)) {
            if (ImGui::SmallButton("Clear")) {
                web.clearNetworkLog();
                netList.clear();
            }
            size_t totalBytes = 0;
            int cachedCount = 0;
            int failCount = 0;
            for (const auto& ne : netList) {
                totalBytes += ne.bytes;
                if (ne.cached) ++cachedCount;
                if (!ne.error.empty() || ne.statusCode >= 400 || ne.statusCode == 0) ++failCount;
            }
            ImGui::SameLine();
            ImGui::TextDisabled("%zu requests | %.1f KB | %d cached | %d failed",
                                netList.size(), static_cast<double>(totalBytes) / 1024.0,
                                cachedCount, failCount);

            ImGuiTableFlags tblFlags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                                       ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY |
                                       ImGuiTableFlags_Sortable | ImGuiTableFlags_SizingStretchProp;
            if (ImGui::BeginTable("##NetTable", 7, tblFlags)) {
                ImGui::TableSetupScrollFreeze(0, 1);
                ImGui::TableSetupColumn("Method", ImGuiTableColumnFlags_WidthFixed, 54.0f, 0);
                ImGui::TableSetupColumn("Status", ImGuiTableColumnFlags_WidthFixed, 56.0f, 1);
                ImGui::TableSetupColumn("Type",   ImGuiTableColumnFlags_WidthFixed, 108.0f, 2);
                ImGui::TableSetupColumn("Size",   ImGuiTableColumnFlags_WidthFixed, 72.0f, 3);
                ImGui::TableSetupColumn("Time",   ImGuiTableColumnFlags_WidthFixed, 62.0f, 4);
                ImGui::TableSetupColumn("Cache",  ImGuiTableColumnFlags_WidthFixed, 52.0f, 5);
                ImGui::TableSetupColumn("URL",    ImGuiTableColumnFlags_WidthStretch, 1.0f, 6);
                ImGui::TableHeadersRow();

                if (ImGuiTableSortSpecs* specs = ImGui::TableGetSortSpecs(); specs && specs->SpecsCount > 0) {
                    const ImGuiTableColumnSortSpecs& s = specs->Specs[0];
                    bool asc = (s.SortDirection == ImGuiSortDirection_Ascending);
                    std::stable_sort(netList.begin(), netList.end(),
                        [&](const WebEngine::NetworkEntry& a, const WebEngine::NetworkEntry& b) {
                            int cmp = 0;
                            switch (s.ColumnUserID) {
                                case 0: cmp = a.method.compare(b.method); break;
                                case 1: cmp = (a.statusCode < b.statusCode) ? -1 : (a.statusCode > b.statusCode ? 1 : 0); break;
                                case 2: cmp = a.contentType.compare(b.contentType); break;
                                case 3: cmp = (a.bytes < b.bytes) ? -1 : (a.bytes > b.bytes ? 1 : 0); break;
                                case 4: cmp = (a.durationMs < b.durationMs) ? -1 : (a.durationMs > b.durationMs ? 1 : 0); break;
                                case 5: cmp = (int(a.cached) < int(b.cached)) ? -1 : (int(a.cached) > int(b.cached) ? 1 : 0); break;
                                case 6: cmp = a.url.compare(b.url); break;
                            }
                            return asc ? (cmp < 0) : (cmp > 0);
                        });
                }

                for (size_t i = 0; i < netList.size(); ++i) {
                    const auto& ne = netList[i];
                    ImGui::TableNextRow();
                    ImGui::PushID(static_cast<int>(i));

                    ImGui::TableSetColumnIndex(0);
                    ImGui::TextUnformatted(ne.method.empty() ? "GET" : ne.method.c_str());

                    ImGui::TableSetColumnIndex(1);
                    ImVec4 stCol = (ne.statusCode >= 200 && ne.statusCode < 300) ? ImVec4(0.45f, 0.92f, 0.50f, 1.0f)
                                 : (ne.statusCode >= 300 && ne.statusCode < 400) ? ImVec4(0.55f, 0.80f, 1.00f, 1.0f)
                                                                                 : ImVec4(1.00f, 0.42f, 0.42f, 1.0f);
                    if (ne.statusCode > 0) ImGui::TextColored(stCol, "%d", ne.statusCode);
                    else                   ImGui::TextColored(stCol, "ERR");

                    ImGui::TableSetColumnIndex(2);
                    ImGui::TextUnformatted(ne.contentType.empty() ? "-" : ne.contentType.c_str());

                    ImGui::TableSetColumnIndex(3);
                    if (ne.bytes >= 1024u) ImGui::Text("%.1f KB", static_cast<double>(ne.bytes) / 1024.0);
                    else                   ImGui::Text("%zu B", ne.bytes);

                    ImGui::TableSetColumnIndex(4);
                    ImGui::Text("%d ms", ne.durationMs);

                    ImGui::TableSetColumnIndex(5);
                    ImGui::TextUnformatted(ne.cached ? "hit" : "net");

                    ImGui::TableSetColumnIndex(6);
                    if (ImGui::Selectable(ne.url.c_str(), false, ImGuiSelectableFlags_SpanAllColumns)) {
                        SDL_SetClipboardText(ne.url.c_str());
                    }
                    if (ImGui::IsItemHovered()) {
                        ImGui::BeginTooltip();
                        ImGui::TextUnformatted(ne.url.c_str());
                        if (!ne.error.empty()) {
                            ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1.0f), "Error: %s", ne.error.c_str());
                        }
                        ImGui::TextDisabled("(Click row to copy URL)");
                        ImGui::EndTooltip();
                    }

                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
            ImGui::EndTabItem();
        }

        // =====================================================================
        // Tab 3: Elements (DOM tree summary + Raw HTML Source toggle)
        // =====================================================================
        if (ImGui::BeginTabItem("Elements")) {
            const std::string& curUrl = web.currentUrl();
            const std::string& rawHtml = web.pageHtml();
            bool needRefresh = (devCachedDomUrl_ != curUrl || devCachedDomHtmlLen_ != rawHtml.size());

            if (ImGui::RadioButton("DOM Tree", !devShowRawHtml_)) devShowRawHtml_ = false;
            ImGui::SameLine();
            if (ImGui::RadioButton("Raw HTML Source", devShowRawHtml_)) devShowRawHtml_ = true;
            ImGui::SameLine();
            if (ImGui::SmallButton("Refresh")) needRefresh = true;
            ImGui::SameLine();
            if (ImGui::SmallButton("Copy")) {
                SDL_SetClipboardText(devShowRawHtml_ ? rawHtml.c_str() : devCachedDomSummary_.c_str());
            }
            ImGui::SameLine();
            ImGui::TextDisabled("%zu bytes HTML", rawHtml.size());

            if (needRefresh) {
                devCachedDomUrl_     = curUrl;
                devCachedDomHtmlLen_ = rawHtml.size();
                devCachedDomSummary_ = web.domTreeSummary(240);
            }

            const std::string& displayStr = devShowRawHtml_ ? rawHtml : devCachedDomSummary_;
            if (displayStr.empty()) {
                ImGui::TextDisabled("(No document loaded yet — open MacWeb to inspect its DOM)");
            } else {
                ImGui::InputTextMultiline("##ElementsView",
                                          const_cast<char*>(displayStr.c_str()),
                                          displayStr.size() + 1u,
                                          ImVec2(-1.0f, -1.0f),
                                          ImGuiInputTextFlags_ReadOnly);
            }
            ImGui::EndTabItem();
        }

        ImGui::EndTabBar();
    }

    ImGui::End();
}

void ClassicMacApp::renderFileModal() {
    if (showFileModal_) {
        ImGui::OpenPopup("Select File");
        showFileModal_ = false;
    }
    if (!ImGui::BeginPopupModal("Select File", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;

    const char* heading = (fileModalMode_ == 0) ? "Open / Extract Classic Mac File (.sit, .hqx, .bin, .dsk, .img, .rsrc):"
                        : (fileModalMode_ == 1) ? "Load Custom GLSL Fragment Shader (.frag, .glsl):"
                        : (fileModalMode_ == 3) ? "Select Host Directory to Mount as Persistent Mac Volume:"
                                                : "Save Screenshot Path (.ppm):";
    ImGui::TextUnformatted(heading);
    ImGui::SetNextItemWidth(460.0f);
    bool submitted = ImGui::InputText("##FilePath", fileModalPath_, sizeof(fileModalPath_), ImGuiInputTextFlags_EnterReturnsTrue);

    // Quick clickable directory browser
    ImGui::BeginChild("##DirList", ImVec2(460, 180), true);
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path curDir = fs::path(fileModalDir_);
    if (ImGui::Selectable("[..] (Parent Directory)")) {
        fileModalDir_ = curDir.parent_path().empty() ? "." : curDir.parent_path().string();
    }
    for (const auto& entry : fs::directory_iterator(curDir, ec)) {
        std::string name = entry.path().filename().string();
        if (entry.is_directory(ec)) {
            if (ImGui::Selectable(("[DIR] " + name).c_str())) {
                fileModalDir_ = entry.path().string();
                if (fileModalMode_ == 3) {
                    std::strncpy(fileModalPath_, entry.path().string().c_str(), sizeof(fileModalPath_) - 1);
                }
            }
        } else if (fileModalMode_ != 3) {
            if (ImGui::Selectable(name.c_str())) {
                std::strncpy(fileModalPath_, entry.path().string().c_str(), sizeof(fileModalPath_) - 1);
            }
        }
    }
    ImGui::EndChild();

    if (ImGui::Button("OK", ImVec2(100, 0)) || submitted) {
        executeFileAction(fileModalMode_, fileModalPath_);
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(100, 0))) {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void ClassicMacApp::renderAlertModal() {
    if (!alertMsg_.empty()) {
        ImGui::OpenPopup("ClassicMac Notice");
    }
    if (!ImGui::BeginPopupModal("ClassicMac Notice", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ImGui::TextWrapped("%s", alertMsg_.c_str());
    ImGui::Separator();
    if (ImGui::Button("OK", ImVec2(100, 0))) {
        alertMsg_.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void ClassicMacApp::snapshot68kDbgRegs() {
    for (size_t i = 0; i < 8u; ++i) {
        m68kPrevD_[i] = cpu_.d[i];
        m68kPrevA_[i] = cpu_.a[i];
    }
    m68kPrevPc_    = cpu_.pc & 0x00FFFFFFu;
    m68kPrevSr_    = cpu_.sr;
    m68kPrevUsp_   = cpu_.usp & 0x00FFFFFFu;
    m68kPrevSsp_   = cpu_.ssp & 0x00FFFFFFu;
    m68kPrevValid_ = true;
}

void ClassicMacApp::snapshotPPCDbgRegs() {
    const auto& ppc = desktop_.ppcCpu();
    for (size_t i = 0; i < 32u; ++i) {
        ppcPrevGpr_[i]     = ppc.gpr[i];
        ppcPrevFprBits_[i] = ppc.fprBits(static_cast<uint32_t>(i));
    }
    ppcPrevPc_    = ppc.pc;
    ppcPrevLr_    = ppc.lr;
    ppcPrevCtr_   = ppc.ctr;
    ppcPrevCr_    = ppc.cr;
    ppcPrevXer_   = ppc.xer;
    ppcPrevValid_ = true;
}

void ClassicMacApp::jumpMemoryTo(uint32_t addr) {
    if ((addr >= ROM_BASE && addr < ROM_BASE + ROM_SIZE) ||
        (addr >= COLOR_VRAM_BASE && addr < COLOR_VRAM_BASE + COLOR_VRAM_SIZE)) {
        memViewAddr_ = addr & ~0xFu;
    } else {
        memViewAddr_ = ((addr & 0x00FFFFFFu) % RAM_SIZE) & ~0xFu;
    }
    std::snprintf(memJumpHex_, sizeof(memJumpHex_), "%06X", memViewAddr_);
    showMemWin_ = true;
    focusMemWin_ = true;
}

void ClassicMacApp::initHostCursors() {
    static constexpr SDL_SystemCursor kSysMap[9] = {
        SDL_SYSTEM_CURSOR_ARROW,     // ImGuiMouseCursor_Arrow
        SDL_SYSTEM_CURSOR_IBEAM,     // ImGuiMouseCursor_TextInput
        SDL_SYSTEM_CURSOR_SIZEALL,   // ImGuiMouseCursor_ResizeAll
        SDL_SYSTEM_CURSOR_SIZENS,    // ImGuiMouseCursor_ResizeNS
        SDL_SYSTEM_CURSOR_SIZEWE,    // ImGuiMouseCursor_ResizeEW
        SDL_SYSTEM_CURSOR_SIZENESW,  // ImGuiMouseCursor_ResizeNESW
        SDL_SYSTEM_CURSOR_SIZENWSE,  // ImGuiMouseCursor_ResizeNWSE
        SDL_SYSTEM_CURSOR_HAND,      // ImGuiMouseCursor_Hand
        SDL_SYSTEM_CURSOR_NO         // ImGuiMouseCursor_NotAllowed
    };
    for (int i = 0; i < 9; ++i) {
        hostCursors_[static_cast<size_t>(i)] = SDL_CreateSystemCursor(kSysMap[i]);
    }
    lastHostCursorShape_ = -1;
}

void ClassicMacApp::freeHostCursors() {
    for (void*& c : hostCursors_) {
        if (c) {
            SDL_FreeCursor(static_cast<SDL_Cursor*>(c));
            c = nullptr;
        }
    }
    lastHostCursorShape_ = -1;
}

void ClassicMacApp::updateHostMouseCursor(bool hideHostCursor, int imguiCursor) {
    // Single authoritative host cursor control point (ImGuiConfigFlags_NoMouseCursorChange is set,
    // so ImGui_ImplSDL2 never fights SDL_ShowCursor / WM_SETCURSOR on Win64 or Linux!).
    if (hideHostCursor) {
        if (!hostCursorHidden_) {
            SDL_ShowCursor(SDL_DISABLE);
            hostCursorHidden_ = true;
        }
        return;
    }
    if (hostCursorHidden_) {
        SDL_ShowCursor(SDL_ENABLE);
        hostCursorHidden_ = false;
    }
    int shape = (imguiCursor >= 0 && imguiCursor < 9) ? imguiCursor : 0;
    if (shape != lastHostCursorShape_) {
        if (hostCursors_[static_cast<size_t>(shape)]) {
            SDL_SetCursor(static_cast<SDL_Cursor*>(hostCursors_[static_cast<size_t>(shape)]));
        }
        lastHostCursorShape_ = shape;
    }
}

void ClassicMacApp::renderPerfHudOverlay(int winW) {
    if (!showPerfHud_) return;

    uint64_t nowMs = static_cast<uint64_t>(SDL_GetTicks64());
    uint64_t curInsns = desktop_.isRunningPPCApp()
                            ? desktop_.ppcCpu().totalInstructions
                            : cpu_.totalInstructions;
    if (perfLastSampleMs_ != 0u && nowMs > perfLastSampleMs_) {
        double dtMs = static_cast<double>(nowMs - perfLastSampleMs_);
        float fMs = static_cast<float>(std::clamp(dtMs, 0.5, 250.0));
        perfFrameMs_[static_cast<size_t>(perfFramePos_)] = fMs;
        perfFramePos_ = (perfFramePos_ + 1) % static_cast<int>(perfFrameMs_.size());
        double instFps = 1000.0 / std::max(0.5, dtMs);
        perfSmoothFps_ = perfSmoothFps_ * 0.88 + instFps * 0.12;
        if (curInsns >= perfLastInsns_) {
            double mips = static_cast<double>(curInsns - perfLastInsns_) / (dtMs * 1000.0);
            perfLiveMips_ = perfLiveMips_ * 0.75 + mips * 0.25;
        }
    }
    perfLastSampleMs_ = nowMs;
    perfLastInsns_ = curInsns;

    ImGuiViewport* vp = ImGui::GetMainViewport();
    const float hudW = 248.0f;
    float topOff = immersiveMode_ ? 12.0f : static_cast<float>(menuBarH_ + 10);
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + static_cast<float>(winW) - hudW - 12.0f, vp->Pos.y + topOff),
                            ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(hudW, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowViewport(vp->ID);
    ImGui::SetNextWindowBgAlpha(0.76f);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                             ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav;
    if (ImGui::Begin("##PerfHudOverlay", &showPerfHud_, flags)) {
        const char* archStr = desktop_.isRunningPPCApp()
                                  ? "PowerPC G3 (PEF/CFM)"
                                  : (desktop_.isRunning68kApp() ? "Motorola 68000 / 68020" : "Mac OS 7.5.5 Finder");
        const char* depthStr = mem_.indexedColorMode()
                                   ? "8-bit Indexed (256c)"
                                   : (desktop_.colorMode() ? "24-bit Direct RGB" : "1-bit Classic B&W");
        int lastIdx = (perfFramePos_ + static_cast<int>(perfFrameMs_.size()) - 1) % static_cast<int>(perfFrameMs_.size());
        float curMs = perfFrameMs_[static_cast<size_t>(lastIdx)];

        ImGui::TextColored(ImVec4(0.45f, 0.92f, 1.0f, 1.0f), "Performance HUD");
        ImGui::SameLine(hudW - 26.0f);
        if (ImGui::SmallButton("x##hudx")) showPerfHud_ = false;
        ImGui::Separator();
        ImGui::Text("FPS: %.1f  (%.1f ms)", perfSmoothFps_, curMs);
        ImGui::Text("CPU: %s", archStr);
        ImGui::Text("Throughput: %.2f MIPS%s", perfLiveMips_, cpuPaused_ ? " [PAUSED]" : "");
        ImGui::Text("Display: %ux%u | %s", mem_.screenWidth(), mem_.screenHeight(), depthStr);

        float ordered[60];
        for (int i = 0; i < 60; ++i) {
            ordered[i] = perfFrameMs_[static_cast<size_t>((perfFramePos_ + i) % 60)];
        }
        ImGui::PlotLines("##FrameSpark", ordered, 60, 0, "Frame Time (ms)", 0.0f, 50.0f, ImVec2(hudW - 16.0f, 44.0f));
    }
    ImGui::End();
}

void ClassicMacApp::renderShortcutsModal() {
    if (!showShortcutsWin_) return;
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f),
                            ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(560.0f, 420.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Keyboard Shortcuts — ClassicMac Emulator", &showShortcutsWin_)) {
        ImGui::End();
        return;
    }

    auto renderGroup = [](const char* title, const std::pair<const char*, const char*>* rows, size_t count) {
        ImGui::TextColored(ImVec4(0.45f, 0.88f, 1.0f, 1.0f), "%s", title);
        if (ImGui::BeginTable(title, 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Shortcut", ImGuiTableColumnFlags_WidthFixed, 145.0f);
            ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            for (size_t i = 0; i < count; ++i) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextColored(ImVec4(1.0f, 0.90f, 0.45f, 1.0f), "%s", rows[i].first);
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(rows[i].second);
            }
            ImGui::EndTable();
        }
        ImGui::Spacing();
    };

    static const std::pair<const char*, const char*> kEmuRows[] = {
        {"Ctrl+O",       "Open Mac App, Disk Image (.dsk/.img), or Archive (.sit/.hqx)"},
        {"Ctrl+Shift+S", "Save timestamped PNG Screenshot to current directory"},
        {"Ctrl+Shift+F", "Toggle Fullscreen Immersive Mode (native Mac OS 7.5.5)"},
        {"Ctrl+M",       "Toggle Color QuickDraw vs Classic 1-bit Monochrome"},
        {"Ctrl+H",       "Toggle High-Resolution Daily Driver Mode (1024x684)"},
        {"Ctrl+= / -",   "Zoom host window In (+25%) / Out (-20%)"},
        {"Ctrl+G",       "Open GPU OpenGL GLSL Shader Modifiers window"},
        {"Ctrl+K / R",   "Force Quit Running Guest App / Reset Macintosh"},
        {"Ctrl+Q",       "Quit ClassicMac Emulator"},
    };
    static const std::pair<const char*, const char*> kDbgRows[] = {
        {"Ctrl+D",       "Open Motorola 68000 / PowerPC Interactive Debugger"},
        {"Ctrl+P",       "Jump directly to PowerPC G3/604 Debugger tab"},
        {"Ctrl+E",       "Open Main Memory Viewer & Live Hex Editor"},
        {"F5",           "Pause / Resume Guest CPU"},
        {"F8 / F10 / F11", "PowerPC Step Over (F8) / Single Step (F10) / Step 10 (F11)"},
        {"F12 / Ctrl+Shift+I", "Open MacWeb Browser DevTools (Console, Network, Elements)"},
    };
    static const std::pair<const char*, const char*> kMacRows[] = {
        {"Cmd+T / Cmd+W", "MacWeb (PPC & 7.5): New Tab / Close Tab"},
        {"Cmd+Shift+R",  "MacWeb (PPC & 7.5): Toggle Reader Mode"},
        {"Cmd+L / Cmd+R", "MacWeb: Focus URL Bar / Reload Page"},
        {"Cmd+C / X / V / A", "Classic Mac Clipboard Copy / Cut / Paste / Select All"},
        {"F1",           "Toggle this Keyboard Shortcuts Cheat Sheet"},
    };

    renderGroup("Emulator, Display & Screenshots", kEmuRows, sizeof(kEmuRows) / sizeof(kEmuRows[0]));
    renderGroup("Live CPU Debuggers & DevTools", kDbgRows, sizeof(kDbgRows) / sizeof(kDbgRows[0]));
    renderGroup("Classic Mac OS & MacWeb Browser", kMacRows, sizeof(kMacRows) / sizeof(kMacRows[0]));

    if (ImGui::Button("Close", ImVec2(100.0f, 0.0f))) showShortcutsWin_ = false;
    ImGui::End();
}

void ClassicMacApp::renderImGui(int winW, int winH) {
    ImGui_ImplOpenGL2_NewFrame();
    ImGui_ImplSDL2_NewFrame();
    ImGui::NewFrame();

    if (!immersiveMode_ && showHostChrome_) {
        renderMainMenuBar();
        renderStatusBar(winW, winH);
    }
    renderPerfHudOverlay(winW);
    renderShortcutsModal();
    renderShaderWindow();
    renderDebuggerWindow();
    renderMemoryWindow();
    renderDevToolsWindow();
    renderFileModal();
    renderAlertModal();

    // Hide host OS cursor whenever hovering the Mac screen (managed in ONE place per frame!)
    ImGuiIO& io = ImGui::GetIO();
    int curWx = 0, curWy = 0;
    SDL_GetMouseState(&curWx, &curWy);
    bool overMainWin = (window_ && SDL_GetMouseFocus() == window_);
    bool insideMac = (curWx >= dispX_ && curWx < dispX_ + dispW_ &&
                      curWy >= dispY_ && curWy < dispY_ + dispH_);
    bool hideHostCursor = overMainWin && insideMac && !io.WantCaptureMouse;
    updateHostMouseCursor(hideHostCursor, static_cast<int>(ImGui::GetMouseCursor()));

    ImGui::Render();
    ImGui_ImplOpenGL2_RenderDrawData(ImGui::GetDrawData());

    // Multi-viewport support: dragging any tool window outside creates a real separate native OS window!
    if (io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable) {
        SDL_Window* backupWin = SDL_GL_GetCurrentWindow();
        SDL_GLContext backupCtx = SDL_GL_GetCurrentContext();
        ImGui::UpdatePlatformWindows();
        ImGui::RenderPlatformWindowsDefault();
        SDL_GL_MakeCurrent(backupWin, backupCtx);
    }
}

int ClassicMacApp::run() {
    // Pure headless screenshot mode (works cleanly without X11/display/audio!)
    if (!opts_.headlessScreenshot.empty()) {
        for (int i = 0; i < opts_.headlessFrames; ++i) {
            desktop_.tick();
        }
        const MacCursor* curPtr = resolveActiveCursor(desktop_, tb_);
        bool ok = saveFramebufferPPM(mem_, qd_, opts_.headlessScreenshot, scale_,
                                     PhosphorMode::ClassicCRT, opts_.scanlines,
                                     curPtr, desktop_.cursorPos());
        return ok ? 0 : 1;
    }

    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_TIMER) != 0) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 0);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
    SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 1);

    int pad = bezel_ ? 24 : 0;
    int curScrW = static_cast<int>(mem_.screenWidth());
    int curScrH = static_cast<int>(mem_.screenHeight());
    int initW = singleAppMode_ ? curScrW
              : ((curScrW > static_cast<int>(HIRES_SCREEN_WIDTH) || curScrH > static_cast<int>(HIRES_SCREEN_HEIGHT))
                    ? (curScrW + pad)
                    : (static_cast<int>(SCREEN_WIDTH) * scale_ + pad));
    int initH = singleAppMode_ ? curScrH
              : ((curScrW > static_cast<int>(HIRES_SCREEN_WIDTH) || curScrH > static_cast<int>(HIRES_SCREEN_HEIGHT))
                    ? (curScrH + pad + menuBarH_ + statusBarH_)
                    : (static_cast<int>(SCREEN_HEIGHT) * scale_ + pad + menuBarH_ + statusBarH_));
    SDL_Rect primaryUsable{};
    if (SDL_GetDisplayUsableBounds(0, &primaryUsable) == 0 && primaryUsable.w > 512 && primaryUsable.h > 390) {
        initW = std::min(initW, primaryUsable.w - 32);
        initH = std::min(initH, primaryUsable.h - 48);
    }

    window_ = SDL_CreateWindow(
        "ClassicMac - Mac OS 7.5.5 (ROM-Free 68000 SDL2 + OpenGL Emulator)",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        initW, initH,
        SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!window_) {
        std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        return 1;
    }
    {
#if SDL_BYTEORDER == SDL_BIG_ENDIAN
        const uint32_t rmask = 0xFF000000u, gmask = 0x00FF0000u, bmask = 0x0000FF00u, amask = 0x000000FFu;
#else
        const uint32_t rmask = 0x000000FFu, gmask = 0x0000FF00u, bmask = 0x00FF0000u, amask = 0xFF000000u;
#endif
        SDL_Surface* iconSurf = SDL_CreateRGBSurfaceFrom(
            const_cast<uint8_t*>(classicmac_icon::kRGBA),
            classicmac_icon::kWidth, classicmac_icon::kHeight, 32,
            classicmac_icon::kWidth * 4, rmask, gmask, bmask, amask);
        if (iconSurf) {
            SDL_SetWindowIcon(window_, iconSurf);
            SDL_FreeSurface(iconSurf);
        }
    }
    SDL_SetWindowMinimumSize(window_, 512, 390);

    glContext_ = SDL_GL_CreateContext(window_);
    if (!glContext_) {
        std::fprintf(stderr, "SDL_GL_CreateContext failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_MakeCurrent(window_, glContext_);
    bool vsyncActive = (SDL_GL_SetSwapInterval(1) == 0 && SDL_GL_GetSwapInterval() != 0); // Smooth 60 Hz VSync

    initGL();
    audio_.init();
    if (!opts_.fastBoot && !opts_.muteAudio) {
        audio_.playStartupChime();
    }

    // Initialize Dear ImGui (docking + multi-viewport for real separate tool windows!)
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable;
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange; // ClassicMac owns SDL_ShowCursor/SDL_SetCursor (zero Win64 flicker!)
    io.IniFilename = nullptr; // Keep workspace clean without imgui.ini clutter
    initHostCursors();

    ImGui::StyleColorsDark();
    ImGuiStyle& st = ImGui::GetStyle();
    st.WindowRounding = 4.0f;
    st.FrameRounding = 3.0f;
    if (io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable) {
        st.Colors[ImGuiCol_WindowBg].w = 1.0f;
    }

    ImGui_ImplSDL2_InitForOpenGL(window_, glContext_);
    ImGui_ImplOpenGL2_Init();
    SDL_StartTextInput();

    if (immersiveMode_) {
        setImmersiveMode(true);
    }

    using Clock = std::chrono::steady_clock;
    auto startClock = Clock::now();
    startTimeSec_ = std::chrono::duration<double>(startClock.time_since_epoch()).count();
    running_ = true;

    auto lastTickClock = startClock;
    double tickAccumMs = 0.0;
    constexpr double kFrameMs = 1000.0 / 60.0;
    constexpr int kMaxCatchupTicks = 2;

    while (running_) {
        auto frameStart = Clock::now();
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            handleSDLEvent(&ev);
        }

        auto now = Clock::now();
        double dtMs = std::chrono::duration<double, std::milli>(now - lastTickClock).count();
        lastTickClock = now;
        if (dtMs < 0.0) dtMs = 0.0;
        if (dtMs > 100.0) dtMs = 100.0;
        tickAccumMs += dtMs;

        int ticksRan = 0;
        while (tickAccumMs >= kFrameMs && ticksRan < kMaxCatchupTicks) {
            const bool appCpuRunning = desktop_.isRunning68kApp() || desktop_.isRunningPPCApp();
            if (!cpuPaused_ || !appCpuRunning) {
                uint64_t ppcInsnsBefore  = desktop_.ppcCpu().totalInstructions;
                uint64_t m68kInsnsBefore = cpu_.totalInstructions;
                desktop_.tick();
                ppcFrameInsnsDelta_  = desktop_.ppcCpu().totalInstructions - ppcInsnsBefore;
                ppcPrevFrameInsns_   = desktop_.ppcCpu().totalInstructions;
                m68kFrameInsnsDelta_ = cpu_.totalInstructions - m68kInsnsBefore;
                m68kPrevFrameInsns_  = cpu_.totalInstructions;

                if (tb_.consumeBreakOnEventHit()) {
                    snapshot68kDbgRegs();
                    cpuPaused_ = true;
                    showDebugWin_ = true;
                    debugArchTab_ = 0;
                    debugRequestTabSwitch_ = true;
                    focusDebugWin_ = true;
                    char msg[96];
                    std::snprintf(msg, sizeof(msg), "Broke on live 68k event @ PC=$%06X", cpu_.pc & 0x00FFFFFFu);
                    regEditStatus_ = msg;
                    texDirty_ = true;
                    break;
                }
                if (cpu_.hitBreakpoint || cpu_.hitWatchpoint) {
                    cpuPaused_ = true;
                    showDebugWin_ = true;
                    debugArchTab_ = 0;
                    debugRequestTabSwitch_ = true;
                    focusDebugWin_ = true;
                    char msg[96];
                    if (cpu_.hitWatchpoint) {
                        std::snprintf(msg, sizeof(msg), "68k Watchpoint $%06X: $%08X -> $%08X",
                                      cpu_.lastWatchpointAddr, cpu_.lastWatchpointOldVal, cpu_.lastWatchpointNewVal);
                        cpu_.hitWatchpoint = false;
                    } else {
                        std::snprintf(msg, sizeof(msg), "%s 68k $%06X",
                                      cpu_.hitTempBreakpoint ? "Run to Cursor reached" : "Paused at breakpoint",
                                      cpu_.lastBreakpointPc);
                        cpu_.hitBreakpoint = false;
                        cpu_.hitTempBreakpoint = false;
                    }
                    regEditStatus_ = msg;
                    texDirty_ = true;
                    break;
                }
                if (desktop_.ppcToolbox().consumeBreakOnEventHit()) {
                    snapshotPPCDbgRegs();
                    cpuPaused_ = true;
                    showDebugWin_ = true;
                    debugArchTab_ = 1;
                    debugRequestTabSwitch_ = true;
                    focusDebugWin_ = true;
                    char msg[96];
                    std::snprintf(msg, sizeof(msg), "Broke on live PPC event @ PC=$%06X",
                                  desktop_.ppcCpu().pc & 0x00FFFFFFu);
                    ppcDbgStatus_ = msg;
                    texDirty_ = true;
                    break;
                }
                if (desktop_.ppcCpu().hitBreakpoint || desktop_.ppcCpu().hitWatchpoint) {
                    cpuPaused_ = true;
                    showDebugWin_ = true;
                    debugArchTab_ = 1;
                    debugRequestTabSwitch_ = true;
                    focusDebugWin_ = true;
                    char msg[96];
                    if (desktop_.ppcCpu().hitWatchpoint) {
                        std::snprintf(msg, sizeof(msg), "Watchpoint $%06X: $%08X -> $%08X",
                                      desktop_.ppcCpu().lastWatchpointAddr,
                                      desktop_.ppcCpu().lastWatchpointOldVal,
                                      desktop_.ppcCpu().lastWatchpointNewVal);
                        desktop_.ppcCpu().hitWatchpoint = false;
                    } else {
                        std::snprintf(msg, sizeof(msg), "%s PowerPC $%08X",
                                      desktop_.ppcCpu().hitTempBreakpoint ? "Run to Cursor reached" : "Paused at breakpoint",
                                      desktop_.ppcCpu().lastBreakpointPc);
                        desktop_.ppcCpu().hitBreakpoint = false;
                        desktop_.ppcCpu().hitTempBreakpoint = false;
                    }
                    ppcDbgStatus_ = msg;
                    texDirty_ = true;
                    break;
                }
            }
            tickAccumMs -= kFrameMs;
            ++ticksRan;
        }
        if (ticksRan == kMaxCatchupTicks && tickAccumMs >= kFrameMs) {
            tickAccumMs = std::fmod(tickAccumMs, kFrameMs);
        }

        int winW = initW, winH = initH, fbW = initW, fbH = initH;
        SDL_GetWindowSize(window_, &winW, &winH);
        SDL_GL_GetDrawableSize(window_, &fbW, &fbH);

        if (autoFitResolution_ && !immersiveMode_) {
            syncAutoFitResolution(winW, winH);
        }

        SDL_GL_MakeCurrent(window_, glContext_);
        {
            char titleBuf[192];
            int mw = static_cast<int>(mem_.screenWidth());
            int mh = static_cast<int>(mem_.screenHeight());
            if (singleAppMode_) {
                std::string an = desktop_.activeAppName();
                if (an.empty()) {
                    std::snprintf(titleBuf, sizeof(titleBuf), "ClassicMac (%dx%d)", mw, mh);
                } else {
                    std::snprintf(titleBuf, sizeof(titleBuf), "%s - ClassicMac", an.c_str());
                }
            } else if (desktop_.isRunningPPCApp()) {
                const std::string& an = desktop_.ppcToolbox().currentAppName();
                std::snprintf(titleBuf, sizeof(titleBuf), "ClassicMac - %s (%dx%d)",
                              an.empty() ? "PowerPC App" : an.c_str(), mw, mh);
            } else if (tb_.isAppRunning()) {
                const std::string& an = tb_.currentAppName();
                std::snprintf(titleBuf, sizeof(titleBuf), "ClassicMac - %s (68k, %dx%d)",
                              an.empty() ? "68k App" : an.c_str(), mw, mh);
            } else {
                std::snprintf(titleBuf, sizeof(titleBuf), "ClassicMac - Mac OS 7.5.5 (%dx%d)", mw, mh);
            }
            if (lastWindowTitle_ != titleBuf) {
                lastWindowTitle_ = titleBuf;
                SDL_SetWindowTitle(window_, lastWindowTitle_.c_str());
            }
        }
        renderMacDisplayGL(winW, winH, fbW, fbH);
        renderImGui(winW, winH);
        SDL_GL_SwapWindow(window_);

        // Precise 60 Hz pacing when VSync is disabled or ignored by driver (headless/remote X11)
        auto frameEnd = Clock::now();
        double elapsedMs = std::chrono::duration<double, std::milli>(frameEnd - frameStart).count();
        double remainMs = kFrameMs - elapsedMs;
        if (!vsyncActive) {
            if (remainMs > 2.0) {
                SDL_Delay(static_cast<Uint32>(remainMs - 1.0));
            }
        } else if (elapsedMs < 2.0 && remainMs > 2.0) {
            SDL_Delay(static_cast<Uint32>(remainMs - 1.0));
        }
    }

    if (macMouseCaptured_) {
        SDL_CaptureMouse(SDL_FALSE);
        macMouseCaptured_ = false;
    }
    SDL_StopTextInput();
    if (hostCursorHidden_) {
        SDL_ShowCursor(SDL_ENABLE);
        hostCursorHidden_ = false;
    }
    freeHostCursors();

    ImGui_ImplOpenGL2_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();

    // Auto-save persistent emulator settings to classicmac.ini on clean interactive exit
    saveConfigNow(false);

    return 0;
}

} // namespace mac
