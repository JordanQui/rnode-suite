// Runs the real-time envelope (src/dsp/Envelope.h) on one scenario and prints
// "t trap sw g45 int" every 0.1 ms (tools/env_check.py compares with ngspice).
//   env_sim attack on decay off btnStart btnLen secs colL [fs] [key=value]
#include "dsp/Envelope.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
using namespace ems;
int main(int argc, char** argv)
{
  if (argc < 9) return 1;
  const double a = atof(argv[1]), on = atof(argv[2]), dec = atof(argv[3]), off = atof(argv[4]);
  const double b0 = atof(argv[5]), bl = atof(argv[6]), secs = atof(argv[7]), colL = atof(argv[8]);
  const double fs = argc > 9 ? atof(argv[9]) : 96000.0;
  Envelope e;
  for (int i = 10; i < argc; ++i)
  {
    const char* eq = strchr(argv[i], '=');
    if (!eq) continue;
    std::string k(argv[i], size_t(eq - argv[i]));
    if (k == "iLeak") e.p.iLeak = atof(eq + 1);
    else if (k == "vbe") e.p.vbe = atof(eq + 1);
    else if (k == "pr12") e.p.pr12 = atof(eq + 1);
  }
  e.prepare(fs);
  const long n = long(secs * fs), every = long(fs * 1e-4);
  for (long i = 0; i < n; ++i)
  {
    const double t = i / fs;
    const bool btn = bl > 0 && t >= b0 && t < b0 + bl;
    double trap, sig;
    e.process(a, on, dec, off, colL, 0.0, btn, trap, sig);
    if (i % every == 0) printf("%.5f %.5f %d %.5f %.5f\n", t, trap, e.switchOn() ? 1 : 0, e.timer(), e.integrator());
  }
}
