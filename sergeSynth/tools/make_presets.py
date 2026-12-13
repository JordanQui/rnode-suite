#!/usr/bin/env python3
"""Factory bank of Serge: 72 dark percussions (bank_dark.py), then the 48 struck,
rubbed and unstable objects written here.

  python3 tools/make_presets.py --render BUILD/serge_render [--out presets/factory] [--only N] [--dry]

Rules of the bank (those of the Boucla and Sinthi banks): no kick / snare / hat
imitation, nothing plays by itself, no reverb nor delay, every modulation is a
cable you can see. On every patch velocity = strike, mod wheel = timbre,
aftertouch opens an amplifier so that the body breathes while the key is held.
What is unstable is a loop of circuits, not a random generator.

  073-080  struck      the VCFQ trigger: a resonator hit by its own latch
  081-088  metal       cross FM, ring modulator, resonant equalizer
  089-096  folded      one oscillator, slopes on the wave multipliers
  097-104  slopes      the slope generators as oscillators, dividers, formants
  105-112  friction    key held, noise or stick-slip against a resonator
  113-120  chaos       feedback loops, closed by a slope

--render plays each patch, sets its volume and checks silence, clipping, tail,
wheel and touch; the report is printed.
"""
import argparse, os, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
A = {"P": "key.PITCH", "G": "key.GATE", "T": "key.TRIG", "V": "key.VEL", "A": "key.TOUCH", "W": "key.WHEEL", "B": "key.BREATH", "F": "key.FOOT", "BD": "key.BEND"}
BANK = []


def patch(name, cables, **knobs):
    BANK.append((name, cables, knobs))


def amp(src, env, n=1, vel=.3, touch=.8, to="out.BOTH", peak=True):
    """signal through VCA n, opened by velocity and by the higher of an envelope
    and aftertouch (PEAK): pressing holds the body, it never adds to the strike.
    The gain knob takes back the offset that velocity adds at 0.8."""
    if touch > .1 and peak:
        return f"{env} > pkt.A; A > pkt.B@{touch}; pkt.PEAK > vca{n}.VC; {src} > vca{n}.IN; V > vca{n}.VC@{vel}; vca{n}.OUT > {to};"
    return f"{src} > vca{n}.IN; {env} > vca{n}.VC; V > vca{n}.VC@{vel}; A > vca{n}.VC@{touch}; vca{n}.OUT > {to};"


def breath(dst, src="rnd.PINK", n=2, amt=1.0):
    """aftertouch blows a signal into a resonator through VCA n"""
    return f"{src} > vca{n}.IN; A > vca{n}.VC; vca{n}.OUT > {dst}@{amt};"


G = dict(vca1Gain=-2.4)
VOL0 = 30

# ---------------------------------------------------------------- 01-08 struck
patch("Wax Drum", "T > vcfA.TRIG, dsg1.TRIG, dsg2.TRIG; P > vcfA.1V/OCT; dsg1.OUT > vcfA.VC F; vcfA.BAND > vcmM.IN 2; W > vcmM.VC@.45;"
      + breath("vcfA.IN") + amp("vcmM.OUT", "dsg2.OUT"),
      vcfAFreq=2.7, vcfAQ=3.2, vcfAVcF=.14, vcfAGain=6, dsg1Rise=0, dsg1Fall=4.6, dsg2Rise=0, dsg2Fall=7.2, vcmMFold=2.8, **G)
patch("Hollow Log", "T > vcfA.TRIG, vcfB.TRIG, dsg1.TRIG; P > vcfA.1V/OCT, vcfB.1V/OCT; vcfA.BAND > ring.X; vcfB.BAND > ring.Y; W > ring.VC X@-.4, vcfB.VC F, vcfA.VC F@.6;"
      "ring.OUT > mix1.1; vcfA.BAND > mix1.2;" + breath("vcfA.IN, vcfB.IN") + amp("mix1.OUT", "dsg1.OUT"),
      vcfAFreq=3.9, vcfAQ=2.9, vcfAVcF=.2, vcfBFreq=5.25, vcfBQ=2.6, vcfBVcF=.3, vcfAGain=5, vcfBGain=5, mix1A=10, mix1B=3, dsg1Rise=0, dsg1Fall=7, ringBal=7, **G)
patch("Slack Skin", "T > dsg1.TRIG, dsg2.TRIG, vcfA.TRIG; P > vcfA.1V/OCT; vcfA.LOW > vcfA.VC F@.5; dsg1.OUT > vcfA.VC F@-.4; W > vcfA.VC F@.25; vcfA.LOW > vcmB.IN 1; W > vcmB.VC@.4;"
      "vcmB.OUT > mix1.1; vcfA.BAND > mix1.2;" + breath("vcfA.IN") + amp("mix1.OUT", "dsg2.OUT"),
      vcfAFreq=3.1, vcfAQ=3.8, vcfAVcF=.3, vcfAGain=7, dsg1Rise=3.2, dsg1Fall=6, dsg2Rise=0, dsg2Fall=7.4, vcmBAmt=3.5, mix1A=6, mix1B=6, **G)
patch("Bone Pair", "T > vcfA.TRIG, dtg1.TRIG, dsg1.TRIG; dtg1.END > vcfB.TRIG; P > vcfA.1V/OCT, vcfB.1V/OCT; vcfA.BAND > vcfB.VC F@.35; vcfB.BAND > vcfA.VC F@.35; W > vcfA.VC F@.3, vcfB.VC F@-.25;"
      + breath("vcfA.IN, vcfB.IN") + "vcfA.BAND > mix1.1; vcfB.BAND > mix1.2;" + amp("mix1.OUT", "dsg1.OUT"),
      vcfAFreq=5.9, vcfAQ=3.2, vcfAVcF=.5, vcfBFreq=6.55, vcfBQ=3.4, vcfBVcF=.5, dtg1Rise=2.5, dtg1Fall=5.4, dsg1Rise=0, dsg1Fall=6.9, **G)
patch("Clay Throat", "T > dsg1.TRIG, dsg2.TRIG, vcfA.TRIG; P > vcfA.1V/OCT, vcfB.1V/OCT@.5; vcfA.HIGH > vcmT.IN; vcmT.OUT > vcfB.IN; dsg1.OUT > vcfB.VC F, vcfB.VC Q@-.3; W > vcfB.VC F@1, vcfB.VC Q@.25; W > prc1.A; prc1.OUT > vcmT.VC;"
      + breath("vcfA.IN", "rnd.WHITE") + "vcfB.BAND > mix1.1; vcfA.LOW > mix1.2;" + amp("mix1.OUT", "dsg2.OUT"),
      vcfAFreq=3.5, vcfAQ=3.4, vcfAGain=4, vcfBFreq=4.8, vcfBQ=2.6, vcfBVcF=.3, vcfBGain=8, dsg1Rise=3.6, dsg1Fall=5.6, dsg2Rise=0, dsg2Fall=7.2, vcmTGain=5, prc1A=.4, prc1Off=1.6, **G)
patch("Split Bell", "T > vcfA.TRIG, vcfB.TRIG, dsg1.TRIG; P > vcfA.1V/OCT, vcfB.1V/OCT; vcfA.BAND > vcmM.IN 1; vcfB.BAND > vcmM.IN 2; W > vcmM.VC@.5; vcmM.OUT > req.IN;"
      + breath("vcfA.IN, vcfB.IN", "rnd.WHITE", amt=.6) + amp("req.OUT", "dsg1.OUT"),
      vcfAFreq=5.35, vcfAQ=4.6, vcfBFreq=6.12, vcfBQ=4.4, vcmMFold=2.3, dsg1Rise=0, dsg1Fall=8.1, reqB5=6, reqB7=9, reqB8=7, reqB1=-7, reqLvl=4, **G)
patch("Two Stones", "T > vcfA.TRIG, dtg1.TRIG, dsg1.TRIG; dtg1.END > com1.+ IN, vcfB.TRIG; vcfB.HIGH > ring.X; vcfA.BAND > ring.Y; P > vcfA.1V/OCT, vcfB.1V/OCT@-.5; W > vcfB.VC F, dtg1.VC; ring.OUT > mix1.1; vcfA.BAND > mix1.2; vcfB.BAND > mix1.3;"
      + breath("vcfB.IN", "rnd.WHITE") + amp("mix1.OUT", "dsg1.OUT"),
      vcfAFreq=4.3, vcfAQ=1.9, vcfBFreq=7.4, vcfBQ=1.8, vcfBVcF=.25, dtg1Rise=3, dtg1Fall=6.1, dtg1Vc=.2, mix1A=10, mix1B=5, mix1C=4, dsg1Rise=0, dsg1Fall=7.2, **G)
patch("Mud Pulse", "T > vcfA.TRIG, dsg1.TRIG, dsg2.TRIG; P > vcfA.1V/OCT; dsg1.OUT > vcfA.VC F; vcfA.BAND > vcmB.IN 1; vcmB.SQUARE > vcfB.IN; dsg1.OUT > vcfB.VC F; W > vcfB.VC F@.7, vcmB.VC@.3;"
      + breath("vcfA.IN") + "vcfB.LOW > mix1.1; vcfA.LOW > mix1.2;" + amp("mix1.OUT", "dsg2.OUT"),
      vcfAFreq=2.1, vcfAQ=3.5, vcfAVcF=.2, vcfAGain=9, vcfBFreq=3.3, vcfBQ=1.6, vcfBVcF=.2, vcfBGain=5, vcmBAmt=4.5, dsg1Rise=0, dsg1Fall=5.2, dsg2Rise=0, dsg2Fall=7.3, **G)

# ----------------------------------------------------------------- 09-16 metal
patch("Iron Lung", "T > dsg1.TRIG, dsg2.TRIG; P > ntoA.1V/OCT, ntoB.1V/OCT; ntoA.SINE > ntoB.FM; ntoB.SINE > ntoA.FM; dsg1.OUT > ntoA.VC FM@.8, ntoB.VC FM@.6; W > ntoA.VC FM@.5; A > ntoB.VC FM@.4; ntoA.SINE > req.IN;"
      + amp("req.OUT", "dsg2.OUT"), ntoAFreq=.5, ntoBFreq=1.93, ntoAFm=1.5, ntoBFm=3, dsg1Rise=0, dsg1Fall=7.4, dsg2Rise=0, dsg2Fall=8, reqB3=7, reqB6=8, reqB8=5, reqB0=-5, reqLvl=8, **G)
patch("Tin Moth", "T > dsg1.TRIG, dtg1.TRIG; P > ntoA.1V/OCT, ntoB.1V/OCT@.7; ntoA.VAR > ring.X; ntoB.TRI > ring.Y; dtg1.OUT > ntoB.VC F; W > ntoA.VC WAVE, ntoB.VC F@.35; ring.OUT > vcfA.IN; dsg1.OUT > vcfA.VC F;"
      + amp("vcfA.BAND", "dsg1.OUT"), ntoAFreq=2.4, ntoBFreq=3.83, ntoBVcF=.2, ntoAWave=3, ntoAVcW=.6, dtg1Rise=0, dtg1Fall=5.3, dsg1Rise=0, dsg1Fall=6.9, vcfAFreq=6.6, vcfAQ=1.7, vcfAVcF=.1, vcfAGain=8, **G)
patch("Girder", "T > dsg1.TRIG, dsg2.TRIG; P > ntoA.1V/OCT, ntoB.1V/OCT; ntoA.SAW > com1.+ IN; ntoB.SAW > com1.- IN; com1.OUT > req.IN; dsg1.OUT > com1.- IN@.5; W > com1.- IN@.6, ntoB.FM@.0; A > ntoB.VC F@.08;"
      + amp("req.OUT", "dsg2.OUT"), ntoAFreq=1.0, ntoBFreq=1.72, ntoBVcF=.5, com1Th=0.2, dsg1Rise=0, dsg1Fall=6.5, dsg2Rise=0, dsg2Fall=7.5, reqB2=8, reqB4=10, reqB6=9, reqB7=10, reqB9=-6, reqLvl=4, **G)
patch("Cracked Plate", "T > dsg1.TRIG, dsg2.TRIG; P > ntoA.1V/OCT, ntoB.1V/OCT; ntoB.TRI > ntoA.FM; dsg1.OUT > ntoA.VC FM@.9; ntoA.SINE > vcmM.IN 1; ntoB.SINE > vcmM.IN 2@.5; dsg1.OUT > vcmM.VC@.3; W > vcmM.VC@.5, ntoA.VC FM@.4;"
      "vcmM.OUT > vcfA.IN; dsg2.OUT > vcfA.VC F;" + amp("vcfA.HIGH", "dsg2.OUT"), ntoAFreq=1.55, ntoBFreq=2.88, ntoAFm=3, vcmMFold=2.5, vcfAFreq=5.2, vcfAQ=1.2, vcfAVcF=-.08, vcfAGain=7, dsg1Rise=0, dsg1Fall=6.6, dsg2Rise=0, dsg2Fall=7.9, **G)
patch("Coin Spiral", "T > dsg1.TRIG, dtg1.TRIG; P > ntoA.1V/OCT, vcfA.1V/OCT; dsg2.END > dsg2.TRIG; dsg1.OUT > dsg2.VC; W > dsg2.VC@-.5; dsg2.END > vcfA.TRIG; dsg2.END > vcfB.TRIG; vcfA.BAND > ring.X; ntoA.SINE > ring.Y; ring.OUT > mix1.1; vcfB.BAND > mix1.2;"
      + amp("mix1.OUT", "dsg1.OUT"), dsg2Rise=3.1, dsg2Fall=4.2, dsg2Vc=.22, vcfAFreq=6.6, vcfAQ=4.2, vcfBFreq=7.7, vcfBQ=4, ntoAFreq=3.3, dsg1Rise=0, dsg1Fall=7.7, mix1A=10, mix1B=5, **G)
patch("Wire Nest", "T > dsg1.TRIG, dsg2.TRIG; P > ntoA.1V/OCT, ntoB.1V/OCT; ntoA.SAW > ntoB.SYNC; ntoB.VAR > ring.X; ntoA.SINE > ring.Y; dsg1.OUT > ntoB.VC F, ntoB.VC WAVE; W > ntoB.VC F@.5; A > ntoB.VC WAVE@.5; ring.OUT > req.IN;"
      + amp("req.COMB UP", "dsg2.OUT"), ntoAFreq=.95, ntoBFreq=2.7, ntoBVcF=.35, ntoBWave=6, ntoBVcW=-.4, dsg1Rise=0, dsg1Fall=6.8, dsg2Rise=0, dsg2Fall=7.6, reqB5=9, reqB7=9, reqB9=6, reqLvl=9, **G)
patch("Foundry Door", "T > dsg1.TRIG, dsg2.TRIG, vcfA.TRIG; P > ntoA.1V/OCT, vcfA.1V/OCT; vcfA.BAND > ntoA.FM; ntoA.SINE > vcfA.IN; dsg1.OUT > ntoA.VC FM; W > ntoA.VC FM@.5, vcmB.VC@.4; ntoA.SINE > vcmB.IN 1; vcfA.BAND > vcmB.IN 2; vcmB.OUT > req.IN;"
      + amp("req.OUT", "dsg2.OUT"), ntoAFreq=-1.2, ntoAFm=2, vcfAFreq=4.6, vcfAQ=3.4, vcfAGain=3, vcmBAmt=5, dsg1Rise=0, dsg1Fall=7, dsg2Rise=0, dsg2Fall=8.2, reqB1=6, reqB4=9, reqB6=7, reqLvl=6, **G)
patch("Rust Harp", "T > dsg1.TRIG, dsg2.TRIG, vcfA.TRIG, vcfB.TRIG; P > vcfA.1V/OCT, vcfB.1V/OCT, ntoA.1V/OCT; ntoA.SINE > ring.Y; vcfA.BAND > ring.X; ring.OUT > vcfB.AGC IN@.5; ring.OUT > vcfB.IN; W > vcfB.VC F, ring.VC X@-.3; vcfB.BAND > mix1.1; ring.OUT > mix1.2;"
      + breath("vcfA.IN", "rnd.WHITE", amt=.7) + amp("mix1.OUT", "dsg1.OUT"), vcfAFreq=5.0, vcfAQ=4.6, vcfBFreq=6.8, vcfBQ=3.6, vcfBVcF=.2, vcfBGain=4, ntoAFreq=3.42, dsg1Rise=0, dsg1Fall=7.9, **G)

# ---------------------------------------------------------------- 17-24 folded
patch("Black Petal", "T > dsg1.TRIG, dsg2.TRIG; P > ntoA.1V/OCT; dsg1.OUT > ntoA.VC F, vcmM.VC@.55; W > vcmM.VC@.5; ntoA.SINE > vcmM.IN 1; A > vcmM.VC@.3;"
      + amp("vcmM.OUT", "dsg2.OUT"), ntoAFreq=-1.2, ntoAVcF=.28, vcmMFold=2.5, dsg1Rise=0, dsg1Fall=5.4, dsg2Rise=0, dsg2Fall=7.5, **G)
patch("Tar Bubble", "T > dsg1.TRIG, dsg2.TRIG; P > ntoA.1V/OCT; dsg1.OUT > ntoA.VC F, vcmB.VC@.7; W > vcmB.VC@.6, vcmM.VC@.25; ntoA.TRI > vcmB.IN 1; vcmB.OUT > vcmM.IN 1; A > vcmB.VC@.4;"
      + amp("vcmM.OUT", "dsg2.OUT"), ntoAFreq=-.6, ntoAVcF=-.22, vcmBAmt=2.5, vcmMFold=2.7, dsg1Rise=3.4, dsg1Fall=5.9, dsg2Rise=0, dsg2Fall=7.1, **G)
patch("Glass Sinew", "T > dsg1.TRIG, dsg2.TRIG; P > ntoA.1V/OCT, ntoB.1V/OCT; ntoA.SINE > vcmM.IN 1; ntoB.TRI > vcmM.IN 2@.7; dsg1.OUT > vcmM.VC@.6; dsg2.OUT > vcfA.VC F; W > ntoB.VC F@.8, vcfA.VC F@.5, vcmM.VC@.3; vcmM.OUT > vcfA.IN; A > vcfA.VC F@.6;"
      + amp("vcfA.LOW", "dsg2.OUT"), ntoAFreq=0, ntoBFreq=.497, ntoBVcF=.3, vcmMFold=1.2, vcfAFreq=3.6, vcfAQ=1.9, vcfAVcF=.35, vcfAGain=8, dsg1Rise=3.9, dsg1Fall=6.8, dsg2Rise=1, dsg2Fall=7.7, **G)
patch("Anvil Vowel", "T > dsg1.TRIG, dsg2.TRIG; P > ntoA.1V/OCT; ntoA.SAW > vcmT.IN; vcmT.OUT > vcfA.IN, vcfB.IN; dsg1.OUT > vcfA.VC F, vcfB.VC F, prc1.A; prc1.OUT > vcmT.VC; W > vcfA.VC F@1, vcfB.VC F@.9; vcfA.BAND > mix1.1; vcfB.BAND > mix1.2;"
      + amp("mix1.OUT", "dsg2.OUT"), ntoAFreq=-.8, vcfAFreq=4.9, vcfAQ=2.4, vcfAVcF=.18, vcfAGain=5, vcfBFreq=7.2, vcfBQ=2.5, vcfBVcF=-.15, vcfBGain=5, vcmTGain=5, prc1A=.5, prc1Off=1.2, dsg1Rise=4.4, dsg1Fall=6.2, dsg2Rise=0, dsg2Fall=7.2, **G)
patch("Thorn", "T > dsg1.TRIG, dsg2.TRIG; P > ntoA.1V/OCT; dsg1.OUT > ntoA.VC F, ntoA.VC FM@.9; ntoA.SINE > ntoA.FM; ntoA.SINE > vcmM.IN 1; W > vcfA.VC F, ntoA.VC F@-.4; dsg1.OUT > vcmM.VC@.5; vcmM.OUT > vcfA.IN;"
      + amp("vcfA.HIGH", "dsg2.OUT"), ntoAFreq=1.6, ntoAVcF=.45, ntoAFm=3, vcmMFold=2, vcfAFreq=3.4, vcfAQ=1.4, vcfAVcF=.45, vcfAGain=8, dsg1Rise=0, dsg1Fall=4.8, dsg2Rise=0, dsg2Fall=6.3, **G)
patch("Soot Organ", "G > dsg2.IN; T > dsg1.TRIG; P > ntoA.1V/OCT, ntoB.1V/OCT; ntoA.TRI > vcmB.IN 1; ntoB.TRI > vcmB.IN 2; dsg1.OUT > vcmB.VC@.6; W > vcmB.VC@.5; vcmB.OUT > req.IN; A > vca1.VC@.05; req.OUT > vca1.IN; dsg2.OUT > vca1.VC@.75; V > vca1.VC@.3; vca1.OUT > out.BOTH",
      ntoAFreq=-1, ntoBFreq=-.01, ntoBFine=.12, vcmBAmt=1.2, dsg1Rise=4, dsg1Fall=7.5, dsg2Rise=3, dsg2Fall=6.6, reqB2=5, reqB5=8, reqB7=5, reqLvl=7, **G)
patch("Ox Hide", "T > dsg1.TRIG, dsg2.TRIG, dtg1.TRIG; P > ntoA.1V/OCT; dsg1.OUT > ntoA.VC F; rnd.PINK > vca2.IN; dtg1.OUT > vca2.VC; A > vca2.VC@.7; vca2.OUT > ntoA.FM, mix1.2; ntoA.SINE > vcmT.IN; W > prc1.A, ntoA.VC FM@.8, vcmB.VC@.5; prc1.OUT > vcmT.VC; vcmT.OUT > vcmB.IN 1; vcmB.OUT > mix1.1;"
      + amp("mix1.OUT", "dsg2.OUT"), vcmBAmt=2, ntoAFreq=-.9, ntoAVcF=.2, ntoAFm=7, vcmTGain=6, prc1A=.5, prc1Off=1.3, dtg1Rise=0, dtg1Fall=5, dsg1Rise=0, dsg1Fall=5, dsg2Rise=0, dsg2Fall=7.2, mix1A=8, mix1B=5, **G)
patch("Moth Motor", "T > dsg1.TRIG, dsg2.TRIG; P > ntoA.1V/OCT; dsg1.OUT > ntoB.VC F; ntoB.SAW > vcmM.VC@.6; W > ntoB.VC F@.5; ntoA.SINE > vcmM.IN 1; A > ntoB.VC F@.3; vcmM.OUT > vcmB.IN 1; dsg1.OUT > vcmB.VC@.5;"
      + amp("vcmB.OUT", "dsg2.OUT"), ntoAFreq=-.4, ntoBFreq=-3.2, ntoBVcF=.5, vcmMFold=1, vcmBAmt=2, dsg1Rise=2, dsg1Fall=7, dsg2Rise=0, dsg2Fall=7.7, **G)

# ---------------------------------------------------------------- 25-32 slopes
patch("Stutter Reed", "T > dsg2.TRIG, dtg1.TRIG; dsg1.END > dsg1.TRIG; P > dsg1.1V/OCT@-1; dtg1.OUT > dsg1.VC; W > dsg1.VC@-.8, vcfA.VC F@.9; dsg1.+/- > vcfA.IN; dsg2.OUT > vcfA.VC F; A > vcfA.VC F@.5;"
      + amp("vcfA.BAND", "dsg2.OUT"), dsg1Rise=4.2, dsg1Fall=1.2, dsg1Vc=.12, dtg1Rise=0, dtg1Fall=5.8, dsg2Rise=0, dsg2Fall=7.3, vcfAFreq=4.9, vcfAQ=3, vcfAVcF=.17, vcfAGain=10, **G)
patch("Divided Bone", "T > dsg2.TRIG, dtg2.TRIG; P > ntoA.1V/OCT; ntoA.SAW > com1.+ IN; com1.OUT > dsg1.TRIG; dsg1.+/- > vcmM.IN 1; dtg2.OUT > dsg1.VC; W > dsg1.VC@.8; dtg2.OUT > vcmM.VC@.4; A > dsg1.VC@.4;"
      + amp("vcmM.OUT", "dsg2.OUT"), ntoAFreq=1.5, com1Th=2.5, dsg1Rise=1.5, dsg1Fall=3.4, dsg1Vc=.3, vcmMFold=1.6, dtg2Rise=0, dtg2Fall=6.6, dsg2Rise=0, dsg2Fall=7.5, **G)
patch("Formant Nail", "T > dsg2.TRIG, dtg1.TRIG; P > ntoA.1V/OCT; ntoA.SAW > com1.+ IN; com1.OUT > vcfA.TRIG; com1.OUT > vcfB.TRIG; dtg1.OUT > vcfA.VC F; W > vcfA.VC F@.7, vcfB.VC F@.5; vcfA.BAND > mix1.1; vcfB.BAND > mix1.2; A > vcfA.VC Q@.15;"
      + amp("mix1.OUT", "dsg2.OUT"), ntoAFreq=-1.1, com1Th=3, vcfAFreq=5.9, vcfAQ=2.0, vcfAVcF=.16, vcfBFreq=7.3, vcfBQ=2.2, vcfBVcF=.12, dtg1Rise=3.2, dtg1Fall=6, dsg2Rise=0, dsg2Fall=7.2, **G)
patch("Lame Wheel", "T > dsg2.TRIG, dtg2.TRIG; dsg1.END > dsg1.TRIG; dtg1.END > dtg1.TRIG; dsg1.OUT > pkt.A; dtg1.OUT > pkt.B; P > dsg1.1V/OCT@-1; dsg1.OUT > dtg1.VC; W > dtg1.VC@.7; pkt.PEAK > vcmM.IN 1; pkt.TROUGH > ring.X; dsg1.+/- > ring.Y; vcmM.OUT > mix1.1; ring.OUT > mix1.2; dtg2.OUT > vcmM.VC@.4; A > vcmM.VC@.3;"
      + amp("mix1.OUT", "dsg2.OUT", touch=.6, peak=False), dsg1Rise=3.2, dsg1Fall=3.9, dtg1Rise=3.6, dtg1Fall=2.9, dtg1Vc=.15, vcmMFold=1.2, dtg2Rise=0, dtg2Fall=6.3, dsg2Rise=0, dsg2Fall=7.4, **G)
patch("Slew Saw", "T > dsg2.TRIG, dtg1.TRIG; P > ntoA.1V/OCT; ntoA.SAW > dsg1.IN; dtg1.OUT > dsg1.VC; W > dsg1.VC@-.7; dsg1.OUT > vcmB.IN 1; dtg1.OUT > vcmB.VC@.5; A > dsg1.VC@-.3; vcmB.OUT > vcmT.IN;"
      + amp("vcmT.OUT", "dsg2.OUT"), ntoAFreq=-.5, dsg1Rise=4, dsg1Fall=1.4, dsg1Vc=.35, vcmBAmt=3.4, vcmTGain=4, dtg1Rise=0, dtg1Fall=6.5, dsg2Rise=0, dsg2Fall=7.2, **G)
patch("Pecking Order", "T > dsg2.TRIG, dsg1.TRIG; dsg1.OUT > dtg1.VC; dtg1.END > dtg1.TRIG; W > dtg1.VC@-.9, vcfA.VC F@.9; dtg1.END > vcfA.TRIG; dtg1.END > dtg2.TRIG; dtg2.END > vcfB.TRIG; P > vcfA.1V/OCT, vcfB.1V/OCT; dsg1.OUT > vcfA.VC F; vcfA.BAND > mix1.1; vcfB.BAND > mix1.2; A > vcfB.VC F@.4;"
      + amp("mix1.OUT", "dsg2.OUT"), dtg1Rise=3.5, dtg1Fall=5.2, dtg1Vc=-.15, dtg2Rise=4, dtg2Fall=4.6, vcfAFreq=6.1, vcfAQ=2.9, vcfAVcF=.12, vcfBFreq=5.2, vcfBQ=2.7, vcfBVcF=.2, dsg1Rise=0, dsg1Fall=7.1, dsg2Rise=0, dsg2Fall=7.8, **G)
patch("Cracked Siren", "T > dsg2.TRIG, dtg1.TRIG; ssg.CYCLE > ssg.SM IN; dtg1.OUT > ssg.SM VC; W > ssg.SM VC@.6; ssg.SMOOTH > vcmM.IN 1; ntoA.SINE > vcmM.IN 2@.5; P > ntoA.1V/OCT; dtg1.OUT > vcmM.VC@.4; A > ssg.SM VC@.3;"
      + amp("vcmM.OUT", "dsg2.OUT"), ssgSmR=6.6, ssgSmV=.55, ntoAFreq=.6, vcmMFold=1.5, dtg1Rise=3, dtg1Fall=6.8, dsg2Rise=0, dsg2Fall=7.6, **G)
patch("Hex Tooth", "T > dsg2.TRIG, dtg1.TRIG; P > ntoA.1V/OCT, ntoB.1V/OCT; ntoA.SAW > com1.+ IN; ntoB.TRI > com1.- IN; com1.OUT > smt.IN, ring.X; com2.OUT > ring.Y; ntoB.SAW > com2.+ IN; dtg1.OUT > com2.- IN@.6; W > com1.- IN@.6, ntoB.VC F, vcfA.VC F@.5; ring.OUT > vcfA.IN; dtg1.OUT > vcfA.VC F; A > vcfA.VC F@.6;"
      + amp("vcfA.LOW", "dsg2.OUT"), ntoAFreq=-.5, ntoBFreq=.09, ntoBVcF=.14, com1Th=0, com2Th=1, vcfAFreq=5.5, vcfAQ=1.7, vcfAVcF=.2, vcfAGain=8, dtg1Rise=0, dtg1Fall=6.1, dsg2Rise=0, dsg2Fall=7, **G)

# -------------------------------------------------------------- 33-40 friction
HOLD = "G > dsg2.IN; "
patch("Rosin", HOLD + "P > vcfA.1V/OCT, ntoA.1V/OCT; rnd.PINK > vcfA.IN; vcfA.BAND > vcmT.IN; vcmT.OUT > vcfA.AGC IN@-.35; A > vcmT.VC@.5, vcfA.VC Q@.2; W > vcfA.VC F@.5; vcmT.OUT > req.IN;"
      + amp("req.OUT", "dsg2.OUT", touch=.05), vcfAFreq=4.1, vcfAQ=3.2, vcfAVcF=.35, vcfAGain=7, vcmTMode=0, vcmTGain=6, dsg2Rise=5.8, dsg2Fall=6.6, reqB4=5, reqB6=6, reqLvl=7, **G)
patch("Wet Finger", HOLD + "P > vcfA.1V/OCT, vcfB.1V/OCT; rnd.WHITE > vcfA.IN@.6; vcfA.BAND > vcfB.IN; vcfB.BAND > vcfA.IN@.5; vcfB.LOW > vcfA.VC F@.2; W > vcfB.VC F; A > vcfA.VC Q@.3; T > vcfB.TRIG;"
      + amp("vcfB.BAND", "dsg2.OUT", touch=.05), vcfAFreq=6, vcfAQ=3.6, vcfAVcF=.3, vcfAGain=4, vcfBFreq=6.02, vcfBQ=2.8, vcfBVcF=.12, vcfBGain=5, dsg2Rise=5.6, dsg2Fall=6.9, **G)
patch("Stick Slip", HOLD + "P > dsg1.1V/OCT@-1; dsg1.OUT > com1.+ IN; com1.OUT > dsg1.TRIG@.9; dsg1.END > dsg1.TRIG; rnd.SMOOTH > dsg1.VC@.5; dsg1.END > vcfA.TRIG; dsg1.+/- > vcfA.IN; P > vcfA.1V/OCT; W > vcfA.VC F; A > dsg1.VC@-.8; T > dsg1.TRIG;"
      + amp("vcfA.BAND", "dsg2.OUT", touch=.05), dsg1Rise=5, dsg1Fall=3.5, dsg1Vc=.15, com1Th=6, rndRate=7, vcfAFreq=5.3, vcfAQ=2.8, vcfAVcF=.2, vcfAGain=6, dsg2Rise=4, dsg2Fall=6.2, **G)
patch("Hull", HOLD + "P > ntoA.1V/OCT; rnd.PINK > ntoA.FM; A > ntoA.VC FM@.6; W > vcmB.VC@.6; ntoA.SINE > vcmB.IN 1; vcmB.OUT > req.IN; req.OUT > vcmB.IN 2@.5; T > dtg1.TRIG; dtg1.OUT > ntoA.VC FM@.6;"
      + amp("req.OUT", "dsg2.OUT", touch=.05), ntoAFreq=-1.6, ntoAFm=4.5, vcmBAmt=4.4, dtg1Rise=0, dtg1Fall=6, dsg2Rise=4.6, dsg2Fall=7.2, reqB1=7, reqB3=10, reqB5=9, reqB8=4, reqLvl=5, **G)
patch("Dry Hinge", HOLD + "P > ssg.SM IN@.4; ssg.CYCLE > ssg.SM IN; ssg.SMOOTH > ssg.ST IN; ntoA.SAW > com1.+ IN; com1.OUT > ssg.SAMPLE; ssg.STEPPED > vcfA.VC F, ntoB.VC F; W > ntoA.VC F, vcfA.VC F@-.8, ntoB.VC WAVE; ntoB.VAR > vcfA.IN; A > ssg.SM VC@.7; P > ntoB.1V/OCT; T > vcfA.TRIG;"
      + amp("vcfA.BAND", "dsg2.OUT", touch=.05), ssgSmR=4.5, ssgSmV=.4, ssgStR=10, com1Th=3, ntoAFreq=-2.4, ntoAVcF=.5, ntoBFreq=1.2, ntoBVcF=.25, ntoBWave=5, ntoBVcW=.7, vcfAFreq=5.6, vcfAQ=2.6, vcfAVcF=.2, vcfAGain=6, dsg2Rise=3.5, dsg2Fall=6.4, **G)
patch("Salt Wind", HOLD + "rnd.WHITE > vcfA.IN, vcfB.IN; P > vcfA.1V/OCT, vcfB.1V/OCT; rnd.SMOOTH > vcfA.VC F, vcfB.VC F@-.8; W > vcfA.VC Q@.12, vcfB.VC Q@-.2; vcfA.BAND > uap.IN 1; vcfB.BAND > uap.IN 2; dsg2.OUT > uap.VC 1; dsg2.OUT > uap.VC 2; V > uap.VC 1@.3; A > uap.VC 1@.05, uap.VC 2@.05; uap.OUT 1 > out.LEFT; uap.OUT 2 > out.RIGHT; V > uap.VC 2@.3; A > rnd.VC RATE@.8; T > vcfA.TRIG, vcfB.TRIG",
      vcfAFreq=5.7, vcfAQ=3, vcfAVcF=.14, vcfAGain=4, vcfBFreq=6.4, vcfBQ=3.2, vcfBVcF=.14, vcfBGain=4, rndRate=5.5, rndVc=.5, dsg2Rise=5.5, dsg2Fall=7.4, uapG1=-2.4, uapG2=-2.4)
patch("Gut String", HOLD + "P > vcfA.1V/OCT, ntoA.1V/OCT; ntoA.SAW > com1.+ IN; vcfA.LOW > com1.- IN@.6; com1.OUT > vcfA.IN; vcfA.LOW > ntoA.FM; A > ntoA.VC FM@.5, vcfA.VC Q@.2; W > vcmM.VC@.4; vcfA.LOW > vcmM.IN 1; T > dtg1.TRIG; dtg1.OUT > vcfA.VC F;"
      + amp("vcmM.OUT", "dsg2.OUT", touch=.05), ntoAFreq=-.02, ntoAFm=3.5, com1Th=2, vcfAFreq=3.2, vcfAQ=3, vcfAVcF=.08, vcfAGain=5, vcmMFold=1.3, dtg1Rise=0, dtg1Fall=5.6, dsg2Rise=3.6, dsg2Fall=6.8, **G)
patch("Sheet Breath", HOLD + "rnd.WHITE > vcmT.IN; A > vcmT.VC@.8; vcmT.OUT > req.IN; req.COMB UP > vcfA.IN; req.COMB DN > vcfB.IN; P > vcfA.1V/OCT, vcfB.1V/OCT; W > vcfA.VC F, vcfB.VC F@-.7; vcfA.BAND > ring.X; vcfB.BAND > ring.Y; ring.OUT > mix1.1; vcfB.BAND > mix1.2; T > vcfA.TRIG, vcfB.TRIG;"
      + amp("mix1.OUT", "dsg2.OUT", touch=.05), vcmTMode=0, vcmTGain=6, reqB3=10, reqB4=10, reqB6=10, reqB7=10, reqLvl=5, vcfAFreq=4.7, vcfAQ=2.8, vcfAVcF=.2, vcfBFreq=6.1, vcfBQ=2.8, vcfBVcF=.2, vcfAGain=5, vcfBGain=5, mix1A=10, mix1B=5, dsg2Rise=5, dsg2Fall=6.6, **G)

# ----------------------------------------------------------------- 41-48 chaos
patch("Feral Coil", "T > dsg1.TRIG, dsg2.TRIG; P > ntoA.1V/OCT, vcfA.1V/OCT; ntoA.SINE > vcmM.IN 1; vcmM.OUT > vcfA.IN; vcfA.BAND > ntoA.FM; dsg1.OUT > ntoA.VC FM; W > ntoA.VC FM@.5, vcmM.VC@.3; A > ntoA.VC FM@.4;"
      + amp("vcfA.BAND", "dsg2.OUT"), ntoAFreq=-.5, ntoAFm=1, vcmMFold=3, vcfAFreq=4.9, vcfAQ=2.6, vcfAGain=4, dsg1Rise=0, dsg1Fall=7.3, dsg2Rise=0, dsg2Fall=7.7, **G)
patch("Three Body", "T > dsg2.TRIG, dsg1.TRIG; P > ntoA.1V/OCT, ntoB.1V/OCT, vcfA.1V/OCT; ntoA.SINE > ntoB.FM; ntoB.SINE > vcfA.IN; vcfA.LOW > ntoA.FM; vcfA.BAND > vcfA.VC F@.3; dsg1.OUT > ntoA.VC FM@.9, ntoB.VC FM@.7; W > ntoB.VC FM@.5; A > vcfA.VC F@.3; ntoA.SINE > mix1.1; vcfA.BAND > mix1.2;"
      + amp("mix1.OUT", "dsg2.OUT"), ntoAFreq=.2, ntoAFm=2, ntoBFreq=-1.35, ntoBFm=3, vcfAFreq=4.2, vcfAQ=3, vcfAVcF=.3, vcfAGain=6, dsg1Rise=0, dsg1Fall=7.6, dsg2Rise=0, dsg2Fall=7.9, **G)
patch("Short Circuit", "T > dsg1.TRIG, dsg2.TRIG; vcmB.OUT > vcmM.IN 1; vcmM.OUT > vcfA.IN; vcfA.LOW > vcmB.IN 1; P > vcfA.1V/OCT; dsg1.OUT > vcfA.VC F, vcmM.VC@.4; W > vcmB.VC@.6; A > vcmM.VC@.4; T > vcfA.TRIG;"
      + amp("vcmM.OUT", "dsg2.OUT"), vcmBAmt=4, vcmMFold=3, vcfAFreq=4.4, vcfAQ=2.2, vcfAVcF=.25, vcfAGain=7, dsg1Rise=0, dsg1Fall=6, dsg2Rise=0, dsg2Fall=7.4, **G)
patch("Hornet Jar", "T > dsg2.TRIG, dtg1.TRIG; dsg1.END > dsg1.TRIG; dsg1.OUT > ntoA.VC F; ntoA.SINE > dsg1.VC; P > ntoA.1V/OCT; dtg1.OUT > dsg1.VC@-.6; W > dsg1.VC@-.5; ntoA.TRI > ring.X; dsg1.+/- > ring.Y; ring.OUT > req.IN; A > ntoA.VC F@.3;"
      + amp("req.OUT", "dsg2.OUT"), ntoAFreq=.8, ntoAVcF=.4, dsg1Rise=3, dsg1Fall=3.5, dsg1Vc=.3, dtg1Rise=0, dtg1Fall=6.8, dsg2Rise=0, dsg2Fall=7.6, reqB4=7, reqB6=7, reqB8=8, reqLvl=8, **G)
patch("Burnt Relay", "T > dsg2.TRIG, dsg1.TRIG; vcfA.BAND > com1.+ IN; com1.OUT > vcfB.TRIG, vcfA.IN; vcfB.BAND > com2.+ IN; com2.OUT > vcfA.TRIG; com1.OUT > ssg.SAMPLE; vcfB.LOW > ssg.ST IN; ssg.STEPPED > vcfA.VC F, vcfB.VC F@.6; dsg1.OUT > vcfA.VC F@.6; P > vcfA.1V/OCT, vcfB.1V/OCT; W > vcfB.VC F@.7; T > vcfA.TRIG; A > vcfA.IN@.1; vcfA.BAND > mix1.1; vcfB.BAND > mix1.2;"
      + amp("mix1.OUT", "dsg2.OUT"), vcfAFreq=4.3, vcfAQ=2.8, vcfAVcF=.16, vcfAGain=4, vcfBFreq=5.7, vcfBQ=2.4, vcfBVcF=.2, com1Th=.8, com2Th=1.2, dsg1Rise=0, dsg1Fall=6.4, dsg2Rise=0, dsg2Fall=7.6, **G)
patch("Leaking Mass", "T > dsg2.TRIG, dsg1.TRIG; ntoA.SINE > vcmB.IN 1; vcmB.OUT > ntoA.FM; vcmB.SQUARE > ntoB.SYNC; ntoB.SINE > vcmB.IN 2; P > ntoA.1V/OCT, ntoB.1V/OCT; dsg1.OUT > ntoA.VC FM@.9, vcmB.VC@.5; W > vcmB.VC@.5; A > ntoA.VC FM@.4; vcmB.OUT > vcfA.IN; dsg1.OUT > vcfA.VC F;"
      + amp("vcfA.LOW", "dsg2.OUT"), ntoAFreq=-1.8, ntoAFm=2, ntoBFreq=-.35, vcmBAmt=3, vcfAFreq=4.2, vcfAQ=1.8, vcfAVcF=.3, vcfAGain=9, dsg1Rise=0, dsg1Fall=6.8, dsg2Rise=0, dsg2Fall=7.9, **G)
patch("Nerve Saw", "T > dsg2.TRIG, dsg1.TRIG; ntoA.SAW > ntoB.SYNC; ntoB.SAW > ntoA.SYNC; ntoB.SINE > ntoA.FM; ntoA.VAR > ntoB.FM; ntoB.TRI > ntoA.VC WAVE; P > ntoA.1V/OCT, ntoB.1V/OCT; dsg1.OUT > ntoA.VC FM@.8, ntoB.VC FM@.8; W > ntoB.VC F@.8, vcfA.VC F@-.8; A > ntoA.VC FM@.3; ntoA.VAR > vcfA.IN; dsg1.OUT > vcfA.VC F;"
      + amp("vcfA.BAND", "dsg2.OUT"), ntoAFreq=-.7, ntoBFreq=.77, ntoBVcF=.3, ntoAFm=3, ntoBFm=2, ntoAVcW=.5, ntoAWave=4, vcfAFreq=5.8, vcfAQ=1.4, vcfAVcF=.2, vcfAGain=8, dsg1Rise=0, dsg1Fall=6.5, dsg2Rise=0, dsg2Fall=7.1, **G)
patch("Last Candle", "T > dsg2.TRIG, dsg1.TRIG, vcfA.TRIG; vcfA.BAND > vcmM.IN 1; vcmM.OUT > vcfB.IN; vcfB.BAND > vcfA.AGC IN; vcfB.LOW > vcfA.VC F; vcfA.LOW > vcfB.VC F; dsg1.OUT > vcmM.VC@.5; P > vcfA.1V/OCT, vcfB.1V/OCT; W > vcmM.VC@.5; A > vcmM.VC@.2;" + breath("vcfA.IN", amt=.6) + "vcfA.BAND > uap.IN 1; vcfB.BAND > uap.IN 2; dsg2.OUT > pkt.A; A > pkt.B@.8; pkt.PEAK > uap.VC 1, uap.VC 2; V > uap.VC 1@.3, uap.VC 2@.3; uap.OUT 1 > out.LEFT; uap.OUT 2 > out.RIGHT; uap.MIX > out.BOTH@.5",
      vcfAFreq=3.6, vcfAQ=3.8, vcfAVcF=.25, vcfAGain=5, vcfBFreq=4.9, vcfBQ=3, vcfBVcF=.2, vcfBGain=5, vcmMFold=2, dsg1Rise=0, dsg1Fall=7, dsg2Rise=0, dsg2Fall=8.2, uapG1=-2.4, uapG2=-2.4)


sys.path.insert(0, HERE)
from bank_dark import DARK  # noqa: E402

BANK = DARK + BANK


def parse(cables, outs, ins):
    r = {}
    for part in cables.split(";"):
        part = part.strip()
        if not part:
            continue
        src, dst = part.split(" > ")
        src = A.get(src.strip(), src.strip())
        assert src in outs, src
        for d in dst.split(","):
            d, _, amt = d.strip().partition("@")
            assert d in ins, d
            amt = float(amt or 1)
            r[src, d] = r.get((src, d), 0) + amt           # one cable from a jack to another
    return [(s, d, round(a, 4)) for (s, d), a in r.items() if a]


def write(path, name, cables, knobs, volume):
    x = ['<?xml version="1.0" encoding="UTF-8"?>', "", f'<SergePreset name="{name}" version="1">']
    for k, (_, _, d) in KNOBS.items():
        x.append(f'  <Param id="{k}" value="{knobs.get(k, d):g}"/>')
    x.append(f'  <Param id="volume" value="{volume:g}"/>')
    x.append('  <Param id="bendRange" value="2"/>\n  <Param id="keyOctave" value="0"/>')
    for s, d, a in cables:
        x.append(f'  <Cable from="{s}" to="{d}" amount="{a:g}"/>')
    x.append("</SergePreset>\n")
    open(path, "w").write("\n".join(x))


# eight strikes: the oscillators run freely, the peak depends on their phase
MANY = (.0447, .713, 1.391, 2.077, 2.853, 3.561, 4.307, 5.129)


def play(preset, secs=3.0, note=48, hold=.4, times=(.1,), **env):
    with tempfile.TemporaryDirectory() as t:
        w = os.path.join(t, "o.wav")
        e = dict(os.environ, FLOAT="1", HOLD=str(hold), **{k: str(v) for k, v in env.items()})
        subprocess.run([ARGS.render, preset, w, str(secs), str(note), *map(str, times)], check=True, env=e)
        b = open(w, "rb").read()
    return np.frombuffer(b[44:], dtype="<f4").reshape(-1, 2).astype(float)


def spec(x):
    """log band spectrum over time, level removed: how a patch sounds, not how loud"""
    m = x.mean(1)
    n = 2048
    f = np.abs(np.fft.rfft(np.lib.stride_tricks.sliding_window_view(m, n)[4800::n] * np.hanning(n), axis=1)) ** 2
    ed = np.unique(np.geomspace(2, 800, 26).astype(int))
    b = np.array([f[:, a:c].sum(1) for a, c in zip(ed[:-1], ed[1:])]).T[:24]
    d = 10 * np.log10(b + 1e-9 * b.max() + 1e-12)
    return d - d.max()


def distance(a, b):
    return float(np.sqrt(np.mean((np.maximum(a, -50) - np.maximum(b, -50)) ** 2)))


def lufsish(x, sr=48000):
    """loudest 100 ms, with a gentle weighting of the lows"""
    m = x.mean(1)
    y = m - np.convolve(m, np.ones(160) / 160, "same") * .7
    w = sr // 10
    c = np.cumsum(np.r_[0, y * y])
    return 10 * np.log10(np.max(c[w::w // 4] - c[:-w:w // 4][: len(c[w::w // 4])]) / w + 1e-12)


ap = argparse.ArgumentParser()
ap.add_argument("--render", required=True)
ap.add_argument("--out", default=os.path.join(HERE, "..", "presets", "factory"))
ap.add_argument("--only", type=int)
ap.add_argument("--dry", action="store_true")
ARGS = ap.parse_args()
listing = subprocess.run([ARGS.render, "jacks", "x"], capture_output=True, text=True, check=True).stdout.splitlines()
OUTS = {l[4:] for l in listing if l.startswith("out ")}
INS = {l[3:] for l in listing if l.startswith("in ")}
KNOBS = {l.split()[1]: tuple(float(v) for v in l.split()[2:]) for l in listing if l.startswith("knob ")}
os.makedirs(ARGS.out, exist_ok=True)
if not ARGS.only and not ARGS.dry:
    for f in os.listdir(ARGS.out):
        if f.endswith(".sergepreset"):
            os.remove(os.path.join(ARGS.out, f))
BODY_BELOW = 5   # dB: the body at full pressure sits this much under the strike (Evolver bank)


def character(x):
    """what the Evolver percussion was measured with: centroid, ring time, width"""
    m = x.mean(1)
    m = m[int(np.argmax(np.abs(m) > np.abs(m).max() * .05)):][:100000]
    e = np.sqrt(np.add.reduceat(m * m, np.arange(0, len(m), 480)) / 480) + 1e-9
    e = 20 * np.log10(e / e.max())
    p = int(e.argmax())
    t = lambda d: (np.r_[np.where(e[p:] < -d)[0], len(e) - p][0]) * .01
    f, s = np.fft.rfftfreq(1 << 16, 1 / 48000), np.abs(np.fft.rfft(m[:1 << 16], 1 << 16)) ** 2
    b = np.geomspace(30, 12000, 53)
    b = np.array([s[(f >= u) & (f < v)].sum() for u, v in zip(b[:-1], b[1:])])
    return dict(cen=float((f * s).sum() / s.sum()), t20=t(20), t40=t(40), bands=int((b > b.max() * 10 ** -2.5).sum()))


def strikes(path, gap, n=10):
    """level of repeated strikes: a phrase must not fade, and no strike may be missing"""
    t = [.1 + gap * i for i in range(n)]
    m = play(path, t[-1] + gap, hold=gap * .5, times=t)
    w = int(min(gap, .15) * 48000)
    return np.array([10 * np.log10(np.mean(m[int(a * 48000):][:w].mean(1) ** 2) + 1e-12) for a in t]), np.abs(m).max()


def loudest(x):
    m = x.mean(1)
    return 10 * np.log10(max(np.mean(m[i:i + 4800] ** 2) for i in range(0, 48000, 2400)) + 1e-12)


def make(job):
    i, (name, cables, knobs) = job
    dark = i <= len(DARK)
    knobs = dict(knobs)
    cab = parse(cables, OUTS, INS)
    assert len(cab) <= 96 and all(abs(c[2]) <= 1 for c in cab), name
    for k, v in knobs.items():
        assert k in KNOBS and KNOBS[k][0] <= v <= KNOBS[k][1], (name, k, v)
    folder = tempfile.mkdtemp() if ARGS.dry else ARGS.out
    path = os.path.join(folder, f"{i:03d} {name}.sergepreset")
    write(path, name, cab, knobs, VOL0)                     # low: no clipping while measuring
    if dark:
        for _ in range(9):
            body = 10 * np.log10(np.mean(play(path, 2.4, hold=2.2, PRESS=1).mean(1)[67200:96000] ** 2) + 1e-12)
            err = loudest(play(path, 1.6)) - BODY_BELOW - body
            if abs(err) < 1.5:
                break
            knobs["uapG2"] = round(float(np.clip(knobs["uapG2"] + np.clip(err, -15, 15) / 6, -8, 6)), 2)
            write(path, name, cab, knobs, VOL0)
    x = play(path, 3.0)
    many = lambda **k: np.abs(play(path, 6.0, times=MANY, VEL=1, **k)).max()
    top = max(many(), many(MODWHEEL=1), many(note=36), many(note=62), np.abs(play(path, 3.0, hold=2.8, PRESS=1)).max())
    top = max(top, strikes(path, .11)[1])
    if dark:
        top = max(top, many(BREATH=1))
    # same loudness; the loudest of these strikes stays under the knee of the output
    # amplifier, or enters it by 4 dB at most when the patch would be too quiet
    lo, clean = lufsish(x), 20 * np.log10(.84 / max(top, 1e-9))
    db = min((-19.0 if dark else -16.0) - lo, max(clean, min(clean + 4, -23.0 - lo))) if top > 1e-6 else 0
    vol = float(np.clip(np.round((VOL0 + 2 * db) * 2) / 2, 1, 100))
    write(path, name, cab, knobs, vol)
    x = play(path, 3.0)
    soft, hard = play(path, 1.0, VEL=.25), play(path, 1.0, VEL=1)
    wheel, low, high = play(path, 3.0, MODWHEEL=1), play(path, 3.0, note=36), play(path, 3.0, note=62)
    touch = play(path, 3.0, hold=2.8, PRESS=1)
    held = play(path, 8.0, hold=.4)
    s = spec(x)
    rms = lambda v: 20 * np.log10(np.sqrt(np.mean(v ** 2)) + 1e-9)
    r = dict(vol=vol, pk=np.abs(x).max(), loud=lufsish(x), hard=np.abs(hard).max(), vel=lufsish(hard) - lufsish(soft), wheel=distance(s, spec(wheel)),
             low=distance(s, spec(low)), high=distance(s, spec(high)), tl=rms(touch[96000:129600]), pre=rms(x[:4500]), tail=rms(held[-48000:]), **character(x))
    bad = []
    if r["pk"] < .05 or r["loud"] < -30: bad.append("QUIET")
    if max(r["pk"], np.abs(wheel).max()) > .9: bad.append("CLIP")
    if r["wheel"] < 3: bad.append("WHEEL")
    if r["vel"] < 4: bad.append("VEL")
    if r["tl"] < -50: bad.append("TOUCH")
    if r["tail"] > -70: bad.append("TAIL")
    if r["pre"] > -70: bad.append("PRE")
    roll = [strikes(path, g)[0] for g in (.125, .25, .613)]
    r["roll"] = min(float(v.min() - v[0]) for v in roll)                      # weakest strike against the first
    r["fade"] = min(float(v[-4:].mean() - v[:3].mean()) for v in roll)        # end of the phrase against its start
    if r["roll"] < -8: bad.append("UNEVEN")
    if r["fade"] < -4: bad.append("FADES")
    more = f"roll {r['roll']:5.1f} fade {r['fade']:5.1f} "
    if dark:
        blown = play(path, 3.0, BREATH=1)
        r["br"], r["brl"] = distance(s, spec(blown)), loudest(blown) - loudest(x)
        r["body"] = 10 * np.log10(np.mean(touch.mean(1)[67200:96000] ** 2) + 1e-12) - loudest(x)
        if r["cen"] > 1100: bad.append("BRIGHT")
        if r["t40"] < .35: bad.append("SHORT")
        if r["bands"] < 9: bad.append("SINE")
        if r["br"] < 2.5: bad.append("BREATH")
        if r["brl"] < -10: bad.append("COLLAPSE")
        if not -10 < r["body"] < 0: bad.append("BODY")
        more += f"breath {r['br']:4.1f} {r['brl']:5.1f} dB body {r['body']:5.1f} g2 {knobs['uapG2']:5.2f} "
    line = (f"{i:03d} {name:16s} vol {vol:5.1f} pk {r['pk']:.2f} loud {r['loud']:6.1f} hard {r['hard']:.2f} vel {r['vel']:5.1f} wheel {r['wheel']:4.1f} "
            f"low {r['low']:4.1f} high {r['high']:4.1f} touch {r['tl']:6.1f} tail {r['tail']:6.1f} pre {r['pre']:6.1f} "
            f"cen {r['cen']:5.0f} t20 {r['t20']:.2f} t40 {r['t40']:.2f} bands {r['bands']:2d} {more} {' '.join(bad)}")
    return name, s, r, len(bad), line


res = []
with ThreadPoolExecutor(os.cpu_count()) as pool:
    for r in pool.map(make, [j for j in enumerate(BANK, 1) if not ARGS.only or j[0] == ARGS.only]):
        res.append(r)
        print(r[4], flush=True)
specs = [r[1] for r in res]
if len(specs) > 1:
    d = np.array([[distance(a, b) for b in specs] for a in specs]) + 99 * np.eye(len(specs))
    print("closest pairs:", ", ".join(f"{res[a][0]} / {res[b][0]} {d[a, b]:.1f}" for a, b in sorted({tuple(sorted((k, int(d[k].argmin())))) for k in range(len(d))}, key=lambda p: d[p])[:14]))
    for k in ("cen", "t20", "t40", "bands"):
        print(f"dark percussion, {k}: 10 / 50 / 90 % =", *(f"{v:.2f}" for v in np.percentile([r[2][k] for r in res[:len(DARK)]], [10, 50, 90])))
print(len(res), "patches,", sum(r[3] for r in res), "warnings")
