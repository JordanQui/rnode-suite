// ems_render: offline render of the real-time engine (src/dsp/Engine.h).
//   ems_render <preset.emspreset | 0> <out.wav> [seconds] [note] [note-on times...] [id=value ...]
// Same interface as the suite's evo_render. 0 = the init program. Environment:
//   SR (48000), FLOAT (1: 32-bit float WAV), VEL (0.8), HOLD (note length, 0.4),
//   MODWHEEL / PRESS / BEND / BREATH / FOOT (0..1, bend -1..1) for the whole render, IN (wav file:
//   host input for the input amplifiers, optional), CPU (1: print the real-time factor),
//   BLOCK (host block size, 64)
#include "dsp/Engine.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace ems;

static bool loadPreset(const std::string& path, Program& p)
{
  std::ifstream f(path);
  if (!f) return false;
  std::stringstream ss;
  ss << f.rdbuf();
  const std::string s = ss.str();
  size_t pos = 0;
  while ((pos = s.find("<Param id=\"", pos)) != std::string::npos)
  {
    pos += 11;
    const size_t e = s.find('"', pos);
    const std::string id = s.substr(pos, e - pos);
    const size_t v = s.find("value=\"", e) + 7;
    const size_t ve = s.find('"', v);
    p.set(id, float(std::atof(s.substr(v, ve - v).c_str())));
    pos = ve;
  }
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
      else { const int16_t v = int16_t(std::lround(clampd(x, -1.0, 1.0) * 32767.0)); std::fwrite(&v, 2, 1, f); }
    }
  std::fclose(f);
}

int main(int argc, char** argv)
{
  if (argc < 3) { std::fprintf(stderr, "usage: ems_render <preset|0> <out.wav> [seconds] [note] [times...] [id=value...]\n"); return 1; }
  auto envf = [](const char* k, double d) { return std::getenv(k) ? std::atof(std::getenv(k)) : d; };
  const int sr = int(envf("SR", 48000));
  const double seconds = argc > 3 ? std::atof(argv[3]) : 2.0;
  const int note = argc > 4 ? std::atoi(argv[4]) : 48;
  Engine e;
  if (std::string(argv[1]) != "0" && !loadPreset(argv[1], e.prog)) { std::fprintf(stderr, "cannot read %s\n", argv[1]); return 1; }
  std::vector<double> times;
  for (int i = 5; i < argc; ++i)
  {
    const std::string a = argv[i];
    const auto eq = a.find('=');
    if (eq == std::string::npos) { times.push_back(std::atof(argv[i])); continue; }
    if (!e.prog.set(a.substr(0, eq), float(std::atof(a.c_str() + eq + 1))))
      std::fprintf(stderr, "unknown parameter %s\n", a.substr(0, eq).c_str());
  }
  if (times.empty()) times = {0.1};
  e.prepare(sr, 64);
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
