// Transistor-level circuit engine (reference model).
//
// Reads the SPICE netlists of spice/circuits (the same files ngspice runs),
// builds a modified nodal analysis and solves it with Newton-Raphson
// (SPICE junction limiting, gmin and source stepping for the operating
// point) and trapezoidal integration of every capacitor and junction charge.
// It is the "reference" model of docs/04: exact to the transcribed circuit,
// far too heavy for real time, used offline (Ultra/offline render, tests,
// tabulation of the static parts of the real-time models).
//
// Allocation happens only in load() / build(); dcOp() and step() reuse the
// buffers. Dense LU with partial pivoting (the EMS sub-circuits have < 80
// unknowns).
#pragma once
#include <cstdio>
#include "Devices.h"
#include "Expr.h"

#include <cmath>
#include <fstream>
#include <functional>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace ems::spice {

enum class Integration { Trapezoidal, BackwardEuler };

class Circuit
{
public:
    // ---------------------------------------------------------------- loading
    // Parse a netlist file. `overrides` replace .param values of the file.
    void loadFile(const std::string& path, const std::map<std::string, double>& overrides = {})
    {
        std::vector<std::string> lines;
        readLines(path, lines);
        build(lines, overrides);
    }
    void loadText(const std::string& text, const std::string& baseDir = ".",
                  const std::map<std::string, double>& overrides = {})
    {
        std::vector<std::string> lines;
        std::istringstream is(text);
        appendLines(is, baseDir, lines);
        build(lines, overrides);
    }

    // ------------------------------------------------------------- parameters
    void setParam(const std::string& name, double v)
    {
        params_[lower(name)] = v;
        refreshValues();
    }
    double param(const std::string& name) const { return params_.at(lower(name)); }
    bool hasParam(const std::string& name) const { return params_.count(lower(name)) != 0; }

    // Junction temperature of every device, kelvin (drift, warm-up).
    void setTemperature(double tempK)
    {
        tempK_ = tempK;
        for (auto& d : diodes_) d.m.setTemperature(tempK, d.isScale);
        for (auto& q : bjts_) q.m.setTemperature(tempK, q.isScale, q.bfScale);
        for (auto& j : jfets_) j.m.setTemperature(tempK, j.vtoShift, j.betaScale);
    }
    double temperature() const { return tempK_; }

    // Per-instance tolerances (component profiles, see docs/06).
    void setBjtTolerance(const std::string& name, double isScale, double bfScale)
    {
        auto& q = bjts_.at(index(bjtIndex_, name));
        q.isScale = isScale;
        q.bfScale = bfScale;
        q.m.setTemperature(tempK_, isScale, bfScale);
    }
    void setJfetTolerance(const std::string& name, double vtoShift, double betaScale)
    {
        auto& j = jfets_.at(index(jfetIndex_, name));
        j.vtoShift = vtoShift;
        j.betaScale = betaScale;
        j.m.setTemperature(tempK_, vtoShift, betaScale);
    }
    void setDiodeTolerance(const std::string& name, double isScale)
    {
        auto& d = diodes_.at(index(diodeIndex_, name));
        d.isScale = isScale;
        d.m.setTemperature(tempK_, isScale);
    }
    // Multiplicative tolerance on a resistor or capacitor value (applied over
    // the netlist value, kept across refreshValues()).
    void setValueScale(const std::string& elem, double scale)
    {
        std::string n = lower(elem);
        for (auto& r : res_) if (r.name == n) { r.scale = scale; refreshValues(); return; }
        for (auto& c : caps_) if (c.name == n) { c.scale = scale; refreshValues(); return; }
        throw std::runtime_error("setValueScale: no element " + elem);
    }

    // ---------------------------------------------------------------- sources
    // Independent voltage sources can be driven from outside (audio, CV):
    // externalSource(name) returns a handle; setSource(handle, volts).
    int externalSource(const std::string& name)
    {
        int k = index(vsrcIndex_, name);
        vsrc_[k].external = true;
        return k;
    }
    void setSource(int handle, double v) { vsrc_[handle].extValue = v; }

    // ------------------------------------------------------------------ nodes
    int node(const std::string& name) const
    {
        std::string n = lower(name);
        if (n == "0" || n == "gnd") return 0;
        auto it = nodeIndex_.find(n);
        if (it == nodeIndex_.end()) throw std::runtime_error("unknown node " + name);
        return it->second;
    }
    double v(int nodeIdx) const { return nodeIdx == 0 ? 0.0 : x_[nodeIdx - 1]; }
    double v(const std::string& name) const { return v(node(name)); }
    // current through a voltage source (into its + terminal, SPICE sign)
    double sourceCurrent(const std::string& name) const
    {
        int k = index(vsrcIndex_, name);
        return x_[nNodes_ + k];
    }
    int unknowns() const { return n_; }
    double time() const { return t_; }

    // -------------------------------------------------------------- analyses
    Integration method = Integration::Trapezoidal;
    int maxIter = 100;
    double reltol = 1e-6, vntol = 1e-9, abstol = 1e-14;
    int lastIterations = 0;

    // DC operating point. Returns false if nothing converged.
    bool dcOp()
    {
        dc_ = true;
        t_ = 0.0;
        std::fill(x_.begin(), x_.end(), 0.0);
        resetLimits();
        bool ok = newton(1.0, 0.0, maxIter);
        if (!ok) { // gmin stepping
            std::fill(x_.begin(), x_.end(), 0.0);
            resetLimits();
            ok = true;
            for (double g = 1e-2; g > 1e-13; g *= 0.1) {
                if (!newton(1.0, g, maxIter)) { ok = false; break; }
            }
            if (ok) ok = newton(1.0, 0.0, maxIter);
        }
        if (!ok) { // source stepping
            std::fill(x_.begin(), x_.end(), 0.0);
            resetLimits();
            ok = true;
            for (int s = 1; s <= 20 && ok; ++s) ok = newton(s / 20.0, 0.0, maxIter);
        }
        dc_ = false;
        if (ok) initCharges();
        return ok;
    }

    // One transient step of length h. The state at time() + h replaces the
    // current one. Returns false (and keeps the previous state) if Newton fails.
    bool step(double h)
    {
        h_ = h;
        xPrev_ = x_;
        double tPrev = t_;
        t_ = tPrev + h;
        bool ok = newton(1.0, 0.0, maxIter);
        if (!ok) { x_ = xPrev_; t_ = tPrev; return false; }
        acceptCharges();
        return true;
    }

private:
    // ------------------------------------------------------------- elements
    struct Res { std::string name, expr; int a, b; double g = 0, scale = 1; };
    struct Cap { std::string name, expr; int a, b; double c = 0, scale = 1; double q = 0, i = 0, qn = 0, in = 0; };
    struct VSrc
    {
        std::string name; int a, b;
        std::string dcExpr; double dc = 0;
        int kind = 0; // 0 dc, 1 pulse, 2 sin
        std::vector<double> args;
        bool external = false; double extValue = 0;
    };
    struct ISrc { std::string name, expr; int a, b; double val = 0; };
    struct Vcvs { std::string name, expr; int a, b, ca, cb; double gain = 0; };
    struct Vccs { std::string name, expr; int a, b, ca, cb; double gm = 0; };
    struct Charge { double q = 0, i = 0, qn = 0, in = 0; };
    struct Dio
    {
        std::string name; int a, k; DiodeModel m; double area = 1, isScale = 1;
        double vlim = 0; Charge ch;
    };
    struct Bjt
    {
        std::string name; int c, b, e; BjtModel m; double area = 1, isScale = 1, bfScale = 1;
        double vbeLim = 0, vbcLim = 0; Charge qbe, qbc;
    };
    struct Jfet
    {
        std::string name; int d, g, s; JfetModel m; double area = 1, vtoShift = 0, betaScale = 1;
        double vgsLim = 0, vgdLim = 0; Charge qgs, qgd;
    };

    std::map<std::string, double> params_;
    std::map<std::string, ModelCard> models_;
    std::map<std::string, int> nodeIndex_;
    std::map<std::string, int> bjtIndex_, jfetIndex_, diodeIndex_, vsrcIndex_;
    std::vector<Res> res_;
    std::vector<Cap> caps_;
    std::vector<VSrc> vsrc_;
    std::vector<ISrc> isrc_;
    std::vector<Vcvs> vcvs_;
    std::vector<Vccs> vccs_;
    std::vector<Dio> diodes_;
    std::vector<Bjt> bjts_;
    std::vector<Jfet> jfets_;

    int nNodes_ = 0, n_ = 0;
    std::vector<double> A_, rhs_, x_, xPrev_, xNew_;
    std::vector<int> perm_;
    double t_ = 0, h_ = 1e-6, tempK_ = kTnom;
    bool dc_ = true;

    static int index(const std::map<std::string, int>& m, const std::string& name)
    {
        auto it = m.find(lower(name));
        if (it == m.end()) throw std::runtime_error("no element " + name);
        return it->second;
    }

    // ---------------------------------------------------------------- reading
    static void readLines(const std::string& path, std::vector<std::string>& out)
    {
        std::ifstream f(path);
        if (!f) throw std::runtime_error("cannot open " + path);
        auto slash = path.find_last_of('/');
        std::string dir = slash == std::string::npos ? "." : path.substr(0, slash);
        appendLines(f, dir, out);
    }
    static void appendLines(std::istream& is, const std::string& dir, std::vector<std::string>& out)
    {
        std::string line;
        bool first = true;
        bool inControl = false;
        while (std::getline(is, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (first) { first = false; if (!line.empty() && line[0] == '*') continue; }
            std::string l = lower(trim(line));
            if (l.empty() || l[0] == '*') continue;
            if (l.rfind(".control", 0) == 0) { inControl = true; continue; }
            if (l.rfind(".endc", 0) == 0) { inControl = false; continue; }
            if (inControl) continue;
            // inline comments ; or $
            auto sc = line.find_first_of(";$");
            if (sc != std::string::npos) line = line.substr(0, sc);
            if (l[0] == '+') {
                if (!out.empty()) out.back() += " " + trim(line).substr(1);
                continue;
            }
            if (l.rfind(".include", 0) == 0 || l.rfind(".inc ", 0) == 0 || l.rfind(".lib ", 0) == 0) {
                std::istringstream ls(trim(line));
                std::string kw, file;
                ls >> kw >> file;
                if (!file.empty() && (file.front() == '"' || file.front() == '\'')) file = file.substr(1, file.size() - 2);
                std::string p = file[0] == '/' ? file : dir + "/" + file;
                std::ifstream f(p);
                if (!f) throw std::runtime_error("cannot open include " + p);
                auto slash = p.find_last_of('/');
                std::vector<std::string> sub;
                appendLinesNoTitle(f, p.substr(0, slash), sub);
                out.insert(out.end(), sub.begin(), sub.end());
                continue;
            }
            out.push_back(trim(line));
        }
    }
    static void appendLinesNoTitle(std::istream& is, const std::string& dir, std::vector<std::string>& out)
    {
        // included files have no title line: prepend a dummy one
        std::stringstream ss;
        ss << "* include\n" << is.rdbuf();
        appendLines(ss, dir, out);
    }
    static std::string trim(const std::string& s)
    {
        size_t a = s.find_first_not_of(" \t");
        if (a == std::string::npos) return "";
        size_t b = s.find_last_not_of(" \t");
        return s.substr(a, b - a + 1);
    }
    // split on blanks, keeping {...} and (...) groups together
    static std::vector<std::string> tokens(const std::string& line)
    {
        std::vector<std::string> t;
        std::string cur;
        int depth = 0;
        for (char ch : line) {
            if (ch == '{' || ch == '(') ++depth;
            if (ch == '}' || ch == ')') --depth;
            if ((ch == ' ' || ch == '\t' || (ch == ',' && depth == 0)) && depth == 0) {
                if (!cur.empty()) { t.push_back(cur); cur.clear(); }
            } else cur += ch;
        }
        if (!cur.empty()) t.push_back(cur);
        return t;
    }

    int nodeOf(const std::string& name)
    {
        std::string n = lower(name);
        if (n == "0" || n == "gnd") return 0;
        auto it = nodeIndex_.find(n);
        if (it != nodeIndex_.end()) return it->second;
        int k = (int)nodeIndex_.size() + 1;
        nodeIndex_[n] = k;
        return k;
    }

    void parseModel(const std::string& line)
    {
        // .model NAME TYPE(k=v k=v ...)   or   .model NAME TYPE k=v ...
        std::string s = line;
        for (auto& ch : s) if (ch == '(' || ch == ')' || ch == ',') ch = ' ';
        std::istringstream is(s);
        std::string kw, name, type;
        is >> kw >> name >> type;
        ModelCard c;
        c.name = lower(name);
        c.type = lower(type);
        std::string kv;
        while (is >> kv) {
            auto eq = kv.find('=');
            if (eq == std::string::npos) {
                // "k = v" with spaces
                std::string eqs, val;
                if (!(is >> eqs)) break;
                if (eqs == "=") { is >> val; kv = kv + "=" + val; eq = kv.find('='); }
                else continue;
            }
            std::string k = lower(kv.substr(0, eq));
            std::string v = kv.substr(eq + 1);
            size_t pos = 0;
            double d;
            if (parseNumber(v, pos, d)) c.p[k] = d; // text fields (mfg=...) ignored
        }
        models_[c.name] = c;
    }

    void parseParam(const std::string& line, const std::map<std::string, double>& overrides)
    {
        std::string body = trim(line.substr(6));
        // name=value pairs; values may be {expr}
        size_t i = 0;
        while (i < body.size()) {
            while (i < body.size() && std::isspace((unsigned char)body[i])) ++i;
            size_t eq = body.find('=', i);
            if (eq == std::string::npos) break;
            std::string name = lower(trim(body.substr(i, eq - i)));
            size_t j = eq + 1;
            while (j < body.size() && std::isspace((unsigned char)body[j])) ++j;
            size_t k = j;
            int depth = 0;
            while (k < body.size()) {
                char ch = body[k];
                if (ch == '{' || ch == '(') ++depth;
                if (ch == '}' || ch == ')') --depth;
                if (depth == 0 && std::isspace((unsigned char)ch)) break;
                ++k;
            }
            std::string val = body.substr(j, k - j);
            auto ov = overrides.find(name);
            params_[name] = ov != overrides.end() ? ov->second : evalValue(val, params_);
            i = k;
        }
    }

    void build(const std::vector<std::string>& lines, const std::map<std::string, double>& overrides)
    {
        *this = Circuit();
        for (auto& kv : overrides) params_[lower(kv.first)] = kv.second;
        // pass 1: parameters and models
        for (auto& line : lines) {
            std::string l = lower(line);
            if (l.rfind(".param", 0) == 0) parseParam(line, overrides);
            else if (l.rfind(".model", 0) == 0) parseModel(line);
        }
        // pass 2: elements
        for (auto& line : lines) {
            if (line.empty() || line[0] == '.') continue;
            auto t = tokens(line);
            if (t.empty()) continue;
            std::string name = lower(t[0]);
            char kind = name[0];
            auto need = [&](size_t n) { if (t.size() < n) throw std::runtime_error("bad line: " + line); };
            // Ohmic series resistance of a device terminal (SPICE RS / RB / RE / RC /
            // RD): an internal node and a resistor, value divided by the area.
            auto series = [&](int ext, double r, const char* tag) {
                if (!(r > 0.0)) return ext;
                std::string in = name + "#" + tag;
                int n = nodeOf(in);
                char buf[40];
                std::snprintf(buf, sizeof buf, "%.12g", r);
                res_.push_back({in, buf, ext, n});
                return n;
            };
            switch (kind) {
            case 'r': need(4); res_.push_back({name, t[3], nodeOf(t[1]), nodeOf(t[2])}); break;
            case 'c': need(4); caps_.push_back({name, t[3], nodeOf(t[1]), nodeOf(t[2])}); break;
            case 'v': {
                need(3);
                VSrc s;
                s.name = name; s.a = nodeOf(t[1]); s.b = nodeOf(t[2]);
                s.dcExpr = "0";
                for (size_t k = 3; k < t.size(); ++k) {
                    std::string tk = lower(t[k]);
                    if (tk == "dc" && k + 1 < t.size()) { s.dcExpr = t[++k]; }
                    else if (tk == "ac") { if (k + 1 < t.size()) ++k; }
                    else if (tk.rfind("pulse", 0) == 0 || tk.rfind("sin", 0) == 0) {
                        s.kind = tk[0] == 'p' ? 1 : 2;
                        auto op = t[k].find('('), cp = t[k].rfind(')');
                        auto inner = tokens(t[k].substr(op + 1, cp - op - 1));
                        for (auto& a : inner) s.args.push_back(evalValue(a, params_));
                    } else if (k == 3) s.dcExpr = t[k];
                }
                vsrcIndex_[name] = (int)vsrc_.size();
                vsrc_.push_back(s);
                break;
            }
            case 'i': need(4); isrc_.push_back({name, t.size() > 4 && lower(t[3]) == "dc" ? t[4] : t[3], nodeOf(t[1]), nodeOf(t[2])}); break;
            case 'e': need(6); vcvs_.push_back({name, t[5], nodeOf(t[1]), nodeOf(t[2]), nodeOf(t[3]), nodeOf(t[4])}); break;
            case 'g': need(6); vccs_.push_back({name, t[5], nodeOf(t[1]), nodeOf(t[2]), nodeOf(t[3]), nodeOf(t[4])}); break;
            case 'd': {
                need(4);
                Dio d; d.name = name; d.a = nodeOf(t[1]); d.k = nodeOf(t[2]);
                d.m.fromCard(model(t[3], line));
                if (t.size() > 4) d.area = evalValue(t[4], params_);
                d.m.is *= d.area; d.m.dep.cj *= d.area; d.m.ibv *= d.area;
                d.a = series(d.a, model(t[3], line).get("rs", 0.0) / d.area, "rs");
                diodeIndex_[name] = (int)diodes_.size();
                diodes_.push_back(d);
                break;
            }
            case 'q': {
                need(5);
                Bjt q; q.name = name; q.c = nodeOf(t[1]); q.b = nodeOf(t[2]); q.e = nodeOf(t[3]);
                size_t mi = 4;
                if (!models_.count(lower(t[4])) && t.size() > 5) mi = 5; // substrate node given
                q.m.fromCard(model(t[mi], line));
                if (t.size() > mi + 1) q.area = evalValue(t[mi + 1], params_);
                q.m.is *= q.area; q.m.ise *= q.area; q.m.isc *= q.area;
                q.m.ikf *= q.area; q.m.ikr *= q.area; q.m.cje.cj *= q.area; q.m.cjc.cj *= q.area;
                {
                    const auto& mc = model(t[mi], line);
                    q.c = series(q.c, mc.get("rc", 0.0) / q.area, "rc");
                    q.b = series(q.b, mc.get("rb", 0.0) / q.area, "rb");
                    q.e = series(q.e, mc.get("re", 0.0) / q.area, "re");
                }
                bjtIndex_[name] = (int)bjts_.size();
                bjts_.push_back(q);
                break;
            }
            case 'j': {
                need(5);
                Jfet j; j.name = name; j.d = nodeOf(t[1]); j.g = nodeOf(t[2]); j.s = nodeOf(t[3]);
                j.m.fromCard(model(t[4], line));
                if (t.size() > 5) j.area = evalValue(t[5], params_);
                j.m.beta *= j.area; j.m.is *= j.area; j.m.cgs.cj *= j.area; j.m.cgd.cj *= j.area;
                {
                    const auto& mc = model(t[4], line);
                    j.d = series(j.d, mc.get("rd", 0.0) / j.area, "rd");
                    j.s = series(j.s, mc.get("rs", 0.0) / j.area, "rs");
                }
                jfetIndex_[name] = (int)jfets_.size();
                jfets_.push_back(j);
                break;
            }
            default:
                throw std::runtime_error("unsupported element: " + line);
            }
        }
        nNodes_ = (int)nodeIndex_.size();
        n_ = nNodes_ + (int)vsrc_.size() + (int)vcvs_.size();
        A_.assign((size_t)n_ * n_, 0.0);
        rhs_.assign(n_, 0.0);
        x_.assign(n_, 0.0);
        xPrev_.assign(n_, 0.0);
        xNew_.assign(n_, 0.0);
        perm_.assign(n_, 0);
        refreshValues();
        setTemperature(tempK_);
    }

    const ModelCard& model(const std::string& name, const std::string& line) const
    {
        auto it = models_.find(lower(name));
        if (it == models_.end()) throw std::runtime_error("unknown model " + name + " in: " + line);
        return it->second;
    }

    void refreshValues()
    {
        for (auto& r : res_) {
            double R = evalValue(r.expr, params_) * r.scale;
            if (R <= 0) throw std::runtime_error("non-positive resistor " + r.name);
            r.g = 1.0 / R;
        }
        for (auto& c : caps_) c.c = evalValue(c.expr, params_) * c.scale;
        for (auto& s : vsrc_) s.dc = evalValue(s.dcExpr, params_);
        for (auto& s : isrc_) s.val = evalValue(s.expr, params_);
        for (auto& e : vcvs_) e.gain = evalValue(e.expr, params_);
        for (auto& g : vccs_) g.gm = evalValue(g.expr, params_);
    }

    // --------------------------------------------------------------- sources
    double sourceValue(const VSrc& s, double t) const
    {
        if (s.external) return s.extValue;
        if (s.kind == 1 && !dc_) { // PULSE(v1 v2 td tr tf pw per)
            const auto& a = s.args;
            double v1 = a.size() > 0 ? a[0] : 0, v2 = a.size() > 1 ? a[1] : 0;
            double td = a.size() > 2 ? a[2] : 0, tr = a.size() > 3 ? a[3] : 0, tf = a.size() > 4 ? a[4] : 0;
            double pw = a.size() > 5 ? a[5] : 1e30, per = a.size() > 6 ? a[6] : 1e30;
            if (t < td) return v1;
            double tt = std::fmod(t - td, per);
            if (tt < tr) return v1 + (v2 - v1) * tt / std::max(tr, 1e-15);
            if (tt < tr + pw) return v2;
            if (tt < tr + pw + tf) return v2 + (v1 - v2) * (tt - tr - pw) / std::max(tf, 1e-15);
            return v1;
        }
        if (s.kind == 1 && dc_) return s.args.empty() ? 0.0 : s.args[0];
        if (s.kind == 2) { // SIN(vo va freq td)
            const auto& a = s.args;
            double vo = a.size() > 0 ? a[0] : 0, va = a.size() > 1 ? a[1] : 0, f = a.size() > 2 ? a[2] : 0;
            double td = a.size() > 3 ? a[3] : 0;
            if (dc_ || t < td) return vo;
            return vo + va * std::sin(2.0 * M_PI * f * (t - td));
        }
        return s.dc;
    }

    // --------------------------------------------------------------- stamping
    double& Aat(int r, int c) { return A_[(size_t)r * n_ + c]; }
    void stampG(int a, int b, double g)
    {
        if (a) Aat(a - 1, a - 1) += g;
        if (b) Aat(b - 1, b - 1) += g;
        if (a && b) { Aat(a - 1, b - 1) -= g; Aat(b - 1, a - 1) -= g; }
    }
    // current `i` flowing from a to b through the element (leaves a, enters b)
    void stampI(int a, int b, double i)
    {
        if (a) rhs_[a - 1] -= i;
        if (b) rhs_[b - 1] += i;
    }
    // transconductance: current gm*(v(ca)-v(cb)) flowing from a to b
    void stampGm(int a, int b, int ca, int cb, double gm)
    {
        if (a && ca) Aat(a - 1, ca - 1) += gm;
        if (a && cb) Aat(a - 1, cb - 1) -= gm;
        if (b && ca) Aat(b - 1, ca - 1) -= gm;
        if (b && cb) Aat(b - 1, cb - 1) += gm;
    }
    double vx(int n, const std::vector<double>& x) const { return n == 0 ? 0.0 : x[n - 1]; }

    // charge companion (trapezoidal / backward Euler). Returns {geq, ieq} such
    // that i = geq*v + ieq for the charge q(v) with capacitance c at v.
    void chargeCompanion(Charge& ch, double q, double c, double v, double& geq, double& ieq) const
    {
        if (dc_) { geq = 0; ieq = 0; ch.qn = q; ch.in = 0; return; }
        double i;
        if (method == Integration::Trapezoidal) {
            geq = 2.0 * c / h_;
            i = 2.0 * (q - ch.q) / h_ - ch.i;
        } else {
            geq = c / h_;
            i = (q - ch.q) / h_;
        }
        ieq = i - geq * v;
        ch.qn = q;
        ch.in = i;
    }

    void resetLimits()
    {
        for (auto& d : diodes_) d.vlim = 0;
        for (auto& q : bjts_) { q.vbeLim = 0; q.vbcLim = 0; }
        for (auto& j : jfets_) { j.vgsLim = 0; j.vgdLim = 0; }
    }

    // after the operating point: charges start at rest
    void initCharges()
    {
        for (auto& c : caps_) { c.q = c.c * (v(c.a) - v(c.b)); c.i = 0; }
        for (auto& d : diodes_) { d.ch.q = d.ch.qn; d.ch.i = 0; }
        for (auto& q : bjts_) { q.qbe.q = q.qbe.qn; q.qbe.i = 0; q.qbc.q = q.qbc.qn; q.qbc.i = 0; }
        for (auto& j : jfets_) { j.qgs.q = j.qgs.qn; j.qgs.i = 0; j.qgd.q = j.qgd.qn; j.qgd.i = 0; }
    }
    void acceptCharges()
    {
        for (auto& c : caps_) { c.q = c.qn; c.i = c.in; }
        for (auto& d : diodes_) { d.ch.q = d.ch.qn; d.ch.i = d.ch.in; }
        for (auto& q : bjts_) { q.qbe.q = q.qbe.qn; q.qbe.i = q.qbe.in; q.qbc.q = q.qbc.qn; q.qbc.i = q.qbc.in; }
        for (auto& j : jfets_) { j.qgs.q = j.qgs.qn; j.qgs.i = j.qgs.in; j.qgd.q = j.qgd.qn; j.qgd.i = j.qgd.in; }
    }

    void assemble(double srcScale, double gminStep)
    {
        std::fill(A_.begin(), A_.end(), 0.0);
        std::fill(rhs_.begin(), rhs_.end(), 0.0);
        const auto& x = x_;
        for (auto& r : res_) stampG(r.a, r.b, r.g);
        for (auto& c : caps_) {
            double vab = vx(c.a, x) - vx(c.b, x);
            if (dc_) { c.qn = c.c * vab; c.in = 0; continue; }
            double geq, i;
            if (method == Integration::Trapezoidal) { geq = 2.0 * c.c / h_; i = 2.0 * (c.c * vab - c.q) / h_ - c.i; }
            else { geq = c.c / h_; i = (c.c * vab - c.q) / h_; }
            c.qn = c.c * vab;
            c.in = i;
            stampG(c.a, c.b, geq);
            stampI(c.a, c.b, i - geq * vab);
        }
        for (auto& s : isrc_) stampI(s.a, s.b, s.val * srcScale);
        for (auto& g : vccs_) stampGm(g.a, g.b, g.ca, g.cb, g.gm);
        int row = nNodes_;
        for (auto& s : vsrc_) {
            if (s.a) { Aat(s.a - 1, row) += 1; Aat(row, s.a - 1) += 1; }
            if (s.b) { Aat(s.b - 1, row) -= 1; Aat(row, s.b - 1) -= 1; }
            rhs_[row] = sourceValue(s, t_) * srcScale;
            ++row;
        }
        for (auto& e : vcvs_) {
            if (e.a) { Aat(e.a - 1, row) += 1; Aat(row, e.a - 1) += 1; }
            if (e.b) { Aat(e.b - 1, row) -= 1; Aat(row, e.b - 1) -= 1; }
            if (e.ca) Aat(row, e.ca - 1) -= e.gain;
            if (e.cb) Aat(row, e.cb - 1) += e.gain;
            ++row;
        }
        if (gminStep > 0) for (int k = 0; k < nNodes_; ++k) Aat(k, k) += gminStep;

        for (auto& d : diodes_) loadDiode(d, x);
        for (auto& q : bjts_) loadBjt(q, x);
        for (auto& j : jfets_) loadJfet(j, x);
    }

    void loadDiode(Dio& d, const std::vector<double>& x)
    {
        const auto& m = d.m;
        double vd = vx(d.a, x) - vx(d.k, x);
        const bool brk = m.bv > 0.0 && vd < std::min(0.0, -m.bv + 10.0 * m.vte);
        if (brk) { // limit the step on the breakdown exponential (as ngspice)
            double vr = -(vd + m.bv), vrOld = -(d.vlim + m.bv);
            vd = -(pnjlim(vr, vrOld, m.vte, m.vcrit) + m.bv);
        } else {
            vd = pnjlim(vd, d.vlim, m.vte, m.vcrit);
        }
        d.vlim = vd;
        double ev = std::exp(std::min(vd / m.vte, 700.0));
        double id = m.isT * (ev - 1.0) + kGmin * vd;
        double gd = m.isT * ev / m.vte + kGmin;
        if (m.bv > 0.0) { // breakdown branch: -IBV exp(-(BV + v) / (N VT))
            double eb = std::exp(std::min(-(m.bv + vd) / m.vte, 700.0));
            id -= m.ibv * eb;
            gd += m.ibv * eb / m.vte;
        }
        stampG(d.a, d.k, gd);
        stampI(d.a, d.k, id - gd * vd);
        // charge: depletion + diffusion
        double q, c;
        m.dep.eval(vd, q, c);
        double idf = m.isT * (ev - 1.0); // diffusion charge: forward current only
        q += m.tt * idf;
        c += m.tt * m.isT * ev / m.vte;
        double geq, ieq;
        chargeCompanion(d.ch, q, c, vd, geq, ieq);
        if (!dc_) { stampG(d.a, d.k, geq); stampI(d.a, d.k, ieq); }
    }

    void loadBjt(Bjt& q, const std::vector<double>& x)
    {
        const auto& m = q.m;
        const double p = m.pol;
        double vbe = p * (vx(q.b, x) - vx(q.e, x));
        double vbc = p * (vx(q.b, x) - vx(q.c, x));
        vbe = pnjlim(vbe, q.vbeLim, m.vt * m.nf, m.vcrit);
        vbc = pnjlim(vbc, q.vbcLim, m.vt * m.nr, m.vcrit);
        q.vbeLim = vbe;
        q.vbcLim = vbc;
        const double vte = m.nf * m.vt, vtc = m.nr * m.vt;
        double ebe = std::exp(std::min(vbe / vte, 700.0));
        double cbe = m.isT * (ebe - 1.0) + kGmin * vbe;
        double gbe = m.isT * ebe / vte + kGmin;
        double cben = 0, gben = 0;
        if (m.iseT > 0) {
            double e = std::exp(std::min(vbe / (m.ne * m.vt), 700.0));
            cben = m.iseT * (e - 1.0);
            gben = m.iseT * e / (m.ne * m.vt);
        }
        double ebc = std::exp(std::min(vbc / vtc, 700.0));
        double cbc = m.isT * (ebc - 1.0) + kGmin * vbc;
        double gbc = m.isT * ebc / vtc + kGmin;
        double cbcn = 0, gbcn = 0;
        if (m.iscT > 0) {
            double e = std::exp(std::min(vbc / (m.nc * m.vt), 700.0));
            cbcn = m.iscT * (e - 1.0);
            gbcn = m.iscT * e / (m.nc * m.vt);
        }
        // base charge
        double invVaf = m.vaf > 0 ? 1.0 / m.vaf : 0.0, invVar = m.var > 0 ? 1.0 / m.var : 0.0;
        double q1 = 1.0 / (1.0 - invVaf * vbc - invVar * vbe);
        double qb, dqbdve, dqbdvc;
        double oik = m.ikf > 0 ? 1.0 / m.ikf : 0.0, oikr = m.ikr > 0 ? 1.0 / m.ikr : 0.0;
        if (oik == 0 && oikr == 0) {
            qb = q1;
            dqbdve = q1 * qb * invVar;
            dqbdvc = q1 * qb * invVaf;
        } else {
            double q2 = oik * cbe + oikr * cbc;
            double arg = std::max(0.0, 1.0 + 4.0 * q2);
            double sq = arg > 0 ? std::sqrt(arg) : 1.0;
            qb = q1 * (1.0 + sq) / 2.0;
            dqbdve = q1 * (qb * invVar + oik * gbe / sq);
            dqbdvc = q1 * (qb * invVaf + oikr * gbc / sq);
        }
        double cc = (cbe - cbc) / qb - cbc / m.brT - cbcn;
        double cb = cbe / m.bfT + cben + cbc / m.brT + cbcn;
        double gpi = gbe / m.bfT + gben;
        double gmu = gbc / m.brT + gbcn;
        double gm = (gbe - (cbe - cbc) * dqbdve / qb) / qb;
        double go = (gbc + (cbe - cbc) * dqbdvc / qb) / qb;
        // terminal currents into C and B (device convention, NPN polarity)
        // ic = cc, dic/dvbe = gm, dic/dvbc = -go - gmu
        // ib = cb, dib/dvbe = gpi, dib/dvbc = gmu
        const int C = q.c, B = q.b, E = q.e;
        // express in node voltages: vbe = p(vB - vE), vbc = p(vB - vC)
        // current into C:  p*ic ; into B: p*ib ; into E: -p*(ic+ib)
        auto stampDev = [&](int node, double i0, double dVbe, double dVbc) {
            // current INTO device at `node` = p*(i0 + dVbe*dvbe + dVbc*dvbc) (linearised)
            // KCL row: + current leaving node into device
            if (!node) return;
            int r = node - 1;
            // derivatives wrt node voltages
            double dB = p * p * (dVbe + dVbc), dE = -p * p * dVbe, dC = -p * p * dVbc;
            if (B) Aat(r, B - 1) += dB;
            if (E) Aat(r, E - 1) += dE;
            if (C) Aat(r, C - 1) += dC;
            double iLin = p * i0 - (dB * vx(B, x) + dE * vx(E, x) + dC * vx(C, x));
            rhs_[r] -= iLin;
        };
        // use limited voltages: correct the linearisation point
        double vBn = vx(B, x), vEn = vx(E, x), vCn = vx(C, x);
        double dvbe = vbe - p * (vBn - vEn), dvbc = vbc - p * (vBn - vCn);
        // i(v_lim) expressed around the actual node voltages: i0' = i0 - J*dv
        double icA = cc - (gm * dvbe + (-go - gmu) * dvbc);
        double ibA = cb - (gpi * dvbe + gmu * dvbc);
        stampDev(C, icA, gm, -go - gmu);
        stampDev(B, ibA, gpi, gmu);
        stampDev(E, -(icA + ibA), -(gm + gpi), -(-go - gmu + gmu));

        // charges: depletion + diffusion on BE and BC
        double qbe, cbeCap, qbc, cbcCap;
        m.cje.eval(vbe, qbe, cbeCap);
        m.cjc.eval(vbc, qbc, cbcCap);
        qbe += m.tf * (cbe - kGmin * vbe);
        cbeCap += m.tf * (gbe - kGmin);
        qbc += m.tr * (cbc - kGmin * vbc);
        cbcCap += m.tr * (gbc - kGmin);
        double geq, ieq;
        chargeCompanion(q.qbe, qbe, cbeCap, vbe, geq, ieq);
        if (!dc_) { stampG(B, E, geq); stampI(B, E, p * ieq); }
        chargeCompanion(q.qbc, qbc, cbcCap, vbc, geq, ieq);
        if (!dc_) { stampG(B, C, geq); stampI(B, C, p * ieq); }
    }

    void loadJfet(Jfet& j, const std::vector<double>& x)
    {
        const auto& m = j.m;
        const double p = m.pol;
        double vgs = p * (vx(j.g, x) - vx(j.s, x));
        double vgd = p * (vx(j.g, x) - vx(j.d, x));
        // limiting (gate junctions and channel)
        double vgsL = fetlim(vgs, j.vgsLim, m.vtoT);
        double vgdL = fetlim(vgd, j.vgdLim, m.vtoT);
        vgsL = pnjlim(vgsL, j.vgsLim, m.vte, m.vcrit);
        vgdL = pnjlim(vgdL, j.vgdLim, m.vte, m.vcrit);
        j.vgsLim = vgsL;
        j.vgdLim = vgdL;
        double dvgs = vgsL - vgs, dvgd = vgdL - vgd;
        vgs = vgsL; vgd = vgdL;
        double vds = vgs - vgd;
        // gate diodes
        double eg = std::exp(std::min(vgs / m.vte, 700.0));
        double cg = m.isT * (eg - 1.0) + kGmin * vgs, ggs = m.isT * eg / m.vte + kGmin;
        double ed = std::exp(std::min(vgd / m.vte, 700.0));
        double cgd = m.isT * (ed - 1.0) + kGmin * vgd, ggd = m.isT * ed / m.vte + kGmin;
        // channel (drain current into D, flowing D -> S)
        double cdrain = 0, gm = 0, gds = 0;
        bool inverse = false;
        const double beta = m.betaT, lam = m.lambda, vto = m.vtoT;
        if (vds >= 0) {
            double vgst = vgs - vto;
            if (vgst > 0) {
                double betap = beta * (1.0 + lam * vds);
                if (vgst <= vds) { cdrain = betap * vgst * vgst; gm = 2 * betap * vgst; gds = lam * beta * vgst * vgst; }
                else { cdrain = betap * vds * (2 * vgst - vds); gm = 2 * betap * vds; gds = 2 * betap * (vgst - vds) + lam * beta * vds * (2 * vgst - vds); }
            }
        } else { // inverse mode: drain and source swap roles
            double vgdt = vgd - vto;
            double vsd = -vds;
            if (vgdt > 0) {
                double betap = beta * (1.0 + lam * vsd);
                double cs, gmd, gsd;
                if (vgdt <= vsd) { cs = betap * vgdt * vgdt; gmd = 2 * betap * vgdt; gsd = lam * beta * vgdt * vgdt; }
                else { cs = betap * vsd * (2 * vgdt - vsd); gmd = 2 * betap * vsd; gsd = 2 * betap * (vgdt - vsd) + lam * beta * vsd * (2 * vgdt - vsd); }
                // channel current S -> D is cs(vgd, vsd), vsd = vgd - vgs: cdrain = -cs
                cdrain = -cs;
                gm = gsd;            // d cdrain / d vgs
                gds = -(gmd + gsd);  // d cdrain / d vgd
                inverse = true;
            }
        }
        stampJfet(j, x, p, cg, ggs, cgd, ggd, cdrain, gm, gds, inverse, dvgs, dvgd);
        {
            double qgs, cgsC, qgd, cgdC, geq, ieq;
            m.cgs.eval(vgs, qgs, cgsC);
            m.cgd.eval(vgd, qgd, cgdC);
            chargeCompanion(j.qgs, qgs, cgsC, vgs, geq, ieq);
            if (!dc_) { stampG(j.g, j.s, geq); stampI(j.g, j.s, p * ieq); }
            chargeCompanion(j.qgd, qgd, cgdC, vgd, geq, ieq);
            if (!dc_) { stampG(j.g, j.d, geq); stampI(j.g, j.d, p * ieq); }
        }
    }

    // Stamp the JFET as currents into D and S (channel) and G (diodes), with
    // derivatives with respect to vgs and vgd (normal mode: cdrain(vgs, vds)).
    void stampJfet(Jfet& j, const std::vector<double>& x, double p, double cg, double ggs, double cgd,
                   double ggd, double cdrain, double a, double b, bool inverse, double dvgs, double dvgd)
    {
        // derivatives of cdrain wrt vgs and vgd
        double dIdVgs, dIdVgd;
        if (!inverse) { // a = gm (d/dvgs at const vds), b = gds (d/dvds); vds = vgs - vgd
            dIdVgs = a + b;
            dIdVgd = -b;
        } else {
            dIdVgs = a;
            dIdVgd = b;
        }
        // linearisation point correction (limited voltages)
        double cdA = cdrain - (dIdVgs * dvgs + dIdVgd * dvgd);
        double cgA = cg - ggs * dvgs;
        double cgdA = cgd - ggd * dvgd;
        const int D = j.d, G = j.g, S = j.s;
        auto row = [&](int node, double i0, double dvgsC, double dvgdC) {
            if (!node) return;
            int r = node - 1;
            // vgs = p(vG - vS), vgd = p(vG - vD); current into device = p*(...)
            double dG = (dvgsC + dvgdC), dS = -dvgsC, dD = -dvgdC;
            if (G) Aat(r, G - 1) += dG;
            if (S) Aat(r, S - 1) += dS;
            if (D) Aat(r, D - 1) += dD;
            double iLin = p * i0 - (dG * vx(G, x) + dS * vx(S, x) + dD * vx(D, x));
            rhs_[r] -= iLin;
        };
        // into D: cdrain - cgd(gate diode current flows G->D, so into D it is -cgd)
        row(D, cdA - cgdA, dIdVgs, dIdVgd - ggd);
        row(S, -cdA - cgA, -dIdVgs - ggs, -dIdVgd);
        row(G, cgA + cgdA, ggs, ggd);
    }

    // -------------------------------------------------------------- Newton
    bool newton(double srcScale, double gminStep, int iters)
    {
        for (int it = 0; it < iters; ++it) {
            assemble(srcScale, gminStep);
            if (!luSolve()) return false;
            // convergence on node voltages / branch currents
            bool conv = it > 0;
            for (int k = 0; k < n_; ++k) {
                double tol = reltol * std::max(std::fabs(xNew_[k]), std::fabs(x_[k])) + (k < nNodes_ ? vntol : abstol);
                if (std::fabs(xNew_[k] - x_[k]) > tol) conv = false;
                if (!std::isfinite(xNew_[k])) return false;
            }
            x_.swap(xNew_);
            if (conv && it > 0) { lastIterations = it + 1; return true; }
        }
        lastIterations = iters;
        return false;
    }

    bool luSolve()
    {
        const int n = n_;
        // in-place LU with partial pivoting on a copy (A_ is rebuilt each iteration)
        for (int i = 0; i < n; ++i) perm_[i] = i;
        std::vector<double>& M = A_;
        std::vector<double>& b = rhs_;
        for (int k = 0; k < n; ++k) {
            int piv = k;
            double best = std::fabs(M[(size_t)k * n + k]);
            for (int r = k + 1; r < n; ++r) {
                double vabs = std::fabs(M[(size_t)r * n + k]);
                if (vabs > best) { best = vabs; piv = r; }
            }
            if (best < 1e-300) return false;
            if (piv != k) {
                for (int c = 0; c < n; ++c) std::swap(M[(size_t)k * n + c], M[(size_t)piv * n + c]);
                std::swap(b[k], b[piv]);
            }
            double inv = 1.0 / M[(size_t)k * n + k];
            for (int r = k + 1; r < n; ++r) {
                double f = M[(size_t)r * n + k] * inv;
                if (f == 0.0) continue;
                M[(size_t)r * n + k] = f;
                double* rowR = &M[(size_t)r * n];
                const double* rowK = &M[(size_t)k * n];
                for (int c = k + 1; c < n; ++c) rowR[c] -= f * rowK[c];
                b[r] -= f * b[k];
            }
        }
        for (int k = n - 1; k >= 0; --k) {
            double s = b[k];
            for (int c = k + 1; c < n; ++c) s -= M[(size_t)k * n + c] * xNew_[c];
            xNew_[k] = s / M[(size_t)k * n + k];
        }
        return true;
    }
};

} // namespace ems::spice
