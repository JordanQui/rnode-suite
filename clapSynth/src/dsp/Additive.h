// The additive model of the reference clap (ClapData.h, measured by
// tools/analyse.py) and one hit of it.
//
// A clap = hands, each one a short burst, then a last strike with the tail. A
// strike is a level envelope times a sum of 257 sines, 86 Hz apart, whose
// amplitudes and phases are renewed every 5.8 ms (frames, cross-faded). With
// the measured values the sum is the recording itself.
//
// The settings act on the sines, never on audio:
//  - Tone slides the measured colour (the 1 kHz resonance and the rest) along
//    the frequency axis: each sine keeps its frequency and phase, only its
//    amplitude follows the colour. It is what the filter of the 909 does to
//    its noise, so no pitched artefact and no change of length,
//  - Air: the sines above the resonance, louder or softer,
//  - Hands / Spacing: how many strikes, how far apart. A strike stops where the
//    next one starts, like the single VCA of the 909,
//  - Decay stretches the level and the darkening of the tail,
//  - Variation: each hit draws its phases and amplitudes again (100 % = another
//    noise of the same colour), and moves the hands a little.
#pragma once

#include <array>
#include <cstdint>

#include "ClapData.h"

namespace clp
{

struct Settings
{
  double tone = 1.;     // frequency ratio of the colour
  double airDb = 0.;
  int hands = 4;        // strikes, the last one included
  double spacing = 1.;  // x the measured gaps
  double decay = 1.;    // x the measured tail
  double variation = 0.; // 0..1
};

constexpr int kMaxHands = 8;

struct Rng // xorshift64*
{
  uint64_t s = 0x9E3779B97F4A7C15ull;
  void seed(uint64_t v) { s = (v ^ 0x9E3779B97F4A7C15ull) * 0xBF58476D1CE4E5B9ull | 1ull; }
  uint64_t next()
  {
    s ^= s >> 12;
    s ^= s << 25;
    s ^= s >> 27;
    return s * 0x2545F4914F6CDD1Dull;
  }
  double uni() { return double(next() >> 11) * 0x1.0p-53; }
  double bi() { return 2. * uni() - 1.; }
};

// which measured strike (0..2 hands, 3 = last) strike i of n plays, and whether
// it is a repeat (hands beyond the measured ones: same colour, new phases)
struct StrikeSource
{
  int measured;
  bool repeat;
};
StrikeSource strikeSource(int i, int n);
double strikeGap(int i, int n); // s at 100 %, from strike i to the next

// natural log of the level of a measured strike, t s after its onset
double strikeLevel(int measured, double t, double decay);
// gain of the sine at f Hz, measured t s after the onset and played at `now`:
// from the colour it was measured with to the one wanted there (Tone, Decay, Air)
double sineGain(int measured, double t, double now, double f, const Settings& st);
// log amplitude of the measured colour (editor)
double colourAt(int measured, double t, double f);

class Hit
{
public:
  void start(const Settings& st, double gain, double sampleRate, uint64_t seed);
  void choke(); // a short fade: a new hit takes over
  bool active() const { return on; }
  void render(double* out, int n); // adds
  double level() const { return env; }
  int strike() const { return cur; } // index of the sounding strike
  long long age = 0;

private:
  static constexpr int kLanes = 8, kSines = (data::kPartials + kLanes - 1) / kLanes * kLanes;
  struct Frame
  {
    bool on = false, first = false;
    double start = 0.; // samples (host rate), from the hit
    alignas(64) std::array<double, kSines> re{}, im{}, rotRe{}, rotIm{};
    int count = 0; // sines used, multiple of kLanes
    double next();
  };
  void beginStrike(int i);
  void beginFrame(int m);

  Settings st;
  double sr = 48000., gain = 1.;
  std::array<double, kMaxHands + 1> onset{};    // samples
  std::array<double, kMaxHands> strikeGain{};
  std::array<StrikeSource, kMaxHands> source{};
  std::array<Frame, 3> frames;
  Rng noise;
  bool on = false;
  long long pos = 0;
  int cur = -1, frame = 0;
  double endAt = 0., env = 0., fade = 1., fadeStep = 0.;
};

} // namespace clp
