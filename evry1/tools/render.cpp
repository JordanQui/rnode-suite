// Offline renderer of EVRY-1 (no JUCE): plays one note of a synth with a fixed
// expression and writes a 32-bit float stereo WAV, to compare with the
// SuperCollider renders of the same SynthDef (tools/sc_reference.py).
//   evry_render <synth> <out.wav> [seconds] [note] [key=value ...]
// keys: amp, mod, wheel (0..1), hold (s, note off time), sr (output rate),
//       bend (semitones), any parameter id (synth params: ctrl1=0.3 ...)
// The plug-in's coloration is off unless asked: analog=0, spread=0 (centre),
// output = unity gain, so the output is the SynthDef's own signal.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "dsp/Engine.h"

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
  u16(3);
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
  if (argc < 3)
  {
    std::fprintf(stderr, "usage: evry_render <synth 0..%d> <out.wav> [seconds] [note] [key=value...]\n",
                 evry::numSynths() - 1);
    for (int i = 0; i < evry::numSynths(); ++i) std::fprintf(stderr, "  %2d %s\n", i, evry::synthSpec(i).name);
    return 1;
  }
  const int synth = std::atoi(argv[1]);
  const double seconds = argc > 3 ? std::atof(argv[3]) : 3.0;
  const int note = argc > 4 ? std::atoi(argv[4]) : 60;
  double amp = 0.7, mod = 0.3, wheel = 0.0, hold = seconds * 0.6, bend = 0.0;
  int sr = 48000;
  evry::Engine e;
  e.setParam(evry::synth, synth);
  e.setParam(evry::analog, 0);
  e.setParam(evry::spread, 0);
  e.setParam(evry::output, 10.0 / std::sqrt(2.0)); // level 1
  const auto& defs = evry::paramDefs();
  e.setParam(evry::ctrl1, evry::synthSpec(synth).ctrl1);
  e.setParam(evry::ctrl2, evry::synthSpec(synth).ctrl2);
  for (int i = 5; i < argc; ++i)
  {
    const std::string a = argv[i];
    const auto eq = a.find('=');
    if (eq == std::string::npos) continue;
    const std::string k = a.substr(0, eq);
    const double v = std::atof(a.c_str() + eq + 1);
    if (k == "amp") amp = v;
    else if (k == "mod") mod = v;
    else if (k == "wheel") wheel = v;
    else if (k == "hold") hold = v;
    else if (k == "sr") sr = int(v);
    else if (k == "sr") sr = int(v);
    else if (k == "bend") bend = v;
    else
      for (size_t d = 0; d < defs.size(); ++d)
        if (defs[d].id == k) e.setParam(int(d), v);
  }
  e.prepare(sr);
  const int ch = 2;
  // CC1 is the slide for the synths without \wheel (~makeMpeVoice): only sent
  // to the ones that have it
  if (evry::synthSpec(synth).wheel) e.controller(ch, 1, wheel);
  e.controller(ch, 74, mod);
  e.pitchBend(ch, bend / e.getParam(evry::mpeBendRange));
  e.noteOn(ch, note, amp);
  const int total = int(seconds * sr);
  std::vector<float> L(static_cast<size_t>(total)), R(static_cast<size_t>(total));
  const int holdAt = int(hold * sr);
  std::vector<evry::Real> bl(64), br(64);
  for (int pos = 0; pos < total; pos += 64)
  {
    const int n = std::min(64, total - pos);
    if (holdAt >= pos && holdAt < pos + n) e.noteOff(ch, note);
    e.process(bl.data(), br.data(), n);
    for (int i = 0; i < n; ++i)
    {
      L[size_t(pos + i)] = float(bl[size_t(i)]);
      R[size_t(pos + i)] = float(br[size_t(i)]);
    }
  }
  writeWav(argv[2], L, R, sr);
  std::fprintf(stderr, "%s: %s\n", argv[2], evry::synthSpec(synth).name);
  return 0;
}
