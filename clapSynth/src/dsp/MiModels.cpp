#include "MiModels.h"

#include <algorithm>
#include <cmath>
#include <memory>

#include "braids/resources.h"
#include "stmlib/utils/dsp.h"

namespace clp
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

void PlaitsModal::strike()
{
  voice.Init();
  harmonicsLp = 0.f;
  limiter.Init();
  trig = true;
  pos = len = 0;
}

// Plaits itself runs in 32-bit float: the parameters are narrowed here
void PlaitsModal::set(double note, double harmonics, double timbre, double morph, double level)
{
  prm.note = float(note + kTuneOffset);
  prm.harmonics = float(std::clamp(harmonics, 0., 1.));
  prm.timbre = float(std::clamp(timbre, 0., 1.));
  prm.morph = float(std::clamp(morph, 0., 1.));
  prm.accent = accentFor(level);
}

void PlaitsModal::render()
{
  // ModalEngine::Render as MiPlaits runs it
  harmonicsLp += kHarmonicsLag * (prm.harmonics - harmonicsLp);
  std::fill(std::begin(out), std::end(out), 0.f);
  std::fill(std::begin(aux), std::end(aux), 0.f);
  voice.Render(false, trig, prm.accent, plaits::NoteToFrequency(prm.note), harmonicsLp, prm.timbre, prm.morph, temp,
               out, aux, size_t(kBlock));
  trig = false;
  limiter.Process(1.f, out, size_t(kBlock)); // out gain -1: limiter
  len = kBlock;
  pos = 0;
}

double PlaitsModal::next48()
{
  if (pos >= len) render();
  return double(out[pos++]);
}

// ===========================================================================
// Braids STRUCK BELL
// ===========================================================================

namespace
{
constexpr int32_t kHighestNote = 140 * 128;
constexpr int32_t kPitchTableStart = 128 * 128;
constexpr int32_t kOctave = 12 * 128;
// digital_oscillator.cc
const int16_t kBellPartials[] = {-1284, -1283, -184, -183, 385, 1175, 1536, 2233, 2434, 2934, 3110};
const int16_t kBellAmplitudes[] = {8192, 5488, 8192, 14745, 21872, 13680, 11960, 10895, 10895, 6144, 10895};
const uint16_t kBellDecayLong[] = {65533, 65533, 65533, 65532, 65531, 65531, 65530, 65529, 65527, 65523, 65519};
const uint16_t kBellDecayShort[] = {65308, 65283, 65186, 65123, 64839, 64889, 64632, 64409, 64038, 63302, 62575};
} // namespace

uint32_t BraidsBell::phaseIncrement(int32_t midiPitch)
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

BraidsBell::BraidsBell()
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

void BraidsBell::strike()
{
  // a fresh MiBraids per hit, like a new Synth in the MDM1
  std::fill(std::begin(phase), std::end(phase), 0u);
  std::fill(std::begin(inc), std::end(inc), 0u);
  std::fill(std::begin(amplitude), std::end(amplitude), 0);
  current = 0;
  previous = 0;
  pos = kBlock;
  hit = true;
  decimCount = 0;
  held = 0;
}

void BraidsBell::set(double note, double timbre, double color, int decim, int bits, double ws)
{
  // MiBraids feeds the oscillator an octave above the MIDI pitch
  pitch = std::clamp(int32_t(std::lround(note * 128.)) + 1536, 0, int(kHighestNote));
  param0 = int32_t(std::clamp(timbre, 0., 1.) * 32767.);
  param1 = int32_t(std::clamp(color, 0., 1.) * 32767.);
  decimation = std::clamp(decim, 1, 32);
  static const uint16_t masks[7] = {0xffff, 0xfff0, 0xff00, 0xf800, 0xf000, 0xe000, 0xc000};
  bitMask = masks[std::clamp(bits, 0, 6)];
  const double w = std::clamp(ws, 0., 1.);
  signature = uint16_t(w * w * 65535.);
}

// DigitalOscillator::RenderStruckBell, one block
void BraidsBell::render()
{
  pos = 0;
  int first = current, last = std::min(current + 3, kPartials);
  current = (first + 3) % kPartials;
  if (hit)
  {
    for (int i = 0; i < kPartials; ++i)
    {
      amplitude[i] = kBellAmplitudes[i];
      phase[i] = 1u << 30;
    }
    hit = false;
    first = 0;
    last = kPartials;
  }
  for (int i = first; i < last; ++i)
  {
    const int32_t spreadP = param1 >> 7;
    inc[i] = phaseIncrement(pitch + kBellPartials[i] + ((i & 1) ? spreadP : -spreadP)) << 1;
  }
  // at the maximum the bell drones, no energy loss
  if (param0 < 32000)
    for (int i = 0; i < kPartials; ++i)
    {
      const int32_t lng = kBellDecayLong[i], shrt = kBellDecayShort[i];
      int32_t balance = (32767 - param0) >> 8;
      balance = balance * balance >> 7;
      const int32_t decay = lng - ((lng - shrt) * balance >> 7);
      amplitude[i] = amplitude[i] * decay >> 16;
    }
  for (int k = 0; k < kBlock; k += 2)
  {
    int32_t out = 0;
    for (int i = 0; i < kPartials; ++i)
    {
      phase[i] += inc[i];
      const int32_t partial = stmlib::Interpolate824(braids::wav_sine, phase[i]);
      out += partial * amplitude[i] >> 17;
    }
    out = std::clamp(out, int32_t(-32767), int32_t(32767));
    buffer[k] = int16_t((out + previous) >> 1);
    buffer[k + 1] = int16_t(out);
    previous = int16_t(out);
  }
}

double BraidsBell::next48()
{
  if (pos >= kBlock) render();
  const int16_t sample = buffer[pos++];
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

} // namespace clp
