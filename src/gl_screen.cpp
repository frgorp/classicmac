#include "gl_screen.h"
#include <FL/Fl.H>
#include <FL/gl.h>

#ifdef _WIN32
#  include <windows.h>
#  ifndef APIENTRY
#    define APIENTRY __stdcall
#  endif
#else
#  include <GL/glx.h>
#  ifndef APIENTRY
#    define APIENTRY
#  endif
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace mac {

void getPhosphorColors(PhosphorMode mode, uint8_t& wr, uint8_t& wg, uint8_t& wb,
                       uint8_t& br, uint8_t& bg, uint8_t& bb) {
    switch (mode) {
        case PhosphorMode::PureBW:
            wr = 255; wg = 255; wb = 255;
            br = 0;   bg = 0;   bb = 0;
            break;
        case PhosphorMode::WarmPaper:
            wr = 246; wg = 241; wb = 228;
            br = 26;  bg = 24;  bb = 20;
            break;
        case PhosphorMode::ClassicCRT:
        default:
            wr = 238; wg = 243; wb = 250;
            br = 18;  bg = 20;  bb = 24;
            break;
    }
}

namespace {

// Self-contained minimal OpenGL 2.0 GLSL function loader (zero GLEW/GLAD dependencies!)
static constexpr GLenum CM_GL_VERTEX_SHADER   = 0x8B31;
static constexpr GLenum CM_GL_FRAGMENT_SHADER = 0x8B30;
static constexpr GLenum CM_GL_COMPILE_STATUS  = 0x8B81;
static constexpr GLenum CM_GL_LINK_STATUS     = 0x8B82;
static constexpr GLenum CM_GL_CLAMP_TO_EDGE   = 0x812F;

using PFN_glCreateShader     = GLuint (APIENTRY*)(GLenum);
using PFN_glShaderSource     = void   (APIENTRY*)(GLuint, GLsizei, const char* const*, const GLint*);
using PFN_glCompileShader    = void   (APIENTRY*)(GLuint);
using PFN_glGetShaderiv      = void   (APIENTRY*)(GLuint, GLenum, GLint*);
using PFN_glGetShaderInfoLog = void   (APIENTRY*)(GLuint, GLsizei, GLsizei*, char*);
using PFN_glDeleteShader     = void   (APIENTRY*)(GLuint);
using PFN_glCreateProgram    = GLuint (APIENTRY*)();
using PFN_glAttachShader     = void   (APIENTRY*)(GLuint, GLuint);
using PFN_glLinkProgram      = void   (APIENTRY*)(GLuint);
using PFN_glGetProgramiv     = void   (APIENTRY*)(GLuint, GLenum, GLint*);
using PFN_glGetProgramInfoLog= void   (APIENTRY*)(GLuint, GLsizei, GLsizei*, char*);
using PFN_glDeleteProgram    = void   (APIENTRY*)(GLuint);
using PFN_glUseProgram       = void   (APIENTRY*)(GLuint);
using PFN_glGetUniformLoc    = GLint  (APIENTRY*)(GLuint, const char*);
using PFN_glUniform1i        = void   (APIENTRY*)(GLint, GLint);
using PFN_glUniform1f        = void   (APIENTRY*)(GLint, GLfloat);
using PFN_glUniform2f        = void   (APIENTRY*)(GLint, GLfloat, GLfloat);
using PFN_glUniform1iv       = void   (APIENTRY*)(GLint, GLsizei, const GLint*);
using PFN_glUniform1fv       = void   (APIENTRY*)(GLint, GLsizei, const GLfloat*);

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

    static void* getProc(const char* name) {
#ifdef _WIN32
        void* p = reinterpret_cast<void*>(wglGetProcAddress(name));
        if (!p) {
            static HMODULE ogl = GetModuleHandleA("opengl32.dll");
            if (ogl) p = reinterpret_cast<void*>(GetProcAddress(ogl, name));
        }
        return p;
#else
        return reinterpret_cast<void*>(glXGetProcAddressARB(reinterpret_cast<const GLubyte*>(name)));
#endif
    }

    bool load() {
        if (loaded) return CreateShader && CreateProgram && UseProgram;
        loaded = true;
        CreateShader      = reinterpret_cast<PFN_glCreateShader>(getProc("glCreateShader"));
        ShaderSource      = reinterpret_cast<PFN_glShaderSource>(getProc("glShaderSource"));
        CompileShader     = reinterpret_cast<PFN_glCompileShader>(getProc("glCompileShader"));
        GetShaderiv       = reinterpret_cast<PFN_glGetShaderiv>(getProc("glGetShaderiv"));
        GetShaderInfoLog  = reinterpret_cast<PFN_glGetShaderInfoLog>(getProc("glGetShaderInfoLog"));
        DeleteShader      = reinterpret_cast<PFN_glDeleteShader>(getProc("glDeleteShader"));
        CreateProgram     = reinterpret_cast<PFN_glCreateProgram>(getProc("glCreateProgram"));
        AttachShader      = reinterpret_cast<PFN_glAttachShader>(getProc("glAttachShader"));
        LinkProgram       = reinterpret_cast<PFN_glLinkProgram>(getProc("glLinkProgram"));
        GetProgramiv      = reinterpret_cast<PFN_glGetProgramiv>(getProc("glGetProgramiv"));
        GetProgramInfoLog = reinterpret_cast<PFN_glGetProgramInfoLog>(getProc("glGetProgramInfoLog"));
        DeleteProgram     = reinterpret_cast<PFN_glDeleteProgram>(getProc("glDeleteProgram"));
        UseProgram        = reinterpret_cast<PFN_glUseProgram>(getProc("glUseProgram"));
        GetUniformLocation= reinterpret_cast<PFN_glGetUniformLoc>(getProc("glGetUniformLocation"));
        Uniform1i         = reinterpret_cast<PFN_glUniform1i>(getProc("glUniform1i"));
        Uniform1f         = reinterpret_cast<PFN_glUniform1f>(getProc("glUniform1f"));
        Uniform2f         = reinterpret_cast<PFN_glUniform2f>(getProc("glUniform2f"));
        Uniform1iv        = reinterpret_cast<PFN_glUniform1iv>(getProc("glUniform1iv"));
        Uniform1fv        = reinterpret_cast<PFN_glUniform1fv>(getProc("glUniform1fv"));
        return CreateShader && ShaderSource && CompileShader && GetShaderiv &&
               CreateProgram && AttachShader && LinkProgram && GetProgramiv &&
               UseProgram && GetUniformLocation && Uniform1i && Uniform1f &&
               Uniform2f && Uniform1iv && Uniform1fv;
    }
};

static GLShaderFuncs gGL;

} // namespace

MacGLScreenWidget::MacGLScreenWidget(int X, int Y, int W, int H, Memory& mem, QuickDraw& qd,
                                     MacDesktop& desktop, ShaderPipeline& pipeline)
    : Fl_Gl_Window(X, Y, W, H), mem_(mem), qd_(qd), desktop_(desktop), pipeline_(pipeline),
      srcRGB_(SCREEN_WIDTH * SCREEN_HEIGHT * 3, 255) {
    mode(FL_RGB | FL_DOUBLE);
    set_visible_focus();
}

MacGLScreenWidget::~MacGLScreenWidget() {
    if (valid()) {
        make_current();
        destroyShaderProgram();
        if (texId_) {
            GLuint t = texId_;
            glDeleteTextures(1, &t);
            texId_ = 0;
        }
    }
}

void MacGLScreenWidget::setScale(int scale) {
    scale_ = std::clamp(scale, 1, 4);
    redraw();
}

void MacGLScreenWidget::computeViewport(int availW, int availH, int& ox, int& oy, int& dw, int& dh) const {
    int pad = bezel_ ? 24 : 0;
    int aw = std::max(64, availW - pad);
    int ah = std::max(64, availH - pad);

    if (dynamicScale_) {
        double sx = static_cast<double>(aw) / static_cast<double>(SCREEN_WIDTH);
        double sy = static_cast<double>(ah) / static_cast<double>(SCREEN_HEIGHT);
        double s  = std::min(sx, sy);
        dw = std::max(1, static_cast<int>(std::round(SCREEN_WIDTH * s)));
        dh = std::max(1, static_cast<int>(std::round(SCREEN_HEIGHT * s)));
    } else {
        dw = static_cast<int>(SCREEN_WIDTH) * scale_;
        dh = static_cast<int>(SCREEN_HEIGHT) * scale_;
    }

    ox = (availW - dw) / 2;
    oy = (availH - dh) / 2;
}

bool MacGLScreenWidget::screenCoords(int fx, int fy, int& mx, int& my) const {
    // Note: Fl_Gl_Window is a subwindow, so Fl::event_x()/y() are already relative to (0, 0)!
    int ox, oy, dw, dh;
    computeViewport(w(), h(), ox, oy, dw, dh);
    mx = (dw > 0) ? ((fx - ox) * static_cast<int>(SCREEN_WIDTH)) / dw : 0;
    my = (dh > 0) ? ((fy - oy) * static_cast<int>(SCREEN_HEIGHT)) / dh : 0;
    bool inside = (fx >= ox && fx < ox + dw && fy >= oy && fy < oy + dh);
    mx = std::clamp(mx, 0, static_cast<int>(SCREEN_WIDTH) - 1);
    my = std::clamp(my, 0, static_cast<int>(SCREEN_HEIGHT) - 1);
    return inside;
}

void MacGLScreenWidget::compositeSourceRGB() {
    uint8_t wr, wg, wb, br, bg, bb;
    getPhosphorColors(phosphor_, wr, wg, wb, br, bg, bb);

    const uint8_t* fb = mem_.framebuffer();
    const uint8_t* cfb = qd_.colorFramebuffer();
    bool isColor = qd_.colorMode();
    const MacCursor& cur = QuickDraw::standardCursor(desktop_.activeCursor());
    MacPoint cpos = desktop_.cursorPos();

    for (int y = 0; y < static_cast<int>(SCREEN_HEIGHT); ++y) {
        const uint8_t* rowPtr = fb + y * SCREEN_ROW_BYTES;
        const uint8_t* cRowPtr = cfb + y * SCREEN_WIDTH * 3;
        uint8_t* sRow = srcRGB_.data() + y * SCREEN_WIDTH * 3;
        int cy = y - (cpos.v - cur.hotV);
        bool inCurY = (cy >= 0 && cy < 16);

        for (int x = 0; x < static_cast<int>(SCREEN_WIDTH); ++x) {
            uint8_t r, g, b;
            if (isColor) {
                r = cRowPtr[x * 3 + 0];
                g = cRowPtr[x * 3 + 1];
                b = cRowPtr[x * 3 + 2];
            } else {
                bool black = (rowPtr[x >> 3] & (0x80u >> (x & 7))) != 0;
                r = black ? br : wr; g = black ? bg : wg; b = black ? bb : wb;
            }
            if (inCurY) {
                int cx = x - (cpos.h - cur.hotH);
                if (cx >= 0 && cx < 16) {
                    uint16_t bit = static_cast<uint16_t>(0x8000u >> cx);
                    if (cur.mask[cy] & bit) {
                        bool cblk = (cur.data[cy] & bit) != 0;
                        if (isColor) { r = g = b = cblk ? 0 : 255; }
                        else { r = cblk ? br : wr; g = cblk ? bg : wg; b = cblk ? bb : wb; }
                    }
                }
            }
            sRow[x * 3 + 0] = r;
            sRow[x * 3 + 1] = g;
            sRow[x * 3 + 2] = b;
        }
    }
}

void MacGLScreenWidget::destroyShaderProgram() {
    if (shaderProg_ && gGL.DeleteProgram) {
        gGL.DeleteProgram(shaderProg_);
        shaderProg_ = 0;
    }
}

void MacGLScreenWidget::initGLResources() {
    const char* rend = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    const char* ver  = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    gpuInfo_ = std::string(rend ? rend : "OpenGL") + " (" + (ver ? ver : "?") + ")";

    glslReady_ = gGL.load();

    if (!texId_) {
        GLuint t = 0;
        glGenTextures(1, &t);
        texId_ = t;
    }
    glBindTexture(GL_TEXTURE_2D, texId_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, CM_GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, CM_GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, SCREEN_WIDTH, SCREEN_HEIGHT, 0,
                 GL_RGB, GL_UNSIGNED_BYTE, srcRGB_.data());

    glInitialized_ = true;
    rebuildShaderProgram();
}

void MacGLScreenWidget::rebuildShaderProgram() {
    compiledVersion_ = pipeline_.sourceVersion();
    lastShaderErr_.clear();
    destroyShaderProgram();
    if (!glslReady_) return;

    auto compileStage = [&](GLenum type, const std::string& src) -> GLuint {
        GLuint sh = gGL.CreateShader(type);
        const char* p = src.c_str();
        gGL.ShaderSource(sh, 1, &p, nullptr);
        gGL.CompileShader(sh);
        GLint ok = 0;
        gGL.GetShaderiv(sh, CM_GL_COMPILE_STATUS, &ok);
        if (!ok) {
            char log[1024] = {};
            if (gGL.GetShaderInfoLog) gGL.GetShaderInfoLog(sh, sizeof(log) - 1, nullptr, log);
            lastShaderErr_ = log;
            if (gGL.DeleteShader) gGL.DeleteShader(sh);
            return 0;
        }
        return sh;
    };

    GLuint vs = compileStage(CM_GL_VERTEX_SHADER, pipeline_.generateVertexShader());
    if (!vs) return;
    GLuint fs = compileStage(CM_GL_FRAGMENT_SHADER, pipeline_.generateFragmentShader());
    if (!fs) {
        if (gGL.DeleteShader) gGL.DeleteShader(vs);
        return;
    }

    GLuint prog = gGL.CreateProgram();
    gGL.AttachShader(prog, vs);
    gGL.AttachShader(prog, fs);
    gGL.LinkProgram(prog);
    if (gGL.DeleteShader) { gGL.DeleteShader(vs); gGL.DeleteShader(fs); }

    GLint linked = 0;
    gGL.GetProgramiv(prog, CM_GL_LINK_STATUS, &linked);
    if (!linked) {
        char log[1024] = {};
        if (gGL.GetProgramInfoLog) gGL.GetProgramInfoLog(prog, sizeof(log) - 1, nullptr, log);
        lastShaderErr_ = log;
        if (gGL.DeleteProgram) gGL.DeleteProgram(prog);
        return;
    }

    shaderProg_ = prog;
    locTex_          = gGL.GetUniformLocation(prog, "uTex");
    locMacSize_      = gGL.GetUniformLocation(prog, "uMacSize");
    locResolution_   = gGL.GetUniformLocation(prog, "uResolution");
    locTime_         = gGL.GetUniformLocation(prog, "uTime");
    locModEnabled_   = gGL.GetUniformLocation(prog, "uModEnabled");
    locModIntensity_ = gGL.GetUniformLocation(prog, "uModIntensity");
}

void MacGLScreenWidget::draw() {
    if (!valid()) {
        initGLResources();
    }
    if (compiledVersion_ != pipeline_.sourceVersion()) {
        rebuildShaderProgram();
    }

    elapsedSec_ += 1.0 / 60.0;
    compositeSourceRGB();

    const int pw = pixel_w();
    const int ph = pixel_h();
    glViewport(0, 0, pw, ph);

    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0.0, static_cast<double>(pw), static_cast<double>(ph), 0.0, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    if (bezel_) {
        glClearColor(214.0f / 255.0f, 210.0f / 255.0f, 198.0f / 255.0f, 1.0f);
    } else {
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    }
    glClear(GL_COLOR_BUFFER_BIT);

    int ox, oy, dw, dh;
    computeViewport(pw, ph, ox, oy, dw, dh);

    if (glslReady_ && gGL.UseProgram) gGL.UseProgram(0);
    glDisable(GL_TEXTURE_2D);

    // Classic Platinum recessed CRT bezel drawn directly on GPU
    if (bezel_) {
        float bPad = std::max(4.0f, static_cast<float>(pixels_per_unit()) * 8.0f);
        float iPad = std::max(2.0f, static_cast<float>(pixels_per_unit()) * 4.0f);
        glColor3f(130.0f / 255.0f, 126.0f / 255.0f, 118.0f / 255.0f);
        glBegin(GL_QUADS);
        glVertex2f(ox - bPad, oy - bPad);
        glVertex2f(ox + dw + bPad, oy - bPad);
        glVertex2f(ox + dw + bPad, oy + dh + bPad);
        glVertex2f(ox - bPad, oy + dh + bPad);
        glEnd();

        glColor3f(28.0f / 255.0f, 28.0f / 255.0f, 30.0f / 255.0f);
        glBegin(GL_QUADS);
        glVertex2f(ox - iPad, oy - iPad);
        glVertex2f(ox + dw + iPad, oy - iPad);
        glVertex2f(ox + dw + iPad, oy + dh + iPad);
        glVertex2f(ox - iPad, oy + dh + iPad);
        glEnd();
    }

    // Upload 512x342 RGB framebuffer texture to GPU
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, texId_);
    GLint filter = smoothFilter_ ? GL_LINEAR : GL_NEAREST;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT,
                    GL_RGB, GL_UNSIGNED_BYTE, srcRGB_.data());

    // Bind GLSL ShaderPipeline program (with graceful fallback to fixed-function OpenGL!)
    if (shaderProg_ && gGL.UseProgram) {
        gGL.UseProgram(shaderProg_);
        if (locTex_ >= 0) gGL.Uniform1i(locTex_, 0);
        if (locMacSize_ >= 0) gGL.Uniform2f(locMacSize_, static_cast<float>(SCREEN_WIDTH), static_cast<float>(SCREEN_HEIGHT));
        if (locResolution_ >= 0) gGL.Uniform2f(locResolution_, static_cast<float>(dw), static_cast<float>(dh));
        if (locTime_ >= 0) gGL.Uniform1f(locTime_, static_cast<float>(elapsedSec_));

        if (locModEnabled_ >= 0 && locModIntensity_ >= 0) {
            GLint enabledArr[ShaderPipeline::MAX_MODIFIERS] = {};
            GLfloat intenArr[ShaderPipeline::MAX_MODIFIERS] = {};
            const auto& mods = pipeline_.modifiers();
            for (size_t i = 0; i < mods.size() && i < ShaderPipeline::MAX_MODIFIERS; ++i) {
                enabledArr[i] = mods[i].enabled ? 1 : 0;
                intenArr[i] = mods[i].intensity;
            }
            gGL.Uniform1iv(locModEnabled_, ShaderPipeline::MAX_MODIFIERS, enabledArr);
            gGL.Uniform1fv(locModIntensity_, ShaderPipeline::MAX_MODIFIERS, intenArr);
        }
    }

    glColor3f(1.0f, 1.0f, 1.0f);
    glBegin(GL_QUADS);
    glTexCoord2f(0.0f, 0.0f); glVertex2i(ox, oy);
    glTexCoord2f(1.0f, 0.0f); glVertex2i(ox + dw, oy);
    glTexCoord2f(1.0f, 1.0f); glVertex2i(ox + dw, oy + dh);
    glTexCoord2f(0.0f, 1.0f); glVertex2i(ox, oy + dh);
    glEnd();

    if (shaderProg_ && gGL.UseProgram) {
        gGL.UseProgram(0);
    }
    glDisable(GL_TEXTURE_2D);
}

int MacGLScreenWidget::handle(int event) {
    int mx = 0, my = 0;
    switch (event) {
        case FL_FOCUS:
        case FL_UNFOCUS:
            return 1;
        case FL_ENTER:
            cursor(FL_CURSOR_NONE);
            return 1;
        case FL_LEAVE:
            cursor(FL_CURSOR_DEFAULT);
            return 1;
        case FL_PUSH: {
            take_focus();
            screenCoords(Fl::event_x(), Fl::event_y(), mx, my);
            bool shift = (Fl::event_state() & FL_SHIFT) != 0;
            bool cmd   = (Fl::event_state() & (FL_CTRL | FL_META | FL_ALT)) != 0;
            bool dbl   = (Fl::event_clicks() > 0);
            desktop_.onMouseDown(mx, my, shift, cmd, dbl);
            redraw();
            return 1;
        }
        case FL_DRAG: {
            screenCoords(Fl::event_x(), Fl::event_y(), mx, my);
            desktop_.onMouseMove(mx, my, true);
            redraw();
            return 1;
        }
        case FL_MOVE: {
            screenCoords(Fl::event_x(), Fl::event_y(), mx, my);
            desktop_.onMouseMove(mx, my, false);
            redraw();
            return 1;
        }
        case FL_RELEASE: {
            screenCoords(Fl::event_x(), Fl::event_y(), mx, my);
            desktop_.onMouseUp(mx, my);
            redraw();
            return 1;
        }
        case FL_MOUSEWHEEL: {
            desktop_.onMouseWheel(Fl::event_dy());
            redraw();
            return 1;
        }
        case FL_KEYDOWN:
        case FL_SHORTCUT: {
            int key = Fl::event_key();
            int state = Fl::event_state();
            bool shift = (state & FL_SHIFT) != 0;
            bool hostMod = (state & (FL_CTRL | FL_ALT)) != 0;
            bool cmd = (state & (FL_CTRL | FL_META | FL_ALT)) != 0;

            // Let Fl_Menu_Bar handle host Ctrl/Alt menu shortcuts (Ctrl+O, Ctrl+G, Ctrl+D, Ctrl+E, Ctrl+Q, etc.)
            if (hostMod && key != FL_Left && key != FL_Right && key != FL_Up && key != FL_Down &&
                key != FL_Home && key != FL_End && key != FL_Page_Up && key != FL_Page_Down) {
                return 0;
            }
            if (key >= FL_F && key <= FL_F_Last) {
                return 0; // Let F5 Pause/Resume menu shortcut pass through
            }

            uint8_t ascii = 0;
            if (key == FL_BackSpace) ascii = 8;
            else if (key == FL_Delete) ascii = 127;
            else if (key == FL_Enter || key == FL_KP_Enter) ascii = '\r';
            else if (key == FL_Escape) ascii = 27;
            else if (key == FL_Home) ascii = 1;
            else if (key == FL_End) ascii = 4;
            else if (key == FL_Page_Up) ascii = 11;
            else if (key == FL_Page_Down) ascii = 12;
            else if (key == FL_Left) ascii = 28;
            else if (key == FL_Right) ascii = 29;
            else if (key == FL_Up) ascii = 30;
            else if (key == FL_Down) ascii = 31;
            else if (Fl::event_length() > 0) ascii = static_cast<uint8_t>(Fl::event_text()[0]);

            if (ascii != 0) {
                if (event == FL_SHORTCUT) take_focus();
                desktop_.onKeyDown(ascii, static_cast<uint8_t>(key & 0x7F), shift, cmd);
                redraw();
                return 1;
            }
            return 0;
        }
        case FL_KEYUP: {
            int key = Fl::event_key();
            uint8_t ascii = (Fl::event_length() > 0) ? static_cast<uint8_t>(Fl::event_text()[0]) : 0;
            desktop_.onKeyUp(ascii, static_cast<uint8_t>(key & 0x7F));
            return 1;
        }
    }
    return Fl_Gl_Window::handle(event);
}

} // namespace mac
