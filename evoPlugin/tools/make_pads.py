#!/usr/bin/env python3
"""EvoPlugin bank 2: 128 pads (129-256, Bank Select 1), written as user presets.

  python3 tools/make_pads.py --render BUILD/evo_render [--out DIR] [--dry] [--only 140,200]

  mod wheel down  a CLEAN pad: every chaos routing is at zero depth
  mod wheel up    CHAOS: the wheel is the depth of coupled / random / audio-rate
                  modulations, never a simple brightness
  aftertouch      the pad BREATHES: pressure opens the amount of the amp
                  envelope (about +7 dB, in and out with the finger, no click and
                  nothing left hanging at the release) and one slot makes a subtle
                  timbre change. Breath (CC2) breathes the same way
  slide (CC74)    a little brightness; velocity: attack and level

  129-144 velvet (analog)     145-160 glass (sines)      161-176 strings
  177-192 voices              193-208 digital silk       209-224 air
  225-240 bowed loops         241-256 deep / drones

Each sound is measured through the offline renderer (see measure()): harmonicity
and steadiness with the wheel down, chaos with the wheel up, level of both,
aftertouch swell and timbre shift; the chaos depth and Volume are calibrated.
Needs numpy. The first bank (make_presets.py) is not touched.
"""
import argparse, math, os, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
import numpy as np
import make_presets as mp
from make_presets import D, S, PDEF, hz

mp.BANK.clear()
MW = "sModWheel"
CHAOS = {}   # name -> parameters that hold a chaos depth (scaled by the calibration)

BASE = dict(voiceMode=2, voices=8, keyMode=4, oscSlop=1, cvNoise=0, outPan=0, hpfFreq=10,
            vcaEnvAmt=45, vcaAttack=74, vcaDecay=80, vcaSustain=100, vcaRelease=78, vcaVel=20, lpfVel=10,
            lpfKeyAmt=40, lpfRes=8, lpf4Pole=1, lpfAttack=82, lpfDecay=88, lpfSustain=60, lpfRelease=80, lpfEnvAmt=8,
            chorusMode=1, chorusMix=60, l1Freq=18, l1Shape=5, l1Amt=3, l1Dest="dFilter",
            l2Freq=26, l2Shape=5, l2Amt=0, l3Freq=60, l4Freq=60)

def pad(name, src, ch, at, cut=1800, swell=56, **kw):
    """src: oscillators. ch: chaos recipe. at: (amount, dest) subtle timbre of the pressure"""
    d = dict(BASE, lpfFreq=hz(cut))
    d.update(src)
    for k, v in ch["kw"].items():
        if k in ("fbFreq", "fbKey") and "fbFreq" in src: continue   # the loop of the sound itself
        d[k] = v
    d.update(kw)
    slots = list(ch["slots"]) + [("sPressure", at[0], at[1])]
    d["brAmt"], d["brDest"] = swell, D["dE2Amt"]
    mp.P(name, mods=slots, pr=(swell, "dE2Amt"), vel=(-20, "dE2a"), mw=ch["mw"], sl=(8, "dFilter"), **d)
    CHAOS[name] = ["mwAmt"] + [f"m{i+1}Amt" for i, s in enumerate(slots) if s[0] == MW]

# ---------------------------------------------------------------------------
# SOURCES
def va(shape=0, shape2=None, det=6, lvl=42, o2=48, pan=28, w=0, w2=None, **kw):
    """osc 1 + 2, detuned by +-det cents, spread left / right"""
    return dict(dict(o1Shape=shape, o2Shape=shape if shape2 is None else shape2, o1Fine=-det, o2Fine=det, o1Level=lvl,
                     o2Level=lvl, o1Pan=-pan, o2Pan=pan, o2Freq=o2, o1Wave=w, o2Wave=w if w2 is None else w2), **kw)

def pw(width=45, depth=12, **kw):
    """two pulses with slow width modulation"""
    return va(3 + width, 3 + width - 8, l2Dest="dOAllPW", l2Amt=depth, **kw)

def sines(o3=48, o4=48, f3=-3, f4=3, l3=55, l4=45, pan=30, **kw):
    """osc 3 + 4 as computed sines (wave 1)"""
    return dict(dict(o1Level=0, o2Level=0, o3Shape=1, o4Shape=1, o3Freq=o3, o4Freq=o4, o3Fine=f3, o4Fine=f4,
                     o3Level=l3, o4Level=l4, o3Pan=-pan, o4Pan=pan), **kw)

def mi(model, h, t, m, det=4, o4=48, lvl=48, pan=32, model4=None, h4=None, t4=None, m4=None, l4=None, out=0, **kw):
    """Plaits engines on osc 3 + 4 (the same one by default), free running"""
    return dict(dict(o1Level=0, o2Level=0, o3Model=model, o4Model=model if model4 is None else model4, o3Harm=h,
                     o3Timbre=t, o3Morph=m, o4Harm=h if h4 is None else h4, o4Timbre=t if t4 is None else t4,
                     o4Morph=m if m4 is None else m4, o3Fine=-det, o4Fine=det, o4Freq=o4, o3Level=lvl,
                     o4Level=lvl if l4 is None else l4, o3Pan=-pan, o4Pan=pan, o3Trig=1, o4Trig=1, o3Out=out,
                     o4Out=out), **kw)

def plus(src, **kw): return dict(src, **kw)

# ---------------------------------------------------------------------------
# CHAOS: recipes. At wheel 0 each one is exactly silent (depths at 0).
def R(mw, slots=(), **kw):
    assert len(slots) <= 3
    return dict(mw=mw, slots=list(slots), kw=kw)

def xfm(a=38, b=32, wob=10, rate=58):
    """osc 3 and 4 modulate EACH OTHER in phase: a chaotic pair past ~index 1;
    a random LFO shifts the ratio"""
    return R((a, "dFM43"), [(MW, b, "dFM34"), (MW, wob, "dL3a")], l3Shape=4, l3Freq=rate, l3Dest="dO4Freq")

def core(dest="dFilter", depth=24, dest2="dOAllFreq", depth2=12, r3=55, r4=66, f3=30, f4=-45, fm=46):
    """hidden core: osc 3 and 4 (never heard, cross-modulated in chaos all the
    time) drive the cutoff / loop at audio rate and the pitch at control rate;
    the wheel lets them in"""
    return R((depth, "dM1Amt"), [("sOsc3", 0, dest), ("sOsc4", 0, dest2), (MW, depth2, "dM2Amt")], o3Shape=1,
             o4Shape=1, o3Freq=r3, o4Freq=r4, o3Fine=f3, o4Fine=f4, fm43=fm, fm34=fm - 4, o3Level=0, o4Level=0)

def net(a="dFilter", b="dOAllPW", da=28, db=45, f3=62, f4=71, s3=5, s4=5):
    """LFO 3 (a wandering sine) drives the speed of LFO 4: never repeats"""
    return R((da, "dL3a"), [(MW, db, "dL4a"), ("sLfo3", 99, "dL4f")], l3Shape=s3, l4Shape=s4, l3Freq=f3, l4Freq=f4,
             l3Dest=a, l4Dest=b)

def storm(t=55, h=45, p=15, rate=72, rate2=65, dt="dO3Timbre", dh="dO3Harm", dp="dO4Freq"):
    """Plaits engines: timbre pushed, harmonics jump at random on the left
    engine while the right one leaves the pitch"""
    return R((t, dt), [(MW, h, "dL3a"), (MW, p, "dL4a")], l3Shape=4, l4Shape=4, l3Freq=rate, l4Freq=rate2,
             l3Dest=dh, l4Dest=dp)

def loop(fb=88, jit=22, src="sNoise", off=0, jump=12, rate=68):
    """the tuned feedback loop wakes up, its time shaken at audio rate, while
    the oscillators jump away: they fight with a resonator that stays on the note"""
    return R((fb, "dFbAmt"), [(src, 0, "dFbFreq"), (MW, jit, "dM1Amt"), (MW, jump, "dL3a")], fbFreq=36 + off,
             fbKey=100, l3Shape=4, l3Freq=rate, l3Dest="dOAllFreq")

def tape(lvl=30, fb=85, wob=14, rate=84, shape=0, t1=105, t2=112):
    """the delay line fills up and its read heads run mad (three taps of 33 %
    and a feedback under 1: it can never run away)"""
    assert 3 * lvl * fb <= 8800
    return R((lvl, "dDaAll"), [(MW, fb, "dDFb1"), (MW, wob, "dL3a")], dTime1=t1, dTime2=t2, dTime3=94, l3Shape=shape,
             l3Freq=rate, l3Dest="dDtAll")

def scat(a=14, b=18, r3=70, r4=77, fast=10, da="dO1Freq", db="dO2Freq"):
    """each oscillator jumps on its own random clock"""
    return R((a, "dL3a"), [(MW, b, "dL4a"), (MW, fast, "dLAllf")], l3Shape=4, l4Shape=4, l3Freq=r3, l4Freq=r4,
             l3Dest=da, l4Dest=db)

def ring(rm=99, r4=61, f4=37, wob=30, rate=68, p=8, rate2=60):
    """osc 4 ring-modulates osc 3 and jumps around; osc 3 loses its pitch too"""
    return R((rm, "dRM43"), [(MW, wob, "dL3a"), (MW, p, "dL4a")], o4Model=0, o4Shape=1, o4Freq=r4, o4Fine=f4,
             o4Level=0, l3Shape=4, l3Freq=rate, l3Dest="dO4Freq", l4Shape=4, l4Freq=rate2, l4Dest="dO3Freq")

def scream(res=62, jump=26, rate=74, p=8, rate2=80):
    """the Curtis filter close to oscillation, cutoff and pitch sampled and held"""
    return R((res, "dRes"), [(MW, jump, "dL3a"), (MW, p, "dL4a")], l3Shape=4, l3Freq=rate, l3Dest="dFilter",
             l4Shape=4, l4Freq=rate2, l4Dest="dOAllFreq")

def spray(dest="dOAllFreq", depth=14, src="sNoise", l3dest="dFilter", j=20, rate=76):
    """noise on the pitch at control rate: the tone breaks into grains"""
    return R((depth, "dM1Amt"), [(src, 0, dest), (MW, j, "dL3a")], l3Shape=4, l3Freq=rate, l3Dest=l3dest)

def siren(depth=18, speed=60, dest="dOAllFreq", wander=40):
    """an LFO runs from a slow drift into the audio range, its speed thrown
    around by a random one"""
    return R((depth, "dL3a"), [(MW, speed, "dL3f"), (MW, wander, "dL4a")], l3Shape=0, l3Freq=40, l3Dest=dest,
             l4Shape=4, l4Freq=74, l4Dest="dL3f")

# ---------------------------------------------------------------------------
# 129-144 VELVET: the two analog oscillators, warm lowpass
pad("129 Velvet Dusk", va(0, det=6), core("dFilter", 24), (9, "dFilter"), 1300)
pad("130 Slow Amber", va(2, det=5, o3Shape=1, o3Freq=36, o3Level=25), scat(14, 18), (12, "dO3Lvl"), 1100)
pad("131 Soft Pulse", pw(44, 12), net("dFilter", "dOAllPW", 26, 60), (14, "dOAllPW"), 1500)
pad("132 Wool Blanket", va(1, 0, det=4), loop(90, 20), (8, "dFilter"), 900)
pad("133 Candle Room", va(2, det=8), scream(62, 24), (10, "dRes"), 1200)
pad("134 Copper Haze", va(0, 48, det=7), tape(30, 78, 18, 80), (8, "dFilter"), 1500, chorusMode=2)
pad("135 Old Cinema", va(0, det=10, pan=35), siren(16, 72), (6, "dL1a"), 1250, l1Freq=30)
pad("136 Honey Light", pw(40, 8, det=5), core("dFilter", 18, r3=61), (10, "dFilter"), 1700)
pad("137 Quiet Brass", va(0, det=4), core("dOAllFreq", 10, "dFilter", 20), (14, "dFilter"), 800, lpfEnvAmt=16)
pad("138 Moss", va(1, det=5, o2=36), spray("dOAllFreq", 14), (9, "dFilter"), 1400)
pad("139 Octave Veil", va(2, 1, det=3, o2=60), scat(20, 12, 76, 68), (14, "dO2Lvl"), 1800)
pad("140 Fifth Horizon", va(2, det=2, o2=55), net("dO2Freq", "dFilter", 14, 24), (7, "dFilter"), 1300)
pad("141 Plush", va(40, w=1, det=6), core("dFilter", 22, r3=43, r4=72), (10, "dOAllPW"), 1500)
pad("142 Sunday Fog", va(70, w=3, det=7), loop(88, 14, "sOsc3", off=-12), (8, "dFilter"), 1200, o3Shape=1, o3Freq=66, o3Fine=-45)
pad("143 Warm Static", pw(47, 6, det=9), scream(54, 30, 84), (30, "dSplit"), 1400)
pad("144 Embers", va(0, 2, det=8, o2=36), tape(30, 84, 10, 82), (9, "dFilter"), 1000)

# ---------------------------------------------------------------------------
# 145-160 GLASS: sines, cross FM, additive
pad("145 Still Water", sines(), xfm(38, 33), (22, "dFM43"), 4000)
pad("146 Glass Lake", sines(48, 60, l4=28), xfm(34, 35, 14), (12, "dO4Lvl"), 5000)
pad("147 Pale Moon", sines(48, 67, f4=2, l4=22), xfm(40, 27, 8, 66), (20, "dFM43"), 4500)
pad("148 Crystal Sleep", sines(48, 72, l4=18), ring(99, 72, 0, 30), (25, "dFM43"), 6000, o4Level=18)
pad("149 Frozen Bells", mi(3, 50, 20, 50, det=3), storm(60, 30, 10), (10, "dO3Timbre"), 5000)
pad("150 Ice Choir", mi(5, 20, 18, 30), storm(60, 60, 18), (10, "dO3Timbre"), 5000)
pad("151 Snow Blind", mi(5, 35, 25, 55, det=5), spray("dOAllFreq", 12), (9, "dO4Timbre"), 4000)
pad("152 Clear Morning", sines(48, 48, -6, 6, o1Shape=1, o1Level=25), xfm(44, 23, 6), (10, "dO1Lvl"), 3500)
pad("153 Lens", sines(48, 60, l4=30, o2Shape=1, o2Freq=36, o2Level=25), ring(99, 60, 0, 40, 74), (20, "dFM43"), 5000, o4Level=30)
pad("154 Halo", va(10, w=4, det=4), core("dOAllFreq", 10, "dFilter", 16), (14, "dOAllPW"), 4000)
pad("155 Mirror Pond", va(16, w=4, det=3, o2=60), scat(18, 24), (14, "dOAllPW"), 3500)
pad("156 Quartz", mi(18, 20, 12, 50), storm(70, 60, 11, 78), (9, "dO3Timbre"), 4500)
pad("157 Aurora", mi(5, 10, 30, 20, det=6, o4=60, l4=26), net("dO3Timbre", "dO4Harm", 50, 60), (8, "dO3Morph"), 5000)
pad("158 Thin Air", sines(60, 48, l3=30, l4=55), tape(30, 86, 18, 80), (20, "dFM34"), 6000)
pad("159 Opal", mi(2, 20, 12, 50), storm(80, 50, 12, 70, dp="dOAllFreq"), (9, "dO3Timbre"), 4000)
pad("160 White Room", sines(48, 55, f4=2, l4=26), xfm(42, 39, 20, 80), (12, "dO4Lvl"), 5000)

# ---------------------------------------------------------------------------
# 161-176 STRINGS
SM = 23
pad("161 String Orbit", mi(SM, 0, 35, 20), storm(60, 70, 15, 70), (9, "dO3Timbre"), 3500)
pad("162 Solina Cloud", va(0, det=9, pan=40), core("dFilter", 24, r3=51), (9, "dFilter"), 2400, chorusMode=3, chorusMix=90)
pad("163 Chamber", va(0, det=5, o2=60, o3Shape=1, o3Freq=48, o3Level=20), scat(12, 22), (12, "dO2Lvl"), 1800)
pad("164 Silver Bows", va(80, w=3, det=6), loop(90, 24, jump=11), (8, "dFilter"), 2600)
pad("165 Night Strings", va(0, det=7, o2=36), net("dFilter", "dO2Freq", 30, 14), (9, "dFilter"), 1300)
pad("166 Ensemble Ghost", mi(SM, 0, 45, 45, o4=36), tape(30, 82, 20, 76), (8, "dO3Morph"), 3000)
pad("167 Paper Violas", va(0, 48, det=6), siren(14, 80), (10, "dOAllPW"), 2000)
pad("168 Long Goodbye", va(0, det=8), tape(24, 88, 12, 72), (8, "dFilter"), 1500, vcaAttack=84, vcaRelease=88)
pad("169 Satin Section", mi(1, 50, 50, 20, det=6), storm(60, 40, 18, 74), (9, "dO3Morph"), 2400)
pad("170 High Strings", va(0, det=6, o2=60, lvl=36), scream(64, 22, 80), (9, "dFilter"), 3000, hpfFreq=34)
pad("171 Resin Pad", va(60, w=2, det=5), core("dFbFreq", 22), (12, "dOAllPW"), 2200, fbFreq=36, fbKey=100, fbLevel=35)
pad("172 Autumn Strings", va(0, 2, det=7), spray("dO1Freq", 24), (9, "dFilter"), 1600)
pad("173 Machine Garden", mi(SM, 0, 25, 70, det=7), net("dO3Timbre", "dO4Freq", 55, 12), (9, "dO4Timbre"), 3200)
pad("174 Tremolo Far", va(0, det=6), siren(24, 60, "dFilter"), (8, "dFilter"), 1500, l2Freq=74, l2Dest="dPan", l2Amt=12)
pad("175 Two Orchestras", va(0, det=12, pan=50), core("dF1Freq", 24, "dO2Freq", 16), (30, "dSplit"), 1800)
pad("176 Last Reel", va(2, 0, det=9), scat(8, 10, 84, 88, 16), (6, "dL1a"), 1400, l1Freq=44)

# ---------------------------------------------------------------------------
# 177-192 VOICES: formants, vowels
pad("177 Choir Ah", mi(4, 10, 35, 40), storm(50, 50, 12, 72), (8, "dO3Timbre"), 3000)
pad("178 Distant Nuns", mi(4, 5, 22, 55, det=6), tape(30, 84, 16, 80), (8, "dO3Morph"), 2200)
pad("179 Vowel Drift", mi(8, 0, 60, 70), scat(10, 16, 64, 70, 14, "dO3Freq", "dO4Freq"), (9, "dO3Morph"), 3000)
pad("180 Monks", mi(8, 5, 30, 10, o4=36), scat(12, 18, 72, 78, 14, "dO3Freq", "dO4Freq"), (6, "dO4Timbre"), 1800)
pad("181 Soft Ooh", mi(4, 0, 15, 30), ring(99, 63, 20, 36), (8, "dO3Timbre"), 1800, o1Shape=1, o1Level=25)
pad("182 Human Haze", mi(8, 10, 50, 50, det=8), spray("dOAllFreq", 14), (9, "dO4Morph"), 2600)
pad("183 Glass Throat", mi(4, 20, 45, 60), net("dO3Timbre", "dO4Freq", 60, 14, 70, 76), (8, "dO3Harm"), 3500)
pad("184 Lullaby", plus(mi(4, 0, 25, 45, lvl=36), o1Shape=1, o1Level=28), loop(88, 20), (9, "dO3Timbre"), 2000)
pad("185 Whispered Mass", mi(8, 0, 60, 70, noiseVol=1), spray("dOAllFreq", 16, l3dest="dO3Timbre", j=40), (3, "dNoiseLvl"), 2800)
pad("186 Evening Choir", mi(5, 45, 35, 60, det=7), storm(60, 70, 20, 62), (8, "dO3Morph"), 2500)
pad("187 Child Voices", mi(4, 15, 40, 35, o4=60, l4=30), scat(14, 18, da="dO3Freq", db="dO4Freq"), (9, "dO4Lvl"), 3500)
pad("188 Cathedral", mi(4, 5, 30, 50, o4=60, l4=26), tape(30, 88, 6, 70), (8, "dO3Timbre"), 2600, dLevel1=18, dLevel2=12, dFb1=45)
pad("189 Mouth of Stone", mi(8, 0, 20, 35, o4=36, det=5, o1Shape=1, o1Pan=0), loop(94, 30, jump=12), (8, "dO3Morph"), 1400, o1Level=30)
pad("190 Saints", mi(4, 25, 50, 20, det=5), scream(50, 26), (8, "dO4Timbre"), 2200)
pad("191 Lost Language", mi(8, 0, 65, 76), scat(16, 22, 84, 90, 20, "dO3Freq", "dO4Freq"), (10, "dO4Morph"), 3200)
pad("192 One Breath", mi(4, 0, 20, 60, noiseVol=1), siren(18, 85), (3, "dNoiseLvl"), 2000)

# ---------------------------------------------------------------------------
# 193-208 DIGITAL SILK: wavetable, terrain, phase distortion, chords in fifths
pad("193 Wavetable Silk", mi(6, 10, 20, 30), storm(60, 70, 20, 70), (9, "dO3Morph"), 3000)
pad("194 Blue Table", mi(6, 30, 35, 50, det=6), net("dO3Timbre", "dO4Morph", 60, 70), (9, "dO4Timbre"), 2500)
pad("195 Terrain Calm", mi(22, 20, 15, 50), storm(80, 60, 15, 68), (8, "dO3Timbre"), 3500)
pad("196 Rolling Hills", mi(22, 45, 20, 45, det=5), net("dO3Morph", "dO4Timbre", 50, 70, 75, 66), (8, "dO3Morph"), 3000)
pad("197 Phase Silk", mi(18, 10, 25, 40), storm(70, 80, 15, 82), (8, "dO3Timbre"), 2800)
pad("198 Neon Rain", mi(18, 35, 18, 55, det=7), tape(30, 86, 22, 80), (8, "dO4Timbre"), 3500)
pad("199 Folded Paper", mi(2, 35, 15, 45), storm(90, 40, 18, 60), (9, "dO3Timbre"), 2500)
pad("200 Data Garden", mi(6, 50, 15, 15, det=4), storm(80, 99, 25, 88, 92), (9, "dO3Morph"), 3000)
pad("201 Chip Cloud", va(30, w=5, det=6), scat(24, 30, 84, 88), (12, "dOAllPW"), 3000)
pad("202 Glass Fibre", mi(3, 50, 14, 55, o4=60, l4=24), ring(99, 59, 40, 44, 76), (9, "dO3Timbre"), 4500)
pad("203 Soft Algorithm", mi(3, 50, 25, 50, det=5), storm(70, 50, 10, 76, 70), (9, "dO4Timbre"), 3000)
pad("204 Server Dream", mi(6, 20, 50, 20), loop(90, 24, jump=14), (9, "dO3Timbre"), 2500)
pad("205 Organ Vapour", mi(5, 30, 30, 40, out=1), storm(60, 70, 20, 74), (9, "dO3Timbre"), 3500)
pad("206 Fifth Engine", mi(7, 9, 30, 25, lvl=40), storm(40, 80, 20, 78), (8, "dO3Morph"), 2500)
pad("207 Pixel Moth", mi(17, 10, 55, 45, lvl=36), spray("dOAllFreq", 16), (9, "dO3Timbre"), 1800)
pad("208 Silicon Sea", mi(22, 70, 18, 55, det=8), scream(64, 28, 78), (8, "dO3Timbre"), 2400)

# ---------------------------------------------------------------------------
# 209-224 AIR: a veil of noise, high octaves, open filters
AIR = dict(hpfFreq=30, chorusMode=2, chorusMix=75)
pad("209 Feather", va(1, det=5, o2=60, noiseVol=1), core("dFilter", 26), (3, "dNoiseLvl"), 3500, **AIR)
pad("210 Breeze", sines(48, 60, l4=30, noiseVol=1), xfm(36, 37, 12), (4, "dNoiseLvl"), 3500, **AIR)
pad("211 Linen", va(0, det=7, lvl=34, noiseVol=1), spray("dOAllFreq", 12), (8, "dFilter"), 2800, **AIR)
pad("212 Open Window", pw(42, 10, o2=60, lvl=34), tape(30, 84, 20, 80), (12, "dOAllPW"), 3000, **AIR)
pad("213 Cloud Edge", mi(5, 15, 26, 35, o4=60, l4=28), storm(60, 80, 14, 78, dp="dOAllFreq"), (8, "dO3Timbre"), 5000, **AIR)
pad("214 Swan", va(20, w=4, det=4, o2=60), siren(20, 80), (14, "dOAllPW"), 4000, **AIR)
pad("215 Thistle", va(50, w=2, det=6, lvl=34), scream(68, 30, 86), (12, "dOAllPW"), 2800, **dict(AIR, hpfFreq=12))
pad("216 High Meadow", mi(SM, 0, 55, 30, o4=60, l4=26), scat(16, 22, da="dO3Freq", db="dO4Freq"), (8, "dFilter"), 2200, **AIR)
pad("217 Kite", sines(60, 67, l3=44, l4=20), xfm(44, 29, 16, 74), (20, "dFM43"), 6000, **AIR)
pad("218 Dandelion", va(1, 2, det=8, o2=60), net("dO1Freq", "dO2Freq", 12, 16, 74, 80), (12, "dO2Lvl"), 3200, **AIR)
pad("219 Salt Wind", va(2, det=6, noiseVol=2), loop(92, 34, jump=11), (4, "dNoiseLvl"), 2500, **AIR)
pad("220 Gull Light", mi(4, 10, 50, 50, o4=60, l4=28), ring(75, 64, 30, 50, 80), (8, "dO3Timbre"), 4500, **AIR)
pad("221 Paper Lantern", mi(2, 10, 10, 50, o4=60, l4=24), storm(90, 60, 15, 82), (9, "dO3Timbre"), 4500, **AIR)
pad("222 Vapour Trail", va(0, det=10, pan=45, lvl=34), tape(30, 88, 26, 88), (8, "dFilter"), 3500, **AIR)
pad("223 Pollen", mi(18, 15, 15, 45, o4=60, l4=26), spray("dO3Freq", 20), (8, "dO3Timbre"), 4000, **AIR)
pad("224 First Snow", sines(48, 72, l4=14, noiseVol=1), xfm(32, 43, 24, 84), (10, "dO4Lvl"), 6000, **AIR)

# ---------------------------------------------------------------------------
# 225-240 BOWED LOOPS: the tuned feedback resonates with the oscillators
# (below self-oscillation: a resonator, not a howl); the wheel breaks it
def lp(src, fb=45, off=0, **kw): return dict(src, fbFreq=36 + off, fbKey=100, fbLevel=fb, **kw)
pad("225 Bowed Air", lp(va(1, det=3), 35), loop(50, 26), (8, "dFilter"), 1800)
pad("226 Hollow Reed", lp(va(50, 48, det=3), 45, 12), loop(55, 18, jump=12), (9, "dFilter"), 1600)
pad("227 Cello Ghost", lp(va(0, det=4), 28), core("dFbFreq", 26), (8, "dFbAmt"), 1300, swell=46)
pad("228 Singing Bowl", lp(sines(48, 60, l4=20), 22), xfm(38, 35, 12), (20, "dFM43"), 3000)
pad("229 Tube Choir", lp(mi(4, 0, 30, 45), 45), loop(55, 30), (8, "dO3Timbre"), 2000)
pad("230 Wire Harp", lp(va(2, det=3), 55, 12), core("dFbFreq", 40), (8, "dFilter"), 2200)
pad("231 Resonant Hall", lp(va(1, 0, det=5), 50), tape(30, 88, 14, 80), (8, "dFilter"), 1500)
pad("232 Iron Lullaby", lp(sines(48, 55, l4=26), 45), ring(99, 55, 0, 34), (24, "dFM43"), 2800, o4Level=26)
pad("233 Breath Pipe", lp(va(1, det=2, noiseVol=1), 35), loop(50, 40, jump=16), (3, "dNoiseLvl"), 2000)
pad("234 Deep Comb", lp(va(0, det=5), 30, -12), loop(50, 14, jump=16, rate=78), (8, "dFbAmt"), 1400, swell=46)
pad("235 Glass Harmonica", lp(sines(60, 48, l3=40, l4=40), 50, 12), xfm(42, 37, 16, 70), (20, "dFM34"), 4000)
pad("236 Slow Bellows", lp(pw(40, 10, det=4), 40), net("dFbFreq", "dFilter", 20, 26), (12, "dOAllPW"), 1400)
pad("237 Organ Pipes", lp(mi(5, 25, 25, 45, out=1), 28), loop(55, 24, jump=13), (8, "dO3Timbre"), 2600)
pad("238 Sympathetic", lp(mi(SM, 0, 35, 35), 50, 12), storm(60, 70, 15), (8, "dFbAmt"), 2600)
pad("239 Silver Throat", lp(va(60, w=3, det=4), 45), scream(60, 24), (8, "dFilter"), 1700)
pad("240 Aeolian", lp(va(1, det=4, o2=55), 55), siren(30, 60, "dFbFreq"), (10, "dO2Lvl"), 2200)

# ---------------------------------------------------------------------------
# 241-256 DEEP: low octaves, long envelopes, a clean echo behind
DEEP = dict(vcaAttack=84, vcaRelease=90, hpfFreq=0, l1Freq=8, l1Amt=4)
ECHO = dict(dLevel1=16, dLevel2=12, dFb1=40)
pad("241 Ocean Floor", va(0, 1, det=5, o2=36), core("dFilter", 28, r3=41, r4=50), (9, "dFilter"), 700, **DEEP)
pad("242 Tectonic", va(2, det=6, o2=36), loop(94, 22, off=-12, jump=12), (9, "dFilter"), 800, **DEEP)
pad("243 Midnight Sun", pw(44, 10, o2=36), tape(30, 88, 16, 80), (12, "dOAllPW"), 1100, **DEEP, **ECHO)
pad("244 Planetarium", sines(36, 48, l3=50, l4=40), xfm(42, 39, 14, 64), (20, "dFM43"), 3000, **DEEP, **dict(ECHO, dTime1=112, dTime2=119))
pad("245 Slow Giant", va(0, det=4, o2=36), siren(20, 64), (9, "dFilter"), 700, **DEEP)
pad("246 Abyss Choir", mi(4, 0, 20, 40, o4=36), storm(60, 60, 18, 70), (8, "dO3Timbre"), 1400, **DEEP)
pad("247 Dark Matter", mi(22, 30, 15, 50, o4=36), storm(90, 70, 18, 80), (8, "dO3Timbre"), 1600, **DEEP)
pad("248 Gravity Well", va(1, det=4, o2=36, lvl=48), core("dOAllFreq", 14, "dFilter", 22), (9, "dFilter"), 1200, **DEEP)
pad("249 Cathedral Bass", mi(5, 20, 20, 50, o4=36, out=1), scream(68, 26, 68), (8, "dO3Timbre"), 1600, **DEEP)
pad("250 Polar Night", va(30, w=1, det=7, o2=36), net("dFilter", "dOAllFreq", 30, 14, 58, 66), (10, "dOAllPW"), 1000, **DEEP)
pad("251 Event Horizon", mi(6, 15, 25, 35, o4=36), storm(70, 80, 22, 86, 90), (9, "dO3Morph"), 1500, **DEEP)
pad("252 Sunken Bells", mi(3, 50, 18, 50, o4=36), ring(99, 43, 45, 40, 66), (9, "dO3Timbre"), 2200, **DEEP)
pad("253 Old Continents", va(0, det=8, o2=36, pan=40), scat(16, 12, 60, 66, 24), (9, "dFilter"), 900, **DEEP)
pad("254 Black Sail", va(2, 48, det=5, o2=36), spray("dOAllFreq", 16), (30, "dSplit"), 900, **DEEP)
pad("255 Red Giant", mi(1, 50, 50, 30, o4=36), storm(70, 60, 18, 74), (8, "dO3Morph"), 1100, **DEEP)
pad("256 Heat Death", va(0, det=6, o2=36), core("dFilter", 30, "dOAllFreq", 18), (9, "dFilter"), 1000, **dict(DEEP, fbFreq=36, fbKey=100, fbLevel=40))

# ---------------------------------------------------------------------------
# MEASUREMENTS
SR = 48000

def play(exe, d, path, note=48, press=0.0, mw=0.0, hold=3.4, secs=3.5, chord=None, os_=1, slide=None):
    args = [f"{k}={v}" for k, v in d.items() if v != PDEF[k][2] and k != "oversampling"]
    env = dict(os.environ, SR=str(SR), FLOAT="1", VEL="0.8", HOLD=str(hold), PRESS=str(press), PRESSRISE="0.3", MW=str(mw))
    if slide is not None: env["SLIDE"] = str(slide)
    cmd = [exe, "0", path, str(secs), str(note), "0.05", f"oversampling={os_}"] + args
    if chord: cmd.append("chord=" + ",".join(map(str, chord)))
    subprocess.run(cmd, env=env, check=True, capture_output=True)
    x = np.frombuffer(open(path, "rb").read()[44:], dtype="<f4").reshape(-1, 2).astype(float)
    os.remove(path)
    return x

def db(p): return 10 * math.log10(p + 1e-18)
def level(x): return db(np.mean(x ** 2))

def frames(x, n=4096, hop=2400):
    """power spectra of L and R added (no phase cancellation between channels)"""
    w = np.hanning(n)
    out = []
    for i in range(0, len(x) - n, hop):
        out.append(sum(np.abs(np.fft.rfft(x[i:i + n, c] * w)) ** 2 for c in (0, 1)))
    return np.array(out)

FB = np.fft.rfftfreq(4096, 1 / SR)
BANDS = 40 * 2 ** (np.arange(0, 9.01, 1 / 6))
def bands(F):
    """log spectrum in 1/6 octave bands, floor 60 dB under the loudest"""
    idx = np.digitize(FB, BANDS)
    B = np.stack([F[:, idx == k].sum(axis=1) if (idx == k).any() else np.zeros(len(F)) for k in range(1, len(BANDS))], 1)
    L = 10 * np.log10(B + 1e-18)
    return np.maximum(L, L.max() - 60)

def harmonicity(x, note, cents=25, cap=0.15):
    """share of the energy within some cents (at least 3 bins) of a harmonic of
    the note an octave down (sub octaves and fifths count as in tune)"""
    n = 32768
    seg = x[-n:]
    P = sum(np.abs(np.fft.rfft(seg[:, c] * np.blackman(n))) ** 2 for c in (0, 1))
    f = np.fft.rfftfreq(n, 1 / SR)
    f0 = 440 * 2 ** ((note - 69) / 12) / 2
    k = np.maximum(np.round(f / f0), 1)
    tol = np.maximum(k * f0 * (2 ** (cents / 1200) - 1), 1.5 * SR / n * 2)
    tol = np.minimum(tol, f0 * cap)
    ok = np.abs(f - k * f0) <= tol
    m = f > 25
    return P[ok & m].sum() / (P[m].sum() + 1e-20)

def centroid(F): 
    p = F.mean(axis=0)
    return (FB * p).sum() / (p.sum() + 1e-20)

def measure(exe, d, path, note=48):
    a = int(1.6 * SR)
    r = {}
    xs = {m: play(exe, d, path, note, 0.0, m)[a:int(3.4 * SR)] for m in (0.0, 0.15, 0.5, 1.0)}
    B = {m: bands(frames(x)) for m, x in xs.items()}
    mean0 = B[0.0].mean(axis=0)
    r["lvl0"] = level(xs[0.0])
    r["harm0"] = harmonicity(xs[0.0], note)
    r["clean"] = harmonicity(xs[0.0], note, 45, 0.3)
    r["harm1"] = harmonicity(xs[1.0], note)
    flux = lambda b: np.abs(np.diff(b, axis=0)).mean()     # dB per band per 50 ms
    r["flux0"], r["flux1"] = flux(B[0.0]), flux(B[1.0])
    for m in (0.15, 0.5, 1.0): r[f"dist{m}"] = np.abs(B[m] - mean0).mean()  # dB from the clean sound
    r["dl5"], r["dl1"] = level(xs[0.5]) - r["lvl0"], level(xs[1.0]) - r["lvl0"]
    xp = play(exe, d, path, note, 1.0, 0.0)[a:int(3.4 * SR)]
    r["swell"] = level(xp) - r["lvl0"]
    Fp, F0 = frames(xp), frames(xs[0.0])
    bp = bands(Fp); 
    r["attimbre"] = np.abs((bp.mean(0) - bp.mean()) - (mean0 - mean0.mean())).mean()
    r["atcent"] = math.log2(centroid(Fp) / centroid(F0))
    r["cent"] = centroid(F0)
    r["peak"] = max(np.abs(x).max() for x in list(xs.values()) + [xp])
    r["bad"] = any(not np.isfinite(x).all() for x in xs.values())
    return r

# how much the sound is chaotic: it moves (flux), leaves the harmonics and is
# far from the clean version
def chaos(r): return (r["flux1"] - r["flux0"]) + 10 * max(0, r["harm0"] - r["harm1"]) + 0.3 * r["dist1.0"]

def line(name, r, d, flag=""):
    return (f"{name:22s} h0 {r['clean']:.3f} fx0 {r['flux0']:4.2f} | h1 {r['harm1']:.2f} fx1 {r['flux1']:4.1f} "
            f"d {r['dist0.15']:4.1f} {r['dist0.5']:4.1f} {r['dist1.0']:4.1f} dl {r['dl5']:+5.1f} {r['dl1']:+5.1f} C {chaos(r):4.1f}"
            f" | at {r['swell']:+4.1f} dB {r['attimbre']:3.1f} {r['atcent']:+.2f} oct | cen {r['cent']:5.0f} lvl {r['lvl0']:5.1f}"
            f" vol {d['voiceVol']:3d} {flag}")

# ---------------------------------------------------------------------------
# CALIBRATION
def scale(v, k): return max(-99, min(99, int(round(v * k))))

def safe_delay(d):
    """the delay never runs away, wheel up included: taps x feedback <= 0.9"""
    add_l = add_f = 0
    for src, amt, dst in [(S[MW], "mwAmt", "mwDest")] + [(d.get(f"m{i}Src"), f"m{i}Amt", f"m{i}Dest") for i in (1, 2, 3, 4)]:
        if src != S[MW]: continue
        if d.get(dst) == D["dDaAll"]: add_l = d[amt]
        if d.get(dst) == D["dDFb1"]: add_f = d[amt]; fkey = amt
    taps = sum(min(100, d.get(f"dLevel{i}", 0) + add_l) for i in (1, 2, 3)) / 100
    fb = min(100, d.get("dFb1", 0) + add_f) / 100 * 0.98
    if taps * fb > 0.9 and add_f: d[fkey] = max(0, int(90 / (taps * 0.98)) - d.get("dFb1", 0))

TARGET = -26   # dBFS RMS of one note (C3) without pressure; about -19 at full pressure
LEVELS = ("o1Level", "o2Level", "o3Level", "o4Level")

def seg(x): return x[int(1.6 * SR):int(3.4 * SR)]

def set_level(exe, d, path):
    """oscillator levels first (Volume around 80), then Volume"""
    hidden = [k for k in LEVELS if d.get(k, 0) > 0]
    for _ in range(3):
        g = TARGET + 20 * math.log10(80 / d["voiceVol"]) * -1 - level(seg(play(exe, d, path)))
        if abs(g) < 1: break
        k = min(10 ** (g / 20), 100 / max(d[x] for x in hidden))
        for x in hidden: d[x] = max(1, round(d[x] * k))
        if k >= 1 and max(d[x] for x in hidden) >= 100: break
    for _ in range(2):
        g = TARGET - level(seg(play(exe, d, path)))
        d["voiceVol"] = max(10, min(100, round(d["voiceVol"] * 10 ** (g / 20))))

def colour(exe, d, path):
    """(timbre shift, centroid shift, swell) of the full pressure"""
    x0, x1 = seg(play(exe, d, path)), seg(play(exe, d, path, press=1.0))
    F0, F1 = frames(x0), frames(x1)
    b0, b1 = bands(F0).mean(0), bands(F1).mean(0)
    return (np.abs((b1 - b1.mean()) - (b0 - b0.mean())).mean(), math.log2(centroid(F1) / centroid(F0)), level(x1) - level(x0))

def set_colour(exe, d, path):
    """the pressure timbre stays subtle but heard: 1.2 .. 4.5 dB of mean
    spectral change, under half an octave of centroid, swell of 5.5 .. 9 dB"""
    key = next(f"m{i}Amt" for i in (4, 3, 2, 1) if d.get(f"m{i}Src") == S["sPressure"])
    base = d[key]
    best = None
    for k in (1, 0.7, 1.5, 0.45, 2.2, 0.25, 3.5, 5, -1, -2):
        d[key] = scale(base, k) or 1
        if d["m" + key[1] + "Dest"] == D["dFilter"] and abs(d[key]) > 14: continue
        t, c, s = colour(exe, d, path)
        cost = max(0, 1.2 - t) * 2 + max(0, t - 4.5) + 6 * max(0, abs(c) - 0.5) + max(0, 5.5 - s) * 2 + max(0, s - 9)
        if best is None or cost < best[0] - 1e-6: best = (cost, d[key])
        if cost == 0: break
    d[key] = best[1]
    return best[0]

def chaos_cost(r):
    c = chaos(r)
    return (max(0, 9 - c) + 0.2 * max(0, c - 20) + 1.5 * max(0, abs(r["dl1"]) - 3.5) + max(0, abs(r["dl5"]) - 3.5)
            + 0.7 * max(0, r["dist0.15"] - 4.5) + 0.5 * max(0, r["dist0.5"] - r["dist1.0"] - 1) + 2 * max(0, 3 - r["dist0.5"]))

def set_chaos(exe, name, d, path):
    base = {k: d[k] for k in CHAOS[name]}
    best = None
    for k in (1, 0.8, 1.3, 0.62, 1.7, 0.48):
        for p, v in base.items(): d[p] = scale(v, k)
        safe_delay(d)
        r = measure(exe, d, path)
        c = chaos_cost(r)
        if best is None or c < best[0]: best = (c, {p: d[p] for p in base}, r, k)
        if c == 0: break
    d.update(best[1])
    return best[2], best[3]

def headroom(exe, d, path):
    """4 note chord pressed at 0.8: under -0.7 dBFS at any wheel position"""
    pk = 1.0
    for _ in range(9):
        pk = max(np.abs(play(exe, d, path, press=0.8, mw=m, chord=(48, 55, 60, 64))).max() for m in (0.0, 0.5, 1.0))
        if pk <= 0.92: break
        d["voiceVol"] = max(10, int(d["voiceVol"] * min(0.95, 0.9 / pk)))
    return pk

def problems(r, pk, r2):
    f = []
    if r["bad"]: f.append("BROKEN")
    if r["clean"] < 0.97 or r["flux0"] > 2: f.append("not clean")
    if chaos(r) < 7.5: f.append("tame")
    if abs(r["dl1"]) > 5 or abs(r["dl5"]) > 5: f.append("wheel level")
    if r["dist0.15"] > 7: f.append("abrupt")
    if not 5 <= r["swell"] <= 9.5: f.append("swell")
    if r["attimbre"] < 0.8 or r["attimbre"] > 6 or abs(r["atcent"]) > 0.6: f.append("at timbre")
    if r["lvl0"] < TARGET - 5: f.append("quiet")
    if pk > 0.93: f.append("hot")
    for n, (l, h) in r2.items():
        if abs(l - r["lvl0"]) > 9: f.append(f"level@{n} {l - r['lvl0']:+.0f}")
        if h < 0.95: f.append(f"harm@{n} {h:.2f}")
    return f

def calibrate(exe, name, d, path):
    safe_delay(d)
    set_level(exe, d, path)
    set_colour(exe, d, path)
    r, k = set_chaos(exe, name, d, path)
    set_level_only = TARGET - r["lvl0"]
    d["voiceVol"] = max(10, min(100, round(d["voiceVol"] * 10 ** (set_level_only / 20))))
    pk = headroom(exe, d, path)
    r = measure(exe, d, path)
    r2 = {}
    for n in (36, 72):
        x = seg(play(exe, d, path, note=n))
        r2[n] = (level(x), harmonicity(x, n, 45, 0.3))
    f = problems(r, pk, r2)
    return line(name, r, d, f"k {k:.2f} pk {pk:.2f} {' / '.join(f)}"), f

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--render", required=True, help="path of evo_render (calibration)")
    ap.add_argument("--out", default=os.path.expanduser("~/Library/Audio/Presets/evoPlugin/EvoPlugin"))
    ap.add_argument("--only", help="numbers, comma separated")
    ap.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) // 2))
    ap.add_argument("--dry", action="store_true", help="measure, write nothing")
    a = ap.parse_args()
    names = [n for n, _ in mp.BANK]
    assert len(set(names)) == 128 and all(int(n[:3]) == i + 129 for i, n in enumerate(names))
    tmp = tempfile.mkdtemp()
    sel = [(n, d) for n, d in mp.BANK if not a.only or n[:3] in a.only.split(",")]
    bad = []
    with ThreadPoolExecutor(a.jobs) as ex:
        jobs = ex.map(lambda nd: calibrate(a.render, nd[0], nd[1], os.path.join(tmp, nd[0][:3] + ".wav")), sel)
        for (n, d), (txt, f) in zip(sel, jobs):
            print(txt, flush=True)
            if f: bad.append((n, f))
    print(f"{len(bad)} to look at:")
    for n, f in bad: print("  ", n, f)
    if a.dry: return
    os.makedirs(a.out, exist_ok=True)
    for n, d in sel:
        with open(os.path.join(a.out, n + ".evopreset"), "w") as f: f.write(mp.xml(n, d))
    print(f"wrote {len(sel)} presets to {a.out}")

if __name__ == "__main__":
    main()
