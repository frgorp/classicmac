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
    size_t selStart = 0;
    size_t selEnd = 0;
    bool hasSelectionRange = false;
    bool focused = false;
    bool checked = false;
    bool enabled = true;
    bool pressed = false;

    // Optional CSS author styling hints (defaults preserve Classic Mac chrome & all tests!)
    bool hasAuthorStyle = false;
    bool hasBgColor = false;
    RGBColor bgColor{255, 255, 255};
    uint8_t bgAlpha = 255;
    bool hasBorder = true;
    RGBColor borderColor{118, 118, 118};
    int borderWidth = 1;
    int borderRadius = 0;
    bool hasTextColor = false;
    RGBColor textColor{0, 0, 0};
    bool hasCaretColor = false;
    RGBColor caretColor{0, 0, 0};
    float fontSizePx = 13.0f;
};

// =========================================================================
// Pluggable UI Widget Framework Adapter (IWidgetFramework)
// =========================================================================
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
    virtual size_t hitTestTextCursor2D(const WidgetPaintState& state, int localClickX, int localClickY) const {
        (void)localClickY;
        return hitTestTextCursor(state, localClickX);
    }

    virtual bool handleTextKey(std::string& value, size_t& cursor, uint8_t ascii, bool multiline) const = 0;
    virtual bool handleTextKeyEx(std::string& value,
                                 size_t& selAnchor,
                                 size_t& selStart,
                                 size_t& selEnd,
                                 uint8_t ascii,
                                 bool shift,
                                 bool multiline) const;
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
    size_t hitTestTextCursor2D(const WidgetPaintState& state, int localClickX, int localClickY) const override;
    bool handleTextKey(std::string& value, size_t& cursor, uint8_t ascii, bool multiline) const override;
    bool handleTextKeyEx(std::string& value, size_t& selAnchor, size_t& selStart, size_t& selEnd,
                         uint8_t ascii, bool shift, bool multiline) const override;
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
    size_t hitTestTextCursor2D(const WidgetPaintState& state, int localClickX, int localClickY) const override;
    bool handleTextKey(std::string& value, size_t& cursor, uint8_t ascii, bool multiline) const override;
    bool handleTextKeyEx(std::string& value, size_t& selAnchor, size_t& selStart, size_t& selEnd,
                         uint8_t ascii, bool shift, bool multiline) const override;
};

std::unique_ptr<IWidgetFramework> createWidgetFramework(MacWebWidgetBackend kind);
std::unique_ptr<IWidgetFramework> createDefaultWidgetFramework();
bool parseWidgetBackend(const std::string& name, MacWebWidgetBackend& out);

} // namespace mac
