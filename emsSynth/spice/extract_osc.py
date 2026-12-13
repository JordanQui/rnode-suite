#!/usr/bin/env python3
"""Oscillator tables for the real-time engine, extracted from the reference
netlists (osc1.cir, osc2.cir, osc3.cir) with ngspice.

  python3 spice/extract_osc.py          -> src/dsp/tables/OscTables.h

For each oscillator:
  1. alignment as in the service manual: osc 1 / osc 2 261 Hz at dial 6,
     osc 3 63 Hz at dial 8, column open (no pin). The dial covers 2/3 of the
     pot track (docs/02) but the position of that sector on the track is not
     documented: it is solved here with the trim (PR15 / PR19 / PR21) at mid
     travel, so that the trims keep their whole range for the alignment tool
     (hypothesis H-OSC4, docs/02);
  2. frequency against the dial (0..10), column open;
  3. the column sensitivity: how many dial divisions one volt on the column
     node is worth (the dial and the column add on the same expo base node, so
     a column voltage is an exact shift of the dial: the table then covers the
     high-frequency limits for both);
  4. one period of each output at 11 Shape positions (dial 0..10), at the
     frequency of dial 6 (osc 3: dial 8), loaded by the 5k level pots.
Dial mapping: pf = p0 + dial/15 (p0 solved in 1.); the shape dial covers
the whole track, psh = dial/10. The column rest voltage (open column) is
stored: the engine shifts the dial by (V(column) - rest) * divisions per volt.
Below 2 Hz the frequency is extrapolated on the expo law (simulating periods
of tens of seconds adds nothing: the high-frequency effects are absent there).
"""
import os, sys, math
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ngs

OUT = os.path.join(ngs.HERE, "..", "src", "dsp", "tables", "OscTables.h")
NPER = 1024          # samples per stored period
SHAPES = 11

OSC = {
    1: dict(cir="osc1", col="pb25", trim="pr15", outs=("sine", "saw"), ref_dial=6.0, ref_hz=261.6, sot=None),
    2: dict(cir="osc2", col="pb26", trim="pr19", outs=("tri", "sq"), ref_dial=6.0, ref_hz=261.6,
            sot=(("r226", 36e3), ("r228", 18e3)), fixed={"r227": 15e3}),   # H-OSC5
    3: dict(cir="osc3", col="pb27", trim="pr21", outs=("tri", "sq"), ref_dial=8.0, ref_hz=63.0,
            sot=(("r260", 36e3), ("r262", 18e3))),
}

P0 = {}             # sector offset per oscillator, solved by align()
TRIM_MID = 0.5
GEAR = ".options method=gear reltol=1e-4"

def pf_of(n, dial): return min(0.999, max(0.001, P0[n] + dial / 15.0))


def simulate(o, params, v_col, f_guess, nper=12, vecs=("sw",)):
    f_guess = max(f_guess, 0.5)
    h = 1.0 / (f_guess * 1000)          # max step; ngspice refines the flyback itself
    tstop = (nper + 6) / f_guess
    path = ngs.wrfile("osc")
    ctl = (f"set wr_singlescale\ntran {h:.3e} {tstop:.4e} 0 {h:.3e}\n"
           f"wrdata {path} " + " ".join(f"v({v})" for v in vecs))
    src = "" if v_col is None else f"Vcol {o['col']} 0 {v_col}"
    ngs.run(o["cir"], src + "\n" + GEAR, params, ctl, tag="osc")
    if not os.path.exists(path):
        raise RuntimeError(f"ngspice failed for {o['cir']} {params}")
    d = np.loadtxt(path); os.remove(path)
    t = d[:, 0]
    return t, [d[:, k + 1] for k in range(len(vecs))]


def freq(o, params, v_col, f_guess):
    for _ in range(3):
        t, (sw,) = simulate(o, params, v_col, f_guess)
        e = ngs.edges(t, sw)
        e = e[e > t[-1] * 0.35]
        if len(e) >= 3:
            f = (len(e) - 1) / (e[-1] - e[0])
            if 0.6 < f / f_guess < 1.6 or len(e) > 8:
                return f
            f_guess = f
        else:
            f_guess *= 0.3
    return f_guess


def align(n, o):
    """pf at the reference dial giving the reference frequency (trim at mid,
    column open): secant on log f -> sector offset P0[n]"""
    base = {o["trim"]: TRIM_MID, **o.get("fixed", {})}
    lo, hi = 0.55, 0.85
    y = lambda x: math.log(freq(o, dict(base, pf=x), None, o["ref_hz"]) / o["ref_hz"])
    x0, y0, x1, y1 = lo, y(lo), hi, y(hi)
    for _ in range(10):
        x = min(0.999, max(0.001, x1 - y1 * (x1 - x0) / (y1 - y0)))
        x0, y0, x1, y1 = x1, y1, x, y(x)
        if abs(y1) < 0.0005: break
    P0[n] = x1 - o["ref_dial"] / 15.0
    return x1


def duty(o, params):
    """duty cycle of the square output (1 or 0 when it is stuck high / low)"""
    t, (sw, sq) = simulate(o, params, None, o["ref_hz"], nper=6, vecs=("sw", "sq"))
    e = ngs.edges(t, sw); e = e[e > t[-1] * 0.4]
    if len(e) < 2: raise RuntimeError("no oscillation")
    seg = (t >= e[-2]) & (t < e[-1])
    q, tt = sq[seg], t[seg]
    if np.ptp(q) < 1.0: return 1.0 if q.mean() > 0 else 0.0
    hi = q > 0.5 * (q.max() + q.min())
    return float(np.sum(np.diff(tt)[hi[:-1]]) / (tt[-1] - tt[0]))


def centre_shape(n, o, pf):
    """select-on-test resistors of the D.C. shifter (p.58): duty 0.5 at Shape 5
    with the Shape sensitivity of the nominal circuit around its own centre.
    Newton on (log R_shape, log R_feedback)."""
    (ka, ra), (kb, rb) = o["sot"]
    base = {o["trim"]: TRIM_MID, "pf": pf, **o.get("fixed", {})}
    d = lambda a, b, x: duty(o, dict(base, **{ka: a, kb: b, "psh": x}))
    # nominal centre and slope
    x0, x1 = 0.0, 1.0
    up = d(ra, rb, 1.0) > d(ra, rb, 0.0)            # duty rising with the Shape track?
    for _ in range(12):
        xm = 0.5 * (x0 + x1)
        if (d(ra, rb, xm) < 0.5) == up: x0 = xm
        else: x1 = xm
    c0 = 0.5 * (x0 + x1)
    slope0 = (d(ra, rb, c0 + 0.04) - d(ra, rb, c0 - 0.04)) / 0.08
    def rb_for(a):
        """feedback resistor centring Shape 5 for a given shape resistor (bisection on log)"""
        lo, hi = math.log(3e3), math.log(400e3)
        dlo = d(a, math.exp(lo), 0.5)
        for _ in range(16):
            m = 0.5 * (lo + hi)
            if (d(a, math.exp(m), 0.5) - 0.5) * (dlo - 0.5) > 0: lo = m
            else: hi = m
        return math.exp(0.5 * (lo + hi))
    def slope(a):
        b = rb_for(a)
        return (d(a, b, 0.54) - d(a, b, 0.46)) / 0.08, b
    # secant on log R_shape for the nominal slope
    x0 = math.log(ra); s0, _ = slope(ra)
    x1 = x0 + 0.4; s1, b1 = slope(math.exp(x1))
    for _ in range(8):
        if abs(s1 / slope0 - 1) < 0.03 or s1 == s0: break
        x2 = x1 - (s1 - slope0) * (x1 - x0) / (s1 - s0)
        x2 = min(x1 + 1.0, max(x1 - 1.0, x2))
        x0, s0 = x1, s1
        x1 = x2; s1, b1 = slope(math.exp(x1))
    u = np.array([x1, math.log(b1)])
    f = np.array([d(math.exp(x1), b1, 0.5) - 0.5, s1 - slope0])
    a, b = math.exp(u[0]), math.exp(u[1])
    print(f"  shape centring: nominal centre at Shape {10*c0:.2f} (slope {slope0:.3f}/track) -> "
          f"{ka.upper()} {a/1e3:.2f}k, {kb.upper()} {b/1e3:.2f}k (residual duty {f[0]:+.3f}, slope {f[1]:+.3f})", flush=True)
    return {ka: a, kb: b}


def rest_voltage(o, params):
    out = ngs.run(o["cir"], GEAR, params, f"op\nprint v({o['col']})", tag="rest")
    return ngs.values(out)[f"v({o['col']})"]


def main():
    tabs = {}
    for n, o in OSC.items():
        pf_ref = align(n, o)
        base = {o["trim"]: TRIM_MID, **o.get("fixed", {})}
        sot = centre_shape(n, o, pf_ref) if o["sot"] else {}
        base.update(sot)
        print(f"osc {n}: pf {pf_ref:.4f} at dial {o['ref_dial']:g} -> sector {P0[n]:.4f} .. {P0[n] + 10/15:.4f}", flush=True)
        vrest = rest_voltage(o, dict(base, pf=pf_ref))
        # frequency against the dial (column open)
        dials = np.arange(0.0, 10.01, 0.5)
        f = np.full(len(dials), np.nan)
        prev = None
        for i in range(len(dials) - 1, -1, -1):           # from the top: good guesses downwards
            g = prev * 2 ** -0.75 if prev else o["ref_hz"] * 2 ** (1.5 * (dials[i] - o["ref_dial"]))
            if g < 2.0: break
            f[i] = prev = freq(o, dict(base, pf=pf_of(n, dials[i])), None, g)
            print(f"  dial {dials[i]:4.1f}  {f[i]:10.3f} Hz", flush=True)
        ok = ~np.isnan(f)
        i0 = int(np.argmax(ok))
        # expo extrapolation below 2 Hz from the two lowest simulated points
        slope = math.log2(f[i0 + 1] / f[i0]) / (dials[i0 + 1] - dials[i0])
        for i in range(i0):
            f[i] = f[i0] * 2 ** (slope * (dials[i] - dials[i0]))
        # column sensitivity (divisions per volt) at the reference dial, around the rest voltage
        pf = pf_ref
        f0 = freq(o, dict(base, pf=pf), vrest, o["ref_hz"])
        f1 = freq(o, dict(base, pf=pf), vrest + 0.1, o["ref_hz"] * 0.7)
        oct_per_v = math.log2(f1 / f0) / 0.1            # negative: positive CV lowers the pitch
        div_per_v = oct_per_v / slope_at(dials, f, o["ref_dial"])
        print(f"  column rest {vrest*1e3:.1f} mV; {oct_per_v:.3f} oct/V ({1/abs(oct_per_v):.4f} V/oct), {div_per_v:.4f} div/V", flush=True)
        # waveforms at the reference frequency
        waves = {name: [] for name in o["outs"]}
        for s in range(SHAPES):
            psh = s / (SHAPES - 1)
            t, vs = simulate(o, dict(base, pf=pf, psh=psh), None, o["ref_hz"], nper=8, vecs=("sw",) + o["outs"])
            sw = vs[0]
            e = ngs.edges(t, sw)
            e = e[e > t[-1] * 0.4]
            t0, t1 = e[-2], e[-1]
            ph = np.linspace(0, 1, NPER, endpoint=False)
            for name, v in zip(o["outs"], vs[1:]):
                waves[name].append(np.interp(t0 + ph * (t1 - t0), t, v))
            print(f"  shape {s:2d}: " + "  ".join(f"{name} {np.ptp(waves[name][-1]):.3f} Vpp dc {np.mean(waves[name][-1]):+.3f}"
                                                for name in o["outs"]), flush=True)
        tabs[n] = dict(sot=sot, p0=P0[n], vrest=vrest, dials=dials, f=f, div_per_v=div_per_v, oct_per_v=oct_per_v, waves=waves)
    write(tabs)


def slope_at(dials, f, d):
    i = int(np.clip(np.searchsorted(dials, d), 1, len(dials) - 1))
    return math.log2(f[i] / f[i - 1]) / (dials[i] - dials[i - 1])


def write(tabs):
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    L = ["// Generated by spice/extract_osc.py from the reference netlists (ngspice). Do not edit.",
         "// Frequency against the dial (column open), column sensitivity in dial",
         "// divisions per volt at the node, one period of each output per Shape dial",
         "// position (0..10), at the reference frequency, loaded by the 5k level pots.",
         "#pragma once", "", "namespace ems::tables", "{", f"constexpr int kOscPeriod = {NPER};",
         f"constexpr int kOscShapes = {SHAPES};", f"constexpr int kOscDials = {len(tabs[1]['dials'])};", ""]
    for n, t in tabs.items():
        L.append(f"// osc {n}: {OSC[n]['trim']} at mid travel, dial sector {t['p0']:.5f} + dial/15 of the track;")
        if t["sot"]:
            L.append("// select-on-test (shape centred on 5): " + ", ".join(f"{k.upper()} = {v/1e3:.2f}k" for k, v in t["sot"].items()))
        L.append(f"// column {1/abs(t['oct_per_v']):.4f} V/oct at the node, rest (open) {t['vrest']*1e3:.2f} mV")
        L.append(f"constexpr double kOsc{n}DivPerVolt = {t['div_per_v']:.6f};")
        L.append(f"constexpr double kOsc{n}ColRest = {t['vrest']:.6f};")
        L.append(f"constexpr double kOsc{n}Hz[kOscDials] = {{" + ", ".join(f"{x:.6g}" for x in t["f"]) + "};")
        for name, w in t["waves"].items():
            L.append(f"constexpr float kOsc{n}{name.capitalize()}[kOscShapes][kOscPeriod] = {{")
            for row in w:
                L.append("  {" + ", ".join(f"{x:.5f}f" for x in row) + "},")
            L.append("};")
        L.append("")
    L.append("} // namespace ems::tables")
    open(OUT, "w").write("\n".join(L) + "\n")
    print("wrote", os.path.normpath(OUT))


if __name__ == "__main__":
    main()
