// The Mutable Instruments UGens of mi-UGens (Volker Böhm) used by the MPE
// SynthDefs, ported from their SC wrappers (MiPlaits.cpp, MiRings.cpp,
// MiBraids.cpp, MiElements.cpp, MiTides.cpp, MiOmi.cpp): the eurorack modules
// of the mi-UGens copy (libs/mi-eurorack, settable sample rate) driven
// exactly like the UGens do, one 64 sample block at 48 kHz, parameters read
// once per block. Everything is stored in place (a synth is built in the
// voice's storage at note on, nothing is allocated on the audio thread);
// the libsamplerate state of MiBraids belongs to the voice (BraidsResampler).
#pragma once

#include <cstdint>
#include <cstdlib>

#include "Real.h"
#include "braids/macro_oscillator.h"
#include "braids/signature_waveshaper.h"
#include "elements/dsp/part.h"
#include "omi/dsp/part.h"
#include "plaits/dsp/voice.h"
#include "rings/dsp/part.h"
#include "rings/dsp/patch.h"
#include "rings/dsp/performance_state.h"
#include "rings/dsp/strummer.h"
#include "rings/dsp/string_synth_part.h"
#include "tides2/poly_slope_generator.h"
#include "tides2/ratio.h"

struct SRC_STATE_tag;

namespace evry
{

// MiPlaits.ar(pitch, engine, harm, timbre, morph, trigger, level, fm_mod,
//             timb_mod, morph_mod, decay, lpg_colour)
class MiPlaits
{
public:
  void start(); // a new UGen (the constructor of MiPlaits)
  struct In
  {
    double pitch = 60, harm = 0.1, timbre = 0.5, morph = 0.5;
    double trigger = 0; // the control rate trigger value of this block
    double level = 0;
    bool levelPatched = true; // level is a control (false: a constant)
    double fmMod = 0, timbMod = 0, morphMod = 0, decay = 0.5, lpgColour = 0.5;
    int engine = 0;
  };
  // 64 samples: out (sig[0]) and aux (sig[1])
  void block(const In& in, double* out, double* aux);

private:
  plaits::Voice voice;
  alignas(16) char shared[32768];
};

// MiRings.ar(in, trig, pit, struct, bright, damp, pos, model, poly,
//            intern_exciter, easteregg, bypass), control rate trigger
class MiRings
{
public:
  void start();
  struct In
  {
    double pit = 60, structure = 0.25, bright = 0.5, damp = 0.7, pos = 0.25;
    double trig = 0; // control rate trigger of this block
    int model = 0, poly = 1;
    bool internExciter = false;
    bool easterEgg = false; // the string synth ("Disastrous Peace")
    bool audioIn = true;    // false: the input is a constant (silence, internal exciter)
  };
  void block(const In& in, const double* input, double* out, double* aux);

private:
  rings::Part part;
  rings::StringSynthPart stringSynth;
  rings::Strummer strummer;
  rings::Patch patch;
  rings::PerformanceState ps;
  uint16_t reverb[32768];
  bool prevTrig = false;
  int prevPoly = 0;
};

// The 96 kHz -> 48 kHz converter of MiBraids "resamp 1" (libsamplerate,
// SRC_SINC_FASTEST, callback API): one per voice, made on the message thread,
// reset at every note
class BraidsResampler
{
public:
  BraidsResampler();
  ~BraidsResampler();
  void reset(braids::MacroOscillator* osc);
  // n output samples at 48 kHz (n = 32)
  void read(float* out, int n);

  // callback data (libsamplerate pulls blocks of 32 from the oscillator)
  braids::MacroOscillator* osc = nullptr;
  float samps[32]{};
  int16_t buffer[32]{};
  uint8_t sync[32]{};

private:
  SRC_STATE_tag* state = nullptr;
};

// MiBraids.ar(pitch, timbre, color, model, trig, resamp, decim, bits, ws)
// (mono). resamp 0: at 48 kHz, 1: at 96 kHz resampled, 2: 48 kHz with
// sample rate / bit reduction and signature waveshaper.
class MiBraids
{
public:
  void start(int resamp, BraidsResampler* res);
  struct In
  {
    double pitch = 60, timbre = 0.5, color = 0.5, trig = 0;
    int model = 0, decim = 1, bits = 0;
    double ws = 0;
  };
  void block(const In& in, double* out);

private:
  braids::MacroOscillator osc;
  braids::SignatureWaveshaper ws;
  BraidsResampler* res = nullptr;
  int16_t buffer[32]{};
  uint8_t sync[32]{};
  int mode = 0;
  bool lastTrig = false;
};

// MiElements.ar(blow_in, strike_in, gate, pit, strength, contour, bow_level,
//   blow_level, strike_level, flow, mallet, bow_timb, blow_timb, strike_timb,
//   geom, bright, damp, pos, space, model, easteregg): no audio inputs here
class MiElements
{
public:
  void start();
  struct In
  {
    double gate = 0, pit = 60, strength = 0.5, contour = 0.2, bowLevel = 0, blowLevel = 0, strikeLevel = 0;
    double flow = 0.5, mallet = 0.5, bowTimb = 0.5, blowTimb = 0.5, strikeTimb = 0.5;
    double geom = 0.25, bright = 0.5, damp = 0.7, pos = 0.2, space = 0.3;
    int model = 0;
  };
  void block(const In& in, double* outL, double* outR);

private:
  elements::Part part;
  uint16_t reverb[32768];
};

// MiTides.ar(freq, shape, slope, smooth, shift, trig, clock, output_mode,
//            ramp_mode, ratio, rate) -> 4 outputs. The trigger is only used
// when it is an audio signal (trigAudio); the clock is not used here.
class MiTides
{
public:
  void start();
  struct In
  {
    double freq = 1, shape = 0.5, slope = 0.5, smooth = 0.5, shift = 0.2;
    bool trigAudio = false;       // trig is an audio signal (K2A.ar(gate))
    const double* trig = nullptr; // 64 samples when trigAudio
    int outputMode = 3, rampMode = 1, ratio = 9, range = 1;
  };
  void block(const In& in, double* const* out); // out[4][64]

private:
  tides::PolySlopeGenerator gen;
  stmlib::GateFlags noGate[8], gateInput[8];
  stmlib::GateFlags prevFlag = stmlib::GATE_FLAG_LOW;
  float shapeLp = 0, slopeLp = 0, smoothLp = 0, shiftLp = 0;
};

// MiOmi.ar(audio_in, gate, pit, contour, detune, level1, level2, ratio1,
//          ratio2, fm1, fm2, fb, xfb, filter_mode, cutoff, reson, strength,
//          env, rotate, space): no audio input here, control rate gate
class MiOmi
{
public:
  void start();
  struct In
  {
    double gate = 0, pit = 48, contour = 0.2, detune = 0.25, level1 = 0.5, level2 = 0.5, ratio1 = 0.5,
           ratio2 = 0.5, fm1 = 0, fm2 = 0, fb = 0, xfb = 0, filterMode = 0, cutoff = 0.5, reson = 0,
           strength = 0.5, env = 0.5, rotate = 0.2, space = 0.5;
  };
  void block(const In& in, double* outL, double* outR);

private:
  omi::Part part;
  omi::PerformanceState ps{};
};

} // namespace evry
