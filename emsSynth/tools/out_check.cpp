// out_check <level dial> <decimation> <in.f64> <out.f64>
// The output channel of the engine on a column A voltage recorded by ngspice at
// 192 kHz (spice/check_out.py); writes the voltage of 'out'.
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "../src/dsp/Modules.h"

int main(int argc, char** argv)
{
  if (argc < 5) return 2;
  const double level = std::atof(argv[1]);
  const int dec = std::atoi(argv[2]);
  std::vector<double> x;
  double d = 0.0, a = 0.0, b = 0.0;
  FILE* f = std::fopen(argv[3], "rb");
  if (!f) return 1;
  while (std::fread(&d, 8, 1, f) == 1) x.push_back(d);
  std::fclose(f);
  ems::OutputChannel ch;
  ch.prepare(192000.0 / dec);
  const double rest = ems::tables::kOutColRest;
  for (int i = 0; i < 192000 / dec; ++i) ch.process(0.0, level, 5.0, rest, a, b);
  f = std::fopen(argv[4], "wb");
  if (!f) return 1;
  for (size_t i = 0; i < x.size(); i += size_t(dec))
  {
    d = ch.process(x[i], level, 5.0, rest, a, b) + ems::tables::kOutDc;
    std::fwrite(&d, 8, 1, f);
  }
  std::fclose(f);
}
