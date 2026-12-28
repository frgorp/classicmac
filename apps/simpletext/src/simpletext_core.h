#pragma once

#include "../../macpaint/src/macpaint_core.h"
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace simpletext_app {

enum StyleFlags : uint8_t {
    kStylePlain     = 0,
    kStyleBold      = 1 << 0,
    kStyleItalic    = 1 << 1,
    kStyleUnderline = 1 << 2,
};

struct DocStats {
    size_t chars = 0;
    size_t words = 0;
    size_t lines = 1;
};

class SimpleTextDocument {
public:
    static constexpr size_t kMaxUndo = 32;

    SimpleTextDocument() = default;

    const std::string& text() const { return text_; }
    const std::vector<uint8_t>& styles() const { return styles_; }
    size_t selStart() const { return selStart_; }
    size_t selEnd() const { return selEnd_; }
    bool modified() const { return modified_; }

    void clear() {
        pushUndo();
        text_.clear();
        styles_.clear();
        selStart_ = selEnd_ = 0;
        modified_ = true;
    }

    void setText(const std::string& s, uint8_t style = kStylePlain) {
        pushUndo();
        text_ = normalizeLineEndings(s);
        styles_.assign(text_.size(), style);
        selStart_ = selEnd_ = text_.size();
        modified_ = true;
    }

    void setSelection(size_t a, size_t b) {
        a = std::min(a, text_.size());
        b = std::min(b, text_.size());
        if (a > b) std::swap(a, b);
        selStart_ = a;
        selEnd_ = b;
    }

    void selectAll() {
        selStart_ = 0;
        selEnd_ = text_.size();
    }

    void insertText(const std::string& ins, uint8_t style = kStylePlain) {
        pushUndo();
        std::string norm = normalizeLineEndings(ins);
        if (selEnd_ > selStart_) {
            text_.erase(selStart_, selEnd_ - selStart_);
            styles_.erase(styles_.begin() + static_cast<ptrdiff_t>(selStart_),
                          styles_.begin() + static_cast<ptrdiff_t>(selEnd_));
        }
        text_.insert(selStart_, norm);
        styles_.insert(styles_.begin() + static_cast<ptrdiff_t>(selStart_), norm.size(), style);
        selStart_ += norm.size();
        selEnd_ = selStart_;
        modified_ = true;
    }

    void deleteSelectionOrBackspace() {
        if (selEnd_ > selStart_) {
            pushUndo();
            text_.erase(selStart_, selEnd_ - selStart_);
            styles_.erase(styles_.begin() + static_cast<ptrdiff_t>(selStart_),
                          styles_.begin() + static_cast<ptrdiff_t>(selEnd_));
            selEnd_ = selStart_;
            modified_ = true;
        } else if (selStart_ > 0) {
            pushUndo();
            --selStart_;
            text_.erase(selStart_, 1);
            styles_.erase(styles_.begin() + static_cast<ptrdiff_t>(selStart_));
            selEnd_ = selStart_;
            modified_ = true;
        }
    }

    void toggleStyle(uint8_t flag) {
        if (selEnd_ <= selStart_ || selEnd_ > styles_.size()) return;
        pushUndo();
        bool allSet = true;
        for (size_t i = selStart_; i < selEnd_; ++i) {
            if ((styles_[i] & flag) == 0) { allSet = false; break; }
        }
        for (size_t i = selStart_; i < selEnd_; ++i) {
            if (allSet) styles_[i] = static_cast<uint8_t>(styles_[i] & ~flag);
            else        styles_[i] = static_cast<uint8_t>(styles_[i] | flag);
        }
        modified_ = true;
    }

    uint8_t styleAt(size_t idx) const {
        return (idx < styles_.size()) ? styles_[idx] : static_cast<uint8_t>(kStylePlain);
    }

    // Converts straight ASCII quotes into MacRoman typographic curly quotes (0xD2/0xD3/0xD4/0xD5)
    size_t applySmartQuotes() {
        if (text_.empty()) return 0;
        pushUndo();
        size_t converted = 0;
        for (size_t i = 0; i < text_.size(); ++i) {
            uint8_t ch = static_cast<uint8_t>(text_[i]);
            bool prevBoundary = (i == 0);
            if (!prevBoundary) {
                uint8_t p = static_cast<uint8_t>(text_[i - 1]);
                prevBoundary = (p == ' ' || p == '\t' || p == '\n' || p == '\r' ||
                                p == '(' || p == '[' || p == '{' || p == 0xD2u || p == 0xD4u);
            }
            if (ch == '"') {
                text_[i] = static_cast<char>(prevBoundary ? 0xD2u : 0xD3u);
                ++converted;
            } else if (ch == '\'') {
                text_[i] = static_cast<char>(prevBoundary ? 0xD4u : 0xD5u);
                ++converted;
            }
        }
        if (converted > 0) modified_ = true;
        return converted;
    }

    bool find(const std::string& needle, bool caseSensitive = false, size_t startPos = 0) {
        if (needle.empty() || text_.empty()) return false;
        auto eqChar = [caseSensitive](char a, char b) {
            if (caseSensitive) return a == b;
            return std::tolower(static_cast<unsigned char>(a)) ==
                   std::tolower(static_cast<unsigned char>(b));
        };
        auto matchAt = [&](size_t pos) -> bool {
            if (pos + needle.size() > text_.size()) return false;
            for (size_t k = 0; k < needle.size(); ++k) {
                if (!eqChar(text_[pos + k], needle[k])) return false;
            }
            return true;
        };
        lastFind_ = needle;
        lastFindCase_ = caseSensitive;
        startPos = std::min(startPos, text_.size());
        for (size_t i = startPos; i + needle.size() <= text_.size(); ++i) {
            if (matchAt(i)) { selStart_ = i; selEnd_ = i + needle.size(); return true; }
        }
        for (size_t i = 0; i < startPos && i + needle.size() <= text_.size(); ++i) {
            if (matchAt(i)) { selStart_ = i; selEnd_ = i + needle.size(); return true; }
        }
        return false;
    }

    bool findNext() {
        if (lastFind_.empty()) return false;
        size_t from = (selEnd_ > selStart_) ? selEnd_ : selStart_;
        return find(lastFind_, lastFindCase_, from);
    }

    DocStats stats() const {
        DocStats st;
        st.chars = text_.size();
        st.lines = 1;
        bool inWord = false;
        for (char c : text_) {
            if (c == '\n') ++st.lines;
            if (std::isspace(static_cast<unsigned char>(c))) {
                inWord = false;
            } else if (!inWord) {
                inWord = true;
                ++st.words;
            }
        }
        return st;
    }

    bool undo() {
        if (undoStack_.empty()) return false;
        redoStack_.push_back({text_, styles_, selStart_, selEnd_});
        Snapshot s = std::move(undoStack_.back());
        undoStack_.pop_back();
        text_ = std::move(s.text);
        styles_ = std::move(s.styles);
        selStart_ = s.selStart;
        selEnd_ = s.selEnd;
        return true;
    }

    bool redo() {
        if (redoStack_.empty()) return false;
        undoStack_.push_back({text_, styles_, selStart_, selEnd_});
        Snapshot s = std::move(redoStack_.back());
        redoStack_.pop_back();
        text_ = std::move(s.text);
        styles_ = std::move(s.styles);
        selStart_ = s.selStart;
        selEnd_ = s.selEnd;
        return true;
    }

    bool saveFile(const std::string& path) const {
        std::ofstream ofs(path, std::ios::binary);
        if (!ofs) return false;
        ofs.write(text_.data(), static_cast<std::streamsize>(text_.size()));
        return static_cast<bool>(ofs);
    }

    bool loadFile(const std::string& path) {
        std::ifstream ifs(path, std::ios::binary);
        if (!ifs) return false;
        std::ostringstream oss;
        oss << ifs.rdbuf();
        setText(oss.str());
        modified_ = false;
        return true;
    }

    void populateDemoDocument() {
        setText(
            "SimpleText 1.3 - Standalone Classic Mac Editor\n"
            "\n"
            "Welcome to ClassicMac OS 7.5.5!\n"
            "Features: Bold, Italic, Underline styles, Smart Quotes,\n"
            "Find/Find Next, Undo/Redo, and MacRoman .txt save/open.\n"
            "\n"
            "Tip: Try \"Smart Quotes\" or press Ctrl/Cmd+S to save.\n"
        );
        setSelection(0, 14);
        toggleStyle(kStyleBold);
        setSelection(17, 46);
        toggleStyle(kStyleItalic);
        setSelection(0, 0);
        modified_ = false;
    }

    // Minimal clean-room Classic Mac SimpleText window renderer (RGBA32)
    void renderUI(std::vector<uint8_t>& outRGBA, int& outW, int& outH) const {
        outW = 600;
        outH = 380;
        outRGBA.assign(static_cast<size_t>(outW * outH * 4), 255u);
        auto put = [&](int x, int y, uint8_t r, uint8_t g, uint8_t b) {
            if (x < 0 || y < 0 || x >= outW || y >= outH) return;
            size_t o = static_cast<size_t>((y * outW + x) * 4);
            outRGBA[o + 0] = r; outRGBA[o + 1] = g; outRGBA[o + 2] = b; outRGBA[o + 3] = 255;
        };
        auto fillR = [&](int x, int y, int rw, int rh, uint8_t r, uint8_t g, uint8_t b) {
            for (int yy = y; yy < y + rh; ++yy)
                for (int xx = x; xx < x + rw; ++xx) put(xx, yy, r, g, b);
        };
        auto frameR = [&](int x, int y, int rw, int rh, uint8_t r, uint8_t g, uint8_t b) {
            fillR(x, y, rw, 1, r, g, b);
            fillR(x, y + rh - 1, rw, 1, r, g, b);
            fillR(x, y, 1, rh, r, g, b);
            fillR(x + rw - 1, y, 1, rh, r, g, b);
        };
        auto drawCh = [&](int x, int y, char c, uint8_t style, uint8_t r, uint8_t g, uint8_t b) {
            uint8_t uc = static_cast<uint8_t>(c);
            if (uc == 0xD2u || uc == 0xD3u) c = '"';
            else if (uc == 0xD4u || uc == 0xD5u) c = '\'';
            const uint8_t* g5 = macpaint_app::detail::glyph5x7(c);
            for (int row = 0; row < 7; ++row) {
                int skew = (style & kStyleItalic) ? ((6 - row) / 3) : 0;
                for (int col = 0; col < 5; ++col) {
                    if ((g5[row] >> (4 - col)) & 1u) {
                        put(x + col + skew, y + row, r, g, b);
                        if (style & kStyleBold) put(x + col + skew + 1, y + row, r, g, b);
                    }
                }
            }
            if (style & kStyleUnderline) fillR(x, y + 8, 6, 1, r, g, b);
        };
        auto drawStr = [&](int x, int y, const std::string& s, uint8_t r, uint8_t g, uint8_t b) {
            int cx = x;
            for (char c : s) { drawCh(cx, y, c, kStylePlain, r, g, b); cx += 6; }
        };

        // Menu bar & Classic Platinum title bar
        fillR(0, 0, outW, 20, 240, 240, 240);
        fillR(0, 19, outW, 1, 0, 0, 0);
        drawStr(14, 6, "FILE  EDIT  FONT  SIZE  STYLE  SOUND", 0, 0, 0);

        fillR(0, 20, outW, 20, 232, 232, 238);
        for (int s = 0; s < 6; ++s) fillR(6, 24 + s * 2, outW - 12, 1, 130, 130, 140);
        std::string title = modified_ ? "UNTITLED * - SIMPLETEXT" : "UNTITLED - SIMPLETEXT";
        int tw = static_cast<int>(title.size()) * 6 + 16;
        int tx = (outW - tw) / 2;
        fillR(tx, 22, tw, 16, 232, 232, 238);
        drawStr(tx + 8, 26, title, 0, 0, 0);
        fillR(0, 39, outW, 1, 0, 0, 0);

        // Text body
        int x = 16, y = 54;
        for (size_t i = 0; i < text_.size(); ++i) {
            char c = text_[i];
            if (c == '\n') { x = 16; y += 14; if (y > outH - 36) break; continue; }
            bool sel = (i >= selStart_ && i < selEnd_);
            if (sel) fillR(x, y - 2, 7, 12, 150, 196, 255);
            drawCh(x, y, c, styleAt(i), 0, 0, 0);
            x += 7;
            if (x > outW - 28) { x = 16; y += 14; }
        }

        // Scrollbar on right + status bar at bottom
        fillR(outW - 16, 40, 16, outH - 62, 224, 224, 230);
        frameR(outW - 16, 40, 16, outH - 62, 0, 0, 0);
        fillR(0, outH - 22, outW, 22, 236, 236, 242);
        fillR(0, outH - 22, outW, 1, 0, 0, 0);
        DocStats st = stats();
        drawStr(12, outH - 14,
                "LINES:" + std::to_string(st.lines) +
                "  WORDS:" + std::to_string(st.words) +
                "  CHARS:" + std::to_string(st.chars), 0, 0, 0);
    }

    bool exportUIScreenshotPNG(const std::string& path) const {
        std::vector<uint8_t> rgba;
        int uw = 0, uh = 0;
        renderUI(rgba, uw, uh);
        std::vector<uint8_t> rgb(static_cast<size_t>(uw * uh * 3));
        for (int i = 0; i < uw * uh; ++i) {
            rgb[static_cast<size_t>(i * 3 + 0)] = rgba[static_cast<size_t>(i * 4 + 0)];
            rgb[static_cast<size_t>(i * 3 + 1)] = rgba[static_cast<size_t>(i * 4 + 1)];
            rgb[static_cast<size_t>(i * 3 + 2)] = rgba[static_cast<size_t>(i * 4 + 2)];
        }
        return macpaint_app::detail::writePngRGB(path, rgb.data(), uw, uh);
    }

private:
    struct Snapshot {
        std::string text;
        std::vector<uint8_t> styles;
        size_t selStart = 0;
        size_t selEnd = 0;
    };

    static std::string normalizeLineEndings(const std::string& s) {
        std::string out;
        out.reserve(s.size());
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '\r') {
                out.push_back('\n');
                if (i + 1 < s.size() && s[i + 1] == '\n') ++i;
            } else {
                out.push_back(s[i]);
            }
        }
        return out;
    }

    void pushUndo() {
        undoStack_.push_back({text_, styles_, selStart_, selEnd_});
        if (undoStack_.size() > kMaxUndo) undoStack_.erase(undoStack_.begin());
        redoStack_.clear();
    }

    std::string text_;
    std::vector<uint8_t> styles_;
    size_t selStart_ = 0;
    size_t selEnd_ = 0;
    bool modified_ = false;
    std::string lastFind_;
    bool lastFindCase_ = false;
    std::vector<Snapshot> undoStack_;
    std::vector<Snapshot> redoStack_;
};

} // namespace simpletext_app
