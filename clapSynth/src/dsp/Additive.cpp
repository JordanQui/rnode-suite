#include "Additive.h"

#include <algorithm>
#include <cmath>

namespace clp
{
namespace
{
constexpr double kPi = 3.14159265358979323846;
constexpr double kAttack = 0.0004; // s, never stretched by Decay
constexpr int kLast = 3;

// a frame boundary computed at k samples +- rounding is k
inline double firstSample(double t) { return std::ceil(t - 1e-6); }

double tailTime(double t, double decay) { return t <= kAttack ? t : kAttack + (t - kAttack) / decay; }

double gapOf(int measured) { return double(data::kOnset[measured + 1] - data::kOnset[measured]) / data::kRate; }

// the window of the analysis (a strike starts at full level)
inline double window(double p, bool first)
{
  return first && p < data::kHop ? 1. : std::max(0., std::sin(kPi * (p + 0.5) / data::kFrame));
}
} // namespace

StrikeSource strikeSource(int i, int n)
{
  const int back = n - 1 - i; // 0 = last strike
  if (back == 0) return {kLast, false};
  return {2 - (back - 1) % 3, back > 3};
}

double strikeGap(int i, int n) { return gapOf(strikeSource(i, n).measured); }

double strikeLevel(int h, double t, double decay)
{
  if (h == kLast) t = tailTime(t, decay);
  const double ms = t * 1000.;
  const int a = data::kKnotAt[h], b = data::kKnotAt[h + 1] - 1;
  if (ms >= double(data::kKnotMs[b]))
  {
    if (h == kLast) return -50.;
    // a hand spaced wider than measured keeps falling, 2.5 dB / ms
    return double(data::kKnotLog[b]) - 0.288 * (ms - double(data::kKnotMs[b]));
  }
  int k = a;
  while (k + 1 < b && ms >= double(data::kKnotMs[k + 1])) ++k;
  const double x0 = double(data::kKnotMs[k]), x1 = double(data::kKnotMs[k + 1]);
  const double f = std::clamp((ms - x0) / (x1 - x0), 0., 1.);
  return double(data::kKnotLog[k]) + f * (double(data::kKnotLog[k + 1]) - double(data::kKnotLog[k]));
}

double colourAt(int h, double t, double f)
{
  const int rows = data::kColourAt[h + 1] - data::kColourAt[h];
  // colour c sits on frame c * kColourStep
  const double r = std::clamp(t * data::kRate / (data::kHop * data::kColourStep), 0., double(rows - 1));
  const double x = std::clamp(std::log2(std::max(f, 1.) / data::kColourLow) * data::kColoursPerOctave, 0.,
                              double(data::kColours - 1));
  const int r0 = std::min(int(r), std::max(0, rows - 2)), x0 = std::min(int(x), data::kColours - 2);
  const double fr = rows > 1 ? r - r0 : 0., fx = x - x0;
  auto at = [&](int rr, int xx) { return double(data::kColour[(data::kColourAt[h] + rr) * data::kColours + xx]); };
  auto line = [&](int rr) { return at(rr, x0) + fx * (at(rr, x0 + 1) - at(rr, x0)); };
  return rows > 1 ? line(r0) + fr * (line(r0 + 1) - line(r0)) : line(0);
}

double sineGain(int h, double t, double now, double f, const Settings& st)
{
  double g = 0.;
  const double want = h == kLast ? tailTime(now, st.decay) : t;
  if (st.tone != 1. || want != t)
    g = std::clamp(colourAt(h, want, f / st.tone) - colourAt(h, t, f), -4., 4.);
  if (st.airDb != 0.)
  {
    // from the top of the resonance, over an octave or so
    const double x = std::clamp(std::log2(std::max(f, 1.) / (1600. * st.tone)) / 1.2, 0., 1.);
    g += st.airDb * 0.1151292546 * x * x * (3. - 2. * x);
  }
  return std::exp(g);
}

// Tone and Air change the colour, not the volume: level that gives the strikes
// the energy they had (measured on the first frame of each, the loudest)
static double makeup(const Settings& st)
{
  if (st.tone == 1. && st.airDb == 0.) return 1.;
  double before = 0., after = 0.;
  for (int h = 0; h < 4; ++h)
  {
    const int at = data::kFrameAt[h] * data::kPartials;
    for (int k = 1; k < data::kPartials; ++k)
    {
      const double c = double(data::kCos[at + k]), s = double(data::kSin[at + k]), e = c * c + s * s;
      const double g = sineGain(h, 0., 0., k * data::kRate / data::kFrame, st);
      before += e;
      after += e * g * g;
    }
  }
  return std::sqrt(before / after);
}

// ===========================================================================

void Hit::start(const Settings& s, double g, double sampleRate, uint64_t seed)
{
  st = s;
  st.hands = std::clamp(st.hands, 1, kMaxHands);
  sr = sampleRate;
  gain = g * makeup(st);
  noise.seed(seed);
  const double v = st.variation;
  double t = 0.;
  for (int i = 0; i < st.hands; ++i)
  {
    source[size_t(i)] = strikeSource(i, st.hands);
    onset[size_t(i)] = t * sr;
    const bool last = i == st.hands - 1;
    strikeGain[size_t(i)] = v > 0. ? std::pow(10., (last ? 0.05 : 0.15) * v * noise.bi()) : 1.;
    if (!last) t += strikeGap(i, st.hands) * st.spacing * (v > 0. ? 1. + 0.3 * v * noise.bi() : 1.);
  }
  // the recording stops at -83 dB: so does the tail
  const double tail = double(data::kLength - data::kOnset[kLast]) / data::kRate;
  endAt = (t + kAttack + (tail - kAttack) * st.decay) * sr;
  onset[size_t(st.hands)] = endAt;
  for (auto& f : frames) f.on = false;
  pos = 0;
  cur = -1;
  fade = 1.;
  fadeStep = 0.;
  on = true;
}

void Hit::choke()
{
  if (on && fadeStep == 0.) fadeStep = 1. / (0.0015 * sr);
}

void Hit::beginStrike(int i)
{
  cur = i;
  frame = 0;
  for (auto& f : frames) f.on = false; // one VCA: the next strike cuts this one
  beginFrame(0);
}

void Hit::beginFrame(int m)
{
  frame = m + 1;
  Frame* f = &frames[0];
  for (auto& c : frames)
    if (!c.on)
    {
      f = &c;
      break;
    }
  const StrikeSource src = source[size_t(cur)];
  const int h = src.measured, have = data::kFrameAt[h + 1] - data::kFrameAt[h];
  // past the measured frames (longer tail, wider hands): frames of the strike
  // again, with other phases
  const bool beyond = m >= have;
  const int from = !beyond ? m : h == kLast ? 4 + (m - have) % (have - 8) : 1;
  const float* c = data::kCos + (data::kFrameAt[h] + from) * data::kPartials;
  const float* s = data::kSin + (data::kFrameAt[h] + from) * data::kPartials;

  f->on = true;
  f->first = m == 0;
  f->start = onset[size_t(cur)] + double(m) * data::kHop * sr / data::kRate;
  const double delta = data::kRate / data::kFrame; // Hz between two sines
  const double t = double(from) * data::kHop / data::kRate;
  const double now = double(m) * data::kHop / data::kRate;
  // first sample of the frame, between two host samples in general
  const double tau = (firstSample(f->start) - f->start) / sr;

  // the same drawing at every hit for what is not measured, a new one for
  // Variation
  const bool redraw = src.repeat || beyond;
  Rng fixed;
  fixed.seed(0xC1A9ull + uint64_t(st.hands - cur) * 977ull + uint64_t(m) * 7919ull);
  const double v = st.variation;
  // sines with scattered phases spread over the whole frame what the window had
  // gathered in its middle: level given back
  const double meanWin = m == 0 ? 0.75 : 0.5;
  const double coherent = redraw ? 0. : v > 0. ? std::sin(kPi * v) / (kPi * v) : 1.;
  const double norm = 1. / std::sqrt(coherent * coherent + (1. - coherent * coherent) * meanWin);

  int n = 0;
  for (int k = 0; k < data::kPartials; ++k)
  {
    const double hz = k * delta;
    if (hz > 0.5 * sr + 1e-6) break;
    double g = norm * sineGain(h, t, beyond ? now : t, hz, st);
    double phase = 2. * kPi * hz * tau;
    if (redraw) phase += 2. * kPi * fixed.uni();
    if (v > 0.)
    {
      phase += kPi * v * noise.bi();
      // amplitude of a noise (Rayleigh), gathered around the measured one
      const double draw = std::sqrt(-std::log(1. - noise.uni()));
      g *= std::sqrt(1. - v + v * draw * draw);
    }
    const double a = double(c[k]) * g, b = double(s[k]) * g;
    const double cp = std::cos(phase), sp = std::sin(phase);
    // a cos(x) + b sin(x) = real part of (a - i b) e^(ix)
    f->re[size_t(k)] = a * cp + b * sp;
    f->im[size_t(k)] = a * sp - b * cp;
    const double w = 2. * kPi * hz / sr;
    f->rotRe[size_t(k)] = std::cos(w);
    f->rotIm[size_t(k)] = std::sin(w);
    n = k + 1;
  }
  f->count = (n + kLanes - 1) / kLanes * kLanes;
  for (int k = n; k < f->count; ++k) f->re[size_t(k)] = f->im[size_t(k)] = f->rotRe[size_t(k)] = f->rotIm[size_t(k)] = 0.;
}

double Hit::Frame::next()
{
  double sum[kLanes]{};
  for (int k = 0; k < count; k += kLanes)
    for (int j = 0; j < kLanes; ++j)
    {
      const size_t i = size_t(k + j);
      const double r = re[i], q = im[i];
      sum[j] += r;
      re[i] = r * rotRe[i] - q * rotIm[i];
      im[i] = r * rotIm[i] + q * rotRe[i];
    }
  double y = 0.;
  for (double s : sum) y += s;
  return y;
}

void Hit::render(double* out, int n)
{
  if (!on) return;
  const double hop = data::kHop * sr / data::kRate;
  for (int i = 0; i < n; ++i, ++pos)
  {
    if (double(pos) >= firstSample(endAt))
    {
      on = false;
      break;
    }
    if (cur + 1 < st.hands && double(pos) >= firstSample(onset[size_t(cur + 1)])) beginStrike(cur + 1);
    const double start = onset[size_t(cur)];
    if (double(pos) >= firstSample(start + frame * hop)) beginFrame(frame);

    double y = 0.;
    for (auto& f : frames)
      if (f.on)
      {
        const double p = (double(pos) - f.start) * data::kRate / sr;
        if (p >= data::kFrame - 1e-6)
        {
          f.on = false;
          continue;
        }
        y += window(p, f.first) * f.next();
      }
    env = std::exp(strikeLevel(source[size_t(cur)].measured, (double(pos) - start) / sr, st.decay))
          * strikeGain[size_t(cur)] * gain * fade;
    out[i] += y * env;
    if (fadeStep > 0. && (fade -= fadeStep) <= 0.)
    {
      on = false;
      break;
    }
  }
  if (!on) env = 0.;
}

} // namespace clp
