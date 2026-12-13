"""Offline stereo sinusoidal ride model. Requires NumPy and SciPy.

Analyse: python3 tools/ride_additive.py analyse source.wav ride.npz
Render:  python3 tools/ride_additive.py render ride.npz result.wav
Options: --spread 1.4 --group-octaves 0.5 --fold-hz 7000 --tail 0.7
"""
import argparse
from pathlib import Path

import numpy as np
from scipy.io import wavfile
from scipy.signal import find_peaks
from scipy.special import expit


def read_audio(path):
    rate, audio = wavfile.read(path)
    if audio.dtype.kind == 'i':
        audio = audio.astype(float) / -float(np.iinfo(audio.dtype).min)
    if audio.ndim == 1:
        audio = audio[:, None]
    return rate, audio.astype(float)


def peaks_at(frame, window, rate):
    size = len(window)
    nfft = 4 * size
    spectrum = np.fft.rfft(frame * window[:, None], n=nfft, axis=0)
    power = np.sum(abs(spectrum) ** 2, axis=1)
    peaks = find_peaks(power, height=max(power.max() * 1e-6, 1e-15))[0]
    peaks = peaks[(peaks * rate / nfft >= 30) & (peaks < len(power)-2)]
    # Parabolic peak interpolation and complex amplitude at the window centre.
    left, middle, right = np.log(np.maximum(power[[peaks-1, peaks, peaks+1]], 1e-30))
    offset = np.clip(0.5*(left-right)/(left-2*middle+right), -0.5, 0.5)
    freq = (peaks + offset) * rate / nfft
    direction = np.where(offset < 0, -1, 1)
    def centred(indices):
        phase = np.exp(1j * np.pi * indices * size / nfft)
        return spectrum[indices] * phase[:, None]
    fraction = abs(offset[:, None])
    amp = (centred(peaks)*(1-fraction) + centred(peaks+direction)*fraction) * (2/window.sum())
    return freq, amp


def analyse_layer(audio, rate, size, hop):
    """Match adjacent stereo peaks, keeping an oscillator ID until its track ends."""
    padded = np.pad(audio, ((size//2, size//2+hop), (0, 0)))
    window = np.hanning(size+1)[:-1]
    old = np.empty(0)
    old_ids = np.empty(0, dtype=int)
    next_id = 0
    frames = []
    for centre in range(0, len(audio)+hop, hop):
        freq, amp = peaks_at(padded[centre:centre+size], window, rate)
        ids = np.full(len(freq), -1)
        candidates = []
        for j, f in enumerate(freq):
            tol = rate/size * 0.8 + f*0.003
            lo, hi = np.searchsorted(old, [f-tol, f+tol])
            candidates.extend((abs(old[k]-f), j, k) for k in range(lo, hi))
        used = set()
        for _, j, k in sorted(candidates):
            if ids[j] < 0 and k not in used:
                ids[j] = old_ids[k]
                used.add(k)
        new = ids < 0
        ids[new] = np.arange(next_id, next_id+new.sum())
        next_id += new.sum()
        frames.append((ids, freq, amp))
        old, old_ids = freq, ids
    return frames


def frequencies(freq, spread, centre, fold, rate):
    # Log-frequency groups anchored on 600 Hz. Keep each group's geometric centre fixed.
    moved = centre * (freq/centre)**spread
    if fold:
        moved = fold - abs(np.mod(moved, 2*fold)-fold)
    return np.minimum(moved, rate/2)


def synth(frames, hop, length, rate, channels, spread=1., group_octaves=0.5, fold=0.):
    output = np.zeros((length, channels))
    t = np.arange(hop) / hop
    shifts = {}
    centres = {}
    for i, (a, b) in enumerate(zip(frames, frames[1:])):
        ids = np.union1d(a[0], b[0])
        ia, ib = np.searchsorted(ids, a[0]), np.searchsorted(ids, b[0])
        fa, fb = np.zeros(len(ids)), np.zeros(len(ids))
        fa[ia], fb[ib] = a[1], b[1]
        fa = np.where(fa, fa, fb)
        fb = np.where(fb, fb, fa)
        aa = np.zeros((len(ids), channels), complex)
        ab = np.zeros_like(aa)
        aa[ia], ab[ib] = a[2], b[2]
        default_centres = 600 * np.exp2(np.rint(np.log2(fa/600)/group_octaves)*group_octaves)
        centre = np.array([centres.get(k, f) for k, f in zip(ids, default_centres)])
        centres = dict(zip(b[0], centre[ib]))
        ma = frequencies(fa, spread, centre, fold, rate)
        mb = frequencies(fb, spread, centre, fold, rate)
        # Demodulate endpoint amplitudes, preserving measured stereo phase.
        scale = 2*np.pi*hop/rate
        ab *= np.exp(-0.5j*scale*(fa+fb))[:, None]
        shift = np.array([shifts.get(k, 0.) for k in ids])
        phase = shift[:, None] + scale*(ma[:, None]*t + 0.5*(mb-ma)[:, None]*t*t)
        end_shift = shift + 0.5*scale*((ma-fa)+(mb-fb))
        shifts = dict(zip(b[0], np.remainder(end_shift[ib], 2*np.pi)))
        osc = np.exp(1j*phase)
        segment = ((osc.T @ aa)*(1-t[:, None]) + (osc.T @ ab)*t[:, None]).real
        dest = output[i*hop:(i+1)*hop]
        dest[:] = segment[:len(dest)]
    return output


def save_layer(data, index, frames, hop):
    prefix = str(index)
    data[prefix+'hop'] = hop
    data[prefix+'offset'] = np.cumsum([0]+[len(f[0]) for f in frames])
    for j, (name, dtype) in enumerate([('id', 'i4'), ('hz', 'f4'), ('amp', 'c8')]):
        data[prefix+name] = np.concatenate([f[j] for f in frames]).astype(dtype)


def render(data, spread, group, fold, tail):
    rate, length, channels = (int(data[k]) for k in ('rate', 'length', 'channels'))
    out = np.zeros((length, channels))
    for i in range(int(data['layers'])):
        prefix = str(i)
        offsets = data[prefix+'offset']
        arrays = [data[prefix+k] for k in ('id', 'hz', 'amp')]
        frames = [tuple(a[l:r] for a in arrays) for l, r in zip(offsets, offsets[1:])]
        out += synth(frames, int(data[prefix+'hop']), length, rate, channels, spread, group, fold)
    if tail:
        out *= np.exp(-np.maximum(0, np.arange(length)/rate-0.08)/tail)[:, None]
    return rate, out


def analyse(path, output):
    rate, audio = read_audio(path)
    length, channels = audio.shape
    time = np.arange(length)/rate
    # Short windows capture the attack, long windows resolve neighbours in the tail.
    attack = expit((0.085-time)/0.012)[:, None]
    residual = audio.copy()
    data = dict(rate=rate, length=length, channels=channels)
    for i, (size, target) in enumerate([(512, audio*attack), (8192, audio*(1-attack)),
                                        (2048, None), (512, None)]):
        signal = residual if target is None else target
        hop = size//8
        frames = analyse_layer(signal, rate, size, hop)
        estimate = synth(frames, hop, length, rate, channels)
        if target is None:
            # Fit residual layers conservatively.
            gain = np.clip(np.sum(residual*estimate)/max(np.sum(estimate**2), 1e-30), 0, 1)
            frames = [(ids, hz, amp*gain) for ids, hz, amp in frames]
            estimate *= gain
        residual -= estimate
        save_layer(data, i, frames, hop)
    np.savez_compressed(output, **data, layers=i+1)


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    sub = cli.add_subparsers(dest='action', required=True)
    for name in ('analyse', 'render'):
        cmd = sub.add_parser(name)
        cmd.add_argument('input', type=Path)
        cmd.add_argument('output', type=Path)
    cmd.add_argument('--spread', type=float, default=1.)
    cmd.add_argument('--group-octaves', type=float, default=0.5)
    cmd.add_argument('--fold-hz', type=float, default=0.)
    cmd.add_argument('--tail', type=float, default=0., help='extra decay time constant in seconds')
    args = cli.parse_args()
    if args.action == 'analyse':
        analyse(args.input, args.output)
    else:
        with np.load(args.input) as model:
            if args.group_octaves <= 0 or args.tail < 0 or not 0 <= args.fold_hz <= model['rate']/2:
                cli.error('Check group width, tail and fold frequency.')
            rate, audio = render(model, args.spread, args.group_octaves, args.fold_hz, args.tail)
        wavfile.write(args.output, rate, audio.astype('f4'))
