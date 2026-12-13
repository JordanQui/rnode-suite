// Offline renderer: plays a development patch (dsp/Presets.h) with a note pattern and writes a
// 16-bit stereo WAV, to compare with the reference recordings in assets/.
//   evo_render <preset> <out.wav> [seconds] [note] [t0 t1 ...]
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <vector>
#include "dsp/EvolverEngine.h"
#include "dsp/Presets.h"
#include "dsp/Tuning.h"

// 16-bit stereo WAV, or 32-bit float with FLOAT=1 (measurements below -96 dB)
static void writeWav(const char* path, const std::vector<float>& L, const std::vector<float>& R, int sr)
{
  FILE* f = std::fopen(path, "wb");
  if (!f) { std::perror(path); std::exit(1); }
  const bool fl = std::getenv("FLOAT") && std::atoi(std::getenv("FLOAT")) != 0;
  const uint32_t bytes = fl ? 4 : 2;
  const uint32_t n = uint32_t(L.size()), data = n * 2 * bytes;
  auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
  auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
  std::fwrite("RIFF", 1, 4, f); u32(36 + data); std::fwrite("WAVEfmt ", 1, 8, f);
  u32(16); u16(fl ? 3 : 1); u16(2); u32(uint32_t(sr)); u32(uint32_t(sr) * 2 * bytes); u16(uint16_t(2 * bytes));
  u16(uint16_t(8 * bytes));
  std::fwrite("data", 1, 4, f); u32(data);
  if (fl)
  {
    for (uint32_t i = 0; i < n; ++i)
    {
      std::fwrite(&L[i], 4, 1, f);
      std::fwrite(&R[i], 4, 1, f);
    }
    std::fclose(f);
    return;
  }
  for (uint32_t i = 0; i < n; ++i)
    for (float v : {L[i], R[i]})
    {
      v = v > 1.f ? 1.f : (v < -1.f ? -1.f : v);
      int16_t s = int16_t(v * 32767.f);
      std::fwrite(&s, 2, 1, f);
    }
  std::fclose(f);
}

int main(int argc, char** argv)
{
  if (argc < 3) { std::fprintf(stderr, "usage: evo_render <preset> <out.wav> [seconds] [note] [times...]\n"); return 1; }
  const int sr = std::getenv("SR") ? std::atoi(std::getenv("SR")) : 44100;
  const int preset = std::atoi(argv[1]);
  const float seconds = argc > 3 ? float(std::atof(argv[3])) : 2.f;
  const int note = argc > 4 ? std::atoi(argv[4]) : 60;
  std::vector<float> times;
  std::vector<std::pair<int, float>> overrides;
  std::vector<int> chord{note};
  for (int i = 5; i < argc; ++i)
  {
    std::string a = argv[i];
    const auto eq = a.find('=');
    if (eq == std::string::npos) { times.push_back(float(std::atof(argv[i]))); continue; }
    const std::string key = a.substr(0, eq), val = a.substr(eq + 1);
    if (key == "chord")
    {
      chord.clear();
      for (size_t pos = 0; pos <= val.size();)
      {
        const auto c = val.find(',', pos);
        chord.push_back(std::atoi(val.substr(pos, c - pos).c_str()));
        if (c == std::string::npos) break;
        pos = c + 1;
      }
      continue;
    }
    const auto& defs = evo::paramDefs();
    for (size_t k = 0; k < defs.size(); ++k)
      if (defs[k].id == key) overrides.emplace_back(int(k), float(std::atof(val.c_str())));
  }
  if (times.empty()) times = {0.25f, 0.75f, 1.25f};

  evo::EvolverEngine e;
  e.prepare(sr);
  const auto& ps = evo::factoryPresets();
  for (auto [id, v] : ps[size_t(preset) % ps.size()].values) e.setParam(id, float(v));
  for (auto [id, v] : overrides) e.setParam(id, v);
  {
    evo::TuningTable table;
    const auto r = evo::buildTuning(int(e.getParam(evo::tuning)), int(e.getParam(evo::tuningRoot)), "", "", table);
    e.setTuningTable(table.data());
    std::fprintf(stderr, "tuning: %s%s\n", r.name.c_str(), r.ok ? "" : (" ERROR " + r.error).c_str());
  }
  std::fprintf(stderr, "preset: %s\n", ps[size_t(preset) % ps.size()].name);

  const int total = int(seconds * sr);
  std::vector<float> L((size_t)total), R((size_t)total);
  const float hold = std::getenv("HOLD") ? float(std::atof(std::getenv("HOLD"))) : 0.08f;
  auto envf = [](const char* k, float d) { return std::getenv(k) ? float(std::atof(std::getenv(k))) : d; };
  const float vel = envf("VEL", 0.8f), press = envf("PRESS", -1.f), pressRise = envf("PRESSRISE", 0.f);
  const float slide = envf("SLIDE", -1.f);
  // chord notes: STAGGER s between the note-ons, RELSTAGGER s earlier release
  // for each later note (play / release order tests), SLIDESTEP added to the
  // slide of each later note
  const float stagger = envf("STAGGER", 0.f), relStagger = envf("RELSTAGGER", 0.f);
  const float slideStep = envf("SLIDESTEP", 0.f);
  const float wheel = envf("MW", -1.f); // mod wheel (CC1, channel 1) for the whole render
  // AT="time:param=value[,time:param=value...]": parameter changes during the render
  std::vector<std::tuple<float, int, float>> changes;
  if (const char* at = std::getenv("AT"))
  {
    std::string spec = at;
    size_t start = 0;
    while (start < spec.size())
    {
      size_t end = spec.find(',', start);
      if (end == std::string::npos) end = spec.size();
      const std::string item = spec.substr(start, end - start);
      const size_t colon = item.find(':'), eq = item.find('=');
      if (colon != std::string::npos && eq != std::string::npos)
      {
        const std::string key = item.substr(colon + 1, eq - colon - 1);
        const auto& defs = evo::paramDefs();
        for (size_t k = 0; k < defs.size(); ++k)
          if (defs[k].id == key)
            changes.emplace_back(float(std::atof(item.substr(0, colon).c_str())), int(k),
                                 float(std::atof(item.substr(eq + 1).c_str())));
      }
      start = end + 1;
    }
  }
  if (wheel >= 0.f) e.controller(0, 1, wheel);
  // MWRAMP="t0,t1": the wheel rises from 0 to MW between t0 and t1 instead
  float mwT0 = 0.f, mwT1 = 0.f;
  if (const char* r = std::getenv("MWRAMP")) std::sscanf(r, "%f,%f", &mwT0, &mwT1);
  // ATMASTER=1: PRESS is sent on channel 1 (aftertouch of a regular keyboard)
  const bool atMaster = envf("ATMASTER", 0.f) > 0.5f;
  int pos = 0;
  while (pos < total)
  {
    const int n = std::min(64, total - pos);
    const float t0 = float(pos) / sr, t1 = float(pos + n) / sr;
    for (auto [t, id, v] : changes)
      if (t >= t0 && t < t1) e.setParam(id, v);
    for (float t : times)
    {
      for (size_t c = 0; c < chord.size(); ++c)
      {
        const float on = t + float(c) * stagger, off = t + hold - float(c) * relStagger;
        if (on >= t0 && on < t1)
        {
          // MPE controller emulation: VEL (strike), PRESS (pressure, may
          // ramp up over PRESSRISE seconds), SLIDE (CC74)
          const int ch = int(c + 1) % 16;
          e.noteOn(ch, chord[c], vel);
          if (slide >= 0.f) e.controller(ch, 74, std::clamp(slide + float(c) * slideStep, 0.f, 1.f));
        }
        if (off >= t0 && off < t1) e.noteOff(int(c + 1) % 16, chord[c]);
      }
    }
    if (press >= 0.f)
      for (float t : times)
        for (size_t c = 0; c < chord.size(); ++c)
          if (t0 >= t + float(c) * stagger && t0 < t + hold - float(c) * relStagger)
          {
            const float r = pressRise > 0.f ? std::min((t0 - t) / pressRise, 1.f) : 1.f;
            e.channelPressure(atMaster ? 0 : int(c + 1) % 16, press * r);
          }
    if (wheel >= 0.f && mwT1 > mwT0) e.controller(0, 1, wheel * std::clamp((t0 - mwT0) / (mwT1 - mwT0), 0.f, 1.f));
    e.process(L.data() + pos, R.data() + pos, n);
    pos += n;
  }
  writeWav(argv[2], L, R, sr);
  return 0;
}
