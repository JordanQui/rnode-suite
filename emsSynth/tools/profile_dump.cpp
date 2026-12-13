// ems_profile_dump: the component draws of one instrument (Profile.h).
//   ems_profile_dump <profile 0..2> <seed> [part:kind ...]
// Prints the alignment trims, the oscillator law deviations (cents at the
// sensitivity dials), the filter frequency deviation and Response shift, the
// envelope parts, then "name scale" for every part given on the command line
// (kind: R M C E T P), for tools/profile_check.py (full ngspice draws).
#include "dsp/Engine.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

int main(int argc, char** argv)
{
  if (argc < 3) { std::fprintf(stderr, "usage: ems_profile_dump <profile> <seed> [part:kind ...]\n"); return 1; }
  ems::Engine e;
  e.prog.set("profile", float(std::atoi(argv[1])));
  e.prog.set("seed", float(std::atoi(argv[2])));
  e.prepare(48000.0, 256);
  std::printf("trims");
  for (int i = 0; i < 4; ++i) std::printf(" %.5f", e.trim(i));
  std::printf(" scale %.1f %.2f gate %.6f ladder %.4f\n", e.scaleTrim(0), e.scaleTrim(1), e.gateDivider(), e.ladderImbalance());
  for (int i = 0; i < 3; ++i)
  {
    std::printf("osc%d", i + 1);
    for (int k = 0; k < ems::tables::kSensOscN; ++k) std::printf(" %.3f", 1200.0 * e.oscDeviation(i)[k]);
    std::printf("\n");
  }
  const auto& f = e.filterParams();
  std::printf("fltcents");
  for (double v : f.devOct) std::printf(" %.3f", 1200.0 * v);
  std::printf("\nfltresp");
  for (double v : f.respShift) std::printf(" %.4f", v);
  const auto& p = e.envParams();
  std::printf("\nenv C46 %.4g C48 %.4g VR7 %.4g VR9 %.4g VR10 %.4g R143 %.4g\n", p.C46, p.C48, p.VR7, p.VR9, p.VR10, p.R143);
  for (int i = 3; i < argc; ++i)
  {
    char name[64];
    std::snprintf(name, sizeof(name), "%s", argv[i]);
    char* c = std::strchr(name, ':');
    if (!c) continue;
    *c = 0;
    const char k = c[1];
    const ems::Tol t = k == 'P' ? ems::Tol::Pot : ems::Profile::tolOf(k);
    std::printf("part %s %.9f\n", name, e.components().scale(name, t));
  }
  return 0;
}
