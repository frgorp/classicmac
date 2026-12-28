#pragma once

#include "../../macpaint/src/macpaint_core.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace script_editor_app {

struct SyntaxResult {
    bool ok = true;
    int errorLine = -1;
    std::string message = "Syntax OK";
};

struct RunResult {
    bool ok = true;
    std::string resultValue;
    std::vector<std::string> eventLog;
    std::string error;
};

class ScriptEditorEngine {
public:
    static constexpr int kWinW = 600;
    static constexpr int kWinH = 420;

    ScriptEditorEngine() = default;

    const std::string& source() const { return source_; }
    void setSource(const std::string& s) { source_ = s; }
    bool isRecording() const { return recording_; }
    void startRecording() { recording_ = true; lastLog_.push_back("-- Recording started"); }
    void stopRecording() { recording_ = false; lastLog_.push_back("-- Recording stopped"); }
    const std::vector<std::string>& eventLog() const { return lastLog_; }
    const std::string& lastResult() const { return lastResult_; }
    const std::string& syntaxStatus() const { return syntaxStatus_; }
    bool syntaxOk() const { return syntaxOk_; }

    void appendRecordedCommand(const std::string& cmd) {
        if (!recording_) return;
        if (!source_.empty() && source_.back() != '\n') source_.push_back('\n');
        source_ += cmd + "\n";
    }

    static std::string trim(const std::string& s) {
        size_t a = 0;
        while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
        size_t b = s.size();
        while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
        return s.substr(a, b - a);
    }

    static std::string toLower(std::string s) {
        for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return s;
    }

    SyntaxResult checkSyntax() {
        auto lines = splitLines(source_);
        int tellDepth = 0, repeatDepth = 0;
        for (size_t i = 0; i < lines.size(); ++i) {
            std::string t = trim(stripComment(lines[i]));
            if (t.empty()) continue;
            // Unclosed double quote check
            bool inStr = false;
            for (char c : t) {
                if (c == '"') inStr = !inStr;
            }
            if (inStr) {
                syntaxOk_ = false;
                syntaxStatus_ = "LINE " + std::to_string(i + 1) + ": UNCLOSED STRING";
                return {false, static_cast<int>(i + 1), syntaxStatus_};
            }
            std::string lo = toLower(t);
            if (lo.rfind("tell ", 0) == 0) ++tellDepth;
            else if (lo == "end tell") {
                if (--tellDepth < 0) {
                    syntaxOk_ = false;
                    syntaxStatus_ = "LINE " + std::to_string(i + 1) + ": UNMATCHED END TELL";
                    return {false, static_cast<int>(i + 1), syntaxStatus_};
                }
            } else if (lo.rfind("repeat ", 0) == 0) ++repeatDepth;
            else if (lo == "end repeat") {
                if (--repeatDepth < 0) {
                    syntaxOk_ = false;
                    syntaxStatus_ = "LINE " + std::to_string(i + 1) + ": UNMATCHED END REPEAT";
                    return {false, static_cast<int>(i + 1), syntaxStatus_};
                }
            }
        }
        if (tellDepth != 0) {
            syntaxOk_ = false;
            syntaxStatus_ = "MISSING END TELL";
            return {false, static_cast<int>(lines.size()), syntaxStatus_};
        }
        if (repeatDepth != 0) {
            syntaxOk_ = false;
            syntaxStatus_ = "MISSING END REPEAT";
            return {false, static_cast<int>(lines.size()), syntaxStatus_};
        }
        syntaxOk_ = true;
        syntaxStatus_ = "SYNTAX OK";
        return {true, -1, "Syntax OK"};
    }

    RunResult runScript() {
        RunResult res;
        SyntaxResult syn = checkSyntax();
        if (!syn.ok) {
            res.ok = false;
            res.error = syn.message;
            lastLog_ = {"ERR: " + syn.message};
            lastResult_.clear();
            return res;
        }
        auto lines = splitLines(source_);
        std::unordered_map<std::string, std::string> vars;
        std::string activeApp = "Current App";
        size_t pc = 0;
        if (!execBlock(lines, pc, vars, activeApp, res, 0)) {
            res.ok = false;
        }
        if (res.resultValue.empty()) res.resultValue = "done";
        lastLog_ = res.eventLog;
        lastResult_ = res.resultValue;
        return res;
    }

    // Shared clean-room helper also reusable by OSA component
    static RunResult evalSource(const std::string& src) {
        ScriptEditorEngine eng;
        eng.setSource(src);
        return eng.runScript();
    }

    void populateDemoScript() {
        source_ =
            "-- ClassicMac AppleScript Demo\n"
            "tell application \"Finder\"\n"
            "  set appName to \"ClassicMac 7.5.5\"\n"
            "  set count to 0\n"
            "  repeat 3 times\n"
            "    set count to count + 1\n"
            "  end repeat\n"
            "  say \"Welcome to \" & appName\n"
            "  display dialog \"Runs: \" & count\n"
            "  return \"OK:\" & count & \" - \" & appName\n"
            "end tell\n";
        runScript();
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
        auto drawTxt = [&](int x, int y, const std::string& s, uint8_t r, uint8_t g, uint8_t b, bool bold = false) {
            int cx = x;
            for (char c : s) {
                const uint8_t* g5 = macpaint_app::detail::glyph5x7(c);
                for (int row = 0; row < 7; ++row) {
                    for (int col = 0; col < 5; ++col) {
                        if ((g5[row] >> (4 - col)) & 1u) {
                            put(cx + col, y + row, r, g, b);
                            if (bold) put(cx + col + 1, y + row, r, g, b);
                        }
                    }
                }
                cx += 6;
            }
        };
        auto drawBtn = [&](int x, int y, int w, int h, const char* lbl,
                           uint8_t br, uint8_t bg, uint8_t bb, uint8_t tr = 0, uint8_t tg = 0, uint8_t tb = 0) {
            fillR(x + 1, y + 1, w, h, 80, 82, 92);
            fillR(x, y, w, h, br, bg, bb);
            frameR(x, y, w, h, 0, 0, 0);
            int tw = static_cast<int>(std::strlen(lbl)) * 6;
            drawTxt(x + (w - tw) / 2, y + (h - 7) / 2, lbl, tr, tg, tb);
        };

        // Menu bar & Platinum title bar
        fillR(0, 0, outW, 20, 240, 240, 240);
        fillR(0, 19, outW, 1, 0, 0, 0);
        drawTxt(14, 6, "FILE  EDIT  SCRIPT  CONTROLS  HELP", 0, 0, 0);

        fillR(0, 20, outW, 20, 232, 232, 238);
        for (int s = 0; s < 6; ++s) fillR(6, 24 + s * 2, outW - 12, 1, 130, 130, 140);
        fillR(8, 24, 12, 12, 255, 255, 255);
        frameR(8, 24, 12, 12, 0, 0, 0);
        std::string title = "DEMO.SCPT - SCRIPT EDITOR";
        int tw = static_cast<int>(title.size()) * 6 + 16;
        fillR((outW - tw) / 2, 22, tw, 16, 232, 232, 238);
        drawTxt((outW - tw) / 2 + 8, 26, title, 0, 0, 0);
        fillR(0, 39, outW, 1, 0, 0, 0);

        // Toolbar: Record / Stop / Run / Check Syntax + status pill
        fillR(0, 40, outW, 38, 218, 220, 228);
        fillR(0, 77, outW, 1, 0, 0, 0);
        drawBtn(12, 47, 74, 24, "RECORD", recording_ ? 210 : 238, recording_ ? 64 : 238, recording_ ? 64 : 242,
                recording_ ? 255 : 0, recording_ ? 255 : 0, recording_ ? 255 : 0);
        drawBtn(94, 47, 64, 24, "STOP", 238, 238, 242);
        drawBtn(166, 47, 64, 24, "RUN", 46, 158, 82, 255, 255, 255);
        drawBtn(238, 47, 108, 24, "CHECK SYNTAX", 42, 82, 176, 255, 255, 255);
        fillR(452, 49, 134, 20, syntaxOk_ ? 222 : 254, syntaxOk_ ? 244 : 216, syntaxOk_ ? 224 : 216);
        frameR(452, 49, 134, 20, 60, 80, 60);
        drawTxt(462, 56, syntaxStatus_.substr(0, 20), syntaxOk_ ? 24 : 180, syntaxOk_ ? 110 : 24, syntaxOk_ ? 40 : 24);

        // Syntax-highlighted AppleScript editor pane
        int ex = 12, ey = 88, ew = outW - 24, eh = 188;
        fillR(ex, ey, ew, eh, 255, 255, 255);
        frameR(ex, ey, ew, eh, 0, 0, 0);
        auto lines = splitLines(source_);
        int ly = ey + 8;
        for (size_t i = 0; i < lines.size() && ly + 10 < ey + eh; ++i) {
            // Line number gutter
            fillR(ex + 1, ly - 2, 24, 14, 238, 240, 246);
            drawTxt(ex + 6, ly, std::to_string(i + 1), 110, 114, 126);
            // Tokenized syntax highlight
            renderHighlightedLine(lines[i], ex + 32, ly, drawTxt);
            ly += 15;
        }

        // Event Log & Result pane
        int lx = 12, ly0 = 286, lw = outW - 24, lh = outH - ly0 - 12;
        fillR(lx, ly0, lw, lh, 248, 249, 252);
        frameR(lx, ly0, lw, lh, 0, 0, 0);
        fillR(lx + 1, ly0 + 1, lw - 2, 18, 224, 226, 234);
        fillR(lx + 1, ly0 + 19, lw - 2, 1, 0, 0, 0);
        drawTxt(lx + 8, ly0 + 6, "EVENT LOG & RESULT", 0, 0, 0, true);
        int ry = ly0 + 26;
        for (size_t i = 0; i < lastLog_.size() && i < 4; ++i) {
            drawTxt(lx + 10, ry, lastLog_[i].substr(0, 88), 32, 40, 58);
            ry += 14;
        }
        fillR(lx + 1, ly0 + lh - 22, lw - 2, 21, 234, 242, 254);
        fillR(lx + 1, ly0 + lh - 22, lw - 2, 1, 140, 150, 170);
        drawTxt(lx + 10, ly0 + lh - 14, "RESULT: " + (lastResult_.empty() ? "(none)" : lastResult_), 28, 60, 144, true);
    }

    bool handleUIClick(int ux, int uy) {
        if (uy >= 47 && uy < 71) {
            if (ux >= 12 && ux < 86) { startRecording(); return true; }
            if (ux >= 94 && ux < 158) { stopRecording(); return true; }
            if (ux >= 166 && ux < 230) { runScript(); return true; }
            if (ux >= 238 && ux < 346) { checkSyntax(); return true; }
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
    static std::vector<std::string> splitLines(const std::string& s) {
        std::vector<std::string> out;
        std::istringstream iss(s);
        std::string line;
        while (std::getline(iss, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            out.push_back(line);
        }
        return out;
    }

    static std::string stripComment(const std::string& line) {
        bool inStr = false;
        for (size_t i = 0; i + 1 < line.size(); ++i) {
            if (line[i] == '"') inStr = !inStr;
            if (!inStr && line[i] == '-' && line[i + 1] == '-') return line.substr(0, i);
        }
        return line;
    }

    static bool isKeyword(const std::string& w) {
        std::string lo = toLower(w);
        return lo == "tell" || lo == "end" || lo == "application" || lo == "set" || lo == "to" ||
               lo == "repeat" || lo == "times" || lo == "display" || lo == "dialog" ||
               lo == "say" || lo == "return";
    }

    template <typename DrawFn>
    static void renderHighlightedLine(const std::string& line, int x, int y, DrawFn& drawTxt) {
        size_t i = 0;
        int cx = x;
        while (i < line.size()) {
            if (i + 1 < line.size() && line[i] == '-' && line[i + 1] == '-') {
                drawTxt(cx, y, line.substr(i), 92, 128, 92, false);
                return;
            }
            if (line[i] == '"') {
                size_t j = i + 1;
                while (j < line.size() && line[j] != '"') ++j;
                if (j < line.size()) ++j;
                std::string tok = line.substr(i, j - i);
                drawTxt(cx, y, tok, 186, 36, 56, false);
                cx += static_cast<int>(tok.size()) * 6;
                i = j;
                continue;
            }
            if (std::isalpha(static_cast<unsigned char>(line[i]))) {
                size_t j = i;
                while (j < line.size() && (std::isalnum(static_cast<unsigned char>(line[j])) || line[j] == '_')) ++j;
                std::string tok = line.substr(i, j - i);
                bool kw = isKeyword(tok);
                drawTxt(cx, y, tok, kw ? 36 : 20, kw ? 72 : 20, kw ? 168 : 24, kw);
                cx += static_cast<int>(tok.size()) * 6;
                i = j;
                continue;
            }
            if (std::isdigit(static_cast<unsigned char>(line[i]))) {
                size_t j = i;
                while (j < line.size() && (std::isdigit(static_cast<unsigned char>(line[j])) || line[j] == '.')) ++j;
                std::string tok = line.substr(i, j - i);
                drawTxt(cx, y, tok, 128, 60, 176, false);
                cx += static_cast<int>(tok.size()) * 6;
                i = j;
                continue;
            }
            std::string one(1, line[i]);
            drawTxt(cx, y, one, 20, 20, 24, false);
            cx += 6;
            ++i;
        }
    }

    static bool tryParseNumber(const std::string& s, double& out) {
        std::string t = trim(s);
        if (t.empty()) return false;
        char* end = nullptr;
        out = std::strtod(t.c_str(), &end);
        return end == t.c_str() + t.size();
    }

    static std::string formatVal(double v) {
        if (std::fabs(v - std::round(v)) < 1e-9) {
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%.0f", std::round(v));
            return std::string(buf);
        }
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%.6g", v);
        return std::string(buf);
    }

    static std::string evalExpr(const std::string& expr,
                                const std::unordered_map<std::string, std::string>& vars) {
        // Split top-level '&' concatenation first
        std::vector<std::string> parts;
        bool inStr = false;
        size_t start = 0;
        for (size_t i = 0; i < expr.size(); ++i) {
            if (expr[i] == '"') inStr = !inStr;
            else if (!inStr && expr[i] == '&') {
                parts.push_back(expr.substr(start, i - start));
                start = i + 1;
            }
        }
        parts.push_back(expr.substr(start));
        std::string out;
        for (const auto& p : parts) out += evalAtomOrArith(trim(p), vars);
        return out;
    }

    static std::string evalAtomOrArith(const std::string& s,
                                       const std::unordered_map<std::string, std::string>& vars) {
        if (s.empty()) return "";
        if (s.size() >= 2 && s.front() == '"' && s.back() == '"') return s.substr(1, s.size() - 2);
        // Simple binary +, -, *, /
        for (char op : {'+', '-', '*', '/'}) {
            bool inStr = false;
            for (size_t i = s.size(); i-- > 1;) {
                if (s[i] == '"') inStr = !inStr;
                if (!inStr && s[i] == op) {
                    std::string ls = evalAtomOrArith(trim(s.substr(0, i)), vars);
                    std::string rs = evalAtomOrArith(trim(s.substr(i + 1)), vars);
                    double a = 0, b = 0;
                    if (tryParseNumber(ls, a) && tryParseNumber(rs, b)) {
                        if (op == '+') return formatVal(a + b);
                        if (op == '-') return formatVal(a - b);
                        if (op == '*') return formatVal(a * b);
                        if (op == '/') return (std::fabs(b) < 1e-12) ? "0" : formatVal(a / b);
                    }
                }
            }
        }
        auto it = vars.find(toLower(s));
        if (it != vars.end()) return it->second;
        return s;
    }

    static bool execBlock(const std::vector<std::string>& lines, size_t& pc,
                          std::unordered_map<std::string, std::string>& vars,
                          std::string& activeApp, RunResult& res, int depth) {
        if (depth > 16) return false;
        while (pc < lines.size()) {
            std::string t = trim(stripComment(lines[pc]));
            if (t.empty()) { ++pc; continue; }
            std::string lo = toLower(t);
            if (lo == "end tell" || lo == "end repeat") { ++pc; return true; }
            if (lo.rfind("tell application ", 0) == 0) {
                activeApp = evalExpr(t.substr(17), vars);
                res.eventLog.push_back("tell \"" + activeApp + "\"");
                ++pc;
                execBlock(lines, pc, vars, activeApp, res, depth + 1);
                continue;
            }
            if (lo.rfind("repeat ", 0) == 0) {
                size_t timesPos = lo.find(" times");
                int n = 1;
                if (timesPos != std::string::npos) {
                    double dv = 1.0;
                    if (tryParseNumber(evalExpr(t.substr(7, timesPos - 7), vars), dv)) {
                        n = std::clamp(static_cast<int>(dv), 0, 100);
                    }
                }
                size_t bodyStart = pc + 1;
                // Find matching end repeat
                int d = 1;
                size_t scan = bodyStart;
                while (scan < lines.size() && d > 0) {
                    std::string sl = toLower(trim(stripComment(lines[scan])));
                    if (sl.rfind("repeat ", 0) == 0) ++d;
                    else if (sl == "end repeat") --d;
                    ++scan;
                }
                for (int r = 0; r < n; ++r) {
                    size_t inner = bodyStart;
                    execBlock(lines, inner, vars, activeApp, res, depth + 1);
                }
                pc = scan;
                continue;
            }
            if (lo.rfind("set ", 0) == 0) {
                size_t toPos = lo.find(" to ");
                if (toPos != std::string::npos) {
                    std::string name = toLower(trim(t.substr(4, toPos - 4)));
                    std::string val = evalExpr(t.substr(toPos + 4), vars);
                    vars[name] = val;
                    res.resultValue = val;
                }
                ++pc;
                continue;
            }
            if (lo.rfind("display dialog ", 0) == 0) {
                std::string msg = evalExpr(t.substr(15), vars);
                res.eventLog.push_back("display dialog \"" + msg + "\"");
                res.resultValue = msg;
                ++pc;
                continue;
            }
            if (lo.rfind("say ", 0) == 0) {
                std::string msg = evalExpr(t.substr(4), vars);
                res.eventLog.push_back("say \"" + msg + "\"");
                res.resultValue = msg;
                ++pc;
                continue;
            }
            if (lo.rfind("return ", 0) == 0) {
                std::string val = evalExpr(t.substr(7), vars);
                res.resultValue = val;
                res.eventLog.push_back("return -> \"" + val + "\"");
                ++pc;
                return true;
            }
            ++pc;
        }
        return true;
    }

    std::string source_;
    bool recording_ = false;
    bool syntaxOk_ = true;
    std::string syntaxStatus_ = "READY";
    std::string lastResult_;
    std::vector<std::string> lastLog_;
};

} // namespace script_editor_app
