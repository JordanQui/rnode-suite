#!/usr/bin/env python3
"""Filter / oscillator reference data for the real-time model, from filter.cir
(ngspice). Writes spice/data/filter_ref.json, read by tools/fit_filter.py.

  python3 spice/extract_filter.py

1. alignment (manual p.50: 261 Hz at F = 5, Response 10): like the oscillators,
   PR6 sits at mid travel and the 2/3 dial sector of the slow-motion Frequency
   pot is placed to give 261 Hz at 5 (H-OSC4);
2. oscillation frequency against the F dial (Response 10), column open;
3. column N: rest voltage and sensitivity (dial divisions per volt);
4. small-signal response column H -> out at F = 5 for Response 0 .. 6.2 and at
   F = 3 / 7 for Response 0 and 5 (AC analysis from the operating point);
5. large signal: self-oscillation amplitude at Response 7 / 8.5 / 10, input
   overdrive (1 kHz sine, Response 0, 0.5 .. 8 V p-p), ring of a burst.
The Response dial uses the whole track (pr = dial / 10).
"""
import os, sys, json, math
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ngs

OUT = os.path.join(ngs.HERE, "data", "filter_ref.json")
OPT = ".options method=gear reltol=1e-4"
P0 = None


def pf_of(dial): return min(0.999, max(0.001, P0 + dial / 15.0))


def osc_freq(pf, pr=1.0, vcol=None, f_guess=300.0, extra=""):
    """self-oscillation frequency and peak-to-peak amplitude at 'out'"""
    src = "" if vcol is None else f"Vcol pb30 0 {vcol}"
    for _ in range(4):
        per = 1.0 / f_guess
        tstop = max(0.25, 40 * per)                       # C31 / C37 settle in ~0.1 s
        h = per / 200
        path = ngs.wrfile("flt")
        ngs.run("filter", f"Vin pb24 0 PULSE(0 0.2 1m 1u 1u 0.2m 10)\n{src}\n{OPT}\n{extra}",
                {"pf": pf, "pr": pr, "pr6": 0.5},
                f"set wr_singlescale\ntran {h:.3e} {tstop:.4e} {tstop*0.6:.4e} {h:.3e}\nwrdata {path} v(out)", tag="fo")
        if not os.path.exists(path): raise RuntimeError("ngspice failed")
        d = np.loadtxt(path); os.remove(path)
        t, v = d[:, 0], d[:, 1]
        if np.ptp(v) < 0.05: return 0.0, np.ptp(v)
        e = ngs.edges(t, v, level=0.5 * (v.max() + v.min()))
        if len(e) >= 4:
            f = (len(e) - 1) / (e[-1] - e[0])
            if len(e) >= 12 or abs(math.log(f / f_guess)) < 0.5: return f, float(np.ptp(v))
            f_guess = f
        else:
            f_guess *= 0.3
    return f_guess, float(np.ptp(v))


def align():
    global P0
    y = lambda pf: math.log(osc_freq(pf, f_guess=261.6)[0] / 261.6)
    x0, x1 = 0.4, 0.6
    y0, y1 = y(x0), y(x1)
    for _ in range(10):
        x = min(0.999, max(0.001, x1 - y1 * (x1 - x0) / (y1 - y0)))
        x0, y0, x1, y1 = x1, y1, x, y(x)
        if abs(y1) < 0.0005: break
    P0 = x1 - 5.0 / 15.0
    return x1


def rest(pf):
    out = ngs.run("filter", OPT, {"pf": pf, "pr": 0.0, "pr6": 0.5}, "op\nprint v(pb30)", tag="rest")
    return ngs.values(out)["v(pb30)"]


def ac(pf, pr, f0=10, f1=40000, n=60):
    out = ngs.run("filter", f"Vin pb24 0 DC 0 AC 1\n{OPT}", {"pf": pf, "pr": pr, "pr6": 0.5},
                  f"ac dec {n} {f0} {f1}\nprint frequency vdb(out) vp(out) > {ngs.wrfile('ac')}", tag="ac")
    path = ngs.wrfile("ac")
    rows = []
    for line in open(path):
        p = line.split()
        if len(p) == 4 and p[0].isdigit():
            rows.append([float(p[1]), float(p[2]), float(p[3])])
    os.remove(path)
    return np.array(rows)


def drive(pf, pr, vpp, f=1000.0):
    path = ngs.wrfile("drv")
    ngs.run("filter", f"Vin pb24 0 SIN(0 {vpp/2} {f})\n{OPT}", {"pf": pf, "pr": pr, "pr6": 0.5},
            f"set wr_singlescale\ntran {1/f/400:.3e} 0.3 0.2 {1/f/400:.3e}\nwrdata {path} v(out)", tag="drv")
    d = np.loadtxt(path); os.remove(path)
    t, v = d[:, 0], d[:, 1]
    n = len(t)
    tt = np.linspace(t[0], t[-1], 4096 * 4)
    vv = np.interp(tt, t, v)
    k = np.arange(1, 8)
    w = 2 * math.pi * f
    amps = [2 * abs(np.mean(vv * np.exp(-1j * w * kk * tt))) for kk in k]
    return amps, float(np.mean(vv))


def burst(pf, pr, dur=0.3):
    """response to a 0.2 V, 0.2 ms pulse on the column: decay of the ring"""
    path = ngs.wrfile("bu")
    ngs.run("filter", f"Vin pb24 0 PULSE(0 0.5 0.15 1u 1u 0.2m 10)\n{OPT}", {"pf": pf, "pr": pr, "pr6": 0.5},
            f"set wr_singlescale\ntran 10u {0.15+dur} 0.12 10u\nwrdata {path} v(out)", tag="bu")
    d = np.loadtxt(path); os.remove(path)
    return d[:, 0] - 0.15, d[:, 1]


def main():
    ref = {}
    pf5 = align()
    print(f"alignment: pf {pf5:.4f} at F 5 -> sector {P0:.4f} .. {P0 + 10/15:.4f}", flush=True)
    ref["sector"] = P0
    # 2. frequency law at Response 10
    dials = list(np.arange(0.0, 10.01, 0.5))
    fl, amp = [], []
    prev = None
    for dl in reversed(dials):
        g = prev * 2 ** -0.5 if prev else 261.6 * 2 ** (dl - 5)
        if g < 3.0:
            fl.append(float("nan")); amp.append(float("nan")); continue
        f, a = osc_freq(pf_of(dl), f_guess=g)
        prev = f if f > 0 else g
        fl.append(f); amp.append(a)
        print(f"  F {dl:4.1f}  {f:9.2f} Hz  {a:.3f} V p-p", flush=True)
    ref["dials"] = dials
    ref["osc_hz"] = fl[::-1]
    ref["osc_vpp"] = amp[::-1]
    # 3. column N
    vr = rest(pf5)
    f0, _ = osc_freq(pf5, vcol=vr)
    f1, _ = osc_freq(pf5, vcol=vr + 0.05, f_guess=f0 * 0.8)
    ref["col_rest"] = vr
    ref["col_oct_per_v"] = math.log2(f1 / f0) / 0.05
    print(f"column N: rest {vr*1e3:.1f} mV, {ref['col_oct_per_v']:.3f} oct/V", flush=True)
    # 4. small-signal responses
    ref["ac"] = {}
    for F, R in [(5, r) for r in (0, 2, 4, 5, 5.5, 6, 6.2)] + [(3, 0), (3, 5), (7, 0), (7, 5), (8.5, 0)]:
        a = ac(pf_of(F), R / 10)
        ref["ac"][f"{F:g}/{R:g}"] = a.tolist()
        pk = a[np.argmax(a[:, 1])]
        print(f"  AC F {F:g} R {R:g}: peak {pk[1]:.2f} dB at {pk[0]:.0f} Hz, LF {a[0,1]:.2f} dB", flush=True)
    # 5. large signal
    ref["osc_amp"] = {}
    for R in (7, 8.5, 10):
        f, a = osc_freq(pf5, pr=R / 10)
        ref["osc_amp"][f"{R:g}"] = [f, a]
        print(f"  oscillation R {R:g}: {f:.1f} Hz {a:.3f} V p-p", flush=True)
    ref["drive"] = {}
    for vpp in (0.5, 1, 2, 4, 8):
        h, dc = drive(pf_of(8.5), 0.0, vpp)
        ref["drive"][f"{vpp:g}"] = h
        print(f"  drive {vpp:g} V p-p: H1 {h[0]:.3f} V, H2 {20*math.log10(h[1]/h[0]+1e-12):.1f} dB, "
              f"H3 {20*math.log10(h[2]/h[0]+1e-12):.1f} dB", flush=True)
    ref["burst"] = {}
    for R in (5.5, 6.0, 6.2):
        t, v = burst(pf5, R / 10)
        keep = t >= -0.005
        ref["burst"][f"{R:g}"] = [t[keep][::4].tolist(), v[keep][::4].tolist()]
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    json.dump(ref, open(OUT, "w"))
    print("wrote", os.path.normpath(OUT))


if __name__ == "__main__":
    main()
