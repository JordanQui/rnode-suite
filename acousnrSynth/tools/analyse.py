"""Generate compact modal envelopes and noise-band levels from the reference."""
from pathlib import Path
import numpy as np
from scipy.io import wavfile
from scipy.signal import butter, sosfilt, find_peaks
from scipy.ndimage import gaussian_filter1d

root = Path(__file__).resolve().parents[1]
fs, pcm = wavfile.read(root / "82249__kevoy__acoustic-snare.wav")
x = pcm.astype(float) / 32768
t = np.arange(len(x)) / fs
hop = .004
times = np.arange(0, t[-1] + 2 * hop, hop)
# Resolve dominant skin/shell resonances over the first 60 ms.
attack = x[:int(.060 * fs)]
spec = abs(np.fft.rfft(attack * np.hanning(len(attack)), 32768))
peaks = find_peaks(spec)[0]
modes = []
for k in peaks[np.argsort(spec[peaks])[::-1]]:
    f = k * fs / 32768
    if 80 < f < 3500 and all(abs(f-g) > max(38, .045*f) for g in modes):
        modes.append(f)
    if len(modes) == 20:
        break
residual = x.copy()
def values(a):
    return '{' + ','.join(f'{v:.7g}f' if '.' in f'{v:.7g}' or 'e' in f'{v:.7g}' else f'{int(v)}.0f' for v in a) + '}'
def sample(a):
    return np.interp(times,t,a,right=0)
lines = ['#pragma once','namespace model {',f'constexpr int frames = {len(times)};', 'constexpr float hop = 0.004f;',
         'struct Mode { float hz, real[frames], imag[frames]; };','constexpr Mode modes[] = {']
for f in modes:
    carrier = np.exp(2j*np.pi*f*t)
    width = max(20,min(85, .038*f))
    env = 2*gaussian_filter1d(residual * carrier.conj(), fs/(2*np.pi*width), mode='constant')
    re, im = sample(env.real), sample(env.imag)
    fitted = np.interp(t,times,re) + 1j*np.interp(t,times,im)
    residual -= (carrier*fitted).real
    lines.append('{' + f'{f:.5f}f,'+values(re)+','+values(im)+'},')
lines += ['};','struct Band { float hz, level[frames]; };','constexpr Band bands[] = {']
edges = [42,150,360,760,1500,3000,6000,10800,18500]
for lo,hi in zip(edges,edges[1:]):
    y = sosfilt(butter(3,[lo,hi],fs=fs,btype='bandpass',output='sos'),residual)
    rms = np.sqrt(gaussian_filter1d(y*y,fs*.0025))
    lines.append('{' + f'{np.sqrt(lo*hi):.4f}f,'+values(sample(rms))+'},')
lines += ['};','}']
(root/'src'/'ModelData.h').write_text('\n'.join(lines)+'\n')
