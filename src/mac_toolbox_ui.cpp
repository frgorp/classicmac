#include "mac_toolbox_ui.h"
#include "fonts.h"
#include <algorithm>

namespace mac {
namespace toolbox_ui {

// =========================================================================
// Control Manager Implementation (Mac OS 7.5.5 Platinum-era emulation)
// =========================================================================

ControlRef NewControl(const MacRect& bounds,
                      const std::string& title,
                      bool visible,
                      int16_t value,
                      int16_t minVal,
                      int16_t maxVal,
                      int16_t procID,
                      int32_t refCon) {
    auto c = std::make_shared<ControlRecord>();
    c->bounds = bounds;
    c->title = title;
    c->visible = visible;
    c->minValue = minVal;
    c->maxValue = maxVal;
    c->value = std::clamp(value, minVal, maxVal);
    c->procID = procID;
    c->refCon = refCon;
    return c;
}

void DisposeControl(ControlRef& ctrl) {
    ctrl.reset();
}

void SetControlTitle(const ControlRef& ctrl, const std::string& title) {
    if (ctrl) ctrl->title = title;
}

std::string GetControlTitle(const ControlRef& ctrl) {
    return ctrl ? ctrl->title : std::string();
}

void SetControlValue(const ControlRef& ctrl, int16_t val) {
    if (!ctrl) return;
    ctrl->value = std::clamp(val, ctrl->minValue, ctrl->maxValue);
}

int16_t GetControlValue(const ControlRef& ctrl) {
    return ctrl ? ctrl->value : 0;
}

void HiliteControl(const ControlRef& ctrl, uint8_t hiliteState) {
    if (ctrl) ctrl->hiliteState = hiliteState;
}

void MoveControl(const ControlRef& ctrl, int16_t h, int16_t v) {
    if (!ctrl) return;
    int16_t w = ctrl->bounds.width();
    int16_t ht = ctrl->bounds.height();
    ctrl->bounds = {v, h, static_cast<int16_t>(v + ht), static_cast<int16_t>(h + w)};
}

void SizeControl(const ControlRef& ctrl, int16_t w, int16_t h) {
    if (!ctrl) return;
    ctrl->bounds.right = static_cast<int16_t>(ctrl->bounds.left + std::max<int16_t>(0, w));
    ctrl->bounds.bottom = static_cast<int16_t>(ctrl->bounds.top + std::max<int16_t>(0, h));
}

ControlPartCode TestControl(const ControlRef& ctrl, int16_t h, int16_t v) {
    if (!ctrl || !ctrl->visible || ctrl->hiliteState == 255) return kControlNoPart;
    if (!ctrl->bounds.contains(h, v)) return kControlNoPart;
    switch (ctrl->procID) {
        case pushButProc:   return kControlButtonPart;
        case checkBoxProc:  return kControlCheckBoxPart;
        case radioButProc:  return kControlRadioPart;
        case popupMenuProc: return kControlPopupPart;
        default:            return kControlButtonPart;
    }
}

void Draw1Control(QuickDraw& qd, const ControlRef& ctrl) {
    if (!ctrl || !ctrl->visible || ctrl->bounds.empty()) return;

    GrafState saved = qd.state();
    qd.penNormal();
    const MacRect& r = ctrl->bounds;
    bool pressed = (ctrl->hiliteState > 0 && ctrl->hiliteState < 255);
    bool disabled = (ctrl->hiliteState == 255);

    if (ctrl->procID == pushButProc) {
        // Optional Mac OS 7.5 default button outer ring
        if (ctrl->isDefault && r.width() >= 24 && r.height() >= 18) {
            MacRect outer = {static_cast<int16_t>(r.top - 2), static_cast<int16_t>(r.left - 2),
                             static_cast<int16_t>(r.bottom + 2), static_cast<int16_t>(r.right + 2)};
            qd.setForeColor(qd.colorMode() ? RGBColor{64, 72, 118} : RGBColor{0, 0, 0});
            qd.frameRoundRect(outer, 8, 8);
        }

        if (qd.colorMode()) {
            RGBColor fill = pressed ? RGBColor{84, 108, 176}
                          : (ctrl->isDefault ? RGBColor{224, 230, 246} : RGBColor{238, 238, 242});
            // Rounded fill clipped cleanly inside the 6px rounded corners
            qd.fillRectRGB({static_cast<int16_t>(r.top + 1), static_cast<int16_t>(r.left + 2),
                            static_cast<int16_t>(r.bottom - 1), static_cast<int16_t>(r.right - 2)}, fill);
            qd.fillRectRGB({static_cast<int16_t>(r.top + 2), static_cast<int16_t>(r.left + 1),
                            static_cast<int16_t>(r.bottom - 2), static_cast<int16_t>(r.right - 1)}, fill);
            // Classic Mac OS 7.5 Platinum 3D bevel highlight & shadow
            if (!pressed) {
                qd.setForeColor({255, 255, 255});
                qd.moveTo(static_cast<int16_t>(r.left + 3), static_cast<int16_t>(r.top + 1));
                qd.lineTo(static_cast<int16_t>(r.right - 4), static_cast<int16_t>(r.top + 1));
                qd.setForeColor({176, 184, 210});
                qd.moveTo(static_cast<int16_t>(r.left + 3), static_cast<int16_t>(r.bottom - 2));
                qd.lineTo(static_cast<int16_t>(r.right - 4), static_cast<int16_t>(r.bottom - 2));
            }
            qd.setForeColor(disabled ? RGBColor{150, 152, 164} : RGBColor{44, 52, 92});
            qd.frameRoundRect(r, 6, 6);
            qd.setForeColor(pressed ? RGBColor{255, 255, 255}
                                    : (disabled ? RGBColor{140, 142, 154} : RGBColor{0, 0, 0}));
        } else {
            qd.fillRoundRect(r, 6, 6, pressed ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
            qd.frameRoundRect(r, 6, 6);
            qd.state().txMode = pressed ? notSrcBic : srcOr;
        }

        qd.state().txFont = FONT_CHICAGO;
        qd.state().txFace = STYLE_PLAIN;
        if (qd.colorMode()) qd.state().txMode = srcOr;
        qd.drawCenteredString(r, ctrl->title);
    } else if (ctrl->procID == checkBoxProc) {
        MacRect box = {static_cast<int16_t>(r.top + 1), static_cast<int16_t>(r.left + 1),
                       static_cast<int16_t>(r.top + 13), static_cast<int16_t>(r.left + 13)};
        qd.fillRect(box, QuickDraw::PAT_WHITE);
        qd.setForeColor(disabled ? RGBColor{140, 140, 140} : RGBColor{0, 0, 0});
        qd.frameRect(box);
        if (ctrl->value != 0) {
            if (qd.colorMode()) qd.setForeColor({44, 92, 196});
            qd.moveTo(static_cast<int16_t>(box.left + 2), static_cast<int16_t>(box.top + 2));
            qd.lineTo(static_cast<int16_t>(box.right - 3), static_cast<int16_t>(box.bottom - 3));
            qd.moveTo(static_cast<int16_t>(box.right - 3), static_cast<int16_t>(box.top + 2));
            qd.lineTo(static_cast<int16_t>(box.left + 2), static_cast<int16_t>(box.bottom - 3));
        }
        if (!ctrl->title.empty()) {
            qd.setForeColor({0, 0, 0});
            qd.state().txFont = FONT_GENEVA;
            qd.state().txFace = STYLE_PLAIN;
            qd.state().txMode = srcOr;
            qd.drawStringAt(static_cast<int16_t>(box.right + 5), static_cast<int16_t>(box.bottom - 2), ctrl->title);
        }
    } else if (ctrl->procID == radioButProc) {
        MacRect oval = {static_cast<int16_t>(r.top + 1), static_cast<int16_t>(r.left + 1),
                        static_cast<int16_t>(r.top + 13), static_cast<int16_t>(r.left + 13)};
        qd.fillOval(oval, QuickDraw::PAT_WHITE);
        qd.frameOval(oval);
        if (ctrl->value != 0) {
            MacRect dot = {static_cast<int16_t>(r.top + 4), static_cast<int16_t>(r.left + 4),
                           static_cast<int16_t>(r.top + 10), static_cast<int16_t>(r.left + 10)};
            qd.fillOval(dot, QuickDraw::PAT_BLACK);
        }
        if (!ctrl->title.empty()) {
            qd.state().txFont = FONT_GENEVA;
            qd.state().txFace = STYLE_PLAIN;
            qd.state().txMode = srcOr;
            qd.drawStringAt(static_cast<int16_t>(oval.right + 5), static_cast<int16_t>(oval.bottom - 2), ctrl->title);
        }
    } else if (ctrl->procID == popupMenuProc) {
        // Classic Mac OS 7.5 popup menu with 1px drop shadow and downward disclosure triangle
        qd.fillRect({static_cast<int16_t>(r.top + 1), r.right,
                     static_cast<int16_t>(r.bottom + 1), static_cast<int16_t>(r.right + 1)}, QuickDraw::PAT_BLACK);
        qd.fillRect({r.bottom, static_cast<int16_t>(r.left + 1),
                     static_cast<int16_t>(r.bottom + 1), static_cast<int16_t>(r.right + 1)}, QuickDraw::PAT_BLACK);
        if (qd.colorMode()) qd.fillRectRGB(r, {240, 242, 248});
        else qd.fillRect(r, QuickDraw::PAT_WHITE);
        qd.frameRect(r);
        // Clip popup label text cleanly to leave room for the right-side disclosure triangle
        MacRect innerGlobal = {
            static_cast<int16_t>(saved.origin.v + r.top + 1),
            static_cast<int16_t>(saved.origin.h + r.left + 4),
            static_cast<int16_t>(saved.origin.v + r.bottom - 1),
            static_cast<int16_t>(saved.origin.h + std::max<int>(r.left + 8, r.right - 15))
        };
        MacRect textClip = {
            std::max(saved.clipRect.top, innerGlobal.top),
            std::max(saved.clipRect.left, innerGlobal.left),
            std::min(saved.clipRect.bottom, innerGlobal.bottom),
            std::min(saved.clipRect.right, innerGlobal.right)
        };
        qd.setClipRect(textClip);
        qd.state().txFont = FONT_GENEVA;
        qd.state().txFace = STYLE_PLAIN;
        qd.state().txMode = srcOr;
        int textY = r.top + std::max(11, (r.height() + BitmapFonts::fontAscent(FONT_GENEVA)) / 2 - 1);
        qd.drawStringAt(static_cast<int16_t>(r.left + 5), static_cast<int16_t>(textY), ctrl->title);
        qd.setClipRect(saved.clipRect);
        // Separator + down arrow glyph on right side
        if (r.width() >= 24) {
            if (qd.colorMode()) qd.setForeColor({170, 176, 198});
            qd.moveTo(static_cast<int16_t>(r.right - 14), static_cast<int16_t>(r.top + 3));
            qd.lineTo(static_cast<int16_t>(r.right - 14), static_cast<int16_t>(r.bottom - 4));
            qd.setForeColor({0, 0, 0});
        }
        int ax = r.right - 10;
        int ay = r.top + r.height() / 2 - 2;
        for (int row = 0; row < 4; ++row) {
            qd.moveTo(static_cast<int16_t>(ax + row), static_cast<int16_t>(ay + row));
            qd.lineTo(static_cast<int16_t>(ax + 6 - row), static_cast<int16_t>(ay + row));
        }
    }

    qd.state() = saved;
}

// =========================================================================
// TextEdit Implementation (Inside Macintosh: TextEdit.h emulation)
// =========================================================================

TERef TENew(const MacRect& destRect, const MacRect& viewRect, bool multiline, bool passwordMode) {
    auto te = std::make_shared<TERec>();
    te->destRect = destRect;
    te->viewRect = viewRect;
    te->multiline = multiline;
    te->passwordMode = passwordMode;
    return te;
}

void TEDispose(TERef& te) {
    te.reset();
}

void TESetText(const TERef& te, const std::string& text) {
    if (!te) return;
    te->text = text;
    te->selStart = te->selEnd = te->text.size();
}

std::string TEGetText(const TERef& te) {
    return te ? te->text : std::string();
}

void TEActivate(const TERef& te) {
    if (te) te->active = true;
}

void TEDeactivate(const TERef& te) {
    if (te) te->active = false;
}

void TESetSelect(const TERef& te, size_t selStart, size_t selEnd) {
    if (!te) return;
    size_t len = te->text.size();
    te->selStart = std::min(selStart, len);
    te->selEnd = std::min(selEnd, len);
    if (te->selStart > te->selEnd) std::swap(te->selStart, te->selEnd);
}

bool TEKey(const TERef& te, uint8_t ch) {
    if (!te || !te->enabled) return false;
    size_t cur = std::min(te->selStart, te->text.size());

    if (ch == 8) { // Backspace
        if (te->selEnd > te->selStart) {
            te->text.erase(te->selStart, te->selEnd - te->selStart);
            te->selEnd = te->selStart;
        } else if (cur > 0 && !te->text.empty()) {
            te->text.erase(cur - 1, 1);
            te->selStart = te->selEnd = cur - 1;
        }
        return true;
    }
    if (ch == 127) { // Forward Delete
        if (te->selEnd > te->selStart) {
            te->text.erase(te->selStart, te->selEnd - te->selStart);
            te->selEnd = te->selStart;
        } else if (cur < te->text.size()) {
            te->text.erase(cur, 1);
        }
        return true;
    }
    if (ch == 28) { // Left Arrow
        if (cur > 0) te->selStart = te->selEnd = cur - 1;
        return true;
    }
    if (ch == 29) { // Right Arrow
        if (cur < te->text.size()) te->selStart = te->selEnd = cur + 1;
        return true;
    }
    if (ch == 1) { // Home
        te->selStart = te->selEnd = 0;
        return true;
    }
    if (ch == 4) { // End
        te->selStart = te->selEnd = te->text.size();
        return true;
    }
    if (ch == '\r' || ch == '\n') {
        if (!te->multiline) return false;
        if (te->selEnd > te->selStart) {
            te->text.erase(te->selStart, te->selEnd - te->selStart);
        }
        te->text.insert(cur, 1, '\n');
        te->selStart = te->selEnd = cur + 1;
        return true;
    }
    if (ch >= 32 && ch < 127) {
        if (te->selEnd > te->selStart) {
            te->text.erase(te->selStart, te->selEnd - te->selStart);
        }
        te->text.insert(cur, 1, static_cast<char>(ch));
        te->selStart = te->selEnd = cur + 1;
        return true;
    }
    return false;
}

size_t TEClick(const TERef& te, int16_t localH, int16_t localV) {
    (void)localV;
    if (!te) return 0;
    if (te->multiline || te->text.empty()) {
        te->selStart = te->selEnd = te->text.size();
        return te->selStart;
    }
    int clickRelX = localH - (te->viewRect.left + 5);
    size_t best = te->text.size();
    int accW = 0;
    for (size_t i = 0; i < te->text.size(); ++i) {
        uint8_t c = te->passwordMode ? static_cast<uint8_t>('*') : static_cast<uint8_t>(te->text[i]);
        int cw = BitmapFonts::charWidth(te->txFont, c);
        if (clickRelX < accW + cw / 2) {
            best = i;
            break;
        }
        accW += cw;
    }
    te->selStart = te->selEnd = best;
    return best;
}

void TEUpdate(QuickDraw& qd, const TERef& te, const std::string& placeholder) {
    if (!te || te->viewRect.empty()) return;

    GrafState saved = qd.state();
    qd.penNormal();
    const MacRect& r = te->viewRect;

    qd.fillRect(r, QuickDraw::PAT_WHITE);
    if (te->active) {
        qd.setForeColor(qd.colorMode() ? RGBColor{44, 92, 204} : RGBColor{0, 0, 0});
        qd.frameRect(r);
        qd.frameRect({static_cast<int16_t>(r.top + 1), static_cast<int16_t>(r.left + 1),
                      static_cast<int16_t>(r.bottom - 1), static_cast<int16_t>(r.right - 1)});
        qd.setForeColor({0, 0, 0});
    } else {
        qd.setForeColor(qd.colorMode() ? RGBColor{84, 90, 118} : RGBColor{0, 0, 0});
        qd.frameRect(r);
        qd.setForeColor({0, 0, 0});
    }

    MacRect innerGlobal = {
        static_cast<int16_t>(saved.origin.v + r.top + 2),
        static_cast<int16_t>(saved.origin.h + r.left + 4),
        static_cast<int16_t>(saved.origin.v + r.bottom - 2),
        static_cast<int16_t>(saved.origin.h + r.right - 4)
    };
    MacRect textClip = {
        std::max(saved.clipRect.top, innerGlobal.top),
        std::max(saved.clipRect.left, innerGlobal.left),
        std::min(saved.clipRect.bottom, innerGlobal.bottom),
        std::min(saved.clipRect.right, innerGlobal.right)
    };
    qd.setClipRect(textClip);
    qd.state().txFont = te->txFont;
    qd.state().txFace = te->txFace;
    qd.state().txMode = srcOr;

    std::string shown;
    bool isPlaceholder = false;
    if (!te->text.empty()) {
        shown = te->passwordMode ? std::string(te->text.size(), '*') : te->text;
    } else if (!te->active && !placeholder.empty()) {
        shown = placeholder;
        isPlaceholder = true;
    }

    size_t cur = std::min(te->selStart, shown.size());
    if (te->active) {
        shown.insert(cur, 1, '|');
    }

    if (isPlaceholder && qd.colorMode()) qd.setForeColor({132, 136, 152});

    if (te->multiline) {
        int maxW = std::max(16, r.width() - 10);
        int lh = BitmapFonts::lineHeight(te->txFont) + 1;
        int tx = r.left + 5;
        int ty = r.top + BitmapFonts::fontAscent(te->txFont) + 3;
        for (char ch : shown) {
            if (ch == '\n') {
                tx = r.left + 5;
                ty += lh;
                continue;
            }
            int cw = BitmapFonts::charWidth(te->txFont, static_cast<uint8_t>(ch));
            if (tx + cw > r.left + 5 + maxW) {
                tx = r.left + 5;
                ty += lh;
            }
            if (ty > r.bottom + lh) break;
            qd.moveTo(static_cast<int16_t>(tx), static_cast<int16_t>(ty));
            qd.drawChar(static_cast<uint8_t>(ch));
            tx += cw;
        }
    } else {
        int maxW = std::max(16, r.width() - 10);
        while (shown.size() > 1 && BitmapFonts::stringWidth(te->txFont, shown) > maxW) {
            shown.erase(shown.begin());
        }
        int textY = r.top + std::max(11, (r.height() + BitmapFonts::fontAscent(te->txFont)) / 2 - 1);
        qd.drawStringAt(static_cast<int16_t>(r.left + 5), static_cast<int16_t>(textY), shown);
    }

    qd.state() = saved;
}

} // namespace toolbox_ui
} // namespace mac
