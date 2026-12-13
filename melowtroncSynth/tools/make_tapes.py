#!/usr/bin/env python3
"""Builds the 12 master tapes of Melowtronc (tapes/*.ogg).

Each tape holds the 35 keys of the M400 (G2..F5, MIDI 43..77), 8 s per key,
mono, 32 kHz, one key after the other. Like the originals, the notes are
recordings of real players, one recording per key: here from two CC0 libraries
of Versilian Studios / Sam Gossner,
  VSCO 2 Community Edition  https://github.com/sgossner/VSCO-2-CE
  VCSL                      https://github.com/sgossner/VCSL
The choir is the exception: no CC0 choir was found, its 8 singers are
synthesised here (harmonics under moving vowel formants).
No sound of a real Mellotron or of a commercial library is used.

usage: make_tapes.py <folder of the source samples> [tape name ...]
       (the folder has one sub-folder per set, see SETS)"""
import glob, os, re, subprocess, sys, tempfile, zlib
import numpy as np
from scipy.signal import resample, butter, sosfilt, fftconvolve, lfilter
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wavio import read_wav, f0_of

SR, KEYS, FIRST, SEC = 32000, 35, 43, 8.0
N = int(SR * SEC)
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tapes')
STEP = {'C': 0, 'D': 2, 'E': 4, 'F': 5, 'G': 7, 'A': 9, 'B': 11}

# set: folder, MIDI offset of the names (C4 = 60 -> 0, C3 = 60 -> 12)
SETS = {
    'violin': ('Strings_Solo_Violin_Arco_Vib', 0), 'violins': ('Strings_Violin_Section_susVib', 12),
    'violas': ('Strings_Viola_Section_susvib', 12), 'cellos': ('Strings_Cello_Section_susvib', 12),
    'flute': ('Woodwinds_Flute_susvib', 12), 'recorder': ('Aerophones_Edge-blown_Aerophones_Baroque_Bass_Recorder_SusVib', 12),
    'trumpet': ('Brass_Trumpet_sus', 12), 'trombone': ('Brass_Tenor_Trombone_sus', 12), 'horn': ('Brass_F_Horn_sus', 12),
    'clarinet': ('Woodwinds_Clarinet_susLong', 12), 'oboe': ('Woodwinds_Oboe_Vib', 12), 'bassoon': ('Woodwinds_Bassoon_vib', 12),
    'sax': ('Aerophones_Reed_Aerophones_Tenor_Saxophone_Vibrato', 12),
    # C1..C6 in the names, a manual starts at C2: C3 = 60 here too
    'organ': ('Aerophones_Edge-blown_Aerophones_Pipe_Organ_Loud', 12),
    'vibes': ('Idiophones_Struck_Idiophones_Vibraphone_Soft_Mallets', 12)}


class Library:
    def __init__(self, root): self.root, self.sets, self.audio = root, {}, {}

    def files(self, name, pattern=''):
        """[(midi pitch as played, path)] of a set"""
        if (name, pattern) not in self.sets:
            folder, off = SETS[name]
            out = []
            for f in sorted(glob.glob(os.path.join(self.root, folder, '*.wav'))):
                b = os.path.basename(f)
                g = re.findall(r'_([A-G])(#?)(\d)(?=[_.])', b)
                if not g or (pattern and not re.search(pattern, b)): continue
                nominal = STEP[g[0][0]] + len(g[0][1]) + 12 * int(g[0][2]) + 12 + off
                x, sr = read_wav(f)
                f0 = f0_of(x.mean(1), sr)
                d = 69 + 12 * np.log2(f0 / 440) - nominal if f0 > 0 else 0.0
                # octave slips of the detector, notes it cannot follow
                if abs(d) > 1.5: d = d - 12 * round(d / 12)
                if abs(d) > 1.5: d = 0.0
                out.append((nominal + d, f))
            self.sets[(name, pattern)] = out
        return self.sets[(name, pattern)]

    def note(self, path):
        if path not in self.audio:
            x, sr = read_wav(path)
            m = x.mean(1)
            n = int(sr * 0.01)
            e = np.sqrt(np.add.reduceat(m * m, np.arange(0, len(m) - n, n)) / n)
            on = max(0, np.argmax(e > 0.05 * e.max()) * n - int(0.012 * sr))
            m = m[on:on + int(sr * 18)].copy()
            k = int(0.004 * sr); m[:k] *= np.linspace(0, 1, k)
            self.audio[path] = (m, sr)
        return self.audio[path]


def retune(m, sr, semis):
    """play the recording faster or slower (varispeed) and bring it to SR"""
    n = int(round(len(m) / sr * SR / 2 ** (semis / 12)))
    pad = np.concatenate([m, np.zeros(sr // 4)])
    return resample(pad, int(round(len(pad) * n / len(m))))[:n]


def envelope(x, win=0.05):
    n = int(SR * win)
    c = np.cumsum(np.concatenate([[0.0], x * x]))
    return np.sqrt(np.maximum((c[n:] - c[:-n]) / n, 0))


def extend(x, need):
    """hold the note up to `need` samples: long cross-faded loops of its
    sustained part, aligned on the waveform (players who keep bowing)"""
    e = envelope(x)
    ref = np.median(e[int(0.2 * len(e)):int(0.6 * len(e))])
    good = np.nonzero(e > 0.4 * ref)[0]
    end = int(good[-1]) if len(good) else len(x)
    if end >= need: return x[:need]
    y = x[:end].copy()
    a0 = int(0.4 * end)
    xf = int(min(0.7 * SR, 0.3 * (end - a0)))
    while len(y) < need:
        tail = y[-xf:]
        w = int(0.02 * SR)
        best, off = -2, 0
        for o in range(0, w):
            s = x[a0 + o:a0 + o + xf]
            c = np.dot(s[::4], tail[::4]) / (np.linalg.norm(s[::4]) * np.linalg.norm(tail[::4]) + 1e-12)
            if c > best: best, off = c, o
        seg = x[a0 + off:end]
        t = np.linspace(0, 1, xf)
        # power between the correlated (sum 1) and uncorrelated (sum of squares 1) fades
        r = max(0.0, best); g = 1 / np.sqrt(t * t + (1 - t) ** 2 + 2 * r * t * (1 - t))
        y = np.concatenate([y[:-xf], (tail * (1 - t) + seg[:xf] * t) * g, seg[xf:]])
    return y[:need]


WEIGHT = butter(2, 150, 'highpass', fs=SR, output='sos')


def loudness(x):
    """RMS of the body of the note, lows and extreme highs weighted down"""
    w = sosfilt(WEIGHT, x); w = w + 0.6 * np.diff(w, prepend=0) * 4
    e = envelope(w, 0.2)
    return float(np.sqrt(np.mean(np.sort(e ** 2)[int(0.5 * len(e)):])))


def ride(x):
    """the engineer rides the fader: slow level changes of the sustain are
    evened out by two thirds (attack, vibrato and bow changes stay)"""
    from scipy.ndimage import gaussian_filter1d
    n = SR // 50
    e = np.sqrt(np.maximum((x[:len(x) // n * n].reshape(-1, n) ** 2).mean(1), 1e-12))
    sm = np.exp(gaussian_filter1d(np.log(e + 1e-3 * e.max()), 0.35 * 50, mode='nearest'))
    g = np.clip((np.median(sm) / sm) ** 0.67, 0.5, 2.5)
    t = np.arange(len(g)) / 50
    g = 1 + (g - 1) * np.clip((t - 0.3) / 0.7, 0, 1)
    return x * np.interp(np.arange(len(x)) / n, np.arange(len(g)) + 0.5, g)


def rng_for(*a): return np.random.RandomState(zlib.crc32(repr(a).encode()))


# a layer: (set, file filter, rank, octave shift, level). rank n = the n-th
# nearest recording, so that layers of one instrument are different takes.
def recipe(tape, k):
    if tape == '3 Violins':
        if k >= 54: return [('violin', '_f', 0, 0, 1.0), ('violin', '_p', 0, 0, 0.95), ('violin', '_f', 1, 0, 0.8)]
        # below the violins: violas, whose recordings have no bottom, and a cello section for it
        return [('violas', '_v2', 0, 0, 1.0), ('violas', '_v1', 0, 0, 0.7), ('cellos', '_v3', 0, 0, 0.6)]
    if tape == 'String Section':
        if k >= 54: return [('violins', '_v2', 0, 0, 1.0), ('violins', '_v1', 1, 0, 0.6), ('violas', '_v2', 0, 0, 0.7)]
        return [('violas', '_v2', 0, 0, 1.0), ('cellos', '_v3', 0, 0, 0.8)]
    if tape == 'Cello': return [('cellos', '_v3', 0, 0, 1.0)]
    if tape == 'Flute': return [('flute', '', 0, 0, 1.0)] if k >= 57 else [('recorder', '', 0, 0, 1.0)]
    if tape == 'Brass':
        if k >= 68: return [('trumpet', '_v3', 0, 0, 1.0), ('trumpet', '_v3', 1, 0, 0.7), ('trombone', '_v[23]', 0, -12, 0.8)]
        if k >= 51: return [('trumpet', '_v3', 0, 0, 1.0), ('trombone', '_v[23]', 0, 0, 0.9), ('horn', '_v[123]', 0, 0, 0.5)]
        return [('trombone', '_v[23]', 0, 0, 1.0), ('horn', '_v[23]', 0, 0, 0.7)]
    if tape == 'French Horn': return [('horn', '_v[123]', 0, 0, 1.0), ('horn', '_v[123]', 1, 0, 0.6)]
    if tape == 'Tenor Sax': return [('sax', '', 0, 0, 1.0)]
    if tape == 'Clarinet': return [('clarinet', '_v2', 0, 0, 1.0)]
    if tape == 'Oboe': return [('oboe', '_v3', 0, 0, 1.0)] if k >= 56 else [('bassoon', '', 0, 0, 1.0)]
    if tape == 'Church Organ': return [('organ', '', 0, 0, 1.0)]
    if tape == 'Vibraphone': return [('vibes', '_v2', 0, 0, 1.0)]
    raise KeyError(tape)


def played(lib, tape, k):
    r = rng_for(tape, k)
    mix = np.zeros(N)
    log = []
    spec = recipe(tape, k)
    for i, (name, pattern, rank, octave, level) in enumerate(spec):
        target = k + octave
        near = sorted(lib.files(name, pattern), key=lambda f: (abs(f[0] - target), f[1]))
        pitch, path = near[min(rank, len(near) - 1)]
        m, sr = lib.note(path)
        cents = r.normal(0, 2.0 if len(spec) == 1 else 4.0)
        x = retune(m, sr, target - pitch + cents / 100)
        if tape == 'Vibraphone':
            x = np.concatenate([x, np.zeros(N)])[:N]
            x /= max(1e-9, np.sqrt(np.mean(x[:int(0.8 * SR)] ** 2)))
        else:
            x = ride(extend(x, N))
            x /= max(1e-9, loudness(x))
        late = int(SR * (r.uniform(0.0, 0.03) if i else 0.0))
        mix[late:] += level * x[:N - late]
        log.append('%s%+.1f' % (os.path.basename(path)[:-4], target - pitch))
    return mix, log


# --- the choir: 4 women, 4 men on "ah" -------------------------------------
VOWEL = {  # formants (Hz), levels (dB), bandwidths (Hz)
    'soprano': ((800, 1150, 2900, 3900, 4950), (0, -6, -32, -20, -50), (80, 90, 120, 130, 140)),
    'alto': ((800, 1150, 2800, 3500, 4950), (0, -4, -20, -36, -60), (80, 90, 120, 130, 140)),
    'tenor': ((650, 1080, 2650, 2900, 3250), (0, -6, -7, -8, -22), (80, 90, 120, 130, 140)),
    'bass': ((600, 1040, 2250, 2450, 2750), (0, -7, -9, -9, -20), (60, 70, 110, 120, 130))}
CR = 250  # control rate (Hz)


def slow(r, rate, n):
    """unit-variance noise low-passed at `rate` Hz, control rate"""
    a = 1 - np.exp(-2 * np.pi * rate / CR)
    x = lfilter([a], [1, a - 1], r.normal(0, 1, n + 4 * CR))[4 * CR:]
    return x / (x.std() + 1e-9)


def singer(r, kind, midi):
    n = int(SEC * CR) + 2
    t = np.arange(n) / CR
    start, rise = r.uniform(0.0, 0.07), r.uniform(0.09, 0.2)
    on = np.clip((t - start) / rise, 0, 1); on = on * on * (3 - 2 * on)
    vib_rate = r.uniform(4.9, 6.1) * (1 + 0.05 * slow(r, 0.6, n))
    vib = np.sin(2 * np.pi * np.cumsum(vib_rate) / CR + r.uniform(0, 6.28))
    depth = r.uniform(12, 34) * np.clip((t - start - r.uniform(0.2, 0.7)) / 0.8, 0.12, 1) * (1 + 0.25 * slow(r, 0.8, n))
    cents = (r.normal(0, 5) + 6 * slow(r, 0.4, n) + 2.5 * slow(r, 8, n) + depth * vib
             - r.uniform(20, 90) * np.exp(-np.maximum(t - start, 0) / r.uniform(0.04, 0.1)))
    f0 = 440 * 2 ** ((midi - 69) / 12) * 2 ** (cents / 1200)
    level = on * 10 ** ((0.8 * slow(r, 1.5, n) + 0.5 * vib) / 20)
    fr, db, bw = (np.array(v, float) for v in VOWEL[kind])
    size = r.uniform(0.94, 1.06)
    # a closed first formant follows the fundamental of high notes (singers open the jaw)
    fr = fr * size
    fr[0] = max(fr[0], 1.02 * 440 * 2 ** ((midi - 69) / 12))
    fm = [f * (1 + 0.012 * slow(r, 0.7, n)) for f in fr]
    amp = 10 ** (np.maximum(db, -22) / 20)
    T = np.arange(N) / SR
    f0a = np.interp(T, t, f0); phase = 2 * np.pi * np.cumsum(f0a) / SR
    top = int(min(10500 / f0.max(), 100))

    def formant_gain(f):
        g = 0.012 * np.ones_like(f)
        for a, c, b in zip(amp, fm, bw * r_bw):
            g = g + a / np.sqrt(1 + ((f - c) / (0.5 * b)) ** 2) 
        return g
    r_bw = r.uniform(1.0, 1.5)
    tilt = r.uniform(0.7, 0.95)
    y = np.zeros(N)
    for h in range(1, top + 1):
        g = formant_gain(h * f0) * h ** -tilt * np.sqrt(level)  # louder = brighter below
        g = g * level ** (0.5 + 0.15 * min(1.0, h / 12))
        y += np.interp(T, t, g) * np.sin(h * phase + r.uniform(0, 6.28))
    # breath: noise through the same formants, stronger while the folds are open
    air = r.normal(0, 1, N)
    noise = np.zeros(N)
    for a, f, b in zip(amp, fr, bw):
        w, R_ = 2 * np.pi * f / SR, np.exp(-np.pi * 3 * b / SR)
        noise += a * lfilter([1 - R_], [1, -2 * R_ * np.cos(w), R_ * R_], air)
    noise *= np.interp(T, t, level) * (0.6 + 0.4 * np.sin(phase))
    y /= np.sqrt(np.mean(y ** 2)) + 1e-12
    noise /= np.sqrt(np.mean(noise ** 2)) + 1e-12
    return y + r.uniform(0.02, 0.05) * noise


def choir(k):
    r = rng_for('choir', k)
    men, women = (k if k <= 64 else k - 12), (k if k >= 56 else k + 12)
    mix = np.zeros(N)
    for i in range(4): mix += singer(r, 'bass' if i < 2 else 'tenor', men) * r.uniform(0.8, 1.1)
    for i in range(4): mix += singer(r, 'alto' if i < 2 else 'soprano', women) * r.uniform(0.7, 1.0)
    # the studio they stand in: a short, dull room
    n = int(0.45 * SR); ir = r.normal(0, 1, n) * np.exp(-np.arange(n) / (0.085 * SR))
    ir = sosfilt(butter(1, [200, 3500], 'bandpass', fs=SR, output='sos'), ir); ir[:int(0.006 * SR)] = 0
    ir /= np.sqrt(np.sum(ir ** 2))
    return mix + 0.42 * fftconvolve(mix, ir)[:N], ['synthesised, men %d women %d' % (men, women)]


TAPES = ['3 Violins', 'String Section', 'Cello', 'Flute', '8 Voice Choir', 'Brass', 'French Horn', 'Tenor Sax',
         'Clarinet', 'Oboe', 'Church Organ', 'Vibraphone']
LEVEL = 0.1  # RMS of a note: the operating level of the tape (see dsp/Tape.h)


def build(lib, tape):
    hp = butter(2, 55, 'highpass', fs=SR, output='sos')
    lp = butter(2, 12500, 'lowpass', fs=SR, output='sos')
    out = np.zeros(N * KEYS)
    for i in range(KEYS):
        k = FIRST + i
        x, log = choir(k) if tape == '8 Voice Choir' else played(lib, tape, k)
        x = sosfilt(lp, sosfilt(hp, x))
        x *= LEVEL / (np.sqrt(np.mean(x[:int(0.8 * SR)] ** 2)) if tape == 'Vibraphone' else loudness(x))
        x *= 10 ** (rng_for(tape, k, 'lvl').normal(0, 0.5) / 20)  # no two takes at the same level
        n = int(0.25 * SR); x[-n:] *= np.cos(np.linspace(0, np.pi / 2, n)) ** 2
        pk = np.abs(x).max()
        if pk > 0.95: x *= 0.95 / pk
        out[i * N:(i + 1) * N] = x
        print('%-15s key %d peak %.2f rms %.3f  %s' % (tape, k, pk, np.sqrt(np.mean(x ** 2)), ' + '.join(log)), flush=True)
    os.makedirs(OUT, exist_ok=True)
    with tempfile.NamedTemporaryFile(suffix='.f32') as t:
        out.astype('<f4').tofile(t.name)
        subprocess.run(['ffmpeg', '-v', 'error', '-y', '-f', 'f32le', '-ar', str(SR), '-ac', '1', '-i', t.name,
                        '-c:a', 'libvorbis', '-q:a', '6', '-map_metadata', '-1',
                        os.path.join(OUT, '%02d %s.ogg' % (TAPES.index(tape) + 1, tape))], check=True)


if __name__ == '__main__':
    lib = Library(sys.argv[1])
    for tape in (sys.argv[2:] or TAPES): build(lib, tape)
