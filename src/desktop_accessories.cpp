#include "mac_desktop.h"
#include "archive_extractor.h"
#include "host_volume.h"
#include "m68k_asm.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <queue>

namespace mac {
using namespace desk_internal;

// --- lines 4362..4888 ---
void MacDesktop::renderMacPaint(const DeskWindow& w) {
    (void)w;
    qd_.penNormal();
    // Left tool palette (2 cols x 5 rows, 20x20 cells at x=4, y=6)
    static const char* toolShort[10] = {"P","B","S","/","[]","[#]","()","(#)","F","E"};
    for (int i = 0; i < 10; ++i) {
        int col = i % 2;
        int row = i / 2;
        MacRect tr = {static_cast<int16_t>(6 + row * 22), static_cast<int16_t>(4 + col * 20),
                      static_cast<int16_t>(26 + row * 22), static_cast<int16_t>(24 + col * 20)};
        bool sel = (static_cast<int>(paintTool_) == i);
        qd_.fillRect(tr, sel ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        qd_.frameRect(tr);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = sel ? srcBic : srcOr;
        qd_.drawCenteredString(tr, toolShort[i]);
        qd_.state().txMode = srcOr;
    }

    // Undo & Clear buttons below tools
    qd_.drawButton({122, 4, 140, 44}, "Undo", false, false);
    qd_.drawButton({144, 4, 162, 44}, "Clr", false, false);

    // Brush size selector (1px / 3px / 6px) at y = 166..182
    static const int kSizes[3] = {1, 3, 6};
    for (int i = 0; i < 3; ++i) {
        MacRect sr = {166, static_cast<int16_t>(4 + i * 14), 182, static_cast<int16_t>(17 + i * 14)};
        bool sel = (paintBrushSize_ == kSizes[i]);
        qd_.fillRect(sr, sel ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        qd_.frameRect(sr);
        int cx = sr.left + 6, cy = sr.top + 8;
        int half = kSizes[i] / 2;
        MacRect dot = {static_cast<int16_t>(cy - half), static_cast<int16_t>(cx - half),
                       static_cast<int16_t>(cy - half + kSizes[i]), static_cast<int16_t>(cx - half + kSizes[i])};
        qd_.fillRect(dot, sel ? QuickDraw::PAT_WHITE : QuickDraw::PAT_BLACK);
    }

    // Canvas frame at (48, 4) size 290x180
    MacRect cv = {4, 48, static_cast<int16_t>(4 + PAINT_H), static_cast<int16_t>(48 + PAINT_W)};
    qd_.frameRect({static_cast<int16_t>(cv.top - 1), static_cast<int16_t>(cv.left - 1),
                   static_cast<int16_t>(cv.bottom + 1), static_cast<int16_t>(cv.right + 1)});
    for (int y = 0; y < PAINT_H; ++y) {
        for (int x = 0; x < PAINT_W; ++x) {
            uint8_t val = paintCanvas_[static_cast<size_t>(y * PAINT_W + x)];
            if (val != 0) {
                if (qd_.colorMode()) {
                    qd_.setPixelRGBGlobal(48 + x + qd_.state().origin.h, 4 + y + qd_.state().origin.v,
                                          QuickDraw::macColor(val));
                } else {
                    qd_.plotPixelLocal(48 + x, 4 + y, QuickDraw::PAT_BLACK, patCopy);
                }
            }
        }
    }

    // Bottom palette strip: 16 Classic Mac Colors in Color Mode, or 16 QuickDraw patterns in Mono Mode!
    for (int i = 0; i < 16; ++i) {
        MacRect pr = {189, static_cast<int16_t>(48 + i * 18), 205, static_cast<int16_t>(64 + i * 18)};
        if (qd_.colorMode()) {
            qd_.fillRectRGB(pr, QuickDraw::macColor(kPaintPalette16[i]));
        } else {
            qd_.fillRect(pr, QuickDraw::pattern(i));
        }
        qd_.frameRect(pr);
        bool selected = qd_.colorMode() ? (paintColorIdx_ == kPaintPalette16[i]) : (paintPatIdx_ == i);
        if (selected) {
            qd_.frameRect({static_cast<int16_t>(pr.top - 2), static_cast<int16_t>(pr.left - 1),
                           static_cast<int16_t>(pr.bottom + 2), static_cast<int16_t>(pr.right + 1)});
        }
    }
    // Active color/pattern preview box bottom-left
    MacRect curP = {188, 6, 206, 42};
    if (qd_.colorMode()) qd_.fillRectRGB(curP, QuickDraw::macColor(paintColorIdx_));
    else qd_.fillRect(curP, QuickDraw::pattern(paintPatIdx_));
    qd_.frameRect(curP);
}

void MacDesktop::renderTeachText(const DeskWindow& w, bool active) {
    int width = w.rect.width();
    qd_.penNormal();
    // Font switcher toolbar at top (18px)
    qd_.fillRect({0, 0, 19, static_cast<int16_t>(width)}, QuickDraw::PAT_LTGRAY);
    qd_.moveTo(0, 19); qd_.lineTo(static_cast<int16_t>(width), 19);
    const char* fnames[3] = {"Chicago", "Geneva", "Monaco"};
    const int16_t fids[3] = {FONT_CHICAGO, FONT_GENEVA, FONT_MONACO};
    for (int i = 0; i < 3; ++i) {
        MacRect br = {2, static_cast<int16_t>(6 + i * 62), 17, static_cast<int16_t>(64 + i * 62)};
        bool sel = (textFont_ == fids[i]);
        qd_.fillRect(br, sel ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        qd_.frameRect(br);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = sel ? srcBic : srcOr;
        qd_.drawCenteredString(br, fnames[i]);
        qd_.state().txMode = srcOr;
    }

    // SimpleText Style (B / I / U), PlainTalk Speak + Voice, and Find toolbar buttons
    auto drawTool = [&](int x0, int x1, const std::string& lbl, bool lit, uint8_t face) {
        if (x1 > width - 20) return;
        MacRect br = {2, static_cast<int16_t>(x0), 17, static_cast<int16_t>(x1)};
        if (qd_.colorMode()) qd_.fillRectRGB(br, lit ? RGBColor{176, 206, 250} : RGBColor{250, 250, 254});
        else qd_.fillRect(br, lit ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        qd_.frameRect(br);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txFace = face;
        qd_.state().txMode = (!qd_.colorMode() && lit) ? srcBic : srcOr;
        qd_.drawCenteredString(br, lbl);
        qd_.state().txFace = STYLE_PLAIN;
        qd_.state().txMode = srcOr;
    };
    drawTool(196, 214, "B", (textFace_ & STYLE_BOLD) != 0, STYLE_BOLD);
    drawTool(216, 234, "I", (textFace_ & STYLE_ITALIC) != 0, STYLE_ITALIC);
    drawTool(236, 254, "U", (textFace_ & STYLE_UNDERLINE) != 0, STYLE_UNDERLINE);
    drawTool(262, 316, speakingTicks_ > 0 ? "Speaking" : "Speak", speakingTicks_ > 0, STYLE_PLAIN);
    drawTool(318, 386, std::string("Voice: ") + speechVoiceName(speechVoice_), false, STYLE_PLAIN);
    drawTool(392, 428, "Find", textFindOpen_, STYLE_PLAIN);
    drawTool(432, 468, "Save", false, STYLE_PLAIN);

    // Text rendering with word/line wrap, vertical scroll offset & blinking caret
    MacRect savedClip = qd_.state().clipRect;
    MacRect textClip = savedClip;
    textClip.top = std::max(textClip.top, static_cast<int16_t>(w.rect.top + 20));
    if (textFindOpen_) {
        textClip.bottom = std::min(textClip.bottom, static_cast<int16_t>(w.rect.bottom - 16 - 22));
    }
    qd_.setClipRect(textClip);

    qd_.state().txFont = textFont_;
    qd_.state().txMode = srcOr;
    int lh = BitmapFonts::lineHeight(textFont_) + 1;
    int ascent = BitmapFonts::fontAscent(textFont_);
    int x = 8;
    int y = 24 + ascent - w.scrollY;
    int maxX = width - 24;
    int visBottom = w.rect.height() - 16 - (textFindOpen_ ? 22 : 0);

    // Inline Find (Cmd+F) match highlighting across the whole document
    std::vector<uint8_t> findMask;
    if (textFindOpen_ && !textFindQuery_.empty()) {
        findMask.assign(textDoc_.size(), 0);
        for (size_t m : textFindMatches()) {
            for (size_t k = m; k < m + textFindQuery_.size() && k < findMask.size(); ++k) findMask[k] = 1;
        }
    }
    const uint8_t glyphFace = static_cast<uint8_t>(textFace_ & (STYLE_BOLD | STYLE_ITALIC));
    const bool underline = (textFace_ & STYLE_UNDERLINE) != 0;

    size_t curPos = std::min(textCursor_, textDoc_.size());
    size_t ancPos = std::min(textSelAnchor_, textDoc_.size());
    size_t selLo = std::min(curPos, ancPos);
    size_t selHi = std::max(curPos, ancPos);

    for (size_t i = 0; i <= textDoc_.size(); ++i) {
        if (selLo == selHi && i == curPos && active && caretVisible()) {
            if (y >= 16 && y - ascent <= visBottom) {
                qd_.moveTo(static_cast<int16_t>(x), static_cast<int16_t>(y - ascent));
                qd_.lineTo(static_cast<int16_t>(x), static_cast<int16_t>(y + 2));
            }
        }
        if (i == textDoc_.size()) break;
        char ch = textDoc_[i];
        bool inSel = (selLo < selHi && i >= selLo && i < selHi);
        if (ch == '\n') {
            if (inSel && y >= 16 && y - ascent <= visBottom) {
                MacRect hl = {static_cast<int16_t>(y - ascent), static_cast<int16_t>(x),
                              static_cast<int16_t>(y + 3), static_cast<int16_t>(x + 5)};
                if (qd_.colorMode()) qd_.fillRectRGB(hl, highlightColorRGB());
                else qd_.fillRect(hl, QuickDraw::PAT_BLACK);
            }
            x = 8;
            y += lh;
            continue;
        }
        int cw = BitmapFonts::charWidth(textFont_, static_cast<uint8_t>(ch));
        if (x + cw > maxX) {
            x = 8;
            y += lh;
        }
        if (y >= 16 && y - ascent <= visBottom) {
            if (inSel) {
                MacRect hl = {static_cast<int16_t>(y - ascent), static_cast<int16_t>(x),
                              static_cast<int16_t>(y + 3), static_cast<int16_t>(x + cw)};
                if (qd_.colorMode()) {
                    qd_.fillRectRGB(hl, highlightColorRGB());
                    qd_.state().txMode = srcOr;
                } else {
                    qd_.fillRect(hl, QuickDraw::PAT_BLACK);
                    qd_.state().txMode = srcBic;
                }
            } else {
                qd_.state().txMode = srcOr;
                if (!findMask.empty() && findMask[i]) {
                    MacRect fh = {static_cast<int16_t>(y - ascent), static_cast<int16_t>(x),
                                  static_cast<int16_t>(y + 3), static_cast<int16_t>(x + cw)};
                    if (qd_.colorMode()) qd_.fillRectRGB(fh, {255, 232, 110});
                    else qd_.fillRect(fh, QuickDraw::PAT_LTGRAY);
                }
            }
            qd_.moveTo(static_cast<int16_t>(x), static_cast<int16_t>(y));
            qd_.state().txFace = glyphFace;
            qd_.drawChar(static_cast<uint8_t>(ch));
            qd_.state().txFace = STYLE_PLAIN;
            if (underline && ch != ' ') {
                qd_.moveTo(static_cast<int16_t>(x), static_cast<int16_t>(y + 1));
                qd_.lineTo(static_cast<int16_t>(x + cw - 1), static_cast<int16_t>(y + 1));
            } else if (underline) {
                qd_.moveTo(static_cast<int16_t>(x), static_cast<int16_t>(y + 1));
                qd_.lineTo(static_cast<int16_t>(x + cw), static_cast<int16_t>(y + 1));
            }
            qd_.state().txMode = srcOr;
        }
        x += cw;
    }
    qd_.setClipRect(savedClip);
    if (textFindOpen_) renderTextFindBar(w, active);
}

void MacDesktop::renderCalculator(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();
    // Classic Mac Calculator dark stippled body
    qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_DKGRAY);

    // LCD display box at top (fixed keypad width so expanding Paper Tape keeps keypad intact)
    MacRect disp = {8, 10, 30, 116};
    qd_.fillRect(disp, QuickDraw::PAT_WHITE);
    qd_.frameRect(disp);
    qd_.state().txFont = FONT_CHICAGO;
    qd_.state().txMode = srcOr;
    std::string dispStr = formatCalcDisplayLocalized();
    int dw = BitmapFonts::stringWidth(FONT_CHICAGO, dispStr);
    qd_.drawStringAt(static_cast<int16_t>(disp.right - dw - 6), 23, dispStr);

    // 4x5 Classic Mac Calculator keys
    static const char* keys[5][4] = {
        {"C", "E", "=", "*"},
        {"7", "8", "9", "/"},
        {"4", "5", "6", "-"},
        {"1", "2", "3", "+"},
        {"0", "0", ".", "="}
    };
    for (int r = 0; r < 5; ++r) {
        for (int c = 0; c < 4; ++c) {
            if (r == 4 && c == 1) continue; // Wide '0' key
            int bx = 10 + c * 28;
            int by = 38 + r * 26;
            int bw = (r == 4 && c == 0) ? 50 : 22;
            int bh = 20;
            MacRect kr = {static_cast<int16_t>(by), static_cast<int16_t>(bx),
                          static_cast<int16_t>(by + bh), static_cast<int16_t>(bx + bw)};
            // Crisp 2px key shadow
            qd_.fillRect({static_cast<int16_t>(kr.top + 2), kr.right, static_cast<int16_t>(kr.bottom + 2), static_cast<int16_t>(kr.right + 2)}, QuickDraw::PAT_BLACK);
            qd_.fillRect({kr.bottom, static_cast<int16_t>(kr.left + 2), static_cast<int16_t>(kr.bottom + 2), static_cast<int16_t>(kr.right + 2)}, QuickDraw::PAT_BLACK);
            qd_.fillRect(kr, QuickDraw::PAT_WHITE);
            qd_.frameRect(kr);
            qd_.drawCenteredString(kr, keys[r][c]);
        }
    }

    // Tape toggle pill below keypad (Cmd+T)
    if (height >= 190) {
        MacRect tr = {169, 10, 187, 116};
        if (qd_.colorMode()) qd_.fillRectRGB(tr, calcTapeOpen_ ? RGBColor{188, 214, 248} : RGBColor{240, 242, 248});
        else qd_.fillRect(tr, calcTapeOpen_ ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        qd_.frameRect(tr);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = (!qd_.colorMode() && calcTapeOpen_) ? srcBic : srcOr;
        qd_.drawCenteredString(tr, calcTapeOpen_ ? "Hide Tape (Cmd+T)" : "Tape (Cmd+T)");
        qd_.state().txMode = srcOr;
    }

    // Paper Tape history roll panel on right when expanded
    if (calcTapeOpen_ && width >= 220) {
        MacRect panel = {8, 126, static_cast<int16_t>(height - 8), static_cast<int16_t>(width - 8)};
        if (qd_.colorMode()) qd_.fillRectRGB(panel, {254, 253, 244});
        else qd_.fillRect(panel, QuickDraw::PAT_WHITE);
        qd_.frameRect(panel);

        // Header bar
        MacRect hdr = {panel.top, panel.left, static_cast<int16_t>(panel.top + 18), panel.right};
        if (qd_.colorMode()) qd_.fillRectRGB(hdr, {228, 232, 242});
        else qd_.fillRect(hdr, QuickDraw::PAT_LTGRAY);
        qd_.frameRect(hdr);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(static_cast<int16_t>(hdr.left + 6), static_cast<int16_t>(hdr.top + 12), "Paper Tape");
        qd_.drawStringAt(static_cast<int16_t>(hdr.right - 34), static_cast<int16_t>(hdr.top + 12),
                         std::to_string(calcTape_.size()));

        // Subtle perforated tear line under header
        for (int tx = panel.left + 3; tx < panel.right - 3; tx += 6) {
            qd_.moveTo(static_cast<int16_t>(tx), static_cast<int16_t>(hdr.bottom + 2));
            qd_.lineTo(static_cast<int16_t>(std::min<int>(tx + 2, panel.right - 3)), static_cast<int16_t>(hdr.bottom + 2));
        }

        int listTop = hdr.bottom + 6;
        int listBot = panel.bottom - 26;
        int rowH = 13;
        int visRows = std::max(1, (listBot - listTop) / rowH);
        int total = static_cast<int>(calcTape_.size());
        int maxScroll = std::max(0, total - visRows);
        int scroll = std::clamp(calcTapeScroll_, 0, maxScroll);

        qd_.state().txFont = FONT_MONACO;
        if (total == 0) {
            if (qd_.colorMode()) qd_.setForeColor({120, 120, 132});
            qd_.drawStringAt(static_cast<int16_t>(panel.left + 8), static_cast<int16_t>(listTop + 14), "(No entries yet)");
            qd_.setForeColor({0, 0, 0});
        } else {
            for (int i = 0; i < visRows && (scroll + i) < total; ++i) {
                const std::string& line = calcTape_[static_cast<size_t>(scroll + i)];
                int y = listTop + i * rowH + 10;
                std::string shown = line;
                int maxW = (panel.right - panel.left) - 12;
                while (shown.size() > 3 && BitmapFonts::stringWidth(FONT_MONACO, shown) > maxW) {
                    shown.erase(shown.begin());
                }
                int lw = BitmapFonts::stringWidth(FONT_MONACO, shown);
                qd_.drawStringAt(static_cast<int16_t>(panel.right - 6 - lw), static_cast<int16_t>(y), shown);
            }
        }

        // Bottom Tape action buttons: Up, Dn, Clear, Copy Tape
        int by = panel.bottom - 21;
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawButton({static_cast<int16_t>(by), static_cast<int16_t>(panel.left + 5),
                        static_cast<int16_t>(by + 16), static_cast<int16_t>(panel.left + 23)}, "^", false);
        qd_.drawButton({static_cast<int16_t>(by), static_cast<int16_t>(panel.left + 26),
                        static_cast<int16_t>(by + 16), static_cast<int16_t>(panel.left + 44)}, "v", false);
        qd_.drawButton({static_cast<int16_t>(by), static_cast<int16_t>(panel.left + 48),
                        static_cast<int16_t>(by + 16), static_cast<int16_t>(panel.left + 92)}, "Clear", false);
        qd_.drawButton({static_cast<int16_t>(by), static_cast<int16_t>(panel.left + 96),
                        static_cast<int16_t>(by + 16), static_cast<int16_t>(panel.right - 5)}, "Copy Tape", false);
    }
}

void MacDesktop::renderPuzzle(const DeskWindow& w) {
    (void)w;
    qd_.penNormal();
    qd_.fillRect({0, 0, 170, 148}, QuickDraw::PAT_LTGRAY);
    MacRect board = {10, 14, 130, 134};
    qd_.fillRect(board, QuickDraw::PAT_DKGRAY);
    qd_.frameRect(board);

    qd_.state().txFont = FONT_CHICAGO;
    for (int i = 0; i < 16; ++i) {
        int val = puzzleTiles_[i];
        if (val == 0) continue;
        int r = i / 4;
        int c = i % 4;
        MacRect tr = {static_cast<int16_t>(11 + r * 30), static_cast<int16_t>(15 + c * 30),
                      static_cast<int16_t>(39 + r * 30), static_cast<int16_t>(43 + c * 30)};
        qd_.fillRect(tr, QuickDraw::PAT_WHITE);
        qd_.frameRect(tr);
        qd_.drawCenteredString(tr, std::to_string(val));
    }

    qd_.state().txFont = FONT_GENEVA;
    char status[48];
    if (puzzleSolved_) std::snprintf(status, sizeof(status), "Solved in %d!", puzzleMoves_);
    else std::snprintf(status, sizeof(status), "Moves: %d", puzzleMoves_);
    qd_.drawStringAt(14, 148, status);
    qd_.drawButton({136, 84, 154, 136}, "Shuffle");
}

void MacDesktop::renderNotePad(const DeskWindow& w, bool active) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();
    qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Classic stacked pages edge at bottom
    qd_.moveTo(0, static_cast<int16_t>(height - 20)); qd_.lineTo(static_cast<int16_t>(width), static_cast<int16_t>(height - 20));
    qd_.moveTo(0, static_cast<int16_t>(height - 4));  qd_.lineTo(static_cast<int16_t>(width), static_cast<int16_t>(height - 4));
    qd_.moveTo(0, static_cast<int16_t>(height - 2));  qd_.lineTo(static_cast<int16_t>(width), static_cast<int16_t>(height - 2));

    // Iconic dog-eared bottom-left page turn triangle!
    int fy = height - 20;
    qd_.moveTo(0, static_cast<int16_t>(fy));
    qd_.lineTo(22, static_cast<int16_t>(fy - 22));
    qd_.lineTo(22, static_cast<int16_t>(fy));
    qd_.moveTo(0, static_cast<int16_t>(fy - 22));
    qd_.lineTo(22, static_cast<int16_t>(fy - 22));

    // Page number centered at bottom
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawCenteredString({static_cast<int16_t>(height - 19), 0, static_cast<int16_t>(height - 5), static_cast<int16_t>(width)},
                           std::to_string(notePage_ + 1) + " of 8");

    // Page text with full cursor & soft-blue selection highlighting
    const std::string& txt = notePages_[notePage_];
    size_t cur = std::min(noteCursors_[notePage_], txt.size());
    size_t anc = std::min(noteSelAnchors_[notePage_], txt.size());
    size_t selLo = std::min(cur, anc);
    size_t selHi = std::max(cur, anc);
    int x = 8, y = 16;
    for (size_t i = 0; i <= txt.size(); ++i) {
        if (selLo == selHi && i == cur && active && caretVisible()) {
            qd_.moveTo(static_cast<int16_t>(x), static_cast<int16_t>(y - 7));
            qd_.lineTo(static_cast<int16_t>(x), static_cast<int16_t>(y + 2));
        }
        if (i == txt.size()) break;
        bool inSel = (selLo < selHi && i >= selLo && i < selHi);
        if (txt[i] == '\n') { x = 8; y += 11; continue; }
        int cw = BitmapFonts::charWidth(FONT_GENEVA, static_cast<uint8_t>(txt[i]));
        if (x + cw > width - 8) { x = 8; y += 11; }
        if (y > height - 30) break;
        if (inSel) {
            MacRect hl = {static_cast<int16_t>(y - 8), static_cast<int16_t>(x),
                          static_cast<int16_t>(y + 2), static_cast<int16_t>(x + cw)};
            if (qd_.colorMode()) {
                qd_.fillRectRGB(hl, highlightColorRGB());
                qd_.state().txMode = srcOr;
            } else {
                qd_.fillRect(hl, QuickDraw::PAT_BLACK);
                qd_.state().txMode = srcBic;
            }
        } else {
            qd_.state().txMode = srcOr;
        }
        qd_.moveTo(static_cast<int16_t>(x), static_cast<int16_t>(y));
        qd_.drawChar(static_cast<uint8_t>(txt[i]));
        qd_.state().txMode = srcOr;
        x += cw;
    }
}

void MacDesktop::renderStickies(const DeskWindow& w, bool active) {
    int width = w.rect.width() - 14;
    int height = w.rect.height();
    qd_.penNormal();
    static const RGBColor kStickyBg[6] = {
        {255, 248, 172}, // 0: Iconic Mac OS 7.5 Pastel Yellow
        {192, 228, 255}, // 1: Pastel Blue
        {198, 248, 198}, // 2: Pastel Green
        {255, 206, 224}, // 3: Pastel Pink
        {226, 206, 255}, // 4: Pastel Purple
        {224, 226, 232}  // 5: Classic Pastel Gray
    };
    const StickyNote* note = stickyNoteForWindow(w);
    int colIdx = note ? ((note->color % 6 + 6) % 6) : 0;
    const std::string& stText = note ? note->text : std::string();
    size_t stCur = note ? note->cursor : 0;
    size_t stAnc = note ? note->selAnchor : 0;

    if (qd_.colorMode()) {
        qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, kStickyBg[colIdx]);
    } else {
        qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);
    }

    // Bottom bar: 6 classic pastel color swatches + "New" + "Color" button
    qd_.moveTo(0, static_cast<int16_t>(height - 18));
    qd_.lineTo(static_cast<int16_t>(width), static_cast<int16_t>(height - 18));
    for (int i = 0; i < 6; ++i) {
        MacRect sw = {static_cast<int16_t>(height - 15), static_cast<int16_t>(6 + i * 16),
                      static_cast<int16_t>(height - 5), static_cast<int16_t>(18 + i * 16)};
        if (qd_.colorMode()) qd_.fillRectRGB(sw, kStickyBg[i]);
        else qd_.fillRect(sw, (i == colIdx) ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        qd_.frameRect(sw);
        if (i == colIdx) {
            qd_.frameRect({static_cast<int16_t>(sw.top - 1), static_cast<int16_t>(sw.left - 1),
                           static_cast<int16_t>(sw.bottom + 1), static_cast<int16_t>(sw.right + 1)});
        }
    }
    if (width >= 170) {
        MacRect newBtn = {static_cast<int16_t>(height - 16), 104,
                          static_cast<int16_t>(height - 4), 132};
        qd_.fillRect(newBtn, QuickDraw::PAT_WHITE);
        qd_.frameRect(newBtn);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawCenteredString(newBtn, "New");
    }
    MacRect colBtn = {static_cast<int16_t>(height - 16), static_cast<int16_t>(width - 46),
                      static_cast<int16_t>(height - 4), static_cast<int16_t>(width - 4)};
    qd_.fillRect(colBtn, QuickDraw::PAT_WHITE);
    qd_.frameRect(colBtn);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawCenteredString(colBtn, "Color");

    MacRect savedClip = qd_.state().clipRect;
    MacRect txtClip = savedClip;
    txtClip.bottom = std::min(txtClip.bottom, static_cast<int16_t>(w.rect.bottom - 18));
    qd_.setClipRect(txtClip);

    size_t cur = std::min(stCur, stText.size());
    size_t anc = std::min(stAnc, stText.size());
    size_t selLo = std::min(cur, anc);
    size_t selHi = std::max(cur, anc);
    int lh = BitmapFonts::lineHeight(FONT_GENEVA) + 1;
    int x = 8, y = 16 - w.scrollY;
    int maxX = width - 8;
    for (size_t i = 0; i <= stText.size(); ++i) {
        if (selLo == selHi && i == cur && active && caretVisible()) {
            if (y >= 4 && y <= height - 18) {
                qd_.moveTo(static_cast<int16_t>(x), static_cast<int16_t>(y - 7));
                qd_.lineTo(static_cast<int16_t>(x), static_cast<int16_t>(y + 2));
            }
        }
        if (i == stText.size()) break;
        bool inSel = (selLo < selHi && i >= selLo && i < selHi);
        if (stText[i] == '\n') { x = 8; y += lh; continue; }
        int cw = BitmapFonts::charWidth(FONT_GENEVA, static_cast<uint8_t>(stText[i]));
        if (x + cw > maxX) { x = 8; y += lh; }
        if (y >= 4 && y <= height - 18) {
            if (inSel) {
                MacRect hl = {static_cast<int16_t>(y - 8), static_cast<int16_t>(x),
                              static_cast<int16_t>(y + 2), static_cast<int16_t>(x + cw)};
                if (qd_.colorMode()) {
                    qd_.fillRectRGB(hl, highlightColorRGB());
                    qd_.state().txMode = srcOr;
                } else {
                    qd_.fillRect(hl, QuickDraw::PAT_BLACK);
                    qd_.state().txMode = srcBic;
                }
            } else {
                qd_.state().txMode = srcOr;
            }
            qd_.moveTo(static_cast<int16_t>(x), static_cast<int16_t>(y));
            qd_.drawChar(static_cast<uint8_t>(stText[i]));
            qd_.state().txMode = srcOr;
        }
        x += cw;
    }
    qd_.setClipRect(savedClip);
}


// --- lines 6500..6963 ---
void MacDesktop::renderKeyCaps(const DeskWindow& w, bool active) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();
    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {224, 226, 238});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_LTGRAY);

    // Text preview box at top
    MacRect pv = {6, 8, 26, static_cast<int16_t>(width - 134)};
    qd_.fillRect(pv, QuickDraw::PAT_WHITE);
    qd_.frameRect(pv);
    qd_.state().txFont = keyCapsFont_;
    qd_.state().txMode = srcOr;
    std::string shown = keyCapsText_;
    if (active && caretVisible()) shown.push_back('|');
    if (shown.size() > 30) shown = shown.substr(shown.size() - 30);
    qd_.drawStringAt(12, 20, shown);

    // Compact font toggle pills (Chi / Gen / Mon)
    const char* fShort[3] = {"Chi", "Gen", "Mon"};
    const int16_t fIds[3] = {FONT_CHICAGO, FONT_GENEVA, FONT_MONACO};
    for (int i = 0; i < 3; ++i) {
        MacRect fb = {6, static_cast<int16_t>(width - 126 + i * 40), 26, static_cast<int16_t>(width - 90 + i * 40)};
        bool sel = (keyCapsFont_ == fIds[i]);
        qd_.fillRect(fb, sel ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        qd_.frameRect(fb);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = sel ? srcBic : srcOr;
        qd_.drawCenteredString(fb, fShort[i]);
        qd_.state().txMode = srcOr;
    }

    // Classic 5-row Macintosh ADB keyboard layout (live Shift / Option / Shift+Option MacRoman labels)
    static const int kRowLen[4] = {13, 13, 11, 10};
    static const int kRowStartX[4] = {8, 18, 28, 42};
    const int keyW = 24, keyH = 22, gap = 2;

    for (int r = 0; r < 4; ++r) {
        int len = kRowLen[r];
        int y = 34 + r * (keyH + 3);
        for (int c = 0; c < len; ++c) {
            int x = kRowStartX[r] + c * (keyW + gap);
            uint8_t chByte = keyCapsCharAt(r, c);
            bool lit = (keyCapsHighlightChar_ != 0 &&
                        std::tolower(static_cast<unsigned char>(keyCapsHighlightChar_)) ==
                        std::tolower(static_cast<unsigned char>(chByte)));
            MacRect kr = {static_cast<int16_t>(y), static_cast<int16_t>(x),
                          static_cast<int16_t>(y + keyH), static_cast<int16_t>(x + keyW)};
            if (lit) {
                if (qd_.colorMode()) qd_.fillRectRGB(kr, {51, 102, 204});
                else qd_.fillRect(kr, QuickDraw::PAT_BLACK);
                qd_.state().txMode = srcBic;
            } else {
                qd_.fillRect(kr, QuickDraw::PAT_WHITE);
                qd_.state().txMode = srcOr;
            }
            qd_.frameRect(kr);
            qd_.state().txFont = keyCapsFont_;
            qd_.drawCenteredString(kr, std::string(1, static_cast<char>(chByte)));
            qd_.state().txMode = srcOr;
        }
    }

    // Bottom modifier + Spacebar row (y = 136)
    int by = 136;
    auto drawModKey = [&](int x0, int x1, const std::string& lbl, bool lit) {
        MacRect kr = {static_cast<int16_t>(by), static_cast<int16_t>(x0),
                      static_cast<int16_t>(by + 24), static_cast<int16_t>(x1)};
        if (lit) {
            if (qd_.colorMode()) qd_.fillRectRGB(kr, {51, 102, 204});
            else qd_.fillRect(kr, QuickDraw::PAT_BLACK);
            qd_.state().txMode = srcBic;
        } else {
            qd_.fillRect(kr, QuickDraw::PAT_WHITE);
            qd_.state().txMode = srcOr;
        }
        qd_.frameRect(kr);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawCenteredString(kr, lbl);
        qd_.state().txMode = srcOr;
    };
    drawModKey(8, 58, "Shift", keyCapsShift_);
    drawModKey(61, 107, "Option", keyCapsOption_);
    drawModKey(110, 260, "Space", keyCapsHighlightChar_ == ' ');
    drawModKey(264, 308, "Del", false);
    drawModKey(312, 352, "Clr", false);
}

void MacDesktop::renderAlarmClock(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();
    qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    std::time_t now = std::time(nullptr);
    std::tm* lt = std::localtime(&now);
    char timeBuf[32] = "12:00:00 PM";
    char dateBuf[32] = "01/01/96";
    if (lt) {
        int hr = lt->tm_hour % 12;
        if (hr == 0) hr = 12;
        std::snprintf(timeBuf, sizeof(timeBuf), "%d:%02d:%02d %s", hr, lt->tm_min, lt->tm_sec,
                      lt->tm_hour >= 12 ? "PM" : "AM");
        std::snprintf(dateBuf, sizeof(dateBuf), "%02d/%02d/%02d",
                      lt->tm_mon + 1, lt->tm_mday, lt->tm_year % 100);
    }

    // Top live digital clock bar (32px)
    if (alarmRinging_ && ((frameCount_ / 15) & 1) == 0) {
        if (qd_.colorMode()) qd_.fillRectRGB({1, 1, 30, static_cast<int16_t>(width - 26)}, {255, 224, 180});
        else qd_.fillRect({1, 1, 30, static_cast<int16_t>(width - 26)}, QuickDraw::PAT_LTGRAY);
    }
    qd_.state().txFont = FONT_CHICAGO;
    qd_.state().txMode = srcOr;
    qd_.drawStringAt(10, 20, timeBuf);

    // Classic right-side expand/collapse lever button
    MacRect lever = {4, static_cast<int16_t>(width - 24), 26, static_cast<int16_t>(width - 4)};
    if (qd_.colorMode()) qd_.fillRectRGB(lever, {226, 228, 240});
    else qd_.fillRect(lever, QuickDraw::PAT_WHITE);
    qd_.frameRect(lever);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawCenteredString(lever, alarmExpanded_ ? "^" : "v");

    if (alarmExpanded_ && height >= 80) {
        qd_.moveTo(0, 32); qd_.lineTo(static_cast<int16_t>(width), 32);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(8, 46, std::string("Date: ") + dateBuf);

        char almBuf[32];
        int ahr = alarmHour_ % 12;
        if (ahr == 0) ahr = 12;
        std::snprintf(almBuf, sizeof(almBuf), "Alarm: %d:%02d %s", ahr, alarmMinute_,
                      alarmHour_ >= 12 ? "PM" : "AM");
        qd_.drawStringAt(8, 60, almBuf);

        // Mini hour/min adjust + On/Off toggle buttons
        auto drawMini = [&](int x0, int x1, const std::string& lbl, bool lit = false) {
            MacRect br = {66, static_cast<int16_t>(x0), 82, static_cast<int16_t>(x1)};
            if (lit) {
                if (qd_.colorMode()) qd_.fillRectRGB(br, {188, 214, 248});
                else qd_.fillRect(br, QuickDraw::PAT_BLACK);
                qd_.state().txMode = qd_.colorMode() ? srcOr : srcBic;
            } else {
                qd_.fillRect(br, QuickDraw::PAT_WHITE);
                qd_.state().txMode = srcOr;
            }
            qd_.frameRect(br);
            qd_.drawCenteredString(br, lbl);
            qd_.state().txMode = srcOr;
        };
        drawMini(6,  34, "+Hr");
        drawMini(38, 66, "+Min");
        drawMini(70, 112, alarmEnabled_ ? "On" : "Off", alarmEnabled_);
        drawMini(116, 152, "Bell", alarmRinging_);
    }
}

void MacDesktop::renderScrapbook(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {234, 236, 244});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Main clipping viewport frame
    MacRect viewR = {8, 10, static_cast<int16_t>(height - 46), static_cast<int16_t>(width - 10)};
    qd_.fillRect(viewR, QuickDraw::PAT_WHITE);
    qd_.frameRect(viewR);

    MacRect savedClip = qd_.state().clipRect;
    MacRect innerClip = {static_cast<int16_t>(w.rect.top + viewR.top + 2),
                         static_cast<int16_t>(w.rect.left + viewR.left + 2),
                         static_cast<int16_t>(w.rect.top + viewR.bottom - 2),
                         static_cast<int16_t>(w.rect.left + viewR.right - 2)};
    qd_.setClipRect(innerClip);

    if (scrapbookItems_.empty()) {
        qd_.state().txFont = FONT_CHICAGO;
        qd_.state().txMode = srcOr;
        qd_.drawCenteredString(viewR, "(Empty Scrapbook - Paste with Cmd+V)");
    } else {
        scrapbookIndex_ = std::clamp(scrapbookIndex_, 0, static_cast<int>(scrapbookItems_.size()) - 1);
        const auto& item = scrapbookItems_[static_cast<size_t>(scrapbookIndex_)];
        if (item.typeTag == "PICT" && item.pictKind == 1) {
            // Classic Mac OS 7.5.5 Pattern & Graphic Art PICT clipping!
            MacRect mat = {static_cast<int16_t>(viewR.top + 6), static_cast<int16_t>(viewR.left + 6),
                           static_cast<int16_t>(viewR.bottom - 6), static_cast<int16_t>(viewR.right - 6)};
            if (qd_.colorMode()) qd_.fillRectRGB(mat, {244, 247, 254});
            qd_.frameRect(mat);

            // Title banner
            qd_.state().txFont = FONT_CHICAGO;
            qd_.state().txMode = srcOr;
            qd_.drawCenteredString({static_cast<int16_t>(mat.top + 6), mat.left,
                                    static_cast<int16_t>(mat.top + 24), mat.right},
                                   "Mac OS 7.5.5 QuickDraw Gallery");

            // Rainbow Apple emblem + mini icons
            if (qd_.colorMode()) {
                qd_.drawRainbowApple((mat.left + mat.right) / 2 - 6, mat.top + 28);
            }
            drawTintedColorIcon32(qd_, colorArtHardDisk(), iconHardDisk(), mat.left + 26, mat.top + 26, false, 0);
            drawTintedColorIcon32(qd_, colorArtPaintApp(), iconPaintApp(), mat.right - 58, mat.top + 26, false, 0);

            // 8 classic System 7.5.5 Desktop Pattern swatches
            for (int i = 0; i < 8; ++i) {
                int sx = mat.left + 16 + i * 35;
                int sy = mat.top + 72;
                MacRect sw = {static_cast<int16_t>(sy), static_cast<int16_t>(sx),
                              static_cast<int16_t>(sy + 26), static_cast<int16_t>(sx + 28)};
                if (qd_.colorMode()) {
                    RGBColor fg, bg;
                    desktopPatternColors(i, fg, bg);
                    qd_.fillPatternColor(sw, QuickDraw::pattern(i), fg, bg);
                } else {
                    qd_.fillRect(sw, QuickDraw::pattern(i));
                }
                qd_.frameRect(sw);
            }

            // Geometric color primitives strip
            MacRect ovalR = {static_cast<int16_t>(mat.top + 108), static_cast<int16_t>(mat.left + 22),
                             static_cast<int16_t>(mat.top + 144), static_cast<int16_t>(mat.left + 84)};
            if (qd_.colorMode()) qd_.fillOval(ovalR, QuickDraw::PAT_GRAY);
            qd_.frameOval(ovalR);
            MacRect rr = {static_cast<int16_t>(mat.top + 108), static_cast<int16_t>(mat.left + 104),
                          static_cast<int16_t>(mat.top + 144), static_cast<int16_t>(mat.left + 206)};
            if (qd_.colorMode()) qd_.fillRectRGB(rr, {176, 210, 255});
            qd_.frameRoundRect(rr, 10, 10);
            qd_.state().txFont = FONT_GENEVA;
            qd_.drawCenteredString(rr, "Color QuickDraw");

            MacRect boxR = {static_cast<int16_t>(mat.top + 108), static_cast<int16_t>(mat.left + 224),
                            static_cast<int16_t>(mat.top + 144), static_cast<int16_t>(mat.right - 18)};
            if (qd_.colorMode()) qd_.fillRectRGB(boxR, {255, 236, 152});
            qd_.frameRect(boxR);
            qd_.drawCenteredString(boxR, "PICT");
        } else {
            // Title header + cleanly wrapped TEXT clipping (or multi-font specimen!)
            int y = viewR.top + 18;
            qd_.state().txFont = FONT_CHICAGO;
            qd_.state().txMode = srcOr;
            qd_.drawStringAt(static_cast<int16_t>(viewR.left + 10), static_cast<int16_t>(y), item.title);
            qd_.moveTo(static_cast<int16_t>(viewR.left + 8), static_cast<int16_t>(y + 5));
            qd_.lineTo(static_cast<int16_t>(viewR.right - 8), static_cast<int16_t>(y + 5));
            y += 18;

            bool isSpecimen = (item.title.find("Specimen") != std::string::npos);
            int maxX = viewR.right - 10;
            size_t pos = 0;
            while (pos <= item.text.size() && y < viewR.bottom - 6) {
                size_t nl = item.text.find('\n', pos);
                std::string line = (nl == std::string::npos) ? item.text.substr(pos) : item.text.substr(pos, nl - pos);
                int16_t lineFont = FONT_GENEVA;
                if (isSpecimen) {
                    if (line.rfind("Chicago", 0) == 0) lineFont = FONT_CHICAGO;
                    else if (line.rfind("Monaco", 0) == 0) lineFont = FONT_MONACO;
                }
                qd_.state().txFont = lineFont;
                int lh = BitmapFonts::lineHeight(lineFont) + 2;
                int x = viewR.left + 10;
                for (char ch : line) {
                    int cw = BitmapFonts::charWidth(lineFont, static_cast<uint8_t>(ch));
                    if (x + cw > maxX) {
                        x = viewR.left + 10;
                        y += lh;
                        if (y >= viewR.bottom - 6) break;
                    }
                    qd_.moveTo(static_cast<int16_t>(x), static_cast<int16_t>(y));
                    qd_.drawChar(static_cast<uint8_t>(ch));
                    x += cw;
                }
                y += lh;
                if (nl == std::string::npos) break;
                pos = nl + 1;
            }
        }
    }
    qd_.setClipRect(savedClip);

    // Status footer: "Page X of N" on left + type badge ("TEXT" / "PICT") on right
    int footY = height - 30;
    qd_.state().txFont = FONT_GENEVA;
    qd_.state().txMode = srcOr;
    char pbuf[48];
    if (scrapbookItems_.empty()) {
        std::snprintf(pbuf, sizeof(pbuf), "0 of 0");
    } else {
        std::snprintf(pbuf, sizeof(pbuf), "Page %d of %d", scrapbookIndex_ + 1, static_cast<int>(scrapbookItems_.size()));
    }
    qd_.drawStringAt(12, static_cast<int16_t>(footY), pbuf);

    std::string typeTag = scrapbookItems_.empty() ? "NONE" : scrapbookItems_[static_cast<size_t>(scrapbookIndex_)].typeTag;
    MacRect badge = {static_cast<int16_t>(height - 41), static_cast<int16_t>(width - 54),
                     static_cast<int16_t>(height - 25), static_cast<int16_t>(width - 10)};
    if (qd_.colorMode()) {
        qd_.fillRectRGB(badge, (typeTag == "PICT") ? RGBColor{255, 232, 168} : RGBColor{188, 216, 255});
    } else {
        qd_.fillRect(badge, QuickDraw::PAT_WHITE);
    }
    qd_.frameRect(badge);
    qd_.state().txFont = FONT_MONACO;
    qd_.drawCenteredString(badge, typeTag);

    // Classic horizontal "<" / ">" pager scrollbar
    MacRect bar = {static_cast<int16_t>(height - 20), 10,
                   static_cast<int16_t>(height - 4), static_cast<int16_t>(width - 10)};
    int maxPg = std::max(0, static_cast<int>(scrapbookItems_.size()) - 1);
    qd_.drawHScrollBar(bar, scrapbookIndex_, maxPg, 1, true);
}

void MacDesktop::renderChooser(const DeskWindow& w, bool active) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {232, 234, 244});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Left pane: 5 classic Mac OS 7.5.5 Chooser driver icons
    MacRect leftPane = {10, 10, 188, 170};
    qd_.fillRect(leftPane, QuickDraw::PAT_WHITE);
    qd_.frameRect(leftPane);

    static const char* kDrivers[5] = {
        "LaserWriter 8", "StyleWriter II", "ImageWriter", "AppleShare", "MacWeb Proxy"
    };
    static const RGBColor kDriverAccent[5] = {
        {86, 128, 206}, {94, 168, 118}, {182, 138, 76}, {116, 138, 214}, {148, 110, 204}
    };
    qd_.state().txFont = FONT_GENEVA;
    for (int i = 0; i < 5; ++i) {
        int ry = 13 + i * 34;
        MacRect rowR = {static_cast<int16_t>(ry), 12, static_cast<int16_t>(ry + 32), 168};
        bool sel = (chooserDriverIdx_ == i);
        if (sel) {
            if (qd_.colorMode()) qd_.fillRectRGB(rowR, {42, 86, 178});
            else qd_.fillRect(rowR, QuickDraw::PAT_BLACK);
        }
        // Mini 22x22 classic Chooser icon badge
        MacRect icR = {static_cast<int16_t>(ry + 5), 18, static_cast<int16_t>(ry + 27), 40};
        if (qd_.colorMode()) qd_.fillRectRGB(icR, sel ? RGBColor{216, 230, 255} : kDriverAccent[i]);
        else qd_.fillRect(icR, QuickDraw::PAT_WHITE);
        qd_.frameRect(icR);
        // Inner iconic paper/network detail
        MacRect paper = {static_cast<int16_t>(ry + 9), 22, static_cast<int16_t>(ry + 17), 36};
        qd_.fillRect(paper, QuickDraw::PAT_WHITE);
        qd_.frameRect(paper);

        qd_.state().txMode = sel ? srcBic : srcOr;
        qd_.drawStringAt(48, static_cast<int16_t>(ry + 20), kDrivers[i]);
        qd_.state().txMode = srcOr;
    }

    // Right pane: Device / Zone list for selected Chooser driver
    qd_.state().txFont = FONT_CHICAGO;
    static const char* kRightHdr[5] = {
        "Select a PostScript printer:",
        "Select a StyleWriter port:",
        "Select an ImageWriter port:",
        "Select a file server:",
        "Select a MacWeb network:"
    };
    int drv = std::clamp(chooserDriverIdx_, 0, 4);
    qd_.drawStringAt(180, 22, kRightHdr[drv]);

    MacRect rightPane = {28, 178, 166, static_cast<int16_t>(width - 10)};
    qd_.fillRect(rightPane, QuickDraw::PAT_WHITE);
    qd_.frameRect(rightPane);

    auto devices = chooserDevicesForDriver(drv);
    int devSel = std::clamp(chooserDeviceIdx_[static_cast<size_t>(drv)], 0,
                            std::max(0, static_cast<int>(devices.size()) - 1));
    qd_.state().txFont = FONT_GENEVA;
    for (size_t i = 0; i < devices.size(); ++i) {
        int dy = 32 + static_cast<int>(i) * 20;
        MacRect dr = {static_cast<int16_t>(dy), 180, static_cast<int16_t>(dy + 18), static_cast<int16_t>(width - 12)};
        bool sel = (static_cast<int>(i) == devSel);
        if (sel) {
            if (qd_.colorMode()) qd_.fillRectRGB(dr, {42, 86, 178});
            else qd_.fillRect(dr, QuickDraw::PAT_BLACK);
            qd_.state().txMode = srcBic;
        }
        qd_.drawStringAt(186, static_cast<int16_t>(dy + 12), devices[i]);
        qd_.state().txMode = srcOr;
    }

    // Active device readout below right list
    std::string chosenDev = devices.empty() ? "(None)" : devices[static_cast<size_t>(devSel)];
    qd_.drawStringAt(180, 182, "Active: " + chosenDev);

    // Bottom divider & User Name / AppleTalk Active-Inactive controls
    qd_.moveTo(10, 194); qd_.lineTo(static_cast<int16_t>(width - 10), 194);

    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(12, 216, "User Name:");
    MacRect uBox = {204, 84, 222, 226};
    qd_.fillRect(uBox, QuickDraw::PAT_WHITE);
    qd_.frameRect(uBox);
    if (chooserUserFocused_ && qd_.colorMode()) {
        qd_.setForeColor({44, 92, 196});
        qd_.frameRect({203, 83, 223, 227});
        qd_.setForeColor({0, 0, 0});
    }
    qd_.state().txFont = FONT_GENEVA;
    std::string shownUser = chooserUserName_;
    size_t ucur = std::min(chooserUserCursor_, shownUser.size());
    if (chooserUserFocused_ && active && caretVisible()) {
        shownUser.insert(ucur, 1, '|');
    }
    qd_.drawStringAt(88, 216, shownUser);

    // AppleTalk Active / Inactive radio buttons
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(242, 212, "AppleTalk:");
    auto drawRadio = [&](int x, int y, const char* lbl, bool on) {
        MacRect cr = {static_cast<int16_t>(y), static_cast<int16_t>(x),
                      static_cast<int16_t>(y + 11), static_cast<int16_t>(x + 11)};
        qd_.fillOval(cr, QuickDraw::PAT_WHITE);
        qd_.frameOval(cr);
        if (on) {
            qd_.fillOval({static_cast<int16_t>(y + 3), static_cast<int16_t>(x + 3),
                          static_cast<int16_t>(y + 8), static_cast<int16_t>(x + 8)}, QuickDraw::PAT_BLACK);
        }
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(static_cast<int16_t>(x + 15), static_cast<int16_t>(y + 9), lbl);
    };
    drawRadio(244, 218, "Active", appleTalkActive_);
    drawRadio(312, 218, "Inactive", !appleTalkActive_);

    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(12, 250, std::string("Driver: ") + kDrivers[drv] +
                     "  |  AppleTalk: " + (appleTalkActive_ ? "Active" : "Inactive"));
}

void MacDesktop::renderStickyCloseConfirm(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();
    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {242, 242, 248});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Classic Mac OS caution/note icon box on left
    MacRect ic = {16, 16, 48, 48};
    if (qd_.colorMode()) qd_.fillRectRGB(ic, {255, 244, 152});
    else qd_.fillRect(ic, QuickDraw::PAT_WHITE);
    qd_.frameRect(ic);
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawCenteredString(ic, "!");

    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(60, 28, "Do you want to close this note?");
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(60, 46, "Its contents will be lost unless saved");
    qd_.drawStringAt(60, 60, "to SimpleText first.");

    qd_.drawButton({static_cast<int16_t>(height - 34), 16, static_cast<int16_t>(height - 12), 102}, "Save...", false);
    qd_.drawButton({static_cast<int16_t>(height - 34), 114, static_cast<int16_t>(height - 12), 214}, "Don't Save", false);
    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 96),
                    static_cast<int16_t>(height - 12), static_cast<int16_t>(width - 14)}, "Cancel", true);
}


// --- lines 11185..11844 ---
void MacDesktop::paintPlot(int x, int y, bool usePat) {
    if (x < 0 || x >= PAINT_W || y < 0 || y >= PAINT_H) return;
    if (!usePat) {
        paintCanvas_[static_cast<size_t>(y * PAINT_W + x)] = 0;
        return;
    }
    if (qd_.colorMode()) {
        paintCanvas_[static_cast<size_t>(y * PAINT_W + x)] = static_cast<uint8_t>(paintColorIdx_);
        return;
    }
    const Pattern& pat = QuickDraw::pattern(paintPatIdx_);
    bool bit = (pat[y & 7] & (0x80u >> (x & 7))) != 0;
    paintCanvas_[static_cast<size_t>(y * PAINT_W + x)] = bit ? 1 : 0;
}

void MacDesktop::paintLine(int x0, int y0, int x1, int y1, bool thick, bool erase) {
    int dx = std::abs(x1 - x0), dy = std::abs(y1 - y0);
    int sx = (x0 < x1) ? 1 : -1, sy = (y0 < y1) ? 1 : -1;
    int err = dx - dy;
    const int brushR = (paintBrushSize_ <= 1) ? 0 : (paintBrushSize_ <= 3 ? 1 : 3);
    const int r = erase ? std::max(2, brushR + 2) : brushR;
    while (true) {
        if ((thick || erase) && r > 0) {
            for (int oy = -r; oy <= r; ++oy)
                for (int ox = -r; ox <= r; ++ox)
                    if (ox * ox + oy * oy <= r * r + r) paintPlot(x0 + ox, y0 + oy, !erase);
        } else {
            paintPlot(x0, y0, !erase);
        }
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 > -dy) { err -= dy; x0 += sx; }
        if (e2 <  dx) { err += dx; y0 += sy; }
    }
}

void MacDesktop::paintFloodFill(int sx, int sy) {
    // Bounded scanline (span) flood fill: fills the 4-connected region sharing the seed's value
    if (sx < 0 || sx >= PAINT_W || sy < 0 || sy >= PAINT_H) return;
    const uint8_t target = paintCanvas_[static_cast<size_t>(sy * PAINT_W + sx)];
    std::vector<uint8_t> done(PAINT_W * PAINT_H, 0);
    auto fillable = [&](int x, int y) {
        size_t idx = static_cast<size_t>(y * PAINT_W + x);
        return !done[idx] && paintCanvas_[idx] == target;
    };
    std::vector<std::pair<int, int>> stack;
    stack.reserve(256);
    stack.push_back({sx, sy});
    while (!stack.empty()) {
        auto [x, y] = stack.back();
        stack.pop_back();
        if (!fillable(x, y)) continue;
        int lx = x, rx = x;
        while (lx > 0 && fillable(lx - 1, y)) --lx;
        while (rx < PAINT_W - 1 && fillable(rx + 1, y)) ++rx;
        for (int fx = lx; fx <= rx; ++fx) {
            done[static_cast<size_t>(y * PAINT_W + fx)] = 1;
            paintPlot(fx, y, true);
        }
        for (int ny : {y - 1, y + 1}) {
            if (ny < 0 || ny >= PAINT_H) continue;
            bool inSpan = false;
            for (int fx = lx; fx <= rx; ++fx) {
                bool f = fillable(fx, ny);
                if (f && !inSpan) { stack.push_back({fx, ny}); inSpan = true; }
                else if (!f) inSpan = false;
            }
        }
    }
}

uint8_t MacDesktop::paintPixel(int x, int y) const {
    if (x < 0 || x >= PAINT_W || y < 0 || y >= PAINT_H) return 0;
    return paintCanvas_[static_cast<size_t>(y * PAINT_W + x)];
}

int MacDesktop::paintCountPixels(uint8_t value) const {
    return static_cast<int>(std::count(paintCanvas_.begin(), paintCanvas_.end(), value));
}

void MacDesktop::paintUndoSwap() {
    std::swap(paintCanvas_, paintUndo_); // Classic MacPaint Undo toggles (Undo / Redo)
    dirty_ = true;
}

void MacDesktop::handleMacPaintDown(const DeskWindow& w, int lx, int ly) {
    (void)w;
    // Tool palette click
    for (int i = 0; i < 10; ++i) {
        int col = i % 2, row = i / 2;
        if (lx >= 4 + col * 20 && lx < 24 + col * 20 && ly >= 6 + row * 22 && ly < 26 + row * 22) {
            paintTool_ = static_cast<PaintTool>(i);
            return;
        }
    }
    // Undo / Clear buttons
    if (lx >= 4 && lx <= 44 && ly >= 122 && ly <= 140) { paintUndoSwap(); return; }
    if (lx >= 4 && lx <= 44 && ly >= 144 && ly <= 162) { paintUndo_ = paintCanvas_; std::fill(paintCanvas_.begin(), paintCanvas_.end(), 0); return; }
    // Brush size buttons (1 / 3 / 6 px)
    if (ly >= 166 && ly <= 182 && lx >= 4 && lx <= 45) {
        static const int kSizes[3] = {1, 3, 6};
        paintBrushSize_ = kSizes[std::clamp((lx - 4) / 14, 0, 2)];
        return;
    }

    // 16-entry Pattern / Color strip click
    if (ly >= 187 && ly <= 207 && lx >= 48 && lx < 48 + 16 * 18) {
        int i = std::clamp((lx - 48) / 18, 0, 15);
        if (qd_.colorMode()) paintColorIdx_ = kPaintPalette16[i];
        else paintPatIdx_ = i;
        return;
    }

    // Canvas click
    int cx = lx - 48, cy = ly - 4;
    if (cx >= 0 && cx < PAINT_W && cy >= 0 && cy < PAINT_H) {
        paintUndo_ = paintCanvas_;
        paintDrawing_ = true;
        paintStartX_ = paintLastX_ = cx;
        paintStartY_ = paintLastY_ = cy;
        if (paintTool_ == PaintTool::Bucket) {
            paintFloodFill(cx, cy);
            paintDrawing_ = false;
        } else if (paintTool_ == PaintTool::Pencil) {
            paintPlot(cx, cy, true);
        } else if (paintTool_ == PaintTool::Brush) {
            paintLine(cx, cy, cx, cy, true, false);
        } else if (paintTool_ == PaintTool::Eraser) {
            paintLine(cx, cy, cx, cy, false, true);
        } else if (paintTool_ == PaintTool::Spray) {
            int rad = 4 + paintBrushSize_;
            for (int k = 0; k < 18; ++k) {
                uint32_t h = static_cast<uint32_t>(frameCount_ * 2654435761u) ^ static_cast<uint32_t>(k * 40503u + 977u);
                h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
                int ox = static_cast<int>(h % static_cast<uint32_t>(2 * rad + 1)) - rad;
                int oy = static_cast<int>((h >> 12) % static_cast<uint32_t>(2 * rad + 1)) - rad;
                if (ox * ox + oy * oy <= rad * rad) paintPlot(cx + ox, cy + oy, true);
            }
        }
    }
}

void MacDesktop::handleMacPaintDrag(const DeskWindow& w, int lx, int ly) {
    (void)w;
    int cx = std::clamp(lx - 48, 0, PAINT_W - 1);
    int cy = std::clamp(ly - 4, 0, PAINT_H - 1);
    if (paintTool_ == PaintTool::Pencil) {
        paintLine(paintLastX_, paintLastY_, cx, cy, false, false);
    } else if (paintTool_ == PaintTool::Brush) {
        paintLine(paintLastX_, paintLastY_, cx, cy, true, false);
    } else if (paintTool_ == PaintTool::Eraser) {
        paintLine(paintLastX_, paintLastY_, cx, cy, false, true);
    } else if (paintTool_ == PaintTool::Spray) {
        int rad = 5 + paintBrushSize_;
        for (int k = 0; k < 16; ++k) {
            uint32_t h = static_cast<uint32_t>(frameCount_ * 2246822519u) ^ static_cast<uint32_t>(cx * 73856093u) ^
                         static_cast<uint32_t>(cy * 19349663u) ^ static_cast<uint32_t>(k * 83492791u);
            h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
            int ox = static_cast<int>(h % static_cast<uint32_t>(2 * rad + 1)) - rad;
            int oy = static_cast<int>((h >> 12) % static_cast<uint32_t>(2 * rad + 1)) - rad;
            if (ox * ox + oy * oy <= rad * rad) paintPlot(cx + ox, cy + oy, true);
        }
    }
    paintLastX_ = cx;
    paintLastY_ = cy;
}

void MacDesktop::handleMacPaintUp(const DeskWindow& w, int lx, int ly) {
    (void)w;
    int cx = std::clamp(lx - 48, 0, PAINT_W - 1);
    int cy = std::clamp(ly - 4, 0, PAINT_H - 1);
    int x0 = std::min(paintStartX_, cx), x1 = std::max(paintStartX_, cx);
    int y0 = std::min(paintStartY_, cy), y1 = std::max(paintStartY_, cy);
    const bool thick = paintBrushSize_ > 1;

    if (paintTool_ == PaintTool::Line) {
        paintLine(paintStartX_, paintStartY_, cx, cy, thick, false);
    } else if (paintTool_ == PaintTool::Rect) {
        paintLine(x0, y0, x1, y0, thick); paintLine(x0, y1, x1, y1, thick);
        paintLine(x0, y0, x0, y1, thick); paintLine(x1, y0, x1, y1, thick);
    } else if (paintTool_ == PaintTool::FillRect) {
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) paintPlot(x, y, true);
    } else if (paintTool_ == PaintTool::Oval || paintTool_ == PaintTool::FillOval) {
        double rx = (x1 - x0) * 0.5, ry = (y1 - y0) * 0.5;
        double mx = x0 + rx, my = y0 + ry;
        double t = std::max(1.0, static_cast<double>(paintBrushSize_));
        if (rx > 0.5 && ry > 0.5) {
            double irx = std::max(0.1, rx - t), iry = std::max(0.1, ry - t);
            for (int y = y0; y <= y1; ++y) {
                for (int x = x0; x <= x1; ++x) {
                    double dx = (x - mx) / rx, dy = (y - my) / ry;
                    double d = dx * dx + dy * dy;
                    if (d > 1.0) continue;
                    if (paintTool_ == PaintTool::FillOval) {
                        paintPlot(x, y, true);
                    } else {
                        double ix = (x - mx) / irx, iy = (y - my) / iry;
                        if (ix * ix + iy * iy >= 1.0) paintPlot(x, y, true);
                    }
                }
            }
        }
    }
    paintDrawing_ = false;
}

void MacDesktop::handleTeachTextClick(const DeskWindow& w, int lx, int ly, bool shift, bool dbl) {
    int width = w.rect.width();
    int height = w.rect.height();
    // Inline Find bar (bottom strip above the 16px scroll strip)
    if (textFindOpen_ && ly >= height - 16 - 22 && ly < height - 16) {
        int top = height - 16 - 22;
        if (ly >= top + 3 && ly <= top + 19) {
            if (lx >= 40 && lx <= 220) { textFindFocused_ = true; return; }
            if (lx >= 226 && lx <= 270) { textFindNext(false); return; }
            if (lx >= 274 && lx <= 318) { textFindNext(true); return; }
            if (lx >= width - 38 && lx <= width - 20) { closeTextFind(); return; }
        }
        textFindFocused_ = true;
        return;
    }
    if (ly < 19) {
        const int16_t fids[3] = {FONT_CHICAGO, FONT_GENEVA, FONT_MONACO};
        for (int i = 0; i < 3; ++i) {
            if (lx >= 6 + i * 62 && lx <= 64 + i * 62) { textFont_ = fids[i]; return; }
        }
        auto inTool = [&](int x0, int x1) { return x1 <= width - 20 && lx >= x0 && lx <= x1; };
        if (inTool(196, 214)) { textFace_ = static_cast<uint8_t>(textFace_ ^ STYLE_BOLD); return; }
        if (inTool(216, 234)) { textFace_ = static_cast<uint8_t>(textFace_ ^ STYLE_ITALIC); return; }
        if (inTool(236, 254)) { textFace_ = static_cast<uint8_t>(textFace_ ^ STYLE_UNDERLINE); return; }
        if (inTool(262, 316)) { speakSimpleText(); return; }
        if (inTool(318, 386)) { setSimpleTextVoice((speechVoice_ + 1) % 4); return; }
        if (inTool(392, 428)) {
            if (textFindOpen_) closeTextFind();
            else openTextFind();
            return;
        }
        if (inTool(432, 468)) {
            if (!textDocHostPath_.empty()) {
                std::string statusMsg;
                saveCurrentTextDocument(statusMsg);
            } else {
                saveSimpleTextToHD();
            }
            return;
        }
    } else {
        textFindFocused_ = false;
        int maxX = w.rect.width() - 24;
        size_t hit = hitTestTextCursor(textDoc_, lx, ly, textFont_, 24, maxX, w.scrollY);
        if (dbl) {
            selectWordAtPos(textDoc_, hit, textSelAnchor_, textCursor_);
            textSelecting_ = false;
        } else {
            textCursor_ = hit;
            if (!shift) textSelAnchor_ = hit;
            textSelecting_ = true;
        }
    }
}

// =========================================================================
// SimpleText PlainTalk Speech, Font/Style & inline Find (Cmd+F / Cmd+G)
// =========================================================================

void MacDesktop::setSimpleTextDocument(const std::string& text) {
    textDoc_ = text;
    textCursor_ = textSelAnchor_ = 0;
    textFindIdx_ = -1;
    for (auto& w : windows_) {
        if (w.kind == DeskWinKind::TeachText) w.scrollY = 0;
    }
    dirty_ = true;
}

const char* MacDesktop::speechVoiceName(int voice) {
    static const char* kVoices[4] = {"Fred", "Victoria", "Zarvox", "Trinoids"};
    return kVoices[std::clamp(voice, 0, 3)];
}

void MacDesktop::setSimpleTextVoice(int voice) {
    speechVoice_ = std::clamp(voice, 0, 3);
    showToast(std::string("PlainTalk voice: ") + speechVoiceName(speechVoice_) + ".");
    dirty_ = true;
}

bool MacDesktop::speakSimpleText() {
    size_t lo = std::min(simpleTextSelStart(), textDoc_.size());
    size_t hi = std::min(simpleTextSelEnd(), textDoc_.size());
    std::string text = (hi > lo) ? textDoc_.substr(lo, hi - lo) : textDoc_;
    size_t s = text.find_first_not_of(" \t\r\n");
    if (s == std::string::npos) {
        showToast("SimpleText: Nothing to speak.");
        return false;
    }
    text = text.substr(s);
    if (text.size() > 2000) text.resize(2000);

    static const double kPitch[4] = {46.0, 62.0, 50.0, 56.0};
    double wpm = static_cast<double>(std::clamp(speechRate_, 100, 260));
    double secs = 0.0;
    if (auto* aud = tb_.audio()) {
        secs = aud->playSpeech(text, speechVoice_, wpm, kPitch[speechVoice_]);
    } else {
        secs = MacAudio::estimateSpeechSeconds(text, wpm);
    }
    speakingTicks_ = std::max(30, static_cast<int>(secs * 60.0));
    lastSpokenText_ = text;
    showToast(std::string("Speaking with ") + speechVoiceName(speechVoice_) + "...");
    dirty_ = true;
    return true;
}

std::vector<size_t> MacDesktop::textFindMatches() const {
    std::vector<size_t> out;
    if (textFindQuery_.empty() || textDoc_.size() < textFindQuery_.size()) return out;
    auto lower = [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); };
    const size_t n = textFindQuery_.size();
    for (size_t i = 0; i + n <= textDoc_.size() && out.size() < 500;) {
        bool hit = true;
        for (size_t k = 0; k < n; ++k) {
            if (lower(textDoc_[i + k]) != lower(textFindQuery_[k])) { hit = false; break; }
        }
        if (hit) { out.push_back(i); i += n; }
        else ++i;
    }
    return out;
}

void MacDesktop::openTextFind() {
    textFindOpen_ = true;
    textFindFocused_ = true;
    size_t lo = simpleTextSelStart(), hi = std::min(simpleTextSelEnd(), textDoc_.size());
    if (hi > lo && hi - lo <= 40) {
        std::string sel = textDoc_.substr(lo, hi - lo);
        if (sel.find('\n') == std::string::npos) textFindQuery_ = sel;
    }
    textFindIdx_ = -1;
    dirty_ = true;
}

void MacDesktop::closeTextFind() {
    textFindOpen_ = false;
    textFindFocused_ = false;
    textFindIdx_ = -1;
    dirty_ = true;
}

bool MacDesktop::textFindNext(bool backwards) {
    auto matches = textFindMatches();
    if (matches.empty()) {
        textFindIdx_ = -1;
        if (!textFindQuery_.empty()) {
            showToast("SimpleText: \"" + textFindQuery_ + "\" not found.");
            if (onBeep) onBeep();
        }
        dirty_ = true;
        return false;
    }
    const size_t n = textFindQuery_.size();
    int idx = -1;
    if (!backwards) {
        size_t from = simpleTextSelEnd();
        for (size_t i = 0; i < matches.size(); ++i) {
            if (matches[i] >= from) { idx = static_cast<int>(i); break; }
        }
        if (idx < 0) idx = 0; // Wrap to top
    } else {
        size_t before = simpleTextSelStart();
        for (int i = static_cast<int>(matches.size()) - 1; i >= 0; --i) {
            if (matches[static_cast<size_t>(i)] < before) { idx = i; break; }
        }
        if (idx < 0) idx = static_cast<int>(matches.size()) - 1; // Wrap to bottom
    }
    size_t m = matches[static_cast<size_t>(idx)];
    textSelAnchor_ = m;
    textCursor_ = m + n;
    textFindIdx_ = idx;
    for (auto& w : windows_) {
        if (w.kind == DeskWinKind::TeachText) {
            int maxX = w.rect.width() - 24;
            int viewH = std::max(20, w.rect.height() - 16 - 22 - (textFindOpen_ ? 22 : 0));
            ensureTextCursorVisible(w, textDoc_, textCursor_, textFont_, 24, maxX, viewH);
        }
    }
    dirty_ = true;
    return true;
}

bool MacDesktop::handleTextFindKey(uint8_t ascii, bool shift) {
    if (ascii == 27) {
        closeTextFind();
    } else if (ascii == '\r' || ascii == '\n' || ascii == 3) {
        textFindNext(shift);
    } else if (ascii == 8) {
        if (!textFindQuery_.empty()) textFindQuery_.pop_back();
        textFindIdx_ = -1;
    } else if (ascii >= 32 && ascii < 127) {
        if (textFindQuery_.size() < 40) textFindQuery_.push_back(static_cast<char>(ascii));
        textFindIdx_ = -1;
    }
    dirty_ = true;
    return true;
}

void MacDesktop::renderTextFindBar(const DeskWindow& w, bool active) {
    int width = w.rect.width();
    int height = w.rect.height();
    int top = height - 16 - 22;
    MacRect bar = {static_cast<int16_t>(top), 0, static_cast<int16_t>(height - 16), static_cast<int16_t>(width - 16)};
    if (qd_.colorMode()) qd_.fillRectRGB(bar, {230, 232, 244});
    else qd_.fillRect(bar, QuickDraw::PAT_WHITE);
    qd_.moveTo(0, static_cast<int16_t>(top)); qd_.lineTo(static_cast<int16_t>(width - 16), static_cast<int16_t>(top));

    qd_.state().txFont = FONT_GENEVA;
    qd_.state().txMode = srcOr;
    qd_.drawStringAt(8, static_cast<int16_t>(top + 15), "Find:");
    MacRect field = {static_cast<int16_t>(top + 3), 40, static_cast<int16_t>(top + 19), 220};
    qd_.fillRect(field, QuickDraw::PAT_WHITE);
    qd_.frameRect(field);
    if (textFindFocused_ && qd_.colorMode()) {
        qd_.setForeColor({44, 92, 196});
        qd_.frameRect({static_cast<int16_t>(field.top - 1), static_cast<int16_t>(field.left - 1),
                       static_cast<int16_t>(field.bottom + 1), static_cast<int16_t>(field.right + 1)});
        qd_.setForeColor({0, 0, 0});
    }
    std::string shownQ = textFindQuery_;
    while (shownQ.size() > 1 && BitmapFonts::stringWidth(FONT_GENEVA, shownQ) > 170) shownQ.erase(0, 1);
    if (active && textFindFocused_ && caretVisible()) shownQ += "|";
    qd_.drawStringAt(45, static_cast<int16_t>(top + 15), shownQ);

    qd_.drawButton({static_cast<int16_t>(top + 3), 226, static_cast<int16_t>(top + 19), 270}, "Next", true);
    qd_.drawButton({static_cast<int16_t>(top + 3), 274, static_cast<int16_t>(top + 19), 318}, "Prev", false);

    std::string status;
    if (!textFindQuery_.empty()) {
        size_t n = textFindMatches().size();
        if (n == 0) status = "Not found";
        else if (textFindIdx_ >= 0) status = std::to_string(textFindIdx_ + 1) + " of " + std::to_string(n);
        else status = std::to_string(n) + (n == 1 ? " match" : " matches");
    }
    if (!status.empty()) {
        if (qd_.colorMode() && status == "Not found") qd_.setForeColor({176, 30, 30});
        qd_.drawStringAt(326, static_cast<int16_t>(top + 15), status);
        qd_.setForeColor({0, 0, 0});
    }
    MacRect closeBox = {static_cast<int16_t>(top + 3), static_cast<int16_t>(width - 38),
                        static_cast<int16_t>(top + 19), static_cast<int16_t>(width - 20)};
    qd_.fillRect(closeBox, QuickDraw::PAT_WHITE);
    qd_.frameRect(closeBox);
    qd_.drawCenteredString(closeBox, "x");
}

void MacDesktop::handleCalculatorKey(char ch) {
    auto formatNum = [](double v) -> std::string {
        char buf[32];
        if (std::fabs(v - std::round(v)) < 1e-9 && std::fabs(v) < 1e12) {
            std::snprintf(buf, sizeof(buf), "%.0f", v);
        } else {
            std::snprintf(buf, sizeof(buf), "%.6g", v);
        }
        return buf;
    };

    if (ch == 'c' || ch == 'C' || ch == 27) {
        calcDisplay_ = "0"; calcAcc_ = 0.0; calcOp_ = 0; calcClearOnNext_ = true;
        return;
    }
    if (ch >= '0' && ch <= '9') {
        if (calcClearOnNext_ || calcDisplay_ == "0") { calcDisplay_.assign(1, ch); calcClearOnNext_ = false; }
        else if (calcDisplay_.size() < 12) calcDisplay_.push_back(ch);
        return;
    }
    if (ch == '.') {
        if (calcClearOnNext_) { calcDisplay_ = "0."; calcClearOnNext_ = false; }
        else if (calcDisplay_.find('.') == std::string::npos) calcDisplay_.push_back('.');
        return;
    }
    if (ch == '+' || ch == '-' || ch == '*' || ch == '/' || ch == '=' || ch == '\r' || ch == '\n') {
        double cur = 0.0;
        try { cur = std::stod(calcDisplay_); } catch (...) {}
        if (calcOp_ && !calcClearOnNext_) {
            double lhs = calcAcc_;
            char op = calcOp_;
            if (op == '+') calcAcc_ += cur;
            else if (op == '-') calcAcc_ -= cur;
            else if (op == '*') calcAcc_ *= cur;
            else if (op == '/') calcAcc_ = (cur != 0.0) ? (calcAcc_ / cur) : 0.0;
            calcDisplay_ = formatNum(calcAcc_);
            std::string entry = formatNum(lhs) + " " + std::string(1, op) + " " + formatNum(cur) + " = " + calcDisplay_;
            calcTape_.push_back(std::move(entry));
            if (calcTape_.size() > 200) calcTape_.erase(calcTape_.begin());
            int visRows = 10;
            calcTapeScroll_ = std::max(0, static_cast<int>(calcTape_.size()) - visRows);
            dirty_ = true;
        } else {
            calcAcc_ = cur;
        }
        calcOp_ = (ch == '=' || ch == '\r' || ch == '\n') ? 0 : ch;
        calcClearOnNext_ = true;
    }
}

void MacDesktop::handleCalculatorClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();

    // Tape toggle button below keypad
    if (height >= 190 && lx >= 10 && lx <= 116 && ly >= 169 && ly <= 187) {
        toggleCalculatorTape();
        return;
    }

    // Paper Tape panel buttons
    if (calcTapeOpen_ && width >= 220 && lx >= 126 && lx <= width - 8 && ly >= 8 && ly <= height - 8) {
        int panelLeft = 126;
        int panelRight = width - 8;
        int by = (height - 8) - 21;
        if (ly >= by && ly <= by + 16) {
            int maxScroll = std::max(0, static_cast<int>(calcTape_.size()) - 10);
            if (lx >= panelLeft + 5 && lx <= panelLeft + 23) {
                if (calcTapeScroll_ > 0) calcTapeScroll_--;
            } else if (lx >= panelLeft + 26 && lx <= panelLeft + 44) {
                if (calcTapeScroll_ < maxScroll) calcTapeScroll_++;
            } else if (lx >= panelLeft + 48 && lx <= panelLeft + 92) {
                clearCalculatorTape();
            } else if (lx >= panelLeft + 96 && lx <= panelRight - 5) {
                copyCalculatorTape();
            }
        }
        return;
    }

    static const char keys[5][4] = {
        {'C', 'C', '=', '*'},
        {'7', '8', '9', '/'},
        {'4', '5', '6', '-'},
        {'1', '2', '3', '+'},
        {'0', '0', '.', '='}
    };
    for (int r = 0; r < 5; ++r) {
        for (int c = 0; c < 4; ++c) {
            if (r == 4 && c == 1) continue;
            int bx = 10 + c * 28, by = 38 + r * 26;
            int bw = (r == 4 && c == 0) ? 50 : 22;
            if (lx >= bx && lx <= bx + bw && ly >= by && ly <= by + 20) {
                handleCalculatorKey(keys[r][c]);
                return;
            }
        }
    }
}

void MacDesktop::shufflePuzzle() {
    for (int i = 0; i < 15; ++i) puzzleTiles_[i] = i + 1;
    puzzleTiles_[15] = 0;
    // Perform 60 valid random slides from solved state so it's ALWAYS solvable!
    int blank = 15;
    uint32_t rng = 0x5A3C19F3u ^ frameCount_;
    for (int step = 0; step < 60; ++step) {
        int r = blank / 4, c = blank % 4;
        int cand[4], n = 0;
        if (r > 0) cand[n++] = blank - 4;
        if (r < 3) cand[n++] = blank + 4;
        if (c > 0) cand[n++] = blank - 1;
        if (c < 3) cand[n++] = blank + 1;
        rng = rng * 1664525u + 1013904223u;
        int pick = cand[(rng >> 16) % n];
        std::swap(puzzleTiles_[blank], puzzleTiles_[pick]);
        blank = pick;
    }
    puzzleMoves_ = 0;
    puzzleSolved_ = false;
}

void MacDesktop::handlePuzzleClick(const DeskWindow& w, int lx, int ly) {
    (void)w;
    if (lx >= 84 && lx <= 136 && ly >= 136 && ly <= 154) {
        shufflePuzzle();
        return;
    }
    if (lx >= 14 && lx < 134 && ly >= 10 && ly < 130) {
        int c = (lx - 14) / 30;
        int r = (ly - 10) / 30;
        int idx = r * 4 + c;
        int blank = -1;
        for (int i = 0; i < 16; ++i) if (puzzleTiles_[i] == 0) blank = i;
        int br = blank / 4, bc = blank % 4;
        if (std::abs(r - br) + std::abs(c - bc) == 1) {
            std::swap(puzzleTiles_[idx], puzzleTiles_[blank]);
            puzzleMoves_++;
            puzzleSolved_ = true;
            for (int i = 0; i < 15; ++i) if (puzzleTiles_[i] != i + 1) puzzleSolved_ = false;
            if (puzzleSolved_ && onBeep) onBeep();
        }
    }
}

void MacDesktop::handleNotePadClick(const DeskWindow& w, int lx, int ly, bool shift, bool dbl) {
    int fy = w.rect.height() - 20;
    if (lx <= 24 && ly >= fy - 24 && ly <= fy) {
        if (lx + (ly - (fy - 22)) < 22) notePage_ = (notePage_ + 7) % 8;
        else notePage_ = (notePage_ + 1) % 8;
        noteCursors_[notePage_] = std::min(noteCursors_[notePage_], notePages_[notePage_].size());
        noteSelAnchors_[notePage_] = noteCursors_[notePage_];
        return;
    }
    if (ly < fy - 4) {
        size_t hit = hitTestTextCursor(notePages_[notePage_], lx, ly, FONT_GENEVA, 16, w.rect.width() - 8, 0);
        if (dbl) {
            selectWordAtPos(notePages_[notePage_], hit, noteSelAnchors_[notePage_], noteCursors_[notePage_]);
            noteSelecting_ = false;
        } else {
            noteCursors_[notePage_] = hit;
            if (!shift) noteSelAnchors_[notePage_] = hit;
            noteSelecting_ = true;
        }
    }
}

void MacDesktop::handleStickiesClick(const DeskWindow& w, int lx, int ly, bool shift, bool dbl) {
    auto* sn = stickyNoteForWindow(w);
    if (!sn) return;
    int width = w.rect.width() - 14;
    int height = w.rect.height();

    // Bottom bar: 6 pastel color swatches (x=6..98), "New" button (x=104..132), "Color" cycle button
    if (ly >= height - 18 && ly <= height - 2) {
        for (int i = 0; i < 6; ++i) {
            if (lx >= 6 + i * 16 && lx <= 18 + i * 16) {
                sn->color = i;
                showToast(std::string("Note color: ") + stickyColorName(i));
                return;
            }
        }
        if (width >= 170 && lx >= 104 && lx <= 132) {
            createNewStickyNote();
            return;
        }
        if (lx >= width - 46 && lx <= width - 4) {
            sn->color = (sn->color + 1) % 6;
            showToast(std::string("Note color: ") + stickyColorName(sn->color));
            return;
        }
        return;
    }
    if (lx < width && ly < height - 18) {
        size_t hit = hitTestTextCursor(sn->text, lx, ly, FONT_GENEVA, 16, width - 8, w.scrollY);
        if (dbl) {
            selectWordAtPos(sn->text, hit, sn->selAnchor, sn->cursor);
            stickySelecting_ = false;
        } else {
            sn->cursor = hit;
            if (!shift) sn->selAnchor = hit;
            stickySelecting_ = true;
        }
    }
}


// --- lines 12770..12872 ---
void MacDesktop::handleKeyCapsClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    // Font buttons
    const int16_t fIds[3] = {FONT_CHICAGO, FONT_GENEVA, FONT_MONACO};
    if (ly >= 6 && ly <= 26) {
        for (int i = 0; i < 3; ++i) {
            int x0 = width - 126 + i * 40;
            if (lx >= x0 && lx <= x0 + 36) { keyCapsFont_ = fIds[i]; return; }
        }
        return;
    }

    // 4 alphanumeric rows
    static const int kRowLen[4] = {13, 13, 11, 10};
    static const int kRowStartX[4] = {8, 18, 28, 42};
    const int keyW = 24, keyH = 22, gap = 2;

    for (int r = 0; r < 4; ++r) {
        int y = 34 + r * (keyH + 3);
        if (ly < y || ly > y + keyH) continue;
        int len = kRowLen[r];
        for (int c = 0; c < len; ++c) {
            int x = kRowStartX[r] + c * (keyW + gap);
            if (lx >= x && lx <= x + keyW) {
                char ch = static_cast<char>(keyCapsCharAt(r, c));
                keyCapsText_.push_back(ch);
                keyCapsHighlightChar_ = ch;
                keyCapsHighlightTimer_ = 14;
                return;
            }
        }
    }

    // Bottom row (Shift / Option / Space / Del / Clr)
    if (ly >= 136 && ly <= 160) {
        if (lx >= 8 && lx <= 58) {
            keyCapsShift_ = !keyCapsShift_;
        } else if (lx >= 61 && lx <= 107) {
            keyCapsOption_ = !keyCapsOption_;
        } else if (lx >= 110 && lx <= 260) {
            keyCapsText_.push_back(' ');
            keyCapsHighlightChar_ = ' ';
            keyCapsHighlightTimer_ = 14;
        } else if (lx >= 264 && lx <= 308) {
            if (!keyCapsText_.empty()) keyCapsText_.pop_back();
        } else if (lx >= 312 && lx <= 352) {
            keyCapsText_.clear();
        }
    }
}

void MacDesktop::handleAlarmClockClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    // Expand/collapse lever at top-right (width - 24 .. width - 4, y = 4..26)
    if (lx >= width - 24 && lx <= width - 4 && ly >= 4 && ly <= 26) {
        alarmExpanded_ = !alarmExpanded_;
        if (auto* mw = findWindowById(w.id)) {
            mw->rect.bottom = static_cast<int16_t>(mw->rect.top + (alarmExpanded_ ? 88 : 32));
        }
        return;
    }

    if (alarmExpanded_ && ly >= 64 && ly <= 84) {
        if (lx >= 6 && lx <= 34) {
            alarmHour_ = (alarmHour_ + 1) % 24;
            alarmRinging_ = false;
        } else if (lx >= 38 && lx <= 66) {
            alarmMinute_ = (alarmMinute_ + 5) % 60;
            alarmRinging_ = false;
        } else if (lx >= 70 && lx <= 112) {
            alarmEnabled_ = !alarmEnabled_;
            if (!alarmEnabled_) alarmRinging_ = false;
            showToast(alarmEnabled_ ? "Alarm Clock enabled." : "Alarm Clock disabled.");
        } else if (lx >= 116 && lx <= 152) {
            alarmRinging_ = !alarmRinging_;
            if (alarmRinging_) {
                playAlertSound();
                showToast("Alarm Clock ringing!");
            }
        }
    }
}

void MacDesktop::handleScrapbookClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();
    if (scrapbookItems_.empty()) return;

    // Horizontal "<" / ">" pager scrollbar at y = height - 20 .. height - 4, x = 10 .. width - 10
    if (ly >= height - 22 && ly <= height - 2 && lx >= 10 && lx <= width - 10) {
        int n = static_cast<int>(scrapbookItems_.size());
        if (lx < 26) {
            if (scrapbookIndex_ > 0) scrapbookIndex_--;
        } else if (lx >= width - 26) {
            if (scrapbookIndex_ + 1 < n) scrapbookIndex_++;
        } else if (n > 1) {
            int trackW = std::max(1, (width - 26) - 26);
            int rel = std::clamp(lx - 26, 0, trackW - 1);
            scrapbookIndex_ = std::clamp((rel * n) / trackW, 0, n - 1);
        }
    }
}


// --- lines 14138..14191 ---
void MacDesktop::seedScrapbookDefaults() {
    scrapbookItems_.clear();
    scrapbookItems_.push_back({
        "Welcome to Mac OS 7.5.5",
        "TEXT",
        "Welcome to the ClassicMac Scrapbook!\n\n"
        "Use Edit -> Copy (Cmd+C) to copy any clipping to the clipboard, "
        "Edit -> Paste (Cmd+V) to store a new clipping, or Cut / Clear to remove a page.\n\n"
        "Use the < and > arrows below to browse clippings.",
        0
    });
    scrapbookItems_.push_back({
        "Mac OS 7.5.5 Desktop Art",
        "PICT",
        "Mac OS 7.5.5 QuickDraw Gallery (Rainbow Apple, Desktop Patterns & Color Primitives)",
        1
    });
    scrapbookItems_.push_back({
        "Chicago & Geneva Specimen",
        "TEXT",
        "Chicago 12pt: Classic Macintosh System Font 0123456789\n\n"
        "Geneva 9pt: Clean proportional bitmap typography for Finder & dialogs.\n\n"
        "Monaco 9pt: Fixed-width clarity for code, hex dumps & terminal logs.",
        0
    });
    scrapbookItems_.push_back({
        "Mac OS 7.5.5 Shortcuts",
        "TEXT",
        "Finder & Desk Accessory Shortcuts:\n"
        "  Cmd+I   Get Info\n"
        "  Cmd+F   Find File\n"
        "  Cmd+N   New Folder\n"
        "  Cmd+D   Duplicate\n"
        "  Cmd+M   Make Alias\n"
        "  Cmd+A   Select All\n"
        "  Cmd+C/X/V  Copy / Cut / Paste\n"
        "  Cmd+W   Close Active Window",
        0
    });
    scrapbookIndex_ = 0;
}

std::string MacDesktop::scrapbookCurrentText() const {
    if (scrapbookItems_.empty()) return "";
    int idx = std::clamp(scrapbookIndex_, 0, static_cast<int>(scrapbookItems_.size()) - 1);
    return scrapbookItems_[static_cast<size_t>(idx)].text;
}

std::string MacDesktop::scrapbookCurrentType() const {
    if (scrapbookItems_.empty()) return "";
    int idx = std::clamp(scrapbookIndex_, 0, static_cast<int>(scrapbookItems_.size()) - 1);
    return scrapbookItems_[static_cast<size_t>(idx)].typeTag;
}


// --- lines 14826..15055 ---
std::vector<std::string> MacDesktop::chooserDevicesForDriver(int driverIdx) {
    std::vector<std::string> out;
    out.reserve(4);
    switch (std::clamp(driverIdx, 0, 4)) {
        case 0: // LaserWriter 8
            out.push_back("LaserWriter Pro 630");
            out.push_back("Color LaserWriter 12/600 PS");
            out.push_back("ClassicMac PostScript PDF");
            break;
        case 1: // StyleWriter II
            out.push_back("StyleWriter II (Printer Port)");
            out.push_back("Color StyleWriter 2400");
            break;
        case 2: // ImageWriter
            out.push_back("ImageWriter II (Modem Port)");
            out.push_back("ImageWriter LQ");
            break;
        case 3: // AppleShare
            out.push_back("Macintosh HD File Server");
            out.push_back("ClassicMac Shared HD");
            out.push_back("Zone: Engineering");
            break;
        case 4: // MacWeb Proxy
            out.push_back("Standalone TLS (Mode 3)");
            out.push_back("Local Proxy 127.0.0.1:8080");
            break;
    }
    return out;
}

std::string MacDesktop::chooserDriverName() const {
    static const char* kDrivers[5] = {
        "LaserWriter 8", "StyleWriter II", "ImageWriter", "AppleShare", "MacWeb Proxy"
    };
    return kDrivers[std::clamp(chooserDriverIdx_, 0, 4)];
}

std::string MacDesktop::chooserSelectedDevice() const {
    int drv = std::clamp(chooserDriverIdx_, 0, 4);
    auto devs = chooserDevicesForDriver(drv);
    if (devs.empty()) return "";
    int idx = std::clamp(chooserDeviceIdx_[static_cast<size_t>(drv)], 0, static_cast<int>(devs.size()) - 1);
    return devs[static_cast<size_t>(idx)];
}

void MacDesktop::handleChooserClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    chooserUserFocused_ = false;

    // Left driver list (x = 12..168, y = 13 + i*34)
    if (lx >= 12 && lx <= 168 && ly >= 13 && ly < 13 + 5 * 34) {
        int drv = (ly - 13) / 34;
        if (drv >= 0 && drv < 5) {
            chooserDriverIdx_ = drv;
            showToast("Chooser driver: " + chooserDriverName());
        }
        return;
    }

    // Right device list (x = 180..width-12, y = 32 + i*20)
    if (lx >= 180 && lx <= width - 12 && ly >= 32 && ly <= 166) {
        int drv = std::clamp(chooserDriverIdx_, 0, 4);
        auto devs = chooserDevicesForDriver(drv);
        int idx = (ly - 32) / 20;
        if (idx >= 0 && idx < static_cast<int>(devs.size())) {
            chooserDeviceIdx_[static_cast<size_t>(drv)] = idx;
            showToast("Selected device: " + devs[static_cast<size_t>(idx)]);
        }
        return;
    }

    // User Name input box (x = 84..226, y = 204..222)
    if (lx >= 84 && lx <= 226 && ly >= 204 && ly <= 222) {
        chooserUserFocused_ = true;
        chooserUserCursor_ = chooserUserName_.size();
        return;
    }

    // AppleTalk Active / Inactive radio buttons (y = 216..232)
    if (ly >= 214 && ly <= 234) {
        if (lx >= 242 && lx <= 306) {
            appleTalkActive_ = true;
            showToast("AppleTalk set to Active.");
            return;
        }
        if (lx >= 310 && lx <= 388) {
            appleTalkActive_ = false;
            showToast("AppleTalk set to Inactive.");
            return;
        }
    }
}

MacDesktop::StickyNote* MacDesktop::stickyNoteForWindow(const DeskWindow& w) {
    for (auto& sn : stickyNotes_) {
        if (sn.id == w.stickyNoteId) return &sn;
    }
    return stickyNotes_.empty() ? nullptr : &stickyNotes_[0];
}

const MacDesktop::StickyNote* MacDesktop::stickyNoteForWindow(const DeskWindow& w) const {
    for (const auto& sn : stickyNotes_) {
        if (sn.id == w.stickyNoteId) return &sn;
    }
    return stickyNotes_.empty() ? nullptr : &stickyNotes_[0];
}

int MacDesktop::activeStickyColor() const {
    if (const auto* tw = activeWindow(); tw && tw->kind == DeskWinKind::Stickies) {
        if (const auto* sn = stickyNoteForWindow(*tw)) return sn->color;
    }
    return stickyNotes_.empty() ? 0 : stickyNotes_[0].color;
}

const char* MacDesktop::stickyColorName(int colorIdx) {
    static const char* kNames[6] = {"Yellow", "Blue", "Green", "Pink", "Purple", "Gray"};
    return kNames[((colorIdx % 6) + 6) % 6];
}

DeskWindow* MacDesktop::createNewStickyNote(const std::string& initialText, int colorIdx) {
    StickyNote sn;
    sn.id = nextStickyNoteId_++;
    sn.text = initialText;
    sn.cursor = sn.text.size();
    sn.selAnchor = sn.cursor;
    sn.color = (colorIdx >= 0) ? (colorIdx % 6) : (static_cast<int>(stickyNotes_.size()) % 6);
    int noteId = sn.id;
    stickyNotes_.push_back(std::move(sn));

    int count = 0;
    for (const auto& w : windows_) {
        if (w.kind == DeskWinKind::Stickies) count++;
    }
    int sw = qd_.screenWidth();
    int sh = qd_.screenHeight();
    int left = std::clamp(270 + (count % 5) * 28, 12, std::max(12, sw - 210));
    int top  = std::clamp(96 + (count % 5) * 24, 42, std::max(42, sh - 170));

    DeskWindow w;
    w.id = nextWinId_++;
    w.kind = DeskWinKind::Stickies;
    w.title = (count == 0) ? "Stickies" : ("Stickies " + std::to_string(noteId));
    w.rect = {static_cast<int16_t>(top), static_cast<int16_t>(left),
              static_cast<int16_t>(top + 148), static_cast<int16_t>(left + 196)};
    w.savedRect = w.rect;
    w.visible = true;
    w.hasClose = true;
    w.hasZoom = false;
    w.stickyNoteId = noteId;
    windows_.push_back(w);
    showToast("Created new " + std::string(stickyColorName(stickyNotes_.back().color)) + " sticky note.");
    return &windows_.back();
}

void MacDesktop::requestCloseWindow(int id) {
    DeskWindow* w = findWindowById(id);
    if (!w) return;
    if (w->kind == DeskWinKind::Stickies) {
        const auto* sn = stickyNoteForWindow(*w);
        if (sn && !sn->text.empty()) {
            pendingCloseStickyWinId_ = id;
            openOrFocusWindow(DeskWinKind::StickyCloseConfirm, "Close Note",
                              defaultRectForKind(DeskWinKind::StickyCloseConfirm));
            return;
        }
        int noteId = w->stickyNoteId;
        closeWindow(id);
        if (stickyNotes_.size() > 1) {
            stickyNotes_.erase(std::remove_if(stickyNotes_.begin(), stickyNotes_.end(),
                [noteId](const StickyNote& n) { return n.id == noteId; }), stickyNotes_.end());
        }
        return;
    }
    closeWindow(id);
}

void MacDesktop::handleStickyCloseConfirmClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();
    if (ly < height - 36 || ly > height - 10) return;

    int targetWinId = pendingCloseStickyWinId_;
    if (lx >= 16 && lx <= 102) {
        // Save... -> save note contents to SimpleText & close sticky note!
        if (const auto* sw = findWindowById(targetWinId)) {
            if (const auto* sn = stickyNoteForWindow(*sw)) {
                textDocTitle_ = sw->title;
                textDoc_ = sn->text;
                textDocHostPath_.clear();
                textDocVolumeIdx_ = -1;
                textCursor_ = textDoc_.size();
                textSelAnchor_ = textCursor_;
            }
            int noteId = sw->stickyNoteId;
            closeWindow(targetWinId);
            if (stickyNotes_.size() > 1) {
                stickyNotes_.erase(std::remove_if(stickyNotes_.begin(), stickyNotes_.end(),
                    [noteId](const StickyNote& n) { return n.id == noteId; }), stickyNotes_.end());
            } else if (!stickyNotes_.empty()) {
                stickyNotes_[0].text.clear();
                stickyNotes_[0].cursor = stickyNotes_[0].selAnchor = 0;
            }
        }
        pendingCloseStickyWinId_ = -1;
        closeWindow(w.id);
        openOrFocusWindow(DeskWinKind::TeachText, "SimpleText - " + textDocTitle_, defaultRectForKind(DeskWinKind::TeachText));
        showToast("Saved sticky note contents to SimpleText.");
    } else if (lx >= 114 && lx <= 214) {
        // Don't Save -> discard and close sticky note!
        if (const auto* sw = findWindowById(targetWinId)) {
            int noteId = sw->stickyNoteId;
            closeWindow(targetWinId);
            if (stickyNotes_.size() > 1) {
                stickyNotes_.erase(std::remove_if(stickyNotes_.begin(), stickyNotes_.end(),
                    [noteId](const StickyNote& n) { return n.id == noteId; }), stickyNotes_.end());
            } else if (!stickyNotes_.empty()) {
                stickyNotes_[0].text.clear();
                stickyNotes_[0].cursor = stickyNotes_[0].selAnchor = 0;
            }
        }
        pendingCloseStickyWinId_ = -1;
        closeWindow(w.id);
        showToast("Closed sticky note.");
    } else if (lx >= width - 96 && lx <= width - 14) {
        // Cancel -> keep note open
        pendingCloseStickyWinId_ = -1;
        closeWindow(w.id);
    }
}


// --- lines 15517..15794 ---
std::string MacDesktop::cdCurrentTrackTitle() const {
    static const char* kTitles[5] = {
        "Classic Mac Theme",
        "Platinum Breeze",
        "PowerPC Pulse",
        "System 7 Chime",
        "Pixel Horizon"
    };
    int idx = std::clamp(cdTrackIdx_, 0, 4);
    return kTitles[idx];
}

void MacDesktop::playAudioCDNote(int trackIdx, int stepIdx) {
    auto* aud = tb_.audio();
    if (!aud || cdVolume_ <= 0) return;

    // Clean-room retro chiptune/ambient melodies (Hz; 0 = brief rest)
    static const float kTracks[5][16] = {
        // Track 1: Classic Mac Theme (warm C-major arpeggio)
        {523.25f, 659.25f, 783.99f, 1046.50f, 783.99f, 659.25f, 587.33f, 783.99f,
         440.00f, 523.25f, 659.25f, 880.00f,  783.99f, 659.25f, 523.25f, 0.0f},
        // Track 2: Platinum Breeze (calm pentatonic ambient)
        {392.00f, 440.00f, 523.25f, 0.0f, 587.33f, 659.25f, 523.25f, 0.0f,
         783.99f, 659.25f, 587.33f, 523.25f, 440.00f, 392.00f, 440.00f, 0.0f},
        // Track 3: PowerPC Pulse (upbeat 1995 synth groove)
        {329.63f, 329.63f, 440.00f, 493.88f, 523.25f, 493.88f, 440.00f, 392.00f,
         349.23f, 440.00f, 523.25f, 659.25f, 587.33f, 523.25f, 493.88f, 392.00f},
        // Track 4: System 7 Chime (ethereal F-major 9th progression)
        {349.23f, 440.00f, 523.25f, 659.25f, 783.99f, 0.0f, 698.46f, 523.25f,
         392.00f, 493.88f, 587.33f, 783.99f, 659.25f, 523.25f, 349.23f, 0.0f},
        // Track 5: Pixel Horizon (lively retro adventure theme)
        {587.33f, 659.25f, 739.99f, 880.00f, 739.99f, 659.25f, 587.33f, 440.00f,
         493.88f, 587.33f, 739.99f, 987.77f, 880.00f, 739.99f, 659.25f, 587.33f}
    };
    int t = std::clamp(trackIdx, 0, 4);
    float freq = kTracks[t][stepIdx & 15];
    if (freq > 0.0f) {
        float gain = (static_cast<float>(cdVolume_) / 7.0f) * 0.16f;
        aud->playTone(freq, 0.16f, gain);
    }
}

void MacDesktop::tickAudioCDPlayer() {
    if (!cdPlaying_ || cdPaused_ || !cdDiscInserted_) return;
    static const int kTrackSecs[5] = {36, 42, 32, 40, 38};

    if ((cdElapsedTicks_ % 12) == 0) {
        playAudioCDNote(cdTrackIdx_, cdNoteStep_++);
    }
    cdElapsedTicks_++;
    int maxTicks = kTrackSecs[std::clamp(cdTrackIdx_, 0, 4)] * 60;
    if (cdElapsedTicks_ >= maxTicks) {
        cdElapsedTicks_ = 0;
        cdNoteStep_ = 0;
        if (cdShuffle_) {
            cdTrackIdx_ = (cdTrackIdx_ + 2 + static_cast<int>(frameCount_ % 3)) % 5;
        } else if (cdTrackIdx_ + 1 < 5) {
            cdTrackIdx_++;
        } else if (cdRepeat_) {
            cdTrackIdx_ = 0;
        } else {
            cdPlaying_ = false;
        }
        dirty_ = true;
    } else if ((cdElapsedTicks_ % 30) == 0) {
        for (const auto& w : windows_) {
            if (w.kind == DeskWinKind::AudioCDPlayer && w.visible && !w.shaded) {
                dirty_ = true;
                break;
            }
        }
    }
}

void MacDesktop::renderAudioCDPlayer(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    // Brushed Mac OS 7.5.5 Platinum AudioCD chassis
    MacRect bg = {0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)};
    if (qd_.colorMode()) qd_.fillRectRGB(bg, {214, 218, 230});
    else qd_.fillRect(bg, QuickDraw::PAT_LTGRAY);

    // Iconic dark teal LCD screen (x=10..206, y=10..68)
    MacRect lcd = {10, 10, 68, 206};
    if (qd_.colorMode()) qd_.fillRectRGB(lcd, {30, 58, 50});
    else qd_.fillRect(lcd, QuickDraw::PAT_BLACK);
    qd_.frameRect(lcd);
    if (qd_.colorMode()) {
        qd_.setForeColor({54, 96, 82});
        qd_.frameRect({11, 11, 67, 205});
        qd_.setForeColor({0, 0, 0});
    }

    // LCD readout in bright sage-green phosphor (or inverted white in 1-bit Mono)
    RGBColor lcdText = {152, 242, 186};
    if (qd_.colorMode()) {
        qd_.setForeColor(lcdText);
        qd_.state().txMode = srcOr;
    } else {
        qd_.state().txMode = srcBic;
    }

    int sec = cdElapsedTicks_ / 60;
    char trkBuf[48];
    if (!cdDiscInserted_) {
        std::snprintf(trkBuf, sizeof(trkBuf), "NO DISC   --:--");
    } else {
        std::snprintf(trkBuf, sizeof(trkBuf), "TRK %02d   %02d:%02d",
                      cdTrackIdx_ + 1, sec / 60, sec % 60);
    }
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(18, 29, trkBuf);

    qd_.state().txFont = FONT_GENEVA;
    std::string modeStr = !cdDiscInserted_ ? "EJECTED"
                        : (cdPlaying_ ? (cdPaused_ ? "PAUSE" : "PLAY") : "STOP");
    if (cdShuffle_) modeStr += "  SHUF";
    if (cdRepeat_)  modeStr += "  RPT";
    qd_.drawStringAt(18, 44, modeStr);
    qd_.drawStringAt(18, 59, cdDiscInserted_ ? cdCurrentTrackTitle() : "Insert Audio CD");

    // Mini 5-bar animated audio level meter on right edge of LCD when playing
    for (int b = 0; b < 5; ++b) {
        int barH = (cdPlaying_ && !cdPaused_ && cdDiscInserted_)
            ? (4 + static_cast<int>(((frameCount_ / 3 + static_cast<uint32_t>(b) * 7u) % 5u)) * 5)
            : 2;
        MacRect br = {static_cast<int16_t>(62 - barH), static_cast<int16_t>(168 + b * 6),
                      62, static_cast<int16_t>(172 + b * 6)};
        if (qd_.colorMode()) qd_.fillRectRGB(br, (b >= 4 && barH > 18) ? RGBColor{242, 188, 72} : lcdText);
        else qd_.fillRect(br, QuickDraw::PAT_WHITE);
    }
    qd_.setForeColor({0, 0, 0});
    qd_.state().txMode = srcOr;

    // Transport buttons cluster (right of LCD)
    auto drawCdBtn = [&](int x0, int y0, int x1, int y1, const char* lbl, bool activeBtn) {
        MacRect br = {static_cast<int16_t>(y0), static_cast<int16_t>(x0),
                      static_cast<int16_t>(y1), static_cast<int16_t>(x1)};
        if (qd_.colorMode()) {
            qd_.fillRectRGB(br, activeBtn ? RGBColor{168, 206, 248} : RGBColor{236, 238, 246});
        } else {
            qd_.fillRect(br, activeBtn ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        }
        qd_.frameRect(br);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = (!qd_.colorMode() && activeBtn) ? srcBic : srcOr;
        qd_.drawCenteredString(br, lbl);
        qd_.state().txMode = srcOr;
    };

    drawCdBtn(214, 10, 258, 36, (cdPlaying_ && !cdPaused_) ? "||" : ">", cdPlaying_ && !cdPaused_);
    drawCdBtn(262, 10, 306, 36, "Stop", false);
    drawCdBtn(214, 40, 258, 66, "|<<",  false);
    drawCdBtn(262, 40, 306, 66, ">>|",  false);

    // Options row: Shuffle, Repeat, Eject, Volume (- / bar / +)
    drawCdBtn(10,  74,  72, 94, "Shuffle", cdShuffle_);
    drawCdBtn(78,  74, 138, 94, "Repeat",  cdRepeat_);
    drawCdBtn(144, 74, 206, 94, cdDiscInserted_ ? "Eject ^" : "Load CD", !cdDiscInserted_);

    drawCdBtn(214, 74, 232, 94, "-", false);
    MacRect volBar = {78, 236, 90, 284};
    qd_.fillRect(volBar, QuickDraw::PAT_WHITE);
    qd_.frameRect(volBar);
    int vf = (cdVolume_ * (volBar.width() - 2)) / 7;
    if (vf > 0) {
        MacRect vfill = {79, 237, 89, static_cast<int16_t>(237 + vf)};
        if (qd_.colorMode()) qd_.fillRectRGB(vfill, {54, 146, 112});
        else qd_.fillRect(vfill, QuickDraw::PAT_BLACK);
    }
    drawCdBtn(288, 74, 306, 94, "+", false);

    // Track selector strip (Tracks 1..5)
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(12, 112, "Audio CD Tracks:");
    for (int t = 0; t < 5; ++t) {
        int tx0 = 10 + t * 59;
        char lbl[16];
        std::snprintf(lbl, sizeof(lbl), "Trk %d", t + 1);
        drawCdBtn(tx0, 118, tx0 + 55, 142, lbl, cdDiscInserted_ && cdTrackIdx_ == t);
    }
}

void MacDesktop::handleAudioCDPlayerClick(const DeskWindow& w, int lx, int ly) {
    (void)w;
    // Play / Pause (214..258, 10..36)
    if (lx >= 214 && lx <= 258 && ly >= 10 && ly <= 36) {
        if (!cdDiscInserted_) {
            showToast("No Audio CD inserted. Click 'Load CD' first.");
            return;
        }
        if (!cdPlaying_) {
            cdPlaying_ = true;
            cdPaused_ = false;
            cdNoteStep_ = 0;
            playAudioCDNote(cdTrackIdx_, cdNoteStep_++);
            showToast("AppleCD Playing: " + cdCurrentTrackTitle());
        } else {
            cdPaused_ = !cdPaused_;
            showToast(cdPaused_ ? "AppleCD Paused." : ("AppleCD Resumed: " + cdCurrentTrackTitle()));
        }
        return;
    }
    // Stop (262..306, 10..36)
    if (lx >= 262 && lx <= 306 && ly >= 10 && ly <= 36) {
        cdPlaying_ = false;
        cdPaused_ = false;
        cdElapsedTicks_ = 0;
        cdNoteStep_ = 0;
        showToast("AppleCD Stopped.");
        return;
    }
    // Prev Track (214..258, 40..66)
    if (lx >= 214 && lx <= 258 && ly >= 40 && ly <= 66) {
        if (!cdDiscInserted_) return;
        cdTrackIdx_ = (cdTrackIdx_ + 4) % 5;
        cdElapsedTicks_ = 0;
        cdNoteStep_ = 0;
        if (cdPlaying_ && !cdPaused_) playAudioCDNote(cdTrackIdx_, cdNoteStep_++);
        return;
    }
    // Next Track (262..306, 40..66)
    if (lx >= 262 && lx <= 306 && ly >= 40 && ly <= 66) {
        if (!cdDiscInserted_) return;
        cdTrackIdx_ = (cdTrackIdx_ + 1) % 5;
        cdElapsedTicks_ = 0;
        cdNoteStep_ = 0;
        if (cdPlaying_ && !cdPaused_) playAudioCDNote(cdTrackIdx_, cdNoteStep_++);
        return;
    }
    // Shuffle / Repeat / Eject / Volume (y = 74..94)
    if (ly >= 74 && ly <= 94) {
        if (lx >= 10 && lx <= 72) {
            cdShuffle_ = !cdShuffle_;
            showToast(cdShuffle_ ? "AppleCD Shuffle ON." : "AppleCD Shuffle OFF.");
        } else if (lx >= 78 && lx <= 138) {
            cdRepeat_ = !cdRepeat_;
            showToast(cdRepeat_ ? "AppleCD Repeat ON." : "AppleCD Repeat OFF.");
        } else if (lx >= 144 && lx <= 206) {
            cdDiscInserted_ = !cdDiscInserted_;
            if (!cdDiscInserted_) {
                cdPlaying_ = false;
                cdPaused_ = false;
                cdElapsedTicks_ = 0;
                showToast("Audio CD ejected.");
            } else {
                showToast("Classic Mac Audio CD inserted (5 tracks).");
            }
        } else if (lx >= 214 && lx <= 232) {
            cdVolume_ = std::max(0, cdVolume_ - 1);
        } else if (lx >= 288 && lx <= 306) {
            cdVolume_ = std::min(7, cdVolume_ + 1);
        }
        return;
    }
    // Track quick buttons 1..5 (y = 118..142)
    if (ly >= 118 && ly <= 142 && cdDiscInserted_) {
        for (int t = 0; t < 5; ++t) {
            int tx0 = 10 + t * 59;
            if (lx >= tx0 && lx <= tx0 + 55) {
                cdTrackIdx_ = t;
                cdElapsedTicks_ = 0;
                cdNoteStep_ = 0;
                cdPlaying_ = true;
                cdPaused_ = false;
                playAudioCDNote(cdTrackIdx_, cdNoteStep_++);
                return;
            }
        }
    }
}

// =========================================================================
// Special -> Eject (Cmd+E) & Erase Disk...
// =========================================================================


// --- lines 16094..16597 ---
static RGBColor jigsawArtColor(int picIdx, int u, int v) {
    // Procedural 180x180 clean-room artwork for Classic Mac OS 7.5.5 Jigsaw Puzzle
    if (picIdx == 0) {
        // Classic World Map (Iconic Mac OS 7.5 Jigsaw Puzzle default!)
        RGBColor ocean = ((u % 30 == 0) || (v % 30 == 0)) ? RGBColor{52, 128, 186} : RGBColor{66, 152, 212};
        auto inEllipse = [&](int cx, int cy, int rx, int ry) {
            int dx = u - cx, dy = v - cy;
            return (dx * dx * ry * ry + dy * dy * rx * rx) <= (rx * rx * ry * ry);
        };
        bool land = inEllipse(42, 62, 26, 22)   // North America
                 || inEllipse(58, 122, 16, 30)  // South America
                 || inEllipse(66, 30, 12, 8)    // Greenland
                 || inEllipse(104, 52, 18, 14)  // Europe
                 || inEllipse(106, 102, 20, 28) // Africa
                 || inEllipse(142, 64, 30, 22)  // Asia
                 || inEllipse(152, 134, 16, 12);// Australia
        if (land) {
            return ((u + v) & 4) ? RGBColor{84, 178, 86} : RGBColor{104, 196, 98};
        }
        return ocean;
    }
    if (picIdx == 1) {
        // Rainbow Macintosh
        static const RGBColor kStripes[6] = {
            {96, 186, 68}, {248, 204, 38}, {244, 128, 36},
            {224, 54, 54}, {152, 68, 182}, {52, 132, 220}
        };
        RGBColor bg = kStripes[std::clamp(v / 30, 0, 5)];
        // Centered beige Macintosh Plus silhouette (u=52..128, v=34..146)
        if (u >= 52 && u <= 128 && v >= 34 && v <= 146) {
            if (u == 52 || u == 128 || v == 34 || v == 146) return {32, 32, 36};
            if (u >= 64 && u <= 116 && v >= 46 && v <= 96) {
                if (u == 64 || u == 116 || v == 46 || v == 96) return {32, 32, 36};
                // Happy Mac smile inside screen!
                if ((v >= 60 && v <= 66 && ((u >= 78 && u <= 82) || (u >= 98 && u <= 102))) ||
                    (v >= 78 && v <= 82 && u >= 80 && u <= 100)) {
                    return {24, 36, 62};
                }
                return {196, 222, 246};
            }
            if (v >= 112 && v <= 116 && u >= 92 && u <= 116) return {42, 42, 48}; // Floppy slot
            return {236, 228, 204}; // Warm Platinum beige
        }
        return bg;
    }
    // Pic 2: Geometric Sunset over mountains & lake
    if (v < 110) {
        int dx = u - 90, dy = v - 82;
        if (dx * dx + dy * dy <= 28 * 28) return {254, 214, 72}; // Golden sun
        if (v < 36) return {44, 48, 118};
        if (v < 72) return {146, 56, 134};
        return {234, 114, 64};
    }
    // Mountain peaks along horizon (v = 84..128)
    int m1 = 118 - std::max(0, 38 - std::abs(u - 48));
    int m2 = 118 - std::max(0, 44 - std::abs(u - 134));
    if (v >= std::min(m1, m2) && v <= 124) return {64, 44, 96};
    // Checkered lake reflection
    return (((u / 12) + (v / 8)) & 1) ? RGBColor{48, 84, 152} : RGBColor{84, 128, 194};
}

int MacDesktop::jigsawPlacedCount() const {
    int n = 0;
    for (const auto& p : jigsawPieces_) {
        if (p.placed) n++;
    }
    return n;
}

void MacDesktop::initJigsawPuzzle(int gridSize, int picIdx) {
    jigsawGrid_ = std::clamp(gridSize, 2, 4);
    jigsawPic_ = ((picIdx % 3) + 3) % 3;
    jigsawPieces_.clear();
    int total = jigsawGrid_ * jigsawGrid_;
    jigsawPieces_.reserve(static_cast<size_t>(total));
    jigsawDragPieceIdx_ = -1;
    jigsawSolved_ = false;

    int cell = 180 / jigsawGrid_;
    int idx = 0;
    for (int r = 0; r < jigsawGrid_; ++r) {
        for (int c = 0; c < jigsawGrid_; ++c) {
            JigsawPiece p;
            p.id = idx;
            p.targetRow = r;
            p.targetCol = c;
            // Deterministic scatter in right-side staging area (x=204..352, y=56..232)
            int s = (idx * 5 + 3) % total;
            int sc = s % std::max(2, jigsawGrid_ - 1);
            int sr = s / std::max(2, jigsawGrid_ - 1);
            p.x = std::clamp(206 + sc * std::max(24, (144 - cell) / std::max(1, jigsawGrid_ - 1)) + ((idx & 1) ? 8 : 0),
                             202, std::max(202, 356 - cell));
            p.y = std::clamp(58 + sr * std::max(22, (176 - cell) / std::max(1, total / 2)) + ((idx & 2) ? 6 : 0),
                             56, std::max(56, 236 - cell));
            p.placed = false;
            jigsawPieces_.push_back(p);
            idx++;
        }
    }
    dirty_ = true;
}

void MacDesktop::solveJigsawPuzzle() {
    int cell = 180 / std::max(2, jigsawGrid_);
    for (auto& p : jigsawPieces_) {
        p.x = 12 + p.targetCol * cell;
        p.y = 56 + p.targetRow * cell;
        p.placed = true;
    }
    jigsawDragPieceIdx_ = -1;
    jigsawSolved_ = true;
    if (auto* aud = tb_.audio()) aud->playStartupChime();
    showToast("Jigsaw Puzzle solved!");
    dirty_ = true;
}

void MacDesktop::renderJigsawPuzzle(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {222, 226, 238});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Top control strip (y = 0..48)
    auto drawBtn = [&](int x0, int y0, int x1, int y1, const char* lbl, bool activeBtn) {
        MacRect br = {static_cast<int16_t>(y0), static_cast<int16_t>(x0),
                      static_cast<int16_t>(y1), static_cast<int16_t>(x1)};
        if (qd_.colorMode()) {
            qd_.fillRectRGB(br, activeBtn ? RGBColor{172, 206, 248} : RGBColor{244, 246, 252});
        } else {
            qd_.fillRect(br, activeBtn ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        }
        qd_.frameRect(br);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = (!qd_.colorMode() && activeBtn) ? srcBic : srcOr;
        qd_.drawCenteredString(br, lbl);
        qd_.state().txMode = srcOr;
    };

    drawBtn(8,   4, 44,  22, "2x2", jigsawGrid_ == 2);
    drawBtn(48,  4, 84,  22, "3x3", jigsawGrid_ == 3);
    drawBtn(88,  4, 124, 22, "4x4", jigsawGrid_ == 4);
    drawBtn(138, 4, 222, 22, "New Puzzle", false);
    drawBtn(228, 4, 286, 22, "Solve", false);

    char cntBuf[24];
    std::snprintf(cntBuf, sizeof(cntBuf), "%d/%d", jigsawPlacedCount(), static_cast<int>(jigsawPieces_.size()));
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(300, 17, cntBuf);

    drawBtn(8,   26, 100, 44, "World Map",   jigsawPic_ == 0);
    drawBtn(106, 26, 210, 44, "Rainbow Mac", jigsawPic_ == 1);
    drawBtn(216, 26, 294, 44, "Sunset",      jigsawPic_ == 2);

    // Recessed puzzle board (12, 56, 192, 236)
    MacRect board = {56, 12, 236, 192};
    if (qd_.colorMode()) qd_.fillRectRGB(board, {194, 198, 214});
    else qd_.fillRect(board, QuickDraw::PAT_LTGRAY);
    qd_.frameRect(board);

    int cell = 180 / std::max(2, jigsawGrid_);
    if (qd_.colorMode()) qd_.setForeColor({158, 164, 184});
    for (int i = 1; i < jigsawGrid_; ++i) {
        qd_.moveTo(static_cast<int16_t>(12 + i * cell), 56);
        qd_.lineTo(static_cast<int16_t>(12 + i * cell), 236);
        qd_.moveTo(12, static_cast<int16_t>(56 + i * cell));
        qd_.lineTo(192, static_cast<int16_t>(56 + i * cell));
    }
    qd_.setForeColor({0, 0, 0});

    // Right staging tray outline
    MacRect tray = {56, 200, 236, static_cast<int16_t>(width - 10)};
    if (qd_.colorMode()) qd_.fillRectRGB(tray, {236, 238, 246});
    else qd_.fillRect(tray, QuickDraw::PAT_WHITE);
    qd_.frameRect(tray);

    auto drawPiece = [&](const JigsawPiece& p) {
        int u0 = p.targetCol * cell;
        int v0 = p.targetRow * cell;
        int step = 3; // Crisp 3x3 pixel blocks for snappy software rendering
        for (int dy = 0; dy < cell; dy += step) {
            int bh = std::min(step, cell - dy);
            for (int dx = 0; dx < cell; dx += step) {
                int bw = std::min(step, cell - dx);
                RGBColor c = jigsawArtColor(jigsawPic_, u0 + dx, v0 + dy);
                MacRect pr = {static_cast<int16_t>(p.y + dy), static_cast<int16_t>(p.x + dx),
                              static_cast<int16_t>(p.y + dy + bh), static_cast<int16_t>(p.x + dx + bw)};
                if (qd_.colorMode()) qd_.fillRectRGB(pr, c);
                else qd_.fillRect(pr, ((c.r + c.g + c.b) < 380) ? QuickDraw::PAT_GRAY : QuickDraw::PAT_WHITE);
            }
        }
        // Interlocking jigsaw tab knobs on right/bottom interior edges!
        int tabR = std::max(4, cell / 7);
        if (p.targetCol + 1 < jigsawGrid_ && ((p.targetRow + p.targetCol) & 1) == 0) {
            MacRect knob = {static_cast<int16_t>(p.y + cell / 2 - tabR), static_cast<int16_t>(p.x + cell - 1),
                            static_cast<int16_t>(p.y + cell / 2 + tabR), static_cast<int16_t>(p.x + cell + tabR)};
            RGBColor kc = jigsawArtColor(jigsawPic_, std::min(179, u0 + cell - 2), v0 + cell / 2);
            if (qd_.colorMode()) qd_.fillRectRGB(knob, kc);
            else qd_.fillRect(knob, QuickDraw::PAT_WHITE);
            qd_.frameRect(knob);
        }
        if (p.targetRow + 1 < jigsawGrid_ && ((p.targetRow + p.targetCol) & 1) == 1) {
            MacRect knob = {static_cast<int16_t>(p.y + cell - 1), static_cast<int16_t>(p.x + cell / 2 - tabR),
                            static_cast<int16_t>(p.y + cell + tabR), static_cast<int16_t>(p.x + cell / 2 + tabR)};
            RGBColor kc = jigsawArtColor(jigsawPic_, u0 + cell / 2, std::min(179, v0 + cell - 2));
            if (qd_.colorMode()) qd_.fillRectRGB(knob, kc);
            else qd_.fillRect(knob, QuickDraw::PAT_WHITE);
            qd_.frameRect(knob);
        }
        qd_.frameRect({static_cast<int16_t>(p.y), static_cast<int16_t>(p.x),
                       static_cast<int16_t>(p.y + cell), static_cast<int16_t>(p.x + cell)});
    };

    // Draw placed pieces first, then unplaced pieces on top!
    for (const auto& p : jigsawPieces_) {
        if (p.placed) drawPiece(p);
    }
    for (const auto& p : jigsawPieces_) {
        if (!p.placed) drawPiece(p);
    }

    // Bottom status banner
    MacRect footer = {244, 12, static_cast<int16_t>(height - 8), static_cast<int16_t>(width - 10)};
    if (jigsawSolved_) {
        if (qd_.colorMode()) qd_.fillRectRGB(footer, {196, 240, 206});
        else qd_.fillRect(footer, QuickDraw::PAT_WHITE);
        qd_.frameRect(footer);
        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawCenteredString(footer, "Puzzle Complete! Click 'New Puzzle' to play again.");
    } else {
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(14, static_cast<int16_t>(height - 16),
                         "Drag pieces onto the left board - pieces snap into place!");
    }
}

void MacDesktop::handleJigsawPuzzleDown(const DeskWindow& w, int lx, int ly) {
    (void)w;
    // Row 1 buttons (y = 4..22)
    if (ly >= 4 && ly <= 22) {
        if (lx >= 8 && lx <= 44)   { initJigsawPuzzle(2, jigsawPic_); return; }
        if (lx >= 48 && lx <= 84)  { initJigsawPuzzle(3, jigsawPic_); return; }
        if (lx >= 88 && lx <= 124) { initJigsawPuzzle(4, jigsawPic_); return; }
        if (lx >= 138 && lx <= 222){ initJigsawPuzzle(jigsawGrid_, jigsawPic_); return; }
        if (lx >= 228 && lx <= 286){ solveJigsawPuzzle(); return; }
        return;
    }
    // Row 2 picture presets (y = 26..44)
    if (ly >= 26 && ly <= 44) {
        if (lx >= 8 && lx <= 100)   { initJigsawPuzzle(jigsawGrid_, 0); return; }
        if (lx >= 106 && lx <= 210) { initJigsawPuzzle(jigsawGrid_, 1); return; }
        if (lx >= 216 && lx <= 294) { initJigsawPuzzle(jigsawGrid_, 2); return; }
        return;
    }

    // Hit-test unplaced pieces top-to-bottom
    int cell = 180 / std::max(2, jigsawGrid_);
    for (int i = static_cast<int>(jigsawPieces_.size()) - 1; i >= 0; --i) {
        const auto& p = jigsawPieces_[static_cast<size_t>(i)];
        if (p.placed) continue;
        if (lx >= p.x && lx <= p.x + cell && ly >= p.y && ly <= p.y + cell) {
            JigsawPiece picked = p;
            jigsawPieces_.erase(jigsawPieces_.begin() + i);
            jigsawPieces_.push_back(picked);
            jigsawDragPieceIdx_ = static_cast<int>(jigsawPieces_.size()) - 1;
            jigsawDragOffX_ = lx - picked.x;
            jigsawDragOffY_ = ly - picked.y;
            return;
        }
    }
}

void MacDesktop::handleJigsawPuzzleDrag(const DeskWindow& w, int lx, int ly) {
    if (jigsawDragPieceIdx_ < 0 || jigsawDragPieceIdx_ >= static_cast<int>(jigsawPieces_.size())) return;
    int cell = 180 / std::max(2, jigsawGrid_);
    auto& p = jigsawPieces_[static_cast<size_t>(jigsawDragPieceIdx_)];
    p.x = std::clamp(lx - jigsawDragOffX_, 4, std::max(4, w.rect.width() - cell - 6));
    p.y = std::clamp(ly - jigsawDragOffY_, 50, std::max(50, w.rect.height() - cell - 24));
}

void MacDesktop::handleJigsawPuzzleUp(const DeskWindow& w, int lx, int ly) {
    (void)w; (void)lx; (void)ly;
    if (jigsawDragPieceIdx_ < 0 || jigsawDragPieceIdx_ >= static_cast<int>(jigsawPieces_.size())) return;
    int cell = 180 / std::max(2, jigsawGrid_);
    auto& p = jigsawPieces_[static_cast<size_t>(jigsawDragPieceIdx_)];
    int targetX = 12 + p.targetCol * cell;
    int targetY = 56 + p.targetRow * cell;
    if (std::abs(p.x - targetX) <= 24 && std::abs(p.y - targetY) <= 24) {
        p.x = targetX;
        p.y = targetY;
        p.placed = true;
        if (auto* aud = tb_.audio()) aud->playTone(880.0f, 0.08f, 0.14f);
        if (jigsawPlacedCount() == static_cast<int>(jigsawPieces_.size())) {
            jigsawSolved_ = true;
            if (auto* aud = tb_.audio()) aud->playStartupChime();
            showToast("Jigsaw Puzzle complete!");
        }
    }
    jigsawDragPieceIdx_ = -1;
}

// =========================================================================
// Mac OS 7.5.5 1-Click Floating Launcher Palette
// =========================================================================

struct LauncherTileSpec {
    const char* label;
    const char* action;
    int iconKind; // 0=App, 1=Paint, 2=Doc, 3=PPC/68k, 4=Folder, 5=HD
};

static std::vector<LauncherTileSpec> launcherTilesForTab(int tab) {
    std::vector<LauncherTileSpec> out;
    out.reserve(6);
    if (tab == 0) { // Applications
        out.push_back({"MacWeb 7.5",     "web_os",       0});
        out.push_back({"SimpleText",     "teachtext",    2});
        out.push_back({"MacPaint",       "macpaint",     1});
        out.push_back({"Stickies",       "stickies",     2});
        out.push_back({"AppleCD Player", "cdplayer",     0});
        out.push_back({"Jigsaw Puzzle",  "jigsaw",       1});
    } else if (tab == 1) { // Internet
        out.push_back({"MacWeb 7.5",     "web_os",       0});
        out.push_back({"MacWeb (PPC)",   "ppc:browser",  3});
        out.push_back({"MacWeb (68k)",   "68k:browser",  3});
        out.push_back({"Chooser",        "chooser",      0});
    } else if (tab == 2) { // PowerPC
        out.push_back({"Graphing Calc",  "ppc:graphcalc",  3});
        out.push_back({"Mandelbrot",     "ppc:mandelbrot", 3});
        out.push_back({"QuickDraw PPC",  "ppc:quickdraw",  3});
        out.push_back({"MacWeb (PPC)",   "ppc:browser",    3});
        out.push_back({"Raytracer",      "ppc:raytrace",   3});
        out.push_back({"Synth (PPC)",    "ppc:synth",      3});
        out.push_back({"Life (PPC)",     "ppc:life",       3});
        out.push_back({"3D Solid (PPC)", "ppc:cube3d",     3});
        out.push_back({"Plasma & Fire",  "ppc:plasma",     3});
        out.push_back({"Particles",      "ppc:particles",  3});
        out.push_back({"3D Maze (PPC)",  "ppc:maze3d",     3});
        out.push_back({"Brick Breaker",  "ppc:breakout",   3});
        out.push_back({"Falling Blocks", "ppc:blocks",     3});
        out.push_back({"Space Rocks",    "ppc:asteroids",  3});
        out.push_back({"Reversi AI",     "ppc:reversi",    3});
        out.push_back({"Neon Snake",     "ppc:snake",      3});
    } else { // Utilities
        out.push_back({"Control Panels", "controlpanel", 0});
        out.push_back({"Extensions Mgr", "extmgr",       0});
        out.push_back({"Find File",      "findfile",     0});
        out.push_back({"System Folder",  "sysfolder",    4});
        out.push_back({"Calculator",     "calculator",   0});
        out.push_back({"Disk First Aid", "diskfirstaid", 0});
        out.push_back({"Map",            "map",          0});
        out.push_back({"Script Editor",  "scripteditor", 2});
        out.push_back({"System Profiler","sysprofiler",  0});
    }
    return out;
}

void MacDesktop::renderLauncher(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    // Classic Mac OS 7.5.5 Launcher brushed Platinum background
    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {212, 216, 228});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_LTGRAY);

    // Top Category Tabs bar (y = 6..28)
    static const char* kCatNames[4] = {"Applications", "Internet", "PowerPC", "Utilities"};
    int catW = (width - 20) / 4;
    for (int t = 0; t < 4; ++t) {
        int x0 = 8 + t * (catW + 1);
        MacRect cr = {6, static_cast<int16_t>(x0), 28, static_cast<int16_t>(x0 + catW - 2)};
        bool sel = (launcherTab_ == t);
        if (qd_.colorMode()) {
            qd_.fillRectRGB(cr, sel ? RGBColor{66, 114, 206} : RGBColor{236, 238, 246});
        } else {
            qd_.fillRect(cr, sel ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        }
        qd_.frameRoundRect(cr, 6, 6);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = sel ? srcBic : srcOr;
        qd_.drawCenteredString(cr, kCatNames[t]);
        qd_.state().txMode = srcOr;
    }

    // Recessed tile bay (y = 34..height-10)
    MacRect bay = {34, 8, static_cast<int16_t>(height - 8), static_cast<int16_t>(width - 8)};
    if (qd_.colorMode()) qd_.fillRectRGB(bay, {236, 238, 246});
    else qd_.fillRect(bay, QuickDraw::PAT_WHITE);
    qd_.frameRect(bay);

    auto tiles = launcherTilesForTab(launcherTab_);
    const int cols = 3;
    const int startX = 16;
    const int stepX = 114;
    const int tileW = 106;
    for (size_t i = 0; i < tiles.size(); ++i) {
        int col = static_cast<int>(i % cols);
        int row = static_cast<int>(i / cols);
        int tx = startX + col * stepX;
        int ty = 44 + row * 86;
        MacRect tr = {static_cast<int16_t>(ty), static_cast<int16_t>(tx),
                      static_cast<int16_t>(ty + 78), static_cast<int16_t>(tx + tileW)};
        if (qd_.colorMode()) qd_.fillRectRGB(tr, {246, 248, 254});
        else qd_.fillRect(tr, QuickDraw::PAT_WHITE);
        qd_.frameRoundRect(tr, 8, 8);

        int ik = tiles[i].iconKind;
        const char* const* art = (ik == 4) ? colorArtFolder()
                               : (ik == 3) ? colorArt68kChip()
                               : (ik == 1) ? colorArtPaintApp()
                               : (ik == 2) ? colorArtDocument()
                               : colorArtAppDiamond();
        const Icon32& bmp = (ik == 4) ? iconFolder()
                          : (ik == 3) ? icon68kChip()
                          : (ik == 1) ? iconPaintApp()
                          : (ik == 2) ? iconDocument()
                          : iconAppDiamond();
        if (qd_.colorMode()) qd_.drawColorIcon32(art, tx + 37, ty + 10);
        else qd_.drawIcon32(bmp.img, bmp.mask, tx + 37, ty + 10);

        qd_.state().txFont = FONT_GENEVA;
        qd_.drawCenteredString({static_cast<int16_t>(ty + 48), static_cast<int16_t>(tx + 2),
                                static_cast<int16_t>(ty + 72), static_cast<int16_t>(tx + tileW - 2)},
                               tiles[i].label);
    }
}

void MacDesktop::handleLauncherClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    if (ly >= 6 && ly <= 28) {
        int catW = (width - 20) / 4;
        for (int t = 0; t < 4; ++t) {
            int x0 = 8 + t * (catW + 1);
            if (lx >= x0 && lx <= x0 + catW - 2) {
                launcherTab_ = t;
                return;
            }
        }
        return;
    }

    auto tiles = launcherTilesForTab(launcherTab_);
    const int cols = 3;
    const int startX = 16;
    const int stepX = 114;
    const int tileW = 106;
    for (size_t i = 0; i < tiles.size(); ++i) {
        int col = static_cast<int>(i % cols);
        int row = static_cast<int>(i / cols);
        int tx = startX + col * stepX;
        int ty = 44 + row * 86;
        if (lx >= tx && lx <= tx + tileW && ly >= ty && ly <= ty + 78) {
            std::string act = tiles[i].action;
            if (act == "web_os") {
                webUrlInput_ = tb_.webEngine().currentUrl();
                openOrFocusWindow(DeskWinKind::WebBrowser, "MacWeb 7.5 (litehtml + QuickJS)", defaultRectForKind(DeskWinKind::WebBrowser));
            } else if (act == "teachtext") {
                openOrFocusWindow(DeskWinKind::TeachText, "SimpleText - " + textDocTitle_, defaultRectForKind(DeskWinKind::TeachText));
            } else if (act == "macpaint") {
                openOrFocusWindow(DeskWinKind::MacPaint, "MacPaint", {52, 66, 266, 412});
            } else if (act == "stickies") {
                openOrFocusWindow(DeskWinKind::Stickies, "Stickies", {96, 270, 244, 466});
            } else if (act == "cdplayer") {
                openOrFocusWindow(DeskWinKind::AudioCDPlayer, "AppleCD Audio Player", defaultRectForKind(DeskWinKind::AudioCDPlayer));
            } else if (act == "jigsaw") {
                openOrFocusWindow(DeskWinKind::JigsawPuzzle, "Jigsaw Puzzle", defaultRectForKind(DeskWinKind::JigsawPuzzle));
            } else if (act == "chooser") {
                openOrFocusWindow(DeskWinKind::Chooser, "Chooser", defaultRectForKind(DeskWinKind::Chooser));
            } else if (act == "controlpanel") {
                openOrFocusWindow(DeskWinKind::ControlPanel, "Control Panels", defaultRectForKind(DeskWinKind::ControlPanel));
            } else if (act == "extmgr") {
                openOrFocusWindow(DeskWinKind::ExtensionsManager, "Extensions Manager", defaultRectForKind(DeskWinKind::ExtensionsManager));
            } else if (act == "findfile") {
                openFindFile();
            } else if (act == "sysfolder") {
                openOrFocusWindow(DeskWinKind::SystemFolder, "System Folder", defaultRectForKind(DeskWinKind::SystemFolder));
            } else if (act == "calculator") {
                openOrFocusWindow(DeskWinKind::Calculator, "Calculator", defaultRectForKind(DeskWinKind::Calculator));
            } else if (act == "keycaps") {
                openOrFocusWindow(DeskWinKind::KeyCaps, "Key Caps", defaultRectForKind(DeskWinKind::KeyCaps));
            } else if (act == "diskfirstaid") {
                openOrFocusWindow(DeskWinKind::DiskFirstAid, "Disk First Aid", defaultRectForKind(DeskWinKind::DiskFirstAid));
            } else if (act == "map") {
                openOrFocusWindow(DeskWinKind::MapDA, "Map", defaultRectForKind(DeskWinKind::MapDA));
            } else if (act == "scripteditor") {
                openScriptEditor();
            } else if (act == "sysprofiler") {
                openSystemProfiler();
            } else if (act.rfind("ppc:", 0) == 0) {
                launchBuiltinPPCApp(act.substr(4));
            } else if (act.rfind("68k:", 0) == 0) {
                launchBuiltin68kApp(act.substr(4));
            }
            return;
        }
    }
}

// =========================================================================
// Embedded MacWeb 7.5 Reader Mode & Bookmarks Dropdown
// =========================================================================


// --- lines 16786..17266 ---
void MacDesktop::seedSimpleSounds() {
    simpleSounds_.clear();
    simpleSounds_.reserve(10);
    auto add = [&](const char* id, const char* name, std::initializer_list<float> notes) {
        AlertSoundEntry e;
        e.id = id;
        e.name = name;
        e.notesHz.assign(notes.begin(), notes.end());
        e.custom = false;
        simpleSounds_.push_back(std::move(e));
    };
    add("simple_beep", "Simple Beep", {750.0f});
    add("sosumi",      "Sosumi",      {587.33f, 1174.66f, 1760.0f});
    add("wild_eep",    "Wild Eep",    {620.0f, 1240.0f, 1660.0f});
    add("indigo",      "Indigo",      {392.00f, 493.88f, 587.33f, 783.99f});
    add("quack",       "Quack",       {330.0f, 495.0f, 660.0f});
    add("droplet",     "Droplet",     {880.0f, 1318.5f});
    add("chime",       "Chime",       {349.23f, 440.0f, 523.25f, 659.25f});
}

bool MacDesktop::addRecordedSoundToAlerts(const std::string& customName) {
    if (soundRecordedNotes_.empty()) {
        showToast("Record notes on the 8-key pad before adding to Alerts.");
        return false;
    }
    AlertSoundEntry e;
    e.id = "custom_" + std::to_string(customSoundSeq_);
    e.name = customName.empty() ? ("Custom Sound " + std::to_string(customSoundSeq_)) : customName;
    customSoundSeq_++;
    e.notesHz = soundRecordedNotes_;
    e.custom = true;
    simpleSounds_.push_back(std::move(e));
    simpleSoundSel_ = static_cast<int>(simpleSounds_.size()) - 1;
    alertSound_ = simpleSounds_.back().id;
    soundRecording_ = false;
    playAlertSound();
    showToast("Added '" + simpleSounds_.back().name + "' to Alert Sounds.");
    dirty_ = true;
    return true;
}

void MacDesktop::renderSimpleSound(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {226, 228, 240});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(12, 18, "Alert Sounds:");
    qd_.drawStringAt(182, 18, "Waveform Preview:");

    // Left Alert Sounds list (x=12..172, y=24..148)
    MacRect listR = {24, 12, 148, 172};
    qd_.fillRect(listR, QuickDraw::PAT_WHITE);
    qd_.frameRect(listR);
    int maxShow = 7;
    int startIdx = std::max(0, simpleSoundSel_ - maxShow + 1);
    qd_.state().txFont = FONT_GENEVA;
    for (int row = 0; row < maxShow; ++row) {
        int idx = startIdx + row;
        if (idx >= static_cast<int>(simpleSounds_.size())) break;
        const auto& s = simpleSounds_[static_cast<size_t>(idx)];
        int ry = 26 + row * 17;
        bool sel = (idx == simpleSoundSel_);
        MacRect rr = {static_cast<int16_t>(ry), 13, static_cast<int16_t>(ry + 17), 171};
        if (sel) {
            if (qd_.colorMode()) qd_.fillRectRGB(rr, {51, 102, 204});
            else qd_.fillRect(rr, QuickDraw::PAT_BLACK);
            qd_.state().txMode = srcBic;
        }
        if (s.id == alertSound_) {
            qd_.drawStringAt(16, static_cast<int16_t>(ry + 12), std::string(1, static_cast<char>(CHAR_CHECK_MARK)));
        }
        qd_.drawStringAt(28, static_cast<int16_t>(ry + 12), s.name);
        qd_.state().txMode = srcOr;
    }

    // Top-right Live Waveform Oscilloscope (x=182..372, y=24..114)
    MacRect scope = {24, 182, 114, 372};
    if (qd_.colorMode()) qd_.fillRectRGB(scope, {22, 46, 38});
    else qd_.fillRect(scope, QuickDraw::PAT_BLACK);
    qd_.frameRect(scope);

    // Center zero line
    int midY = (scope.top + scope.bottom) / 2;
    if (qd_.colorMode()) qd_.setForeColor({46, 86, 70});
    qd_.moveTo(static_cast<int16_t>(scope.left + 2), static_cast<int16_t>(midY));
    qd_.lineTo(static_cast<int16_t>(scope.right - 2), static_cast<int16_t>(midY));

    // Synthesized waveform plot from active sound's harmonic frequencies
    std::vector<float> freqs = {587.33f};
    if (soundRecording_ && !soundRecordedNotes_.empty()) {
        freqs = soundRecordedNotes_;
    } else if (simpleSoundSel_ >= 0 && simpleSoundSel_ < static_cast<int>(simpleSounds_.size())) {
        freqs = simpleSounds_[static_cast<size_t>(simpleSoundSel_)].notesHz;
    }
    if (qd_.colorMode()) qd_.setForeColor({132, 244, 172});
    int sw = scope.width() - 8;
    int prevX = scope.left + 4;
    int prevY = midY;
    for (int px = 0; px < sw; ++px) {
        float t = static_cast<float>(px) / static_cast<float>(std::max(1, sw));
        float env = std::sin(t * 3.1415926f) * (1.0f - 0.35f * t);
        float sample = 0.0f;
        for (size_t k = 0; k < std::min<size_t>(freqs.size(), 4u); ++k) {
            float cyc = (freqs[k] / 140.0f) * 6.283185f;
            sample += std::sin(t * cyc + static_cast<float>(k) * 0.7f);
        }
        sample /= static_cast<float>(std::max<size_t>(1u, std::min<size_t>(freqs.size(), 4u)));
        int gx = scope.left + 4 + px;
        int gy = std::clamp(midY - static_cast<int>(sample * env * 34.0f),
                            static_cast<int>(scope.top + 4), static_cast<int>(scope.bottom - 4));
        if (px > 0) {
            if (qd_.colorMode()) {
                qd_.moveTo(static_cast<int16_t>(prevX), static_cast<int16_t>(prevY));
                qd_.lineTo(static_cast<int16_t>(gx), static_cast<int16_t>(gy));
            } else {
                qd_.plotPixelLocal(gx, gy, QuickDraw::PAT_WHITE, patCopy);
            }
        }
        prevX = gx;
        prevY = gy;
    }
    qd_.setForeColor({0, 0, 0});

    // Right action buttons (y=122..144)
    auto drawBtn = [&](int x0, int y0, int x1, int y1, const char* lbl, bool lit, bool redLit = false) {
        MacRect br = {static_cast<int16_t>(y0), static_cast<int16_t>(x0),
                      static_cast<int16_t>(y1), static_cast<int16_t>(x1)};
        if (qd_.colorMode()) {
            qd_.fillRectRGB(br, redLit ? RGBColor{242, 136, 136}
                                       : (lit ? RGBColor{174, 208, 248} : RGBColor{244, 246, 252}));
        } else {
            qd_.fillRect(br, (lit || redLit) ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        }
        qd_.frameRoundRect(br, 6, 6);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = (!qd_.colorMode() && (lit || redLit)) ? srcBic : srcOr;
        qd_.drawCenteredString(br, lbl);
        qd_.state().txMode = srcOr;
    };
    drawBtn(182, 122, 236, 144, "Play", false);
    drawBtn(242, 122, 314, 144, "Set Alert", false);
    drawBtn(320, 122, 372, 144, "Remove", false);

    // Bottom Mini 8-Key Synth Recorder (C4..C5)
    qd_.moveTo(10, 154); qd_.lineTo(static_cast<int16_t>(width - 10), 154);
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(12, 170, "8-Key Synth Pad (C4..C5):");
    qd_.state().txFont = FONT_GENEVA;
    char recBuf[48];
    std::snprintf(recBuf, sizeof(recBuf), soundRecording_ ? "REC: %u notes" : "Buffer: %u notes",
                  static_cast<unsigned>(soundRecordedNotes_.size()));
    if (soundRecording_ && qd_.colorMode()) qd_.setForeColor({188, 32, 32});
    qd_.drawStringAt(262, 169, recBuf);
    qd_.setForeColor({0, 0, 0});

    static const char* kKeyNames[8] = {"C4", "D4", "E4", "F4", "G4", "A4", "B4", "C5"};
    for (int k = 0; k < 8; ++k) {
        int kx = 12 + k * 45;
        MacRect kr = {178, static_cast<int16_t>(kx), 232, static_cast<int16_t>(kx + 42)};
        bool flash = (soundLastKeyIdx_ == k);
        if (qd_.colorMode()) qd_.fillRectRGB(kr, flash ? RGBColor{166, 206, 250} : RGBColor{252, 252, 255});
        else qd_.fillRect(kr, flash ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        qd_.frameRect(kr);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = (!qd_.colorMode() && flash) ? srcBic : srcOr;
        qd_.drawCenteredString({212, static_cast<int16_t>(kx), 230, static_cast<int16_t>(kx + 42)}, kKeyNames[k]);
        qd_.state().txMode = srcOr;
    }

    // Recorder transport buttons (y=242..266)
    drawBtn(12,  242, 84,  266, soundRecording_ ? "Rec..." : "Record", false, soundRecording_);
    drawBtn(90,  242, 146, 266, "Stop", false);
    drawBtn(152, 242, 230, 266, "Play Rec", false);
    drawBtn(236, 242, 372, 266, "Add to Alerts", !soundRecordedNotes_.empty());
}

void MacDesktop::handleSimpleSoundClick(const DeskWindow& w, int lx, int ly) {
    (void)w;
    // Left Alert Sounds list (x=12..172, y=26..145)
    if (lx >= 12 && lx <= 172 && ly >= 26 && ly <= 145) {
        int maxShow = 7;
        int startIdx = std::max(0, simpleSoundSel_ - maxShow + 1);
        int row = (ly - 26) / 17;
        int idx = startIdx + row;
        if (idx >= 0 && idx < static_cast<int>(simpleSounds_.size())) {
            simpleSoundSel_ = idx;
            setAlertSound(simpleSounds_[static_cast<size_t>(idx)].id);
            playAlertSound();
        }
        return;
    }
    // Right action buttons (y=122..144)
    if (ly >= 122 && ly <= 144) {
        if (lx >= 182 && lx <= 236) {
            if (simpleSoundSel_ >= 0 && simpleSoundSel_ < static_cast<int>(simpleSounds_.size())) {
                std::string prev = alertSound_;
                alertSound_ = simpleSounds_[static_cast<size_t>(simpleSoundSel_)].id;
                playAlertSound();
                alertSound_ = prev;
            }
        } else if (lx >= 242 && lx <= 314) {
            if (simpleSoundSel_ >= 0 && simpleSoundSel_ < static_cast<int>(simpleSounds_.size())) {
                setAlertSound(simpleSounds_[static_cast<size_t>(simpleSoundSel_)].id);
                playAlertSound();
                showToast("Alert sound set to " + simpleSounds_[static_cast<size_t>(simpleSoundSel_)].name + ".");
            }
        } else if (lx >= 320 && lx <= 372) {
            if (simpleSoundSel_ >= 0 && simpleSoundSel_ < static_cast<int>(simpleSounds_.size()) &&
                simpleSounds_[static_cast<size_t>(simpleSoundSel_)].custom) {
                std::string rmName = simpleSounds_[static_cast<size_t>(simpleSoundSel_)].name;
                simpleSounds_.erase(simpleSounds_.begin() + simpleSoundSel_);
                simpleSoundSel_ = std::max(0, simpleSoundSel_ - 1);
                if (simpleSoundSel_ < static_cast<int>(simpleSounds_.size())) {
                    alertSound_ = simpleSounds_[static_cast<size_t>(simpleSoundSel_)].id;
                }
                showToast("Removed custom sound '" + rmName + "'.");
            } else {
                showToast("Built-in System 7.5.5 sounds cannot be removed.");
            }
        }
        return;
    }
    // 8-Key Synth Pad (y=178..232, x=12 + k*45)
    if (ly >= 178 && ly <= 232) {
        static const float kKeyFreqs[8] = {261.63f, 293.66f, 329.63f, 349.23f, 392.00f, 440.00f, 493.88f, 523.25f};
        for (int k = 0; k < 8; ++k) {
            int kx = 12 + k * 45;
            if (lx >= kx && lx <= kx + 42) {
                soundLastKeyIdx_ = k;
                soundKeyFlashTimer_ = 12;
                if (auto* aud = tb_.audio()) aud->playTone(kKeyFreqs[k], 0.16f, 0.22f);
                if (soundRecording_ && soundRecordedNotes_.size() < 16) {
                    soundRecordedNotes_.push_back(kKeyFreqs[k]);
                }
                return;
            }
        }
        return;
    }
    // Recorder transport (y=242..266)
    if (ly >= 242 && ly <= 266) {
        if (lx >= 12 && lx <= 84) {
            soundRecording_ = true;
            soundRecordedNotes_.clear();
            showToast("Recording... Tap C4..C5 synth keys!");
        } else if (lx >= 90 && lx <= 146) {
            soundRecording_ = false;
            showToast("Recording stopped (" + std::to_string(soundRecordedNotes_.size()) + " notes).");
        } else if (lx >= 152 && lx <= 230) {
            if (auto* aud = tb_.audio()) {
                for (size_t i = 0; i < std::min<size_t>(soundRecordedNotes_.size(), 8u); ++i) {
                    aud->playTone(soundRecordedNotes_[i], 0.14f, 0.20f);
                }
            }
            if (onBeep && !soundRecordedNotes_.empty()) onBeep();
        } else if (lx >= 236 && lx <= 372) {
            addRecordedSoundToAlerts();
        }
    }
}

// =========================================================================
// Mac OS 7.5.5 Disk First Aid HFS Volume Verifier & Repair Utility
// =========================================================================

void MacDesktop::runDiskFirstAid(bool repair) {
    dfaLog_.clear();
    dfaLogScroll_ = 0;

    int totalVols = 1 + static_cast<int>(mountedVolumes_.size());
    dfaSelectedVol_ = std::clamp(dfaSelectedVol_, 0, std::max(0, totalVols - 1));

    if (dfaSelectedVol_ == 0) {
        // Real recursive MacVFS catalog inspection on Macintosh HD!
        int vfsDirs = 0;
        int vfsFiles = 0;
        int vfsForks = 0;
        uint64_t totalBytes = 0;

        std::vector<int32_t> stack;
        stack.push_back(MacVFS::ROOT_DIR_ID);
        std::unordered_set<int32_t> visited;
        while (!stack.empty()) {
            int32_t dirId = stack.back();
            stack.pop_back();
            if (!visited.insert(dirId).second) continue;
            auto children = tb_.vfs().listChildren(dirId);
            for (const auto* node : children) {
                if (!node) continue;
                if (node->isDir) {
                    vfsDirs++;
                    stack.push_back(node->id);
                } else {
                    vfsFiles++;
                    if (!node->dataFork.empty()) { vfsForks++; totalBytes += node->dataFork.size(); }
                    size_t rSz = !node->resFork.empty() ? node->resFork.size() : node->resForkSizeHint;
                    if (rSz > 0) { vfsForks++; totalBytes += rSz; }
                }
            }
        }
        for (const auto& item : hdItems_) {
            if (item.isFolder) vfsDirs++;
            else { vfsFiles++; vfsForks++; totalBytes += item.sizeBytes; }
        }
        uint64_t totalKB = std::max<uint64_t>(1, (totalBytes + 1023u) / 1024u);

        dfaLog_.push_back(repair ? "Checking & Repairing \"Macintosh HD\"..." : "Verifying volume \"Macintosh HD\"...");
        dfaLog_.push_back("Checking Extents B-Tree... OK");
        dfaLog_.push_back("Checking Catalog B-Tree... OK");
        dfaLog_.push_back("Checking Catalog Hierarchy... (" + std::to_string(vfsDirs) + " folders, " +
                          std::to_string(vfsFiles) + " files, " + std::to_string(vfsForks) + " forks)");
        dfaLog_.push_back("Checking Volume Bit Map... (" + formatWithCommas(totalKB) + " KB allocated)");
        dfaLog_.push_back("Checking Volume Info & Desktop Database... OK");
        if (repair) {
            repositionDesktopIconsForScreen();
            dfaLog_.push_back("Rebuilt Desktop catalog indices & verified Master Directory Block.");
            dfaStatus_ = "Repaired OK";
            showToast("Disk First Aid: Macintosh HD repaired cleanly.");
        } else {
            dfaStatus_ = "Verified OK";
            showToast("Disk First Aid: Macintosh HD appears to be OK.");
        }
        dfaLog_.push_back("The volume \"Macintosh HD\" appears to be OK.");
    } else {
        int volIdx = dfaSelectedVol_ - 1;
        auto& mv = mountedVolumes_[static_cast<size_t>(volIdx)];
        if (repair && mv.isHostBacked) {
            std::string err;
            HostVolume::refresh(mv, err);
        }
        int dirs = 0, files = 0, forks = 0;
        uint64_t bytes = 0;
        for (const auto& f : mv.files) {
            if (f.isFolder) {
                dirs++;
            } else {
                files++;
                if (!f.dataFork.empty()) { forks++; bytes += f.dataFork.size(); }
                if (!f.resourceFork.empty()) { forks++; bytes += f.resourceFork.size(); }
            }
        }
        uint64_t kb = std::max<uint64_t>(1, (bytes + 1023u) / 1024u);

        dfaLog_.push_back((repair ? "Checking & Repairing \"" : "Verifying volume \"") + mv.name + "\"...");
        dfaLog_.push_back("Volume Format: " + mv.format + (mv.isHostBacked ? " (Host Shared Folder)" : " (HFS/MFS Image)"));
        dfaLog_.push_back("Checking Extents B-Tree... OK");
        dfaLog_.push_back("Checking Catalog B-Tree... OK");
        dfaLog_.push_back("Checking Catalog Hierarchy... (" + std::to_string(dirs) + " folders, " +
                          std::to_string(files) + " files, " + std::to_string(forks) + " forks)");
        dfaLog_.push_back("Checking Allocation Blocks... (" + formatWithCommas(kb) + " KB verified)");
        if (repair) {
            dfaLog_.push_back("Verified fork integrity & refreshed volume directory cache.");
            dfaStatus_ = "Repaired OK";
            showToast("Disk First Aid: " + mv.name + " repaired cleanly.");
        } else {
            dfaStatus_ = "Verified OK";
            showToast("Disk First Aid: " + mv.name + " appears to be OK.");
        }
        dfaLog_.push_back("The volume \"" + mv.name + "\" appears to be OK.");
    }
    dirty_ = true;
}

void MacDesktop::renderDiskFirstAid(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {226, 228, 240});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(12, 16, "Click a volume to verify or repair its HFS catalog & forks:");

    // Volume icon selection strip (x=12..width-12, y=24..88)
    MacRect volBay = {24, 12, 88, static_cast<int16_t>(width - 12)};
    qd_.fillRect(volBay, QuickDraw::PAT_WHITE);
    qd_.frameRect(volBay);

    int totalVols = 1 + static_cast<int>(mountedVolumes_.size());
    dfaSelectedVol_ = std::clamp(dfaSelectedVol_, 0, std::max(0, totalVols - 1));
    for (int i = 0; i < totalVols && i < 4; ++i) {
        int vx = 20 + i * 96;
        bool sel = (i == dfaSelectedVol_);
        std::string vname = (i == 0) ? "Macintosh HD" : mountedVolumes_[static_cast<size_t>(i - 1)].name;
        if (vname.size() > 14) vname = vname.substr(0, 13) + ".";

        MacRect card = {28, static_cast<int16_t>(vx), 84, static_cast<int16_t>(vx + 88)};
        if (sel) {
            if (qd_.colorMode()) qd_.fillRectRGB(card, {212, 226, 250});
            else qd_.fillRect(card, QuickDraw::PAT_LTGRAY);
            qd_.frameRect(card);
        }
        const char* const* art = (i == 0) ? colorArtHardDisk() : colorArtFloppy();
        const Icon32& bmp = (i == 0) ? iconHardDisk() : iconFloppy();
        if (qd_.colorMode()) qd_.drawColorIcon32(art, vx + 28, 32, sel);
        else qd_.drawIcon32(bmp.img, bmp.mask, vx + 28, 32, sel);

        qd_.state().txFont = FONT_GENEVA;
        qd_.drawCenteredString({66, static_cast<int16_t>(vx + 2), 82, static_cast<int16_t>(vx + 86)}, vname);
    }

    // Action buttons (y=96..118)
    qd_.drawButton({96, 12, 118, 106}, "Verify", true);
    qd_.drawButton({96, 114, 118, 208}, "Repair", false);
    qd_.drawButton({96, 216, 118, 298}, "Clear Log", false);

    MacRect pill = {97, 306, 117, static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) {
        bool ok = (dfaStatus_.find("OK") != std::string::npos);
        qd_.fillRectRGB(pill, ok ? RGBColor{198, 240, 208} : RGBColor{240, 242, 248});
    } else {
        qd_.fillRect(pill, QuickDraw::PAT_WHITE);
    }
    qd_.frameRect(pill);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawCenteredString(pill, dfaStatus_);

    // Scrolling HFS diagnostic log pane (x=12..width-12, y=126..height-12)
    MacRect logR = {126, 12, static_cast<int16_t>(height - 12), static_cast<int16_t>(width - 12)};
    qd_.fillRect(logR, QuickDraw::PAT_WHITE);
    qd_.frameRect(logR);

    qd_.state().txFont = FONT_MONACO;
    if (dfaLog_.empty()) {
        qd_.drawStringAt(20, 144, "Disk First Aid 7.5.5 ready.");
        qd_.drawStringAt(20, 160, "Click Verify or Repair to inspect volume catalog.");
    } else {
        int lineH = 15;
        int maxLines = std::max(1, (logR.height() - 12) / lineH);
        int start = std::max(0, static_cast<int>(dfaLog_.size()) - maxLines);
        for (int i = 0; i < maxLines && (start + i) < static_cast<int>(dfaLog_.size()); ++i) {
            std::string ln = dfaLog_[static_cast<size_t>(start + i)];
            int maxPx = logR.width() - 14;
            while (ln.size() > 4 && BitmapFonts::stringWidth(FONT_MONACO, ln) > maxPx) {
                ln.pop_back();
            }
            if (ln.find("appears to be OK") != std::string::npos && qd_.colorMode()) {
                qd_.setForeColor({24, 116, 52});
            }
            qd_.drawStringAt(18, static_cast<int16_t>(142 + i * lineH), ln);
            qd_.setForeColor({0, 0, 0});
        }
    }
}

void MacDesktop::handleDiskFirstAidClick(const DeskWindow& w, int lx, int ly) {
    (void)w;
    // Volume icon selection strip (y=24..88)
    if (ly >= 24 && ly <= 88) {
        int totalVols = 1 + static_cast<int>(mountedVolumes_.size());
        for (int i = 0; i < totalVols && i < 4; ++i) {
            int vx = 20 + i * 96;
            if (lx >= vx && lx <= vx + 88) {
                dfaSelectedVol_ = i;
                return;
            }
        }
        return;
    }
    // Action buttons (y=96..118)
    if (ly >= 96 && ly <= 118) {
        if (lx >= 12 && lx <= 106) {
            runDiskFirstAid(false);
        } else if (lx >= 114 && lx <= 208) {
            runDiskFirstAid(true);
        } else if (lx >= 216 && lx <= 298) {
            dfaLog_.clear();
            dfaStatus_ = "Ready";
        }
    }
}

// =========================================================================
// Embedded MacWeb 7.5 View Page Source (Cmd+U), Page Info (Cmd+I) & History
// =========================================================================


// --- lines 17461..17791 ---
namespace {

struct MapCityDef {
    const char* name;
    double lat;
    double lon;
    int tz;
};

const MapCityDef kMapCities[] = {
    {"Cupertino",     37.3230, -122.0322, -8},
    {"San Francisco", 37.7749, -122.4194, -8},
    {"New York",      40.7128,  -74.0060, -5},
    {"London",        51.5074,   -0.1278,  0},
    {"Paris",         48.8566,    2.3522,  1},
    {"Tokyo",         35.6895,  139.6917,  9},
    {"Sydney",       -33.8688,  151.2093, 10},
    {"Toronto",       43.6532,  -79.3832, -5},
    {"Berlin",        52.5200,   13.4050,  1},
    {"Singapore",      1.3521,  103.8198,  8},
    {"Seoul",         37.5665,  126.9780,  9},
    {"Sao Paulo",    -23.5505,  -46.6333, -3},
};
constexpr int kMapCityCount = static_cast<int>(sizeof(kMapCities) / sizeof(kMapCities[0]));

// Map DA world view geometry (equirectangular, local window coordinates)
constexpr int kMapX = 12;
constexpr int kMapY = 10;
constexpr int kMapW = 400;
constexpr int kMapH = 200;

int mapLonToX(double lon) { return kMapX + static_cast<int>(std::lround((lon + 180.0) / 360.0 * kMapW)); }
int mapLatToY(double lat) { return kMapY + static_cast<int>(std::lround((90.0 - lat) / 180.0 * kMapH)); }

bool mapIsLand(double lat, double lon) {
    struct Blob { double lon, lat, rx, ry; };
    static const Blob kLand[] = {
        {-100, 47, 30, 20}, {-85, 30, 15, 10}, {-92, 16, 8, 8}, {-152, 63, 14, 7},
        {-95, 64, 30, 10},  {-42, 72, 12, 8},                          // North America + Greenland
        {-60, -12, 17, 22}, {-68, -40, 8, 14},                         // South America
        {15, 50, 18, 9},    {18, 63, 8, 7},   {-2, 54, 3, 5},          // Europe + Scandinavia + UK
        {20, 2, 20, 28},    {12, 20, 24, 12}, {47, 24, 9, 8},          // Africa + Arabia
        {90, 50, 50, 17},   {78, 20, 10, 10}, {105, 15, 10, 10},       // Asia, India, SE Asia
        {140, 62, 22, 9},   {138, 37, 3, 6},  {115, -3, 14, 4},        // Siberia, Japan, Indonesia
        {134, -25, 16, 11}, {172, -42, 3, 6},                          // Australia, New Zealand
    };
    if (lat < -72.0) return true; // Antarctica
    for (const auto& b : kLand) {
        double dx = (lon - b.lon) / b.rx;
        double dy = (lat - b.lat) / b.ry;
        if (dx * dx + dy * dy <= 1.0) return true;
    }
    return false;
}

double haversineDistance(double lat1, double lon1, double lat2, double lon2, double radius) {
    constexpr double kPi = 3.14159265358979323846;
    auto rad = [](double d) { return d * kPi / 180.0; };
    double dLat = rad(lat2 - lat1);
    double dLon = rad(lon2 - lon1);
    double a = std::sin(dLat / 2) * std::sin(dLat / 2) +
               std::cos(rad(lat1)) * std::cos(rad(lat2)) * std::sin(dLon / 2) * std::sin(dLon / 2);
    double c = 2.0 * std::atan2(std::sqrt(a), std::sqrt(std::max(0.0, 1.0 - a)));
    return radius * c;
}

std::string mapNormalizeQuery(const std::string& q) {
    std::string out;
    out.reserve(q.size());
    for (size_t i = 0; i < q.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(q[i]);
        if (c == 0xC3 && i + 1 < q.size()) {
            unsigned char n = static_cast<unsigned char>(q[i + 1]);
            if (n == 0xA3 || n == 0xA1 || n == 0xA0 || n == 0xA2) { out.push_back('a'); ++i; continue; } // a-tilde/acute/grave/circumflex
            if (n == 0xA9 || n == 0xA8) { out.push_back('e'); ++i; continue; }
        }
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    size_t s = out.find_first_not_of(' ');
    size_t e = out.find_last_not_of(' ');
    return (s == std::string::npos) ? std::string() : out.substr(s, e - s + 1);
}

std::string mapFormatCoord(double v, char pos, char neg) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.2f %c", std::fabs(v), v >= 0.0 ? pos : neg);
    return buf;
}

} // namespace

int MacDesktop::mapCityCount() const { return kMapCityCount; }

std::string MacDesktop::mapCityName(int idx) const {
    if (idx < 0 || idx >= kMapCityCount) return "";
    return kMapCities[idx].name;
}

void MacDesktop::mapSelectCity(int idx) {
    idx = std::clamp(idx, 0, kMapCityCount - 1);
    const auto& c = kMapCities[idx];
    mapCityIdx_ = idx;
    mapLat_ = c.lat;
    mapLon_ = c.lon;
    mapTzOffset_ = c.tz;
    mapLocName_ = c.name;
    dirty_ = true;
}

bool MacDesktop::mapFindCity(const std::string& query) {
    std::string q = mapNormalizeQuery(query);
    if (q.empty()) {
        showToast("Map: Type a city name, then click Find.");
        return false;
    }
    int found = -1;
    for (int pass = 0; pass < 2 && found < 0; ++pass) {
        for (int i = 0; i < kMapCityCount; ++i) {
            std::string nm = mapNormalizeQuery(kMapCities[i].name);
            bool hit = (pass == 0) ? (nm.rfind(q, 0) == 0) : (nm.find(q) != std::string::npos);
            if (hit) { found = i; break; }
        }
    }
    if (found < 0) {
        showToast("Map: \"" + query + "\" was not found.");
        return false;
    }
    mapSelectCity(found);
    mapQuery_ = kMapCities[found].name;
    showToast(std::string("Map: Found ") + kMapCities[found].name + ".");
    return true;
}

void MacDesktop::mapSetHomeToSelected() {
    if (mapCityIdx_ < 0 || mapCityIdx_ >= kMapCityCount) {
        showToast("Map: Select a known city to set as Home.");
        return;
    }
    mapHomeIdx_ = mapCityIdx_;
    showToast(std::string("Map: Home city set to ") + kMapCities[mapHomeIdx_].name + ".");
    dirty_ = true;
}

double MacDesktop::mapDistanceFromHome(bool km) const {
    int h = std::clamp(mapHomeIdx_, 0, kMapCityCount - 1);
    return haversineDistance(kMapCities[h].lat, kMapCities[h].lon, mapLat_, mapLon_, km ? 6371.0 : 3958.8);
}

std::string MacDesktop::mapLocalTimeString() const {
    std::time_t now = std::time(nullptr) + static_cast<std::time_t>(mapTzOffset_) * 3600;
    std::tm* g = std::gmtime(&now);
    if (!g) return "--:--";
    static const char* kDays[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    const char* day = kDays[std::clamp(g->tm_wday, 0, 6)];
    char buf[32];
    if (dt24Hour_) {
        std::snprintf(buf, sizeof(buf), "%s %02d:%02d", day, g->tm_hour, g->tm_min);
    } else {
        int h12 = g->tm_hour % 12;
        if (h12 == 0) h12 = 12;
        std::snprintf(buf, sizeof(buf), "%s %d:%02d %s", day, h12, g->tm_min, g->tm_hour < 12 ? "AM" : "PM");
    }
    return buf;
}

void MacDesktop::renderMapDA(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {226, 228, 240});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // 1. Iconic pixel world map (100 x 50 blocks of 4x4 px)
    MacRect mapR = {kMapY, kMapX, kMapY + kMapH, kMapX + kMapW};
    if (qd_.colorMode()) qd_.fillRectRGB(mapR, {58, 132, 196});
    else qd_.fillRect(mapR, QuickDraw::PAT_WHITE);
    if (qd_.colorMode()) {
        // Graticule every 30 degrees
        for (int lon = -150; lon <= 150; lon += 30) {
            int gx = mapLonToX(lon);
            qd_.fillRectRGB({kMapY, static_cast<int16_t>(gx), kMapY + kMapH, static_cast<int16_t>(gx + 1)}, {84, 154, 212});
        }
        for (int lat = -60; lat <= 60; lat += 30) {
            int gy = mapLatToY(lat);
            qd_.fillRectRGB({static_cast<int16_t>(gy), kMapX, static_cast<int16_t>(gy + 1), kMapX + kMapW}, {84, 154, 212});
        }
    }
    for (int v = 0; v < kMapH / 4; ++v) {
        double lat = 90.0 - (v + 0.5) * (180.0 / (kMapH / 4));
        for (int u = 0; u < kMapW / 4; ++u) {
            double lon = -180.0 + (u + 0.5) * (360.0 / (kMapW / 4));
            if (!mapIsLand(lat, lon)) continue;
            MacRect cell = {static_cast<int16_t>(kMapY + v * 4), static_cast<int16_t>(kMapX + u * 4),
                            static_cast<int16_t>(kMapY + v * 4 + 4), static_cast<int16_t>(kMapX + u * 4 + 4)};
            if (qd_.colorMode()) {
                RGBColor c = (lat < -66.0) ? RGBColor{236, 240, 246}
                           : (((u + v) & 1) ? RGBColor{92, 176, 84} : RGBColor{104, 188, 94});
                qd_.fillRectRGB(cell, c);
            } else {
                qd_.fillRect(cell, QuickDraw::PAT_GRAY);
            }
        }
    }
    qd_.frameRect(mapR);

    // City dots, Home marker, and blinking selection crosshair
    for (int i = 0; i < kMapCityCount; ++i) {
        int cx = mapLonToX(kMapCities[i].lon);
        int cy = mapLatToY(kMapCities[i].lat);
        MacRect dot = {static_cast<int16_t>(cy - 1), static_cast<int16_t>(cx - 1),
                       static_cast<int16_t>(cy + 2), static_cast<int16_t>(cx + 2)};
        if (qd_.colorMode()) qd_.fillRectRGB(dot, {28, 28, 36});
        else qd_.fillRect(dot, QuickDraw::PAT_BLACK);
        if (i == mapHomeIdx_) {
            MacRect home = {static_cast<int16_t>(cy - 4), static_cast<int16_t>(cx - 4),
                            static_cast<int16_t>(cy + 5), static_cast<int16_t>(cx + 5)};
            if (qd_.colorMode()) qd_.setForeColor({252, 220, 64});
            qd_.frameRect(home);
            qd_.setForeColor({0, 0, 0});
        }
    }
    bool blinkOn = ((frameCount_ / 15) & 1) == 0;
    if (blinkOn) {
        int sx = mapLonToX(mapLon_);
        int sy = mapLatToY(mapLat_);
        if (qd_.colorMode()) qd_.setForeColor({232, 36, 36});
        qd_.moveTo(static_cast<int16_t>(std::max(kMapX + 1, sx - 9)), static_cast<int16_t>(sy));
        qd_.lineTo(static_cast<int16_t>(std::min(kMapX + kMapW - 2, sx + 9)), static_cast<int16_t>(sy));
        qd_.moveTo(static_cast<int16_t>(sx), static_cast<int16_t>(std::max(kMapY + 1, sy - 9)));
        qd_.lineTo(static_cast<int16_t>(sx), static_cast<int16_t>(std::min(kMapY + kMapH - 2, sy + 9)));
        qd_.frameOval({static_cast<int16_t>(sy - 5), static_cast<int16_t>(sx - 5),
                       static_cast<int16_t>(sy + 6), static_cast<int16_t>(sx + 6)});
        qd_.setForeColor({0, 0, 0});
    }

    // 2. City search field + Find / Set Home / unit toggle (y = 218..236)
    qd_.state().txFont = FONT_GENEVA;
    qd_.state().txMode = srcOr;
    qd_.drawStringAt(12, 231, "City:");
    MacRect field = {218, 50, 236, 230};
    qd_.fillRect(field, QuickDraw::PAT_WHITE);
    qd_.frameRect(field);
    std::string shownQ = mapQuery_;
    const DeskWindow* top = nullptr;
    for (int i = static_cast<int>(windows_.size()) - 1; i >= 0; --i) {
        if (windows_[static_cast<size_t>(i)].visible) { top = &windows_[static_cast<size_t>(i)]; break; }
    }
    if (top && top->id == w.id && caretVisible()) shownQ += "|";
    qd_.drawStringAt(55, 231, shownQ);
    qd_.drawButton({218, 236, 236, 290}, "Find", true);
    qd_.drawButton({218, 296, 236, 374}, "Set Home", false);
    qd_.drawButton({218, 380, 236, 412}, mapUseKm_ ? "km" : "mi", false);

    // 3. Location info panel (y = 244..324)
    MacRect info = {244, 12, 324, 412};
    if (qd_.colorMode()) qd_.fillRectRGB(info, {246, 248, 254});
    else qd_.fillRect(info, QuickDraw::PAT_WHITE);
    qd_.frameRect(info);
    qd_.moveTo(212, 250); qd_.lineTo(212, 318);

    char tzBuf[24];
    std::snprintf(tzBuf, sizeof(tzBuf), "UTC%s%d", mapTzOffset_ >= 0 ? "+" : "-", std::abs(mapTzOffset_));
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(22, 262, mapLocName_);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(22, 280, "Latitude:   " + mapFormatCoord(mapLat_, 'N', 'S'));
    qd_.drawStringAt(22, 296, "Longitude: " + mapFormatCoord(mapLon_, 'E', 'W'));
    qd_.drawStringAt(22, 312, std::string("Time Zone: ") + tzBuf);

    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(222, 262, mapLocalTimeString());
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(222, 280, "Home City: " + mapHomeCityName());
    qd_.drawStringAt(222, 296, "Distance from Home:");
    double mi = mapDistanceFromHome(false);
    double km = mapDistanceFromHome(true);
    std::string miStr = formatWithCommas(static_cast<uint64_t>(std::llround(mi))) + " mi";
    std::string kmStr = formatWithCommas(static_cast<uint64_t>(std::llround(km))) + " km";
    if (qd_.colorMode()) qd_.setForeColor({28, 84, 168});
    qd_.drawStringAt(222, 312, mapUseKm_ ? (kmStr + "  (" + miStr + ")") : (miStr + "  (" + kmStr + ")"));
    qd_.setForeColor({0, 0, 0});
}

void MacDesktop::handleMapClick(const DeskWindow& w, int lx, int ly) {
    (void)w;
    // World map area: select nearest city (within 8 px) or an arbitrary Lat/Long point
    if (lx >= kMapX && lx < kMapX + kMapW && ly >= kMapY && ly < kMapY + kMapH) {
        int best = -1;
        int bestD2 = 8 * 8 + 1;
        for (int i = 0; i < kMapCityCount; ++i) {
            int dx = mapLonToX(kMapCities[i].lon) - lx;
            int dy = mapLatToY(kMapCities[i].lat) - ly;
            int d2 = dx * dx + dy * dy;
            if (d2 < bestD2) { bestD2 = d2; best = i; }
        }
        if (best >= 0) {
            mapSelectCity(best);
            mapQuery_ = kMapCities[best].name;
        } else {
            mapCityIdx_ = -1;
            mapLon_ = std::clamp(-180.0 + (lx - kMapX + 0.5) * 360.0 / kMapW, -180.0, 180.0);
            mapLat_ = std::clamp(90.0 - (ly - kMapY + 0.5) * 180.0 / kMapH, -90.0, 90.0);
            mapTzOffset_ = std::clamp(static_cast<int>(std::lround(mapLon_ / 15.0)), -12, 12);
            mapLocName_ = "Lat/Long Point";
        }
        dirty_ = true;
        return;
    }
    if (ly >= 218 && ly <= 236) {
        if (lx >= 236 && lx <= 290) mapFindCity(mapQuery_);
        else if (lx >= 296 && lx <= 374) mapSetHomeToSelected();
        else if (lx >= 380 && lx <= 412) mapUseKm_ = !mapUseKm_;
    }
}

void MacDesktop::handleMapKey(uint8_t ascii) {
    if (ascii == 8) {
        if (!mapQuery_.empty()) mapQuery_.pop_back();
    } else if (ascii == '\r' || ascii == '\n' || ascii == 3) {
        mapFindCity(mapQuery_);
    } else if (ascii >= 32 && ascii < 127 && mapQuery_.size() < 24) {
        mapQuery_.push_back(static_cast<char>(ascii));
    }
    dirty_ = true;
}

// =========================================================================
// Mac OS 7.5.5 Macintosh Guide (Apple Guide) Interactive Help Viewer
// =========================================================================


// --- lines 17792..18211 ---
namespace {

const char* const kGuideTopics[5] = {
    "Finder & Desktop",
    "Extensions & Control Strip",
    "PowerPC & 68k Software",
    "MacWeb Browser & Shortcuts",
    "Display Resolutions & Immersive Mode",
};

struct GuideArticleDef {
    int topic;
    const char* title;
    const char* body;   // '\n'-separated, pre-wrapped ASCII lines
    const char* action; // "Show Me" target
};

const GuideArticleDef kGuideArticles[] = {
    {0, "How do I open a disk or folder?",
     "Disks and folders open into Finder windows.\n"
     "Double-click the Macintosh HD icon at the top\n"
     "right of the desktop, then double-click any\n"
     "folder inside. Press Cmd+O to open a selection.", "finder_hd"},
    {0, "How do I find a file?",
     "Find File searches Macintosh HD and every\n"
     "mounted disk by name.\n"
     "Choose Find... from the File menu or press\n"
     "Cmd+F, type part of a name, then press Return.", "findfile"},
    {0, "How do I empty the Trash?",
     "Drag unwanted icons onto the Trash at the\n"
     "bottom right of the desktop.\n"
     "Choose Empty Trash... from the Special menu and\n"
     "click OK to permanently delete the items.", "trash"},
    {1, "How do I turn extensions on or off?",
     "Extensions Manager lists every System Extension\n"
     "and Control Strip Module. Click a checkbox or\n"
     "pick a preset set, then restart.\n"
     "Hold Shift during startup for Extensions Off.", "extmgr"},
    {1, "How do I use the Control Strip?",
     "The Control Strip floats at the bottom left of\n"
     "the screen. Click any tile to open its popup for\n"
     "color depth, volume, resolution, AppleTalk, and\n"
     "CPU speed. Click the end tab to collapse it.", "controlstrip"},
    {2, "How do I run PowerPC software?",
     "ClassicMac runs native PowerPC PEF/CFM apps and\n"
     "classic 68k apps side by side.\n"
     "Open the Launcher, click the PowerPC tab, then\n"
     "click a tile such as Raytracer or Graphing Calc.", "launcher_ppc"},
    {2, "How do I choose 68k or PowerPC?",
     "Fat binaries contain both 68k and PowerPC code.\n"
     "Open Control Panels and click the Memory tab to\n"
     "choose Auto, PowerPC Only, or 68k Only, and to\n"
     "switch between Turbo and Classic 16 MHz.", "cp_memory"},
    {3, "How do I browse the Web?",
     "MacWeb 7.5 renders modern pages with litehtml\n"
     "and QuickJS.\n"
     "Type an address in the URL bar and press Return.\n"
     "Press Cmd+T for a new tab and Cmd+W to close it.", "web"},
    {3, "What are the MacWeb shortcuts?",
     "Cmd+L focus URL bar, Cmd+F find in page.\n"
     "Cmd+D add bookmark, Cmd+U view page source.\n"
     "Cmd+I page info, Cmd+Shift+R Reader Mode.\n"
     "Click Bkmk for bookmarks or Hist for history.", "web"},
    {4, "How do I change screen resolution?",
     "Open Control Panels and click Monitors & Sound\n"
     "to switch Color or Black & White, and HiRes\n"
     "1024x684 or Classic 512x342. The Res tile on the\n"
     "Control Strip offers 640x480 up to 1920x1080.", "cp_monitors"},
    {4, "How do I use Immersive Mode?",
     "Immersive Mode fills the whole host display with\n"
     "the Mac OS desktop, without a bezel.\n"
     "Choose Enter Immersive Mode from the Apple menu\n"
     "or the Res Control Strip tile to toggle it.", "controlstrip"},
};
constexpr int kGuideArticleCount = static_cast<int>(sizeof(kGuideArticles) / sizeof(kGuideArticles[0]));

struct GuideIndexDef {
    const char* term;
    int article;
};

const GuideIndexDef kGuideIndex[] = {
    {"68k vs PowerPC",      6},
    {"Bookmarks",           8},
    {"Control Strip",       4},
    {"Disks, opening",      0},
    {"Extensions",          3},
    {"Find File",           1},
    {"Folders, opening",    0},
    {"Immersive Mode",     10},
    {"Keyboard shortcuts",  8},
    {"PowerPC software",    5},
    {"Resolution, screen",  9},
    {"Trash, emptying",     2},
    {"Web browsing",        7},
};
constexpr int kGuideIndexCount = static_cast<int>(sizeof(kGuideIndex) / sizeof(kGuideIndex[0]));

std::vector<std::string> guideSplitLines(const char* body) {
    std::vector<std::string> out;
    std::string cur;
    for (const char* p = body; *p; ++p) {
        if (*p == '\n') { out.push_back(cur); cur.clear(); }
        else cur.push_back(*p);
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

std::string guideLower(const std::string& s) {
    std::string out(s);
    for (auto& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::vector<int> guideArticlesForTopic(int topic) {
    std::vector<int> out;
    for (int i = 0; i < kGuideArticleCount; ++i) {
        if (kGuideArticles[i].topic == topic) out.push_back(i);
    }
    return out;
}

} // namespace

void MacDesktop::openMacintoshGuide() {
    openOrFocusWindow(DeskWinKind::MacGuide, "Macintosh Guide", defaultRectForKind(DeskWinKind::MacGuide));
    guideArticle_ = -1;
    dirty_ = true;
}

int MacDesktop::guideArticleCount() const { return kGuideArticleCount; }

std::string MacDesktop::guideArticleTitle(int idx) const {
    if (idx < 0 || idx >= kGuideArticleCount) return "";
    return kGuideArticles[idx].title;
}

std::vector<int> MacDesktop::guideSearchResults() const {
    std::vector<int> out;
    std::string q = guideLower(guideQuery_);
    size_t s = q.find_first_not_of(' ');
    if (s == std::string::npos) return out;
    q = q.substr(s, q.find_last_not_of(' ') - s + 1);
    std::vector<bool> hit(static_cast<size_t>(kGuideArticleCount), false);
    for (int i = 0; i < kGuideArticleCount; ++i) {
        if (guideLower(kGuideArticles[i].title).find(q) != std::string::npos ||
            guideLower(kGuideArticles[i].body).find(q) != std::string::npos) {
            hit[static_cast<size_t>(i)] = true;
        }
    }
    for (int i = 0; i < kGuideIndexCount; ++i) {
        if (guideLower(kGuideIndex[i].term).find(q) != std::string::npos) {
            hit[static_cast<size_t>(kGuideIndex[i].article)] = true;
        }
    }
    for (int i = 0; i < kGuideArticleCount; ++i) {
        if (hit[static_cast<size_t>(i)]) out.push_back(i);
    }
    return out;
}

bool MacDesktop::guideShowMe() {
    if (guideArticle_ < 0 || guideArticle_ >= kGuideArticleCount) return false;
    std::string act = kGuideArticles[guideArticle_].action;
    int sw = qd_.screenWidth();
    int sh = qd_.screenHeight();

    if (act == "finder_hd") {
        openOrFocusWindow(DeskWinKind::FinderHD, "Macintosh HD", defaultRectForKind(DeskWinKind::FinderHD));
    } else if (act == "findfile") {
        openFindFile();
    } else if (act == "trash") {
        openOrFocusWindow(DeskWinKind::FinderTrash, "Trash", defaultRectForKind(DeskWinKind::FinderTrash));
    } else if (act == "extmgr") {
        openOrFocusWindow(DeskWinKind::ExtensionsManager, "Extensions Manager", defaultRectForKind(DeskWinKind::ExtensionsManager));
    } else if (act == "launcher_ppc") {
        launcherTab_ = 2;
        openOrFocusWindow(DeskWinKind::Launcher, "Launcher", defaultRectForKind(DeskWinKind::Launcher));
    } else if (act == "cp_memory" || act == "cp_monitors") {
        controlPanelTab_ = (act == "cp_memory") ? 2 : 1;
        openOrFocusWindow(DeskWinKind::ControlPanel, "Control Panels", defaultRectForKind(DeskWinKind::ControlPanel));
    } else if (act == "web") {
        webUrlInput_ = tb_.webEngine().currentUrl();
        webUrlCursor_ = webUrlSelAnchor_ = webUrlInput_.size();
        openOrFocusWindow(DeskWinKind::WebBrowser, "MacWeb 7.5 (litehtml + QuickJS)", defaultRectForKind(DeskWinKind::WebBrowser));
    } else if (act == "controlstrip") {
        controlStripExpanded_ = true;
    }

    // Classic Apple Guide red coach mark circling the relevant UI element
    if (act == "controlstrip") {
        int mods = static_cast<int>(visibleControlStripModuleIds().size());
        int right = std::min(sw - 2, 4 + mods * 48 + 40);
        guideCoachRect_ = {static_cast<int16_t>(sh - 36), 2, static_cast<int16_t>(sh - 1), static_cast<int16_t>(right)};
    } else if (const DeskWindow* tw = topWindow()) {
        int cx = (tw->rect.left + tw->rect.right) / 2;
        int halfW = std::min(150, std::max(60, tw->rect.width() / 2 - 10));
        int ty = tw->rect.top - 10; // Title bar center
        guideCoachRect_ = {static_cast<int16_t>(std::max(20, ty - 18)), static_cast<int16_t>(std::max(2, cx - halfW)),
                           static_cast<int16_t>(ty + 18), static_cast<int16_t>(std::min(sw - 2, cx + halfW))};
    }
    guideCoachTimer_ = 150;
    showToast("Macintosh Guide: Look for the red coach mark.");
    dirty_ = true;
    return true;
}

void MacDesktop::renderGuideCoachMark() {
    if (guideCoachRect_.empty()) return;
    qd_.resetClip();
    qd_.setOrigin(0, 0);
    qd_.penNormal();
    if (qd_.colorMode()) qd_.setForeColor({214, 28, 36});
    int rings = (guideCoachTimer_ > 120 || ((guideCoachTimer_ / 10) & 1) == 0) ? 3 : 2;
    for (int i = 0; i < rings; ++i) {
        qd_.frameOval({static_cast<int16_t>(guideCoachRect_.top - i), static_cast<int16_t>(guideCoachRect_.left - i),
                       static_cast<int16_t>(guideCoachRect_.bottom + i), static_cast<int16_t>(guideCoachRect_.right + i)});
    }
    qd_.setForeColor({0, 0, 0});
}

void MacDesktop::renderMacGuide(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {232, 232, 242});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Topics | Index | Look For tabs (y = 6..26)
    static const char* kTabs[3] = {"Topics", "Index", "Look For"};
    for (int t = 0; t < 3; ++t) {
        int x0 = 8 + t * 120;
        MacRect tr = {6, static_cast<int16_t>(x0), 26, static_cast<int16_t>(std::min(width - 8, x0 + 116))};
        bool sel = (guideTab_ == t);
        if (qd_.colorMode()) qd_.fillRectRGB(tr, sel ? RGBColor{255, 255, 255} : RGBColor{208, 210, 226});
        else qd_.fillRect(tr, sel ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        qd_.frameRoundRect(tr, 6, 6);
        qd_.state().txFont = FONT_CHICAGO;
        qd_.state().txMode = (!qd_.colorMode() && sel) ? srcBic : srcOr;
        qd_.drawCenteredString(tr, kTabs[t]);
        qd_.state().txMode = srcOr;
    }

    auto drawListRow = [&](int y, int h, const std::string& label, bool sel) {
        MacRect rr = {static_cast<int16_t>(y), 11, static_cast<int16_t>(y + h), static_cast<int16_t>(width - 11)};
        if (sel) {
            if (qd_.colorMode()) qd_.fillRectRGB(rr, {51, 102, 204});
            else qd_.fillRect(rr, QuickDraw::PAT_BLACK);
            qd_.state().txMode = srcBic;
        }
        qd_.state().txFont = FONT_GENEVA;
        std::string shown = label;
        while (shown.size() > 3 && BitmapFonts::stringWidth(FONT_GENEVA, shown) > width - 40) shown.pop_back();
        qd_.drawStringAt(20, static_cast<int16_t>(y + h - 5), shown);
        qd_.state().txMode = srcOr;
    };

    if (guideArticle_ >= 0 && guideArticle_ < kGuideArticleCount) {
        const auto& art = kGuideArticles[guideArticle_];
        MacRect card = {32, 10, static_cast<int16_t>(height - 44), static_cast<int16_t>(width - 10)};
        qd_.fillRect(card, QuickDraw::PAT_WHITE);
        qd_.frameRect(card);
        qd_.state().txFont = FONT_GENEVA;
        if (qd_.colorMode()) qd_.setForeColor({90, 96, 120});
        qd_.drawStringAt(20, 46, kGuideTopics[std::clamp(art.topic, 0, 4)]);
        qd_.setForeColor({0, 0, 0});
        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawStringAt(20, 64, art.title);
        qd_.moveTo(18, 71); qd_.lineTo(static_cast<int16_t>(width - 18), 71);
        qd_.state().txFont = FONT_GENEVA;
        auto lines = guideSplitLines(art.body);
        for (size_t i = 0; i < lines.size(); ++i) {
            qd_.drawStringAt(20, static_cast<int16_t>(90 + static_cast<int>(i) * 16), lines[i]);
        }
        if (qd_.colorMode()) qd_.setForeColor({170, 24, 32});
        qd_.drawStringAt(20, static_cast<int16_t>(height - 56), "Click Show Me to see it on your screen.");
        qd_.setForeColor({0, 0, 0});
        qd_.drawButton({static_cast<int16_t>(height - 36), 12, static_cast<int16_t>(height - 12), 112}, "Topics", false);
        qd_.drawButton({static_cast<int16_t>(height - 36), static_cast<int16_t>(width - 122),
                        static_cast<int16_t>(height - 12), static_cast<int16_t>(width - 12)}, "Show Me", true);
        return;
    }

    if (guideTab_ == 0) {
        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawStringAt(14, 46, "Topic Areas:");
        MacRect topicBox = {52, 10, 146, static_cast<int16_t>(width - 10)};
        qd_.fillRect(topicBox, QuickDraw::PAT_WHITE);
        qd_.frameRect(topicBox);
        for (int i = 0; i < 5; ++i) drawListRow(54 + i * 18, 18, kGuideTopics[i], i == guideTopic_);

        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawStringAt(14, 166, "Questions:");
        MacRect qBox = {172, 10, static_cast<int16_t>(height - 12), static_cast<int16_t>(width - 10)};
        qd_.fillRect(qBox, QuickDraw::PAT_WHITE);
        qd_.frameRect(qBox);
        auto arts = guideArticlesForTopic(guideTopic_);
        for (size_t j = 0; j < arts.size(); ++j) {
            drawListRow(174 + static_cast<int>(j) * 18, 18, kGuideArticles[arts[j]].title, false);
        }
    } else if (guideTab_ == 1) {
        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawStringAt(14, 46, "Index:");
        MacRect idxBox = {52, 10, static_cast<int16_t>(height - 12), static_cast<int16_t>(width - 10)};
        qd_.fillRect(idxBox, QuickDraw::PAT_WHITE);
        qd_.frameRect(idxBox);
        for (int i = 0; i < kGuideIndexCount; ++i) {
            int ry = 54 + i * 16;
            if (ry + 16 > height - 12) break;
            drawListRow(ry, 16, kGuideIndex[i].term, false);
        }
    } else {
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(14, 51, "Look for:");
        MacRect field = {38, 72, 56, 280};
        qd_.fillRect(field, QuickDraw::PAT_WHITE);
        qd_.frameRect(field);
        std::string shownQ = guideQuery_;
        if (caretVisible()) shownQ += "|";
        qd_.drawStringAt(77, 51, shownQ);
        qd_.drawButton({37, 288, 57, static_cast<int16_t>(width - 12)}, "Search", true);

        MacRect resBox = {66, 10, static_cast<int16_t>(height - 12), static_cast<int16_t>(width - 10)};
        qd_.fillRect(resBox, QuickDraw::PAT_WHITE);
        qd_.frameRect(resBox);
        if (!guideSearched_) {
            qd_.drawStringAt(20, 86, "Type a word or phrase, then click Search.");
        } else {
            auto res = guideSearchResults();
            if (res.empty()) {
                qd_.drawStringAt(20, 86, "No articles match \"" + guideQuery_ + "\".");
            }
            for (size_t i = 0; i < res.size(); ++i) {
                int ry = 68 + static_cast<int>(i) * 18;
                if (ry + 18 > height - 12) break;
                drawListRow(ry, 18, kGuideArticles[res[i]].title, false);
            }
        }
    }
}

void MacDesktop::handleMacGuideClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();
    if (ly >= 6 && ly <= 26) {
        for (int t = 0; t < 3; ++t) {
            int x0 = 8 + t * 120;
            if (lx >= x0 && lx <= std::min(width - 8, x0 + 116)) {
                guideTab_ = t;
                guideArticle_ = -1;
                return;
            }
        }
        return;
    }
    if (guideArticle_ >= 0) {
        if (ly >= height - 36 && ly <= height - 12) {
            if (lx >= 12 && lx <= 112) guideArticle_ = -1;
            else if (lx >= width - 122 && lx <= width - 12) guideShowMe();
        }
        return;
    }
    if (lx < 10 || lx > width - 10) return;
    if (guideTab_ == 0) {
        if (ly >= 54 && ly < 54 + 5 * 18) {
            guideTopic_ = (ly - 54) / 18;
        } else if (ly >= 174) {
            auto arts = guideArticlesForTopic(guideTopic_);
            int j = (ly - 174) / 18;
            if (j >= 0 && j < static_cast<int>(arts.size())) guideArticle_ = arts[static_cast<size_t>(j)];
        }
    } else if (guideTab_ == 1) {
        if (ly >= 54) {
            int i = (ly - 54) / 16;
            if (i >= 0 && i < kGuideIndexCount) {
                guideArticle_ = kGuideIndex[i].article;
                guideTopic_ = kGuideArticles[guideArticle_].topic;
            }
        }
    } else {
        if (ly >= 37 && ly <= 57 && lx >= 288) {
            guideSearched_ = true;
        } else if (ly >= 68 && guideSearched_) {
            auto res = guideSearchResults();
            int i = (ly - 68) / 18;
            if (i >= 0 && i < static_cast<int>(res.size())) {
                guideArticle_ = res[static_cast<size_t>(i)];
                guideTopic_ = kGuideArticles[guideArticle_].topic;
            }
        }
    }
}

void MacDesktop::handleMacGuideKey(uint8_t ascii) {
    if (guideArticle_ >= 0) {
        if (ascii == '\r' || ascii == '\n' || ascii == 3) guideShowMe();
        else if (ascii == 8) guideArticle_ = -1;
        dirty_ = true;
        return;
    }
    if (guideTab_ != 2) return;
    if (ascii == 8) {
        if (!guideQuery_.empty()) guideQuery_.pop_back();
        guideSearched_ = false;
    } else if (ascii == '\r' || ascii == '\n' || ascii == 3) {
        guideSearched_ = true;
    } else if (ascii >= 32 && ascii < 127 && guideQuery_.size() < 30) {
        guideQuery_.push_back(static_cast<char>(ascii));
        guideSearched_ = false;
    }
    dirty_ = true;
}

// =========================================================================
// Classic Mac Screen Saver (original procedural modules: Paper Planes,
// Starfield Warp, Bouncing Macs) + Screen Saver control panel
// =========================================================================


// --- lines 19084..20311 ---
namespace {

struct ASValue {
    enum Type { Num, Str, Bool } type = Num;
    double num = 0.0;
    std::string str;
    bool b = false;
    static ASValue number(double v) { ASValue x; x.type = Num; x.num = v; return x; }
    static ASValue string(const std::string& s) { ASValue x; x.type = Str; x.str = s; return x; }
    static ASValue boolean(bool v) { ASValue x; x.type = Bool; x.b = v; return x; }
};

std::string asNumberText(double v) {
    char buf[48];
    if (std::fabs(v - std::round(v)) < 1e-9 && std::fabs(v) < 1e15) {
        std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(std::llround(v)));
    } else {
        std::snprintf(buf, sizeof(buf), "%.10g", v);
    }
    return buf;
}

std::string asToText(const ASValue& v) {
    if (v.type == ASValue::Num) return asNumberText(v.num);
    if (v.type == ASValue::Bool) return v.b ? "true" : "false";
    return v.str;
}

std::string asDisplay(const ASValue& v) {
    return (v.type == ASValue::Str) ? ("\"" + v.str + "\"") : asToText(v);
}

bool asToNumber(const ASValue& v, double& out) {
    if (v.type == ASValue::Num) { out = v.num; return true; }
    if (v.type == ASValue::Bool) return false;
    const char* s = v.str.c_str();
    char* end = nullptr;
    out = std::strtod(s, &end);
    if (end == s) return false;
    while (*end == ' ') ++end;
    return *end == '\0';
}

std::string asLower(const std::string& s) {
    std::string o(s);
    for (auto& c : o) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return o;
}

struct ASToken {
    enum Kind { Word, Number, String, Op } kind = Word;
    std::string text;   // Word: lower-cased; Op: operator; String: contents
    double num = 0.0;
};

bool asTokenize(const std::string& line, std::vector<ASToken>& out, std::string& err) {
    size_t i = 0;
    while (i < line.size()) {
        char c = line[i];
        if (c == ' ' || c == '\t' || c == '\r') { ++i; continue; }
        if (c == '-' && i + 1 < line.size() && line[i + 1] == '-') break; // Comment
        if (c == '#') break;                                               // Comment
        if (c == '"') {
            size_t e = line.find('"', i + 1);
            if (e == std::string::npos) { err = "Expected '\"' but found end of line."; return false; }
            ASToken t; t.kind = ASToken::String; t.text = line.substr(i + 1, e - i - 1);
            out.push_back(t);
            i = e + 1;
            continue;
        }
        if (std::isdigit(static_cast<unsigned char>(c)) || (c == '.' && i + 1 < line.size() && std::isdigit(static_cast<unsigned char>(line[i + 1])))) {
            size_t e = i;
            while (e < line.size() && (std::isdigit(static_cast<unsigned char>(line[e])) || line[e] == '.')) ++e;
            ASToken t; t.kind = ASToken::Number; t.text = line.substr(i, e - i); t.num = std::atof(t.text.c_str());
            out.push_back(t);
            i = e;
            continue;
        }
        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
            size_t e = i;
            while (e < line.size() && (std::isalnum(static_cast<unsigned char>(line[e])) || line[e] == '_')) ++e;
            ASToken t; t.kind = ASToken::Word; t.text = asLower(line.substr(i, e - i));
            out.push_back(t);
            i = e;
            continue;
        }
        if ((c == '<' || c == '>') && i + 1 < line.size() && line[i + 1] == '=') {
            ASToken t; t.kind = ASToken::Op; t.text = line.substr(i, 2); out.push_back(t); i += 2; continue;
        }
        if (std::string("+-*/&()=<>,").find(c) != std::string::npos) {
            ASToken t; t.kind = ASToken::Op; t.text = std::string(1, c); out.push_back(t); ++i; continue;
        }
        err = std::string("Unknown token \"") + c + "\".";
        return false;
    }
    return true;
}

enum class EK { Num, Str, Bool, Var, Neg, Not, Bin, CountItems };

struct ASExpr {
    EK k = EK::Num;
    double num = 0.0;
    std::string s;
    std::string op;
    std::unique_ptr<ASExpr> a, b;
};

enum class SK { Beep, Say, Dialog, Set, Repeat, RepeatWith, If, Return, Expr,
                FinderOpenWindow, FinderNewFolder, FinderScreenSaver, FinderEmptyTrash, OpenLocation };

struct ASStmt {
    SK k = SK::Expr;
    int line = 0;
    std::string var;
    std::string target; // tell target for logging
    std::unique_ptr<ASExpr> e1, e2, e3;
    std::vector<ASStmt> body, elseBody;
};

const char* const kASReserved[] = {"tell", "end", "repeat", "times", "with", "from", "to", "if", "then", "else",
                                   "set", "return", "display", "dialog", "say", "using", "beep", "application",
                                   "and", "or", "not", "is", "mod", "div", "true", "false", "open", "location"};

bool asIsReserved(const std::string& w) {
    for (const char* r : kASReserved) if (w == r) return true;
    return false;
}

class ASParser {
public:
    explicit ASParser(const std::string& src) {
        size_t pos = 0;
        int no = 1;
        while (pos <= src.size()) {
            size_t nl = src.find('\n', pos);
            std::string ln = src.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
            rawLines_.push_back(ln);
            lineNo_.push_back(no++);
            if (nl == std::string::npos) break;
            pos = nl + 1;
        }
    }

    bool parse(std::vector<ASStmt>& out, std::string& err, int& errLine) {
        lines_.clear();
        for (size_t i = 0; i < rawLines_.size(); ++i) {
            std::vector<ASToken> toks;
            std::string terr;
            if (!asTokenize(rawLines_[i], toks, terr)) { err = terr; errLine = lineNo_[i]; return false; }
            lines_.push_back(std::move(toks));
        }
        li_ = 0;
        std::string term;
        if (!parseBlock(out, {}, term)) { err = err_; errLine = errLine_; return false; }
        return true;
    }

private:
    std::vector<std::string> rawLines_;
    std::vector<int> lineNo_;
    std::vector<std::vector<ASToken>> lines_;
    size_t li_ = 0;
    const std::vector<ASToken>* toks_ = nullptr;
    size_t ti_ = 0;
    std::string tell_;
    std::string err_;
    int errLine_ = 0;

    bool fail(const std::string& msg) {
        if (err_.empty()) {
            err_ = msg;
            errLine_ = (li_ < lineNo_.size()) ? lineNo_[li_] : (lineNo_.empty() ? 1 : lineNo_.back());
        }
        return false;
    }
    bool atEnd() const { return !toks_ || ti_ >= toks_->size(); }
    const ASToken* peek(size_t ahead = 0) const {
        return (toks_ && ti_ + ahead < toks_->size()) ? &(*toks_)[ti_ + ahead] : nullptr;
    }
    bool isWord(const char* w, size_t ahead = 0) const {
        const ASToken* t = peek(ahead);
        return t && t->kind == ASToken::Word && t->text == w;
    }
    bool isOp(const char* o) const {
        const ASToken* t = peek();
        return t && t->kind == ASToken::Op && t->text == o;
    }
    std::string describe(const ASToken* t) const {
        if (!t) return "end of line";
        if (t->kind == ASToken::String) return "\"" + t->text + "\"";
        return "\"" + t->text + "\"";
    }
    bool expectWord(const char* w) {
        if (isWord(w)) { ++ti_; return true; }
        return fail(std::string("Expected \"") + w + "\" but found " + describe(peek()) + ".");
    }

    // Parses lines until a terminator line ("end ..." / "else") listed in `terms` (or end of script).
    bool parseBlock(std::vector<ASStmt>& out, const std::vector<std::string>& terms, std::string& foundTerm) {
        while (li_ < lines_.size()) {
            toks_ = &lines_[li_];
            ti_ = 0;
            if (toks_->empty()) { ++li_; continue; }
            const ASToken& first = (*toks_)[0];
            if (first.kind == ASToken::Word && (first.text == "end" || first.text == "else")) {
                std::string t = first.text;
                if (t == "end" && toks_->size() > 1 && (*toks_)[1].kind == ASToken::Word) t += " " + (*toks_)[1].text;
                for (const auto& want : terms) {
                    if (t == want || (first.text == "end" && toks_->size() == 1 && want.rfind("end", 0) == 0) ||
                        (first.text == "else" && want == "else")) {
                        foundTerm = (first.text == "else") ? "else" : want;
                        if (first.text == "else") ti_ = 1; else ti_ = toks_->size();
                        ++li_;
                        return true;
                    }
                }
                return fail("Expected " + (terms.empty() ? std::string("end of script") : ("\"" + terms[0] + "\"")) +
                            " but found \"" + t + "\".");
            }
            ASStmt st;
            if (!parseStatement(st)) return false;
            out.push_back(std::move(st));
        }
        if (!terms.empty()) {
            li_ = lines_.empty() ? 0 : lines_.size() - 1;
            return fail("Expected \"" + terms[0] + "\" but found end of script.");
        }
        return true;
    }

    bool requireLineEnd() {
        if (!atEnd()) return fail("Expected end of line but found " + describe(peek()) + ".");
        return true;
    }

    // Parses a statement starting at the current token; consumes its line (and nested block lines).
    bool parseStatement(ASStmt& st) {
        st.line = lineNo_[li_];
        st.target = tell_;
        bool single = parseSimpleOrBlockHead(st);
        if (!single) return false;
        return true;
    }

    bool parseSimpleOrBlockHead(ASStmt& st) {
        size_t myLine = li_;
        if (isWord("repeat")) {
            ++ti_;
            if (isWord("with")) {
                ++ti_;
                const ASToken* v = peek();
                if (!v || v->kind != ASToken::Word || asIsReserved(v->text)) return fail("Expected variable name but found " + describe(v) + ".");
                st.var = v->text; ++ti_;
                if (!expectWord("from")) return false;
                st.e1 = parseExpr(); if (!st.e1) return false;
                if (!expectWord("to")) return false;
                st.e2 = parseExpr(); if (!st.e2) return false;
                st.k = SK::RepeatWith;
            } else {
                st.e1 = parseExpr(); if (!st.e1) return false;
                if (!expectWord("times")) return false;
                st.k = SK::Repeat;
            }
            if (!requireLineEnd()) return false;
            li_ = myLine + 1;
            std::string term;
            return parseBlock(st.body, {"end repeat"}, term);
        }
        if (isWord("if")) {
            ++ti_;
            st.k = SK::If;
            st.e1 = parseExpr(); if (!st.e1) return false;
            if (!expectWord("then")) return false;
            if (!atEnd()) { // Single-line "if cond then statement"
                ASStmt inner;
                inner.line = st.line;
                inner.target = tell_;
                if (!parseInline(inner)) return false;
                st.body.push_back(std::move(inner));
                li_ = myLine + 1;
                return true;
            }
            li_ = myLine + 1;
            std::string term;
            if (!parseBlock(st.body, {"end if", "else"}, term)) return false;
            if (term == "else") {
                std::string term2;
                if (!parseBlock(st.elseBody, {"end if"}, term2)) return false;
            }
            return true;
        }
        if (isWord("tell")) {
            ++ti_;
            if (!expectWord("application")) return false;
            const ASToken* app = peek();
            if (!app || app->kind != ASToken::String) return fail("Expected application name but found " + describe(app) + ".");
            std::string an = asLower(app->text);
            ++ti_;
            std::string target;
            if (an == "finder") target = "Finder";
            else if (an == "macweb" || an == "macweb 7.5") target = "MacWeb";
            else return fail("Can't find application \"" + app->text + "\".");
            std::string saved = tell_;
            if (isWord("to")) { // tell application "X" to <command>
                ++ti_;
                tell_ = target;
                st.target = target;
                bool ok = parseInline(st);
                tell_ = saved;
                li_ = myLine + 1;
                return ok;
            }
            if (!requireLineEnd()) return false;
            li_ = myLine + 1;
            tell_ = target;
            // Represent the tell block as an always-true If containing the body
            st.k = SK::If;
            st.e1 = std::make_unique<ASExpr>();
            st.e1->k = EK::Bool;
            st.e1->num = 1.0;
            std::string term;
            bool ok = parseBlock(st.body, {"end tell"}, term);
            tell_ = saved;
            return ok;
        }
        bool ok = parseInline(st);
        li_ = myLine + 1;
        return ok;
    }

    // Single-line statements (no nested blocks)
    bool parseInline(ASStmt& st) {
        if (isWord("beep")) {
            ++ti_;
            st.k = SK::Beep;
            if (!atEnd()) { st.e1 = parseExpr(); if (!st.e1) return false; }
            return requireLineEnd();
        }
        if (isWord("say")) {
            ++ti_;
            st.k = SK::Say;
            st.e1 = parseExpr(); if (!st.e1) return false;
            if (isWord("using")) { ++ti_; st.e2 = parseExpr(); if (!st.e2) return false; }
            return requireLineEnd();
        }
        if (isWord("display")) {
            ++ti_;
            if (!expectWord("dialog")) return false;
            st.k = SK::Dialog;
            st.e1 = parseExpr(); if (!st.e1) return false;
            return requireLineEnd();
        }
        if (isWord("set")) {
            ++ti_;
            const ASToken* v = peek();
            if (!v || v->kind != ASToken::Word || asIsReserved(v->text)) return fail("Expected variable name but found " + describe(v) + ".");
            st.var = v->text; ++ti_;
            if (!expectWord("to")) return false;
            st.k = SK::Set;
            st.e1 = parseExpr(); if (!st.e1) return false;
            return requireLineEnd();
        }
        if (isWord("return")) {
            ++ti_;
            st.k = SK::Return;
            if (!atEnd()) { st.e1 = parseExpr(); if (!st.e1) return false; }
            return requireLineEnd();
        }
        if (isWord("open") && isWord("location", 1)) {
            ti_ += 2;
            st.k = SK::OpenLocation;
            st.e1 = parseExpr(); if (!st.e1) return false;
            return requireLineEnd();
        }
        if (tell_ == "Finder") {
            if (isWord("open") && isWord("window", 1)) {
                ti_ += 2;
                st.k = SK::FinderOpenWindow;
                if (!atEnd()) { st.e1 = parseExpr(); if (!st.e1) return false; }
                return requireLineEnd();
            }
            if (isWord("open") && isWord("startup", 1) && isWord("disk", 2)) {
                ti_ += 3;
                st.k = SK::FinderOpenWindow;
                return requireLineEnd();
            }
            if ((isWord("make") && isWord("new", 1) && isWord("folder", 2)) || (isWord("new") && isWord("folder", 1))) {
                ti_ += isWord("make") ? 3 : 2;
                st.k = SK::FinderNewFolder;
                return requireLineEnd();
            }
            if (isWord("start") && isWord("screen", 1) && isWord("saver", 2)) {
                ti_ += 3;
                st.k = SK::FinderScreenSaver;
                return requireLineEnd();
            }
            if (isWord("empty") && isWord("trash", 1)) {
                ti_ += 2;
                st.k = SK::FinderEmptyTrash;
                return requireLineEnd();
            }
        }
        if (isWord("tell") || isWord("repeat") || isWord("if")) {
            return fail("Expected end of line but found " + describe(peek()) + ".");
        }
        st.k = SK::Expr;
        st.e1 = parseExpr(); if (!st.e1) return false;
        return requireLineEnd();
    }

    std::unique_ptr<ASExpr> bin(const std::string& op, std::unique_ptr<ASExpr> a, std::unique_ptr<ASExpr> b) {
        auto e = std::make_unique<ASExpr>();
        e->k = EK::Bin; e->op = op; e->a = std::move(a); e->b = std::move(b);
        return e;
    }

    std::unique_ptr<ASExpr> parseExpr() { return parseOr(); }

    std::unique_ptr<ASExpr> parseOr() {
        auto l = parseAnd(); if (!l) return nullptr;
        while (isWord("or")) { ++ti_; auto r = parseAnd(); if (!r) return nullptr; l = bin("or", std::move(l), std::move(r)); }
        return l;
    }
    std::unique_ptr<ASExpr> parseAnd() {
        auto l = parseNot(); if (!l) return nullptr;
        while (isWord("and")) { ++ti_; auto r = parseNot(); if (!r) return nullptr; l = bin("and", std::move(l), std::move(r)); }
        return l;
    }
    std::unique_ptr<ASExpr> parseNot() {
        if (isWord("not")) {
            ++ti_;
            auto a = parseNot(); if (!a) return nullptr;
            auto e = std::make_unique<ASExpr>(); e->k = EK::Not; e->a = std::move(a);
            return e;
        }
        return parseCmp();
    }
    std::unique_ptr<ASExpr> parseCmp() {
        auto l = parseConcat(); if (!l) return nullptr;
        std::string op;
        if (isOp("=")) { ++ti_; op = "="; }
        else if (isOp("<")) { ++ti_; op = "<"; }
        else if (isOp(">")) { ++ti_; op = ">"; }
        else if (isOp("<=")) { ++ti_; op = "<="; }
        else if (isOp(">=")) { ++ti_; op = ">="; }
        else if (isWord("is")) {
            ++ti_;
            if (isWord("not")) { ++ti_; op = "!="; }
            else if (isWord("greater") && isWord("than", 1)) { ti_ += 2; op = ">"; }
            else if (isWord("less") && isWord("than", 1)) { ti_ += 2; op = "<"; }
            else if (isWord("equal") && isWord("to", 1)) { ti_ += 2; op = "="; }
            else op = "=";
        }
        if (op.empty()) return l;
        auto r = parseConcat(); if (!r) return nullptr;
        return bin(op, std::move(l), std::move(r));
    }
    std::unique_ptr<ASExpr> parseConcat() {
        auto l = parseAdd(); if (!l) return nullptr;
        while (isOp("&")) { ++ti_; auto r = parseAdd(); if (!r) return nullptr; l = bin("&", std::move(l), std::move(r)); }
        return l;
    }
    std::unique_ptr<ASExpr> parseAdd() {
        auto l = parseMul(); if (!l) return nullptr;
        while (isOp("+") || isOp("-")) {
            std::string op = peek()->text; ++ti_;
            auto r = parseMul(); if (!r) return nullptr;
            l = bin(op, std::move(l), std::move(r));
        }
        return l;
    }
    std::unique_ptr<ASExpr> parseMul() {
        auto l = parseUnary(); if (!l) return nullptr;
        while (isOp("*") || isOp("/") || isWord("mod") || isWord("div")) {
            std::string op = peek()->text; ++ti_;
            auto r = parseUnary(); if (!r) return nullptr;
            l = bin(op, std::move(l), std::move(r));
        }
        return l;
    }
    std::unique_ptr<ASExpr> parseUnary() {
        if (isOp("-")) {
            ++ti_;
            auto a = parseUnary(); if (!a) return nullptr;
            auto e = std::make_unique<ASExpr>(); e->k = EK::Neg; e->a = std::move(a);
            return e;
        }
        return parsePrimary();
    }
    std::unique_ptr<ASExpr> parsePrimary() {
        const ASToken* t = peek();
        if (!t) { fail("Expected expression but found end of line."); return nullptr; }
        auto e = std::make_unique<ASExpr>();
        if (t->kind == ASToken::Number) { e->k = EK::Num; e->num = t->num; ++ti_; return e; }
        if (t->kind == ASToken::String) { e->k = EK::Str; e->s = t->text; ++ti_; return e; }
        if (t->kind == ASToken::Op && t->text == "(") {
            ++ti_;
            auto inner = parseExpr(); if (!inner) return nullptr;
            if (!isOp(")")) { fail("Expected \")\" but found " + describe(peek()) + "."); return nullptr; }
            ++ti_;
            return inner;
        }
        if (t->kind == ASToken::Word) {
            if (t->text == "true" || t->text == "false") { e->k = EK::Bool; e->num = (t->text == "true") ? 1.0 : 0.0; ++ti_; return e; }
            if (t->text == "count" && (isWord("items", 1) || (isWord("of", 1) && isWord("items", 2)))) {
                if (tell_ != "Finder") { fail("\"count items\" must be inside tell application \"Finder\"."); return nullptr; }
                ti_ += isWord("of", 1) ? 3 : 2;
                e->k = EK::CountItems;
                return e;
            }
            if (!asIsReserved(t->text)) { e->k = EK::Var; e->s = t->text; ++ti_; return e; }
        }
        fail("Expected expression but found " + describe(t) + ".");
        return nullptr;
    }
};

struct ASHost {
    std::function<void(int)> beep;
    std::function<void(const std::string&, const std::string&)> say;
    std::function<void(const std::string&)> dialog;
    std::function<bool(const std::string&, std::string&)> openWindow;
    std::function<std::string()> newFolder;
    std::function<void()> screenSaver;
    std::function<void()> emptyTrash;
    std::function<int()> countItems;
    std::function<void(const std::string&)> openLocation;
    std::function<void(const std::string&)> log;
};

class ASInterp {
public:
    explicit ASInterp(ASHost& h) : host_(h) {}
    std::vector<std::pair<std::string, ASValue>> vars;

    bool run(const std::vector<ASStmt>& prog, ASValue& result, bool& hasResult, std::string& err, int& errLine) {
        bool ret = false;
        hasResult_ = false;
        bool ok = exec(prog, ret);
        result = last_;
        hasResult = hasResult_;
        if (!ok) { err = err_; errLine = errLine_; }
        return ok;
    }

private:
    ASHost& host_;
    int steps_ = 0;
    int line_ = 0;
    std::string err_;
    int errLine_ = 0;
    ASValue last_;
    bool hasResult_ = false;

    bool fail(const std::string& m) { if (err_.empty()) { err_ = m; errLine_ = line_; } return false; }

    ASValue* lookup(const std::string& n) {
        for (auto& kv : vars) if (kv.first == n) return &kv.second;
        return nullptr;
    }
    void assign(const std::string& n, const ASValue& v) {
        if (ASValue* p = lookup(n)) *p = v;
        else vars.emplace_back(n, v);
    }

    bool toText(const ASExpr& e, std::string& out) {
        ASValue v;
        if (!eval(e, v)) return false;
        out = asToText(v);
        return true;
    }

    bool exec(const std::vector<ASStmt>& block, bool& ret) {
        for (const auto& st : block) {
            line_ = st.line;
            if (++steps_ > 20000) return fail("Script stopped: too many steps (possible endless loop).");
            switch (st.k) {
                case SK::Beep: {
                    int n = 1;
                    if (st.e1) {
                        ASValue v; double d = 0;
                        if (!eval(*st.e1, v)) return false;
                        if (!asToNumber(v, d)) return fail("Can't make " + asDisplay(v) + " into type number.");
                        n = std::clamp(static_cast<int>(d), 0, 10);
                    }
                    host_.log(n == 1 ? "beep" : ("beep " + std::to_string(n)));
                    host_.beep(n);
                    break;
                }
                case SK::Say: {
                    std::string text, voice;
                    if (!toText(*st.e1, text)) return false;
                    if (st.e2 && !toText(*st.e2, voice)) return false;
                    host_.log("say \"" + text + "\"" + (voice.empty() ? "" : (" using \"" + voice + "\"")));
                    host_.say(text, voice);
                    break;
                }
                case SK::Dialog: {
                    std::string text;
                    if (!toText(*st.e1, text)) return false;
                    host_.log("display dialog \"" + text + "\"");
                    host_.dialog(text);
                    last_ = ASValue::string("OK");
                    hasResult_ = true;
                    break;
                }
                case SK::Set: {
                    ASValue v;
                    if (!eval(*st.e1, v)) return false;
                    assign(st.var, v);
                    last_ = v;
                    hasResult_ = true;
                    break;
                }
                case SK::Repeat: {
                    ASValue v; double d = 0;
                    if (!eval(*st.e1, v)) return false;
                    if (!asToNumber(v, d)) return fail("Can't make " + asDisplay(v) + " into type number.");
                    int n = std::clamp(static_cast<int>(d), 0, 10000);
                    for (int i = 0; i < n; ++i) {
                        if (!exec(st.body, ret)) return false;
                        if (ret) return true;
                    }
                    break;
                }
                case SK::RepeatWith: {
                    ASValue a, b; double from = 0, to = 0;
                    if (!eval(*st.e1, a) || !eval(*st.e2, b)) return false;
                    if (!asToNumber(a, from)) return fail("Can't make " + asDisplay(a) + " into type number.");
                    if (!asToNumber(b, to)) return fail("Can't make " + asDisplay(b) + " into type number.");
                    long long f = std::llround(from), t = std::llround(to);
                    if (t - f > 10000) t = f + 10000;
                    for (long long i = f; i <= t; ++i) {
                        assign(st.var, ASValue::number(static_cast<double>(i)));
                        if (!exec(st.body, ret)) return false;
                        if (ret) return true;
                    }
                    break;
                }
                case SK::If: {
                    ASValue c;
                    if (!eval(*st.e1, c)) return false;
                    bool truth = (c.type == ASValue::Bool) ? c.b : (c.type == ASValue::Num ? c.num != 0.0 : !c.str.empty());
                    if (c.type == ASValue::Str) return fail("Can't make " + asDisplay(c) + " into type boolean.");
                    if (!exec(truth ? st.body : st.elseBody, ret)) return false;
                    if (ret) return true;
                    break;
                }
                case SK::Return: {
                    if (st.e1) {
                        ASValue v;
                        if (!eval(*st.e1, v)) return false;
                        last_ = v;
                        hasResult_ = true;
                    }
                    ret = true;
                    return true;
                }
                case SK::Expr: {
                    ASValue v;
                    if (!eval(*st.e1, v)) return false;
                    last_ = v;
                    hasResult_ = true;
                    break;
                }
                case SK::FinderOpenWindow: {
                    std::string name = "Macintosh HD";
                    if (st.e1 && !toText(*st.e1, name)) return false;
                    host_.log("tell application \"Finder\": open window \"" + name + "\"");
                    std::string e;
                    if (!host_.openWindow(name, e)) return fail(e);
                    break;
                }
                case SK::FinderNewFolder: {
                    host_.log("tell application \"Finder\": make new folder");
                    last_ = ASValue::string(host_.newFolder());
                    hasResult_ = true;
                    break;
                }
                case SK::FinderScreenSaver:
                    host_.log("tell application \"Finder\": start screen saver");
                    host_.screenSaver();
                    break;
                case SK::FinderEmptyTrash:
                    host_.log("tell application \"Finder\": empty trash");
                    host_.emptyTrash();
                    break;
                case SK::OpenLocation: {
                    std::string url;
                    if (!toText(*st.e1, url)) return false;
                    host_.log("tell application \"MacWeb\": open location \"" + url + "\"");
                    host_.openLocation(url);
                    break;
                }
            }
        }
        return true;
    }

    bool eval(const ASExpr& e, ASValue& out) {
        switch (e.k) {
            case EK::Num: out = ASValue::number(e.num); return true;
            case EK::Str: out = ASValue::string(e.s); return true;
            case EK::Bool: out = ASValue::boolean(e.num != 0.0); return true;
            case EK::CountItems: out = ASValue::number(host_.countItems()); return true;
            case EK::Var: {
                ASValue* v = lookup(e.s);
                if (!v) return fail("The variable " + e.s + " is not defined.");
                out = *v;
                return true;
            }
            case EK::Neg: {
                ASValue a; double d = 0;
                if (!eval(*e.a, a)) return false;
                if (!asToNumber(a, d)) return fail("Can't make " + asDisplay(a) + " into type number.");
                out = ASValue::number(-d);
                return true;
            }
            case EK::Not: {
                ASValue a;
                if (!eval(*e.a, a)) return false;
                if (a.type != ASValue::Bool) return fail("Can't make " + asDisplay(a) + " into type boolean.");
                out = ASValue::boolean(!a.b);
                return true;
            }
            case EK::Bin: {
                ASValue a, b;
                if (!eval(*e.a, a) || !eval(*e.b, b)) return false;
                const std::string& op = e.op;
                if (op == "&") { out = ASValue::string(asToText(a) + asToText(b)); return true; }
                if (op == "and" || op == "or") {
                    if (a.type != ASValue::Bool || b.type != ASValue::Bool) return fail("Can't make value into type boolean.");
                    out = ASValue::boolean(op == "and" ? (a.b && b.b) : (a.b || b.b));
                    return true;
                }
                double x = 0, y = 0;
                bool nx = asToNumber(a, x), ny = asToNumber(b, y);
                if (op == "=" || op == "!=" || op == "<" || op == ">" || op == "<=" || op == ">=") {
                    int cmp = 0;
                    if (nx && ny) cmp = (x < y) ? -1 : (x > y ? 1 : 0);
                    else if (a.type == ASValue::Bool && b.type == ASValue::Bool) cmp = (a.b == b.b) ? 0 : 1;
                    else {
                        std::string sa = asLower(asToText(a)), sb = asLower(asToText(b));
                        cmp = (sa < sb) ? -1 : (sa > sb ? 1 : 0);
                    }
                    bool r = (op == "=") ? cmp == 0 : (op == "!=") ? cmp != 0 : (op == "<") ? cmp < 0
                           : (op == ">") ? cmp > 0 : (op == "<=") ? cmp <= 0 : cmp >= 0;
                    out = ASValue::boolean(r);
                    return true;
                }
                if (!nx) return fail("Can't make " + asDisplay(a) + " into type number.");
                if (!ny) return fail("Can't make " + asDisplay(b) + " into type number.");
                if (op == "+") out = ASValue::number(x + y);
                else if (op == "-") out = ASValue::number(x - y);
                else if (op == "*") out = ASValue::number(x * y);
                else if (op == "/" || op == "div" || op == "mod") {
                    if (y == 0.0) return fail("Can't divide " + asNumberText(x) + " by zero.");
                    if (op == "/") out = ASValue::number(x / y);
                    else if (op == "div") out = ASValue::number(std::trunc(x / y));
                    else out = ASValue::number(std::fmod(x, y));
                } else {
                    return fail("Unknown operator \"" + op + "\".");
                }
                return true;
            }
        }
        return fail("Unknown expression.");
    }
};

struct ScriptPresetDef {
    const char* name;
    const char* source;
};

const ScriptPresetDef kScriptPresets[] = {
    {"Hello Mac",
     "-- Greet the user the System 7 way\n"
     "set greeting to \"Hello from Mac OS 7.5.5\"\n"
     "display dialog greeting\n"
     "return greeting & \"!\"\n"},
    {"Countdown",
     "-- Beep three times, then announce it\n"
     "set total to 0\n"
     "repeat with i from 1 to 3\n"
     "  beep\n"
     "  set total to total + i\n"
     "end repeat\n"
     "say \"Countdown complete\" using \"Victoria\"\n"
     "return total\n"},
    {"Finder Tour",
     "tell application \"Finder\"\n"
     "  open window \"Macintosh HD\"\n"
     "  make new folder\n"
     "  set n to count items\n"
     "end tell\n"
     "return \"Items on disk: \" & n\n"},
    {"Web Trip",
     "tell application \"MacWeb\"\n"
     "  open location \"about:jstest\"\n"
     "end tell\n"
     "return \"Opened the QuickJS demo\"\n"},
    {"Math & Logic",
     "set x to 6 * 7\n"
     "if x > 40 then\n"
     "  set verdict to \"big\"\n"
     "else\n"
     "  set verdict to \"small\"\n"
     "end if\n"
     "return verdict & \" \" & x\n"},
};
constexpr int kScriptPresetCount = static_cast<int>(sizeof(kScriptPresets) / sizeof(kScriptPresets[0]));

} // namespace

int MacDesktop::scriptPresetCount() { return kScriptPresetCount; }

void MacDesktop::loadScriptPreset(int idx) {
    scriptPreset_ = ((idx % kScriptPresetCount) + kScriptPresetCount) % kScriptPresetCount;
    scriptSource_ = kScriptPresets[scriptPreset_].source;
    scriptCursor_ = scriptSource_.size();
    scriptScrollLine_ = 0;
    scriptErrorLine_ = 0;
    scriptError_.clear();
    scriptStatus_ = std::string("Loaded sample: ") + kScriptPresets[scriptPreset_].name;
    dirty_ = true;
}

void MacDesktop::openScriptEditor() {
    openOrFocusWindow(DeskWinKind::ScriptEditor, "Script Editor", defaultRectForKind(DeskWinKind::ScriptEditor));
}

void MacDesktop::setScriptSource(const std::string& src) {
    scriptSource_ = src;
    scriptCursor_ = scriptSource_.size();
    scriptScrollLine_ = 0;
    scriptErrorLine_ = 0;
    scriptError_.clear();
    dirty_ = true;
}

bool MacDesktop::checkScriptSyntax() {
    ASParser parser(scriptSource_);
    std::vector<ASStmt> prog;
    std::string err;
    int line = 0;
    scriptError_.clear();
    scriptErrorLine_ = 0;
    if (!parser.parse(prog, err, line)) {
        scriptError_ = "Syntax Error (line " + std::to_string(line) + "): " + err;
        scriptErrorLine_ = line;
        scriptStatus_ = "Syntax error";
        if (onBeep) onBeep();
        dirty_ = true;
        return false;
    }
    scriptStatus_ = "Syntax OK";
    dirty_ = true;
    return true;
}

bool MacDesktop::runScript() {
    scriptLog_.clear();
    scriptResult_.clear();
    scriptVars_.clear();
    if (!checkScriptSyntax()) return false;
    ASParser parser(scriptSource_);
    std::vector<ASStmt> prog;
    std::string perr;
    int pline = 0;
    parser.parse(prog, perr, pline);

    ASHost host;
    host.log = [this](const std::string& l) { if (scriptLog_.size() < 200) scriptLog_.push_back(l); };
    host.beep = [this](int n) {
        scriptBeeps_ += n;
        for (int i = 0; i < std::min(n, 10); ++i) playAlertSound();
    };
    host.say = [this](const std::string& text, const std::string& voice) {
        int v = speechVoice_;
        std::string lv = asLower(voice);
        for (int i = 0; i < 4; ++i) if (lv == asLower(speechVoiceName(i))) v = i;
        static const double kWpm[4] = {180.0, 170.0, 150.0, 160.0};
        static const double kPitch[4] = {46.0, 62.0, 50.0, 56.0};
        if (auto* aud = tb_.audio()) aud->playSpeech(text, v, kWpm[v], kPitch[v]);
        scriptLastSpeech_ = text;
    };
    host.dialog = [this](const std::string& msg) {
        scriptLastDialog_ = msg;
        openOrFocusWindow(DeskWinKind::ScriptDialog, "Script Editor", defaultRectForKind(DeskWinKind::ScriptDialog));
    };
    host.openWindow = [this](const std::string& name, std::string& err) {
        std::string ln = asLower(name);
        if (ln == "macintosh hd" || ln == "startup disk") {
            openOrFocusWindow(DeskWinKind::FinderHD, "Macintosh HD", defaultRectForKind(DeskWinKind::FinderHD));
            return true;
        }
        if (ln == "trash") {
            openOrFocusWindow(DeskWinKind::FinderTrash, "Trash", defaultRectForKind(DeskWinKind::FinderTrash));
            return true;
        }
        int fid = userFolderIdByName(name);
        if (fid > 0) {
            openUserFolderById(fid, name);
            return true;
        }
        err = "Finder got an error: Can't get window \"" + name + "\".";
        return false;
    };
    host.newFolder = [this]() {
        openOrFocusWindow(DeskWinKind::FinderHD, "Macintosh HD", defaultRectForKind(DeskWinKind::FinderHD));
        createNewFolderInActiveFinder();
        std::string nm = hdItems_.empty() ? std::string("untitled folder") : hdItems_.back().name;
        return "folder \"" + nm + "\" of startup disk";
    };
    host.screenSaver = [this]() { startScreenSaver(); };
    host.emptyTrash = [this]() { if (!trashItems_.empty()) confirmEmptyTrash(); };
    host.countItems = [this]() { return static_cast<int>(hdItems_.size()); };
    host.openLocation = [this](const std::string& url) {
        webUrlInput_ = url;
        openOrFocusWindow(DeskWinKind::WebBrowser, "MacWeb 7.5 (litehtml + QuickJS)", defaultRectForKind(DeskWinKind::WebBrowser));
        tb_.webEngine().navigate(url);
        webUrlInput_ = tb_.webEngine().currentUrl().empty() ? url : tb_.webEngine().currentUrl();
        webUrlCursor_ = webUrlSelAnchor_ = webUrlInput_.size();
        syncActiveWebTabFromEngine();
    };

    ASInterp interp(host);
    ASValue result;
    bool hasResult = false;
    std::string err;
    int eline = 0;
    bool ok = interp.run(prog, result, hasResult, err, eline);
    for (const auto& kv : interp.vars) scriptVars_.emplace_back(kv.first, asDisplay(kv.second));
    if (!ok) {
        scriptError_ = "Execution Error (line " + std::to_string(eline) + "): " + err;
        scriptErrorLine_ = eline;
        scriptStatus_ = "Execution error";
        if (onBeep) onBeep();
        dirty_ = true;
        return false;
    }
    scriptResult_ = hasResult ? asDisplay(result) : std::string();
    scriptStatus_ = "Script ran successfully";
    dirty_ = true;
    return true;
}

void MacDesktop::stopScript() {
    scriptStatus_ = "Stopped";
    dirty_ = true;
}

std::string MacDesktop::scriptVariable(const std::string& name) const {
    std::string ln = asLower(name);
    for (const auto& kv : scriptVars_) if (kv.first == ln) return kv.second;
    return "";
}

void MacDesktop::renderScriptEditor(const DeskWindow& w, bool active) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();
    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {226, 228, 240});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Toolbar: Check Syntax | Run | Stop | Clear | Sample preset
    qd_.drawButton({4, 8, 24, 106}, "Check Syntax", false);
    qd_.drawButton({4, 112, 24, 158}, "Run", true);
    qd_.drawButton({4, 164, 24, 210}, "Stop", false);
    qd_.drawButton({4, 216, 24, 262}, "Clear", false);
    qd_.drawButton({4, 270, 24, static_cast<int16_t>(width - 8)},
                   std::string("Sample: ") + kScriptPresets[scriptPreset_].name, false);

    // Source pane with AppleScript syntax coloring
    MacRect src = {30, 8, static_cast<int16_t>(height - 118), static_cast<int16_t>(width - 8)};
    qd_.fillRect(src, QuickDraw::PAT_WHITE);
    qd_.frameRect(src);
    const int cw = BitmapFonts::charWidth(FONT_MONACO, 'm');
    const int lh = BitmapFonts::lineHeight(FONT_MONACO) + 1;
    const int asc = BitmapFonts::fontAscent(FONT_MONACO);
    int visLines = std::max(1, (src.height() - 6) / lh);

    std::vector<std::string> lines;
    {
        size_t pos = 0;
        while (true) {
            size_t nl = scriptSource_.find('\n', pos);
            lines.push_back(scriptSource_.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos));
            if (nl == std::string::npos) break;
            pos = nl + 1;
        }
    }
    size_t cur = std::min(scriptCursor_, scriptSource_.size());
    int curLine = 0, curCol = 0;
    for (size_t i = 0; i < cur; ++i) {
        if (scriptSource_[i] == '\n') { ++curLine; curCol = 0; } else ++curCol;
    }

    MacRect savedClip = qd_.state().clipRect;
    MacRect sClip = {
        static_cast<int16_t>(std::max<int>(savedClip.top, w.rect.top + src.top + 1)),
        static_cast<int16_t>(std::max<int>(savedClip.left, w.rect.left + src.left + 1)),
        static_cast<int16_t>(std::min<int>(savedClip.bottom, w.rect.top + src.bottom - 1)),
        static_cast<int16_t>(std::min<int>(savedClip.right, w.rect.left + src.right - 1))
    };
    qd_.setClipRect(sClip);
    qd_.state().txFont = FONT_MONACO;
    qd_.state().txMode = srcOr;
    static const char* const kKeywords[] = {"tell", "end", "repeat", "times", "with", "from", "to", "if", "then",
                                            "else", "set", "return", "display", "dialog", "say", "using", "beep",
                                            "application", "and", "or", "not", "is", "mod", "div", "true", "false",
                                            "open", "location", "window", "make", "new", "folder", "start", "screen",
                                            "saver", "count", "items", "of", "empty", "trash", "startup", "disk"};
    auto isKeyword = [&](const std::string& wd) {
        std::string lw = asLower(wd);
        for (const char* k : kKeywords) if (lw == k) return true;
        return false;
    };
    for (int vi = 0; vi < visLines; ++vi) {
        int lnIdx = scriptScrollLine_ + vi;
        if (lnIdx >= static_cast<int>(lines.size())) break;
        int y = src.top + 4 + vi * lh;
        if (lnIdx + 1 == scriptErrorLine_ && qd_.colorMode()) {
            qd_.fillRectRGB({static_cast<int16_t>(y), static_cast<int16_t>(src.left + 1),
                             static_cast<int16_t>(y + lh), static_cast<int16_t>(src.right - 1)}, {255, 222, 222});
        }
        const std::string& ln = lines[static_cast<size_t>(lnIdx)];
        size_t i = 0;
        while (i < ln.size()) {
            size_t j = i;
            RGBColor col = {0, 0, 0};
            uint8_t face = STYLE_PLAIN;
            if (ln[i] == '-' && i + 1 < ln.size() && ln[i + 1] == '-') {
                j = ln.size();
                col = {62, 130, 72};
                face = STYLE_ITALIC;
            } else if (ln[i] == '"') {
                size_t e = ln.find('"', i + 1);
                j = (e == std::string::npos) ? ln.size() : e + 1;
                col = {168, 40, 40};
            } else if (std::isalpha(static_cast<unsigned char>(ln[i]))) {
                while (j < ln.size() && (std::isalnum(static_cast<unsigned char>(ln[j])) || ln[j] == '_')) ++j;
                if (isKeyword(ln.substr(i, j - i))) { col = {24, 48, 196}; face = qd_.colorMode() ? STYLE_PLAIN : STYLE_UNDERLINE; }
            } else if (std::isdigit(static_cast<unsigned char>(ln[i]))) {
                while (j < ln.size() && (std::isdigit(static_cast<unsigned char>(ln[j])) || ln[j] == '.')) ++j;
                col = {136, 52, 168};
            } else {
                ++j;
            }
            if (qd_.colorMode()) qd_.setForeColor(col);
            qd_.state().txFace = face;
            qd_.drawStringAt(static_cast<int16_t>(src.left + 6 + static_cast<int>(i) * cw), static_cast<int16_t>(y + asc),
                             ln.substr(i, j - i));
            qd_.state().txFace = STYLE_PLAIN;
            i = j;
        }
        qd_.setForeColor({0, 0, 0});
    }
    if (active && caretVisible() && curLine >= scriptScrollLine_ && curLine < scriptScrollLine_ + visLines) {
        int cx = src.left + 6 + curCol * cw;
        int cy = src.top + 4 + (curLine - scriptScrollLine_) * lh;
        qd_.moveTo(static_cast<int16_t>(cx), static_cast<int16_t>(cy));
        qd_.lineTo(static_cast<int16_t>(cx), static_cast<int16_t>(cy + lh - 1));
    }
    qd_.setClipRect(savedClip);

    // Status line + Result pane
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(10, static_cast<int16_t>(height - 104), scriptStatus_);
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(10, static_cast<int16_t>(height - 90), "Result");
    MacRect res = {static_cast<int16_t>(height - 84), 8, static_cast<int16_t>(height - 8), static_cast<int16_t>(width - 8)};
    qd_.fillRect(res, QuickDraw::PAT_WHITE);
    qd_.frameRect(res);
    MacRect rClip = {
        static_cast<int16_t>(std::max<int>(savedClip.top, w.rect.top + res.top + 1)),
        static_cast<int16_t>(std::max<int>(savedClip.left, w.rect.left + res.left + 1)),
        static_cast<int16_t>(std::min<int>(savedClip.bottom, w.rect.top + res.bottom - 1)),
        static_cast<int16_t>(std::min<int>(savedClip.right, w.rect.left + res.right - 1))
    };
    qd_.setClipRect(rClip);
    qd_.state().txFont = FONT_MONACO;
    int ry = res.top + 4 + asc;
    if (!scriptError_.empty()) {
        if (qd_.colorMode()) qd_.setForeColor({190, 30, 30});
        qd_.drawStringAt(14, static_cast<int16_t>(ry), scriptError_);
        qd_.setForeColor({0, 0, 0});
        ry += lh;
    } else if (!scriptResult_.empty()) {
        qd_.drawStringAt(14, static_cast<int16_t>(ry), "--> " + scriptResult_);
        ry += lh;
    }
    if (qd_.colorMode()) qd_.setForeColor({96, 100, 120});
    size_t startLog = scriptLog_.size() > 4 ? scriptLog_.size() - 4 : 0;
    for (size_t i = startLog; i < scriptLog_.size() && ry < res.bottom; ++i) {
        qd_.drawStringAt(14, static_cast<int16_t>(ry), scriptLog_[i]);
        ry += lh;
    }
    qd_.setForeColor({0, 0, 0});
    qd_.setClipRect(savedClip);
}

void MacDesktop::handleScriptEditorClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();
    if (ly >= 4 && ly <= 24) {
        if (lx >= 8 && lx <= 106) checkScriptSyntax();
        else if (lx >= 112 && lx <= 158) runScript();
        else if (lx >= 164 && lx <= 210) stopScript();
        else if (lx >= 216 && lx <= 262) { scriptResult_.clear(); scriptError_.clear(); scriptLog_.clear(); scriptErrorLine_ = 0; scriptStatus_ = "Cleared"; }
        else if (lx >= 270 && lx <= width - 8) loadScriptPreset(scriptPreset_ + 1);
        return;
    }
    if (ly >= 30 && ly <= height - 118) {
        const int cw = std::max(1, BitmapFonts::charWidth(FONT_MONACO, 'm'));
        const int lh = BitmapFonts::lineHeight(FONT_MONACO) + 1;
        int line = scriptScrollLine_ + std::max(0, (ly - 34) / lh);
        int col = std::max(0, (lx - 14 + cw / 2) / cw);
        size_t pos = 0;
        int cl = 0;
        while (cl < line && pos < scriptSource_.size()) {
            if (scriptSource_[pos] == '\n') ++cl;
            ++pos;
        }
        int c = 0;
        while (c < col && pos < scriptSource_.size() && scriptSource_[pos] != '\n') { ++pos; ++c; }
        scriptCursor_ = pos;
    }
}

void MacDesktop::handleScriptEditorKey(uint8_t ascii) {
    size_t& cur = scriptCursor_;
    cur = std::min(cur, scriptSource_.size());
    auto lineStart = [&](size_t p) { while (p > 0 && scriptSource_[p - 1] != '\n') --p; return p; };
    if (ascii == 8) {
        if (cur > 0) { scriptSource_.erase(cur - 1, 1); --cur; }
    } else if (ascii == 127) {
        if (cur < scriptSource_.size()) scriptSource_.erase(cur, 1);
    } else if (ascii == '\r' || ascii == '\n') {
        size_t ls = lineStart(cur);
        std::string indent;
        while (ls + indent.size() < scriptSource_.size() && scriptSource_[ls + indent.size()] == ' ') indent.push_back(' ');
        scriptSource_.insert(cur, "\n" + indent);
        cur += 1 + indent.size();
    } else if (ascii == 9) {
        scriptSource_.insert(cur, "  ");
        cur += 2;
    } else if (ascii == 28) {
        if (cur > 0) --cur;
    } else if (ascii == 29) {
        if (cur < scriptSource_.size()) ++cur;
    } else if (ascii == 30 || ascii == 31) {
        size_t ls = lineStart(cur);
        size_t col = cur - ls;
        if (ascii == 30) {
            if (ls == 0) { cur = 0; }
            else {
                size_t pls = lineStart(ls - 1);
                cur = std::min(pls + col, ls - 1);
            }
        } else {
            size_t nl = scriptSource_.find('\n', cur);
            if (nl == std::string::npos) { cur = scriptSource_.size(); }
            else {
                size_t nls = nl + 1;
                size_t nle = scriptSource_.find('\n', nls);
                if (nle == std::string::npos) nle = scriptSource_.size();
                cur = std::min(nls + col, nle);
            }
        }
    } else if (ascii >= 32 && ascii < 127) {
        scriptSource_.insert(cur, 1, static_cast<char>(ascii));
        ++cur;
    } else {
        return;
    }
    scriptErrorLine_ = 0;
    // Keep the caret line visible
    int curLine = 0;
    for (size_t i = 0; i < cur; ++i) if (scriptSource_[i] == '\n') ++curLine;
    if (const DeskWindow* w = topWindow()) {
        int lh = BitmapFonts::lineHeight(FONT_MONACO) + 1;
        int visLines = std::max(1, (w->rect.height() - 118 - 30 - 6) / lh);
        if (curLine < scriptScrollLine_) scriptScrollLine_ = curLine;
        else if (curLine >= scriptScrollLine_ + visLines) scriptScrollLine_ = curLine - visLines + 1;
    }
    dirty_ = true;
}

void MacDesktop::renderScriptDialog(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();
    qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);
    // Original "speech bubble" script badge
    MacRect badge = {16, 16, 48, 48};
    if (qd_.colorMode()) qd_.fillRectRGB(badge, {72, 118, 204});
    else qd_.fillRect(badge, QuickDraw::PAT_BLACK);
    qd_.frameRect(badge);
    qd_.state().txFont = FONT_CHICAGO;
    qd_.state().txMode = srcBic;
    qd_.drawCenteredString(badge, "AS");
    qd_.state().txMode = srcOr;

    qd_.state().txFont = FONT_GENEVA;
    std::string msg = scriptLastDialog_;
    int y = 26;
    while (!msg.empty() && y < height - 36) {
        size_t take = msg.size();
        while (take > 1 && BitmapFonts::stringWidth(FONT_GENEVA, msg.substr(0, take)) > width - 80) {
            size_t sp = msg.rfind(' ', take - 1);
            take = (sp == std::string::npos || sp == 0) ? take - 1 : sp;
        }
        qd_.drawStringAt(62, static_cast<int16_t>(y), msg.substr(0, take));
        msg = (take < msg.size()) ? msg.substr(take + (msg[take] == ' ' ? 1 : 0)) : std::string();
        y += 14;
    }
    qd_.drawButton({static_cast<int16_t>(height - 30), static_cast<int16_t>(width - 84),
                    static_cast<int16_t>(height - 10), static_cast<int16_t>(width - 14)}, "OK", true);
}


// =========================================================================
// Page Setup, Print & PrintMonitor background spooler
// =========================================================================


// --- lines 20312..20671 ---
bool MacDesktop::printableSourceForTopWindow(std::string& docName, std::string& source, int& pages) const {
    const DeskWindow* tw = nullptr;
    for (int i = static_cast<int>(windows_.size()) - 1; i >= 0; --i) {
        const auto& w = windows_[static_cast<size_t>(i)];
        if (!w.visible) continue;
        if (w.kind == DeskWinKind::PageSetupDialog || w.kind == DeskWinKind::PrintDialog ||
            w.kind == DeskWinKind::PrintMonitor) continue;
        tw = &w;
        break;
    }
    if (!tw || tw->shaded) return false;
    switch (tw->kind) {
        case DeskWinKind::TeachText: {
            docName = textDocTitle_.empty() ? std::string("Untitled") : textDocTitle_;
            source = "SimpleText";
            int lines = 1 + static_cast<int>(std::count(textDoc_.begin(), textDoc_.end(), '\n'));
            pages = std::max(1, (lines + 49) / 50);
            return true;
        }
        case DeskWinKind::NotePad: {
            docName = "Note Pad";
            source = "Note Pad";
            pages = 0;
            for (const auto& pg : notePages_) if (!pg.empty()) ++pages;
            pages = std::max(1, pages);
            return true;
        }
        case DeskWinKind::MacPaint:
            docName = "untitled painting";
            source = "MacPaint";
            pages = 1;
            return true;
        case DeskWinKind::Stickies: {
            const StickyNote* sn = stickyNoteForWindow(*tw);
            docName = "Sticky Note " + std::to_string(sn ? sn->id : 1);
            source = "Stickies";
            pages = 1;
            return true;
        }
        case DeskWinKind::WebBrowser: {
            const auto& web = tb_.webEngine();
            docName = web.pageTitle().empty() ? web.currentUrl() : web.pageTitle();
            source = "MacWeb";
            pages = std::max(1, web.contentHeight() / 700 + 1);
            return true;
        }
        default:
            return false;
    }
}

void MacDesktop::openPageSetup() {
    openOrFocusWindow(DeskWinKind::PageSetupDialog, "Page Setup", defaultRectForKind(DeskWinKind::PageSetupDialog));
}

bool MacDesktop::openPrintDialog() {
    std::string doc, src;
    int pages = 1;
    if (!printableSourceForTopWindow(doc, src, pages)) {
        showToast("There is nothing to print in the active window.");
        if (onBeep) onBeep();
        return false;
    }
    printDocName_ = doc;
    printSource_ = src;
    printDocPages_ = pages;
    printAllPages_ = true;
    printFrom_ = 1;
    printTo_ = pages;
    openOrFocusWindow(DeskWinKind::PrintDialog, "Print", defaultRectForKind(DeskWinKind::PrintDialog));
    return true;
}

bool MacDesktop::submitPrintJob() {
    if (printDocName_.empty()) return false;
    PrintJobInfo job;
    job.docName = printDocName_;
    job.source = printSource_;
    job.pages = printAllPages_ ? printDocPages_ : std::max(1, std::min(printTo_, printDocPages_) - printFrom_ + 1);
    job.copies = printCopies_;
    job.totalSheets = job.pages * job.copies;
    job.toFile = printToFile_;
    printQueue_.push_back(job);
    for (int i = static_cast<int>(windows_.size()) - 1; i >= 0; --i) {
        if (windows_[static_cast<size_t>(i)].kind == DeskWinKind::PrintDialog) closeWindow(windows_[static_cast<size_t>(i)].id);
    }
    openOrFocusWindow(DeskWinKind::PrintMonitor, "PrintMonitor", defaultRectForKind(DeskWinKind::PrintMonitor));
    showToast("Printing '" + job.docName + "' in the background...");
    dirty_ = true;
    return true;
}

bool MacDesktop::cancelCurrentPrintJob() {
    if (printQueue_.empty()) return false;
    std::string nm = printQueue_.front().docName;
    printQueue_.erase(printQueue_.begin());
    printJobsCancelled_++;
    showToast("Printing of '" + nm + "' was cancelled.");
    dirty_ = true;
    return true;
}

void MacDesktop::tickPrintMonitor() {
    if (printQueue_.empty()) return;
    auto& j = printQueue_.front();
    if (++j.tickInSheet >= kTicksPerPrintedSheet) {
        j.tickInSheet = 0;
        j.sheetsDone++;
    }
    if ((frameCount_ % 3) == 0) dirty_ = true; // Animate PrintMonitor progress stripes
    if (j.sheetsDone < j.totalSheets) return;
    PrintJobInfo done = j;
    printQueue_.erase(printQueue_.begin());
    printJobsCompleted_++;
    if (done.toFile) {
        std::string base = done.docName + ".ps";
        std::string nm = base;
        auto taken = [&](const std::string& n) { for (const auto& it : hdItems_) if (it.name == n) return true; return false; };
        for (int k = 2; taken(nm) && k < 999; ++k) nm = done.docName + " " + std::to_string(k) + ".ps";
        HDItem ps;
        ps.name = nm;
        ps.iconType = 2;
        ps.actionId = "ps:" + nm;
        ps.fileType = fourCC("TEXT");
        ps.creator = fourCC("ttxt");
        ps.sizeBytes = static_cast<uint32_t>(done.pages) * 14336u;
        ps.userCreated = true;
        hdItems_.push_back(std::move(ps));
        showToast("Saved PostScript file '" + nm + "' to Macintosh HD.");
    } else {
        showToast("'" + done.docName + "' finished printing.");
    }
    dirty_ = true;
}

void MacDesktop::renderPageSetup(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();
    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {236, 236, 244});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);
    auto radio = [&](int x, int y, const std::string& lbl, bool on) {
        MacRect cr = {static_cast<int16_t>(y), static_cast<int16_t>(x), static_cast<int16_t>(y + 11), static_cast<int16_t>(x + 11)};
        qd_.fillOval(cr, QuickDraw::PAT_WHITE);
        qd_.frameOval(cr);
        if (on) qd_.fillOval({static_cast<int16_t>(y + 3), static_cast<int16_t>(x + 3), static_cast<int16_t>(y + 8), static_cast<int16_t>(x + 8)}, QuickDraw::PAT_BLACK);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(static_cast<int16_t>(x + 16), static_cast<int16_t>(y + 9), lbl);
    };
    qd_.state().txFont = FONT_CHICAGO;
    qd_.state().txMode = srcOr;
    qd_.drawStringAt(14, 20, chooserDriverName() + " Page Setup");
    qd_.moveTo(10, 26); qd_.lineTo(static_cast<int16_t>(width - 10), 26);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(14, 42, "Paper:");
    static const char* kPaper[3] = {"US Letter (8.5 x 11 in)", "A4 (210 x 297 mm)", "US Legal (8.5 x 14 in)"};
    for (int i = 0; i < 3; ++i) radio(20, 48 + i * 18, kPaper[i], paperSize_ == i);

    qd_.drawStringAt(214, 42, "Orientation:");
    MacRect por = {48, 214, 104, 264};
    MacRect lan = {56, 276, 96, 346};
    for (int i = 0; i < 2; ++i) {
        MacRect r = (i == 0) ? por : lan;
        bool sel = (pageLandscape_ == (i == 1));
        MacRect frame = {static_cast<int16_t>(r.top - 3), static_cast<int16_t>(r.left - 3), static_cast<int16_t>(r.bottom + 3), static_cast<int16_t>(r.right + 3)};
        if (sel) {
            if (qd_.colorMode()) qd_.fillRectRGB(frame, {176, 206, 250});
            else qd_.fillRect(frame, QuickDraw::PAT_LTGRAY);
        }
        qd_.fillRect(r, QuickDraw::PAT_WHITE);
        qd_.frameRect(r);
        // Little text lines on the page thumbnail
        for (int ln = 0; ln < 4; ++ln) {
            int ly = r.top + 8 + ln * 7;
            if (ly > r.bottom - 6) break;
            qd_.moveTo(static_cast<int16_t>(r.left + 6), static_cast<int16_t>(ly));
            qd_.lineTo(static_cast<int16_t>(r.right - 6 - (ln == 3 ? 12 : 0)), static_cast<int16_t>(ly));
        }
    }
    qd_.drawCenteredString({108, 210, 122, 268}, "Portrait");
    qd_.drawCenteredString({108, 272, 122, 350}, "Landscape");

    qd_.drawStringAt(20, 116, "Scale:");
    qd_.drawButton({104, 70, 122, 92}, "-", false);
    char sbuf[16];
    std::snprintf(sbuf, sizeof(sbuf), "%d %%", printScale_);
    qd_.drawCenteredString({104, 94, 122, 138}, sbuf);
    qd_.drawButton({104, 140, 122, 162}, "+", false);

    static const char* kPaperShort[3] = {"US Letter", "A4", "US Legal"};
    std::string summary = std::string(kPaperShort[paperSize_]) + ", " + (pageLandscape_ ? "Landscape" : "Portrait");
    qd_.drawStringAt(20, 146, summary);
    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 180), static_cast<int16_t>(height - 12), static_cast<int16_t>(width - 100)}, "Cancel", false);
    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 90), static_cast<int16_t>(height - 12), static_cast<int16_t>(width - 14)}, "OK", true);
}

void MacDesktop::handlePageSetupClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();
    if (lx >= 16 && lx <= 200 && ly >= 46 && ly < 46 + 3 * 18) { paperSize_ = std::clamp((ly - 46) / 18, 0, 2); return; }
    if (ly >= 44 && ly <= 108) {
        if (lx >= 210 && lx <= 268) { pageLandscape_ = false; return; }
        if (lx >= 272 && lx <= 350) { pageLandscape_ = true; return; }
    }
    if (ly >= 104 && ly <= 122) {
        if (lx >= 70 && lx <= 92) { printScale_ = std::max(25, printScale_ - 25); return; }
        if (lx >= 140 && lx <= 162) { printScale_ = std::min(400, printScale_ + 25); return; }
    }
    if (ly >= height - 34 && ly <= height - 12) {
        if (lx >= width - 180 && lx <= width - 100) { closeWindow(w.id); return; }
        if (lx >= width - 90 && lx <= width - 14) { showToast("Page Setup saved."); closeWindow(w.id); return; }
    }
}

void MacDesktop::renderPrintDialog(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();
    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {236, 236, 244});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);
    auto radio = [&](int x, int y, const std::string& lbl, bool on) {
        MacRect cr = {static_cast<int16_t>(y), static_cast<int16_t>(x), static_cast<int16_t>(y + 11), static_cast<int16_t>(x + 11)};
        qd_.fillOval(cr, QuickDraw::PAT_WHITE);
        qd_.frameOval(cr);
        if (on) qd_.fillOval({static_cast<int16_t>(y + 3), static_cast<int16_t>(x + 3), static_cast<int16_t>(y + 8), static_cast<int16_t>(x + 8)}, QuickDraw::PAT_BLACK);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(static_cast<int16_t>(x + 16), static_cast<int16_t>(y + 9), lbl);
    };
    auto stepper = [&](int x, int y, int value) {
        qd_.drawButton({static_cast<int16_t>(y), static_cast<int16_t>(x), static_cast<int16_t>(y + 16), static_cast<int16_t>(x + 18)}, "-", false);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawCenteredString({static_cast<int16_t>(y), static_cast<int16_t>(x + 18), static_cast<int16_t>(y + 16), static_cast<int16_t>(x + 46)}, std::to_string(value));
        qd_.drawButton({static_cast<int16_t>(y), static_cast<int16_t>(x + 46), static_cast<int16_t>(y + 16), static_cast<int16_t>(x + 64)}, "+", false);
    };
    qd_.state().txFont = FONT_CHICAGO;
    qd_.state().txMode = srcOr;
    qd_.drawStringAt(14, 20, chooserDriverName() + "  (" + chooserSelectedDevice() + ")");
    qd_.state().txFont = FONT_GENEVA;
    std::string doc = printSource_ + ": " + printDocName_;
    while (doc.size() > 4 && BitmapFonts::stringWidth(FONT_GENEVA, doc) > width - 30) doc.pop_back();
    qd_.drawStringAt(14, 36, doc);
    qd_.moveTo(10, 44); qd_.lineTo(static_cast<int16_t>(width - 10), 44);

    qd_.drawStringAt(20, 64, "Copies:");
    stepper(80, 52, printCopies_);
    qd_.drawStringAt(20, 88, "Pages:");
    radio(70, 78, "All", printAllPages_);
    radio(70, 98, "From", !printAllPages_);
    stepper(130, 96, printFrom_);
    qd_.drawStringAt(202, 108, "to");
    stepper(218, 96, printTo_);
    qd_.drawStringAt(290, 108, "of " + std::to_string(printDocPages_));
    qd_.drawStringAt(20, 136, "Destination:");
    radio(100, 126, "Printer", !printToFile_);
    radio(180, 126, "PostScript File", printToFile_);
    static const char* kPaperShort[3] = {"US Letter", "A4", "US Legal"};
    qd_.drawStringAt(20, 160, std::string("Paper: ") + kPaperShort[paperSize_] + ", " + (pageLandscape_ ? "Landscape" : "Portrait") +
                                  ", " + std::to_string(printScale_) + "%");
    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 180), static_cast<int16_t>(height - 12), static_cast<int16_t>(width - 100)}, "Cancel", false);
    qd_.drawButton({static_cast<int16_t>(height - 34), static_cast<int16_t>(width - 90), static_cast<int16_t>(height - 12), static_cast<int16_t>(width - 14)}, "Print", true);
}

void MacDesktop::handlePrintDialogClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();
    auto inStep = [&](int x, int y, int& value, int lo, int hi) {
        if (ly < y || ly > y + 16) return false;
        if (lx >= x && lx <= x + 18) { value = std::max(lo, value - 1); return true; }
        if (lx >= x + 46 && lx <= x + 64) { value = std::min(hi, value + 1); return true; }
        return false;
    };
    if (inStep(80, 52, printCopies_, 1, 99)) return;
    if (inStep(130, 96, printFrom_, 1, printDocPages_)) { printAllPages_ = false; printTo_ = std::max(printTo_, printFrom_); return; }
    if (inStep(218, 96, printTo_, 1, printDocPages_)) { printAllPages_ = false; printFrom_ = std::min(printFrom_, printTo_); return; }
    if (lx >= 66 && lx <= 120 && ly >= 76 && ly <= 92) { printAllPages_ = true; return; }
    if (lx >= 66 && lx <= 126 && ly >= 96 && ly <= 112) { printAllPages_ = false; return; }
    if (ly >= 124 && ly <= 140) {
        if (lx >= 96 && lx <= 170) { printToFile_ = false; return; }
        if (lx >= 176 && lx <= 300) { printToFile_ = true; return; }
    }
    if (ly >= height - 34 && ly <= height - 12) {
        if (lx >= width - 180 && lx <= width - 100) { closeWindow(w.id); return; }
        if (lx >= width - 90 && lx <= width - 14) { submitPrintJob(); return; }
    }
}

void MacDesktop::renderPrintMonitor(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();
    qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);
    qd_.state().txFont = FONT_CHICAGO;
    qd_.state().txMode = srcOr;
    qd_.drawStringAt(14, 22, "Printing");
    qd_.state().txFont = FONT_GENEVA;
    if (printQueue_.empty()) {
        qd_.drawStringAt(24, 44, "No documents are waiting to be printed.");
        qd_.drawStringAt(24, 60, "Printer: " + chooserDriverName());
    } else {
        const auto& j = printQueue_.front();
        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawStringAt(24, 44, j.docName);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(24, 60, std::string("Printer: ") + (j.toFile ? "PostScript File" : chooserDriverName()) + "   Source: " + j.source);
        int sheet = std::min(j.totalSheets, j.sheetsDone + 1);
        int page = ((sheet - 1) % std::max(1, j.pages)) + 1;
        int copy = ((sheet - 1) / std::max(1, j.pages)) + 1;
        char st[96];
        std::snprintf(st, sizeof(st), "Status: printing page %d of %d (copy %d of %d)", page, j.pages, copy, j.copies);
        qd_.drawStringAt(24, 76, st);
        MacRect bar = {86, 24, 102, static_cast<int16_t>(width - 24)};
        qd_.fillRect(bar, QuickDraw::PAT_WHITE);
        double frac = (j.sheetsDone + static_cast<double>(j.tickInSheet) / kTicksPerPrintedSheet) / std::max(1, j.totalSheets);
        int fillW = static_cast<int>((bar.width() - 2) * std::clamp(frac, 0.0, 1.0));
        MacRect fill = {static_cast<int16_t>(bar.top + 1), static_cast<int16_t>(bar.left + 1),
                        static_cast<int16_t>(bar.bottom - 1), static_cast<int16_t>(bar.left + 1 + fillW)};
        if (qd_.colorMode()) qd_.fillRectRGB(fill, {72, 118, 204});
        else qd_.fillRect(fill, QuickDraw::PAT_DKGRAY);
        // Moving barber-pole stripes over the filled part
        int phase = static_cast<int>(frameCount_ % 16);
        for (int x = fill.left - 16 + phase; x < fill.right; x += 16) {
            for (int k = 0; k < 6; ++k) {
                int sx = x + k;
                if (sx < fill.left || sx >= fill.right) continue;
                MacRect stripe = {fill.top, static_cast<int16_t>(sx), fill.bottom, static_cast<int16_t>(sx + 1)};
                if (qd_.colorMode()) qd_.fillRectRGB(stripe, {120, 160, 228});
                else qd_.fillRect(stripe, QuickDraw::PAT_GRAY);
            }
        }
        qd_.frameRect(bar);
        qd_.drawButton({112, 24, 134, 150}, "Cancel Printing", false);
    }
    qd_.moveTo(10, 146); qd_.lineTo(static_cast<int16_t>(width - 10), 146);
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(14, 164, "Waiting");
    qd_.state().txFont = FONT_GENEVA;
    if (printQueue_.size() <= 1) {
        qd_.drawStringAt(24, 182, "None");
    } else {
        for (size_t i = 1; i < printQueue_.size() && i <= 3; ++i) {
            const auto& j = printQueue_[i];
            std::string row = std::to_string(i) + ".  " + j.docName + "  (" + std::to_string(j.pages) + " page" +
                              (j.pages == 1 ? "" : "s") + " x " + std::to_string(j.copies) + ")";
            qd_.drawStringAt(24, static_cast<int16_t>(168 + static_cast<int>(i) * 14), row);
        }
    }
    char foot[64];
    std::snprintf(foot, sizeof(foot), "Completed: %d   Cancelled: %d", printJobsCompleted_, printJobsCancelled_);
    qd_.drawStringAt(14, static_cast<int16_t>(height - 8), foot);
}

void MacDesktop::handlePrintMonitorClick(const DeskWindow& w, int lx, int ly) {
    (void)w;
    if (!printQueue_.empty() && lx >= 24 && lx <= 150 && ly >= 112 && ly <= 134) cancelCurrentPrintJob();
}

// =========================================================================
// Mouse & Keyboard control panel
// =========================================================================


// --- lines 20797..20889 ---
void MacDesktop::setCalculatorTapeOpen(bool on) {
    if (calcTapeOpen_ == on) return;
    calcTapeOpen_ = on;
    for (auto& w : windows_) {
        if (w.kind == DeskWinKind::Calculator) {
            int newW = on ? 312 : 126;
            int maxR = std::max(newW + 4, qd_.screenWidth() - 4);
            int left = w.rect.left;
            if (left + newW > maxR) left = std::max(4, maxR - newW);
            w.rect.left = static_cast<int16_t>(left);
            w.rect.right = static_cast<int16_t>(left + newW);
            if (w.rect.height() < 194) w.rect.bottom = static_cast<int16_t>(w.rect.top + 194);
        }
    }
    if (on) {
        calcTapeScroll_ = std::max(0, static_cast<int>(calcTape_.size()) - 10);
    }
    dirty_ = true;
}

bool MacDesktop::copyCalculatorTape() {
    if (calcTape_.empty()) {
        showToast("Paper Tape is empty.");
        return false;
    }
    std::string out;
    for (const auto& line : calcTape_) {
        out += line;
        out.push_back('\n');
    }
    tb_.setHostClipboardText(out);
    showToast("Paper Tape copied to clipboard.");
    return true;
}

uint8_t MacDesktop::keyCapsCharAt(int row, int col) const {
    if (row < 0 || row >= 4 || col < 0) return ' ';
    static const int kRowLen[4] = {13, 13, 11, 10};
    if (col >= kRowLen[row]) return ' ';

    // All MacRoman extended codes below are verified present in src/fonts.cpp.
    static const char* kBase[4] = {
        "`1234567890-=",
        "qwertyuiop[]\\",
        "asdfghjkl;'",
        "zxcvbnm,./"
    };
    static const char* kShift[4] = {
        "~!@#$%^&*()_+",
        "QWERTYUIOP{}|",
        "ASDFGHJKL:\"",
        "ZXCVBNM<>?"
    };
    static const uint8_t kOpt[4][13] = {
        {0xE1, 0xC1, 0xAA, 0xA3, 0xA2, 0xB0, 0xA4, 0xA6, 0xA5, 0xC7, 0xC8, 0xD0, 0xAD},
        {0xCF, 0x8B, 0x8E, 0xA8, 0xA0, 0xB4, 0x9F, 0x94, 0xBF, 0xB9, 0xD2, 0xD3, 0xC7},
        {0x8C, 0xA7, 0x87, 0x88, 0xA9, 0x89, 0x92, 0x93, 0x95, 0xC9, 0xBE, 0, 0},
        {0x9C, 0xC5, 0x8D, 0xC3, 0x9A, 0x96, 0xB5, 0xB2, 0xB3, 0xD6, 0, 0, 0}
    };
    static const uint8_t kShiftOpt[4][13] = {
        {0xE1, 0xC0, 0xDB, 0xA3, 0xA2, 0xB0, 0xA4, 0xA6, 0xA1, 0xD2, 0xD3, 0xD1, 0xB1},
        {0xCE, 0x8B, 0x83, 0xA8, 0xE9, 0xB4, 0x86, 0xEB, 0xAF, 0xB9, 0xD4, 0xD5, 0xC8},
        {0x81, 0xA7, 0xE7, 0xCB, 0xA9, 0xE5, 0xEA, 0xF0, 0xEC, 0x97, 0xAE, 0, 0},
        {0xF2, 0xC5, 0x82, 0xD7, 0x85, 0x84, 0xB5, 0xD8, 0xD9, 0xC0, 0, 0, 0}
    };

    if (!keyCapsShift_ && !keyCapsOption_) {
        if (keyboardLayout_ == "French") {
            static const char* kFr[4] = {"@&e\"'(-e_ca)=", "azertyuiop^$*", "qsdfghjklmu", "wxcvbn,;:!"};
            return static_cast<uint8_t>(kFr[row][col]);
        }
        if (keyboardLayout_ == "German") {
            static const char* kDe[4] = {"^1234567890s'", "qwertzuiopu+#", "asdfghjkloa", "yxcvbnm,.-"};
            return static_cast<uint8_t>(kDe[row][col]);
        }
        if (keyboardLayout_ == "Dvorak") {
            static const char* kDv[4] = {"`1234567890[]", "',.pyfgcrl/=\\", "aoeuidhtns-", ";qjkxbmwvz"};
            return static_cast<uint8_t>(kDv[row][col]);
        }
        if (keyboardLayout_ == "Canadian - CSA") {
            static const char* kCa[4] = {"#1234567890-=", "qwertyuiop^c\\", "asdfghjkl;e", "zxcvbnm,.e"};
            return static_cast<uint8_t>(kCa[row][col]);
        }
    }
    if (keyCapsShift_ && !keyCapsOption_ && keyboardLayout_ == "British" && row == 0 && col == 3) {
        return 0xA3; // MacRoman pound sterling sign
    }
    if (keyCapsOption_ && keyCapsShift_) return kShiftOpt[row][col];
    if (keyCapsOption_) return kOpt[row][col];
    if (keyCapsShift_) return static_cast<uint8_t>(kShift[row][col]);
    return static_cast<uint8_t>(kBase[row][col]);
}


// --- lines 20973..21337 ---
void MacDesktop::openSystemProfiler() {
    openOrFocusWindow(DeskWinKind::SystemProfiler, "Apple System Profiler", defaultRectForKind(DeskWinKind::SystemProfiler));
}

std::string MacDesktop::buildSystemProfilerReport() const {
    MemoryReport rep = computeMemoryReport();
    int sw = qd_.screenWidth();
    int sh = qd_.screenHeight();
    std::string depthStr = qd_.colorMode() ? "Color (RGB / 8-bit VRAM)" : "Black & White (1-bit)";
    std::string archPrefStr = (archPref_ == ArchPref::PPC) ? "PowerPC Only (PEF)"
                            : (archPref_ == ArchPref::M68k) ? "Motorola 68k Only"
                            : "Auto (Prefer PPC)";
    std::string cpuRunStr = ppcTb_.isAppRunning() ? "PowerPC 603e/G3 (PEF/CFM active)"
                          : tb_.isAppRunning() ? "Motorola 68000/68020 (active)"
                          : "Dual 68k + PowerPC Ready";
    std::string speedStr = tb_.turboSpeed() ? "Turbo" : "Classic 16 MHz";

    int extTotal = static_cast<int>(extensions_.size());
    int extOn = 0;
    for (const auto& e : extensions_) if (e.enabled) extOn++;

    // Macintosh HD recursive MacVFS stats
    int hdDirs = 0, hdFiles = 0;
    uint64_t hdBytes = 0;
    std::vector<int32_t> stack{MacVFS::ROOT_DIR_ID};
    std::unordered_set<int32_t> visited;
    while (!stack.empty()) {
        int32_t dirId = stack.back();
        stack.pop_back();
        if (!visited.insert(dirId).second) continue;
        for (const auto* node : tb_.vfs().listChildren(dirId)) {
            if (!node) continue;
            if (node->isDir) { hdDirs++; stack.push_back(node->id); }
            else {
                hdFiles++;
                hdBytes += node->dataFork.size();
                hdBytes += !node->resFork.empty() ? node->resFork.size() : node->resForkSizeHint;
            }
        }
    }
    for (const auto& it : hdItems_) {
        if (it.isFolder) hdDirs++;
        else { hdFiles++; hdBytes += it.sizeBytes; }
    }
    uint64_t hdKB = std::max<uint64_t>(1, (hdBytes + 1023u) / 1024u);

    static const char* kPapers[3] = {"US Letter", "A4", "US Legal"};
    std::string paperStr = kPapers[std::clamp(paperSize_, 0, 2)];

    std::string out;
    out += "=== Apple System Profiler Report ===\n";
    out += "System Software: Mac OS 7.5.5 (ROM-Free 68k + PowerPC HLE)\n";
    out += "Macintosh Name: " + sharingMacName_ + "\n";
    out += "Owner Name: " + chooserUserName_ + "\n";
    out += "File Sharing: " + std::string(fileSharingActive_ ? "On (Active)" : "Off") + "\n";
    out += "Program Linking: " + std::string(programLinkingActive_ ? "On (Active)" : "Off") + "\n";
    out += "CPU Architecture: " + archPrefStr + "\n";
    out += "Active Engine: " + cpuRunStr + "\n";
    out += "CPU Speed Mode: " + speedStr + "\n";
    out += "Double-Click Threshold: " + std::to_string(doubleClickTicks()) + " ticks\n";
    out += "Key Repeat: " + std::to_string(keyRepeatIntervalMs()) + " ms (delay " + std::to_string(keyRepeatDelayMs()) + " ms)\n";
    out += "\n[Memory & Display]\n";
    out += "Built-in Memory: " + formatWithCommas(rep.builtInK) + " K\n";
    out += "Total Memory: " + formatWithCommas(rep.totalK) + " K\n";
    out += "Largest Unused Block: " + formatWithCommas(rep.largestUnusedK) + " K\n";
    out += "Color VRAM: " + formatWithCommas(mem_.vramSize() / 1024u) + " K (base $900000)\n";
    out += "Display Resolution: " + std::to_string(sw) + " x " + std::to_string(sh) + "\n";
    out += "Color Depth: " + depthStr + "\n";
    out += "Number Format: " + numFormatRegion_ + " (" + formatLocalizedCurrency(1234.56) + ", " +
           (numMetricUnits_ ? "Metric" : "U.S.") + ")\n";
    out += "\n[Volumes & Printers]\n";
    out += "Volume: Macintosh HD - " + formatWithCommas(hdKB) + " KB (" + std::to_string(hdDirs) + " folders, " + std::to_string(hdFiles) + " files)\n";
    for (const auto& mv : mountedVolumes_) {
        int dirs = 0, files = 0;
        uint64_t bytes = 0;
        for (const auto& f : mv.files) {
            if (f.isFolder) dirs++;
            else { files++; bytes += f.dataFork.size() + f.resourceFork.size(); }
        }
        uint64_t kb = std::max<uint64_t>(1, (bytes + 1023u) / 1024u);
        out += "Volume: " + mv.name + " [" + mv.format + "] - " + formatWithCommas(kb) + " KB (" +
               std::to_string(dirs) + " folders, " + std::to_string(files) + " files)\n";
    }
    out += "Active Printer: " + chooserDriverName() + " (" + chooserSelectedDevice() + ")\n";
    out += "AppleTalk: " + std::string(appleTalkActive_ ? ("Active (" + appleTalkZone_ + " via " + appleTalkPort_ + ")") : "Inactive") + "\n";
    out += "Page Setup: " + paperStr + ", " + (pageLandscape_ ? "Landscape" : "Portrait") + ", " + std::to_string(printScale_) + "%\n";
    out += "PrintMonitor: " + std::to_string(printQueue_.size()) + " queued, " + std::to_string(printJobsCompleted_) + " completed\n";
    out += "\n[System Extensions]\n";
    out += "Enabled: " + std::to_string(extOn) + " of " + std::to_string(extTotal) +
           " (Disabled: " + std::to_string(extTotal - extOn) + ")\n";
    for (const auto& e : extensions_) {
        out += std::string(e.enabled ? "  [ON]  " : "  [OFF] ") + e.name + " (" + e.category + ")\n";
    }
    return out;
}

bool MacDesktop::copySystemProfilerReport() {
    tb_.setHostClipboardText(buildSystemProfilerReport());
    showToast("System report copied to clipboard.");
    return true;
}

void MacDesktop::renderSystemProfiler(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {224, 226, 238});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Header banner
    qd_.drawMacOSLogo32(14, 7);
    qd_.state().txFont = FONT_CHICAGO;
    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(54, 20, "Apple System Profiler");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(54, 34, "Live Hardware, Memory, Volumes & Extensions Diagnostic");

    // 4 folder tabs across y=44..64
    static const char* kTabs[4] = {"System Overview", "Memory & Display", "Volumes & Printers", "Extensions"};
    int tabW = (width - 28) / 4;
    for (int t = 0; t < 4; ++t) {
        int x0 = 12 + t * (tabW + 1);
        int x1 = (t == 3) ? (width - 12) : (x0 + tabW - 1);
        bool sel = (sysProfTab_ == t);
        MacRect tr = {static_cast<int16_t>(sel ? 44 : 47), static_cast<int16_t>(x0),
                      static_cast<int16_t>(sel ? 65 : 64), static_cast<int16_t>(x1)};
        if (qd_.colorMode()) qd_.fillRectRGB(tr, sel ? RGBColor{252, 252, 255} : RGBColor{208, 212, 226});
        else qd_.fillRect(tr, sel ? QuickDraw::PAT_WHITE : QuickDraw::PAT_LTGRAY);
        qd_.moveTo(tr.left, 64); qd_.lineTo(tr.left, tr.top);
        qd_.lineTo(tr.right, tr.top); qd_.lineTo(tr.right, 64);
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawCenteredString(tr, kTabs[t]);
    }

    // Main white content card
    MacRect box = {64, 12, static_cast<int16_t>(height - 36), static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(box, {252, 252, 255});
    else qd_.fillRect(box, QuickDraw::PAT_WHITE);
    qd_.frameRect(box);

    auto drawKV = [&](int y, const std::string& k, const std::string& v) {
        if (y + 6 > box.bottom - 4) return;
        qd_.state().txFont = FONT_GENEVA;
        if (qd_.colorMode()) qd_.setForeColor({44, 72, 136});
        qd_.drawStringAt(static_cast<int16_t>(box.left + 10), static_cast<int16_t>(y), k);
        qd_.setForeColor({0, 0, 0});
        std::string shown = v;
        int maxW = (box.right - box.left) - 160;
        while (shown.size() > 4 && BitmapFonts::stringWidth(FONT_GENEVA, shown) > maxW) shown.pop_back();
        qd_.drawStringAt(static_cast<int16_t>(box.left + 150), static_cast<int16_t>(y), shown);
        if (qd_.colorMode()) {
            qd_.setForeColor({228, 232, 244});
            qd_.moveTo(static_cast<int16_t>(box.left + 8), static_cast<int16_t>(y + 5));
            qd_.lineTo(static_cast<int16_t>(box.right - 8), static_cast<int16_t>(y + 5));
            qd_.setForeColor({0, 0, 0});
        }
    };

    int extTotal = static_cast<int>(extensions_.size());
    int extOn = 0;
    for (const auto& e : extensions_) if (e.enabled) extOn++;

    if (sysProfTab_ == 0) {
        std::string archPrefStr = (archPref_ == ArchPref::PPC) ? "PowerPC Only (PEF)"
                                : (archPref_ == ArchPref::M68k) ? "Motorola 68k Only"
                                : "Auto (Prefer PPC)";
        std::string cpuRunStr = ppcTb_.isAppRunning() ? "PowerPC 603e/G3 Active"
                              : tb_.isAppRunning() ? "Motorola 68000/68020 Active"
                              : "Dual 68k + PowerPC Ready";
        int y = box.top + 16;
        drawKV(y, "System Software:", "Mac OS 7.5.5 (ROM-Free HLE)"); y += 18;
        drawKV(y, "CPU Architecture:", archPrefStr); y += 18;
        drawKV(y, "Active Engine:", cpuRunStr); y += 18;
        drawKV(y, "CPU Speed Mode:", tb_.turboSpeed() ? "Turbo" : "Classic 16 MHz"); y += 18;
        drawKV(y, "Display Mode:", std::to_string(qd_.screenWidth()) + " x " + std::to_string(qd_.screenHeight()) +
               (qd_.colorMode() ? "  (Color)" : "  (1-bit B&W)")); y += 18;
        drawKV(y, "Macintosh Name:", sharingMacName_); y += 18;
        drawKV(y, "Owner Name:", chooserUserName_); y += 18;
        drawKV(y, "File Sharing:", std::string(fileSharingActive_ ? "On (Active)" : "Off") +
               (programLinkingActive_ ? "  + Linking" : "")); y += 18;
        drawKV(y, "Active Printer:", chooserDriverName() + " / " + chooserSelectedDevice()); y += 18;
        drawKV(y, "System Extensions:", std::to_string(extOn) + " enabled / " + std::to_string(extTotal) + " total"); y += 18;
        drawKV(y, "Input Timing:", "DblClick " + std::to_string(doubleClickTicks()) + "t  Repeat " + std::to_string(keyRepeatIntervalMs()) + "ms");
    } else if (sysProfTab_ == 1) {
        MemoryReport rep = computeMemoryReport();
        int y = box.top + 18;
        drawKV(y, "Built-in Memory:", formatWithCommas(rep.builtInK) + " K"); y += 18;
        drawKV(y, "Total Memory:", formatWithCommas(rep.totalK) + " K"); y += 18;
        drawKV(y, "Largest Unused:", formatWithCommas(rep.largestUnusedK) + " K"); y += 18;
        drawKV(y, "Color VRAM:", formatWithCommas(mem_.vramSize() / 1024u) + " K  (mapped at $900000)"); y += 18;
        drawKV(y, "Resolution:", std::to_string(qd_.screenWidth()) + " x " + std::to_string(qd_.screenHeight()) +
               (qd_.hiResMode() ? "  (Hi-Res)" : "  (Classic 512x342)")); y += 18;
        drawKV(y, "Color Depth:", qd_.colorMode() ? "Color (RGB / 8-bit VRAM)" : "Black & White (1-bit)"); y += 22;

        qd_.state().txFont = FONT_GENEVA;
        if (qd_.colorMode()) qd_.setForeColor({44, 72, 136});
        qd_.drawStringAt(static_cast<int16_t>(box.left + 10), static_cast<int16_t>(y), "Live Memory Partitions:");
        qd_.setForeColor({0, 0, 0});
        y += 10;
        int barX = box.left + 160;
        int maxBarW = std::max(60, box.right - barX - 14);
        for (const auto& e : rep.entries) {
            if (y + 16 > box.bottom - 6) break;
            qd_.drawStringAt(static_cast<int16_t>(box.left + 14), static_cast<int16_t>(y + 9), e.name);
            int allocW = std::clamp<int>(static_cast<int>((static_cast<uint64_t>(e.allocK) * maxBarW) / std::max<uint32_t>(1, rep.totalK)), 10, maxBarW);
            int usedW = std::clamp<int>(static_cast<int>((static_cast<uint64_t>(e.usedK) * allocW) / std::max<uint32_t>(1, e.allocK)), 4, allocW);
            MacRect outer = {static_cast<int16_t>(y), static_cast<int16_t>(barX),
                             static_cast<int16_t>(y + 11), static_cast<int16_t>(barX + allocW)};
            MacRect inner = {static_cast<int16_t>(y + 1), static_cast<int16_t>(barX + 1),
                             static_cast<int16_t>(y + 10), static_cast<int16_t>(barX + usedW)};
            if (qd_.colorMode()) {
                qd_.fillRectRGB(outer, {188, 212, 244});
                qd_.fillRectRGB(inner, e.isSystem ? RGBColor{44, 92, 192} : RGBColor{64, 138, 92});
            } else {
                qd_.fillRect(outer, QuickDraw::PAT_LTGRAY);
                qd_.fillRect(inner, QuickDraw::PAT_BLACK);
            }
            qd_.frameRect(outer);
            y += 16;
        }
    } else if (sysProfTab_ == 2) {
        int hdDirs = 0, hdFiles = 0;
        uint64_t hdBytes = 0;
        std::vector<int32_t> stack{MacVFS::ROOT_DIR_ID};
        std::unordered_set<int32_t> visited;
        while (!stack.empty()) {
            int32_t dirId = stack.back();
            stack.pop_back();
            if (!visited.insert(dirId).second) continue;
            for (const auto* node : tb_.vfs().listChildren(dirId)) {
                if (!node) continue;
                if (node->isDir) { hdDirs++; stack.push_back(node->id); }
                else {
                    hdFiles++;
                    hdBytes += node->dataFork.size();
                    hdBytes += !node->resFork.empty() ? node->resFork.size() : node->resForkSizeHint;
                }
            }
        }
        for (const auto& it : hdItems_) {
            if (it.isFolder) hdDirs++;
            else { hdFiles++; hdBytes += it.sizeBytes; }
        }
        uint64_t hdKB = std::max<uint64_t>(1, (hdBytes + 1023u) / 1024u);

        int y = box.top + 18;
        drawKV(y, "Macintosh HD:", formatWithCommas(hdKB) + " KB  (" + std::to_string(hdDirs) + " folders, " + std::to_string(hdFiles) + " files)"); y += 20;
        for (size_t i = 0; i < mountedVolumes_.size() && i < 4; ++i) {
            const auto& mv = mountedVolumes_[i];
            int files = 0;
            uint64_t bytes = 0;
            for (const auto& f : mv.files) {
                if (!f.isFolder) { files++; bytes += f.dataFork.size() + f.resourceFork.size(); }
            }
            uint64_t kb = std::max<uint64_t>(1, (bytes + 1023u) / 1024u);
            drawKV(y, mv.name + ":", formatWithCommas(kb) + " KB  [" + mv.format + "]  (" + std::to_string(files) + " files)");
            y += 18;
        }
        y += 8;
        static const char* kPapers[3] = {"US Letter", "A4", "US Legal"};
        drawKV(y, "Chooser Printer:", chooserDriverName()); y += 20;
        drawKV(y, "Selected Device:", chooserSelectedDevice()); y += 20;
        drawKV(y, "AppleTalk:", appleTalkActive_ ? ("Active (" + appleTalkZone_ + " / " + appleTalkPort_ + ")") : "Inactive"); y += 18;
        drawKV(y, "File Sharing:", std::string(fileSharingActive_ ? "On (Active)" : "Off") +
               "  |  Linking: " + (programLinkingActive_ ? "On" : "Off")); y += 18;
        drawKV(y, "Page Setup:", std::string(kPapers[std::clamp(paperSize_, 0, 2)]) + " / " +
               (pageLandscape_ ? "Landscape" : "Portrait") + " / " + std::to_string(printScale_) + "%"); y += 18;
        drawKV(y, "PrintMonitor:", std::to_string(printQueue_.size()) + " queued, " + std::to_string(printJobsCompleted_) + " completed");
    } else {
        int y = box.top + 16;
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(static_cast<int16_t>(box.left + 10), static_cast<int16_t>(y),
                         "Enabled: " + std::to_string(extOn) + " of " + std::to_string(extTotal) +
                         "   (Disabled: " + std::to_string(extTotal - extOn) + ")");
        if (extTotal > 10) {
            qd_.drawButton({static_cast<int16_t>(box.top + 4), static_cast<int16_t>(box.right - 68),
                            static_cast<int16_t>(box.top + 20), static_cast<int16_t>(box.right - 40)}, "Up", false);
            qd_.drawButton({static_cast<int16_t>(box.top + 4), static_cast<int16_t>(box.right - 36),
                            static_cast<int16_t>(box.top + 20), static_cast<int16_t>(box.right - 8)}, "Dn", false);
        }
        int rowTop = box.top + 26;
        int rowH = 17;
        int visRows = std::max(1, (box.bottom - 6 - rowTop) / rowH);
        int maxS = std::max(0, extTotal - visRows);
        int scroll = std::clamp(sysProfScroll_, 0, maxS);
        for (int i = 0; i < visRows && (scroll + i) < extTotal; ++i) {
            const auto& e = extensions_[static_cast<size_t>(scroll + i)];
            int ry = rowTop + i * rowH;
            if ((i & 1) == 1 && qd_.colorMode()) {
                qd_.fillRectRGB({static_cast<int16_t>(ry), static_cast<int16_t>(box.left + 2),
                                 static_cast<int16_t>(ry + rowH), static_cast<int16_t>(box.right - 2)}, {242, 244, 252});
            }
            if (qd_.colorMode()) qd_.setForeColor(e.enabled ? RGBColor{32, 128, 56} : RGBColor{140, 140, 152});
            qd_.drawStringAt(static_cast<int16_t>(box.left + 10), static_cast<int16_t>(ry + 12), e.enabled ? "[ON]" : "[OFF]");
            qd_.setForeColor({0, 0, 0});
            qd_.drawStringAt(static_cast<int16_t>(box.left + 50), static_cast<int16_t>(ry + 12), e.name);
            int cw = BitmapFonts::stringWidth(FONT_GENEVA, e.category);
            if (qd_.colorMode()) qd_.setForeColor({100, 106, 124});
            qd_.drawStringAt(static_cast<int16_t>(box.right - cw - 10), static_cast<int16_t>(ry + 12), e.category);
            qd_.setForeColor({0, 0, 0});
        }
    }

    // Footer buttons
    int btnY = height - 29;
    qd_.drawButton({static_cast<int16_t>(btnY), 12, static_cast<int16_t>(btnY + 20), 112}, "Copy Report", false);
    qd_.drawButton({static_cast<int16_t>(btnY), 120, static_cast<int16_t>(btnY + 20), 186}, "Refresh", false);
    qd_.drawButton({static_cast<int16_t>(btnY), static_cast<int16_t>(width - 90),
                    static_cast<int16_t>(btnY + 20), static_cast<int16_t>(width - 12)}, "OK", true);
}

void MacDesktop::handleSystemProfilerClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();
    int height = w.rect.height();

    // Tab strip y=44..64
    if (ly >= 44 && ly <= 64) {
        int tabW = (width - 28) / 4;
        for (int t = 0; t < 4; ++t) {
            int x0 = 12 + t * (tabW + 1);
            int x1 = (t == 3) ? (width - 12) : (x0 + tabW - 1);
            if (lx >= x0 && lx <= x1) {
                setSystemProfilerTab(t);
                return;
            }
        }
    }

    // Extensions tab Up/Dn buttons
    if (sysProfTab_ == 3 && ly >= 68 && ly <= 84) {
        int right = width - 12;
        if (lx >= right - 68 && lx <= right - 40 && sysProfScroll_ > 0) {
            sysProfScroll_--;
            dirty_ = true;
            return;
        }
        if (lx >= right - 36 && lx <= right - 8) {
            int visRows = std::max(1, ((height - 36) - 6 - (64 + 26)) / 17);
            int maxS = std::max(0, static_cast<int>(extensions_.size()) - visRows);
            if (sysProfScroll_ < maxS) sysProfScroll_++;
            dirty_ = true;
            return;
        }
    }

    // Footer buttons
    int btnY = height - 29;
    if (ly >= btnY && ly <= btnY + 20) {
        if (lx >= 12 && lx <= 112) {
            copySystemProfilerReport();
        } else if (lx >= 120 && lx <= 186) {
            dirty_ = true;
            showToast("System Profiler refreshed.");
        } else if (lx >= width - 90 && lx <= width - 12) {
            closeWindow(w.id);
        }
    }
}

// =========================================================================
// Sprint 17: Sharing Setup, Live CSS Cursors & Window Cycling (Cmd+` / ~)
// =========================================================================


// --- lines 21802..21895 ---
std::string MacDesktop::saveSimpleTextToHD(const std::string& requestedName) {
    std::string nm = requestedName;
    if (nm.empty()) {
        if (!textDocTitle_.empty() && textDocTitle_ != "Untitled") {
            nm = textDocTitle_;
        } else {
            nm = "Untitled Note";
            auto taken = [&](const std::string& n) {
                for (const auto& it : hdItems_) if (it.name == n) return true;
                return false;
            };
            for (int k = 2; taken(nm) && k < 999; ++k) {
                nm = "Untitled Note " + std::to_string(k);
            }
        }
    }

    textDocTitle_ = nm;
    for (auto& w : windows_) {
        if (w.kind == DeskWinKind::TeachText) w.title = "SimpleText - " + nm;
    }

    SavedTextDoc doc;
    doc.name = nm;
    doc.text = textDoc_;
    doc.fontId = textFont_;
    doc.face = textFace_;
    savedTextDocs_[nm] = doc;

    bool existsHD = false;
    for (auto& it : hdItems_) {
        if (it.actionId == "stdoc:" + nm || it.name == nm) {
            it.name = nm;
            it.actionId = "stdoc:" + nm;
            it.sizeBytes = static_cast<uint32_t>(std::max<size_t>(1, textDoc_.size()));
            existsHD = true;
            break;
        }
    }
    if (!existsHD) {
        HDItem item;
        item.name = nm;
        item.iconType = 2;
        item.actionId = "stdoc:" + nm;
        item.fileType = fourCC("TEXT");
        item.creator = fourCC("ttxt");
        item.sizeBytes = static_cast<uint32_t>(std::max<size_t>(1, textDoc_.size()));
        item.userCreated = true;
        hdItems_.push_back(std::move(item));
    }

    // Mirror bytes into root MacVFS so Disk First Aid / filesystem callers see the saved file
    if (auto* existing = tb_.vfs().resolveNode(-1, MacVFS::ROOT_DIR_ID, nm)) {
        existing->dataFork.assign(textDoc_.begin(), textDoc_.end());
    } else {
        int32_t vfsId = 0;
        if (tb_.vfs().createFile(-1, MacVFS::ROOT_DIR_ID, nm, fourCC("TEXT"), fourCC("ttxt"), &vfsId) == 0 && vfsId > 0) {
            if (auto* node = tb_.vfs().findNodeById(vfsId)) {
                node->dataFork.assign(textDoc_.begin(), textDoc_.end());
            }
        }
    }

    showToast("Saved '" + nm + "' to Macintosh HD.");
    dirty_ = true;
    return nm;
}

bool MacDesktop::openSavedSimpleTextDoc(const std::string& name) {
    auto it = savedTextDocs_.find(name);
    if (it == savedTextDocs_.end()) return false;
    const auto& doc = it->second;
    textDocTitle_ = doc.name;
    textDoc_ = doc.text;
    textFont_ = doc.fontId;
    textFace_ = doc.face;
    textCursor_ = textSelAnchor_ = 0;
    textFindIdx_ = -1;
    auto* w = openOrFocusWindow(DeskWinKind::TeachText, "SimpleText - " + doc.name,
                                defaultRectForKind(DeskWinKind::TeachText));
    if (w) {
        w->title = "SimpleText - " + doc.name;
        w->scrollY = 0;
    }
    recordRecentDoc({doc.name, "hd", "stdoc:" + doc.name, -1, -1, -1});
    dirty_ = true;
    return true;
}

// =========================================================================
// Sprint 19: TCP/IP Control Panel, Labels Control Panel, Get Info Memory,
// MacWeb Duplicate Tab (Cmd+Shift+D) & Recent Files
// =========================================================================


// --- lines 24360..24499 ---
namespace {
struct FontSuitcaseEntry {
    const char* name;
    const char* kind;
    int16_t bitmapId;
    bool isTT;
    TTFontFamily ttFam;
    bool isSymbol;
};

static const FontSuitcaseEntry kFontSuitcaseEntries[7] = {
    {"Chicago 12", "Bitmap - System UI", FONT_CHICAGO, false, TTFontFamily::Sans,    false},
    {"Geneva 9",   "Bitmap - Proportional", FONT_GENEVA, false, TTFontFamily::Verdana, false},
    {"Monaco 9",   "Bitmap - Monospace", FONT_MONACO,  false, TTFontFamily::Mono,    false},
    {"Times",      "TrueType - Serif",   FONT_GENEVA,  true,  TTFontFamily::Serif,   false},
    {"Helvetica",  "TrueType - Sans",    FONT_CHICAGO, true,  TTFontFamily::Sans,    false},
    {"Courier",    "TrueType - Mono",    FONT_MONACO,  true,  TTFontFamily::Mono,    false},
    {"Symbol",     "Classic Math/Greek", FONT_GENEVA,  false, TTFontFamily::Serif,   true},
};
} // namespace

void MacDesktop::openFontSuitcase() {
    openOrFocusWindow(DeskWinKind::FontSuitcase, "Fonts", defaultRectForKind(DeskWinKind::FontSuitcase));
}

void MacDesktop::setFontSuitcaseSelectedIndex(int idx) {
    fontSuitcaseSel_ = ((idx % 7) + 7) % 7;
    dirty_ = true;
}

const char* MacDesktop::fontSuitcaseNameAt(int idx) {
    return kFontSuitcaseEntries[std::clamp(idx, 0, 6)].name;
}

void MacDesktop::renderFontSuitcase(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, windowColorRGB());
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);

    // Header
    MacRect iconR = {8, 12, 32, 36};
    if (qd_.colorMode()) qd_.fillRectRGB(iconR, {255, 250, 224});
    else qd_.fillRect(iconR, QuickDraw::PAT_WHITE);
    qd_.frameRect(iconR);
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawCenteredString(iconR, "Aa");
    if (qd_.colorMode()) qd_.setForeColor({36, 74, 158});
    qd_.drawStringAt(44, 21, "Fonts");
    qd_.setForeColor({0, 0, 0});
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(44, 33, "7 installed Classic Mac fonts  -  Live specimen preview");

    // Left list pane
    int listW = 132;
    MacRect listR = {42, 12, static_cast<int16_t>(height - 14), static_cast<int16_t>(12 + listW)};
    qd_.fillRect(listR, QuickDraw::PAT_WHITE);
    qd_.frameRect(listR);
    for (int i = 0; i < 7; ++i) {
        int ry = 46 + i * 26;
        bool sel = (i == fontSuitcaseSel_);
        MacRect rowR = {static_cast<int16_t>(ry), 14, static_cast<int16_t>(ry + 24), static_cast<int16_t>(10 + listW)};
        if (sel) {
            if (qd_.colorMode()) qd_.fillRectRGB(rowR, highlightColorRGB());
            else qd_.fillRect(rowR, QuickDraw::PAT_BLACK);
        }
        qd_.state().txFont = kFontSuitcaseEntries[i].bitmapId;
        qd_.state().txMode = (!qd_.colorMode() && sel) ? srcBic : srcOr;
        qd_.drawStringAt(22, static_cast<int16_t>(ry + 16), kFontSuitcaseEntries[i].name);
        qd_.state().txMode = srcOr;
    }

    // Right specimen card
    MacRect pv = {42, static_cast<int16_t>(22 + listW), static_cast<int16_t>(height - 14), static_cast<int16_t>(width - 12)};
    qd_.fillRect(pv, QuickDraw::PAT_WHITE);
    qd_.frameRect(pv);

    const FontSuitcaseEntry& e = kFontSuitcaseEntries[std::clamp(fontSuitcaseSel_, 0, 6)];
    int px = pv.left + 14;
    qd_.state().txFont = FONT_CHICAGO;
    qd_.drawStringAt(static_cast<int16_t>(px), 62, e.name);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(static_cast<int16_t>(px + 110), 62, e.kind);
    qd_.moveTo(static_cast<int16_t>(px), 70); qd_.lineTo(static_cast<int16_t>(pv.right - 14), 70);

    const std::string pangram = "The quick brown fox jumps over the lazy dog 0123456789";
    if (e.isSymbol) {
        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawStringAt(static_cast<int16_t>(px), 98, "Symbol / MacRoman Glyph Specimen:");
        qd_.state().txFont = FONT_GENEVA;
        qd_.drawStringAt(static_cast<int16_t>(px), 124, "\xA3 \xDB \xB4 \xA9 \xAA \xA5 \xB0 \xB1 \xB2 \xB3 \xB5 \xF0");
        qd_.drawStringAt(static_cast<int16_t>(px), 148, "+ - * / = < > ( ) [ ] { } % & @ # $");
        qd_.drawStringAt(static_cast<int16_t>(px), 174, "Verified baked in src/fonts.cpp MacRoman table.");
    } else if (e.isTT && TrueTypeFonts::instance().available()) {
        auto& tt = TrueTypeFonts::instance();
        TTFontSpec sp12{e.ttFam, 13.0f, false, false, 0.0f, 0.0f};
        TTFontSpec sp18{e.ttFam, 18.0f, false, false, 0.0f, 0.0f};
        TTFontSpec sp22b{e.ttFam, 22.0f, true, false, 0.0f, 0.0f};
        std::string head = std::string("Aa Bb Cc 0123456789  -  ") + e.name;
        tt.drawText(qd_, sp22b, head.c_str(), head.size(), static_cast<float>(px), 98.0f, {24, 28, 36});
        tt.drawText(qd_, sp18, "The quick brown fox jumps over", 30, static_cast<float>(px), 128.0f, {0, 0, 0});
        tt.drawText(qd_, sp18, "the lazy dog 0123456789", 23, static_cast<float>(px), 152.0f, {0, 0, 0});
        tt.drawText(qd_, sp12, pangram.c_str(), pangram.size(), static_cast<float>(px), 182.0f, {64, 70, 86});
    } else {
        qd_.state().txFont = e.bitmapId;
        qd_.state().txFace = STYLE_PLAIN;
        qd_.drawStringAt(static_cast<int16_t>(px), 96, "Plain: " + pangram.substr(0, 34));
        qd_.drawStringAt(static_cast<int16_t>(px), 112, "       " + pangram.substr(34));
        qd_.state().txFace = STYLE_BOLD;
        qd_.drawStringAt(static_cast<int16_t>(px), 136, "Bold:  The quick brown fox jumps 0123456789");
        qd_.state().txFace = STYLE_ITALIC;
        qd_.drawStringAt(static_cast<int16_t>(px), 158, "Ital:  The quick brown fox jumps 0123456789");
        qd_.state().txFace = STYLE_UNDERLINE;
        qd_.drawStringAt(static_cast<int16_t>(px), 180, "Undl:  The quick brown fox jumps 0123456789");
        qd_.state().txFace = STYLE_PLAIN;
    }

    qd_.moveTo(static_cast<int16_t>(px), 198); qd_.lineTo(static_cast<int16_t>(pv.right - 14), 198);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(static_cast<int16_t>(px), 216, "ABCDEFGHIJKLMNOPQRSTUVWXYZ  abcdefghijklmnopqrstuvwxyz");
    qd_.drawStringAt(static_cast<int16_t>(px), 232, "0123456789  !@#$%&*()-+=[]{}|;:',.<>?/");
    char idxBuf[48];
    std::snprintf(idxBuf, sizeof(idxBuf), "%d of 7 fonts", fontSuitcaseSel_ + 1);
    qd_.drawStringAt(static_cast<int16_t>(px), static_cast<int16_t>(pv.bottom - 10), idxBuf);
}

void MacDesktop::handleFontSuitcaseClick(const DeskWindow& w, int lx, int ly) {
    (void)w;
    if (lx >= 14 && lx <= 142 && ly >= 46 && ly <= 46 + 7 * 26) {
        int idx = (ly - 46) / 26;
        if (idx >= 0 && idx < 7) setFontSuitcaseSelectedIndex(idx);
    }
}

// =========================================================================
// Sprint 24: WindowShade Control Panel & QuickTime 2.5 MoviePlayer
// =========================================================================


// --- lines 24596..24909 ---

static const char* kMovieClipNames[3] = {
    "Mac Boing Globe",
    "Rainbow Sine Ribbon",
    "Starfield Flyby"
};

void MacDesktop::openMoviePlayer() {
    openOrFocusWindow(DeskWinKind::MoviePlayer, "MoviePlayer - " + std::string(kMovieClipNames[std::clamp(qtClipIdx_, 0, 2)]),
                      defaultRectForKind(DeskWinKind::MoviePlayer));
    if (qtAutoPlay_) qtPlaying_ = true;
}

void MacDesktop::setMovieClipIndex(int idx) {
    qtClipIdx_ = ((idx % 3) + 3) % 3;
    qtFrame_ = 0;
    for (auto& win : windows_) {
        if (win.kind == DeskWinKind::MoviePlayer) {
            win.title = std::string("MoviePlayer - ") + kMovieClipNames[qtClipIdx_];
        }
    }
    dirty_ = true;
}

const char* MacDesktop::movieClipNameAt(int idx) {
    return kMovieClipNames[std::clamp(idx, 0, 2)];
}

void MacDesktop::setMovieFrame(int frame) {
    qtFrame_ = std::clamp(frame, 0, movieTotalFrames() - 1);
    dirty_ = true;
}

std::string MacDesktop::formatMovieTimecode() const {
    int totalSec = qtFrame_ / 30;
    int secs = totalSec % 60;
    int ff = qtFrame_ % 30;
    char buf[32];
    std::snprintf(buf, sizeof(buf), "00:%02d:%02d", secs, ff);
    return std::string(buf);
}

void MacDesktop::updateMovieScrubberAt(int lx, int width) {
    int x0 = 114;
    int x1 = std::max(x0 + 60, width - 118);
    int rel = std::clamp(lx - x0, 0, x1 - x0);
    qtFrame_ = (rel * (movieTotalFrames() - 1)) / (x1 - x0);
    dirty_ = true;
}

void MacDesktop::renderMoviePlayer(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, {216, 220, 232});
    else qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_LTGRAY);

    // Clip selector strip + Quality pill (y=4..24)
    static const char* kShortClips[3] = {"1: Boing Globe", "2: Sine Ribbon", "3: Starfield"};
    for (int i = 0; i < 3; ++i) {
        MacRect cb = {4, static_cast<int16_t>(10 + i * 102), 24, static_cast<int16_t>(108 + i * 102)};
        bool sel = (qtClipIdx_ == i);
        if (qd_.colorMode()) qd_.fillRectRGB(cb, sel ? highlightColorRGB() : RGBColor{244, 246, 252});
        else qd_.fillRect(cb, sel ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        qd_.frameRect(cb);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = (!qd_.colorMode() && sel) ? srcBic : srcOr;
        qd_.drawCenteredString(cb, kShortClips[i]);
        qd_.state().txMode = srcOr;
    }
    static const char* kQualNames[3] = {"Low", "Normal", "High"};
    MacRect qb = {4, static_cast<int16_t>(width - 72), 24, static_cast<int16_t>(width - 10)};
    if (qd_.colorMode()) qd_.fillRectRGB(qb, {236, 240, 250});
    else qd_.fillRect(qb, QuickDraw::PAT_WHITE);
    qd_.frameRect(qb);
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawCenteredString(qb, kQualNames[std::clamp(qtQuality_, 0, 2)]);

    // Procedural animated clip viewport (376x204)
    MacRect vp = {28, 12, 232, static_cast<int16_t>(width - 12)};
    int vw = vp.right - vp.left;
    int vh = vp.bottom - vp.top;
    qd_.fillRect(vp, QuickDraw::PAT_BLACK);
    double t = static_cast<double>(qtFrame_) * 0.12;
    int step = (qtQuality_ == 0) ? 4 : ((qtQuality_ == 1) ? 2 : 1);

    if (qtClipIdx_ == 0) {
        // Clip 1: Mac Boing Globe (checkered perspective floor + glossy red/white bouncing sphere!)
        if (qd_.colorMode()) {
            qd_.fillRectRGB({vp.top, vp.left, static_cast<int16_t>(vp.top + 116), vp.right}, {64, 96, 152});
            qd_.fillRectRGB({static_cast<int16_t>(vp.top + 116), vp.left, vp.bottom, vp.right}, {122, 126, 138});
        }
        // Perspective checkered floor
        for (int row = 0; row < 6; ++row) {
            int y0 = vp.top + 116 + row * 15;
            int y1 = std::min<int>(vp.bottom, y0 + 15);
            for (int col = 0; col < 10; ++col) {
                int x0 = vp.left + col * 38;
                int x1 = std::min<int>(vp.right, x0 + 38);
                bool dark = ((row + col) & 1) != 0;
                if (qd_.colorMode()) {
                    qd_.fillRectRGB({static_cast<int16_t>(y0), static_cast<int16_t>(x0),
                                     static_cast<int16_t>(y1), static_cast<int16_t>(x1)},
                                    dark ? RGBColor{168, 174, 192} : RGBColor{216, 222, 236});
                } else if (dark) {
                    qd_.fillRect({static_cast<int16_t>(y0), static_cast<int16_t>(x0),
                                  static_cast<int16_t>(y1), static_cast<int16_t>(x1)}, QuickDraw::PAT_GRAY);
                }
            }
        }
        // Bouncing position
        double bx = vp.left + vw * 0.5 + std::sin(t * 0.65) * 112.0;
        double bounce = std::abs(std::sin(t * 1.15));
        double by = vp.top + 148.0 - bounce * 88.0;
        double rad = 36.0;
        // Contact shadow
        int sw2 = static_cast<int>(rad * (0.95 - bounce * 0.35));
        MacRect shR = {static_cast<int16_t>(vp.top + 174), static_cast<int16_t>(bx - sw2),
                       static_cast<int16_t>(vp.top + 190), static_cast<int16_t>(bx + sw2)};
        if (qd_.colorMode()) qd_.setForeColor({54, 58, 72});
        qd_.fillOval(shR, QuickDraw::PAT_DKGRAY);
        qd_.setForeColor({0, 0, 0});
        // Checkered rotating glossy sphere
        for (int dy = -36; dy <= 36; dy += step) {
            for (int dx = -36; dx <= 36; dx += step) {
                double r2 = static_cast<double>(dx * dx + dy * dy);
                if (r2 > rad * rad) continue;
                double nz = std::sqrt(rad * rad - r2) / rad;
                double lon = std::atan2(static_cast<double>(dx), nz * rad) + t * 0.85;
                double lat = std::asin(std::clamp(static_cast<double>(dy) / rad, -1.0, 1.0));
                int u = static_cast<int>(std::floor((lon + 6.28318) * 2.5));
                int v = static_cast<int>(std::floor((lat + 3.14159) * 2.5));
                bool red = ((u + v) & 1) == 0;
                if (qd_.colorMode()) {
                    double lx = -0.35, ly = -0.45, lz = 0.82;
                    double dot = std::clamp((dx / rad) * lx + (dy / rad) * ly + nz * lz, 0.25, 1.0);
                    double spec = (dot > 0.90) ? (dot - 0.90) * 8.0 : 0.0;
                    RGBColor base = red ? RGBColor{224, 54, 48} : RGBColor{246, 246, 252};
                    RGBColor lit = {
                        static_cast<uint8_t>(std::clamp<int>(static_cast<int>(base.r * dot + spec * 255), 0, 255)),
                        static_cast<uint8_t>(std::clamp<int>(static_cast<int>(base.g * dot + spec * 255), 0, 255)),
                        static_cast<uint8_t>(std::clamp<int>(static_cast<int>(base.b * dot + spec * 255), 0, 255))
                    };
                    qd_.fillRectRGB({static_cast<int16_t>(by + dy), static_cast<int16_t>(bx + dx),
                                     static_cast<int16_t>(by + dy + step), static_cast<int16_t>(bx + dx + step)}, lit);
                } else {
                    qd_.fillRect({static_cast<int16_t>(by + dy), static_cast<int16_t>(bx + dx),
                                  static_cast<int16_t>(by + dy + step), static_cast<int16_t>(bx + dx + step)},
                                 red ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
                }
            }
        }
    } else if (qtClipIdx_ == 1) {
        // Clip 2: Rainbow Sine Ribbon over midnight grid
        if (qd_.colorMode()) qd_.fillRectRGB(vp, {14, 18, 42});
        static const RGBColor kRib[7] = {
            {238, 68, 68}, {246, 148, 46}, {248, 224, 72},
            {78, 212, 118}, {68, 178, 246}, {112, 108, 238}, {212, 92, 224}
        };
        for (int b = 0; b < 7; ++b) {
            for (int x = 0; x < vw; x += 2) {
                double yy = vp.top + 102.0 + (b - 3) * 14.0 +
                            std::sin(x * 0.032 + t * 1.1 + b * 0.35) * 32.0 +
                            std::cos(x * 0.015 - t * 0.7) * 14.0;
                int iy = std::clamp(static_cast<int>(yy), static_cast<int>(vp.top), static_cast<int>(vp.bottom - 10));
                if (qd_.colorMode()) {
                    qd_.fillRectRGB({static_cast<int16_t>(iy), static_cast<int16_t>(vp.left + x),
                                     static_cast<int16_t>(iy + 9), static_cast<int16_t>(vp.left + x + 2)}, kRib[b]);
                } else {
                    qd_.fillRect({static_cast<int16_t>(iy), static_cast<int16_t>(vp.left + x),
                                  static_cast<int16_t>(iy + 6), static_cast<int16_t>(vp.left + x + 2)}, QuickDraw::PAT_WHITE);
                }
            }
        }
    } else {
        // Clip 3: Starfield Flyby
        if (qd_.colorMode()) qd_.fillRectRGB(vp, {8, 10, 26});
        int cx = vp.left + vw / 2;
        int cy = vp.top + vh / 2;
        for (int i = 0; i < 64; ++i) {
            double ang = i * 2.3999632;
            double z = std::fmod(i * 0.17 + t * 0.22, 1.0);
            double r = z * z * 210.0;
            int sx = cx + static_cast<int>(std::cos(ang) * r);
            int sy = cy + static_cast<int>(std::sin(ang) * r * 0.65);
            if (sx < vp.left + 2 || sx >= vp.right - 3 || sy < vp.top + 2 || sy >= vp.bottom - 3) continue;
            int sz = (z > 0.7) ? 3 : ((z > 0.4) ? 2 : 1);
            RGBColor sc = (i % 5 == 0) ? RGBColor{255, 226, 128} : ((i % 3 == 0) ? RGBColor{146, 212, 255} : RGBColor{246, 248, 255});
            if (qd_.colorMode()) {
                qd_.fillRectRGB({static_cast<int16_t>(sy), static_cast<int16_t>(sx),
                                 static_cast<int16_t>(sy + sz), static_cast<int16_t>(sx + sz)}, sc);
            } else {
                qd_.fillRect({static_cast<int16_t>(sy), static_cast<int16_t>(sx),
                              static_cast<int16_t>(sy + sz), static_cast<int16_t>(sx + sz)}, QuickDraw::PAT_WHITE);
            }
        }
    }
    qd_.frameRect(vp);

    // QuickTime 2.5 Controller Bar (y = 236..264)
    MacRect ctrl = {236, 12, 264, static_cast<int16_t>(width - 12)};
    if (qd_.colorMode()) qd_.fillRectRGB(ctrl, {228, 232, 242});
    else qd_.fillRect(ctrl, QuickDraw::PAT_WHITE);
    qd_.frameRect(ctrl);

    auto drawCtrlBtn = [&](int x0, int x1, const char* lbl, bool active) {
        MacRect br = {239, static_cast<int16_t>(x0), 261, static_cast<int16_t>(x1)};
        if (qd_.colorMode()) qd_.fillRectRGB(br, active ? highlightColorRGB() : RGBColor{246, 248, 254});
        else qd_.fillRect(br, active ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE);
        qd_.frameRect(br);
        qd_.state().txFont = FONT_GENEVA;
        qd_.state().txMode = (!qd_.colorMode() && active) ? srcBic : srcOr;
        qd_.drawCenteredString(br, lbl);
        qd_.state().txMode = srcOr;
    };

    drawCtrlBtn(15, 39, qtMuted_ ? "M" : "V", qtMuted_);
    drawCtrlBtn(41, 67, qtPlaying_ ? "||" : ">", qtPlaying_);
    drawCtrlBtn(69, 89, "<|", false);
    drawCtrlBtn(91, 111, "|>", false);

    // Scrubber groove (x = 114 .. width - 118)
    int scX0 = 114;
    int scX1 = std::max(scX0 + 60, width - 118);
    MacRect groove = {245, static_cast<int16_t>(scX0), 255, static_cast<int16_t>(scX1)};
    if (qd_.colorMode()) qd_.fillRectRGB(groove, {188, 194, 210});
    else qd_.fillRect(groove, QuickDraw::PAT_LTGRAY);
    qd_.frameRect(groove);
    int thumbX = scX0 + (qtFrame_ * (scX1 - scX0)) / std::max(1, movieTotalFrames() - 1);
    if (qd_.colorMode() && thumbX > scX0) {
        qd_.fillRectRGB({246, static_cast<int16_t>(scX0 + 1), 254, static_cast<int16_t>(thumbX)}, {78, 128, 216});
    }
    MacRect thumb = {240, static_cast<int16_t>(thumbX - 4), 260, static_cast<int16_t>(thumbX + 4)};
    if (qd_.colorMode()) qd_.fillRectRGB(thumb, {248, 250, 255});
    else qd_.fillRect(thumb, QuickDraw::PAT_WHITE);
    qd_.frameRect(thumb);

    drawCtrlBtn(scX1 + 5, scX1 + 31, "Lp", qtLoopMovies_);
    qd_.state().txFont = FONT_MONACO;
    qd_.drawStringAt(static_cast<int16_t>(scX1 + 36), 254, formatMovieTimecode());

    // Status strip (y = 270..304)
    qd_.state().txFont = FONT_GENEVA;
    char info[128];
    std::snprintf(info, sizeof(info), "QuickTime 2.5  |  %s  |  Frame %d / %d  |  %s",
                  kMovieClipNames[std::clamp(qtClipIdx_, 0, 2)],
                  qtFrame_ + 1, movieTotalFrames(),
                  qtPlaying_ ? "Playing" : "Paused");
    qd_.drawStringAt(14, 286, info);
    qd_.drawStringAt(14, 300, "Space: Play/Pause  Left/Right: Step  L: Loop  1-3: Clips");
}

void MacDesktop::handleMoviePlayerClick(const DeskWindow& w, int lx, int ly) {
    int width = w.rect.width();

    // Clip selector strip
    if (ly >= 4 && ly <= 24) {
        for (int i = 0; i < 3; ++i) {
            if (lx >= 10 + i * 102 && lx <= 108 + i * 102) {
                setMovieClipIndex(i);
                return;
            }
        }
        if (lx >= width - 72 && lx <= width - 10) {
            setMovieQuality((qtQuality_ + 1) % 3);
            return;
        }
    }

    // Controller bar
    if (ly >= 236 && ly <= 264) {
        int scX0 = 114;
        int scX1 = std::max(scX0 + 60, width - 118);
        if (lx >= 15 && lx <= 39) { setMovieMuted(!qtMuted_); return; }
        if (lx >= 41 && lx <= 67) {
            if (!qtPlaying_ && qtFrame_ >= movieTotalFrames() - 1) qtFrame_ = 0;
            setMoviePlaying(!qtPlaying_);
            return;
        }
        if (lx >= 69 && lx <= 89) { setMoviePlaying(false); setMovieFrame(qtFrame_ - 1); return; }
        if (lx >= 91 && lx <= 111) { setMoviePlaying(false); setMovieFrame(qtFrame_ + 1); return; }
        if (lx >= scX0 - 4 && lx <= scX1 + 4) {
            qtScrubDragging_ = true;
            updateMovieScrubberAt(lx, width);
            return;
        }
        if (lx >= scX1 + 5 && lx <= scX1 + 31) { setMovieLoopEnabled(!qtLoopMovies_); return; }
    }
}

void MacDesktop::handleMoviePlayerKey(uint8_t ascii, int keyCode) {
    if (ascii == ' ') {
        if (!qtPlaying_ && qtFrame_ >= movieTotalFrames() - 1) qtFrame_ = 0;
        setMoviePlaying(!qtPlaying_);
    } else if (keyCode == 0x7B || ascii == 28) {
        setMoviePlaying(false);
        setMovieFrame(qtFrame_ - 1);
    } else if (keyCode == 0x7C || ascii == 29) {
        setMoviePlaying(false);
        setMovieFrame(qtFrame_ + 1);
    } else if (ascii == 'l' || ascii == 'L') {
        setMovieLoopEnabled(!qtLoopMovies_);
    } else if (ascii >= '1' && ascii <= '3') {
        setMovieClipIndex(ascii - '1');
    } else if (ascii == 27) {
        if (auto* tw = topWindow(); tw && tw->kind == DeskWinKind::MoviePlayer) closeWindow(tw->id);
    }
}

// =========================================================================
// Sprint 25: Modem CP, Text CP (Smart Quotes / Tab Width) & Show Clipboard
// =========================================================================


// --- lines 25173..25217 ---
void MacDesktop::openShowClipboard() {
    openOrFocusWindow(DeskWinKind::ShowClipboard, "Clipboard", defaultRectForKind(DeskWinKind::ShowClipboard));
}

void MacDesktop::renderShowClipboard(const DeskWindow& w) {
    int width = w.rect.width();
    int height = w.rect.height();
    qd_.penNormal();

    qd_.fillRect({0, 0, static_cast<int16_t>(height), static_cast<int16_t>(width)}, QuickDraw::PAT_WHITE);
    if (qd_.colorMode()) qd_.fillRectRGB({0, 0, 22, static_cast<int16_t>(width)}, {232, 236, 246});
    qd_.moveTo(0, 22); qd_.lineTo(static_cast<int16_t>(width), 22);

    std::string clip = tb_.getHostClipboardText();
    char hdr[96];
    if (clip.empty()) std::snprintf(hdr, sizeof(hdr), "Clipboard contents: (empty)");
    else std::snprintf(hdr, sizeof(hdr), "Clipboard contents: text  (%zu byte%s)", clip.size(), clip.size() == 1 ? "" : "s");
    qd_.state().txFont = FONT_GENEVA;
    qd_.drawStringAt(10, 15, hdr);

    if (clip.empty()) {
        qd_.drawCenteredString({24, 12, static_cast<int16_t>(height - 12), static_cast<int16_t>(width - 12)},
                               "Use Edit -> Copy (Cmd+C) to place text on the Clipboard.");
        return;
    }

    int x = 12, y = 40;
    int maxX = width - 14;
    int lh = BitmapFonts::lineHeight(FONT_GENEVA) + 2;
    for (size_t i = 0; i < clip.size() && y < height - 10; ++i) {
        char ch = clip[i];
        if (ch == '\r') continue;
        if (ch == '\n') { x = 12; y += lh; continue; }
        int cw = BitmapFonts::charWidth(FONT_GENEVA, static_cast<uint8_t>(ch));
        if (x + cw > maxX) { x = 12; y += lh; if (y >= height - 10) break; }
        qd_.moveTo(static_cast<int16_t>(x), static_cast<int16_t>(y));
        qd_.drawChar(static_cast<uint8_t>(ch));
        x += cw;
    }
}

// =========================================================================
// Sprint 26: PC Exchange CP, AppleTalk CP & Live Mountable RAM Disk
// =========================================================================


} // namespace mac
