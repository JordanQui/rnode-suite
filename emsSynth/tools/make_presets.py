#!/usr/bin/env python3
"""emsSynth factory bank: 64 experimental patches, AKS + extensions.

  python3 tools/make_presets.py [--render BUILD/ems_render] [--out DIR] [--dry]

Second bank (user decisions 2026-12-06): the first one, on the AKS alone, was
heard as "the same sine click or noise burst"; no kick / snare / hat, no patch
that plays on its own; experimental objects in the spirit of the evoPlugin
bank (materials struck, rubbed, rattled), built with the Synthi 100
complement, the non-EMS modules of docs/05 and the knob pins:

  001-008  waveguides  the comb resonator as tube, wire, log, struck by short
                       envelope bursts (noise, oscillator, ring modulator)
  009-016  metals      FM through knob pins, cross FM, wave folder closed by
                       an envelope
  017-024  ring objects two ring modulators of four oscillators, tracked by the
                       key: plates, cans, coils, shards, drums of oil
  025-032  shells      bodies ringing at a pitch (filter 2 oscillating), a
                       skin of noise, sweeps through knob pins: clay, hide, iron
  033-040  grains      rattles, crackles, insects: random voltages, chopped
                       noise, combs retuned at every grain
  041-048  friction    held: the key holds the envelope, noise rubs a resonator
                       at its edge, aftertouch bows harder; dies at release
  049-056  machines    sweeps, sirens, solenoids, basses with a motor
  057-064  maps, chaos the key moves what is not a pitch; feedback loops,
                       always behind an envelope

Expression on every patch: velocity = strike, mod wheel = timbre,
aftertouch = decay / bow, pitch bend = KEY row or a timbre knob.

Dial values come from the measured control laws (docs/02) and the extension
laws (docs/05); --render plays every patch on the offline renderer, tunes the
pitched ones, checks silence / clipping / tails and levels the bank.
"""
import argparse, math, os, re, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "..", "src", "dsp", "Params.h")

# ---------------------------------------------------------------------------
# parameter table parsed from Params.h
txt = open(SRC).read()
def xblock(name):
    body = re.search(r"#define " + name + r"\(X\)(.*?)\n\n", txt, re.S).group(1)
    return [(m[0], float(m[1]), float(m[2]), float(m[3]))
            for m in re.findall(r'X\((\w+),\s*"[^"]*",\s*(-?[\d.]+),\s*(-?[\d.]+),\s*(-?[\d.]+)\)', body)]
KNOBS = xblock("EMS_KNOBS")
GLOBALS = xblock("EMS_GLOBALS")
KIDX = {k: i for i, (k, *_) in enumerate(KNOBS)}
AKS = re.search(r'kColLetters = "(\w+)"', txt).group(1)
NROWS = int(re.search(r"kXRows = (\d+)", txt).group(1))
NCOLS = int(re.search(r"kXCols = (\d+)", txt).group(1))
AMT_DEF = float(re.search(r"kPinAmtDefault = ([\d.]+)f", txt).group(1))
CTL = ["mw", "at", "bd", "vel"]
# row / column names of the pin syntax (order of Params.h rowName / colName)
ROWS = ["Out1", "Out2", "Osc1", "Osc2", "Osc3Sq", "Osc3Tri", "Noise", "In1", "In2", "Filter", "Trap", "EnvSig",
        "Ring", "Key", "MW", "AT", "Osc4", "Osc5", "Osc6Sq", "Osc6Tri", "Noise2", "Filter2", "HP", "Trap2",
        "Env2Sig", "Trap3", "Env3Sig", "Ring2", "Slew1", "Slew2", "Random", "Comb", "Folder", "Vel", "Gate", "Breath", "Foot"]
COLS = list(AKS) + ["F2In", "HpIn", "E2In", "E3In", "R2A", "R2B", "Sl1In", "Sl2In", "CmbIn", "FldIn",
                    "O4F", "O5F", "O6F", "F2F", "HpF", "CmbF", "E2Dec", "E3Dec",
                    "O1Sh", "O2Sh", "O3Sh", "O4Sh", "O5Sh", "F1Resp", "F2Resp", "HpResp", "NzCol", "CmbFb",
                    "FldGain", "RndRate"]
assert len(ROWS) == NROWS and len(COLS) == NCOLS, (len(ROWS), len(COLS))
def pin_id(r, c, prefix="pin"):
    """r, c from 0; AKS block "pin03H", extended "pin2114" (Params.h pinId)"""
    if r < 16 and c < len(AKS): return f"{prefix}{r + 1:02d}{AKS[c]}"
    return f"{prefix}{r + 1:02d}{c + 1:02d}"
PDEF = {}
for k, lo, hi, df in KNOBS + GLOBALS: PDEF[k] = (lo, hi, df)
STATE = set()      # state slots (not host parameters): written only when not default
for r in range(NROWS):
    for c in range(NCOLS):
        PDEF[pin_id(r, c)] = (0, 3, 0)
        if not (r < 16 and c < len(AKS)): STATE.add(pin_id(r, c))
        PDEF[pin_id(r, c, "amt")] = (-1, 1, AMT_DEF)
        STATE.add(pin_id(r, c, "amt"))
for s in CTL:
    for n in (1, 2):
        PDEF[f"{s}{n}Dest"] = (0, len(KNOBS), 0)
        PDEF[f"{s}{n}Amt"] = (-10, 10, 0)

# ---------------------------------------------------------------------------
# control laws (docs/02, docs/05): physical value -> dial position
def d1(x): return round(min(10.0, max(0.0, x)), 2)
def flt(hz): return d1(5 + math.log2(hz / 261.0))              # filters 1 / 2, PR6 at 261 Hz / 5
def osc(hz): return d1(6 + math.log2(hz / 261.0) / 1.5)        # osc 1 / 2 / 4 / 5, 261 Hz at 6
def lfo(hz): return d1(8 + math.log2(hz / 63.0) / 1.5)         # osc 3 / 6, 63 Hz at 8
def ext(hz): return d1(6 + math.log2(hz / 261.63))             # high pass, comb: one octave per division
# Envelope time laws measured on the real-time model (validated against
# env.cir): spice/data/env_law.json, written by tools/env_law.cpp. The three
# envelopes are the same circuit.
#   attack: trigger -> trapezoid at 90 %; on: trapezoid within 10 % of its peak;
#   decay: trigger -> envelope signal -40 dB; off: recycle period (A, On, D at 0)
import json as _json
_LAW = _json.load(open(os.path.join(HERE, "..", "spice", "data", "env_law.json")))
def _inv(name, t):
    """dial giving time t (log interpolation on the increasing part of the law)"""
    xs, ts = [], []
    for x, v in zip(_LAW["dial"], _LAW[name]):
        if v > 0 and (not ts or v > ts[-1] * 1.001): xs.append(x); ts.append(v)
    if t <= ts[0]: return d1(xs[0])
    if t >= ts[-1]: return d1(xs[-1])
    for (x0, t0), (x1, t1) in zip(zip(xs, ts), zip(xs[1:], ts[1:])):
        if t <= t1: return d1(x0 + (x1 - x0) * math.log(t / t0) / math.log(t1 / t0))
def att(s): return _inv("attack", s)
def dec(s): return _inv("decay", s)
def on(s): return 0.0 if s <= 0 else _inv("on", s)

BANK = []
TUNE = {}     # name -> (pitch Hz at C3, knob, divisions per octave of the knob, window t0, t1): --render tunes it
LONG = set()  # decays past 2.2 s by design (no tail check)

def P(name, pins, knobs, mw="", vel="Vel>O~0.25", breath=None, **glob):
    """pins: "Osc1>H Trap2>N~0.3 Key>N!" (row > column; ! red precision pin,
    ~a knob pin with amount a); knobs: panel dials. Every modulation is a pin
    of the matrix (user request 2026-12-06): mw = mod wheel pins (timbre),
    vel = velocity pins (strike), breath = (body row, envelope 2 or 3): the
    body also goes through that envelope held by the key (Key Held) to output
    channel 2, closed at rest, opened by aftertouch on its level column P
    (AT>P): the body breathes under the finger and stops at release. The
    struck path then uses output 1 only. Pitch bend moves the KEY row."""
    d = {}
    d.update(dict(volume=70, bendRange=2, trigMode=2, out1Pan=3.5, out2Pan=6.5))
    d.update(knobs)
    d.update(glob)
    toks = pins.split() + mw.split() + vel.split()
    if breath:
        src, n = breath
        toks = [t for t in toks if not re.fullmatch(r"Env\d?Sig>C", t)]
        toks += [f"{src}>E{n}In", f"Env{n}Sig>C", "AT>P~0.3"]
        d.update({f"e{n}Attack": 0, f"e{n}On": 0, f"e{n}Decay": dec(0.3), f"e{n}Off": 10, f"e{n}Signal": 7,
                  f"env{n}Trig": 1, "out2Level": 0, "out1Pan": 4.0, "out2Pan": 6.0})
        # the strike now has one channel: output 1 two divisions up (not on
        # patches that feed output 1 back into the matrix)
        if not any(t.startswith("Out1>") for t in toks):
            d["out1Level"] = min(10, d.get("out1Level", 6) + 2)
    for tok in toks:
        m = re.fullmatch(r"(\w+)>(\w+)(!|~(-?[\d.]+))?", tok)
        if not m: sys.exit(f"{name}: bad pin {tok}")
        if m[1] not in ROWS or m[2] not in COLS: sys.exit(f"{name}: unknown row / column in {tok}")
        r, c = ROWS.index(m[1]), COLS.index(m[2])
        if m[3] == "!": d[pin_id(r, c)] = 2
        elif m[4] is not None:
            d[pin_id(r, c)] = 3
            d[pin_id(r, c, "amt")] = float(m[4])
        else: d[pin_id(r, c)] = 1
    for k, v in d.items():
        if k not in PDEF: sys.exit(f"{name}: unknown parameter {k}")
        lo, hi, _ = PDEF[k]
        if not lo <= v <= hi: sys.exit(f"{name}: {k}={v} out of {lo}..{hi}")
    if not any(t.startswith("MW>") for t in toks): sys.exit(f"{name}: no mod wheel pin")
    BANK.append((f"{len(BANK) + 1:03d} {name}", d))
    return BANK[-1][0]

def tune(name, hz, knob, per_oct=1.0, t0=0.2, t1=0.4):
    TUNE[name] = (hz, knob, per_oct, t0, t1)

# common blocks --------------------------------------------------------------
OUT = dict(out1Level=6, out2Level=6)                 # both output channels open
VCA = "EnvSig>A EnvSig>C"                            # envelope 1 signal -> outputs
ONE = dict(eAttack=0, eOn=0, eOff=10, trigMode=2)    # envelope 1: one hit per note (3 ms press)
E2 = dict(e2Attack=0, e2On=0, e2Off=10, env2Trig=2)
E3 = dict(e3Attack=0, e3On=0, e3Off=10, env3Trig=2)
# noise click: noise -> high pass -> envelope 3 -> outputs
CLICK = "Noise>HpIn HP>E3In Env3Sig>A Env3Sig>C"
def click(level, hz=3000, dk=0.012, resp=2):
    return dict(nzLevel=7, hpFreq=ext(hz), hpResp=resp, hpLevel=8, e3Decay=dec(dk), e3Signal=level, **E3)

# Mod wheel conventions (matrix pins; a positive voltage lowers a dial, as
# on the AKS columns, so a negative amount raises it): MW>CmbFb (ring),
# MW>FldGain (folds), MW>N / F2F (brightness), MW>HpF, MW>NzCol, MW>O?Sh.

# --- 001-008 waveguides --------------------------------------------------------
# the comb resonator as a tube / wire / log: struck by a short envelope 3 burst
# (noise, an oscillator, the ring modulator), its ring gated by envelope 1 (the
# comb sits before the VCA: the ring ends with the decay). Pitch by the comb
# law (exact, docs/05; inverted feedback rings an octave under the loop).
# Breath: a little noise keeps rubbing the comb; aftertouch lets it sound.
def tube(name, hz, fb, damp, burst, colour=5, exc="Noise>E3In", ring=0.6, after="Comb>D", pins="", k=None,
         mw=None, body="Comb"):
    kk = dict(OUT, **ONE, **E3, nzLevel=8, nzColour=min(2.0, 0.25 * colour), e3Decay=dec(burst), e3Signal=7,
              cmbFreq=ext(hz if fb > 5 else 2 * hz), cmbFb=fb, cmbDamp=damp, cmbLevel=7,
              eDecay=dec(ring), eSignal=6)
    kk.update(k or {})
    if ring > 2.0: LONG.add(f"{len(BANK) + 1:03d} {name}")
    ringer = "MW>CmbFb~-0.25" if fb > 5 else "MW>CmbFb~0.4"
    P(name, f"{exc} Env3Sig>CmbIn Noise>CmbIn~0.06 {after} {VCA} Key>CmbF " + pins, kk,
      mw=mw or f"{ringer} MW>NzCol~-1 MW>E3Dec~-0.6", vel="Vel>O~0.25 Vel>NzCol~-0.3", breath=(body, 2))

tube("Hollow Pipe", 147, 0.3, 2, 0.01, colour=3, ring=0.8)
tube("Steel Tube", 392, 9.6, 1, 0.004, colour=8, ring=1.2)
tube("Drain Pipe", 73, 0.4, 3, 0.02, colour=4, ring=1.0, after="Comb>H Filter>D", body="Filter",
     k=dict(fFreq=flt(700), fResp=5, fLevel=8), mw="MW>N~-0.12 MW>CmbFb~0.4")
tube("Slit Log", 110, 2.2, 5, 0.01, colour=3, ring=0.4)
tube("Mud Tabla", 175, 9.4, 3, 0.006, colour=7, ring=0.5, pins="Trap3>CmbF~0.08", k=dict(e3Trap=6))
tube("Cable Pluck", 65, 9.9, 4, 0.012, colour=4, ring=1.5, k=dict(fxDrive=3))
tube("Wire Harp", 262, 9.8, 1.5, 0.004, colour=9, ring=1.2)
tube("Rung Ladder", 220, 9.2, 2, 0.03, exc="Osc2>E Osc5>F Ring>E3In", ring=0.7,
     k=dict(o2Freq=osc(523), o2Sq=7, o5Freq=osc(741), o5Sq=7, rmLevel=7), mw="MW>CmbFb~-0.25 MW>O5F~-0.35 MW>E3Dec~-0.6")

# --- 009-016 folded metals ----------------------------------------------------------
# FM: osc 1 sine -> osc 2 frequency through a knob pin (the index), osc 2
# triangle on envelope 1; KEY on both (red) keeps the ratio; envelope 2 bends
# the strike through a second knob pin. Folder: a sine through the wave
# folder whose gain envelope 2 closes (bright strike, dark tail).
# Breath: the oscillator / folder itself through envelope 3 (the tone holds
# under the finger).
def bell(name, f2, ratio, index, dk, strike=0.0, pins="", k=None):
    kk = dict(OUT, **ONE, **E2, o1Freq=osc(f2 * ratio), o1Sine=7, o2Freq=osc(f2), o2Tri=7, o2Shape=5,
              eDecay=dec(dk), eSignal=6, e2Trap=7, e2Decay=dec(dk * 0.3))
    kk.update(k or {})
    if dk > 2.0: LONG.add(f"{len(BANK) + 1:03d} {name}")
    st = f" Trap2>J~{strike}" if strike else ""
    P(name, f"Osc2>D {VCA} Osc1>J~{index}{st} Key>I! Key>J! " + pins, kk,
      mw="MW>I~-0.1 MW>O2Sh~-0.6", vel="Vel>O~0.25 Vel>O2Sh~0.3", breath=("Osc2", 3))

def fold_bell(name, hz, dk, gain, close, sym=5, wave="o4Sine", k=None):
    kk = dict(OUT, **ONE, **E2, o4Freq=osc(hz), fldFold=gain, fldSym=sym, fldLevel=7,
              eDecay=dec(dk), eSignal=6, e2Trap=8, e2Decay=dec(dk * 0.4))
    kk[wave] = 7
    kk.update(k or {})
    P(name, f"Osc4>FldIn Folder>D {VCA} Trap2>FldGain~{close} Key>O4F!", kk,
      mw="MW>FldGain~0.8 MW>O4Sh~-0.6", vel="Vel>O~0.25 Vel>FldGain~-0.2", breath=("Folder", 3))

bell("Lead Bell", 220, 2.76, 0.35, 1.5)
bell("Ice Chime", 520, 3.5, 0.25, 0.9)
bell("Anvil Ghost", 147, 1.41, 0.6, 0.6, strike=-0.05, k=dict(fxDrive=3))
bell("Gong Rot", 82, 1.73, 0.5, 2.8, pins="Env2Sig>A")
P("Cross Clang", "Osc1>J~0.6 Osc2>I~0.4 Osc1>D Osc2>D " + VCA + " Key>I! Key>J!",
  dict(OUT, **ONE, o1Freq=osc(311), o1Saw=6, o2Freq=osc(440), o2Sq=6, o2Shape=4, eDecay=dec(0.7), eSignal=6),
  mw="MW>J~-0.25 MW>O2Sh~-1", breath=("Osc2", 3))
fold_bell("Folded Bell", 330, 1.2, 9, 0.3)
fold_bell("Bitter Tine", 660, 0.5, 8, 0.25, sym=7)
tube("Organ Pipe Hit", 196, 0.25, 2, 0.03, exc="Osc4>E3In", ring=0.9, k=dict(o4Freq=osc(1200), o4Saw=7),
     mw="MW>CmbFb~0.4 MW>O4F~-0.4")

# --- 017-024 ring objects ------------------------------------------------------------
# two ring modulators of four oscillators (osc 2 x osc 5, osc 4 x osc 6) into
# the high pass, envelope 1 -> outputs; the key tracks osc 2, 4, 5 (red pins):
# sheet metal, cans, coils at a pitch. Breath: the high pass through envelope 3.
def ring_obj(name, f2, f5, f4, f6, dk, hp_hz, resp=3, noise=0, pins="", k=None, mw=None, track=True, body="HP"):
    kk = dict(out1Level=7, out2Level=7, **ONE, o2Freq=osc(f2), o2Sq=7, o5Freq=osc(f5), o5Sq=7, o4Freq=osc(f4),
              o4Saw=7, o6Freq=lfo(f6), o6Sq=7, rmLevel=7, rm2Level=7, nzLevel=noise, nzColour=8,
              hpFreq=ext(hp_hz), hpResp=resp, hpLevel=9, eDecay=dec(dk), eSignal=7)
    kk.update(k or {})
    if dk > 2.0: LONG.add(f"{len(BANK) + 1:03d} {name}")
    keys = "Key>J! Key>O5F! Key>O4F! " if track else ""
    P(name, f"Osc2>E Osc5>F Osc4>R2A Osc6Sq>R2B Ring>HpIn Ring2>HpIn {'Noise>HpIn ' if noise else ''}HP>D {VCA} "
      + keys + pins, kk, mw=mw or "MW>HpF~-1 MW>O5F~-0.3", vel="Vel>O~0.25 Vel>HpF~-0.3", breath=(body, 3))

ring_obj("Tin Plate", 196, 293, 415, 180, 1.4, 900)
ring_obj("Burnt Sheet", 165, 235, 452, 210, 2.6, 600, noise=4, pins="Ring2>FldIn Folder>D",
         k=dict(fldFold=4, fldLevel=5, eOn=on(0.03)), mw="MW>FldGain~-1 MW>HpF~-0.5")
ring_obj("China Bone", 145, 312, 407, 140, 1.0, 700, pins="Ring>FldIn Folder>D", k=dict(fldFold=6, fldSym=7, fldLevel=6),
         mw="MW>FldGain~-1 MW>O5F~-0.3")
ring_obj("Coil Spring", 98, 104, 207, 60, 0.9, 300, resp=7, pins="Trap2>J~0.15",
         k=dict(**E2, e2Trap=7, e2Decay=dec(0.3)), mw="MW>HpResp~-0.4 MW>HpF~-1")
ring_obj("Rusted Can", 262, 370, 494, 300, 0.35, 1200, resp=5, noise=3)
ring_obj("Glass Shard", 880, 1245, 1661, 460, 0.25, 2500, resp=8)
ring_obj("Oil Drum", 73, 98, 155, 90, 0.8, 120, resp=6, pins="HP>H Filter>D", body="Filter",
         k=dict(fFreq=flt(500), fResp=6, fLevel=6), mw="MW>N~-0.25 MW>O5F~-0.3")
P("Ring Pot", "Filter>R2A Osc6Sq>R2B Ring2>D Filter>D " + VCA + " Trap2>N~0.22 Key>N!",
  dict(OUT, **ONE, **E2, fFreq=d1(flt(110) + 1.2), fResp=10, fLevel=7, o6Freq=lfo(330), o6Sq=6, rm2Level=6,
       eDecay=dec(0.5), eSignal=6, e2Trap=8, e2Decay=dec(0.08)),
  mw="MW>O6F~-0.4 MW>F1Resp~0.3", breath=("Ring2", 3), bendRange=5)
tune(BANK[-1][0], 110, "fFreq", 1.0, 0.2, 0.35)

# --- 025-032 shells ----------------------------------------------------------------
# bodies that ring at a pitch: filter 2 oscillating behind envelope 1; the
# trapezoid of envelope 3 lifts it at the hit through a knob pin and envelope
# 3 also gates the skin (noise -> filter 1). Clay, hide, iron. KEY tunes.
# Breath: the body through envelope 2 (the shell sings under the finger).
def shell(name, hz, body, sweep, skin=4, skin_hz=2500, pins="", k=None, sweep_s=0.05, mw=None, src="Filter2"):
    kk = dict(OUT, **ONE, **E3, f2Freq=d1(flt(hz) + 5.5 * sweep), f2Resp=10, f2Level=7,
              eDecay=dec(body), eSignal=6, e3Trap=8, e3Decay=dec(sweep_s), e3Signal=skin,
              nzLevel=7, nzColour=6, fFreq=flt(skin_hz), fResp=4, fLevel=8)
    kk.update(k or {})
    n = P(name, f"{src}>D {VCA} Trap3>F2F~{sweep} Key>F2F! Noise>H Filter>E3In Env3Sig>A Env3Sig>C " + pins, kk,
          mw=mw or "MW>E3Dec~-0.5 MW>N~-0.15", vel="Vel>O~0.25 Vel>N~-0.1", breath=(src, 2), bendRange=7)
    tune(n, hz, "f2Freq", 1.0, 0.15, 0.3)

shell("Clay Pot", 147, 0.5, 0.15, skin=2, skin_hz=900)
shell("Talking Hide", 150, 0.6, 0.35, sweep_s=0.25)
shell("Bog Gourd", 220, 0.3, 0.12, skin=5, skin_hz=4000)
shell("Iron Lung", 98, 0.6, 0.3, src="Folder", pins="Filter2>FldIn", k=dict(fldFold=5, fldSym=6, fldLevel=7),
      mw="MW>FldGain~-0.6 MW>E3Dec~-0.5")
shell("Udu Breath", 82, 0.9, -0.1, skin=1, skin_hz=500, sweep_s=0.15)
shell("Barrel Knock", 123, 0.35, 0.2, skin=6, skin_hz=1500, pins="Env3Sig>CmbIn Comb>A Comb>C Key>CmbF",
      k=dict(cmbFreq=ext(246), cmbFb=8.5, cmbDamp=4, cmbLevel=5), mw="MW>CmbFb~-0.3 MW>N~-0.15")
P("Water Drop", "Noise>D EnvSig>F2In Noise>F2In~0.08 Filter2>E3In Env3Sig>A Env3Sig>C Trap3>F2F~-0.15 Key>F2F!",
  dict(OUT, **ONE, **E3, nzLevel=7, nzColour=5, eDecay=dec(0.004), eSignal=7, f2Freq=flt(1400), f2Resp=6.2,
       f2Level=9, e3Decay=dec(1.2), e3Signal=6, e3Trap=8),
  mw="MW>F2Resp~-0.1 MW>E3Dec~-0.4", breath=("Filter2", 2))
def bar(name, hz, k=None):
    # osc 5 pulse burst into filter 1 just under oscillation: a struck bar
    kk = dict(OUT, **ONE, o5Freq=osc(hz), o5Sq=7, o5Shape=2, fFreq=flt(hz), fResp=6.0, fLevel=9,
              eDecay=dec(0.02), eSignal=7, **E3, e3Decay=dec(0.4), e3Signal=6)
    kk.update(k or {})
    P(name, "Osc5>D EnvSig>H Osc5>H~0.15 Filter>E3In Env3Sig>A Env3Sig>C Key>O5F Key>N!", kk,
      mw="MW>F1Resp~-0.08 MW>O5Sh~-0.5", breath=("Filter", 2))
bar("Bone Marimba", 330)

# --- 033-040 grains ----------------------------------------------------------------
# rattles, crackles, insects: random voltages, chopped noise, combs retuned at
# every grain. Breath: the grain source through a free envelope.
P("Seed Pod", "Noise>HpIn HP>D HP>E2In " + VCA + " Env2Sig>A Env2Sig>C Osc6Sq>L~0.6",
  dict(OUT, **ONE, **E2, nzLevel=8, nzColour=7, hpFreq=ext(1200), hpResp=4, hpLevel=8, eDecay=dec(0.05), eSignal=6,
       o6Freq=lfo(38), o6Sq=7, e2Decay=dec(0.25), e2Signal=4),
  mw="MW>O6F~-0.5 MW>HpF~-1", breath=("HP", 3))
P("Glitch Rain", "Noise>E3In Env3Sig>CmbIn Noise>CmbIn~0.06 Comb>D " + VCA + " Random>CmbF~0.5",
  dict(OUT, **ONE, **E3, nzLevel=8, nzColour=7, e3Decay=dec(0.15), e3Signal=7, cmbFreq=ext(900), cmbFb=8.8,
       cmbDamp=2, cmbLevel=7, rndLevel=8, rndRate=8, eDecay=dec(0.4), eSignal=6),
  mw="MW>RndRate~0.6 MW>CmbFb~-0.3", breath=("Comb", 2))
P("Termite Box", "Noise>E Osc6Sq>F Ring>F2In Filter2>D " + VCA + " Random>F2F~0.5",
  dict(OUT, **ONE, nzLevel=8, nzColour=6, o6Freq=lfo(9), o6Sq=7, o6Shape=8, rmLevel=8, f2Freq=flt(1800), f2Resp=7,
       f2Level=8, rndLevel=8, rndRate=8.5, eDecay=dec(0.7), eSignal=6) | dict(eAttack=att(0.05)),
  mw="MW>O6F~-0.5 MW>F2F~-0.25", breath=("Filter2", 2))
P("Dice Blip", "Osc5>F2In Filter2>D " + VCA + " Random>O5F~0.6 Random>F2F~0.3 Key>O5F!",
  dict(OUT, **ONE, o5Freq=osc(520), o5Sq=7, o5Shape=4, f2Freq=flt(1500), f2Resp=7, f2Level=8, rndLevel=8,
       eDecay=dec(0.12), eSignal=6),
  mw="MW>O5Sh~-1 MW>F2F~-0.2", breath=("Filter2", 2))
P("Gravel Tin", "Noise>E Osc2>F Ring>HpIn HP>D " + VCA + " Osc6Sq>J~0.3 Key>J!",
  dict(OUT, **ONE, nzLevel=8, nzColour=4, o2Freq=osc(700), o2Sq=7, o6Freq=lfo(23), o6Sq=7, rmLevel=8,
       hpFreq=ext(1500), hpResp=6, hpLevel=8, eDecay=dec(0.3), eSignal=7) | dict(eAttack=att(0.015)),
  mw="MW>O6F~-0.5 MW>HpF~-1", breath=("HP", 2))
P("Cicada Wire", "Osc4>E Osc6Sq>F Ring>CmbIn Comb>D " + VCA + " Key>CmbF Key>O4F!",
  dict(OUT, **ONE, o4Freq=osc(3000), o4Saw=6, o6Freq=lfo(70), o6Sq=7, o6Shape=8, rmLevel=7, cmbFreq=ext(1300),
       cmbFb=9.0, cmbDamp=2, cmbLevel=7, eDecay=dec(0.8), eSignal=6) | dict(eAttack=att(0.08)),
  mw="MW>O6F~-0.4 MW>CmbFb~-0.25", breath=("Comb", 2))
P("Static Crackle", "Noise>HpIn HP>D " + VCA + " Random>HpF~0.6 Random>L~0.4",
  dict(OUT, **ONE, nzLevel=8, nzColour=9, hpFreq=ext(2500), hpResp=7, hpLevel=8, rndLevel=8, rndRate=9.5,
       eDecay=dec(0.5), eSignal=7),
  mw="MW>RndRate~0.6 MW>HpF~-1", breath=("HP", 2))
P("Spore Cloud", "Noise>E Noise2>F Ring>F2In Filter2>D " + VCA + " Random>F2F~0.4",
  dict(OUT, **ONE, nzLevel=7, nzColour=6, n2Level=7, n2Colour=2, rmLevel=7, f2Freq=flt(800), f2Resp=7, f2Level=7,
       rndLevel=7, rndRate=7.5, rndGlide=3, eDecay=dec(1.0), eSignal=6),
  mw="MW>RndRate~-0.6 MW>F2F~-0.12", breath=("Filter2", 2))

# --- 041-048 friction ----------------------------------------------------------------
# held: the key holds envelope 1 (Key Held, On 0: the sound lasts while the
# key is down and dies at release); noise rubs a resonator kept near its edge;
# aftertouch bows harder (AT on the feedback / Response) and opens the output
# (AT>O): the whole sound is the breath.
FRICT = dict(OUT, eAttack=att(0.12), eOn=0, eOff=10, trigMode=1)
def friction(name, pins, k, mw):
    kk = dict(FRICT)
    kk.update(k)
    P(name, pins + " " + VCA + " AT>O~0.12 AT>P~0.12", kk, mw=mw, vel="Vel>O~0.15")

friction("Scraped Wire", "Noise>CmbIn Comb>D AT>CmbFb~-0.4 Key>CmbF",
         dict(nzLevel=6, nzColour=1.2, cmbFreq=ext(196), cmbFb=9.3, cmbDamp=3, cmbLevel=7, eDecay=dec(0.4), eSignal=6),
         "MW>NzCol~-1 MW>CmbFb~-0.15")
friction("Bowed Pipe", "Noise>CmbIn Comb>H Filter>D AT>CmbFb~0.25 Key>CmbF Key>N~0.5",
         dict(nzLevel=5, nzColour=0.8, cmbFreq=ext(220), cmbFb=0.8, cmbDamp=4, cmbLevel=7, fFreq=flt(900), fResp=5,
              fLevel=8, eDecay=dec(0.6), eSignal=6), "MW>N~-0.12 MW>NzCol~-0.6")
friction("Wet Glass", "Noise>H Filter>D AT>F1Resp~-0.05 Key>N!",
         dict(nzLevel=4, nzColour=1.5, fFreq=flt(660), fResp=6.0, fLevel=9, eDecay=dec(0.5), eSignal=7),
         "MW>NzCol~-0.6 MW>N~-0.08")
friction("Creaking Hull", "Noise>CmbIn Comb>D Random>Sl1In Slew1>CmbF~0.3 AT>CmbFb~-0.3 Key>CmbF",
         dict(nzLevel=6, nzColour=1.0, cmbFreq=ext(98), cmbFb=9.0, cmbDamp=5, cmbLevel=7, rndLevel=8, rndRate=6,
              sl1Rate=7, eDecay=dec(0.8), eSignal=6), "MW>RndRate~-0.6 MW>NzCol~-1")
friction("Friction Drum", "Noise>F2In Filter2>D AT>F2Resp~-0.15 AT>F2F~-0.15 Key>F2F!",
         dict(nzLevel=6, nzColour=1.0, f2Freq=flt(110), f2Resp=5.8, f2Level=9, eDecay=dec(0.4), eSignal=7),
         "MW>NzCol~-0.6 MW>F2F~-0.1")
friction("Moaning Duct", "Noise>HpIn HP>H Filter>D AT>HpResp~-0.5 Key>HpF Key>N~0.5",
         dict(nzLevel=6, nzColour=5, hpFreq=ext(330), hpResp=8, hpLevel=8, fFreq=flt(1200), fResp=3, fLevel=8,
              eDecay=dec(0.6), eSignal=6), "MW>HpF~-0.4 MW>N~-0.12")
friction("Singing Saw", "Osc4>FldIn Folder>H Filter>D AT>FldGain~-0.6 Osc6Tri>O4F~0.06 Key>O4F! Key>N~0.5",
         dict(o4Freq=osc(392), o4Sine=7, fldFold=2, fldLevel=7, o6Freq=lfo(5), o6Tri=6, fFreq=flt(2000), fResp=3,
              fLevel=8, eDecay=dec(0.7), eSignal=6) | dict(eAttack=att(0.3)), "MW>FldGain~-1 MW>N~-0.12")
friction("Rubbed Bowl", "Noise>CmbIn Comb>FldIn Folder>D AT>CmbFb~-0.15 AT>FldGain~-0.4 Key>CmbF",
         dict(nzLevel=5, nzColour=6, cmbFreq=ext(523), cmbFb=9.4, cmbDamp=2, cmbLevel=7, fldFold=3, fldSym=6,
              fldLevel=7, eDecay=dec(1.2), eSignal=6), "MW>FldGain~-1 MW>NzCol~-0.5")

# --- 049-056 machines -------------------------------------------------------------------
# electric and mechanical: sweeps, sirens, solenoids, basses with a motor.
P("Laser Rot", "Osc4>FldIn Folder>D " + VCA + " Trap2>O4F~0.5 Key>O4F!",
  dict(OUT, **ONE, **E2, o4Freq=osc(1800), o4Sine=7, fldFold=5, fldLevel=7, eDecay=dec(0.3), eSignal=6,
       e2Trap=8, e2Decay=dec(0.12)),
  mw="MW>E2Dec~-0.5 MW>FldGain~-0.5", breath=("Folder", 3))
P("Slew Siren", "Osc1>D " + VCA + " Random>Sl1In Slew1>I~0.5 Key>I!",
  dict(OUT, **ONE, o1Freq=osc(400), o1Saw=4, o1Sine=6, rndLevel=8, sl1Rate=5.5, eDecay=dec(0.6), eSignal=6),
  mw="MW>O1Sh~-1 MW>RndRate~-0.4", breath=("Osc1", 2))
P("Metal Zap", "Osc2>E Osc4>F Ring>D " + VCA + " Trap2>J~0.4 Trap2>O4F~0.3 Key>J! Key>O4F!",
  dict(OUT, **ONE, **E2, o2Freq=osc(900), o2Sq=7, o4Freq=osc(1300), o4Sine=7, rmLevel=7, eDecay=dec(0.25),
       eSignal=6, e2Trap=8, e2Decay=dec(0.1)),
  mw="MW>E2Dec~-0.5 MW>O4F~-0.4", breath=("Ring", 3))
P("Solenoid", "Osc2>D " + VCA + " Osc6Sq>J~0.25 Key>J!",
  dict(OUT, **ONE, o2Freq=osc(660), o2Sq=6, o2Shape=3, o6Freq=lfo(12), o6Sq=7, eDecay=dec(0.4), eSignal=6),
  mw="MW>O6F~-0.5 MW>O2Sh~-0.6", breath=("Osc2", 2))
P("Bit Rot", "Osc4>FldIn Folder>H Filter>D " + VCA + " Random>FldGain~-0.6 Key>O4F! Key>N~0.5",
  dict(OUT, **ONE, o4Freq=osc(110), o4Saw=7, fldFold=4, fldLevel=7, rndLevel=8, fFreq=flt(1200), fResp=4,
       fLevel=8, eDecay=dec(0.35), eSignal=6, fxDrive=3),
  mw="MW>N~-0.12 MW>FldGain~-0.4", breath=("Filter", 2))
def motor(name, hz, cut, sweep, dk, src="Osc1>H", fin="Filter>D", fcol="N", fknob="fFreq", resp=6, body="Filter",
          pins="", k=None):
    kk = dict(OUT, **ONE, **E2, o1Freq=osc(hz), o1Saw=7, o5Freq=osc(hz), o5Sq=7, o5Shape=3,
              eDecay=dec(dk), eSignal=6, e2Trap=8, e2Decay=dec(dk * 0.4))
    kk[fknob] = d1(flt(cut) + 5.5 * sweep)
    kk["fResp" if fknob == "fFreq" else "f2Resp"] = resp
    kk["fLevel" if fknob == "fFreq" else "f2Level"] = 8
    kk.update(k or {})
    rcol = "F1Resp" if fknob == "fFreq" else "F2Resp"
    P(name, f"{src} {fin} {VCA} Trap2>{fcol}~{sweep} Key>I! Key>O5F! Key>{fcol}~0.5 " + pins, kk,
      mw=f"MW>E2Dec~-0.5 MW>{rcol}~-0.3", vel=f"Vel>O~0.2 Vel>{fcol}~-0.08", breath=(body, 3))
motor("Rubber Motor", 65, 180, 0.25, 0.7, src="Osc5>F2In", fin="Filter2>D", fcol="F2F", fknob="f2Freq", resp=7,
      body="Filter2")
motor("Acid Relay", 98, 250, 0.4, 0.4, resp=8, k=dict(fxDrive=5))
P("Growl Gear", "Osc1>J~0.45 Osc2>H Filter>D " + VCA + " Trap2>N~0.25 Key>I! Key>J! Key>N~0.5",
  dict(OUT, **ONE, **E2, o1Freq=osc(98), o1Sine=7, o2Freq=osc(65), o2Sq=7, o2Shape=4, fFreq=d1(flt(400) + 1.4),
       fResp=5, fLevel=8, eDecay=dec(0.6), eSignal=6, e2Trap=8, e2Decay=dec(0.15)),
  mw="MW>I~-0.1 MW>O2Sh~-0.6", breath=("Filter", 3))

# --- 057-064 keyboard maps and chaos -------------------------------------------------------
# maps: the key moves what is not a pitch (feedback, fold, ring, resonance)
# or tracks a pitch the wrong way: every key another object. Chaos: feedback
# loops, always behind an envelope (they start at the key and die).
P("Junk Map", "Noise>E3In Env3Sig>CmbIn Noise>CmbIn~0.06 Comb>D " + VCA + " Key>CmbF~-0.6 Key>CmbFb~1 Key>F1Resp~0.5",
  dict(OUT, **ONE, **E3, nzLevel=8, nzColour=1.0, e3Decay=dec(0.01), e3Signal=7, cmbFreq=ext(300), cmbFb=7,
       cmbDamp=3, cmbLevel=7, eDecay=dec(0.7), eSignal=6),
  mw="MW>NzCol~-1 MW>E3Dec~-0.6", breath=("Comb", 2))
P("Foundry Map", "Osc4>FldIn Folder>D " + VCA + " Key>FldGain~1 Key>O4F~0.3 Trap2>FldGain~0.3",
  dict(OUT, **ONE, **E2, o4Freq=osc(150), o4Sine=7, fldFold=3, fldSym=6, fldLevel=7, eDecay=dec(0.6), eSignal=6,
       e2Trap=8, e2Decay=dec(0.2)),
  mw="MW>FldGain~1 MW>O4Sh~-0.6", breath=("Folder", 3))
P("Radio Map", "Osc2>E Osc4>F Ring>HpIn HP>D " + VCA + " Key>J~0.3 Key>O4F~-0.5 Key>HpResp~1",
  dict(OUT, **ONE, o2Freq=osc(500), o2Sq=7, o4Freq=osc(700), o4Sine=7, rmLevel=7, hpFreq=ext(600), hpResp=6,
       hpLevel=8, eDecay=dec(0.5), eSignal=7),
  mw="MW>HpF~-1 MW>J~-0.25", breath=("HP", 2))
P("Swamp Map", "Noise>F2In Filter2>D " + VCA + " Key>F2F~-0.5 Key>NzCol~1 Trap3>F2F~0.2",
  dict(OUT, **ONE, **E3, nzLevel=7, nzColour=5, f2Freq=flt(400), f2Resp=6.1, f2Level=9,
       eDecay=dec(0.6), eSignal=7, e3Trap=7, e3Decay=dec(0.1)),
  mw="MW>F2Resp~-0.1 MW>NzCol~-0.6", breath=("Filter2", 2))
def chaos(name, pins, k, mw, body):
    kk = dict(OUT, **ONE)
    kk.update(k)
    P(name, pins + " " + VCA, kk, mw=mw, breath=(body if isinstance(body, tuple) else (body, 2)) if body else None)

chaos("Comb Loop", "Comb>H Filter>CmbIn Noise>CmbIn Filter>D Key>CmbF Key>N~0.5",
      dict(nzLevel=4, cmbFreq=ext(180), cmbFb=8, cmbDamp=3, cmbLevel=6, fFreq=flt(900), fResp=7, fLevel=7,
           eDecay=dec(0.6), eSignal=6), "MW>N~-0.25 MW>F1Resp~-0.3", "Filter")
chaos("Fold Feedback", "Folder>H Filter>FldIn Filter>D Noise>H Osc6Tri>FldGain~0.4",
      dict(nzLevel=3, fldFold=6, fldLevel=6, fFreq=flt(500), fResp=8, fLevel=7, o6Freq=lfo(7), o6Tri=6,
           eDecay=dec(0.8), eSignal=6), "MW>N~-0.25 MW>FldGain~-0.5", "Filter")
chaos("Scream Gate", "HP>HpIn HP>D Osc3Sq>HpF~0.3 Noise>HpIn",
      dict(hpFreq=ext(900), hpResp=9.5, hpLevel=9, o3Freq=lfo(25), o3Sq=6, nzLevel=5, eDecay=dec(0.5), eSignal=8,
           out1Level=8, out2Level=8), "MW>O3Sh~-0.6 MW>HpF~-1", "HP")
chaos("Collapse", "Out1>H Filter>D Osc1>H Trap2>N~0.3 Slew1>I~0.5 Random>Sl1In",
      dict(**E2, fFreq=flt(250) + 1.6, fResp=9, fLevel=7, o1Freq=osc(60), o1Saw=7, e2Trap=7, e2Decay=dec(0.8),
           rndLevel=8, sl1Rate=6, eDecay=dec(1.5), eSignal=6, fxDrive=4), "MW>N~-0.12 MW>RndRate~-0.5", ("Filter", 3))

# ---------------------------------------------------------------------------
TARGET, PEAK = -20.0, -3.0   # median rms over the 400 ms after note-on / largest peak (dBFS) of 8 hits at C3, for --render
LEAK = -50.0                 # level after the hit (envelope closed): VCA leakage of an oscillating filter

def render(exe, d, path, secs=3.0, times=(0.1,)):
    """ems_render: offline renderer of the real-time engine (same interface as
    evo_render: mode path seconds note [note-off time] k=v...). One note C3
    (48), velocity 0.8, aftertouch 0, mod wheel 0, held 0.4 s. Returns the mono
    sum of the stereo output as a list of floats."""
    args = {k: v for k, v in d.items() if not k.startswith("_") and v != PDEF[k][2]}
    env = dict(os.environ, SR="48000", FLOAT="1", VEL="0.8", PRESS="0", HOLD="0.4",
               MODWHEEL=str(d.get("_mw", 0)))
    cmd = [exe, "0", path, f"{secs:g}", "48"] + [f"{t:g}" for t in times] + [f"{k}={v:g}" for k, v in args.items()]
    subprocess.run(cmd, env=env, check=True, capture_output=True)
    import array, struct
    raw = open(path, "rb").read()
    ch = struct.unpack("<H", raw[22:24])[0]           # 32-bit float WAV, 44-byte header
    a = array.array("f"); a.frombytes(raw[44:44 + (len(raw) - 44) // 4 * 4])
    render.chpeak = max((abs(v) for v in a), default=0.0)   # per-channel peak (panned patches)
    render.raw, render.ch = a, ch
    return [sum(a[i:i + ch]) / ch for i in range(0, len(a) - ch + 1, ch)]

HITS = [0.1 + 0.5 * i for i in range(8)]
def hit_stats(exe, d, path, sr=48000):
    """8 hits 0.5 s apart in one render: the noise runs on, so every hit is a
    different slice of it (noise-driven patches vary 3x in peak from hit to hit,
    as on the instrument). Returns median rms over the 400 ms after each
    note-on, and the largest per-channel peak of the 8."""
    x = render(exe, d, path, secs=HITS[-1] + 0.5, times=HITS)
    a, ch = render.raw, render.ch
    rms, peak = [], 0.0
    for t in HITS:
        i0, i1 = int(t * sr), int((t + 0.4) * sr)
        seg = x[i0:i1]
        rms.append(math.sqrt(sum(v * v for v in seg) / max(1, len(seg))))
        peak = max(peak, max((abs(v) for v in a[i0 * ch:i1 * ch]), default=0.0))
    rms.sort()
    return rms[len(rms) // 2], peak

def stats(x, sr=48000):
    hit = x[int(0.1 * sr):int(0.5 * sr)]          # loudness of one hit: note-on at 0.1 s, 400 ms
    rms = math.sqrt(sum(v * v for v in hit) / max(1, len(hit)))
    peak = max((abs(v) for v in x), default=0.0)
    tail = x[int(2.2 * sr):]
    trms = math.sqrt(sum(v * v for v in tail) / max(1, len(tail)))
    return rms, peak, any(v != v for v in x), trms

def pitch(x, sr=48000, t0=0.12, t1=0.30, fmin=30.0, fmax=2000.0):
    """fundamental of the ring between t0 and t1 (normalised autocorrelation)"""
    seg = x[int(t0 * sr):int(t1 * sr)]
    n = len(seg)
    if n < 100: return 0.0
    m = sum(seg) / n; seg = [v - m for v in seg]
    e = sum(v * v for v in seg)
    if e <= 0: return 0.0
    # first autocorrelation peak after the first zero crossing (the period)
    r = lambda L: sum(seg[i] * seg[i + L] for i in range(0, n - L, 2)) / e
    L = max(1, int(sr / fmax))
    while L < int(sr / fmin) and r(L) > 0: L += 1
    best, lag = 0.0, 0
    while L < int(sr / fmin):
        v = r(L)
        if v > best: best, lag = v, L
        elif lag and v < best - 0.2: break          # past the first peak
        L += 1
    if not lag: return 0.0
    # parabolic interpolation of the peak
    y0, y1, y2 = r(lag - 1), best, r(lag + 1)
    den = y0 - 2 * y1 + y2
    return sr / (lag + (0.5 * (y0 - y2) / den if den else 0.0))

def calibrate_pitch(exe, name, d, path):
    """pitched patches: move the tuning knob until the sound is at the target
    pitch at C3 (autocorrelation in the patch's window)"""
    hz, knob, per_oct, t0, t1 = TUNE[name]
    f = 0.0
    for _ in range(6):
        f = pitch(render(exe, d, path, secs=t1 + 0.2), t0=0.1 + t0, t1=0.1 + t1, fmin=25.0)
        if os.environ.get("TRACE"): print(f"    {name} {knob} {d[knob]:.2f} -> {f:.1f} Hz", flush=True)
        if f <= 0: return 0.0
        err = math.log2(hz / f)
        if abs(err) < 0.02: break
        d[knob] = round(min(10, max(0, d[knob] + per_oct * err)), 2)
    return f

def xml(name, d):
    out = ['<?xml version="1.0" encoding="UTF-8"?>', "", f'<EmsPreset name="{name}" version="1">']
    for pid, (lo, hi, df) in PDEF.items():
        v = d.get(pid, df)
        if pid in STATE and v == df: continue      # state slots: only what differs from the default
        out.append(f'  <Param id="{pid}" value="{v:g}"/>')
    out.append("</EmsPreset>")
    return "\n".join(out) + "\n"

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--render", help="path of ems_render: test and level-match the bank")
    ap.add_argument("--out", default=os.path.join(HERE, "..", "presets", "factory"))
    ap.add_argument("--dry", action="store_true")
    a = ap.parse_args()
    assert len(BANK) == 64, len(BANK)
    names = [n for n, _ in BANK]
    assert len(set(names)) == 64
    problems = []
    if a.render:
        tmp = tempfile.mkdtemp()
        wav = os.path.join(tmp, "p.wav")
        for name, d in BANK:
            if name in TUNE:
                f = calibrate_pitch(a.render, name, d, wav)
                hz, knob = TUNE[name][:2]
                print(f"{name:28s} tuned {knob} {d[knob]:5.2f}  pitch {f:7.1f} Hz (target {hz:g})", flush=True)
                if f <= 0 or abs(math.log2(hz / f)) > 0.1: problems.append((name, f"pitch {f:.1f} Hz"))
        for name, d in BANK:
            for _ in range(3):
                _, _, bad, trms = stats(render(a.render, d, wav))
                rms, peak = hit_stats(a.render, d, wav)
                if bad or rms < 1e-5: break
                db = min(TARGET - 20 * math.log10(rms), PEAK - 20 * math.log10(peak))
                vol = max(5, min(100, round(d["volume"] + 2 * db)))    # Volume: 0.5 dB / step
                if vol == d["volume"]: break
                d["volume"] = vol
            status = "BROKEN" if bad else ("SILENT" if rms < 1e-5 else ("CLIP" if peak > 0.99 else ""))
            if not status and name not in LONG and trms > 10 ** (LEAK / 20): status = f"LEAK {20*math.log10(trms):.0f} dB"
            print(f"{name:28s} vol {d['volume']:3.0f}  rms {20*math.log10(max(rms,1e-9)):6.1f} dB"
                  f"  peak {20*math.log10(max(peak,1e-9)):6.1f} dB  {status}")
            if status: problems.append((name, status))
    if problems: print("problems:", problems)
    if a.dry:
        for name, d in BANK:
            pins = " ".join(f"{k[3:]}{'r' if v == 2 else ('~' + format(d.get('amt' + k[3:], AMT_DEF), 'g') if v == 3 else '')}"
                            for k, v in d.items() if k.startswith("pin") and v)
            print(f"{name:24s} {pins}")
        return
    os.makedirs(a.out, exist_ok=True)
    for name, d in BANK:
        with open(os.path.join(a.out, name + ".emspreset"), "w") as f:
            f.write(xml(name, d))
    print(f"wrote {len(BANK)} presets to {os.path.normpath(a.out)}")

if __name__ == "__main__":
    main()
