// The tapes and the transport of the Mellotron 400.
//
// Facts (owner's manual): 35 keys G..F, one 3/8" tape each with three tracks,
// 7.5 ips, about 8 s; a capstan bar turning at 182 rpm shared by all keys; a
// key brings a pinch roller and a pressure pad; the tape falls in a box and a
// spring pulls it back when the key is released; the head block slides
// sideways from track to track; a servo (CMC-10, later SMS-2) holds the speed.
// Amounts the manual does not give (droop, eccentricities, tolerances, track
// widths) are modelling hypotheses, listed in docs/01-machine.md as H-1...
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace mlt
{

constexpr int kKeys = 35, kFirstKey = 43; // G2..F5 (C4 = 60)
constexpr double kTapeRate = 32000.;
constexpr int kTapeLength = 256000; // 8 s
constexpr double kOperatingLevel = 0.1414; // peak of a sine at the operating level, in the files

// One track of the 35 tapes
struct TapeData
{
  static constexpr int kPad = 8; // silence around every key, for the interpolator
  std::string name;
  std::array<int, kKeys> length{}; // recorded samples of the key (0 = blank tape)
  std::vector<int16_t> audio;      // kKeys * (kTapeLength + 2 kPad)

  TapeData() : audio(size_t(kKeys) * size_t(kTapeLength + 2 * kPad), int16_t(0)) {}
  int16_t* key(int k) { return audio.data() + size_t(k) * size_t(kTapeLength + 2 * kPad) + kPad; }
  const int16_t* key(int k) const { return audio.data() + size_t(k) * size_t(kTapeLength + 2 * kPad) + kPad; }
};

struct Rng
{
  uint32_t s = 0x1234567u;
  void seed(uint32_t v) { s = v * 2654435761u + 0x9E3779B9u; }
  double bi() // -1..1
  {
    s = s * 1664525u + 1013904223u;
    return double(int32_t(s)) * 4.656612873077393e-10;
  }
};

// noise low-passed at hz, unit RMS whatever the period dt
struct SlowNoise
{
  double y = 0.;
  double tick(Rng& r, double hz, double dt)
  {
    const double a = 1. - std::exp(-6.283185307179586 * hz * dt);
    y += a * (r.bi() * std::sqrt(3. * (2. - a) / a) - y);
    return y;
  }
};

// 8-point windowed sinc at 256 positions, linear in between
class Interpolator
{
public:
  static constexpr int kTaps = 8, kPhases = 256;
  Interpolator()
  {
    for (int p = 0; p <= kPhases; ++p)
    {
      double sum = 0., w[kTaps];
      for (int t = 0; t < kTaps; ++t)
      {
        const double x = double(t - 3) - double(p) / kPhases;
        const double r = x / 4.;
        const double win = std::abs(r) >= 1. ? 0. : i0(7.5 * std::sqrt(1. - r * r)) / i0(7.5);
        w[t] = (std::abs(x) < 1e-9 ? 1. : std::sin(3.141592653589793 * x) / (3.141592653589793 * x)) * win;
        sum += w[t];
      }
      for (int t = 0; t < kTaps; ++t) table[size_t(p)][size_t(t)] = float(w[t] / sum / 32768.);
    }
  }
  double read(const int16_t* d, double pos) const
  {
    const int i = int(std::floor(pos));
    if (i < -4 || i > kTapeLength) return 0.;
    const double f = (pos - double(i)) * kPhases;
    const int p = int(f);
    const float u = float(f - double(p));
    const auto &a = table[size_t(p)], &b = table[size_t(p + 1)];
    float y = 0.f;
    for (int t = 0; t < kTaps; ++t) y += float(d[i - 3 + t]) * (a[size_t(t)] + u * (b[size_t(t)] - a[size_t(t)]));
    return double(y);
  }

private:
  static double i0(double x)
  {
    double s = 1., t = 1.;
    for (int k = 1; k < 30; ++k) s += (t *= (x / (2. * k)) * (x / (2. * k)));
    return s;
  }
  std::array<std::array<float, kTaps>, kPhases + 2> table{};
};

// The capstan: servo, load of the keys, wow and flutter common to all tapes.
class Capstan
{
public:
  static constexpr double kRevolution = 182. / 60.; // Hz at the centre speed (manual p.22)

  void reset(double target)
  {
    s = target;
    ds = 0.;
    ph = ph2 = 0.;
    slow.y = fl.y = drift = lowFl = unitWow = unitFlutter = 0.;
  }

  // steady loss of speed (relative) under `load` keys. SMS-2: a stiff servo.
  // CMC-10: softer, and out of torque from 6 or 7 keys ("slowing down of the
  // motor from 6 or 7 notes played together"). Amounts: H-1.
  static double droop(int motor, double load)
  {
    if (motor == 1) return 0.00035 * load;
    const double over = std::max(0., load - 6.);
    return 0.0011 * std::min(load, 6.) + 0.0075 * over + 0.0008 * over * over;
  }

  // dt: control period. wow, flutter 0..1 (squared law).
  double tick(double dt, double target, int motor, double load, double wow, double flutter)
  {
    // servo: second order, the CMC-10 hunts a little
    const double w = 2. * 3.141592653589793 * (motor == 1 ? 3.2 : 1.7), z = motor == 1 ? 0.9 : 0.32;
    const double goal = target * (1. - std::min(droop(motor, load), 0.35));
    ds += dt * (w * w * (goal - s) - 2. * z * w * ds);
    s += dt * ds;
    // eccentric bar (once and twice per turn), belt and flywheel (slow, random)
    ph += dt * kRevolution * s;
    ph -= std::floor(ph);
    drift += (1. - std::exp(-6.283185307 * 1.2 * dt)) * (slow.tick(rng, 0.5, dt) - drift);
    unitWow = (std::sin(6.283185307 * ph) + 0.3 * std::sin(12.56637061 * ph + 1.) + 0.6 * drift);

    // motor: commutator at its own turn, plus bearing noise around 10..40 Hz
    ph2 += dt * 23.7 * s;
    ph2 -= std::floor(ph2);
    const double f = fl.tick(rng, 38., dt);
    lowFl += (1. - std::exp(-6.283185307 * 8. * dt)) * (f - lowFl);
    unitFlutter = 0.5 * std::sin(6.283185307 * ph2) + 0.6 * (f - lowFl);
    return std::max(0.02, s * (1. + movement(wow, flutter)));
  }
  // relative speed error for these depths, at this moment
  double movement(double wow, double flutter) const { return 0.0115 * wow * wow * unitWow + 0.0040 * flutter * flutter * unitFlutter; }
  double phase() const { return ph; }

  Rng rng;

private:
  double s = 1., ds = 0., ph = 0., ph2 = 0., drift = 0., lowFl = 0., unitWow = 0., unitFlutter = 0.;
  SlowNoise slow, fl;
};

// what one key of this machine does differently from its neighbours
struct KeyAdjust
{
  double gain = 0., spacing = 0., tune = 0., late = 0., roller = 0., phase = 0.;
};

// Gains of the three tracks for a head block position 0..2. The head is as
// wide as a track (2.5 mm) and the tracks are 3.175 mm apart (3 on 3/8"): H-3.
// Between two tracks it reads a bit of both, each at 37 %: the level drops, as
// on the machine.
inline std::array<double, 3> trackGains(double position)
{
  std::array<double, 3> g{};
  for (int t = 0; t < 3; ++t) g[size_t(t)] = std::max(0., 1. - std::abs(position - double(t)) * 3.175 / 2.5);
  return g;
}

// Recording on tape with AC bias: no hysteresis loop is left, the
// magnetisation follows the anhysteretic curve, a memoryless odd function.
// The recording amplifier pre-emphasises the highs (here +9 dB above 3 kHz),
// so the highs saturate first and come back compressed. 3 % of third harmonic
// at +9 dB over the operating level (standard-play tape of the time: H-4).
class TapeRecording
{
public:
  static constexpr double kCurve = 0.030, kBoost = 2.82, kCorner = 3180.;
  void setRate(double sr) { w = 1. - std::exp(-2. * 3.141592653589793 * kCorner / sr); }
  void reset() { lo1 = lo2 = 0.; }
  // x in units of the operating level, g = recording gain (undone after)
  double process(double x, double g)
  {
    lo1 += w * (x - lo1);
    const double e = g * (x * kBoost - lo1 * (kBoost - 1.));
    const double m = e / std::sqrt(1. + kCurve * e * e);
    // exact inverse of the shelf: e = B x - (B-1) lo, lo' = lo + w (x - lo)
    const double y = (m + (kBoost - 1.) * (1. - w) * lo2) / (kBoost - (kBoost - 1.) * w);
    lo2 += w * (y - lo2);
    return y / g;
  }

private:
  double w = 0.1, lo1 = 0., lo2 = 0.;
};

// One key: its tape, roller, pad.
struct Key
{
  enum State { kIdle, kDown, kLifting, kRewinding };
  State state = kIdle;
  bool held = false, sustained = false;
  int note = 0, tape = 0;
  double pos = 0.;      // samples of tape (32 kHz) played since the start of the recording
  double v = 0.;        // speed of the tape relative to the capstan (0..1)
  double wait = 0.;     // s before the pad touches
  double contact = 0.;  // pad on the head 0..1 (envelope)
  double level = 0.;    // smoothed gain
  double velocity = 1.;
  // expression of this key. Frozen when it is released: the channel of an MPE
  // controller then serves another note.
  int channel = 0;
  double bend = 0., pressure = 0., slide = 0., wheel = 0.;      // as received
  double sBend = 0., sPressure = 0., sSlide = 0., sWheel = 0.;  // smoothed
  double bendFactor = 1., pitchFactor = 1.;                     // speed of this tape relative to the capstan
  double headPos = 0.;
  std::array<double, 3> trackGain{{1., 0., 0.}};
  double rollerPh = 0.;
  SlowNoise scrape, asperity;
  double lpA = 0., lpB = 0., lpCoef = 1.;
  TapeRecording rec;
  Rng rng;
  bool sounding() const { return state == kDown || state == kLifting; }
};

} // namespace mlt
