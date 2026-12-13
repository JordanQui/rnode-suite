#!/usr/bin/env python3
"""Checks tapes/*.ogg: length, pitch of every key, holes in the sustain."""
import glob, os, subprocess, sys
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wavio import f0_of
SR, N = 32000, 256000
for f in sorted(glob.glob(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tapes', '*.ogg'))):
    x = np.frombuffer(subprocess.run(['ffmpeg', '-v', 'error', '-i', f, '-f', 'f32le', '-'], capture_output=True).stdout, '<f4').astype(float)
    bad, cents, on, holes, dr, hf = [], [], [], [], [], []
    for k in range(35):
        y = x[k * N:(k + 1) * N]
        f0 = f0_of(y, SR); t = 440 * 2 ** ((43 + k - 69) / 12)
        c = 1200 * np.log2(max(f0, 1) / t); c -= 1200 * round(c / 1200); cents.append(c)
        n = 1600; e = np.sqrt((y[:N // n * n].reshape(-1, n) ** 2).mean(1)); m = np.median(e[10:150])
        on.append(np.argmax(e > 0.5 * m) * n / SR); holes.append(20 * np.log10(e[10:150].min() / m)); dr.append(20 * np.log10(e[10:150].max() / m))
        s = np.abs(np.fft.rfft(y[32000:96000])) ** 2; fr = np.fft.rfftfreq(64000, 1 / SR); hf.append((s * fr).sum() / s.sum())
    print('%-22s len ok %s  |cents| med %.1f max %.1f (key %d)  onset %.2f..%.2f s  worst hole %.1f dB (key %d)  peak over median %.1f  centroid %d..%d Hz' % (
        os.path.basename(f), len(x) == 35 * N, np.median(np.abs(cents)), np.abs(cents).max(), 43 + int(np.argmax(np.abs(cents))), min(on), max(on), min(holes), 43 + int(np.argmin(holes)), max(dr), min(hf), max(hf)))
