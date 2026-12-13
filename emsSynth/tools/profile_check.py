#!/usr/bin/env python3
"""Checks the first-order profile model against full ngspice draws.

  python3 tools/profile_check.py <ems_profile_dump> [seeds]

For each profile (Vintage, Experimental) and seed, every fixed R / C of the
oscillator and filter netlists is scaled at once by the engine's own draw
(ems_profile_dump prints them), with the engine's alignment trims (PR15 / PR19 /
PR21 / PR6, R290, PR20). ngspice then measures what the engine predicts from
the sensitivities (tables/SensTables.h):
  - oscillators: log2 f at the sensitivity dials (column open), in cents;
  - filter: log2 f of the resonance and its damping (Response 6, AC), the
    damping as a Response shift (divisions).
Electrolytics are drawn in ngspice too (the engine puts them in the time
constants of the model instead of the sensitivities).
"""
import os, sys, math, subprocess, multiprocessing as mp
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "spice"))
import ngs
import extract_sens as es
import extract_osc as eo


def dump(exe, prof, seed, parts):
    out = subprocess.run([exe, str(prof), str(seed)] + parts, capture_output=True, text=True, check=True).stdout
    d = {"part": {}}
    for line in out.splitlines():
        p = line.split()
        if p[0] == "part": d["part"][p[1]] = float(p[2])
        elif p[0] == "trims":
            d["trims"] = [float(x) for x in p[1:5]]; d["scale"] = [float(p[6]), float(p[7])]; d["gate"] = float(p[9])
        elif p[0] in ("osc1", "osc2", "osc3", "fltcents", "fltresp"): d[p[0]] = [float(x) for x in p[1:]]
    return d


def scaled(cir, scales):
    """netlist copy with every listed part scaled"""
    lines = open(os.path.join(es.CIRC, cir + ".cir")).read().split("\n")
    for name, (idx, v) in es.components(cir).items():
        if name in scales:
            p = lines[idx].split()
            p[3] = f"{v * scales[name]:.6e}"
            lines[idx] = " ".join(p)
    tag = f"_pc_{cir}_{os.getpid()}"
    path = os.path.join(ngs.TB, tag + ".cir")
    open(path, "w").write("\n".join(lines))
    return "../tb/" + tag, path


def osc_job(a):
    n, d = a
    cir = eo.OSC[n]["cir"]
    vc, path = scaled(cir, d["part"])
    extra = {eo.OSC[n]["trim"]: 0.5 + d["trims"][n - 1]}
    if n == 1: extra["rsot"] = 1.0 + d["scale"][0]
    if n == 2: extra["pr20"] = 0.5 + d["scale"][1] / 100.0
    try:
        y = es.osc_measure(n, vc, extra)
    finally:
        os.remove(path)
    return y


def flt_job(d):
    vc, path = scaled("filter", d["part"])
    try:
        y = es.flt_measure(vc, {"pr6": 0.5 + d["trims"][3]})
    finally:
        os.remove(path)
    return y


def main():
    exe = sys.argv[1]
    seeds = [int(s) for s in sys.argv[2].split(",")] if len(sys.argv) > 2 else [1, 2, 3, 4]
    es.init_nominal()
    names = []
    for cir in ("osc1", "osc2", "osc3", "filter"):
        for nm, (_, v) in es.components(cir).items():
            names.append(f"{nm}:{es.kind(cir, nm, v)}")
    names = sorted(set(names))
    base_osc = {n: es.osc_measure(n, eo.OSC[n]["cir"]) for n in (1, 2, 3)}
    base_flt = es.flt_measure("filter")
    T = es_tables()
    worst = {}
    with mp.Pool(8, initializer=es.pool_init) as pool:
        for prof, label in ((1, "Vintage"), (2, "Experimental")):
            ds = [dump(exe, prof, s, names) for s in seeds]
            oj = [(n, d) for d in ds for n in (1, 2, 3)]
            ores = pool.map(osc_job, oj)
            fres = pool.map(flt_job, ds)
            for (n, d), y in zip(oj, ores):
                dials = es.OSC_SIM_DIALS[n]
                pred = dict(zip(es.OSC_DIALS[n], d[f"osc{n}"]))
                meas = [1200 * (a - b) for a, b in zip(y, base_osc[n])]
                err = [m - pred[x] for m, x in zip(meas, dials)]
                worst[(label, "osc")] = max(worst.get((label, "osc"), 0), max(abs(e) for e in err))
                print(f"{label:12s} osc {n}: ngspice " + " ".join(f"{m:+8.1f}" for m in meas)
                      + "  | engine " + " ".join(f"{pred[x]:+8.1f}" for x in dials) + " cents")
            for d, y in zip(ds, fres):
                nn = len(es.FLT_DIALS)
                df = [1200 * (y[2 * i] - base_flt[2 * i]) for i in range(nn)]
                dr = [(y[2 * i + 1] - base_flt[2 * i + 1]) / T["resp"][nn + i] for i in range(nn)]
                # the gate divider scales the Response voltage: at Response 6 it is worth 6 (k - 1) divisions
                pr = [v + es.FLT_RESP * (d["gate"] - 1.0) for v in d["fltresp"]]
                pf = [d["fltcents"][i] + 1200 * T["resp"][i] * pr[i] for i in range(nn)]
                # AC sees |damping|: an instance that self-oscillates at Response 6 cannot be
                # checked this way (its pole is on the other side)
                zpred = min(base_flt[2 * i + 1] + T["resp"][nn + i] * pr[i] for i in range(nn))
                if zpred < 0.02:
                    print(f"{label:12s} filter: self-oscillates at Response 6 (predicted damping {zpred:+.3f}): "
                          f"Response shift {pr[1]:+.3f}, not checkable with AC")
                    continue
                ef = max(abs(a - b) for a, b in zip(df, pf)); er = max(abs(a - b) for a, b in zip(dr, pr))
                worst[(label, "fltf")] = max(worst.get((label, "fltf"), 0), ef)
                worst[(label, "fltr")] = max(worst.get((label, "fltr"), 0), er)
                print(f"{label:12s} filter: f ngspice " + " ".join(f"{v:+7.1f}" for v in df) + " | engine "
                      + " ".join(f"{v:+7.1f}" for v in pf) + " cents;  Response shift ngspice "
                      + " ".join(f"{v:+.3f}" for v in dr) + " | engine " + " ".join(f"{v:+.3f}" for v in pr))
    for (label, q), v in sorted(worst.items()):
        unit = "Response div" if q == "fltr" else "cents"
        print(f"worst {label} {q}: {v:.3f} {unit}")


def es_tables():
    import re
    t = open(os.path.join(HERE, "..", "src", "dsp", "tables", "SensTables.h")).read()
    m = re.search(r"kSensFltResp\[8\] = \{([^}]*)\}", t)
    return {"resp": [float(x) for x in m.group(1).split(",")]}


if __name__ == "__main__":
    main()
