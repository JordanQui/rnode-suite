#include "MiModels.h"

#include <algorithm>
#include <cmath>
#include <memory>

#include "braids/resources.h"
#include "stmlib/utils/dsp.h"

namespace hht
{

// ===========================================================================
// Resampler
// ===========================================================================

void Resampler48::design(Table& table, double fc)
{
  auto i0 = [](double x) {
    double s = 1.0, term = 1.0;
    for (int k = 1; k < 30; ++k)
    {
      term *= (x / (2.0 * k)) * (x / (2.0 * k));
      s += term;
    }
    return s;
  };
  const double beta = 7.0;
  for (int p = 0; p <= kPhases; ++p)
  {
    const double frac = double(p) / kPhases;
    double sum = 0.0;
    double h[kTaps];
    for (int k = 0; k < kTaps; ++k)
    {
      const double d = frac + double(kHalf - 1 - k); // distance from the output time
      const double x = 2.0 * fc * d;
      const double sinc = std::abs(x) < 1e-12 ? 1.0 : std::sin(3.141592653589793 * x) / (3.141592653589793 * x);
      const double r = d / double(kHalf);
      const double w = std::abs(r) >= 1.0 ? 0.0 : i0(beta * std::sqrt(1.0 - r * r)) / i0(beta);
      h[k] = 2.0 * fc * sinc * w;
      sum += h[k];
    }
    for (int k = 0; k < kTaps; ++k) table[p][k] = h[k] / sum; // unity DC gain
  }
}

void Resampler48::prepare(double outRate)
{
  step = 48000.0 / double(outRate);
  bypass = std::abs(step - 1.0) < 1e-9;
  // cutoff (cycles per input sample): below 24 kHz, and below the output
  // Nyquist when the engine runs slower than 48 kHz (44.1 kHz host, 1x)
  if (outRate >= 48000.0)
  {
    struct Holder
    {
      Table t;
    };
    static const auto shared = [] {
      auto h = std::make_unique<Holder>();
      design(h->t, 0.46);
      return h;
    }();
    tab = shared->t;
  }
  else
  {
    design(own, 0.46 * outRate / 48000.0);
    tab = own;
  }
  reset();
}

void Resampler48::reset()
{
  std::fill(std::begin(ring), std::end(ring), 0.0);
  t = 0.0;
  pushed = 0;
}

// ===========================================================================
// Plaits
// ===========================================================================

// MiPlaits level input -> accent (plaits Voice: compressed level). The MDM1
// drives it at control rate (amp, i.e. the velocity): it is "patched" there
// (a constant level leaves Plaits at its default accent, 0.8).
static float accentFor(double level)
{
  level = std::clamp(level, 0., 1.);
  return float(std::clamp(1.3 * level / (0.3 + level), 0., 1.));
}

void PlaitsHat::strike()
{
  // a fresh MiPlaits per hit, like a new Synth in the MDM1
  hat.Init();
  trig = true;
  pos = len = 0;
}

// Plaits itself runs in 32-bit float: the parameters are narrowed here
void PlaitsHat::set(double note, double harmonics, double timbre, double morph, double level)
{
  prm.note = float(note);
  prm.harmonics = float(std::clamp(harmonics, 0., 1.));
  prm.timbre = float(std::clamp(timbre, 0., 1.));
  prm.morph = float(std::clamp(morph, 0., 1.));
  prm.accent = accentFor(level);
}

void PlaitsHat::render()
{
  // HiHatEngine::Render, out hat: f0, tone = timbre, decay = morph, noisiness = harmonics
  hat.Render(false, trig, prm.accent, plaits::NoteToFrequency(prm.note), prm.timbre, prm.morph, prm.harmonics, t1, t2,
             out, plaits::kBlockSize);
  trig = false;
  for (size_t i = 0; i < plaits::kBlockSize; ++i) out[i] *= 0.8f; // out gain of the engine
  len = int(plaits::kBlockSize);
  pos = 0;
}

double PlaitsHat::next48()
{
  if (pos >= len) render();
  return double(out[pos++]);
}

void PlaitsModal::strike()
{
  alloc.Init(ram, sizeof(ram));
  engine.Init(&alloc);
  limiter.Init();
  trig = true;
  pos = len = 0;
}

// Plaits itself runs in 32-bit float: the parameters are narrowed here
void PlaitsModal::set(double note, double harmonics, double timbre, double morph, double level)
{
  prm.note = float(note);
  prm.harmonics = float(std::clamp(harmonics, 0., 1.));
  prm.timbre = float(std::clamp(timbre, 0., 1.));
  prm.morph = float(std::clamp(morph, 0., 1.));
  prm.accent = accentFor(level);
}

void PlaitsModal::render()
{
  prm.trigger = trig ? (plaits::TRIGGER_RISING_EDGE | plaits::TRIGGER_HIGH) : plaits::TRIGGER_LOW;
  trig = false;
  bool enveloped = true;
  engine.Render(prm, out, aux, plaits::kBlockSize, &enveloped);
  limiter.Process(1.f, out, plaits::kBlockSize); // out gain -1: limiter
  len = int(plaits::kBlockSize);
  pos = 0;
}

double PlaitsModal::next48()
{
  if (pos >= len) render();
  return double(out[pos++]);
}

// ===========================================================================
// Braids CYMBAL
// ===========================================================================

namespace
{
constexpr int32_t kHighestNote = 140 * 128;
constexpr int32_t kPitchTableStart = 128 * 128;
constexpr int32_t kOctave = 12 * 128;
inline int32_t clip16(int32_t x) { return x < -32767 ? -32767 : (x > 32767 ? 32767 : x); }
} // namespace

void BraidsCymbal::Svf::init(int m, int16_t res)
{
  lp = bp = 0;
  frequency = 33 << 7;
  resonance = res;
  dirty = true;
  mode = m;
}

void BraidsCymbal::Svf::setFrequency(int16_t fr)
{
  dirty = dirty || frequency != fr;
  frequency = fr;
}

int32_t BraidsCymbal::Svf::process(int32_t in)
{
  if (dirty)
  {
    f = stmlib::Interpolate824(braids::lut_svf_cutoff, uint32_t(frequency) << 17);
    damp = stmlib::Interpolate824(braids::lut_svf_damp, uint32_t(resonance) << 17);
    dirty = false;
  }
  const int32_t notch = in - (bp * damp >> 15);
  lp += f * bp >> 15;
  lp = clip16(lp);
  const int32_t hp = notch - lp;
  bp += f * hp >> 15;
  bp = clip16(bp);
  return mode == 1 ? bp : (mode == 2 ? hp : lp);
}

uint32_t BraidsCymbal::phaseIncrement(int16_t midiPitch)
{
  int32_t p = midiPitch;
  if (p >= kPitchTableStart) p = kPitchTableStart - 1;
  int32_t ref = p - kPitchTableStart;
  int shifts = 0;
  while (ref < 0)
  {
    ref += kOctave;
    ++shifts;
  }
  const uint32_t a = braids::lut_oscillator_increments[ref >> 4];
  const uint32_t b = braids::lut_oscillator_increments[(ref >> 4) + 1];
  uint32_t inc = a + uint32_t(int32_t(b - a) * (ref & 0xf) >> 4);
  return inc >> shifts;
}

BraidsCymbal::BraidsCymbal()
{
  // braids::SignatureWaveshaper::Init with a fixed seed (the module uses its
  // chip ID: every Braids has its own curve)
  uint32_t seed = 0x2F1D7A35u;
  const int32_t skew = int32_t(seed & 15);
  seed >>= 4;
  const int32_t sigmoidStrength = int32_t(seed & 31);
  seed >>= 5;
  int32_t bumpletsFrequency = int32_t(seed & 3) + 3;
  seed >>= 2;
  int32_t bumpletsWidth = int32_t(seed & 7) + 1;
  bumpletsWidth <<= 7;
  bumpletsWidth *= bumpletsWidth;
  for (int i = 0; i < 256; ++i)
  {
    int16_t x = int16_t((i - 128) << 8);
    const int16_t xSkew = int16_t(i * i - 32768);
    x = stmlib::Mix(x, xSkew, uint16_t(skew << 11));
    const int16_t sigmoid = int16_t(x * (8192 + (sigmoidStrength << 10)) / (8192 + (sigmoidStrength * std::abs(x) >> 5)));
    const int16_t bumplets = braids::wav_sine[(i * bumpletsFrequency) & 255];
    uint16_t bumpletGain = uint16_t(x * x / bumpletsWidth + 16);
    bumpletGain = uint16_t(32768 * 128 / (128 + bumpletGain));
    transfer[i] = stmlib::Mix(sigmoid, bumplets, bumpletGain);
  }
  transfer[256] = transfer[255];
}

void BraidsCymbal::strike()
{
  // DigitalOscillator::Init + RenderCymbal's first call
  std::fill(std::begin(phase), std::end(phase), 0u);
  rngState = 0;
  clockPhase = 0;
  svf0.init(1, 12000);
  svf1.init(2, 2000);
  decimCount = 0;
  held = 0;
}

void BraidsCymbal::set(double note, double timbre, double color, int decim, int bits, double ws)
{
  // MiBraids feeds the oscillator 24 semitones (3072) above the MIDI pitch
  // (measured against scsynth: spectra and levels identical with it)
  pitch = int16_t(std::clamp(int32_t(std::lround(note * 128.)) + 3072, 0, kHighestNote));
  param0 = int32_t(std::clamp(timbre, 0., 1.) * 32767.);
  param1 = int32_t(std::clamp(color, 0., 1.) * 32767.);
  decimation = std::clamp(decim, 1, 32);
  static const uint16_t masks[7] = {0xffff, 0xfff0, 0xff00, 0xf800, 0xf000, 0xe000, 0xc000};
  bitMask = masks[std::clamp(bits, 0, 6)];
  const double w = std::clamp(ws, 0., 1.);
  signature = uint16_t(w * w * 65535.);
}

double BraidsCymbal::next48()
{
  // RenderCymbal, one sample
  const int32_t note = (40 << 7) + (pitch >> 1);
  const uint32_t inc0 = phaseIncrement(int16_t(note));
  const uint32_t root = inc0 >> 10;
  const uint32_t inc[6] = {inc0, root * 24273 >> 4, root * 12561 >> 4, root * 18417 >> 4, root * 22452 >> 4,
                           root * 31858 >> 4};
  const uint32_t inc6 = inc0 * 24;
  svf0.setFrequency(int16_t(param0 >> 1));
  svf1.setFrequency(int16_t(param0 >> 1));

  clockPhase += inc6;
  if (clockPhase < inc6) rngState = rngState * 1664525u + 1013904223u;
  int32_t hatNoise = 0;
  for (int i = 0; i < 6; ++i)
  {
    phase[i] += inc[i];
    hatNoise += int32_t(phase[i] >> 31);
  }
  hatNoise -= 3;
  hatNoise *= 5461;
  hatNoise = clip16(svf0.process(hatNoise));
  int32_t noise = int32_t(rngState >> 16) - 32768;
  noise = clip16(svf1.process(noise >> 1));
  const int16_t sample = int16_t(hatNoise + ((noise - hatNoise) * param1 >> 15));

  // MiBraids resamp 2: decimation, bit reduction, signature waveshaper
  if (decimCount == 0) held = int16_t(uint16_t(sample) & bitMask);
  if (++decimCount >= decimation) decimCount = 0;
  int16_t y = held;
  if (signature)
  {
    const uint16_t i = uint16_t(int32_t(held) + 32768);
    const int32_t a = transfer[i >> 8], b = transfer[(i >> 8) + 1];
    const int16_t warped = int16_t(a + ((b - a) * (i & 0xff) >> 8));
    y = stmlib::Mix(held, warped, signature);
  }
  return double(y) * (1. / 32768.);
}

} // namespace hht
