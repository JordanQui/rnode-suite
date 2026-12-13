#!/usr/bin/env python3
"""Compares the real-time envelope (tools/env_sim) with the ngspice transients
of spice/data/env_ref.json: switch edges and trapezoid error.
Self-cycling cases (no button): ngspice starts from its power-up operating
point and the first cycle comes late (rails and C48 settle); the comparison
is made on the steady cycle: period between the 2nd and 3rd rising edges,
trapezoid error over that cycle after aligning the 2nd rising edge of both."""
import json, os, subprocess, sys
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__))
ref = json.load(open(os.path.join(HERE, "..", "spice", "data", "env_ref.json")))
exe = sys.argv[1]; extra = sys.argv[2:]
colL = {"decL": 0.3}
tot = []
for name, s in ref["tran"].items():
    a, on, dec, off = s["dials"]; b = s["btn"] or (0, 0)
    t = np.array(s["t"]); secs = t[-1]
    out = subprocess.run([exe, str(a), str(on), str(dec), str(off), str(b[0]), str(b[1]), f"{secs}", str(colL.get(name, 0.0)), "96000"] + extra,
                         capture_output=True, text=True, check=True).stdout
    m = np.array([list(map(float, l.split())) for l in out.split("\n") if l])
    edges = lambda tt, v: tt[np.where(np.diff((v > 0.5).astype(int)) != 0)[0] + 1]
    es = edges(t, np.array(s["sw"]) > 5); em = edges(m[:, 0], m[:, 2])
    free = s["btn"] is None or not any(s["btn"])
    rise = lambda tt, v: tt[np.where(np.diff((v > 0.5).astype(int)) > 0)[0] + 1]
    rs = rise(t, np.array(s["sw"]) > 5); rm = rise(m[:, 0], m[:, 2])
    if free and len(rs) >= 3 and len(rm) >= 3:
        sh = rs[1] - rm[1]
        ps, pm = rs[2] - rs[1], rm[2] - rm[1]
        es = es[es >= rs[1]]; em = em[em >= rm[1]]
        tm = m[:, 0] + sh
        k = (tm >= rs[1]) & (tm <= rs[2])   # one steady cycle (the period error accumulates after)
        tr = np.interp(tm[k], t, s["trap"])
        err = np.sqrt(np.mean((tr - m[k, 1]) ** 2))
        note = f"   period spice {ps*1e3:.2f} ms model {pm*1e3:.2f} ms ({(pm/ps-1)*100:+.1f} %)"
    else:
        tr = np.interp(m[:, 0], t, s["trap"])
        err = np.sqrt(np.mean((tr - m[:, 1]) ** 2))
        note = ""
    tot.append(err)
    print(f"{name:7s} SW edges spice " + " ".join(f"{x:.4f}" for x in es[:6]))
    print(f"{'':7s}        model " + " ".join(f"{x:.4f}" for x in em[:6]) + f"   trap rms err {err:.3f} V" + note)
print(f"mean trap error {np.mean(tot):.3f} V")
