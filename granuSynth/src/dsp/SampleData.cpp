#include "SampleData.h"

#include <algorithm>

#include "Analog.h"

namespace granu
{

// one octave down: halfband low-pass, keep every second sample (centred, no
// delay so that every level lines up with level 0)
static std::vector<float> halve(const std::vector<float>& src, int64_t n, int64_t& outLen)
{
  static const std::vector<double> h = halfbandTaps(31, 8.0);
  constexpr int M = 31;
  std::vector<double> taps;
  std::vector<int> offs;
  for (int j = 0; j < 2 * M + 1; ++j)
    if (j != M && h[size_t(j)] != 0.0)
    {
      taps.push_back(h[size_t(j)]);
      offs.push_back(j - M);
    }
  outLen = (n + 1) / 2;
  std::vector<float> out(size_t(outLen + 2 * SampleData::kPad), 0.0);
  const float* x = src.data() + SampleData::kPad;
  for (int64_t i = 0; i < outLen; ++i)
  {
    const int64_t c = 2 * i;
    double y = 0.5 * (c < n ? x[c] : 0.0);
    if (c - M >= 0 && c + M < n)
      for (size_t t = 0; t < taps.size(); ++t) y += taps[t] * x[c + offs[t]];
    else
      for (size_t t = 0; t < taps.size(); ++t)
      {
        const int64_t k = c + offs[t];
        if (k >= 0 && k < n) y += taps[t] * x[k];
      }
    out[size_t(i + SampleData::kPad)] = float(y);
  }
  return out;
}

std::unique_ptr<SampleData> SampleData::build(std::vector<float> left, std::vector<float> right, int channels,
                                              double sampleRate, std::string path, std::string name)
{
  rnode::SincReader::warmUp(); // not on the audio thread
  auto s = std::make_unique<SampleData>();
  s->path = std::move(path);
  s->name = std::move(name);
  s->sampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
  s->channels = channels > 1 ? 2 : 1;
  const int64_t n = int64_t(left.size());
  s->length = n;
  s->len[0] = n;

  auto padded = [&](std::vector<float>& v) {
    std::vector<float> p(size_t(n + 2 * kPad), 0.0);
    std::copy(v.begin(), v.end(), p.begin() + kPad);
    std::vector<float>().swap(v);
    return p;
  };
  s->lv[0][0] = padded(left);
  if (s->channels > 1)
  {
    right.resize(size_t(n), 0.0);
    s->lv[0][1] = padded(right);
  }

  for (int l = 1; l < kLevels; ++l)
    for (int c = 0; c < s->channels; ++c) s->lv[l][c] = halve(s->lv[l - 1][c], s->len[l - 1], s->len[l]);

  // peak, overview (mono mix)
  double peak = 0.0;
  const float* L = s->data(0, 0);
  const float* R = s->data(0, 1);
  for (int b = 0; b < kOverview; ++b)
  {
    const int64_t a = n * b / kOverview, e = std::max(a + 1, n * (b + 1) / kOverview);
    double mn = 0.0, mx = 0.0;
    double sq = 0.0;
    int64_t cnt = 0;
    for (int64_t i = a; i < e && i < n; ++i)
    {
      peak = std::max(peak, double(std::max(std::abs(L[i]), std::abs(R[i]))));
      const double m = 0.5 * (double(L[i]) + double(R[i]));
      mn = std::min(mn, m);
      mx = std::max(mx, m);
      sq += m * m;
      ++cnt;
    }
    s->ovMin[size_t(b)] = float(mn);
    s->ovMax[size_t(b)] = float(mx);
    s->ovRms[size_t(b)] = cnt > 0 ? float(std::sqrt(sq / double(cnt))) : 0.f;
  }
  s->peak = peak;
  s->normGain = peak > 1e-5 ? std::min(0.891 / peak, 32.0) : 1.0;
  return s;
}

} // namespace granu
