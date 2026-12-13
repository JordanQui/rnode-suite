"""The dark percussion of Serge, 72 objects: the method of the Evolver bank
(evoPlugin/tools/make_presets.py) on Serge circuits.

An EXCITER (a Transient opens an amplifier on noise and on oscillators tuned to
the modes of the object) hits RESONATORS (the two VCFQ, tuned to a wooden bar, a
skin, a plate; the Resonant EQ is the box that does not follow the keys). What
is heard is the ring.

  velocity     the exciter and the output amplifier
  aftertouch   leans on the same exciter: the body breathes under the finger
  wheel        the material
  breath (CC2) audio-rate roughness on the resonators, from grain to collapse
               (the slide of the Evolver bank)

  001-012 woods     013-026 surfaces  027-036 skins    037-044 pings
  045-052 boxes     053-060 rattles   061-066 friction 067-072 maps: the object changes along the keys
"""
import math

DARK = []
BAR, BAR3, SKIN, SKIN2, TUNED, PLATE = 2.76, 5.40, 1.59, 2.14, 4.0, 1.83


def fd(ratio):      # VCFQ dial for a ratio to the note (key C3)
    return round(4 + math.log2(130.8 * ratio / 238.5), 3)


def nd(ratio):      # NTO dial
    return round(math.log2(ratio), 3)


STAGE = dict(even=("vcmB.IN 1", "vcmB.OUT"), odd=("vcmM.IN 2", "vcmM.OUT"), sqz=("vcmT.IN", "vcmT.OUT"),
             box=("req.IN", "req.OUT"), comb=("req.IN", "req.COMB UP"))
DRY = dict(reqB8=-6, reqB9=-9)


def obj(name, a=1.0, b=BAR, qa=4.4, qb=4.2, exc=6.2, noise=5, tri=6, mode=7, color="PINK", mix="vcfA.LOW:7 vcfB.BAND:7",
        post=(), env=8.6, drop=0.0, dtime=6.0, wheel="W > vcfB.VC F@.35;", ch=("rnd.PINK", .02, .3), chdst="vcfA.VC F, vcfB.VC F",
        loop=0.0, strike=True, track=(1, 1), ping="", extra="", src=None, hit="vcfA.IN, vcfB.IN", knock=3.0, **kn):
    """a, b: the two modes. ch: source, depth at rest, depth of the breath controller.
    knock: the contact of the mallet, heard next to the resonators"""
    qa, qb = (round(q + .7 * max(0.0, math.log2(r)), 2) for q, r in ((qa + .3, a), (qb + .4, b / 2.76)))   # a short period needs more Q to ring as long
    c = "T > dtg1.TRIG, dsg1.TRIG, dsg2.TRIG; P > ntoA.1V/OCT, ntoB.1V/OCT; "
    c += "".join(f"P > vcf{v}.1V/OCT@{t:g}; " for v, t in zip("AB", track) if t)
    c += f"rnd.{color} > mix2.1; ntoA.TRI > mix2.2; ntoB.SINE > mix2.3; mix2.OUT > uap.IN 2; A > uap.VC 2; uap.OUT 2 > {hit}; "
    if strike:
        c += f"mix2.OUT > vca2.IN; dtg1.OUT > vca2.VC; V > vca2.VC@.2; vca2.OUT > {hit}; "
    if ping:
        c += f"T > {ping}; "
    s, rest, depth = ch
    if rest:
        c += "".join(f"{s} > {d.strip()}@{rest:g}; " for d in chdst.split(","))
    c += f"{s} > uap.IN 1; B > uap.VC 1; " + "".join(f"uap.OUT 1 > {d.strip()}@{depth:g}; " for d in chdst.split(","))
    if drop:
        c += f"dsg1.OUT > vcfA.VC F@{drop:g}, vcfB.VC F@{drop:g}; "
    if loop:
        c += f"vcfA.BAND > vcfB.IN@{loop:g}; vcfB.BAND > vcfA.IN@{loop:g}; "
    k = dict(ntoAFreq=nd(a), ntoBFreq=nd(b), vcfAFreq=fd(a), vcfBFreq=fd(b), vcfAQ=qa, vcfBQ=qb, vcfAVcF=.5, vcfBVcF=.5, dtg1Rise=0, dtg1Fall=exc,
             dsg1Rise=0, dsg1Fall=dtime, dsg2Rise=0, dsg2Fall=round(env + .2, 2), mix2A=noise, mix2B=tri, mix2C=mode, vca2Gain=0, uapG1=0, uapG2=-3, vca1Gain=-1.6)
    if src is None:
        for i, m in enumerate(mix.split()):
            p, lv = m.split(":")
            c += f"{p.replace('_', ' ')} > mix1.{i + 1}; "
            k["mix1" + "ABCD"[i]] = float(lv)
        c += "vca2.OUT > mix1.4; "
        k["mix1D"] = knock
        src = "mix1.OUT"
    dry = ""            # EVEN jumps at the strike (its 1 uF bias) and is thin afterwards: the ring also goes round it
    for p in post:
        i, o = STAGE[p]
        c += f"{src} > {i}; " + (f"{dry} > {i}@.6; " if dry else "")
        dry, src = (src if p == "even" else ""), o
        if p in ("box", "comb"):
            k.update(DRY)
    c += wheel + extra
    c += f"dsg2.OUT > pkt.A; A > pkt.B@.85; pkt.PEAK > vca1.VC; V > vca1.VC@.2; {src} > vca1.IN; " + (f"{dry} > vca1.IN@.6; " if dry else "") + "vca1.OUT > out.BOTH;"
    k.update(kn)
    DARK.append((name, c, k))


N3, N4 = "ntoB.SINE", "ntoB.TRI"
EV = "W > vcmB.VC@.5, vcfB.VC F@.2;"
OD = "W > vcmM.VC@.45;"

# --------------------------------------------------------------- 001-012 woods: struck bars, two modes and a little grain
obj("Burnt Beam", a=.75, b=.75 * BAR, post=("even",), vcmBAmt=3, wheel=EV)
obj("Slit Trunk", b=BAR, qa=4.2, qb=4.6, exc=6.6, ch=(N3, .05, .3), loop=.25, post=("odd", "box"), vcmMFold=1.2, reqB3=6, reqB5=7, wheel="W > vcfB.VC F@-.35, vcfA.VC Q@-.15;")
obj("Ash Block", a=2, b=2 * BAR, qa=4.2, qb=4.0, exc=5.4, noise=8, env=8.2, post=("odd",), vcmMFold=1.4, wheel=OD)
obj("Crypt Temple", a=1.5, b=1.5 * 2.3, qa=4.8, qb=4.8, exc=5.8, ch=(N3, .08, .35), mix="vcfA.BAND:7 vcfB.BAND:8", post=("even",), vcmBAmt=4, wheel=EV)
obj("Coffin Knock", a=.5, b=1.38, qa=4.0, qb=3.6, exc=6.4, noise=9, env=8.5, ch=("rnd.PINK", .1, .45), knock=6, post=("sqz", "box"), vcmTGain=5, reqB2=7, reqB3=9, reqB4=6, wheel="W > vcfB.VC F@.4, vcfA.VC F@.12;")
obj("Hollow Cane", a=2, b=5.9, qb=4.8, exc=5.2, noise=10, color="WHITE", tri=1, mode=10, qa=4.9, mix="vcfA.BAND:6 vcfB.LOW:7", post=("odd", "box"), vcmMFold=2, reqB4=4, reqB6=-5, reqB7=-9, reqB8=-10, reqB9=-10, wheel="W > vcfB.VC F@-.5, vcfA.VC F@.07;", ch=("rnd.WHITE", .1, .4), knock=6, env=8.8)
obj("Loose Plank", qa=4.5, qb=4.1, exc=6.4, ch=("rnd.PINK", .12, .5), post=("even", "box"), vcmBAmt=3.5, reqB4=6, reqB6=5, wheel=EV)
obj("Root Clave", a=2, b=2 * BAR3 / 1.5, qa=5, qb=5, exc=5, noise=7, mode=9, env=8.6, ch=(N3, .1, .35), mix="vcfA.LOW:6 vcfB.LOW:8", post=("odd", "box"), vcmMFold=2.2, reqB4=4, reqB6=-5, reqB7=-9, reqB8=-10, reqB9=-10, wheel=OD + "W > vcfB.VC F@-.2;")
obj("Pulpit", a=.5, b=1.2, qa=4.6, qb=4.2, exc=6.8, drop=.04, dtime=7, knock=6, ch=("rnd.PINK", .05, .35), post=("odd", "box"), vcmMFold=1.8, reqB1=5, reqB3=8, reqB5=6, wheel="W > vcfB.VC F@.45;", loop=.3)
obj("Split Rib", a=1.5, b=1.5 * BAR, qa=4.4, qb=4.4, exc=5.4, noise=9, color="WHITE", ch=("rnd.WHITE", .08, .45), mix="vcfA.LOW:5 vcfB.BAND:8", knock=6, post=("odd", "box"), vcmMFold=2.4, reqB4=4, reqB6=-5, reqB7=-9, reqB8=-10, reqB9=-10, wheel="W > vcfB.VC F@.3, vcfA.VC F@-.1;")
obj("Root Cellar", a=.5, b=.5 * SKIN, qa=4.7, qb=4.5, exc=6.9, drop=.05, ch=(N3, .05, .3), post=("even",), vcmBAmt=3.5, wheel=EV)
obj("Charcoal", qa=4.3, qb=4.0, exc=6, noise=9, track=(1, .7), post=("odd", "box"), vcmMFold=2.2, reqB2=4, reqB4=7, reqB7=-5, wheel=OD, ch=("rnd.PINK", .06, .4))

# ------------------------------------------------------------ 013-026 surfaces: the material is a circuit the ring goes through
obj("Dead Bark", a=.5, b=1.83, qa=4.4, qb=4, post=("odd", "even"), vcmMFold=1.6, vcmBAmt=3, wheel=OD + "W > vcmB.VC@.3;", env=8.4)
obj("Tanned Skull", ping="vcfA.TRIG, vcfB.TRIG", tri=2, mode=2, noise=3, a=1.5, b=1.5 * PLATE, qa=4.5, qb=4.5, exc=5.7, src="ring.OUT", extra="vcfA.BAND > ring.X; vcfB.BAND > ring.Y;", post=("box",), reqB3=6, reqB5=7, ringBal=5.5, wheel="W > vcfB.VC F@.3;")
obj("Gourd Shell", qa=4.4, qb=4.4, b=3.2, ch=(N3, .1, .45), post=("even", "box"), vcmBAmt=5, reqB4=9, reqB2=5, reqB6=-4, wheel=EV)
obj("Reed Coffin", a=1, b=3.0, qa=4.1, qb=4.6, noise=9, exc=6.8, dtg1Rise=2, src="vcmB.OUT", extra="vcfA.LOW > vcmB.IN 1, req.IN@.7; vcfB.BAND > vcmB.IN 2, req.IN@.7;", vcmBAmt=3.5, color="PINK", wheel=EV, ch=("rnd.PINK", .05, .4), post=("box",), reqB3=6, reqB6=-5, reqB7=-8)
obj("Burl", a=.75, b=.75 * BAR, qa=4.7, qb=4.4, loop=.4, post=("odd",), vcmMFold=2.4, wheel=OD, ch=("vcfB.LOW", .12, .5), chdst="vcfA.VC F")
obj("Drift", a=1, b=2.4, qa=4.6, qb=4.5, exc=6.6, src="ring.OUT", extra="vcfA.LOW > ring.X; ntoB.SINE > ring.Y; vcfB.BAND > ring.X@.5;", ringBal=6.5, wheel="W > ntoB.VC F, vcfB.VC F@.3;", ntoBVcF=.14, post=("box",), reqB7=-8, reqB3=5)
obj("Stump", a=.5, b=1.07, qa=4.8, qb=4.6, exc=7, post=("even", "box"), vcmBAmt=4.5, reqB2=7, reqB4=8, wheel=EV + "W > vcfA.VC Q@-.1;")
obj("Pitch Pine", a=1, b=SKIN2 * 1.5, qa=4.5, qb=4.4, mix="vcfA.BAND:7 vcfB.LOW:7", ch=("vcfA.LOW", .2, .7), chdst="vcfB.VC F", post=("odd",), vcmMFold=1.8, wheel=OD + "W > vcfB.VC F@.2;")
obj("Black Reed", a=1, b=3.0, qa=4.9, qb=4.0, exc=5.2, noise=3, tri=9, env=8.5, src="vcmM.OUT", extra="vcfA.BAND > vcmM.IN 2; vcfB.BAND > vcmM.IN 1;", vcmMFold=2.8, wheel=OD + "W > vcfB.VC F@.25;")
obj("Dry Gut", a=1, b=2.005, qa=5.0, qb=4.7, exc=5, noise=8, color="WHITE", tri=5, ch=("vcfA.LOW", .1, .5), chdst="vcfA.VC F, vcfB.VC F", knock=8, mix="vcfA.BAND:6 vcfB.BAND:9", post=("odd", "even"), vcmMFold=2, vcmBAmt=3, wheel=EV)
obj("Jaw Harp Bone", ping="vcfA.TRIG", a=.5, b=2.5, qa=4.6, qb=4.2, exc=6, src="vcfB.BAND", extra="vcfA.LOW > vcmB.IN 1; vcmB.OUT > vcfB.IN@.6; dsg1.OUT > vcfB.VC F@.12;", dtime=7.6, vcmBAmt=6.5, wheel="W > vcfB.VC F@.4, vcmB.VC@.3;")
obj("Bent Nail", a=1.5, b=1.5 * 3.7, qa=4.9, qb=4.7, exc=4.8, noise=7, drop=-.03, dtime=7.5, ch=("ntoA.SINE", .06, .4), mix="vcfA.LOW:7 vcfB.LOW:7", post=("odd",), vcmMFold=1.6, wheel=OD + "W > vcfB.VC F@-.2;")
obj("Black Hull", a=.35, b=.94, qa=4.9, qb=4.7, exc=7.2, noise=7, loop=.3, post=("odd", "box"), vcmMFold=1.8, reqB1=6, reqB3=9, reqB5=5, env=8.6, wheel=OD)
obj("Soot Bowl", a=1.5, b=1.5 * 1.021, qa=4.9, qb=4.8, exc=5.8, env=8.8, mode=3, mix="vcfA.BAND:7 vcfB.BAND:6", ch=("rnd.PINK", .02, .3), post=("odd",), vcmMFold=3.6, knock=6, wheel=OD + "W > vcfB.VC F@.12;")

# --------------------------------------------------------------- 027-036 skins: the head falls back after the strike
# the latch of VCFQ A gives every strike the same weight: a mallet shorter than a
# period of the free oscillators hits sometimes their crest, sometimes their zero
SK = dict(ping="vcfA.TRIG", tri=2, mode=4, a=1, b=SKIN, qa=4.0, qb=4.0, exc=6.0, noise=8, env=8.4, dtime=6.4)
obj("Frame of Ash", **{**SK, "a": .5, "b": .5 * SKIN, "qa": 4.3}, drop=.1, post=("box",), reqB3=6, reqB4=5, wheel="W > vcfB.VC F@.4, vcfA.VC F@.1;", ch=("rnd.PINK", .08, .45))
obj("Talking Ribs", **{**SK, "tri": 0, "mode": 2, "qa": 4.3, "dtime": 7.2}, drop=.2, ch=(N3, .05, .4), post=("even",), vcmBAmt=3.4, wheel=EV)
obj("Goat Shell", **{**SK, "exc": 5.2, "noise": 10}, drop=.14, post=("sqz", "box"), vcmTGain=4, reqB3=5, reqB5=8, wheel="W > vcfB.VC F@.5;")
obj("Clay Udder", **{**SK, "a": .5, "b": 1.5, "qa": 4.6, "dtime": 7.4}, drop=-.12, ch=("ntoA.SINE", .08, .45), post=("even",), vcmBAmt=3, wheel=EV)
obj("Grave Barrel", **{**SK, "a": .4, "b": .4 * SKIN2, "qa": 4.5, "qb": 4.3, "exc": 6.8, "dtime": 6.8}, drop=.16, post=("even", "box"), vcmBAmt=4, reqB2=6, reqB3=6, wheel=EV)
obj("Torn Tom", **{**SK, "a": .66, "b": .66 * SKIN}, drop=.22, ch=("rnd.PINK", .18, .6), post=("odd",), vcmMFold=2, wheel=OD)
obj("Bruised Pair", **{**SK, "a": 1.4, "b": 1.4 * SKIN2, "exc": 5.2, "dtime": 5.6}, drop=.16, ch=(N3, .08, .4), mix="vcfA.LOW:7 vcfB.LOW:8", post=("sqz",), vcmTGain=5, wheel="W > vcfB.VC F@.35, vcfA.VC F@-.15;")
obj("Dust Lizard", **{**SK, "a": .8, "b": 2.5, "noise": 10, "color": "WHITE"}, drop=.26, ch=("rnd.WHITE", .14, .5), post=("even",), vcmBAmt=5, wheel=EV)
obj("Tuned Loam", **{**SK, "b": 2.0, "qa": 4.8, "qb": 4.6, "exc": 5.2}, drop=-.05, loop=.35, ch=("vcfB.LOW", .1, .45), chdst="vcfA.VC F", post=("odd",), vcmMFold=1.3, wheel=OD)
obj("Trunk Gong", **{**SK, "a": .33, "b": .33 * BAR, "qa": 5.0, "qb": 4.9, "exc": 7, "env": 9, "dtime": 8}, drop=-.04, ch=(N3, .06, .35), post=("even", "box"), vcmBAmt=3.5, reqB4=6, wheel=EV)

# ------------------------------------------------------------------ 037-044 pings: the latch of the VCFQ hits its own filter
PG = dict(strike=True, exc=4.6, noise=4, tri=2, mode=6, qa=4.6, qb=4.4)
obj("Rosewood Nerve", **PG, ping="vcfA.TRIG, vcfB.TRIG", b=BAR, ch=(N3, .12, .45), post=("odd",), vcmMFold=1.5, wheel=OD)
obj("Cold Claves", **{**PG, "qa": 5, "qb": 4.9}, a=2.2, b=2.2 * 1.48, ping="vcfA.TRIG, vcfB.TRIG", src="ring.OUT", extra="vcfA.BAND > ring.X; vcfB.BAND > ring.Y;", ringBal=4.5, post=("box",), reqB7=-6, reqB4=5, wheel="W > vcfB.VC F@.25;")
obj("Click Beetle", **PG, a=1, b=4.4, ping="vcfA.TRIG", extra="T > dtg2.TRIG; dtg2.END > vcfB.TRIG;", dtg2Rise=2, dtg2Fall=5.8, loop=.3, ch=("rnd.PINK", .06, .45), post=("even",), vcmBAmt=3.4, wheel=EV + "W > dtg2.VC;", dtg2Vc=.12)
obj("Knuckle Iron", **PG, a=.8, b=1.9, ping="vcfA.TRIG, vcfB.TRIG", ch=("vcfA.BAND", .25, .7), chdst="vcfB.VC F", extra="vcfB.BAND > vcfA.VC F@.2;", post=("sqz",), vcmTGain=5, wheel="W > vcfB.VC F@.4, vcfA.VC F@.1;")
obj("Splinter", **{**PG, "noise": 9, "qa": 5, "qb": 5}, a=2.6, b=6.1, ping="vcfB.TRIG", color="WHITE", env=8.8, ch=(N3, .16, .45), mix="vcfA.LOW:7 vcfB.BAND:8", knock=10, post=("odd", "even", "box"), vcmMFold=2.5, vcmBAmt=2, reqB4=4, reqB6=-5, reqB7=-9, reqB8=-10, reqB9=-10, wheel=EV + "W > vcfA.VC F@-.15;")
obj("Night Cricket", **{**PG, "qa": 4.8, "qb": 4.6}, a=1.5, b=1.5 * 4.1, ping="vcfA.TRIG, vcfB.TRIG", ch=("dsg1.+/-", .1, .4), extra="dsg1.END > dsg1.TRIG;", dsg1Rise=5, dtime=5.2, post=("odd",), vcmMFold=1, wheel=OD + "W > dsg1.VC@-.3;", dsg1Vc=.3)
obj("Hollow Tooth", **{**PG, "qa": 5, "qb": 4.6}, a=1.0, b=4.0, ping="vcfA.TRIG", src="vcmM.OUT", extra="vcfA.LOW > vcmM.IN 2; vcfB.BAND > vcmM.IN 1; dsg1.OUT > vcmM.VC@.2;", dtime=7.4, vcmMFold=1, wheel=OD, ch=(N3, .04, .35))
obj("Wet Cave", **{**PG, "qa": 4.6, "qb": 4.6}, a=1.2, b=1.2 * 1.9, ping="vcfA.TRIG", extra="T > dtg2.TRIG; dtg2.END > vcfB.TRIG;", dtg2Rise=3, dtg2Fall=6.6, drop=-.2, dtime=6.8, ch=("rnd.SMOOTH", .04, .4), post=("even",), vcmBAmt=2.8, wheel=EV)

# -------------------------------------------------------------- 045-052 boxes: the equalizer in a loop, fixed modes under every key
def box(name, fb=.3, peaks=(3, 9, 4, 7), **kw):
    p = {f"reqB{peaks[i]}": peaks[i + 1] for i in range(0, len(peaks), 2)}
    kw.setdefault("wheel", "W > vcfB.VC F@.4, vcfA.VC F@.12;")
    extra = kw.pop("extra", "")
    obj(name, src="req.OUT", extra=f"mix1.OUT > req.IN; req.COMB UP > req.IN@{fb:g}; vca2.OUT > req.IN@.5; uap.OUT 2 > req.IN@.4;" + extra
        + "vcfA.LOW > mix1.1; vcfB.BAND > mix1.2;", **{**dict(reqB9=-9, reqB8=-7, reqLvl=6, noise=8, exc=6.2, qa=4.0, qb=4.0), **p, **kw})


box("Ammo Crate", .35, (3, 9, 5, 8), b=2.3, color="WHITE")
box("Cello Corpse", .4, (2, 9, 4, 9, 6, 4), ping="vcfA.TRIG", tri=3, a=.5, b=1.38, qa=4.3, env=8.7, ch=(N3, .08, .4))
box("Locker", .6, (4, 10, 6, 10, 3, 8), a=1, b=3.4, exc=5.2, qa=4.3, qb=5, color="WHITE", env=8.8, ch=("rnd.PINK", .1, .5), reqB8=-2)
box("Piano Lid", .5, (1, 8, 3, 10, 5, 6), a=.5, b=.5 * BAR, qa=4.4, exc=6.8, env=8.5)
box("Cellar Door", .45, (1, 9, 2, 9, 4, 6), a=.4, b=.9, qa=4.2, exc=7, env=8.4, ch=("rnd.PINK", .12, .5))
box("Cistern", .55, (2, 9, 3, 6, 5, 10), a=1, b=BAR, qa=4.5, qb=4.6, env=8.6, ch=(N3, .08, .35))
box("Drawer", .3, (3, 10, 4, 5, 6, 7), a=.7, b=2.9, exc=5.4, env=8.2, extra="T > dtg2.TRIG; dtg2.END > vcfB.TRIG;", dtg2Rise=3, dtg2Fall=6.2)
box("Tapped Hull", .5, (2, 9, 4, 10, 6, 8), ping="vcfA.TRIG", tri=1, mode=2, noise=5, a=1.2, b=1.2 * SKIN2, exc=5.4, qa=5.2, qb=5, env=8.9, ch=("rnd.PINK", .1, .3), extra="T > vcfB.TRIG; vcfB.BAND > vcmB.IN 1; vcmB.OUT > req.IN@.6;", vcmBAmt=5)

# ------------------------------------------------------------- 053-060 rattles: each grain is a strike, denser when the hit is hard
def rattle(name, dens=.9, th=5.0, grain=4.6, size=0.0, **kw):
    """noise against a threshold lowered by the slope: random strikes that thin out"""
    extra = kw.pop("extra", "")
    kw.setdefault("wheel", "W > vcfB.VC F@.35, vcfA.VC F@.2;")
    kw.setdefault("uapG2", -2)
    obj(name, strike=False, extra=f"rnd.WHITE > com1.+ IN; dsg1.OUT > com1.+ IN@{dens:g}; com1.OUT > dtg2.TRIG; T > dtg2.TRIG; mix2.OUT > vca2.IN; dtg2.OUT > vca2.VC; vca2.OUT > vcfA.IN, vcfB.IN;"
        + (f"com1.OUT > rnd.SAMPLE; rnd.HELD > vcfA.VC F@{size:g}, vcfB.VC F@{size:g};" if size else "") + extra,
        **{**dict(com1Th=th, dtg2Rise=0, dtg2Fall=grain, dtime=8.2, env=8.7, noise=9, tri=3, mode=5, qa=3.6, qb=3.6), **kw})


rattle("Seed Skull", a=1.5, b=4, size=.06, post=("even",), vcmBAmt=3, wheel=EV + "W > vcfA.VC F@.2;")
rattle("Bone Rain", dens=1, th=5.4, a=1, b=BAR, size=.12, dtime=9, env=9.1, qa=4, qb=4.2)
rattle("Mite Shell", dens=.8, grain=3.6, a=2, b=5.4, size=.05, post=("odd",), vcmMFold=2, wheel=OD + "W > vcfA.VC F@-.2;", ch=(N3, .06, .4))
rattle("Husk Shaker", dens=1, th=4, grain=4.2, a=1.6, b=3.1, qa=2.4, qb=2.6, noise=10, tri=0, mode=0, dtime=8, env=8.6, vca2Gain=3, post=("sqz",), vcmTGain=6)
rattle("Deathwatch", dens=.8, th=4.8, grain=3.4, a=.5, b=2.7, qa=4.3, qb=4, size=.1, loop=.3, post=("box",), reqB3=6, reqB5=8)
rattle("Grave Gravel", dens=.9, th=4.4, grain=5.4, a=.5, b=1.3, qa=3.2, qb=3.2, size=.08, post=("even", "box"), vcmBAmt=5, reqB3=8, wheel=EV + "W > vcfA.VC F@.25;")
rattle("Chain Curtain", ping="vcfA.TRIG, vcfB.TRIG", dens=1, th=5.2, grain=4, a=2, b=3.7, qa=4.7, qb=4.8, size=.14, src="ring.OUT", extra="vcfA.BAND > ring.X; vcfB.BAND > ring.Y;", ringBal=4, post=("box",), reqB7=-5, dtime=8.6)
obj("Dropped Stone", a=1.2, b=3.3, qa=3.9, qb=3.9, strike=False, ping="vcfA.TRIG", noise=7, dtime=8.4, env=8.9, extra="T > dtg2.TRIG; dtg2.END > dtg2.TRIG; dsg1.OUT > dtg2.VC; mix2.OUT > vca2.IN; dtg2.OUT > vca2.VC; dsg1.OUT > vca2.VC@.35; vca2.OUT > vcfA.IN, vcfB.IN;",
    dtg2Rise=0, dtg2Fall=8.1, dtg2Vc=.22, vca2Gain=-1.5, color="PINK", post=("even", "box"), vcmBAmt=2, reqB3=5, reqB6=-5, reqB7=-8, wheel=EV + "W > dtg2.VC@-.4;", ch=("rnd.PINK", .05, .4))

# ------------------------------------------------------------- 061-066 friction: the strike knocks, the finger rubs
def rub(name, **kw):
    """a long soft exciter instead of a hit; the finger goes on rubbing"""
    extra = kw.pop("extra", "")
    obj(name, extra="dsg2.OUT > vca2.VC@.15;" + extra, **{**dict(exc=7.6, dtg1Rise=3, noise=10, tri=4, mode=4, qa=4.8, qb=4.6, env=8.2, uapG2=-1.5), **kw})


rub("Scraped Beam", ch=("rnd.PINK", .1, .5), post=("sqz",), vcmTGain=6, wheel="W > vcfB.VC F@.4, vcfA.VC F@.08;")
rub("Bowed Coffin", a=.5, b=1.38, loop=.5, ch=(N3, .05, .35), post=("odd",), vcmMFold=2.2, wheel=OD)
rub("Creaking Stair", a=.75, b=2.2, ch=("dsg1.+/-", .1, .4), extra="dsg1.END > dsg1.TRIG; rnd.SMOOTH > dsg1.VC; A > dsg1.VC@-.6; dsg1.END > vcfB.TRIG;", dsg1Rise=5.6, dtime=6.3, dsg1Vc=.3, rndRate=7, post=("even",), vcmBAmt=4, wheel=EV)
rub("Rope Drum", a=.66, b=.66 * SKIN, ch=("vcfA.LOW", .25, .7), chdst="vcfA.VC F, vcfB.VC F", post=("even", "box"), vcmBAmt=5, reqB3=7, wheel=EV)
rub("Rubbed Skull", a=1.5, b=1.5 * 2.3, ch=("ntoA.SINE", .06, .35), src="ring.OUT", extra="vcfA.BAND > ring.X; vcfB.BAND > ring.Y;", ringBal=6, post=("box",), reqB4=7, wheel="W > vcfB.VC F@.35;")
rub("Rasp", a=1, b=3.1, extra="dsg1.END > dsg1.TRIG; dsg1.OUT > vca2.VC@.3, uap.VC 2@.3;", dsg1Rise=4, dtime=6.2, dsg1Vc=.3, vca2Gain=-1, wheel="W > dsg1.VC@-.4, vcfB.VC F@.4;", post=("even",), vcmBAmt=4, qa=4, qb=4)

# ----------------------------------------------------------- 067-072 maps: every key another object
MP = "P > vcmB.VC@.35, vcfB.VC Q@.12;"
obj("Tannery Map", a=1.2, b=1.9, track=(.4, .9), drop=.08, loop=.4, post=("sqz", "even"), vcmTGain=5, vcmBAmt=4, extra=MP, wheel=EV)
obj("Scrapyard Map", a=.8, b=2.2, track=(.3, -.4), post=("odd", "box"), vcmMFold=1.8, reqB3=6, reqB5=6, extra="P > vcmM.VC@.25, dtg1.VC;", dtg1Vc=.1, wheel=OD, ch=("rnd.PINK", .08, .45))
rattle("Undergrowth Map", a=1, b=3, track=(.5, .25), size=.08, post=("even",), vcmBAmt=3, extra="P > com1.+ IN@.3, dtg2.VC;", dtg2Vc=.15, wheel=EV + "W > vcfA.VC F@.2;")
obj("Relic Map", ping="vcfA.TRIG, vcfB.TRIG", tri=2, mode=2, noise=3, a=1.2, b=2.9, track=(.6, 1), src="ring.OUT", extra="vcfA.BAND > ring.X; vcfB.BAND > ring.Y; P > vcfA.VC Q@.1;", ringBal=5, post=("box",), reqB4=6, qa=4.5, qb=4.6, wheel="W > vcfB.VC F@.3;")
obj("Cave Map", ping="vcfA.TRIG, vcfB.TRIG", tri=2, mode=2, a=.6, b=1.1, track=(.25, .6), drop=.1, dtime=7, qa=4.6, qb=4.4, exc=6.8, post=("even", "box"), vcmBAmt=3.5, reqB2=5, reqB4=8, extra="P > dsg1.VC, dsg2.VC;", dsg1Vc=-.1, dsg2Vc=-.06, wheel=EV)
obj("Ossuary Map", a=1, b=SKIN2, track=(.5, 1.0), ping="vcfB.TRIG", ch=("vcfA.LOW", .15, .6), chdst="vcfB.VC F", extra="P > vcfB.VC F@.15, vcmM.VC@.2;", post=("odd",), vcmMFold=1.6, wheel=OD)
