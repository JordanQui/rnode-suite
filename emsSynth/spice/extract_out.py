#!/usr/bin/env python3
"""Output channel reference data (outamp.cir, ngspice) -> spice/data/out_ref.json
  1. gain column A -> out at 1 kHz against the Level dial (Filter 5, column O open);
  2. gain at Level 5 against a DC voltage on column O (equivalent level shift);
  3. rest voltage of 'out', clip levels (1 kHz, Level 10, large input);
  4. tone network: column A -> Kp against the Filter dial (validates the
     component model of src/dsp/OutputChannel.h).
"""
import os, sys, json
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ngs

OUT = os.path.join(ngs.HERE, "data", "out_ref.json")
OPT = ".options method=gear reltol=1e-4"


def ac(params, extra="", node="out", f=1000):
    params = dict(params, spk=0)
    o = ngs.run("outamp", f"Vin pb17 0 DC 0 AC 1\n{extra}\n{OPT}", params,
                f"ac lin 1 {f} {f}\nprint vm({node}) vp({node})", tag="oa")
    v = ngs.values(o)
    return v.get(f"vm({node})", float("nan")), v.get(f"vp({node})", float("nan"))


def main():
    ref = {}
    lv = []
    for d in np.arange(0, 10.01, 0.5):
        g, ph = ac({"pl": d / 10, "pflt": 0.5})
        lv.append([float(d), g, ph])
        print(f"  level {d:4.1f}: gain {20*np.log10(g):7.2f} dB  phase {ph:7.1f}", flush=True)
    ref["level"] = lv
    o = ngs.run("outamp", f"Vin pb17 0 DC 0\n{OPT}", {"pl": 0.5, "spk": 0}, "op\nprint v(pb31) v(out) v(e13) v(w33)", tag="op")
    v = ngs.values(o)
    ref["rest_O"], ref["out_dc"] = v["v(pb31)"], v["v(out)"]
    print(f"  column O rest {v['v(pb31)']*1e3:.1f} mV, out DC {v['v(out)']:.3f} V, e13 {v['v(e13)']:.3f}, w33 {v['v(w33)']:.3f}")
    co = []
    for vo in (-1.0, -0.5, -0.2, 0.0, 0.2, 0.5, 1.0, 1.5, 2.0):
        g, ph = ac({"pl": 0.5, "pflt": 0.5}, f"Vo pb31 0 DC {vo}")
        co.append([vo, g, ph])
        print(f"  column O {vo:+.1f} V: gain {20*np.log10(g):7.2f} dB", flush=True)
    ref["colO"] = co
    # 2-D gain table: Level dial x column O voltage
    LV = np.arange(0, 10.01, 0.5); VO = np.array([-0.4, -0.25, -0.1, 0.0, 0.05, 0.1, 0.2, 0.35, 0.5, 0.75, 1.0, 1.5, 2.0, 3.0, 4.0])
    G = np.zeros((len(LV), len(VO)))
    for i, d in enumerate(LV):
        for j, vo in enumerate(VO):
            G[i, j] = ac({"pl": d / 10, "pflt": 0.5}, f"Vo pb31 0 DC {vo}")[0]
        print(f"  level {d:4.1f}: " + " ".join(f"{20*np.log10(x):6.1f}" for x in G[i]), flush=True)
    ref["g2d"] = dict(level=LV.tolist(), vo=VO.tolist(), gain=G.tolist())
    # clipping
    path = ngs.wrfile("clip")
    ngs.run("outamp", f"Vin pb17 0 SIN(0 3 1000)\n{OPT}", {"pl": 1.0, "pflt": 0.5, "spk": 0},
            f"set wr_singlescale\ntran 2u 0.25 0.2 2u\nwrdata {path} v(out) v(pr2) v(pl2)", tag="cl")
    d = np.loadtxt(path); os.remove(path)
    ref["clip"] = [float(d[:, 1].min()), float(d[:, 1].max())]
    ref["clip_j"] = [float(np.ptp(d[:, 2])), float(np.ptp(d[:, 3]))]
    print(f"  clip (speaker off): out {d[:,1].min():.2f} .. {d[:,1].max():.2f} V, J {np.ptp(d[:,2]):.2f} / {np.ptp(d[:,3]):.2f} V p-p")
    # tone network
    tone = {}
    fs = np.logspace(1, 4.3, 34)
    for pf in (0.0, 0.25, 0.5, 0.75, 1.0):
        rows = []
        for f in fs:
            g, ph = ac({"pl": 0.5, "pflt": pf}, node="kp", f=f)
            rows.append([float(f), g, ph])
        tone[f"{pf:g}"] = rows
        print(f"  tone {pf:.2f}: kp gain at 30 / 1k / 10k Hz: " +
              " / ".join(f"{20*np.log10(np.interp(x, fs, [r[1] for r in rows])):.1f}" for x in (30, 1000, 10000)), flush=True)
    ref["tone"] = tone
    # pan: J outputs for 1 V at 'out' (AC) against the pan dial
    pan = []
    for pp in np.linspace(0, 1, 11):
        o = ngs.run("outamp", f"Vin pb17 0 DC 0 AC 1\n{OPT}", {"pl": 1.0, "pflt": 0.5, "ppan": pp, "spk": 0},
                    "ac lin 1 1000 1000\nprint vm(out) vm(pr2) vm(pl2)", tag="pan")
        v = ngs.values(o)
        pan.append([float(pp), v["vm(pr2)"] / v["vm(out)"], v["vm(pl2)"] / v["vm(out)"]])
    ref["pan"] = pan
    print("  pan (R, L per volt at out): " + "  ".join(f"{p[1]:.3f}/{p[2]:.3f}" for p in pan[::5]))
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    json.dump(ref, open(OUT, "w"))
    print("wrote", os.path.normpath(OUT))


if __name__ == "__main__":
    main()
