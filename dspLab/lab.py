#!/usr/bin/env python3
"""Measurements on the renders of suite_lab.

  lab.py scan  <suite_lab> <plugins dir> <out dir> [Plugin ...]   render + measure
  lab.py table <out dir>                                          per plug-in summary
  lab.py diff  <before dir> <after dir> [Plugin ...]              level-matched A/B

Everything is computed on the mono sum unless stated. Levels are RMS dB.
"""
import json, os, subprocess, sys
import numpy as np
from scipy import signal

RATES = [44100, 48000, 96000, 192000]
# sample players load in the background: without a pause they are measured silent
WAIT = {"GranuSynth": "1500", "KryptSynth": "1500"}
# instruments whose pads do not cover the notes of the patterns
NOTE = {"KryptSynth": "36"}
EFFECTS = {"CloudFX", "MasterFX", "UPS 5000 - TME 5310", "schlumbergerMasterFX"}
eps = 1e-12


def db(x):
    return 20 * np.log10(np.maximum(np.abs(x), eps))


def read(d, tag):
    x = np.fromfile(os.path.join(d, tag + ".f32"), dtype=np.float32).reshape(-1, 2).astype(float)
    return x


def spectrum(x, sr, n=0.35):
    """power spectral density in a fixed time window, so rates compare"""
    nper = int(n * sr)
    f, p = signal.welch(x, sr, "blackmanharris", nperseg=min(nper, len(x)), scaling="density")
    return f, p


def thirds(x, sr, lo=30, hi=16000):
    f, p = spectrum(x, sr)
    c = lo * 2 ** (np.arange(0, np.log2(hi / lo), 1 / 3))
    out = []
    for k in c:
        m = (f >= k * 2 ** (-1 / 6)) & (f < k * 2 ** (1 / 6))
        out.append(np.sum(p[m]) * (f[1] - f[0]) if m.any() else 0)
    return c, np.array(out)


def band_distance(a, sra, b, srb):
    """mean |dB| difference of the third-octave spectra, on the bands within
    50 dB of the loudest one"""
    _, pa = thirds(a, sra)
    _, pb = thirds(b, srb)
    m = np.maximum(pa, pb) > max(pa.max(), pb.max()) * 1e-5
    if not m.any():
        return 0.0, 0.0
    d = 10 * np.log10((pa[m] + eps) / (pb[m] + eps))
    return float(np.mean(np.abs(d))), float(d[np.argmax(np.abs(d))])


def harmonicity(x, sr, f0hint):
    """share of the energy below 20 kHz that is NOT on a harmonic of f0 (dB).
    On a steady pitched sound what differs between 48 and 192 kHz is aliasing."""
    seg = x[int(0.3 * sr):int(0.9 * sr)]
    if np.sqrt(np.mean(seg ** 2)) < 1e-5:
        return None
    w = signal.windows.blackmanharris(len(seg))
    n = 1 << 20
    p = np.abs(np.fft.rfft(seg * w, n)) ** 2
    f = np.arange(len(p)) * sr / n
    best = (0, f0hint)
    for r in np.exp(np.linspace(-0.03, 0.03, 241)):
        k = np.arange(1, 5) * f0hint * r
        s = sum(p[int(round(q * n / sr))] for q in k if q < sr / 2)
        best = max(best, (s, f0hint * r))
    f0 = best[1]
    band = (f > 25) & (f < 20000)
    near = np.abs(f / f0 - np.round(f / f0)) * f0 < 12
    tot = p[band].sum()
    return float(10 * np.log10(p[band & ~near].sum() / tot + eps))


def edges(x, sr):
    """largest jump of the slope, against the typical one around it (clicks)"""
    d = np.abs(np.diff(x, 2))
    w = int(0.01 * sr)
    if len(d) < 4 * w:
        return 0.0, 0.0
    loc = np.sqrt(signal.oaconvolve(d ** 2, np.ones(w) / w, "same").clip(0)) + 1e-5
    r = d / loc
    i = int(np.argmax(r))
    return float(r[i]), i / sr


def measure(d, rec):
    x = read(d, rec["file"])
    m = x.mean(axis=1)
    sr = rec["sr"]
    rec["rms"] = float(db(np.sqrt(np.mean(m ** 2))))
    rec["dc"] = float(np.mean(m))
    rec["dcTail"] = float(np.mean(m[int(-0.2 * sr):]))
    rec["click"], rec["clickAt"] = edges(m, sr)
    return rec


def run(lab, plug, out, *args):
    p = subprocess.run([lab, "render", plug, out, *args], capture_output=True, text=True)
    recs = []
    for line in p.stdout.splitlines():
        if line.startswith("{"):
            recs.append(json.loads(line))
    if p.returncode != 0:
        print("  exit", p.returncode, p.stderr[-300:], file=sys.stderr)
    return recs


def names(lab, plug):
    t = subprocess.run([lab, "info", plug], capture_output=True, text=True).stdout
    n = {}
    for l in t.splitlines():
        if l.startswith("  program"):
            parts = l[10:].strip().split("  ", 1)
            n[int(parts[0])] = parts[1].strip() if len(parts) > 1 else ""
    named = [k for k, v in n.items() if v and v not in ("-", "--") and not v.lower().startswith(("empty", "program"))]
    return named or [0]


def scan(lab, plugins, out, only):
    os.makedirs(out, exist_ok=True)
    for f in sorted(os.listdir(plugins)):
        if not f.endswith(".vst3") or (only and f[:-5] not in only):
            continue
        plug, name = os.path.join(plugins, f), f[:-5]
        fx = name in EFFECTS
        prog = names(lab, plug)
        sub = sorted({prog[int(round(i))] for i in np.linspace(0, len(prog) - 1, min(12, len(prog)))})
        src = ["--input", "burst"] if fx else []
        wait = ["--wait", WAIT[name]] if name in WAIT else []
        wait += ["--note", NOTE[name]] if name in NOTE else []
        s = ",".join(map(str, sub))
        recs = run(lab, plug, out, "--sr", ",".join(map(str, RATES)), "--programs", s, "--pattern", "note", *src, *wait)
        if fx:
            recs += run(lab, plug, out, "--sr", "48000,192000", "--programs", s, "--pattern", "high", "--input", "sine:4987:0.5", *wait)
        else:
            recs += run(lab, plug, out, "--sr", "48000,192000", "--programs", s, "--pattern", "high", *wait)
            recs += run(lab, plug, out, "--programs", s, "--pattern", "multi", *wait)
        recs += run(lab, plug, out, "--programs", ",".join(map(str, prog)), "--pattern", "hits", *src, *wait)
        recs = [measure(out, r) for r in recs]
        with open(os.path.join(out, name + ".json"), "w") as h:
            json.dump(recs, h, indent=0)
        print(name, len(recs), "renders", flush=True)
        summary(out, name)


def summary(out, name):
    try:
        _summary(out, name)
    except Exception as e:
        print("summary of", name, "failed:", repr(e))
    sys.stdout.flush()


def _summary(out, name):
    recs = json.load(open(os.path.join(out, name + ".json")))
    by = {(r["pattern"], r["program"], r["sr"]): r for r in recs}
    g = [r for r in recs if r["sr"] == 48000]
    print(f"== {name}: CPU 48k avg max {max(r['cpuAvg'] for r in g):.1f}%  worst block {max(r['cpuWorst'] for r in g):.0f}%"
          f"  idle {max(r['cpuIdle'] for r in g):.1f}%  instr/sample med {np.median([r['instr'] for r in g]):.0f}"
          f"  allocs max {max(r['allocs'] for r in recs)}  bad {sum(r['bad'] for r in recs)}"
          f"  latency {sorted({(r['sr'], r['latency']) for r in recs})}")
    for (pat, prog, sr), r in sorted(by.items()):
        if pat == "note" and sr == 48000:
            a = read(out, r["file"]).mean(axis=1)
            row = []
            for o in (44100, 96000, 192000):
                q = by.get((pat, prog, o))
                if q:
                    b = read(out, q["file"]).mean(axis=1)
                    dist, worst = band_distance(b, o, a, 48000)
                    row.append(f"{q['rms'] - r['rms']:+5.1f}/{dist:4.1f}")
            al = ""
            h, H = by.get(("high", prog, 48000)), by.get(("high", prog, 192000))
            if h and H:
                f0 = 4987 if name in EFFECTS else 2093.0
                u = harmonicity(read(out, h["file"]).mean(axis=1), 48000, f0)
                v = harmonicity(read(out, H["file"]).mean(axis=1), 192000, f0)
                if u is not None and v is not None:
                    al = f"  inharm C7 {u:6.1f} / {v:6.1f}"
            print(f"  {prog:4d} {r['name'][:26]:26s} rms {r['rms']:6.1f} dc {r['dc']:+.4f}  44/96/192k lvl/spec {'  '.join(row)}{al}"
                  f"  click {r['click']:.0f}@{r['clickAt']:.2f}  cpu {r['cpuAvg']:.1f}")


def diff(a, b, only):
    for f in sorted(os.listdir(b)):
        if not f.endswith(".json") or (only and f[:-5] not in only):
            continue
        ra = {r["file"]: r for r in json.load(open(os.path.join(a, f)))}
        print("==", f[:-5])
        for r in json.load(open(os.path.join(b, f))):
            q = ra.get(r["file"])
            if not q:
                continue
            x, y = read(a, q["file"]).mean(axis=1), read(b, r["file"]).mean(axis=1)
            g = np.sqrt((np.mean(x ** 2) + eps) / (np.mean(y ** 2) + eps))
            dist, worst = band_distance(y * g, r["sr"], x, r["sr"])
            cr = lambda v: db(np.max(np.abs(v))) - db(np.sqrt(np.mean(v ** 2)))
            print(f"  {r['file'][:44]:44s} level {r['rms'] - q['rms']:+6.2f} dB  spectrum (matched) {dist:5.2f} max {worst:+6.1f}"
                  f"  crest {cr(y) - cr(x):+5.1f}  instr {100 * (r['instr'] / q['instr'] - 1):+6.1f}%")


if __name__ == "__main__":
    c = sys.argv[1]
    if c == "scan":
        scan(sys.argv[2], sys.argv[3], sys.argv[4], sys.argv[5:])
    elif c == "table":
        for f in sorted(os.listdir(sys.argv[2])):
            if f.endswith(".json"):
                summary(sys.argv[2], f[:-5])
    elif c == "diff":
        diff(sys.argv[2], sys.argv[3], sys.argv[4:])
