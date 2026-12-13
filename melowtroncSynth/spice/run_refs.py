#!/usr/bin/env python3
"""ngspice references of the Mellotron 400 electronics (see m400.inc).
Writes spice/ref/*.txt and prints the figures quoted in docs/01-machine.md.
usage: python3 run_refs.py <scratch folder>"""
import os, shutil, subprocess, sys
import numpy as np

here = os.path.dirname(os.path.abspath(__file__))
ref = os.path.join(here, 'ref')
tmp = sys.argv[1]
os.makedirs(tmp, exist_ok=True)
os.makedirs(ref, exist_ok=True)
shutil.copy(os.path.join(here, 'm400.inc'), tmp)


def run(name, deck):
    p = os.path.join(tmp, name + '.cir')
    open(p, 'w').write('M400 ' + name + '\n.include m400.inc\n' + deck + '\n.end\n')
    r = subprocess.run(['ngspice', '-b', p], cwd=tmp, capture_output=True, text=True)
    out = r.stdout + r.stderr
    if 'stepping failed' in out or 'aborted' in out:
        print(out)
        sys.exit(name)
    return out


def load(name):
    return np.genfromtxt(os.path.join(tmp, name), skip_header=1)


HEAD = '''Vcc vcc 0 30
Vh h 0 DC 0 AC 1
Lh h hi 105m
Rh hi pin 350
Xp pin pout vcc preamp
Xv pout lin voltone vol={vol} tone={tone}
Xl lin out vcc lineamp
Rl out 0 5k
'''
CTL = '.control\nset wr_singlescale\nset wr_vecnames\n%s\n.endc'

print('operating point')
out = run('op', HEAD.format(vol=1, tone=25000) + CTL % (
    'op\nprint v(xp.o) v(xp.v1) v(xp.c1) v(xp.c2) v(xp.e3) v(xp.e1) v(xl.mid) v(xl.b1) v(xl.e1) v(xl.c1) v(xl.d1)'))
print('\n'.join(l for l in out.splitlines() if l.startswith(('v(', 'xp', 'xl'))))

# --- frequency responses: head emf -> preamp out, line amp out -------------
for tone in (25000, 2000, 500, 80, 1):
    run('ac', HEAD.format(vol=1, tone=tone) + CTL % 'ac dec 20 10 40k\nwrdata ac.txt vdb(pout) vdb(lin) vdb(out)')
    d = load('ac.txt')
    np.savetxt(os.path.join(ref, f'ac_{tone}.txt'), d, fmt='%.6g', header='f pre lin out (dB, per volt of head emf)')
    print('tone %6d pre/out ' % tone + ' '.join(
        '%d:%.1f/%.1f' % (f, np.interp(f, d[:, 0], d[:, 1]), np.interp(f, d[:, 0], d[:, 3]))
        for f in (20, 50, 100, 400, 1000, 3000, 5000, 10000, 15000)))


# --- pre-amplifier at very low frequency: the loop that holds the DC point ---
run('lf', '''Vcc vcc 0 30
Vi i 0 DC 0 AC 1
X i o vcc preamp
Cl o z 470n
Rl z 0 10k
''' + CTL % 'ac dec 20 0.05 1k\nwrdata lf.txt vdb(x.o) vp(x.o) vdb(x.e3) vdb(x.b1) vdb(x.v1)')
d = load('lf.txt')
np.savetxt(os.path.join(ref, 'preamp_lf.txt'), d, fmt='%.6g', header='f o(dB) o(rad) e3(dB) b1(dB) v1(dB)')
print('preamp LF ' + ' '.join('%.2g:%.1f' % (f, np.interp(f, d[:, 0], d[:, 1])) for f in (0.1, 0.3, 1, 2, 3, 5, 7, 10, 15, 20, 30, 50, 100)))

# --- large signal: 1 kHz sine, each amplifier on its own -------------------
def sweep(tag, deck, node, amps):
    rows = []
    for a in amps:
        run('tr', deck.format(a=a) + CTL % f'tran 1u 1.02 1 1u\nwrdata tr.txt v({node})')
        d = load('tr.txt')
        tt = 1.0 + np.arange(20000) / 1e6
        y = np.interp(tt, d[:, 0], d[:, 1])
        s = np.fft.rfft(y) / len(y) * 2
        h = np.abs(s[20 * np.arange(1, 6)])
        rows.append([a, h[0], h[1] / h[0], h[2] / h[0], h[3] / h[0], y.max(), y.min(), y.mean()])
        print(tag, 'in %.5g  H1 %.4f V  H2 %.4f%% H3 %.4f%% H4 %.4f%%  max %.2f min %.2f' % (
            a, h[0], *(100 * h[1:4] / h[0]), y.max(), y.min()))
    np.savetxt(os.path.join(ref, tag + '.txt'), rows, fmt='%.6g', header='in H1 H2/H1 H3/H1 H4/H1 max min dc')


# load: the 470 nF and the 10 k volume pot
PRE = 'Vcc vcc 0 30\n{src}\nX i o vcc preamp\nCl o z 470n\nRl z 0 10k\n'
LIN = 'Vcc vcc 0 30\n{src}\nR i n 120.56k\nX n o vcc lineamp\nRl o 0 5k\n'
SIN = 'Vi i 0 SIN(0 %s 1000)'
sweep('preamp_1k', PRE.replace('{src}', SIN % '{a}'), 'o', (1e-3, 3e-3, 5e-3, 7e-3, 9e-3, 12e-3, 16e-3, 25e-3))
sweep('lineamp_1k', LIN.replace('{src}', SIN % '{a}'), 'o', (0.1, 0.3, 1, 2, 3, 3.5, 4, 5, 7))

# --- transfer curves (first period of a large sine: rest state) ------------
for tag, deck, a, f in (('preamp_curve', PRE, '40m', 1000), ('lineamp_curve', LIN, '8', 1000)):
    run('cv', deck.replace('{src}', f'Vi i 0 SIN(0 {a} {f})') + CTL % 'tran 1u 1m 0 1u\nwrdata cv.txt v(i) v(o)')
    np.savetxt(os.path.join(ref, tag + '.txt'), load('cv.txt')[::2], fmt='%.6g', header='t in out')

# --- memory of the preamp: 0.3 s far into clipping, then a small tone ------
run('bu', PRE.replace('{src}', 'V2 i j SIN(0 1m 1000)\nB1 j 0 V=(time>0.5 && time<0.8) ? 25m*sin(6283.185*time) : 0')
    + CTL % 'tran 10u 2.5 0.4 10u\nwrdata bu.txt v(o) v(x.o) v(x.v1) v(x.e3) v(x.b1)')
d = load('bu.txt')
np.savetxt(os.path.join(ref, 'preamp_burst.txt'), d[::13, :2], fmt='%.6g', header='t out')
for t in (0.45, 0.6, 0.79, 0.81, 0.85, 0.9, 1.0, 1.3, 1.6, 2.0, 2.4):
    m = (d[:, 0] > t - 0.005) & (d[:, 0] < t + 0.005)
    print('preamp_burst t %.2f out mean %.3f rms %.3f  V(o) %.3f v1 %.3f e3 %.4f b1 %.5f' % (
        t, d[m, 1].mean(), d[m, 1].std(), *(d[m, k].mean() for k in (2, 3, 4, 5))))
