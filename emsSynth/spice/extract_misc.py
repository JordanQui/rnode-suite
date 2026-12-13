#!/usr/bin/env python3
"""Noise generator and ring modulator reference data (noise.cir, ringmod.cir)
-> spice/data/misc_ref.json.
Noise: AC transfer from the junction source (Vnz) to the amplifier output 'nc'
and to the level pot 'out' (VR26 5k) at five Colour positions.
Ring modulator: sideband (A + B) amplitude at 'out' (VR6 5k) for A = 1 kHz and
B = 130 Hz sines applied at the columns, sweeping one amplitude with the other
held small; carrier leaks with one input alone (trims at mid).
"""
import os, sys, json, math
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ngs

OUT = os.path.join(ngs.HERE, "data", "misc_ref.json")
OPT = ".options method=gear reltol=1e-4"


def noise_ac():
    res = {}
    fs = np.logspace(1, 4.6, 40)
    for pc in (0.0, 0.25, 0.5, 0.75, 1.0):
        path = ngs.wrfile("nz")
        ngs.run("noise", OPT, {"pcol": pc},
                f"alter @vnz[acmag]=1\nac dec 10 10 40000\nwrdata {path} vm(nc) vm(out)", tag="nz")
        if not os.path.exists(path):
            # older syntax: put the AC source in the netlist line
            raise RuntimeError("noise AC failed")
        d = np.loadtxt(path); os.remove(path)
        res[f"{pc:g}"] = dict(f=d[:, 0].tolist(), nc=d[:, 1].tolist(), out=d[:, 3].tolist())
        print(f"  colour {pc*10:4.1f}: |out/vnz| at 100 / 1k / 10k Hz = " +
              " / ".join(f"{20*math.log10(np.interp(x, d[:,0], d[:,3])):.1f} dB" for x in (100, 1000, 10000)), flush=True)
    return res


def ring_run(aa, ab, fa=1000.0, fb=130.0):
    path = ngs.wrfile("rm")
    ngs.run("ringmod", f"Va pa 0 SIN(0 {aa} {fa})\nVb pb 0 SIN(0 {ab} {fb})\n{OPT}", {},
            f"set wr_singlescale\ntran 5u 0.3 0.2 5u\nwrdata {path} v(out)", tag="rm")
    d = np.loadtxt(path); os.remove(path)
    t, v = d[:, 0], d[:, 1]
    tt = np.linspace(t[0], t[-1], 65536); vv = np.interp(tt, t, v)
    amp = lambda f: 2 * abs(np.mean(vv * np.exp(-2j * math.pi * f * tt)))
    return dict(sb=amp(fa + fb), sbm=amp(fa - fb), a=amp(fa), b=amp(fb), a3=amp(fa + 3 * fb), b3=amp(3 * fa + fb))


def ring():
    res = {"A": [], "B": []}
    for aa in (0.05, 0.1, 0.2, 0.4, 0.8, 1.5, 3.0):
        r = ring_run(aa, 0.1); res["A"].append([aa, r["sb"], r["a3"], r["b3"]])
        print(f"  A {aa:4.2f} V pk (B 0.1): sideband {r['sb']*1e3:8.2f} mV  (A+3B {r['a3']*1e3:.2f}, 3A+B {r['b3']*1e3:.2f})", flush=True)
    for ab in (0.05, 0.1, 0.2, 0.4, 0.8, 1.5, 3.0):
        r = ring_run(0.1, ab); res["B"].append([ab, r["sb"], r["a3"], r["b3"]])
        print(f"  B {ab:4.2f} V pk (A 0.1): sideband {r['sb']*1e3:8.2f} mV  (A+3B {r['a3']*1e3:.2f}, 3A+B {r['b3']*1e3:.2f})", flush=True)
    r = ring_run(1.0, 0.0); res["leakA"] = r["a"]
    r2 = ring_run(0.0, 1.0); res["leakB"] = r2["b"]
    r3 = ring_run(0.75, 0.75); res["typ"] = r3
    print(f"  leak: A alone {r['a']*1e3:.3f} mV/V, B alone {r2['b']*1e3:.3f} mV/V; 1.5+1.5 V p-p: sideband {r3['sb']:.3f} V")
    return res


def main():
    ref = {"noise": noise_ac(), "ring": ring()}
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    json.dump(ref, open(OUT, "w"))
    print("wrote", os.path.normpath(OUT))


if __name__ == "__main__":
    main()
