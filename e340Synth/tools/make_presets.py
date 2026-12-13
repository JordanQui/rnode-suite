#!/usr/bin/env python3
"""Factory bank of E340: writes src/dsp/FactoryPresets.h.

  make_presets.py                          the bank, with the levels of tools/levels.json
  make_presets.py --calibrate RENDER_EXE   measures the sounds (e340_render levels, built from
                                           the current header) and corrects the Output knobs

  001-016  Module      the controls of the E340 and an envelope, nothing else
  017-060  Percussion  a strike hits a body, the cloud fills it. Dark, short.
                       touch: leans on the body (Hold), wheel: the material, breath and slide: roughness
  061-080  Pad         clean with the wheel down, chaos when it rises; the touch breathes
  081-100  Texture     swarms, drones, deterministic chaos
  101-110  Bass        111-118  Lead        119-128  FX
"""
import json, os, re, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
HEADER, LEVELS = os.path.join(HERE, "../src/dsp/FactoryPresets.h"), os.path.join(HERE, "levels.json")

E340, FOURTHS, FIFTHS, HARM, ODD, UNDER, METAL, GOLDEN = range(8)
SINE, TRI, SAW, SQR, LORENZ, SH = range(6)
CLICK, NOISE, CRACKLE, SCATTER = range(4)
CLOUD, PLATE, BELL, SKIN, TUBE, BAR = range(6)
BOTH, VCA, LP = range(3)
FREE, ALIGN, FAN = range(3)

SRC = dict(lfo1="Lfo1", lfo2="Lfo2", env2="Env2", ox="OrbitX", oz="OrbitZ", vel="Vel", key="Key", rnd="Random", touch="Touch", slide="Slide",
           wheel="Wheel", breath="Breath", foot="Foot")
DST = dict(pitch="Pitch", spread="Spread", chaos="Chaos", bw="ChaosBw", lock="Lock", pm="Pm", fm="FmLin", mod="Mod", fb="Fb", ring="Ring", fold="Fold",
           shift="Shift", gate="Gate", vca="Vca", hold="Hold", body="Body")
BANK = []


def add(group, name, mods="", **kw):
    """mods: 'wheel>chaos 40, touch>hold 60'"""
    assert all(n != name for _, n, _, _ in BANK), name
    m = []
    for c in filter(None, (x.strip() for x in mods.split(","))):
        s, d, v = re.fullmatch(r"(\w+)>(\w+) (-?[\d.]+)", c).groups()
        assert (s, d) not in [q[:2] for q in m], (name, c)
        m.append((s, d, float(v)))
    BANK.append((group, name, kw, m))


# --------------------------------------------------------------------------- the module
def module(name, mods="", **kw):
    k = dict(width=0, gMode=VCA, gVac=0, drive=0, e1a=.004, e1d=1, e1s=100, e1r=.15)
    k.update(kw)
    add("Module", name, mods, **k)


add("Module", "Init")
module("Single Saw", spread=0, chaos=0, density=0)
module("Two Saws", spread=1.6, chaos=0, density=0)
module("Four Saws", spread=2.6, chaos=0, density=1)
module("Eight Saws", spread=3.2, chaos=0)
module("Slow Beating", spread=1.2, chaos=0)
module("Leslie Sine", spread=1.8, chaos=1.2, chaosBw=1, sawLevel=0, sineLevel=80)
module("Cloud", spread=4, chaos=2.5, chaosBw=3)
module("Swarm of Bees", spread=3, chaos=6.2, chaosBw=7, coarse=12)
module("Eight Sines", spread=9, chaos=.5, chaosBw=1, sawLevel=0, sineLevel=85)
module("Wide Open", spread=10, chaos=0)
module("Narrow Noise", spread=1.5, chaos=5, chaosBw=10, sawLevel=0, sineLevel=85)
module("Almost White", spread=10, chaos=10, chaosBw=10, coarse=12)
module("Synced Cloud", spread=6, chaos=1, syncMode=1, mWave=SQR, coarse=7)
module("FM Cloud", spread=2.5, chaos=1, fmAmt=1.6, mWave=SINE, mRatio=2, density=1)
module("Both Outputs", spread=3.4, chaos=1.4, sawLevel=45, sineLevel=60)


# --------------------------------------------------------------------------- percussion
def perc(name, body, st, cloud, env=.22, mods="", mat="wheel>spread 45, wheel>pm 25", rough="chaos", hold=58, **kw):
    """body: shape, tune, decay, damp, mix    st: type, level, decay ms, tone Hz[, drop[, chaos]]
    cloud: spread, chaos, law, saw, sine"""
    st = tuple(st) + (0,) * (6 - len(st))
    env *= 1.6
    k = dict(bShape=body[0], bTune=body[1] + 12, bDecay=body[2] * 3.2, bDamp=body[3], bMix=body[4], stMode=st[0], stLevel=st[1] * .75, stDecay=st[2] / 1000, stTone=st[3],
             stDrop=st[4], stChaos=st[5], spread=cloud[0], chaos=cloud[1], law=cloud[2], sawLevel=cloud[3] * .5, sineLevel=cloud[4] * .28,
             phaseMode=ALIGN, e1a=.0005, e1d=env, e1s=0, e1r=max(env, .12), velAmp=80, gOpen=46, gVac=22, drive=5, width=35, chaosBw=6, coarse=0,
             e2a=.0005, e2d=env * .6, e2r=env * .6)
    k.update(kw)
    r = {"chaos": "chaos 55", "pm": "pm 36", "fb": "fb 62", "fm": "fm 45"}[rough]
    parts = [f"touch>hold {hold}", mat, f"breath>{r}", f"slide>{r}", mods]
    add("Percussion", name, ", ".join(filter(None, parts)), **k)


# woods
perc("Dead Wood", (BAR, -5, .28, 78, 78), (CLICK, 46, 3, 900, 5), (0, 0, E340, 0, 60), .09)
perc("Hollow Log", (TUBE, -12, .42, 70, 80), (CLICK, 50, 5, 520, 4), (2, 0, ODD, 10, 55), .14)
perc("Charred Plank", (PLATE, -14, .34, 85, 74), (CRACKLE, 42, 9, 1500, 0, 15), (4, 1.5, METAL, 18, 40), .1, rough="fb", fbTone=1200)
perc("Coffin Lid", (BAR, -17, .55, 82, 72), (NOISE, 40, 7, 420, 7, 10), (3, 1, UNDER, 16, 50), .2)
perc("Bone Block", (BAR, 2, .16, 60, 76), (CLICK, 48, 2, 1500, 3), (0, 0, E340, 0, 55), .06, rough="pm", mRatio=2.76, pm=14)
perc("Root Knock", (SKIN, -10, .32, 74, 70), (CLICK, 50, 6, 380, 9), (1.5, 0, E340, 8, 70), .13)
perc("Wet Timber", (TUBE, -7, .24, 66, 70), (NOISE, 38, 5, 760, -5), (3, 1, ODD, 10, 55), .12, "env2>pitch 22", gVac=45)
perc("Marimba Grave", (BAR, -12, .9, 88, 72), (CLICK, 40, 4, 520, 2), (0, 0, HARM, 0, 60), .3, hold=50)
# skins
perc("Low Skin", (SKIN, -14, .55, 60, 62), (CLICK, 52, 7, 300, 12), (1, 0, E340, 8, 80), .24)
perc("Cave Tom", (SKIN, -17, .85, 55, 66), (NOISE, 42, 12, 260, 10), (2, .6, E340, 12, 75), .34)
perc("Slack Hide", (SKIN, -9, .38, 72, 64), (NOISE, 46, 9, 420, 15, 10), (3, 2, UNDER, 12, 65), .2, gVac=45)
perc("Frame Drum", (SKIN, -5, .5, 64, 58), (SCATTER, 44, 22, 900, 6), (2, 1, E340, 10, 65), .2)
perc("Chest Hit", (TUBE, -19, .4, 80, 50), (CLICK, 56, 8, 240, 17), (0, 0, E340, 0, 95), .2, rough="fb", fbTone=700)
perc("Pressed Head", (SKIN, -7, .3, 60, 66), (CLICK, 46, 4, 620, 8), (0, 0, E340, 10, 65), .15, "touch>pitch 32, touch>spread 14", hold=62)
perc("Ritual Bass", (SKIN, -22, 1.1, 58, 48), (NOISE, 44, 14, 200, 14), (1.5, .5, E340, 10, 95), .5, rough="fb", fbTone=500)
perc("Torn Membrane", (SKIN, -8, .42, 45, 60), (CRACKLE, 46, 18, 1100, 8, 45), (4, 3, METAL, 16, 50), .2, chaosSrc=1, force=70)
# metals
perc("Buried Bell", (BELL, -12, 1.5, 62, 78), (CLICK, 42, 4, 800), (3, .3, METAL, 8, 50), .25, hold=48)
perc("Iron Plate", (PLATE, -15, .85, 55, 78), (CLICK, 48, 4, 900, 2, 12), (7, 1, METAL, 12, 45), .18)
perc("Anvil Dust", (PLATE, -4, .4, 45, 70), (CRACKLE, 42, 8, 2600, 0, 20), (8, 1, METAL, 10, 35), .12, gOpen=46)
perc("Rail", (BAR, -19, 1.3, 70, 80), (CLICK, 48, 3, 1000), (6, .4, GOLDEN, 12, 45), .22)
perc("Tank", (TUBE, -19, 1.2, 60, 76), (NOISE, 44, 10, 420, 3, 12), (5, 1, GOLDEN, 14, 50), .28, shift=-18, shiftMix=35)
perc("Gong Stone", (PLATE, -19, 2.2, 55, 72), (NOISE, 38, 14, 360, 0, 20), (6, 1.4, METAL, 12, 55), .6, "env2>chaos 14", hold=46, e2a=.06, e2d=.7)
perc("Cold Chain", (PLATE, 2, .3, 40, 66), (SCATTER, 48, 60, 2200), (8, 3, METAL, 8, 26), .16, gOpen=44)
perc("Ring Metal", (CLOUD, -12, .7, 60, 60), (CLICK, 44, 4, 900), (8.5, .4, METAL, 12, 45), .3, "wheel>ring 45", mat="wheel>spread 12", mRatio=1.41, ring=30)
perc("Rust Gate", (PLATE, -12, .5, 62, 62), (CRACKLE, 48, 26, 900, -4, 40), (6, 3, METAL, 18, 35), .24, chaosSrc=1, force=62, rough="fb", fbTone=900)
perc("Shifted Bar", (BAR, -14, .7, 70, 70), (CLICK, 46, 4, 700), (4, .4, HARM, 12, 50), .24, "env2>shift 18", shift=14, shiftMix=60)
# pings, low pass gates
perc("Gate Drop", (CLOUD, 0, .3, 70, 22), (CLICK, 34, 2, 900, 5), (0, 0, E340, 12, 75), .16, gVac=62, gOpen=48, mat="wheel>fold 45, wheel>pm 20")
perc("Dark Bongo", (SKIN, -5, .24, 70, 40), (CLICK, 40, 3, 620, 9), (0, 0, E340, 0, 85), .13, gVac=55, rough="pm", mRatio=1.59, pm=16)
perc("Folded Drop", (TUBE, -12, .3, 74, 34), (CLICK, 36, 3, 600, 10), (1.5, 0, E340, 0, 80), .2, "env2>fold 34", fold=8, symm=25, gVac=52, mat="wheel>fold 40, wheel>spread 30")
perc("FM Pebble", (BAR, -5, .2, 72, 40), (CLICK, 38, 2, 900), (0, 0, E340, 0, 75), .1, "env2>pm 34", mRatio=3.53, rough="pm", gVac=40, mat="wheel>mod 35, wheel>spread 30")
perc("Lorenz Ping", (CLOUD, -5, .35, 68, 40), (CLICK, 38, 3, 700), (4, 0, GOLDEN, 0, 75), .18, "env2>pm 26", mWave=LORENZ, mRatio=1, pm=12, rough="pm", gVac=48)
perc("Under Drop", (CLOUD, -5, .5, 72, 46), (CLICK, 40, 4, 500, 7), (7, .3, UNDER, 6, 75), .26, gVac=58)
# boxes, rattles
perc("Match Box", (PLATE, 0, .12, 80, 62), (SCATTER, 52, 34, 1500), (4, 2, METAL, 10, 35), .07)
perc("Seed Pod", (TUBE, -5, .12, 70, 56), (SCATTER, 54, 80, 1300, 0, 20), (5, 4, GOLDEN, 8, 30), .12)
perc("Gravel Foot", (SKIN, -16, .24, 80, 50), (SCATTER, 54, 50, 700, 6, 30), (4, 4, UNDER, 14, 55), .15)
perc("Dry Teeth", (BAR, -2, .1, 66, 64), (CRACKLE, 48, 24, 1500, 0, 20), (3, 2, METAL, 8, 35), .07, rough="fb", fbTone=2000)
perc("Broken Relay", (PLATE, -7, .16, 72, 54), (CRACKLE, 50, 14, 2000, 12, 40), (6, 3, METAL, 14, 35), .09, crush=42)
perc("Insect Shell", (CLOUD, -2, .22, 60, 60), (CRACKLE, 42, 16, 1400, 0, 60), (8, 2, GOLDEN, 8, 40), .14, chaosSrc=1, force=80)
# the loop, chaos
perc("Growl Hit", (SKIN, -17, .4, 70, 42), (CLICK, 46, 6, 360, 9), (2, 1, E340, 16, 65), .28, fb=42, fbTone=420, rough="fb")
perc("Scream Plate", (PLATE, -14, .6, 62, 58), (CLICK, 46, 4, 620, 0, 14), (5, 1, METAL, 10, 50), .3, fb=48, fbTone=900, rough="fb")
perc("Swarm Impact", (CLOUD, -12, .6, 70, 48), (NOISE, 48, 22, 520, 10, 42), (3, 1, E340, 16, 60), .34, corr=0)
perc("Phase Slip", (TUBE, -17, .4, 74, 36), (CLICK, 42, 5, 420, 5), (4.2, .5, E340, 12, 75), .4, "env2>lock 60", lock=10, mat="wheel>lock -50, wheel>spread 35")
perc("Cross Wired", (BAR, -14, .5, 74, 52), (CLICK, 44, 4, 520, 4), (2, .4, E340, 0, 70), .26, "env2>fm 26", xmod=38, fmLin=16, mRatio=.71, rough="fm")
perc("Last Knock", (TUBE, -24, 1, 76, 62), (NOISE, 46, 10, 260, 12, 20), (3, 1, UNDER, 12, 80), .42, drive=12, rough="fb", fbTone=420)


# --------------------------------------------------------------------------- pads
def pad(name, mods="", breathe=70, wheel="wheel>chaos 48, wheel>pm 22, wheel>bw 30", **kw):
    k = dict(spread=2.4, chaos=.4, chaosBw=1, phaseMode=FREE, width=85, gMode=BOTH, gOpen=50, gVac=20, drive=2, e1a=1.2, e1d=2, e1s=85, e1r=2.6, velAmp=20,
             l1Rate=.11, l2Rate=.27, oRate=.12, sawLevel=45, sineLevel=40)
    k.update(kw)
    k["gOpen"] += 6
    add("Pad", name, ", ".join(filter(None, [f"touch>gate {round(breathe * .3)}, touch>vca {round(breathe * .75)}", wheel, mods])), **k)


pad("Still Water", spread=1.6, chaos=.2, sawLevel=0, sineLevel=90)
pad("Grey Morning", "lfo1>gate 8", spread=2.6, gOpen=44)
pad("Eight Breaths", "lfo1>spread 8, lfo2>gate 6", spread=2.2, gOpen=48, e1a=1.8)
pad("Choir of Saws", spread=2.9, sawLevel=70, sineLevel=10, gOpen=53)
pad("Deep Organ", law=HARM, spread=10, chaos=.1, sawLevel=0, sineLevel=85, e1a=.5, gOpen=62)
pad("Hollow Reeds", "lfo1>spread 3", law=ODD, spread=10, chaos=.3, sawLevel=0, sineLevel=85, gOpen=60, e1a=.8)
pad("Fifths Below", law=FIFTHS, spread=10, chaos=.15, sawLevel=35, sineLevel=50, gOpen=44)
pad("Stacked Fourths", law=FOURTHS, spread=10, chaos=.15, sawLevel=22, sineLevel=60, gOpen=42)
pad("Locked Choir", "lfo1>lock 18", spread=2.8, lock=24, wheel="wheel>lock -60, wheel>chaos 38, wheel>pm 18")
pad("Night Glass", "env2>pm 10", sawLevel=0, sineLevel=85, mRatio=2, pm=20, spread=2, e2a=2, e2d=4, e2s=40, gOpen=58)
pad("Warm Tape Cloud", "lfo2>pitch 3", spread=2.5, drive=9, gOpen=42, l2Rate=.6)
pad("Slow Tide", "lfo1>gate 16, lfo2>spread 6", e1a=3, e1r=5, l1Rate=.06, gOpen=40, spread=2.8)
pad("Undertow", law=UNDER, spread=5, chaos=.2, coarse=12, sawLevel=20, sineLevel=65, gOpen=42)
pad("Ring of Eight", chaosSrc=1, force=35, chaos=1.6, chaosBw=2, bwLaw=1, spread=2, wheel="wheel>chaos 45, wheel>bw 45, wheel>pm 18")
pad("Glass Body", bShape=PLATE, bMix=35, bDecay=3.5, bDamp=40, bTune=12, sawLevel=15, sineLevel=70, gOpen=52)
pad("Bell Mist", bShape=BELL, bMix=45, bDecay=5, bDamp=55, sawLevel=25, sineLevel=50, e1a=.6, gOpen=52)
pad("Folded Silk", "lfo1>fold 8", sawLevel=0, sineLevel=85, fold=20, spread=2, gOpen=54, wheel="wheel>fold 42, wheel>chaos 42")
pad("Two by Two", density=0, spread=2, chaos=.3, sawLevel=40, sineLevel=40, modLevel=22, mRatio=.5)
pad("Far Strings", "lfo2>pitch 5", sawLevel=70, sineLevel=0, spread=2.7, gOpen=48, l2Rate=4.6, e1a=.7, e1r=1.4)
pad("Clean to Ruin", spread=1.8, sawLevel=15, sineLevel=75, wheel="wheel>chaos 70, wheel>fb 45, wheel>pm 40, wheel>bw 60", gOpen=52, fbTone=1200)


# --------------------------------------------------------------------------- textures, drones
def tex(name, mods="", **kw):
    k = dict(width=90, gOpen=55, gVac=25, e1a=.8, e1d=2, e1s=100, e1r=2.5, velAmp=20, drive=4, l1Rate=.07, l2Rate=.19, oRate=.3, spread=4)
    k.update(kw)
    if "touch>" not in mods:
        mods += ", touch>gate 22, touch>chaos 16"
    if "wheel>" not in mods:
        mods += ", wheel>pm 40, wheel>spread 30"
    add("Texture", name, mods.strip(", "), **k)


tex("Hive", spread=3.5, chaos=6, chaosBw=7, corr=20)
tex("Murmuration", "lfo1>spread 14", spread=4, chaos=5.5, chaosBw=3, corr=72)
tex("Lorenz Weather", "ox>spread 18, oz>gate 18", chaosSrc=1, force=75, chaos=4, chaosBw=4, bwLaw=1)
tex("Ring Wave", "wheel>bw 50, lfo1>chaos 12", chaosSrc=1, force=22, chaos=5, chaosBw=2.4, bwLaw=1, spread=2, sawLevel=20, sineLevel=70)
tex("Order and Disorder", "lfo1>lock 60, wheel>spread 30", spread=4.6, chaos=.8, lock=20)
tex("Endless Fall", "wheel>shift -30", shift=-9, shiftMix=60, fb=30, fbTone=2500, spread=3)
tex("Endless Climb", "wheel>shift 30", shift=9, shiftMix=60, fb=30, fbTone=2500, spread=3, sawLevel=20, sineLevel=60)
tex("Machine Room", "lfo2>mod 14", coarse=-12, mKey=0, mRatio=.37, mWave=SQR, pm=30, law=METAL, spread=6, gOpen=42)
tex("Black Drone", coarse=-24, spread=4.5, chaos=1.5, chaosBw=2, drive=12, gOpen=42, lock=12)
tex("Iron Drone", "ox>pm 12", coarse=-12, law=METAL, spread=8, sawLevel=12, sineLevel=70, bShape=PLATE, bMix=45, bDecay=6, bDamp=50, bTune=-12)
tex("Feedback Choir", "oz>fb 14, wheel>fb 30", fb=52, fbTone=1500, spread=2.4, sawLevel=0, sineLevel=80)
tex("Wind in Wires", coarse=12, spread=6, chaos=6.5, chaosBw=10, sawLevel=0, sineLevel=70, bShape=CLOUD, bMix=70, bDecay=3, bDamp=45)
tex("Frozen Rain", "wheel>bw 30", law=GOLDEN, spread=10, e1c=1, e1a=.001, e1d=.13, e1s=0, gVac=50, sawLevel=0, sineLevel=85, chaos=1, bShape=BAR, bMix=40, bDecay=1.5)
tex("Cross Currents", "ox>mod 22", xmod=55, fmLin=30, mRatio=.66, spread=3, sawLevel=0, sineLevel=85, gOpen=48)
tex("Phase Garden", "lfo2>pm 10", phaseMode=FAN, law=HARM, spread=9.2, chaos=1.4, chaosBw=1, sawLevel=0, sineLevel=85)
tex("Radio Cloud", "lfo1>shift 24", crush=48, shift=12, shiftMix=80, spread=5, chaos=3, chaosBw=5, gOpen=50)
tex("Cathedral Motor", "lfo1>mod 12", coarse=-12, law=FIFTHS, spread=10, ring=40, mRatio=.25, bShape=TUBE, bMix=45, bDecay=4, gOpen=48)
tex("Static Field", "oz>chaos 30", spread=7, chaos=7, chaosBw=10, gOpen=40, coarse=-5, oRate=.8)
tex("Orbit Audio", "ox>pm 40, wheel>fold 45", oRate=70, oRegime=90, sawLevel=0, sineLevel=85, spread=2)
tex("Edge of Rest", "ox>pitch 16, oz>gate 20", oRate=1.4, oRegime=52, sawLevel=20, sineLevel=65, spread=2.6)


# --------------------------------------------------------------------------- basses, leads
def voice(group, name, mods="", **kw):
    k = dict(keyMode=2 if group == "Lead" else 1, glide=22, phaseMode=ALIGN if group == "Bass" else FREE, width=25, e1a=.002, e1d=.5, e1s=70, e1r=.15, velAmp=45,
             gOpen=48, gVac=18, drive=7, spread=2, chaos=.4, e2d=.22, l2Rate=5)
    k.update(kw)
    if "touch>" not in mods:
        mods += ", touch>gate 22, touch>spread 8"
    if "wheel>" not in mods:
        mods += ", wheel>chaos 35, wheel>pm 25"
    add(group, name, mods.strip(", "), **k)


voice("Bass", "Cloud Bass", "env2>gate 18", gOpen=34)
voice("Bass", "Two Osc Bass", "env2>gate 20", density=0, spread=1.6, gOpen=36, drive=10)
voice("Bass", "Sub Cluster", sawLevel=0, sineLevel=95, spread=1.6, drive=12)
voice("Bass", "Fold Bass", "env2>fold 30, wheel>fold 40", sawLevel=0, sineLevel=90, fold=18, symm=20, spread=.8, gOpen=46)
voice("Bass", "Metal Bass", "env2>pm 24", sawLevel=0, sineLevel=90, mRatio=1.41, pm=18, spread=1)
voice("Bass", "Growl Bass", "wheel>fb 40", fb=46, fbTone=600, sawLevel=40, sineLevel=50, spread=1.2, gOpen=42)
voice("Bass", "Gate Pluck Bass", gVac=60, e1d=.25, e1s=0, gOpen=50, spread=1)
voice("Bass", "Sync Bass", "env2>pitch 45", syncMode=1, mWave=SQR, density=1, coarse=7, spread=1, gOpen=46)
voice("Bass", "Swarm Bass", spread=3.4, chaos=3.4, chaosBw=5, corr=50, gOpen=42)
voice("Bass", "Reese 340", "lfo1>spread 8", spread=2.5, chaos=0, density=0, lock=-10, gOpen=40, e1s=100, l1Rate=.2)
voice("Lead", "Cloud Lead", "lfo2>pitch 6", spread=2.5, gOpen=66)
voice("Lead", "Glass Whistle", "lfo2>pitch 8", sawLevel=0, sineLevel=90, coarse=12, spread=1.2, chaos=1, chaosBw=5, gOpen=72)
voice("Lead", "Locked Lead", "touch>lock -50, touch>gate 14", lock=45, spread=3, gOpen=64)
voice("Lead", "Through Zero", "env2>fm 20, touch>fm 26", sawLevel=0, sineLevel=90, fmLin=34, mRatio=1, mFine=3, gOpen=62)
voice("Lead", "Angry Swarm", "touch>chaos 40, touch>gate 14", spread=3, chaos=4, chaosBw=8, gOpen=64, drive=12)
voice("Lead", "Reed Fold", "breath>fold 40, touch>fold 30", sawLevel=0, sineLevel=90, fold=28, symm=45, spread=.8, gOpen=62)
voice("Lead", "Ring Lead", "touch>ring 60", sawLevel=40, sineLevel=40, ring=25, mRatio=1.5, gOpen=64)
voice("Lead", "Feedback Lead", "touch>fb 34", fb=44, fbTone=3500, sawLevel=0, sineLevel=90, spread=.6, gOpen=64)


# --------------------------------------------------------------------------- FX
def fx(name, mods="", **kw):
    k = dict(width=90, velAmp=30, gOpen=62, e1a=.002, e1d=2, e1s=100, e1r=1, spread=4, drive=6)
    k.update(kw)
    if "touch>" not in mods:
        mods += ", touch>pitch 45"
    if "wheel>" not in mods:
        mods += ", wheel>chaos 50"
    add("FX", name, mods.strip(", "), **k)


fx("Cloud Rise", "env2>pitch 90, env2>spread 50", e2a=6, e2d=1, e2s=100, e1a=2, coarse=-12)
fx("Scatter Down", "env2>pitch -90, env2>chaos 40", e2a=3, e2d=1, e2s=100, coarse=12, chaosBw=6)
fx("Laser Flock", "env2>pitch 100", e2d=.3, e1d=.5, e1s=0, sawLevel=0, sineLevel=90, stChaos=50, stDecay=.1)
fx("Alarm Hive", "lfo2>pitch 50", l2Rate=3, l2Shape=3, chaos=4, chaosBw=7)
fx("Data Storm", "lfo2>pitch 80, lfo1>spread 50", l2Rate=17, l2Shape=4, l1Rate=11, l1Shape=4, crush=40, e1s=100)
fx("Collapse", "env2>lock 90, env2>pitch -60", e2a=4, e2d=1, e2s=100, spread=8)
fx("Chaos Engine", "ox>pitch 50, oz>pm 50", oRate=9, oRegime=95, xmod=40, pm=30, gOpen=52)
fx("Robot Insect", "lfo2>ring 60", mWave=SH, mRatio=.12, fmAmt=2.4, ring=20, l2Rate=13, l2Shape=3, gOpen=58)
fx("Bowed Wreck", "ox>fb 25", bShape=PLATE, bMix=75, bDecay=5, bDamp=45, fb=70, fbTone=1400, coarse=-12, gOpen=46, e1a=.3)
fx("Lightning", "env2>bw 40", stMode=CRACKLE, stLevel=62, stDecay=.22, stTone=5000, stChaos=100, e1d=1.6, e1s=0, e1r=1.5, coarse=-19, spread=9, chaos=6, chaosBw=9, fb=40)


# ---------------------------------------------------------------------------
def write(levels):
    out = ["""// Factory sounds (read only, listed before the user presets): only what
// differs from the defaults. Shared by the plug-in and the offline tools.
// GENERATED by tools/make_presets.py: edit that file, not this one.
#pragma once

#include <utility>
#include <vector>

#include "Params.h"

namespace e340
{

struct FactoryPreset
{
  const char* name;
  const char* group;
  std::vector<std::pair<int, float>> values; // parameter -> value
};

inline const std::vector<FactoryPreset>& factoryPresets()
{
  static const std::vector<FactoryPreset> presets = {"""]
    for group, name, kw, mods in BANK:
        kw = dict(kw)
        if name in levels:
            kw["output"] = levels[name]
        items = [f"{{{k}, {float(v):.6g}f}}".replace("f}", "f}" if "." in f"{float(v):.6g}" or "e" in f"{float(v):.6g}" else ".f}") for k, v in kw.items()]
        mods = [(s, d, levels.get(name + "/hold", v) if (s, d) == ("touch", "hold") else v) for s, d, v in mods]
        items += [f"{{modParam(kSrc{SRC[s]}, kDst{DST[d]}), {v:.1f}f}}" for s, d, v in mods]
        out.append(f'    {{"{name}", "{group}", {{' + ", ".join(items) + "}},")
    out.append("""  };
  return presets;
}

// every parameter of a factory sound
inline std::vector<float> factoryValues(const FactoryPreset& fp)
{
  const auto& defs = paramDefs();
  std::vector<float> v(defs.size());
  for (size_t i = 0; i < defs.size(); ++i) v[i] = defs[i].def;
  for (const auto& [id, x] : fp.values) v[size_t(id)] = x;
  return v;
}

} // namespace e340
""")
    open(HEADER, "w").write("\n".join(out))


if __name__ == "__main__":
    assert len(BANK) == 128, len(BANK)
    levels = json.load(open(LEVELS)) if os.path.exists(LEVELS) else {}
    if len(sys.argv) > 2 and sys.argv[1] == "--calibrate":
        rows = [l.split("\t") for l in subprocess.check_output([sys.argv[2], "levels"], text=True).splitlines()]
        rows = [dict(zip(rows[0], r)) for r in rows[1:]]
        for r in rows:
            name = r["name"]
            now = levels.get(name, 6.0)
            # loudness target and peak ceiling of one note (pads: three), full velocity
            target, top = dict(Percussion=(-17, -2.5), Pad=(-17, -5), Bass=(-16, -4)).get(r["group"], (-18, -5))
            gain = min(target - float(r["loud"]), top - float(r["peak"]))
            levels[name] = round(min(10, max(.5, now * 10 ** (gain / 40))), 2)
            if r["group"] == "Percussion": # the body under the finger stays 5 dB under the strike
                hold = levels.get(name + "/hold", 58)
                levels[name + "/hold"] = round(min(100, max(12, hold * 10 ** (max(-8, min(8, -5 - float(r["touch"]))) / 50))), 1)
        names = {n for _, n, _, _ in BANK} - {"Init"}
        levels = {k: v for k, v in levels.items() if k.split("/")[0] in names}
        json.dump(levels, open(LEVELS, "w"), indent=0)
    write(levels)
    print(len(BANK), "sounds")
