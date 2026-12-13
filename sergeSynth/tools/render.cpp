// serge_render: offline render of the real-time engine (src/dsp/Engine.h).
//   serge_render <preset.sergepreset | 0> <out.wav> [seconds] [note] [note-on times...] [id=value ...]
// Same interface as the suite's evo_render. 0 = the init program. Environment:
//   SR (48000), FLOAT (1: 32-bit float WAV), VEL (0.8), HOLD (note length, 0.4),
//   MODWHEEL / PRESS / BEND / BREATH / FOOT (0..1, bend -1..1) for the whole render, CPU (1: print the real-time factor),
//   BLOCK (host block size, 64), UNIT (serial number, 1)
#include "dsp/Engine.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace serge;

static int knobIndex(const std::string& id)
{
  int i = 0;
  for (const auto& m : rack())
    for (const auto& k : typeDef(m.type).knobs)
    {
      if (id == std::string(m.id) + k.id) return i;
      ++i;
    }
  return -1;
}
static bool setParam(Engine& e, const std::string& id, float v)
{
  if (id == "volume") e.volume = v;
  else if (id == "bendRange") e.bendRange = v;
  else if (id == "keyOctave") e.keyOctave = v;
  else if (id == "quality") e.quality = int(v);
  else if (id == "unit") return true;
  else if (const int k = knobIndex(id); k >= 0) e.knob[size_t(k)] = v;
  else return false;
  return true;
}
static std::string attr(const std::string& s, size_t from, const char* name)
{
  const std::string key = std::string(name) + "=\"";
  const size_t a = s.find(key, from) + key.size();
  return s.substr(a, s.find('"', a) - a);
}
static bool loadPreset(const std::string& path, Engine& e, Patch& patch)
{
  std::ifstream f(path);
  if (!f) return false;
  std::stringstream ss;
  ss << f.rdbuf();
  const std::string s = ss.str();
  for (size_t p = 0; (p = s.find("<Param ", p)) != std::string::npos; ++p)
    if (const auto id = attr(s, p, "id"); !setParam(e, id, float(std::atof(attr(s, p, "value").c_str())))) std::fprintf(stderr, "unknown parameter %s\n", id.c_str());
  for (size_t p = 0; (p = s.find("<Cable ", p)) != std::string::npos; ++p)
    if (!patch.add(findJack(true, attr(s, p, "from")), findJack(false, attr(s, p, "to")), float(std::atof(attr(s, p, "amount").c_str()))))
      std::fprintf(stderr, "unknown cable %s > %s\n", attr(s, p, "from").c_str(), attr(s, p, "to").c_str());
  return true;
}

static void writeWav(const char* path, const std::vector<float>& L, const std::vector<float>& R, int sr, bool fl)
{
  FILE* f = std::fopen(path, "wb");
  if (!f) return;
  const uint32_t n = uint32_t(L.size()), bps = fl ? 4 : 2, data = n * 2 * bps;
  auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
  auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
  std::fwrite("RIFF", 1, 4, f); u32(36 + data); std::fwrite("WAVEfmt ", 1, 8, f);
  u32(16); u16(fl ? 3 : 1); u16(2); u32(uint32_t(sr)); u32(uint32_t(sr) * 2 * bps); u16(uint16_t(2 * bps)); u16(uint16_t(8 * bps));
  std::fwrite("data", 1, 4, f); u32(data);
  for (uint32_t i = 0; i < n; ++i)
    for (float x : {L[i], R[i]})
    {
      if (fl) std::fwrite(&x, 4, 1, f);
      else { const int16_t v = int16_t(std::lround(clampd(double(x), -1.0, 1.0) * 32767.0)); std::fwrite(&v, 2, 1, f); }
    }
  std::fclose(f);
}

int main(int argc, char** argv)
{
  if (argc < 3) { std::fprintf(stderr, "usage: serge_render <preset|0> <out.wav> [seconds] [note] [times...] [id=value...]\n"); return 1; }
  auto envf = [](const char* k, double d) { return std::getenv(k) ? std::atof(std::getenv(k)) : d; };
#if defined(__aarch64__)
  uint64_t fpcr;
  asm volatile("mrs %0, fpcr" : "=r"(fpcr));
  asm volatile("msr fpcr, %0" : : "r"(fpcr | (1ull << 24)));     // flush to zero, as in the plug-in
#endif
  const int sr = int(envf("SR", 48000));
  const double seconds = argc > 3 ? std::atof(argv[3]) : 2.0;
  const int note = argc > 4 ? std::atoi(argv[4]) : 48;
  if (std::string(argv[1]) == "jacks")
  {
    // the rack for tools/make_presets.py
    for (int i = 0; i < numOut(); ++i) std::printf("out %s\n", jackId(true, i).c_str());
    for (int i = 0; i < numIn(); ++i) std::printf("in %s\n", jackId(false, i).c_str());
    for (const auto& m : rack())
      for (const auto& k : typeDef(m.type).knobs) std::printf("knob %s%s %g %g %g\n", m.id, k.id, double(k.lo), double(k.hi), double(k.def));
    return 0;
  }
  Engine e;
  Patch patch;
  if (std::string(argv[1]) != "0" && !loadPreset(argv[1], e, patch)) { std::fprintf(stderr, "cannot read %s\n", argv[1]); return 1; }
  std::vector<double> times;
  for (int i = 5; i < argc; ++i)
  {
    const std::string a = argv[i];
    const auto eq = a.find('=');
    if (eq == std::string::npos) { times.push_back(std::atof(argv[i])); continue; }
    if (!setParam(e, a.substr(0, eq), float(std::atof(a.c_str() + eq + 1))))
      std::fprintf(stderr, "unknown parameter %s\n", a.substr(0, eq).c_str());
  }
  if (times.empty()) times = {0.1};
  e.setPatch(patch);
  e.prepare(sr, uint64_t(envf("UNIT", 1)));
  const double hold = envf("HOLD", 0.4), vel = envf("VEL", 0.8);
  e.modWheel(float(envf("MODWHEEL", 0.0)));
  e.aftertouch(float(envf("PRESS", 0.0)));
  e.pitchBend(float(envf("BEND", 0.0)));
  e.breathCtl(float(envf("BREATH", 0.0)));
  e.footCtl(float(envf("FOOT", 0.0)));
  const int total = int(seconds * sr), blk = std::max(1, int(envf("BLOCK", 64)));
  std::vector<float> L(static_cast<size_t>(total)), R(static_cast<size_t>(total));
  struct Ev { int at; bool on; };
  std::vector<Ev> ev;
  for (double t : times) { ev.push_back({int(t * sr), true}); ev.push_back({int((t + hold) * sr), false}); }
  const auto t0 = std::chrono::steady_clock::now();
  std::sort(ev.begin(), ev.end(), [](const Ev& a, const Ev& b) { return a.at < b.at; });
  size_t next = 0;
  for (int s = 0; s < total; s += blk)
  {
    const int end = std::min(s + blk, total);
    int pos = s;
    // events at their sample, as a host splits the block
    for (; next < ev.size() && ev[next].at < end; ++next)
    {
      const int at = std::max(pos, ev[next].at);
      if (at > pos) e.process(nullptr, nullptr, L.data() + pos, R.data() + pos, at - pos);
      pos = at;
      if (ev[next].on) e.noteOn(note, float(vel)); else e.noteOff(note);
    }
    if (end > pos) e.process(nullptr, nullptr, L.data() + pos, R.data() + pos, end - pos);
  }
  const double cpu = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  if (envf("CPU", 0) > 0) std::fprintf(stderr, "render %.2f s of audio in %.3f s: %.1f%% of real time\n", seconds, cpu, 100 * cpu / seconds);
  writeWav(argv[2], L, R, sr, envf("FLOAT", 1) > 0);
  return 0;
}
