#!/usr/bin/env python3
"""EvoPlugin factory bank: 128 presets written as user preset files.

  python3 tools/make_presets.py [--render BUILD/evo_render] [--out DIR] [--dry]

A dark, woody, acoustic bank: exciters (noise bursts, a "mallet" of the four
oscillators at the note, Plaits modal / string / particle engines) hitting
resonators (the key-tracked feedback loop through the Curtis lowpass, the
global delay as a wooden body), with audio-rate chaos on the slide.

  001-072 percussion      MPE poly 6, choke per key (Retrig key mode)
  073-088 basses          MPE mono (1 voice, Last Retrig / Last legato) or poly 4
  089-100 mallets/plucks  MPE poly 8, choke per key
  101-116 bowed pads      MPE poly 8
  117-120 leads           MPE mono legato with glide
  121-128 sequences       hold a key, the sequencer plays the resonators

Every sound answers the controller on every axis (ROLI Seaboard / any MPE
controller): strike (velocity) = the hit, pressure = the VCA (the body of
struck sounds breathes under the finger) or the bow of sustained ones, slide
(CC74) = feedback and audio-rate chaos, glide (per-note bend, followed by the
loop), mod wheel (CC1, global or per note) = brightness.

With --render, each preset is played through the offline renderer with an
emulated controller (strike 0.8, pressure rising to 0.6, slide 0.5); silent,
broken or clipping sounds are reported and the Volume is set so that the bank
plays at an even loudness.
"""
import argparse, math, os, re, struct, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "..", "src", "dsp", "Params.h")

# ---------------------------------------------------------------------------
# parameter table, destinations and sources, parsed from Params.h
txt = open(SRC).read()
PARAMS = []  # (id, min, max, default)
for m in re.finditer(r'X\((\w+),\s*"[^"]*",\s*(-?\w+),\s*(-?\w+),\s*(-?\w+),', txt):
    pid, mn, mx, df = m.groups()
    PARAMS.append((pid, mn, mx, df))
def _num(v):
    return 94 if v == "kDestMax" else (19 if v == "kSrcMax" else int(v))
PARAMS = [(p, _num(a), _num(b), _num(c)) for p, a, b, c in PARAMS]
PDEF = {p: (a, b, c) for p, a, b, c in PARAMS}
for s in range(4):
    for k in range(16):
        PDEF[f"seq{s+1}_{k+1}"] = (0, 101, 0)

def enum_names(name):
    body = re.search(r"enum " + name + r" : int\s*\{(.*?)\};", txt, re.S).group(1)
    body = re.sub(r"//[^\n]*", "", body)
    return [t.strip() for t in body.replace("\n", " ").split(",") if t.strip()]
D = {n: i for i, n in enumerate(enum_names("Dest"))}
S = {n: i for i, n in enumerate(enum_names("Source"))}

# ---------------------------------------------------------------------------
# helpers
def hz(f):   # LPF Frequency units for a cutoff in Hz
    return max(0, min(164, round(14.25 * math.log2(f / 8.0))))

BASE = dict(voiceMode=2, voices=8, keyMode=4, oscSlop=1, analog=100, cvNoise=30,
            o1Level=0, o2Level=0, o3Level=0, o4Level=0, noiseVol=0,
            lpfFreq=164, lpf4Pole=1, lpfEnvAmt=0, lpfRes=0, lpfKeyAmt=36,
            vcaLevel=0, vcaEnvAmt=100, vcaAttack=0, vcaDecay=60, vcaSustain=100, vcaRelease=40,
            vcaVel=45, lpfVel=35, voiceVol=70, outPan=0, bendRange=2)

BANK = []

def P(name, mods=(), pr=None, vel=None, mw=None, sl=None, seq=None, **kw):
    """mods: up to 4 (source, amount, dest) slots. pr / vel / mw / sl: (amount, dest)
    fixed routings for pressure, velocity, mod wheel and slide (CC74). seq: {track: [steps]}"""
    d = dict(BASE)
    d.update(kw)
    for i, (src, amt, dst) in enumerate(mods):
        d[f"m{i+1}Src"], d[f"m{i+1}Amt"], d[f"m{i+1}Dest"] = S[src], amt, D[dst]
    if pr: d["prAmt"], d["prDest"] = pr[0], D[pr[1]]
    if sl: d["slAmt"], d["slDest"] = sl[0], D[sl[1]]
    if vel: d["velAmt"], d["velDest"] = vel[0], D[vel[1]]
    if mw: d["mwAmt"], d["mwDest"] = mw[0], D[mw[1]]
    for key in ("e3Dest", "l1Dest", "l2Dest", "l3Dest", "l4Dest", "s1Dest", "s2Dest", "s3Dest", "s4Dest"):
        if isinstance(d.get(key), str): d[key] = D[d[key]]
    if seq:
        for t, steps in seq.items():
            steps = list(steps)
            if len(steps) < 16 and steps[-1] != 101: steps.append(101)  # end of the sequence
            for k, v in enumerate(steps): d[f"seq{t}_{k+1}"] = v
    for k, v in d.items():
        if k not in PDEF: sys.exit(f"{name}: unknown parameter {k}")
        lo, hi, _ = PDEF[k]
        if not lo <= v <= hi: sys.exit(f"{name}: {k}={v} out of {lo}..{hi}")
    if len(mods) > 4: sys.exit(f"{name}: more than 4 mod slots")
    BANK.append((name, d))

# ---------------------------------------------------------------------------
# THE BANK: dark, woody, acoustic. Nothing should sound like a synthesizer:
# every sound is an EXCITER (a noise burst shaped by envelope 3, a Plaits
# modal / string / particle engine) hitting RESONATORS (the tuned feedback
# loop through the Curtis lowpass = a waveguide, the global delay = a body)
# and the ring is what you hear.
#
#   feedback loop   Feedback Key 100: in tune with the note and its per-note
#                   bend (Freq 36 = unison, 24 / 48 = octave down / up); the
#                   lowpass inside the loop damps the upper partials first,
#                   like wood; Feedback Level = how long it rings
#   slide (CC74)    FEEDBACK (Slide > Feedback Amount: dry .. long) and
#                   CHAOS: opens an audio-rate modulation (noise / osc 3 /
#                   osc 4 -> loop time, loop gain, cutoff or delay time) via
#                   the amount of mod slot 1 (rattle, buzz, crackle, warble)
#   pressure        struck sounds: Pressure > VCA, the body (see BODY);
#                   sustained sounds: the bow (noise into the loop)
#   strike          exciter level and brightness (env 3 velocity, LPF vel)
#   keyboard        the material changes along the keys (Plaits material,
#                   ring time, exciter length, loop detuning...)
#   glide (bend)    the loop follows the per-note bend: pitch slides ring on
#   mod wheel       the timbre of each sound: the material of the Plaits
#                   resonators (harmonics), elsewhere the brightness
#                   (lowpass); never the feedback
#
# Ratios of the "surface" modes (osc 3 as an audio-rate modulator, never
# heard): wooden bar 1 : 2.76 : 5.40, membrane 1 : 1.59 : 2.14, tuned bar 1:4:10
R276 = dict(o3Shape=1, o3Freq=66, o3Fine=-45)
R540 = dict(o3Shape=1, o3Freq=77, o3Fine=21)
R159 = dict(o3Shape=1, o3Freq=56, o3Fine=7)
R213 = dict(o3Shape=1, o3Freq=61, o3Fine=13)
R4 = dict(o3Shape=1, o3Freq=72)
R10 = dict(o3Shape=1, o3Freq=88, o3Fine=-14)
SUB = dict(o3Shape=1, o3Freq=36)

def chaos(src, dest, depth):
    """slot 1: an audio-rate source on dest at amount 0; slot 2: the slide
    opens it up to depth (per note)"""
    return [(src, 0, dest), ("sTimbre", depth, "dM1Amt")]

# keyboard on all the envelope decays: higher keys ring shorter (like real
# bars) and the mallet contact gets shorter with the period (without it a
# fixed contact puts 16x more cycles of the note into C7 than into C3).
# The decays written in a preset are the ones heard at C3 (compensated below)
KB_RING = ("sNoteNum", -55, "dEAlld")
KB_HARD = ("sNoteNum", -75, "dEAlld")   # pings: the filter tracks the note 1:1
KB_LVL = ("sNoteNum", -60, "dO3Lvl")    # Plaits strings get louder up the keys

# exciter: a noise burst (env 3 on the noise level), length = e3Decay
EXC = dict(e3Dest="dNoiseLvl", e3Amt=99, e3Attack=0, e3Decay=26, e3Sustain=0, e3Release=26, e3Vel=70)

# mallet: osc 1 (triangle at the note) gated by the filter envelope, which
# stays off the filter (LPF Env Amount 0): energy right at the note, like the
# contact of a mallet (a noise burst alone loses most of it in a dark loop)
# (all four oscillators: triangles / sines at the note; an oscillator used as
# an audio-rate modulator at a mode ratio is heard in the strike, a surface mode)
MALLET = dict(o1Shape=1, o2Shape=1, o3Shape=1, o4Shape=1, lpfAttack=0, lpfDecay=32, lpfSustain=0, lpfRelease=34)

def gentle(ch):
    """chaos for SUSTAINED loops (self-oscillating at the edge): most audio-rate
    modulations push them under the threshold and the tone collapses at once;
    noise on the loop gain (grain) or a light noise / osc on the loop time
    degrade gradually instead"""
    src, dest, depth = ch
    if dest == "dFbFreq": return ("sNoise", "dFbAmt", 40) if src == "sNoise" else (src, dest, 3)
    if dest == "dFilter": return (src, dest, max(3, depth // 4))
    return ch

# ARTICULATION. Struck sounds (VCA sustain 0) have a BODY: oscillators that
# are always running (a triangle at the note, a triangle an octave below, a
# breath of noise) through the loop and the filter, heard only when the VCA
# is open: the VCA Level knob lets them sound, and the pressure opens the VCA
# (Pressure > VCA). Strike = the hit; holding / pressing = the body breathes.
BODY = dict(o1Shape=1, o1Level=14, o2Shape=1, o2Freq=36, o2Level=9, noiseVol=5)
# The feedback is played with the slide (CC74): the preset's Feedback Level
# is what you get with the slide half-way, dry at 0, longer / wilder at 1
FB_SLIDE = 24
# The mod wheel (the Y axis of some ROLI setups, sent per note or globally)
# is brightness: it opens the lowpass, never the feedback
MW = (30, "dFilter")
MW_SUS = (25, "dFilter")   # sustained sounds: a wider sweep, through the resonance

def snd(name, ch, more=(), pr=None, vel=(20, "dFilter"), exc=True, base=None, mallet=None, body=None, **kw):
    d = dict(base or {})
    if exc: d.update(EXC)
    # MOD WHEEL = the relevant timbre change of each sound: the material
    # (Plaits morph / harmonics / timbre), the damping (resonance) or the
    # brightness of the exciter; never the feedback (that is the slide)
    mw = None
    if pr and pr[1] in ("dO3Morph", "dO3Harm", "dO3Timbre"):
        # Plaits resonators: the wheel changes the MATERIAL (harmonics),
        # towards the far side of the preset's own value
        h = kw.get("o3Harm", d.get("o3Harm", 50))
        mw = (60 if h < 50 else -60, "dO3Harm")
    # feedback belongs to the slide, not to the pressure
    more = [m for m in more if not (m[0] == "sPressure" and m[2] in ("dFbAmt", "dFbFreq"))]
    if pr and pr[1] in ("dFbAmt", "dFbFreq"): pr = None
    struck = d.get("vcaSustain", 100) == 0 and kw.get("vcaSustain", 0) == 0
    if struck:
        # the preset's own pressure destination stays as a slot when there is
        # room (one slot is kept for the mallet)
        if pr and pr[1] != "dVca" and len(more) == 0: more = [("sPressure", pr[0], pr[1])]
        pr = (99, "dVca")
        for k, v in (body or BODY).items(): d.setdefault(k, v)
    mods = chaos(*ch) + list(more)
    if (kw.get("o3Model") or d.get("o3Model")) and ch[0] == "sOsc3":
        mods[0] = ("sOsc4", 0, ch[1])
        for k, v in dict(o4Shape=1, o4Freq=66, o4Fine=-45).items(): d.setdefault(k, v)
    if mallet is None: mallet = 99 if exc and len(mods) < 4 else 0
    if mallet and len(mods) < 4:
        for k, v in MALLET.items(): d.setdefault(k, v)
        mods.append(("sFiltEnv", mallet, "dOAllLvl"))
    d.update(kw)
    if "fbLevel" in d and struck:
        # struck: the designed ring sits at mid-slide (dry at 0, long at 1);
        # sustained loops keep their level at slide 0, the slide only pushes
        d["fbLevel"] = max(0, d["fbLevel"] - FB_SLIDE // 2)
    for src, amt, dst in mods:
        if src == "sNoteNum" and dst == "dEAlld" and amt < 0:
            comp = round(-amt / 99 * 110 * 48 / 127)
            for k in ("e3Decay", "lpfDecay", "vcaDecay"):
                if k in d: d[k] = min(110, d[k] + comp)
    P(name, mods=mods, pr=pr, vel=vel, mw=mw or (MW if struck else MW_SUS), sl=(FB_SLIDE, "dFbAmt"), **d)

# ---------------------------------------------------------------------------
# PERCUSSION (001-072): MPE poly, 6 voices, Retrig key mode = choke per key
# (striking a ringing key takes its own voice again and re-excites the
# resonators, which keep their ring), mono output.
PERC = dict(voices=6, keyMode=5, outPan=6, vcaAttack=0, vcaSustain=0, vcaDecay=78, vcaRelease=76,
            vcaVel=55, lpfVel=35, lpfKeyAmt=24, hpfFreq=14, cvNoise=20)

# --- A. waveguide woods: noise burst into the key-tracked loop
def wood(name, cut, fb, exc=26, fbOff=0, key=100, ch=("sNoise", "dFbFreq", 16), more=(KB_RING,),
         pr=(30, "dFbAmt"), **kw):
    snd(name, ch, more, pr, base=PERC,
        **{**dict(fbFreq=36 + fbOff, fbKey=key, fbLevel=fb, lpfFreq=hz(cut), e3Decay=exc, e3Release=exc), **kw})

wood("001 Hollow Log", 650, 90, 28)
wood("002 Slit Drum", 900, 93, 30, ch=("sOsc3", "dFbFreq", 12), **R276)
wood("003 Woodblock Dark", 1400, 80, 20, fbOff=12, ch=("sNoise", "dFilter", 25), pr=(-40, "dFbAmt"),
     more=[("sNoteNum", -20, "dE3d")])
wood("004 Temple Block", 1100, 86, 22, lpfRes=30, ch=("sOsc3", "dFilter", 35), o3Shape=1, o3Freq=60)
wood("005 Box Knock", 450, 74, 24, fbOff=-12, ch=("sNoise", "dFbAmt", 40))
wood("006 Bamboo Tube", 1800, 94, 22, fbOff=12, lpf4Pole=0, ch=("sNoise", "dFbFreq", 10))
wood("007 Log Rattle", 800, 88, 26, ch=("sNoise", "dFbAmt", 55))
wood("008 Clave Root", 2500, 84, 18, fbOff=12, ch=("sOsc3", "dFbFreq", 8), **R540)
wood("009 Cajon Body", 380, 82, 34, key=60, fbOff=-12, lpfRes=25, lpfDecay=45, lpfSustain=0,
     ch=("sNoise", "dFilter", 20), more=[("sFiltEnv", 14, "dFbFreq")])
wood("010 Split Bamboo", 2200, 90, 20, lpf4Pole=0, ch=("sNoise", "dFbFreq", 28))
wood("011 Root Thump", 300, 85, 36, fbOff=-12, ch=("sOsc3", "dFbFreq", 14), **R159)
wood("012 Charred Plank", 700, 89, 24, key=80, mixDrive=30, ch=("sNoise", "dFbAmt", 45),
     more=[("sNoteNum", 40, "dFbFreq")])

# --- B. surface harmonics: Plaits Modal (material) / String through the loop
def surface(name, model=13, harm=25, timbre=30, morph=45, fb=70, fbOff=0, cut=1600,
            ch=("sNoise", "dFbFreq", 14), kb=("sNoteNum", 50, "dO3Harm"), more=(), pr=(40, "dO3Morph"), **kw):
    snd(name, ch, [kb] + list(more), pr, exc=False, base=PERC,
        **{**dict(o3Model=model, o3Harm=harm, o3Timbre=timbre, o3Morph=morph, o3Level=100, o3Trig=0, fbFreq=36 + fbOff, fbKey=100, fbLevel=fb, lpfFreq=hz(cut)), **kw})

surface("013 Surface Wood", harm=15, timbre=30, morph=40, fb=70)
surface("014 Surface Bark", harm=8, timbre=20, morph=30, fb=82, fbOff=-12, ch=("sOsc3", "dFbFreq", 10))
surface("015 Surface Gourd", harm=30, timbre=25, morph=55, fb=75, cut=900, ch=("sOsc3", "dFilter", 40))
surface("016 Surface Reed Mat", harm=12, timbre=45, morph=25, fb=60, ch=("sNoise", "dFbAmt", 50))
surface("017 Surface Burl", harm=22, timbre=22, morph=60, fb=78, fbOff=-5, ch=("sNoise", "dFbFreq", 20))
surface("018 Surface Driftwood", harm=35, timbre=30, morph=50, fb=65, ch=("sOsc3", "dDtAll", 8),
        dTime1=64, dLevel1=55, dFb1=80, dTime2=75, dLevel2=35)
surface("019 Surface Hollow Stump", harm=18, timbre=18, morph=70, fb=88, fbOff=-12, cut=700,
        ch=("sNoise", "dFbFreq", 12))
surface("020 Surface Rosin", harm=40, timbre=35, morph=45, fb=72, ch=("sOsc3", "dFbAmt", 45))
surface("021 Bamboo String", model=12, harm=15, timbre=30, morph=40, fb=75, ch=("sNoise", "dFbFreq", 12), more=[KB_LVL])
surface("022 Gut Snap", model=12, harm=30, timbre=45, morph=35, fb=72, cut=2200, ch=("sOsc3", "dFbFreq", 10), more=[KB_LVL])
surface("023 Dry Sitar Wood", model=12, harm=55, timbre=40, morph=45, fb=70, ch=("sNoise", "dFbAmt", 45), more=[KB_LVL])
surface("024 Bent Twig", model=12, harm=45, timbre=30, morph=35, fb=85, fbOff=7, ch=("sOsc3", "dFilter", 35),
        kb=("sNoteNum", -40, "dO3Harm"))
surface("025 Surface Hull", harm=5, timbre=15, morph=65, fb=90, fbOff=-24, cut=500, ch=("sNoise", "dFbFreq", 8))
surface("026 Surface Carved Bowl", harm=45, timbre=20, morph=75, fb=80, fbOff=12, ch=("sOsc3", "dFbFreq", 6),
        kb=("sNoteNum", 40, "dO3Timbre"))

# --- C. hand drums: wooden shells and skins. The filter envelope (not on
# the filter: LPF Env Amount 0) bends the loop at the strike; pressure tightens
# the head (pitch up, talking drum)
def drum(name, cut, fb, key=60, drop=15, exc=30, fbOff=0, ch=("sNoise", "dFbFreq", 14), more=(),
         pr=(30, "dFbFreq"), **kw):
    snd(name, ch, [("sFiltEnv", drop, "dFbFreq")] + list(more), pr, base=PERC, mallet=None if more else 55,
        **{**dict(fbFreq=36 + fbOff, fbKey=key, fbLevel=fb, lpfFreq=hz(cut), lpfEnvAmt=0, lpfDecay=40, lpfSustain=0, lpfRelease=40, e3Decay=exc, e3Release=exc,
        lpfKeyAmt=0), **kw})

drum("027 Frame Drum Dark", 450, 84, key=50, drop=10, fbOff=-12, ch=("sNoise", "dFbFreq", 22))
drum("028 Talking Log", 700, 88, key=70, drop=18, ch=("sOsc3", "dFbFreq", 18), pr=(40, "dFbFreq"), **R159)
drum("029 Djembe Shell", 900, 80, drop=12, exc=24, ch=("sNoise", "dFilter", 25))
drum("030 Udu Pot", 350, 92, key=70, drop=-8, fbOff=-12, ch=("sOsc3", "dFilter", 45), pr=(35, "dFbFreq"), **SUB)
drum("031 Barrel Drum", 400, 86, key=40, drop=14, fbOff=-12, exc=34, ch=("sNoise", "dFbAmt", 40))
drum("032 Bark Tom", 600, 85, drop=20, ch=("sNoise", "dFbFreq", 26))
drum("033 Bongo Hollow", 1200, 82, key=70, drop=8, fbOff=7, exc=22, ch=("sOsc3", "dFbFreq", 16), **R213)
drum("034 Kanjira Dust", 1500, 78, drop=25, exc=20, ch=("sNoise", "dFbAmt", 55))
drum("035 Tabla Wood", 1000, 91, key=80, drop=6, exc=20, lpfRes=20, ch=("sOsc3", "dFbFreq", 8),
     pr=(45, "dFbFreq"), **R213)
drum("036 Log Gong", 300, 94, key=50, drop=-5, fbOff=-24, exc=40, ch=("sOsc3", "dFbFreq", 10), **R276)

# --- D. pings: the Curtis filter itself rings (resonance, 1:1 key tracking),
# the loop adds a body under it
def ping(name, f, res, fb=50, fbOff=0, exc=18, ch=("sNoise", "dFilter", 20), more=(KB_HARD,), pr=(-35, "dRes"), **kw):
    snd(name, ch, more, pr, base=PERC,
        **{**dict(lpfFreq=hz(f), lpfRes=res, lpfKeyAmt=72, lpf4Pole=0, fbFreq=36 + fbOff, fbKey=100, fbLevel=fb, e3Decay=exc, e3Release=exc), **kw})

ping("037 Rosewood Ping", 262, 85, fb=55, fbOff=-12, ch=("sOsc3", "dFilter", 30), **R276)
ping("038 Claves Ping", 900, 90, fb=40, exc=14)
ping("039 Click Gourd", 400, 80, fb=70, fbOff=-12, ch=("sNoise", "dFbAmt", 40))
ping("040 Knuckle", 180, 75, fb=60, exc=22, ch=("sOsc3", "dFilter", 25), o3Shape=1, o3Freq=55)
ping("041 Chopstick", 1500, 88, fb=45, fbOff=12, exc=14, ch=("sNoise", "dFbFreq", 15))
ping("042 Cricket Wood", 1200, 92, fb=50, ch=("sOsc3", "dFilter", 60), **R10)
ping("043 Hollow Key", 330, 84, fb=80, ch=("sOsc3", "dFbFreq", 10), **R4)
ping("044 Wet Wood Drop", 500, 93, fb=60, lpfEnvAmt=25, lpfDecay=40, lpfSustain=0, ch=("sNoise", "dFilter", 35))

# --- E. bodies: the global delay as a fixed wooden box (its modes do not
# follow the keys, like a real body); the slide modulates the box at audio rate
def body(name, t1, t2, dfb=82, cut=800, fb=80, fbOff=0, exc=26, ch=("sOsc3", "dDtAll", 6), more=(KB_RING,),
         pr=(30, "dFbAmt"), **kw):
    kw.setdefault("o3Shape", 1)
    snd(name, ch, more, pr, base=PERC,
        **{**dict(dTime1=t1, dLevel1=60, dTime2=t2, dLevel2=40, dFb1=dfb, fbFreq=36 + fbOff, fbKey=100, fbLevel=fb, lpfFreq=hz(cut), e3Decay=exc, e3Release=exc), **kw})

body("045 Resonator Box", 70, 77)
body("046 Cello Body Knock", 74, 81, cut=500, fb=75, fbOff=-12, **R276)
body("047 Crate", 58, 65, dfb=70, cut=1200, ch=("sNoise", "dDtAll", 4))
body("048 Piano Lid Knock", 82, 90, dfb=88, cut=600, fb=70, exc=30)
body("049 Hollow Door", 86, 93, dfb=80, cut=400, fb=72, fbOff=-12, exc=34, ch=("sNoise", "dDtAll", 3))
body("050 Cistern Wood", 94, 99, dfb=92, cut=700, fb=85, **R159)
body("051 Drawer Slam", 62, 71, dfb=75, cut=900, fb=65, exc=22, dFb2=15)
body("052 Guitar Body Tap", 66, 73, dfb=84, cut=1400, fb=88, exc=20, **R213)

# --- F. rattles: grains (Plaits Particle / Noise) through the loop
def rattle(name, model=11, harm=50, timbre=60, morph=40, fb=80, cut=1500, fbOff=0, ch=("sNoise", "dFbAmt", 50),
           more=(("sNoteNum", 50, "dO3Timbre"),), pr=(40, "dO3Harm"), **kw):
    kw.setdefault("vcaDecay", 80)
    snd(name, ch, more, pr, exc=False, base=PERC,
        **{**dict(o3Model=model, o3Harm=harm, o3Timbre=timbre, o3Morph=morph, o3Level=100, o3Trig=0, fbFreq=36 + fbOff, fbKey=100, fbLevel=fb, lpfFreq=hz(cut)), **kw})

rattle("053 Seed Rattle", harm=60, timbre=70, fb=70)
rattle("054 Rainstick Wood", harm=80, timbre=85, morph=60, fb=86, vcaDecay=92, vcaRelease=92)
rattle("055 Beetle Shell", model=10, harm=40, timbre=70, morph=60, fb=82, cut=1100, ch=("sOsc3", "dFbFreq", 12))
rattle("056 Bark Shaker", model=10, harm=55, timbre=85, morph=30, fb=60, cut=2200, ch=("sNoise", "dFbFreq", 25))
rattle("057 Termites", harm=70, timbre=90, morph=20, fb=88, fbOff=-12, ch=("sOsc3", "dFbFreq", 15),
       more=[("sNoteNum", 50, "dO3Timbre"), KB_LVL])
rattle("058 Dry Leaves Hit", model=10, harm=70, timbre=60, morph=20, fb=55, cut=3000, vcaDecay=72)
rattle("059 Gravel Box", harm=30, timbre=75, morph=70, fb=80, cut=600, fbOff=-12)
rattle("060 Bead Curtain", harm=90, timbre=95, morph=50, fb=75, cut=2500, fbOff=12, ch=("sOsc3", "dFilter", 30),
       more=[("sNoteNum", 50, "dO3Timbre"), KB_LVL])

# --- G. friction: pressure bows / rubs (noise into the loop and keeps the
# VCA open), the strike still knocks
def friction(name, cut, fb, fbOff=0, ch=("sNoise", "dFbAmt", 45), bow=60, **kw):
    snd(name, gentle(ch), [("sPressure", bow, "dNoiseLvl")], None, base=PERC,
        **{**dict(fbFreq=36 + fbOff, fbKey=100, fbLevel=fb, lpfFreq=hz(cut), vcaDecay=72, vcaRelease=60, lpfKeyAmt=0), **kw})

friction("061 Scraped Log", 1600, 94)
friction("062 Bowed Plank", 1400, 95, ch=("sOsc3", "dFbFreq", 8), **R276)
friction("063 Creak Door", 1800, 94, fbOff=-12, ch=("sNoise", "dFbFreq", 35))
friction("064 Friction Drum", 1200, 96, ch=("sNoise", "dFbAmt", 45), bow=70)
friction("065 Rubbed Gourd", 1500, 95, fbOff=-12, ch=("sOsc3", "dFilter", 40), **SUB)
friction("066 Guiro Dark", 2000, 86, l1Freq=78, l1Shape=3, l1Amt=60, l1Dest="dNoiseLvl", ch=("sNoise", "dFbFreq", 25))

# --- H. keyboard maps: every key a different object (loops only partly
# key-tracked, material / damping / exciter swept along the keys)
surface("067 Wood Kit Map", harm=0, timbre=25, morph=45, fb=75, kb=("sNoteNum", 99, "dO3Harm"),
        more=[("sNoteNum", -35, "dFbAmt")], fbKey=40)
wood("068 Junk Wood Map", 600, 90, key=30, more=[("sNoteNum", 60, "dFilter")], lpfKeyAmt=0)
rattle("069 Forest Floor Map", harm=40, timbre=20, morph=40, fb=78, more=[("sNoteNum", 80, "dO3Timbre"),
       ("sNoteNum", -40, "dFbAmt")], fbKey=50)
ping("070 Workshop Map", 400, 84, fb=60, lpfKeyAmt=30, more=[("sNoteNum", 60, "dFbFreq")], fbKey=20)
surface("071 Bone Map", model=12, harm=0, timbre=40, morph=40, fb=80, kb=("sNoteNum", 90, "dO3Harm"),
        fbKey=60)
wood("072 Hollow Map", 500, 94, 30, key=20, lpfKeyAmt=0, more=[("sNoteNum", 70, "dFbFreq")])

# ---------------------------------------------------------------------------
# BASSES (073-088). MPE mono = 1 voice, Last Retrig (each note steals the
# voice and re-plucks; releasing goes back to the held note with its own
# expression) or Last legato with glide (bowed). The others: poly 4, choke.
BASSM = dict(PERC, voices=1, vcaDecay=92, vcaRelease=60, hpfFreq=8)
BASSP = dict(BASSM, voices=4)
BOWED = dict(BASSM, keyMode=4, o1Glide=25, vcaAttack=30, vcaSustain=100, vcaRelease=55, noiseVol=6)

snd("073 Upright Wood", ("sNoise", "dFbFreq", 8), [KB_RING], (25, "dFilter"), base=BASSM,
    fbFreq=36, fbKey=100, fbLevel=96, lpfFreq=hz(450), e3Decay=30)
snd("074 Log Bass", ("sOsc3", "dFbFreq", 20), [KB_RING], (30, "dFbAmt"), base=BASSM, fbFreq=36, fbKey=100,
    fbLevel=93, lpfFreq=hz(300), e3Decay=34, **R276)
snd("075 Box Bass", ("sOsc3", "dDtAll", 5), [KB_RING], (30, "dFbAmt"), base=BASSP, fbFreq=36, fbKey=100, fbLevel=92,
    lpfFreq=hz(400), e3Decay=30, dTime1=74, dLevel1=55, dTime2=82, dLevel2=35, dFb1=80, o3Shape=1)
snd("076 Plucked Gut Bass", ("sNoise", "dFbFreq", 10), [("sNoteNum", 40, "dO3Harm"), KB_LVL], (35, "dO3Morph"),
    exc=False, base=BASSM, o3Model=12, o3Harm=10, o3Timbre=30, o3Morph=60, o3Level=100, fbFreq=36, fbKey=100,
    fbLevel=80, lpfFreq=hz(900))
snd("077 Bowed Bass", ("sOsc3", "dFbFreq", 3), [("sPressure", 30, "dFbAmt")], (70, "dNoiseLvl"), base=BOWED,
    fbFreq=36, fbKey=100, fbLevel=98, lpfFreq=hz(2400), lpfRes=35, **R276)
snd("078 Membrane Bass", ("sNoise", "dFbFreq", 25), [("sFiltEnv", 20, "dFbFreq")], (30, "dFbFreq"), base=BASSM,
    fbFreq=36, fbKey=100, fbLevel=95, lpfFreq=hz(250), lpfEnvAmt=0, lpfDecay=45, lpfSustain=0, e3Decay=36)
snd("079 Surface Bass", ("sOsc3", "dFbAmt", 35), [("sNoteNum", 40, "dO3Harm")], (40, "dO3Morph"), exc=False,
    base=BASSP, o3Model=13, o3Harm=5, o3Timbre=20, o3Morph=70, o3Level=100, fbFreq=36, fbKey=100, fbLevel=85,
    lpfFreq=hz(600))
snd("080 String Bass Pluck", ("sNoise", "dFbAmt", 40), [("sNoteNum", 30, "dO3Timbre"), KB_LVL], (40, "dO3Morph"),
    exc=False, base=BASSM, o3Model=12, o3Harm=25, o3Timbre=20, o3Morph=50, o3Level=100, fbFreq=24, fbKey=100,
    fbLevel=70, lpfFreq=hz(700))
snd("081 Kalimba Bass", ("sOsc3", "dFilter", 25), [KB_RING], (-30, "dRes"), base=BASSP, lpfFreq=hz(130),
    lpfRes=78, lpfKeyAmt=72, lpf4Pole=0, fbFreq=24, fbKey=100, fbLevel=80, e3Decay=22, **R540)
snd("082 Thumb Bass", ("sNoise", "dFbFreq", 25), [KB_RING], (30, "dFilter"), base=BASSM, fbFreq=36, fbKey=100,
    fbLevel=92, lpfFreq=hz(250), e3Decay=40)
snd("083 Bass Marimba", ("sNoise", "dFbAmt", 35), [("sNoteNum", 40, "dO3Harm")], (40, "dO3Morph"), exc=False,
    base=BASSP, o3Model=13, o3Harm=20, o3Timbre=25, o3Morph=55, o3Level=100, fbFreq=36, fbKey=100, fbLevel=80,
    lpfFreq=hz(800))
snd("084 Chaos Bass", ("sOsc3", "dFbFreq", 30), [KB_RING], (30, "dFbAmt"), base=BASSM, fbFreq=36, fbKey=100,
    fbLevel=94, lpfFreq=hz(400), e3Decay=30, **R159)
snd("085 Washtub Bass", ("sNoise", "dFbFreq", 22), [("sPressure", 25, "dFbAmt")], (35, "dFbFreq"), base=BASSM,
    fbFreq=36, fbKey=100, fbLevel=95, lpfFreq=hz(350), e3Decay=34)
snd("086 Berimbau", ("sOsc3", "dFbAmt", 45), [("sNoteNum", 30, "dFilter")], (35, "dFilter"), base=BASSM,
    fbFreq=36, fbKey=100, fbLevel=93, lpfFreq=hz(300), lpfRes=40, e3Decay=22, **R4)
snd("087 Hollow Body Bass", ("sNoise", "dDtAll", 3), [KB_RING], (30, "dFbAmt"), base=BASSP, fbFreq=36, fbKey=100,
    fbLevel=92, lpfFreq=hz(380), e3Decay=30, dTime1=78, dLevel1=55, dTime2=86, dLevel2=35, dFb1=85)
snd("088 Didgeridoo Wood", ("sNoise", "dFbAmt", 40), [("sPressure", 40, "dRes"), ("sLfo1", 0, "dFilter")],
    (60, "dNoiseLvl"), base=BOWED, fbFreq=36, fbKey=100, fbLevel=99, lpfFreq=hz(2000), lpfRes=38,
    l1Freq=40, l1Amt=8, l1Dest="dFilter")

# ---------------------------------------------------------------------------
# MALLETS & PLUCKS (089-100): MPE poly 8, choke per key
MAL = dict(PERC, voices=8, vcaDecay=86, vcaRelease=84)
snd("089 Dark Marimba", ("sOsc3", "dFbFreq", 6), [KB_RING], (35, "dFilter"), base=MAL, fbFreq=36, fbKey=100,
    fbLevel=92, lpfFreq=hz(1000), e3Decay=32, **R4)
snd("090 Balafon Buzz", ("sNoise", "dFbAmt", 50), [KB_RING], (30, "dFbAmt"), base=MAL, fbFreq=36, fbKey=100,
    fbLevel=90, lpfFreq=hz(1300), e3Decay=28, dTime1=60, dLevel1=40, dFb1=70)
snd("091 Kalimba Wood", ("sOsc3", "dFilter", 25), [KB_RING], (-30, "dRes"), base=MAL, lpfFreq=hz(262),
    lpfRes=74, lpfKeyAmt=72, lpf4Pole=0, fbFreq=36, fbKey=100, fbLevel=82, e3Decay=20, **R540)
snd("092 Mbira Buzz", ("sNoise", "dFbAmt", 45), [("sNoteNum", 30, "dO3Harm"), KB_LVL], (40, "dO3Morph"), exc=False,
    base=MAL, o3Model=12, o3Harm=40, o3Timbre=35, o3Morph=50, o3Level=100, fbFreq=36, fbKey=100, fbLevel=65,
    lpfFreq=hz(2000))
snd("093 Koto Wood", ("sNoise", "dFbFreq", 8), [("sNoteNum", 20, "dO3Timbre"), KB_LVL], (30, "dFbFreq"), exc=False,
    base=MAL, o3Model=12, o3Harm=10, o3Timbre=45, o3Morph=55, o3Level=100, fbFreq=36, fbKey=100, fbLevel=55,
    lpfFreq=hz(2500))
snd("094 Bamboo Harp", ("sNoise", "dFbFreq", 10), [KB_RING], (30, "dFbAmt"), base=MAL, fbFreq=36, fbKey=100,
    fbLevel=95, lpfFreq=hz(2000), lpf4Pole=0, e3Decay=20)
snd("095 Tingklik", ("sOsc3", "dFbFreq", 8), [("sNoteNum", 30, "dO3Harm")], (40, "dO3Morph"), exc=False, base=MAL,
    o3Model=13, o3Harm=30, o3Timbre=35, o3Morph=50, o3Level=100, fbFreq=48, fbKey=100, fbLevel=70, lpfFreq=hz(2200))
snd("096 Rosewood Xylo", ("sOsc3", "dFilter", 20), [KB_RING], (-30, "dRes"), base=MAL, lpfFreq=hz(262),
    lpfRes=80, lpfKeyAmt=72, fbFreq=36, fbKey=100, fbLevel=70, e3Decay=16, **R276)
snd("097 Log Harp", ("sOsc3", "dDtAll", 5), [KB_RING], (30, "dFbAmt"), base=MAL, fbFreq=36, fbKey=100,
    fbLevel=96, lpfFreq=hz(1200), e3Decay=22, dTime1=70, dLevel1=50, dTime2=79, dLevel2=30, dFb1=80, o3Shape=1)
snd("098 Plucked Box", ("sNoise", "dDtAll", 3), [("sNoteNum", 30, "dO3Timbre"), KB_LVL], (40, "dO3Morph"), exc=False,
    base=MAL, o3Model=12, o3Harm=20, o3Timbre=30, o3Morph=45, o3Level=100, fbFreq=36, fbKey=100, fbLevel=60,
    lpfFreq=hz(1600), dTime1=66, dLevel1=55, dTime2=73, dLevel2=35, dFb1=82)
snd("099 Thumb Piano Low", ("sNoise", "dFilter", 20), [KB_RING], (-30, "dRes"), base=MAL, lpfFreq=hz(262),
    lpfRes=75, lpfKeyAmt=72, lpf4Pole=0, fbFreq=24, fbKey=100, fbLevel=80, e3Decay=24)
snd("100 Gourd Marimba", ("sOsc3", "dFilter", 30), [("sNoteNum", 40, "dO3Harm")], (40, "dO3Morph"), exc=False,
    base=MAL, o3Model=13, o3Harm=15, o3Timbre=25, o3Morph=60, o3Level=100, fbFreq=36, fbKey=100, fbLevel=78,
    lpfFreq=hz(900))

# ---------------------------------------------------------------------------
# BOWED PADS & DRONES (101-116): MPE poly 8. A little noise bows the loop all
# the time (feedback near or past self-oscillation), pressure = bow pressure,
# slide = audio-rate roughness, a slow LFO makes the loop breathe
PAD = dict(voices=8, keyMode=4, vcaAttack=62, vcaDecay=80, vcaSustain=100, vcaRelease=78, vcaVel=20, lpfVel=15,
           lpfKeyAmt=50, hpfFreq=12, cvNoise=20, noiseVol=10, l1Freq=30, l1Amt=2, l1Dest="dFbFreq", lpfRes=35)

# Built on "109 Choir of Logs" (the one that sings): the filter resonance
# (30-40) lifts the loop gain around the cutoff, so the loop keeps singing on
# the whole keyboard, with or without pressure / slide (a loop that only just
# reaches self-oscillation flips between a tone and a breath 20 dB lower).
# osc 3 (a sine, never heard) moves the cutoff at audio rate on the slide.
def bowed(name, cut=2800, res=35, fb=97, fbOff=0, ch=("sOsc3", "dFilter", 20), more=(), pr=(50, "dNoiseLvl"), **kw):
    kw.setdefault("o3Shape", 1)
    kw.setdefault("o3Freq", 60)
    snd(name, gentle(ch), list(more), pr, exc=False, base=PAD, vel=(-30, "dE2a"),
        **{**dict(fbFreq=36 + fbOff, fbKey=100, fbLevel=fb, lpfFreq=hz(cut), lpfRes=res), **kw})

bowed("101 Bowed Forest", 2600, 32, o3Freq=55)
bowed("102 Hollow Wind", 2400, 30, noiseVol=30, ch=("sNoise", "dFbAmt", 40))
bowed("103 Cello Wood Drone", 2400, 38, fbOff=-12, ch=("sOsc3", "dFbFreq", 6), **R276)
bowed("104 Breath Bamboo", 3200, 30, fbOff=12, noiseVol=25)
bowed("105 Bowed Plank Pad", 2800, 35, dTime1=70, dLevel1=40, dTime2=82, dLevel2=30, dFb1=85, **R159)
bowed("106 Resin", 2600, 40, fb=99, ch=("sNoise", "dFbAmt", 40))
bowed("107 Shakuhachi Air", 3600, 28, fbOff=12, noiseVol=35, ch=("sNoise", "dFbAmt", 40))
bowed("108 Monastery Wood", 2400, 35, fbOff=-12, dTime1=90, dLevel1=50, dTime2=99, dLevel2=40, dFb1=90)
bowed("109 Choir of Logs", 2800, 35)
bowed("110 Dust Drone", 2400, 40, fb=99, fbOff=-12, noiseVol=18, ch=("sNoise", "dFbAmt", 40))
bowed("111 Night Insects", 3500, 30, ch=("sOsc3", "dFbAmt", 60), more=[("sNoteNum", 40, "dFilter")], **R10)
bowed("112 Wind Through Slats", 2200, 30, fb=99, noiseVol=40, ch=("sNoise", "dFilter", 30), l1Amt=6)
snd("113 Surface Drone", ("sNoise", "dFbFreq", 4), [("sNoteNum", 50, "dO3Harm")], (40, "dO3Timbre"), exc=False,
    base=PAD, vel=(-30, "dE2a"), o3Model=13, o3Harm=20, o3Timbre=30, o3Morph=80, o3Level=100, o3Trig=1,
    noiseVol=0, fbFreq=36, fbKey=100, fbLevel=95, lpfFreq=hz(2600))
bowed("114 Bowed Gourd", 2600, 35, ch=("sOsc3", "dFilter", 30), **SUB)
bowed("115 Earth Hum", 2400, 40, fb=98, fbOff=-24, noiseVol=14)
bowed("116 Root Cellar", 2600, 35, fb=96, dTime1=86, dLevel1=45, dTime2=94, dLevel2=35, dFb1=88, dFb2=10,
      ch=("sOsc3", "dDtAll", 4))

# ---------------------------------------------------------------------------
# LEADS (117-120): MPE mono legato (1 voice, Last, glide), bowed / blown
LEAD = dict(PAD, voices=1, keyMode=4, o1Glide=22, vcaAttack=40, vcaRelease=60, l1Amt=0, l1Freq=84, l1Dest="dFbFreq")
def lead(name, cut, fb=97, ch=("sNoise", "dFbAmt", 40), **kw):
    snd(name, gentle(ch), [("sPressure", 25, "dFbAmt"), ("sPressure", 6, "dL1a")], (55, "dNoiseLvl"), exc=False,
        base=LEAD,
        **{**dict(fbFreq=36, fbKey=100, fbLevel=fb, lpfFreq=hz(cut)), **kw})

lead("117 Bowed Wood Lead", 2600, ch=("sOsc3", "dFbFreq", 8), **R276)
lead("118 Bamboo Flute", 2800, fb=96, noiseVol=30, lpfRes=30, ch=("sNoise", "dFbFreq", 20))
lead("119 Erhu Wood", 2600, fb=98, lpfRes=35)
lead("120 Throat Gourd", 2400, fb=96, lpfRes=40, ch=("sOsc3", "dFilter", 30), **SUB)

# ---------------------------------------------------------------------------
# SEQUENCES (121-128): hold a key, the sequencer plays the resonators (host
# tempo when the transport runs). Poly, choke per key.
SEQ = dict(PERC, seqOn=1, trigMode=4, clockDiv=6, bpm=110)
R = 101  # end of a sequence
snd("121 Seq Log Ritual", ("sNoise", "dFbFreq", 14), [KB_RING], (30, "dFbAmt"), base=SEQ, fbFreq=36, fbKey=100,
    fbLevel=90, lpfFreq=hz(700), e3Decay=28, s1Dest="dFbFreq", s2Dest="dFilter",
    seq={1: [0, 0, 15, 0, 25, 0, 10, 0, 0, 15, 0, 25, 35, 0, 10, 0], 2: [0, 25, 10, 25, 0, 25, 25, 10]})
snd("122 Seq Rattle Pulse", ("sNoise", "dFbAmt", 50), [("sNoteNum", 50, "dO3Timbre")], (40, "dO3Harm"),
    exc=False, base=SEQ, o3Model=11, o3Harm=60, o3Timbre=70, o3Morph=40, o3Level=100, fbFreq=36, fbKey=100,
    fbLevel=75, lpfFreq=hz(1500), clockDiv=7, s1Dest="dO3Timbre", s2Dest="dFilter",
    seq={1: [0, 30, 10, 50, 0, 20, 40, 10], 2: [20, 0, 10, 0, 30, 0, 10, 5]})
snd("123 Seq Talking Drum", ("sNoise", "dFbFreq", 25), [("sFiltEnv", 15, "dFbFreq")], (35, "dFbFreq"), base=SEQ,
    fbFreq=36, fbKey=70, fbLevel=88, lpfFreq=hz(700), lpfEnvAmt=0, lpfDecay=40, lpfSustain=0, e3Decay=28,
    s1Dest="dFbFreq", seq={1: [0, 10, 0, 20, 5, 0, 15, 30, 0, 10, 0, 20, 5, R]})
snd("124 Seq Marimba Walk", ("sOsc3", "dFbFreq", 6), [KB_RING], (35, "dFilter"), base=SEQ, fbFreq=36, fbKey=100,
    fbLevel=92, lpfFreq=hz(1000), e3Decay=32, s1Dest="dFbFreq", clockDiv=7,
    seq={1: [0, 6, 14, 25, 14, 6, 0, 19, 25, 30, 25, 19], 2: [0]}, **R4)
snd("125 Seq Termite Clock", ("sOsc3", "dFbFreq", 15), [("sNoteNum", 50, "dO3Timbre")], (40, "dO3Harm"),
    exc=False, base=SEQ, o3Model=11, o3Harm=70, o3Timbre=90, o3Morph=20, o3Level=100, fbFreq=24, fbKey=100,
    fbLevel=88, lpfFreq=hz(1500), clockDiv=8, s1Dest="dFbFreq", seq={1: [0, 25, 0, 12, 0, 25, 6, 12, R]})
snd("126 Seq Hollow Steps", ("sOsc3", "dDtAll", 6), [KB_RING], (30, "dFbAmt"), base=SEQ, fbFreq=36, fbKey=100,
    fbLevel=80, lpfFreq=hz(800), e3Decay=26, dTime1=70, dLevel1=60, dTime2=77, dLevel2=40, dFb1=82, o3Shape=1,
    s1Dest="dFbFreq", s2Dest="dFilter", seq={1: [0, 0, 12, 0, 7, 0, 19, 0], 2: [0, 20, 0, 40, 0, 20, 10, 30]})
snd("127 Seq Bowed Pulse", ("sNoise", "dFbFreq", 12), [("sPressure", 30, "dFbAmt")], (50, "dNoiseLvl"),
    base=dict(SEQ, vcaDecay=70, noiseVol=8), fbFreq=36, fbKey=100, fbLevel=96, lpfFreq=hz(600), e3Decay=40,
    s1Dest="dFbFreq", s2Dest="dFbAmt", clockDiv=7,
    seq={1: [0, 0, 12, 0, 0, 7, 0, 0, 12, 19, R], 2: [0, 10, 0, 20, 0, 10, 0, 30]})
snd("128 Seq Chaos Workshop", ("sOsc3", "dFbFreq", 25), [("sNoteNum", 60, "dFilter")], (30, "dFbAmt"), base=SEQ,
    fbFreq=36, fbKey=40, fbLevel=88, lpfFreq=hz(600), e3Decay=24, s1Dest="dFbFreq", s2Dest="dE3d", s3Dest="dM1Amt",
    seq={1: [0, 30, 10, 45, 5, 20, 40, 15, 0, 35], 2: [0, 20, 5, 30, 10], 3: [0, 0, 30, 0, 10, 0, 50]}, **R159)

# ---------------------------------------------------------------------------
def category(n):
    i = int(n[:3])
    return ("perc" if i <= 72 else "bass" if i <= 88 else "key" if i <= 100 else "pad" if i <= 116
            else "lead" if i <= 120 else "seq")

def xml(name, d):
    out = ['<?xml version="1.0" encoding="UTF-8"?>', "", f'<EvoPreset name="{name}" version="2">']
    for pid, (lo, hi, df) in PDEF.items():
        out.append(f'  <Param id="{pid}" value="{int(d.get(pid, df))}"/>')
    out.append("</EvoPreset>")
    return "\n".join(out) + "\n"

def render(exe, name, d, path, chord=False):
    cat = category(name)
    args = {k: v for k, v in d.items() if v != PDEF[k][2]}
    env = dict(os.environ, SR="48000", FLOAT="1", VEL="0.8", PRESS="0.6", PRESSRISE="0.4", SLIDE="0.5")
    if cat == "pad":
        # level per NOTE like the other categories (a chord adds ~6 dB)
        env["HOLD"], secs, note, extra = "2.5", "4", "48", (["chord=48,55,60,64"] if chord else []) + ["0.1"]
    elif cat in ("perc", "key"):
        env["HOLD"], secs, note, extra = "0.3", "3", "48", ["0.1", "1.4"]
    elif cat == "bass":
        env["HOLD"], secs, note, extra = "0.6", "2.5", "36", ["0.1", "1.0"]
    elif cat == "seq":
        env["HOLD"], secs, note, extra = "3", "3.5", "48", ["0.1"]
    else:
        env["HOLD"], secs, note, extra = "1.5", "3", "60", ["0.1"]
    cmd = [exe, "0", path, secs, note] + extra + [f"{k}={v}" for k, v in args.items()]
    subprocess.run(cmd, env=env, check=True, capture_output=True)
    raw = open(path, "rb").read()[44:]
    n = len(raw) // 4
    x = struct.unpack(f"<{n}f", raw[: n * 4])
    m = [(x[i] + x[i + 1]) * 0.5 for i in range(0, len(x) - 1, 2)]
    bad = any(v != v or abs(v) > 50 for v in x)
    peak = max(abs(v) for v in x) if x else 0
    w = 4800  # 100 ms windows: loudest short-term level
    best = 0.0
    for i in range(0, len(m) - w, w // 2):
        s = sum(v * v for v in m[i:i + w]) / w
        best = max(best, s)
    return math.sqrt(best), peak, bad

def play(exe, d, path, press, hold, secs=2.6, note=48, slide="0.5"):
    """one note, controller emulation, returns the mono signal"""
    args = {k: v for k, v in d.items() if v != PDEF[k][2]}
    env = dict(os.environ, SR="48000", FLOAT="1", VEL="0.8", HOLD=str(hold), SLIDE=slide, PRESS=str(press),
               PRESSRISE="0.3")
    subprocess.run([exe, "0", path, str(secs), str(note), "0.05"] + [f"{k}={v}" for k, v in args.items()],
                   env=env, check=True, capture_output=True)
    raw = open(path, "rb").read()[44:]
    n = len(raw) // 4
    x = struct.unpack(f"<{n}f", raw[: n * 4])
    return [(x[i] + x[i + 1]) * 0.5 for i in range(0, len(x) - 1, 2)]

def rms_db(m):
    return 10 * math.log10(sum(v * v for v in m) / max(len(m), 1) + 1e-18)

BODY_BELOW = 5  # dB: the body at full pressure sits this much under the strike

def calibrate_body(exe, name, d, path):
    """the body heard at full pressure sits BODY_BELOW dB under the strike
    (loudest 100 ms, no pressure). Too loud (a loop that sustains itself, grains
    that keep coming): less Pressure > VCA depth; too quiet: more of the BODY
    oscillators and noise"""
    keys = [k for k in ("o1Level", "o2Level", "noiseVol") if d.get(k, 0) > 0]
    strike = body = 0.0
    for _ in range(4):
        m0 = play(exe, d, path, 0.0, 2.0)
        strike = max(rms_db(m0[i:i + 4800]) for i in range(0, 48000, 2400))
        m1 = play(exe, d, path, 1.0, 2.0)
        body = rms_db(m1[int(1.3 * 48000):int(1.9 * 48000)])
        err = strike - BODY_BELOW - body
        if abs(err) < 1.5: break
        g = 10 ** (err / 20)
        if g < 1 and d["prAmt"] > 30: d["prAmt"] = max(30, round(d["prAmt"] * g))
        elif g < 1:
            for k in keys: d[k] = max(1, round(d[k] * g))
        elif d["prAmt"] < 99: d["prAmt"] = min(99, round(d["prAmt"] * g))
        else:
            for k in keys: d[k] = min(70, round(d[k] * g))
    return strike, body

def calibrate_chaos(exe, d, path):
    """sustained loops: the slide at its top (full chaos depth) must not make
    the tone collapse; the chaos depth (slide > mod 1 amount) is reduced until
    no note / pressure loses more than 6 dB against the slide half-way"""
    if not (d.get("m2Src") == S["sTimbre"] and d.get("m2Dest") == D["dM1Amt"]): return 0
    worst = 0.0
    for _ in range(5):
        worst = 0.0
        for note, press in ((36, 0.0), (48, 0.0), (48, 1.0), (72, 0.5)):
            mid = rms_db(play(exe, d, path, press, 2.4, note=note, slide="0.5")[int(1.3 * 48000):int(2.3 * 48000)])
            top = rms_db(play(exe, d, path, press, 2.4, note=note, slide="1.0")[int(1.3 * 48000):int(2.3 * 48000)])
            worst = max(worst, mid - top)
        if worst <= 6: break
        if d["m2Amt"] <= 3:
            if d["m1Src"] == S["sNoise"] and d["m1Dest"] == D["dFbAmt"]: break
            # this loop does not survive any modulation of its time / cutoff:
            # grain on the loop gain instead, which degrades gradually
            d["m1Src"], d["m1Dest"], d["m2Amt"] = S["sNoise"], D["dFbAmt"], 40
            continue
        d["m2Amt"] = max(3, round(d["m2Amt"] * 0.6))
    return worst

# loudest 100 ms (RMS dBFS) and peak targets per category: 3 dB of headroom
# under what one poly voice can reach, so chords stay clean
TARGET = {"bass": -19, "perc": -21, "pad": -19, "lead": -17, "key": -22, "fx": -22, "seq": -21}
PEAK = {"perc": -8, "key": -8, "seq": -7}

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--render", help="path of evo_render: test and level-match the bank")
    ap.add_argument("--out", default=os.path.expanduser("~/Library/Audio/Presets/evoPlugin/EvoPlugin"))
    ap.add_argument("--dry", action="store_true")
    a = ap.parse_args()
    assert len(BANK) == 128, len(BANK)
    names = [n for n, _ in BANK]
    assert len(set(names)) == 128 and all(int(n[:3]) == i + 1 for i, n in enumerate(names))
    problems = []
    if a.render:
        tmp = tempfile.mkdtemp()
        for name, d in BANK:
            if d.get("vcaSustain", 0) > 0 and d.get("prDest") != D["dVca"]:
                dd = dict(d, voiceVol=100)
                w = calibrate_chaos(a.render, dd, os.path.join(tmp, "c.wav"))
                for k in ("m1Src", "m1Dest", "m2Amt"): d[k] = dd[k]
                print(f"{name:32s} chaos depth {d['m2Amt']:3d}  worst drop at slide 1 {w:5.1f} dB", flush=True)
            if d.get("prDest") == D["dVca"]:
                dd = dict(d, voiceVol=100)
                st, bo = calibrate_body(a.render, name, dd, os.path.join(tmp, "b.wav"))
                for k in ("o1Level", "o2Level", "noiseVol", "prAmt"): d[k] = dd[k]
                print(f"{name:32s} body  press>vca {d['prAmt']:3d}  o1 {d['o1Level']:3d} o2 {d['o2Level']:3d} noise {d['noiseVol']:3d}"
                      f"  strike {st:6.1f} dB  body {bo:6.1f} dB", flush=True)
        for name, d in BANK:
            for _ in range(3):
                rms, peak, bad = render(a.render, name, d, os.path.join(tmp, "p.wav"))
                if bad or rms < 1e-5: break
                db = 20 * math.log10(rms)
                gain = 10 ** ((TARGET[category(name)] - db) / 20)
                gain = min(gain, 10 ** ((PEAK.get(category(name), -6) - 20 * math.log10(peak)) / 20))
                vol = max(5, min(100, round(d["voiceVol"] * gain)))
                if vol == d["voiceVol"]: break
                d["voiceVol"] = vol
            if category(name) == "pad":
                # a 4-note chord must keep 1 dB of headroom
                for _ in range(3):
                    _, cpk, _ = render(a.render, name, d, os.path.join(tmp, "p.wav"), chord=True)
                    if cpk < 0.89: break
                    d["voiceVol"] = max(5, round(d["voiceVol"] * 0.85 / cpk))
            status = "BROKEN" if bad else ("SILENT" if rms < 1e-5 else "")
            pk = 20 * math.log10(max(peak, 1e-9))
            if not status and d["voiceVol"] == 100 and 20 * math.log10(rms) < TARGET[category(name)] - 3 \
                    and pk < PEAK.get(category(name), -6) - 4:
                status = "QUIET"
            if not status and peak > 0.99: status = "CLIP"
            print(f"{name:32s} vol {d['voiceVol']:3d}  level {20*math.log10(max(rms,1e-9)):6.1f} dB"
                  f"  peak {20*math.log10(max(peak,1e-9)):6.1f} dB  {status}")
            if status: problems.append((name, status))
    if problems:
        print("problems:", problems)
    if a.dry: return
    os.makedirs(a.out, exist_ok=True)
    for name, d in BANK:
        with open(os.path.join(a.out, name + ".evopreset"), "w") as f:
            f.write(xml(name, d))
    print(f"wrote {len(BANK)} presets to {a.out}")

if __name__ == "__main__":
    main()
