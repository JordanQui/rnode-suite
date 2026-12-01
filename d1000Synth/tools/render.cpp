// Offline renderer: plays a factory kit with a pad pattern and writes a 16-bit
// mono WAV (no JUCE), to listen to / measure the circuit model.
//   d1k_render <preset | -1 = list> <out.wav> [seconds] [param=value ...]
// env: SR (default 48000), VEL (0.9),
//      HITS="t:voice[:vel],..." (voice 0..3 = DRUM 1, DRUM 2, SNARE, CYMBAL)
//      DIRECT=v writes the direct output of voice v instead of the mix
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <string>
#include <tuple>
#include <vector>

#include "dsp/Engine.h"
#include "dsp/FactoryPresets.h"

static void writeWav(const char* path, const std::vector<float>& x, int sr)
{
  FILE* f = std::fopen(path, "wb");
  if (!f) { std::perror(path); std::exit(1); }
  const uint32_t n = uint32_t(x.size()), data = n * 2;
  auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
  auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
  std::fwrite("RIFF", 1, 4, f); u32(36 + data); std::fwrite("WAVEfmt ", 1, 8, f);
  u32(16); u16(1); u16(1); u32(uint32_t(sr)); u32(uint32_t(sr) * 2); u16(2); u16(16);
  std::fwrite("data", 1, 4, f); u32(data);
  for (float v : x)
  {
    v = v > 1.f ? 1.f : (v < -1.f ? -1.f : v);
    const int16_t s = int16_t(std::lround(v * 32767.f));
    std::fwrite(&s, 2, 1, f);
  }
  std::fclose(f);
}

int main(int argc, char** argv)
{
  const auto& ps = d1k::factoryPresets();
  if (argc < 3)
  {
    std::fprintf(stderr, "usage: d1k_render <preset> <out.wav> [seconds] [param=value...]\n");
    for (size_t i = 0; i < ps.size(); ++i) std::fprintf(stderr, "  %2zu %s\n", i, ps[i].name);
    return 1;
  }
  const int sr = std::getenv("SR") ? std::atoi(std::getenv("SR")) : 48000;
  const float vel = std::getenv("VEL") ? float(std::atof(std::getenv("VEL"))) : 0.9f;
  const int directVoice = std::getenv("DIRECT") ? std::atoi(std::getenv("DIRECT")) : -1;
  const int preset = std::atoi(argv[1]);
  const float seconds = argc > 3 ? float(std::atof(argv[3])) : 2.f;
  std::vector<std::pair<int, float>> overrides;
  for (int i = 4; i < argc; ++i)
  {
    const std::string a = argv[i];
    const auto eq = a.find('=');
    if (eq == std::string::npos) continue;
    const auto& defs = d1k::paramDefs();
    bool found = false;
    for (size_t k = 0; k < defs.size(); ++k)
      if (defs[k].id == a.substr(0, eq))
      {
        overrides.emplace_back(int(k), float(std::atof(a.substr(eq + 1).c_str())));
        found = true;
      }
    if (!found) std::fprintf(stderr, "unknown parameter %s\n", a.c_str());
  }
  std::vector<std::tuple<float, int, float>> hits; // time, voice, velocity
  if (const char* spec = std::getenv("HITS"))
  {
    std::string s = spec;
    size_t start = 0;
    while (start < s.size())
    {
      size_t end = s.find(',', start);
      if (end == std::string::npos) end = s.size();
      const std::string item = s.substr(start, end - start);
      const size_t c1 = item.find(':'), c2 = item.find(':', c1 + 1);
      const float t = float(std::atof(item.substr(0, c1).c_str()));
      const int v = std::atoi(item.substr(c1 + 1, c2 - c1 - 1).c_str());
      const float ve = c2 == std::string::npos ? vel : float(std::atof(item.substr(c2 + 1).c_str()));
      hits.emplace_back(t, v, ve);
      start = end + 1;
    }
  }
  if (hits.empty()) hits.emplace_back(0.05f, 0, vel);

  const auto t0c = std::chrono::steady_clock::now();
  d1k::Engine e;
  const double tCal = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0c).count();
  for (auto [id, v] : ps[size_t(preset) % ps.size()].values) e.setParam(id, v);
  for (auto [id, v] : overrides) e.setParam(id, v);
  e.prepare(sr);
  std::fprintf(stderr, "preset: %s, %d Hz, oversampling %s, engine built in %.0f ms\n", ps[size_t(preset) % ps.size()].name,
               sr, d1k::valueToText(d1k::paramDefs()[d1k::oversampling], e.getParam(d1k::oversampling)).c_str(),
               tCal * 1000.0);

  const int total = int(seconds * float(sr));
  std::vector<float> L(static_cast<size_t>(total)), R(static_cast<size_t>(total));
  std::vector<float> D[4];
  for (auto& d : D) d.assign(size_t(total), 0.f);
  int pos = 0;
  const auto clock0 = std::chrono::steady_clock::now();
  while (pos < total)
  {
    const int n = std::min(32, total - pos);
    const float t0 = float(pos) / float(sr), t1 = float(pos + n) / float(sr);
    for (auto [t, v, ve] : hits)
      if (t >= t0 && t < t1) e.hit(v, ve);
    float* dp[4] = {D[0].data() + pos, D[1].data() + pos, D[2].data() + pos, D[3].data() + pos};
    e.process(L.data() + pos, R.data() + pos, n, directVoice >= 0 ? dp : nullptr);
    pos += n;
  }
  const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - clock0).count();
  std::fprintf(stderr, "render: %.1f %% of one core in real time, %.2f Newton iterations / sample (preamp %.2f)\n",
               100.0 * elapsed / double(seconds), e.newtonIterations(), e.preampIterations());
  const auto& out = directVoice >= 0 ? D[std::min(directVoice, 3)] : L;
  int bad = 0;
  float pk = 0.f;
  for (float v : out)
  {
    if (!std::isfinite(v)) ++bad;
    pk = std::max(pk, std::abs(v));
  }
  if (bad) std::fprintf(stderr, "WARNING: %d non-finite samples\n", bad);
  std::fprintf(stderr, "peak %.3f (%.1f dBFS)\n", double(pk), 20.0 * std::log10(std::max(pk, 1e-9f)));
  writeWav(argv[2], out, sr);
  return 0;
}
