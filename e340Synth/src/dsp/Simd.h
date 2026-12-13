// Small vectors (clang extended vectors: NEON on arm64, SSE elsewhere) and
// the few functions the cloud needs. One E340 cloud = 8 oscillators = two
// registers of four; the analog chain behind it = one register of two (L, R).
#pragma once

#include <cmath>
#include <cstdint>

namespace e340
{

typedef float f4 __attribute__((ext_vector_type(4)));
typedef int32_t i4 __attribute__((ext_vector_type(4)));
typedef uint32_t u4 __attribute__((ext_vector_type(4)));
typedef float f2 __attribute__((ext_vector_type(2)));
typedef double d2 __attribute__((ext_vector_type(2)));

#define E340_INLINE inline __attribute__((always_inline))

template <class V> E340_INLINE V vabs(V x) { return __builtin_elementwise_abs(x); }
template <class V> E340_INLINE V vmin(V a, V b) { return __builtin_elementwise_min(a, b); }
template <class V> E340_INLINE V vmax(V a, V b) { return __builtin_elementwise_max(a, b); }
template <class V> E340_INLINE V vclamp(V x, V a, V b) { return vmin(vmax(x, a), b); }
template <class V> E340_INLINE V vsqrt(V x) { return __builtin_elementwise_sqrt(x); }

// mask ? a : b, mask lanes are 0 or -1
E340_INLINE f4 select(i4 m, f4 a, f4 b) { return (f4)((m & (i4)a) | (~m & (i4)b)); }

E340_INLINE f4 toFloat(i4 x) { return __builtin_convertvector(x, f4); }
E340_INLINE i4 toInt(f4 x) { return __builtin_convertvector(x, i4); } // truncates
E340_INLINE float hsum(f4 x) { return x.x + x.y + x.z + x.w; }

// phase of an NCO (2^32 = one cycle) as a signed fraction of a cycle, -0.5 .. 0.5
constexpr float kTwo32 = 4294967296.f, kInv32 = 1.f / 4294967296.f;
E340_INLINE f4 cycle(u4 p) { return toFloat((i4)p) * kInv32; }

// cos(2 pi q), sin(2 pi q) for q in -0.5 .. 0.5, folded to a quarter of a cycle,
// least-squares polynomials (3e-9 and 2e-10 in exact arithmetic: float rounding decides)
template <class V> E340_INLINE V cosCycle(V q)
{
  // cos(2 pi q) = sin(2 pi (1/4 - |q|))
  const V a = 0.25f - vabs(q); // -0.25 .. 0.25
  const V s = a * a;
  return a * (6.28318516f + s * (-41.3416549f + s * (81.6009982f + s * (-76.5496568f + s * 39.5358137f))));
}
template <class V> E340_INLINE V sinCycle(V q)
{
  // sin(2 pi q) = cos(2 pi (|q| - 1/4)) with the sign of q
  const V a = vabs(q) - 0.25f;
  const V s = a * a;
  const V c = 1.f + s * (-19.7392085f + s * (64.9393466f + s * (-85.4535682f + s * (60.1439523f - s * 24.9818361f))));
  return __builtin_elementwise_copysign(c, q);
}

// sin(x), x in radians, any reasonable size
E340_INLINE f2 sinRad(f2 x)
{
  f2 q = x * 0.15915494f;
  q -= __builtin_elementwise_roundeven(q);
  return sinCycle(q);
}

// bounded tanh: Pade approximant, clamped where it reaches 1 (AnalogCharacter.h of the suite)
template <class V> E340_INLINE V tanhP(V x)
{
  x = vclamp(x, (V)(-3.f), (V)(3.f));
  const V s = x * x;
  return x * (27.f + s) / (27.f + 9.f * s);
}

// 2^x, error < 2e-7 relative, for modulations and filter frequencies at audio rate
E340_INLINE float exp2Fast(float x)
{
  x = x < -30.f ? -30.f : (x > 30.f ? 30.f : x);
  const float fl = std::floor(x), f = x - fl;
  const float m = 1.f + f * (0.693152535f + f * (0.240152445f + f * (0.055836598f + f * (0.0089728993f + f * 0.00188540379f))));
  union { int32_t i; float v; } u;
  u.i = (int32_t(fl) + 127) << 23;
  return u.v * m;
}

// four independent noise streams, -1 .. 1
struct Noise4
{
  u4 s{1u, 2u, 3u, 4u};
  void seed(uint32_t x)
  {
    for (int i = 0; i < 4; ++i) s[i] = (x + uint32_t(i) * 2654435761u) * 747796405u + 2891336453u;
    for (int i = 0; i < 8; ++i) tick();
  }
  E340_INLINE f4 tick()
  {
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return toFloat((i4)s) * 4.6566129e-10f;
  }
};

struct Rng
{
  uint32_t s = 0x9E3779B9u;
  void seed(uint32_t x) { s = (x + 1u) * 2654435761u | 1u; for (int i = 0; i < 6; ++i) bi(); }
  E340_INLINE float bi() // -1 .. 1
  {
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return float(int32_t(s)) * 4.6566129e-10f;
  }
  E340_INLINE float uni() { return 0.5f + 0.5f * bi(); }
};

} // namespace e340
