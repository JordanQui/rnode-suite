// Offline render of reference percussion sounds through 259 -> 292C.
// The "Patch" table drives the modules with simple exponential control
// voltages (test signals, not a circuit model). The final renders use a full
// Voice: 281 envelopes through the modulation matrix.
//
//   ./build/boucla_render <out_dir> [quality 0|1|2] [base_rate]
#include "dsp/Cwg259.h"
#include "dsp/Lpg292C.h"
#include "dsp/Oversampling.h"
#include "dsp/Voice.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace boucla;

static void writeWav(const std::string& path, const std::vector<double>& x, int sr)
{
  FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) return;
  const uint32_t n = uint32_t(x.size()), bytes = n * 3;
  auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
  auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
  std::fwrite("RIFF", 1, 4, f);
  u32(36 + bytes);
  std::fwrite("WAVEfmt ", 1, 8, f);
  u32(16);
  u16(1);
  u16(1);
  u32(uint32_t(sr));
  u32(uint32_t(sr) * 3);
  u16(3);
  u16(24);
  std::fwrite("data", 1, 4, f);
  u32(bytes);
  for (double v : x)
  {
    const int32_t s = int32_t(std::lround(std::clamp(v, -1.0, 1.0) * 8388607.0));
    unsigned char b[3] = {uint8_t(s & 0xff), uint8_t((s >> 8) & 0xff), uint8_t((s >> 16) & 0xff)};
    std::fwrite(b, 1, 3, f);
  }
  std::fclose(f);
}

struct Patch
{
  const char* name;
  double poHz, poSweepOct, poSweepMs; // pitch drop (test CV)
  double moRatio, fm, am;
  double timbre, timbreSweep, timbreMs, symmetry, order;
  LpgMode mode;
  double strikeV, strikeMs, offset;
  bool linFm;
};

int main(int argc, char** argv)
{
  const std::string dir = argc > 1 ? argv[1] : ".";
  const int quality = argc > 2 ? std::atoi(argv[2]) : 0;
  const double base = argc > 3 ? std::atof(argv[3]) : 96000.0;
  const QualitySpec qs = qualitySpec(Quality(std::clamp(quality, 0, 2)));
  const int os = qs.oversampling;
  const double fs = base * os, dt = 1.0 / fs;

  const Patch patches[] = {
      {"kick_deep", 46, 2.0, 40, 0.5, 0.0, 0.0, 0.15, 0.5, 30, 0.0, 1.0, LpgMode::Both, 10, 4, 0.0, false},
      {"kick_folded", 52, 2.5, 25, 1.0, 0.1, 0.0, 0.45, 0.4, 60, 0.1, 1.0, LpgMode::Gate, 10, 6, 0.0, false},
      {"tom_organic", 98, 0.6, 120, 1.5, 0.15, 0.0, 0.3, 0.3, 80, 0.0, 0.7, LpgMode::Both, 10, 2, 0.0, false},
      {"metal_hat", 610, 0.0, 1, 1.4142, 0.85, 0.3, 0.8, 0.2, 20, 0.15, 1.0, LpgMode::Lowpass, 10, 1, 0.0, false},
      {"bell_inharmonic", 330, 0.0, 1, 2.7183, 0.55, 0.0, 0.5, 0.3, 300, 0.0, 1.0, LpgMode::Both, 10, 1, 0.0, true},
      {"industrial_snare", 180, 1.0, 15, 7.13, 0.9, 0.6, 0.7, 0.3, 50, 0.35, 1.0, LpgMode::Gate, 10, 3, 0.0, false},
      {"glitch_impact", 70, 3.0, 8, 13.7, 1.0, 0.8, 1.0, 0.0, 1, 0.5, 1.0, LpgMode::Gate, 10, 12, 0.0, false},
  };
  std::printf("quality %d, x%d, %.0f Hz\n", quality, os, base);
  for (const Patch& pt : patches)
  {
    Rng rng(0xB0C1A);
    Cwg259 cwg;
    cwg.setup(fs, qs, &rng);
    Lpg292C lpg;
    lpg.setup(PhotocellParams{}, &rng);
    lpg.setMode(pt.mode);
    lpg.setOffset(pt.offset);
    Decimator dec;
    dec.setup(os, qs.longDecimator);
    std::vector<double> out, blk(static_cast<size_t>(os), 0.0);
    const double len = 2.0;
    const int n = int(len * base);
    const auto t0 = std::chrono::steady_clock::now();
    // two hits: isolated, then a rapid pair to hear the vactrol memory
    const double hits[] = {0.0, 1.0, 1.09};
    Cwg259Params p;
    for (int i = 0; i < n; ++i)
    {
      const double t = i / base;
      double since = 1e9, cv = 0.0;
      for (double h : hits)
        if (t >= h) since = std::min(since, t - h);
      if (since < pt.strikeMs * 1e-3) cv = pt.strikeV;
      const double pe = std::exp(-since / (pt.poSweepMs * 1e-3));
      p.poHz = pt.poHz * std::exp2(pt.poSweepOct * pe);
      p.moHz = p.poHz * pt.moRatio;
      p.fmIndex = pt.fm;
      p.fmLinear = pt.linFm;
      p.amIndex = pt.am;
      p.timbre = std::clamp(pt.timbre + pt.timbreSweep * std::exp(-since / (pt.timbreMs * 1e-3)), 0.0, 1.0);
      p.symmetry = pt.symmetry;
      p.order = pt.order;
      cwg.control(p, 1.0 / base);
      lpg.controlStep(cv, 1.0 / base);
      for (int k = 0; k < os; ++k) blk[size_t(k)] = lpg.audioStep(cwg.step(p), dt);
      out.push_back(0.1 * dec.process(blk.data())); // 10 V -> full scale
    }
    const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    double peak = 0;
    for (double v : out) peak = std::max(peak, std::abs(v));
    const std::string path = dir + "/" + pt.name + "_q" + std::to_string(quality) + ".wav";
    writeWav(path, out, int(base));
    std::printf("%-18s peak %.3f  render %.2fx realtime  -> %s\n", pt.name, peak, len / sec, path.c_str());
  }
  // full voices: default, 281 cycle, and 266 uncertainty patch
  {
    MidiControllers mc;
    for (int variant = 0; variant < 3; ++variant)
    {
      Voice v;
      v.setup(base, Quality(quality), 0xB0C1A);
      v.defaultPatch();
      const char* name = "voice_281_default";
      if (variant == 1)
      {
        // cycling 281 C (repeating strikes) chained to D (end pulse), D on pitch
        name = "voice_281_cycle";
        v.panel.fg[2] = {0.25, 0.55, FgMode::Cycle, FgTrig::Off};
        v.panel.fg[3] = {0.0, 0.3, FgMode::Transient, FgTrig::Previous};
        v.matrix.slots[0] = {Src::Fg3, 1.0, Dst::LpgCv};
        v.matrix.slots[2] = {Src::Fg4, 0.25, Dst::PoPitch};
      }
      else if (variant == 2)
      {
        name = "voice_266_uncertainty";
        v.panel.sou.quantClock = SouClock::Frv1;
        v.panel.sou.storedClock = SouClock::Fg1;
        v.panel.sou.sampleClock = SouClock::Frv2;
        v.matrix.slots[2] = {Src::SouNoise, 0.2, Dst::LpgAudioIn};
        v.matrix.slots[3] = {Src::SouFluct1, 0.15, Dst::PoPitch};
        v.matrix.slots[4] = {Src::SouQuant1, 0.1, Dst::Timbre};
        v.matrix.slots[5] = {Src::SouStored2, 0.1, Dst::Symmetry};
        v.matrix.slots[6] = {Src::SouStored2, 1.0, Dst::SouSampleIn};
      }
      std::vector<double> out(size_t(3.0 * base), 0.0);
      const auto t0 = std::chrono::steady_clock::now();
      const int notes[] = {48, 55, 60};
      for (size_t i = 0; i < out.size(); ++i)
      {
        const double t = double(i) / base;
        for (int k = 0; k < 3; ++k)
          if (std::abs(t - 0.8 * k) < 0.5 / base) v.noteOn(notes[k], 0.8);
          else if (std::abs(t - (0.8 * k + 0.3)) < 0.5 / base) v.noteOff();
        double y = 0.0;
        v.render(mc, &y, 1);
        out[i] = 0.1 * y;
      }
      const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
      double peak = 0;
      for (double x : out) peak = std::max(peak, std::abs(x));
      const std::string path = dir + "/" + name + "_q" + std::to_string(quality) + ".wav";
      writeWav(path, out, int(base));
      std::printf("%-18s peak %.3f  render %.2fx realtime  -> %s\n", name, peak, 3.0 / sec, path.c_str());
    }
  }
  return 0;
}
