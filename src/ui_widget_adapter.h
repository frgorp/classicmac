#pragma once

#include "macweb_config.h"
#include "quickdraw.h"
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace mac {

enum class WidgetControlKind {
    TextField,
    PasswordField,
    TextArea,
    PushButton,
    DefaultButton,
    Checkbox,
    RadioButton,
    PopupSelect
};

struct WidgetPaintState {
    MacRect bounds{0, 0, 0, 0};
    WidgetControlKind kind = WidgetControlKind::TextField;
    std::string text;
    std::string placeholder;
    size_t cursorPos = 0;
    bool focused = false;
    bool checked = false;
    bool enabled = true;
    bool pressed = false;
};

// =========================================================================
// Pluggable UI Widget Framework Adapter (IWidgetFramework)
// =========================================================================
// Allows switching UI widget rendering/input toolkits at compile-time OR
// runtime without changing HTML/CSS layout or browser form logic:
//   - MacToolboxWidgetAdapter    (Mac OS Control Manager + TextEdit emulation;
//                                 same API/records as the real Toolbox)
//   - QuickDrawFlatWidgetAdapter (minimal flat theme, proves the seam works)
//   - Your own: subclass IWidgetFramework and call
//     WebEngine::setWidgetFramework(std::make_unique<MyAdapter>()).
class IWidgetFramework {
public:
    virtual ~IWidgetFramework() = default;

    virtual const char* backendName() const = 0;
    virtual MacWebWidgetBackend backendKind() const = 0;

    virtual void measureControl(WidgetControlKind kind,
                                const std::string& label,
                                int cols,
                                int rows,
                                int maxWidth,
                                int& outW,
                                int& outH) const = 0;

    virtual void drawControl(QuickDraw& qd, const WidgetPaintState& state) const = 0;

    virtual size_t hitTestTextCursor(const WidgetPaintState& state, int localClickX) const = 0;

    virtual bool handleTextKey(std::string& value, size_t& cursor, uint8_t ascii, bool multiline) const = 0;
};

// Adapter 1 (Default): Classic Mac OS Control Manager + TextEdit Toolkit Emulation
class MacToolboxWidgetAdapter : public IWidgetFramework {
public:
    const char* backendName() const override { return "MacToolbox (Emulated)"; }
    MacWebWidgetBackend backendKind() const override { return MacWebWidgetBackend::MacToolboxEmu; }

    void measureControl(WidgetControlKind kind, const std::string& label,
                        int cols, int rows, int maxWidth,
                        int& outW, int& outH) const override;
    void drawControl(QuickDraw& qd, const WidgetPaintState& state) const override;
    size_t hitTestTextCursor(const WidgetPaintState& state, int localClickX) const override;
    bool handleTextKey(std::string& value, size_t& cursor, uint8_t ascii, bool multiline) const override;
};

// Adapter 2: Minimalist Flat QuickDraw Widgets (for lightweight / alternate UI theme testing)
class QuickDrawFlatWidgetAdapter : public IWidgetFramework {
public:
    const char* backendName() const override { return "QuickDraw Flat"; }
    MacWebWidgetBackend backendKind() const override { return MacWebWidgetBackend::QuickDrawFlat; }

    void measureControl(WidgetControlKind kind, const std::string& label,
                        int cols, int rows, int maxWidth,
                        int& outW, int& outH) const override;
    void drawControl(QuickDraw& qd, const WidgetPaintState& state) const override;
    size_t hitTestTextCursor(const WidgetPaintState& state, int localClickX) const override;
    bool handleTextKey(std::string& value, size_t& cursor, uint8_t ascii, bool multiline) const override;
};

// Factory helpers. parseWidgetBackend() accepts "toolbox" or "flat" (used by --widgets=).
std::unique_ptr<IWidgetFramework> createWidgetFramework(MacWebWidgetBackend kind);
std::unique_ptr<IWidgetFramework> createDefaultWidgetFramework();
bool parseWidgetBackend(const std::string& name, MacWebWidgetBackend& out);

} // namespace mac
