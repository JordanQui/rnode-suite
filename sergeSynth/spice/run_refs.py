#!/usr/bin/env python3
"""ngspice references of the Serge circuits modelled in src/dsp.

Each deck is our own transcription (topology + values) of the drawing named in
docs/01-recherche.md. Results are written as small text tables in spice/ref/ and
read by tools/validate.cpp.   usage: run_refs.py [name ...]
"""
import os, subprocess, sys, tempfile
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
REF = os.path.join(HERE, "ref")

LIB = """
.model QN3904 NPN(Is=6.734f Xti=3 Eg=1.11 Vaf=74.03 Bf=416.4 Ne=1.259 Ise=6.734f Ikf=66.78m Br=.7371 Rc=1 Cjc=3.638p Cje=4.493p Tr=239.5n Tf=301.2p Rb=10)
.model QP3906 PNP(Is=1.41f Xti=3 Eg=1.11 Vaf=18.7 Bf=180.7 Ne=1.5 Ise=0 Ikf=80m Br=4.977 Rc=2.5 Cjc=9.728p Cje=8.063p Tr=33.42n Tf=179.3p Rb=10)
.model D4148 D(Is=2.52n N=1.752 Rs=.568 Cjo=4p Tt=20n M=.4)
.model DZ56 D(Is=1e-14 N=1 BV=5.6 IBV=5m Rs=10)
.model DZ43 D(Is=1e-14 N=1 BV=4.3 IBV=5m Rs=30)
* JFET-input op-amp (TL072 / LF353 class) on +-12 V: gm into a Miller node, 13 V/us, 3 MHz, +-10.5 V
.subckt OPJ p n o
B1 0 x I=2.6e-4*tanh((V(p)-V(n))*3.77e-4/2.6e-4)
C1 x 0 20p
R1 x 0 5.3e8
D1 x c DL
D2 d x DL
Vc c 0 10.0
Vd d 0 -10.0
B2 oi 0 V=V(x)
Ro oi o 60
.model DL D(Is=1e-12 N=1)
.ends
* LM3900 / MC3401 Norton amplifier: diode + input mirrored on the - input, the
* base current of the gain transistor discharges the compensation capacitor
* (slew +0.5 V/us, -20 V/us), output 0.1 V .. Vcc - 1 V
.subckt NOR p n o vp vn
Dp p a DN
Vs a vn 0
F1 n vn Vs 1
Dn n b DN
Vb b vn 0
.model DN D(Is=2e-15 N=1)
B1 vn x I=1.5u-60u*tanh(I(Vb)*50/60u)
C1 x vn 3p
R1 x vn 100meg
D1 x c DL
D2 d x DL
Ec c vn vp vn 1
Vdc c c2 1.5
D3 c2 c2 DL
Vd d vn 0.6
B2 oi vn V=min(V(x,vn),V(vp,vn)-1)
Ro oi o 100
.model DL D(Is=1e-12 N=1)
.ends
"""


def run(deck, vecs, title="x"):
    """transient / dc / ac deck -> array, first column is the sweep"""
    with tempfile.TemporaryDirectory() as d:
        out = os.path.join(d, "o.txt")
        ctl = f"\n.control\nset noaskquit\nset wr_singlescale\nset numdgt=8\nrun\nwrdata {out} {' '.join(vecs)}\nquit 0\n.endc\n.end\n"
        f = os.path.join(d, "d.cir")
        open(f, "w").write(f"* {title}\n" + LIB + deck + ctl)
        r = subprocess.run(["ngspice", "-b", f], capture_output=True, text=True)
        if not os.path.exists(out):
            print(r.stdout[-3000:], r.stderr[-3000:])
            raise SystemExit("ngspice failed: " + title)
        return np.loadtxt(out)


def save(name, arr, header):
    os.makedirs(REF, exist_ok=True)
    np.savetxt(os.path.join(REF, name + ".txt"), arr, fmt="%.7g", header=header)
    print(f"{name}: {arr.shape}")


def resample(a, t):
    return np.column_stack([t] + [np.interp(t, a[:, 0], a[:, k]) for k in range(1, a.shape[1])])


# ------------------------------------------------------------------- 114 DSG
def dusg_core(vrise, vfall, vin="0", voct="0", attack_ctl="0", cvamp="0"):
    """integrator + two differential pairs + error amplifier. The latch is an
    ideal control voltage (attack_ctl > 1: attack), the rest is the drawing."""
    return f"""
Vp vp 0 12
Vn vn 0 -12
Vin in 0 {vin}
Vat at 0 {attack_ctl}
Vkr kr 0 {vrise}
Vkf kf 0 {vfall}
Voct oct 0 {voct}
Vcv cv 0 {cvamp}
Rkr kr rb 82k
Rkf kf fb 82k
Rcr cv rb 80k
Rcf cv fb 80k
Rrg rb 0 2.2k
Rfg fb 0 2.2k
Ro1 oct eb 82k
Ro2 eb 0 1.5k
* error amplifier: 100k in, 47p + 10M feedback
Rin in em 100k
Cf em e1 47p
Rf e1 eo 10meg
Xe ep em eo OPJ
Rt eo t 8.2k
Q1 0 rb t QN3904
Q2 s eb t QN3904
Q3 s fb t QP3906
Q4 0 eb t QP3906
Ci s o 22n
Xi 0 s o OPJ
* attack switch: 220k from the output, diode to the 220k / -12 V divider
Rfb o ep 220k
Da ep k D4148
Rk k vn 220k
Bsw x 0 V=V(at)>1 ? -12 : 11.8
Dsw x k D4148
"""


def dusg():
    rows = []
    # rise and fall times 0.5 V -> 4.5 V against the knob voltage
    for v in (0, 1, 2, 3, 4, 5, 6, 8, 10):
        est = 5 * 22e-9 / (1.2e-3 / (1 + np.exp(v * 2142.0 / 84142 / 0.02586)))
        T = 2.2 * est + 2e-4
        deck = dusg_core(v, v, attack_ctl=f"PWL(0 0 {T/50:g} 0 {T/50+1e-7:g} 5 {T/2:g} 5 {T/2+1e-7:g} 0)") + f".tran {T/4000:g} {3*T:g} 0 {T/4000:g}\n"
        a = run(deck, ["v(o)"], "dusg rise")
        t, y = a[:, 0], a[:, 1]
        # rise: up to the first crossing of 5 V (the integrator then reaches its rail)
        k = int(np.argmax(y > 5.0)) + 1
        tr = np.interp(4.0, y[:k], t[:k]) - np.interp(1.0, y[:k], t[:k])
        # fall: from the first sample under 4 V after the attack, to 1 V
        dn = np.where((t > T / 2) & (y < 4.0))[0][0]
        k1 = dn + int(np.argmax(y[dn:] < 1.0))
        tf = (np.interp(-1.0, -y[dn - 1:k1 + 1], t[dn - 1:k1 + 1]) - np.interp(-4.0, -y[dn - 1:k1 + 1], t[dn - 1:k1 + 1])) / 3.0
        rows.append((v, 3.0 / tr, 1.0 / tf))
    save("dusg_rates", np.array(rows), "knob V, rise V/s, fall V/s")
    # slew follower: 0.5 V and 4 V steps and a 1 kHz sine, moderate rates
    out = []
    deck = dusg_core(2, 3, vin="PULSE(0 4 1m 1u 1u 8m 20m)") + ".tran 2u 20m 0 4u\n"
    a = run(deck, ["v(o)"], "dusg follow")
    save("dusg_step", resample(a, np.arange(0, 20e-3, 2e-5)), "t, out (rise 2 V, fall 3 V, 4 V pulse)")
    deck = dusg_core(0, 0, vin="SIN(0 3 1k)") + ".tran 1u 4m 0 2u\n"
    a = run(deck, ["v(o)"], "dusg sine")
    save("dusg_sine", resample(a, np.arange(0, 4e-3, 5e-6)), "t, out (knobs 0, 3 V 1 kHz sine)")


# ------------------------------------------------------------------- 113 VCM
def vcm():
    # top: OTA current -> 330k, diode limiter in HI, static
    deck = """
I1 0 m DC 0
X1 0 m o OPJ
R1 m o 330k
Ra o a 10k
Rb a 0 3.3k
D1 a m D4148
D2 m a D4148
.dc I1 -300u 300u 2u
"""
    a = run(deck, ["v(o)"], "vcm top")
    save("vcm_top_hi", a, "I into the summing node, out (HI)")
    # middle: six folding cells behind the 82k stage
    s = "Vi c0 0 DC 0\n"
    for k in range(6):
        i, o = f"c{k}", f"c{k+1}"
        s += f"Ra{k} {i} m{k} 100k\nRf{k} m{k} {o} 100k\nRd{k} {i} p{k} 33k\nDa{k} p{k} 0 D4148\nDb{k} 0 p{k} D4148\nX{k} p{k} m{k} {o} OPJ\n"
    s += "Rg m5 0 10k\n.dc Vi -10.5 10.5 0.02\n"
    a = run(s, ["v(c1)", "v(c3)", "v(c6)"], "vcm mid")
    save("vcm_mid", a, "folder input, cell 1, cell 3, out")


def bottom_deck(knob, src):
    d = f"""
Vp vp 0 12
Vn vn 0 -12
Vk k 0 {knob}
Vi i 0 {src}
Rk k cp 220k
Rv 0 cp 100k
Rcf cm vc 150k
Xc cp cm vc vp 0 NOR
"""
    prev = "i"
    for n, (rfb, rvc) in enumerate(((1e6, 220e3), (1.5e6, 330e3), (2.2e6, 470e3))):
        d += f"""
Ri{n} {prev} z{n} 1meg
Cc{n} z{n} n{n} 47n
Dr{n} m{n} n{n} D4148
Rf{n} m{n} s{n} 2.2meg
Cf{n} m{n} s{n} {"30p" if n == 0 else "2p"}
Xa{n} n{n} m{n} s{n} vp 0 NOR
R1{n} x{n} n{n} 10meg
R2{n} x{n} q{n} 10meg
Cq{n} n{n} q{n} 1u
Dx{n} b{n} x{n} D4148
Rb{n} g{n} b{n} {rfb:g}
Rm{n} g{n} vn 820k
Rv{n} vc g{n} {rvc:g}
Xb{n} q{n} g{n} b{n} vp 0 NOR
"""
        prev = f"s{n}"
    return d


def vcmbot():
    for knob in (0, 3, 5, 7, 9, 12):
        a = run(bottom_deck(knob, "SIN(0 3 200)") + ".tran 10u 1.5 1.46 10u\n", ["v(s0)", "v(s1)", "v(s2)", "v(b0)", "v(b1)", "v(b2)", "v(vc)"], "vcm bottom")
        save(f"vcm_bot_{knob}", resample(a, np.arange(1.46, 1.5, 2e-5)), "t, stage 1..3 out, bias amps 1..3, vc amp")


# -------------------------------------------------------------------- 202 EQ
BANDS = [("m", 39e3, 91e3, 510e3, 47e-9, 47e3), ("m", 51e3, 30e3, 680e3, 22e-9, 47e3), ("m", 62e3, 36e3, 820e3, 10e-9, 47e3),
         ("m", 68e3, 43e3, 910e3, 4.7e-9, 47e3), ("m", 36e3, 22e3, 510e3, 4.7e-9, 47e3), ("m", 43e3, 24e3, 560e3, 2.2e-9, 47e3),
         ("m", 47e3, 27e3, 620e3, 1e-9, 47e3), ("i", 82e3, 16.5e3, 10e3, 680e-12, 33e3), ("i", 130e3, 16.5e3, 10e3, 220e-12, 33e3),
         ("i", 68e3, 15.4e3, 10e3, 220e-12, 22e3)]


def eq_deck(a):
    s = "Vi e 0 DC 0 AC 1\n"
    for k, (typ, r1, r2, r3, c, rs) in enumerate(BANDS):
        x = min(max(a[k], 1e-4), 1 - 1e-4)
        s += f"Rp{k}a e w{k} {50e3*(1-x)+1:g}\nRp{k}b w{k} j {50e3*x+1:g}\n"
        if typ == "m":
            s += f"R1{k} w{k} n{k} {r1:g}\nRg{k} n{k} 0 {r2:g}\nCa{k} n{k} b{k} {c:g}\nCb{k} n{k} v{k} {c:g}\nRf{k} v{k} b{k} {r3:g}\nX{k} 0 v{k} b{k} OPJ\n"
        else:  # current inversion band-pass, output taken on the + input (A. Lanterman)
            s += f"Cs{k} w{k} q{k} {c:g}\nRs{k} q{k} v{k} {r1:g}\nRa{k} v{k} h{k} {r2:g}\nRb{k} h{k} p{k} {r3:g}\nCp{k} p{k} 0 {c:g}\nRp{k} p{k} 0 {r1:g}\nX{k} p{k} v{k} h{k} OPJ\nE{k} b{k} 0 p{k} 0 1\n"
        bus = "d" if k % 2 == 0 else "u"
        s += f"Rs_{k} b{k} s{bus} {rs:g}\n"
    for b in "ud":
        s += f"Cc{b} s{b} i{b} 4.7u\nRc{b} i{b} c{b} 47k\nXc{b} 0 i{b} c{b} OPJ\nRm{b} c{b} mm 47k\n"
    s += "Rj mm j 47k\nCj mm j 47p\nXj 0 mm j OPJ\nRo j mo 4.7k\nRo2 mo o 4.7k\nCo mo o 47p\nXo 0 mo o OPJ\n.ac dec 60 10 30k\n"
    return s


def reseq():
    sets = {"flat": [.5] * 10, "reso": [1, .5, .5, .5, 1, .5, .5, .5, .5, .5], "comb": [.8, .2] * 5, "high": [.5] * 7 + [1, .9, 1]}
    for n, a in sets.items():
        r = run(eq_deck(a), ["vdb(o)", "vdb(cu)", "vdb(cd)"], "eq " + n)
        save("eq_" + n, r, "Hz, out dB, comb up dB, comb down dB")


# ----------------------------------------------------- 107A gain cell (VCFQ, VCA)
CELL = """
* log / antilog gain cell, values of the 107A VC FM section. in: current node m; out: current node s
.subckt CELL m s cv vp vn
X1 0 m lo OPJ
Cl m lo 80p
R17 lo et 22k
R18 lo eb 22k
R16 vp et 680k
R23 eb vn 470k
D1 eb et D4148
Q6 m cv et QP3906
Q7 s 0 et QP3906
Q8 m 0 eb QN3904
Q9 s cv eb QN3904
.ends
"""


def cell():
    rows = []
    deck0 = CELL + "Vp vp 0 12\nVn vn 0 -12\nVcv cv 0 {cv}\nVi i 0 DC 0\nRi i m 47k\nX1 m s cv vp vn CELL\nRo s o 47k\nXo 0 s o OPJ\n.dc Vi -10 10 .1\n"
    out = None
    for cv in (0, -0.018, -0.06, -0.12, -0.18):
        a = run(deck0.replace("{cv}", str(cv)), ["v(o)"], "cell")
        out = a if out is None else np.column_stack([out, a[:, 1]])
    save("cell_dc", out, "Vin (47k), Vout (47k) at CV 0, -18, -60, -120, -180 mV")


def vcfq():
    """ping response: summer, two cell integrators (220p), damping cell."""
    rows = []
    for name, fcv, qcv in (("a", -0.072, -0.06), ("b", -0.108, -0.11), ("c", -0.072, -0.25), ("d", -0.036, -0.25)):
        deck = CELL + f"""
Vp vp 0 12
Vn vn 0 -12
Vf f 0 {fcv}
Vq q 0 {qcv}
Vt t 0 PULSE(0 1 0.1m 1u 1u 50u 1)
Rt t hs 100k
Rq b qm 100k
Xq qm qs q vp vn CELL
Rqf qs n 100k
Xqo 0 qs n OPJ
Rn n hs 100k
Rl l hs 100k
Rh hs h 100k
Xh 0 hs h OPJ
Ra h am 47k
Ca h am 22p
X1 am as f vp vn CELL
C1 as b 220p
Xb 0 as b OPJ
Rb b bm 47k
Cb b bm 22p
X2 bm bs f vp vn CELL
C2 bs l 220p
Xl 0 bs l OPJ
.ic v(b)=0 v(l)=0
.tran .5u 20m 0 1u
"""
        a = run(deck, ["v(b)", "v(l)", "v(h)"], "vcfq")
        save("vcfq_" + name, resample(a, np.arange(0, 20e-3, 1e-5)), f"t, bp, lp, hp; f cv {fcv}, q cv {qcv}")


# --------------------------------------------------------------------- NTO
def nto():
    # diode minimum of saw and 2 Ref - saw (47k pull-up), then the OTA sine shaper (formula)
    deck = """
Vs s 0 DC 0
Bi i 0 V=8.12-V(s)
Vp vp 0 12
Vn vn 0 -12
R18 vp m 47k
D3 m s D4148
D1 m i D4148
D2 m t D4148
R7 t vn 470k
.dc Vs 0 8.12 0.02
"""
    save("nto_tri", run(deck, ["v(t)"], "nto tri"), "core ramp V, triangle V")


ALL = dict(dusg=dusg, vcm=vcm, vcmbot=vcmbot, reseq=reseq, cell=cell, vcfq=vcfq, nto=nto)
if __name__ == "__main__":
    for n in (sys.argv[1:] or ALL):
        ALL[n]()
