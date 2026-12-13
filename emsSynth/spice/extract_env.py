#!/usr/bin/env python3
"""Envelope shaper reference data (env.cir, ngspice) for the real-time model
(src/dsp/Envelope.h). Writes spice/data/env_ref.json.

Static laws (nodes forced by sources):
  - trapezoid output and VCA output (DC, and gain pin -> o50 at 1 kHz) against
    the integrator output 'int';
  - hysteresis of the switch: SW against g45, swept up then down.
Transients of the whole circuit (validation of the reduced model): button
pulses (a switch in parallel with Rbtn) and auto-recycle settings.
Rheostats: 1M log (VR10 attack, VR9 on, VR7 off), dial law (81^x - 1)/80 as
the other log pots (H-POT1); Off 10 = the off switch (open). Decay: VR8 10k
lin over the whole track, pdec = dial / 10. R148 = 18k: On max ~2.5 s in
recycle (docs/02, alignment of p.48).
"""
import os, sys, json
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ngs

OUT = os.path.join(ngs.HERE, "data", "env_ref.json")
OPT = ".options method=gear reltol=1e-4"
BASE = {"r148": "18k"}


def rlog(dial, r=1e6):
    return r * (81 ** (dial / 10) - 1) / 80 + 1.0


def statics():
    ref = {}
    # trapezoid / VCA against int
    vi = np.linspace(-0.8, 11.9, 128)
    path = ngs.wrfile("es")
    ngs.run("env", f"Vint int 0 DC 0\nVp pin 0 DC 0\n{OPT}", BASE,
            f"set wr_singlescale\ndc Vint -0.8 11.9 0.1\nwrdata {path} v(trap) v(o50) v(g48)", tag="es")
    d = np.loadtxt(path); os.remove(path)
    ref["int"] = d[:, 0].tolist(); ref["trap"] = d[:, 1].tolist(); ref["o50"] = d[:, 2].tolist(); ref["g48"] = d[:, 3].tolist()
    gains = []
    pts = np.concatenate([np.linspace(-0.8, 2.0, 15), np.linspace(2.5, 11.5, 7)])
    for v in pts:
        out = ngs.run("env", f"Vint int 0 DC {v}\nVp pin 0 DC 0 AC 1\n{OPT}", BASE,
                      "ac lin 1 1000 1000\nprint vm(o50) vp(o50)", tag="eg")
        val = ngs.values(out)
        gains.append([float(v), val.get("vm(o50)", float("nan")), val.get("vp(o50)", float("nan"))])
    ref["vca_gain"] = gains
    # hysteresis
    path = ngs.wrfile("eh")
    ngs.run("env", f"Vg g45 0 DC 0\n{OPT}", BASE,
            f"set wr_singlescale\ndc Vg 0 12 0.005\nwrdata {path} v(sw) v(b46)\ndc Vg 12 0 -0.005\nwrdata {path}2 v(sw) v(b46)",
            tag="eh")
    up = np.loadtxt(path); dn = np.loadtxt(path + "2"); os.remove(path); os.remove(path + "2")
    thr = lambda a: float(a[np.argmax(np.abs(np.diff(a[:, 1]))) + 1, 0])
    ref["g_up"], ref["g_dn"] = thr(up), thr(dn)
    ref["sw_hi"], ref["sw_lo"] = float(up[-1, 1]), float(up[0, 1])
    return ref


SCEN = [
    # name, attack, on, decay, off (dial), button (start, length) s or None, seconds, extra bench lines
    ("hit", 0, 0, 3, 10, (0.05, 0.05), 1.5, ""),
    ("slow", 5, 3, 5, 10, (0.05, 0.3), 3.0, "Vp pin 0 SIN(0 0.75 1000)"),
    ("long", 2, 0, 7, 10, (0.05, 0.02), 4.0, ""),
    ("held", 0, 0, 4, 10, (0.05, 1.0), 2.5, ""),
    ("cycle", 0, 0, 2, 2, None, 3.0, ""),
    ("cycle2", 3, 5, 4, 5, None, 5.0, ""),
    ("fast", 0, 0, 0, 0, None, 0.2, ""),
    ("decL", 0, 0, 5, 10, (0.05, 0.05), 2.0, "Vl pb28 0 DC 0.3"),
]


def transients():
    ref = {}
    for name, a, on, dec, off, btn, secs, extra in SCEN:
        par = dict(BASE, ratt=rlog(a), ron=rlog(on), roff=(1e12 if off >= 10 else rlog(off)), pdec=dec / 10)
        lines = [OPT, ".model SWB sw vt=0.5 vh=0.1 ron=1 roff=1e12"]
        if btn:
            t0, L = btn
            lines += [f"Vb bctl 0 PULSE(0 1 {t0} 1u 1u {L} 100)", "Sb b21 g45 bctl 0 SWB"]
        lines.append(extra)
        h = 2e-5 if secs <= 0.5 else 1e-4
        path = ngs.wrfile("et")
        ngs.run("env", "\n".join(lines), par,
                f"set wr_singlescale\ntran {h} {secs} 0 {h}\nwrdata {path} v(int) v(trap) v(sw) v(g45) v(o50)", tag="et")
        d = np.loadtxt(path); os.remove(path)
        k = max(1, len(d) // 20000)
        d = d[::k]
        ref[name] = dict(dials=[a, on, dec, off], btn=btn, t=d[:, 0].tolist(), int=d[:, 1].tolist(),
                         trap=d[:, 2].tolist(), sw=d[:, 3].tolist(), g45=d[:, 4].tolist(), o50=d[:, 5].tolist())
        sw = d[:, 3]; hi = sw > 5
        ed = np.where(np.diff(hi.astype(int)) != 0)[0]
        print(f"  {name:7s} dials {a}/{on}/{dec}/{off}: SW edges at " +
              " ".join(f"{d[i,0]:.4f}" for i in ed[:8]) + f"  trap {d[:,2].min():.2f}..{d[:,2].max():.2f} V", flush=True)
    return ref


def main():
    ref = statics()
    print(f"switch: SW {ref['sw_lo']:.2f} / {ref['sw_hi']:.2f} V, g45 thresholds up {ref['g_up']:.3f} V, down {ref['g_dn']:.3f} V")
    i = np.array(ref["int"]); tr = np.array(ref["trap"])
    c = np.polyfit(i, tr, 1)
    print(f"trap = {c[0]:.4f} int {c[1]:+.4f} (max dev {np.abs(np.polyval(c, i) - tr).max()*1e3:.1f} mV)")
    for v, g, ph in ref["vca_gain"][::3]:
        print(f"  int {v:6.2f}: VCA gain {g:.4f} ({ph:.0f} deg)")
    ref["tran"] = transients()
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    json.dump(ref, open(OUT, "w"))
    print("wrote", os.path.normpath(OUT))


if __name__ == "__main__":
    main()
