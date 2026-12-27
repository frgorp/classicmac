#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace mac {

// Extensible GPU Shader Modifier descriptor.
// Add new modifiers via ShaderPipeline::addModifier() and they automatically
// compile into the GLSL pipeline and appear in the FLTK Shader Modifiers window!
struct ShaderModifier {
    std::string id;          // Unique identifier (valid GLSL identifier suffix)
    std::string name;        // Display name in UI
    std::string description; // Short description
    bool enabled = false;
    float intensity = 0.5f;  // Normalized [0.0, 1.0]
    std::string glslUVBody;  // Optional UV transform (takes vec2 uv, float intensity -> returns vec2)
    std::string glslBody;    // Color transform (takes vec3 col, vec2 uv, float intensity -> returns vec3)
};

class ShaderPipeline {
public:
    static constexpr int MAX_MODIFIERS = 16;

    ShaderPipeline();

    void registerBuiltinModifiers();
    bool addModifier(const ShaderModifier& mod);

    std::vector<ShaderModifier>& modifiers() { return mods_; }
    const std::vector<ShaderModifier>& modifiers() const { return mods_; }

    ShaderModifier* findModifier(const std::string& id);
    const ShaderModifier* findModifier(const std::string& id) const;

    bool setEnabled(const std::string& id, bool enabled);
    bool setIntensity(const std::string& id, float intensity);
    void applyClassicCRTPreset();
    void resetAll();

    // Custom user GLSL fragment shader file support
    bool loadCustomFragmentFile(const std::string& path, std::string& errorMsg);
    void setCustomFragmentSource(const std::string& source, const std::string& label = "Custom");
    void clearCustomFragment();
    bool hasCustomFragment() const { return !customFragSource_.empty(); }
    const std::string& customFragmentName() const { return customFragName_; }

    // Revision counter (incremented whenever GLSL source needs recompile)
    uint64_t sourceVersion() const { return sourceVersion_; }

    // Generate complete GLSL #version 120 shaders (universally supported on OpenGL 2.1+)
    std::string generateVertexShader() const;
    std::string generateFragmentShader() const;

private:
    std::vector<ShaderModifier> mods_;
    std::string customFragSource_;
    std::string customFragName_;
    uint64_t sourceVersion_ = 1;
};

} // namespace mac
