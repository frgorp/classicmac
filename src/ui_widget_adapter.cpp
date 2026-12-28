#include "ui_widget_adapter.h"
#include "mac_toolbox_ui.h"
#include "fonts.h"
#include <algorithm>
#include <cmath>

namespace mac {

namespace {

static void blendPixel(QuickDraw& qd, int gx, int gy, RGBColor src, uint8_t alpha) {
    if (alpha == 0) return;
    int sw = qd.screenWidth();
    int sh = qd.screenHeight();
    const GrafState& st = qd.state();
    if (gx < std::max<int>(0, st.clipRect.left) || gx >= std::min<int>(sw, st.clipRect.right) ||
        gy < std::max<int>(0, st.clipRect.top)  || gy >= std::min<int>(sh, st.clipRect.bottom)) return;
    if (!qd.colorMode()) {
        if (alpha >= 128) {
            int lum = (src.r * 3 + src.g * 6 + src.b) / 10;
            qd.setPixelGlobal(gx, gy, lum < 140);
        }
        return;
    }
    if (alpha >= 253) {
        qd.setPixelRGBGlobal(gx, gy, src);
        return;
    }
    const uint8_t* cfb = qd.colorFramebuffer();
    size_t off = static_cast<size_t>((gy * sw + gx) * 3);
    uint16_t inv = static_cast<uint16_t>(255 - alpha);
    qd.setPixelRGBGlobal(gx, gy, {
        static_cast<uint8_t>((src.r * alpha + cfb[off + 0] * inv + 127) / 255),
        static_cast<uint8_t>((src.g * alpha + cfb[off + 1] * inv + 127) / 255),
        static_cast<uint8_t>((src.b * alpha + cfb[off + 2] * inv + 127) / 255)
    });
}

static void drawModernRoundedBox(QuickDraw& qd, const MacRect& r, int radius,
                                 bool fill, RGBColor bg, uint8_t bgAlpha,
                                 bool stroke, RGBColor border, int borderW) {
    if (r.empty()) return;
    int w = r.width();
    int h = r.height();
    float rad = static_cast<float>(std::clamp(radius, 0, std::min(w, h) / 2));
    int ox = qd.state().origin.h;
    int oy = qd.state().origin.v;
    float bw = stroke ? static_cast<float>(std::max(1, borderW)) : 0.0f;

    for (int py = 0; py < h; ++py) {
        int gy = oy + r.top + py;
        float fy = static_cast<float>(py) + 0.5f;
        for (int px = 0; px < w; ++px) {
            int gx = ox + r.left + px;
            float fx = static_cast<float>(px) + 0.5f;
            // Signed distance to rounded rect
            float qx = std::fabs(fx - w * 0.5f) - (w * 0.5f - rad);
            float qy = std::fabs(fy - h * 0.5f) - (h * 0.5f - rad);
            float sd = std::hypot(std::max(qx, 0.0f), std::max(qy, 0.0f)) + std::min(std::max(qx, qy), 0.0f) - rad;
            if (sd >= 0.5f) continue;
            float covOuter = std::clamp(0.5f - sd, 0.0f, 1.0f);
            if (fill && bgAlpha > 0) {
                uint8_t a = static_cast<uint8_t>(std::lround(covOuter * bgAlpha));
                blendPixel(qd, gx, gy, bg, a);
            }
            if (stroke && bw > 0.0f) {
                float covInner = std::clamp(0.5f - (sd + bw), 0.0f, 1.0f);
                float ring = std::clamp(covOuter - covInner, 0.0f, 1.0f);
                if (ring > 0.01f) {
                    blendPixel(qd, gx, gy, border, static_cast<uint8_t>(std::lround(ring * 255.0f)));
                }
            }
        }
    }
}

static void drawAuthorStyledControl(QuickDraw& qd, const WidgetPaintState& state) {
    GrafState saved = qd.state();
    const MacRect& r = state.bounds;
    auto& tt = TrueTypeFonts::instance();
    bool useTT = tt.available();

    if (state.kind == WidgetControlKind::Checkbox || state.kind == WidgetControlKind::RadioButton) {
        int sz = std::clamp(std::min(r.width(), r.height()), 12, 18);
        int bx = r.left + (r.width() - sz) / 2;
        int by = r.top + (r.height() - sz) / 2;
        MacRect box{static_cast<int16_t>(by), static_cast<int16_t>(bx),
                    static_cast<int16_t>(by + sz), static_cast<int16_t>(bx + sz)};
        int rad = (state.kind == WidgetControlKind::RadioButton) ? (sz / 2) : 3;
        RGBColor fillC = state.checked ? RGBColor{26, 115, 232} : RGBColor{255, 255, 255};
        RGBColor bordC = state.checked ? RGBColor{26, 115, 232} : RGBColor{118, 118, 118};
        drawModernRoundedBox(qd, box, rad, true, fillC, 255, true, bordC, 1);
        if (state.checked) {
            if (state.kind == WidgetControlKind::RadioButton) {
                MacRect dot{static_cast<int16_t>(by + 4), static_cast<int16_t>(bx + 4),
                            static_cast<int16_t>(by + sz - 4), static_cast<int16_t>(bx + sz - 4)};
                drawModernRoundedBox(qd, dot, dot.width() / 2, true, {255, 255, 255}, 255, false, {0,0,0}, 0);
            } else {
                qd.setForeColor({255, 255, 255});
                qd.moveTo(static_cast<int16_t>(bx + 3), static_cast<int16_t>(by + sz / 2));
                qd.lineTo(static_cast<int16_t>(bx + sz / 2 - 1), static_cast<int16_t>(by + sz - 4));
                qd.lineTo(static_cast<int16_t>(bx + sz - 3), static_cast<int16_t>(by + 3));
            }
        }
        qd.state() = saved;
        return;
    }

    bool isButton = (state.kind == WidgetControlKind::PushButton || state.kind == WidgetControlKind::DefaultButton);
    RGBColor bg = state.hasBgColor ? state.bgColor : (isButton ? RGBColor{248, 249, 250} : RGBColor{255, 255, 255});
    uint8_t bgA = state.hasBgColor ? state.bgAlpha : 255;
    RGBColor textC = state.hasTextColor ? state.textColor : RGBColor{60, 64, 67};
    bool stroke = state.hasBorder && state.borderWidth > 0;
    RGBColor borderC = state.focused ? RGBColor{26, 115, 232} : state.borderColor;
    int rad = state.borderRadius;

    drawModernRoundedBox(qd, r, rad, bgA > 0, bg, bgA, stroke, borderC, state.borderWidth);

    // Clip text inside padding
    MacRect innerG{
        static_cast<int16_t>(saved.origin.v + r.top + 1),
        static_cast<int16_t>(saved.origin.h + r.left + 4),
        static_cast<int16_t>(saved.origin.v + r.bottom - 1),
        static_cast<int16_t>(saved.origin.h + r.right - (state.kind == WidgetControlKind::PopupSelect ? 16 : 4))
    };
    MacRect clip{
        std::max(saved.clipRect.top, innerG.top),
        std::max(saved.clipRect.left, innerG.left),
        std::min(saved.clipRect.bottom, innerG.bottom),
        std::min(saved.clipRect.right, innerG.right)
    };
    qd.setClipRect(clip);

    std::string shown;
    bool isPh = false;
    if (!state.text.empty()) {
        shown = (state.kind == WidgetControlKind::PasswordField)
                    ? std::string(state.text.size(), '*') : state.text;
    } else if (!state.focused && !state.placeholder.empty()) {
        shown = state.placeholder;
        isPh = true;
    }
    if (state.focused && !isButton && state.kind != WidgetControlKind::PopupSelect) {
        size_t c = std::min(state.cursorPos, shown.size());
        shown.insert(c, 1, '|');
    }
    if (isPh) textC = {112, 117, 122};

    if (useTT && !shown.empty()) {
        TTFontSpec fs;
        fs.family = TTFontFamily::Sans;
        fs.sizePx = std::clamp(state.fontSizePx, 10.0f, 24.0f);
        auto fm = tt.metrics(fs);
        float tw = tt.measureText(fs, shown);
        float tx = isButton
                       ? (static_cast<float>(r.left) + (static_cast<float>(r.width()) - tw) * 0.5f)
                       : static_cast<float>(r.left + 6);
        float baseline = static_cast<float>(r.top) +
                         (static_cast<float>(r.height()) + fm.capHeight) * 0.5f;
        tt.drawText(qd, fs, shown.data(), shown.size(), tx, baseline, textC, 255);
    } else if (!shown.empty()) {
        qd.state().txFont = FONT_GENEVA;
        qd.state().txFace = STYLE_PLAIN;
        qd.state().txMode = srcOr;
        qd.setForeColor(textC);
        if (isButton) {
            qd.drawCenteredString(r, shown);
        } else {
            int ty = r.top + (r.height() + BitmapFonts::fontAscent(FONT_GENEVA)) / 2 - 1;
            qd.drawStringAt(static_cast<int16_t>(r.left + 6), static_cast<int16_t>(ty), shown);
        }
    }

    // Chevron for <select>
    if (state.kind == WidgetControlKind::PopupSelect) {
        qd.setClipRect(saved.clipRect);
        int cx = r.right - 11;
        int cy = r.top + r.height() / 2 - 2;
        qd.setForeColor({60, 64, 67});
        for (int row = 0; row < 4; ++row) {
            qd.moveTo(static_cast<int16_t>(cx + row), static_cast<int16_t>(cy + row));
            qd.lineTo(static_cast<int16_t>(cx + 6 - row), static_cast<int16_t>(cy + row));
        }
    }
    qd.state() = saved;
}

} // namespace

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
    auto& tt = TrueTypeFonts::instance();
    switch (kind) {
        case WidgetControlKind::Checkbox:
        case WidgetControlKind::RadioButton:
            outW = 14;
            outH = 14;
            break;
        case WidgetControlKind::PushButton:
        case WidgetControlKind::DefaultButton: {
            int tw = tt.available()
                         ? static_cast<int>(std::ceil(tt.measureText({TTFontFamily::Sans, 13.5f, false, false}, label)))
                         : BitmapFonts::stringWidth(FONT_CHICAGO, label);
            outW = std::clamp(tw + 24, 52, capW);
            outH = 24;
            break;
        }
        case WidgetControlKind::PopupSelect: {
            int tw = tt.available()
                         ? static_cast<int>(std::ceil(tt.measureText({TTFontFamily::Sans, 13.0f, false, false}, label)))
                         : BitmapFonts::stringWidth(FONT_GENEVA, label);
            outW = std::clamp(tw + 28, 72, capW);
            outH = 24;
            break;
        }
        case WidgetControlKind::TextArea:
            outW = std::clamp(cols * 7 + 14, 120, std::min(480, capW));
            outH = std::clamp(rows * 16 + 8, 28, 140);
            break;
        case WidgetControlKind::TextField:
        case WidgetControlKind::PasswordField:
        default:
            outW = std::clamp(cols * 7 + 14, 96, std::min(480, capW));
            outH = 24;
            break;
    }
}

void MacToolboxWidgetAdapter::drawControl(QuickDraw& qd, const WidgetPaintState& state) const {
    if (state.hasAuthorStyle && qd.colorMode()) {
        drawAuthorStyledControl(qd, state);
        return;
    }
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
