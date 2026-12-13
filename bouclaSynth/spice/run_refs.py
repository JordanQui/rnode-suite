#!/usr/bin/env python3
"""
Reference simulations (ngspice) for the Boucla circuit models.

Every netlist below is transcribed from the Buchla & Associates drawings
(292C: B2920C 9/25/77; 259a: B2590-3A rev 11/78) and uses exactly the same
component laws as the C++ models (src/dsp/Components.h): same LED law
(Najnudel et al. DAFx-23), same zener/diode parameters, same op-amp
saturation. SPICE therefore checks the *network algebra and the numerical
solvers* of the C++ code; it cannot check the component laws themselves
(those are checked against datasheets in tools/validate.cpp).

Usage:  python3 spice/run_refs.py          (needs ngspice in PATH)
Output: spice/ref/*.csv
"""
import os, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
REF = os.path.join(HERE, "ref")
os.makedirs(REF, exist_ok=True)

# ---------------------------------------------------------------------------
# Shared component laws (keep in sync with src/dsp/Components.h)
LED = dict(Is=5.65e-3, Vt=1.52, Vs=23.16e-3)        # Najnudel DAFx-23, VTL5C3/2
TL082 = dict(A=2e5, Vsat=13.93, Rout=320.0)           # TI TL082 datasheet (see docs)
CA3160 = dict(A=3.2e5, Vrail=6.0, Rout=250.0)         # Intersil FN976 (see docs)
# 1N5228B 3.9 V zener: breakdown V = BV - nz*ln(I/IBV) - Rs*(IBV-I)
ZEN = dict(Is=1e-14, N=1.0, BV=3.9, IBV=20e-3, Nz=0.15, Rs=15.0)
# 1N457 / 1N4148-class small signal diode (bridge in the 259 timbre output)
DIO = dict(Is=2.52e-9, N=1.752, Rs=0.568)


def run(netlist, name):
    with tempfile.TemporaryDirectory() as td:
        cir = os.path.join(td, name + ".cir")
        with open(cir, "w") as f:
            f.write(netlist)
        r = subprocess.run(["ngspice", "-b", cir], cwd=td, capture_output=True, text=True)
        if r.returncode != 0:
            print(r.stdout[-3000:], r.stderr[-3000:])
            sys.exit(f"ngspice failed on {name}")
        out = {}
        for fn in os.listdir(td):
            if fn.endswith(".data"):
                out[fn] = open(os.path.join(td, fn)).read()
        return out


def led_bsource(n_a, n_k, label):
    # current from anode to cathode, softplus law (passive, smooth)
    return (f"B{label} {n_a} {n_k} I = {LED['Is']}*(ln(1+exp((V({n_a},{n_k})-{LED['Vt']})/{LED['Vs']}))"
            f" - ln(1+exp(-{LED['Vt']}/{LED['Vs']})))\n")


def zener_bsource(n_c, n_a, label):
    # current from cathode to anode (reverse/breakdown) minus forward current
    # forward: Is*(exp(Va-Vc)/(N Vt)) - 1)   breakdown: IBV*exp((Vca - BV)/Nz) with series Rs
    # The breakdown branch with series resistance is solved in C++ by Newton; in SPICE we
    # write it as a diode with ideal exponential + explicit series resistor node.
    return (f"Rzs{label} {n_c} zx{label} {ZEN['Rs']}\n"
            f"Bzb{label} zx{label} {n_a} I = {ZEN['IBV']}*exp((V(zx{label},{n_a})-{ZEN['BV']})/{ZEN['Nz']})"
            f" - {ZEN['IBV']}*exp((-{ZEN['BV']})/{ZEN['Nz']})\n"
            f"Bzf{label} {n_a} {n_c} I = {ZEN['Is']}*(exp(min(V({n_a},{n_c}),1.2)/({ZEN['N']}*0.025852))-1)\n")


def opamp_tl082(np_, nn, no, label):
    # ideal gain, tanh saturation of the internal node, output resistance
    return (f"B{label} oi{label} 0 V = {TL082['Vsat']}*tanh({TL082['A']}*(V({np_})-V({nn}))/{TL082['Vsat']})\n"
            f"Ro{label} oi{label} {no} {TL082['Rout']}\n")


# ---------------------------------------------------------------------------
# 1) 292C control path: Vcv -> LED current (DC sweep), three offset settings
def lpg_control():
    rows = []
    for off in (0.0, 0.5, 1.0):
        # offset pot 10k between +15 and 0, wiper position off -> Thevenin
        Vw = 15.0 * off
        Rw = 10e3 * off * (1 - off)
        net = f"""* 292C control path, offset={off}
Vcv cv 0 0
Vp15 p15 0 15
Voff wip 0 {Vw}
Rw wip w2 {max(Rw,1e-3)}
R2 w2 s 150k
R6 cv s 100k
R5 cv c2 470k
C2 c2 s 2n
R7 pin 0 10k
{opamp_tl082('pin','s','o9','op9')}
R11 o9 kled 470
Vmeas kled kled2 0
{led_bsource('kk','kled2','led')}
R9 kk tr 33k
R8 tr s 10k
R10 kk 0 4.7k
{zener_bsource('0','kk','z1')}
.options gmin=1e-15 abstol=1e-14 reltol=1e-9 itl1=500 itl2=500
.control
dc Vcv -5 15 0.02
wrdata ctrl_{int(off*100)}.data I(Vmeas) V(kk) V(o9)
.endc
.end
"""
        out = run(net, f"ctrl{int(off*100)}")
        data = out[f"ctrl_{int(off*100)}.data"].split("\n")
        for line in data:
            p = line.split()
            if len(p) >= 6:
                rows.append((off, float(p[0]), -float(p[1]), float(p[3]), float(p[5])))
    with open(os.path.join(REF, "lpg292c_control.csv"), "w") as f:
        f.write("offset,vcv,iled,vk,vo9\n")
        for r in rows:
            f.write(",".join(f"{x:.9g}" for x in r) + "\n")
    print("lpg292c_control.csv", len(rows), "points")


# ---------------------------------------------------------------------------
# 2) 292C audio path: AC response for fixed LDR values, three modes
def lpg_audio():
    rows = []
    for mode in ("both", "gate", "lopass"):
        for rf in (2e3, 5e3, 10e3, 30e3, 100e3, 300e3, 1e6, 3e6):
            gain = 2.0 if mode == "gate" else 1.0
            rgate = "Rg p 0 10k" if mode == "gate" else ""
            c4 = "C4 x out 4.7n" if mode == "lopass" else ""
            net = f"""* 292C audio path mode={mode} rf={rf}
Vin in 0 dc 0 ac 1
C3i in i1 1u
R13 i1 0 100k
E7 a7 0 i1 0 {gain}
Rf1 a7 x {rf}
Rf2 x p {rf}
C3 x 0 220p
C5 p 0 910p
R26 p 0 4.7meg
{rgate}
E8 out 0 p 0 1
{c4}
.control
ac dec 40 1 100k
wrdata ac.data vm(out) vp(out)
.endc
.end
"""
            out = run(net, "ac")
            for line in out["ac.data"].split("\n"):
                p = line.split()
                if len(p) >= 4:
                    rows.append((mode, rf, float(p[0]), float(p[1]), float(p[3])))
    with open(os.path.join(REF, "lpg292c_ac.csv"), "w") as f:
        f.write("mode,rf,freq,mag,phase\n")
        for r in rows:
            f.write(f"{r[0]},{r[1]:.6g},{r[2]:.9g},{r[3]:.9g},{r[4]:.9g}\n")
    print("lpg292c_ac.csv", len(rows), "points")


# ---------------------------------------------------------------------------
# 3) 259 timbre (wavefolder) network, static: DC sweep of Vin, C84 and the
#    10 uF coupling capacitor open (DC), limiter included.
CELLS = [  # (R1, R2, R3) per branch, B2590-3A / DAFx-17 table 1
    (10e3, 100e3, 100e3),
    (49.9e3, 100e3, 43.2e3),
    (91e3, 100e3, 56e3),
    (30e3, 100e3, 68e3),
    (68e3, 100e3, 33e3),
]


def ca3160(np_, nn, no, label):
    return (f"B{label} oi{label} 0 V = {CA3160['Vrail']}*tanh({CA3160['A']}*(V({np_})-V({nn}))/{CA3160['Vrail']})\n"
            f"Ro{label} oi{label} {no} {CA3160['Rout']}\n")


def diode(na, nk, label):
    return (f"Rds{label} {na} dx{label} {DIO['Rs']}\n"
            f"Bd{label} dx{label} {nk} I = {DIO['Is']}*(exp(min(V(dx{label},{nk}),1.5)/({DIO['N']}*0.025852))-1)\n")


# Dynamic op-amp macromodel (same equations as OpAmpDyn in src/dsp/Components.h):
#   dw/dt = SR*tanh(wt*vd/SR) - (wt/A)*w ,  w clamped to +-Vrail,  vo = w - Rout*io
CA3160_DYN = dict(fT=1.6e6, SR=3.9e6, A=3.2e5, Vrail=6.0, Rout=250.0)   # with 47 pF extra comp. (estimate, see docs)
TL082_DYN = dict(fT=3.0e6, SR=13e6, A=2e5, Vrail=13.93, Rout=320.0)
TL064_DYN = dict(fT=1.0e6, SR=3.5e6, A=6e3, Vrail=13.5, Rout=300.0)   # TI datasheet typ. (low-power JFET)


def opamp_dyn(np_, nn, no, label, P):
    import math
    C = 1e-9
    wt = 2 * math.pi * P["fT"]
    # the clamp diodes carry ~C*SR when saturated: compensate their drop so the
    # rail is Vrail, as in the C++ (hard clamp)
    vd = 0.05 * 0.025852 * math.log(C * P["SR"] / 1e-14)
    P = dict(P, Vrail=P["Vrail"] - vd)
    return (f"Bg{label} 0 w{label} I = {C*P['SR']}*tanh({wt}*(V({np_})-V({nn}))/{P['SR']})\n"
            f"Cw{label} w{label} 0 {C}\nRl{label} w{label} 0 {P['A']/(wt*C)}\n"
            f"Dh{label} w{label} rh{label} DCL\nVh{label} rh{label} 0 {P['Vrail']}\n"
            f"Dl{label} rl{label} w{label} DCL\nVl{label} rl{label} 0 {-P['Vrail']}\n"
            f"E{label} oi{label} 0 w{label} 0 1\nRo{label} oi{label} {no} {P['Rout']}\n")


def timbre_netlist(analysis, extra="", dynamic=False):
    s = "* 259 timbre circuit\n.model DCL D(Is=1e-14 N=0.05)\n"
    s += "Vin vin 0 0\n"
    cell = (lambda a, b, c, d: opamp_dyn(a, b, c, d, CA3160_DYN)) if dynamic else ca3160
    summ = (lambda a, b, c, d: opamp_dyn(a, b, c, d, TL082_DYN)) if dynamic else opamp_tl082
    for k, (r1, r2, r3) in enumerate(CELLS, 1):
        s += f"R{k}a vin n{k} {r1}\nR{k}b o{k} n{k} {r2}\n" + cell("0", f"n{k}", f"o{k}", f"c{k}")
    # lower summer (IC31B): cells 4,5 and Vin
    s += f"R4c n4 sl {CELLS[3][2]}\nR5c n5 sl {CELLS[4][2]}\nR6c vin sl 240k\nRF1 sl v7 24.9k\n" + summ("0", "sl", "v7", "s7")
    # upper summer (IC31A): cells 1-3 and V7 (through 10uF, shorted in DC)
    s += f"R1c n1 su {CELLS[0][2]}\nR2c n2 su {CELLS[1][2]}\nR3c n3 su {CELLS[2][2]}\n"
    s += "R7 v7 c10 24.9k\nC10 c10 su 10u\nRF2 su vout 1.2meg\nC84 su vout 100p\n" + summ("0", "su", "vout", "so")
    # bridge limiter
    s += diode("su", "bb", "1") + diode("vout", "bb", "2") + diode("aa", "su", "3") + diode("aa", "vout", "4")
    s += zener_bsource("bb", "aa", "z") + "R245A bb p15 1meg\nR245B aa m15 1meg\nC24A bb aa 50n\nVp15 p15 0 15\nVm15 m15 0 -15\n"
    s += extra
    s += ".options gmin=1e-15 abstol=1e-15 reltol=1e-9 itl1=1000 itl2=1000\n.control\n" + analysis + "\n.endc\n.end\n"
    return s


def timbre_dc():
    # DC: 10 uF is open, so V7 does not reach the output (true DC behaviour).
    # For the static waveshaping curve we also need the "AC-coupled" view, so
    # we run the DC sweep twice: once as the circuit is (cap open), once with
    # the cap shorted (what a signal well above 0.64 Hz sees).
    rows = []
    for short in (False, True):
        extra = "Rshort c10 su 1e-3\n" if short else ""
        net = timbre_netlist("dc Vin -10 10 0.005\nwrdata dc.data V(vout) V(n1) V(n2) V(n3) V(n4) V(n5) V(v7)", extra)
        out = run(net, "timbre_dc")
        for line in out["dc.data"].split("\n"):
            p = line.split()
            if len(p) >= 14:
                rows.append((int(short), float(p[0]), *[float(p[i]) for i in (1, 3, 5, 7, 9, 11, 13)]))
    with open(os.path.join(REF, "timbre259_dc.csv"), "w") as f:
        f.write("coupled,vin,vout,v1,v2,v3,v4,v5,v7\n")
        for r in rows:
            f.write(",".join(f"{x:.9g}" for x in r) + "\n")
    print("timbre259_dc.csv", len(rows), "points")


def timbre_tran():
    # 100 Hz and 1 kHz sines, 5 V peak (DAFx-17 fig. 4b), full dynamic circuit
    rows = []
    for f0, amp in ((100.0, 5.0), (1000.0, 5.0), (1000.0, 9.0)):
        T = 1.0 / f0
        # C10 (10 uF) shorted: with R243 it is a 0.25 s high-pass whose start-up
        # transient (gain RF2/R243 = 48 on its charge) would dominate any
        # comparison made a few periods after t = 0. Its own behaviour is
        # validated separately (DC blocking time constant).
        net = timbre_netlist(
            f"tran {T/2000} {12*T} {10*T} {T/4000}\nwrdata tr.data V(vout) V(vin)",
            "Rshort c10 su 1e-3\n", dynamic=True).replace("Vin vin 0 0", f"Vin vin 0 sin(0 {amp} {f0})")
        out = run(net, "timbre_tran")
        for line in out["tr.data"].split("\n"):
            p = line.split()
            if len(p) >= 4:
                rows.append((f0, amp, float(p[0]) - 10 * T, float(p[1]), float(p[3])))
    with open(os.path.join(REF, "timbre259_tran.csv"), "w") as f:
        f.write("f0,amp,t,vout,vin\n")
        for r in rows:
            f.write(",".join(f"{x:.10g}" for x in r) + "\n")
    print("timbre259_tran.csv", len(rows), "points")


# ---------------------------------------------------------------------------
# 5) 281 analogue core: CA3080 integrator + IC1a (gain 47 around the latch
#    level L), fixed OTA bias current, TL064 dynamic macromodels. L = 10 V
#    (attack, then hold at the top), then L = 0 V (decay).
def fg281_core():
    rows = []
    # L steps 10 V -> 0 V at t_sw: attack, hold at the top, decay
    for case, I, T, tsw in (("slow", 100e-6, 0.06, 0.03), ("fast", 1e-3, 0.006, 0.003)):
        L = f"PWL(0 10 {tsw} 10 {tsw + 1e-7} 0)"
        v0 = 0.0
        net = f"""* 281 core {case}
.model DCL D(Is=1e-14 N=0.05)
VL l 0 {L}
{opamp_dyn("l", "n2", "a", "a1", TL064_DYN)}R24 vint n2 10k
R23 a n2 470k
R19 a p2 47k
R18 p2 0 680
Bota 0 o I = {I}*tanh((0 - V(p2))/(2*0.025852))
C1 o vint 0.18u
R26 o m 4.7k
{opamp_dyn("0", "m", "vint", "b1", TL064_DYN)}.ic V(vint)={v0} V(o)=0 V(m)=0 V(wb1)={v0}
.options reltol=1e-7 abstol=1e-14 vntol=1e-9
.control
tran {T/20000} {T} 0 {T/20000} uic
wrdata core.data V(vint) V(a)
.endc
.end
"""
        out = run(net, "fg281_core")
        for line in out["core.data"].split("\n"):
            p = line.split()
            if len(p) >= 4:
                rows.append((case, float(p[0]), float(p[1]), float(p[3])))
    with open(os.path.join(REF, "fg281_core.csv"), "w") as f:
        f.write("case,t,vint,vamp\n")
        for r in rows:
            f.write(f"{r[0]},{r[1]:.10g},{r[2]:.10g},{r[3]:.10g}\n")
    print("fg281_core.csv", len(rows), "points")


# ---------------------------------------------------------------------------
# 6) 266 (266C 5U v1.1 drawings, original values). Ideal op-amps (VCVS 1e6)
#    where the C++ model uses ideal op-amps; RC4136 static saturation (tanh)
#    where it saturates; same diode law (DIO) as the C++ DiodeLaw.
RC4136 = dict(A=3e5, Vsat=14.0)


def rc4136(np_, nn, no, label):
    return f"B{label} {no} 0 V = {RC4136['Vsat']}*tanh({RC4136['A']}*(V({np_})-V({nn}))/{RC4136['Vsat']})\n"


def sou_noise():
    # step response of the spectral network: MM5837 output steps 4 V -> 13.5 V
    net = """* 266 noise network
Vu u 0 PWL(0 4 10u 4 10.001u 13.5)
C22 u p 1u IC=4
R69 p a 39k
C24 a 0 2n
R76 a 0 10k
R70 a b 4.7k
C20 b c 10n
R73 b d 12k
C26 d 0 100p
E1A c 0 d c 1e6
C27 c e 1u
R83 e n1b 27k
R74 e g 470k
C25 g n1b 10n
E1B g 0 0 n1b 1e6
R67 c n1c 220k
R75 g n1c 470k
R84 g q 100k
C28 q n1c 22n
R68 n1c m 47k
C21 m f 470p
C23 n1c f 220p
R78 n1c f 180k
E1C f 0 0 n1c 1e6
.options reltol=1e-7 abstol=1e-15 vntol=1e-10
.control
tran 0.1u 20m 0 0.1u uic
wrdata noise.data V(c) V(g) V(f)
.endc
.end
"""
    out = run(net, "sou_noise")
    rows = []
    for line in out["noise.data"].split("\n"):
        q = line.split()
        if len(q) >= 6:
            rows.append((float(q[0]), float(q[1]), float(q[3]), float(q[5])))
    with open(os.path.join(REF, "sou_noise_step.csv"), "w") as f:
        f.write("t,white,brown,pink\n")
        for r in rows:
            f.write(f"{r[0]:.10g},{r[1]:.10g},{r[2]:.10g},{r[3]:.10g}\n")
    print("sou_noise_step.csv", len(rows), "points")


def sou_frv_filter():
    # FRV smoothing filter with fixed cell resistances (20k / 30k), 10 V step
    net = """* 266 FRV Sallen-Key
Vu u 0 PWL(0 0 1m 0 1.001m 10)
Ra u p 20k
R98 u p 10Meg
Rb p r 30k
R99 p r 10Meg
C31 p q 10u
C32 q r 10u
R106 q 0 22Meg
C37 r 0 1u
E5 o 0 r 0 1.001
.options reltol=1e-7 abstol=1e-15
.control
tran 10u 3 0 10u uic
wrdata frv.data V(o)
.endc
.end
"""
    out = run(net, "sou_frv")
    rows = []
    for line in out["frv.data"].split("\n"):
        q = line.split()
        if len(q) >= 2:
            rows.append((float(q[0]), float(q[1])))
    with open(os.path.join(REF, "sou_frv_filter.csv"), "w") as f:
        f.write("t,out\n")
        for r in rows[::10]:
            f.write(f"{r[0]:.10g},{r[1]:.10g}\n")
    print("sou_frv_filter.csv", len(rows[::10]), "points")


def sou_srv_fold():
    # IC13B dead-zone inverter + IC13C sum + D6/D7, DC sweep of the IC13A output
    d = DIO
    net = f"""* 266 SRV2 folder
.model D457 D(Is={d['Is']} N={d['N']} Rs={d['Rs']})
Vin a 0 0
R107 a fn 15k
R125 fn vo 15k
R119 vp t 47k
Vp vp 0 15
R124 b vm 47k
Vm vm 0 -15
D8 t fn D457
D9 t vo D457
D10 fn b D457
D11 vo b D457
R118 pb 0 4.7k
{rc4136("pb", "fn", "vo", "13b")}R106 vo gn 15k
R103 a gn 30k
R112 gn vm 100k
R111 pc 0 4.7k
{rc4136("pc", "gn", "w", "13c")}R104 w h 220
D6 h j D457
R102 j 0 100k
D7 h fb D457
R113 fb gn 33k
.options reltol=1e-9 abstol=1e-15 vntol=1e-10 gmin=1e-15 itl1=500
.control
dc Vin -14 14 0.01
wrdata fold.data V(j) V(vo)
.endc
.end
"""
    out = run(net, "sou_fold")
    rows = []
    for line in out["fold.data"].split("\n"):
        q = line.split()
        if len(q) >= 4:
            rows.append((float(q[0]), float(q[1]), float(q[3])))
    with open(os.path.join(REF, "sou_srv_fold.csv"), "w") as f:
        f.write("v13a,jack,v13b\n")
        for r in rows:
            f.write(f"{r[0]:.10g},{r[1]:.10g},{r[2]:.10g}\n")
    print("sou_srv_fold.csv", len(rows), "points")


def sou_triangle():
    # noisy-triangle core with no noise (IC1D output 0): IC3C integrator and
    # IC3D Schmitt trigger, RC4136 dynamic macromodel for the comparator
    P = dict(fT=3.0e6, SR=1.7e6, A=3e5, Vrail=14.0, Rout=1.0)
    net = f"""* 266 noisy triangle core
.model DCL D(Is=1e-14 N=0.05)
R72 z n3c 150k
Vz z 0 0
R80 sq n3c 120k
C19 n3c tri 47n
R79 p3c 0 10k
{rc4136("p3c", "n3c", "tri", "3c")}R81 tri m 10k
R86 sq m 33k
R88 vp th 33k
Vp vp 0 15
R91 th 0 10k
{opamp_dyn("m", "th", "sq", "3d", P)}.ic V(tri)=4.5 V(wb3d)=-14
.options reltol=1e-7 abstol=1e-14
.control
tran 0.5u 30m 0 0.5u uic
wrdata tri.data V(tri) V(sq)
.endc
.end
"""
    out = run(net, "sou_tri")
    rows = []
    for line in out["tri.data"].split("\n"):
        q = line.split()
        if len(q) >= 4:
            rows.append((float(q[0]), float(q[1]), float(q[3])))
    with open(os.path.join(REF, "sou_triangle.csv"), "w") as f:
        f.write("t,tri,sq\n")
        for r in rows[::4]:
            f.write(f"{r[0]:.10g},{r[1]:.10g},{r[2]:.10g}\n")
    print("sou_triangle.csv", len(rows[::4]), "points")


def sou_integrator():
    # CA3080 lag with a fixed Iabc (10 uA): 0 -> 5 V input step, then back
    net = """* 266 integrator core
Vin in 0 PWL(0 0 1m 0 1.001m 5 0.6 5 0.601 0)
R45 in n 100k
R48 n 0 10k
R43 o p 100k
R42 p 0 10k
Bota 0 x I = 10u*tanh((V(p)-V(n))/(2*0.025852))
R46 x nn 1k
C19 x o 1u
R49 pp 0 10k
E8 o 0 pp nn 1e6
.options reltol=1e-7 abstol=1e-15
.control
tran 20u 1.2 0 20u uic
wrdata int.data V(o)
.endc
.end
"""
    out = run(net, "sou_int")
    rows = []
    for line in out["int.data"].split("\n"):
        q = line.split()
        if len(q) >= 2:
            rows.append((float(q[0]), float(q[1])))
    with open(os.path.join(REF, "sou_integrator.csv"), "w") as f:
        f.write("t,out\n")
        for r in rows:
            f.write(f"{r[0]:.10g},{r[1]:.10g}\n")
    print("sou_integrator.csv", len(rows), "points")


if __name__ == "__main__":
    import sys
    only = sys.argv[1:]
    for name, fn in (("control", lpg_control), ("ac", lpg_audio), ("dc", timbre_dc), ("tran", timbre_tran), ("fg281", fg281_core),
                     ("noise", sou_noise), ("frv", sou_frv_filter), ("fold", sou_srv_fold),
                     ("tri", sou_triangle), ("int", sou_integrator)):
        if not only or name in only:
            fn()
