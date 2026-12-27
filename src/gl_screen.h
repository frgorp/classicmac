#pragma once

#include "memory.h"
#include "quickdraw.h"
#include "mac_desktop.h"
#include "shader_pipeline.h"

#include <FL/Fl_Gl_Window.H>
#include <cstdint>
#include <string>
#include <vector>

namespace mac {

enum class PhosphorMode {
    ClassicCRT = 0, // Crisp slightly cool P4 Macintosh CRT white
    PureBW     = 1, // Pure #FFFFFF / #000000
    WarmPaper  = 2  // Soft warm retro beige-white
};

void getPhosphorColors(PhosphorMode mode, uint8_t& wr, uint8_t& wg, uint8_t& wb,
                       uint8_t& br, uint8_t& bg, uint8_t& bb);

// Hardware-accelerated OpenGL 2.0+ / GLSL display widget with extensible ShaderPipeline.
// Self-contained (zero GLEW/GLAD dependencies): resolves GLSL entry points via glX/wgl.
// Gracefully falls back to fixed-function OpenGL textured quad if GLSL is unavailable.
class MacGLScreenWidget : public Fl_Gl_Window {
public:
    MacGLScreenWidget(int X, int Y, int W, int H, Memory& mem, QuickDraw& qd,
                      MacDesktop& desktop, ShaderPipeline& pipeline);
    ~MacGLScreenWidget() override;

    void setScale(int scale);
    void setDynamicScale(bool on) { dynamicScale_ = on; redraw(); }
    void setSmoothFilter(bool on) { smoothFilter_ = on; redraw(); }
    void setBezel(bool on) { bezel_ = on; redraw(); }
    void setPhosphor(PhosphorMode p) { phosphor_ = p; redraw(); }

    int scale() const { return scale_; }
    bool dynamicScale() const { return dynamicScale_; }
    bool smoothFilter() const { return smoothFilter_; }
    bool bezel() const { return bezel_; }
    PhosphorMode phosphor() const { return phosphor_; }

    // GPU diagnostics for the Shader Modifiers window
    std::string gpuRendererInfo() const { return gpuInfo_; }
    bool glslActive() const { return glslReady_ && shaderProg_ != 0; }
    std::string lastShaderError() const { return lastShaderErr_; }

protected:
    void draw() override;
    int handle(int event) override;

private:
    Memory& mem_;
    QuickDraw& qd_;
    MacDesktop& desktop_;
    ShaderPipeline& pipeline_;

    int scale_ = 2;
    bool dynamicScale_ = true;
    bool smoothFilter_ = false;
    bool bezel_ = true;
    PhosphorMode phosphor_ = PhosphorMode::ClassicCRT;

    std::vector<uint8_t> srcRGB_; // 512 * 342 * 3 composited Mac screen + cursor

    // OpenGL resource state
    bool glInitialized_ = false;
    bool glslReady_ = false;
    uint32_t texId_ = 0;
    uint32_t shaderProg_ = 0;
    uint64_t compiledVersion_ = 0;
    double elapsedSec_ = 0.0;
    std::string gpuInfo_ = "Initializing OpenGL...";
    std::string lastShaderErr_;

    // Cached uniform locations
    int locTex_ = -1;
    int locMacSize_ = -1;
    int locResolution_ = -1;
    int locTime_ = -1;
    int locModEnabled_ = -1;
    int locModIntensity_ = -1;

    void computeViewport(int availW, int availH, int& ox, int& oy, int& dw, int& dh) const;
    bool screenCoords(int fx, int fy, int& mx, int& my) const;
    void compositeSourceRGB();
    void initGLResources();
    void rebuildShaderProgram();
    void destroyShaderProgram();
};

} // namespace mac
