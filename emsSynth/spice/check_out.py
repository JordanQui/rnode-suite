#!/usr/bin/env python3
"""check_out.py <out_check binary> [decimation]
Overload of the output channel: ngspice (outamp.cir) against the engine.
Sines at three levels, then a 50 ms burst at 4 V over a quiet tone: harmonics,
waveform error, recovery after the burst.
"""
import os, subprocess, sys, tempfile
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ngs

FS = 192000


def reference(tag, level, source, T):
    path = ngs.wrfile(tag)
    ngs.run("outamp", f"{source}\n.options method=gear reltol=1e-4 interp", {"pl": level / 10, "pflt": 0.5, "spk": 0},
            f"set wr_singlescale\ntran 5u {T} 0 5u\nwrdata {path} v(pb17) v(out)", tag=tag)
    d = np.loadtxt(path); os.remove(path)
    t = np.arange(0, T, 1 / FS)
    return np.interp(t, d[:, 0], d[:, 1]), np.interp(t, d[:, 0], d[:, 2])


def engine(tool, level, dec, x):
    with tempfile.TemporaryDirectory() as d:
        a, b = os.path.join(d, "in"), os.path.join(d, "out")
        x.tofile(a)
        subprocess.run([tool, str(level), str(dec), a, b], check=True)
        return np.fromfile(b)


def harmonics(y, fs, f):
    n = int(fs / f * 10)
    X = np.abs(np.fft.rfft(y[-n:])) / n * 2 + 1e-9
    h = 20 * np.log10(X[[10, 20, 30]])
    return f"H1 {h[0]:5.1f} H2 {h[1]-h[0]:6.1f} H3 {h[2]-h[0]:6.1f}"


def main():
    tool, dec = sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 2
    for level in (5, 8, 10):
        for a in (0.3, 1, 3):
            for f in (100, 1000):
                x, ref = reference("co", level, f"Vin pb17 0 SIN(0 {a} {f})", 0.4)
                y, ref = engine(tool, level, dec, x), ref[::dec]
                n = len(ref) // 3
                err = 20 * np.log10(np.sqrt(np.mean((y - ref)[n:] ** 2)) / np.std(ref[n:]))
                print(f"level {level:2d} {a:3} V {f:4d} Hz  ngspice {harmonics(ref, FS/dec, f)}  engine {harmonics(y, FS/dec, f)}  error {err:6.1f} dB", flush=True)
    for level in (7, 10):
        x, ref = reference("cb", level, "B1 pb17 0 V = (time>0.2 && time<0.25 ? 4 : 0.1)*sin(2*pi*200*time)", 0.45)
        y, ref = engine(tool, level, dec, x), ref[::dec]
        t = np.arange(len(ref)) * dec / FS
        print(f"level {level}: after a burst, peak to peak ngspice / engine (V)")
        for s in np.arange(0.25, 0.32, 0.01):
            m = (t >= s) & (t < s + 0.01)
            print(f"   +{1000*(s-0.25):2.0f} ms  {np.ptp(ref[m]):5.2f} / {np.ptp(y[m]):5.2f}")


if __name__ == "__main__":
    main()
