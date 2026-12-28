#include "ui_widget_adapter.h"
#include "mac_toolbox_ui.h"
#include "fonts.h"
#include <algorithm>
#include <cmath>
#include <vector>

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

    // Clip text inside padding (tighter inner clip for centered buttons so edge glyphs never clip)
    int clipPadL = isButton ? 2 : 4;
    int clipPadR = (state.kind == WidgetControlKind::PopupSelect) ? 16 : (isButton ? 2 : 4);
    MacRect innerG{
        static_cast<int16_t>(saved.origin.v + r.top + 1),
        static_cast<int16_t>(saved.origin.h + r.left + clipPadL),
        static_cast<int16_t>(saved.origin.v + r.bottom - 1),
        static_cast<int16_t>(saved.origin.h + r.right - clipPadR)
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
    if (isPh) textC = {112, 117, 122};

    size_t len = shown.size();
    size_t sel0 = (!isPh && state.hasSelectionRange) ? std::min(state.selStart, len) : std::min(state.cursorPos, len);
    size_t sel1 = (!isPh && state.hasSelectionRange) ? std::min(state.selEnd, len) : sel0;
    if (sel0 > sel1) std::swap(sel0, sel1);
    bool hasSel = (!isPh && !isButton && state.kind != WidgetControlKind::PopupSelect && sel1 > sel0);
    size_t caretIdx = std::min(state.cursorPos, len);
    const RGBColor hiliteBlue = state.focused ? RGBColor{176, 210, 255} : RGBColor{212, 222, 238};

    if (!isButton && state.kind == WidgetControlKind::TextArea) {
        TTFontSpec fs;
        fs.family = TTFontFamily::Sans;
        fs.sizePx = std::clamp(state.fontSizePx, 10.0f, 24.0f);
        auto fm = useTT ? tt.metrics(fs) : TTFontMetrics{};
        float lh = useTT ? std::max(14.0f, fm.height) : static_cast<float>(BitmapFonts::lineHeight(FONT_GENEVA) + 1);
        float asc = useTT ? fm.ascent : static_cast<float>(BitmapFonts::fontAscent(FONT_GENEVA));
        float startX = static_cast<float>(r.left + 6);
        float maxW = std::max(16.0f, static_cast<float>(r.width() - 12));

        // Break into visual wrapped lines preserving character indices
        struct LineInfo { size_t start = 0; size_t end = 0; float y = 0.0f; };
        std::vector<LineInfo> lines;
        float curY = static_cast<float>(r.top + 4);
        size_t pos = 0;
        while (pos <= shown.size()) {
            size_t nl = shown.find('\n', pos);
            size_t segEnd = (nl == std::string::npos) ? shown.size() : nl;
            size_t cur = pos;
            if (cur == segEnd) {
                lines.push_back({cur, segEnd, curY});
                curY += lh;
            } else {
                while (cur < segEnd) {
                    float acc = 0.0f;
                    size_t next = cur;
                    while (next < segEnd) {
                        float cw = useTT
                            ? tt.measureText(fs, shown.data() + next, 1)
                            : static_cast<float>(BitmapFonts::charWidth(FONT_GENEVA, static_cast<uint8_t>(shown[next])));
                        if (next > cur && acc + cw > maxW) break;
                        acc += cw;
                        ++next;
                    }
                    lines.push_back({cur, next, curY});
                    curY += lh;
                    cur = next;
                }
            }
            if (nl == std::string::npos) break;
            pos = nl + 1;
        }
        if (lines.empty()) lines.push_back({0, 0, static_cast<float>(r.top + 4)});

        auto measureSub = [&](size_t a, size_t b) -> float {
            if (b <= a) return 0.0f;
            return useTT
                ? tt.measureText(fs, shown.data() + a, b - a)
                : static_cast<float>(BitmapFonts::stringWidth(FONT_GENEVA, shown.substr(a, b - a)));
        };

        for (const auto& ln : lines) {
            if (ln.y > static_cast<float>(r.bottom)) break;
            if (hasSel && sel0 < ln.end && sel1 > ln.start) {
                size_t hs = std::max(sel0, ln.start);
                size_t he = std::min(sel1, ln.end);
                float x0 = startX + measureSub(ln.start, hs);
                float x1 = startX + measureSub(ln.start, he);
                if (x1 > x0) {
                    MacRect hr{static_cast<int16_t>(std::floor(ln.y)), static_cast<int16_t>(std::floor(x0)),
                               static_cast<int16_t>(std::ceil(ln.y + lh)), static_cast<int16_t>(std::ceil(x1))};
                    qd.fillRectRGB(hr, hiliteBlue);
                }
            }
            if (ln.end > ln.start) {
                if (useTT) {
                    tt.drawText(qd, fs, shown.data() + ln.start, ln.end - ln.start, startX, ln.y + asc, textC, 255);
                } else {
                    qd.state().txFont = FONT_GENEVA;
                    qd.state().txFace = STYLE_PLAIN;
                    qd.state().txMode = srcOr;
                    qd.setForeColor(textC);
                    qd.drawStringAt(static_cast<int16_t>(std::lround(startX)),
                                    static_cast<int16_t>(std::lround(ln.y + asc)),
                                    shown.substr(ln.start, ln.end - ln.start));
                }
            }
            if (state.focused && !hasSel && caretIdx >= ln.start && caretIdx <= ln.end) {
                float cx = startX + measureSub(ln.start, caretIdx);
                qd.setForeColor((state.hasCaretColor && qd.colorMode()) ? state.caretColor : textC);
                qd.moveTo(static_cast<int16_t>(std::lround(cx)), static_cast<int16_t>(std::floor(ln.y)));
                qd.lineTo(static_cast<int16_t>(std::lround(cx)), static_cast<int16_t>(std::ceil(ln.y + lh) - 1));
            }
        }
    } else if (useTT) {
        TTFontSpec fs;
        fs.family = TTFontFamily::Sans;
        fs.sizePx = std::clamp(state.fontSizePx, 10.0f, 24.0f);
        auto fm = tt.metrics(fs);
        float tw = shown.empty() ? 0.0f : tt.measureText(fs, shown);
        float maxW = std::max(16.0f, static_cast<float>(r.width() - 12));
        float scrollX = 0.0f;
        if (!isButton && state.kind != WidgetControlKind::PopupSelect && !isPh && tw > maxW) {
            float caretX = tt.measureText(fs, shown.data(), caretIdx);
            if (caretX > maxW - 4.0f) scrollX = std::min(tw - maxW + 4.0f, caretX - (maxW - 4.0f));
        }
        float tx = isButton
                       ? (static_cast<float>(r.left) + (static_cast<float>(r.width()) - tw) * 0.5f)
                       : (static_cast<float>(r.left + 6) - scrollX);
        float baseline = static_cast<float>(r.top) +
                         (static_cast<float>(r.height()) + fm.capHeight) * 0.5f;
        int hy0 = std::max<int>(r.top + 2, static_cast<int>(std::floor(baseline - fm.ascent)));
        int hy1 = std::min<int>(r.bottom - 2, static_cast<int>(std::ceil(baseline + std::max(2.0f, fm.descent))));
        if (hy1 <= hy0) { hy0 = r.top + 2; hy1 = r.bottom - 2; }

        if (hasSel) {
            float x0 = tx + tt.measureText(fs, shown.data(), sel0);
            float x1 = tx + tt.measureText(fs, shown.data(), sel1);
            if (x1 > x0) {
                MacRect hr{static_cast<int16_t>(hy0), static_cast<int16_t>(std::floor(x0)),
                           static_cast<int16_t>(hy1), static_cast<int16_t>(std::ceil(x1))};
                qd.fillRectRGB(hr, hiliteBlue);
            }
        }
        if (!shown.empty()) {
            tt.drawText(qd, fs, shown.data(), shown.size(), tx, baseline, textC, 255);
        }
        if (state.focused && !isButton && state.kind != WidgetControlKind::PopupSelect && !hasSel) {
            float cx = tx + tt.measureText(fs, shown.data(), caretIdx);
            qd.setForeColor((state.hasCaretColor && qd.colorMode()) ? state.caretColor : textC);
            qd.moveTo(static_cast<int16_t>(std::lround(cx)), static_cast<int16_t>(hy0));
            qd.lineTo(static_cast<int16_t>(std::lround(cx)), static_cast<int16_t>(std::max(hy0, hy1 - 1)));
        }
    } else {
        qd.state().txFont = FONT_GENEVA;
        qd.state().txFace = STYLE_PLAIN;
        qd.state().txMode = srcOr;
        qd.setForeColor(textC);
        if (isButton) {
            if (!shown.empty()) qd.drawCenteredString(r, shown);
        } else {
            int maxW = std::max(16, r.width() - 12);
            int totalW = BitmapFonts::stringWidth(FONT_GENEVA, shown);
            int scrollX = 0;
            if (!isPh && totalW > maxW) {
                int caretX = BitmapFonts::stringWidth(FONT_GENEVA, shown.substr(0, caretIdx));
                if (caretX > maxW - 4) scrollX = std::min(totalW - maxW + 4, caretX - (maxW - 4));
            }
            int tx = r.left + 6 - scrollX;
            int ty = r.top + (r.height() + BitmapFonts::fontAscent(FONT_GENEVA)) / 2 - 1;
            int hy0 = std::max<int>(r.top + 2, ty - BitmapFonts::fontAscent(FONT_GENEVA) - 1);
            int hy1 = std::min<int>(r.bottom - 2, hy0 + BitmapFonts::lineHeight(FONT_GENEVA) + 2);
            if (hasSel) {
                int x0 = tx + BitmapFonts::stringWidth(FONT_GENEVA, shown.substr(0, sel0));
                int x1 = tx + BitmapFonts::stringWidth(FONT_GENEVA, shown.substr(0, sel1));
                if (x1 > x0) {
                    qd.fillRectRGB({static_cast<int16_t>(hy0), static_cast<int16_t>(x0),
                                    static_cast<int16_t>(hy1), static_cast<int16_t>(x1)}, hiliteBlue);
                }
            }
            if (!shown.empty()) {
                qd.setForeColor(textC);
                qd.drawStringAt(static_cast<int16_t>(tx), static_cast<int16_t>(ty), shown);
            }
            if (state.focused && state.kind != WidgetControlKind::PopupSelect && !hasSel) {
                int cx = tx + BitmapFonts::stringWidth(FONT_GENEVA, shown.substr(0, caretIdx));
                qd.setForeColor((state.hasCaretColor && qd.colorMode()) ? state.caretColor : textC);
                qd.moveTo(static_cast<int16_t>(cx), static_cast<int16_t>(hy0));
                qd.lineTo(static_cast<int16_t>(cx), static_cast<int16_t>(std::max(hy0, hy1 - 1)));
            }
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
                         ? static_cast<int>(std::ceil(tt.measureText({TTFontFamily::Sans, 14.0f, false, false}, label)))
                         : BitmapFonts::stringWidth(FONT_CHICAGO, label);
            outW = std::clamp(tw + 28, 56, capW);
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
            if (state.hasSelectionRange) {
                size_t len = state.text.size();
                size_t s0 = std::min(state.selStart, len);
                size_t s1 = std::min(state.selEnd, len);
                if (s0 > s1) std::swap(s0, s1);
                te->selStart = s0;
                te->selEnd = s1;
                te->selAnchor = (state.cursorPos == s0) ? s1 : s0;
            } else {
                TESetSelect(te, state.cursorPos, state.cursorPos);
            }
            if (state.focused) TEActivate(te);
            else TEDeactivate(te);
            te->enabled = state.enabled;
            TEUpdate(qd, te, state.placeholder);
            break;
        }
    }
}

size_t MacToolboxWidgetAdapter::hitTestTextCursor(const WidgetPaintState& state, int localClickX) const {
    return hitTestTextCursor2D(state, localClickX, state.bounds.top + state.bounds.height() / 2);
}

size_t MacToolboxWidgetAdapter::hitTestTextCursor2D(const WidgetPaintState& state, int localClickX, int localClickY) const {
    auto& tt = TrueTypeFonts::instance();
    if (state.hasAuthorStyle && tt.available()) {
        std::string shown = (state.kind == WidgetControlKind::PasswordField)
                                ? std::string(state.text.size(), '*') : state.text;
        if (shown.empty()) return 0;
        TTFontSpec fs;
        fs.family = TTFontFamily::Sans;
        fs.sizePx = std::clamp(state.fontSizePx, 10.0f, 24.0f);
        const MacRect& r = state.bounds;

        if (state.kind == WidgetControlKind::TextArea) {
            auto fm = tt.metrics(fs);
            float lh = std::max(14.0f, fm.height);
            float startX = static_cast<float>(r.left + 6);
            float maxW = std::max(16.0f, static_cast<float>(r.width() - 12));
            struct LineInfo { size_t start = 0; size_t end = 0; float y = 0.0f; };
            std::vector<LineInfo> lines;
            float curY = static_cast<float>(r.top + 4);
            size_t pos = 0;
            while (pos <= shown.size()) {
                size_t nl = shown.find('\n', pos);
                size_t segEnd = (nl == std::string::npos) ? shown.size() : nl;
                size_t cur = pos;
                if (cur == segEnd) {
                    lines.push_back({cur, segEnd, curY});
                    curY += lh;
                } else {
                    while (cur < segEnd) {
                        float acc = 0.0f;
                        size_t next = cur;
                        while (next < segEnd) {
                            float cw = tt.measureText(fs, shown.data() + next, 1);
                            if (next > cur && acc + cw > maxW) break;
                            acc += cw;
                            ++next;
                        }
                        lines.push_back({cur, next, curY});
                        curY += lh;
                        cur = next;
                    }
                }
                if (nl == std::string::npos) break;
                pos = nl + 1;
            }
            if (lines.empty()) return 0;
            int targetLine = 0;
            float clickY = static_cast<float>(localClickY);
            if (clickY < lines.front().y) targetLine = 0;
            else if (clickY >= lines.back().y + lh) targetLine = static_cast<int>(lines.size()) - 1;
            else {
                for (int li = 0; li < static_cast<int>(lines.size()); ++li) {
                    if (clickY >= lines[static_cast<size_t>(li)].y && clickY < lines[static_cast<size_t>(li)].y + lh) {
                        targetLine = li;
                        break;
                    }
                }
            }
            const auto& ln = lines[static_cast<size_t>(targetLine)];
            float relX = static_cast<float>(localClickX) - startX;
            if (relX <= 0.0f) return ln.start;
            float prevW = 0.0f;
            for (size_t i = ln.start; i < ln.end; ++i) {
                float nextW = tt.measureText(fs, shown.data() + ln.start, (i + 1) - ln.start);
                if (relX < (prevW + nextW) * 0.5f) return i;
                prevW = nextW;
            }
            return ln.end;
        }

        float tw = tt.measureText(fs, shown);
        float maxW = std::max(16.0f, static_cast<float>(r.width() - 12));
        float scrollX = 0.0f;
        if (tw > maxW) {
            size_t caretIdx = std::min(state.cursorPos, shown.size());
            float caretX = tt.measureText(fs, shown.data(), caretIdx);
            if (caretX > maxW - 4.0f) scrollX = std::min(tw - maxW + 4.0f, caretX - (maxW - 4.0f));
        }
        float relX = static_cast<float>(localClickX) - (static_cast<float>(r.left + 6) - scrollX);
        if (relX <= 0.0f) return 0;
        float prevW = 0.0f;
        for (size_t i = 0; i < shown.size(); ++i) {
            float nextW = tt.measureText(fs, shown.data(), i + 1);
            if (relX < (prevW + nextW) * 0.5f) return i;
            prevW = nextW;
        }
        return shown.size();
    }

    using namespace toolbox_ui;
    bool multi = (state.kind == WidgetControlKind::TextArea);
    bool pwd = (state.kind == WidgetControlKind::PasswordField);
    auto te = TENew(state.bounds, state.bounds, multi, pwd);
    TESetText(te, state.text);
    TESetSelect(te, state.cursorPos, state.cursorPos);
    return TEHitTest(te, static_cast<int16_t>(localClickX), static_cast<int16_t>(localClickY));
}

bool IWidgetFramework::handleTextKeyEx(std::string& value,
                                       size_t& selAnchor,
                                       size_t& selStart,
                                       size_t& selEnd,
                                       uint8_t ascii,
                                       bool shift,
                                       bool multiline) const {
    using namespace toolbox_ui;
    auto te = TENew({0, 0, 22, 200}, {0, 0, 22, 200}, multiline, false);
    TESetText(te, value);
    size_t len = value.size();
    te->selStart = std::min(selStart, len);
    te->selEnd = std::min(selEnd, len);
    if (te->selStart > te->selEnd) std::swap(te->selStart, te->selEnd);
    te->selAnchor = std::min(selAnchor, len);
    bool consumed = TEKey(te, ascii, shift);
    if (consumed) {
        value = TEGetText(te);
        selAnchor = te->selAnchor;
        selStart = te->selStart;
        selEnd = te->selEnd;
    }
    return consumed;
}

bool MacToolboxWidgetAdapter::handleTextKey(std::string& value, size_t& cursor, uint8_t ascii, bool multiline) const {
    size_t anc = cursor, s0 = cursor, s1 = cursor;
    bool consumed = handleTextKeyEx(value, anc, s0, s1, ascii, false, multiline);
    if (consumed) cursor = (anc == s0) ? s1 : s0;
    return consumed;
}

bool MacToolboxWidgetAdapter::handleTextKeyEx(std::string& value, size_t& selAnchor, size_t& selStart, size_t& selEnd,
                                              uint8_t ascii, bool shift, bool multiline) const {
    return IWidgetFramework::handleTextKeyEx(value, selAnchor, selStart, selEnd, ascii, shift, multiline);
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
        bool isPh = state.text.empty() && !state.focused && !state.placeholder.empty();
        size_t len = shown.size();
        size_t sel0 = (!isPh && state.hasSelectionRange) ? std::min(state.selStart, len) : std::min(state.cursorPos, len);
        size_t sel1 = (!isPh && state.hasSelectionRange) ? std::min(state.selEnd, len) : sel0;
        if (sel0 > sel1) std::swap(sel0, sel1);
        bool hasSel = (!isPh && sel1 > sel0);
        size_t caretIdx = std::min(state.cursorPos, len);

        MacRect innerGlobal = {
            static_cast<int16_t>(saved.origin.v + r.top + 1),
            static_cast<int16_t>(saved.origin.h + r.left + 4),
            static_cast<int16_t>(saved.origin.v + r.bottom - 1),
            static_cast<int16_t>(saved.origin.h + r.right - 4)
        };
        qd.setClipRect({
            std::max(saved.clipRect.top, innerGlobal.top),
            std::max(saved.clipRect.left, innerGlobal.left),
            std::min(saved.clipRect.bottom, innerGlobal.bottom),
            std::min(saved.clipRect.right, innerGlobal.right)
        });
        qd.state().txFont = FONT_GENEVA;
        qd.state().txFace = STYLE_PLAIN;
        qd.state().txMode = srcOr;

        int maxW = std::max(16, r.width() - 10);
        int totalW = BitmapFonts::stringWidth(FONT_GENEVA, shown);
        int scrollX = 0;
        if (!isPh && totalW > maxW) {
            int caretX = BitmapFonts::stringWidth(FONT_GENEVA, shown.substr(0, caretIdx));
            if (caretX > maxW - 4) scrollX = std::min(totalW - maxW + 4, caretX - (maxW - 4));
        }
        int baseX = r.left + 5 - scrollX;
        int textY = r.top + std::max(10, (r.height() + BitmapFonts::fontAscent(FONT_GENEVA)) / 2 - 1);
        int hy0 = std::max<int>(r.top + 2, textY - BitmapFonts::fontAscent(FONT_GENEVA) - 1);
        int hy1 = std::min<int>(r.bottom - 2, hy0 + BitmapFonts::lineHeight(FONT_GENEVA) + 2);
        MacRect selRect{0, 0, 0, 0};
        if (hasSel) {
            int hx0 = baseX + BitmapFonts::stringWidth(FONT_GENEVA, shown.substr(0, sel0));
            int hx1 = baseX + BitmapFonts::stringWidth(FONT_GENEVA, shown.substr(0, sel1));
            if (hx1 > hx0) {
                selRect = {static_cast<int16_t>(hy0), static_cast<int16_t>(hx0),
                           static_cast<int16_t>(hy1), static_cast<int16_t>(hx1)};
                if (qd.colorMode()) qd.fillRectRGB(selRect, state.focused ? RGBColor{176, 210, 255} : RGBColor{212, 222, 238});
            }
        }
        if (isPh && qd.colorMode()) qd.setForeColor({132, 136, 152});
        else qd.setForeColor({0, 0, 0});
        qd.drawStringAt(static_cast<int16_t>(baseX), static_cast<int16_t>(textY), shown);
        if (hasSel && !qd.colorMode() && !selRect.empty()) {
            qd.invertRect(selRect);
        }
        if (state.focused && !hasSel) {
            int cx = baseX + BitmapFonts::stringWidth(FONT_GENEVA, shown.substr(0, caretIdx));
            qd.setForeColor((state.hasCaretColor && qd.colorMode()) ? state.caretColor : RGBColor{0, 0, 0});
            qd.moveTo(static_cast<int16_t>(cx), static_cast<int16_t>(hy0));
            qd.lineTo(static_cast<int16_t>(cx), static_cast<int16_t>(std::max(hy0, hy1 - 1)));
        }
    }

    qd.state() = saved;
}

size_t QuickDrawFlatWidgetAdapter::hitTestTextCursor(const WidgetPaintState& state, int localClickX) const {
    MacToolboxWidgetAdapter helper;
    return helper.hitTestTextCursor(state, localClickX);
}

size_t QuickDrawFlatWidgetAdapter::hitTestTextCursor2D(const WidgetPaintState& state, int localClickX, int localClickY) const {
    MacToolboxWidgetAdapter helper;
    return helper.hitTestTextCursor2D(state, localClickX, localClickY);
}

bool QuickDrawFlatWidgetAdapter::handleTextKey(std::string& value, size_t& cursor, uint8_t ascii, bool multiline) const {
    MacToolboxWidgetAdapter helper;
    return helper.handleTextKey(value, cursor, ascii, multiline);
}

bool QuickDrawFlatWidgetAdapter::handleTextKeyEx(std::string& value, size_t& selAnchor, size_t& selStart, size_t& selEnd,
                                                 uint8_t ascii, bool shift, bool multiline) const {
    return IWidgetFramework::handleTextKeyEx(value, selAnchor, selStart, selEnd, ascii, shift, multiline);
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
