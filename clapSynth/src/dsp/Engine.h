// ClapSynth engine: the voices (one per hit, like the Synths of an MDM1
// track: a new hit releases the previous one in Choke mode), keyboard,
// tuning table, velocity / wheel / aftertouch, the component tolerances of the
// "board", the line amplifier of the track, the MDM1 channel strip (EQ, Haas,
// pan), the back end (level, output coupling, output amplifier),
// oversampling and decimation, live state for the editor. 64-bit float
// (double) from the oscillators to the output.
#pragma once

#include <array>
#include <atomic>

#include "LineAmp.h"
#include "MLDSPFilters.h"
#include "Oversampling.h"
#include "Params.h"
#include "Strip.h"
#include "Voice.h"

namespace clp
{

// Written by the audio thread, read by the editor (which narrows to float
// for drawing).
struct LiveState
{
  std::atomic<double> env{0.}, pitchHz{440.};
  std::atomic<double> peak{0.};
  std::atomic<double> distIn{0.};   // peak into the distortion (newest hit)
  std::atomic<double> distGate{0.}; // its noise gate gain 0..1
  std::atomic<int> triggers{0};     // incremented on every hit (trigger LED)
  std::atomic<int> note{-1};        // last key, -1 = none held
  std::atomic<int> voices{0};       // sounding hits
  std::atomic<unsigned> voiceMask{0};
  static constexpr int kScopeSize = 1024;
  std::array<std::atomic<double>, kScopeSize> scope{};
  std::atomic<int> scopePos{0};
  // every output sample (mid), for the spectrum view
  static constexpr int kSpecSize = 2048;
  std::array<std::atomic<double>, kSpecSize> spec{};
  std::atomic<int> specPos{0};
  std::atomic<double> sampleRate{48000.};
};

class Engine
{
public:
  static constexpr int kVoices = 16;

  Engine();

  void prepare(double sampleRate);
  void reset();

  void setParam(int id, double value) { p[size_t(id)] = value; }
  double getParam(int id) const { return p[size_t(id)]; }
  void loadDefaults();
  // every slot to the defaults of an engine, depths to 0:
  // what picking an engine in the MDM1 menu does
  void loadEngineDefaults(int engine);

  void noteOn(int note, double velocity);
  void noteOff(int note);
  void allNotesOff();
  void pitchBend(double v);          // -1..1
  void controller(int cc, double v); // 0..1
  void channelPressure(double v);    // 0..1
  void polyPressure(int note, double v);
  void hit(double velocity); // TRIGGER button: strikes at the last key

  void setTuningTable(const double* table) { std::copy(table, table + 128, tuningTable.begin()); }

  // Test hook, not a parameter: the analog character is always on in the
  // plug-in. ideal = perfect components, no OTA curve, no line amplifier: the
  // reference for the comparison with the MDM1 and for the CPU bench.
  void setIdeal(bool on) { ideal = on; }

  // the engine runs in 64-bit float; the 32-bit host path converts at the end
  void process(double* outL, double* outR, int n);
  void process(float* outL, float* outR, int n);

  LiveState live;

private:
  static constexpr int kHostChunk = 64;
  static constexpr int kSub = 16;
  static constexpr int kMaxOversampling = 4;
  void applyOversampling(int index);
  void syncRate()
  {
    if (pi(oversampling) != osIndex || pi(modelRate) != rateMode) applyOversampling(pi(oversampling));
  }
  void strike(int note, double velocity);
  void updateShared();
  Strip::Settings stripSettings() const;
  int pi(int id) const { return int(std::lround(p[size_t(id)])); }

  std::array<double, kNumParams> p{};
  double hostSr = 48000.;
  Rate rate;
  Rate outRate; // oversampled back end
  int osFactor = 1, osIndex = -1, rateMode = -1;

  std::array<Voice, kVoices> voices;
  SharedParams shared;
  long long stamp = 0;
  Rng rng;
  int lastNote = 60;
  bool held[128]{}; // no sustain pedal: AT > VCA holds the sound
  double bend = 0., wheel = 0., pressure = 0.;
  std::array<double, 128> tuningTable{};

  // analog tolerance of the board: fixed per instance, plus a slow drift
  double boardTune[8]{}, boardCut[8]{}, boardTime[4]{}, drift = 0., driftTarget = 0.;
  int driftCount = 0;
  bool ideal = false;

  double bufL[kHostChunk * kMaxOversampling]{}, bufR[kHostChunk * kMaxOversampling]{};
  double tmp[kHostChunk * 2]{};
  HalfbandDecimator decLongL, decShortL, decLongR, decShortR;
  double level = 0., levelCoef = 1.;
  bool levelInit = false;
  ml::DCBlocker<double> dcL, dcR;
  LineAmp lineAmp; // line output amplifier of the track (always on)
  Strip strip;     // EQ, Haas, pan of the MDM1 channel
  ml::DCBlocker<double>::Coeffs dcCoeffs{0.999};
  int scopeDecim = 0;
};

} // namespace clp
