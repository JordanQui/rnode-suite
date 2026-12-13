// Sounds of the factory bank, offline.
//   e340_render levels            one line per sound, tab separated (read by make_presets.py --calibrate)
//   e340_render wav DIR [FILTER]  a phrase per sound, 24 bit WAV
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "dsp/Engine.h"
#include "dsp/FactoryPresets.h"

using namespace e340;
static constexpr double kSr = 48000.;

struct Take
{
  Engine e;
  std::vector<double> l, r;
  explicit Take(const FactoryPreset& fp)
  {
    const auto v = factoryValues(fp);
    for (size_t i = 0; i < v.size(); ++i) e.setParam(int(i), double(v[i]));
    e.prepare(kSr);
  }
  void run(double seconds)
  {
    const size_t n = size_t(seconds * kSr), at = l.size();
    l.resize(at + n);
    r.resize(at + n);
    for (size_t i = 0; i < n; i += 128) e.process(l.data() + at + i, r.data() + at + i, int(std::min<size_t>(128, n - i)));
  }
  size_t pos() const { return l.size(); }
};

static double peakOf(const Take& t, size_t a, size_t b)
{
  double p = 0.;
  for (size_t i = a; i < std::min(b, t.l.size()); ++i) p = std::max({p, std::abs(t.l[i]), std::abs(t.r[i])});
  return p;
}
static double db(double x) { return 20. * std::log10(std::max(x, 1e-9)); }

// BS.1770 weighting, loudest 400 ms
static double loudest(const Take& t, size_t from, size_t to)
{
  to = std::min(to, t.l.size());
  std::vector<double> e(to - from, 0.);
  for (const auto* ch : {&t.l, &t.r})
  {
    const double b[2][3] = {{1.53512485958697, -2.69169618940638, 1.19839281085285}, {1., -2., 1.}};
    const double a[2][2] = {{-1.69065929318241, 0.73248077421585}, {-1.99004745483398, 0.99007225036621}};
    double z[2][2]{};
    for (size_t i = from; i < to; ++i)
    {
      double x = (*ch)[i];
      for (int s = 0; s < 2; ++s)
      {
        const double y = b[s][0] * x + z[s][0];
        z[s][0] = b[s][1] * x - a[s][0] * y + z[s][1];
        z[s][1] = b[s][2] * x - a[s][1] * y;
        x = y;
      }
      e[i - from] += x * x;
    }
  }
  const size_t w = size_t(0.4 * kSr);
  double s = 0., best = 0.;
  for (size_t i = 0; i < e.size(); ++i)
  {
    s += e[i];
    if (i >= w) s -= e[i - w];
    best = std::max(best, s);
  }
  return -0.691 + 10. * std::log10(best / double(w) + 1e-12);
}

static double centroid(const Take& t, size_t from, int n = 16384)
{
  std::vector<std::complex<double>> x(size_t(n), 0.);
  for (int i = 0; i < n && from + size_t(i) < t.l.size(); ++i)
    x[size_t(i)] = (t.l[from + size_t(i)] + t.r[from + size_t(i)]) * (0.5 - 0.5 * std::cos(2. * M_PI * (i + 0.5) / n));
  for (int i = 1, j = 0; i < n; ++i)
  {
    int bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) std::swap(x[size_t(i)], x[size_t(j)]);
  }
  for (int len = 2; len <= n; len <<= 1)
  {
    const auto w = std::polar(1., -2. * M_PI / len);
    for (int i = 0; i < n; i += len)
    {
      std::complex<double> k = 1.;
      for (int j = 0; j < len / 2; ++j, k *= w)
      {
        const auto u = x[size_t(i + j)], v = x[size_t(i + j + len / 2)] * k;
        x[size_t(i + j)] = u + v;
        x[size_t(i + j + len / 2)] = u - v;
      }
    }
  }
  double num = 0., den = 1e-30;
  for (int i = 1; i < n / 2; ++i) { const double p = std::norm(x[size_t(i)]); num += p * i; den += p; }
  return num / den * kSr / n;
}

// seconds until the sound is `drop` dB under its peak for good
static double fallTime(const Take& t, size_t from, double drop)
{
  const size_t w = 480;
  std::vector<double> env;
  for (size_t i = from; i + w <= t.l.size(); i += w) env.push_back(peakOf(t, i, i + w));
  const double top = *std::max_element(env.begin(), env.end()) * std::pow(10., -drop / 20.);
  for (size_t i = env.size(); i-- > 0;)
    if (env[i] > top) return double(i + 1) * 0.01;
  return 0.;
}

static void levels()
{
  std::printf("index\tname\tgroup\tpeak\tloud\tcentroid\tt20\tt40\trepeat\ttouch\twheel\twcent\tbreath\tbcent\tend\tmono\n");
  int index = 0;
  for (const auto& fp : factoryPresets())
  {
    const bool perc = !std::strcmp(fp.group, "Percussion");
    const int root = perc ? 48 : !std::strcmp(fp.group, "Bass") ? 36 : 48;
    const double hold = perc ? 0.4 : 4.;
    // eight strikes, hard and soft: peak, loudness, how much they differ
    Take t(fp);
    double lo = 1e9, hi = 0.;
    for (int i = 0; i < (perc ? 8 : 1); ++i)
    {
      const size_t a = t.pos();
      t.e.noteOn(0, root, 1.f);
      if (!perc && !std::strcmp(fp.group, "Pad")) { t.e.noteOn(0, root + 7, 1.f); t.e.noteOn(0, root + 15, 1.f); }
      t.run(hold);
      for (int n : {root, root + 7, root + 15}) t.e.noteOff(0, n);
      t.run(perc ? 0.3 : 0.1);
      const double p = peakOf(t, a, t.pos());
      lo = std::min(lo, p);
      hi = std::max(hi, p);
    }
    const double peak = db(peakOf(t, 0, t.pos())), loud = loudest(t, 0, t.pos());
    double corr = 0., e2 = 1e-20;
    for (size_t i = 0; i < t.l.size(); ++i) { const double m = 0.5 * (t.l[i] + t.r[i]); corr += m * m; e2 += 0.5 * (t.l[i] * t.l[i] + t.r[i] * t.r[i]); }
    // one strike, left alone
    Take s(fp);
    s.e.noteOn(0, root, 0.8f);
    s.run(perc ? 0.15 : 2.);
    s.e.noteOff(0, root);
    s.run(perc ? 5. : 1.);
    const double cen = centroid(s, perc ? 0 : 24000), t20 = fallTime(s, 0, 20.), t40 = fallTime(s, 0, 40.);
    double end = -1.;
    for (double x = 0.; x < 60.; x += 0.5)
    {
      if (s.e.live.voices.load() == 0) { end = x; break; }
      s.run(0.5);
    }
    auto play = [&](Take& q, int what) {
      q.e.noteOn(0, root, 0.8f);
      if (what == 1) q.e.controller(0, 1, 1.);
      if (what == 2) q.e.controller(0, 2, 1.);
      if (what == 0) q.e.channelPressure(0, 1.);
      q.run(3.);
    };
    Take a(fp), w(fp), b(fp);
    play(a, 0);
    play(w, 1);
    play(b, 2);
    const size_t two = size_t(2. * kSr);
    // touch: the sound under the finger after 2 s, against the note without it
    std::printf("%d\t%s\t%s\t%.1f\t%.1f\t%.0f\t%.2f\t%.2f\t%.1f\t%.1f\t%.1f\t%.0f\t%.1f\t%.0f\t%.1f\t%.1f\n", index++, fp.name, fp.group, peak, loud, cen, t20,
                t40, db(hi / std::max(lo, 1e-9)), loudest(a, two, a.pos()) - loudest(s, 0, two), loudest(w, 0, w.pos()), centroid(w, perc ? 0 : 48000),
                loudest(b, 0, b.pos()), centroid(b, perc ? 0 : 48000), end, 10. * std::log10(corr / e2));
    std::fflush(stdout);
  }
}

static void writeWav(const std::string& path, const Take& t)
{
  FILE* f = std::fopen(path.c_str(), "wb");
  if (f == nullptr) { std::printf("cannot write %s\n", path.c_str()); return; }
  auto u32 = [f](uint32_t v) { std::fwrite(&v, 4, 1, f); };
  auto u16 = [f](uint16_t v) { std::fwrite(&v, 2, 1, f); };
  const uint32_t bytes = uint32_t(t.l.size() * 6);
  std::fwrite("RIFF", 1, 4, f); u32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f);
  u32(16); u16(1); u16(2); u32(uint32_t(kSr)); u32(uint32_t(kSr) * 6); u16(6); u16(24);
  std::fwrite("data", 1, 4, f); u32(bytes);
  for (size_t i = 0; i < t.l.size(); ++i)
    for (double x : {t.l[i], t.r[i]})
    {
      const int32_t v = int32_t(std::lround(std::clamp(x, -1., 1.) * 8388607.));
      std::fwrite(&v, 3, 1, f);
    }
  std::fclose(f);
}

static void wavs(const std::string& dir, const std::string& filter)
{
  int index = 0;
  for (const auto& fp : factoryPresets())
  {
    const int at = ++index;
    if (!filter.empty() && std::string(fp.name).find(filter) == std::string::npos && filter != fp.group) continue;
    Take t(fp);
    if (!std::strcmp(fp.group, "Percussion"))
    {
      // strikes, then the finger leans on the last one, then wheel and breath
      int k = 0;
      for (int n : {48, 48, 43, 48, 55, 48, 36, 48}) { t.e.noteOn(0, n, k++ % 2 ? 0.55f : 1.f); t.run(0.25); t.e.noteOff(0, n); t.run(0.1); }
      t.e.noteOn(0, 43, 0.9f);
      for (int i = 0; i <= 100; ++i) { t.e.channelPressure(0, std::sin(M_PI * i / 100.)); t.run(0.02); }
      t.e.noteOff(0, 43);
      for (int cc : {1, 2})
      {
        t.e.controller(0, cc, 1.);
        for (int n : {48, 43, 48}) { t.e.noteOn(0, n, 0.9f); t.run(0.4); t.e.noteOff(0, n); t.run(0.1); }
        t.e.controller(0, cc, 0.);
      }
      t.run(1.5);
    }
    else
    {
      const bool one = !std::strcmp(fp.group, "Bass") || !std::strcmp(fp.group, "Lead");
      const int root = !std::strcmp(fp.group, "Bass") ? 36 : 48;
      for (int n : one ? std::vector<int>{0} : std::vector<int>{0, 7, 15}) t.e.noteOn(0, root + n, 0.8f);
      t.run(3.);
      for (int i = 0; i <= 100; ++i) { t.e.channelPressure(0, i / 100.); t.run(0.02); }
      for (int i = 0; i <= 100; ++i) { t.e.controller(0, 1, i / 100.); t.run(0.03); }
      for (int n : {0, 7, 15}) t.e.noteOff(0, root + n);
      t.run(3.);
    }
    char name[200];
    std::snprintf(name, sizeof(name), "%s/%03d %s.wav", dir.c_str(), at, fp.name);
    writeWav(name, t);
    std::printf("%s\n", name);
  }
}

int main(int argc, char** argv)
{
  if (argc > 1 && !std::strcmp(argv[1], "levels")) levels();
  else if (argc > 2 && !std::strcmp(argv[1], "wav")) wavs(argv[2], argc > 3 ? argv[3] : "");
  else { std::printf("e340_render levels | wav DIR [FILTER]\n"); return 1; }
  return 0;
}
