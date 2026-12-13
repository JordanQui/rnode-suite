#!/usr/bin/env python3
"""EvoPlugin envelopes against the recording of a real Evolver kick.

  evo_envelope.py <kick.aif or .wav> [<evo_render> ...]

1. measures the recording: frequency and peak level of every half cycle of the
   clean hits, then fits envelope laws to both;
2. for every evo_render given (before / after builds), searches the patch
   (filter frequency, envelope amount, decays, distortion) that comes closest
   to the same hit, and prints what is left.
"""
import os, subprocess, sys, tempfile
import numpy as np
from scipy import optimize, signal
from scipy.io import wavfile
import warnings
warnings.filterwarnings("ignore")


def load(path):
    if path.lower().endswith((".aif", ".aiff")):
        out = os.path.join(tempfile.mkdtemp(), "x.wav")
        subprocess.run(["afconvert", "-f", "WAVE", "-d", "LEF32", path, out], check=True)
        path = out
    sr, x = wavfile.read(path)
    return sr, (x[:, 0] if x.ndim > 1 else x).astype(float)


def track(s, sr):
    """(time, Hz) per cycle and (time, peak) per half cycle pair"""
    i = np.where(np.signbit(s[1:]) != np.signbit(s[:-1]))[0]
    z = i + s[i] / (s[i] - s[i + 1])
    z = z[np.insert(np.diff(z) > sr / 1000, 0, True)]
    f, tf = sr / (z[2:] - z[:-2]), (z[2:] + z[:-2]) / 2 / sr
    pk = np.array([np.abs(s[int(p):int(q) + 1]).max() for p, q in zip(z[:-1], z[1:])])
    return tf, f, z[1:-1] / sr, np.sqrt(pk[1:] * pk[:-1])


def onsets(x, sr):
    e = np.abs(signal.sosfiltfilt(signal.butter(4, 3000, "hp", fs=sr, output="sos"), x))
    on = []
    for i in np.where(e > e.max() * 0.25)[0]:
        if not on or i - on[-1] > 0.1 * sr:
            on.append(i)
    return on


def fit(fn, starts, y):
    best = min((optimize.least_squares(lambda q: fn(q) - y, p, max_nfev=4000, x_scale="jac") for p in starts), key=lambda r: r.cost)
    return np.sqrt(2 * best.cost / len(y)), best.x


def laws(hits):
    t = np.concatenate([h[0][(h[1] > 49) & (h[0] < 0.2)] for h in hits])
    y = np.log2(np.concatenate([h[1][(h[1] > 49) & (h[0] < 0.2)] for h in hits]))
    L0 = np.log2(50.05)
    u = 1 / 128
    print("pitch sweep, residual in octaves")
    for n, fn, st in (
        ("power (1-t/T)^2.25", lambda p: L0 + p[0] * np.clip(1 - t / p[1], 0, 1) ** 2.25, [[2, .1]]),
        ("exponential", lambda p: L0 + p[0] * np.exp(-t / p[1]), [[2, .03]]),
        ("exponential to -1/128", lambda p: L0 + p[0] * np.clip((1 + u) * np.exp(-t / p[1]) - u, 0, 9), [[2, .03]])):
        r, p = fit(fn, st, y)
        print(f"  {n:26s} {r:.4f}   range {p[0]:.2f} oct, time {p[1]*1e3:.1f} ms")
    T, Y, I = [], [], []
    for i, h in enumerate(hits):
        m = (h[2] > 0.08) & (h[2] < h[2][-1] - 0.012)
        T.append(h[2][m]); Y.append(20 * np.log10(h[3][m])); I.append(np.full(m.sum(), i))
    T, Y, I = map(np.concatenate, (T, Y, I))
    n = len(hits)
    print("loudness, residual in dB (one gain per hit)")
    lin = lambda v: 20 * np.log10(np.maximum(v, 1e-6))
    for name, fn, g in (
        ("power 2.25, no saturation", lambda p: lin(np.exp(p[1:1 + n][I]) * np.clip(1 - T / p[-1], 1e-6, 1) ** 2.25), [0.] * n + [.55]),
        ("power 2.25 -> tanh", lambda p: p[0] + lin(np.tanh(np.exp(p[1:1 + n][I]) * np.clip(1 - T / p[-1], 1e-6, 1) ** 2.25)), [1.] * n + [.6]),
        ("exp to -1/128 -> tanh", lambda p: p[0] + lin(np.tanh(np.exp(p[1:1 + n][I]) * np.clip((1 + u) * np.exp(-T / p[-1]) - u, 1e-6, 9))), [1.7] * n + [.1])):
        r, p = fit(fn, [[-17.] + g], Y)
        print(f"  {name:26s} {r:.2f}   time {p[-1]*1e3:.0f} ms")


def model(exe, ref):
    names = ["lpfFreq", "lpfEnvAmt", "lpfDecay", "vcaDecay", "distortion"]
    out = os.path.join(tempfile.mkdtemp(), "m.wav")
    tt = np.linspace(0.006, 0.43, 80)
    rf = np.interp(tt, ref[0], np.log2(ref[1]))
    ra = np.interp(tt, ref[2], 20 * np.log10(ref[3]))

    def run(p, full=False):
        a = [f"{n}={v:.3f}" for n, v in zip(names, p)]
        subprocess.run([exe, "2", out, "0.7", "60", "0.1", *a, "cvNoise=0", "dFb1=0"],
                       env=dict(os.environ, FLOAT="1", HOLD="0.6", VEL="0.8"), capture_output=True)
        sr, x = load(out)
        o = int(0.1 * sr)
        i = np.where(np.abs(x[o:]) > 0.1 * np.abs(x).max())[0][0] + o
        s = x[i:i + int(0.46 * sr)]
        if len(s) < 100:
            return 1e3
        tf, f, ta, a_ = track(s, sr)
        if len(f) < 8:
            return 1e3
        ef = np.interp(tt, tf, np.log2(f)) - rf
        a_ = np.interp(tt, ta, 20 * np.log10(a_ + 1e-9)) - ra
        a_ -= np.median(a_)
        w = tt < 0.15
        r = np.sqrt(np.mean(ef[w] ** 2)), np.sqrt(np.mean(a_ ** 2))
        return r if full else r[0] * 20 + r[1]

    lo, hi = np.array([20, 4, 30, 50, 2.]), np.array([60, 40, 75, 95, 70.])
    obj = lambda p: run(np.clip(p, lo, hi)) + 50 * np.sum(np.maximum(lo - p, 0) + np.maximum(p - hi, 0))
    best = None
    for d in (20., 40.):
        r = optimize.minimize(obj, [38, 14, 52, 74, d], method="Nelder-Mead",
                              options=dict(maxfev=450, xatol=.02, fatol=.002,
                                           initial_simplex=np.array([38, 14, 52, 74, d]) + np.vstack([np.zeros(5), np.diag([3, 3, 5, 5, 10])])))
        if best is None or r.fun < best.fun:
            best = r
    p = np.clip(best.x, lo, hi)
    f, a = run(p, True)
    print(f"{exe}\n  best patch {dict(zip(names, np.round(p, 1)))}\n  left: pitch {f:.4f} octave, loudness {a:.2f} dB rms")


if __name__ == "__main__":
    sr, x = load(sys.argv[1])
    on = onsets(x, sr)
    hits = [track(x[a:b - 20], sr) for a, b in zip(on, on[1:])]
    clean = [hits[k] for k in (1, 2, 6, 7)]
    laws(clean)
    for exe in sys.argv[2:]:
        model(exe, hits[1])
