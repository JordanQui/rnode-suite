// SPICE-style numbers and {expressions} for the netlist reader.
//
// Numbers accept the SPICE scale suffixes (f p n u m k meg g t, case
// insensitive) and trailing unit letters ("10uF", "4k7" is NOT SPICE and is
// rejected on purpose: the netlists use "4.7k"). Expressions inside braces
// support + - * / ^, parentheses, unary minus, parameter names and the
// functions min, max, abs, exp, log, sqrt, pow.
#pragma once
#include <cctype>
#include <cmath>
#include <map>
#include <stdexcept>
#include <string>

namespace ems::spice {

inline std::string lower(std::string s)
{
    for (auto& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

// Parse a SPICE number at s[pos]; advances pos. Returns false if no number.
inline bool parseNumber(const std::string& s, size_t& pos, double& out)
{
    size_t p = pos;
    if (p < s.size() && (s[p] == '+' || s[p] == '-')) ++p;
    size_t d0 = p;
    while (p < s.size() && (std::isdigit((unsigned char)s[p]) || s[p] == '.')) ++p;
    if (p == d0) return false;
    if (p < s.size() && (s[p] == 'e' || s[p] == 'E')) {
        size_t q = p + 1;
        if (q < s.size() && (s[q] == '+' || s[q] == '-')) ++q;
        if (q < s.size() && std::isdigit((unsigned char)s[q])) {
            while (q < s.size() && std::isdigit((unsigned char)s[q])) ++q;
            p = q;
        }
    }
    double v = std::stod(s.substr(pos, p - pos));
    // scale suffix
    std::string rest = lower(s.substr(p, 3));
    double scale = 1.0;
    size_t used = 0;
    if (rest.rfind("meg", 0) == 0) { scale = 1e6; used = 3; }
    else if (!rest.empty()) {
        switch (rest[0]) {
        case 't': scale = 1e12; used = 1; break;
        case 'g': scale = 1e9; used = 1; break;
        case 'k': scale = 1e3; used = 1; break;
        case 'm': scale = 1e-3; used = 1; break;
        case 'u': scale = 1e-6; used = 1; break;
        case 'n': scale = 1e-9; used = 1; break;
        case 'p': scale = 1e-12; used = 1; break;
        case 'f': scale = 1e-15; used = 1; break;
        default: break;
        }
    }
    p += used;
    // swallow unit letters (F, V, A, Ohm, Hz...)
    while (p < s.size() && std::isalpha((unsigned char)s[p])) ++p;
    pos = p;
    out = v * scale;
    return true;
}

class ExprEval
{
public:
    explicit ExprEval(const std::map<std::string, double>& params) : P(params) {}

    double eval(const std::string& text)
    {
        s = text;
        i = 0;
        double v = parseSum();
        skip();
        if (i != s.size()) throw std::runtime_error("expression: trailing text in '" + text + "'");
        return v;
    }

private:
    const std::map<std::string, double>& P;
    std::string s;
    size_t i = 0;

    void skip() { while (i < s.size() && std::isspace((unsigned char)s[i])) ++i; }
    double parseSum()
    {
        double v = parseProd();
        for (;;) {
            skip();
            if (i < s.size() && s[i] == '+') { ++i; v += parseProd(); }
            else if (i < s.size() && s[i] == '-') { ++i; v -= parseProd(); }
            else return v;
        }
    }
    double parseProd()
    {
        double v = parsePow();
        for (;;) {
            skip();
            if (i < s.size() && s[i] == '*') { ++i; v *= parsePow(); }
            else if (i < s.size() && s[i] == '/') { ++i; v /= parsePow(); }
            else return v;
        }
    }
    double parsePow()
    {
        double v = parseUnary();
        skip();
        if (i < s.size() && s[i] == '^') { ++i; return std::pow(v, parsePow()); }
        return v;
    }
    double parseUnary()
    {
        skip();
        if (i < s.size() && s[i] == '-') { ++i; return -parseUnary(); }
        if (i < s.size() && s[i] == '+') { ++i; return parseUnary(); }
        return parseAtom();
    }
    double parseAtom()
    {
        skip();
        if (i >= s.size()) throw std::runtime_error("expression: unexpected end in '" + s + "'");
        if (s[i] == '(') {
            ++i;
            double v = parseSum();
            skip();
            if (i >= s.size() || s[i] != ')') throw std::runtime_error("expression: missing ')' in '" + s + "'");
            ++i;
            return v;
        }
        if (std::isdigit((unsigned char)s[i]) || s[i] == '.') {
            double v;
            if (!parseNumber(s, i, v)) throw std::runtime_error("expression: bad number in '" + s + "'");
            return v;
        }
        if (std::isalpha((unsigned char)s[i]) || s[i] == '_') {
            size_t j = i;
            while (j < s.size() && (std::isalnum((unsigned char)s[j]) || s[j] == '_')) ++j;
            std::string name = lower(s.substr(i, j - i));
            i = j;
            skip();
            if (i < s.size() && s[i] == '(') { // function call
                ++i;
                double a = parseSum();
                double b = 0.0;
                bool two = false;
                skip();
                if (i < s.size() && s[i] == ',') { ++i; b = parseSum(); two = true; skip(); }
                if (i >= s.size() || s[i] != ')') throw std::runtime_error("expression: missing ')' after " + name);
                ++i;
                if (name == "min" && two) return std::min(a, b);
                if (name == "max" && two) return std::max(a, b);
                if (name == "pow" && two) return std::pow(a, b);
                if (name == "abs") return std::fabs(a);
                if (name == "exp") return std::exp(a);
                if (name == "log") return std::log(a);
                if (name == "sqrt") return std::sqrt(a);
                throw std::runtime_error("expression: unknown function " + name);
            }
            auto it = P.find(name);
            if (it == P.end()) throw std::runtime_error("expression: unknown parameter '" + name + "'");
            return it->second;
        }
        throw std::runtime_error("expression: unexpected '" + std::string(1, s[i]) + "' in '" + s + "'");
    }
};

// A value field of the netlist: a number, a {expression} or a bare parameter.
inline double evalValue(const std::string& tok, const std::map<std::string, double>& params)
{
    if (tok.empty()) throw std::runtime_error("empty value");
    if (tok.front() == '{') {
        if (tok.back() != '}') throw std::runtime_error("unterminated {expression}: " + tok);
        ExprEval e(params);
        return e.eval(tok.substr(1, tok.size() - 2));
    }
    size_t p = 0;
    double v;
    if (parseNumber(tok, p, v) && p == tok.size()) return v;
    ExprEval e(params);
    return e.eval(tok);
}

} // namespace ems::spice
