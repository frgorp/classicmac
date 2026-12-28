#include "mac_toolbox_ui.h"
#include "fonts.h"
#include <algorithm>
#include <cctype>
#include <vector>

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

namespace {

static bool teIsWordByte(unsigned char c) {
    return std::isalnum(c) != 0 || c == '_';
}

struct TEMultiCharPos {
    size_t idx = 0;
    int line = 0;
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    bool isNewline = false;
};

struct TEMultiLineSpan {
    int y = 0;
    int h = 0;
    int endX = 0;
    size_t startIdx = 0;
    size_t endIdx = 0; // exclusive of newline; caret can sit at endIdx
};

static void layoutMultilineTE(const TERec& te,
                              std::vector<TEMultiCharPos>& chars,
                              std::vector<TEMultiLineSpan>& lines) {
    chars.clear();
    lines.clear();
    const MacRect& r = te.viewRect;
    int startX = r.left + 5;
    int maxW = std::max(16, r.width() - 10);
    int lh = BitmapFonts::lineHeight(te.txFont) + 1;
    int yTop = r.top + 3;
    int tx = startX;
    int lineIdx = 0;

    TEMultiLineSpan curLine;
    curLine.y = yTop;
    curLine.h = lh;
    curLine.endX = startX;
    curLine.startIdx = 0;
    curLine.endIdx = 0;

    for (size_t i = 0; i < te.text.size(); ++i) {
        char raw = te.text[i];
        if (raw == '\n') {
            TEMultiCharPos cp;
            cp.idx = i;
            cp.line = lineIdx;
            cp.x = tx;
            cp.y = yTop;
            cp.w = 4;
            cp.h = lh;
            cp.isNewline = true;
            chars.push_back(cp);

            curLine.endX = tx;
            curLine.endIdx = i;
            lines.push_back(curLine);

            ++lineIdx;
            tx = startX;
            yTop += lh;
            curLine.y = yTop;
            curLine.h = lh;
            curLine.endX = startX;
            curLine.startIdx = i + 1;
            curLine.endIdx = i + 1;
            continue;
        }
        uint8_t c = te.passwordMode ? static_cast<uint8_t>('*') : static_cast<uint8_t>(raw);
        int cw = BitmapFonts::charWidth(te.txFont, c);
        if (tx > startX && tx + cw > startX + maxW) {
            curLine.endX = tx;
            curLine.endIdx = i;
            lines.push_back(curLine);

            ++lineIdx;
            tx = startX;
            yTop += lh;
            curLine.y = yTop;
            curLine.h = lh;
            curLine.endX = startX;
            curLine.startIdx = i;
            curLine.endIdx = i;
        }
        TEMultiCharPos cp;
        cp.idx = i;
        cp.line = lineIdx;
        cp.x = tx;
        cp.y = yTop;
        cp.w = cw;
        cp.h = lh;
        cp.isNewline = false;
        chars.push_back(cp);
        tx += cw;
        curLine.endX = tx;
        curLine.endIdx = i + 1;
    }
    lines.push_back(curLine);
}

static size_t teActiveCaret(const TERec& te) {
    size_t len = te.text.size();
    size_t s0 = std::min(te.selStart, len);
    size_t s1 = std::min(te.selEnd, len);
    size_t anc = std::min(te.selAnchor, len);
    if (s0 == s1) return s0;
    return (anc == s0) ? s1 : s0;
}

static std::vector<int> computeSingleLineXOffsets(const TERec& te) {
    std::vector<int> xOff(te.text.size() + 1, 0);
    int acc = 0;
    for (size_t i = 0; i < te.text.size(); ++i) {
        uint8_t c = te.passwordMode ? static_cast<uint8_t>('*') : static_cast<uint8_t>(te.text[i]);
        acc += BitmapFonts::charWidth(te.txFont, c);
        xOff[i + 1] = acc;
    }
    return xOff;
}

static void updateSingleLineScroll(TERec& te, const std::vector<int>& xOff) {
    int maxW = std::max(16, te.viewRect.width() - 10);
    int totalW = xOff.empty() ? 0 : xOff.back();
    if (totalW <= maxW) {
        te.scrollX = 0;
        return;
    }
    size_t caret = teActiveCaret(te);
    int cx = (caret < xOff.size()) ? xOff[caret] : totalW;
    if (cx - te.scrollX > maxW - 2) {
        te.scrollX = cx - (maxW - 2);
    } else if (cx - te.scrollX < 0) {
        te.scrollX = cx;
    }
    int maxScroll = std::max(0, totalW - maxW + 4);
    te.scrollX = std::clamp(te.scrollX, 0, maxScroll);
}

} // namespace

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
    te->selStart = te->selEnd = te->selAnchor = te->text.size();
    te->scrollX = 0;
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
    size_t a = std::min(selStart, len);
    size_t b = std::min(selEnd, len);
    te->selAnchor = a;
    te->selStart = std::min(a, b);
    te->selEnd = std::max(a, b);
}

bool TEKey(const TERef& te, uint8_t ch, bool shift) {
    if (!te || !te->enabled) return false;
    size_t len = te->text.size();
    te->selStart = std::min(te->selStart, len);
    te->selEnd = std::min(te->selEnd, len);
    if (te->selStart > te->selEnd) std::swap(te->selStart, te->selEnd);
    te->selAnchor = std::min(te->selAnchor, len);
    size_t caret = teActiveCaret(*te);

    auto applyNav = [&](size_t nextPos) {
        nextPos = std::min(nextPos, te->text.size());
        if (shift) {
            if (te->selStart == te->selEnd) te->selAnchor = caret;
            te->selStart = std::min(te->selAnchor, nextPos);
            te->selEnd = std::max(te->selAnchor, nextPos);
        } else {
            te->selAnchor = te->selStart = te->selEnd = nextPos;
        }
    };

    if (ch == 8) { // Backspace
        if (te->selEnd > te->selStart) {
            te->text.erase(te->selStart, te->selEnd - te->selStart);
            te->selAnchor = te->selEnd = te->selStart;
        } else if (caret > 0 && !te->text.empty()) {
            te->text.erase(caret - 1, 1);
            te->selAnchor = te->selStart = te->selEnd = caret - 1;
        }
        return true;
    }
    if (ch == 127) { // Forward Delete
        if (te->selEnd > te->selStart) {
            te->text.erase(te->selStart, te->selEnd - te->selStart);
            te->selAnchor = te->selEnd = te->selStart;
        } else if (caret < te->text.size()) {
            te->text.erase(caret, 1);
            te->selAnchor = te->selStart = te->selEnd = caret;
        }
        return true;
    }
    if (ch == 28) { // Left Arrow
        if (!shift && te->selEnd > te->selStart) {
            te->selAnchor = te->selEnd = te->selStart;
        } else {
            applyNav(caret > 0 ? caret - 1 : 0);
        }
        return true;
    }
    if (ch == 29) { // Right Arrow
        if (!shift && te->selEnd > te->selStart) {
            te->selAnchor = te->selStart = te->selEnd;
        } else {
            applyNav(caret < te->text.size() ? caret + 1 : te->text.size());
        }
        return true;
    }
    if ((ch == 30 || ch == 31) && te->multiline) { // Up / Down Arrow in multiline
        size_t lineStart = caret;
        while (lineStart > 0 && te->text[lineStart - 1] != '\n') --lineStart;
        size_t col = caret - lineStart;
        if (ch == 30) {
            if (lineStart == 0) {
                applyNav(0);
            } else {
                size_t prevEnd = lineStart - 1;
                size_t prevStart = prevEnd;
                while (prevStart > 0 && te->text[prevStart - 1] != '\n') --prevStart;
                applyNav(std::min(prevEnd, prevStart + col));
            }
        } else {
            size_t lineEnd = caret;
            while (lineEnd < te->text.size() && te->text[lineEnd] != '\n') ++lineEnd;
            if (lineEnd >= te->text.size()) {
                applyNav(te->text.size());
            } else {
                size_t nextStart = lineEnd + 1;
                size_t nextEnd = nextStart;
                while (nextEnd < te->text.size() && te->text[nextEnd] != '\n') ++nextEnd;
                applyNav(std::min(nextEnd, nextStart + col));
            }
        }
        return true;
    }
    if (ch == 1) { // Home
        size_t target = 0;
        if (te->multiline) {
            target = caret;
            while (target > 0 && te->text[target - 1] != '\n') --target;
        }
        applyNav(target);
        return true;
    }
    if (ch == 4) { // End
        size_t target = te->text.size();
        if (te->multiline) {
            target = caret;
            while (target < te->text.size() && te->text[target] != '\n') ++target;
        }
        applyNav(target);
        return true;
    }
    if (ch == '\r' || ch == '\n') {
        if (!te->multiline) return false;
        size_t pos = te->selStart;
        if (te->selEnd > te->selStart) {
            te->text.erase(te->selStart, te->selEnd - te->selStart);
        }
        te->text.insert(pos, 1, '\n');
        te->selAnchor = te->selStart = te->selEnd = pos + 1;
        return true;
    }
    if (ch >= 32 && ch < 127) {
        size_t pos = te->selStart;
        if (te->selEnd > te->selStart) {
            te->text.erase(te->selStart, te->selEnd - te->selStart);
        }
        te->text.insert(pos, 1, static_cast<char>(ch));
        te->selAnchor = te->selStart = te->selEnd = pos + 1;
        return true;
    }
    return false;
}

size_t TEHitTest(const TERef& te, int16_t localH, int16_t localV) {
    if (!te || te->text.empty()) return 0;
    if (te->multiline) {
        std::vector<TEMultiCharPos> chars;
        std::vector<TEMultiLineSpan> lines;
        layoutMultilineTE(*te, chars, lines);
        if (lines.empty()) return 0;

        int targetLine = 0;
        if (localV < lines.front().y) {
            targetLine = 0;
        } else if (localV >= lines.back().y + lines.back().h) {
            targetLine = static_cast<int>(lines.size()) - 1;
        } else {
            for (int li = 0; li < static_cast<int>(lines.size()); ++li) {
                if (localV >= lines[static_cast<size_t>(li)].y &&
                    localV < lines[static_cast<size_t>(li)].y + lines[static_cast<size_t>(li)].h) {
                    targetLine = li;
                    break;
                }
            }
        }
        const auto& ln = lines[static_cast<size_t>(targetLine)];
        for (const auto& cp : chars) {
            if (cp.line != targetLine || cp.isNewline) continue;
            if (localH < cp.x + cp.w / 2) {
                return cp.idx;
            }
        }
        return ln.endIdx;
    }

    auto xOff = computeSingleLineXOffsets(*te);
    updateSingleLineScroll(*te, xOff);
    int clickRelX = static_cast<int>(localH) - (te->viewRect.left + 5) + te->scrollX;
    if (clickRelX <= 0) return 0;
    for (size_t i = 0; i < te->text.size(); ++i) {
        int mid = (xOff[i] + xOff[i + 1]) / 2;
        if (clickRelX < mid) return i;
    }
    return te->text.size();
}

size_t TEClick(const TERef& te, int16_t localH, int16_t localV, bool extendSelection) {
    if (!te) return 0;
    if (extendSelection) {
        return TEDragSelect(te, localH, localV);
    }
    size_t best = TEHitTest(te, localH, localV);
    te->selAnchor = te->selStart = te->selEnd = best;
    return best;
}

size_t TEDragSelect(const TERef& te, int16_t localH, int16_t localV) {
    if (!te) return 0;
    size_t pos = TEHitTest(te, localH, localV);
    size_t anc = std::min(te->selAnchor, te->text.size());
    te->selAnchor = anc;
    te->selStart = std::min(anc, pos);
    te->selEnd = std::max(anc, pos);
    return pos;
}

void TEDoubleClick(const TERef& te, int16_t localH, int16_t localV) {
    if (!te) return;
    if (te->text.empty()) {
        te->selAnchor = te->selStart = te->selEnd = 0;
        return;
    }
    size_t pos = TEHitTest(te, localH, localV);
    if (pos >= te->text.size()) pos = te->text.size() - 1;
    unsigned char ch = static_cast<unsigned char>(te->text[pos]);
    bool wantWord = teIsWordByte(ch);
    bool wantSpace = std::isspace(ch) != 0;
    auto matchesClass = [&](unsigned char c) {
        if (wantWord) return teIsWordByte(c);
        if (wantSpace) return std::isspace(c) != 0;
        return !teIsWordByte(c) && std::isspace(c) == 0;
    };
    size_t s = pos;
    while (s > 0 && matchesClass(static_cast<unsigned char>(te->text[s - 1]))) --s;
    size_t e = pos + 1;
    while (e < te->text.size() && matchesClass(static_cast<unsigned char>(te->text[e]))) ++e;
    te->selAnchor = s;
    te->selStart = s;
    te->selEnd = e;
}

std::string TEGetSelectedText(const TERef& te) {
    if (!te || te->passwordMode) return {};
    size_t s0 = std::min(te->selStart, te->text.size());
    size_t s1 = std::min(te->selEnd, te->text.size());
    if (s1 <= s0) return {};
    return te->text.substr(s0, s1 - s0);
}

std::string TECopy(const TERef& te) {
    return TEGetSelectedText(te);
}

std::string TECut(const TERef& te) {
    if (!te || !te->enabled || te->passwordMode) return {};
    size_t s0 = std::min(te->selStart, te->text.size());
    size_t s1 = std::min(te->selEnd, te->text.size());
    if (s1 <= s0) return {};
    std::string out = te->text.substr(s0, s1 - s0);
    te->text.erase(s0, s1 - s0);
    te->selAnchor = te->selStart = te->selEnd = s0;
    return out;
}

bool TEPaste(const TERef& te, const std::string& text) {
    if (!te || !te->enabled) return false;
    std::string clean;
    clean.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(text[i]);
        if (c == '\r') {
            if (i + 1 < text.size() && text[i + 1] == '\n') ++i;
            if (te->multiline) clean.push_back('\n');
        } else if (c == '\n') {
            if (te->multiline) clean.push_back('\n');
        } else if (c == '\t') {
            clean.push_back(' ');
        } else if (c >= 32 && c < 127) {
            clean.push_back(static_cast<char>(c));
        }
    }
    if (clean.empty()) return false;
    size_t s0 = std::min(te->selStart, te->text.size());
    size_t s1 = std::min(te->selEnd, te->text.size());
    if (s1 > s0) {
        te->text.erase(s0, s1 - s0);
    }
    te->text.insert(s0, clean);
    te->selAnchor = te->selStart = te->selEnd = s0 + clean.size();
    return true;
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

    size_t len = te->text.size();
    size_t sel0 = isPlaceholder ? 0 : std::min(te->selStart, len);
    size_t sel1 = isPlaceholder ? 0 : std::min(te->selEnd, len);
    if (sel0 > sel1) std::swap(sel0, sel1);
    bool hasSel = (sel1 > sel0);
    size_t caretIdx = teActiveCaret(*te);
    const RGBColor hiliteBlue = te->active ? RGBColor{176, 210, 255} : RGBColor{212, 222, 238};

    if (te->multiline) {
        if (isPlaceholder) {
            if (qd.colorMode()) qd.setForeColor({132, 136, 152});
            int maxW = std::max(16, r.width() - 10);
            int lh = BitmapFonts::lineHeight(te->txFont) + 1;
            int tx = r.left + 5;
            int ty = r.top + BitmapFonts::fontAscent(te->txFont) + 3;
            for (char ch : shown) {
                if (ch == '\n') { tx = r.left + 5; ty += lh; continue; }
                int cw = BitmapFonts::charWidth(te->txFont, static_cast<uint8_t>(ch));
                if (tx > r.left + 5 && tx + cw > r.left + 5 + maxW) { tx = r.left + 5; ty += lh; }
                if (ty > r.bottom + lh) break;
                qd.moveTo(static_cast<int16_t>(tx), static_cast<int16_t>(ty));
                qd.drawChar(static_cast<uint8_t>(ch));
                tx += cw;
            }
        } else {
            std::vector<TEMultiCharPos> chars;
            std::vector<TEMultiLineSpan> lines;
            layoutMultilineTE(*te, chars, lines);
            int ascent = BitmapFonts::fontAscent(te->txFont);

            // 1. Color-mode soft-blue highlight fill behind selected glyphs
            std::vector<MacRect> monoInvertRects;
            if (hasSel) {
                for (size_t li = 0; li < lines.size(); ++li) {
                    const auto& ln = lines[li];
                    if (ln.y > r.bottom) break;
                    int hx0 = -1, hx1 = -1;
                    for (const auto& cp : chars) {
                        if (cp.line != static_cast<int>(li)) continue;
                        if (cp.idx >= sel0 && cp.idx < sel1) {
                            if (hx0 < 0) hx0 = cp.x;
                            hx1 = cp.x + cp.w;
                        }
                    }
                    if (hx0 >= 0 && hx1 > hx0) {
                        MacRect hr{static_cast<int16_t>(ln.y), static_cast<int16_t>(hx0),
                                   static_cast<int16_t>(ln.y + ln.h), static_cast<int16_t>(hx1)};
                        if (qd.colorMode()) qd.fillRectRGB(hr, hiliteBlue);
                        else monoInvertRects.push_back(hr);
                    }
                }
            }

            // 2. Draw text glyphs
            qd.setForeColor({0, 0, 0});
            for (const auto& cp : chars) {
                if (cp.isNewline) continue;
                if (cp.y > r.bottom) break;
                uint8_t c = te->passwordMode ? static_cast<uint8_t>('*') : static_cast<uint8_t>(te->text[cp.idx]);
                qd.moveTo(static_cast<int16_t>(cp.x), static_cast<int16_t>(cp.y + ascent));
                qd.drawChar(c);
            }

            // 3. Mono-mode XOR highlight invert
            if (!qd.colorMode()) {
                for (const auto& hr : monoInvertRects) qd.invertRect(hr);
            }

            // 4. Crisp 1px vertical caret only when active and no range selected
            if (te->active && !hasSel && !lines.empty()) {
                int cx = r.left + 5;
                int cy = r.top + 3;
                int ch = BitmapFonts::lineHeight(te->txFont);
                bool found = false;
                for (const auto& cp : chars) {
                    if (cp.idx == caretIdx) {
                        cx = cp.x;
                        cy = cp.y;
                        ch = cp.h;
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    const auto& lastLn = lines.back();
                    cx = lastLn.endX;
                    cy = lastLn.y;
                    ch = lastLn.h;
                }
                qd.setForeColor({0, 0, 0});
                qd.moveTo(static_cast<int16_t>(cx), static_cast<int16_t>(cy));
                qd.lineTo(static_cast<int16_t>(cx), static_cast<int16_t>(cy + std::max(1, ch - 2)));
            }
        }
    } else {
        int textY = r.top + std::max(11, (r.height() + BitmapFonts::fontAscent(te->txFont)) / 2 - 1);
        int hy0 = std::max<int>(r.top + 2, textY - BitmapFonts::fontAscent(te->txFont) - 1);
        int hy1 = std::min<int>(r.bottom - 2, hy0 + BitmapFonts::lineHeight(te->txFont) + 2);
        if (hy1 <= hy0) { hy0 = r.top + 2; hy1 = r.bottom - 2; }

        if (isPlaceholder) {
            if (qd.colorMode()) qd.setForeColor({132, 136, 152});
            qd.drawStringAt(static_cast<int16_t>(r.left + 5), static_cast<int16_t>(textY), shown);
        } else {
            auto xOff = computeSingleLineXOffsets(*te);
            updateSingleLineScroll(*te, xOff);
            int baseX = r.left + 5 - te->scrollX;

            MacRect selRect{0, 0, 0, 0};
            if (hasSel) {
                int hx0 = baseX + xOff[sel0];
                int hx1 = baseX + xOff[sel1];
                if (hx1 > hx0) {
                    selRect = {static_cast<int16_t>(hy0), static_cast<int16_t>(hx0),
                               static_cast<int16_t>(hy1), static_cast<int16_t>(hx1)};
                    if (qd.colorMode()) qd.fillRectRGB(selRect, hiliteBlue);
                }
            }

            qd.setForeColor({0, 0, 0});
            qd.drawStringAt(static_cast<int16_t>(baseX), static_cast<int16_t>(textY), shown);

            if (hasSel && !qd.colorMode() && !selRect.empty()) {
                qd.invertRect(selRect);
            }

            if (te->active && !hasSel) {
                int cx = baseX + ((caretIdx < xOff.size()) ? xOff[caretIdx] : (xOff.empty() ? 0 : xOff.back()));
                qd.setForeColor({0, 0, 0});
                qd.moveTo(static_cast<int16_t>(cx), static_cast<int16_t>(hy0));
                qd.lineTo(static_cast<int16_t>(cx), static_cast<int16_t>(std::max(hy0, hy1 - 1)));
            }
        }
    }

    qd.state() = saved;
}

} // namespace toolbox_ui
} // namespace mac
