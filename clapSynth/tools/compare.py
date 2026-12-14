#!/usr/bin/env python3
"""Compares a render of clp_render (SR=44100) with the reference.

    tools/compare.py clapmeter.aiff a.f32 [b.f32 ...]

residual: difference with the recording, sample by sample (the default sound).
bands / envelope: mean distance in dB between the two clouds of energy, for
sounds that are another drawing of the same noise (Variation).
"""
import subprocess, sys
import numpy as np

raw = subprocess.run(["ffmpeg", "-v", "error", "-i", sys.argv[1], "-f", "f64le", "-ac", "2", "-ar", "44100", "-"],
                     check=True, capture_output=True).stdout
ref = np.frombuffer(raw, "<f8").reshape(-1, 2).mean(1)
EDGES = [300, 600, 900, 1250, 1800, 2500, 3600, 5000, 7200, 10000, 14000, 20000]


def bands(x):
    p = np.abs(np.fft.rfft(x, 16384)) ** 2
    f = np.fft.rfftfreq(16384, 1 / 44100)
    return np.array([10 * np.log10(p[(f >= a) & (f < b)].sum() + 1e-9) for a, b in zip(EDGES, EDGES[1:])])


def env(x, h=220):
    return np.array([10 * np.log10(np.mean(x[i:i + h] ** 2) + 1e-7) for i in range(0, len(ref) - h, h)])


for path in sys.argv[2:]:
    y = np.fromfile(path, "<f4").astype(float)
    y = np.pad(y, (0, max(0, len(ref) - len(y))))[:len(ref)]
    r = 10 * np.log10(np.mean((y - ref) ** 2) / np.mean(ref ** 2) + 1e-30)
    db, de = bands(y) - bands(ref), env(y) - env(ref)
    print(f"{path.split('/')[-1]:>16}  residual {r:7.1f} dB   level {10*np.log10(np.mean(y**2)/np.mean(ref**2)):+5.2f} dB"
          f"   bands {np.abs(db).mean():.2f} dB   envelope {np.abs(de).mean():.2f} dB   peak {np.abs(y).max():.2f}")
