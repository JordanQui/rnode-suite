#include "Wavetables.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <functional>

namespace ppg
{

namespace
{
constexpr double kPi = 3.14159265358979323846;

const std::array<double, kWavePoints>& sinTab()
{
  static const std::array<double, kWavePoints> t = [] {
    std::array<double, kWavePoints> s{};
    for (int n = 0; n < kWavePoints; ++n) s[size_t(n)] = std::sin(2.0 * kPi * n / kWavePoints);
    return s;
  }();
  return t;
}

// sum of sines (harmonic h = 1..63, sine phase), amp(h)
Wave harmonics(const std::function<double(int)>& amp)
{
  const auto& s = sinTab();
  Wave w{};
  for (int h = 1; h < kWavePoints / 2; ++h)
  {
    const double a = amp(h);
    if (a == 0.0) continue;
    for (int n = 0; n < kWavePoints; ++n) w[size_t(n)] += double(a * s[size_t((h * n) & (kWavePoints - 1))]);
  }
  return w;
}

// DC removed, peak 1
Wave normalize(Wave w)
{
  double mean = 0.0;
  for (double v : w) mean += v;
  mean /= kWavePoints;
  double peak = 0.;
  for (auto& v : w)
  {
    v -= double(mean);
    peak = std::max(peak, std::abs(v));
  }
  if (peak > 1e-6)
    for (auto& v : w) v /= peak;
  return w;
}

Wave generate(const std::function<double(double)>& f) // f(phase 0..1)
{
  Wave w{};
  for (int n = 0; n < kWavePoints; ++n) w[size_t(n)] = double(f(double(n) / kWavePoints));
  return w;
}

Wave lerpWave(const Wave& a, const Wave& b, double t)
{
  Wave w{};
  for (int n = 0; n < kWavePoints; ++n) w[size_t(n)] = a[size_t(n)] + t * (b[size_t(n)] - a[size_t(n)]);
  return w;
}

// key waves at their positions, the positions in between interpolated
void fillFromKeys(RawTable& t, std::vector<std::pair<int, Wave>> keys)
{
  std::sort(keys.begin(), keys.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
  for (int p = 0; p < kScanWaves; ++p)
  {
    if (p <= keys.front().first)
    {
      t.waves[size_t(p)] = keys.front().second;
      continue;
    }
    if (p >= keys.back().first)
    {
      t.waves[size_t(p)] = keys.back().second;
      continue;
    }
    for (size_t k = 0; k + 1 < keys.size(); ++k)
      if (p >= keys[k].first && p <= keys[k + 1].first)
      {
        const int span = std::max(1, keys[k + 1].first - keys[k].first);
        t.waves[size_t(p)] = lerpWave(keys[k].second, keys[k + 1].second, double(p - keys[k].first) / double(span));
        break;
      }
  }
}

// `count` key waves evenly spread over 0..59, gen(t) with t = 0..1
void sweep(RawTable& t, int count, const std::function<Wave(double)>& gen)
{
  std::vector<std::pair<int, Wave>> keys;
  count = std::clamp(count, 1, kScanWaves);
  for (int i = 0; i < count; ++i)
  {
    const double x = count == 1 ? 0.0 : double(i) / double(count - 1);
    keys.emplace_back(int(std::lround(x * (kScanWaves - 1))), normalize(gen(x)));
  }
  fillFromKeys(t, keys);
}

double gauss(double h, double c, double w) { return std::exp(-0.5 * ((h - c) / w) * ((h - c) / w)); }

// low pass with a resonant peak at harmonic c
double resLp(double h, double c, double peak)
{
  return 1.0 / (1.0 + std::pow(h / c, 4.0)) + peak * gauss(h, c, 0.15 * c + 0.5);
}

// vowel formants (Hz) on a 100 Hz fundamental
struct Vowel
{
  double f[3];
  double g[3];
};
const Vowel kVowels[5] = {{{730, 1090, 2440}, {1.0, 0.5, 0.25}},  // A
                          {{530, 1840, 2480}, {1.0, 0.45, 0.3}},  // E
                          {{270, 2290, 3010}, {1.0, 0.3, 0.25}},  // I
                          {{570, 840, 2410}, {1.0, 0.6, 0.15}},   // O
                          {{300, 870, 2240}, {1.0, 0.35, 0.1}}};  // U

Wave vowel(const Vowel& v, double width, double tilt)
{
  return harmonics([&](int h) {
    double a = 0.0;
    for (int i = 0; i < 3; ++i) a += v.g[i] * gauss(h, v.f[i] / 100.0, width * (1.0 + 0.1 * v.f[i] / 100.0));
    return a * std::pow(double(h), -tilt) + 0.08 / h;
  });
}

uint32_t rngNext(uint32_t& s)
{
  s = s * 1664525u + 1013904223u;
  return s;
}

// triangle in phase with the sine (0, up to 1 at a quarter of the cycle)
double triangle(double p) { return p < 0.25 ? 4.0 * p : (p < 0.75 ? 2.0 - 4.0 * p : 4.0 * p - 4.0); }

const char* const kNames[kNumTables] = {
  "Resonant Sweep", "Resonant Pulse", "Pulse Width",   "Saw > Square",  "Sync Sweep",   "Harmonic Rise",
  "Odd Rise",       "Drawbars",       "Vocal",         "Choir",         "Bells",        "Glass",
  "Wavefold",       "Phase Dist",     "Bit Sine",      "Digital Noise", "Single Harm.", "Comb Saw",
  "Strings",        "Brass",          "Bass Growl",    "Hollow",        "Metallic",     "Chord Waves",
  "Spectral Tilt",  "Step Ramp",      "Formant Cross", "Pluck",         "Fifths",       "Analog Basics",
  "User (import)"};
} // namespace

const char* tableName(int index) { return kNames[std::clamp(index, 0, kNumTables - 1)]; }

void addUpperWaves(RawTable& t)
{
  t.waves[60] = generate(triangle);
  t.waves[61] = generate([](double p) { return p < 0.25 ? 1.0 : -1.0; });
  t.waves[62] = generate([](double p) { return p < 0.5 ? 1.0 : -1.0; });
  t.waves[63] = generate([](double p) { return 1.0 - 2.0 * p; });
}

Wave quantize8(const Wave& w)
{
  Wave q{};
  for (int n = 0; n < kWavePoints; ++n)
    q[size_t(n)] = double(std::clamp(std::lround(double(w[size_t(n)]) * 127.0), -128L, 127L)) / 127.;
  return q;
}

RawTable factoryTable(int index)
{
  RawTable t;
  index = std::clamp(index, 0, kNumFactoryTables - 1);
  t.name = kNames[index];
  auto naiveSaw = [] { return generate([](double p) { return 1.0 - 2.0 * p; }); };
  auto naiveSquare = [] { return generate([](double p) { return p < 0.5 ? 1.0 : -1.0; }); };
  switch (index)
  {
    case 0: // resonant low pass sweeping up a sawtooth
      sweep(t, 12, [](double x) {
        const double c = std::pow(40.0, x);
        return harmonics([c](int h) { return resLp(h, c, 3.0) / h; });
      });
      break;
    case 1: // the same on a square (odd harmonics)
      sweep(t, 10, [](double x) {
        const double c = std::pow(32.0, x);
        return harmonics([c](int h) { return ((h & 1) ? 1.0 : 0.12) * resLp(h, c, 3.5) / h; });
      });
      break;
    case 2: // naive pulse, 50 % down to 2 %
      sweep(t, 60, [](double x) {
        const double w = 0.5 - 0.48 * x;
        return generate([w](double p) { return p < w ? 1.0 : -1.0; });
      });
      break;
    case 3: // two key waves, pure PPG interpolation in between
      fillFromKeys(t, {{0, normalize(naiveSaw())}, {59, normalize(naiveSquare())}});
      break;
    case 4: // hard sync sawtooth, slave ratio 1 -> 8
      sweep(t, 60, [](double x) {
        const double r = 1.0 + 7.0 * x;
        return generate([r](double p) { return 1.0 - 2.0 * (r * p - std::floor(r * p)); });
      });
      break;
    case 5: // one more harmonic at each position
      sweep(t, 60, [](double x) {
        const int count = 1 + int(std::lround(x * 59.0));
        return harmonics([count](int h) { return h <= count ? 1.0 / h : 0.0; });
      });
      break;
    case 6:
      sweep(t, 60, [](double x) {
        const int count = 1 + int(std::lround(x * 31.0));
        return harmonics([count](int h) { return (h & 1) && h <= 2 * count - 1 ? 1.0 / h : 0.0; });
      });
      break;
    case 7: // organ registrations (16', 5 1/3', 8', 4', 2 2/3', 2', 1 3/5', 1 1/3', 1')
    {
      static const int harm[9] = {1, 3, 2, 4, 6, 8, 10, 12, 16};
      static const char* regs[8] = {"800000000", "808000000", "888000000", "888800000",
                                    "868868000", "807060504", "888888888", "800008888"};
      std::vector<std::pair<int, Wave>> keys;
      for (int i = 0; i < 8; ++i)
      {
        const char* r = regs[i];
        keys.emplace_back(int(std::lround(i * 59.0 / 7.0)), normalize(harmonics([r](int h) {
                            double a = 0.0;
                            for (int d = 0; d < 9; ++d)
                              if (harm[d] == h) a += std::pow(10.0, (double(r[d] - '0') - 8.0) * 3.0 / 20.0) * (r[d] != '0');
                            return a;
                          })));
      }
      fillFromKeys(t, keys);
      break;
    }
    case 8: // A E I O U
      sweep(t, 5, [](double x) { return vowel(kVowels[std::lround(x * 4.0)], 0.9, 0.6); });
      break;
    case 9: // softer, wider formants: U O A E
    {
      static const int order[4] = {4, 3, 0, 1};
      sweep(t, 4, [](double x) { return vowel(kVowels[order[std::lround(x * 3.0)]], 1.8, 1.0); });
      break;
    }
    case 10: // sparse partial sets
      sweep(t, 8, [](double x) {
        const int i = int(std::lround(x * 7.0));
        const int hs[5] = {1, 2 + i, 5 + 2 * i, 9 + 3 * i, 14 + 5 * i};
        const double as[5] = {1.0, 0.7, 0.55, 0.4, 0.3};
        return harmonics([&](int h) {
          double a = 0.0;
          for (int k = 0; k < 5; ++k)
            if (hs[k] == h) a += as[k];
          return a;
        });
      });
      break;
    case 11: // high sparse partials over a soft fundamental
      sweep(t, 8, [](double x) {
        const int i = int(std::lround(x * 7.0));
        const int hs[4] = {11 + 3 * i, 17 + 4 * i, 23 + 3 * i, 31 + 4 * i};
        return harmonics([&](int h) {
          double a = h == 1 ? 0.6 : 0.0;
          for (int k = 0; k < 4; ++k)
            if (std::min(hs[k], 63) == h) a += 1.0 / (1.0 + 0.4 * k);
          return a;
        });
      });
      break;
    case 12: // sine wave folder
      sweep(t, 60, [](double x) {
        const double g = 1.0 + 7.0 * x;
        return generate([g](double p) { return std::sin(g * kPi * 0.5 * std::sin(2.0 * kPi * p)); });
      });
      break;
    case 13: // phase distortion "resonance" (windowed cosine)
      sweep(t, 60, [](double x) {
        const double r = 1.0 + 15.0 * x;
        return generate([r](double p) { return (1.0 - p) * std::cos(2.0 * kPi * r * p); });
      });
      break;
    case 14: // sine with fewer and fewer levels
      sweep(t, 60, [](double x) {
        const double levels = std::max(1.0, std::round(std::pow(2.0, 6.0 - 6.0 * x)));
        return generate([levels](double p) { return std::round(std::sin(2.0 * kPi * p) * levels) / levels; });
      });
      break;
    case 15: // seeded noise, smooth -> raw
    {
      uint32_t seed = 0x1234567u;
      sweep(t, 12, [&seed](double x) {
        Wave w{};
        for (auto& v : w) v = double(int32_t(rngNext(seed))) * 4.6566129e-10;
        const int passes = int(std::lround((1.0 - x) * 12.0));
        for (int k = 0; k < passes; ++k)
        {
          Wave s{};
          for (int n = 0; n < kWavePoints; ++n)
            s[size_t(n)] = 0.25 * w[size_t((n + kWavePoints - 1) & 127)] + 0.5 * w[size_t(n)]
                           + 0.25 * w[size_t((n + 1) & 127)];
          w = s;
        }
        return w;
      });
      break;
    }
    case 16: // one pure harmonic per position: 1 .. 60
      sweep(t, 60, [](double x) {
        const int k = 1 + int(std::lround(x * 59.0));
        return harmonics([k](int h) { return h == k ? 1.0 : 0.0; });
      });
      break;
    case 17: // sawtooth through a comb
      sweep(t, 30, [](double x) {
        const double tau = 0.25 * x;
        return harmonics([tau](int h) { return (0.5 + 0.5 * std::cos(2.0 * kPi * h * tau)) / h; });
      });
      break;
    case 18: // bright saw with body resonances
      sweep(t, 8, [](double x) {
        const double c = 8.0 + 50.0 * x;
        return harmonics([c, x](int h) {
          const double body = 0.6 + 0.5 * gauss(h, 3.0 + x, 1.0) + 0.4 * gauss(h, 9.0 + 2.0 * x, 2.0)
                              + 0.3 * gauss(h, 18.0 + 4.0 * x, 3.0);
          return body / (h * (1.0 + std::pow(h / c, 3.0)));
        });
      });
      break;
    case 19: // dark -> bright, like a brass note opening
      sweep(t, 60, [](double x) {
        const double p = 2.6 - 1.9 * x;
        return harmonics([p](int h) { return std::pow(double(h), -p); });
      });
      break;
    case 20: // strong fundamental, formant walking up
      sweep(t, 10, [](double x) {
        const double c = 2.0 + 10.0 * x;
        return harmonics([c](int h) { return h == 1 ? 1.0 : (0.35 + 2.0 * gauss(h, c, 1.2)) / h; });
      });
      break;
    case 21: // odd harmonics with gaps
      sweep(t, 8, [](double x) {
        const double d = 0.05 + 0.2 * x;
        return harmonics([d](int h) { return (h & 1) ? std::abs(std::sin(kPi * h * d)) / h + 0.02 : 0.0; });
      });
      break;
    case 22: // ring modulation of two harmonics over a soft fundamental
      sweep(t, 16, [](double x) {
        const double a = std::round(5.0 + 25.0 * x), b = std::round(2.0 + 7.0 * x);
        return generate([a, b](double p) {
          return std::sin(2.0 * kPi * a * p) * std::sin(2.0 * kPi * b * p) + 0.4 * std::sin(2.0 * kPi * p);
        });
      });
      break;
    case 23: // chords inside one wave (harmonics in just ratios)
    {
      static const std::vector<std::vector<int>> chords = {{2, 3, 4},      {4, 5, 6},      {10, 12, 15}, {6, 8, 9},
                                                           {8, 10, 12, 15}, {10, 12, 15, 18}, {4, 5, 6, 9}, {5, 6, 7}};
      sweep(t, 8, [](double x) {
        const auto& c = chords[size_t(std::lround(x * 7.0))];
        return harmonics([&c](int h) {
          double a = h == 1 ? 0.3 : 0.0;
          for (int k : c)
            if (k == h) a += 1.0;
          return a;
        });
      });
      break;
    }
    case 24: // near sine -> sawtooth
      sweep(t, 60, [](double x) {
        const double p = 1.0 + 5.0 * (1.0 - x);
        return harmonics([p](int h) { return std::pow(double(h), -p); });
      });
      break;
    case 25: // sawtooth with fewer steps
      sweep(t, 60, [](double x) {
        const double steps = std::max(2.0, std::round(64.0 * std::pow(2.0 / 64.0, x)));
        return generate([steps](double p) { return 1.0 - 2.0 * std::floor(p * steps) / (steps - 1.0); });
      });
      break;
    case 26: // two formants crossing
      sweep(t, 12, [](double x) {
        const double c1 = 2.0 + 30.0 * x, c2 = 32.0 - 28.0 * x;
        return harmonics([c1, c2](int h) {
          return (gauss(h, c1, 1.5) + 0.8 * gauss(h, c2, 2.0) + 0.1) / std::sqrt(double(h));
        });
      });
      break;
    case 27: // string pluck: bright -> sine (for env 1 > waves)
      sweep(t, 60, [](double x) {
        return harmonics([x](int h) { return std::exp(-(h - 1) * 1.5 * x) * std::abs(std::sin(kPi * h * 0.13)) / h; });
      });
      break;
    case 28: // fifths and octaves stacking up
    {
      static const std::vector<std::vector<int>> stacks = {
        {1}, {1, 3}, {1, 2, 3}, {1, 2, 3, 6}, {1, 3, 9}, {1, 2, 3, 4, 6, 9}, {1, 3, 9, 27}, {2, 3, 4, 6, 9, 12, 18, 27}};
      sweep(t, 8, [](double x) {
        const auto& s = stacks[size_t(std::lround(x * 7.0))];
        return harmonics([&s](int h) {
          for (int k : s)
            if (k == h) return 1.0 / std::sqrt(double(h));
          return 0.0;
        });
      });
      break;
    }
    case 29: // sine, triangle, saw, square, pulse
    {
      std::vector<std::pair<int, Wave>> keys;
      keys.emplace_back(0, harmonics([](int h) { return h == 1 ? 1.0 : 0.0; }));
      keys.emplace_back(15, generate(triangle));
      keys.emplace_back(30, normalize(naiveSaw()));
      keys.emplace_back(44, normalize(naiveSquare()));
      keys.emplace_back(59, normalize(generate([](double p) { return p < 0.2 ? 1.0 : -1.0; })));
      fillFromKeys(t, keys);
      break;
    }
    default: break;
  }
  addUpperWaves(t);
  return t;
}

// ---------------------------------------------------------------------------
// User table from audio

bool tableFromAudio(const double* x, size_t n, const std::string& name, RawTable& out, std::string& error)
{
  if (x == nullptr || n < 16)
  {
    error = "file too short";
    return false;
  }
  size_t len = 0;
  for (size_t L : {size_t(2048), size_t(1024), size_t(512), size_t(256), size_t(128)})
    if (n % L == 0)
    {
      len = L;
      break;
    }
  if (len == 0) len = n <= 4096 ? n : 2048; // one cycle, or 2048 sample frames (rest dropped)
  const size_t frames = std::min<size_t>(256, n / len);

  // each cycle -> harmonics 1..63 (DFT) -> 128 points
  std::vector<Wave> cycles;
  cycles.reserve(frames);
  for (size_t f = 0; f < frames; ++f)
  {
    const double* c = x + f * len;
    std::array<std::complex<double>, kWavePoints / 2> X{};
    for (int h = 1; h < kWavePoints / 2; ++h)
    {
      if (size_t(h) * 2 >= len) break;
      std::complex<double> acc{};
      const double w = 2.0 * kPi * h / double(len);
      for (size_t i = 0; i < len; ++i) acc += double(c[i]) * std::polar(1.0, -w * double(i));
      X[size_t(h)] = acc * (2.0 / double(len));
    }
    Wave wv{};
    for (int k = 0; k < kWavePoints; ++k)
    {
      double v = 0.0;
      for (int h = 1; h < kWavePoints / 2; ++h)
        v += std::real(X[size_t(h)] * std::polar(1.0, 2.0 * kPi * h * k / kWavePoints));
      wv[size_t(k)] = double(v);
    }
    double peak = 0.;
    for (double v : wv) peak = std::max(peak, std::abs(v));
    if (peak > 1e-4) wv = normalize(wv);
    cycles.push_back(wv);
  }
  if (cycles.empty())
  {
    error = "no cycle found";
    return false;
  }

  out = RawTable{};
  out.name = name;
  const size_t F = cycles.size();
  if (F > size_t(kScanWaves))
    for (int p = 0; p < kScanWaves; ++p)
      out.waves[size_t(p)] = cycles[size_t(std::lround(double(p) * double(F - 1) / double(kScanWaves - 1)))];
  else
  {
    std::vector<std::pair<int, Wave>> keys;
    for (size_t i = 0; i < F; ++i)
      keys.emplace_back(F == 1 ? 0 : int(std::lround(double(i) * (kScanWaves - 1) / double(F - 1))), cycles[i]);
    fillFromKeys(out, keys);
  }
  addUpperWaves(out);
  return true;
}

// ---------------------------------------------------------------------------
// Band limited bank

namespace
{
// in-place radix 2 inverse FFT (no scaling): y[m] = sum_k Y[k] e^{+i 2 pi k m / N}
void inverseFft(std::vector<std::complex<double>>& a, const std::vector<std::complex<double>>& tw)
{
  const size_t N = a.size();
  for (size_t i = 1, j = 0; i < N; ++i)
  {
    size_t bit = N >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) std::swap(a[i], a[j]);
  }
  for (size_t len = 2; len <= N; len <<= 1)
  {
    const size_t step = N / len;
    for (size_t i = 0; i < N; i += len)
      for (size_t k = 0; k < len / 2; ++k)
      {
        const auto u = a[i + k];
        const auto v = a[i + k + len / 2] * tw[k * step];
        a[i + k] = u + v;
        a[i + k + len / 2] = u - v;
      }
  }
}

std::array<std::complex<double>, kWavePoints> dft128(const Wave& w)
{
  std::array<std::complex<double>, kWavePoints> X{};
  for (int k = 0; k < kWavePoints; ++k)
  {
    std::complex<double> acc{};
    for (int n = 0; n < kWavePoints; ++n)
      acc += double(w[size_t(n)]) * std::polar(1.0, -2.0 * kPi * double((k * n) & (kWavePoints - 1)) / kWavePoints);
    X[size_t(k)] = acc;
  }
  return X;
}
} // namespace

std::unique_ptr<WaveBank> buildBank(const RawTable& t)
{
  auto bank = std::make_unique<WaveBank>();
  bank->name = t.name;
  bank->data.assign(size_t(kNumDacModes) * kWavesPerTable * kMipLevels * (kTableLen + 1), 0.);
  std::vector<std::complex<double>> tw(kTableLen / 2), buf(kTableLen);
  for (int k = 0; k < kTableLen / 2; ++k) tw[size_t(k)] = std::polar(1.0, 2.0 * kPi * k / kTableLen);

  for (int w = 0; w < kWavesPerTable; ++w)
  {
    const Wave q = quantize8(t.waves[size_t(w)]);
    bank->shown[size_t(w)] = q;
    const auto Xq = dft128(q);
    const auto Xc = dft128(t.waves[size_t(w)]);
    for (int dac = 0; dac < kNumDacModes; ++dac)
      for (int level = 0; level < kMipLevels; ++level)
      {
        const int hmax = dac == 0 ? (512 >> level) : std::min(512 >> level, kWavePoints / 2 - 1);
        std::fill(buf.begin(), buf.end(), std::complex<double>{});
        for (int k = 1; k <= hmax; ++k)
        {
          std::complex<double> c;
          if (dac == 0)
          {
            // zero order hold of 128 steps per cycle: images + sinc droop
            const double x = double(k) / kWavePoints;
            c = Xq[size_t(k & (kWavePoints - 1))] / double(kWavePoints) * (std::sin(kPi * x) / (kPi * x));
          }
          else
            c = Xc[size_t(k)] / double(kWavePoints);
          buf[size_t(k)] = c;
          buf[size_t(kTableLen - k)] = std::conj(c);
        }
        inverseFft(buf, tw);
        double* dst = bank->data.data()
                     + ((size_t(dac) * kWavesPerTable + size_t(w)) * kMipLevels + size_t(level)) * (kTableLen + 1);
        for (int i = 0; i < kTableLen; ++i) dst[i] = double(buf[size_t(i)].real());
        dst[kTableLen] = dst[0];
      }
  }
  return bank;
}

} // namespace ppg
