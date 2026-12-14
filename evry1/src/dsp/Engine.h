// EVRY-1 engine: the MPE voice of the studio (studio/modules/mpe_voice.scd,
// ~makeMpeVoice) playing the synth pool, at 96 kHz in blocks of 128 samples
// like the studio server, then converted to the host rate.
//
// ~makeMpeVoice, reproduced:
//  - a note starts with amp = vel / 127, mod = the last CC74 of its channel,
//    bend = the last bend of its channel (MPE sends the expression before the
//    note on), wheel = the last CC1; pan = the spread;
//  - CC74 / bend / aftertouch of a channel go to the note held on it; after
//    the note off the voice no longer listens (the Seaboard's expression
//    reset would otherwise kill the release);
//  - the gate closes at least 30 ms after the note started (minHold);
//  - CC1: \wheel for the synths that have it, otherwise the slide of the
//    channel;
//  - MPE: one note per channel, a new note on a channel releases the old one,
//    bend = +-48 semitones (MPE Bend); the master channel bend moves every
//    note (Bend Range).
// Standard keyboard (not in the studio): polyphonic on one channel, bend =
// Bend Range on every note, velocity = the starting pressure (Vel >
// Pressure), channel / poly aftertouch take over when they come.
// Auto (default): channel 1 is a standard keyboard, channels 2..16 are MPE
// note channels, at the same time. Ableton Live with the plug-in out of MPE
// mode sends everything on channel 1 (per note bend / slide dropped, the
// pressure as poly aftertouch): it plays polyphonic; in MPE mode (or a
// controller straight in) every note gets its channel and its expression.
// Per voice: analog character (tuning tolerance, VCO jitter, envelope
// tolerance, OTA VCA, A/D front end) and the Evolver distortion; then the
// mpeStrip (EQ, chorus, Wide, pan), the level and the analog output stage.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

#include "AnalogCharacter.h"
#include "Distortion.h"
#include "LineAmp.h"
#include "MLDSPFilters.h"
#include "Params.h"
#include "Resampler.h"
#include "ScUgens.h"
#include "Strip.h"
#include "Synths.h"

namespace evry
{

// Written by the audio thread, read by the editor (display only)
struct LiveState
{
  std::atomic<float> peak{0.};
  std::atomic<float> distIn{0.};
  std::atomic<float> distGate{0.};
  std::atomic<int> voices{0};
  std::atomic<float> amp{0.}, mod{0.}, bend{0.}, wheel{0.}; // last played note
  std::atomic<int> note{-1};
  static constexpr int kScopeSize = 1024;
  std::array<std::atomic<float>, kScopeSize> scope{};
  std::atomic<int> scopePos{0};
};

class Engine
{
public:
  static constexpr int kMaxVoices = 18; // 16 + 2 for the fades of stolen voices

  Engine();

  void prepare(double sampleRate);
  void reset();

  void setParam(int id, Real value) { p[size_t(id)] = value; }
  Real getParam(int id) const { return p[size_t(id)]; }
  void loadDefaults();

  // MIDI, channel 1..16, values 0..1 (bend -1..1)
  void noteOn(int ch, int note, Real vel);
  void noteOff(int ch, int note);
  void pressure(int ch, Real v);
  void polyPressure(int ch, int note, Real v);
  void pitchBend(int ch, Real v);
  void controller(int ch, int cc, Real v);
  void allNotesOff();
  void allSoundOff(); // panic: voices cut (short fade)

  void setTuningTable(const Real* table) { std::copy(table, table + 128, tuningTable.begin()); }

  void process(Real* outL, Real* outR, int n);
  // host samples: one control block, plus the resampler
  double latency() const;

  LiveState live;

private:
  struct Voice
  {
    SynthSlot slot;
    Synth* synth = nullptr;
    bool active = false, held = false, listening = false;
    int ch = 0, note = 60, synthIndex = 0;
    int blocks = 0;          // blocks since the start (minHold)
    bool releasePending = false;
    uint64_t age = 0;
    Ctl ctl;
    double polyAmp = -1.0;   // poly aftertouch of this note (standard mode)
    // analog character, fixed per voice of the pool
    ac::Tolerances tol;
    ac::VcoJitter jitter;
    ac::AsymStage vca;
    DistortionGate dist;
    int fade = 0;            // stolen: blocks of fade left
    // Position of the note inside the control block it was played in. The
    // SynthDefs run on whole blocks, as in scsynth: the voice starts with the
    // next block and its output is delayed by this much, so every note sounds
    // exactly one block after it was played instead of 0 to 1.3 ms after.
    int offset = 0;
    Real lateL[kB]{}, lateR[kB]{}; // the end of the last block, still to be heard
    bool tail = false;             // ended: only that is left
  };

  Real effAmp(Real raw) const;
  Real effMod(Real raw) const;
  void startVoice(Voice& v, int ch, int note, Real vel);
  void renderBlock(Real* L, Real* R); // one internal block (kB samples at kSR)
  int pi(int id) const { return int(std::lround(p[size_t(id)])); }
  // a note channel played the MPE way (one note per channel, per channel
  // expression, MPE bend range)
  bool mpeChannel(int ch) const
  {
    const int m = pi(keyMode);
    if (m == kKeyStandard) return false;
    if (m == kKeyMpe) return true;
    return ch != 1; // Auto: channel 1 = standard keyboard, 2..16 = MPE
  }
  bool masterChannel(int ch) const { return ch == 1 && pi(keyMode) != kKeyStandard; }
  Real bendOf(int ch) const { return chBend[size_t(ch)] + (ch != 1 ? masterBend : 0.); }

  std::array<Real, kNumParams> p{};
  double hostSr = 48000.;
  std::array<Voice, kMaxVoices> voices;
  uint64_t stamp = 0;
  uint32_t seedCounter = 0x9E3779B9u;

  // expression memorised per channel (persists between notes)
  std::array<Real, 17> chMod{}, chBend{}, chTouch{};
  std::array<bool, 17> chTouchSeen{};
  Real wheel = 0.;
  Real masterBend = 0.; // MPE: channel 1 (lower zone master)

  std::array<Real, 128> tuningTable{};

  // back end at 48 kHz
  Strip strip;
  DelayC<8192> chorusL, chorusR;
  SinOscK chorusLfoL, chorusLfoR;
  Real level = 0., levelCoef = 1.;
  bool levelInit = false;
  ml::DCBlocker<Real> dc[2];
  ml::DCBlocker<Real>::Coeffs dcCoeffs{0.999};
  LineAmp lineAmp; // line output amplifier (Analog Character)
  ml::DCBlocker<Real> ampDc[2]; // and its output capacitor
  ml::DCBlocker<Real>::Coeffs ampDcCoeffs{0.9995};
  Resampler resampler;
  Real blockL[kB]{}, blockR[kB]{};
  int blockPos = kB;
  int scopeDecim = 0;
};

} // namespace evry
