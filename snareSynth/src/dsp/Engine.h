// SnareSynth engine: the snare voice played like a track of the MDM1 drum
// machine. Every key strikes the drum (mono: the same drum is hit again), the
// key moves the pitch around the reference key (C3 = 60, MDM1), the mod wheel
// moves one parameter, channel / poly aftertouch drives the gate VCA, each hit
// lands at its own place in the stereo field (hit spread). Then the back end:
// the Evolver's distortion + gate, level, pan, output coupling capacitor and
// output amplifier, all at the oversampled engine rate, then decimation.
#pragma once

#include <array>
#include <atomic>
#include <vector>

#include "AnalogCharacter.h"
#include "Distortion.h"
#include "Oversampling.h"
#include "Params.h"
#include "../../../common/dsp/Wide.h"
#include "LineAmp.h"
#include "Voice.h"

namespace snr
{

// Written by the audio thread, read by the editor.
struct LiveState
{
  std::atomic<float> body{0.f}, wires{0.f}, rattle{0.f}, gate{0.f}, bend{0.f}, pitchHz{226.f}, pan{0.f};
  std::atomic<float> peak{0.f};
  std::atomic<float> distIn{0.f};   // peak into the distortion (last block)
  std::atomic<float> distGate{0.f}; // noise gate gain 0..1
  std::atomic<float> touch{0.f}, wheel{0.f};
  std::atomic<int> triggers{0};     // incremented on every hit (trigger LED)
  std::atomic<int> note{-1};        // sounding key, -1 = none held
  static constexpr int kMaxPartials = Voice::kMaxPartials;
  std::array<std::atomic<float>, kMaxPartials> partialHz{}, partialAmp{};
  std::atomic<int> partials{0}, partialsBatter{0};
  static constexpr int kScopeSize = 1024;
  std::array<std::atomic<float>, kScopeSize> scope{};
  std::atomic<int> scopePos{0};
};

class Engine
{
public:
  Engine();

  void prepare(double sampleRate);
  void reset();

  void setParam(int id, real value) { p[size_t(id)] = value; }
  real getParam(int id) const { return p[size_t(id)]; }
  void loadDefaults();

  void noteOn(int note, real velocity);
  void noteOff(int note);
  void allNotesOff();
  void pitchBend(real v);            // -1..1
  void controller(int cc, real v);   // 0..1
  void channelPressure(real v);      // 0..1
  void polyPressure(int note, real v);
  void hit(real velocity);           // TRIGGER pad: strikes at the last key

  void process(real* outL, real* outR, int n);

  LiveState live;

private:
  static constexpr int kHostChunk = 64;
  static constexpr int kMaxOversampling = 4;
  void applyOversampling(int index);
  // engine rate follows the Oversampling setting (before any key event, so a
  // note arriving in the same block is not lost by the reset)
  void syncRate()
  {
    if (pi(oversampling) != osIndex) applyOversampling(pi(oversampling));
  }
  void updateEffective(); // parameters + mod wheel
  void strike(real velocity);
  int pi(int id) const { return int(std::lround(p[size_t(id)])); }

  std::array<real, kNumParams> p{}, pe{};
  real hostSr = 48000.0, sr = 48000.0;
  int osFactor = 1, osIndex = -1;

  Voice voice;
  std::vector<int> held; // key stack (Gate mode)
  int note = kRefNote;
  real bend = 0.0, wheel = 0.0;
  bool sustain = false;
  std::vector<int> sustained;

  real bufL[kHostChunk * kMaxOversampling]{}, bufR[kHostChunk * kMaxOversampling]{};
  real mono[kHostChunk * kMaxOversampling]{};
  real tmpL[kHostChunk * 2]{}, tmpR[kHostChunk * 2]{};
  HalfbandDecimator decLongL, decShortL, decLongR, decShortR;
  DistortionGate dist;
  real level = 0.0, levelCoef = 1.0; // OUTPUT fader, RC smoothed
  bool levelInit = false;
  real panSm = 0.0, panCoef = 1.0;
  DcBlocker dcL, dcR;
  // analog character (AnalogCharacter.h)
  ac::Tolerances acTol;
  ac::VcoJitter jitter;
  ac::AsymStage vca;
  LineAmp lineAmp; // line output amplifier of the voice (Analog Character)
  rnode::Wide<real> wide; // stereo width, after the line amplifier
  real panX = 2.0, panGL = 1.0, panGR = 1.0; // pan gains of the last position
  int scopeDecim = 0;
};

} // namespace snr
