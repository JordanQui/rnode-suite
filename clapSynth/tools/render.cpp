// Offline renderer: plays an engine at its MDM1 defaults (or a factory sound)
// with a note pattern and writes a 32-bit float stereo WAV (no JUCE), to
// listen to / measure the models against the MDM1 references.
//   clp_render <engine 0..13 | -1 = list> <out.wav> [seconds] [note] [t0 t1 ...] [param=value | sN=value ...]
//   sN=value sets slot N (0..9) in the units of the slot.
// env: PRESET=n (factory sound instead of the engine), SR (48000), VEL (1.0),
//      HOLD (key held time, 0.1 s), NOTES="t:note[:vel],..." explicit pattern
//      IDEAL=1: no analog character (tolerances, OTA, line amplifier): the MDM1
//      reference, not available in the plug-in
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

static void writeWav(const char* path, const std::vector<float>& L, const std::vector<float>& R, int sr)
{
  FILE* f = std::fopen(path, "wb");
  if (!f)
  {
    std::perror(path);
    std::exit(1);
  }
  const uint32_t n = uint32_t(L.size()), data = n * 8;
  auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
  auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
  std::fwrite("RIFF", 1, 4, f);
  u32(36 + data);
  std::fwrite("WAVEfmt ", 1, 8, f);
  u32(16);
  u16(3); // float
  u16(2);
  u32(uint32_t(sr));
  u32(uint32_t(sr) * 8);
  u16(8);
  u16(32);
  std::fwrite("data", 1, 4, f);
  u32(data);
  for (uint32_t i = 0; i < n; ++i)
  {
    std::fwrite(&L[i], 4, 1, f);
    std::fwrite(&R[i], 4, 1, f);
  }
  std::fclose(f);
}

int main(int argc, char** argv)
{
  if (argc < 3 || std::atoi(argv[1]) < 0)
  {
    std::fprintf(stderr, "usage: clp_render <engine> <out.wav> [seconds] [note] [times...] [param=value...]\n");
    for (int i = 0; i < clp::kNumEngines; ++i) std::fprintf(stderr, "  %2d %s\n", i, clp::engineSpec(i).name);
    const auto& ps = clp::factoryPresets();
    for (size_t i = 0; i < ps.size(); ++i) std::fprintf(stderr, "  PRESET=%zu %s\n", i, ps[i].name);
    return 1;
  }
  const int sr = std::getenv("SR") ? std::atoi(std::getenv("SR")) : 48000;
  const float vel = std::getenv("VEL") ? float(std::atof(std::getenv("VEL"))) : 1.f;
  const float hold = std::getenv("HOLD") ? float(std::atof(std::getenv("HOLD"))) : 0.1f;
  const int engineIndex = std::atoi(argv[1]);
  const float seconds = argc > 3 ? float(std::atof(argv[3])) : 2.f;
  const int note = argc > 4 ? std::atoi(argv[4]) : clp::kRefNote;

  clp::Engine e;
  std::string name;
  if (const char* pr = std::getenv("PRESET"))
  {
    const auto& fp = clp::factoryPresets()[size_t(std::atoi(pr)) % clp::factoryPresets().size()];
    const auto v = clp::factoryValues(fp);
    for (size_t i = 0; i < v.size(); ++i) e.setParam(int(i), v[i]);
    name = fp.name;
  }
  else
  {
    e.loadEngineDefaults(engineIndex);
    name = clp::engineSpec(engineIndex).name;
  }

  std::vector<std::tuple<float, int, float>> events; // time, note, velocity
  const auto& defs = clp::paramDefs();
  for (int i = 5; i < argc; ++i)
  {
    const std::string a = argv[i];
    const auto eq = a.find('=');
    if (eq == std::string::npos)
    {
      events.emplace_back(float(std::atof(argv[i])), note, vel);
      continue;
    }
    const std::string key = a.substr(0, eq);
    const float val = float(std::atof(a.substr(eq + 1).c_str()));
    if (key.size() > 1 && key[0] == 's' && std::isdigit(static_cast<unsigned char>(key[1])))
    {
      const int s = std::atoi(key.c_str() + 1);
      const int eng = int(std::lround(e.getParam(clp::engine)));
      if (const auto* spec = clp::slotSpec(eng, s))
        e.setParam(clp::slotParam(s), spec->pos(val));
      continue;
    }
    for (size_t k = 0; k < defs.size(); ++k)
      if (defs[k].id == key) e.setParam(int(k), val);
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
  if (events.empty()) events.emplace_back(0.001f, note, vel);

  e.setIdeal(std::getenv("IDEAL") != nullptr);
  e.prepare(sr);
  std::fprintf(stderr, "%s, %d Hz, oversampling %s\n", name.c_str(), sr,
               clp::valueToText(defs[clp::oversampling], e.getParam(clp::oversampling)).c_str());

  const int total = int(seconds * float(sr));
  std::vector<float> L(static_cast<size_t>(total)), R(static_cast<size_t>(total));
  int pos = 0;
  const auto clock0 = std::chrono::steady_clock::now();
  while (pos < total)
  {
    const int n = std::min(32, total - pos);
    const float t0 = float(pos) / float(sr), t1 = float(pos + n) / float(sr);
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
  int bad = 0;
  for (int i = 0; i < total; ++i)
    if (!std::isfinite(L[size_t(i)]) || !std::isfinite(R[size_t(i)])) ++bad;
  if (bad) std::fprintf(stderr, "WARNING: %d non-finite samples\n", bad);
  writeWav(argv[2], L, R, sr);
  return 0;
}
