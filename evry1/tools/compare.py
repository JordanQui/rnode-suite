#!/usr/bin/env python3
"""Compares the C++ renders (evry_render) with the SuperCollider renders
(sc_reference.py), synth by synth. The synths use noises and Rand, so the
waveforms are not compared, only robust measures:
  level  : RMS difference (dB, C++ - SC)
  env    : envelope (50 ms RMS frames) max difference in dB where the SC
           envelope is above -50 dB of its peak, and correlation
  spec   : long-term spectrum in 1/3 octave bands (30 Hz - 16 kHz), mean
           absolute difference (dB) of the bands within 50 dB of the peak
usage: compare.py <cpp dir: s{i}.wav> <sc dir: sc{i}.wav> [names file]
"""
import struct
import sys

import numpy as np

SR = 48000  # set from the WAV headers


def hp20(x, sr=None):
    sr = sr or SR
    # 2nd order Butterworth high-pass at 20 Hz: only what can be heard
    import math
    w = math.tan(math.pi * 20 / sr)
    k = 1 / (1 + math.sqrt(2) * w + w * w)
    b0, b1, b2 = k, -2 * k, k
    a1, a2 = 2 * (w * w - 1) * k, (1 - math.sqrt(2) * w + w * w) * k
    y = np.zeros_like(x)
    for c in range(x.shape[1]):
        x1 = x2 = y1 = y2 = 0.0
        col = x[:, c]
        out = y[:, c]
        for i in range(len(col)):
            v = b0 * col[i] + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2
            x2, x1, y2, y1 = x1, col[i], y1, v
            out[i] = v
    return y


def rd(path):
    global SR
    d = open(path, "rb").read()
    fmt = struct.unpack("<H", d[20:22])[0]
    SR = struct.unpack("<I", d[24:28])[0]
    i = d.find(b"data")
    raw = d[i + 8:]
    x = np.frombuffer(raw, dtype="<f4") if fmt == 3 else np.frombuffer(raw, dtype="<i2") / 32768.0
    return hp20(x.reshape(-1, 2).astype(float))


def bands(x, sr=None):
    sr = sr or SR
    m = x.mean(axis=1)
    n = 8192
    if len(m) < n:
        m = np.pad(m, (0, n - len(m)))
    w = np.hanning(n)
    acc = np.zeros(n // 2 + 1)
    for s in range(0, len(m) - n + 1, n // 2):
        acc += np.abs(np.fft.rfft(m[s:s + n] * w)) ** 2
    f = np.fft.rfftfreq(n, 1 / sr)
    centres = 1000 * 2 ** (np.arange(-15, 13) / 3)
    out = []
    for c in centres:
        lo, hi = c / 2 ** (1 / 6), c * 2 ** (1 / 6)
        sel = (f >= lo) & (f < hi)
        out.append(10 * np.log10(acc[sel].sum() + 1e-30))
    return np.array(out)


def env(x, sr=None):
    sr = sr or SR
    m = x.mean(axis=1)
    hop = sr // 20
    fr = [np.sqrt((m[s:s + hop] ** 2).mean() + 1e-20) for s in range(0, len(m) - hop, hop)]
    return 20 * np.log10(np.array(fr))


def main():
    cdir, sdir = sys.argv[1], sys.argv[2]
    names = open(sys.argv[3]).read().split("\n") if len(sys.argv) > 3 else None
    rows = []
    for i in range(131):
        try:
            a = rd(f"{cdir}/s{i}.wav")
            b = rd(f"{sdir}/sc{i}.wav")
        except FileNotFoundError:
            continue
        n = min(len(a), len(b))
        a, b = a[:n], b[:n]
        la = 10 * np.log10((a ** 2).mean() + 1e-20)
        lb = 10 * np.log10((b ** 2).mean() + 1e-20)
        ea, eb = env(a), env(b)
        sel = eb > eb.max() - 50
        ediff = np.abs(ea[sel] - eb[sel]).max() if sel.any() else 0
        ecorr = np.corrcoef(ea[sel], eb[sel])[0, 1] if sel.sum() > 2 else 1
        ba, bb = bands(a), bands(b)
        bsel = bb > bb.max() - 50
        sdiff = np.abs((ba - la) - (bb - lb))[bsel].mean()
        name = names[i] if names and i < len(names) else str(i)
        rows.append((i, name, la - lb, ediff, ecorr, sdiff, lb))
        print("%2d %-16s level %+6.1f dB  env maxdiff %5.1f dB corr %.2f  spec %4.1f dB  (SC rms %6.1f dB)"
              % (i, name, la - lb, ediff, ecorr, sdiff, lb))
    return rows


if __name__ == "__main__":
    main()
