// Pure-C++ CSS Preprocessor & Color Level 4 (split from web_engine.cpp)
#include "web_internal.h"
#include "macweb_sync.h"
#include <litehtml.h>

namespace mac {

static std::string stripCssContentAltText(const std::string& css) {
    if (css.find("content:") == std::string::npos && css.find("content :") == std::string::npos) {
        return css;
    }
    std::string out;
    out.reserve(css.size());
    size_t pos = 0;
    while (pos < css.size()) {
        size_t cp = css.find("content", pos);
        if (cp == std::string::npos) {
            out.append(css, pos, css.size() - pos);
            break;
        }
        // Require CSS property boundary before "content" (exclude justify-content, align-content, etc.)
        bool boundaryBefore = (cp == 0);
        if (!boundaryBefore) {
            char prev = css[cp - 1];
            boundaryBefore = (prev == '{' || prev == ';' || prev == ' ' || prev == '\t' || prev == '\n' || prev == '\r');
        }
        size_t after = cp + 7;
        while (after < css.size() && (css[after] == ' ' || css[after] == '\t')) ++after;
        if (!boundaryBefore || after >= css.size() || css[after] != ':') {
            out.append(css, pos, cp + 7 - pos);
            pos = cp + 7;
            continue;
        }
        // Scan declaration value up to ';' or '}' respecting quoted strings
        size_t valStart = after + 1;
        size_t i = valStart;
        size_t slashPos = std::string::npos;
        size_t altEnd = std::string::npos;
        while (i < css.size() && css[i] != ';' && css[i] != '}') {
            if (css[i] == '"' || css[i] == '\'') {
                char q = css[i++];
                while (i < css.size() && css[i] != q) {
                    if (css[i] == '\\' && i + 1 < css.size()) ++i;
                    ++i;
                }
                if (i < css.size()) ++i;
                continue;
            }
            if (css[i] == '/' && slashPos == std::string::npos) {
                size_t k = i + 1;
                while (k < css.size() && (css[k] == ' ' || css[k] == '\t')) ++k;
                if (k < css.size() && (css[k] == '"' || css[k] == '\'')) {
                    slashPos = i;
                    // Consume one or more space-separated alt-text strings
                    while (k < css.size() && (css[k] == '"' || css[k] == '\'')) {
                        char q = css[k++];
                        while (k < css.size() && css[k] != q) {
                            if (css[k] == '\\' && k + 1 < css.size()) ++k;
                            ++k;
                        }
                        if (k < css.size()) ++k;
                        altEnd = k;
                        while (k < css.size() && (css[k] == ' ' || css[k] == '\t')) ++k;
                    }
                    i = altEnd;
                    continue;
                }
            }
            ++i;
        }
        if (slashPos != std::string::npos && altEnd != std::string::npos && altEnd > slashPos) {
            out.append(css, pos, slashPos - pos);
            out.append(css, altEnd, i - altEnd);
        } else {
            out.append(css, pos, i - pos);
        }
        pos = i;
    }
    return out;
}

// Recursive CSS math expression evaluator for min(...), max(...), clamp(min, val, max), and calc(...)
// Resolving px, vw, vh, vmin, vmax, em, rem, pt, and % cleanly for litehtml.
struct CssMathVal {
    double num = 0.0;
    bool isPercent = false;
    bool valid = false;
};

static bool evalCssMathExpression(const std::string& expr, double vw, double vh, bool keepPercent, CssMathVal& out);

static std::vector<std::string> splitCssTopLevelCommas(const std::string& s) {
    std::vector<std::string> parts;
    int depth = 0;
    size_t start = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '(') ++depth;
        else if (s[i] == ')' && depth > 0) --depth;
        else if (s[i] == ',' && depth == 0) {
            parts.push_back(trimASCII(s.substr(start, i - start)));
            start = i + 1;
        }
    }
    parts.push_back(trimASCII(s.substr(start)));
    return parts;
}

static bool parseCssMathNumber(const std::string& s, size_t& pos, double vw, double vh, bool keepPercent, CssMathVal& out) {
    while (pos < s.size() && std::isspace(static_cast<unsigned char>(s[pos]))) ++pos;
    if (pos >= s.size()) return false;

    // Handle nested min/max/clamp/calc, CSS trig/exponential/stepped math functions, and pi/e constants
    if (std::isalpha(static_cast<unsigned char>(s[pos]))) {
        size_t fStart = pos;
        while (pos < s.size() && (std::isalnum(static_cast<unsigned char>(s[pos])) || s[pos] == '-')) ++pos;
        std::string fname = toLowerASCII(s.substr(fStart, pos - fStart));
        if (pos >= s.size() || s[pos] != '(') {
            if (fname == "pi") { out.num = 3.14159265358979323846; out.isPercent = false; out.valid = true; return true; }
            if (fname == "e")  { out.num = 2.71828182845904523536; out.isPercent = false; out.valid = true; return true; }
            return false;
        }
        int depth = 1;
        size_t argStart = pos + 1;
        ++pos;
        while (pos < s.size() && depth > 0) {
            if (s[pos] == '(') ++depth;
            else if (s[pos] == ')') --depth;
            ++pos;
        }
        if (depth != 0) return false;
        std::string inner = s.substr(argStart, (pos - 1) - argStart);
        if (fname == "calc") {
            return evalCssMathExpression(inner, vw, vh, keepPercent, out);
        }
        auto args = splitCssTopLevelCommas(inner);
        if (args.empty()) return false;
        std::string roundMode = "nearest";
        if (fname == "round" && args.size() >= 2) {
            std::string m0 = toLowerASCII(trimASCII(args[0]));
            if (m0 == "nearest" || m0 == "up" || m0 == "down" || m0 == "to-zero") {
                roundMode = m0;
                args.erase(args.begin());
            }
        }
        // Check if every argument evaluates as pure percentage
        bool allPct = true;
        std::vector<CssMathVal> vals;
        vals.reserve(args.size());
        for (const auto& a : args) {
            CssMathVal v;
            if (!evalCssMathExpression(a, vw, vh, true, v)) return false;
            if (!v.isPercent) allPct = false;
            vals.push_back(v);
        }
        if (!allPct) {
            vals.clear();
            for (const auto& a : args) {
                CssMathVal v;
                if (!evalCssMathExpression(a, vw, vh, false, v)) return false;
                vals.push_back(v);
            }
        }
        out.isPercent = allPct && keepPercent;
        out.valid = true;
        if (fname == "min") {
            double best = vals[0].num;
            for (size_t i = 1; i < vals.size(); ++i) best = std::min(best, vals[i].num);
            out.num = best;
            return true;
        }
        if (fname == "max") {
            double best = vals[0].num;
            for (size_t i = 1; i < vals.size(); ++i) best = std::max(best, vals[i].num);
            out.num = best;
            return true;
        }
        if (fname == "clamp" && vals.size() == 3) {
            out.num = std::max(vals[0].num, std::min(vals[1].num, vals[2].num));
            return true;
        }
        if (fname == "sin" && vals.size() == 1) { out.num = std::sin(vals[0].num); out.isPercent = false; return true; }
        if (fname == "cos" && vals.size() == 1) { out.num = std::cos(vals[0].num); out.isPercent = false; return true; }
        if (fname == "tan" && vals.size() == 1) { out.num = std::tan(vals[0].num); out.isPercent = false; return true; }
        if (fname == "asin" && vals.size() == 1) {
            if (vals[0].num < -1.0 || vals[0].num > 1.0) return false;
            out.num = std::asin(vals[0].num); out.isPercent = false; return true;
        }
        if (fname == "acos" && vals.size() == 1) {
            if (vals[0].num < -1.0 || vals[0].num > 1.0) return false;
            out.num = std::acos(vals[0].num); out.isPercent = false; return true;
        }
        if (fname == "atan" && vals.size() == 1) { out.num = std::atan(vals[0].num); out.isPercent = false; return true; }
        if (fname == "atan2" && vals.size() == 2) { out.num = std::atan2(vals[0].num, vals[1].num); out.isPercent = false; return true; }
        if (fname == "sqrt" && vals.size() == 1) {
            if (vals[0].num < 0.0) return false;
            out.num = std::sqrt(vals[0].num); out.isPercent = false; return true;
        }
        if (fname == "pow" && vals.size() == 2) { out.num = std::pow(vals[0].num, vals[1].num); out.isPercent = false; return true; }
        if (fname == "hypot" && !vals.empty()) {
            double sumSq = 0.0;
            for (const auto& v : vals) sumSq += v.num * v.num;
            out.num = std::sqrt(sumSq);
            return true;
        }
        if (fname == "log" && (vals.size() == 1 || vals.size() == 2)) {
            if (vals[0].num <= 0.0) return false;
            if (vals.size() == 2) {
                if (vals[1].num <= 0.0 || std::fabs(vals[1].num - 1.0) < 1e-12) return false;
                out.num = std::log(vals[0].num) / std::log(vals[1].num);
            } else {
                out.num = std::log(vals[0].num);
            }
            out.isPercent = false;
            return true;
        }
        if (fname == "exp" && vals.size() == 1) { out.num = std::exp(vals[0].num); out.isPercent = false; return true; }
        if (fname == "abs" && vals.size() == 1) { out.num = std::fabs(vals[0].num); return true; }
        if (fname == "sign" && vals.size() == 1) {
            out.num = (vals[0].num > 0.0) ? 1.0 : ((vals[0].num < 0.0) ? -1.0 : 0.0);
            out.isPercent = false;
            return true;
        }
        if (fname == "mod" && vals.size() == 2) {
            if (std::fabs(vals[1].num) < 1e-12) return false;
            double r = std::fmod(vals[0].num, vals[1].num);
            if ((r < 0.0 && vals[1].num > 0.0) || (r > 0.0 && vals[1].num < 0.0)) r += vals[1].num;
            out.num = r;
            return true;
        }
        if (fname == "rem" && vals.size() == 2) {
            if (std::fabs(vals[1].num) < 1e-12) return false;
            out.num = std::fmod(vals[0].num, vals[1].num);
            return true;
        }
        if (fname == "round" && vals.size() >= 1) {
            double step = (vals.size() >= 2) ? vals[1].num : 1.0;
            if (std::fabs(step) < 1e-12) return false;
            double q = vals[0].num / step;
            double rq = (roundMode == "up") ? std::ceil(q)
                      : (roundMode == "down") ? std::floor(q)
                      : (roundMode == "to-zero") ? std::trunc(q)
                      : std::floor(q + 0.5);
            out.num = rq * step;
            return true;
        }
        return false;
    }

    if (s[pos] == '(') {
        int depth = 1;
        size_t innerStart = pos + 1;
        ++pos;
        while (pos < s.size() && depth > 0) {
            if (s[pos] == '(') ++depth;
            else if (s[pos] == ')') --depth;
            ++pos;
        }
        if (depth != 0) return false;
        return evalCssMathExpression(s.substr(innerStart, (pos - 1) - innerStart), vw, vh, keepPercent, out);
    }

    const char* startPtr = s.c_str() + pos;
    char* endPtr = nullptr;
    double val = std::strtod(startPtr, &endPtr);
    if (endPtr == startPtr) return false;
    pos = static_cast<size_t>(endPtr - s.c_str());

    size_t uStart = pos;
    if (pos < s.size() && s[pos] == '%') {
        ++pos;
    } else {
        while (pos < s.size() && std::isalpha(static_cast<unsigned char>(s[pos]))) ++pos;
    }
    std::string unit = toLowerASCII(s.substr(uStart, pos - uStart));
    out.valid = true;
    out.isPercent = false;
    if (unit.empty() || unit == "px") {
        out.num = val;
    } else if (unit == "%") {
        if (keepPercent) { out.num = val; out.isPercent = true; }
        else { out.num = val * (vw / 100.0); }
    } else if (unit == "vw") {
        out.num = val * (vw / 100.0);
    } else if (unit == "vh") {
        out.num = val * (vh / 100.0);
    } else if (unit == "vmin") {
        out.num = val * (std::min(vw, vh) / 100.0);
    } else if (unit == "vmax") {
        out.num = val * (std::max(vw, vh) / 100.0);
    } else if (unit == "rem" || unit == "em") {
        out.num = val * 16.0;
    } else if (unit == "pt") {
        out.num = val * (96.0 / 72.0);
    } else if (unit == "ch") {
        out.num = val * 8.0;
    } else if (unit == "ex") {
        out.num = val * 8.0;
    } else if (unit == "lh" || unit == "rlh") {
        out.num = val * 19.2;
    } else if (unit == "dvh" || unit == "svh" || unit == "lvh") {
        out.num = val * (vh / 100.0);
    } else if (unit == "dvw" || unit == "svw" || unit == "lvw") {
        out.num = val * (vw / 100.0);
    } else if (unit == "deg") {
        out.num = val * (3.14159265358979323846 / 180.0);
    } else if (unit == "rad") {
        out.num = val;
    } else if (unit == "grad") {
        out.num = val * (3.14159265358979323846 / 200.0);
    } else if (unit == "turn") {
        out.num = val * (2.0 * 3.14159265358979323846);
    } else {
        return false;
    }
    return true;
}

static bool evalCssMathExpression(const std::string& expr, double vw, double vh, bool keepPercent, CssMathVal& out) {
    size_t pos = 0;
    auto parseTerm = [&](CssMathVal& termOut) -> bool {
        if (!parseCssMathNumber(expr, pos, vw, vh, keepPercent, termOut)) return false;
        while (true) {
            while (pos < expr.size() && std::isspace(static_cast<unsigned char>(expr[pos]))) ++pos;
            if (pos >= expr.size() || (expr[pos] != '*' && expr[pos] != '/')) break;
            char op = expr[pos++];
            CssMathVal rhs;
            if (!parseCssMathNumber(expr, pos, vw, vh, keepPercent, rhs)) return false;
            if (op == '*') termOut.num *= rhs.num;
            else {
                if (std::fabs(rhs.num) < 1e-9) return false;
                termOut.num /= rhs.num;
            }
            termOut.isPercent = termOut.isPercent || rhs.isPercent;
        }
        return true;
    };
    if (!parseTerm(out)) return false;
    while (true) {
        while (pos < expr.size() && std::isspace(static_cast<unsigned char>(expr[pos]))) ++pos;
        if (pos >= expr.size() || (expr[pos] != '+' && expr[pos] != '-')) break;
        char op = expr[pos++];
        CssMathVal rhs;
        if (!parseTerm(rhs)) return false;
        if (out.isPercent != rhs.isPercent) {
            if (keepPercent) return false;
        }
        out.num = (op == '+') ? (out.num + rhs.num) : (out.num - rhs.num);
    }
    while (pos < expr.size() && std::isspace(static_cast<unsigned char>(expr[pos]))) ++pos;
    return pos == expr.size();
}

static std::string resolveCssMathFunctions(const std::string& css, double vw, double vh) {
    static const char* kMathKws[] = {
        "min(", "max(", "clamp(",
        "sin(", "cos(", "tan(", "asin(", "acos(", "atan(", "atan2(",
        "sqrt(", "pow(", "hypot(", "log(", "exp(", "abs(", "sign(",
        "mod(", "rem(", "round("
    };
    std::string lcss = toLowerASCII(css);
    bool any = false;
    for (const char* kw : kMathKws) {
        if (lcss.find(kw) != std::string::npos) { any = true; break; }
    }
    if (!any) return css;
    std::string out;
    out.reserve(css.size());
    size_t pos = 0;
    while (pos < css.size()) {
        size_t best = std::string::npos;
        size_t nameLen = 0;
        for (const char* kw : kMathKws) {
            size_t kwLen = std::strlen(kw);
            size_t f = lcss.find(kw, pos);
            while (f != std::string::npos) {
                bool okBefore = (f == 0);
                if (!okBefore) {
                    char prev = css[f - 1];
                    okBefore = !(std::isalnum(static_cast<unsigned char>(prev)) || prev == '-' || prev == '_');
                }
                if (okBefore) {
                    if (best == std::string::npos || f < best) { best = f; nameLen = kwLen; }
                    break;
                }
                f = lcss.find(kw, f + 1);
            }
        }
        // Also evaluate calc(...) enclosing any trig/math function or pi/e constant
        size_t cf = lcss.find("calc(", pos);
        while (cf != std::string::npos) {
            bool okBefore = (cf == 0) || !(std::isalnum(static_cast<unsigned char>(css[cf - 1])) || css[cf - 1] == '-' || css[cf - 1] == '_');
            if (okBefore) {
                int d = 1;
                size_t k = cf + 5;
                while (k < css.size() && d > 0) {
                    if (css[k] == '(') ++d;
                    else if (css[k] == ')') --d;
                    ++k;
                }
                std::string lin = (d == 0) ? lcss.substr(cf + 5, k - cf - 6) : "";
                bool hasTrig = false;
                for (const char* kw : kMathKws) if (lin.find(kw) != std::string::npos) { hasTrig = true; break; }
                if (!hasTrig && (lin.find("pi") != std::string::npos || lin.find("deg") != std::string::npos)) hasTrig = true;
                if (hasTrig && (best == std::string::npos || cf < best)) {
                    best = cf;
                    nameLen = 5;
                    break;
                }
            }
            cf = lcss.find("calc(", cf + 5);
        }
        if (best == std::string::npos) {
            out.append(css, pos, css.size() - pos);
            break;
        }
        out.append(css, pos, best - pos);
        int depth = 1;
        size_t j = best + nameLen;
        while (j < css.size() && depth > 0) {
            if (css[j] == '(') ++depth;
            else if (css[j] == ')') --depth;
            ++j;
        }
        if (depth != 0) {
            out.append(css, best, css.size() - best);
            break;
        }
        std::string fullCall = css.substr(best, j - best);
        // Check if this is a bare unitless trig/math call (e.g. sin(90deg), pow(2, 3)) vs length-bearing expression
        std::string lCall = toLowerASCII(fullCall);
        bool isCalc = (lCall.rfind("calc(", 0) == 0);
        bool isBareUnitless = (lCall.rfind("sin(", 0) == 0 || lCall.rfind("cos(", 0) == 0 || lCall.rfind("tan(", 0) == 0 ||
                               lCall.rfind("sqrt(", 0) == 0 || lCall.rfind("pow(", 0) == 0 || lCall.rfind("log(", 0) == 0 ||
                               lCall.rfind("exp(", 0) == 0 || lCall.rfind("sign(", 0) == 0) &&
                              (lCall.find("px") == std::string::npos && lCall.find('%') == std::string::npos);
        bool isAngleOut = (lCall.rfind("asin(", 0) == 0 || lCall.rfind("acos(", 0) == 0 ||
                           lCall.rfind("atan(", 0) == 0 || lCall.rfind("atan2(", 0) == 0);
        bool isCalcUnitless = isCalc &&
                              lCall.find("px") == std::string::npos && lCall.find("em") == std::string::npos &&
                              lCall.find("vw") == std::string::npos && lCall.find("vh") == std::string::npos &&
                              lCall.find("pt") == std::string::npos && lCall.find('%') == std::string::npos;
        CssMathVal res;
        size_t p0 = 0;
        if (parseCssMathNumber(fullCall, p0, vw, vh, true, res) && p0 == fullCall.size() && res.valid) {
            char buf[48];
            if (isAngleOut) {
                double deg = res.num * (180.0 / 3.14159265358979323846);
                std::snprintf(buf, sizeof(buf), "%.2fdeg", deg);
            } else if (isBareUnitless || isCalcUnitless) {
                if (std::fabs(res.num - std::round(res.num)) < 0.001) {
                    std::snprintf(buf, sizeof(buf), "%d", static_cast<int>(std::lround(res.num)));
                } else {
                    std::snprintf(buf, sizeof(buf), "%.4f", res.num);
                }
            } else {
                const char* unit = res.isPercent ? "%" : "px";
                if (std::fabs(res.num - std::round(res.num)) < 0.01) {
                    std::snprintf(buf, sizeof(buf), "%d%s", static_cast<int>(std::lround(res.num)), unit);
                } else {
                    std::snprintf(buf, sizeof(buf), "%.2f%s", res.num, unit);
                }
            }
            out += buf;
        } else {
            out += fullCall;
        }
        pos = j;
    }
    return out;
}

// Forward CSS `letter-spacing: <val>` via litehtml's inherited `text-emphasis-style` property
// (`text-emphasis-style: "__mwls:<val>"`) so both text_width() and draw_text() honor exact letter spacing!
static std::string rewriteCssLetterSpacing(const std::string& css) {
    std::string lcss = toLowerASCII(css);
    if (lcss.find("letter-spacing") == std::string::npos) return css;
    std::string out;
    out.reserve(css.size() + 64);
    size_t pos = 0;
    while (pos < css.size()) {
        size_t lp = lcss.find("letter-spacing", pos);
        if (lp == std::string::npos) {
            out.append(css, pos, css.size() - pos);
            break;
        }
        bool okBefore = (lp == 0);
        if (!okBefore) {
            char prev = css[lp - 1];
            okBefore = (prev == '{' || prev == ';' || std::isspace(static_cast<unsigned char>(prev)));
        }
        size_t after = lp + 14;
        while (after < css.size() && std::isspace(static_cast<unsigned char>(css[after]))) ++after;
        if (!okBefore || after >= css.size() || css[after] != ':') {
            out.append(css, pos, lp + 14 - pos);
            pos = lp + 14;
            continue;
        }
        size_t valStart = after + 1;
        size_t valEnd = valStart;
        while (valEnd < css.size() && css[valEnd] != ';' && css[valEnd] != '}') ++valEnd;
        std::string rawVal = trimASCII(css.substr(valStart, valEnd - valStart));
        std::string lowVal = toLowerASCII(rawVal);
        bool imp = false;
        size_t impPos = lowVal.find("!important");
        if (impPos != std::string::npos) {
            imp = true;
            rawVal = trimASCII(rawVal.substr(0, impPos));
        }
        // Sanitize token to safe identifier characters
        std::string token;
        for (char ch : rawVal) {
            if (std::isalnum(static_cast<unsigned char>(ch)) || ch == '.' || ch == '-' || ch == '+') {
                token.push_back(ch);
            }
        }
        out.append(css, pos, lp - pos);
        if (!token.empty()) {
            out += "text-emphasis-style:__mwls_" + token + (imp ? " !important" : "");
        } else {
            out.append(css, lp, valEnd - lp);
        }
        pos = valEnd;
    }
    return out;
}

// Forward CSS `word-spacing: <val>` via litehtml's inherited `text-emphasis-color` property
// (`rgb(R, G, 91)` where G=77 px, G=78 em/10, G=79 rem/10, G=80 pt, G=81 px/2), keeping
// `text-emphasis-style` free for `letter-spacing` and `font-variant: small-caps`.
static std::string rewriteCssWordSpacing(const std::string& css) {
    std::string lcss = toLowerASCII(css);
    if (lcss.find("word-spacing") == std::string::npos) return css;
    std::string out;
    out.reserve(css.size() + 64);
    size_t pos = 0;
    while (pos < css.size()) {
        size_t lp = lcss.find("word-spacing", pos);
        if (lp == std::string::npos) {
            out.append(css, pos, css.size() - pos);
            break;
        }
        bool okBefore = (lp == 0);
        if (!okBefore) {
            char prev = css[lp - 1];
            okBefore = (prev == '{' || prev == ';' || std::isspace(static_cast<unsigned char>(prev)));
        }
        size_t after = lp + 12;
        while (after < css.size() && std::isspace(static_cast<unsigned char>(css[after]))) ++after;
        if (!okBefore || after >= css.size() || css[after] != ':') {
            out.append(css, pos, lp + 12 - pos);
            pos = lp + 12;
            continue;
        }
        size_t valStart = after + 1;
        size_t valEnd = valStart;
        while (valEnd < css.size() && css[valEnd] != ';' && css[valEnd] != '}') ++valEnd;
        std::string rawVal = trimASCII(css.substr(valStart, valEnd - valStart));
        std::string lowVal = toLowerASCII(rawVal);
        bool imp = false;
        size_t impPos = lowVal.find("!important");
        if (impPos != std::string::npos) {
            imp = true;
            lowVal = trimASCII(lowVal.substr(0, impPos));
        }
        out.append(css, pos, lp - pos);
        if (lowVal == "normal") {
            out += std::string("text-emphasis-color:rgb(64,77,91)") + (imp ? " !important" : "");
        } else {
            char* ep = nullptr;
            double v = std::strtod(lowVal.c_str(), &ep);
            if (ep && ep != lowVal.c_str()) {
                std::string unit = trimASCII(std::string(ep));
                int g = 77;
                int r = 64;
                if (unit == "em") {
                    g = 78;
                    r = static_cast<int>(std::lround(v * 10.0)) + 64;
                } else if (unit == "rem") {
                    g = 79;
                    r = static_cast<int>(std::lround(v * 10.0)) + 64;
                } else if (unit == "pt") {
                    g = 80;
                    r = static_cast<int>(std::lround(v)) + 64;
                } else if ((unit.empty() || unit == "px") && std::fabs(v - std::round(v)) > 0.05 && v >= -64.0 && v <= 63.5) {
                    g = 81;
                    r = static_cast<int>(std::lround(v * 2.0)) + 128;
                } else {
                    g = 77;
                    r = static_cast<int>(std::lround(v)) + 64;
                }
                char buf[80];
                std::snprintf(buf, sizeof(buf), "text-emphasis-color:rgb(%d,%d,91)%s",
                              std::clamp(r, 0, 255), g, imp ? " !important" : "");
                out += buf;
            } else {
                out.append(css, lp, valEnd - lp);
            }
        }
        pos = valEnd;
    }
    return out;
}


// Expand CSS Grid/Flexbox place-items / place-content / place-self shorthands into align-* + justify-*
static std::string expandCssPlaceShorthands(const std::string& css) {
    std::string lcss = toLowerASCII(css);
    if (lcss.find("place-items") == std::string::npos &&
        lcss.find("place-content") == std::string::npos &&
        lcss.find("place-self") == std::string::npos) {
        return css;
    }
    struct Spec { const char* name; size_t len; const char* alignP; const char* justifyP; };
    static constexpr Spec kSpecs[3] = {
        {"place-items",   11, "align-items",   "justify-items"},
        {"place-content", 13, "align-content", "justify-content"},
        {"place-self",    10, "align-self",    "justify-self"}
    };
    std::string out;
    out.reserve(css.size() + 64);
    size_t pos = 0;
    while (pos < css.size()) {
        size_t best = std::string::npos;
        int bestIdx = -1;
        for (int s = 0; s < 3; ++s) {
            size_t f = lcss.find(kSpecs[s].name, pos);
            while (f != std::string::npos) {
                bool okBefore = (f == 0 || css[f - 1] == '{' || css[f - 1] == ';' || std::isspace(static_cast<unsigned char>(css[f - 1])));
                size_t after = f + kSpecs[s].len;
                while (after < css.size() && std::isspace(static_cast<unsigned char>(css[after]))) ++after;
                if (okBefore && after < css.size() && css[after] == ':') {
                    if (best == std::string::npos || f < best) { best = f; bestIdx = s; }
                    break;
                }
                f = lcss.find(kSpecs[s].name, f + 1);
            }
        }
        if (best == std::string::npos || bestIdx < 0) {
            out.append(css, pos, css.size() - pos);
            break;
        }
        const auto& sp = kSpecs[bestIdx];
        size_t colon = css.find(':', best + sp.len);
        size_t valEnd = colon + 1;
        while (valEnd < css.size() && css[valEnd] != ';' && css[valEnd] != '}') ++valEnd;
        std::string rawVal = trimASCII(css.substr(colon + 1, valEnd - (colon + 1)));
        std::string lowVal = toLowerASCII(rawVal);
        bool imp = false;
        size_t impPos = lowVal.find("!important");
        if (impPos != std::string::npos) {
            imp = true;
            rawVal = trimASCII(rawVal.substr(0, impPos));
        }
        // Split 1 or 2 tokens (e.g. "center" -> align=center, justify=center; "start end" -> align=start, justify=end)
        std::vector<std::string> toks;
        size_t ti = 0;
        while (ti < rawVal.size()) {
            while (ti < rawVal.size() && std::isspace(static_cast<unsigned char>(rawVal[ti]))) ++ti;
            size_t tj = ti;
            while (tj < rawVal.size() && !std::isspace(static_cast<unsigned char>(rawVal[tj]))) ++tj;
            if (tj > ti) toks.push_back(rawVal.substr(ti, tj - ti));
            ti = tj;
        }
        out.append(css, pos, best - pos);
        if (!toks.empty()) {
            std::string aVal = toks[0];
            std::string jVal = (toks.size() >= 2) ? toks[1] : toks[0];
            std::string impS = imp ? " !important" : "";
            out += std::string(sp.alignP) + ":" + aVal + impS + ";" + std::string(sp.justifyP) + ":" + jVal + impS;
        } else {
            out.append(css, best, valEnd - best);
        }
        pos = valEnd;
    }
    return out;
}

// Forward CSS `accent-color: <color>` via an inherited CSS custom property (`--mw-accent-color`)
// so checkboxes, radios, range sliders, and <progress> pick up author tint through litehtml inheritance!
static std::string rewriteCssAccentColor(const std::string& css) {
    std::string lcss = toLowerASCII(css);
    if (lcss.find("accent-color") == std::string::npos) return css;
    std::string out;
    out.reserve(css.size() + 64);
    size_t pos = 0;
    while (pos < css.size()) {
        size_t fp = lcss.find("accent-color", pos);
        if (fp == std::string::npos) {
            out.append(css, pos, css.size() - pos);
            break;
        }
        bool okBefore = (fp == 0 || css[fp - 1] == '{' || css[fp - 1] == ';' ||
                         std::isspace(static_cast<unsigned char>(css[fp - 1])));
        size_t after = fp + 12;
        while (after < css.size() && std::isspace(static_cast<unsigned char>(css[after]))) ++after;
        if (!okBefore || after >= css.size() || css[after] != ':') {
            out.append(css, pos, fp + 12 - pos);
            pos = fp + 12;
            continue;
        }
        size_t valStart = after + 1;
        size_t valEnd = valStart;
        int paren = 0;
        while (valEnd < css.size()) {
            char ch = css[valEnd];
            if (ch == '(') ++paren;
            else if (ch == ')' && paren > 0) --paren;
            else if (paren == 0 && (ch == ';' || ch == '}')) break;
            ++valEnd;
        }
        std::string val = trimASCII(css.substr(valStart, valEnd - valStart));
        out.append(css, pos, valEnd - pos);
        if (!val.empty()) {
            out += ";--mw-accent-color:" + val;
        }
        pos = valEnd;
    }
    return out;
}

// Forward CSS `font-variant: small-caps` via litehtml's inherited `text-emphasis-style`
static std::string rewriteCssFontVariantSmallCaps(const std::string& css) {
    std::string lcss = toLowerASCII(css);
    if (lcss.find("font-variant") == std::string::npos || lcss.find("small-caps") == std::string::npos) return css;
    std::string out;
    out.reserve(css.size() + 64);
    size_t pos = 0;
    while (pos < css.size()) {
        size_t fp = lcss.find("font-variant", pos);
        if (fp == std::string::npos) {
            out.append(css, pos, css.size() - pos);
            break;
        }
        bool okBefore = (fp == 0 || css[fp - 1] == '{' || css[fp - 1] == ';' || std::isspace(static_cast<unsigned char>(css[fp - 1])));
        size_t after = fp + 12;
        if (after < css.size() && css[after] == '-') {
            // e.g. font-variant-caps
            while (after < css.size() && (std::isalnum(static_cast<unsigned char>(css[after])) || css[after] == '-')) ++after;
        }
        while (after < css.size() && std::isspace(static_cast<unsigned char>(css[after]))) ++after;
        if (!okBefore || after >= css.size() || css[after] != ':') {
            out.append(css, pos, fp + 12 - pos);
            pos = fp + 12;
            continue;
        }
        size_t valStart = after + 1;
        size_t valEnd = valStart;
        while (valEnd < css.size() && css[valEnd] != ';' && css[valEnd] != '}') ++valEnd;
        std::string lowVal = toLowerASCII(trimASCII(css.substr(valStart, valEnd - valStart)));
        out.append(css, pos, fp - pos);
        if (lowVal.find("small-caps") != std::string::npos) {
            bool imp = (lowVal.find("!important") != std::string::npos);
            out += "text-emphasis-style:__mwsc" + std::string(imp ? " !important" : "");
        } else {
            out.append(css, fp, valEnd - fp);
        }
        pos = valEnd;
    }
    return out;
}

// =========================================================================
// CSS @supports & CSS.supports() Feature Query Evaluator (not / and / or)
// =========================================================================
bool evaluateCssSupportsDeclaration(const std::string& rawProp, const std::string& rawVal) {
    std::string prop = toLowerASCII(trimASCII(rawProp));
    std::string val = trimASCII(rawVal);
    if (prop.empty() || val.empty()) return false;
    // Strip trailing !important
    std::string lowVal = toLowerASCII(val);
    size_t impPos = lowVal.rfind("!important");
    if (impPos != std::string::npos && impPos + 10 == lowVal.size()) {
        lowVal = trimASCII(lowVal.substr(0, impPos));
    }
    if (lowVal.empty()) return false;
    // CSS Custom Properties (--foo: bar) are always supported!
    if (prop.rfind("--", 0) == 0 && prop.size() > 2) return true;
    // Basic balanced-paren syntax check
    int paren = 0;
    for (char ch : lowVal) {
        if (ch == '(') ++paren;
        else if (ch == ')') { if (--paren < 0) return false; }
    }
    if (paren != 0) return false;

    static const std::unordered_set<std::string> kSupportedProps = {
        "display", "position", "float", "clear", "visibility", "overflow", "overflow-x", "overflow-y",
        "z-index", "box-sizing", "width", "height", "min-width", "max-width", "min-height", "max-height",
        "aspect-ratio", "top", "right", "bottom", "left", "inset", "vertical-align", "order",
        "margin", "margin-top", "margin-right", "margin-bottom", "margin-left",
        "margin-inline", "margin-inline-start", "margin-inline-end",
        "margin-block", "margin-block-start", "margin-block-end",
        "padding", "padding-top", "padding-right", "padding-bottom", "padding-left",
        "padding-inline", "padding-inline-start", "padding-inline-end",
        "padding-block", "padding-block-start", "padding-block-end",
        "inset-inline", "inset-inline-start", "inset-inline-end",
        "inset-block", "inset-block-start", "inset-block-end",
        "inline-size", "min-inline-size", "max-inline-size",
        "block-size", "min-block-size", "max-block-size",
        "border-inline", "border-inline-start", "border-inline-end",
        "border-inline-width", "border-inline-style", "border-inline-color",
        "border-inline-start-width", "border-inline-start-style", "border-inline-start-color",
        "border-inline-end-width", "border-inline-end-style", "border-inline-end-color",
        "border-block", "border-block-start", "border-block-end",
        "border-block-width", "border-block-style", "border-block-color",
        "border-block-start-width", "border-block-start-style", "border-block-start-color",
        "border-block-end-width", "border-block-end-style", "border-block-end-color",
        "animation", "animation-name", "animation-duration", "animation-timing-function",
        "animation-delay", "animation-iteration-count", "animation-direction", "animation-fill-mode",
        "container", "container-type", "container-name",
        "flex", "flex-direction", "flex-wrap", "flex-flow", "flex-grow", "flex-shrink", "flex-basis",
        "justify-content", "justify-items", "justify-self", "align-items", "align-content", "align-self",
        "place-items", "place-content", "place-self", "gap", "row-gap", "column-gap", "grid-gap",
        "grid", "grid-template", "grid-template-columns", "grid-template-rows", "grid-template-areas",
        "grid-column", "grid-column-start", "grid-column-end", "grid-row", "grid-row-start", "grid-row-end",
        "grid-area", "grid-auto-flow", "grid-auto-columns", "grid-auto-rows",
        "color", "background", "background-color", "background-image", "background-position",
        "background-size", "background-repeat", "background-clip", "background-origin", "background-attachment",
        "border", "border-width", "border-style", "border-color", "border-radius",
        "border-top", "border-right", "border-bottom", "border-left",
        "border-top-width", "border-right-width", "border-bottom-width", "border-left-width",
        "border-top-style", "border-right-style", "border-bottom-style", "border-left-style",
        "border-top-color", "border-right-color", "border-bottom-color", "border-left-color",
        "border-top-left-radius", "border-top-right-radius", "border-bottom-left-radius", "border-bottom-right-radius",
        "border-collapse", "border-spacing", "table-layout",
        "outline", "outline-width", "outline-style", "outline-color", "outline-offset",
        "box-shadow", "text-shadow", "opacity", "transform", "transform-origin",
        "transition", "transition-property", "transition-duration", "transition-timing-function", "transition-delay",
        "filter", "backdrop-filter", "mix-blend-mode", "clip-path", "cursor", "pointer-events",
        "user-select", "appearance", "content", "quotes",
        "font", "font-family", "font-size", "font-weight", "font-style", "font-variant",
        "line-height", "letter-spacing", "word-spacing", "text-align", "text-decoration",
        "text-decoration-line", "text-decoration-color", "text-decoration-style",
        "text-transform", "text-indent", "text-overflow", "white-space",
        "word-break", "overflow-wrap", "word-wrap", "text-wrap",
        "list-style", "list-style-type", "list-style-position", "list-style-image",
        "tab-size", "-moz-tab-size", "-o-tab-size", "scroll-margin-top", "scroll-padding-top",
        "scroll-snap-type", "scroll-snap-align", "scroll-behavior",
        "overscroll-behavior", "overscroll-behavior-x", "overscroll-behavior-y",
        "caret-color", "text-emphasis",
        "text-emphasis-style", "text-emphasis-color",
        "image-rendering", "-webkit-line-clamp", "line-clamp", "text-align-last",
        "initial-letter", "content-visibility", "field-sizing"
    };
    if (kSupportedProps.find(prop) == kSupportedProps.end()) return false;

    // Validate specific value vocabularies for commonly feature-queried properties
    if (lowVal == "inherit" || lowVal == "initial" || lowVal == "unset" || lowVal.find("var(") != std::string::npos) {
        return true;
    }
    if (prop == "display") {
        static const std::unordered_set<std::string> kDisplays = {
            "block", "inline", "inline-block", "flex", "inline-flex", "grid", "inline-grid",
            "table", "inline-table", "table-row", "table-cell", "table-row-group",
            "table-header-group", "table-footer-group", "table-column", "table-column-group",
            "table-caption", "list-item", "none", "flow-root", "contents"
        };
        return kDisplays.find(lowVal) != kDisplays.end();
    }
    if (prop == "position") {
        return lowVal == "static" || lowVal == "relative" || lowVal == "absolute" ||
               lowVal == "fixed" || lowVal == "sticky";
    }
    if (prop == "mix-blend-mode") {
        return lowVal == "normal" || lowVal == "multiply" || lowVal == "screen" ||
               lowVal == "overlay" || lowVal == "darken" || lowVal == "lighten" || lowVal == "difference" ||
               lowVal == "color-dodge" || lowVal == "color-burn" || lowVal == "hard-light" ||
               lowVal == "soft-light" || lowVal == "exclusion";
    }
    if (prop == "backdrop-filter" || prop == "filter") {
        return lowVal == "none" || lowVal.find("blur(") != std::string::npos ||
               lowVal.find("brightness(") != std::string::npos || lowVal.find("contrast(") != std::string::npos ||
               lowVal.find("grayscale(") != std::string::npos || lowVal.find("sepia(") != std::string::npos ||
               lowVal.find("invert(") != std::string::npos || lowVal.find("saturate(") != std::string::npos ||
               lowVal.find("opacity(") != std::string::npos || lowVal.find("drop-shadow(") != std::string::npos ||
               lowVal.find("hue-rotate(") != std::string::npos;
    }
    if (prop == "clip-path") {
        return lowVal == "none" || lowVal.find("circle(") != std::string::npos ||
               lowVal.find("ellipse(") != std::string::npos || lowVal.find("inset(") != std::string::npos ||
               lowVal.find("polygon(") != std::string::npos || lowVal.find("url(") != std::string::npos ||
               lowVal.find("path(") != std::string::npos;
    }
    if (prop == "font-variant") {
        return lowVal == "normal" || lowVal == "small-caps" || lowVal == "none";
    }
    if (prop == "word-break") {
        return lowVal == "normal" || lowVal == "break-all" || lowVal == "keep-all" || lowVal == "break-word";
    }
    if (prop == "overflow-wrap" || prop == "word-wrap") {
        return lowVal == "normal" || lowVal == "break-word" || lowVal == "anywhere";
    }
    if (prop == "scroll-behavior") {
        return lowVal == "auto" || lowVal == "smooth";
    }
    if (prop == "overscroll-behavior" || prop == "overscroll-behavior-x" || prop == "overscroll-behavior-y") {
        std::istringstream iss(lowVal);
        std::string tok;
        int n = 0;
        while (iss >> tok) {
            if (tok != "auto" && tok != "contain" && tok != "none") return false;
            ++n;
        }
        return n >= 1 && n <= 2;
    }
    return true;
}

bool evaluateCssSupportsCondition(const std::string& rawCond, int depth) {
    if (depth > 16) return false;
    std::string s = trimASCII(rawCond);
    if (s.empty()) return false;

    // Strip redundant outer balanced parens only if the opening '(' matches the very last ')'
    while (s.size() >= 2 && s.front() == '(' && s.back() == ')') {
        int d = 0;
        bool closesEarly = false;
        for (size_t i = 0; i + 1 < s.size(); ++i) {
            if (s[i] == '(') ++d;
            else if (s[i] == ')') { --d; if (d == 0) { closesEarly = true; break; } }
        }
        if (closesEarly || d != 1) break;
        s = trimASCII(s.substr(1, s.size() - 2));
    }
    if (s.empty()) return false;

    std::string low = toLowerASCII(s);
    auto isWordSep = [](char ch) {
        return std::isspace(static_cast<unsigned char>(ch)) || ch == '(' || ch == ')';
    };

    // Split top-level `or` (lowest precedence)
    {
        int d = 0;
        std::vector<std::string> parts;
        size_t start = 0;
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '(') ++d;
            else if (s[i] == ')') --d;
            else if (d == 0 && i + 2 <= low.size() && low.compare(i, 2, "or") == 0 &&
                     (i == 0 || isWordSep(low[i - 1])) &&
                     (i + 2 == low.size() || isWordSep(low[i + 2]))) {
                parts.push_back(s.substr(start, i - start));
                start = i + 2;
                i += 1;
            }
        }
        if (!parts.empty()) {
            parts.push_back(s.substr(start));
            for (const auto& p : parts) {
                if (evaluateCssSupportsCondition(p, depth + 1)) return true;
            }
            return false;
        }
    }

    // Split top-level `and`
    {
        int d = 0;
        std::vector<std::string> parts;
        size_t start = 0;
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '(') ++d;
            else if (s[i] == ')') --d;
            else if (d == 0 && i + 3 <= low.size() && low.compare(i, 3, "and") == 0 &&
                     (i == 0 || isWordSep(low[i - 1])) &&
                     (i + 3 == low.size() || isWordSep(low[i + 3]))) {
                parts.push_back(s.substr(start, i - start));
                start = i + 3;
                i += 2;
            }
        }
        if (!parts.empty()) {
            parts.push_back(s.substr(start));
            for (const auto& p : parts) {
                if (!evaluateCssSupportsCondition(p, depth + 1)) return false;
            }
            return true;
        }
    }

    // Unary `not (...)`
    if (low.size() > 3 && low.compare(0, 3, "not") == 0 && isWordSep(low[3])) {
        return !evaluateCssSupportsCondition(s.substr(3), depth + 1);
    }

    // Optional selector(...) function query
    if (low.rfind("selector(", 0) == 0 && s.back() == ')') {
        std::string inner = trimASCII(s.substr(9, s.size() - 10));
        if (inner.empty()) return false;
        int pd = 0;
        for (char ch : inner) {
            if (ch == '(') ++pd;
            else if (ch == ')') { if (--pd < 0) return false; }
        }
        if (pd != 0) return false;
        std::string li = toLowerASCII(inner);
        static const char* const kKnownPseudos[] = {
            ":hover", ":active", ":focus", ":focus-visible", ":focus-within", ":visited", ":link",
            ":checked", ":disabled", ":enabled", ":required", ":optional", ":valid", ":invalid",
            ":open", ":modal", ":root", ":empty", ":target", ":first-child", ":last-child",
            ":only-child", ":first-of-type", ":last-of-type", ":nth-child(", ":nth-of-type(",
            ":not(", ":is(", ":where(", ":has(", "::before", "::after", "::first-letter",
            "::backdrop", "::selection", "::placeholder", "::marker"
        };
        for (size_t pi = 0; pi < li.size(); ++pi) {
            if (li[pi] != ':') continue;
            bool isDouble = (pi + 1 < li.size() && li[pi + 1] == ':');
            size_t st = pi;
            size_t en = st + (isDouble ? 2 : 1);
            while (en < li.size() && (std::isalnum(static_cast<unsigned char>(li[en])) || li[en] == '-' || li[en] == '_')) ++en;
            if (en < li.size() && li[en] == '(') ++en;
            std::string tok = li.substr(st, en - st);
            bool ok = false;
            for (const char* kp : kKnownPseudos) {
                if (tok == kp) { ok = true; break; }
            }
            if (!ok) return false;
            pi = (en > pi) ? (en - 1) : pi;
        }
        return true;
    }

    // Leaf `prop: value` declaration
    size_t colon = s.find(':');
    if (colon == std::string::npos) return false;
    return evaluateCssSupportsDeclaration(s.substr(0, colon), s.substr(colon + 1));
}

std::string resolveCssSupportsRules(const std::string& css, int depth) {
    if (depth > 8) return css;
    std::string low = toLowerASCII(css);
    if (low.find("@supports") == std::string::npos) return css;
    std::string out;
    out.reserve(css.size());
    size_t pos = 0;
    while (pos < css.size()) {
        size_t sp = low.find("@supports", pos);
        if (sp == std::string::npos) {
            out.append(css, pos, css.size() - pos);
            break;
        }
        out.append(css, pos, sp - pos);
        size_t brace = css.find('{', sp + 9);
        if (brace == std::string::npos) {
            out.append(css, sp, css.size() - sp);
            break;
        }
        std::string cond = trimASCII(css.substr(sp + 9, brace - (sp + 9)));
        int bdepth = 1;
        size_t j = brace + 1;
        bool inStr = false;
        char strCh = 0;
        while (j < css.size() && bdepth > 0) {
            char ch = css[j];
            if (inStr) {
                if (ch == '\\' && j + 1 < css.size()) { j += 2; continue; }
                if (ch == strCh) inStr = false;
            } else {
                if (ch == '"' || ch == '\'') { inStr = true; strCh = ch; }
                else if (ch == '{') ++bdepth;
                else if (ch == '}') --bdepth;
            }
            ++j;
        }
        if (bdepth != 0) {
            out.append(css, sp, css.size() - sp);
            break;
        }
        std::string body = css.substr(brace + 1, j - brace - 2);
        if (evaluateCssSupportsCondition(cond)) {
            out += resolveCssSupportsRules(body, depth + 1);
        }
        pos = j;
    }
    return out;
}

// =========================================================================
// CSS Logical Properties, color-mix(), and :is()/:where() Preprocessors
// =========================================================================
std::vector<std::string> splitCssValueTokens(const std::string& val) {
    std::vector<std::string> toks;
    size_t i = 0;
    while (i < val.size()) {
        while (i < val.size() && std::isspace(static_cast<unsigned char>(val[i]))) ++i;
        if (i >= val.size()) break;
        size_t start = i;
        int paren = 0;
        while (i < val.size()) {
            if (val[i] == '(') ++paren;
            else if (val[i] == ')' && paren > 0) --paren;
            else if (paren == 0 && std::isspace(static_cast<unsigned char>(val[i]))) break;
            ++i;
        }
        toks.push_back(val.substr(start, i - start));
    }
    return toks;
}

std::string expandCssLogicalProperties(const std::string& css) {
    std::string low = toLowerASCII(css);
    if (low.find("-inline") == std::string::npos &&
        low.find("-block") == std::string::npos &&
        low.find("inline-size") == std::string::npos &&
        low.find("block-size") == std::string::npos &&
        low.find("inset") == std::string::npos) {
        return css;
    }

    auto isPropIdentChar = [](char ch) {
        unsigned char u = static_cast<unsigned char>(ch);
        return std::isalnum(u) || ch == '-' || ch == '_';
    };

    std::string out;
    out.reserve(css.size() + 64);
    size_t pos = 0;
    bool inStr = false;
    char strCh = 0;
    while (pos < css.size()) {
        char ch = css[pos];
        if (inStr) {
            out.push_back(ch);
            if (ch == '\\' && pos + 1 < css.size()) { out.push_back(css[++pos]); }
            else if (ch == strCh) inStr = false;
            ++pos;
            continue;
        }
        if (ch == '"' || ch == '\'') {
            inStr = true; strCh = ch;
            out.push_back(ch);
            ++pos;
            continue;
        }
        if (ch == '/' && pos + 1 < css.size() && css[pos + 1] == '*') {
            size_t ce = css.find("*/", pos + 2);
            if (ce == std::string::npos) { out.append(css, pos, css.size() - pos); break; }
            out.append(css, pos, ce + 2 - pos);
            pos = ce + 2;
            continue;
        }
        // Only match property names at declaration boundaries (start, ';', '{', whitespace)
        bool atDeclBoundary = (pos == 0 || css[pos - 1] == ';' || css[pos - 1] == '{' ||
                               std::isspace(static_cast<unsigned char>(css[pos - 1])));
        if (atDeclBoundary && std::isalpha(static_cast<unsigned char>(ch))) {
            size_t pEnd = pos;
            while (pEnd < css.size() && isPropIdentChar(css[pEnd])) ++pEnd;
            size_t after = pEnd;
            while (after < css.size() && std::isspace(static_cast<unsigned char>(css[after]))) ++after;
            if (after < css.size() && css[after] == ':') {
                std::string prop = low.substr(pos, pEnd - pos);
                // Read declaration value up to ';' or '}' (respecting strings/parens)
                size_t valStart = after + 1;
                size_t valEnd = valStart;
                int paren = 0;
                bool vStr = false;
                char vStrCh = 0;
                while (valEnd < css.size()) {
                    char vc = css[valEnd];
                    if (vStr) {
                        if (vc == '\\' && valEnd + 1 < css.size()) { valEnd += 2; continue; }
                        if (vc == vStrCh) vStr = false;
                    } else {
                        if (vc == '"' || vc == '\'') { vStr = true; vStrCh = vc; }
                        else if (vc == '(') ++paren;
                        else if (vc == ')' && paren > 0) --paren;
                        else if (paren == 0 && (vc == ';' || vc == '}')) break;
                    }
                    ++valEnd;
                }
                std::string rawVal = trimASCII(css.substr(valStart, valEnd - valStart));
                std::string lowVal = toLowerASCII(rawVal);
                std::string imp;
                size_t impPos = lowVal.rfind("!important");
                if (impPos != std::string::npos && impPos + 10 == lowVal.size()) {
                    imp = " !important";
                    rawVal = trimASCII(rawVal.substr(0, impPos));
                }

                std::string repl;
                auto expand2 = [&](const char* pA, const char* pB) {
                    auto toks = splitCssValueTokens(rawVal);
                    if (toks.empty()) return;
                    const std::string& a = toks[0];
                    const std::string& b = (toks.size() >= 2) ? toks[1] : toks[0];
                    repl = std::string(pA) + ":" + a + imp + ";" + pB + ":" + b + imp;
                };
                auto expandSame2 = [&](const char* pA, const char* pB) {
                    if (rawVal.empty()) return;
                    repl = std::string(pA) + ":" + rawVal + imp + ";" + pB + ":" + rawVal + imp;
                };
                auto rename1 = [&](const char* phys) {
                    if (rawVal.empty()) return;
                    repl = std::string(phys) + ":" + rawVal + imp;
                };

                if (prop == "margin-inline") expand2("margin-left", "margin-right");
                else if (prop == "margin-inline-start") rename1("margin-left");
                else if (prop == "margin-inline-end") rename1("margin-right");
                else if (prop == "margin-block") expand2("margin-top", "margin-bottom");
                else if (prop == "margin-block-start") rename1("margin-top");
                else if (prop == "margin-block-end") rename1("margin-bottom");
                else if (prop == "padding-inline") expand2("padding-left", "padding-right");
                else if (prop == "padding-inline-start") rename1("padding-left");
                else if (prop == "padding-inline-end") rename1("padding-right");
                else if (prop == "padding-block") expand2("padding-top", "padding-bottom");
                else if (prop == "padding-block-start") rename1("padding-top");
                else if (prop == "padding-block-end") rename1("padding-bottom");
                else if (prop == "inset") {
                    auto toks = splitCssValueTokens(rawVal);
                    if (!toks.empty()) {
                        std::string t = toks[0];
                        std::string r = (toks.size() >= 2) ? toks[1] : t;
                        std::string b = (toks.size() >= 3) ? toks[2] : t;
                        std::string l = (toks.size() >= 4) ? toks[3] : r;
                        repl = "top:" + t + imp + ";right:" + r + imp + ";bottom:" + b + imp + ";left:" + l + imp;
                    }
                } else if (prop == "inset-inline") expand2("left", "right");
                else if (prop == "inset-inline-start") rename1("left");
                else if (prop == "inset-inline-end") rename1("right");
                else if (prop == "inset-block") expand2("top", "bottom");
                else if (prop == "inset-block-start") rename1("top");
                else if (prop == "inset-block-end") rename1("bottom");
                else if (prop == "inline-size") rename1("width");
                else if (prop == "min-inline-size") rename1("min-width");
                else if (prop == "max-inline-size") rename1("max-width");
                else if (prop == "block-size") rename1("height");
                else if (prop == "min-block-size") rename1("min-height");
                else if (prop == "max-block-size") rename1("max-height");
                else if (prop == "border-inline") expandSame2("border-left", "border-right");
                else if (prop == "border-inline-start") rename1("border-left");
                else if (prop == "border-inline-end") rename1("border-right");
                else if (prop == "border-inline-width") expandSame2("border-left-width", "border-right-width");
                else if (prop == "border-inline-style") expandSame2("border-left-style", "border-right-style");
                else if (prop == "border-inline-color") expandSame2("border-left-color", "border-right-color");
                else if (prop == "border-inline-start-width") rename1("border-left-width");
                else if (prop == "border-inline-start-style") rename1("border-left-style");
                else if (prop == "border-inline-start-color") rename1("border-left-color");
                else if (prop == "border-inline-end-width") rename1("border-right-width");
                else if (prop == "border-inline-end-style") rename1("border-right-style");
                else if (prop == "border-inline-end-color") rename1("border-right-color");
                else if (prop == "border-block") expandSame2("border-top", "border-bottom");
                else if (prop == "border-block-start") rename1("border-top");
                else if (prop == "border-block-end") rename1("border-bottom");
                else if (prop == "border-block-width") expandSame2("border-top-width", "border-bottom-width");
                else if (prop == "border-block-style") expandSame2("border-top-style", "border-bottom-style");
                else if (prop == "border-block-color") expandSame2("border-top-color", "border-bottom-color");
                else if (prop == "border-block-start-width") rename1("border-top-width");
                else if (prop == "border-block-start-style") rename1("border-top-style");
                else if (prop == "border-block-start-color") rename1("border-top-color");
                else if (prop == "border-block-end-width") rename1("border-bottom-width");
                else if (prop == "border-block-end-style") rename1("border-bottom-style");
                else if (prop == "border-block-end-color") rename1("border-bottom-color");

                if (!repl.empty()) {
                    out += repl;
                    pos = valEnd;
                    continue;
                }
            }
        }
        out.push_back(ch);
        ++pos;
    }
    return out;
}

std::string resolveCssColorMix(const std::string& css) {
    std::string work = css;
    for (int pass = 0; pass < 4; ++pass) {
        std::string low = toLowerASCII(work);
        if (low.find("color-mix(") == std::string::npos) break;
        std::string out;
        out.reserve(work.size());
        size_t pos = 0;
        bool anyReplaced = false;
        while (pos < work.size()) {
            size_t cm = low.find("color-mix(", pos);
            if (cm == std::string::npos) {
                out.append(work, pos, work.size() - pos);
                break;
            }
            out.append(work, pos, cm - pos);
            int depth = 1;
            size_t j = cm + 10;
            while (j < work.size() && depth > 0) {
                if (work[j] == '(') ++depth;
                else if (work[j] == ')') --depth;
                ++j;
            }
            if (depth != 0) {
                out.append(work, cm, work.size() - cm);
                break;
            }
            std::string inner = work.substr(cm + 10, j - (cm + 10) - 1);
            // If nested color-mix() inside, resolve inner first on this pass
            if (toLowerASCII(inner).find("color-mix(") != std::string::npos) {
                out += "color-mix(" + resolveCssColorMix(inner) + ")";
                anyReplaced = true;
                pos = j;
                continue;
            }
            // Split top-level commas: [in srgb, c1 [p1%], c2 [p2%]]
            std::vector<std::string> args;
            int pd = 0;
            size_t st = 0;
            for (size_t k = 0; k < inner.size(); ++k) {
                if (inner[k] == '(') ++pd;
                else if (inner[k] == ')' && pd > 0) --pd;
                else if (inner[k] == ',' && pd == 0) {
                    args.push_back(trimASCII(inner.substr(st, k - st)));
                    st = k + 1;
                }
            }
            args.push_back(trimASCII(inner.substr(st)));

            auto parseMixArg = [](const std::string& arg, svg::RGBA& col, bool& hasPct, double& pct) -> bool {
                auto toks = splitCssValueTokens(arg);
                if (toks.empty()) return false;
                hasPct = false;
                pct = 0.0;
                std::string colStr;
                for (const auto& t : toks) {
                    if (!t.empty() && t.back() == '%' && t.find('(') == std::string::npos) {
                        char* ep = nullptr;
                        double v = std::strtod(t.c_str(), &ep);
                        if (ep && *ep == '%' && std::isfinite(v) && v >= 0.0 && v <= 100.0) {
                            hasPct = true;
                            pct = v;
                            continue;
                        }
                    }
                    if (!colStr.empty()) colStr.push_back(' ');
                    colStr += t;
                }
                svg::RGBA black{0, 0, 0, 255, false, false, false, {}};
                return svg::parseSvgColor(colStr, col, black) && !col.none && !col.isUrl;
            };

            bool ok = false;
            std::string method = toLowerASCII(trimASCII(args[0]));
            if (args.size() == 3 && method.rfind("in ", 0) == 0) {
                std::string space = trimASCII(method.substr(3));
                // Strip optional hue interpolation hint (e.g. "in oklch longer hue")
                size_t spPos = space.find(' ');
                if (spPos != std::string::npos) space = trimASCII(space.substr(0, spPos));
                svg::RGBA c1{}, c2{};
                bool hp1 = false, hp2 = false;
                double p1 = 0.0, p2 = 0.0;
                if (parseMixArg(args[1], c1, hp1, p1) && parseMixArg(args[2], c2, hp2, p2)) {
                    if (!hp1 && !hp2) { p1 = 50.0; p2 = 50.0; }
                    else if (hp1 && !hp2) { p2 = std::max(0.0, 100.0 - p1); }
                    else if (!hp1 && hp2) { p1 = std::max(0.0, 100.0 - p2); }
                    double sum = p1 + p2;
                    if (sum > 1e-6) {
                        double alphaMul = (sum < 100.0) ? (sum / 100.0) : 1.0;
                        double w1 = p1 / sum;
                        double w2 = p2 / sum;
                        double a1 = static_cast<double>(c1.a) / 255.0;
                        double a2 = static_cast<double>(c2.a) / 255.0;
                        double mixA = a1 * w1 + a2 * w2;
                        double outA = std::clamp(mixA * alphaMul, 0.0, 1.0);
                        auto lin = [](double u) { return (u <= 0.04045) ? (u / 12.92) : std::pow((u + 0.055) / 1.055, 2.4); };
                        auto enc = [](double u) { u = std::clamp(u, 0.0, 1.0); return (u <= 0.0031308) ? (12.92 * u) : (1.055 * std::pow(u, 1.0 / 2.4) - 0.055); };
                        auto mixHue = [](double h1, double h2, double w1v, double w2v) {
                            double d = h2 - h1;
                            if (d > 180.0) d -= 360.0;
                            else if (d < -180.0) d += 360.0;
                            double h = std::fmod(h1 + d * w2v, 360.0);
                            (void)w1v;
                            return (h < 0.0) ? (h + 360.0) : h;
                        };
                        auto rgbToOklab = [&](double rr, double gg, double bb, double& L, double& A, double& B) {
                            double lr = lin(rr), lg = lin(gg), lb = lin(bb);
                            double l = std::cbrt(0.4122214708 * lr + 0.5363325363 * lg + 0.0514459929 * lb);
                            double m = std::cbrt(0.2119034982 * lr + 0.6806995451 * lg + 0.1073969566 * lb);
                            double s = std::cbrt(0.0883024619 * lr + 0.2817188376 * lg + 0.6299787005 * lb);
                            L = 0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s;
                            A = 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s;
                            B = 0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s;
                        };
                        auto oklabToRgb = [&](double L, double A, double B, double& rr, double& gg, double& bb) {
                            double l_ = L + 0.3963377774 * A + 0.2158037573 * B;
                            double m_ = L - 0.1055613458 * A - 0.0638541728 * B;
                            double s_ = L - 0.0894841775 * A - 1.2914855480 * B;
                            double l3 = l_ * l_ * l_, m3 = m_ * m_ * m_, s3 = s_ * s_ * s_;
                            rr = enc(4.0767416621 * l3 - 3.3077115913 * m3 + 0.2309699292 * s3);
                            gg = enc(-1.2684380046 * l3 + 2.6097574011 * m3 - 0.3413193965 * s3);
                            bb = enc(-0.0041960863 * l3 - 0.7034186147 * m3 + 1.7076147010 * s3);
                        };
                        auto rgbToHsl = [](double rr, double gg, double bb, double& h, double& s, double& l) {
                            double mx = std::max({rr, gg, bb}), mn = std::min({rr, gg, bb});
                            double d = mx - mn;
                            l = (mx + mn) * 0.5;
                            s = 0.0; h = 0.0;
                            if (d > 1e-6) {
                                s = (l > 0.5) ? (d / (2.0 - mx - mn)) : (d / (mx + mn));
                                if (mx == rr) h = std::fmod((gg - bb) / d + 6.0, 6.0) * 60.0;
                                else if (mx == gg) h = ((bb - rr) / d + 2.0) * 60.0;
                                else h = ((rr - gg) / d + 4.0) * 60.0;
                            }
                        };
                        double r01 = 0.0, g01 = 0.0, b01 = 0.0;
                        double rr1 = c1.r / 255.0, gg1 = c1.g / 255.0, bb1 = c1.b / 255.0;
                        double rr2 = c2.r / 255.0, gg2 = c2.g / 255.0, bb2 = c2.b / 255.0;
                        if (mixA > 1e-6) {
                            if (space == "oklab") {
                                double L1, A1, B1, L2, A2, B2;
                                rgbToOklab(rr1, gg1, bb1, L1, A1, B1);
                                rgbToOklab(rr2, gg2, bb2, L2, A2, B2);
                                oklabToRgb(L1 * w1 + L2 * w2, A1 * w1 + A2 * w2, B1 * w1 + B2 * w2, r01, g01, b01);
                            } else if (space == "oklch") {
                                double L1, A1, B1, L2, A2, B2;
                                rgbToOklab(rr1, gg1, bb1, L1, A1, B1);
                                rgbToOklab(rr2, gg2, bb2, L2, A2, B2);
                                double C1 = std::hypot(A1, B1), C2 = std::hypot(A2, B2);
                                double H1 = std::atan2(B1, A1) * 180.0 / 3.14159265358979323846;
                                double H2 = std::atan2(B2, A2) * 180.0 / 3.14159265358979323846;
                                if (H1 < 0) H1 += 360.0;
                                if (H2 < 0) H2 += 360.0;
                                double L = L1 * w1 + L2 * w2, C = C1 * w1 + C2 * w2;
                                double H = (C1 < 1e-4) ? H2 : (C2 < 1e-4 ? H1 : mixHue(H1, H2, w1, w2));
                                double Hr = H * 3.14159265358979323846 / 180.0;
                                oklabToRgb(L, C * std::cos(Hr), C * std::sin(Hr), r01, g01, b01);
                            } else if (space == "lab" || space == "lch") {
                                // Use perceptual Lab D65 approximation via XYZ
                                auto rgbToLab = [&](double rr, double gg, double bb, double& L, double& A, double& B) {
                                    double lr = lin(rr), lg = lin(gg), lb = lin(bb);
                                    double X = (0.4124564 * lr + 0.3575761 * lg + 0.1804375 * lb) / 0.95047;
                                    double Y = (0.2126729 * lr + 0.7151522 * lg + 0.0721750 * lb);
                                    double Z = (0.0193339 * lr + 0.1191920 * lg + 0.9503041 * lb) / 1.08883;
                                    auto f = [](double t) { return (t > 0.008856) ? std::cbrt(t) : (7.787 * t + 16.0 / 116.0); };
                                    double fx = f(X), fy = f(Y), fz = f(Z);
                                    L = 116.0 * fy - 16.0; A = 500.0 * (fx - fy); B = 200.0 * (fy - fz);
                                };
                                auto labToRgb = [&](double L, double A, double B, double& rr, double& gg, double& bb) {
                                    double fy = (L + 16.0) / 116.0, fx = fy + A / 500.0, fz = fy - B / 200.0;
                                    auto finv = [](double t) { double t3 = t * t * t; return (t3 > 0.008856) ? t3 : ((t - 16.0 / 116.0) / 7.787); };
                                    double X = 0.95047 * finv(fx), Y = finv(fy), Z = 1.08883 * finv(fz);
                                    rr = enc(3.2404542 * X - 1.5371385 * Y - 0.4985314 * Z);
                                    gg = enc(-0.9692660 * X + 1.8760108 * Y + 0.0415560 * Z);
                                    bb = enc(0.0556434 * X - 0.2040259 * Y + 1.0572252 * Z);
                                };
                                double L1, A1, B1, L2, A2, B2;
                                rgbToLab(rr1, gg1, bb1, L1, A1, B1);
                                rgbToLab(rr2, gg2, bb2, L2, A2, B2);
                                if (space == "lch") {
                                    double C1 = std::hypot(A1, B1), C2 = std::hypot(A2, B2);
                                    double H1 = std::atan2(B1, A1) * 180.0 / 3.14159265358979323846;
                                    double H2 = std::atan2(B2, A2) * 180.0 / 3.14159265358979323846;
                                    if (H1 < 0) H1 += 360.0;
                                    if (H2 < 0) H2 += 360.0;
                                    double C = C1 * w1 + C2 * w2;
                                    double H = (C1 < 0.1) ? H2 : (C2 < 0.1 ? H1 : mixHue(H1, H2, w1, w2));
                                    double Hr = H * 3.14159265358979323846 / 180.0;
                                    labToRgb(L1 * w1 + L2 * w2, C * std::cos(Hr), C * std::sin(Hr), r01, g01, b01);
                                } else {
                                    labToRgb(L1 * w1 + L2 * w2, A1 * w1 + A2 * w2, B1 * w1 + B2 * w2, r01, g01, b01);
                                }
                            } else if (space == "hsl") {
                                double h1, s1, l1, h2, s2, l2;
                                rgbToHsl(rr1, gg1, bb1, h1, s1, l1);
                                rgbToHsl(rr2, gg2, bb2, h2, s2, l2);
                                double h = (s1 < 1e-4) ? h2 : (s2 < 1e-4 ? h1 : mixHue(h1, h2, w1, w2));
                                double s = s1 * w1 + s2 * w2;
                                double l = l1 * w1 + l2 * w2;
                                auto f = [&](double n) {
                                    double k = std::fmod(n + h / 30.0, 12.0);
                                    double a = s * std::min(l, 1.0 - l);
                                    return l - a * std::max(-1.0, std::min({k - 3.0, 9.0 - k, 1.0}));
                                };
                                r01 = f(0.0); g01 = f(8.0); b01 = f(4.0);
                            } else if (space == "srgb-linear") {
                                r01 = enc((lin(rr1) * a1 * w1 + lin(rr2) * a2 * w2) / mixA);
                                g01 = enc((lin(gg1) * a1 * w1 + lin(gg2) * a2 * w2) / mixA);
                                b01 = enc((lin(bb1) * a1 * w1 + lin(bb2) * a2 * w2) / mixA);
                            } else {
                                r01 = (rr1 * a1 * w1 + rr2 * a2 * w2) / mixA;
                                g01 = (gg1 * a1 * w1 + gg2 * a2 * w2) / mixA;
                                b01 = (bb1 * a1 * w1 + bb2 * a2 * w2) / mixA;
                            }
                        }
                        int r = std::clamp(static_cast<int>(std::lround(r01 * 255.0)), 0, 255);
                        int g = std::clamp(static_cast<int>(std::lround(g01 * 255.0)), 0, 255);
                        int b = std::clamp(static_cast<int>(std::lround(b01 * 255.0)), 0, 255);
                        char buf[64];
                        if (outA >= 0.998) {
                            std::snprintf(buf, sizeof(buf), "rgb(%d,%d,%d)", r, g, b);
                        } else {
                            std::snprintf(buf, sizeof(buf), "rgba(%d,%d,%d,%.3f)", r, g, b, outA);
                        }
                        out += buf;
                        ok = true;
                        anyReplaced = true;
                    }
                }
            }
            if (!ok) out.append(work, cm, j - cm);
            pos = j;
        }
        work = std::move(out);
        if (!anyReplaced) break;
    }
    return work;
}

static std::string expandOneSelectorIsWhere(const std::string& selHeader) {
    auto splitTopComma = [](const std::string& s) {
        std::vector<std::string> parts;
        int d = 0;
        size_t st = 0;
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '(' || s[i] == '[') ++d;
            else if ((s[i] == ')' || s[i] == ']') && d > 0) --d;
            else if (s[i] == ',' && d == 0) {
                std::string p = trimASCII(s.substr(st, i - st));
                if (!p.empty()) parts.push_back(std::move(p));
                st = i + 1;
            }
        }
        std::string last = trimASCII(s.substr(st));
        if (!last.empty()) parts.push_back(std::move(last));
        return parts;
    };

    std::vector<std::string> current = splitTopComma(selHeader);
    for (int pass = 0; pass < 4; ++pass) {
        std::vector<std::string> next;
        bool expandedAny = false;
        for (const auto& sel : current) {
            std::string low = toLowerASCII(sel);
            size_t pIs = low.find(":is(");
            size_t pWh = low.find(":where(");
            size_t fp = std::min(pIs, pWh);
            if (fp == std::string::npos) {
                next.push_back(sel);
                continue;
            }
            size_t openP = (fp == pIs) ? (fp + 3) : (fp + 6);
            int d = 1;
            size_t j = openP + 1;
            while (j < sel.size() && d > 0) {
                if (sel[j] == '(') ++d;
                else if (sel[j] == ')') --d;
                ++j;
            }
            if (d != 0) {
                next.push_back(sel);
                continue;
            }
            std::string prefix = sel.substr(0, fp);
            std::string inner = sel.substr(openP + 1, j - openP - 2);
            std::string suffix = sel.substr(j);
            auto alts = splitTopComma(inner);
            if (alts.empty()) {
                next.push_back(sel);
                continue;
            }
            expandedAny = true;
            for (const auto& alt : alts) {
                if (next.size() >= 64) break;
                next.push_back(prefix + alt + suffix);
            }
        }
        current = std::move(next);
        if (!expandedAny) break;
    }
    std::string res;
    for (size_t i = 0; i < current.size(); ++i) {
        if (i > 0) res += ", ";
        res += current[i];
    }
    return res;
}

static std::string expandCssIsWhereSelectors(const std::string& css, int depth = 0) {
    if (depth > 6) return css;
    std::string low = toLowerASCII(css);
    if (low.find(":is(") == std::string::npos && low.find(":where(") == std::string::npos) return css;
    std::string out;
    out.reserve(css.size() + 64);
    size_t pos = 0;
    while (pos < css.size()) {
        // Preserve leading whitespace & comments
        while (pos < css.size()) {
            if (std::isspace(static_cast<unsigned char>(css[pos]))) {
                out.push_back(css[pos++]);
            } else if (pos + 1 < css.size() && css[pos] == '/' && css[pos + 1] == '*') {
                size_t ce = css.find("*/", pos + 2);
                if (ce == std::string::npos) { out.append(css, pos, css.size() - pos); return out; }
                out.append(css, pos, ce + 2 - pos);
                pos = ce + 2;
            } else {
                break;
            }
        }
        if (pos >= css.size()) break;
        // Scan header up to '{' or ';' (for @import/@charset)
        size_t hdrStart = pos;
        bool inStr = false;
        char strCh = 0;
        while (pos < css.size()) {
            char ch = css[pos];
            if (inStr) {
                if (ch == '\\' && pos + 1 < css.size()) { pos += 2; continue; }
                if (ch == strCh) inStr = false;
            } else {
                if (ch == '"' || ch == '\'') { inStr = true; strCh = ch; }
                else if (ch == '{' || ch == ';') break;
            }
            ++pos;
        }
        if (pos >= css.size() || css[pos] == ';') {
            size_t endPos = (pos < css.size()) ? (pos + 1) : css.size();
            out.append(css, hdrStart, endPos - hdrStart);
            pos = endPos;
            continue;
        }
        std::string hdr = css.substr(hdrStart, pos - hdrStart);
        // Find matching '}'
        size_t blockStart = pos + 1;
        int bd = 1;
        size_t j = blockStart;
        inStr = false;
        while (j < css.size() && bd > 0) {
            char ch = css[j];
            if (inStr) {
                if (ch == '\\' && j + 1 < css.size()) { j += 2; continue; }
                if (ch == strCh) inStr = false;
            } else {
                if (ch == '"' || ch == '\'') { inStr = true; strCh = ch; }
                else if (ch == '{') ++bd;
                else if (ch == '}') --bd;
            }
            ++j;
        }
        if (bd != 0) {
            out.append(css, hdrStart, css.size() - hdrStart);
            break;
        }
        std::string body = css.substr(blockStart, j - blockStart - 1);
        std::string trimHdr = trimASCII(hdr);
        if (!trimHdr.empty() && trimHdr[0] == '@') {
            std::string lhdr = toLowerASCII(trimHdr);
            out += hdr;
            out.push_back('{');
            if (lhdr.rfind("@media", 0) == 0 || lhdr.rfind("@supports", 0) == 0 || lhdr.rfind("@layer", 0) == 0) {
                out += expandCssIsWhereSelectors(body, depth + 1);
            } else {
                out += body;
            }
            out.push_back('}');
        } else {
            std::string lhdr = toLowerASCII(hdr);
            if (lhdr.find(":is(") != std::string::npos || lhdr.find(":where(") != std::string::npos) {
                out += expandOneSelectorIsWhere(hdr);
            } else {
                out += hdr;
            }
            out.push_back('{');
            out += body;
            out.push_back('}');
        }
        pos = j;
    }
    return out;
}

// =========================================================================
// CSS Nesting (& / nested rules) & @container Queries Preprocessor
// =========================================================================
static std::vector<std::string> splitSelectorCommaList(const std::string& s) {
    std::vector<std::string> out;
    int d = 0;
    size_t st = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '(' || s[i] == '[') ++d;
        else if ((s[i] == ')' || s[i] == ']') && d > 0) --d;
        else if (s[i] == ',' && d == 0) {
            std::string p = trimASCII(s.substr(st, i - st));
            if (!p.empty()) out.push_back(std::move(p));
            st = i + 1;
        }
    }
    std::string tail = trimASCII(s.substr(st));
    if (!tail.empty()) out.push_back(std::move(tail));
    return out;
}

static std::string combineNestedSelectors(const std::string& parentSel, const std::string& childSel) {
    auto parents = splitSelectorCommaList(parentSel);
    auto children = splitSelectorCommaList(childSel);
    if (parents.empty()) return childSel;
    if (children.empty()) return parentSel;
    std::string out;
    size_t count = 0;
    for (const auto& p : parents) {
        for (const auto& c : children) {
            if (count >= 64) break;
            std::string combined;
            if (c.find('&') != std::string::npos) {
                size_t pos = 0;
                while (pos < c.size()) {
                    size_t amp = c.find('&', pos);
                    if (amp == std::string::npos) {
                        combined.append(c, pos, c.size() - pos);
                        break;
                    }
                    combined.append(c, pos, amp - pos);
                    combined += p;
                    pos = amp + 1;
                }
            } else {
                combined = p + " " + c;
            }
            if (!out.empty()) out += ", ";
            out += combined;
            ++count;
        }
    }
    return out;
}

size_t findMatchingCssBrace(const std::string& css, size_t openBrace) {
    int bd = 1;
    size_t j = openBrace + 1;
    bool inStr = false;
    char strCh = 0;
    while (j < css.size() && bd > 0) {
        char ch = css[j];
        if (inStr) {
            if (ch == '\\' && j + 1 < css.size()) { j += 2; continue; }
            if (ch == strCh) inStr = false;
        } else {
            if (ch == '"' || ch == '\'') { inStr = true; strCh = ch; }
            else if (ch == '/' && j + 1 < css.size() && css[j + 1] == '*') {
                size_t ce = css.find("*/", j + 2);
                if (ce == std::string::npos) return std::string::npos;
                j = ce + 2;
                continue;
            } else if (ch == '{') ++bd;
            else if (ch == '}') --bd;
        }
        ++j;
    }
    return (bd == 0) ? (j - 1) : std::string::npos;
}

static std::string flattenCssRuleBody(const std::string& parentSel, const std::string& body, int depth);

static std::string flattenCssNesting(const std::string& css, int depth = 0) {
    if (depth > 8) return css;
    // Fast check: only process if brace depth reaches >= 2 (meaning nested rules or @-blocks exist)
    {
        int bd = 0, maxBd = 0;
        bool inStr = false;
        char strCh = 0;
        for (size_t k = 0; k < css.size(); ++k) {
            char ch = css[k];
            if (inStr) {
                if (ch == '\\' && k + 1 < css.size()) { ++k; continue; }
                if (ch == strCh) inStr = false;
            } else {
                if (ch == '"' || ch == '\'') { inStr = true; strCh = ch; }
                else if (ch == '{') { if (++bd > maxBd) maxBd = bd; if (maxBd >= 2) break; }
                else if (ch == '}' && bd > 0) --bd;
            }
        }
        if (maxBd < 2) return css;
    }

    std::string out;
    out.reserve(css.size() + 64);
    size_t pos = 0;
    while (pos < css.size()) {
        while (pos < css.size()) {
            if (std::isspace(static_cast<unsigned char>(css[pos]))) { out.push_back(css[pos++]); }
            else if (pos + 1 < css.size() && css[pos] == '/' && css[pos + 1] == '*') {
                size_t ce = css.find("*/", pos + 2);
                if (ce == std::string::npos) { out.append(css, pos, css.size() - pos); return out; }
                out.append(css, pos, ce + 2 - pos);
                pos = ce + 2;
            } else break;
        }
        if (pos >= css.size()) break;
        size_t hdrStart = pos;
        bool inStr = false;
        char strCh = 0;
        while (pos < css.size()) {
            char ch = css[pos];
            if (inStr) {
                if (ch == '\\' && pos + 1 < css.size()) { pos += 2; continue; }
                if (ch == strCh) inStr = false;
            } else {
                if (ch == '"' || ch == '\'') { inStr = true; strCh = ch; }
                else if (ch == '{' || ch == ';') break;
            }
            ++pos;
        }
        if (pos >= css.size() || css[pos] == ';') {
            size_t endP = (pos < css.size()) ? (pos + 1) : css.size();
            out.append(css, hdrStart, endP - hdrStart);
            pos = endP;
            continue;
        }
        std::string hdr = trimASCII(css.substr(hdrStart, pos - hdrStart));
        size_t closeB = findMatchingCssBrace(css, pos);
        if (closeB == std::string::npos) {
            out.append(css, hdrStart, css.size() - hdrStart);
            break;
        }
        std::string body = css.substr(pos + 1, closeB - pos - 1);
        pos = closeB + 1;

        if (!hdr.empty() && hdr[0] == '@') {
            std::string lhdr = toLowerASCII(hdr);
            out += hdr + "{";
            if (lhdr.rfind("@keyframes", 0) == 0 || lhdr.rfind("@-webkit-keyframes", 0) == 0 ||
                lhdr.rfind("@font-face", 0) == 0) {
                out += body;
            } else {
                out += flattenCssNesting(body, depth + 1);
            }
            out += "}";
        } else {
            out += flattenCssRuleBody(hdr, body, depth + 1);
        }
    }
    return out;
}

static std::string flattenCssRuleBody(const std::string& parentSel, const std::string& body, int depth) {
    if (depth > 8 || body.find('{') == std::string::npos) {
        return parentSel + "{" + body + "}";
    }
    std::string directDecls;
    std::string nestedOut;
    size_t pos = 0;
    while (pos < body.size()) {
        while (pos < body.size()) {
            if (std::isspace(static_cast<unsigned char>(body[pos]))) ++pos;
            else if (pos + 1 < body.size() && body[pos] == '/' && body[pos + 1] == '*') {
                size_t ce = body.find("*/", pos + 2);
                if (ce == std::string::npos) { pos = body.size(); break; }
                pos = ce + 2;
            } else break;
        }
        if (pos >= body.size()) break;
        size_t itemStart = pos;
        int paren = 0;
        bool inStr = false;
        char strCh = 0;
        while (pos < body.size()) {
            char ch = body[pos];
            if (inStr) {
                if (ch == '\\' && pos + 1 < body.size()) { pos += 2; continue; }
                if (ch == strCh) inStr = false;
            } else {
                if (ch == '"' || ch == '\'') { inStr = true; strCh = ch; }
                else if (ch == '(') ++paren;
                else if (ch == ')' && paren > 0) --paren;
                else if (paren == 0 && (ch == ';' || ch == '{')) break;
            }
            ++pos;
        }
        if (pos >= body.size() || body[pos] == ';') {
            size_t endP = (pos < body.size()) ? (pos + 1) : body.size();
            std::string decl = trimASCII(body.substr(itemStart, endP - itemStart));
            if (!decl.empty()) {
                directDecls += decl;
                if (decl.back() != ';') directDecls.push_back(';');
            }
            pos = endP;
        } else {
            // Nested block: subSel { subBody } or nested @media/@supports/@container { ... }
            std::string subHdr = trimASCII(body.substr(itemStart, pos - itemStart));
            size_t closeB = findMatchingCssBrace(body, pos);
            if (closeB == std::string::npos) break;
            std::string subBody = body.substr(pos + 1, closeB - pos - 1);
            pos = closeB + 1;
            if (!subHdr.empty() && subHdr[0] == '@') {
                nestedOut += "\n" + subHdr + "{" + flattenCssRuleBody(parentSel, subBody, depth + 1) + "}";
            } else {
                std::string flatSel = combineNestedSelectors(parentSel, subHdr);
                nestedOut += "\n" + flattenCssRuleBody(flatSel, subBody, depth + 1);
            }
        }
    }
    std::string res;
    if (!trimASCII(directDecls).empty()) {
        res += parentSel + "{" + directDecls + "}";
    }
    res += nestedOut;
    return res;
}

struct CssContainerInfo {
    std::string name;
    std::string selector;
    double widthPx = 0.0;
    double heightPx = 0.0;
    bool hasSizeContainer = false;
    std::unordered_map<std::string, std::string> customProps;
};

static double parseCssLengthForContainer(const std::string& raw, double refPx, double vw, double vh) {
    std::string s = toLowerASCII(trimASCII(raw));
    if (s.empty() || s == "auto" || s == "none") return -1.0;
    char* ep = nullptr;
    double v = std::strtod(s.c_str(), &ep);
    if (!ep || ep == s.c_str() || !std::isfinite(v)) return -1.0;
    std::string u = trimASCII(ep);
    if (u.empty() || u == "px") return v;
    if (u == "%") return (v / 100.0) * refPx;
    if (u == "vw") return (v / 100.0) * vw;
    if (u == "vh") return (v / 100.0) * vh;
    if (u == "em" || u == "rem") return v * 16.0;
    return v;
}

static bool evalContainerQueryCondition(const std::string& rawCond, double cw, double ch, double vw, double vh, int depth = 0,
                                        const std::unordered_map<std::string, std::string>* props = nullptr) {
    if (depth > 12) return false;
    std::string s = trimASCII(rawCond);
    if (s.empty()) return true;
    while (s.size() >= 2 && s.front() == '(' && s.back() == ')') {
        int d = 0;
        bool early = false;
        for (size_t i = 0; i + 1 < s.size(); ++i) {
            if (s[i] == '(') ++d;
            else if (s[i] == ')') { if (--d == 0) { early = true; break; } }
        }
        if (early || d != 1) break;
        s = trimASCII(s.substr(1, s.size() - 2));
    }
    std::string low = toLowerASCII(s);
    auto isSep = [](char c) { return std::isspace(static_cast<unsigned char>(c)) || c == '(' || c == ')'; };

    // Top-level OR
    {
        int d = 0;
        size_t st = 0;
        std::vector<std::string> parts;
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '(') ++d;
            else if (s[i] == ')') --d;
            else if (d == 0 && i + 2 <= low.size() && low.compare(i, 2, "or") == 0 &&
                     (i == 0 || isSep(low[i - 1])) && (i + 2 == low.size() || isSep(low[i + 2]))) {
                parts.push_back(s.substr(st, i - st));
                st = i + 2;
                i += 1;
            }
        }
        if (!parts.empty()) {
            parts.push_back(s.substr(st));
            for (const auto& p : parts) if (evalContainerQueryCondition(p, cw, ch, vw, vh, depth + 1, props)) return true;
            return false;
        }
    }
    // Top-level AND
    {
        int d = 0;
        size_t st = 0;
        std::vector<std::string> parts;
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '(') ++d;
            else if (s[i] == ')') --d;
            else if (d == 0 && i + 3 <= low.size() && low.compare(i, 3, "and") == 0 &&
                     (i == 0 || isSep(low[i - 1])) && (i + 3 == low.size() || isSep(low[i + 3]))) {
                parts.push_back(s.substr(st, i - st));
                st = i + 3;
                i += 2;
            }
        }
        if (!parts.empty()) {
            parts.push_back(s.substr(st));
            for (const auto& p : parts) if (!evalContainerQueryCondition(p, cw, ch, vw, vh, depth + 1, props)) return false;
            return true;
        }
    }
    if (low.size() > 3 && low.compare(0, 3, "not") == 0 && isSep(low[3])) {
        return !evalContainerQueryCondition(s.substr(3), cw, ch, vw, vh, depth + 1, props);
    }

    // CSS Container Style Queries: style(--theme: dark) or style(--flag)
    if (low.rfind("style(", 0) == 0 && !s.empty() && s.back() == ')') {
        std::string inner = trimASCII(s.substr(6, s.size() - 7));
        if (!props || inner.empty()) return false;
        size_t col = inner.find(':');
        if (col == std::string::npos) {
            std::string k = toLowerASCII(trimASCII(inner));
            auto it = props->find(k);
            return it != props->end() && !it->second.empty();
        }
        std::string k = toLowerASCII(trimASCII(inner.substr(0, col)));
        std::string wantV = toLowerASCII(trimASCII(inner.substr(col + 1)));
        auto it = props->find(k);
        if (it == props->end()) return false;
        return toLowerASCII(trimASCII(it->second)) == wantV;
    }

    // Legacy colon syntax: (min-width: 400px), (max-width: 350px), (min-inline-size: ...), (min-height: ...)
    size_t colon = low.find(':');
    if (colon != std::string::npos) {
        std::string feat = trimASCII(low.substr(0, colon));
        std::string valS = trimASCII(low.substr(colon + 1));
        if (feat == "min-width" || feat == "min-inline-size") {
            double v = parseCssLengthForContainer(valS, vw, vw, vh);
            return v >= 0.0 && cw + 0.01 >= v;
        }
        if (feat == "max-width" || feat == "max-inline-size") {
            double v = parseCssLengthForContainer(valS, vw, vw, vh);
            return v >= 0.0 && cw - 0.01 <= v;
        }
        if (feat == "width" || feat == "inline-size") {
            double v = parseCssLengthForContainer(valS, vw, vw, vh);
            return v >= 0.0 && std::fabs(cw - v) < 1.0;
        }
        if (feat == "min-height" || feat == "min-block-size") {
            double v = parseCssLengthForContainer(valS, vh, vw, vh);
            return v >= 0.0 && ch + 0.01 >= v;
        }
        if (feat == "max-height" || feat == "max-block-size") {
            double v = parseCssLengthForContainer(valS, vh, vw, vh);
            return v >= 0.0 && ch - 0.01 <= v;
        }
        if (feat == "orientation") {
            return (valS == "landscape") ? (cw >= ch) : (ch > cw);
        }
        return false;
    }

    // Modern CSS range syntax: (width >= 400px), (300px <= width <= 600px), (inline-size < 320px)
    auto cmpOp = [](double a, const std::string& op, double b) -> bool {
        if (op == ">=") return a + 0.01 >= b;
        if (op == ">")  return a > b + 0.01;
        if (op == "<=") return a - 0.01 <= b;
        if (op == "<")  return a + 0.01 < b;
        if (op == "=")  return std::fabs(a - b) < 1.0;
        return false;
    };
    auto evalAtomVal = [&](const std::string& tok, double& outV) -> bool {
        std::string t = trimASCII(tok);
        if (t == "width" || t == "inline-size") { outV = cw; return true; }
        if (t == "height" || t == "block-size") { outV = ch; return true; }
        double v = parseCssLengthForContainer(t, vw, vw, vh);
        if (v >= 0.0) { outV = v; return true; }
        return false;
    };

    // Tokenize around <=, >=, <, >, =
    std::vector<std::string> toks;
    size_t i = 0;
    while (i < low.size()) {
        while (i < low.size() && std::isspace(static_cast<unsigned char>(low[i]))) ++i;
        if (i >= low.size()) break;
        if (low[i] == '<' || low[i] == '>' || low[i] == '=') {
            std::string op(1, low[i++]);
            if (i < low.size() && low[i] == '=') op.push_back(low[i++]);
            toks.push_back(op);
        } else {
            size_t st = i;
            while (i < low.size() && !std::isspace(static_cast<unsigned char>(low[i])) &&
                   low[i] != '<' && low[i] != '>' && low[i] != '=') ++i;
            toks.push_back(low.substr(st, i - st));
        }
    }
    if (toks.size() == 3) {
        double a = 0.0, b = 0.0;
        if (evalAtomVal(toks[0], a) && evalAtomVal(toks[2], b)) return cmpOp(a, toks[1], b);
    } else if (toks.size() == 5) {
        double a = 0.0, b = 0.0, c = 0.0;
        if (evalAtomVal(toks[0], a) && evalAtomVal(toks[2], b) && evalAtomVal(toks[4], c)) {
            return cmpOp(a, toks[1], b) && cmpOp(b, toks[3], c);
        }
    }
    return false;
}

static std::string scopeCssRulesToSelector(const std::string& css, const std::string& scopeSel) {
    if (scopeSel.empty()) return css;
    std::string out;
    out.reserve(css.size() + 64);
    size_t pos = 0;
    while (pos < css.size()) {
        while (pos < css.size() && std::isspace(static_cast<unsigned char>(css[pos]))) out.push_back(css[pos++]);
        if (pos >= css.size()) break;
        size_t hdrStart = pos;
        while (pos < css.size() && css[pos] != '{' && css[pos] != ';') ++pos;
        if (pos >= css.size() || css[pos] == ';') {
            size_t endP = (pos < css.size()) ? (pos + 1) : css.size();
            out.append(css, hdrStart, endP - hdrStart);
            pos = endP;
            continue;
        }
        std::string hdr = trimASCII(css.substr(hdrStart, pos - hdrStart));
        size_t closeB = findMatchingCssBrace(css, pos);
        if (closeB == std::string::npos) { out.append(css, hdrStart, css.size() - hdrStart); break; }
        std::string body = css.substr(pos + 1, closeB - pos - 1);
        pos = closeB + 1;
        if (!hdr.empty() && hdr[0] == '@') {
            out += hdr + "{" + scopeCssRulesToSelector(body, scopeSel) + "}";
        } else {
            auto sels = splitSelectorCommaList(hdr);
            std::string scopedHdr;
            for (const auto& sel : sels) {
                if (!scopedHdr.empty()) scopedHdr += ", ";
                if (sel == scopeSel || sel.rfind(scopeSel + " ", 0) == 0 ||
                    sel.rfind(scopeSel + ">", 0) == 0 || sel.rfind(scopeSel + ".", 0) == 0) {
                    scopedHdr += sel;
                } else {
                    scopedHdr += scopeSel + " " + sel;
                }
            }
            out += scopedHdr + "{" + body + "}";
        }
    }
    return out;
}

static std::string resolveCssContainerQueriesInCss(
    const std::string& css,
    const std::vector<CssContainerInfo>& containers,
    double viewportW, double viewportH, int depth = 0) {
    if (depth > 6) return css;
    std::string low = toLowerASCII(css);
    if (low.find("@container") == std::string::npos) return css;
    std::string out;
    out.reserve(css.size() + 64);
    size_t pos = 0;
    while (pos < css.size()) {
        size_t cp = low.find("@container", pos);
        if (cp == std::string::npos) {
            out.append(css, pos, css.size() - pos);
            break;
        }
        out.append(css, pos, cp - pos);
        size_t ob = css.find('{', cp + 10);
        if (ob == std::string::npos) { out.append(css, cp, css.size() - cp); break; }
        size_t cb = findMatchingCssBrace(css, ob);
        if (cb == std::string::npos) { out.append(css, cp, css.size() - cp); break; }
        std::string prelude = trimASCII(css.substr(cp + 10, ob - (cp + 10)));
        std::string body = css.substr(ob + 1, cb - ob - 1);
        pos = cb + 1;

        // Parse optional container-name before '(' or `not (`
        std::string targetName;
        std::string cond = prelude;
        size_t lp = prelude.find('(');
        if (lp != std::string::npos && lp > 0) {
            std::string before = trimASCII(prelude.substr(0, lp));
            std::string lbefore = toLowerASCII(before);
            if (lbefore != "not" && lbefore != "style") {
                // Could be "sidebar", "sidebar not", or "card style"
                size_t sp = before.find_first_of(" \t\r\n");
                if (sp == std::string::npos) {
                    targetName = before;
                    cond = trimASCII(prelude.substr(lp));
                } else {
                    targetName = before.substr(0, sp);
                    cond = trimASCII(before.substr(sp + 1) + " " + prelude.substr(lp));
                }
            }
        }

        bool isStyleQ = (toLowerASCII(cond).find("style(") != std::string::npos);
        if (containers.empty()) {
            if (!isStyleQ && targetName.empty() && evalContainerQueryCondition(cond, viewportW, viewportH, viewportW, viewportH)) {
                out += resolveCssContainerQueriesInCss(body, containers, viewportW, viewportH, depth + 1);
            }
        } else {
            for (const auto& c : containers) {
                if (!targetName.empty() && c.name != targetName) continue;
                if (!isStyleQ && !c.hasSizeContainer) continue;
                if (isStyleQ && c.customProps.empty()) continue;
                if (evalContainerQueryCondition(cond, c.widthPx, c.heightPx, viewportW, viewportH, 0, &c.customProps)) {
                    std::string inner = resolveCssContainerQueriesInCss(body, containers, viewportW, viewportH, depth + 1);
                    out += scopeCssRulesToSelector(inner, c.selector) + "\n";
                }
            }
        }
    }
    return out;
}

static std::vector<CssContainerInfo> collectDeclaredContainers(const std::string& html, double vw, double vh) {
    std::vector<CssContainerInfo> out;
    std::string lhtml = toLowerASCII(html);
    if (lhtml.find("container") == std::string::npos) return out;

    auto extractFromDecls = [&](const std::string& sel, const std::string& declStr) {
        std::string cType, cName;
        double wPx = -1.0, hPx = -1.0;
        std::unordered_map<std::string, std::string> customProps;
        size_t i = 0;
        while (i < declStr.size()) {
            size_t semi = declStr.find(';', i);
            if (semi == std::string::npos) semi = declStr.size();
            std::string d = declStr.substr(i, semi - i);
            i = semi + 1;
            size_t col = d.find(':');
            if (col == std::string::npos) continue;
            std::string k = toLowerASCII(trimASCII(d.substr(0, col)));
            std::string v = trimASCII(d.substr(col + 1));
            std::string lv = toLowerASCII(v);
            if (k.rfind("--", 0) == 0 && k.size() > 2) {
                customProps[k] = v;
            } else if (k == "container-type") {
                cType = lv;
            } else if (k == "container-name") {
                cName = v;
            } else if (k == "container") {
                size_t sl = v.find('/');
                if (sl != std::string::npos) {
                    cName = trimASCII(v.substr(0, sl));
                    cType = toLowerASCII(trimASCII(v.substr(sl + 1)));
                } else {
                    cName = v;
                    cType = "inline-size";
                }
            } else if (k == "width" || k == "inline-size") {
                double pv = parseCssLengthForContainer(v, vw, vw, vh);
                if (pv > 0.0) wPx = pv;
            } else if (k == "max-width" || k == "max-inline-size") {
                double pv = parseCssLengthForContainer(v, vw, vw, vh);
                if (pv > 0.0 && (wPx < 0.0 || pv < wPx)) wPx = pv;
            } else if (k == "height" || k == "block-size") {
                double pv = parseCssLengthForContainer(v, vh, vw, vh);
                if (pv > 0.0) hPx = pv;
            }
        }
        bool isSize = (cType.find("inline-size") != std::string::npos || cType == "size");
        if (isSize || !customProps.empty()) {
            out.push_back({cName, sel, (wPx > 0.0) ? wPx : vw, (hPx > 0.0) ? hPx : vh, isSize, std::move(customProps)});
        }
    };

    // 1. Scan <style> rules for `container-type` / `container`
    size_t sp = 0;
    while ((sp = lhtml.find("<style", sp)) != std::string::npos) {
        size_t gt = html.find('>', sp);
        size_t en = (gt != std::string::npos) ? lhtml.find("</style>", gt + 1) : std::string::npos;
        if (gt == std::string::npos || en == std::string::npos) break;
        std::string css = flattenCssNesting(resolveCssSupportsRules(html.substr(gt + 1, en - (gt + 1))));
        size_t ci = 0;
        while (ci < css.size()) {
            size_t ob = css.find('{', ci);
            if (ob == std::string::npos) break;
            std::string hdr = trimASCII(css.substr(ci, ob - ci));
            size_t cb = findMatchingCssBrace(css, ob);
            if (cb == std::string::npos) break;
            std::string body = css.substr(ob + 1, cb - ob - 1);
            ci = cb + 1;
            if (!hdr.empty() && hdr[0] == '@') continue;
            std::string lbody = toLowerASCII(body);
            if (lbody.find("container") != std::string::npos || lbody.find("--") != std::string::npos) {
                for (const auto& s : splitSelectorCommaList(hdr)) {
                    extractFromDecls(s, body);
                }
            }
        }
        sp = en + 8;
    }

    // 2. Scan inline style="..." on elements with `id` or `class` declaring container-type!
    size_t tp = 0;
    while ((tp = html.find('<', tp)) != std::string::npos) {
        size_t gt = html.find('>', tp + 1);
        if (gt == std::string::npos) break;
        std::string raw = html.substr(tp + 1, gt - tp - 1);
        tp = gt + 1;
        if (raw.empty() || raw[0] == '/' || raw[0] == '!') continue;
        std::string lraw = toLowerASCII(raw);
        if (lraw.find("style") == std::string::npos) continue;
        svg::SvgAttrMap a = svg::parseTagAttrs(raw);
        std::string st = a.get("style");
        std::string lst = toLowerASCII(st);
        if (lst.find("container") == std::string::npos && lst.find("--") == std::string::npos) continue;
        std::string sel;
        if (a.has("id")) sel = "#" + a.get("id");
        else if (a.has("class")) {
            std::istringstream iss(a.get("class"));
            std::string c1;
            if (iss >> c1) sel = "." + c1;
        }
        if (!sel.empty()) extractFromDecls(sel, st);
    }
    return out;
}

// =========================================================================
// CSS Cascade Layers (@layer), prefers-color-scheme media queries & light-dark()
// =========================================================================
// Current user color-scheme preference consulted by the CSS preprocessor (set by WebEngine before each
// preprocessing pass from WebEngine::prefersDark_).
static bool s_cssPrefersDark = false;
bool cssPrefersDark() { return s_cssPrefersDark; }
void setCssPrefersDark(bool on) { s_cssPrefersDark = on; }

static size_t skipCssWsAndComments(const std::string& css, size_t i) {
    while (i < css.size()) {
        if (std::isspace(static_cast<unsigned char>(css[i]))) { ++i; continue; }
        if (css[i] == '/' && i + 1 < css.size() && css[i + 1] == '*') {
            size_t e = css.find("*/", i + 2);
            if (e == std::string::npos) return css.size();
            i = e + 2;
            continue;
        }
        break;
    }
    return i;
}

// Returns the index of the first top-level '{', ';' or '}' at/after i (respecting strings & parens)
static size_t findCssPreludeEnd(const std::string& css, size_t i) {
    bool inStr = false;
    char q = 0;
    int paren = 0;
    for (; i < css.size(); ++i) {
        char ch = css[i];
        if (inStr) {
            if (ch == '\\' && i + 1 < css.size()) { ++i; continue; }
            if (ch == q) inStr = false;
            continue;
        }
        if (ch == '"' || ch == '\'') { inStr = true; q = ch; }
        else if (ch == '(') ++paren;
        else if (ch == ')' && paren > 0) --paren;
        else if (paren == 0 && (ch == '{' || ch == ';' || ch == '}')) return i;
    }
    return std::string::npos;
}

std::vector<std::string> splitCssTopLevelList(const std::string& s) {
    std::vector<std::string> parts;
    int depth = 0;
    bool inStr = false;
    char q = 0;
    size_t start = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        char ch = s[i];
        if (inStr) {
            if (ch == '\\' && i + 1 < s.size()) { ++i; continue; }
            if (ch == q) inStr = false;
            continue;
        }
        if (ch == '"' || ch == '\'') { inStr = true; q = ch; }
        else if (ch == '(' || ch == '[') ++depth;
        else if ((ch == ')' || ch == ']') && depth > 0) --depth;
        else if (ch == ',' && depth == 0) {
            parts.push_back(s.substr(start, i - start));
            start = i + 1;
        }
    }
    parts.push_back(s.substr(start));
    return parts;
}

// Raise the specificity of every selector in a selector list by `boost` ID-weights using
// always-matching `:not(#__mwl)` pseudo-classes (litehtml counts :not() argument specificity).
static std::string boostCssSelectorList(const std::string& prelude, int boost) {
    if (boost <= 0) return prelude;
    std::string suffix;
    for (int i = 0; i < boost; ++i) suffix += ":not(#__mwl)";
    std::string out;
    auto parts = splitCssTopLevelList(prelude);
    for (size_t pi = 0; pi < parts.size(); ++pi) {
        std::string sel = trimASCII(parts[pi]);
        if (sel.empty()) continue;
        std::string lsel = toLowerASCII(sel);
        size_t ins = lsel.find("::");
        static const char* kPseudoEls[] = {":before", ":after", ":first-line", ":first-letter", ":marker"};
        for (const char* pe : kPseudoEls) {
            size_t p = lsel.find(pe);
            if (p != std::string::npos && (ins == std::string::npos || p < ins)) ins = p;
        }
        if (!out.empty()) out += ", ";
        if (ins == std::string::npos) out += sel + suffix;
        else out += sel.substr(0, ins) + suffix + sel.substr(ins);
    }
    return out.empty() ? prelude : out;
}

static std::string boostCssRules(const std::string& css, int boost, int depth = 0) {
    if (boost <= 0 || depth > 8) return css;
    std::string out;
    out.reserve(css.size() + 64);
    size_t i = 0;
    while (i < css.size()) {
        size_t s = skipCssWsAndComments(css, i);
        out.append(css, i, s - i);
        i = s;
        if (i >= css.size()) break;
        size_t e = findCssPreludeEnd(css, i);
        if (e == std::string::npos) { out.append(css, i, std::string::npos); break; }
        if (css[e] != '{') { out.append(css, i, e + 1 - i); i = e + 1; continue; }
        size_t close = findMatchingCssBrace(css, e);
        if (close == std::string::npos) { out.append(css, i, std::string::npos); break; }
        std::string prelude = css.substr(i, e - i);
        std::string body = css.substr(e + 1, close - e - 1);
        if (!prelude.empty() && prelude[0] == '@') {
            std::string lp = toLowerASCII(prelude);
            if (lp.rfind("@media", 0) == 0 || lp.rfind("@supports", 0) == 0 ||
                lp.rfind("@container", 0) == 0 || lp.rfind("@document", 0) == 0 || lp.rfind("@scope", 0) == 0) {
                out += prelude + "{" + boostCssRules(body, boost, depth + 1) + "}";
            } else {
                out.append(css, i, close + 1 - i);
            }
        } else {
            out += boostCssSelectorList(prelude, boost) + "{" + body + "}";
        }
        i = close + 1;
    }
    return out;
}

struct CssLayerNode {
    std::string name;
    std::string css;
    std::vector<std::unique_ptr<CssLayerNode>> kids;
};

static CssLayerNode* cssLayerChild(CssLayerNode* n, const std::string& name) {
    for (auto& k : n->kids) {
        if (k->name == name) return k.get();
    }
    n->kids.push_back(std::make_unique<CssLayerNode>());
    n->kids.back()->name = name;
    return n->kids.back().get();
}

static CssLayerNode* cssLayerPath(CssLayerNode* n, const std::string& dotted) {
    CssLayerNode* cur = n;
    size_t p = 0;
    while (p <= dotted.size()) {
        size_t dot = dotted.find('.', p);
        std::string seg = trimASCII(dotted.substr(p, dot == std::string::npos ? std::string::npos : dot - p));
        if (!seg.empty()) cur = cssLayerChild(cur, seg);
        if (dot == std::string::npos) break;
        p = dot + 1;
    }
    return cur;
}

static void collectCssLayerRules(const std::string& css, CssLayerNode* node, std::string& head, int& anon, int depth) {
    size_t i = 0;
    while (i < css.size()) {
        i = skipCssWsAndComments(css, i);
        if (i >= css.size()) break;
        size_t e = findCssPreludeEnd(css, i);
        if (e == std::string::npos) { node->css.append(css, i, std::string::npos); break; }
        if (css[e] == '}') { i = e + 1; continue; }
        std::string prelude = trimASCII(css.substr(i, e - i));
        std::string lp = toLowerASCII(prelude);
        bool isLayer = (lp.rfind("@layer", 0) == 0 && (lp.size() == 6 || !std::isalnum(static_cast<unsigned char>(lp[6]))));
        if (css[e] == ';') {
            if (isLayer) {
                for (const auto& nm : splitCssTopLevelList(prelude.substr(6))) {
                    std::string t = trimASCII(nm);
                    if (!t.empty()) cssLayerPath(node, t);
                }
            } else if (depth == 0 && (lp.rfind("@import", 0) == 0 || lp.rfind("@charset", 0) == 0 ||
                                      lp.rfind("@namespace", 0) == 0)) {
                head += css.substr(i, e + 1 - i) + "\n";
            } else {
                node->css += css.substr(i, e + 1 - i) + "\n";
            }
            i = e + 1;
            continue;
        }
        size_t close = findMatchingCssBrace(css, e);
        if (close == std::string::npos) { node->css.append(css, i, std::string::npos); break; }
        if (isLayer && depth < 8) {
            std::string nm = trimASCII(prelude.substr(6));
            CssLayerNode* target = nm.empty() ? cssLayerChild(node, "\x01anon" + std::to_string(anon++))
                                              : cssLayerPath(node, nm);
            collectCssLayerRules(css.substr(e + 1, close - e - 1), target, head, anon, depth + 1);
        } else {
            node->css += css.substr(i, close + 1 - i) + "\n";
        }
        i = close + 1;
    }
}

static void emitCssLayerChunks(const CssLayerNode* n, std::vector<std::string>& chunks) {
    for (const auto& k : n->kids) emitCssLayerChunks(k.get(), chunks);
    chunks.push_back(n->css);
}

// Flatten @layer statements/blocks: layered rules are emitted first in layer declaration order (sub-layers
// before their parent's own rules) and unlayered rules last. Each later layer also receives a specificity
// boost so that, as the cascade requires, layer order beats selector specificity.
static std::string resolveCssCascadeLayers(const std::string& css) {
    std::string low = toLowerASCII(css);
    if (low.find("@layer") == std::string::npos) return css;
    CssLayerNode root;
    std::string head;
    int anon = 0;
    collectCssLayerRules(css, &root, head, anon, 0);
    std::vector<std::string> chunks;
    emitCssLayerChunks(&root, chunks);
    std::string out = head;
    int k = 0;
    for (const auto& c : chunks) {
        if (trimASCII(c).empty()) continue;
        out += boostCssRules(flattenCssNesting(c), std::min(k * 2, 24));
        out += "\n";
        ++k;
    }
    return out;
}

// Evaluate user-preference media features (prefers-color-scheme & friends) which litehtml does not know,
// replacing each `(feature: value)` with an always-true `(min-width: 0px)` or always-false `(max-width: 0px)`.
static std::string resolveUserPreferenceMediaFeatures(const std::string& text) {
    std::string low = toLowerASCII(text);
    if (low.find("prefers-") == std::string::npos && low.find("forced-colors") == std::string::npos &&
        low.find("hover") == std::string::npos && low.find("pointer") == std::string::npos) return text;
    struct Feat { const char* name; const char* matchVal; };
    const char* schemeVal = s_cssPrefersDark ? "dark" : "light";
    const Feat feats[] = {
        {"prefers-color-scheme", schemeVal},
        {"prefers-reduced-motion", "no-preference"},
        {"prefers-reduced-transparency", "no-preference"},
        {"prefers-reduced-data", "no-preference"},
        {"prefers-contrast", "no-preference"},
        {"forced-colors", "none"},
        {"any-hover", "hover"},
        {"hover", "hover"},
        {"any-pointer", "fine"},
        {"pointer", "fine"},
    };
    std::string out;
    out.reserve(text.size());
    size_t pos = 0;
    while (pos < text.size()) {
        size_t best = std::string::npos;
        const Feat* bf = nullptr;
        for (const auto& f : feats) {
            size_t p = low.find(f.name, pos);
            while (p != std::string::npos) {
                bool okL = (p == 0 || !(std::isalnum(static_cast<unsigned char>(low[p - 1])) || low[p - 1] == '-' || low[p - 1] == '_'));
                size_t pe = p + std::strlen(f.name);
                bool okR = (pe >= low.size() || !(std::isalnum(static_cast<unsigned char>(low[pe])) || low[pe] == '-' || low[pe] == '_'));
                if (okL && okR) break;
                p = low.find(f.name, p + 1);
            }
            if (p != std::string::npos && (best == std::string::npos || p < best)) { best = p; bf = &f; }
        }
        if (best == std::string::npos) { out.append(text, pos, std::string::npos); break; }
        size_t open = best;
        while (open > pos && std::isspace(static_cast<unsigned char>(text[open - 1]))) --open;
        size_t close = text.find(')', best);
        if (open == pos || text[open - 1] != '(' || close == std::string::npos) {
            out.append(text, pos, best + 1 - pos);
            pos = best + 1;
            continue;
        }
        --open;
        std::string inner = toLowerASCII(text.substr(best, close - best));
        size_t colon = inner.find(':');
        bool matches;
        if (colon == std::string::npos) {
            // Boolean context: true when the feature is not its "none"/"no-preference"/"light" default
            matches = (std::string(bf->name) == "prefers-color-scheme");
        } else {
            std::string v = trimASCII(inner.substr(colon + 1));
            matches = (v == bf->matchVal);
        }
        out.append(text, pos, open - pos);
        out += matches ? "(min-width: 0px)" : "(max-width: 0px)";
        pos = close + 1;
    }
    return out;
}

// Resolve light-dark(<light>, <dark>) against the current color-scheme preference
static std::string resolveCssLightDark(const std::string& css) {
    std::string low = toLowerASCII(css);
    if (low.find("light-dark(") == std::string::npos) return css;
    std::string cur = css;
    for (int guard = 0; guard < 4096; ++guard) {
        std::string lcur = toLowerASCII(cur);
        size_t p = lcur.find("light-dark(");
        if (p == std::string::npos) break;
        size_t argStart = p + 11;
        int depth = 1;
        size_t j = argStart;
        while (j < cur.size() && depth > 0) {
            if (cur[j] == '(') ++depth;
            else if (cur[j] == ')') --depth;
            ++j;
        }
        if (depth != 0) break;
        auto parts = splitCssTopLevelList(cur.substr(argStart, j - 1 - argStart));
        std::string pick = trimASCII(parts.size() >= 2 ? (s_cssPrefersDark ? parts[1] : parts[0]) : parts[0]);
        cur = cur.substr(0, p) + pick + cur.substr(j);
    }
    return cur;
}

// =========================================================================
// CSS Color Level 4: oklch() / oklab() / lab() / lch() and space-separated rgb() / hsl() -> legacy sRGB
// =========================================================================
bool parseCssColor4Number(const std::string& tokRaw, double pctScale, double& out, bool& isNone) {
    std::string t = toLowerASCII(trimASCII(tokRaw));
    isNone = (t == "none");
    if (isNone) { out = 0.0; return true; }
    if (t.empty()) return false;
    char* ep = nullptr;
    double v = std::strtod(t.c_str(), &ep);
    if (!ep || ep == t.c_str()) return false;
    std::string unit = trimASCII(std::string(ep));
    if (unit == "%") v = v / 100.0 * pctScale;
    else if (unit == "deg" || unit.empty()) {}
    else if (unit == "rad") v = v * 180.0 / 3.14159265358979323846;
    else if (unit == "grad") v = v * 0.9;
    else if (unit == "turn") v = v * 360.0;
    else return false;
    out = v;
    return true;
}

static double srgbGammaEncode(double c) {
    c = std::clamp(c, 0.0, 1.0);
    return (c <= 0.0031308) ? 12.92 * c : 1.055 * std::pow(c, 1.0 / 2.4) - 0.055;
}

static void hslToRgb01(double h, double s, double l, double& r, double& g, double& b) {
    h = std::fmod(std::fmod(h, 360.0) + 360.0, 360.0);
    s = std::clamp(s, 0.0, 1.0);
    l = std::clamp(l, 0.0, 1.0);
    auto f = [&](double n) {
        double k = std::fmod(n + h / 30.0, 12.0);
        double a = s * std::min(l, 1.0 - l);
        return l - a * std::max(-1.0, std::min({k - 3.0, 9.0 - k, 1.0}));
    };
    r = f(0.0); g = f(8.0); b = f(4.0);
}

static std::string formatCssRgb(double r01, double g01, double b01, double alpha) {
    int r = static_cast<int>(std::lround(std::clamp(r01, 0.0, 1.0) * 255.0));
    int g = static_cast<int>(std::lround(std::clamp(g01, 0.0, 1.0) * 255.0));
    int b = static_cast<int>(std::lround(std::clamp(b01, 0.0, 1.0) * 255.0));
    char buf[80];
    if (alpha >= 0.9995) std::snprintf(buf, sizeof(buf), "rgb(%d, %d, %d)", r, g, b);
    else std::snprintf(buf, sizeof(buf), "rgba(%d, %d, %d, %.3f)", r, g, b, std::clamp(alpha, 0.0, 1.0));
    return buf;
}

// Converts one CSS Color 4 function (lowercase name + raw argument text) to rgb()/rgba(); false = leave as is
static bool convertCssColor4Function(const std::string& fn, const std::string& args, std::string& out) {
    std::string la = toLowerASCII(args);
    if (la.find("var(") != std::string::npos) return false;
    // CSS Relative Color Syntax: rgb(from <color> r g b [/ a]) / hsl(from <color> h s l [/ a])
    std::string trimmedArgs = trimASCII(args);
    if (toLowerASCII(trimmedArgs).rfind("from ", 0) == 0 &&
        (fn == "rgb" || fn == "rgba" || fn == "hsl" || fn == "hsla")) {
        std::string rest = trimASCII(trimmedArgs.substr(5));
        // Extract base color token (handles function colors like rgb(...) / hsl(...) / oklch(...) as well as #hex / names)
        size_t p = 0;
        int pd = 0;
        while (p < rest.size() && (pd > 0 || !std::isspace(static_cast<unsigned char>(rest[p])))) {
            if (rest[p] == '(') ++pd;
            else if (rest[p] == ')' && pd > 0) --pd;
            ++p;
        }
        std::string baseColStr = rest.substr(0, p);
        std::string chansStr = trimASCII(rest.substr(p));
        std::string convBase;
        std::string lbase = toLowerASCII(baseColStr);
        size_t bp = lbase.find('(');
        if (bp != std::string::npos && baseColStr.back() == ')') {
            std::string bfn = lbase.substr(0, bp);
            if (convertCssColor4Function(bfn, baseColStr.substr(bp + 1, baseColStr.size() - bp - 2), convBase)) {
                baseColStr = convBase;
            }
        }
        svg::RGBA base{}, blk{0, 0, 0, 255, false, false, false, {}};
        if (!svg::parseSvgColor(baseColStr, base, blk) || base.none) return false;
        double br = base.r, bg = base.g, bb = base.b, ba = base.a / 255.0;
        double rr01 = br / 255.0, gg01 = bg / 255.0, bb01 = bb / 255.0;
        double mx = std::max({rr01, gg01, bb01}), mn = std::min({rr01, gg01, bb01});
        double dd = mx - mn;
        double bh = 0.0, bs = 0.0, bl = (mx + mn) * 50.0;
        if (dd > 1e-6) {
            bs = ((bl > 50.0) ? (dd / (2.0 - mx - mn)) : (dd / (mx + mn))) * 100.0;
            if (mx == rr01) bh = std::fmod((gg01 - bb01) / dd + 6.0, 6.0) * 60.0;
            else if (mx == gg01) bh = ((bb01 - rr01) / dd + 2.0) * 60.0;
            else bh = ((rr01 - gg01) / dd + 4.0) * 60.0;
        }
        std::string alphaExpr;
        int spD = 0;
        size_t slashPos = std::string::npos;
        for (size_t k = 0; k < chansStr.size(); ++k) {
            if (chansStr[k] == '(') ++spD;
            else if (chansStr[k] == ')' && spD > 0) --spD;
            else if (chansStr[k] == '/' && spD == 0) { slashPos = k; break; }
        }
        if (slashPos != std::string::npos) {
            alphaExpr = trimASCII(chansStr.substr(slashPos + 1));
            chansStr = trimASCII(chansStr.substr(0, slashPos));
        }
        std::vector<std::string> cToks;
        {
            size_t i = 0;
            while (i < chansStr.size()) {
                while (i < chansStr.size() && std::isspace(static_cast<unsigned char>(chansStr[i]))) ++i;
                if (i >= chansStr.size()) break;
                size_t st = i;
                int cd = 0;
                while (i < chansStr.size() && (cd > 0 || !std::isspace(static_cast<unsigned char>(chansStr[i])))) {
                    if (chansStr[i] == '(') ++cd;
                    else if (chansStr[i] == ')' && cd > 0) --cd;
                    ++i;
                }
                cToks.push_back(chansStr.substr(st, i - st));
            }
        }
        if (cToks.size() != 3) return false;
        auto evalRelChan = [&](const std::string& raw, bool isHsl, double pctScale) -> std::pair<bool, double> {
            std::string t = trimASCII(raw);
            if (toLowerASCII(t) == "none") return {true, 0.0};
            // Substitute single-letter channel names / alpha safely
            std::string sub;
            for (size_t i = 0; i < t.size(); ++i) {
                if (std::isalpha(static_cast<unsigned char>(t[i]))) {
                    size_t st = i;
                    while (i < t.size() && std::isalpha(static_cast<unsigned char>(t[i]))) ++i;
                    std::string id = toLowerASCII(t.substr(st, i - st));
                    --i;
                    if (id == "alpha") sub += std::to_string(ba);
                    else if (!isHsl && id == "r") sub += std::to_string(br);
                    else if (!isHsl && id == "g") sub += std::to_string(bg);
                    else if (!isHsl && id == "b") sub += std::to_string(bb);
                    else if (isHsl && id == "h") sub += std::to_string(bh);
                    else if (isHsl && id == "s") sub += std::to_string(bs);
                    else if (isHsl && id == "l") sub += std::to_string(bl);
                    else sub += id;
                } else {
                    sub.push_back(t[i]);
                }
            }
            std::string lsub = toLowerASCII(sub);
            if (lsub.rfind("calc(", 0) == 0 && sub.back() == ')') {
                CssMathVal mv;
                if (evalCssMathExpression(sub.substr(5, sub.size() - 6), 100.0, 100.0, true, mv) && mv.valid) {
                    return {true, mv.isPercent ? (mv.num / 100.0 * pctScale) : mv.num};
                }
                return {false, 0.0};
            }
            double v = 0.0;
            bool isNone = false;
            if (!parseCssColor4Number(sub, pctScale, v, isNone)) return {false, 0.0};
            return {true, v};
        };
        bool isHsl = (fn == "hsl" || fn == "hsla");
        double scales[3] = { isHsl ? 360.0 : 255.0, isHsl ? 100.0 : 255.0, isHsl ? 100.0 : 255.0 };
        double vals[3] = {};
        for (int i = 0; i < 3; ++i) {
            auto r0 = evalRelChan(cToks[static_cast<size_t>(i)], isHsl, scales[i]);
            if (!r0.first) return false;
            vals[i] = r0.second;
        }
        double outA = ba;
        if (!alphaExpr.empty()) {
            auto ra = evalRelChan(alphaExpr, isHsl, 1.0);
            if (!ra.first) return false;
            outA = std::clamp(ra.second, 0.0, 1.0);
        }
        double rOut = 0.0, gOut = 0.0, bOut = 0.0;
        if (isHsl) {
            hslToRgb01(vals[0], vals[1] / 100.0, vals[2] / 100.0, rOut, gOut, bOut);
        } else {
            rOut = vals[0] / 255.0; gOut = vals[1] / 255.0; bOut = vals[2] / 255.0;
        }
        out = formatCssRgb(rOut, gOut, bOut, outA);
        return true;
    }
    if (la.find("calc(") != std::string::npos || la.find("from ") != std::string::npos) return false;
    const bool legacyRgbHsl = (fn == "rgb" || fn == "rgba" || fn == "hsl" || fn == "hsla");
    if (legacyRgbHsl && args.find(',') != std::string::npos && args.find('/') == std::string::npos) return false;
    std::string chan = args, alphaTok;
    size_t slash = args.find('/');
    if (slash != std::string::npos) { chan = args.substr(0, slash); alphaTok = args.substr(slash + 1); }
    for (char& c : chan) if (c == ',') c = ' ';
    std::vector<std::string> toks;
    {
        std::istringstream iss(chan);
        std::string w;
        while (iss >> w) toks.push_back(w);
    }
    if (legacyRgbHsl && toks.size() == 4 && alphaTok.empty()) { alphaTok = toks[3]; toks.pop_back(); }
    if (toks.size() != 3) return false;
    double alpha = 1.0;
    if (!trimASCII(alphaTok).empty()) {
        bool none = false;
        if (!parseCssColor4Number(alphaTok, 1.0, alpha, none)) return false;
        if (none) alpha = 0.0;
    }
    double c[3];
    bool none[3];
    double r = 0, g = 0, b = 0;
    if (fn == "rgb" || fn == "rgba") {
        for (int i = 0; i < 3; ++i) if (!parseCssColor4Number(toks[i], 255.0, c[i], none[i])) return false;
        r = c[0] / 255.0; g = c[1] / 255.0; b = c[2] / 255.0;
    } else if (fn == "hsl" || fn == "hsla") {
        if (!parseCssColor4Number(toks[0], 360.0, c[0], none[0])) return false;
        for (int i = 1; i < 3; ++i) {
            if (!parseCssColor4Number(toks[i], 100.0, c[i], none[i])) return false;
            c[i] /= 100.0;
        }
        hslToRgb01(c[0], c[1], c[2], r, g, b);
    } else if (fn == "oklab" || fn == "oklch") {
        if (!parseCssColor4Number(toks[0], 1.0, c[0], none[0])) return false;
        if (!parseCssColor4Number(toks[1], 0.4, c[1], none[1])) return false;
        if (!parseCssColor4Number(toks[2], fn == "oklab" ? 0.4 : 360.0, c[2], none[2])) return false;
        double L = c[0], A = c[1], B = c[2];
        if (fn == "oklch") {
            double hr = c[2] * 3.14159265358979323846 / 180.0;
            A = c[1] * std::cos(hr);
            B = c[1] * std::sin(hr);
        }
        double l_ = L + 0.3963377774 * A + 0.2158037573 * B;
        double m_ = L - 0.1055613458 * A - 0.0638541728 * B;
        double s_ = L - 0.0894841775 * A - 1.2914855480 * B;
        double l3 = l_ * l_ * l_, m3 = m_ * m_ * m_, s3 = s_ * s_ * s_;
        r = srgbGammaEncode(4.0767416621 * l3 - 3.3077115913 * m3 + 0.2309699292 * s3);
        g = srgbGammaEncode(-1.2684380046 * l3 + 2.6097574011 * m3 - 0.3413193965 * s3);
        b = srgbGammaEncode(-0.0041960863 * l3 - 0.7034186147 * m3 + 1.7076147010 * s3);
    } else if (fn == "lab" || fn == "lch") {
        if (!parseCssColor4Number(toks[0], 100.0, c[0], none[0])) return false;
        if (!parseCssColor4Number(toks[1], fn == "lab" ? 125.0 : 150.0, c[1], none[1])) return false;
        if (!parseCssColor4Number(toks[2], fn == "lab" ? 125.0 : 360.0, c[2], none[2])) return false;
        double L = c[0], A = c[1], B = c[2];
        if (fn == "lch") {
            double hr = c[2] * 3.14159265358979323846 / 180.0;
            A = c[1] * std::cos(hr);
            B = c[1] * std::sin(hr);
        }
        const double kappa = 24389.0 / 27.0, eps = 216.0 / 24389.0;
        double fy = (L + 16.0) / 116.0, fx = fy + A / 500.0, fz = fy - B / 200.0;
        auto finv = [&](double t) { double t3 = t * t * t; return (t3 > eps) ? t3 : (116.0 * t - 16.0) / kappa; };
        double X = 0.96422 * finv(fx);
        double Y = (L > kappa * eps) ? fy * fy * fy : L / kappa;
        double Z = 0.82521 * finv(fz);
        double X65 = 0.9554734527042182 * X - 0.023098536874261423 * Y + 0.0632593086610217 * Z;
        double Y65 = -0.028369706963208136 * X + 1.0099954580058226 * Y + 0.021041398966943008 * Z;
        double Z65 = 0.012314001688319899 * X - 0.020507696433477912 * Y + 1.3303659366080753 * Z;
        r = srgbGammaEncode(3.2409699419045226 * X65 - 1.537383177570094 * Y65 - 0.4986107602930034 * Z65);
        g = srgbGammaEncode(-0.9692436362808796 * X65 + 1.8759675015077202 * Y65 + 0.04155505740717559 * Z65);
        b = srgbGammaEncode(0.05563007969699366 * X65 - 0.20397695888897652 * Y65 + 1.0569715142428786 * Z65);
    } else {
        return false;
    }
    out = formatCssRgb(r, g, b, alpha);
    return true;
}

static std::string resolveCssColor4(const std::string& css) {
    std::string low = toLowerASCII(css);
    if (low.find("oklch(") == std::string::npos && low.find("oklab(") == std::string::npos &&
        low.find("lab(") == std::string::npos && low.find("lch(") == std::string::npos &&
        low.find("rgb") == std::string::npos && low.find("hsl") == std::string::npos) {
        return css;
    }
    static const char* kFns[] = {"oklch", "oklab", "lab", "lch", "rgba", "rgb", "hsla", "hsl"};
    std::string out;
    out.reserve(css.size());
    size_t pos = 0;
    while (pos < css.size()) {
        size_t best = std::string::npos;
        std::string bestFn;
        for (const char* f : kFns) {
            std::string needle = std::string(f) + "(";
            size_t p = low.find(needle, pos);
            while (p != std::string::npos && p > 0 &&
                   (std::isalnum(static_cast<unsigned char>(low[p - 1])) || low[p - 1] == '-' || low[p - 1] == '_')) {
                p = low.find(needle, p + 1);
            }
            if (p != std::string::npos && (best == std::string::npos || p < best)) { best = p; bestFn = f; }
        }
        if (best == std::string::npos) { out.append(css, pos, std::string::npos); break; }
        size_t argStart = best + bestFn.size() + 1;
        int depth = 1;
        size_t j = argStart;
        while (j < css.size() && depth > 0) {
            if (css[j] == '(') ++depth;
            else if (css[j] == ')') --depth;
            if (depth > 0) ++j;
        }
        if (j >= css.size()) { out.append(css, pos, std::string::npos); break; }
        std::string conv;
        out.append(css, pos, best - pos);
        if (convertCssColor4Function(bestFn, css.substr(argStart, j - argStart), conv)) out += conv;
        else out.append(css, best, j + 1 - best);
        pos = j + 1;
    }
    return out;
}

// =========================================================================
// CSS border-image: the preprocessor registers (source, slice) specs and marks the element's border color
// with a sentinel rgba(253, 1, N, 0.996); draw_borders paints the 9-slice image/gradient into the ring.
// =========================================================================
struct CssBorderImageRegistry {
    sync::mutex mu;
    std::vector<std::string> specs;
};
static CssBorderImageRegistry& cssBorderImageRegistry() {
    static CssBorderImageRegistry r;
    return r;
}
static int registerCssBorderImage(const std::string& spec) {
    auto& r = cssBorderImageRegistry();
    sync::lock_guard<sync::mutex> lk(r.mu);
    for (size_t i = 0; i < r.specs.size(); ++i) if (r.specs[i] == spec) return static_cast<int>(i);
    if (r.specs.size() >= 256) return -1;
    r.specs.push_back(spec);
    return static_cast<int>(r.specs.size()) - 1;
}
std::string lookupCssBorderImage(int idx) {
    auto& r = cssBorderImageRegistry();
    sync::lock_guard<sync::mutex> lk(r.mu);
    return (idx >= 0 && idx < static_cast<int>(r.specs.size())) ? r.specs[static_cast<size_t>(idx)] : std::string();
}

// Splits a border-image shorthand into "<source>\x01<slice tokens>" (empty when unsupported / none)
static std::string parseCssBorderImageShorthand(const std::string& value, std::string& sliceOut) {
    std::string source;
    std::string slice;
    size_t i = 0;
    bool afterSlash = false;
    while (i < value.size()) {
        while (i < value.size() && std::isspace(static_cast<unsigned char>(value[i]))) ++i;
        if (i >= value.size()) break;
        size_t st = i;
        int depth = 0;
        while (i < value.size() && (depth > 0 || !std::isspace(static_cast<unsigned char>(value[i])))) {
            if (value[i] == '(') ++depth;
            else if (value[i] == ')') --depth;
            ++i;
        }
        std::string tok = value.substr(st, i - st);
        std::string lt = toLowerASCII(tok);
        if (lt.find('(') != std::string::npos) { source = tok; continue; }
        if (lt == "/") { afterSlash = true; continue; }
        if (lt == "fill") { slice += " fill"; continue; }
        if (afterSlash || lt == "stretch" || lt == "repeat" || lt == "round" || lt == "space" || lt == "none") continue;
        if (!lt.empty() && (std::isdigit(static_cast<unsigned char>(lt[0])) || lt[0] == '.')) {
            size_t sl = lt.find('/');
            if (sl != std::string::npos) { slice += " " + lt.substr(0, sl); afterSlash = true; continue; }
            slice += " " + lt;
        }
    }
    sliceOut = trimASCII(slice);
    return source;
}

// =========================================================================
// Modern CSS typography rewrites: writing-mode, string list markers & text-underline-offset (encoded for
// the font layer). Multi-column layout (column-count/-width/-gap/-rule/-span) is native in litehtml.
// =========================================================================
static std::vector<std::string> splitCssDeclarations(const std::string& body) {
    std::vector<std::string> out;
    int paren = 0;
    bool inStr = false;
    char q = 0;
    size_t start = 0;
    for (size_t i = 0; i < body.size(); ++i) {
        char ch = body[i];
        if (inStr) {
            if (ch == '\\' && i + 1 < body.size()) { ++i; continue; }
            if (ch == q) inStr = false;
            continue;
        }
        if (ch == '"' || ch == '\'') { inStr = true; q = ch; }
        else if (ch == '(') ++paren;
        else if (ch == ')' && paren > 0) --paren;
        else if (ch == ';' && paren == 0) { out.push_back(body.substr(start, i - start)); start = i + 1; }
    }
    if (start < body.size()) out.push_back(body.substr(start));
    return out;
}

static std::string cssListMarkerSelector(const std::string& selectorList) {
    std::string out;
    for (const auto& part : splitCssTopLevelList(selectorList)) {
        std::string sel = trimASCII(part);
        if (sel.empty()) continue;
        size_t lastSp = sel.find_last_of(" >+~");
        std::string lastComp = toLowerASCII(lastSp == std::string::npos ? sel : sel.substr(lastSp + 1));
        bool targetsLi = (lastComp.rfind("li", 0) == 0 &&
                          (lastComp.size() == 2 || !std::isalnum(static_cast<unsigned char>(lastComp[2]))));
        if (!out.empty()) out += ", ";
        out += targetsLi ? (sel + "::before") : (sel + " > li::before");
    }
    return out;
}

// Rewrites one declaration block. `selector` (may be null for inline styles) is used to emit extra rules
// (string list markers) into `extraRules`.
static std::string rewriteModernLayoutDecls(const std::string& body, const std::string* selector, std::string& extraRules) {
    std::string low = toLowerASCII(body);
    if (low.find("writing-mode") == std::string::npos &&
        low.find("underline-offset") == std::string::npos && low.find("list-style") == std::string::npos &&
        low.find("text-orientation") == std::string::npos && low.find("border-image") == std::string::npos) {
        return body;
    }
    std::vector<std::string> decls = splitCssDeclarations(body);
    std::string out;
    bool changed = false;
    std::string biSource, biSlice;
    for (const auto& d : decls) {
        size_t colon = d.find(':');
        if (colon == std::string::npos) { if (!trimASCII(d).empty()) out += d + ";"; continue; }
        std::string name = toLowerASCII(trimASCII(d.substr(0, colon)));
        std::string value = trimASCII(d.substr(colon + 1));
        std::string lval = toLowerASCII(value);
        std::string important;
        size_t imp = lval.find("!important");
        if (imp != std::string::npos) { important = " !important"; value = trimASCII(value.substr(0, imp)); lval = toLowerASCII(value); }
        if (name == "writing-mode" || name == "-webkit-writing-mode" || name == "-ms-writing-mode") {
            changed = true;
            if (lval.rfind("vertical", 0) == 0 || lval.rfind("sideways", 0) == 0 || lval.rfind("tb", 0) == 0) {
                // Upright vertical text: one glyph per line box, stacked top-to-bottom
                out += "width:1.3em" + important + ";word-break:break-all;overflow-wrap:anywhere;"
                       "text-align:center;line-height:1.2;white-space:normal;";
            }
            continue;
        }
        if (name == "text-orientation" || name == "-webkit-text-orientation") { changed = true; continue; }
        if (name == "border-image" || name == "-webkit-border-image" || name == "-moz-border-image" || name == "-o-border-image") {
            changed = true;
            std::string sl;
            std::string src = parseCssBorderImageShorthand(value, sl);
            if (!src.empty()) biSource = src;
            if (!sl.empty()) biSlice = sl;
            continue;
        }
        if (name == "border-image-source") { changed = true; if (lval != "none") biSource = value; continue; }
        if (name == "border-image-slice") { changed = true; biSlice = lval; continue; }
        if (name == "border-image-width" || name == "border-image-outset" || name == "border-image-repeat") { changed = true; continue; }
        if (name == "text-underline-offset") {
            changed = true;
            char* ep = nullptr;
            double v = std::strtod(lval.c_str(), &ep);
            if (ep && ep != lval.c_str()) {
                std::string unit = trimASCII(std::string(ep));
                int g = 77, r;
                if (unit == "em") { g = 78; r = static_cast<int>(std::lround(v * 10.0)) + 64; }
                else r = static_cast<int>(std::lround(v)) + 64;
                char buf[64];
                std::snprintf(buf, sizeof(buf), "text-emphasis-color:rgb(%d,%d,87);", std::clamp(r, 0, 255), g);
                out += buf;
            }
            continue;
        }
        if ((name == "list-style-type" || name == "list-style") && (lval.find('"') != std::string::npos || lval.find('\'') != std::string::npos)) {
            changed = true;
            size_t q0 = value.find_first_of("\"'");
            size_t q1 = (q0 == std::string::npos) ? std::string::npos : value.find(value[q0], q0 + 1);
            out += "list-style-type:none" + important + ";";
            if (name == "list-style") {
                if (lval.find("inside") != std::string::npos) out += "list-style-position:inside;";
            }
            if (selector && q1 != std::string::npos) {
                extraRules += cssListMarkerSelector(*selector) + "{content:" + value.substr(q0, q1 - q0 + 1) + ";}";
            }
            continue;
        }
        out += d + ";";
    }
    if (!changed) return body;
    if (!biSource.empty()) {
        int idx = registerCssBorderImage(biSource + "\x01" + biSlice);
        if (idx >= 0) {
            char buf[64];
            std::snprintf(buf, sizeof(buf), "border-color:rgba(253, 1, %d, 0.996);", idx);
            out += buf;
        }
    }
    return out;
}

static std::string rewriteModernLayoutRules(const std::string& css, int depth = 0) {
    if (depth > 8) return css;
    std::string out;
    out.reserve(css.size() + 64);
    size_t i = 0;
    while (i < css.size()) {
        size_t s = skipCssWsAndComments(css, i);
        out.append(css, i, s - i);
        i = s;
        if (i >= css.size()) break;
        size_t e = findCssPreludeEnd(css, i);
        if (e == std::string::npos) { out.append(css, i, std::string::npos); break; }
        if (css[e] != '{') { out.append(css, i, e + 1 - i); i = e + 1; continue; }
        size_t close = findMatchingCssBrace(css, e);
        if (close == std::string::npos) { out.append(css, i, std::string::npos); break; }
        std::string prelude = css.substr(i, e - i);
        std::string body = css.substr(e + 1, close - e - 1);
        if (!prelude.empty() && prelude[0] == '@') {
            std::string lp = toLowerASCII(prelude);
            if (lp.rfind("@media", 0) == 0 || lp.rfind("@supports", 0) == 0 || lp.rfind("@container", 0) == 0 ||
                lp.rfind("@layer", 0) == 0 || lp.rfind("@document", 0) == 0) {
                out += prelude + "{" + rewriteModernLayoutRules(body, depth + 1) + "}";
            } else {
                out.append(css, i, close + 1 - i);
            }
        } else {
            std::string extra;
            std::string trimmedSel = trimASCII(prelude);
            out += prelude + "{" + rewriteModernLayoutDecls(body, &trimmedSel, extra) + "}";
            out += extra;
        }
        i = close + 1;
    }
    return out;
}

static std::string rewriteModernLayoutCss(const std::string& css) {
    std::string low = toLowerASCII(css);
    if (low.find("writing-mode") == std::string::npos && low.find("border-image") == std::string::npos &&
        low.find("underline-offset") == std::string::npos && low.find("list-style") == std::string::npos &&
        low.find("text-orientation") == std::string::npos) {
        return css;
    }
    if (css.find('{') == std::string::npos) {
        std::string extra;
        return rewriteModernLayoutDecls(css, nullptr, extra);
    }
    return rewriteModernLayoutRules(css);
}

// Parse CSS `@property --name { ... initial-value: ... }` blocks, emit lowest-priority `:root`
// defaults so unset `var(--name)` resolves cleanly, and strip `@property` blocks for litehtml.
static std::string resolveCssAtProperty(const std::string& css) {
    std::string lcss = toLowerASCII(css);
    if (lcss.find("@property") == std::string::npos) return css;
    std::string out;
    out.reserve(css.size());
    std::string rootDefaults;
    size_t i = 0;
    while (i < css.size()) {
        size_t pos = lcss.find("@property", i);
        if (pos == std::string::npos) {
            out.append(css, i, css.size() - i);
            break;
        }
        out.append(css, i, pos - i);
        size_t nameStart = pos + 9;
        while (nameStart < css.size() && std::isspace(static_cast<unsigned char>(css[nameStart]))) ++nameStart;
        size_t brace = css.find('{', nameStart);
        if (brace == std::string::npos) {
            out.append(css, pos, css.size() - pos);
            break;
        }
        size_t close = findMatchingCssBrace(css, brace);
        if (close == std::string::npos) {
            out.append(css, pos, css.size() - pos);
            break;
        }
        std::string propName = trimASCII(css.substr(nameStart, brace - nameStart));
        std::string body = css.substr(brace + 1, close - brace - 1);
        if (propName.rfind("--", 0) == 0) {
            std::vector<std::string> decls = splitCssDeclarations(body);
            for (const auto& d : decls) {
                size_t col = d.find(':');
                if (col == std::string::npos) continue;
                std::string k = toLowerASCII(trimASCII(d.substr(0, col)));
                if (k == "initial-value") {
                    std::string v = trimASCII(d.substr(col + 1));
                    if (!v.empty()) {
                        rootDefaults += propName + ":" + v + ";";
                    }
                }
            }
        }
        i = close + 1;
    }
    if (!rootDefaults.empty()) {
        return ":root{" + rootDefaults + "}\n" + out;
    }
    return out;
}

// Resolve @supports, CSS Nesting, :is()/:where(), logical properties, color-mix(), @media calc(...), CSS Generated Content alt-text, min()/max()/clamp(), letter-spacing, small-caps, and place-*!
std::string preprocessCssForLitehtml(const std::string& rawCss, int viewportW, int viewportH) {
    double vw = static_cast<double>(std::max(160, viewportW));
    double vh = static_cast<double>(std::max(120, viewportH));
    std::string css = resolveCssAtProperty(rawCss);
    css = resolveCssSupportsRules(css);
    css = resolveUserPreferenceMediaFeatures(css);
    css = resolveCssCascadeLayers(css);
    css = resolveCssLightDark(css);
    css = resolveCssColor4(css);
    css = flattenCssNesting(css);
    css = rewriteModernLayoutCss(css);
    css = expandCssIsWhereSelectors(css);
    css = expandCssLogicalProperties(css);
    css = resolveCssColorMix(css);
    // Normalize CSS dynamic/small/large viewport units (dvh/svh/lvh -> vh, dvw/svw/lvw -> vw)
    {
        std::string lc = toLowerASCII(css);
        if (lc.find("dvh") != std::string::npos || lc.find("svh") != std::string::npos || lc.find("lvh") != std::string::npos ||
            lc.find("dvw") != std::string::npos || lc.find("svw") != std::string::npos || lc.find("lvw") != std::string::npos) {
            std::string nc;
            nc.reserve(css.size());
            for (size_t i = 0; i < css.size(); ++i) {
                if (i + 3 <= css.size() && i > 0 &&
                    (std::isdigit(static_cast<unsigned char>(css[i - 1])) || css[i - 1] == '.')) {
                    char c0 = static_cast<char>(std::tolower(static_cast<unsigned char>(css[i])));
                    char c1 = static_cast<char>(std::tolower(static_cast<unsigned char>(css[i + 1])));
                    char c2 = static_cast<char>(std::tolower(static_cast<unsigned char>(css[i + 2])));
                    bool endOk = (i + 3 == css.size()) || !(std::isalnum(static_cast<unsigned char>(css[i + 3])) || css[i + 3] == '-' || css[i + 3] == '_');
                    if (endOk && (c0 == 'd' || c0 == 's' || c0 == 'l') && c1 == 'v' && (c2 == 'h' || c2 == 'w')) {
                        nc.push_back('v');
                        nc.push_back(c2);
                        i += 2;
                        continue;
                    }
                }
                nc.push_back(css[i]);
            }
            css = std::move(nc);
        }
    }
    css = stripCssContentAltText(css);
    css = resolveCssMathFunctions(css, vw, vh);
    css = rewriteCssFontVariantSmallCaps(css);
    css = rewriteCssAccentColor(css);
    css = rewriteCssLetterSpacing(css);
    css = rewriteCssWordSpacing(css);
    css = expandCssPlaceShorthands(css);
    if (toLowerASCII(css).find("break-spaces") != std::string::npos) {
        std::string l = toLowerASCII(css);
        size_t p = 0;
        while ((p = l.find("break-spaces", p)) != std::string::npos) {
            css.replace(p, 12, "pre-wrap");
            l.replace(p, 12, "pre-wrap");
            p += 8;
        }
    }
    if (css.find("calc(") == std::string::npos || css.find("@media") == std::string::npos) {
        return css;
    }
    std::string out;
    out.reserve(css.size());
    size_t pos = 0;
    while (pos < css.size()) {
        size_t mpos = css.find("@media", pos);
        if (mpos == std::string::npos) {
            out.append(css, pos, css.size() - pos);
            break;
        }
        out.append(css, pos, mpos - pos);
        size_t brace = css.find('{', mpos);
        if (brace == std::string::npos) {
            out.append(css, mpos, css.size() - mpos);
            break;
        }
        std::string hdr = css.substr(mpos, brace - mpos);
        std::string fixedHdr;
        size_t hi = 0;
        while (hi < hdr.size()) {
            size_t cpos = hdr.find("calc(", hi);
            if (cpos == std::string::npos) {
                fixedHdr.append(hdr, hi, hdr.size() - hi);
                break;
            }
            fixedHdr.append(hdr, hi, cpos - hi);
            int depth = 1;
            size_t j = cpos + 5;
            while (j < hdr.size() && depth > 0) {
                if (hdr[j] == '(') ++depth;
                else if (hdr[j] == ')') --depth;
                ++j;
            }
            if (depth != 0) {
                fixedHdr.append(hdr, cpos, hdr.size() - cpos);
                break;
            }
            std::string expr = trimASCII(hdr.substr(cpos + 5, j - (cpos + 5) - 1));
            float a = 0.0f, b = 0.0f;
            char unitA[8] = {}, op = 0, unitB[8] = {};
            if (std::sscanf(expr.c_str(), "%f%7[a-zA-Z] %c %f%7[a-zA-Z]", &a, unitA, &op, &b, unitB) == 5 &&
                (op == '+' || op == '-') && std::strcmp(unitA, unitB) == 0) {
                float res = (op == '+') ? (a + b) : (a - b);
                char numBuf[48];
                if (std::fabs(res - std::round(res)) < 0.001f) {
                    std::snprintf(numBuf, sizeof(numBuf), "%d%s", static_cast<int>(std::lround(res)), unitA);
                } else {
                    std::snprintf(numBuf, sizeof(numBuf), "%.3f%s", res, unitA);
                }
                fixedHdr += numBuf;
            } else {
                fixedHdr.append(hdr, cpos, j - cpos);
            }
            hi = j;
        }
        out += fixedHdr;
        out.push_back('{');
        pos = brace + 1;
    }
    return out;
}

std::string preprocessCssMediaCalc(const std::string& rawCss) {
    return preprocessCssForLitehtml(rawCss, 1024, 768);
}

// Quick scan (lowercase text): oklch/oklab/lab/lch or space-separated / slash-alpha rgb()/hsl()
static bool hasCssColor4Syntax(const std::string& low) {
    if (low.find("oklch(") != std::string::npos || low.find("oklab(") != std::string::npos) return true;
    for (const char* fn : {"rgb(", "rgba(", "hsl(", "hsla(", "lab(", "lch("}) {
        size_t p = 0;
        while ((p = low.find(fn, p)) != std::string::npos) {
            if (p > 0 && (std::isalnum(static_cast<unsigned char>(low[p - 1])) || low[p - 1] == '-')) { p += 3; continue; }
            size_t close = low.find(')', p);
            if (close == std::string::npos) break;
            std::string inner = low.substr(p, close - p);
            if (std::strcmp(fn, "lab(") == 0 || std::strcmp(fn, "lch(") == 0) return true;
            if (inner.find(',') == std::string::npos || inner.find('/') != std::string::npos) {
                if (inner.find("var(") == std::string::npos) return true;
            }
            p = close;
        }
    }
    return false;
}

// Preprocess <style> blocks and inline style="..." attributes against live viewport (vw, vh)
// Tiny selector matcher for pre-parse HTML transforms (`::first-letter`, `::backdrop`).
struct SimpleCssToken {
    std::string tag;
    std::string id;
    std::vector<std::string> classes;
    std::vector<std::pair<std::string, std::string>> attrs; // (name, value; empty value means presence-only)
};

static SimpleCssToken parseSimpleCssToken(const std::string& raw) {
    SimpleCssToken tok;
    std::string s = trimASCII(raw);
    size_t i = 0;
    if (i < s.size() && (std::isalpha(static_cast<unsigned char>(s[i])) || s[i] == '*')) {
        size_t st = i;
        while (i < s.size() && (std::isalnum(static_cast<unsigned char>(s[i])) || s[i] == '-' || s[i] == '_' || s[i] == '*')) ++i;
        tok.tag = toLowerASCII(s.substr(st, i - st));
    }
    while (i < s.size()) {
        if (s[i] == '#' || s[i] == '.') {
            char kind = s[i++];
            size_t st = i;
            while (i < s.size() && (std::isalnum(static_cast<unsigned char>(s[i])) || s[i] == '-' || s[i] == '_')) ++i;
            std::string name = s.substr(st, i - st);
            if (!name.empty()) {
                if (kind == '#') tok.id = name;
                else tok.classes.push_back(name);
            }
        } else if (s[i] == '[') {
            size_t cb = s.find(']', i + 1);
            if (cb == std::string::npos) break;
            std::string expr = trimASCII(s.substr(i + 1, cb - i - 1));
            size_t eq = expr.find('=');
            if (eq == std::string::npos) {
                std::string k = toLowerASCII(trimASCII(expr));
                if (!k.empty()) tok.attrs.push_back({k, ""});
            } else {
                std::string k = toLowerASCII(trimASCII(expr.substr(0, eq)));
                std::string v = trimASCII(expr.substr(eq + 1));
                if (v.size() >= 2 && ((v.front() == '"' && v.back() == '"') || (v.front() == '\'' && v.back() == '\''))) {
                    v = v.substr(1, v.size() - 2);
                }
                if (!k.empty()) tok.attrs.push_back({k, v});
            }
            i = cb + 1;
        } else if (s[i] == ':') {
            // Skip pseudo-class tokens like :hover / :open (not matched statically except ignored)
            ++i;
            if (i < s.size() && s[i] == ':') ++i;
            while (i < s.size() && (std::isalnum(static_cast<unsigned char>(s[i])) || s[i] == '-' || s[i] == '_')) ++i;
            if (i < s.size() && s[i] == '(') {
                int d = 1;
                ++i;
                while (i < s.size() && d > 0) {
                    if (s[i] == '(') ++d;
                    else if (s[i] == ')') --d;
                    ++i;
                }
            }
        } else {
            ++i;
        }
    }
    return tok;
}

static bool hasClassInAttr(const std::string& clsAttr, const std::string& want) {
    size_t i = 0;
    while (i < clsAttr.size()) {
        while (i < clsAttr.size() && std::isspace(static_cast<unsigned char>(clsAttr[i]))) ++i;
        size_t st = i;
        while (i < clsAttr.size() && !std::isspace(static_cast<unsigned char>(clsAttr[i]))) ++i;
        if (i > st && clsAttr.compare(st, i - st, want) == 0) return true;
    }
    return false;
}

struct HtmlTagFrame {
    std::string tag;
    std::string id;
    std::string cls;
    svg::SvgAttrMap attrs;
    bool skipFirstLetter = false;
    bool wrappedFirstLetter = false;
    bool wantFirstLetter = false;
};

static bool matchSimpleSelectorOnStack(const std::string& selRaw, const std::vector<HtmlTagFrame>& stack) {
    if (stack.empty()) return false;
    std::string sel = trimASCII(selRaw);
    if (sel.empty()) return false;
    // Split into combinator tokens (supports descendant whitespace and `>` child combinator)
    std::vector<std::pair<std::string, bool>> parts; // (compound, directFromPrev)
    bool nextDirect = false;
    size_t i = 0;
    while (i < sel.size()) {
        while (i < sel.size() && std::isspace(static_cast<unsigned char>(sel[i]))) ++i;
        if (i >= sel.size()) break;
        if (sel[i] == '>') { nextDirect = true; ++i; continue; }
        size_t st = i;
        bool inBr = false;
        while (i < sel.size() && (inBr || (!std::isspace(static_cast<unsigned char>(sel[i])) && sel[i] != '>'))) {
            if (sel[i] == '[') inBr = true;
            else if (sel[i] == ']') inBr = false;
            ++i;
        }
        parts.push_back({sel.substr(st, i - st), nextDirect});
        nextDirect = false;
    }
    if (parts.empty()) return false;
    auto matchesFrame = [](const SimpleCssToken& tok, const HtmlTagFrame& f) -> bool {
        if (!tok.tag.empty() && tok.tag != "*" && tok.tag != f.tag) return false;
        if (!tok.id.empty() && tok.id != f.id) return false;
        for (const auto& c : tok.classes) {
            if (!hasClassInAttr(f.cls, c)) return false;
        }
        for (const auto& av : tok.attrs) {
            std::string actual = f.attrs.get(av.first.c_str());
            if (av.first == "type" && f.tag == "input" && !f.attrs.has("type")) actual = "text";
            if (av.second.empty()) {
                if (!f.attrs.has(av.first.c_str())) return false;
            } else if (av.first == "type") {
                if (toLowerASCII(actual) != toLowerASCII(av.second)) return false;
            } else if (actual != av.second) {
                return false;
            }
        }
        return true;
    };
    int si = static_cast<int>(stack.size()) - 1;
    if (!matchesFrame(parseSimpleCssToken(parts.back().first), stack[static_cast<size_t>(si)])) return false;
    for (int pi = static_cast<int>(parts.size()) - 2; pi >= 0; --pi) {
        bool direct = parts[static_cast<size_t>(pi + 1)].second;
        SimpleCssToken tok = parseSimpleCssToken(parts[static_cast<size_t>(pi)].first);
        if (direct) {
            --si;
            if (si < 0 || !matchesFrame(tok, stack[static_cast<size_t>(si)])) return false;
        } else {
            bool found = false;
            while (--si >= 0) {
                if (matchesFrame(tok, stack[static_cast<size_t>(si)])) { found = true; break; }
            }
            if (!found) return false;
        }
    }
    return true;
}

bool parseCssBackdropRgba(const std::string& valRaw, uint8_t& r, uint8_t& g, uint8_t& b, uint8_t& a) {
    std::string v = toLowerASCII(trimASCII(valRaw));
    if (v.empty() || v == "none") return false;
    if (v == "transparent") { r = 0; g = 0; b = 0; a = 0; return true; }
    if (v == "black") { r = 0; g = 0; b = 0; a = 255; return true; }
    if (v == "white") { r = 255; g = 255; b = 255; a = 255; return true; }
    if (v[0] == '#') {
        auto hexVal = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
            return -1;
        };
        if (v.size() == 4 || v.size() == 5) {
            int hr = hexVal(v[1]), hg = hexVal(v[2]), hb = hexVal(v[3]);
            int ha = (v.size() == 5) ? hexVal(v[4]) : 15;
            if (hr < 0 || hg < 0 || hb < 0 || ha < 0) return false;
            r = static_cast<uint8_t>(hr * 17);
            g = static_cast<uint8_t>(hg * 17);
            b = static_cast<uint8_t>(hb * 17);
            a = static_cast<uint8_t>(ha * 17);
            return true;
        }
        if (v.size() == 7 || v.size() == 9) {
            int d[8];
            for (size_t i = 1; i < v.size(); ++i) {
                d[i - 1] = hexVal(v[i]);
                if (d[i - 1] < 0) return false;
            }
            r = static_cast<uint8_t>(d[0] * 16 + d[1]);
            g = static_cast<uint8_t>(d[2] * 16 + d[3]);
            b = static_cast<uint8_t>(d[4] * 16 + d[5]);
            a = (v.size() == 9) ? static_cast<uint8_t>(d[6] * 16 + d[7]) : 255;
            return true;
        }
    }
    if (v.rfind("rgba(", 0) == 0 || v.rfind("rgb(", 0) == 0) {
        size_t lp = v.find('(');
        size_t rp = v.find(')', lp + 1);
        if (rp == std::string::npos) return false;
        std::string inside = v.substr(lp + 1, rp - lp - 1);
        std::replace(inside.begin(), inside.end(), '/', ' ');
        std::replace(inside.begin(), inside.end(), ',', ' ');
        std::vector<std::string> toks;
        size_t i = 0;
        while (i < inside.size()) {
            while (i < inside.size() && std::isspace(static_cast<unsigned char>(inside[i]))) ++i;
            size_t st = i;
            while (i < inside.size() && !std::isspace(static_cast<unsigned char>(inside[i]))) ++i;
            if (i > st) toks.push_back(inside.substr(st, i - st));
        }
        if (toks.size() < 3) return false;
        auto parseChan = [](const std::string& t, double scale) -> double {
            double x = std::strtod(t.c_str(), nullptr);
            if (!t.empty() && t.back() == '%') return x * scale / 100.0;
            return x;
        };
        r = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(parseChan(toks[0], 255.0))), 0, 255));
        g = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(parseChan(toks[1], 255.0))), 0, 255));
        b = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(parseChan(toks[2], 255.0))), 0, 255));
        if (toks.size() >= 4) {
            double af = parseChan(toks[3], 1.0);
            a = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(af * 255.0)), 0, 255));
        } else {
            a = 255;
        }
        return true;
    }
    return false;
}

static bool isVoidHtmlTag(const std::string& tag) {
    return tag == "area" || tag == "base" || tag == "br" || tag == "col" || tag == "embed" ||
           tag == "hr" || tag == "img" || tag == "input" || tag == "link" || tag == "meta" ||
           tag == "param" || tag == "source" || tag == "track" || tag == "wbr";
}

// Parse CSS length token (px / em / rem / pt) to integer pixels for scroll-margin-top / scroll-padding-top.
int parseCssScrollPx(const std::string& valRaw) {
    std::string v = toLowerASCII(trimASCII(valRaw));
    size_t imp = v.find("!important");
    if (imp != std::string::npos) v = trimASCII(v.substr(0, imp));
    if (v.empty() || v == "auto" || v == "none") return 0;
    char* ep = nullptr;
    double n = std::strtod(v.c_str(), &ep);
    if (!ep || ep == v.c_str()) return 0;
    std::string u = trimASCII(std::string(ep));
    if (u == "em" || u == "rem") n *= 16.0;
    else if (u == "pt") n *= (96.0 / 72.0);
    return std::max(0, static_cast<int>(std::lround(n)));
}

// Rewrites `SEL::first-letter` / `SEL:first-letter` rules into `SEL .__mw-fl` and wraps the
// first visible UTF-8 character/entity of each matching element in `<span class="__mw-fl">`.
// Also parses `SEL::backdrop` (`data-mw-backdrop`), `::selection` (`data-mw-sel-bg`/`-fg`),
// and `scroll-margin-top` / `scroll-padding-top` (`data-mw-scroll-mt`/`-pt`).
static std::string applyFirstLetterAndBackdropPseudos(const std::string& html) {
    std::string lhtml = toLowerASCII(html);
    bool hasFL = (lhtml.find("first-letter") != std::string::npos);
    bool hasBD = (lhtml.find("::backdrop") != std::string::npos);
    bool hasSEL = (lhtml.find("::selection") != std::string::npos);
    bool hasSM = (lhtml.find("scroll-margin-top") != std::string::npos ||
                  lhtml.find("scroll-padding-top") != std::string::npos ||
                  lhtml.find("scroll-behavior") != std::string::npos ||
                  lhtml.find("overscroll-behavior") != std::string::npos);
    if (!hasFL && !hasBD && !hasSEL && !hasSM) return html;

    std::vector<std::string> flSelectors;
    std::vector<std::pair<std::string, std::string>> bdRules;     // (baseSel, "r,g,b,a")
    std::vector<std::pair<std::string, std::string>> bdGradRules; // (baseSel, "L|angle|r,g,b,a@pos;...")
    std::vector<std::pair<std::string, int>> smRules;             // (baseSel, px)
    std::vector<std::pair<std::string, int>> spRules;             // (baseSel, px)
    std::string scrollBehaviorVal;
    std::string overscrollBehaviorVal;
    std::string selBgAttr, selFgAttr;

    auto encodeBackdropGradient = [](const std::string& val) -> std::string {
        std::string lv = toLowerASCII(val);
        size_t gp = lv.find("linear-gradient(");
        bool rad = false;
        if (gp == std::string::npos) {
            gp = lv.find("radial-gradient(");
            if (gp == std::string::npos) return {};
            rad = true;
        }
        gp += 16;
        int d = 1;
        size_t ge = gp;
        while (ge < val.size() && d > 0) {
            if (val[ge] == '(') ++d;
            else if (val[ge] == ')') --d;
            ++ge;
        }
        if (d != 0) return {};
        std::string inner = val.substr(gp, ge - gp - 1);
        auto parts = splitCssTopLevelList(inner);
        if (parts.empty()) return {};
        float angleDeg = rad ? 0.0f : 180.0f;
        size_t startIdx = 0;
        std::string p0 = toLowerASCII(trimASCII(parts[0]));
        if (!rad) {
            if (p0 == "to right") { angleDeg = 90.0f; startIdx = 1; }
            else if (p0 == "to left") { angleDeg = 270.0f; startIdx = 1; }
            else if (p0 == "to bottom") { angleDeg = 180.0f; startIdx = 1; }
            else if (p0 == "to top") { angleDeg = 0.0f; startIdx = 1; }
            else if (p0 == "to bottom right" || p0 == "to right bottom") { angleDeg = 135.0f; startIdx = 1; }
            else if (p0 == "to top right" || p0 == "to right top") { angleDeg = 45.0f; startIdx = 1; }
            else if (p0 == "to bottom left" || p0 == "to left bottom") { angleDeg = 225.0f; startIdx = 1; }
            else if (p0 == "to top left" || p0 == "to left top") { angleDeg = 315.0f; startIdx = 1; }
            else if (p0.size() > 3 && p0.compare(p0.size() - 3, 3, "deg") == 0) {
                angleDeg = std::strtof(p0.c_str(), nullptr);
                startIdx = 1;
            }
        } else if (p0.find("circle") != std::string::npos || p0.find("ellipse") != std::string::npos || p0.find("at ") != std::string::npos) {
            startIdx = 1;
        }
        struct Stop { uint8_t r, g, b, a; float pos; };
        std::vector<Stop> stops;
        for (size_t si = startIdx; si < parts.size(); ++si) {
            std::string tok = trimASCII(parts[si]);
            if (tok.empty()) continue;
            std::string colStr = tok;
            float posPct = -1.0f;
            int pd = 0;
            size_t spPos = std::string::npos;
            for (size_t k = 0; k < tok.size(); ++k) {
                if (tok[k] == '(') ++pd;
                else if (tok[k] == ')' && pd > 0) --pd;
                else if (std::isspace(static_cast<unsigned char>(tok[k])) && pd == 0) spPos = k;
            }
            if (spPos != std::string::npos) {
                std::string tail = trimASCII(tok.substr(spPos + 1));
                if (!tail.empty() && tail.back() == '%') {
                    posPct = std::clamp(std::strtof(tail.c_str(), nullptr) / 100.0f, 0.0f, 1.0f);
                    colStr = trimASCII(tok.substr(0, spPos));
                }
            }
            uint8_t r = 0, g = 0, b = 0, a = 255;
            if (parseCssBackdropRgba(colStr, r, g, b, a)) {
                stops.push_back({r, g, b, a, posPct});
            }
        }
        if (stops.size() < 2) return {};
        if (stops.front().pos < 0.0f) stops.front().pos = 0.0f;
        if (stops.back().pos < 0.0f) stops.back().pos = 1.0f;
        for (size_t si = 0; si < stops.size(); ++si) {
            if (stops[si].pos < 0.0f) {
                size_t j = si + 1;
                while (j < stops.size() && stops[j].pos < 0.0f) ++j;
                float pA = stops[si - 1].pos, pB = stops[j].pos;
                stops[si].pos = pA + (pB - pA) * (1.0f / static_cast<float>(j - (si - 1)));
            }
        }
        std::ostringstream oss;
        oss << (rad ? 'R' : 'L') << '|' << angleDeg << '|';
        for (size_t si = 0; si < stops.size(); ++si) {
            if (si > 0) oss << ';';
            oss << static_cast<int>(stops[si].r) << ',' << static_cast<int>(stops[si].g) << ','
                << static_cast<int>(stops[si].b) << ',' << static_cast<int>(stops[si].a)
                << '@' << stops[si].pos;
        }
        return oss.str();
    };

    auto rewriteStyleBlock = [&](const std::string& css) -> std::string {
        std::string out;
        out.reserve(css.size() + 32);
        size_t i = 0;
        while (i < css.size()) {
            size_t s = skipCssWsAndComments(css, i);
            out.append(css, i, s - i);
            i = s;
            if (i >= css.size()) break;
            size_t e = findCssPreludeEnd(css, i);
            if (e == std::string::npos) { out.append(css, i, std::string::npos); break; }
            if (css[e] != '{') { out.append(css, i, e + 1 - i); i = e + 1; continue; }
            size_t close = findMatchingCssBrace(css, e);
            if (close == std::string::npos) { out.append(css, i, std::string::npos); break; }
            std::string prelude = css.substr(i, e - i);
            std::string body = css.substr(e + 1, close - e - 1);
            std::string lp = toLowerASCII(prelude);
            if (!prelude.empty() && prelude[0] == '@') {
                // Keep at-rules intact (nested rules rarely define ::first-letter here)
                out.append(css, i, close + 1 - i);
                i = close + 1;
                continue;
            }
            bool touched = false;
            std::string newSel;
            std::vector<std::string> sels = splitCssTopLevelList(prelude);
            for (const auto& rawS : sels) {
                std::string st = trimASCII(rawS);
                std::string lst = toLowerASCII(st);
                size_t selPos = lst.find("::selection");
                if (selPos != std::string::npos) {
                    std::vector<std::string> decls = splitCssDeclarations(body);
                    for (const auto& d : decls) {
                        size_t col = d.find(':');
                        if (col == std::string::npos) continue;
                        std::string nm = toLowerASCII(trimASCII(d.substr(0, col)));
                        std::string val = trimASCII(d.substr(col + 1));
                        size_t imp = toLowerASCII(val).find("!important");
                        if (imp != std::string::npos) val = trimASCII(val.substr(0, imp));
                        uint8_t r = 0, g = 0, b = 0, a = 0;
                        if ((nm == "background" || nm == "background-color") && parseCssBackdropRgba(val, r, g, b, a)) {
                            char buf[48];
                            std::snprintf(buf, sizeof(buf), "%u,%u,%u,%u", r, g, b, a);
                            selBgAttr = buf;
                        } else if (nm == "color" && parseCssBackdropRgba(val, r, g, b, a)) {
                            char buf[48];
                            std::snprintf(buf, sizeof(buf), "%u,%u,%u,%u", r, g, b, a);
                            selFgAttr = buf;
                        }
                    }
                    touched = true;
                    continue;
                }
                size_t flPos = lst.find("::first-letter");
                size_t flLen = 14;
                if (flPos == std::string::npos) {
                    flPos = lst.find(":first-letter");
                    flLen = 13;
                }
                if (flPos != std::string::npos) {
                    std::string base = trimASCII(st.substr(0, flPos) + st.substr(flPos + flLen));
                    if (!base.empty()) {
                        flSelectors.push_back(base);
                        if (!newSel.empty()) newSel += ", ";
                        newSel += base + " .__mw-fl";
                        touched = true;
                        continue;
                    }
                }
                size_t bdPos = lst.find("::backdrop");
                if (bdPos != std::string::npos) {
                    std::string base = trimASCII(st.substr(0, bdPos) + st.substr(bdPos + 10));
                    if (base.empty()) base = "dialog";
                    std::vector<std::string> decls = splitCssDeclarations(body);
                    for (const auto& d : decls) {
                        size_t col = d.find(':');
                        if (col == std::string::npos) continue;
                        std::string nm = toLowerASCII(trimASCII(d.substr(0, col)));
                        if (nm == "background" || nm == "background-color") {
                            std::string val = trimASCII(d.substr(col + 1));
                            size_t imp = toLowerASCII(val).find("!important");
                            if (imp != std::string::npos) val = trimASCII(val.substr(0, imp));
                            uint8_t r = 0, g = 0, b = 0, a = 0;
                            std::string gspec = encodeBackdropGradient(val);
                            if (!gspec.empty()) {
                                bdGradRules.push_back({base, gspec});
                            } else if (parseCssBackdropRgba(val, r, g, b, a)) {
                                char buf[48];
                                std::snprintf(buf, sizeof(buf), "%u,%u,%u,%u", r, g, b, a);
                                bdRules.push_back({base, buf});
                            }
                        }
                    }
                    touched = true;
                    continue;
                }
                if (hasSM && !st.empty()) {
                    std::vector<std::string> decls = splitCssDeclarations(body);
                    for (const auto& d : decls) {
                        size_t col = d.find(':');
                        if (col == std::string::npos) continue;
                        std::string nm = toLowerASCII(trimASCII(d.substr(0, col)));
                        if (nm == "scroll-margin-top") {
                            smRules.push_back({st, parseCssScrollPx(d.substr(col + 1))});
                        } else if (nm == "scroll-padding-top") {
                            spRules.push_back({st, parseCssScrollPx(d.substr(col + 1))});
                        } else if (nm == "scroll-behavior" &&
                                   (lst == "html" || lst == ":root" || lst == "body")) {
                            std::string sv = toLowerASCII(trimASCII(d.substr(col + 1)));
                            size_t imp = sv.find("!important");
                            if (imp != std::string::npos) sv = trimASCII(sv.substr(0, imp));
                            if (sv == "smooth" || sv == "auto") scrollBehaviorVal = sv;
                        } else if ((nm == "overscroll-behavior" || nm == "overscroll-behavior-y") &&
                                   (lst == "html" || lst == ":root" || lst == "body")) {
                            std::string sv = toLowerASCII(trimASCII(d.substr(col + 1)));
                            size_t imp = sv.find("!important");
                            if (imp != std::string::npos) sv = trimASCII(sv.substr(0, imp));
                            std::istringstream iss(sv);
                            std::string firstTok, secondTok;
                            if (iss >> firstTok) {
                                std::string yTok = (iss >> secondTok) ? secondTok : firstTok;
                                if (yTok == "contain" || yTok == "none" || yTok == "auto") overscrollBehaviorVal = yTok;
                            }
                        }
                    }
                }
                if (!newSel.empty()) newSel += ", ";
                newSel += st;
            }
            if (!touched) {
                out.append(css, i, close + 1 - i);
            } else if (!newSel.empty()) {
                out += newSel + "{" + body + "}";
            }
            i = close + 1;
        }
        return out;
    };

    // Pass 1: rewrite <style> blocks and collect selectors
    std::string work;
    work.reserve(html.size() + 64);
    size_t sp = 0;
    while (sp < html.size()) {
        size_t st = lhtml.find("<style", sp);
        if (st == std::string::npos) { work.append(html, sp, html.size() - sp); break; }
        size_t gt = html.find('>', st);
        size_t en = (gt != std::string::npos) ? lhtml.find("</style>", gt + 1) : std::string::npos;
        if (gt == std::string::npos || en == std::string::npos) { work.append(html, sp, html.size() - sp); break; }
        work.append(html, sp, gt + 1 - sp);
        work += rewriteStyleBlock(html.substr(gt + 1, en - (gt + 1)));
        work.append(html, en, 8);
        sp = en + 8;
    }

    if (flSelectors.empty() && bdRules.empty() && bdGradRules.empty() && selBgAttr.empty() && selFgAttr.empty() &&
        smRules.empty() && spRules.empty() && scrollBehaviorVal.empty() && overscrollBehaviorVal.empty()) return work;

    // Pass 2: walk HTML tags to wrap first visible letter and attach data-mw-backdrop on <dialog>
    std::string out;
    out.reserve(work.size() + flSelectors.size() * 32 + bdRules.size() * 32);
    std::vector<HtmlTagFrame> stack;
    bool inRawTag = false;
    std::string rawTagName;
    size_t i = 0;
    while (i < work.size()) {
        if (work[i] == '<') {
            if (work.compare(i, 4, "<!--") == 0) {
                size_t ce = work.find("-->", i + 4);
                if (ce == std::string::npos) { out.append(work, i, std::string::npos); break; }
                out.append(work, i, ce + 3 - i);
                i = ce + 3;
                continue;
            }
            size_t gt = work.find('>', i + 1);
            if (gt == std::string::npos) { out.append(work, i, std::string::npos); break; }
            std::string tagStr = work.substr(i, gt - i + 1);
            if (tagStr.size() >= 3 && tagStr[1] == '/') {
                size_t ns = 2;
                while (ns < tagStr.size() && std::isspace(static_cast<unsigned char>(tagStr[ns]))) ++ns;
                size_t ne = ns;
                while (ne < tagStr.size() && (std::isalnum(static_cast<unsigned char>(tagStr[ne])) || tagStr[ne] == '-' || tagStr[ne] == '_')) ++ne;
                std::string closeTag = toLowerASCII(tagStr.substr(ns, ne - ns));
                if (inRawTag && closeTag == rawTagName) { inRawTag = false; rawTagName.clear(); }
                for (int k = static_cast<int>(stack.size()) - 1; k >= 0; --k) {
                    if (stack[static_cast<size_t>(k)].tag == closeTag) {
                        stack.resize(static_cast<size_t>(k));
                        break;
                    }
                }
                out += tagStr;
                i = gt + 1;
                continue;
            }
            if (inRawTag) {
                out += tagStr;
                i = gt + 1;
                continue;
            }
            if (tagStr.size() >= 2 && (tagStr[1] == '!' || tagStr[1] == '?')) {
                out += tagStr;
                i = gt + 1;
                continue;
            }
            size_t ns = 1;
            size_t ne = ns;
            while (ne < tagStr.size() && (std::isalnum(static_cast<unsigned char>(tagStr[ne])) || tagStr[ne] == '-' || tagStr[ne] == '_')) ++ne;
            std::string openTag = toLowerASCII(tagStr.substr(ns, ne - ns));
            bool selfClose = (tagStr.size() >= 3 && tagStr[tagStr.size() - 2] == '/') || isVoidHtmlTag(openTag);
            if (openTag == "script" || openTag == "style" || openTag == "textarea" || openTag == "title") {
                inRawTag = true;
                rawTagName = openTag;
                out += tagStr;
                i = gt + 1;
                continue;
            }
            svg::SvgAttrMap am = svg::parseTagAttrs(tagStr.substr(1, tagStr.size() - 2));
            HtmlTagFrame f;
            f.tag = openTag;
            f.id = am.get("id");
            f.cls = am.get("class");
            f.skipFirstLetter = (!stack.empty() && stack.back().skipFirstLetter) ||
                                openTag == "head" || openTag == "pre" || openTag == "code" ||
                                openTag == "svg" || openTag == "option" || hasClassInAttr(f.cls, "__mw-fl");
            stack.push_back(f);
            if ((!bdRules.empty() || !bdGradRules.empty()) && openTag == "dialog") {
                std::string matchedRgba;
                std::string matchedGrad;
                for (const auto& br : bdRules) {
                    if (matchSimpleSelectorOnStack(br.first, stack)) matchedRgba = br.second;
                }
                for (const auto& gr : bdGradRules) {
                    if (matchSimpleSelectorOnStack(gr.first, stack)) matchedGrad = gr.second;
                }
                if (!matchedGrad.empty()) {
                    size_t ins = tagStr.size() - 1;
                    if (ins > 0 && tagStr[ins - 1] == '/') --ins;
                    tagStr.insert(ins, " data-mw-backdrop-grad=\"" + matchedGrad + "\"");
                } else if (!matchedRgba.empty()) {
                    size_t ins = tagStr.size() - 1;
                    if (ins > 0 && tagStr[ins - 1] == '/') --ins;
                    tagStr.insert(ins, " data-mw-backdrop=\"" + matchedRgba + "\"");
                }
            }
            if (openTag == "body" && (!scrollBehaviorVal.empty() || !overscrollBehaviorVal.empty())) {
                size_t ins = tagStr.size() - 1;
                if (ins > 0 && tagStr[ins - 1] == '/') --ins;
                if (!scrollBehaviorVal.empty()) {
                    tagStr.insert(ins, " data-mw-scroll-behavior=\"" + scrollBehaviorVal + "\"");
                    ins = tagStr.size() - 1;
                    if (ins > 0 && tagStr[ins - 1] == '/') --ins;
                }
                if (!overscrollBehaviorVal.empty()) {
                    tagStr.insert(ins, " data-mw-overscroll=\"" + overscrollBehaviorVal + "\"");
                }
            }
            if ((!selBgAttr.empty() || !selFgAttr.empty()) && openTag == "body") {
                size_t ins = tagStr.size() - 1;
                if (ins > 0 && tagStr[ins - 1] == '/') --ins;
                if (!selBgAttr.empty()) tagStr.insert(ins, " data-mw-sel-bg=\"" + selBgAttr + "\"");
                if (!selFgAttr.empty()) {
                    ins = tagStr.size() - 1;
                    if (ins > 0 && tagStr[ins - 1] == '/') --ins;
                    tagStr.insert(ins, " data-mw-sel-fg=\"" + selFgAttr + "\"");
                }
            }
            if (!smRules.empty()) {
                int mtPx = -1;
                for (const auto& sr : smRules) {
                    if (matchSimpleSelectorOnStack(sr.first, stack)) mtPx = sr.second;
                }
                if (mtPx >= 0) {
                    size_t ins = tagStr.size() - 1;
                    if (ins > 0 && tagStr[ins - 1] == '/') --ins;
                    tagStr.insert(ins, " data-mw-scroll-mt=\"" + std::to_string(mtPx) + "\"");
                }
            }
            if (!spRules.empty() && (openTag == "html" || openTag == "body")) {
                int spPx = -1;
                for (const auto& sr : spRules) {
                    if (sr.first == ":root" && openTag == "html") spPx = sr.second;
                    else if (matchSimpleSelectorOnStack(sr.first, stack)) spPx = sr.second;
                }
                if (spPx >= 0) {
                    size_t ins = tagStr.size() - 1;
                    if (ins > 0 && tagStr[ins - 1] == '/') --ins;
                    tagStr.insert(ins, " data-mw-scroll-pt=\"" + std::to_string(spPx) + "\"");
                }
            }
            if (!flSelectors.empty() && !f.skipFirstLetter) {
                for (const auto& fs : flSelectors) {
                    if (matchSimpleSelectorOnStack(fs, stack)) {
                        stack.back().wantFirstLetter = true;
                        break;
                    }
                }
            }
            if (selfClose) stack.pop_back();
            out += tagStr;
            i = gt + 1;
            continue;
        }
        // Text node
        size_t nextLt = work.find('<', i);
        if (nextLt == std::string::npos) nextLt = work.size();
        std::string txt = work.substr(i, nextLt - i);
        int targetIdx = -1;
        if (!inRawTag && !flSelectors.empty()) {
            for (int k = static_cast<int>(stack.size()) - 1; k >= 0; --k) {
                if (stack[static_cast<size_t>(k)].skipFirstLetter) { targetIdx = -1; break; }
                if (stack[static_cast<size_t>(k)].wantFirstLetter) {
                    if (!stack[static_cast<size_t>(k)].wrappedFirstLetter) targetIdx = k;
                    break;
                }
            }
        }
        if (targetIdx >= 0) {
            size_t p = 0;
            while (p < txt.size() && std::isspace(static_cast<unsigned char>(txt[p]))) ++p;
            if (p < txt.size()) {
                size_t chEnd = p + 1;
                if (txt[p] == '&') {
                    size_t semi = txt.find(';', p + 1);
                    if (semi != std::string::npos && semi - p <= 10) chEnd = semi + 1;
                } else {
                    unsigned char lead = static_cast<unsigned char>(txt[p]);
                    if ((lead & 0xE0u) == 0xC0u) chEnd = std::min(txt.size(), p + 2);
                    else if ((lead & 0xF0u) == 0xE0u) chEnd = std::min(txt.size(), p + 3);
                    else if ((lead & 0xF8u) == 0xF0u) chEnd = std::min(txt.size(), p + 4);
                }
                out.append(txt, 0, p);
                out += "<span class=\"__mw-fl\">";
                out.append(txt, p, chEnd - p);
                out += "</span>";
                out.append(txt, chEnd, txt.size() - chEnd);
                stack[static_cast<size_t>(targetIdx)].wrappedFirstLetter = true;
                i = nextLt;
                continue;
            }
        }
        out += txt;
        i = nextLt;
    }
    return out;
}

static std::string formatCounterValue(int val, const std::string& style) {
    std::string st = toLowerASCII(trimASCII(style));
    if (st == "lower-alpha" || st == "lower-latin" || st == "upper-alpha" || st == "upper-latin") {
        if (val <= 0) return std::to_string(val);
        char base = (st[0] == 'u') ? 'A' : 'a';
        std::string out;
        int n = val;
        while (n > 0) {
            --n;
            out.push_back(static_cast<char>(base + (n % 26)));
            n /= 26;
        }
        std::reverse(out.begin(), out.end());
        return out;
    }
    if (st == "lower-roman" || st == "upper-roman") {
        if (val <= 0 || val >= 4000) return std::to_string(val);
        static const int vals[] = {1000,900,500,400,100,90,50,40,10,9,5,4,1};
        static const char* syms[] = {"M","CM","D","CD","C","XC","L","XL","X","IX","V","IV","I"};
        std::string out;
        int n = val;
        for (int i = 0; i < 13; ++i) {
            while (n >= vals[i]) { out += syms[i]; n -= vals[i]; }
        }
        if (st[0] == 'l') out = toLowerASCII(out);
        return out;
    }
    if (st == "decimal-leading-zero" && val >= 0 && val < 10) return "0" + std::to_string(val);
    return std::to_string(val);
}

// Resolves CSS `counter-reset`, `counter-increment`, `counter(name)`, and nested `counters(name, sep)`
// inside `::before` / `::after` rules, injecting `<span class="__mw-ctr">...</span>` into renderHtml.
static std::string applyCssCounters(const std::string& html) {
    std::string lhtml = toLowerASCII(html);
    if (lhtml.find("counter-reset") == std::string::npos &&
        lhtml.find("counter-increment") == std::string::npos &&
        lhtml.find("counter(") == std::string::npos &&
        lhtml.find("counters(") == std::string::npos) {
        return html;
    }
    struct CounterOp { std::string sel; std::vector<std::pair<std::string, int>> pairs; };
    struct CounterContent { std::string sel; bool isAfter; std::string contentExpr; std::string extraDecls; };
    std::vector<CounterOp> resets, incs;
    std::vector<CounterContent> contents;

    auto parseCounterPairs = [](const std::string& valRaw, int defVal) {
        std::vector<std::pair<std::string, int>> res;
        std::string v = trimASCII(valRaw);
        size_t imp = toLowerASCII(v).find("!important");
        if (imp != std::string::npos) v = trimASCII(v.substr(0, imp));
        if (v.empty() || toLowerASCII(v) == "none") return res;
        std::vector<std::string> toks;
        size_t i = 0;
        while (i < v.size()) {
            while (i < v.size() && std::isspace(static_cast<unsigned char>(v[i]))) ++i;
            size_t st = i;
            while (i < v.size() && !std::isspace(static_cast<unsigned char>(v[i]))) ++i;
            if (i > st) toks.push_back(v.substr(st, i - st));
        }
        for (size_t k = 0; k < toks.size(); ++k) {
            std::string nm = toks[k];
            int num = defVal;
            if (k + 1 < toks.size()) {
                char* ep = nullptr;
                long parsed = std::strtol(toks[k + 1].c_str(), &ep, 10);
                if (ep && *ep == '\0' && ep != toks[k + 1].c_str()) {
                    num = static_cast<int>(parsed);
                    ++k;
                }
            }
            res.push_back({nm, num});
        }
        return res;
    };

    auto rewriteStyle = [&](const std::string& css) -> std::string {
        std::string out;
        out.reserve(css.size() + 32);
        size_t i = 0;
        while (i < css.size()) {
            size_t s = skipCssWsAndComments(css, i);
            out.append(css, i, s - i);
            i = s;
            if (i >= css.size()) break;
            size_t e = findCssPreludeEnd(css, i);
            if (e == std::string::npos) { out.append(css, i, std::string::npos); break; }
            if (css[e] != '{') { out.append(css, i, e + 1 - i); i = e + 1; continue; }
            size_t close = findMatchingCssBrace(css, e);
            if (close == std::string::npos) { out.append(css, i, std::string::npos); break; }
            std::string prelude = css.substr(i, e - i);
            std::string body = css.substr(e + 1, close - e - 1);
            if (!prelude.empty() && prelude[0] == '@') {
                out.append(css, i, close + 1 - i);
                i = close + 1;
                continue;
            }
            std::string lbody = toLowerASCII(body);
            bool hasOp = (lbody.find("counter-reset") != std::string::npos ||
                          lbody.find("counter-increment") != std::string::npos ||
                          lbody.find("counter(") != std::string::npos ||
                          lbody.find("counters(") != std::string::npos);
            if (!hasOp) {
                out.append(css, i, close + 1 - i);
                i = close + 1;
                continue;
            }
            std::vector<std::string> sels = splitCssTopLevelList(prelude);
            std::vector<std::string> decls = splitCssDeclarations(body);
            std::string keptDecls, contentExpr, extraCtrDecls;
            bool isCtrContent = false;
            for (const auto& d : decls) {
                size_t col = d.find(':');
                if (col == std::string::npos) continue;
                std::string nm = toLowerASCII(trimASCII(d.substr(0, col)));
                std::string val = trimASCII(d.substr(col + 1));
                if (nm == "counter-reset") {
                    auto pairs = parseCounterPairs(val, 0);
                    for (const auto& rawS : sels) resets.push_back({trimASCII(rawS), pairs});
                } else if (nm == "counter-increment") {
                    auto pairs = parseCounterPairs(val, 1);
                    for (const auto& rawS : sels) incs.push_back({trimASCII(rawS), pairs});
                } else if (nm == "content" && (toLowerASCII(val).find("counter(") != std::string::npos ||
                                               toLowerASCII(val).find("counters(") != std::string::npos)) {
                    isCtrContent = true;
                    contentExpr = val;
                } else {
                    keptDecls += d + ";";
                    extraCtrDecls += d + ";";
                }
            }
            if (isCtrContent) {
                std::string newSel;
                for (const auto& rawS : sels) {
                    std::string st = trimASCII(rawS);
                    std::string lst = toLowerASCII(st);
                    bool isAfter = false;
                    size_t pp = lst.find("::before");
                    size_t plen = 8;
                    if (pp == std::string::npos) { pp = lst.find(":before"); plen = 7; }
                    if (pp == std::string::npos) { pp = lst.find("::after"); plen = 7; isAfter = true; }
                    if (pp == std::string::npos) { pp = lst.find(":after"); plen = 6; isAfter = true; }
                    if (pp != std::string::npos) {
                        std::string base = trimASCII(st.substr(0, pp) + st.substr(pp + plen));
                        if (!base.empty()) {
                            contents.push_back({base, isAfter, contentExpr, extraCtrDecls});
                            if (!newSel.empty()) newSel += ", ";
                            newSel += base + " > .__mw-ctr";
                        }
                    }
                }
                if (!newSel.empty() && !extraCtrDecls.empty()) {
                    out += newSel + "{" + extraCtrDecls + "}";
                }
            } else {
                out += prelude + "{" + keptDecls + "}";
            }
            i = close + 1;
        }
        return out;
    };

    std::string work;
    work.reserve(html.size() + 64);
    size_t sp = 0;
    while (sp < html.size()) {
        size_t st = lhtml.find("<style", sp);
        if (st == std::string::npos) { work.append(html, sp, html.size() - sp); break; }
        size_t gt = html.find('>', st);
        size_t en = (gt != std::string::npos) ? lhtml.find("</style>", gt + 1) : std::string::npos;
        if (gt == std::string::npos || en == std::string::npos) { work.append(html, sp, html.size() - sp); break; }
        work.append(html, sp, gt + 1 - sp);
        work += rewriteStyle(html.substr(gt + 1, en - (gt + 1)));
        work.append(html, en, 8);
        sp = en + 8;
    }
    if (contents.empty() && resets.empty() && incs.empty()) return work;

    // Evaluate counter scopes across HTML tree
    std::vector<HtmlTagFrame> stack;
    std::vector<std::unordered_map<std::string, int>> scopes;
    std::vector<std::string> afterInjectStack;

    auto evalContent = [&](const std::string& expr) -> std::string {
        std::string res;
        size_t p = 0;
        while (p < expr.size()) {
            while (p < expr.size() && std::isspace(static_cast<unsigned char>(expr[p]))) ++p;
            if (p >= expr.size()) break;
            if (expr[p] == '"' || expr[p] == '\'') {
                char q = expr[p++];
                while (p < expr.size() && expr[p] != q) {
                    if (expr[p] == '\\' && p + 1 < expr.size()) ++p;
                    res.push_back(expr[p++]);
                }
                if (p < expr.size()) ++p;
                continue;
            }
            if (toLowerASCII(expr.substr(p, 9)) == "counters(") {
                size_t lp = p + 9;
                size_t rp = expr.find(')', lp);
                if (rp == std::string::npos) break;
                auto args = splitCssTopLevelList(expr.substr(lp, rp - lp));
                std::string name = args.empty() ? "" : trimASCII(args[0]);
                std::string sep = "";
                std::string style = "decimal";
                if (args.size() >= 2) {
                    sep = trimASCII(args[1]);
                    if (sep.size() >= 2 && (sep.front() == '"' || sep.front() == '\'')) {
                        sep = sep.substr(1, sep.size() - 2);
                    }
                }
                if (args.size() >= 3) style = trimASCII(args[2]);
                std::string joined;
                for (const auto& sc : scopes) {
                    auto it = sc.find(name);
                    if (it != sc.end()) {
                        if (!joined.empty()) joined += sep;
                        joined += formatCounterValue(it->second, style);
                    }
                }
                if (joined.empty()) joined = formatCounterValue(0, style);
                res += joined;
                p = rp + 1;
                continue;
            }
            if (toLowerASCII(expr.substr(p, 8)) == "counter(") {
                size_t lp = p + 8;
                size_t rp = expr.find(')', lp);
                if (rp == std::string::npos) break;
                auto args = splitCssTopLevelList(expr.substr(lp, rp - lp));
                std::string name = args.empty() ? "" : trimASCII(args[0]);
                std::string style = (args.size() >= 2) ? trimASCII(args[1]) : "decimal";
                int val = 0;
                for (int si = static_cast<int>(scopes.size()) - 1; si >= 0; --si) {
                    auto it = scopes[static_cast<size_t>(si)].find(name);
                    if (it != scopes[static_cast<size_t>(si)].end()) { val = it->second; break; }
                }
                res += formatCounterValue(val, style);
                p = rp + 1;
                continue;
            }
            ++p;
        }
        return res;
    };

    std::string out;
    out.reserve(work.size() + 128);
    bool inRawTag = false;
    std::string rawTagName;
    size_t i = 0;
    while (i < work.size()) {
        if (work[i] != '<') {
            size_t nextLt = work.find('<', i);
            if (nextLt == std::string::npos) nextLt = work.size();
            out.append(work, i, nextLt - i);
            i = nextLt;
            continue;
        }
        if (work.compare(i, 4, "<!--") == 0) {
            size_t ce = work.find("-->", i + 4);
            if (ce == std::string::npos) { out.append(work, i, std::string::npos); break; }
            out.append(work, i, ce + 3 - i);
            i = ce + 3;
            continue;
        }
        size_t gt = work.find('>', i + 1);
        if (gt == std::string::npos) { out.append(work, i, std::string::npos); break; }
        std::string tagStr = work.substr(i, gt - i + 1);
        if (tagStr.size() >= 3 && tagStr[1] == '/') {
            size_t ns = 2;
            while (ns < tagStr.size() && std::isspace(static_cast<unsigned char>(tagStr[ns]))) ++ns;
            size_t ne = ns;
            while (ne < tagStr.size() && (std::isalnum(static_cast<unsigned char>(tagStr[ne])) || tagStr[ne] == '-' || tagStr[ne] == '_')) ++ne;
            std::string closeTag = toLowerASCII(tagStr.substr(ns, ne - ns));
            if (inRawTag && closeTag == rawTagName) { inRawTag = false; rawTagName.clear(); }
            for (int k = static_cast<int>(stack.size()) - 1; k >= 0; --k) {
                if (stack[static_cast<size_t>(k)].tag == closeTag) {
                    if (!afterInjectStack[static_cast<size_t>(k)].empty()) {
                        out += afterInjectStack[static_cast<size_t>(k)];
                    }
                    stack.resize(static_cast<size_t>(k));
                    scopes.resize(static_cast<size_t>(k));
                    afterInjectStack.resize(static_cast<size_t>(k));
                    break;
                }
            }
            out += tagStr;
            i = gt + 1;
            continue;
        }
        if (inRawTag || (tagStr.size() >= 2 && (tagStr[1] == '!' || tagStr[1] == '?'))) {
            out += tagStr;
            i = gt + 1;
            continue;
        }
        size_t ne = 1;
        while (ne < tagStr.size() && (std::isalnum(static_cast<unsigned char>(tagStr[ne])) || tagStr[ne] == '-' || tagStr[ne] == '_')) ++ne;
        std::string openTag = toLowerASCII(tagStr.substr(1, ne - 1));
        bool selfClose = (tagStr.size() >= 3 && tagStr[tagStr.size() - 2] == '/') || isVoidHtmlTag(openTag);
        if (openTag == "script" || openTag == "style" || openTag == "textarea" || openTag == "title") {
            inRawTag = true;
            rawTagName = openTag;
            out += tagStr;
            i = gt + 1;
            continue;
        }
        svg::SvgAttrMap am = svg::parseTagAttrs(tagStr.substr(1, tagStr.size() - 2));
        HtmlTagFrame f;
        f.tag = openTag;
        f.id = am.get("id");
        f.cls = am.get("class");
        stack.push_back(f);
        scopes.emplace_back();
        afterInjectStack.emplace_back();

        for (const auto& op : resets) {
            if (matchSimpleSelectorOnStack(op.sel, stack)) {
                for (const auto& kv : op.pairs) scopes.back()[kv.first] = kv.second;
            }
        }
        for (const auto& op : incs) {
            if (matchSimpleSelectorOnStack(op.sel, stack)) {
                for (const auto& kv : op.pairs) {
                    bool found = false;
                    for (int si = static_cast<int>(scopes.size()) - 1; si >= 0; --si) {
                        auto it = scopes[static_cast<size_t>(si)].find(kv.first);
                        if (it != scopes[static_cast<size_t>(si)].end()) {
                            it->second += kv.second;
                            found = true;
                            break;
                        }
                    }
                    if (!found) scopes.back()[kv.first] = kv.second;
                }
            }
        }
        out += tagStr;
        for (const auto& cc : contents) {
            if (matchSimpleSelectorOnStack(cc.sel, stack)) {
                std::string span = "<span class=\"__mw-ctr\">" + escapeHtml(evalContent(cc.contentExpr)) + "</span>";
                if (cc.isAfter) afterInjectStack.back() = span;
                else out += span;
            }
        }
        if (selfClose) {
            if (!afterInjectStack.back().empty()) out += afterInjectStack.back();
            stack.pop_back();
            scopes.pop_back();
            afterInjectStack.pop_back();
        }
        i = gt + 1;
    }
    return out;
}

bool rawTagHasBooleanAttr(const std::string& rawInner, const char* attrName) {
    std::string lraw = toLowerASCII(rawInner);
    std::string want = toLowerASCII(attrName);
    size_t i = 0;
    while (i < lraw.size() && !std::isspace(static_cast<unsigned char>(lraw[i]))) ++i;
    while (i < lraw.size()) {
        while (i < lraw.size() && (std::isspace(static_cast<unsigned char>(lraw[i])) || lraw[i] == '/')) ++i;
        size_t ks = i;
        while (i < lraw.size() && !std::isspace(static_cast<unsigned char>(lraw[i])) && lraw[i] != '=' && lraw[i] != '/') ++i;
        std::string key = lraw.substr(ks, i - ks);
        while (i < lraw.size() && std::isspace(static_cast<unsigned char>(lraw[i]))) ++i;
        if (i < lraw.size() && lraw[i] == '=') {
            ++i;
            while (i < lraw.size() && std::isspace(static_cast<unsigned char>(lraw[i]))) ++i;
            if (i < lraw.size() && (lraw[i] == '"' || lraw[i] == '\'')) {
                char q = lraw[i++];
                while (i < lraw.size() && lraw[i] != q) ++i;
                if (i < lraw.size()) ++i;
            } else {
                while (i < lraw.size() && !std::isspace(static_cast<unsigned char>(lraw[i]))) ++i;
            }
        }
        if (key == want) return true;
    }
    return false;
}

static bool matchAnPlusB(const std::string& exprRaw, int idx1) {
    std::string s;
    for (char c : toLowerASCII(exprRaw)) {
        if (!std::isspace(static_cast<unsigned char>(c))) s.push_back(c);
    }
    if (s.empty() || idx1 < 1) return false;
    if (s == "odd") return (idx1 % 2) == 1;
    if (s == "even") return (idx1 % 2) == 0;
    size_t np = s.find('n');
    if (np == std::string::npos) {
        char* ep = nullptr;
        long b = std::strtol(s.c_str(), &ep, 10);
        return ep && *ep == '\0' && idx1 == b;
    }
    std::string aStr = s.substr(0, np);
    std::string bStr = s.substr(np + 1);
    long a = 1;
    if (aStr.empty() || aStr == "+") a = 1;
    else if (aStr == "-") a = -1;
    else {
        char* ep = nullptr;
        a = std::strtol(aStr.c_str(), &ep, 10);
        if (!ep || *ep != '\0') return false;
    }
    long b = 0;
    if (!bStr.empty()) {
        char* ep = nullptr;
        b = std::strtol(bStr.c_str(), &ep, 10);
        if (!ep || *ep != '\0') return false;
    }
    if (a == 0) return idx1 == b;
    long diff = static_cast<long>(idx1) - b;
    if (diff % a != 0) return false;
    return (diff / a) >= 0;
}

static size_t findMatchingCssParen(const std::string& s, size_t openPos) {
    if (openPos >= s.size() || s[openPos] != '(') return std::string::npos;
    int d = 0;
    char quote = 0;
    for (size_t i = openPos; i < s.size(); ++i) {
        char c = s[i];
        if (quote) {
            if (c == '\\' && i + 1 < s.size()) { ++i; continue; }
            if (c == quote) quote = 0;
            continue;
        }
        if (c == '"' || c == '\'') { quote = c; continue; }
        if (c == '(') ++d;
        else if (c == ')') { if (--d == 0) return i; }
    }
    return std::string::npos;
}

static std::string applyHasAndNthChildOfSelectors(const std::string& html) {
    std::string lhtml = toLowerASCII(html);
    bool hasHas = (lhtml.find(":has(") != std::string::npos);
    bool hasNthOf = (lhtml.find(":nth-child(") != std::string::npos && lhtml.find(" of ") != std::string::npos);
    if (!hasHas && !hasNthOf) return html;

    struct MiniNode {
        std::string tag;
        std::string id;
        std::string cls;
        std::string typeLow;
        svg::SvgAttrMap attrs;
        bool hasChecked = false;
        bool hasDisabled = false;
        bool hasOpen = false;
        bool hasRequired = false;
        bool hasNonWsText = false;
        int parent = -1;
        std::vector<int> children;
        size_t insertPos = 0; // Right before '>' or '/>' of open tag
    };

    std::vector<MiniNode> nodes;
    auto parseMiniDom = [&](const std::string& src) {
        nodes.clear();
        std::vector<int> stk;
        bool inRaw = false;
        std::string rawName;
        size_t i = 0;
        while (i < src.size()) {
            if (src[i] == '<') {
                if (src.compare(i, 4, "<!--") == 0) {
                    size_t ce = src.find("-->", i + 4);
                    if (ce == std::string::npos) break;
                    i = ce + 3;
                    continue;
                }
                size_t gt = src.find('>', i + 1);
                if (gt == std::string::npos) break;
                std::string tagStr = src.substr(i, gt - i + 1);
                if (tagStr.size() >= 3 && tagStr[1] == '/') {
                    size_t ns = 2;
                    while (ns < tagStr.size() && std::isspace(static_cast<unsigned char>(tagStr[ns]))) ++ns;
                    size_t ne = ns;
                    while (ne < tagStr.size() && (std::isalnum(static_cast<unsigned char>(tagStr[ne])) || tagStr[ne] == '-' || tagStr[ne] == '_')) ++ne;
                    std::string ct = toLowerASCII(tagStr.substr(ns, ne - ns));
                    if (inRaw && ct == rawName) { inRaw = false; rawName.clear(); }
                    for (int k = static_cast<int>(stk.size()) - 1; k >= 0; --k) {
                        if (nodes[static_cast<size_t>(stk[static_cast<size_t>(k)])].tag == ct) {
                            stk.resize(static_cast<size_t>(k));
                            break;
                        }
                    }
                    i = gt + 1;
                    continue;
                }
                if (inRaw || (tagStr.size() >= 2 && (tagStr[1] == '!' || tagStr[1] == '?'))) {
                    i = gt + 1;
                    continue;
                }
                size_t ns = 1, ne = 1;
                while (ne < tagStr.size() && (std::isalnum(static_cast<unsigned char>(tagStr[ne])) || tagStr[ne] == '-' || tagStr[ne] == '_')) ++ne;
                std::string ot = toLowerASCII(tagStr.substr(ns, ne - ns));
                if (ot.empty()) { i = gt + 1; continue; }
                bool selfClose = (tagStr.size() >= 3 && tagStr[tagStr.size() - 2] == '/') || isVoidHtmlTag(ot);
                std::string inner = tagStr.substr(1, tagStr.size() - 2);
                MiniNode n;
                n.tag = ot;
                n.attrs = svg::parseTagAttrs(inner);
                n.id = n.attrs.get("id");
                n.cls = n.attrs.get("class");
                n.typeLow = toLowerASCII(n.attrs.get("type"));
                n.hasChecked = rawTagHasBooleanAttr(inner, "checked");
                n.hasDisabled = rawTagHasBooleanAttr(inner, "disabled");
                n.hasOpen = rawTagHasBooleanAttr(inner, "open");
                n.hasRequired = rawTagHasBooleanAttr(inner, "required");
                n.insertPos = (gt > i && src[gt - 1] == '/') ? (gt - 1) : gt;
                n.parent = stk.empty() ? -1 : stk.back();
                int idx = static_cast<int>(nodes.size());
                nodes.push_back(std::move(n));
                if (!stk.empty()) nodes[static_cast<size_t>(stk.back())].children.push_back(idx);
                if (ot == "script" || ot == "style" || ot == "textarea" || ot == "title") {
                    if (!selfClose) { inRaw = true; rawName = ot; }
                    i = gt + 1;
                    continue;
                }
                if (!selfClose) stk.push_back(idx);
                i = gt + 1;
            } else {
                if (!inRaw && !stk.empty() && !std::isspace(static_cast<unsigned char>(src[i]))) {
                    nodes[static_cast<size_t>(stk.back())].hasNonWsText = true;
                }
                ++i;
            }
        }
    };

    auto matchAttrSel = [](const MiniNode& n, const std::string& exprRaw) -> bool {
        std::string e = trimASCII(exprRaw);
        if (e.empty()) return false;
        size_t eq = e.find('=');
        if (eq == std::string::npos) {
            std::string k = toLowerASCII(e);
            if (k == "checked") return n.hasChecked;
            if (k == "disabled") return n.hasDisabled;
            if (k == "open") return n.hasOpen;
            if (k == "required") return n.hasRequired;
            return n.attrs.has(k.c_str());
        }
        char op = 0;
        size_t kEnd = eq;
        if (eq > 0 && (e[eq - 1] == '^' || e[eq - 1] == '$' || e[eq - 1] == '*' || e[eq - 1] == '~')) {
            op = e[eq - 1];
            kEnd = eq - 1;
        }
        std::string k = toLowerASCII(trimASCII(e.substr(0, kEnd)));
        std::string v = trimASCII(e.substr(eq + 1));
        if (v.size() >= 2 && ((v.front() == '"' && v.back() == '"') || (v.front() == '\'' && v.back() == '\''))) {
            v = v.substr(1, v.size() - 2);
        }
        if (!n.attrs.has(k.c_str())) return false;
        std::string av = n.attrs.get(k.c_str());
        if (op == 0) return av == v;
        if (op == '^') return av.rfind(v, 0) == 0;
        if (op == '$') return av.size() >= v.size() && av.compare(av.size() - v.size(), v.size(), v) == 0;
        if (op == '*') return av.find(v) != std::string::npos;
        if (op == '~') return hasClassInAttr(av, v);
        return false;
    };

    std::function<bool(int, const std::string&, int)> matchSelectorList;
    std::function<bool(int, const std::string&, int)> matchComplex;
    std::function<bool(int, const std::string&, int)> matchCompound;
    std::function<bool(int, const std::string&, int)> matchRelativeHas;

    matchCompound = [&](int ni, const std::string& compRaw, int depth) -> bool {
        if (depth > 10 || ni < 0 || ni >= static_cast<int>(nodes.size())) return false;
        const MiniNode& n = nodes[static_cast<size_t>(ni)];
        std::string s = trimASCII(compRaw);
        if (s.empty()) return false;
        size_t p = 0;
        while (p < s.size()) {
            char c = s[p];
            if (c == '*') { ++p; continue; }
            if (c == '#') {
                size_t st = ++p;
                while (p < s.size() && s[p] != '.' && s[p] != '#' && s[p] != '[' && s[p] != ':') ++p;
                if (n.id != s.substr(st, p - st)) return false;
            } else if (c == '.') {
                size_t st = ++p;
                while (p < s.size() && s[p] != '.' && s[p] != '#' && s[p] != '[' && s[p] != ':') ++p;
                if (!hasClassInAttr(n.cls, s.substr(st, p - st))) return false;
            } else if (c == '[') {
                size_t br = s.find(']', p + 1);
                if (br == std::string::npos) return false;
                if (!matchAttrSel(n, s.substr(p + 1, br - p - 1))) return false;
                p = br + 1;
            } else if (c == ':') {
                if (p + 1 < s.size() && s[p + 1] == ':') {
                    p += 2;
                    while (p < s.size() && (std::isalnum(static_cast<unsigned char>(s[p])) || s[p] == '-')) ++p;
                    continue;
                }
                size_t st = ++p;
                while (p < s.size() && (std::isalnum(static_cast<unsigned char>(s[p])) || s[p] == '-')) ++p;
                std::string pname = toLowerASCII(s.substr(st, p - st));
                std::string parg;
                if (p < s.size() && s[p] == '(') {
                    size_t cp = findMatchingCssParen(s, p);
                    if (cp == std::string::npos) return false;
                    parg = s.substr(p + 1, cp - p - 1);
                    p = cp + 1;
                }
                if (pname == "checked") {
                    if (!n.hasChecked) return false;
                } else if (pname == "disabled") {
                    if (!n.hasDisabled) return false;
                } else if (pname == "enabled") {
                    if (n.hasDisabled) return false;
                } else if (pname == "open") {
                    if (!n.hasOpen) return false;
                } else if (pname == "required") {
                    if (!n.hasRequired) return false;
                } else if (pname == "empty") {
                    if (!n.children.empty() || n.hasNonWsText) return false;
                } else if (pname == "first-child") {
                    if (n.parent < 0 || nodes[static_cast<size_t>(n.parent)].children.empty() ||
                        nodes[static_cast<size_t>(n.parent)].children.front() != ni) return false;
                } else if (pname == "last-child") {
                    if (n.parent < 0 || nodes[static_cast<size_t>(n.parent)].children.empty() ||
                        nodes[static_cast<size_t>(n.parent)].children.back() != ni) return false;
                } else if (pname == "only-child") {
                    if (n.parent < 0 || nodes[static_cast<size_t>(n.parent)].children.size() != 1) return false;
                } else if (pname == "not") {
                    if (matchSelectorList(ni, parg, depth + 1)) return false;
                } else if (pname == "is" || pname == "where") {
                    if (!matchSelectorList(ni, parg, depth + 1)) return false;
                } else if (pname == "has") {
                    if (!matchRelativeHas(ni, parg, depth + 1)) return false;
                } else if (pname == "nth-child") {
                    std::string lp = toLowerASCII(parg);
                    size_t ofPos = lp.find(" of ");
                    if (ofPos != std::string::npos) {
                        std::string anb = trimASCII(parg.substr(0, ofPos));
                        std::string filt = trimASCII(parg.substr(ofPos + 4));
                        if (n.parent < 0 || !matchSelectorList(ni, filt, depth + 1)) return false;
                        int pos1 = 0;
                        for (int sib : nodes[static_cast<size_t>(n.parent)].children) {
                            if (matchSelectorList(sib, filt, depth + 1)) {
                                ++pos1;
                                if (sib == ni) break;
                            }
                        }
                        if (!matchAnPlusB(anb, pos1)) return false;
                    } else if (n.parent >= 0) {
                        int pos1 = 0;
                        const auto& sibs = nodes[static_cast<size_t>(n.parent)].children;
                        for (size_t si = 0; si < sibs.size(); ++si) {
                            if (sibs[si] == ni) { pos1 = static_cast<int>(si) + 1; break; }
                        }
                        if (!matchAnPlusB(parg, pos1)) return false;
                    } else {
                        return false;
                    }
                } else {
                    // Non-static dynamic pseudo-classes (e.g. :hover) are ignored for static pre-pass
                }
            } else {
                size_t st = p;
                while (p < s.size() && s[p] != '.' && s[p] != '#' && s[p] != '[' && s[p] != ':') ++p;
                if (n.tag != toLowerASCII(s.substr(st, p - st))) return false;
            }
        }
        return true;
    };

    auto tokenizeComplex = [](const std::string& selRaw) -> std::vector<std::pair<std::string, char>> {
        std::vector<std::pair<std::string, char>> parts; // (compound, combinator from previous: ' ', '>', '+', '~')
        char pendingComb = ' ';
        size_t i = 0;
        while (i < selRaw.size()) {
            while (i < selRaw.size() && std::isspace(static_cast<unsigned char>(selRaw[i]))) ++i;
            if (i >= selRaw.size()) break;
            if (selRaw[i] == '>' || selRaw[i] == '+' || selRaw[i] == '~') {
                pendingComb = selRaw[i++];
                continue;
            }
            size_t st = i;
            int pd = 0, bd = 0;
            char q = 0;
            while (i < selRaw.size()) {
                char ch = selRaw[i];
                if (q) { if (ch == '\\' && i + 1 < selRaw.size()) { ++i; } else if (ch == q) q = 0; ++i; continue; }
                if (ch == '"' || ch == '\'') { q = ch; ++i; continue; }
                if (ch == '(') ++pd;
                else if (ch == ')' && pd > 0) --pd;
                else if (ch == '[') ++bd;
                else if (ch == ']' && bd > 0) --bd;
                else if (pd == 0 && bd == 0 && (std::isspace(static_cast<unsigned char>(ch)) || ch == '>' || ch == '+' || ch == '~')) break;
                ++i;
            }
            if (i > st) {
                parts.push_back({selRaw.substr(st, i - st), pendingComb});
                pendingComb = ' ';
            }
        }
        return parts;
    };

    matchComplex = [&](int ni, const std::string& selRaw, int depth) -> bool {
        if (depth > 10 || ni < 0 || ni >= static_cast<int>(nodes.size())) return false;
        auto parts = tokenizeComplex(selRaw);
        if (parts.empty()) return false;
        std::function<bool(int, int)> rec = [&](int cur, int pi) -> bool {
            if (!matchCompound(cur, parts[static_cast<size_t>(pi)].first, depth + 1)) return false;
            if (pi == 0) return true;
            char comb = parts[static_cast<size_t>(pi)].second;
            int par = nodes[static_cast<size_t>(cur)].parent;
            if (comb == '>') {
                return par >= 0 && rec(par, pi - 1);
            }
            if (comb == ' ') {
                for (int anc = par; anc >= 0; anc = nodes[static_cast<size_t>(anc)].parent) {
                    if (rec(anc, pi - 1)) return true;
                }
                return false;
            }
            if (par < 0) return false;
            const auto& sibs = nodes[static_cast<size_t>(par)].children;
            int pos = -1;
            for (size_t k = 0; k < sibs.size(); ++k) {
                if (sibs[k] == cur) { pos = static_cast<int>(k); break; }
            }
            if (pos <= 0) return false;
            if (comb == '+') return rec(sibs[static_cast<size_t>(pos - 1)], pi - 1);
            if (comb == '~') {
                for (int k = pos - 1; k >= 0; --k) {
                    if (rec(sibs[static_cast<size_t>(k)], pi - 1)) return true;
                }
            }
            return false;
        };
        return rec(ni, static_cast<int>(parts.size()) - 1);
    };

    matchSelectorList = [&](int ni, const std::string& listRaw, int depth) -> bool {
        if (depth > 10) return false;
        for (const auto& branch : splitCssTopLevelList(listRaw)) {
            if (matchComplex(ni, branch, depth + 1)) return true;
        }
        return false;
    };

    matchRelativeHas = [&](int anchor, const std::string& relListRaw, int depth) -> bool {
        if (depth > 10 || anchor < 0 || anchor >= static_cast<int>(nodes.size())) return false;
        auto matchBranchFrom = [&](int anc, const std::string& branchRaw) -> bool {
            std::string b = trimASCII(branchRaw);
            if (b.empty()) return false;
            char lead = ' ';
            if (b[0] == '>' || b[0] == '+' || b[0] == '~') {
                lead = b[0];
                b = trimASCII(b.substr(1));
            }
            auto parts = tokenizeComplex(b);
            if (parts.empty()) return false;
            // Match parts forward starting from anchor with leading combinator
            std::function<bool(int, size_t, char)> step = [&](int cur, size_t pi, char comb) -> bool {
                auto testCand = [&](int cand) -> bool {
                    if (!matchCompound(cand, parts[pi].first, depth + 1)) return false;
                    if (pi + 1 >= parts.size()) return true;
                    return step(cand, pi + 1, parts[pi + 1].second);
                };
                if (comb == '>') {
                    for (int ch : nodes[static_cast<size_t>(cur)].children) {
                        if (testCand(ch)) return true;
                    }
                    return false;
                }
                if (comb == ' ') {
                    std::vector<int> q = nodes[static_cast<size_t>(cur)].children;
                    for (size_t qi = 0; qi < q.size() && qi < 2048; ++qi) {
                        int ch = q[qi];
                        if (testCand(ch)) return true;
                        for (int gc : nodes[static_cast<size_t>(ch)].children) q.push_back(gc);
                    }
                    return false;
                }
                int par = nodes[static_cast<size_t>(cur)].parent;
                if (par < 0) return false;
                const auto& sibs = nodes[static_cast<size_t>(par)].children;
                int pos = -1;
                for (size_t k = 0; k < sibs.size(); ++k) {
                    if (sibs[k] == cur) { pos = static_cast<int>(k); break; }
                }
                if (pos < 0 || pos + 1 >= static_cast<int>(sibs.size())) return false;
                if (comb == '+') return testCand(sibs[static_cast<size_t>(pos + 1)]);
                for (size_t k = static_cast<size_t>(pos + 1); k < sibs.size(); ++k) {
                    if (testCand(sibs[k])) return true;
                }
                return false;
            };
            return step(anc, 0, lead);
        };
        for (const auto& br : splitCssTopLevelList(relListRaw)) {
            if (matchBranchFrom(anchor, br)) return true;
        }
        return false;
    };

    struct MarkerRule {
        std::string attrName;
        std::string arg;
        bool isNthOf = false;
        bool negateHas = false;
    };
    std::vector<MarkerRule> markerRules;
    int nextMarkerId = 0;

    auto rewriteOneSelector = [&](const std::string& selRaw) -> std::string {
        std::string outSel;
        outSel.reserve(selRaw.size() + 16);
        size_t p = 0;
        while (p < selRaw.size()) {
            std::string remLow = toLowerASCII(selRaw.substr(p));
            if (remLow.rfind(":not(", 0) == 0) {
                size_t cp = findMatchingCssParen(selRaw, p + 4);
                if (cp != std::string::npos) {
                    std::string inner = trimASCII(selRaw.substr(p + 5, cp - (p + 5)));
                    std::string innerLow = toLowerASCII(inner);
                    if (innerLow.rfind(":has(", 0) == 0 && findMatchingCssParen(inner, 4) == inner.size() - 1) {
                        std::string attr = "data-mw-has-" + std::to_string(nextMarkerId++);
                        markerRules.push_back({attr, inner.substr(5, inner.size() - 6), false, true});
                        outSel += "[" + attr + "=\"1\"]";
                        p = cp + 1;
                        continue;
                    }
                }
            }
            if (remLow.rfind(":has(", 0) == 0) {
                size_t cp = findMatchingCssParen(selRaw, p + 4);
                if (cp != std::string::npos) {
                    std::string attr = "data-mw-has-" + std::to_string(nextMarkerId++);
                    markerRules.push_back({attr, selRaw.substr(p + 5, cp - (p + 5)), false, false});
                    outSel += "[" + attr + "=\"1\"]";
                    p = cp + 1;
                    continue;
                }
            }
            if (remLow.rfind(":nth-child(", 0) == 0) {
                size_t cp = findMatchingCssParen(selRaw, p + 10);
                if (cp != std::string::npos) {
                    std::string arg = selRaw.substr(p + 11, cp - (p + 11));
                    if (toLowerASCII(arg).find(" of ") != std::string::npos) {
                        std::string attr = "data-mw-nth-" + std::to_string(nextMarkerId++);
                        markerRules.push_back({attr, arg, true, false});
                        outSel += "[" + attr + "=\"1\"]";
                        p = cp + 1;
                        continue;
                    }
                }
            }
            outSel.push_back(selRaw[p++]);
        }
        return outSel;
    };

    std::function<std::string(const std::string&)> rewriteStyleBlock;
    rewriteStyleBlock = [&](const std::string& css) -> std::string {
        std::string outCss;
        outCss.reserve(css.size() + 32);
        size_t i = 0;
        while (i < css.size()) {
            size_t ps = skipCssWsAndComments(css, i);
            outCss.append(css, i, ps - i);
            if (ps >= css.size()) break;
            size_t pe = findCssPreludeEnd(css, ps);
            if (pe == std::string::npos) { outCss.append(css, ps, std::string::npos); break; }
            std::string prelude = trimASCII(css.substr(ps, pe - ps));
            if (css[pe] == ';') {
                outCss.append(css, ps, pe - ps + 1);
                i = pe + 1;
                continue;
            }
            size_t closeB = findMatchingCssBrace(css, pe);
            if (closeB == std::string::npos) { outCss.append(css, ps, std::string::npos); break; }
            std::string body = css.substr(pe + 1, closeB - pe - 1);
            if (!prelude.empty() && prelude[0] == '@') {
                outCss += prelude + " {" + rewriteStyleBlock(body) + "}";
            } else {
                std::string pLow = toLowerASCII(prelude);
                if (pLow.find(":has(") != std::string::npos ||
                    (pLow.find(":nth-child(") != std::string::npos && pLow.find(" of ") != std::string::npos)) {
                    auto sels = splitCssTopLevelList(prelude);
                    std::string newPrelude;
                    for (size_t si = 0; si < sels.size(); ++si) {
                        if (si > 0) newPrelude += ", ";
                        newPrelude += rewriteOneSelector(sels[si]);
                    }
                    outCss += newPrelude + " {" + body + "}";
                } else {
                    outCss.append(css, ps, closeB - ps + 1);
                }
            }
            i = closeB + 1;
        }
        return outCss;
    };

    std::string work;
    work.reserve(html.size() + 64);
    size_t sp = 0;
    while (sp < html.size()) {
        size_t st = lhtml.find("<style", sp);
        if (st == std::string::npos) { work.append(html, sp, html.size() - sp); break; }
        size_t gt = html.find('>', st);
        size_t en = (gt != std::string::npos) ? lhtml.find("</style>", gt + 1) : std::string::npos;
        if (gt == std::string::npos || en == std::string::npos) { work.append(html, sp, html.size() - sp); break; }
        work.append(html, sp, gt + 1 - sp);
        work += rewriteStyleBlock(html.substr(gt + 1, en - (gt + 1)));
        work.append(html, en, 8);
        sp = en + 8;
    }

    if (markerRules.empty()) return work;

    parseMiniDom(work);
    std::vector<std::pair<size_t, std::string>> injections;
    for (int ni = 0; ni < static_cast<int>(nodes.size()); ++ni) {
        std::string attrsToAdd;
        for (const auto& mr : markerRules) {
            bool matched = false;
            if (mr.isNthOf) {
                std::string lp = toLowerASCII(mr.arg);
                size_t ofPos = lp.find(" of ");
                if (ofPos != std::string::npos && nodes[static_cast<size_t>(ni)].parent >= 0) {
                    std::string anb = trimASCII(mr.arg.substr(0, ofPos));
                    std::string filt = trimASCII(mr.arg.substr(ofPos + 4));
                    if (matchSelectorList(ni, filt, 0)) {
                        int pos1 = 0;
                        const auto& sibs = nodes[static_cast<size_t>(nodes[static_cast<size_t>(ni)].parent)].children;
                        for (int sib : sibs) {
                            if (matchSelectorList(sib, filt, 0)) {
                                ++pos1;
                                if (sib == ni) break;
                            }
                        }
                        matched = matchAnPlusB(anb, pos1);
                    }
                }
            } else {
                bool rawMatch = matchRelativeHas(ni, mr.arg, 0);
                matched = mr.negateHas ? !rawMatch : rawMatch;
            }
            if (matched) attrsToAdd += " " + mr.attrName + "=\"1\"";
        }
        if (!attrsToAdd.empty()) {
            injections.push_back({nodes[static_cast<size_t>(ni)].insertPos, std::move(attrsToAdd)});
        }
    }
    std::sort(injections.begin(), injections.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (const auto& inj : injections) {
        if (inj.first <= work.size()) work.insert(inj.first, inj.second);
    }
    return work;
}

static std::string applyCssTabSize(const std::string& html) {
    std::string lhtml = toLowerASCII(html);
    if (lhtml.find("tab-size") == std::string::npos) return html;

    auto parseTabSizeValue = [](const std::string& valRaw, int& outSz) -> bool {
        std::string v = trimASCII(toLowerASCII(valRaw));
        if (v.empty()) return false;
        size_t imp = v.rfind("!important");
        if (imp != std::string::npos && imp + 10 == v.size()) v = trimASCII(v.substr(0, imp));
        char* ep = nullptr;
        double d = std::strtod(v.c_str(), &ep);
        if (!ep || ep == v.c_str() || !std::isfinite(d)) return false;
        outSz = std::clamp(static_cast<int>(std::lround(d)), 0, 32);
        return true;
    };

    std::vector<std::pair<std::string, int>> tabRules;
    std::function<void(const std::string&)> scanCss = [&](const std::string& css) {
        size_t i = 0;
        while (i < css.size()) {
            size_t ps = skipCssWsAndComments(css, i);
            if (ps >= css.size()) break;
            size_t pe = findCssPreludeEnd(css, ps);
            if (pe == std::string::npos) break;
            std::string prelude = trimASCII(css.substr(ps, pe - ps));
            if (css[pe] == ';') { i = pe + 1; continue; }
            size_t closeB = findMatchingCssBrace(css, pe);
            if (closeB == std::string::npos) break;
            std::string body = css.substr(pe + 1, closeB - pe - 1);
            if (!prelude.empty() && prelude[0] == '@') {
                scanCss(body);
            } else {
                for (const auto& d : splitCssDeclarations(body)) {
                    size_t colPos = d.find(':');
                    if (colPos == std::string::npos) continue;
                    std::string p = toLowerASCII(trimASCII(d.substr(0, colPos)));
                    if (p == "tab-size" || p == "-moz-tab-size" || p == "-o-tab-size") {
                        int sz = 8;
                        if (parseTabSizeValue(d.substr(colPos + 1), sz)) {
                            for (const auto& sel : splitCssTopLevelList(prelude)) {
                                tabRules.push_back({trimASCII(sel), sz});
                            }
                        }
                    }
                }
            }
            i = closeB + 1;
        }
    };

    size_t sp = 0;
    while (sp < html.size()) {
        size_t st = lhtml.find("<style", sp);
        if (st == std::string::npos) break;
        size_t gt = html.find('>', st);
        size_t en = (gt != std::string::npos) ? lhtml.find("</style>", gt + 1) : std::string::npos;
        if (gt == std::string::npos || en == std::string::npos) break;
        scanCss(html.substr(gt + 1, en - (gt + 1)));
        sp = en + 8;
    }

    std::string out;
    out.reserve(html.size() + 64);
    std::vector<HtmlTagFrame> stack;
    std::vector<int> tabStack;
    std::vector<bool> expandStack;
    int col = 0;
    bool inRawTag = false;
    std::string rawTagName;
    size_t i = 0;
    while (i < html.size()) {
        if (html[i] == '<') {
            if (html.compare(i, 4, "<!--") == 0) {
                size_t ce = html.find("-->", i + 4);
                if (ce == std::string::npos) { out.append(html, i, std::string::npos); break; }
                out.append(html, i, ce + 3 - i);
                i = ce + 3;
                continue;
            }
            size_t gt = html.find('>', i + 1);
            if (gt == std::string::npos) { out.append(html, i, std::string::npos); break; }
            std::string tagStr = html.substr(i, gt - i + 1);
            if (tagStr.size() >= 3 && tagStr[1] == '/') {
                size_t ns = 2;
                while (ns < tagStr.size() && std::isspace(static_cast<unsigned char>(tagStr[ns]))) ++ns;
                size_t ne = ns;
                while (ne < tagStr.size() && (std::isalnum(static_cast<unsigned char>(tagStr[ne])) || tagStr[ne] == '-' || tagStr[ne] == '_')) ++ne;
                std::string ct = toLowerASCII(tagStr.substr(ns, ne - ns));
                if (inRawTag && ct == rawTagName) { inRawTag = false; rawTagName.clear(); }
                for (int k = static_cast<int>(stack.size()) - 1; k >= 0; --k) {
                    if (stack[static_cast<size_t>(k)].tag == ct) {
                        stack.resize(static_cast<size_t>(k));
                        tabStack.resize(static_cast<size_t>(k));
                        expandStack.resize(static_cast<size_t>(k));
                        break;
                    }
                }
                if (ct == "pre") col = 0;
                out += tagStr;
                i = gt + 1;
                continue;
            }
            if (inRawTag || (tagStr.size() >= 2 && (tagStr[1] == '!' || tagStr[1] == '?'))) {
                out += tagStr;
                i = gt + 1;
                continue;
            }
            size_t ns = 1, ne = 1;
            while (ne < tagStr.size() && (std::isalnum(static_cast<unsigned char>(tagStr[ne])) || tagStr[ne] == '-' || tagStr[ne] == '_')) ++ne;
            std::string ot = toLowerASCII(tagStr.substr(ns, ne - ns));
            bool selfClose = (tagStr.size() >= 3 && tagStr[tagStr.size() - 2] == '/') || isVoidHtmlTag(ot);
            if (ot == "script" || ot == "style" || ot == "textarea" || ot == "title") {
                if (!selfClose) { inRawTag = true; rawTagName = ot; }
                out += tagStr;
                i = gt + 1;
                continue;
            }
            svg::SvgAttrMap am = svg::parseTagAttrs(tagStr.substr(1, tagStr.size() - 2));
            HtmlTagFrame f;
            f.tag = ot;
            f.id = am.get("id");
            f.cls = am.get("class");
            int curTab = tabStack.empty() ? 8 : tabStack.back();
            bool curExpand = expandStack.empty() ? false : expandStack.back();
            if (ot == "pre") { curExpand = true; col = 0; }
            stack.push_back(f);
            bool explicitTab = false;
            for (const auto& tr : tabRules) {
                if (matchSimpleSelectorOnStack(tr.first, stack)) { curTab = tr.second; explicitTab = true; }
            }
            if (am.has("style")) {
                std::string stVal = am.get("style");
                for (const auto& d : splitCssDeclarations(stVal)) {
                    size_t colPos = d.find(':');
                    if (colPos == std::string::npos) continue;
                    std::string p = toLowerASCII(trimASCII(d.substr(0, colPos)));
                    std::string dv = d.substr(colPos + 1);
                    if (p == "tab-size" || p == "-moz-tab-size" || p == "-o-tab-size") {
                        int sz = 8;
                        if (parseTabSizeValue(dv, sz)) { curTab = sz; explicitTab = true; }
                    } else if (p == "white-space") {
                        std::string wv = toLowerASCII(trimASCII(dv));
                        if (wv == "pre" || wv == "pre-wrap" || wv == "break-spaces") curExpand = true;
                    }
                }
            }
            if (ot == "code" && explicitTab) curExpand = true;
            if (selfClose) {
                stack.pop_back();
            } else {
                tabStack.push_back(curTab);
                expandStack.push_back(curExpand);
            }
            out += tagStr;
            i = gt + 1;
        } else {
            size_t nextLt = html.find('<', i);
            if (nextLt == std::string::npos) nextLt = html.size();
            bool doExp = !inRawTag && !expandStack.empty() && expandStack.back();
            int tabSz = tabStack.empty() ? 8 : tabStack.back();
            if (!doExp) {
                out.append(html, i, nextLt - i);
            } else {
                for (size_t k = i; k < nextLt; ++k) {
                    char ch = html[k];
                    if (ch == '\t') {
                        int spaces = (tabSz <= 0) ? 0 : (tabSz - (col % tabSz));
                        out.append(static_cast<size_t>(spaces), ' ');
                        col += spaces;
                    } else if (ch == '\n' || ch == '\r') {
                        out.push_back(ch);
                        col = 0;
                    } else if (ch == '&') {
                        size_t semi = html.find(';', k + 1);
                        if (semi != std::string::npos && semi < nextLt && semi - k <= 10) {
                            out.append(html, k, semi - k + 1);
                            k = semi;
                            ++col;
                        } else {
                            out.push_back(ch);
                            ++col;
                        }
                    } else {
                        out.push_back(ch);
                        if ((static_cast<unsigned char>(ch) & 0xC0) != 0x80) ++col;
                    }
                }
            }
            i = nextLt;
        }
    }
    return out;
}

static std::string applyCssListMarkerPseudo(const std::string& html) {
    std::string lhtml = toLowerASCII(html);
    if (lhtml.find("::marker") == std::string::npos) return html;

    struct MarkerStyleRule {
        std::string liSel;
        std::string color;
        std::string fontWeight;
        std::string content;
        bool hasContent = false;
    };
    std::vector<MarkerStyleRule> rules;

    std::function<void(const std::string&)> scanCss = [&](const std::string& css) {
        size_t i = 0;
        while (i < css.size()) {
            size_t ps = skipCssWsAndComments(css, i);
            if (ps >= css.size()) break;
            size_t pe = findCssPreludeEnd(css, ps);
            if (pe == std::string::npos) break;
            std::string prelude = trimASCII(css.substr(ps, pe - ps));
            if (css[pe] == ';') { i = pe + 1; continue; }
            size_t closeB = findMatchingCssBrace(css, pe);
            if (closeB == std::string::npos) break;
            std::string body = css.substr(pe + 1, closeB - pe - 1);
            if (!prelude.empty() && prelude[0] == '@') {
                scanCss(body);
            } else if (toLowerASCII(prelude).find("::marker") != std::string::npos) {
                std::string col, fw, cnt;
                bool hasCnt = false;
                for (const auto& d : splitCssDeclarations(body)) {
                    size_t cp = d.find(':');
                    if (cp == std::string::npos) continue;
                    std::string p = toLowerASCII(trimASCII(d.substr(0, cp)));
                    std::string v = trimASCII(d.substr(cp + 1));
                    size_t imp = toLowerASCII(v).rfind("!important");
                    if (imp != std::string::npos && imp + 10 == v.size()) v = trimASCII(v.substr(0, imp));
                    if (p == "color") col = v;
                    else if (p == "font-weight") fw = v;
                    else if (p == "content") {
                        hasCnt = true;
                        if (v.size() >= 2 && ((v.front() == '"' && v.back() == '"') || (v.front() == '\'' && v.back() == '\''))) {
                            cnt = v.substr(1, v.size() - 2);
                        } else if (toLowerASCII(v) != "none" && toLowerASCII(v) != "normal") {
                            cnt = v;
                        }
                    }
                }
                if (!col.empty() || !fw.empty() || hasCnt) {
                    for (const auto& selRaw : splitCssTopLevelList(prelude)) {
                        std::string sel = trimASCII(selRaw);
                        std::string sLow = toLowerASCII(sel);
                        size_t mp = sLow.find("::marker");
                        if (mp == std::string::npos) continue;
                        std::string base = trimASCII(sel.substr(0, mp));
                        if (base.empty()) base = "li";
                        rules.push_back({base, col, fw, cnt, hasCnt});
                    }
                }
            }
            i = closeB + 1;
        }
    };

    size_t sp = 0;
    while (sp < html.size()) {
        size_t st = lhtml.find("<style", sp);
        if (st == std::string::npos) break;
        size_t gt = html.find('>', st);
        size_t en = (gt != std::string::npos) ? lhtml.find("</style>", gt + 1) : std::string::npos;
        if (gt == std::string::npos || en == std::string::npos) break;
        scanCss(html.substr(gt + 1, en - (gt + 1)));
        sp = en + 8;
    }
    if (rules.empty()) return html;

    // Walk HTML and inject styled marker span inside matching <li> tags
    std::string out;
    out.reserve(html.size() + 256);
    std::vector<HtmlTagFrame> stack;
    struct ListCtx { bool ordered = false; int nextIdx = 1; };
    std::vector<ListCtx> listStack;
    bool inRaw = false;
    std::string rawTag;
    bool anyInjected = false;
    size_t i = 0;
    while (i < html.size()) {
        if (html[i] == '<') {
            if (html.compare(i, 4, "<!--") == 0) {
                size_t ce = html.find("-->", i + 4);
                if (ce == std::string::npos) { out.append(html, i, std::string::npos); break; }
                out.append(html, i, ce + 3 - i);
                i = ce + 3;
                continue;
            }
            size_t gt = html.find('>', i + 1);
            if (gt == std::string::npos) { out.append(html, i, std::string::npos); break; }
            std::string tagStr = html.substr(i, gt - i + 1);
            if (tagStr.size() >= 3 && tagStr[1] == '/') {
                size_t ns = 2;
                while (ns < tagStr.size() && std::isspace(static_cast<unsigned char>(tagStr[ns]))) ++ns;
                size_t ne = ns;
                while (ne < tagStr.size() && (std::isalnum(static_cast<unsigned char>(tagStr[ne])) || tagStr[ne] == '-' || tagStr[ne] == '_')) ++ne;
                std::string ct = toLowerASCII(tagStr.substr(ns, ne - ns));
                if (inRaw && ct == rawTag) { inRaw = false; rawTag.clear(); }
                if ((ct == "ul" || ct == "ol") && !listStack.empty()) listStack.pop_back();
                for (int k = static_cast<int>(stack.size()) - 1; k >= 0; --k) {
                    if (stack[static_cast<size_t>(k)].tag == ct) { stack.resize(static_cast<size_t>(k)); break; }
                }
                out += tagStr;
                i = gt + 1;
                continue;
            }
            if (inRaw || (tagStr.size() >= 2 && (tagStr[1] == '!' || tagStr[1] == '?'))) {
                out += tagStr;
                i = gt + 1;
                continue;
            }
            size_t ns = 1, ne = 1;
            while (ne < tagStr.size() && (std::isalnum(static_cast<unsigned char>(tagStr[ne])) || tagStr[ne] == '-' || tagStr[ne] == '_')) ++ne;
            std::string ot = toLowerASCII(tagStr.substr(ns, ne - ns));
            bool selfClose = (tagStr.size() >= 3 && tagStr[tagStr.size() - 2] == '/') || isVoidHtmlTag(ot);
            if (ot == "script" || ot == "style" || ot == "textarea" || ot == "title") {
                if (!selfClose) { inRaw = true; rawTag = ot; }
                out += tagStr;
                i = gt + 1;
                continue;
            }
            svg::SvgAttrMap am = svg::parseTagAttrs(tagStr.substr(1, tagStr.size() - 2));
            HtmlTagFrame f;
            f.tag = ot; f.id = am.get("id"); f.cls = am.get("class");
            if (ot == "ul") listStack.push_back({false, 1});
            else if (ot == "ol") {
                int stIdx = am.has("start") ? std::atoi(am.get("start").c_str()) : 1;
                listStack.push_back({true, stIdx});
            }
            stack.push_back(f);
            std::string spanInject;
            if (ot == "li") {
                int idx = 1;
                bool isOrd = false;
                if (!listStack.empty()) {
                    isOrd = listStack.back().ordered;
                    if (am.has("value")) listStack.back().nextIdx = std::atoi(am.get("value").c_str());
                    idx = listStack.back().nextIdx++;
                }
                std::string col, fw, cnt;
                bool hasCnt = false, matched = false;
                for (const auto& r : rules) {
                    if (matchSimpleSelectorOnStack(r.liSel, stack)) {
                        matched = true;
                        if (!r.color.empty()) col = r.color;
                        if (!r.fontWeight.empty()) fw = r.fontWeight;
                        if (r.hasContent) { hasCnt = true; cnt = r.content; }
                    }
                }
                if (matched) {
                    std::string mkTxt = hasCnt ? cnt : (isOrd ? (std::to_string(idx) + ".") : std::string("\xE2\x80\xA2"));
                    std::string stCss = "display:inline-block;margin-right:6px;";
                    if (!col.empty()) stCss += "color:" + col + ";";
                    if (!fw.empty()) stCss += "font-weight:" + fw + ";";
                    std::string newTag = tagStr;
                    size_t ins = (newTag.size() >= 3 && newTag[newTag.size() - 2] == '/') ? (newTag.size() - 2) : (newTag.size() - 1);
                    newTag.insert(ins, " data-mw-mk=\"1\"");
                    out += newTag;
                    if (!mkTxt.empty()) {
                        spanInject = "<span class=\"__mw-mk\" style=\"" + stCss + "\">" + escapeHtml(mkTxt) + "</span>";
                    }
                    anyInjected = true;
                    if (selfClose) stack.pop_back();
                    out += spanInject;
                    i = gt + 1;
                    continue;
                }
            }
            if (selfClose) stack.pop_back();
            out += tagStr;
            i = gt + 1;
        } else {
            size_t nextLt = html.find('<', i);
            if (nextLt == std::string::npos) nextLt = html.size();
            out.append(html, i, nextLt - i);
            i = nextLt;
        }
    }
    if (!anyInjected) return html;
    std::string lout = toLowerASCII(out);
    size_t headEnd = lout.find("</head>");
    std::string hideRule = "<style>li[data-mw-mk=\"1\"]{list-style-type:none !important;list-style:none !important;}</style>";
    if (headEnd != std::string::npos) out.insert(headEnd, hideRule);
    else out = hideRule + out;
    return out;
}

static std::string applyCssScrollSnapMarkers(const std::string& html) {
    std::string lhtml = toLowerASCII(html);
    if (lhtml.find("scroll-snap-type") == std::string::npos &&
        lhtml.find("scroll-snap-align") == std::string::npos) return html;

    int docSnapMode = 0; // 0=none, 1=proximity, 2=mandatory
    std::vector<std::pair<std::string, std::string>> alignRules;

    auto parseSnapType = [](const std::string& valRaw) -> int {
        std::string v = toLowerASCII(trimASCII(valRaw));
        if (v.empty() || v == "none") return 0;
        bool yAxis = (v.find("y") != std::string::npos || v.find("block") != std::string::npos || v.find("both") != std::string::npos);
        if (!yAxis) return 0;
        if (v.find("mandatory") != std::string::npos) return 2;
        if (v.find("proximity") != std::string::npos) return 1;
        return 1;
    };
    auto parseSnapAlign = [](const std::string& valRaw) -> std::string {
        std::string v = toLowerASCII(trimASCII(valRaw));
        if (v.find("center") != std::string::npos) return "center";
        if (v.find("end") != std::string::npos) return "end";
        if (v.find("start") != std::string::npos) return "start";
        return {};
    };

    std::function<void(const std::string&)> scanCss = [&](const std::string& css) {
        size_t i = 0;
        while (i < css.size()) {
            size_t ps = skipCssWsAndComments(css, i);
            if (ps >= css.size()) break;
            size_t pe = findCssPreludeEnd(css, ps);
            if (pe == std::string::npos) break;
            std::string prelude = trimASCII(css.substr(ps, pe - ps));
            if (css[pe] == ';') { i = pe + 1; continue; }
            size_t closeB = findMatchingCssBrace(css, pe);
            if (closeB == std::string::npos) break;
            std::string body = css.substr(pe + 1, closeB - pe - 1);
            if (!prelude.empty() && prelude[0] == '@') {
                scanCss(body);
            } else {
                for (const auto& d : splitCssDeclarations(body)) {
                    size_t cp = d.find(':');
                    if (cp == std::string::npos) continue;
                    std::string p = toLowerASCII(trimASCII(d.substr(0, cp)));
                    std::string v = trimASCII(d.substr(cp + 1));
                    if (p == "scroll-snap-type") {
                        int m = parseSnapType(v);
                        if (m > docSnapMode) docSnapMode = m;
                    } else if (p == "scroll-snap-align") {
                        std::string a = parseSnapAlign(v);
                        if (!a.empty()) {
                            for (const auto& sel : splitCssTopLevelList(prelude)) {
                                alignRules.push_back({trimASCII(sel), a});
                            }
                        }
                    }
                }
            }
            i = closeB + 1;
        }
    };

    size_t sp = 0;
    while (sp < html.size()) {
        size_t st = lhtml.find("<style", sp);
        if (st == std::string::npos) break;
        size_t gt = html.find('>', st);
        size_t en = (gt != std::string::npos) ? lhtml.find("</style>", gt + 1) : std::string::npos;
        if (gt == std::string::npos || en == std::string::npos) break;
        scanCss(html.substr(gt + 1, en - (gt + 1)));
        sp = en + 8;
    }

    std::string out;
    out.reserve(html.size() + 128);
    std::vector<HtmlTagFrame> stack;
    bool inRaw = false;
    std::string rawTag;
    size_t i = 0;
    while (i < html.size()) {
        if (html[i] == '<') {
            if (html.compare(i, 4, "<!--") == 0) {
                size_t ce = html.find("-->", i + 4);
                if (ce == std::string::npos) { out.append(html, i, std::string::npos); break; }
                out.append(html, i, ce + 3 - i);
                i = ce + 3;
                continue;
            }
            size_t gt = html.find('>', i + 1);
            if (gt == std::string::npos) { out.append(html, i, std::string::npos); break; }
            std::string tagStr = html.substr(i, gt - i + 1);
            if (tagStr.size() >= 3 && tagStr[1] == '/') {
                size_t ns = 2;
                while (ns < tagStr.size() && std::isspace(static_cast<unsigned char>(tagStr[ns]))) ++ns;
                size_t ne = ns;
                while (ne < tagStr.size() && (std::isalnum(static_cast<unsigned char>(tagStr[ne])) || tagStr[ne] == '-' || tagStr[ne] == '_')) ++ne;
                std::string ct = toLowerASCII(tagStr.substr(ns, ne - ns));
                if (inRaw && ct == rawTag) { inRaw = false; rawTag.clear(); }
                for (int k = static_cast<int>(stack.size()) - 1; k >= 0; --k) {
                    if (stack[static_cast<size_t>(k)].tag == ct) { stack.resize(static_cast<size_t>(k)); break; }
                }
                out += tagStr;
                i = gt + 1;
                continue;
            }
            if (inRaw || (tagStr.size() >= 2 && (tagStr[1] == '!' || tagStr[1] == '?'))) {
                out += tagStr;
                i = gt + 1;
                continue;
            }
            size_t ns = 1, ne = 1;
            while (ne < tagStr.size() && (std::isalnum(static_cast<unsigned char>(tagStr[ne])) || tagStr[ne] == '-' || tagStr[ne] == '_')) ++ne;
            std::string ot = toLowerASCII(tagStr.substr(ns, ne - ns));
            bool selfClose = (tagStr.size() >= 3 && tagStr[tagStr.size() - 2] == '/') || isVoidHtmlTag(ot);
            if (ot == "script" || ot == "style" || ot == "textarea" || ot == "title") {
                if (!selfClose) { inRaw = true; rawTag = ot; }
                out += tagStr;
                i = gt + 1;
                continue;
            }
            svg::SvgAttrMap am = svg::parseTagAttrs(tagStr.substr(1, tagStr.size() - 2));
            HtmlTagFrame f;
            f.tag = ot; f.id = am.get("id"); f.cls = am.get("class");
            stack.push_back(f);
            std::string alignVal;
            for (const auto& ar : alignRules) {
                if (matchSimpleSelectorOnStack(ar.first, stack)) alignVal = ar.second;
            }
            if (am.has("style")) {
                for (const auto& d : splitCssDeclarations(am.get("style"))) {
                    size_t cp = d.find(':');
                    if (cp == std::string::npos) continue;
                    std::string p = toLowerASCII(trimASCII(d.substr(0, cp)));
                    std::string v = trimASCII(d.substr(cp + 1));
                    if (p == "scroll-snap-type") {
                        int m = parseSnapType(v);
                        if (m > docSnapMode) docSnapMode = m;
                    } else if (p == "scroll-snap-align") {
                        std::string a = parseSnapAlign(v);
                        if (!a.empty()) alignVal = a;
                    }
                }
            }
            if (!alignVal.empty()) {
                size_t ins = (tagStr.size() >= 3 && tagStr[tagStr.size() - 2] == '/') ? (tagStr.size() - 2) : (tagStr.size() - 1);
                tagStr.insert(ins, " data-mw-snap-align=\"" + alignVal + "\"");
            }
            if (selfClose) stack.pop_back();
            out += tagStr;
            i = gt + 1;
        } else {
            size_t nextLt = html.find('<', i);
            if (nextLt == std::string::npos) nextLt = html.size();
            out.append(html, i, nextLt - i);
            i = nextLt;
        }
    }
    if (docSnapMode > 0) {
        std::string marker = (docSnapMode == 2) ? " data-mw-snap-type=\"mandatory\"" : " data-mw-snap-type=\"proximity\"";
        std::string lout = toLowerASCII(out);
        size_t bp = lout.find("<body");
        if (bp != std::string::npos) {
            size_t bgt = out.find('>', bp);
            if (bgt != std::string::npos) out.insert(bgt, marker);
        } else {
            out = "<div" + marker + "></div>" + out;
        }
    }
    return out;
}

static std::string applyCssCounterStyles(const std::string& html) {
    std::string lhtml = toLowerASCII(html);
    if (lhtml.find("@counter-style") == std::string::npos) return html;

    struct CounterStyleDef {
        std::string system = "symbolic";
        int fixedStart = 1;
        std::vector<std::string> symbols;
        std::vector<std::pair<int, std::string>> additiveSymbols;
        std::string prefix;
        std::string suffix = ". ";
        int padLen = 0;
        std::string padSym;
    };

    auto parseSymbolTokens = [](const std::string& raw) -> std::vector<std::string> {
        std::vector<std::string> toks;
        size_t i = 0;
        while (i < raw.size()) {
            while (i < raw.size() && std::isspace(static_cast<unsigned char>(raw[i]))) ++i;
            if (i >= raw.size()) break;
            if (raw[i] == '"' || raw[i] == '\'') {
                char q = raw[i++];
                std::string tok;
                while (i < raw.size() && raw[i] != q) {
                    if (raw[i] == '\\' && i + 1 < raw.size()) { tok.push_back(raw[++i]); ++i; continue; }
                    tok.push_back(raw[i++]);
                }
                if (i < raw.size()) ++i;
                toks.push_back(std::move(tok));
            } else {
                size_t st = i;
                while (i < raw.size() && !std::isspace(static_cast<unsigned char>(raw[i]))) ++i;
                toks.push_back(raw.substr(st, i - st));
            }
        }
        return toks;
    };

    auto formatCounter = [](const CounterStyleDef& def, int val) -> std::string {
        std::string body;
        std::string sys = def.system;
        size_t n = def.symbols.size();
        if (sys == "cyclic" && n > 0) {
            int idx = ((val - 1) % static_cast<int>(n) + static_cast<int>(n)) % static_cast<int>(n);
            body = def.symbols[static_cast<size_t>(idx)];
        } else if (sys == "fixed" && n > 0) {
            int idx = val - def.fixedStart;
            body = (idx >= 0 && idx < static_cast<int>(n)) ? def.symbols[static_cast<size_t>(idx)] : std::to_string(val);
        } else if (sys == "symbolic" && n > 0 && val >= 1) {
            size_t idx = static_cast<size_t>((val - 1) % static_cast<int>(n));
            int rep = std::min(16, (val - 1) / static_cast<int>(n) + 1);
            for (int r = 0; r < rep; ++r) body += def.symbols[idx];
        } else if (sys == "alphabetic" && n >= 2 && val >= 1) {
            int v = val;
            while (v > 0) {
                --v;
                body = def.symbols[static_cast<size_t>(v % static_cast<int>(n))] + body;
                v /= static_cast<int>(n);
            }
        } else if (sys == "numeric" && n >= 2) {
            if (val == 0) body = def.symbols[0];
            else {
                bool neg = val < 0;
                int v = neg ? -val : val;
                while (v > 0) {
                    body = def.symbols[static_cast<size_t>(v % static_cast<int>(n))] + body;
                    v /= static_cast<int>(n);
                }
                if (neg) body = "-" + body;
            }
        } else if (sys == "additive" && !def.additiveSymbols.empty() && val >= 0) {
            if (val == 0) {
                bool foundZero = false;
                for (const auto& kv : def.additiveSymbols) {
                    if (kv.first == 0) { body = kv.second; foundZero = true; break; }
                }
                if (!foundZero) body = std::to_string(val);
            } else {
                int rem = val;
                int guard = 0;
                for (const auto& kv : def.additiveSymbols) {
                    if (kv.first <= 0) continue;
                    while (rem >= kv.first && guard++ < 64) {
                        body += kv.second;
                        rem -= kv.first;
                    }
                }
                if (rem != 0) body = std::to_string(val);
            }
        } else {
            body = std::to_string(val);
        }
        if (def.padLen > 0 && !def.padSym.empty()) {
            while (static_cast<int>(body.size()) < def.padLen) body = def.padSym + body;
        }
        return def.prefix + body + def.suffix;
    };

    std::unordered_map<std::string, CounterStyleDef> defs;
    std::vector<std::pair<std::string, std::string>> styleRules;

    std::function<std::string(const std::string&)> processCss = [&](const std::string& css) -> std::string {
        std::string outCss;
        outCss.reserve(css.size());
        size_t i = 0;
        while (i < css.size()) {
            size_t ps = skipCssWsAndComments(css, i);
            outCss.append(css, i, ps - i);
            if (ps >= css.size()) break;
            size_t pe = findCssPreludeEnd(css, ps);
            if (pe == std::string::npos) { outCss.append(css, ps, std::string::npos); break; }
            std::string prelude = trimASCII(css.substr(ps, pe - ps));
            if (css[pe] == ';') { outCss.append(css, ps, pe - ps + 1); i = pe + 1; continue; }
            size_t closeB = findMatchingCssBrace(css, pe);
            if (closeB == std::string::npos) { outCss.append(css, ps, std::string::npos); break; }
            std::string body = css.substr(pe + 1, closeB - pe - 1);
            std::string pLow = toLowerASCII(prelude);
            if (pLow.rfind("@counter-style", 0) == 0 && pLow.size() > 14 && std::isspace(static_cast<unsigned char>(pLow[14]))) {
                std::string name = toLowerASCII(trimASCII(prelude.substr(14)));
                CounterStyleDef def;
                for (const auto& d : splitCssDeclarations(body)) {
                    size_t cp = d.find(':');
                    if (cp == std::string::npos) continue;
                    std::string p = toLowerASCII(trimASCII(d.substr(0, cp)));
                    std::string v = trimASCII(d.substr(cp + 1));
                    if (p == "system") {
                        auto ts = parseSymbolTokens(toLowerASCII(v));
                        if (!ts.empty()) def.system = ts[0];
                        if (ts.size() >= 2 && def.system == "fixed") def.fixedStart = std::atoi(ts[1].c_str());
                    } else if (p == "symbols") {
                        def.symbols = parseSymbolTokens(v);
                    } else if (p == "additive-symbols") {
                        for (const auto& pairRaw : splitCssTopLevelList(v)) {
                            auto ts = parseSymbolTokens(pairRaw);
                            if (ts.size() >= 2) def.additiveSymbols.push_back({std::atoi(ts[0].c_str()), ts[1]});
                        }
                        std::sort(def.additiveSymbols.begin(), def.additiveSymbols.end(),
                                  [](const auto& a, const auto& b) { return a.first > b.first; });
                    } else if (p == "prefix") {
                        auto ts = parseSymbolTokens(v);
                        def.prefix = ts.empty() ? std::string() : ts[0];
                    } else if (p == "suffix") {
                        auto ts = parseSymbolTokens(v);
                        def.suffix = ts.empty() ? std::string() : ts[0];
                    } else if (p == "pad") {
                        auto ts = parseSymbolTokens(v);
                        if (ts.size() >= 2) { def.padLen = std::clamp(std::atoi(ts[0].c_str()), 0, 16); def.padSym = ts[1]; }
                    }
                }
                if (!name.empty()) defs[name] = std::move(def);
                i = closeB + 1;
                continue;
            }
            if (!prelude.empty() && prelude[0] == '@') {
                outCss += prelude + " {" + processCss(body) + "}";
            } else {
                for (const auto& d : splitCssDeclarations(body)) {
                    size_t cp = d.find(':');
                    if (cp == std::string::npos) continue;
                    std::string p = toLowerASCII(trimASCII(d.substr(0, cp)));
                    std::string v = toLowerASCII(trimASCII(d.substr(cp + 1)));
                    size_t imp = v.rfind("!important");
                    if (imp != std::string::npos && imp + 10 == v.size()) v = trimASCII(v.substr(0, imp));
                    if (p == "list-style-type" || p == "list-style") {
                        auto ts = parseSymbolTokens(v);
                        for (const auto& t : ts) {
                            if (defs.count(t)) {
                                for (const auto& sel : splitCssTopLevelList(prelude)) {
                                    styleRules.push_back({trimASCII(sel), t});
                                }
                                break;
                            }
                        }
                    }
                }
                outCss.append(css, ps, closeB - ps + 1);
            }
            i = closeB + 1;
        }
        return outCss;
    };

    std::string work;
    work.reserve(html.size());
    size_t sp = 0;
    while (sp < html.size()) {
        size_t st = lhtml.find("<style", sp);
        if (st == std::string::npos) { work.append(html, sp, html.size() - sp); break; }
        size_t gt = html.find('>', st);
        size_t en = (gt != std::string::npos) ? lhtml.find("</style>", gt + 1) : std::string::npos;
        if (gt == std::string::npos || en == std::string::npos) { work.append(html, sp, html.size() - sp); break; }
        work.append(html, sp, gt + 1 - sp);
        work += processCss(html.substr(gt + 1, en - (gt + 1)));
        work.append(html, en, 8);
        sp = en + 8;
    }
    if (defs.empty()) return work;

    std::string out;
    out.reserve(work.size() + 256);
    std::vector<HtmlTagFrame> stack;
    struct CsListCtx { std::string csName; int nextVal = 1; int step = 1; };
    std::vector<CsListCtx> listStack;
    bool inRaw = false;
    std::string rawTag;
    bool anyInjected = false;
    size_t i = 0;
    while (i < work.size()) {
        if (work[i] == '<') {
            if (work.compare(i, 4, "<!--") == 0) {
                size_t ce = work.find("-->", i + 4);
                if (ce == std::string::npos) { out.append(work, i, std::string::npos); break; }
                out.append(work, i, ce + 3 - i);
                i = ce + 3;
                continue;
            }
            size_t gt = work.find('>', i + 1);
            if (gt == std::string::npos) { out.append(work, i, std::string::npos); break; }
            std::string tagStr = work.substr(i, gt - i + 1);
            if (tagStr.size() >= 3 && tagStr[1] == '/') {
                size_t ns = 2;
                while (ns < tagStr.size() && std::isspace(static_cast<unsigned char>(tagStr[ns]))) ++ns;
                size_t ne = ns;
                while (ne < tagStr.size() && (std::isalnum(static_cast<unsigned char>(tagStr[ne])) || tagStr[ne] == '-' || tagStr[ne] == '_')) ++ne;
                std::string ct = toLowerASCII(tagStr.substr(ns, ne - ns));
                if (inRaw && ct == rawTag) { inRaw = false; rawTag.clear(); }
                if ((ct == "ul" || ct == "ol") && !listStack.empty()) listStack.pop_back();
                for (int k = static_cast<int>(stack.size()) - 1; k >= 0; --k) {
                    if (stack[static_cast<size_t>(k)].tag == ct) { stack.resize(static_cast<size_t>(k)); break; }
                }
                out += tagStr;
                i = gt + 1;
                continue;
            }
            if (inRaw || (tagStr.size() >= 2 && (tagStr[1] == '!' || tagStr[1] == '?'))) {
                out += tagStr;
                i = gt + 1;
                continue;
            }
            size_t ns = 1, ne = 1;
            while (ne < tagStr.size() && (std::isalnum(static_cast<unsigned char>(tagStr[ne])) || tagStr[ne] == '-' || tagStr[ne] == '_')) ++ne;
            std::string ot = toLowerASCII(tagStr.substr(ns, ne - ns));
            std::string inner = tagStr.substr(1, tagStr.size() - 2);
            bool selfClose = (tagStr.size() >= 3 && tagStr[tagStr.size() - 2] == '/') || isVoidHtmlTag(ot);
            if (ot == "script" || ot == "style" || ot == "textarea" || ot == "title") {
                if (!selfClose) { inRaw = true; rawTag = ot; }
                out += tagStr;
                i = gt + 1;
                continue;
            }
            svg::SvgAttrMap am = svg::parseTagAttrs(inner);
            HtmlTagFrame f;
            f.tag = ot; f.id = am.get("id"); f.cls = am.get("class");
            stack.push_back(f);
            std::string matchedCs;
            for (const auto& sr : styleRules) {
                if (matchSimpleSelectorOnStack(sr.first, stack)) matchedCs = sr.second;
            }
            if (am.has("style")) {
                for (const auto& d : splitCssDeclarations(am.get("style"))) {
                    size_t cp = d.find(':');
                    if (cp == std::string::npos) continue;
                    std::string p = toLowerASCII(trimASCII(d.substr(0, cp)));
                    if (p == "list-style-type" || p == "list-style") {
                        for (const auto& t : parseSymbolTokens(toLowerASCII(d.substr(cp + 1)))) {
                            if (defs.count(t)) { matchedCs = t; break; }
                        }
                    }
                }
            }
            if (ot == "ul" || ot == "ol") {
                CsListCtx lc;
                lc.csName = matchedCs;
                bool rev = rawTagHasBooleanAttr(inner, "reversed");
                lc.step = rev ? -1 : 1;
                lc.nextVal = am.has("start") ? std::atoi(am.get("start").c_str()) : 1;
                listStack.push_back(std::move(lc));
            }
            if (ot == "li") {
                int val = 1;
                std::string csName = matchedCs;
                if (!listStack.empty()) {
                    if (am.has("value")) listStack.back().nextVal = std::atoi(am.get("value").c_str());
                    val = listStack.back().nextVal;
                    listStack.back().nextVal += listStack.back().step;
                    if (csName.empty()) csName = listStack.back().csName;
                }
                auto dit = defs.find(csName);
                if (dit != defs.end()) {
                    std::string mk = formatCounter(dit->second, val);
                    std::string newTag = tagStr;
                    size_t ins = (newTag.size() >= 3 && newTag[newTag.size() - 2] == '/') ? (newTag.size() - 2) : (newTag.size() - 1);
                    newTag.insert(ins, " data-mw-cs=\"1\"");
                    out += newTag + "<span class=\"__mw-cs\" style=\"display:inline-block;margin-right:5px;\">" + escapeHtml(mk) + "</span>";
                    anyInjected = true;
                    if (selfClose) stack.pop_back();
                    i = gt + 1;
                    continue;
                }
            }
            if (selfClose) stack.pop_back();
            out += tagStr;
            i = gt + 1;
        } else {
            size_t nextLt = work.find('<', i);
            if (nextLt == std::string::npos) nextLt = work.size();
            out.append(work, i, nextLt - i);
            i = nextLt;
        }
    }
    if (!anyInjected) return work;
    std::string lout = toLowerASCII(out);
    size_t headEnd = lout.find("</head>");
    std::string hideRule = "<style>li[data-mw-cs=\"1\"]{list-style-type:none !important;list-style:none !important;}</style>";
    if (headEnd != std::string::npos) out.insert(headEnd, hideRule);
    else out = hideRule + out;
    return out;
}

static std::string applyCssCaretAndTextEmphasis(const std::string& html) {
    std::string lhtml = toLowerASCII(html);
    bool hasCaret = (lhtml.find("caret-color") != std::string::npos);
    bool hasTe = (lhtml.find("text-emphasis") != std::string::npos);
    if (!hasCaret && !hasTe) return html;

    auto expandTeShorthand = [](const std::string& valRaw) -> std::string {
        std::string v = trimASCII(valRaw);
        std::string st, col;
        size_t i = 0;
        while (i < v.size()) {
            while (i < v.size() && std::isspace(static_cast<unsigned char>(v[i]))) ++i;
            if (i >= v.size()) break;
            size_t stp = i;
            int pd = 0;
            while (i < v.size()) {
                if (v[i] == '(') ++pd;
                else if (v[i] == ')' && pd > 0) --pd;
                else if (pd == 0 && std::isspace(static_cast<unsigned char>(v[i]))) break;
                ++i;
            }
            std::string tok = v.substr(stp, i - stp);
            std::string lt = toLowerASCII(tok);
            if (lt == "filled" || lt == "open" || lt == "dot" || lt == "circle" ||
                lt == "double-circle" || lt == "triangle" || lt == "sesame" || lt == "none") {
                if (!st.empty()) st.push_back(' ');
                st += lt;
            } else {
                col = tok;
            }
        }
        std::string out;
        if (!st.empty()) out += "text-emphasis-style:" + st + ";";
        if (!col.empty()) out += "text-emphasis-color:" + col + ";";
        return out;
    };

    std::vector<std::pair<std::string, std::string>> caretRules;
    std::function<std::string(const std::string&)> rewriteCss = [&](const std::string& css) -> std::string {
        std::string outCss;
        outCss.reserve(css.size() + 32);
        size_t i = 0;
        while (i < css.size()) {
            size_t ps = skipCssWsAndComments(css, i);
            outCss.append(css, i, ps - i);
            if (ps >= css.size()) break;
            size_t pe = findCssPreludeEnd(css, ps);
            if (pe == std::string::npos) { outCss.append(css, ps, std::string::npos); break; }
            std::string prelude = trimASCII(css.substr(ps, pe - ps));
            if (css[pe] == ';') { outCss.append(css, ps, pe - ps + 1); i = pe + 1; continue; }
            size_t closeB = findMatchingCssBrace(css, pe);
            if (closeB == std::string::npos) { outCss.append(css, ps, std::string::npos); break; }
            std::string body = css.substr(pe + 1, closeB - pe - 1);
            if (!prelude.empty() && prelude[0] == '@') {
                outCss += prelude + " {" + rewriteCss(body) + "}";
            } else {
                std::string newBody;
                bool touched = false;
                for (const auto& d : splitCssDeclarations(body)) {
                    size_t cp = d.find(':');
                    if (cp == std::string::npos) { newBody += d + ";"; continue; }
                    std::string p = toLowerASCII(trimASCII(d.substr(0, cp)));
                    std::string v = trimASCII(d.substr(cp + 1));
                    if (p == "caret-color") {
                        for (const auto& sel : splitCssTopLevelList(prelude)) {
                            caretRules.push_back({trimASCII(sel), v});
                        }
                        newBody += d + ";";
                    } else if (p == "text-emphasis") {
                        std::string ex = expandTeShorthand(v);
                        if (!ex.empty()) { newBody += ex; touched = true; }
                        else newBody += d + ";";
                    } else {
                        newBody += d + ";";
                    }
                }
                if (touched) outCss += prelude + " {" + newBody + "}";
                else outCss.append(css, ps, closeB - ps + 1);
            }
            i = closeB + 1;
        }
        return outCss;
    };

    std::string work;
    work.reserve(html.size() + 32);
    size_t sp = 0;
    while (sp < html.size()) {
        size_t st = lhtml.find("<style", sp);
        if (st == std::string::npos) { work.append(html, sp, html.size() - sp); break; }
        size_t gt = html.find('>', st);
        size_t en = (gt != std::string::npos) ? lhtml.find("</style>", gt + 1) : std::string::npos;
        if (gt == std::string::npos || en == std::string::npos) { work.append(html, sp, html.size() - sp); break; }
        work.append(html, sp, gt + 1 - sp);
        work += rewriteCss(html.substr(gt + 1, en - (gt + 1)));
        work.append(html, en, 8);
        sp = en + 8;
    }

    if (!hasCaret && toLowerASCII(work).find("text-emphasis:") == std::string::npos) return work;

    std::string out;
    out.reserve(work.size() + 64);
    std::vector<HtmlTagFrame> stack;
    bool inRaw = false;
    std::string rawTag;
    size_t i = 0;
    while (i < work.size()) {
        if (work[i] == '<') {
            if (work.compare(i, 4, "<!--") == 0) {
                size_t ce = work.find("-->", i + 4);
                if (ce == std::string::npos) { out.append(work, i, std::string::npos); break; }
                out.append(work, i, ce + 3 - i);
                i = ce + 3;
                continue;
            }
            size_t gt = work.find('>', i + 1);
            if (gt == std::string::npos) { out.append(work, i, std::string::npos); break; }
            std::string tagStr = work.substr(i, gt - i + 1);
            if (tagStr.size() >= 3 && tagStr[1] == '/') {
                size_t ns = 2;
                while (ns < tagStr.size() && std::isspace(static_cast<unsigned char>(tagStr[ns]))) ++ns;
                size_t ne = ns;
                while (ne < tagStr.size() && (std::isalnum(static_cast<unsigned char>(tagStr[ne])) || tagStr[ne] == '-' || tagStr[ne] == '_')) ++ne;
                std::string ct = toLowerASCII(tagStr.substr(ns, ne - ns));
                if (inRaw && ct == rawTag) { inRaw = false; rawTag.clear(); }
                for (int k = static_cast<int>(stack.size()) - 1; k >= 0; --k) {
                    if (stack[static_cast<size_t>(k)].tag == ct) { stack.resize(static_cast<size_t>(k)); break; }
                }
                out += tagStr;
                i = gt + 1;
                continue;
            }
            if (inRaw || (tagStr.size() >= 2 && (tagStr[1] == '!' || tagStr[1] == '?'))) {
                out += tagStr;
                i = gt + 1;
                continue;
            }
            size_t ns = 1, ne = 1;
            while (ne < tagStr.size() && (std::isalnum(static_cast<unsigned char>(tagStr[ne])) || tagStr[ne] == '-' || tagStr[ne] == '_')) ++ne;
            std::string ot = toLowerASCII(tagStr.substr(ns, ne - ns));
            bool selfClose = (tagStr.size() >= 3 && tagStr[tagStr.size() - 2] == '/') || isVoidHtmlTag(ot);
            if (ot == "script" || ot == "style" || ot == "title") {
                if (!selfClose) { inRaw = true; rawTag = ot; }
                out += tagStr;
                i = gt + 1;
                continue;
            }
            svg::SvgAttrMap am = svg::parseTagAttrs(tagStr.substr(1, tagStr.size() - 2));
            HtmlTagFrame f; f.tag = ot; f.id = am.get("id"); f.cls = am.get("class");
            stack.push_back(f);
            std::string caretVal;
            for (const auto& cr : caretRules) {
                if (matchSimpleSelectorOnStack(cr.first, stack)) caretVal = cr.second;
            }
            if (am.has("style")) {
                std::string stStr = am.get("style");
                std::string stLow = toLowerASCII(stStr);
                if (stLow.find("caret-color") != std::string::npos) {
                    for (const auto& d : splitCssDeclarations(stStr)) {
                        size_t cp = d.find(':');
                        if (cp != std::string::npos && toLowerASCII(trimASCII(d.substr(0, cp))) == "caret-color") {
                            caretVal = trimASCII(d.substr(cp + 1));
                        }
                    }
                }
                if (stLow.find("text-emphasis:") != std::string::npos) {
                    std::string newSt;
                    for (const auto& d : splitCssDeclarations(stStr)) {
                        size_t cp = d.find(':');
                        if (cp != std::string::npos && toLowerASCII(trimASCII(d.substr(0, cp))) == "text-emphasis") {
                            newSt += expandTeShorthand(d.substr(cp + 1));
                        } else {
                            newSt += d + ";";
                        }
                    }
                    std::string ltag = toLowerASCII(tagStr);
                    size_t stPos = ltag.find("style=");
                    if (stPos != std::string::npos && stPos + 6 < tagStr.size()) {
                        char q = tagStr[stPos + 6];
                        if (q == '"' || q == '\'') {
                            size_t qe = tagStr.find(q, stPos + 7);
                            if (qe != std::string::npos) tagStr.replace(stPos + 7, qe - (stPos + 7), newSt);
                        }
                    }
                }
            }
            if (!caretVal.empty() && (ot == "input" || ot == "textarea")) {
                uint8_t cr = 0, cg = 0, cb = 0, ca = 255;
                if (parseCssBackdropRgba(caretVal, cr, cg, cb, ca)) {
                    size_t ins = (tagStr.size() >= 3 && tagStr[tagStr.size() - 2] == '/') ? (tagStr.size() - 2) : (tagStr.size() - 1);
                    tagStr.insert(ins, " data-mw-caret=\"" + std::to_string(cr) + "," + std::to_string(cg) + "," + std::to_string(cb) + "\"");
                }
            }
            if (ot == "textarea" && !selfClose) { inRaw = true; rawTag = "textarea"; }
            if (selfClose) stack.pop_back();
            out += tagStr;
            i = gt + 1;
        } else {
            size_t nextLt = work.find('<', i);
            if (nextLt == std::string::npos) nextLt = work.size();
            out.append(work, i, nextLt - i);
            i = nextLt;
        }
    }
    return out;
}

static std::string applyCssSprint23Markers(const std::string& html) {
    std::string lhtml = toLowerASCII(html);
    bool hasPx = (lhtml.find("image-rendering") != std::string::npos);
    bool hasClamp = (lhtml.find("line-clamp") != std::string::npos);
    bool hasAlignLast = (lhtml.find("text-align-last") != std::string::npos);
    if (!hasPx && !hasClamp && !hasAlignLast) return html;

    struct Rule23 { std::string sel; std::string val; };
    std::vector<Rule23> pxRules;
    std::vector<std::pair<std::string, int>> clampRules;
    std::vector<Rule23> alignLastRules;

    std::function<std::string(const std::string&)> rewriteCss = [&](const std::string& css) -> std::string {
        std::string outCss;
        outCss.reserve(css.size() + 32);
        size_t i = 0;
        while (i < css.size()) {
            size_t ps = skipCssWsAndComments(css, i);
            outCss.append(css, i, ps - i);
            if (ps >= css.size()) break;
            size_t pe = findCssPreludeEnd(css, ps);
            if (pe == std::string::npos) { outCss.append(css, ps, std::string::npos); break; }
            std::string prelude = trimASCII(css.substr(ps, pe - ps));
            if (css[pe] == ';') { outCss.append(css, ps, pe - ps + 1); i = pe + 1; continue; }
            size_t closeB = findMatchingCssBrace(css, pe);
            if (closeB == std::string::npos) { outCss.append(css, ps, std::string::npos); break; }
            std::string body = css.substr(pe + 1, closeB - pe - 1);
            if (!prelude.empty() && prelude[0] == '@') {
                outCss += prelude + " {" + rewriteCss(body) + "}";
            } else {
                std::string newBody;
                bool touched = false;
                for (const auto& d : splitCssDeclarations(body)) {
                    size_t cp = d.find(':');
                    if (cp == std::string::npos) { newBody += d + ";"; continue; }
                    std::string p = toLowerASCII(trimASCII(d.substr(0, cp)));
                    std::string v = toLowerASCII(trimASCII(d.substr(cp + 1)));
                    size_t imp = v.rfind("!important");
                    if (imp != std::string::npos && imp + 10 == v.size()) v = trimASCII(v.substr(0, imp));
                    if (p == "image-rendering") {
                        if (v == "pixelated" || v == "crisp-edges" || v == "-webkit-optimize-contrast") {
                            for (const auto& sel : splitCssTopLevelList(prelude)) pxRules.push_back({trimASCII(sel), v});
                        }
                        newBody += d + ";";
                    } else if (p == "-webkit-line-clamp" || p == "line-clamp") {
                        int n = std::atoi(v.c_str());
                        if (n > 0) {
                            for (const auto& sel : splitCssTopLevelList(prelude)) clampRules.push_back({trimASCII(sel), n});
                        }
                        newBody += d + ";";
                    } else if (p == "text-align-last") {
                        if (v == "left" || v == "right" || v == "center" || v == "justify") {
                            for (const auto& sel : splitCssTopLevelList(prelude)) alignLastRules.push_back({trimASCII(sel), v});
                            newBody += "text-align:" + v + ";";
                            touched = true;
                        } else {
                            newBody += d + ";";
                        }
                    } else {
                        newBody += d + ";";
                    }
                }
                if (touched) outCss += prelude + " {" + newBody + "}";
                else outCss.append(css, ps, closeB - ps + 1);
            }
            i = closeB + 1;
        }
        return outCss;
    };

    std::string work;
    work.reserve(html.size() + 32);
    size_t sp = 0;
    while (sp < html.size()) {
        size_t st = lhtml.find("<style", sp);
        if (st == std::string::npos) { work.append(html, sp, html.size() - sp); break; }
        size_t gt = html.find('>', st);
        size_t en = (gt != std::string::npos) ? lhtml.find("</style>", gt + 1) : std::string::npos;
        if (gt == std::string::npos || en == std::string::npos) { work.append(html, sp, html.size() - sp); break; }
        work.append(html, sp, gt + 1 - sp);
        work += rewriteCss(html.substr(gt + 1, en - (gt + 1)));
        work.append(html, en, 8);
        sp = en + 8;
    }

    auto markPixelUrl = [](const std::string& src) -> std::string {
        if (src.empty()) return src;
        if (src.rfind("data:", 0) == 0) {
            if (src.find(";mwpx=1") != std::string::npos) return src;
            size_t b64 = toLowerASCII(src).find(";base64,");
            if (b64 != std::string::npos) {
                std::string r = src;
                r.insert(b64, ";mwpx=1");
                return r;
            }
            size_t comma = src.find(',');
            if (comma != std::string::npos) {
                std::string r = src;
                r.insert(comma, ";mwpx=1");
                return r;
            }
            return src;
        }
        if (src.find("#__mwpx") != std::string::npos) return src;
        return src + "#__mwpx";
    };

    auto replaceAttrVal = [](std::string& tagStr, const char* attr, const std::string& newVal) {
        std::string lt = toLowerASCII(tagStr);
        std::string want = std::string(attr) + "=";
        size_t p = lt.find(want);
        while (p != std::string::npos) {
            if (p > 0 && std::isspace(static_cast<unsigned char>(lt[p - 1]))) {
                size_t vs = p + want.size();
                if (vs < tagStr.size() && (tagStr[vs] == '"' || tagStr[vs] == '\'')) {
                    char q = tagStr[vs];
                    size_t ve = tagStr.find(q, vs + 1);
                    if (ve != std::string::npos) {
                        tagStr.replace(vs + 1, ve - (vs + 1), newVal);
                        return;
                    }
                }
            }
            p = lt.find(want, p + 1);
        }
    };

    std::string out;
    out.reserve(work.size() + 64);
    std::vector<HtmlTagFrame> stack;
    std::vector<int> widthStack;
    bool inRaw = false;
    std::string rawTag;
    size_t i = 0;
    while (i < work.size()) {
        if (work[i] == '<') {
            if (work.compare(i, 4, "<!--") == 0) {
                size_t ce = work.find("-->", i + 4);
                if (ce == std::string::npos) { out.append(work, i, std::string::npos); break; }
                out.append(work, i, ce + 3 - i);
                i = ce + 3;
                continue;
            }
            size_t gt = work.find('>', i + 1);
            if (gt == std::string::npos) { out.append(work, i, std::string::npos); break; }
            std::string tagStr = work.substr(i, gt - i + 1);
            if (tagStr.size() >= 3 && tagStr[1] == '/') {
                size_t ns = 2;
                while (ns < tagStr.size() && std::isspace(static_cast<unsigned char>(tagStr[ns]))) ++ns;
                size_t ne = ns;
                while (ne < tagStr.size() && (std::isalnum(static_cast<unsigned char>(tagStr[ne])) || tagStr[ne] == '-' || tagStr[ne] == '_')) ++ne;
                std::string ct = toLowerASCII(tagStr.substr(ns, ne - ns));
                if (inRaw && ct == rawTag) { inRaw = false; rawTag.clear(); }
                for (int k = static_cast<int>(stack.size()) - 1; k >= 0; --k) {
                    if (stack[static_cast<size_t>(k)].tag == ct) {
                        stack.resize(static_cast<size_t>(k));
                        widthStack.resize(static_cast<size_t>(k));
                        break;
                    }
                }
                out += tagStr;
                i = gt + 1;
                continue;
            }
            if (inRaw || (tagStr.size() >= 2 && (tagStr[1] == '!' || tagStr[1] == '?'))) {
                out += tagStr;
                i = gt + 1;
                continue;
            }
            size_t ns = 1, ne = 1;
            while (ne < tagStr.size() && (std::isalnum(static_cast<unsigned char>(tagStr[ne])) || tagStr[ne] == '-' || tagStr[ne] == '_')) ++ne;
            std::string ot = toLowerASCII(tagStr.substr(ns, ne - ns));
            bool selfClose = (tagStr.size() >= 3 && tagStr[tagStr.size() - 2] == '/') || isVoidHtmlTag(ot);
            if (ot == "script" || ot == "style" || ot == "title" || ot == "textarea") {
                if (!selfClose) { inRaw = true; rawTag = ot; }
                out += tagStr;
                i = gt + 1;
                continue;
            }
            svg::SvgAttrMap am = svg::parseTagAttrs(tagStr.substr(1, tagStr.size() - 2));
            HtmlTagFrame f; f.tag = ot; f.id = am.get("id"); f.cls = am.get("class");
            stack.push_back(f);

            int curW = widthStack.empty() ? 320 : widthStack.back();
            bool isPx = false;
            int clampN = 0;
            std::string alignLast;
            for (const auto& r : pxRules) if (matchSimpleSelectorOnStack(r.sel, stack)) isPx = true;
            for (const auto& r : clampRules) if (matchSimpleSelectorOnStack(r.first, stack)) clampN = r.second;
            for (const auto& r : alignLastRules) if (matchSimpleSelectorOnStack(r.sel, stack)) alignLast = r.val;
            if (am.has("style")) {
                std::string st = am.get("style");
                for (const auto& d : splitCssDeclarations(st)) {
                    size_t cp = d.find(':');
                    if (cp == std::string::npos) continue;
                    std::string p = toLowerASCII(trimASCII(d.substr(0, cp)));
                    std::string v = toLowerASCII(trimASCII(d.substr(cp + 1)));
                    if (p == "image-rendering" && (v == "pixelated" || v == "crisp-edges")) isPx = true;
                    else if ((p == "-webkit-line-clamp" || p == "line-clamp") && std::atoi(v.c_str()) > 0) clampN = std::atoi(v.c_str());
                    else if (p == "width" || p == "max-width") {
                        int px = std::atoi(v.c_str());
                        if (px >= 40 && px <= 2000) curW = px;
                    } else if (p == "text-align-last" && (v == "left" || v == "right" || v == "center" || v == "justify")) {
                        alignLast = v;
                    }
                }
            }
            if (!alignLast.empty()) {
                std::string st = am.has("style") ? (am.get("style") + ";text-align:" + alignLast + ";") : ("text-align:" + alignLast + ";");
                if (am.has("style")) replaceAttrVal(tagStr, "style", st);
                else {
                    size_t ins = (tagStr.size() >= 3 && tagStr[tagStr.size() - 2] == '/') ? (tagStr.size() - 2) : (tagStr.size() - 1);
                    tagStr.insert(ins, " style=\"" + st + "\"");
                }
            }
            if (isPx && ot == "img" && am.has("src")) {
                replaceAttrVal(tagStr, "src", markPixelUrl(am.get("src")));
                size_t ins = (tagStr.size() >= 3 && tagStr[tagStr.size() - 2] == '/') ? (tagStr.size() - 2) : (tagStr.size() - 1);
                tagStr.insert(ins, " data-mw-pixel=\"1\"");
            }
            if (clampN > 0 && !selfClose) {
                // Find matching close tag and clamp plain inner text cleanly at ~N lines with UTF-8 ellipsis
                std::string closeNeedle = "</" + ot + ">";
                std::string lwork = toLowerASCII(work);
                size_t closePos = lwork.find(closeNeedle, gt + 1);
                if (closePos != std::string::npos && closePos > gt + 1 && closePos - (gt + 1) < 8192) {
                    std::string inner = work.substr(gt + 1, closePos - (gt + 1));
                    std::string plain;
                    plain.reserve(inner.size());
                    bool inT = false;
                    for (char c : inner) {
                        if (c == '<') inT = true;
                        else if (c == '>') inT = false;
                        else if (!inT) plain.push_back(c);
                    }
                    plain = trimASCII(plain);
                    size_t charsPerLine = static_cast<size_t>(std::clamp(curW / 6, 18, 160));
                    size_t maxChars = static_cast<size_t>(clampN) * charsPerLine;
                    if (plain.size() > maxChars) {
                        size_t cut = maxChars;
                        size_t spBack = plain.rfind(' ', maxChars);
                        if (spBack != std::string::npos && spBack > maxChars / 2) cut = spBack;
                        std::string clamped = plain.substr(0, cut) + "\xE2\x80\xA6";
                        size_t ins = tagStr.size() - 1;
                        tagStr.insert(ins, " data-mw-clamp=\"" + std::to_string(clampN) + "\"");
                        out += tagStr + escapeHtml(clamped) + closeNeedle;
                        stack.pop_back();
                        i = closePos + closeNeedle.size();
                        continue;
                    }
                }
            }
            if (selfClose) stack.pop_back();
            else widthStack.push_back(curW);
            out += tagStr;
            i = gt + 1;
        } else {
            size_t nextLt = work.find('<', i);
            if (nextLt == std::string::npos) nextLt = work.size();
            out.append(work, i, nextLt - i);
            i = nextLt;
        }
    }
    return out;
}

static std::string applyCssSprint24Transforms(const std::string& html) {
    std::string lhtml = toLowerASCII(html);
    bool hasInit = (lhtml.find("initial-letter") != std::string::npos);
    bool hasCv = (lhtml.find("content-visibility") != std::string::npos);
    bool hasHl = (lhtml.find("::highlight(") != std::string::npos);
    if (!hasInit && !hasCv && !hasHl) return html;

    std::string hlMetas;
    std::function<std::string(const std::string&)> rewriteCss = [&](const std::string& css) -> std::string {
        std::string outCss;
        outCss.reserve(css.size() + 32);
        size_t i = 0;
        while (i < css.size()) {
            size_t ps = skipCssWsAndComments(css, i);
            outCss.append(css, i, ps - i);
            if (ps >= css.size()) break;
            size_t pe = findCssPreludeEnd(css, ps);
            if (pe == std::string::npos) { outCss.append(css, ps, std::string::npos); break; }
            std::string prelude = trimASCII(css.substr(ps, pe - ps));
            if (css[pe] == ';') { outCss.append(css, ps, pe - ps + 1); i = pe + 1; continue; }
            size_t closeB = findMatchingCssBrace(css, pe);
            if (closeB == std::string::npos) { outCss.append(css, ps, std::string::npos); break; }
            std::string body = css.substr(pe + 1, closeB - pe - 1);
            std::string pLow = toLowerASCII(prelude);
            if (!prelude.empty() && prelude[0] == '@') {
                outCss += prelude + " {" + rewriteCss(body) + "}";
            } else if (pLow.rfind("::highlight(", 0) == 0 && pLow.back() == ')') {
                std::string hlName = trimASCII(prelude.substr(12, prelude.size() - 13));
                uint8_t br = 255, bg = 240, bb = 128, ba = 255;
                int fr = -1, fg = -1, fb = -1;
                for (const auto& d : splitCssDeclarations(body)) {
                    size_t cp = d.find(':');
                    if (cp == std::string::npos) continue;
                    std::string p = toLowerASCII(trimASCII(d.substr(0, cp)));
                    std::string v = trimASCII(d.substr(cp + 1));
                    if (p == "background-color" || p == "background") {
                        parseCssBackdropRgba(v, br, bg, bb, ba);
                    } else if (p == "color") {
                        uint8_t r0 = 0, g0 = 0, b0 = 0, a0 = 255;
                        if (parseCssBackdropRgba(v, r0, g0, b0, a0)) { fr = r0; fg = g0; fb = b0; }
                    }
                }
                if (!hlName.empty()) {
                    hlMetas += "<meta name=\"mw-hl\" content=\"" + escapeHtml(hlName) + ":" +
                               std::to_string(br) + "," + std::to_string(bg) + "," + std::to_string(bb) + "," + std::to_string(ba) + ":" +
                               std::to_string(fr) + "," + std::to_string(fg) + "," + std::to_string(fb) + "\">";
                }
            } else {
                std::string newBody;
                bool touched = false;
                for (const auto& d : splitCssDeclarations(body)) {
                    size_t cp = d.find(':');
                    if (cp == std::string::npos) { newBody += d + ";"; continue; }
                    std::string p = toLowerASCII(trimASCII(d.substr(0, cp)));
                    std::string v = toLowerASCII(trimASCII(d.substr(cp + 1)));
                    size_t imp = v.rfind("!important");
                    if (imp != std::string::npos && imp + 10 == v.size()) v = trimASCII(v.substr(0, imp));
                    if (p == "content-visibility" && v == "hidden") {
                        newBody += "display:none !important;";
                        touched = true;
                    } else if (p == "initial-letter") {
                        double lines = std::strtod(v.c_str(), nullptr);
                        if (lines >= 1.0 && lines <= 12.0) {
                            int px = static_cast<int>(std::lround(lines * 18.0));
                            newBody += "font-size:" + std::to_string(px) + "px;line-height:0.9;float:left;margin-right:6px;font-weight:bold;";
                            touched = true;
                        } else {
                            newBody += d + ";";
                        }
                    } else {
                        newBody += d + ";";
                    }
                }
                if (touched) outCss += prelude + " {" + newBody + "}";
                else outCss.append(css, ps, closeB - ps + 1);
            }
            i = closeB + 1;
        }
        return outCss;
    };

    std::string work;
    work.reserve(html.size() + hlMetas.size() + 32);
    size_t sp = 0;
    while (sp < html.size()) {
        size_t st = lhtml.find("<style", sp);
        if (st == std::string::npos) { work.append(html, sp, html.size() - sp); break; }
        size_t gt = html.find('>', st);
        size_t en = (gt != std::string::npos) ? lhtml.find("</style>", gt + 1) : std::string::npos;
        if (gt == std::string::npos || en == std::string::npos) { work.append(html, sp, html.size() - sp); break; }
        work.append(html, sp, gt + 1 - sp);
        work += rewriteCss(html.substr(gt + 1, en - (gt + 1)));
        work.append(html, en, 8);
        sp = en + 8;
    }

    // Also rewrite inline style="...content-visibility: hidden..." ONLY inside style attribute values
    if (hasCv && toLowerASCII(work).find("style=") != std::string::npos) {
        std::string lwork = toLowerASCII(work);
        std::string out;
        out.reserve(work.size() + 32);
        size_t p = 0;
        while (p < work.size()) {
            size_t stAttr = lwork.find("style=", p);
            if (stAttr == std::string::npos) { out.append(work, p, std::string::npos); break; }
            bool okBefore = (stAttr > 0 && std::isspace(static_cast<unsigned char>(work[stAttr - 1])));
            size_t vs = stAttr + 6;
            if (!okBefore || vs >= work.size() || (work[vs] != '"' && work[vs] != '\'')) {
                out.append(work, p, vs - p);
                p = vs;
                continue;
            }
            char q = work[vs];
            size_t ve = work.find(q, vs + 1);
            if (ve == std::string::npos) { out.append(work, p, std::string::npos); break; }
            std::string val = work.substr(vs + 1, ve - (vs + 1));
            std::string lval = toLowerASCII(val);
            if (lval.find("content-visibility") != std::string::npos) {
                std::string newVal;
                for (const auto& d : splitCssDeclarations(val)) {
                    size_t cp = d.find(':');
                    if (cp != std::string::npos &&
                        toLowerASCII(trimASCII(d.substr(0, cp))) == "content-visibility" &&
                        toLowerASCII(trimASCII(d.substr(cp + 1))) == "hidden") {
                        newVal += "display:none !important;";
                    } else {
                        newVal += d + ";";
                    }
                }
                out.append(work, p, vs + 1 - p);
                out += newVal;
                out.push_back(q);
            } else {
                out.append(work, p, ve + 1 - p);
            }
            p = ve + 1;
        }
        work = std::move(out);
    }

    if (!hlMetas.empty()) {
        std::string lw = toLowerASCII(work);
        size_t headEnd = lw.find("</head>");
        if (headEnd != std::string::npos) work.insert(headEnd, hlMetas);
        else work = hlMetas + work;
    }
    return work;
}

static std::string applyCssSprint25Transforms(const std::string& html) {
    std::string lhtml = toLowerASCII(html);
    bool hasStart = (lhtml.find("@starting-style") != std::string::npos);
    bool hasFs = (lhtml.find("field-sizing") != std::string::npos);
    if (!hasStart && !hasFs) return html;

    std::vector<std::string> fsSelectors;
    std::string startMetas;
    std::function<std::string(const std::string&)> rewriteCss = [&](const std::string& css) -> std::string {
        std::string outCss;
        outCss.reserve(css.size() + 32);
        size_t i = 0;
        while (i < css.size()) {
            size_t ps = skipCssWsAndComments(css, i);
            outCss.append(css, i, ps - i);
            if (ps >= css.size()) break;
            size_t pe = findCssPreludeEnd(css, ps);
            if (pe == std::string::npos) { outCss.append(css, ps, std::string::npos); break; }
            std::string prelude = trimASCII(css.substr(ps, pe - ps));
            if (css[pe] == ';') { outCss.append(css, ps, pe - ps + 1); i = pe + 1; continue; }
            size_t closeB = findMatchingCssBrace(css, pe);
            if (closeB == std::string::npos) { outCss.append(css, ps, std::string::npos); break; }
            std::string body = css.substr(pe + 1, closeB - pe - 1);
            std::string pLow = toLowerASCII(prelude);
            if (pLow == "@starting-style") {
                // Record @starting-style entry rules cleanly and strip block so litehtml keeps final rules
                size_t bi = 0;
                while (bi < body.size()) {
                    size_t bp = skipCssWsAndComments(body, bi);
                    if (bp >= body.size()) break;
                    size_t bpe = findCssPreludeEnd(body, bp);
                    if (bpe == std::string::npos) break;
                    std::string bSel = trimASCII(body.substr(bp, bpe - bp));
                    if (body[bpe] == ';') { bi = bpe + 1; continue; }
                    size_t bcb = findMatchingCssBrace(body, bpe);
                    if (bcb == std::string::npos) break;
                    std::string bDecl = trimASCII(body.substr(bpe + 1, bcb - bpe - 1));
                    if (!bSel.empty() && !bDecl.empty()) {
                        startMetas += "<meta name=\"mw-start\" content=\"" + escapeHtml(bSel) + "|" + escapeHtml(bDecl) + "\">";
                    }
                    bi = bcb + 1;
                }
            } else if (!prelude.empty() && prelude[0] == '@') {
                outCss += prelude + " {" + rewriteCss(body) + "}";
            } else {
                for (const auto& d : splitCssDeclarations(body)) {
                    size_t cp = d.find(':');
                    if (cp == std::string::npos) continue;
                    std::string p = toLowerASCII(trimASCII(d.substr(0, cp)));
                    std::string v = toLowerASCII(trimASCII(d.substr(cp + 1)));
                    size_t imp = v.find("!important");
                    if (imp != std::string::npos) v = trimASCII(v.substr(0, imp));
                    if (p == "field-sizing" && v == "content") {
                        for (const auto& sel : splitCssTopLevelList(prelude)) fsSelectors.push_back(trimASCII(sel));
                    }
                }
                outCss.append(css, ps, closeB - ps + 1);
            }
            i = closeB + 1;
        }
        return outCss;
    };

    std::string work;
    work.reserve(html.size() + startMetas.size() + 32);
    size_t sp = 0;
    while (sp < html.size()) {
        size_t st = lhtml.find("<style", sp);
        if (st == std::string::npos) { work.append(html, sp, html.size() - sp); break; }
        size_t gt = html.find('>', st);
        size_t en = (gt != std::string::npos) ? lhtml.find("</style>", gt + 1) : std::string::npos;
        if (gt == std::string::npos || en == std::string::npos) { work.append(html, sp, html.size() - sp); break; }
        work.append(html, sp, gt + 1 - sp);
        work += rewriteCss(html.substr(gt + 1, en - (gt + 1)));
        work.append(html, en, 8);
        sp = en + 8;
    }

    if (hasFs) {
        std::string out;
        out.reserve(work.size() + 64);
        std::vector<HtmlTagFrame> stack;
        bool inRaw = false;
        std::string rawTag;
        size_t i = 0;
        while (i < work.size()) {
            if (work[i] == '<') {
                if (work.compare(i, 4, "<!--") == 0) {
                    size_t ce = work.find("-->", i + 4);
                    if (ce == std::string::npos) { out.append(work, i, std::string::npos); break; }
                    out.append(work, i, ce + 3 - i);
                    i = ce + 3;
                    continue;
                }
                size_t gt = work.find('>', i + 1);
                if (gt == std::string::npos) { out.append(work, i, std::string::npos); break; }
                std::string tagStr = work.substr(i, gt - i + 1);
                if (tagStr.size() >= 3 && tagStr[1] == '/') {
                    size_t ns = 2;
                    while (ns < tagStr.size() && std::isspace(static_cast<unsigned char>(tagStr[ns]))) ++ns;
                    size_t ne = ns;
                    while (ne < tagStr.size() && (std::isalnum(static_cast<unsigned char>(tagStr[ne])) || tagStr[ne] == '-' || tagStr[ne] == '_')) ++ne;
                    std::string ct = toLowerASCII(tagStr.substr(ns, ne - ns));
                    if (inRaw && ct == rawTag) { inRaw = false; rawTag.clear(); }
                    for (int k = static_cast<int>(stack.size()) - 1; k >= 0; --k) {
                        if (stack[static_cast<size_t>(k)].tag == ct) { stack.resize(static_cast<size_t>(k)); break; }
                    }
                    out += tagStr;
                    i = gt + 1;
                    continue;
                }
                if (inRaw || (tagStr.size() >= 2 && (tagStr[1] == '!' || tagStr[1] == '?'))) {
                    out += tagStr;
                    i = gt + 1;
                    continue;
                }
                size_t ns = 1, ne = 1;
                while (ne < tagStr.size() && (std::isalnum(static_cast<unsigned char>(tagStr[ne])) || tagStr[ne] == '-' || tagStr[ne] == '_')) ++ne;
                std::string ot = toLowerASCII(tagStr.substr(ns, ne - ns));
                bool selfClose = (tagStr.size() >= 3 && tagStr[tagStr.size() - 2] == '/') || isVoidHtmlTag(ot);
                if (ot == "script" || ot == "style" || ot == "title") {
                    if (!selfClose) { inRaw = true; rawTag = ot; }
                    out += tagStr;
                    i = gt + 1;
                    continue;
                }
                svg::SvgAttrMap am = svg::parseTagAttrs(tagStr.substr(1, tagStr.size() - 2));
                HtmlTagFrame f; f.tag = ot; f.id = am.get("id"); f.cls = am.get("class"); f.attrs = am;
                stack.push_back(f);
                bool matchFs = false;
                for (const auto& sel : fsSelectors) {
                    if (matchSimpleSelectorOnStack(sel, stack)) { matchFs = true; break; }
                }
                if (!matchFs && am.has("style")) {
                    for (const auto& d : splitCssDeclarations(am.get("style"))) {
                        size_t cp = d.find(':');
                        if (cp != std::string::npos &&
                            toLowerASCII(trimASCII(d.substr(0, cp))) == "field-sizing") {
                            std::string fv = toLowerASCII(trimASCII(d.substr(cp + 1)));
                            size_t imp = fv.find("!important");
                            if (imp != std::string::npos) fv = trimASCII(fv.substr(0, imp));
                            if (fv == "content") { matchFs = true; break; }
                        }
                    }
                }
                if (matchFs && (ot == "input" || ot == "textarea")) {
                    size_t ins = (tagStr.size() >= 3 && tagStr[tagStr.size() - 2] == '/') ? (tagStr.size() - 2) : (tagStr.size() - 1);
                    tagStr.insert(ins, " data-mw-fs=\"content\"");
                }
                if (ot == "textarea" && !selfClose) { inRaw = true; rawTag = "textarea"; }
                if (selfClose) stack.pop_back();
                out += tagStr;
                i = gt + 1;
            } else {
                size_t nextLt = work.find('<', i);
                if (nextLt == std::string::npos) nextLt = work.size();
                out.append(work, i, nextLt - i);
                i = nextLt;
            }
        }
        work = std::move(out);
    }

    if (!startMetas.empty()) {
        std::string lw = toLowerASCII(work);
        size_t headEnd = lw.find("</head>");
        if (headEnd != std::string::npos) work.insert(headEnd, startMetas);
        else work = startMetas + work;
    }
    return work;
}

// =========================================================================
// CSS @scope Donut Scoping (`@scope (<root>) [to (<limit>)] { ... }`)
// =========================================================================
static std::string applyCssScopeRules(const std::string& html) {
    std::string lhtml = toLowerASCII(html);
    if (lhtml.find("@scope") == std::string::npos) return html;

    struct ScopeRule {
        std::string sel;
        std::string pseudo;
        std::string decls;
        std::string attr;
    };
    struct ScopeBlock {
        std::string rootSel;
        std::string limitSel;
        std::vector<ScopeRule> rules;
    };
    std::vector<ScopeBlock> scopes;

    auto parseScopePrelude = [](const std::string& prelude, std::string& outRoot, std::string& outLimit) -> bool {
        outRoot.clear();
        outLimit.clear();
        std::string p = trimASCII(prelude);
        if (p.size() < 6 || toLowerASCII(p.substr(0, 6)) != "@scope") return false;
        size_t i = 6;
        while (i < p.size() && std::isspace(static_cast<unsigned char>(p[i]))) ++i;
        if (i >= p.size()) return true; // implicit @scope
        if (p[i] == '(') {
            int d = 1;
            size_t st = i + 1;
            ++i;
            while (i < p.size() && d > 0) {
                if (p[i] == '(') ++d;
                else if (p[i] == ')') --d;
                ++i;
            }
            if (d != 0) return false;
            outRoot = trimASCII(p.substr(st, i - st - 1));
        }
        while (i < p.size() && std::isspace(static_cast<unsigned char>(p[i]))) ++i;
        if (i + 2 <= p.size() && toLowerASCII(p.substr(i, 2)) == "to" &&
            (i + 2 == p.size() || std::isspace(static_cast<unsigned char>(p[i + 2])) || p[i + 2] == '(')) {
            i += 2;
            while (i < p.size() && std::isspace(static_cast<unsigned char>(p[i]))) ++i;
            if (i < p.size() && p[i] == '(') {
                int d = 1;
                size_t st = i + 1;
                ++i;
                while (i < p.size() && d > 0) {
                    if (p[i] == '(') ++d;
                    else if (p[i] == ')') --d;
                    ++i;
                }
                if (d != 0) return false;
                outLimit = trimASCII(p.substr(st, i - st - 1));
            }
        }
        return true;
    };

    auto splitTrailingPseudo = [](const std::string& rawSel, std::string& baseOut, std::string& pseudoOut) {
        baseOut = trimASCII(rawSel);
        pseudoOut.clear();
        // Strip dynamic/pseudo-element suffix (e.g. :hover, :focus, ::before) while preserving :scope
        int br = 0, pr = 0;
        for (size_t k = 0; k < baseOut.size(); ++k) {
            char c = baseOut[k];
            if (c == '[') ++br;
            else if (c == ']' && br > 0) --br;
            else if (c == '(') ++pr;
            else if (c == ')' && pr > 0) --pr;
            else if (c == ':' && br == 0 && pr == 0) {
                std::string tail = baseOut.substr(k);
                std::string ltail = toLowerASCII(tail);
                if (ltail.rfind(":scope", 0) == 0 &&
                    (tail.size() == 6 || (!std::isalnum(static_cast<unsigned char>(tail[6])) && tail[6] != '-'))) {
                    continue;
                }
                baseOut = trimASCII(baseOut.substr(0, k));
                pseudoOut = tail;
                break;
            }
        }
    };

    std::function<std::string(const std::string&)> rewriteCss = [&](const std::string& css) -> std::string {
        std::string outCss;
        outCss.reserve(css.size() + 64);
        size_t i = 0;
        while (i < css.size()) {
            size_t ps = skipCssWsAndComments(css, i);
            outCss.append(css, i, ps - i);
            if (ps >= css.size()) break;
            size_t pe = findCssPreludeEnd(css, ps);
            if (pe == std::string::npos) { outCss.append(css, ps, std::string::npos); break; }
            std::string prelude = trimASCII(css.substr(ps, pe - ps));
            if (css[pe] == ';') { outCss.append(css, ps, pe - ps + 1); i = pe + 1; continue; }
            size_t closeB = findMatchingCssBrace(css, pe);
            if (closeB == std::string::npos) { outCss.append(css, ps, std::string::npos); break; }
            std::string body = css.substr(pe + 1, closeB - pe - 1);
            std::string pLow = toLowerASCII(prelude);
            if (pLow.rfind("@scope", 0) == 0 &&
                (pLow.size() == 6 || std::isspace(static_cast<unsigned char>(pLow[6])) || pLow[6] == '(')) {
                std::string rootSel, limitSel;
                if (parseScopePrelude(prelude, rootSel, limitSel)) {
                    if (rootSel.empty()) {
                        outCss += rewriteCss(body);
                    } else {
                        size_t sIdx = scopes.size();
                        ScopeBlock sb;
                        sb.rootSel = rootSel;
                        sb.limitSel = limitSel;
                        size_t bi = 0;
                        while (bi < body.size()) {
                            size_t bp = skipCssWsAndComments(body, bi);
                            if (bp >= body.size()) break;
                            size_t bpe = findCssPreludeEnd(body, bp);
                            if (bpe == std::string::npos) break;
                            std::string bSel = trimASCII(body.substr(bp, bpe - bp));
                            if (body[bpe] == ';') { bi = bpe + 1; continue; }
                            size_t bcb = findMatchingCssBrace(body, bpe);
                            if (bcb == std::string::npos) break;
                            std::string bDecl = trimASCII(body.substr(bpe + 1, bcb - bpe - 1));
                            if (!bSel.empty() && !bDecl.empty() && bSel[0] != '@') {
                                std::vector<std::string> emittedSels;
                                for (const auto& part : splitCssTopLevelList(bSel)) {
                                    std::string base, pseudo;
                                    splitTrailingPseudo(part, base, pseudo);
                                    if (base.empty() && !pseudo.empty()) base = ":scope";
                                    size_t rIdx = sb.rules.size();
                                    std::string attr = "data-mw-sc" + std::to_string(sIdx) + "-" + std::to_string(rIdx);
                                    sb.rules.push_back({base, pseudo, bDecl, attr});
                                    emittedSels.push_back("[" + attr + "=\"1\"]" + pseudo);
                                }
                                if (!emittedSels.empty()) {
                                    std::string joined;
                                    for (size_t k = 0; k < emittedSels.size(); ++k) {
                                        if (k) joined += ", ";
                                        joined += emittedSels[k];
                                    }
                                    outCss += joined + " { " + bDecl + " }\n";
                                }
                            }
                            bi = bcb + 1;
                        }
                        scopes.push_back(std::move(sb));
                    }
                } else {
                    outCss.append(css, ps, closeB - ps + 1);
                }
            } else if (!prelude.empty() && prelude[0] == '@') {
                outCss += prelude + " {" + rewriteCss(body) + "}";
            } else {
                outCss.append(css, ps, closeB - ps + 1);
            }
            i = closeB + 1;
        }
        return outCss;
    };

    std::string work;
    work.reserve(html.size() + 128);
    size_t sp = 0;
    while (sp < html.size()) {
        size_t st = lhtml.find("<style", sp);
        if (st == std::string::npos) { work.append(html, sp, html.size() - sp); break; }
        size_t gt = html.find('>', st);
        size_t en = (gt != std::string::npos) ? lhtml.find("</style>", gt + 1) : std::string::npos;
        if (gt == std::string::npos || en == std::string::npos) { work.append(html, sp, html.size() - sp); break; }
        work.append(html, sp, gt + 1 - sp);
        work += rewriteCss(html.substr(gt + 1, en - (gt + 1)));
        work.append(html, en, 8);
        sp = en + 8;
    }
    if (scopes.empty()) return work;

    auto matchSelAt = [](const std::string& selList, const std::vector<HtmlTagFrame>& stack, size_t idx) -> bool {
        if (selList.empty()) return false;
        std::vector<HtmlTagFrame> prefix(stack.begin(), stack.begin() + static_cast<ptrdiff_t>(idx + 1));
        for (const auto& s : splitCssTopLevelList(selList)) {
            if (matchSimpleSelectorOnStack(s, prefix)) return true;
        }
        return false;
    };

    auto matchScopedRule = [&](const std::string& selRaw, const std::vector<HtmlTagFrame>& stack, int rootIdx) -> bool {
        std::string sel = trimASCII(selRaw);
        if (sel.empty() || rootIdx < 0 || rootIdx >= static_cast<int>(stack.size())) return false;
        std::vector<std::pair<std::string, bool>> parts;
        bool nextDirect = false;
        size_t i = 0;
        while (i < sel.size()) {
            while (i < sel.size() && std::isspace(static_cast<unsigned char>(sel[i]))) ++i;
            if (i >= sel.size()) break;
            if (sel[i] == '>') { nextDirect = true; ++i; continue; }
            size_t st = i;
            bool inBr = false;
            while (i < sel.size() && (inBr || (!std::isspace(static_cast<unsigned char>(sel[i])) && sel[i] != '>'))) {
                if (sel[i] == '[') inBr = true;
                else if (sel[i] == ']') inBr = false;
                ++i;
            }
            parts.push_back({sel.substr(st, i - st), nextDirect});
            nextDirect = false;
        }
        if (parts.empty()) return false;
        auto tokenIsScope = [](const std::string& tokStr, std::string& restOut) -> bool {
            std::string lt = toLowerASCII(tokStr);
            if (lt.rfind(":scope", 0) == 0 &&
                (tokStr.size() == 6 || (!std::isalnum(static_cast<unsigned char>(tokStr[6])) && tokStr[6] != '-'))) {
                restOut = tokStr.substr(6);
                return true;
            }
            return false;
        };
        auto matchTok = [&](const std::string& tokStr, int fi) -> bool {
            if (fi < 0 || fi >= static_cast<int>(stack.size())) return false;
            std::string rest;
            bool isScope = tokenIsScope(tokStr, rest);
            if (isScope) {
                if (fi != rootIdx) return false;
                if (rest.empty()) return true;
                SimpleCssToken rt = parseSimpleCssToken(rest);
                const auto& f = stack[static_cast<size_t>(fi)];
                if (!rt.tag.empty() && rt.tag != "*" && rt.tag != f.tag) return false;
                if (!rt.id.empty() && rt.id != f.id) return false;
                for (const auto& c : rt.classes) if (!hasClassInAttr(f.cls, c)) return false;
                for (const auto& av : rt.attrs) {
                    std::string actual = f.attrs.get(av.first.c_str());
                    if (av.second.empty()) { if (!f.attrs.has(av.first.c_str())) return false; }
                    else if (actual != av.second) return false;
                }
                return true;
            }
            std::vector<HtmlTagFrame> prefix(stack.begin(), stack.begin() + static_cast<ptrdiff_t>(fi + 1));
            return matchSimpleSelectorOnStack(tokStr, prefix);
        };
        int si = static_cast<int>(stack.size()) - 1;
        // If selector has no explicit :scope, allow matching anywhere inside [rootIdx .. si]
        if (!matchTok(parts.back().first, si)) return false;
        for (int pi = static_cast<int>(parts.size()) - 2; pi >= 0; --pi) {
            bool direct = parts[static_cast<size_t>(pi + 1)].second;
            if (direct) {
                --si;
                if (si < rootIdx || !matchTok(parts[static_cast<size_t>(pi)].first, si)) return false;
            } else {
                bool found = false;
                while (--si >= rootIdx) {
                    if (matchTok(parts[static_cast<size_t>(pi)].first, si)) { found = true; break; }
                }
                if (!found) return false;
            }
        }
        return true;
    };

    std::string out;
    out.reserve(work.size() + 256);
    std::vector<HtmlTagFrame> stack;
    bool inRaw = false;
    std::string rawTag;
    size_t i = 0;
    while (i < work.size()) {
        if (work[i] == '<') {
            if (work.compare(i, 4, "<!--") == 0) {
                size_t ce = work.find("-->", i + 4);
                if (ce == std::string::npos) { out.append(work, i, std::string::npos); break; }
                out.append(work, i, ce + 3 - i);
                i = ce + 3;
                continue;
            }
            size_t gt = work.find('>', i + 1);
            if (gt == std::string::npos) { out.append(work, i, std::string::npos); break; }
            std::string tagStr = work.substr(i, gt - i + 1);
            if (tagStr.size() >= 3 && tagStr[1] == '/') {
                size_t ns = 2;
                while (ns < tagStr.size() && std::isspace(static_cast<unsigned char>(tagStr[ns]))) ++ns;
                size_t ne = ns;
                while (ne < tagStr.size() && (std::isalnum(static_cast<unsigned char>(tagStr[ne])) || tagStr[ne] == '-' || tagStr[ne] == '_')) ++ne;
                std::string ct = toLowerASCII(tagStr.substr(ns, ne - ns));
                if (inRaw && ct == rawTag) { inRaw = false; rawTag.clear(); }
                for (int k = static_cast<int>(stack.size()) - 1; k >= 0; --k) {
                    if (stack[static_cast<size_t>(k)].tag == ct) { stack.resize(static_cast<size_t>(k)); break; }
                }
                out += tagStr;
                i = gt + 1;
                continue;
            }
            if (inRaw || (tagStr.size() >= 2 && (tagStr[1] == '!' || tagStr[1] == '?'))) {
                out += tagStr;
                i = gt + 1;
                continue;
            }
            size_t ns = 1, ne = 1;
            while (ne < tagStr.size() && (std::isalnum(static_cast<unsigned char>(tagStr[ne])) || tagStr[ne] == '-' || tagStr[ne] == '_')) ++ne;
            std::string ot = toLowerASCII(tagStr.substr(ns, ne - ns));
            bool selfClose = (tagStr.size() >= 3 && tagStr[tagStr.size() - 2] == '/') || isVoidHtmlTag(ot);
            if (ot == "script" || ot == "style" || ot == "title") {
                if (!selfClose) { inRaw = true; rawTag = ot; }
                out += tagStr;
                i = gt + 1;
                continue;
            }
            svg::SvgAttrMap am = svg::parseTagAttrs(tagStr.substr(1, tagStr.size() - 2));
            HtmlTagFrame f; f.tag = ot; f.id = am.get("id"); f.cls = am.get("class"); f.attrs = am;
            stack.push_back(f);

            std::string extraAttrs;
            for (const auto& sb : scopes) {
                // Find nearest enclosing scope root before hitting any exclusion limit boundary
                int rootIdx = -1;
                for (int si = static_cast<int>(stack.size()) - 1; si >= 0; --si) {
                    if (!sb.limitSel.empty() && matchSelAt(sb.limitSel, stack, static_cast<size_t>(si))) {
                        rootIdx = -1;
                        break;
                    }
                    if (matchSelAt(sb.rootSel, stack, static_cast<size_t>(si))) {
                        rootIdx = si;
                        break;
                    }
                }
                if (rootIdx < 0) continue;
                for (const auto& rule : sb.rules) {
                    if (matchScopedRule(rule.sel, stack, rootIdx)) {
                        extraAttrs += " " + rule.attr + "=\"1\"";
                    }
                }
            }
            if (!extraAttrs.empty()) {
                size_t ins = (tagStr.size() >= 3 && tagStr[tagStr.size() - 2] == '/') ? (tagStr.size() - 2) : (tagStr.size() - 1);
                tagStr.insert(ins, extraAttrs);
            }
            if (ot == "textarea" && !selfClose) { inRaw = true; rawTag = "textarea"; }
            if (selfClose) stack.pop_back();
            out += tagStr;
            i = gt + 1;
        } else {
            size_t nextLt = work.find('<', i);
            if (nextLt == std::string::npos) nextLt = work.size();
            out.append(work, i, nextLt - i);
            i = nextLt;
        }
    }
    return out;
}


// =========================================================================
// CSS background-clip: text / -webkit-background-clip: text Gradient Clipping
// =========================================================================
static std::string applyBgClipTextTransforms(const std::string& html) {
    std::string lhtml = toLowerASCII(html);
    if (lhtml.find("background-clip") == std::string::npos &&
        lhtml.find("text-stroke") == std::string::npos) return html;

    struct ParsedGrad {
        bool isRadial = false;
        float angleDeg = 90.0f;
        std::vector<std::pair<RGBColor, float>> stops;
    };
    auto parseGrad = [](const std::string& val, ParsedGrad& out) -> bool {
        std::string lv = toLowerASCII(val);
        size_t gp = lv.find("linear-gradient(");
        bool rad = false;
        if (gp == std::string::npos) {
            gp = lv.find("radial-gradient(");
            if (gp == std::string::npos) return false;
            rad = true;
            gp += 16;
        } else {
            gp += 16;
        }
        int d = 1;
        size_t ge = gp;
        while (ge < val.size() && d > 0) {
            if (val[ge] == '(') ++d;
            else if (val[ge] == ')') --d;
            ++ge;
        }
        if (d != 0) return false;
        std::string inner = val.substr(gp, ge - gp - 1);
        auto parts = splitCssTopLevelList(inner);
        if (parts.empty()) return false;
        out.isRadial = rad;
        out.angleDeg = rad ? 0.0f : 180.0f;
        size_t startIdx = 0;
        std::string p0 = toLowerASCII(trimASCII(parts[0]));
        if (!rad) {
            if (p0 == "to right") { out.angleDeg = 90.0f; startIdx = 1; }
            else if (p0 == "to left") { out.angleDeg = 270.0f; startIdx = 1; }
            else if (p0 == "to bottom") { out.angleDeg = 180.0f; startIdx = 1; }
            else if (p0 == "to top") { out.angleDeg = 0.0f; startIdx = 1; }
            else if (p0 == "to bottom right" || p0 == "to right bottom") { out.angleDeg = 135.0f; startIdx = 1; }
            else if (p0 == "to top right" || p0 == "to right top") { out.angleDeg = 45.0f; startIdx = 1; }
            else if (p0 == "to bottom left" || p0 == "to left bottom") { out.angleDeg = 225.0f; startIdx = 1; }
            else if (p0 == "to top left" || p0 == "to left top") { out.angleDeg = 315.0f; startIdx = 1; }
            else if (p0.size() > 3 && p0.compare(p0.size() - 3, 3, "deg") == 0) {
                out.angleDeg = std::strtof(p0.c_str(), nullptr);
                startIdx = 1;
            }
        } else if (p0.find("circle") != std::string::npos || p0.find("ellipse") != std::string::npos || p0.find("at ") != std::string::npos) {
            startIdx = 1;
        }
        std::vector<std::pair<RGBColor, float>> rawStops;
        for (size_t i = startIdx; i < parts.size(); ++i) {
            std::string tok = trimASCII(parts[i]);
            if (tok.empty()) continue;
            std::string colStr = tok;
            float posPct = -1.0f;
            int pd = 0;
            size_t sp = std::string::npos;
            for (size_t k = 0; k < tok.size(); ++k) {
                if (tok[k] == '(') ++pd;
                else if (tok[k] == ')' && pd > 0) --pd;
                else if (std::isspace(static_cast<unsigned char>(tok[k])) && pd == 0) sp = k;
            }
            if (sp != std::string::npos) {
                std::string tail = trimASCII(tok.substr(sp + 1));
                if (!tail.empty() && tail.back() == '%') {
                    posPct = std::clamp(std::strtof(tail.c_str(), nullptr) / 100.0f, 0.0f, 1.0f);
                    colStr = trimASCII(tok.substr(0, sp));
                }
            }
            uint8_t r = 0, g = 0, b = 0, a = 255;
            if (parseCssBackdropRgba(colStr, r, g, b, a)) {
                rawStops.push_back({{r, g, b}, posPct});
            }
        }
        if (rawStops.size() < 2) return false;
        if (rawStops.front().second < 0.0f) rawStops.front().second = 0.0f;
        if (rawStops.back().second < 0.0f) rawStops.back().second = 1.0f;
        for (size_t i = 0; i < rawStops.size(); ++i) {
            if (rawStops[i].second < 0.0f) {
                size_t j = i + 1;
                while (j < rawStops.size() && rawStops[j].second < 0.0f) ++j;
                float pA = rawStops[i - 1].second, pB = rawStops[j].second;
                rawStops[i].second = pA + (pB - pA) * (1.0f / static_cast<float>(j - (i - 1)));
            }
        }
        out.stops = std::move(rawStops);
        return true;
    };

    std::string bctMetas;
    std::string tsMetas;
    int nextId = 0;
    int nextTsId = 0;
    auto encodeTsMeta = [&](float widthPx, uint8_t r, uint8_t g, uint8_t b, uint8_t a) -> int {
        int id = nextTsId++;
        std::ostringstream oss;
        oss << id << '|' << widthPx << '|'
            << static_cast<int>(r) << ',' << static_cast<int>(g) << ','
            << static_cast<int>(b) << ',' << static_cast<int>(a);
        tsMetas += "<meta name=\"mw-ts\" content=\"" + oss.str() + "\">";
        return id;
    };
    auto encodeMeta = [&](const ParsedGrad& pg) -> int {
        int id = nextId++;
        std::ostringstream oss;
        oss << id << '|' << (pg.isRadial ? 1 : 0) << '|' << pg.angleDeg << '|';
        for (size_t i = 0; i < pg.stops.size(); ++i) {
            if (i) oss << ';';
            oss << static_cast<int>(pg.stops[i].first.r) << ','
                << static_cast<int>(pg.stops[i].first.g) << ','
                << static_cast<int>(pg.stops[i].first.b) << ','
                << pg.stops[i].second;
        }
        bctMetas += "<meta name=\"mw-bct\" content=\"" + oss.str() + "\">";
        return id;
    };
    auto rewriteDecls = [&](const std::string& body) -> std::string {
        auto decls = splitCssDeclarations(body);
        bool hasClipText = false;
        std::string bgVal;
        float tsWidth = 0.0f;
        uint8_t tsR = 0, tsG = 0, tsB = 0, tsA = 255;
        bool hasTs = false;
        for (const auto& d : decls) {
            size_t cp = d.find(':');
            if (cp == std::string::npos) continue;
            std::string p = toLowerASCII(trimASCII(d.substr(0, cp)));
            std::string v = trimASCII(d.substr(cp + 1));
            std::string lv = toLowerASCII(v);
            size_t imp = lv.find("!important");
            if (imp != std::string::npos) lv = trimASCII(lv.substr(0, imp));
            if ((p == "background-clip" || p == "-webkit-background-clip") && lv == "text") hasClipText = true;
            else if (p == "background-image" || p == "background") {
                if (lv.find("gradient(") != std::string::npos) bgVal = v;
            } else if (p == "-webkit-text-stroke" || p == "text-stroke") {
                char* ep = nullptr;
                float w = std::strtof(v.c_str(), &ep);
                if (ep && ep != v.c_str() && w > 0.0f) {
                    tsWidth = w;
                    std::string rest = trimASCII(ep);
                    if (rest.rfind("px", 0) == 0 || rest.rfind("PX", 0) == 0) rest = trimASCII(rest.substr(2));
                    else if (rest.rfind("em", 0) == 0) { tsWidth *= 16.0f; rest = trimASCII(rest.substr(2)); }
                    if (!rest.empty()) parseCssBackdropRgba(rest, tsR, tsG, tsB, tsA);
                    hasTs = true;
                }
            } else if (p == "-webkit-text-stroke-width" || p == "text-stroke-width") {
                float w = std::strtof(v.c_str(), nullptr);
                if (w > 0.0f) { tsWidth = w; hasTs = true; }
            } else if (p == "-webkit-text-stroke-color" || p == "text-stroke-color") {
                parseCssBackdropRgba(v, tsR, tsG, tsB, tsA);
            }
        }
        int bctId = -1;
        if (hasClipText && !bgVal.empty()) {
            ParsedGrad pg;
            if (parseGrad(bgVal, pg)) bctId = encodeMeta(pg);
        }
        int tsId = hasTs ? encodeTsMeta(std::clamp(tsWidth, 0.5f, 8.0f), tsR, tsG, tsB, tsA) : -1;
        if (bctId < 0 && tsId < 0) return body;
        std::string nb;
        for (const auto& d : decls) {
            size_t cp = d.find(':');
            if (cp == std::string::npos) continue;
            std::string p = toLowerASCII(trimASCII(d.substr(0, cp)));
            if (bctId >= 0 && (p == "background" || p == "background-image" || p == "background-clip" ||
                               p == "-webkit-background-clip")) continue;
            if (tsId >= 0 && (p == "-webkit-text-stroke" || p == "text-stroke" ||
                              p == "-webkit-text-stroke-width" || p == "text-stroke-width" ||
                              p == "-webkit-text-stroke-color" || p == "text-stroke-color")) continue;
            nb += trimASCII(d) + "; ";
        }
        if (bctId >= 0) nb += "background:none; ";
        std::string emp = "__mw";
        if (bctId >= 0) emp += "bct_" + std::to_string(bctId);
        if (tsId >= 0) emp += (bctId >= 0 ? "_ts_" : "ts_") + std::to_string(tsId);
        nb += "text-emphasis-style:" + emp + ";";
        return nb;
    };

    std::function<std::string(const std::string&)> rewriteCss = [&](const std::string& css) -> std::string {
        std::string outCss;
        outCss.reserve(css.size() + 32);
        size_t i = 0;
        while (i < css.size()) {
            size_t ps = skipCssWsAndComments(css, i);
            outCss.append(css, i, ps - i);
            if (ps >= css.size()) break;
            size_t pe = findCssPreludeEnd(css, ps);
            if (pe == std::string::npos) { outCss.append(css, ps, std::string::npos); break; }
            std::string prelude = trimASCII(css.substr(ps, pe - ps));
            if (css[pe] == ';') { outCss.append(css, ps, pe - ps + 1); i = pe + 1; continue; }
            size_t closeB = findMatchingCssBrace(css, pe);
            if (closeB == std::string::npos) { outCss.append(css, ps, std::string::npos); break; }
            std::string body = css.substr(pe + 1, closeB - pe - 1);
            if (!prelude.empty() && prelude[0] == '@') {
                outCss += prelude + " {" + rewriteCss(body) + "}";
            } else {
                outCss += prelude + " {" + rewriteDecls(body) + "}";
            }
            i = closeB + 1;
        }
        return outCss;
    };

    std::string work;
    work.reserve(html.size() + 128);
    size_t sp = 0;
    while (sp < html.size()) {
        size_t st = lhtml.find("<style", sp);
        if (st == std::string::npos) { work.append(html, sp, html.size() - sp); break; }
        size_t gt = html.find('>', st);
        size_t en = (gt != std::string::npos) ? lhtml.find("</style>", gt + 1) : std::string::npos;
        if (gt == std::string::npos || en == std::string::npos) { work.append(html, sp, html.size() - sp); break; }
        work.append(html, sp, gt + 1 - sp);
        work += rewriteCss(html.substr(gt + 1, en - (gt + 1)));
        work.append(html, en, 8);
        sp = en + 8;
    }

    // Also handle inline style="...background-clip:text..." or text-stroke
    std::string lw = toLowerASCII(work);
    if (lw.find("background-clip") != std::string::npos || lw.find("text-stroke") != std::string::npos) {
        std::string out;
        out.reserve(work.size() + 64);
        size_t p = 0;
        while (p < work.size()) {
            size_t stPos = lw.find("style=", p);
            if (stPos == std::string::npos) { out.append(work, p, std::string::npos); break; }
            bool okBefore = (stPos == 0 || std::isspace(static_cast<unsigned char>(work[stPos - 1])));
            size_t vs = stPos + 6;
            if (!okBefore || vs >= work.size() || (work[vs] != '"' && work[vs] != '\'')) {
                out.append(work, p, vs - p);
                p = vs;
                continue;
            }
            char q = work[vs];
            size_t ve = work.find(q, vs + 1);
            if (ve == std::string::npos) { out.append(work, p, std::string::npos); break; }
            std::string val = work.substr(vs + 1, ve - vs - 1);
            std::string lv = toLowerASCII(val);
            if (lv.find("background-clip") != std::string::npos || lv.find("text-stroke") != std::string::npos) {
                out.append(work, p, vs + 1 - p);
                out += rewriteDecls(val);
                out.push_back(q);
            } else {
                out.append(work, p, ve + 1 - p);
            }
            p = ve + 1;
        }
        work = std::move(out);
    }

    if (!bctMetas.empty() || !tsMetas.empty()) {
        std::string allM = bctMetas + tsMetas;
        std::string lw2 = toLowerASCII(work);
        size_t headEnd = lw2.find("</head>");
        if (headEnd != std::string::npos) work.insert(headEnd, allM);
        else work = allM + work;
    }
    return work;
}

static std::string applyCssTextWrapBalance(const std::string& html) {
    std::string lhtml = toLowerASCII(html);
    if (lhtml.find("text-wrap") == std::string::npos) return html;
    std::vector<std::string> balSels;
    auto collectCss = [&](const std::string& css) {
        size_t i = 0;
        while (i < css.size()) {
            size_t ps = skipCssWsAndComments(css, i);
            if (ps >= css.size()) break;
            size_t pe = findCssPreludeEnd(css, ps);
            if (pe == std::string::npos) break;
            std::string prelude = trimASCII(css.substr(ps, pe - ps));
            if (css[pe] == ';') { i = pe + 1; continue; }
            size_t cb = findMatchingCssBrace(css, pe);
            if (cb == std::string::npos) break;
            std::string body = css.substr(pe + 1, cb - pe - 1);
            if (!prelude.empty() && prelude[0] != '@') {
                std::string lb = toLowerASCII(body);
                if (lb.find("text-wrap") != std::string::npos) {
                    for (const auto& d : splitCssDeclarations(body)) {
                        size_t cp = d.find(':');
                        if (cp == std::string::npos) continue;
                        std::string p = toLowerASCII(trimASCII(d.substr(0, cp)));
                        std::string v = toLowerASCII(trimASCII(d.substr(cp + 1)));
                        if (p == "text-wrap" && (v == "balance" || v == "pretty")) {
                            for (const auto& sel : splitCssTopLevelList(prelude)) balSels.push_back(trimASCII(sel));
                        }
                    }
                }
            }
            i = cb + 1;
        }
    };
    size_t sp = 0;
    while ((sp = lhtml.find("<style", sp)) != std::string::npos) {
        size_t gt = html.find('>', sp);
        size_t en = (gt != std::string::npos) ? lhtml.find("</style>", gt + 1) : std::string::npos;
        if (gt == std::string::npos || en == std::string::npos) break;
        collectCss(html.substr(gt + 1, en - gt - 1));
        sp = en + 8;
    }
    if (balSels.empty()) return html;
    // Mark matching elements with balanced 2-line width hint via inline style if no inline max-width
    std::string out;
    out.reserve(html.size() + 64);
    std::vector<HtmlTagFrame> stack;
    size_t i = 0;
    while (i < html.size()) {
        if (html[i] == '<') {
            if (html.compare(i, 4, "<!--") == 0) {
                size_t ce = html.find("-->", i + 4);
                if (ce == std::string::npos) { out.append(html, i, std::string::npos); break; }
                out.append(html, i, ce + 3 - i);
                i = ce + 3;
                continue;
            }
            size_t gt = html.find('>', i + 1);
            if (gt == std::string::npos) { out.append(html, i, std::string::npos); break; }
            std::string tagStr = html.substr(i, gt - i + 1);
            if (tagStr.size() >= 3 && tagStr[1] == '/') {
                size_t ns = 2, ne = 2;
                while (ne < tagStr.size() && (std::isalnum(static_cast<unsigned char>(tagStr[ne])) || tagStr[ne] == '-')) ++ne;
                std::string ct = toLowerASCII(tagStr.substr(ns, ne - ns));
                for (int k = static_cast<int>(stack.size()) - 1; k >= 0; --k) {
                    if (stack[static_cast<size_t>(k)].tag == ct) { stack.resize(static_cast<size_t>(k)); break; }
                }
                out += tagStr; i = gt + 1; continue;
            }
            if (tagStr.size() >= 2 && (tagStr[1] == '!' || tagStr[1] == '?')) { out += tagStr; i = gt + 1; continue; }
            size_t ne = 1;
            while (ne < tagStr.size() && (std::isalnum(static_cast<unsigned char>(tagStr[ne])) || tagStr[ne] == '-')) ++ne;
            std::string ot = toLowerASCII(tagStr.substr(1, ne - 1));
            bool selfClose = (tagStr.size() >= 3 && tagStr[tagStr.size() - 2] == '/') || isVoidHtmlTag(ot);
            svg::SvgAttrMap am = svg::parseTagAttrs(tagStr.substr(1, tagStr.size() - 2));
            HtmlTagFrame f; f.tag = ot; f.id = am.get("id"); f.cls = am.get("class"); f.attrs = am;
            stack.push_back(f);
            bool matched = false;
            for (const auto& s : balSels) if (matchSimpleSelectorOnStack(s, stack)) { matched = true; break; }
            if (matched && !selfClose && (ot == "h1" || ot == "h2" || ot == "h3" || ot == "p" || ot == "div")) {
                size_t ce = lhtml.find("</" + ot + ">", gt + 1);
                if (ce != std::string::npos && ce - gt < 600) {
                    std::string innerTxt;
                    bool inT = false;
                    for (size_t k = gt + 1; k < ce; ++k) {
                        if (html[k] == '<') inT = true;
                        else if (html[k] == '>') inT = false;
                        else if (!inT) innerTxt.push_back(html[k]);
                    }
                    innerTxt = trimASCII(innerTxt);
                    if (innerTxt.size() >= 18) {
                        tagStr.insert(tagStr.size() - 1, " data-mw-tw=\"balance\"");
                    }
                }
            }
            if (selfClose) stack.pop_back();
            out += tagStr;
            i = gt + 1;
        } else {
            size_t nlt = html.find('<', i);
            if (nlt == std::string::npos) nlt = html.size();
            out.append(html, i, nlt - i);
            i = nlt;
        }
    }
    return out;
}

std::string preprocessHtmlCssForLitehtml(const std::string& html, int viewportW, int viewportH) {
    std::string lhtml = toLowerASCII(html);
    bool hasStyleTag = (lhtml.find("<style") != std::string::npos);
    bool hasMathOrLs = (lhtml.find("min(") != std::string::npos ||
                        lhtml.find("max(") != std::string::npos ||
                        lhtml.find("clamp(") != std::string::npos ||
                        lhtml.find("sin(") != std::string::npos ||
                        lhtml.find("cos(") != std::string::npos ||
                        lhtml.find("tan(") != std::string::npos ||
                        lhtml.find("asin(") != std::string::npos ||
                        lhtml.find("acos(") != std::string::npos ||
                        lhtml.find("atan(") != std::string::npos ||
                        lhtml.find("atan2(") != std::string::npos ||
                        lhtml.find("sqrt(") != std::string::npos ||
                        lhtml.find("pow(") != std::string::npos ||
                        lhtml.find("hypot(") != std::string::npos ||
                        lhtml.find("log(") != std::string::npos ||
                        lhtml.find("exp(") != std::string::npos ||
                        lhtml.find("abs(") != std::string::npos ||
                        lhtml.find("sign(") != std::string::npos ||
                        lhtml.find("mod(") != std::string::npos ||
                        lhtml.find("rem(") != std::string::npos ||
                        lhtml.find("round(") != std::string::npos ||
                        lhtml.find("background-clip") != std::string::npos ||
                        lhtml.find("text-stroke") != std::string::npos ||
                        lhtml.find("dvh") != std::string::npos ||
                        lhtml.find("dvw") != std::string::npos ||
                        lhtml.find("svh") != std::string::npos ||
                        lhtml.find("svw") != std::string::npos ||
                        lhtml.find("lvh") != std::string::npos ||
                        lhtml.find("lvw") != std::string::npos ||
                        lhtml.find("from ") != std::string::npos ||
                        lhtml.find("color-mix(") != std::string::npos ||
                        lhtml.find("accent-color") != std::string::npos ||
                        lhtml.find("-inline") != std::string::npos ||
                        lhtml.find("-block") != std::string::npos ||
                        lhtml.find("inline-size") != std::string::npos ||
                        lhtml.find("block-size") != std::string::npos ||
                        lhtml.find("inset") != std::string::npos ||
                        lhtml.find("letter-spacing") != std::string::npos ||
                        lhtml.find("word-spacing") != std::string::npos ||
                        lhtml.find("small-caps") != std::string::npos ||
                        lhtml.find("place-items") != std::string::npos ||
                        lhtml.find("place-content") != std::string::npos ||
                        lhtml.find("place-self") != std::string::npos ||
                        lhtml.find("break-spaces") != std::string::npos ||
                        lhtml.find("light-dark(") != std::string::npos ||
                        lhtml.find("writing-mode") != std::string::npos ||
                        lhtml.find("underline-offset") != std::string::npos ||
                        lhtml.find("list-style") != std::string::npos ||
                        lhtml.find("border-image") != std::string::npos ||
                        lhtml.find("tab-size") != std::string::npos ||
                        lhtml.find("scroll-snap-") != std::string::npos ||
                        lhtml.find("caret-color") != std::string::npos ||
                        lhtml.find("text-emphasis") != std::string::npos ||
                        lhtml.find("image-rendering") != std::string::npos ||
                        lhtml.find("line-clamp") != std::string::npos ||
                        lhtml.find("text-align-last") != std::string::npos ||
                        lhtml.find("initial-letter") != std::string::npos ||
                        lhtml.find("content-visibility") != std::string::npos ||
                        lhtml.find("::highlight(") != std::string::npos ||
                        lhtml.find("@starting-style") != std::string::npos ||
                        lhtml.find("field-sizing") != std::string::npos ||
                        hasCssColor4Syntax(lhtml));
    bool hasPrefMedia = (lhtml.find("prefers-") != std::string::npos ||
                         lhtml.find("forced-colors") != std::string::npos ||
                         lhtml.find("hover") != std::string::npos ||
                         lhtml.find("pointer") != std::string::npos);
    bool hasMathML = (lhtml.find("<math") != std::string::npos);
    bool hasScope = (lhtml.find("@scope") != std::string::npos);
    bool hasStyleNeeds = hasStyleTag && (hasMathOrLs || hasPrefMedia || hasScope ||
                        lhtml.find("@layer") != std::string::npos ||
                        lhtml.find("@supports") != std::string::npos ||
                        lhtml.find("@container") != std::string::npos ||
                        lhtml.find("@counter-style") != std::string::npos ||
                        lhtml.find("&") != std::string::npos ||
                        lhtml.find(":is(") != std::string::npos ||
                        lhtml.find(":where(") != std::string::npos ||
                        lhtml.find(":has(") != std::string::npos ||
                        lhtml.find(":nth-child(") != std::string::npos ||
                        lhtml.find("::marker") != std::string::npos ||
                        (lhtml.find("@media") != std::string::npos && lhtml.find("calc(") != std::string::npos) ||
                        lhtml.find("content:") != std::string::npos ||
                        lhtml.find("first-letter") != std::string::npos ||
                        lhtml.find("::backdrop") != std::string::npos ||
                        lhtml.find("::selection") != std::string::npos ||
                        lhtml.find("@property") != std::string::npos ||
                        lhtml.find("scroll-margin-top") != std::string::npos ||
                        lhtml.find("scroll-padding-top") != std::string::npos ||
                        lhtml.find("counter-reset") != std::string::npos ||
                        lhtml.find("counter-increment") != std::string::npos ||
                        lhtml.find("counter(") != std::string::npos ||
                        lhtml.find("counters(") != std::string::npos);
    // Also check for nested CSS blocks (brace depth >= 2) inside <style> without '&' (e.g. `.parent { .child { ... } }`)
    if (hasStyleTag && !hasStyleNeeds) {
        size_t sp = 0;
        while ((sp = lhtml.find("<style", sp)) != std::string::npos) {
            size_t gt = html.find('>', sp);
            size_t en = (gt != std::string::npos) ? lhtml.find("</style>", gt + 1) : std::string::npos;
            if (gt == std::string::npos || en == std::string::npos) break;
            int bd = 0;
            for (size_t k = gt + 1; k < en; ++k) {
                if (html[k] == '{') { if (++bd >= 2) { hasStyleNeeds = true; break; } }
                else if (html[k] == '}' && bd > 0) --bd;
            }
            if (hasStyleNeeds) break;
            sp = en + 8;
        }
    }
    if (!hasStyleNeeds && !hasMathOrLs && !hasPrefMedia) {
        return hasMathML ? applyMathMlTransforms(html) : html;
    }

    std::string work = html;
    // Evaluate user-preference features in media="..." attributes (<link>, <style>, <source>)
    if (hasPrefMedia) {
        std::string outM;
        outM.reserve(work.size() + 32);
        size_t p = 0;
        while (p < work.size()) {
            size_t mp = lhtml.find("media=", p);
            if (mp == std::string::npos) { outM.append(work, p, std::string::npos); break; }
            size_t vs = mp + 6;
            bool okBefore = (mp > 0 && std::isspace(static_cast<unsigned char>(work[mp - 1])));
            if (!okBefore || vs >= work.size() || (work[vs] != '"' && work[vs] != '\'')) {
                outM.append(work, p, vs - p);
                p = vs;
                continue;
            }
            size_t ve = work.find(work[vs], vs + 1);
            if (ve == std::string::npos) { outM.append(work, p, std::string::npos); break; }
            outM.append(work, p, vs + 1 - p);
            outM += resolveUserPreferenceMediaFeatures(work.substr(vs + 1, ve - vs - 1));
            p = ve;
        }
        work = std::move(outM);
        lhtml = toLowerASCII(work);
    }
    std::vector<CssContainerInfo> declaredContainers;
    bool hasContainerQ = (lhtml.find("@container") != std::string::npos);
    if (hasContainerQ) {
        declaredContainers = collectDeclaredContainers(work, static_cast<double>(std::max(160, viewportW)),
                                                       static_cast<double>(std::max(120, viewportH)));
    }
    if (hasStyleNeeds) {
        std::string fixed;
        fixed.reserve(work.size() + 64);
        size_t sp = 0;
        while (sp < work.size()) {
            size_t st = lhtml.find("<style", sp);
            if (st == std::string::npos) {
                fixed.append(work, sp, work.size() - sp);
                break;
            }
            size_t gt = work.find('>', st);
            if (gt == std::string::npos) {
                fixed.append(work, sp, work.size() - sp);
                break;
            }
            size_t en = lhtml.find("</style>", gt + 1);
            if (en == std::string::npos) {
                fixed.append(work, sp, work.size() - sp);
                break;
            }
            fixed.append(work, sp, gt + 1 - sp);
            std::string blockCss = preprocessCssForLitehtml(work.substr(gt + 1, en - (gt + 1)), viewportW, viewportH);
            if (hasContainerQ) {
                blockCss = resolveCssContainerQueriesInCss(blockCss, declaredContainers,
                                                           static_cast<double>(std::max(160, viewportW)),
                                                           static_cast<double>(std::max(120, viewportH)));
            }
            fixed += blockCss;
            fixed.append(work, en, 8);
            sp = en + 8;
        }
        work = std::move(fixed);
        lhtml = toLowerASCII(work);
    }

    // Rewrite inline style="..." attributes containing min()/max()/clamp()/letter-spacing/small-caps/place-*
    if (lhtml.find("style=") != std::string::npos && hasMathOrLs) {
        std::string out;
        out.reserve(work.size() + 64);
        size_t p = 0;
        while (p < work.size()) {
            size_t stPos = lhtml.find("style=", p);
            if (stPos == std::string::npos) {
                out.append(work, p, work.size() - p);
                break;
            }
            bool okBefore = (stPos == 0 || std::isspace(static_cast<unsigned char>(work[stPos - 1])));
            size_t vs = stPos + 6;
            if (!okBefore || vs >= work.size() || (work[vs] != '"' && work[vs] != '\'')) {
                out.append(work, p, vs - p);
                p = vs;
                continue;
            }
            char q = work[vs];
            size_t ve = work.find(q, vs + 1);
            if (ve == std::string::npos) {
                out.append(work, p, work.size() - p);
                break;
            }
            std::string val = work.substr(vs + 1, ve - (vs + 1));
            std::string lval = toLowerASCII(val);
            if (lval.find("min(") != std::string::npos || lval.find("max(") != std::string::npos ||
                lval.find("clamp(") != std::string::npos || lval.find("color-mix(") != std::string::npos ||
                lval.find("accent-color") != std::string::npos ||
                lval.find("-inline") != std::string::npos || lval.find("-block") != std::string::npos ||
                lval.find("inline-size") != std::string::npos || lval.find("block-size") != std::string::npos ||
                lval.find("inset") != std::string::npos || lval.find("letter-spacing") != std::string::npos ||
                lval.find("word-spacing") != std::string::npos ||
                lval.find("small-caps") != std::string::npos ||
                lval.find("place-items") != std::string::npos || lval.find("place-content") != std::string::npos ||
                lval.find("place-self") != std::string::npos || lval.find("break-spaces") != std::string::npos ||
                lval.find("light-dark(") != std::string::npos ||
                lval.find("writing-mode") != std::string::npos ||
                lval.find("underline-offset") != std::string::npos || lval.find("list-style") != std::string::npos ||
                lval.find("border-image") != std::string::npos || hasCssColor4Syntax(lval)) {
                std::string rewritten = preprocessCssForLitehtml(val, viewportW, viewportH);
                out.append(work, p, vs + 1 - p);
                out += rewritten;
                out.push_back(q);
            } else {
                out.append(work, p, ve + 1 - p);
            }
            p = ve + 1;
        }
        work = std::move(out);
    }
    if (lhtml.find(":has(") != std::string::npos ||
        (lhtml.find(":nth-child(") != std::string::npos && lhtml.find(" of ") != std::string::npos)) {
        work = applyHasAndNthChildOfSelectors(work);
    }
    if (lhtml.find("@starting-style") != std::string::npos || lhtml.find("field-sizing") != std::string::npos) {
        work = applyCssSprint25Transforms(work);
    }
    if (lhtml.find("@scope") != std::string::npos) {
        work = applyCssScopeRules(work);
    }
    if (lhtml.find("initial-letter") != std::string::npos || lhtml.find("content-visibility") != std::string::npos ||
        lhtml.find("::highlight(") != std::string::npos) {
        work = applyCssSprint24Transforms(work);
    }
    if (lhtml.find("first-letter") != std::string::npos || lhtml.find("::backdrop") != std::string::npos ||
        lhtml.find("::selection") != std::string::npos || lhtml.find("scroll-margin-top") != std::string::npos ||
        lhtml.find("scroll-padding-top") != std::string::npos) {
        work = applyFirstLetterAndBackdropPseudos(work);
    }
    if (lhtml.find("counter-reset") != std::string::npos || lhtml.find("counter-increment") != std::string::npos ||
        lhtml.find("counter(") != std::string::npos || lhtml.find("counters(") != std::string::npos) {
        work = applyCssCounters(work);
    }
    if (lhtml.find("tab-size") != std::string::npos) {
        work = applyCssTabSize(work);
    }
    if (lhtml.find("@counter-style") != std::string::npos) {
        work = applyCssCounterStyles(work);
    }
    if (lhtml.find("::marker") != std::string::npos) {
        work = applyCssListMarkerPseudo(work);
    }
    if (lhtml.find("caret-color") != std::string::npos || lhtml.find("text-emphasis") != std::string::npos) {
        work = applyCssCaretAndTextEmphasis(work);
    }
    if (lhtml.find("scroll-snap-type") != std::string::npos || lhtml.find("scroll-snap-align") != std::string::npos) {
        work = applyCssScrollSnapMarkers(work);
    }
    if (lhtml.find("image-rendering") != std::string::npos || lhtml.find("line-clamp") != std::string::npos ||
        lhtml.find("text-align-last") != std::string::npos) {
        work = applyCssSprint23Markers(work);
    }
    if (hasMathML) {
        work = applyMathMlTransforms(work);
    }
    if (toLowerASCII(work).find("background-clip") != std::string::npos ||
        toLowerASCII(work).find("text-stroke") != std::string::npos) {
        work = applyBgClipTextTransforms(work);
    }
    if (toLowerASCII(work).find("text-wrap") != std::string::npos) {
        work = applyCssTextWrapBalance(work);
    }
    return work;
}

} // namespace mac
