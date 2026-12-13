#!/usr/bin/env python3
"""Component sensitivities for the Vintage / Experimental profiles (docs/03,
'Profils'), from the reference netlists (ngspice).

  python3 spice/extract_sens.py [--quick]   -> spice/data/sens.json
                                            -> src/dsp/tables/SensTables.h

Every fixed resistor and capacitor of the circuit (pots, trims, select-on-test
parameters excluded) is scaled by (1 + H) and (1 - H) in a copy of the
netlist, alone, and the change of the measured quantities is divided by
ln(1 + H) - ln(1 - H) (central difference):
    S = d quantity / d ln(value).
Quantities:
  - oscillators 1..3: log2 of the frequency (column open) at 5 dial positions;
    the trim of the alignment step (PR15 / PR19 / PR21) as d log2 f / d pr;
  - filter: log2 of the resonance frequency and the damping of the resonance
    (Response 6, below the oscillation threshold) at F 3 / 5 / 7 / 9, from the
    small-signal AC response; the Response dial itself gives d damping /
    d Response, which converts a damping change into a threshold shift (in
    Response divisions); PR6 (alignment) as d log2 f / d pr6.
Transistors stay at their model cards (the profiles draw passive parts only).
The engine adds the first-order sum of the drawn deviations; tools/
profile_check.py measures how far that holds for large draws (Experimental).
"""
import os, sys, re, json, math, multiprocessing as mp
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ngs
import extract_osc as eo

H = 0.02
DATA = os.path.join(ngs.HERE, "data", "sens.json")
HDR = os.path.join(ngs.HERE, "..", "src", "dsp", "tables", "SensTables.h")
CIRC = os.path.join(ngs.HERE, "circuits")
SUFFIX = {"f": 1e-15, "p": 1e-12, "n": 1e-9, "u": 1e-6, "m": 1e-3, "k": 1e3, "meg": 1e6, "g": 1e9}

# alignment of the extraction scripts (OscTables.h / FilterTables.h headers)
OSC_P0 = {1: 0.29423, 2: 0.30068, 3: 0.18613}
OSC_FIXED = {1: {}, 2: {"r226": 35.52e3, "r228": 12.73e3, "r227": 15e3}, 3: {"r260": 35.67e3, "r262": 25.42e3}}
OSC_DIALS = {1: [2, 4, 6, 8, 10], 2: [2, 4, 6, 8, 10], 3: [2, 4, 6, 8, 10]}
OSC_SIM_DIALS = {1: [2, 4, 6, 8, 10], 2: [2, 4, 6, 8, 10], 3: [4, 6, 8, 10]}   # osc 3 below 4: < 0.04 Hz
FLT_P0 = 0.06695
FLT_DIALS = [3, 5, 7, 9]
FLT_RESP = 6.0


def value(tok):
    m = re.fullmatch(r"([0-9.]+(?:e[-+]?[0-9]+)?)(meg|[fpnumkg])?", tok.lower())
    if not m: return None
    return float(m.group(1)) * SUFFIX.get(m.group(2) or "", 1.0)


def components(cir):
    """fixed R / C of a netlist: name -> (line index, value)"""
    out = {}
    for i, line in enumerate(open(os.path.join(CIRC, cir + ".cir"))):
        p = line.split()
        if len(p) == 4 and p[0][0] in "RrCc" and not p[0].lower().startswith(("rvr", "rpr")):
            v = value(p[3])
            if v is not None and v > 0 and not (p[0][0] in "Rr" and v <= 2.0):   # skip 1-ohm sense / links
                out[p[0]] = (i, v)
    return out


def variant(cir, name, scale):
    """copy of the netlist with one component scaled; returns its name for ngs.run"""
    lines = open(os.path.join(CIRC, cir + ".cir")).read().split("\n")
    idx, v = components(cir)[name]
    p = lines[idx].split()
    p[3] = f"{v * scale:.6e}"
    lines[idx] = " ".join(p)
    tag = f"_v_{cir}_{name}_{os.getpid()}"
    with open(os.path.join(ngs.TB, tag + ".cir"), "w") as f:
        f.write("\n".join(lines))
    return "../tb/" + tag, os.path.join(ngs.TB, tag + ".cir")


# ------------------------------------------------------------------ oscillators
def osc_measure(n, cir, extra_params=None):
    o = dict(eo.OSC[n], cir=cir)
    base = {o["trim"]: 0.5, **OSC_FIXED[n], **(extra_params or {})}
    nominal = NOMINAL_OSC[n]
    out = []
    for d in OSC_SIM_DIALS[n]:
        pf = min(0.999, max(0.001, OSC_P0[n] + d / 15.0))
        out.append(math.log2(eo.freq(o, dict(base, pf=pf), None, nominal[d])))
    return out


NOMINAL_OSC = {}


def osc_job(args):
    """central difference: (y(+H) - y(-H)) / (ln(1+H) - ln(1-H)), trims +-H of travel"""
    n, name, sgn = args
    cir = eo.OSC[n]["cir"]
    if name.startswith("@trim"):
        y = osc_measure(n, cir, {eo.OSC[n]["trim"]: 0.5 + sgn * H})
        return n, name, sgn, y
    vc, path = variant(cir, name, 1.0 + sgn * H)
    try:
        y = osc_measure(n, vc)
    finally:
        os.remove(path)
    return n, name, sgn, y


# ------------------------------------------------------------------ filter
def flt_ac(cir, pf, pr, f_guess, params=None):
    """resonance from the AC response at the operating point: peak frequency
    and damping 1/(2Q) from the -3 dB width of the peak (parabolic peak)"""
    path = ngs.wrfile(f"sac{os.getpid()}")
    ngs.run(cir, f"Vin pb24 0 DC 0 AC 1\n.options method=gear reltol=1e-5",
            dict({"pf": pf, "pr": pr, "pr6": 0.5}, **(params or {})),
            f"ac dec 3000 {f_guess/3:.4g} {f_guess*3:.4g}\nprint frequency vdb(out) > {path}", tag="sac")
    rows = []
    for line in open(path):
        p = line.split()
        if len(p) == 3 and p[0].isdigit():
            rows.append([float(p[1]), float(p[2])])
    os.remove(path)
    a = np.array(rows)
    f, db = a[:, 0], a[:, 1]
    k = int(np.argmax(db))
    k = min(max(k, 1), len(f) - 2)
    y0, y1, y2 = db[k - 1], db[k], db[k + 1]
    den = y0 - 2 * y1 + y2
    dx = 0.5 * (y0 - y2) / den if den != 0 else 0.0
    lf = np.log(f)
    step = lf[k + 1] - lf[k]
    fpk = math.exp(lf[k] + dx * step)
    pk = y1 - 0.25 * (y0 - y2) * dx
    # -3 dB points (interpolated on log f)
    lvl = pk - 3.0
    i = k
    while i > 0 and db[i] > lvl: i -= 1
    j = k
    while j < len(db) - 1 and db[j] > lvl: j += 1
    fl = math.exp(np.interp(lvl, [db[i], db[i + 1]], [lf[i], lf[i + 1]]))
    fh = math.exp(np.interp(lvl, [db[j], db[j - 1]], [lf[j], lf[j - 1]]))
    return fpk, (fh - fl) / (2.0 * fpk)


NOMINAL_FLT = {}


def flt_measure(cir, params=None, resp=FLT_RESP):
    out = []
    for d in FLT_DIALS:
        pf = min(0.999, max(0.001, FLT_P0 + d / 15.0))
        f, z = flt_ac(cir, pf, resp / 10.0, NOMINAL_FLT.get(d, 261.6 * 1.36 ** (d - 5)), params)
        out += [math.log2(f), z]
    return out


def flt_job(args):
    name, sgn = args
    if name == "@trim":
        return name, sgn, flt_measure("filter", {"pr6": 0.5 + sgn * H})
    if name == "@resp":
        return name, sgn, flt_measure("filter", None, FLT_RESP + sgn * 0.1)
    vc, path = variant("filter", name, 1.0 + sgn * H)
    try:
        y = flt_measure(vc)
    finally:
        os.remove(path)
    return name, sgn, y


# ------------------------------------------------- filter: ladder imbalance
# The output amplifier (Q27 / Q28) reads the ladder differentially; the DC loop
# (R88 -> Q25) nulls its offset by unbalancing the ladder legs. The resonance
# frequency is a non-linear function of that one coordinate, u = V(l5) - V(r5)
# at the operating point (all the output-amplifier parts fall on one curve;
# docs/03). First order keeps F'(0) u; the engine adds the rest, C(u) =
# F(u) - F(0) - F'(0) u, tabulated with an offset source in series with the
# base of Q27.
U_VOFF = [round(-0.30 + 0.03 * i, 3) for i in range(21)]


def flt_u_netlist(cir_text, voff):
    lines = cir_text.split("\n")
    for i, l in enumerate(lines):
        if l.startswith("Q27 "):
            lines[i] = f"Q27 c27 b27x e27 QBC549C\nVoff b27x l1 {voff}"
    tag = f"_u_{os.getpid()}"
    path = os.path.join(ngs.TB, tag + ".cir")
    open(path, "w").write("\n".join(lines))
    return "../tb/" + tag, path


def flt_u(cir):
    pf = min(0.999, max(0.001, FLT_P0 + 5 / 15.0))
    out = ngs.run(cir, ".options method=gear reltol=1e-5", {"pf": pf, "pr": FLT_RESP / 10, "pr6": 0.5},
                  "op\nprint v(l5) v(r5)", tag="op")
    d = {m.group(1): float(m.group(2)) for m in re.finditer(r"v\((\w+)\)\s*=\s*([-0-9.e+]+)", out)}
    return d["l5"] - d["r5"]


def u_job(args):
    name, sgn = args
    vc, path = variant("filter", name, 1.0 + sgn * H)
    try:
        return name, sgn, flt_u(vc)
    finally:
        os.remove(path)


def curve_job(voff):
    text = open(os.path.join(CIRC, "filter.cir")).read()
    vc, path = flt_u_netlist(text, voff)
    try:
        return voff, flt_u(vc), flt_measure(vc)
    finally:
        os.remove(path)


def add_imbalance(res, pool):
    names = [p["name"] for p in res["flt"]["parts"]]
    out = pool.map(u_job, [(nm, g) for nm in names for g in (1, -1)])
    up = {nm: u for nm, g, u in out if g > 0}
    dn = {nm: u for nm, g, u in out if g < 0}
    lh = math.log(1.0 + H) - math.log(1.0 - H)
    for p in res["flt"]["parts"]:
        p["u"] = (up[p["name"]] - dn[p["name"]]) / lh
    cv = sorted(pool.map(curve_job, U_VOFF), key=lambda r: r[1])
    u0 = [r for r in cv if r[0] == 0.0][0]
    us = [r[1] - u0[1] for r in cv]
    n = len(FLT_DIALS)
    i0 = [k for k, r in enumerate(cv) if r[0] == 0.0][0]
    corr = []
    for k in range(n):
        f = [r[2][2 * k] - u0[2][2 * k] for r in cv]
        slope = (f[i0 + 1] - f[i0 - 1]) / (us[i0 + 1] - us[i0 - 1])
        corr.append([fv - slope * uv for fv, uv in zip(f, us)])
    # keep the branch where the resonance is still measured: outwards from u = 0
    # while the correction keeps falling at every dial (past it the AC peak jumps)
    lo, hi = i0, i0
    while lo > 0 and all(c[lo - 1] <= c[lo] for c in corr): lo -= 1
    while hi < len(us) - 1 and all(c[hi + 1] <= c[hi] for c in corr): hi += 1
    us = us[lo:hi + 1]
    corr = [c[lo:hi + 1] for c in corr]
    res["flt"]["curve"] = {"u": us, "corr": corr}
    print("ladder imbalance u (V) per part:", " ".join(f"{p['name']} {p['u']:+.3f}" for p in res["flt"]["parts"][:10]), flush=True)
    print("correction at F 5 (cents):", " ".join(f"{u:+.2f}:{1200*c:+.0f}" for u, c in zip(us, corr[1])), flush=True)


def header(res):
    L = ["// Generated by spice/extract_sens.py from the reference netlists (ngspice). Do not edit.",
         "// Profile sensitivities (docs/03, Profils): S = d quantity / d ln(value) of each fixed",
         "// resistor / capacitor, +-2 % one at a time (central differences). Oscillators: log2 f (column open) at",
         "// kSensOscDial; filter: log2 f of the resonance and its damping 1/2Q (Response 6,",
         "// AC) at kSensFltDial. Trims: per unit of travel. Parts below 0.05 cent and 1e-4",
         "// damping for a 5 % change are left out.",
         "#pragma once", "", "namespace ems::tables", "{",
         "struct SensPart { const char* name; char kind; double value; double s[8]; double u; };",
         "// u: filter only, d(ladder imbalance V(l5) - V(r5)) / d ln(value) (V)",
         "// kind: 'R' resistor, 'C' film / ceramic, 'E' electrolytic, 'T' tantalum, 'M' metal oxide 2 %"]
    L.append(f"constexpr int kSensOscN = {len(OSC_DIALS[1])};")
    L.append("constexpr double kSensOscDial[kSensOscN] = {" + ", ".join(f"{d:g}" for d in OSC_DIALS[1]) + "};")
    L.append(f"constexpr int kSensFltN = {len(FLT_DIALS)};")
    L.append("constexpr double kSensFltDial[kSensFltN] = {" + ", ".join(f"{d:g}" for d in FLT_DIALS) + "};")
    for n in (1, 2, 3):
        r = res["osc"][str(n)]
        L.append(f"constexpr double kSensOsc{n}Trim[kSensOscN] = {{" + ", ".join(f"{v:.6g}" for v in r["trim"]) + "};")
        parts = r["parts"]
        L.append(f"constexpr int kSensOsc{n}Parts = {len(parts)};")
        L.append(f"constexpr SensPart kSensOsc{n}[kSensOsc{n}Parts] = {{")
        for p in parts:
            L.append(f'    {{"{p["name"]}", \'{p["kind"]}\', {p["value"]:.6g}, {{' + ", ".join(f"{v:.6g}" for v in p["s"]) + "}, 0.0},")
        L.append("};")
    r = res["flt"]
    L.append("// filter s[]: log2 f at the 4 dials, then damping at the 4 dials")
    L.append("constexpr double kSensFltTrim[8] = {" + ", ".join(f"{v:.6g}" for v in r["trim"]) + "};")
    L.append("constexpr double kSensFltResp[8] = {" + ", ".join(f"{v:.6g}" for v in r["resp"]) + "};   // per Response division")
    L.append(f"constexpr int kSensFltParts = {len(r['parts'])};")
    L.append("constexpr SensPart kSensFlt[kSensFltParts] = {")
    for p in r["parts"]:
        L.append(f'    {{"{p["name"]}", \'{p["kind"]}\', {p["value"]:.6g}, {{' + ", ".join(f"{v:.6g}" for v in p["s"]) + f"}}, {p.get('u', 0.0):.6g}}},")
    L.append("};")
    cv = r["curve"]
    L.append("// second-order frequency correction along the ladder imbalance u (V): log2 f at the 4 dials")
    L.append(f"constexpr int kSensFltUN = {len(cv['u'])};")
    L.append("constexpr double kSensFltU[kSensFltUN] = {" + ", ".join(f"{v:.6g}" for v in cv["u"]) + "};")
    L.append("constexpr double kSensFltUCorr[kSensFltN][kSensFltUN] = {")
    for row in cv["corr"]:
        L.append("    {" + ", ".join(f"{v:.6g}" for v in row) + "},")
    L.append("};")
    L.append("} // namespace ems::tables")
    open(HDR, "w").write("\n".join(L) + "\n")


def kind(cir, name, v):
    """tolerance class (docs/03, H-PROF2): from the netlist comments / value"""
    n = name.upper()
    if n in ("R176", "R209"): return "M"          # 1k 2 % metal oxide (Hinton)
    if n[0] == "R": return "R"
    if n == "C46": return "T"
    return "E" if v >= 2e-6 else "C"             # electrolytics from 2.2 uF up on these boards


def init_nominal():
    for n in (1, 2, 3):
        import importlib
        tab = open(os.path.join(ngs.HERE, "..", "src", "dsp", "tables", "OscTables.h")).read()
        m = re.search(rf"kOsc{n}Hz\[kOscDials\] = \{{([^}}]*)\}}", tab)
        hz = [float(x) for x in m.group(1).split(",")]
        NOMINAL_OSC[n] = {d: hz[2 * d] for d in range(11)}
    tab = open(os.path.join(ngs.HERE, "..", "src", "dsp", "tables", "FilterTables.h")).read()
    m = re.search(r"kFltOscHz\[kFltDials\] = \{([^}]*)\}", tab)
    hz = [float(x) for x in m.group(1).split(",")]
    for d in FLT_DIALS: NOMINAL_FLT[d] = hz[2 * d]


def pool_init():
    init_nominal()


def main():
    if "--imbalance" in sys.argv:          # add u / C(u) to an existing sens.json
        init_nominal()
        res = json.load(open(DATA))
        with mp.Pool(min(8, os.cpu_count() or 4), initializer=pool_init) as pool:
            add_imbalance(res, pool)
        json.dump(res, open(DATA, "w"), indent=1)
        header(res)
        print("wrote", os.path.normpath(DATA), os.path.normpath(HDR))
        return
    quick = "--quick" in sys.argv
    init_nominal()
    lh = math.log(1.0 + H) - math.log(1.0 - H)
    res = {"H": H, "osc": {}, "flt": {}}
    with mp.Pool(min(8, os.cpu_count() or 4), initializer=pool_init) as pool:
        # ---- filter (AC: fast)
        names = list(components("filter"))
        if quick: names = names[:6]
        y0 = flt_measure("filter")
        print("filter nominal:", " ".join(f"{2**y0[2*i]:.1f} Hz z {y0[2*i+1]:.4f}" for i in range(4)), flush=True)
        res_ = pool.map(flt_job, [(nm, g) for nm in names + ["@trim", "@resp"] for g in (1, -1)])
        up = {nm: y for nm, g, y in res_ if g > 0}
        dn = {nm: y for nm, g, y in res_ if g < 0}
        diff = lambda nm: [a - b for a, b in zip(up[nm], dn[nm])]
        dz = lambda y: [y[2 * i + 1] for i in range(4)]
        df = lambda y: [y[2 * i] for i in range(4)]
        res["flt"]["trim"] = [v / (2 * H) for v in df(diff("@trim")) + dz(diff("@trim"))]
        res["flt"]["resp"] = [v / 0.2 for v in df(diff("@resp")) + dz(diff("@resp"))]
        parts = []
        comps = components("filter")
        for nm in names:
            s = [v / lh for v in df(diff(nm)) + dz(diff(nm))]
            keep = max(abs(x) for x in s[:4]) * 0.05 * 1200 > 0.05 or max(abs(x) for x in s[4:]) * 0.05 > 1e-4
            if keep: parts.append({"name": nm, "kind": kind("filter", nm, comps[nm][1]), "value": comps[nm][1], "s": s})
        parts.sort(key=lambda p: -max(abs(x) for x in p["s"][4:]))
        res["flt"]["parts"] = parts
        print(f"filter: {len(parts)} of {len(names)} parts kept; damping per Response division "
              + " ".join(f"{v:.4f}" for v in res['flt']['resp'][4:]), flush=True)
        for p in parts[:8]:
            print(f"  {p['name']:6s} df(oct) " + " ".join(f"{v:+.4f}" for v in p["s"][:4]) + "  dz " + " ".join(f"{v:+.4f}" for v in p["s"][4:]), flush=True)
        # ---- oscillators (transient)
        for n in (1, 2, 3):
            cir = eo.OSC[n]["cir"]
            comps = components(cir)
            names = list(comps)
            if quick: names = names[:4]
            y0 = osc_measure(n, cir)
            print(f"osc {n} nominal: " + " ".join(f"{2**v:.3f}" for v in y0), flush=True)
            res_ = pool.map(osc_job, [(n, nm, g) for nm in names + ["@trim"] for g in (1, -1)])
            up = {nm: y for _, nm, g, y in res_ if g > 0}
            dn = {nm: y for _, nm, g, y in res_ if g < 0}
            def full(nm):
                # dials simulated -> all dials (osc 3: linear extrapolation below 4, the
                # deviations are offset + scale of the expo law, linear in the dial)
                d = dict(zip(OSC_SIM_DIALS[n], [a - b for a, b in zip(up[nm], dn[nm])]))
                a, b = sorted(d)[:2]
                return [d[x] if x in d else d[a] + (d[b] - d[a]) * (x - a) / (b - a) for x in OSC_DIALS[n]]
            r = {"trim": [v / (2 * H) for v in full("@trim")], "parts": []}
            for nm in names:
                s = [v / lh for v in full(nm)]
                if max(abs(x) for x in s) * 0.05 * 1200 > 0.05:
                    r["parts"].append({"name": nm, "kind": kind(cir, nm, comps[nm][1]), "value": comps[nm][1], "s": s})
            r["parts"].sort(key=lambda p: -max(abs(x) for x in p["s"]))
            res["osc"][str(n)] = r
            print(f"osc {n}: {len(r['parts'])} of {len(names)} parts kept; trim " + " ".join(f"{v:+.3f}" for v in r["trim"]), flush=True)
            for p in r["parts"][:6]:
                print(f"  {p['name']:6s} " + " ".join(f"{v:+.4f}" for v in p["s"]), flush=True)
        if not quick: add_imbalance(res, pool)
    json.dump(res, open(DATA, "w"), indent=1)
    if not quick: header(res)
    print("wrote", os.path.normpath(DATA), "" if quick else os.path.normpath(HDR))


if __name__ == "__main__":
    main()
