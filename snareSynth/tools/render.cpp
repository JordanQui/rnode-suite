// Offline renderer: plays a factory sound with a hit pattern and writes a
// 16-bit stereo WAV (no JUCE), to listen to / measure the model.
//   snr_render <preset index | -1 = list> <out.wav> [seconds] [note] [t0 t1 ...] [param=value ...]
// env: SR (default 48000), VEL (1.0), HOLD (key held time, 0.1 s),
//      NOTES="t:note[:vel],..." explicit pattern (overrides times),
//      TOUCH="t:value,..." channel aftertouch, WHEEL="t:value,..." mod wheel
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <tuple>
#include <vector>

#include "dsp/Engine.h"
#include "dsp/FactoryPresets.h"

static void writeWav(const char* path, const std::vector<snr::real>& L, const std::vector<snr::real>& R, int sr)
{
  FILE* f = std::fopen(path, "wb");
  if (!f)
  {
    std::perror(path);
    std::exit(1);
  }
  const uint32_t n = uint32_t(L.size()), data = n * 4;
  auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
  auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
  std::fwrite("RIFF", 1, 4, f);
  u32(36 + data);
  std::fwrite("WAVEfmt ", 1, 8, f);
  u32(16);
  u16(1);
  u16(2);
  u32(uint32_t(sr));
  u32(uint32_t(sr) * 4);
  u16(4);
  u16(16);
  std::fwrite("data", 1, 4, f);
  u32(data);
  for (uint32_t i = 0; i < n; ++i)
    for (snr::real v : {L[i], R[i]})
    {
      v = v > 1.0 ? 1.0 : (v < -1.0 ? -1.0 : v);
      const int16_t s = int16_t(std::lround(v * 32767.0));
      std::fwrite(&s, 2, 1, f);
    }
  std::fclose(f);
}

// "t:v,t:v" -> pairs
static std::vector<std::pair<float, float>> pairs(const char* env)
{
  std::vector<std::pair<float, float>> out;
  if (env == nullptr) return out;
  std::string s = env;
  size_t start = 0;
  while (start < s.size())
  {
    size_t end = s.find(',', start);
    if (end == std::string::npos) end = s.size();
    const std::string item = s.substr(start, end - start);
    const size_t c = item.find(':');
    if (c != std::string::npos)
      out.emplace_back(float(std::atof(item.substr(0, c).c_str())), float(std::atof(item.substr(c + 1).c_str())));
    start = end + 1;
  }
  return out;
}

int main(int argc, char** argv)
{
  const auto& ps = snr::factoryPresets();
  if (argc < 3)
  {
    std::fprintf(stderr, "usage: snr_render <preset> <out.wav> [seconds] [note] [times...] [param=value...]\n");
    for (size_t i = 0; i < ps.size(); ++i) std::fprintf(stderr, "  %2zu %s\n", i, ps[i].name);
    return 1;
  }
  const int sr = std::getenv("SR") ? std::atoi(std::getenv("SR")) : 48000;
  const float vel = std::getenv("VEL") ? float(std::atof(std::getenv("VEL"))) : 1.f;
  const float hold = std::getenv("HOLD") ? float(std::atof(std::getenv("HOLD"))) : 0.1f;
  const int preset = std::atoi(argv[1]);
  const float seconds = argc > 3 ? float(std::atof(argv[3])) : 1.5f;
  const int note = argc > 4 ? std::atoi(argv[4]) : 60;
  std::vector<std::tuple<float, int, float>> events; // time, note, velocity
  std::vector<std::pair<int, float>> overrides;
  for (int i = 5; i < argc; ++i)
  {
    const std::string a = argv[i];
    const auto eq = a.find('=');
    if (eq == std::string::npos)
    {
      events.emplace_back(float(std::atof(argv[i])), note, vel);
      continue;
    }
    const auto& defs = snr::paramDefs();
    bool found = false;
    for (size_t k = 0; k < defs.size(); ++k)
      if (defs[k].id == a.substr(0, eq))
      {
        overrides.emplace_back(int(k), float(std::atof(a.substr(eq + 1).c_str())));
        found = true;
      }
    if (!found) std::fprintf(stderr, "unknown parameter: %s\n", a.c_str());
  }
  if (const char* spec = std::getenv("NOTES"))
  {
    events.clear();
    std::string s = spec;
    size_t start = 0;
    while (start < s.size())
    {
      size_t end = s.find(',', start);
      if (end == std::string::npos) end = s.size();
      const std::string item = s.substr(start, end - start);
      const size_t c1 = item.find(':'), c2 = item.find(':', c1 + 1);
      const float t = float(std::atof(item.substr(0, c1).c_str()));
      const int nn = std::atoi(item.substr(c1 + 1, c2 - c1 - 1).c_str());
      const float v = c2 == std::string::npos ? vel : float(std::atof(item.substr(c2 + 1).c_str()));
      events.emplace_back(t, nn, v);
      start = end + 1;
    }
  }
  if (events.empty()) events.emplace_back(0.05f, note, vel);
  const auto touches = pairs(std::getenv("TOUCH"));
  const auto wheels = pairs(std::getenv("WHEEL"));

  snr::Engine e;
  const auto& pr = ps[size_t(std::max(0, preset)) % ps.size()];
  for (auto [id, v] : pr.values) e.setParam(id, v);
  for (auto [id, v] : overrides) e.setParam(id, v);
  e.prepare(sr);
  std::fprintf(stderr, "preset: %s, %d Hz, oversampling %s\n", pr.name, sr,
               snr::valueToText(snr::paramDefs()[snr::oversampling], e.getParam(snr::oversampling)).c_str());

  const int total = int(seconds * float(sr));
  std::vector<snr::real> L(static_cast<size_t>(total)), R(static_cast<size_t>(total));
  int pos = 0;
  const auto clock0 = std::chrono::steady_clock::now();
  while (pos < total)
  {
    const int n = std::min(32, total - pos);
    const float t0 = float(pos) / float(sr), t1 = float(pos + n) / float(sr);
    for (auto [t, v] : touches)
      if (t >= t0 && t < t1) e.channelPressure(v);
    for (auto [t, v] : wheels)
      if (t >= t0 && t < t1) e.controller(1, v);
    for (auto [t, nn, v] : events)
    {
      if (t >= t0 && t < t1) e.noteOn(nn, v);
      if (t + hold >= t0 && t + hold < t1) e.noteOff(nn);
    }
    e.process(L.data() + pos, R.data() + pos, n);
    pos += n;
  }
  const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - clock0).count();
  std::fprintf(stderr, "render: %.2f %% of one core in real time\n", 100.0 * elapsed / double(seconds));
  int bad = 0, first = -1;
  snr::real peak = 0.0;
  for (int i = 0; i < total; ++i)
  {
    if (!std::isfinite(L[size_t(i)]) || !std::isfinite(R[size_t(i)]))
    {
      if (first < 0) first = i;
      ++bad;
    }
    peak = std::max(peak, std::max(std::abs(L[size_t(i)]), std::abs(R[size_t(i)])));
  }
  std::fprintf(stderr, "peak %.3f (%.1f dBFS)\n", double(peak), 20.0 * std::log10(double(peak) + 1e-9));
  if (bad) std::fprintf(stderr, "WARNING: %d non-finite samples, first at %.4f s\n", bad, double(first) / sr);
  writeWav(argv[2], L, R, sr);
  return 0;
}
