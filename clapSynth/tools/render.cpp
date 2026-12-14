// Offline renderer (no JUCE): plays hits and writes raw 32-bit float mono, to
// listen to or to compare with the reference (tools/compare.py).
//   clp_render <out.f32> [param=value ...]
// env: SR (44100), LENGTH (s, 0.5), HITS="t[:vel],..." (default one at 0)
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "dsp/Engine.h"

int main(int argc, char** argv)
{
  if (argc < 2)
  {
    std::fprintf(stderr, "usage: clp_render <out.f32> [param=value ...]\n");
    for (const auto& d : clp::paramDefs())
      std::fprintf(stderr, "  %-10s %g .. %g (%g)\n", d.id.c_str(), double(d.min), double(d.max), double(d.def));
    return 1;
  }
  auto env = [](const char* k, double d) { const char* v = std::getenv(k); return v ? std::atof(v) : d; };
  const double sr = env("SR", 44100.);
  const int n = int(env("LENGTH", 0.5) * sr);
  static clp::Engine e;
  for (int i = 2; i < argc; ++i)
  {
    const char* eq = std::strchr(argv[i], '=');
    bool known = false;
    for (size_t k = 0; eq && k < clp::paramDefs().size(); ++k)
      if (clp::paramDefs()[k].id == std::string(argv[i], size_t(eq - argv[i])))
      {
        e.setParam(int(k), std::atof(eq + 1));
        known = true;
      }
    if (!known)
    {
      std::fprintf(stderr, "unknown setting %s\n", argv[i]);
      return 1;
    }
  }
  std::vector<std::pair<int, double>> hits;
  const char* h = std::getenv("HITS");
  for (const char* s = h ? h : "0"; *s;)
  {
    char* end;
    const double t = std::strtod(s, &end);
    double v = 1.;
    if (*end == ':') v = std::strtod(end + 1, &end);
    hits.push_back({int(t * sr), v});
    if (end == s) break;
    s = *end == ',' ? end + 1 : end;
  }
  e.prepare(sr);
  std::vector<float> L(size_t(n) + 1), R(size_t(n) + 1);
  const auto t0 = std::chrono::steady_clock::now();
  size_t next = 0;
  for (int pos = 0; pos < n;)
  {
    while (next < hits.size() && hits[next].first <= pos) e.hit(hits[next++].second);
    int len = std::min(64, n - pos);
    if (next < hits.size()) len = std::min(len, hits[next].first - pos);
    e.process(&L[size_t(pos)], &R[size_t(pos)], len);
    pos += len;
  }
  const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  std::fprintf(stderr, "cpu %.2f%%\n", 100. * took * sr / n);
  FILE* f = std::fopen(argv[1], "wb");
  if (!f) return 1;
  std::fwrite(L.data(), 4, size_t(n), f);
  std::fclose(f);
  return 0;
}
