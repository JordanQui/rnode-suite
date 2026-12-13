// Analog profiles (docs/03, "Profils"): one instrument = one set of component
// values drawn from a seed. Only passive parts are drawn (resistors,
// capacitors, pots, patch pins); transistors keep their model cards.
//
//  - Factory      nominal values (the netlists, as the extraction scripts).
//  - Vintage      every part drawn inside its tolerance class (H-PROF1/2), then
//                 the factory alignment of the service manual is applied with
//                 the trims (oscillator frequency trims, PR6) and the
//                 electrolytic / tantalum capacitors age inside the endurance
//                 band of their datasheets (H-PROF3). No resistor ageing (no
//                 source quantifies carbon-film drift over decades).
//  - Experimental the same draws with 3 x the tolerance bands (a design choice,
//                 not a claim about real parts), no alignment (trims at mid).
// The draw of a part depends only on (seed, part name): the Experimental
// instrument of a seed is its Vintage instrument with the deviations spread,
// and adding a part to the list does not change the others.
//
// The effect of a part on the oscillator laws and on the filter resonance
// comes from the ngspice sensitivities (tables/SensTables.h, first order in
// ln(value)); modules whose real-time models hold the components (envelope,
// noise colour and output tone networks, coupling capacitors, matrix pins and
// level pots) take the drawn values directly.
#pragma once

#include "Common.h"
#include "tables/SensTables.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

namespace ems
{

enum class Tol : uint8_t
{
  R5,      // fixed resistors (carbon film 5 %, H-PROF1)
  R2,      // 2 % parts: R176 / R209 metal oxide, red pins (Hinton)
  Film,    // film / ceramic capacitors, +-10 % (H-PROF2)
  Elec,    // aluminium electrolytics, -20 / +50 % (docs/02)
  Tant,    // tantalum, +-20 % (H-PROF2)
  Pot      // carbon pots, total track +-20 % (docs/02)
};

class Profile
{
public:
  enum { Factory = 0, Vintage = 1, Experimental = 2 };

  void set(int profile, uint64_t seed)
  {
    prof = profile < 0 || profile > 2 ? 0 : profile;
    sd = seed;
  }
  int profile() const { return prof; }
  bool aligned() const { return prof == Vintage; }

  // value multiplier of a part (1 in Factory)
  double scale(const char* part, Tol t) const
  {
    if (prof == Factory) return 1.0;
    double lo, hi;
    band(t, lo, hi);
    const double k = prof == Experimental ? 3.0 : 1.0;
    lo = std::max(-0.75, k * lo);
    hi *= k;
    const double u = uniform(part, 0x51ull);
    double s = 1.0 + lo + u * (hi - lo);
    if (prof == Vintage && (t == Tol::Elec || t == Tol::Tant))
      s *= 1.0 + 0.2 * (2.0 * uniform(part, 0xA6ull) - 1.0);   // ageing, endurance band +-20 % (H-PROF3)
    return s;
  }
  // a part of another instance of the same circuit (Synthi 100 complement,
  // docs/05): its own draw, name + suffix ("R180/2")
  double scale(const char* part, Tol t, const char* suffix) const
  {
    if (!suffix || !*suffix) return scale(part, t);
    char b[40];
    std::snprintf(b, sizeof(b), "%s%s", part, suffix);
    return scale(b, t);
  }
  static Tol tolOf(char kind)
  {
    switch (kind)
    {
    case 'M': return Tol::R2;
    case 'C': return Tol::Film;
    case 'E': return Tol::Elec;
    case 'T': return Tol::Tant;
    default: return Tol::R5;
    }
  }

  // deviation of a tabulated law (log2 f or damping), first order in the
  // drawn ln(value) of every listed part: out[i] = sum_p S_p[i0 + i] ln(scale_p)
  // skipElec / skip: parts the engine applies to the model directly instead
  void deviation(const tables::SensPart* parts, int nParts, int i0, int n, double* out, bool skipElec = false,
                 const char* const* skip = nullptr, const char* suffix = nullptr) const
  {
    for (int i = 0; i < n; ++i) out[i] = 0.0;
    if (prof == Factory) return;
    for (int p = 0; p < nParts; ++p)
    {
      if (skipElec && parts[p].kind == 'E') continue;
      bool skipped = false;
      for (const char* const* k = skip; k && *k; ++k) skipped = skipped || std::strcmp(*k, parts[p].name) == 0;
      if (skipped) continue;
      const double l = std::log(scale(parts[p].name, tolOf(parts[p].kind), suffix));
      for (int i = 0; i < n; ++i) out[i] += parts[p].s[i0 + i] * l;
    }
  }

  // filter ladder imbalance (V), first order (SensPart::u)
  double imbalance(const tables::SensPart* parts, int nParts, const char* suffix = nullptr) const
  {
    double u = 0.0;
    if (prof == Factory) return u;
    for (int p = 0; p < nParts; ++p)
      if (parts[p].u != 0.0) u += parts[p].u * std::log(scale(parts[p].name, tolOf(parts[p].kind), suffix));
    return u;
  }

private:
  static void band(Tol t, double& lo, double& hi)
  {
    switch (t)
    {
    case Tol::R5: lo = -0.05; hi = 0.05; break;
    case Tol::R2: lo = -0.02; hi = 0.02; break;
    case Tol::Film: lo = -0.10; hi = 0.10; break;
    case Tol::Elec: lo = -0.20; hi = 0.50; break;
    case Tol::Tant: lo = -0.20; hi = 0.20; break;
    case Tol::Pot: lo = -0.20; hi = 0.20; break;
    }
  }
  // uniform in [0, 1) from (seed, part name, stream)
  double uniform(const char* part, uint64_t stream) const
  {
    uint64_t h = 1469598103934665603ull;   // FNV-1a of the name
    for (const char* c = part; *c; ++c) h = (h ^ uint64_t(uint8_t(*c))) * 1099511628211ull;
    uint64_t z = h ^ (sd * 0x9E3779B97F4A7C15ull) ^ (stream << 56);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    z ^= z >> 31;
    return double(z >> 11) * (1.0 / 9007199254740992.0);
  }

  int prof = Factory;
  uint64_t sd = 1;
};

// Interpolated deviation of a law sampled at a few dials (linear, extrapolated
// on the end segments: the deviations are offset + scale of expo laws).
inline double devAt(const double* dials, const double* dev, int n, double d)
{
  int k = 0;
  while (k < n - 2 && d > dials[k + 1]) ++k;
  return dev[k] + (dev[k + 1] - dev[k]) * (d - dials[k]) / (dials[k + 1] - dials[k]);
}

} // namespace ems
