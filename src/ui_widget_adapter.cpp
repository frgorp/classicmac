#include "ui_widget_adapter.h"
#include "mac_toolbox_ui.h"
#include "fonts.h"
#include <algorithm>

namespace mac {

// =========================================================================
// Adapter 1: MacToolboxWidgetAdapter (Control Manager + TextEdit API)
// =========================================================================

void MacToolboxWidgetAdapter::measureControl(WidgetControlKind kind,
                                             const std::string& label,
                                             int cols,
                                             int rows,
                                             int maxWidth,
                                             int& outW,
                                             int& outH) const {
    int capW = std::max(80, maxWidth - 12);
    switch (kind) {
        case WidgetControlKind::Checkbox:
        case WidgetControlKind::RadioButton:
            outW = 14;
            outH = 14;
            break;
        case WidgetControlKind::PushButton:
        case WidgetControlKind::DefaultButton: {
            int tw = BitmapFonts::stringWidth(FONT_CHICAGO, label);
            outW = std::clamp(tw + 22, 52, capW);
            outH = 22;
            break;
        }
        case WidgetControlKind::PopupSelect: {
            int tw = BitmapFonts::stringWidth(FONT_GENEVA, label);
            outW = std::clamp(tw + 26, 72, capW);
            outH = 22;
            break;
        }
        case WidgetControlKind::TextArea:
            outW = std::clamp(cols * 6 + 14, 120, std::min(420, capW));
            outH = std::clamp(rows * 13 + 8, 40, 120);
            break;
        case WidgetControlKind::TextField:
        case WidgetControlKind::PasswordField:
        default:
            outW = std::clamp(cols * 6 + 14, 96, std::min(420, capW));
            outH = 22;
            break;
    }
}

void MacToolboxWidgetAdapter::drawControl(QuickDraw& qd, const WidgetPaintState& state) const {
    using namespace toolbox_ui;
    switch (state.kind) {
        case WidgetControlKind::PushButton:
        case WidgetControlKind::DefaultButton: {
            auto ctrl = NewControl(state.bounds, state.text, true, 0, 0, 1, pushButProc);
            ctrl->isDefault = (state.kind == WidgetControlKind::DefaultButton);
            if (!state.enabled) HiliteControl(ctrl, 255);
            else if (state.pressed) HiliteControl(ctrl, kControlButtonPart);
            Draw1Control(qd, ctrl);
            break;
        }
        case WidgetControlKind::Checkbox: {
            auto ctrl = NewControl(state.bounds, "", true, state.checked ? 1 : 0, 0, 1, checkBoxProc);
            if (!state.enabled) HiliteControl(ctrl, 255);
            Draw1Control(qd, ctrl);
            break;
        }
        case WidgetControlKind::RadioButton: {
            auto ctrl = NewControl(state.bounds, "", true, state.checked ? 1 : 0, 0, 1, radioButProc);
            if (!state.enabled) HiliteControl(ctrl, 255);
            Draw1Control(qd, ctrl);
            break;
        }
        case WidgetControlKind::PopupSelect: {
            auto ctrl = NewControl(state.bounds, state.text, true, 0, 0, 1, popupMenuProc);
            if (!state.enabled) HiliteControl(ctrl, 255);
            Draw1Control(qd, ctrl);
            break;
        }
        case WidgetControlKind::TextField:
        case WidgetControlKind::PasswordField:
        case WidgetControlKind::TextArea: {
            bool multi = (state.kind == WidgetControlKind::TextArea);
            bool pwd = (state.kind == WidgetControlKind::PasswordField);
            auto te = TENew(state.bounds, state.bounds, multi, pwd);
            TESetText(te, state.text);
            TESetSelect(te, state.cursorPos, state.cursorPos);
            if (state.focused) TEActivate(te);
            else TEDeactivate(te);
            te->enabled = state.enabled;
            TEUpdate(qd, te, state.placeholder);
            break;
        }
    }
}

size_t MacToolboxWidgetAdapter::hitTestTextCursor(const WidgetPaintState& state, int localClickX) const {
    using namespace toolbox_ui;
    bool multi = (state.kind == WidgetControlKind::TextArea);
    bool pwd = (state.kind == WidgetControlKind::PasswordField);
    auto te = TENew(state.bounds, state.bounds, multi, pwd);
    TESetText(te, state.text);
    return TEClick(te, static_cast<int16_t>(localClickX), state.bounds.top);
}

bool MacToolboxWidgetAdapter::handleTextKey(std::string& value, size_t& cursor, uint8_t ascii, bool multiline) const {
    using namespace toolbox_ui;
    auto te = TENew({0, 0, 22, 200}, {0, 0, 22, 200}, multiline, false);
    TESetText(te, value);
    TESetSelect(te, cursor, cursor);
    bool consumed = TEKey(te, ascii);
    if (consumed) {
        value = TEGetText(te);
        cursor = te->selStart;
    }
    return consumed;
}

// =========================================================================
// Adapter 2: QuickDrawFlatWidgetAdapter (Minimalist Flat Retro Theme)
// =========================================================================

void QuickDrawFlatWidgetAdapter::measureControl(WidgetControlKind kind,
                                                const std::string& label,
                                                int cols,
                                                int rows,
                                                int maxWidth,
                                                int& outW,
                                                int& outH) const {
    int capW = std::max(80, maxWidth - 12);
    switch (kind) {
        case WidgetControlKind::Checkbox:
        case WidgetControlKind::RadioButton:
            outW = 14; outH = 14; break;
        case WidgetControlKind::PushButton:
        case WidgetControlKind::DefaultButton: {
            int tw = BitmapFonts::stringWidth(FONT_GENEVA, label);
            outW = std::clamp(tw + 18, 48, capW);
            outH = 20;
            break;
        }
        case WidgetControlKind::PopupSelect: {
            int tw = BitmapFonts::stringWidth(FONT_GENEVA, label);
            outW = std::clamp(tw + 22, 68, capW);
            outH = 20;
            break;
        }
        case WidgetControlKind::TextArea:
            outW = std::clamp(cols * 6 + 12, 120, std::min(420, capW));
            outH = std::clamp(rows * 13 + 8, 40, 120);
            break;
        default:
            outW = std::clamp(cols * 6 + 12, 96, std::min(420, capW));
            outH = 20;
            break;
    }
}

void QuickDrawFlatWidgetAdapter::drawControl(QuickDraw& qd, const WidgetPaintState& state) const {
    GrafState saved = qd.state();
    qd.penNormal();
    const MacRect& r = state.bounds;

    if (state.kind == WidgetControlKind::PushButton || state.kind == WidgetControlKind::DefaultButton) {
        if (qd.colorMode()) {
            qd.fillRectRGB(r, state.kind == WidgetControlKind::DefaultButton
                                  ? RGBColor{48, 92, 184}
                                  : RGBColor{230, 232, 238});
            qd.setForeColor({40, 48, 72});
            qd.frameRect(r);
            qd.setForeColor(state.kind == WidgetControlKind::DefaultButton
                                ? RGBColor{255, 255, 255}
                                : RGBColor{0, 0, 0});
        } else {
            qd.fillRect(r, QuickDraw::PAT_WHITE);
            qd.frameRect(r);
        }
        qd.state().txFont = FONT_GENEVA;
        qd.state().txFace = STYLE_BOLD;
        qd.state().txMode = srcOr;
        qd.drawCenteredString(r, state.text);
    } else if (state.kind == WidgetControlKind::Checkbox || state.kind == WidgetControlKind::RadioButton) {
        MacRect box = {static_cast<int16_t>(r.top + 1), static_cast<int16_t>(r.left + 1),
                       static_cast<int16_t>(r.top + 13), static_cast<int16_t>(r.left + 13)};
        qd.fillRect(box, QuickDraw::PAT_WHITE);
        qd.frameRect(box);
        if (state.checked) {
            MacRect inner = {static_cast<int16_t>(box.top + 3), static_cast<int16_t>(box.left + 3),
                             static_cast<int16_t>(box.bottom - 3), static_cast<int16_t>(box.right - 3)};
            if (qd.colorMode()) qd.fillRectRGB(inner, {48, 92, 184});
            else qd.fillRect(inner, QuickDraw::PAT_BLACK);
        }
    } else {
        // Flat text field / textarea / popup
        if (qd.colorMode()) qd.fillRectRGB(r, {250, 251, 254});
        else qd.fillRect(r, QuickDraw::PAT_WHITE);
        qd.setForeColor(state.focused && qd.colorMode() ? RGBColor{24, 112, 224} : RGBColor{110, 116, 134});
        qd.frameRect(r);
        qd.setForeColor({0, 0, 0});

        std::string shown = state.text.empty() && !state.focused ? state.placeholder
                          : (state.kind == WidgetControlKind::PasswordField
                                 ? std::string(state.text.size(), '*')
                                 : state.text);
        if (state.focused) {
            size_t cur = std::min(state.cursorPos, shown.size());
            shown.insert(cur, 1, '|');
        }
        qd.state().txFont = FONT_GENEVA;
        qd.state().txFace = STYLE_PLAIN;
        qd.state().txMode = srcOr;
        int maxW = std::max(16, r.width() - 10);
        while (shown.size() > 1 && BitmapFonts::stringWidth(FONT_GENEVA, shown) > maxW) {
            shown.erase(shown.begin());
        }
        int textY = r.top + std::max(10, (r.height() + BitmapFonts::fontAscent(FONT_GENEVA)) / 2 - 1);
        qd.drawStringAt(static_cast<int16_t>(r.left + 5), static_cast<int16_t>(textY), shown);
    }

    qd.state() = saved;
}

size_t QuickDrawFlatWidgetAdapter::hitTestTextCursor(const WidgetPaintState& state, int localClickX) const {
    MacToolboxWidgetAdapter helper;
    return helper.hitTestTextCursor(state, localClickX);
}

bool QuickDrawFlatWidgetAdapter::handleTextKey(std::string& value, size_t& cursor, uint8_t ascii, bool multiline) const {
    MacToolboxWidgetAdapter helper;
    return helper.handleTextKey(value, cursor, ascii, multiline);
}

// =========================================================================
// Factory
// =========================================================================

std::unique_ptr<IWidgetFramework> createWidgetFramework(MacWebWidgetBackend kind) {
    switch (kind) {
        case MacWebWidgetBackend::QuickDrawFlat:
            return std::make_unique<QuickDrawFlatWidgetAdapter>();
        case MacWebWidgetBackend::MacToolboxEmu:
        default:
            return std::make_unique<MacToolboxWidgetAdapter>();
    }
}

std::unique_ptr<IWidgetFramework> createDefaultWidgetFramework() {
#if MACWEB_WIDGET_BACKEND == MACWEB_WIDGET_QD_FLAT
    return createWidgetFramework(MacWebWidgetBackend::QuickDrawFlat);
#else
    return createWidgetFramework(MacWebWidgetBackend::MacToolboxEmu);
#endif
}

bool parseWidgetBackend(const std::string& name, MacWebWidgetBackend& out) {
    if (name == "toolbox" || name == "mactoolbox") { out = MacWebWidgetBackend::MacToolboxEmu; return true; }
    if (name == "flat" || name == "qdflat")        { out = MacWebWidgetBackend::QuickDrawFlat; return true; }
    return false;
}

} // namespace mac
