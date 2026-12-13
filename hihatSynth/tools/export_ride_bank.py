"""Build the embedded stereo additive bank from the Istanbul bow recording."""
import argparse
import struct
from math import gcd
from pathlib import Path

import numpy as np
from scipy.io import wavfile
from scipy.signal import find_peaks, resample_poly


def layer(audio, size):
    hop = size // 4
    padded = np.pad(audio, ((size-hop, size), (0, 0)))
    window = np.hanning(size+1)[:-1]
    frames = np.asarray([np.fft.rfft(padded[i:i+size] * window[:, None], axis=0)
                         for i in range(0, len(audio)+size-hop, hop)])
    # Keep neighbouring bins of each measured resonance phase-locked when moved.
    power = np.sum(abs(frames)**2, axis=(0, 2))
    peaks = find_peaks(power)[0]
    valleys = [p + np.argmin(power[p:q]) for p, q in zip(peaks, peaks[1:])]
    # Bin ownership is contiguous, including the low and high spectrum edges.
    bands = bytearray()
    for peak, end in zip(peaks, valleys+[len(power)-1]):
        left, mid, right = np.log(np.maximum(power[peak-1:peak+2], 1e-30))
        frequency = (peak + .5*(left-right)/(left-2*mid+right)) * 48000/size
        bands.extend(struct.pack('<If', end+1, frequency))
    coeff = np.stack((frames.real, frames.imag), axis=-1)
    scale = np.maximum(np.max(abs(coeff), axis=(1, 2, 3))/32767, 1e-15)
    packed = np.rint(coeff/scale[:, None, None, None]).astype('<i2')
    return (struct.pack('<III', size, len(frames), len(peaks)) + bands
            + scale.astype('<f4').tobytes() + packed.tobytes())


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('source', type=Path)
    cli.add_argument('bank', type=Path)
    args = cli.parse_args()
    sr, pcm = wavfile.read(args.source)
    if pcm.dtype != np.int16 or pcm.ndim != 2 or pcm.shape[1] != 2:
        cli.error('Expected a stereo 16-bit PCM recording.')
    divisor = gcd(sr, 48000)
    audio = resample_poly(pcm.astype(float)/32768, 48000//divisor, sr//divisor, axis=0)
    # Complementary smooth crossfade from transient to high-resolution ringing.
    x = np.clip((np.arange(len(audio))/48000-.065)/.08, 0, 1)
    body = (x*x*(3-2*x))[:, None]
    split = int(.145*48000)+1
    args.bank.write_bytes(struct.pack('<I', len(audio))
                          + layer((audio*(1-body))[:split], 512) + layer(audio*body, 4096))
