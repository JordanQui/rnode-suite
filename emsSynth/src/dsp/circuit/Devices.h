// Semiconductor and passive component laws of the circuit engine.
//
// The equations follow ngspice (bjtload.c, dioload.c, jfetload.c) so that a
// netlist gives the same operating point in ngspice and in this engine. What
// the engine leaves out, on purpose, and why (docs/03-composants.md):
//   (ohmic series resistances RS / RB / RE / RC / RD are NOT left out: the
//   netlist reader adds them as internal nodes. They matter: 8 mA of lamp
//   current through the DK10 clamp of the envelope switch drops 19 mV in RS);
//   - the XTF/VTF/ITF modulation of the BJT transit time (diffusion charge is
//     TF*Ibe and TR*Ibc), and excess phase;
//   - breakdown of BJT junctions. The one junction of the Synthi that works in
//     breakdown (the noise source Q106, emitter-base) is a diode card with
//     BV / IBV, handled as in ngspice (simple exponential breakdown branch).
// Temperature: every saturation current, BF/BR, VTO and BETA follow the SPICE
// temperature laws (EG, XTI, XTB, VTOTC, BETATCE): drift is physical, not added.
#pragma once
#include <algorithm>
#include <cmath>
#include <map>
#include <string>

namespace ems::spice {

constexpr double kBoltz = 1.38064852e-23;
constexpr double kCharge = 1.6021766208e-19;
constexpr double kTnom = 300.15; // 27 C, the SPICE default TNOM
constexpr double kGmin = 1e-12;  // conductance across every junction (as SPICE)

inline double thermalVoltage(double tempK) { return kBoltz * tempK / kCharge; }

// SPICE junction voltage limiting (DEVpnjlim): keeps Newton out of exp overflow.
inline double pnjlim(double vnew, double vold, double vt, double vcrit)
{
    if (vnew > vcrit && std::fabs(vnew - vold) > vt + vt) {
        if (vold > 0.0) {
            double arg = 1.0 + (vnew - vold) / vt;
            vnew = arg > 0.0 ? vold + vt * std::log(arg) : vcrit;
        } else {
            vnew = vt * std::log(vnew / vt);
        }
    }
    return vnew;
}

// SPICE FET voltage limiting (DEVfetlim), simplified to a bounded step.
inline double fetlim(double vnew, double vold, double vto)
{
    double vtsthi = std::fabs(2.0 * (vold - vto)) + 2.0;
    double vtstlo = vtsthi / 2.0 + 2.0;
    double vtox = vto + 3.5;
    double delv = vnew - vold;
    if (vold >= vto) {
        if (vold >= vtox) {
            if (delv <= 0.0) {
                if (vnew >= vtox) { if (-delv > vtstlo) vnew = vold - vtstlo; }
                else vnew = std::max(vnew, vto + 2.0);
            } else if (delv >= vtsthi) vnew = vold + vtsthi;
        } else {
            if (delv <= 0.0) vnew = std::max(vnew, vto - 0.5);
            else vnew = std::min(vnew, vto + 4.0);
        }
    } else {
        if (delv <= 0.0) { if (-delv > vtsthi) vnew = vold - vtsthi; }
        else {
            double vtemp = vto + 0.5;
            if (vnew <= vtemp) { if (delv > vtstlo) vnew = vold + vtstlo; }
            else vnew = vtemp;
        }
    }
    return vnew;
}

// Depletion charge and capacitance (SPICE form with FC linearisation).
struct Depletion
{
    double cj = 0.0, vj = 0.75, m = 0.33, fc = 0.5;
    double f1 = 0, f2 = 1, f3 = 1;
    void prepare()
    {
        if (fc > 0.95) fc = 0.95;
        f1 = vj * (1.0 - std::pow(1.0 - fc, 1.0 - m)) / (1.0 - m);
        f2 = std::pow(1.0 - fc, 1.0 + m);
        f3 = 1.0 - fc * (1.0 + m);
    }
    // q(v), c(v) = dq/dv
    void eval(double v, double& q, double& c) const
    {
        if (cj == 0.0) { q = 0.0; c = 0.0; return; }
        double fcv = fc * vj;
        if (v < fcv) {
            double arg = 1.0 - v / vj;
            double sarg = std::pow(arg, -m);
            q = cj * vj * (1.0 - arg * sarg) / (1.0 - m);
            c = cj * sarg;
        } else {
            q = cj * (f1 + (f3 * (v - fcv) + (m / (vj + vj)) * (v * v - fcv * fcv)) / f2);
            c = cj * (f3 + m * v / vj) / f2;
        }
    }
};

// .model parameters, case-insensitive names, defaults applied by the users.
struct ModelCard
{
    std::string name;
    std::string type; // npn pnp d njf pjf
    std::map<std::string, double> p;
    double get(const std::string& k, double def) const
    {
        auto it = p.find(k);
        return it == p.end() ? def : it->second;
    }
};

// ---------------------------------------------------------------------------
// Diode: i = IS*(exp(v/(N VT)) - 1) + GMIN v, depletion CJO, diffusion TT*i.
struct DiodeModel
{
    double is = 1e-14, n = 1.0, tt = 0.0, eg = 1.11, xti = 3.0;
    double bv = 0.0, ibv = 1e-3; // reverse breakdown (bv = 0: none)
    Depletion dep;
    // temperature adjusted
    double isT = 1e-14, vte = 0.0258, vcrit = 0.6;

    void fromCard(const ModelCard& c)
    {
        is = c.get("is", 1e-14);
        n = c.get("n", 1.0);
        tt = c.get("tt", 0.0);
        eg = c.get("eg", 1.11);
        xti = c.get("xti", 3.0);
        bv = c.get("bv", 0.0);
        ibv = c.get("ibv", 1e-3);
        dep.cj = c.get("cjo", c.get("cj0", 0.0));
        dep.vj = c.get("vj", c.get("pb", 1.0));
        dep.m = c.get("m", 0.5);
        dep.fc = c.get("fc", 0.5);
        dep.prepare();
    }
    void setTemperature(double tempK, double isScale = 1.0)
    {
        double vt = thermalVoltage(tempK);
        double ratio = tempK / kTnom;
        isT = isScale * is * std::exp((ratio - 1.0) * eg / (n * vt)) * std::pow(ratio, xti / n);
        vte = n * vt;
        vcrit = vte * std::log(vte / (std::sqrt(2.0) * isT));
    }
};

// ---------------------------------------------------------------------------
// Gummel-Poon BJT, DC part as ngspice (IS BF BR NF NR VAF VAR ISE NE ISC NC
// IKF IKR, NK = 0.5), depletion CJE/CJC, diffusion TF*Ibe / TR*Ibc.
struct BjtModel
{
    int pol = 1; // +1 NPN, -1 PNP
    double is = 1e-16, bf = 100, br = 1, nf = 1, nr = 1, vaf = 0, var = 0;
    double ise = 0, ne = 1.5, isc = 0, nc = 2, ikf = 0, ikr = 0;
    double tf = 0, tr = 0, eg = 1.11, xti = 3, xtb = 0;
    Depletion cje, cjc;
    // temperature adjusted
    double isT = 0, iseT = 0, iscT = 0, bfT = 100, brT = 1, vt = 0.0258, vcrit = 0.6;

    void fromCard(const ModelCard& c)
    {
        pol = c.type == "pnp" ? -1 : 1;
        is = c.get("is", 1e-16);
        bf = c.get("bf", 100);
        br = c.get("br", 1);
        nf = c.get("nf", 1);
        nr = c.get("nr", 1);
        vaf = c.get("vaf", c.get("va", 0));
        var = c.get("var", c.get("vb", 0));
        ise = c.get("ise", 0);
        ne = c.get("ne", 1.5);
        isc = c.get("isc", 0);
        nc = c.get("nc", 2);
        ikf = c.get("ikf", c.get("ik", 0));
        ikr = c.get("ikr", 0);
        tf = c.get("tf", 0);
        tr = c.get("tr", 0);
        eg = c.get("eg", 1.11);
        xti = c.get("xti", 3);
        xtb = c.get("xtb", 0);
        double fc = c.get("fc", 0.5);
        cje.cj = c.get("cje", 0); cje.vj = c.get("vje", c.get("pe", 0.75)); cje.m = c.get("mje", c.get("me", 0.33)); cje.fc = fc; cje.prepare();
        cjc.cj = c.get("cjc", 0); cjc.vj = c.get("vjc", c.get("pc", 0.75)); cjc.m = c.get("mjc", c.get("mc", 0.33)); cjc.fc = fc; cjc.prepare();
    }
    // isScale / bfScale: per-instance tolerances (matching, ageing)
    void setTemperature(double tempK, double isScale = 1.0, double bfScale = 1.0)
    {
        vt = thermalVoltage(tempK);
        double ratio = tempK / kTnom;
        double factlog = (ratio - 1.0) * eg / vt + xti * std::log(ratio);
        double bfactor = std::exp(xtb * std::log(ratio));
        isT = isScale * is * std::exp(factlog);
        bfT = bfScale * bf * bfactor;
        brT = br * bfactor;
        iseT = ise * std::exp(factlog / ne) / bfactor;
        iscT = isc * std::exp(factlog / nc) / bfactor;
        vcrit = vt * std::log(vt / (std::sqrt(2.0) * isT));
    }
};

// ---------------------------------------------------------------------------
// JFET (ngspice level 1, Shichman-Hodges with lambda), gate junction diodes,
// depletion CGS / CGD.
struct JfetModel
{
    int pol = 1; // +1 N channel, -1 P channel
    double vto = -2.0, beta = 1e-4, lambda = 0, is = 1e-14, n = 1;
    double vtotc = 0, betatce = 0, eg = 1.11, xti = 3;
    Depletion cgs, cgd;
    double vtoT = -2, betaT = 1e-4, isT = 1e-14, vte = 0.0258, vcrit = 0.6;

    void fromCard(const ModelCard& c)
    {
        pol = c.type == "pjf" ? -1 : 1;
        vto = c.get("vto", -2.0);
        beta = c.get("beta", 1e-4);
        lambda = c.get("lambda", 0);
        is = c.get("is", 1e-14);
        n = c.get("n", 1);
        vtotc = c.get("vtotc", 0);
        betatce = c.get("betatce", 0);
        xti = c.get("xti", 3);
        double pb = c.get("pb", 1.0), fc = c.get("fc", 0.5), m = c.get("m", 0.5);
        cgs.cj = c.get("cgs", 0); cgs.vj = pb; cgs.m = m; cgs.fc = fc; cgs.prepare();
        cgd.cj = c.get("cgd", 0); cgd.vj = pb; cgd.m = m; cgd.fc = fc; cgd.prepare();
    }
    void setTemperature(double tempK, double vtoShift = 0.0, double betaScale = 1.0)
    {
        double vt = thermalVoltage(tempK);
        double dT = tempK - kTnom;
        vtoT = vto + vtotc * dT + vtoShift;
        betaT = betaScale * beta * std::pow(1.01, betatce * dT);
        double ratio = tempK / kTnom;
        isT = is * std::exp((ratio - 1.0) * eg / (n * vt)) * std::pow(ratio, xti / n);
        vte = n * vt;
        vcrit = vte * std::log(vte / (std::sqrt(2.0) * isT));
    }
};

} // namespace ems::spice
