#include "shader_pipeline.h"
#include <algorithm>
#include <fstream>
#include <sstream>

namespace mac {

ShaderPipeline::ShaderPipeline() {
    registerBuiltinModifiers();
}

void ShaderPipeline::registerBuiltinModifiers() {
    mods_.clear();

    // 1. CRT Glass Curvature (barrel distortion)
    addModifier({
        "crt_curve",
        "CRT Curvature",
        "Classic 9-inch Macintosh curved CRT glass barrel distortion",
        false,
        0.35f,
        // UV transform:
        "    vec2 c = uv * 2.0 - 1.0;\n"
        "    float k = 0.22 * intensity;\n"
        "    vec2 off = c.yx * c.yx;\n"
        "    c += c * off * k;\n"
        "    return c * 0.5 + 0.5;\n",
        // Color transform (clean black mask outside curved tube):
        "    return col;\n"
    });

    // 2. CRT Scanlines (synced to 342-line Macintosh raster)
    addModifier({
        "scanlines",
        "CRT Scanlines",
        "Analog horizontal scanlines aligned to the 342-line Mac display",
        false,
        0.45f,
        "",
        "    float scan = 0.5 + 0.5 * cos(uv.y * uMacSize.y * 6.2831853);\n"
        "    float dark = 1.0 - intensity * 0.48 * scan;\n"
        "    return col * dark;\n"
    });

    // 3. Phosphor Bloom / Glow
    addModifier({
        "bloom",
        "Phosphor Bloom",
        "Soft analog CRT phosphor halo around bright pixels",
        false,
        0.40f,
        "",
        "    vec2 px = 1.35 / uMacSize;\n"
        "    vec3 glow = vec3(0.0);\n"
        "    glow += texture2D(uTex, clamp(uv + vec2( px.x,  0.0), 0.0, 1.0)).rgb;\n"
        "    glow += texture2D(uTex, clamp(uv + vec2(-px.x,  0.0), 0.0, 1.0)).rgb;\n"
        "    glow += texture2D(uTex, clamp(uv + vec2( 0.0,  px.y), 0.0, 1.0)).rgb;\n"
        "    glow += texture2D(uTex, clamp(uv + vec2( 0.0, -px.y), 0.0, 1.0)).rgb;\n"
        "    glow += texture2D(uTex, clamp(uv + vec2( px.x,  px.y), 0.0, 1.0)).rgb * 0.5;\n"
        "    glow += texture2D(uTex, clamp(uv + vec2(-px.x, -px.y), 0.0, 1.0)).rgb * 0.5;\n"
        "    glow += texture2D(uTex, clamp(uv + vec2( px.x, -px.y), 0.0, 1.0)).rgb * 0.5;\n"
        "    glow += texture2D(uTex, clamp(uv + vec2(-px.x,  px.y), 0.0, 1.0)).rgb * 0.5;\n"
        "    glow /= 6.0;\n"
        "    return clamp(col + glow * (0.28 * intensity), 0.0, 1.0);\n"
    });

    // 4. Aperture Grille / Phosphor Triad Mask (Mac II Trinitron look)
    addModifier({
        "aperture",
        "Aperture Grille",
        "Subtle Sony Trinitron vertical RGB phosphor triad mask",
        false,
        0.35f,
        "",
        "    float sub = mod(floor(gl_FragCoord.x), 3.0);\n"
        "    vec3 mask = vec3(1.0 - 0.35 * intensity);\n"
        "    if (sub < 0.5) mask.r = 1.0 + 0.12 * intensity;\n"
        "    else if (sub < 1.5) mask.g = 1.0 + 0.12 * intensity;\n"
        "    else mask.b = 1.0 + 0.12 * intensity;\n"
        "    return clamp(col * mask, 0.0, 1.0);\n"
    });

    // 5. Chromatic Convergence (subtle analog RGB gun offset)
    addModifier({
        "chromatic",
        "RGB Convergence",
        "Subtle analog CRT beam convergence fringe near edges",
        false,
        0.30f,
        "",
        "    vec2 dir = (uv - 0.5) * (0.0045 * intensity);\n"
        "    float r = texture2D(uTex, clamp(uv + dir, 0.0, 1.0)).r;\n"
        "    float b = texture2D(uTex, clamp(uv - dir, 0.0, 1.0)).b;\n"
        "    return mix(col, vec3(r, col.g, b), 0.75);\n"
    });

    // 6. CRT Corner Vignette
    addModifier({
        "vignette",
        "CRT Vignette",
        "Soft corner darkening of a vintage CRT monitor",
        false,
        0.40f,
        "",
        "    vec2 d = (uv - 0.5) * 2.0;\n"
        "    float r2 = dot(d, d);\n"
        "    float vig = clamp(1.0 - r2 * 0.24 * intensity, 0.25, 1.0);\n"
        "    return col * vig;\n"
    });

    // 7. Retro Amber / Green Monochrome Phosphor Tint
    addModifier({
        "amber_tint",
        "Amber P3 Phosphor",
        "Classic warm P3 amber CRT monochrome phosphor tint",
        false,
        0.85f,
        "",
        "    float lum = dot(col, vec3(0.299, 0.587, 0.114));\n"
        "    vec3 amber = vec3(lum * 1.05, lum * 0.68, lum * 0.14);\n"
        "    return mix(col, clamp(amber, 0.0, 1.0), intensity);\n"
    });

    sourceVersion_++;
}

bool ShaderPipeline::addModifier(const ShaderModifier& mod) {
    if (mods_.size() >= MAX_MODIFIERS || mod.id.empty()) return false;
    for (auto& existing : mods_) {
        if (existing.id == mod.id) {
            existing = mod;
            sourceVersion_++;
            return true;
        }
    }
    mods_.push_back(mod);
    sourceVersion_++;
    return true;
}

ShaderModifier* ShaderPipeline::findModifier(const std::string& id) {
    for (auto& m : mods_) {
        if (m.id == id) return &m;
    }
    return nullptr;
}

const ShaderModifier* ShaderPipeline::findModifier(const std::string& id) const {
    for (const auto& m : mods_) {
        if (m.id == id) return &m;
    }
    return nullptr;
}

bool ShaderPipeline::setEnabled(const std::string& id, bool enabled) {
    if (auto* m = findModifier(id)) {
        m->enabled = enabled;
        return true;
    }
    return false;
}

bool ShaderPipeline::setIntensity(const std::string& id, float intensity) {
    if (auto* m = findModifier(id)) {
        m->intensity = std::clamp(intensity, 0.0f, 1.0f);
        return true;
    }
    return false;
}

void ShaderPipeline::applyClassicCRTPreset() {
    resetAll();
    setEnabled("crt_curve", true);  setIntensity("crt_curve", 0.30f);
    setEnabled("scanlines", true);  setIntensity("scanlines", 0.42f);
    setEnabled("bloom", true);      setIntensity("bloom", 0.35f);
    setEnabled("vignette", true);   setIntensity("vignette", 0.35f);
}

void ShaderPipeline::resetAll() {
    clearCustomFragment();
    for (auto& m : mods_) m.enabled = false;
}

bool ShaderPipeline::loadCustomFragmentFile(const std::string& path, std::string& errorMsg) {
    std::ifstream in(path);
    if (!in) {
        errorMsg = "Cannot open shader file: " + path;
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    std::string src = ss.str();
    if (src.empty()) {
        errorMsg = "Shader file is empty.";
        return false;
    }
    size_t pos = path.find_last_of("/\\");
    std::string label = (pos == std::string::npos) ? path : path.substr(pos + 1);
    setCustomFragmentSource(src, label);
    return true;
}

void ShaderPipeline::setCustomFragmentSource(const std::string& source, const std::string& label) {
    customFragSource_ = source;
    customFragName_ = label;
    sourceVersion_++;
}

void ShaderPipeline::clearCustomFragment() {
    if (!customFragSource_.empty()) {
        customFragSource_.clear();
        customFragName_.clear();
        sourceVersion_++;
    }
}

std::string ShaderPipeline::generateVertexShader() const {
    return
        "#version 120\n"
        "varying vec2 vUV;\n"
        "void main() {\n"
        "    vUV = gl_MultiTexCoord0.xy;\n"
        "    gl_Position = gl_ModelViewProjectionMatrix * gl_Vertex;\n"
        "}\n";
}

std::string ShaderPipeline::generateFragmentShader() const {
    if (!customFragSource_.empty()) {
        return customFragSource_;
    }

    std::ostringstream ss;
    ss << "#version 120\n"
       << "uniform sampler2D uTex;\n"
       << "uniform vec2 uMacSize;\n"
       << "uniform vec2 uResolution;\n"
       << "uniform float uTime;\n"
       << "uniform int uSharpScale;\n"
       << "uniform int uModEnabled[" << MAX_MODIFIERS << "];\n"
       << "uniform float uModIntensity[" << MAX_MODIFIERS << "];\n"
       << "varying vec2 vUV;\n\n";

    // Emit each registered modifier's UV and Color GLSL functions
    for (size_t i = 0; i < mods_.size(); ++i) {
        const auto& m = mods_[i];
        if (!m.glslUVBody.empty()) {
            ss << "vec2 mod_uv_" << m.id << "(vec2 uv, float intensity) {\n"
               << m.glslUVBody << "}\n\n";
        }
        if (!m.glslBody.empty()) {
            ss << "vec3 mod_col_" << m.id << "(vec3 col, vec2 uv, float intensity) {\n"
               << m.glslBody << "}\n\n";
        }
    }

    ss << "void main() {\n"
       << "    vec2 uv = vUV;\n";
    for (size_t i = 0; i < mods_.size(); ++i) {
        if (!mods_[i].glslUVBody.empty()) {
            ss << "    if (uModEnabled[" << i << "] != 0) {\n"
               << "        uv = mod_uv_" << mods_[i].id << "(uv, uModIntensity[" << i << "]);\n"
               << "    }\n";
        }
    }

    ss << "    if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0) {\n"
       << "        gl_FragColor = vec4(0.06, 0.06, 0.07, 1.0);\n"
       << "        return;\n"
       << "    }\n"
       << "    vec2 sampleUV = uv;\n"
       << "    if (uSharpScale != 0 && uMacSize.x > 0.0 && uResolution.x > 0.0) {\n"
       << "        vec2 scale = uResolution / uMacSize;\n"
       << "        vec2 p = uv * uMacSize - 0.5;\n"
       << "        vec2 fl = floor(p);\n"
       << "        vec2 fr = p - fl;\n"
       << "        vec2 smoothFr = clamp((fr - 0.5) * scale + 0.5, 0.0, 1.0);\n"
       << "        sampleUV = clamp((fl + 0.5 + smoothFr) / uMacSize, 0.0, 1.0);\n"
       << "    }\n"
       << "    vec3 col = texture2D(uTex, sampleUV).rgb;\n";

    for (size_t i = 0; i < mods_.size(); ++i) {
        if (!mods_[i].glslBody.empty()) {
            ss << "    if (uModEnabled[" << i << "] != 0) {\n"
               << "        col = mod_col_" << mods_[i].id << "(col, uv, uModIntensity[" << i << "]);\n"
               << "    }\n";
        }
    }

    ss << "    gl_FragColor = vec4(clamp(col, 0.0, 1.0), 1.0);\n"
       << "}\n";
    return ss.str();
}

} // namespace mac
