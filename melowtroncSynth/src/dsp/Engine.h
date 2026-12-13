// Melowtronc engine: 35 tapes (128 keys when the range is extended), the
// capstan they share, the head block, the electronics, the back end of the
// suite (Evolver distortion, level), oversampling, live state for the editor.
// 64-bit float from the heads to the output.
#pragma once

#include <array>
#include <atomic>

#include "Distortion.h"
#include "Electronics.h"
#include "Oversampling.h"
#include "Params.h"
#include "Tape.h"

namespace mlt
{

// Written by the audio thread, read by the editor
struct LiveState
{
  std::atomic<double> peak{0.}, pitchHz{0.};
  std::atomic<double> distIn{0.}, distGate{0.};
  std::atomic<double> preampPeak{0.}, linePeak{0.}; // volts
  std::atomic<double> headPos{0.}, toneDial{4.}, swell{1.};
  std::atomic<double> capstanPhase{0.}, load{0.};
  std::atomic<int> note{-1}, voices{0};
  std::array<std::atomic<float>, kKeys> keyPos{};     // 0..1 of the tape
  std::array<std::atomic<float>, kKeys> keyContact{}; // pad 0..1
  // capstan speed error (cents), one point every 1/60 s
  static constexpr int kSpeedSize = 256;
  std::array<std::atomic<float>, kSpeedSize> speed{};
  std::atomic<int> speedPos{0};
  static constexpr int kScopeSize = 1024;
  std::array<std::atomic<double>, kScopeSize> scope{};
  std::atomic<int> scopePos{0};
};

// zero-stuffing + halfband: the interpolation twin of HalfbandDecimator
class HalfbandInterpolator
{
public:
  void design(int halfLen, double beta) { f.design(halfLen, beta); }
  void reset() { f.reset(); }
  // n samples in, 2n out
  void process(const double* in, double* out, int n)
  {
    for (int i = 0; i < n; ++i) f.up(in[i], out[2 * i], out[2 * i + 1]);
  }

private:
  HalfbandDecimator f;
};

class Engine
{
public:
  Engine();

  void prepare(double sampleRate);
  void reset();

  void setParam(int id, double value) { p[size_t(id)] = value; }
  double getParam(int id) const { return p[size_t(id)]; }
  void loadDefaults();

  // Tapes of the three tracks (nullptr = blank). The owner keeps them alive
  // until tapesInUse() returns the same version: the machine fades for a few
  // ms, changes the frame, fades in. Audio thread (or before processing).
  void setTapes(const std::array<const TapeData*, 3>& t, int version);
  int tapesInUse() const { return tapesAck.load(std::memory_order_acquire); }

  // MIDI, channel 0..15. In MPE mode channel 0 is the master channel (and a
  // plain keyboard), the others carry one note each with its own bend,
  // pressure, slide and wheel.
  void noteOn(int channel, int note, double velocity);
  void noteOff(int channel, int note);
  void allNotesOff();
  void pitchBend(int channel, double v);          // -1..1
  void controller(int channel, int cc, double v); // 0..1
  void channelPressure(int channel, double v);    // 0..1
  void polyPressure(int channel, int note, double v);

  void setTuningTable(const double* table) { std::copy(table, table + 128, tuningTable.begin()); }

  void process(double* outL, double* outR, int n);
  void process(float* outL, float* outR, int n);

  LiveState live;

private:
  static constexpr int kBlock = 16; // control period, host samples
  static constexpr int kMaxOs = 4;
  static constexpr double kEmf = 0.24e-3; // peak volts of a head, 1 kHz at the operating level (H-5)

  struct Channel
  {
    HeadEmf emf;
    Preamp pre;
    VolumeToneLine line;
    DistortionGate dist;
    HalfbandInterpolator up1, up2;
    HalfbandDecimator dn1, dn2;
    double dcX = 0., dcY = 0., dcK = 0.;
    double noiseLp = 0.;
    Rng rng;
  };

  // what the controllers do to a key (or, for what all the keys share, to the
  // panel) with these values of the aftertouch, the wheel and the slide
  struct Mods
  {
    double vca = 1., pad = 1., pitch = 0., track = 0., tone = 0., wow = 0., flutter = 0., head = 0.;
  };
  Mods computeMods(double touch, double wheelValue, double slideValue) const;
  bool perNote(int channel) const { return channel != 0 && pi(playMode) == 1; }
  template <class F>
  void eachKeyOf(int channel, F&& f) // keys a channel message acts on
  {
    for (auto& k : keys)
      if (k.held && k.channel == channel) f(k); // under the pedal, the channel may already serve another finger
  }
  static double gate(double amount, double value) // VCA and pad law: + opens, - closes
  {
    return amount >= 0. ? 1. - amount + amount * value : 1. + amount * value;
  }

  void applyOversampling(int index);
  int pi(int id) const { return int(std::lround(p[size_t(id)])); }
  void control(double dt);
  void renderKey(Key& k, int n);
  void renderElectronics(Channel& c, const double* in, double* out, int n);
  void startTape(Key& k, bool rewound);

  std::array<double, kNumParams> p{};
  double hostSr = 48000.;
  int osIndex = -1, osFactor = 1;

  std::array<const TapeData*, 3> tapes{}, nextTapes{};
  int nextVersion = 0;
  bool tapesPending = false;
  double frameGain = 1.;
  std::atomic<int> tapesAck{0};

  std::array<Key, 128> keys;
  std::array<KeyAdjust, 128> adjust;
  Capstan capstan;
  Interpolator interp;
  std::array<double, 128> tuningTable{};

  struct Channel16 { double bend = 0., pressure = 0., slide = 0., wheel = 0.; };
  std::array<Channel16, 16> chan{}; // member channels (MPE)
  double bend = 0., wheel = 0., pressure = 0., slide = 0., breath = -1., foot = -1., expression = 1.; // -1 = never received
  bool pedal = false;

  // values of the current control block
  double rateNow = 1., ratePrev = 1.; // capstan speed including transposition
  int lastPlayMode = 1;
  double globalBend = 0.;
  int shownKey = -1; // the key played last, for the display
  double volNow = 0., volPrev = 0., swellNow = 1., swellPrev = 1., headNow = 1., headPrev = 1., outNow = 0., outPrev = 0.;
  double recGain = 1., toneDial = 4.;
  bool smoothInit = false;
  double idle = 1e9;
  int speedCount = 0;
  double humPh = 0., humNext = 0.;

  Channel ch[2];
  bool twin = true; // both sides identical: only one is computed
  double bufL[kBlock]{}, bufR[kBlock]{};
  double os[kBlock * kMaxOs]{}, osTmp[kBlock * kMaxOs]{};
  int scopeDecim = 0;
};

} // namespace mlt
