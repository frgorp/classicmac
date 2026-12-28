#pragma once

#include "../../macpaint/src/macpaint_core.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <sstream>
#include <string>
#include <vector>

namespace calculator_app {

enum class CalcMode : int {
    Standard = 0,
    Scientific = 1,
};

struct RegionalFormat {
    char decimalSep = '.';
    char thousandsSep = ',';
};

class CalculatorEngine {
public:
    static constexpr int kWinW = 540;
    static constexpr int kWinH = 414;

    CalculatorEngine() { resetAll(); }

    CalcMode mode() const { return mode_; }
    void setMode(CalcMode m) { mode_ = m; }
    bool isDegrees() const { return degrees_; }
    void setDegrees(bool deg) { degrees_ = deg; }
    RegionalFormat regionalFormat() const { return fmt_; }
    void setRegionalFormat(RegionalFormat f) { fmt_ = f; }

    double value() const { return error_ ? 0.0 : parseDisplay(); }
    double memory() const { return memory_; }
    bool hasMemory() const { return std::fabs(memory_) > 1e-15; }
    bool hasError() const { return error_; }
    const std::string& rawDisplay() const { return display_; }
    const std::vector<std::string>& tape() const { return tape_; }
    char pendingOp() const { return pendingOp_; }

    std::string formattedDisplay() const {
        if (error_) return "ERROR";
        std::string s = display_;
        bool neg = (!s.empty() && s[0] == '-');
        if (neg) s = s.substr(1);
        size_t dotPos = s.find('.');
        std::string intPart = (dotPos == std::string::npos) ? s : s.substr(0, dotPos);
        std::string fracPart = (dotPos == std::string::npos) ? "" : s.substr(dotPos + 1);
        std::string withSep;
        for (size_t i = 0; i < intPart.size(); ++i) {
            if (i > 0 && ((intPart.size() - i) % 3 == 0) && fmt_.thousandsSep != '\0') {
                withSep.push_back(fmt_.thousandsSep);
            }
            withSep.push_back(intPart[i]);
        }
        std::string out = (neg ? "-" : "") + withSep;
        if (dotPos != std::string::npos) {
            out.push_back(fmt_.decimalSep);
            out += fracPart;
        }
        return out;
    }

    void resetAll() {
        display_ = "0";
        accum_ = 0.0;
        pendingOp_ = 0;
        enteringNew_ = true;
        error_ = false;
        tape_.clear();
    }

    void clearEntry() {
        display_ = "0";
        enteringNew_ = true;
        error_ = false;
    }

    void inputDigit(char d) {
        if (d < '0' || d > '9') return;
        if (error_) clearEntry();
        if (enteringNew_ || display_ == "0") {
            display_ = std::string(1, d);
            enteringNew_ = false;
        } else if (display_.size() < 16) {
            display_.push_back(d);
        }
    }

    void inputDecimal() {
        if (error_) clearEntry();
        if (enteringNew_) {
            display_ = "0.";
            enteringNew_ = false;
        } else if (display_.find('.') == std::string::npos && display_.size() < 15) {
            display_.push_back('.');
        }
    }

    void backspace() {
        if (error_ || enteringNew_) return;
        if (display_.size() <= 1 || (display_.size() == 2 && display_[0] == '-')) {
            display_ = "0";
            enteringNew_ = true;
        } else {
            display_.pop_back();
        }
    }

    void negate() {
        if (error_) return;
        setDisplayFromDouble(-parseDisplay());
    }

    void inputOp(char op) {
        if (error_) return;
        double cur = parseDisplay();
        if (pendingOp_ != 0 && !enteringNew_) {
            double res = applyBinary(accum_, pendingOp_, cur);
            if (error_) return;
            pushTape(formatNum(accum_) + " " + opStr(pendingOp_) + " " + formatNum(cur) + " = " + formatNum(res));
            accum_ = res;
            setDisplayFromDouble(res);
        } else {
            accum_ = cur;
        }
        pendingOp_ = op;
        enteringNew_ = true;
    }

    void equals() {
        if (error_) return;
        if (pendingOp_ == 0) return;
        double cur = parseDisplay();
        double res = applyBinary(accum_, pendingOp_, cur);
        if (error_) return;
        pushTape(formatNum(accum_) + " " + opStr(pendingOp_) + " " + formatNum(cur) + " = " + formatNum(res));
        accum_ = res;
        pendingOp_ = 0;
        setDisplayFromDouble(res);
        enteringNew_ = true;
    }

    void percent() {
        if (error_) return;
        double cur = parseDisplay();
        double v = (pendingOp_ == '+' || pendingOp_ == '-') ? (accum_ * cur / 100.0) : (cur / 100.0);
        setDisplayFromDouble(v);
        enteringNew_ = true;
    }

    // Memory keys: MC / MR / M+ / M-
    void memoryClear() { memory_ = 0.0; pushTape("MC"); }
    void memoryRecall() { setDisplayFromDouble(memory_); enteringNew_ = true; }
    void memoryAdd() {
        if (error_) return;
        memory_ += parseDisplay();
        pushTape("M+ " + formatNum(parseDisplay()) + " -> " + formatNum(memory_));
        enteringNew_ = true;
    }
    void memorySub() {
        if (error_) return;
        memory_ -= parseDisplay();
        pushTape("M- " + formatNum(parseDisplay()) + " -> " + formatNum(memory_));
        enteringNew_ = true;
    }

    // Scientific unary functions & constants
    void applyUnary(const std::string& fn) {
        if (error_) return;
        double x = parseDisplay();
        double rad = degrees_ ? (x * 3.14159265358979323846 / 180.0) : x;
        double res = x;
        if (fn == "sin") res = std::sin(rad);
        else if (fn == "cos") res = std::cos(rad);
        else if (fn == "tan") res = std::tan(rad);
        else if (fn == "asin") {
            if (x < -1.0 || x > 1.0) { setError(); return; }
            res = std::asin(x);
            if (degrees_) res = res * 180.0 / 3.14159265358979323846;
        } else if (fn == "acos") {
            if (x < -1.0 || x > 1.0) { setError(); return; }
            res = std::acos(x);
            if (degrees_) res = res * 180.0 / 3.14159265358979323846;
        } else if (fn == "atan") {
            res = std::atan(x);
            if (degrees_) res = res * 180.0 / 3.14159265358979323846;
        } else if (fn == "sqrt") {
            if (x < 0.0) { setError(); return; }
            res = std::sqrt(x);
        } else if (fn == "sq") {
            res = x * x;
        } else if (fn == "inv") {
            if (std::fabs(x) < 1e-15) { setError(); return; }
            res = 1.0 / x;
        } else if (fn == "ln") {
            if (x <= 0.0) { setError(); return; }
            res = std::log(x);
        } else if (fn == "log") {
            if (x <= 0.0) { setError(); return; }
            res = std::log10(x);
        } else if (fn == "exp") {
            res = std::exp(x);
        } else if (fn == "fact") {
            if (x < 0.0 || x > 20.0 || std::floor(x) != x) { setError(); return; }
            double f = 1.0;
            for (int i = 2; i <= static_cast<int>(x); ++i) f *= i;
            res = f;
        } else if (fn == "pi") {
            setDisplayFromDouble(3.14159265358979323846);
            enteringNew_ = true;
            return;
        } else if (fn == "e") {
            setDisplayFromDouble(2.71828182845904523536);
            enteringNew_ = true;
            return;
        }
        if (!std::isfinite(res)) { setError(); return; }
        pushTape(fn + "(" + formatNum(x) + ") = " + formatNum(res));
        setDisplayFromDouble(res);
        enteringNew_ = true;
    }

    void populateDemoSession() {
        resetAll();
        setMode(CalcMode::Scientific);
        setDegrees(true);
        // Perform realistic multi-step session with Paper Tape & Memory!
        inputDigit('1'); inputDigit('2'); inputDigit('5'); inputDigit('0');
        inputOp('+');
        inputDigit('7'); inputDigit('5'); inputDigit('0');
        equals();
        memoryAdd();
        clearEntry();
        inputDigit('3'); inputDigit('0');
        applyUnary("sin");
        clearEntry();
        inputDigit('2');
        inputOp('^');
        inputDigit('1'); inputDigit('0');
        equals();
        inputOp('*');
        inputDigit('1'); inputDecimal(); inputDigit('5');
        equals();
    }

    void renderUI(std::vector<uint8_t>& outRGBA, int& outW, int& outH) const {
        outW = kWinW;
        outH = kWinH;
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
        auto drawTxt = [&](int x, int y, const std::string& s, uint8_t r, uint8_t g, uint8_t b, int scale = 1) {
            int cx = x;
            for (char c : s) {
                const uint8_t* g5 = macpaint_app::detail::glyph5x7(c);
                for (int row = 0; row < 7; ++row) {
                    for (int col = 0; col < 5; ++col) {
                        if ((g5[row] >> (4 - col)) & 1u) {
                            fillR(cx + col * scale, y + row * scale, scale, scale, r, g, b);
                        }
                    }
                }
                cx += 6 * scale;
            }
        };
        auto drawBtn = [&](int x, int y, int w, int h, const std::string& lbl,
                           uint8_t br, uint8_t bg, uint8_t bb, uint8_t tr = 0, uint8_t tg = 0, uint8_t tb = 0) {
            fillR(x + 2, y + 2, w, h, 70, 70, 82); // classic Mac hard drop shadow
            fillR(x, y, w, h, br, bg, bb);
            fillR(x + 1, y + 1, w - 2, 1, std::min(255, br + 25), std::min(255, bg + 25), std::min(255, bb + 25));
            frameR(x, y, w, h, 0, 0, 0);
            int tw = static_cast<int>(lbl.size()) * 6;
            drawTxt(x + (w - tw) / 2, y + (h - 7) / 2, lbl, tr, tg, tb);
        };

        // Menu bar & Platinum title bar
        fillR(0, 0, outW, 20, 240, 240, 240);
        fillR(0, 19, outW, 1, 0, 0, 0);
        drawTxt(14, 6, "FILE  EDIT  VIEW  TAPE  HELP", 0, 0, 0);

        fillR(0, 20, outW, 20, 232, 232, 238);
        for (int s = 0; s < 6; ++s) fillR(6, 24 + s * 2, outW - 12, 1, 130, 130, 140);
        fillR(8, 24, 12, 12, 255, 255, 255);
        frameR(8, 24, 12, 12, 0, 0, 0);
        std::string title = (mode_ == CalcMode::Scientific) ? "SCIENTIFIC CALCULATOR" : "CALCULATOR";
        int tw = static_cast<int>(title.size()) * 6 + 16;
        fillR((outW - tw) / 2, 22, tw, 16, 232, 232, 238);
        drawTxt((outW - tw) / 2 + 8, 26, title, 0, 0, 0);
        fillR(0, 39, outW, 1, 0, 0, 0);

        // Body background
        fillR(0, 40, outW, outH - 40, 212, 214, 222);

        // Mode switcher tabs (STD | SCI | DEG/RAD)
        drawBtn(16, 50, 56, 22, "STD",
                mode_ == CalcMode::Standard ? 42 : 238,
                mode_ == CalcMode::Standard ? 82 : 238,
                mode_ == CalcMode::Standard ? 176 : 242,
                mode_ == CalcMode::Standard ? 255 : 0,
                mode_ == CalcMode::Standard ? 255 : 0,
                mode_ == CalcMode::Standard ? 255 : 0);
        drawBtn(78, 50, 56, 22, "SCI",
                mode_ == CalcMode::Scientific ? 42 : 238,
                mode_ == CalcMode::Scientific ? 82 : 238,
                mode_ == CalcMode::Scientific ? 176 : 242,
                mode_ == CalcMode::Scientific ? 255 : 0,
                mode_ == CalcMode::Scientific ? 255 : 0,
                mode_ == CalcMode::Scientific ? 255 : 0);
        drawBtn(146, 50, 56, 22, degrees_ ? "DEG" : "RAD", 232, 236, 244);

        // Dark LCD readout screen
        int dispW = 292;
        fillR(16, 80, dispW, 50, 216, 230, 206); // classic crisp green-gray LCD
        frameR(16, 80, dispW, 50, 0, 0, 0);
        frameR(17, 81, dispW - 2, 48, 120, 138, 114);
        if (hasMemory()) drawTxt(24, 86, "M", 30, 52, 26);
        drawTxt(42, 86, degrees_ ? "DEG" : "RAD", 56, 76, 48);
        if (pendingOp_) drawTxt(dispW - 4, 86, std::string(1, pendingOp_), 30, 52, 26);
        std::string disp = formattedDisplay();
        int dw = static_cast<int>(disp.size()) * 12;
        drawTxt(16 + dispW - 10 - dw, 104, disp, 14, 24, 14, 2);

        // Keypad layout
        auto grid = buttons();
        for (const auto& b : grid) {
            drawBtn(b.x, b.y, b.w, b.h, b.label, b.br, b.bg, b.bb, b.tr, b.tg, b.tb);
        }

        // Right-hand Paper Tape panel
        int tx = 322, ty = 50, tW = outW - tx - 14, tH = outH - ty - 14;
        fillR(tx + 2, ty + 2, tW, tH, 90, 92, 100);
        fillR(tx, ty, tW, tH, 254, 252, 240); // warm paper tape tint
        frameR(tx, ty, tW, tH, 0, 0, 0);
        fillR(tx + 1, ty + 1, tW - 2, 20, 224, 226, 234);
        fillR(tx + 1, ty + 21, tW - 2, 1, 0, 0, 0);
        drawTxt(tx + 8, ty + 7, "PAPER TAPE", 0, 0, 0);
        int maxLines = (tH - 32) / 14;
        size_t start = (tape_.size() > static_cast<size_t>(maxLines))
                       ? (tape_.size() - static_cast<size_t>(maxLines)) : 0;
        int ly = ty + 30;
        for (size_t i = start; i < tape_.size(); ++i) {
            std::string line = tape_[i];
            if (line.size() > 30) line = line.substr(0, 30);
            drawTxt(tx + 8, ly, line, 20, 28, 42);
            ly += 14;
        }
        if (hasMemory()) {
            fillR(tx + 1, ty + tH - 22, tW - 2, 21, 236, 238, 242);
            fillR(tx + 1, ty + tH - 22, tW - 2, 1, 140, 140, 150);
            drawTxt(tx + 8, ty + tH - 14, "MEM: " + formatNum(memory_), 42, 82, 176);
        }
    }

    bool handleUIClick(int ux, int uy) {
        if (uy >= 50 && uy < 72) {
            if (ux >= 16 && ux < 72) { mode_ = CalcMode::Standard; return true; }
            if (ux >= 78 && ux < 134) { mode_ = CalcMode::Scientific; return true; }
            if (ux >= 146 && ux < 202) { degrees_ = !degrees_; return true; }
        }
        for (const auto& b : buttons()) {
            if (ux >= b.x && ux < b.x + b.w && uy >= b.y && uy < b.y + b.h) {
                if (b.label.size() == 1 && b.label[0] >= '0' && b.label[0] <= '9') inputDigit(b.label[0]);
                else if (b.label == ".") inputDecimal();
                else if (b.label == "AC") resetAll();
                else if (b.label == "C") clearEntry();
                else if (b.label == "+/-") negate();
                else if (b.label == "%") percent();
                else if (b.label == "+") inputOp('+');
                else if (b.label == "-") inputOp('-');
                else if (b.label == "*") inputOp('*');
                else if (b.label == "/") inputOp('/');
                else if (b.label == "X^Y") inputOp('^');
                else if (b.label == "=") equals();
                else if (b.label == "MC") memoryClear();
                else if (b.label == "MR") memoryRecall();
                else if (b.label == "M+") memoryAdd();
                else if (b.label == "M-") memorySub();
                else if (b.label == "SIN") applyUnary("sin");
                else if (b.label == "COS") applyUnary("cos");
                else if (b.label == "TAN") applyUnary("tan");
                else if (b.label == "SQR") applyUnary("sqrt");
                else if (b.label == "X^2") applyUnary("sq");
                else if (b.label == "1/X") applyUnary("inv");
                else if (b.label == "LN") applyUnary("ln");
                else if (b.label == "LOG") applyUnary("log");
                else if (b.label == "PI") applyUnary("pi");
                else if (b.label == "N!") applyUnary("fact");
                return true;
            }
        }
        return false;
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
    struct Btn {
        int x, y, w, h;
        std::string label;
        uint8_t br, bg, bb, tr, tg, tb;
    };

    std::vector<Btn> buttons() const {
        std::vector<Btn> out;
        auto add = [&](int x, int y, int w, int h, const char* l,
                       uint8_t br, uint8_t bg, uint8_t bb, uint8_t tr = 0, uint8_t tg = 0, uint8_t tb = 0) {
            out.push_back({x, y, w, h, l, br, bg, bb, tr, tg, tb});
        };
        int y0 = 142;
        if (mode_ == CalcMode::Scientific) {
            const char* sci[2][5] = {
                {"SIN", "COS", "TAN", "LN",  "LOG"},
                {"SQR", "X^2", "X^Y", "PI",  "N!"},
            };
            for (int r = 0; r < 2; ++r)
                for (int c = 0; c < 5; ++c)
                    add(16 + c * 59, y0 + r * 31, 54, 26, sci[r][c], 188, 202, 224);
            y0 += 66;
        }
        int rh = (mode_ == CalcMode::Scientific) ? 28 : 38;
        int gap = 4;
        const char* rows[5][4] = {
            {"MC", "MR", "M+", "M-"},
            {"AC", "C",  "%",  "/"},
            {"7",  "8",  "9",  "*"},
            {"4",  "5",  "6",  "-"},
            {"1",  "2",  "3",  "+"},
        };
        for (int r = 0; r < 5; ++r) {
            for (int c = 0; c < 4; ++c) {
                bool isOp = (c == 3 && r >= 1);
                bool isMem = (r == 0);
                bool isClr = (r == 1 && (c == 0 || c == 1));
                uint8_t br = isOp ? 242 : (isClr ? 222 : (isMem ? 208 : 246));
                uint8_t bg = isOp ? 148 : (isClr ? 96  : (isMem ? 210 : 246));
                uint8_t bb = isOp ? 54  : (isClr ? 96  : (isMem ? 218 : 250));
                uint8_t tr = (isOp || isClr) ? 255 : 0;
                uint8_t tg = (isOp || isClr) ? 255 : 0;
                uint8_t tb = (isOp || isClr) ? 255 : 0;
                add(16 + c * 74, y0 + r * (rh + gap), 68, rh, rows[r][c], br, bg, bb, tr, tg, tb);
            }
        }
        int by = y0 + 5 * (rh + gap);
        add(16, by, 68, rh, "0", 246, 246, 250);
        add(16 + 74, by, 68, rh, ".", 246, 246, 250);
        add(16 + 148, by, 68, rh, "+/-", 224, 224, 232);
        add(16 + 222, by, 68, rh, "=", 42, 82, 176, 255, 255, 255);
        return out;
    }

    double parseDisplay() const {
        try { return std::stod(display_); } catch (...) { return 0.0; }
    }

    void setError() {
        error_ = true;
        display_ = "ERROR";
        pendingOp_ = 0;
        enteringNew_ = true;
    }

    double applyBinary(double a, char op, double b) {
        double res = 0.0;
        switch (op) {
            case '+': res = a + b; break;
            case '-': res = a - b; break;
            case '*': res = a * b; break;
            case '/':
                if (std::fabs(b) < 1e-15) { setError(); return 0.0; }
                res = a / b;
                break;
            case '^': res = std::pow(a, b); break;
            default: res = b; break;
        }
        if (!std::isfinite(res)) { setError(); return 0.0; }
        return res;
    }

    static std::string opStr(char op) {
        return std::string(1, op);
    }

    static std::string formatNum(double v) {
        if (std::fabs(v) < 1e-12) v = 0.0;
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%.10g", v);
        return std::string(buf);
    }

    void setDisplayFromDouble(double v) {
        display_ = formatNum(v);
    }

    void pushTape(const std::string& line) {
        tape_.push_back(line);
        if (tape_.size() > 64) tape_.erase(tape_.begin());
    }

    CalcMode mode_ = CalcMode::Standard;
    bool degrees_ = true;
    RegionalFormat fmt_{};
    std::string display_ = "0";
    double accum_ = 0.0;
    double memory_ = 0.0;
    char pendingOp_ = 0;
    bool enteringNew_ = true;
    bool error_ = false;
    std::vector<std::string> tape_;
};

} // namespace calculator_app
