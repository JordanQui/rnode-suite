"""Minimal WAV reading for the tape builder (PCM 16/24/32, float), mono mix."""
import struct
import numpy as np


def read_wav(path):
    b = open(path, 'rb').read()
    assert b[:4] == b'RIFF' and b[8:12] == b'WAVE', path
    p, fmt, data = 12, None, None
    while p + 8 <= len(b):
        cid, n = b[p:p + 4], struct.unpack('<I', b[p + 4:p + 8])[0]
        if cid == b'fmt ': fmt = struct.unpack('<HHIIHH', b[p + 8:p + 24])
        if cid == b'data': data = b[p + 8:p + 8 + n]
        p += 8 + n + (n & 1)
    tag, ch, sr, _, align, bits = fmt
    data = data[:len(data) // align * align]
    if bits == 16: x = np.frombuffer(data, '<i2') / 32768.0
    elif bits == 24:
        a = np.frombuffer(data, 'u1').reshape(-1, 3).astype(np.int32)
        x = ((a[:, 0] << 8 | a[:, 1] << 16 | a[:, 2] << 24) >> 8) / 8388608.0
    elif bits == 32 and tag == 3: x = np.frombuffer(data, '<f4').astype(float)
    elif bits == 32: x = np.frombuffer(data, '<i4') / 2147483648.0
    else: raise ValueError(f'{path}: {tag} {bits}')
    return x.reshape(-1, ch), sr


def f0_of(x, sr, lo=60.0, hi=2200.0):
    """Median fundamental of the sustained part (normalised autocorrelation)."""
    from scipy.signal import resample_poly
    if sr > 24000:
        x = resample_poly(x, 1, 2); sr = sr / 2
    n = int(sr * 0.12)
    env = np.sqrt(np.convolve(x * x, np.ones(n) / n, 'same'))
    out = []
    for c in np.linspace(0.2, 0.75, 24):
        i = int(len(x) * c)
        w = x[i:i + n]
        if len(w) < n or env[min(i + n // 2, len(x) - 1)] < 0.1 * env.max(): continue
        w = (w - w.mean()) * np.hanning(n)
        s = np.fft.rfft(w, 4 * n)
        ac = np.fft.irfft(np.abs(s) ** 2)[:n]
        wa = np.fft.irfft(np.abs(np.fft.rfft(np.hanning(n), 4 * n)) ** 2)[:n]
        r = ac / np.maximum(wa, 1e-9 * wa[0]); r /= r[0]
        a, b = int(sr / hi), min(int(sr / lo), int(0.7 * n))
        seg = r[a:b]; m = seg.max()
        pk = [k for k in range(1, len(seg) - 1) if seg[k] > seg[k - 1] and seg[k] >= seg[k + 1] and seg[k] > 0.92 * m]
        if not pk: continue
        k = pk[0] + a
        d = (r[k - 1] - r[k + 1]) / (2 * (r[k - 1] - 2 * r[k] + r[k + 1]) + 1e-12)
        out.append(sr / (k + d))
    return float(np.median(out)) if out else 0.0
