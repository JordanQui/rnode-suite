// 909 HH and 808 HH: the hats of the two machines, modelled in additive
// synthesis. The numbers (HatModes.h) were measured on recordings by
// tools/hat_additive.py; every sine, phase and grain is generated here.
//
//   sines > filter > VCA, as in the machines
//
//  - 909: a ROM read by a clock. 180 modes of the plate under half the clock
//    (14.7 kHz), and the mirror image of each above it, left by the converter.
//    The ROM plays the same at every hit. The pitch is the clock: everything
//    moves together.
//  - 808: six oscillators and their harmonics (a sum of sines). They never stop, so
//    every hit catches them elsewhere. The pitch moves the oscillators, the
//    filter stays.
//  - Metal: how much of each sine is steady. The rest is spread around it (its
//    level follows a slow noise): the grain of the machine, up to a plain hiss.
//  - Decay is the VCA: short = closed, long = open, one engine. The 808 was
//    measured at both ends, its level and its filter go from one to the other.
//    The pressure (AT Depth > 0) stops the VCA: the hat stays open.
//  - Tone moves the filter. Spread opens or closes the gaps between the modes
//    (909) or between the oscillators (808).
// A hit is a trigger: key up does nothing, the next hit chokes it.
#include "HatModels.h"
#include "HatModes.h"

namespace hht
{
namespace
{
using modes::Take;

double lineAt(const float* xs, const float* ys, int n, double x)
{
  if (x <= double(xs[0])) return double(ys[0]);
  int k = 0;
  while (k < n - 2 && x > double(xs[k + 1])) ++k; // past the end: the last slope goes on
  return double(ys[k]) + (x - double(xs[k])) / double(xs[k + 1] - xs[k]) * double(ys[k + 1] - ys[k]);
}

// the filter of a take at one time, then read at any frequency
struct Colour
{
  double v[modes::kColours]{};
  void add(const Take& t, double ms, double weight)
  {
    int r = 0;
    while (r < t.rows - 2 && ms > double(t.rowMs[r + 1])) ++r;
    const double f = clampd((ms - double(t.rowMs[r])) / double(t.rowMs[r + 1] - t.rowMs[r]), 0., 1.);
    const float* a = t.colour + r * modes::kColours;
    for (int i = 0; i < modes::kColours; ++i)
      v[i] += weight * (double(a[i]) + f * double(a[i + modes::kColours] - a[i]));
  }
  double at(double octaves) const // over kColourLow, in steps of the table
  {
    const double x = clampd(octaves, 0., double(modes::kColours - 1));
    const int i = std::min(int(x), modes::kColours - 2);
    return v[i] + (x - i) * (v[i + 1] - v[i]);
  }
};
double steps(double hz) { return std::log2(std::max(hz, 1.) / modes::kColourLow) * modes::kColoursPerOctave; }

class AdditiveHat final : public ModelBase
{
public:
  explicit AdditiveHat(bool tr808) : is808(tr808) {}

  // for the editor: what Decay makes of it
  EnvSpec envelope(const HitParams& p) const override { return EnvSpec::perc(0.0005, 1.4 * p.s[kDecay], 1., -4.); }
  double life(const HitParams&) const override { return 600.; } // ends by its level

  void prepare(const Rate& r) override
  {
    blocksPerStep = std::max(1, int(std::lround(0.001 * r.sr / kBlock)));
  }

  void strike(VoiceCore& c, const HitParams& p) override
  {
    gateSpec = EnvSpec::asr(0.00001, 1., 0.004, -4.);
    c.gate.start(gateSpec, p.touchTime, c.r.sr);
    c.filter.strike(p, c.r);
    touch = LagUD{};
    touch.prepare(0.01, 0.06, c.r.sr);
    time = clock = 0.;
    const double vary = clampd(p.s[kVary], 0., 1.);
    // the ROM of the 909 is the same at every hit: its phases and its grain
    // come from one drawing. Vary, and the free oscillators of the 808, do not
    Rng rom;
    rom.seed(909);
    noise.seed(is808 || vary > 0. ? c.rng.next() : 1909);
    for (int k = 0; k < kMax; ++k)
    {
      const double turn = is808 ? c.rng.uni() : rom.uni() + 0.5 * vary * c.rng.bi();
      re[k] = float(std::cos(kTwoPi * turn));
      im[k] = float(std::sin(kTwoPi * turn));
      drawLevel[k] = float(std::exp(0.35 * vary * c.rng.bi()));
      gr[k] = gi[k] = dr[k] = di[k] = 0.f;
    }
    drawPitch = 1. + 0.015 * vary * c.rng.bi();
    drawGain = std::exp(0.25 * vary * c.rng.bi());
    count = 0;
    shownPitch = -1.;
    untilStep = 0;
    fresh = true;
  }

  void render(VoiceCore& c, const HitParams& p, double* out, int n) override
  {
    for (int done = 0; done < n; done += kBlock) block(c, p, out + done, std::min(kBlock, n - done));
  }

private:
  enum Slot { kDecay, kTone, kMetal, kSpread, kVary, kImage };
  static constexpr int kBlock = 16, kLanes = 8;
  static constexpr int kMax = (2 * modes::k909Modes + kLanes - 1) / kLanes * kLanes;
  static_assert(modes::k808Modes <= kMax);

  // 0 = the closed hat of the 808, 1 = its open one (the 909 was measured once)
  double openness(double decay) const
  {
    if (!is808) return 1.;
    const double lo = modes::k808Closed.decay, hi = modes::k808Open.decay;
    return clampd(std::log(decay / lo) / std::log(hi / lo), 0., 1.);
  }
  const Take& openTake() const { return is808 ? modes::k808Open : modes::k909; }

  double level(double t, double decay) const
  {
    const double o = openness(decay);
    auto of = [&](const Take& k) { return lineAt(k.ms, k.level, k.knots, t * 1000. * k.decay / decay); };
    return (o > 0. ? o * of(openTake()) : 0.) + (o < 1. ? (1. - o) * of(modes::k808Closed) : 0.);
  }
  Colour colour(double t, double decay) const
  {
    const double o = openness(decay);
    Colour k;
    if (o > 0.) k.add(openTake(), t * 1000. * openTake().decay / decay, o);
    if (o < 1.) k.add(modes::k808Closed, t * 1000. * modes::k808Closed.decay / decay, 1. - o);
    return k;
  }

  // frequencies: pitch, Spread; sines over the top of the spectrum are dropped
  void tuneSines(const HitParams& p, double sr)
  {
    const double pitch = p.hz / (is808 ? modes::k808Pitch : modes::k909Pitch) * drawPitch, spread = p.s[kSpread];
    if (pitch == shownPitch && spread == shownSpread) return;
    shownPitch = pitch;
    shownSpread = spread;
    auto set = [&](int k, double hz, double filterHz, double unspreadHz, double lv) {
      const bool in = hz > 20. && hz < 0.49 * sr && hz < 22000.;
      base[k] = in ? float(std::exp(lv)) : 0.f;
      at[k] = float(steps(filterHz));
      at0[k] = float(steps(unspreadHz));
      const double w = kTwoPi * std::min(hz, 0.5 * sr) / sr;
      wr[k] = float(std::cos(w));
      wi[k] = float(std::sin(w));
    };
    if (is808)
    {
      count = modes::k808Modes;
      constexpr double centre = 740.; // of the six
      for (int k = 0; k < count; ++k)
      {
        const double f = double(modes::k808Osc[modes::k808Which[k]]), o = centre * std::pow(f / centre, spread);
        const double hz = o * pitch * modes::k808Harm[k];
        set(k, hz, hz, f * pitch * modes::k808Harm[k], double(modes::k808Level[k]));
      }
    }
    else
    {
      count = 2 * modes::k909Modes;
      for (int k = 0; k < modes::k909Modes; ++k)
      {
        const double f = double(modes::k909Hz[k]), m = std::min(5000. * std::pow(f / 5000., spread), 14650.);
        const double image = modes::k909Clock - m, lv = double(modes::k909Level[k]);
        set(2 * k, m * pitch, m, f, lv);
        set(2 * k + 1, image * pitch, image, modes::k909Clock - f, lv);
      }
    }
    for (int k = count; k < kMax; ++k) base[k] = 0.f;
    used = (count + kLanes - 1) / kLanes * kLanes;
  }

  // every millisecond: where the level of each sine goes
  void step(const HitParams& p, double decay, int samples)
  {
    const Colour k = colour(clock, decay);
    const double tone = p.s[kTone] / 12. * modes::kColoursPerOctave;
    const double natural = is808 ? modes::k808Grain : modes::k909Grain;
    // Metal: 0 = as measured, up = steadier, down = more grain
    const double m = clampd(p.s[kMetal], -1., 1.);
    const double grain = m >= 0. ? natural * (1. - m) : natural + (1. - natural) * -m;
    const float steady = float(std::sqrt(1. - grain));
    const float spreadOut = float(std::sqrt(0.5 * grain * 1.5 * 3.)); // two parts, the ramps, uniform draws
    const double image = is808 ? 1. : p.s[kImage];
    double before = 0., after = 0.;
    for (int i = 0; i < count; ++i)
    {
      const double a = double(base[i]) * std::exp(k.at(double(at[i]) - tone)) * (!is808 && (i & 1) ? image : 1.);
      if (tone != 0. || image != 1. || shownSpread != 1.)
      {
        const double was = double(base[i]) * std::exp(k.at(double(at0[i])));
        before += was * was;
      }
      after += a * a;
      target[i] = float(a) * drawLevel[i];
    }
    // Tone, Spread and Image change the sound, not the volume
    const float makeup = before > 0. && after > 0. ? float(std::min(8., std::sqrt(before / after))) : 1.f;
    const float ramp = 1.f / float(samples);
    for (int i = 0; i < count; ++i)
    {
      const float a = target[i] * makeup;
      const float tr = a * (steady + spreadOut * float(noise.bi())), ti = a * spreadOut * float(noise.bi());
      if (fresh)
      {
        gr[i] = tr;
        gi[i] = ti;
      }
      dr[i] = (tr - gr[i]) * ramp;
      di[i] = (ti - gi[i]) * ramp;
      // float rotations drift by parts in a million: back on the circle
      const float g = 1.5f - 0.5f * (re[i] * re[i] + im[i] * im[i]);
      re[i] *= g;
      im[i] *= g;
    }
    fresh = false;
  }

  void sumSines(float* y, int n)
  {
    float lanes[kBlock][kLanes]{};
    for (int k = 0; k < used; k += kLanes)
    {
      float a[kLanes], b[kLanes], c[kLanes], s[kLanes], g[kLanes], h[kLanes], dg[kLanes], dh[kLanes];
      std::copy_n(re + k, kLanes, a), std::copy_n(im + k, kLanes, b);
      std::copy_n(wr + k, kLanes, c), std::copy_n(wi + k, kLanes, s);
      std::copy_n(gr + k, kLanes, g), std::copy_n(gi + k, kLanes, h);
      std::copy_n(dr + k, kLanes, dg), std::copy_n(di + k, kLanes, dh);
      for (int i = 0; i < n; ++i)
        for (int j = 0; j < kLanes; ++j)
        {
          lanes[i][j] += a[j] * g[j] - b[j] * h[j];
          const float r = a[j] * c[j] - b[j] * s[j];
          b[j] = a[j] * s[j] + b[j] * c[j];
          a[j] = r;
          g[j] += dg[j];
          h[j] += dh[j];
        }
      std::copy_n(a, kLanes, re + k), std::copy_n(b, kLanes, im + k);
      std::copy_n(g, kLanes, gr + k), std::copy_n(h, kLanes, gi + k);
    }
    for (int i = 0; i < n; ++i)
    {
      y[i] = 0.f;
      for (float v : lanes[i]) y[i] += v;
    }
  }

  void block(VoiceCore& c, const HitParams& p, double* out, int n)
  {
    const double decay = std::max(p.s[kDecay], 0.001), dt = c.r.inv;
    tuneSines(p, c.r.sr);
    if (--untilStep < 0)
    {
      step(p, decay, blocksPerStep * kBlock);
      untilStep = blocksPerStep - 1;
    }
    float y[kBlock];
    sumSines(y, n);

    const double gain = p.amp / 0.8 * drawGain;
    const double opening = std::max(p.touchDepth, 0.), choking = std::min(p.touchDepth, 0.);
    const double held = touch.y * opening;
    const double lv0 = level(clock, decay), lv1 = level(clock + n * dt * (1. - held), decay);
    const bool over = lv1 < -10.5 && held < 0.01;
    const bool plain = p.s[kSlotHpf] <= 20.5 && p.s[kSlotLpf] >= 19990. && p.s[kSlotRes] <= 0.001 && p.s[kSlotFenv] == 0.;
    for (int i = 0; i < n; ++i)
    {
      const double t = touch.next(clampd(p.touch, 0., 1.));
      const double vca = c.gate.next(gateSpec, !p.choked && !over, p.touch, choking);
      c.env = std::exp(lv0 + (lv1 - lv0) * double(i) / double(n)) * vca * std::min(1., time / 0.0004);
      const double x = double(y[i]) * c.env * gain;
      const double filtered = c.hatFilter(x, p);
      out[i] = plain ? x : filtered; // the hat filter at rest is out of the way
      time += dt;
      clock += dt * (1. - opening * t);
    }
  }

  const bool is808;
  EnvSpec gateSpec;
  LagUD touch;
  Rng noise;
  double time = 0., clock = 0.; // s; clock: stopped by the pressure
  double drawPitch = 1., drawGain = 1., shownPitch = -1., shownSpread = 1.;
  int count = 0, used = 0, blocksPerStep = 3, untilStep = 0;
  bool fresh = true;
  // the sines: position, rotation per sample, complex level and its ramp
  alignas(32) float re[kMax]{}, im[kMax]{}, wr[kMax]{}, wi[kMax]{}, gr[kMax]{}, gi[kMax]{}, dr[kMax]{}, di[kMax]{};
  float base[kMax]{}, at[kMax]{}, at0[kMax]{}, // level, place in the filter, the same without Spread
     target[kMax]{}, drawLevel[kMax]{};
};
} // namespace

std::unique_ptr<ModelBase> makeAdditiveHat(bool tr808) { return std::make_unique<AdditiveHat>(tr808); }
} // namespace hht
