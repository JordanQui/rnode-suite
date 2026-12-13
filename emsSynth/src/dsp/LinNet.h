// Small linear R / C network driven by one ideal voltage source, solved with
// trapezoidal companion models (the method of the reference engine, restricted
// to linear parts so that the matrix is constant between knob moves).
// Used for the passive networks of the AKS: the output channel tone network
// (C16, R36-R38, C17, C18, VR29) and the noise colour network (R285-R287, C73,
// C74, VR27, C75, VR26). No allocation: fixed capacity.
#pragma once

#include "Common.h"

namespace ems
{

template <int MaxN = 6, int MaxE = 16>
class LinNet
{
public:
  static constexpr int GND = -1, SRC = -2;

  void clear() { ne = 0; n = 0; dirty = true; }
  void setNodes(int count) { n = count; dirty = true; }
  // returns the element index (to change its value later)
  int addR(int a, int b, double ohm) { return add(a, b, 1.0 / ohm, 0.0); }
  int addC(int a, int b, double farad) { return add(a, b, 0.0, farad); }
  void setR(int e, double ohm)
  {
    const double g = 1.0 / ohm;
    if (std::abs(g - el[e].g) > 1e-12 * std::max(1.0, g)) { el[e].g = g; dirty = true; }
  }
  void prepare(double fs) { h = 1.0 / fs; dirty = true; reset(); }
  void reset()
  {
    for (int i = 0; i < ne; ++i) el[i].hist = 0.0, el[i].v = 0.0;
    for (int i = 0; i < MaxN; ++i) v[i] = 0.0;
  }
  double node(int i) const { return v[i]; }

  // one sample: source voltage in, node voltages updated
  void process(double vin)
  {
    if (dirty) build();
    double rhs[MaxN] = {};
    for (int i = 0; i < ne; ++i)
    {
      const El& e = el[i];
      const double gt = e.g + (e.c > 0.0 ? 2.0 * e.c / h : 0.0);
      // source terminal: known voltage
      if (e.a == SRC && e.b >= 0) rhs[e.b] += gt * vin;
      if (e.b == SRC && e.a >= 0) rhs[e.a] += gt * vin;
      if (e.c > 0.0)
      {
        // history current flows a -> b inside the companion: inject into a, out of b
        if (e.a >= 0) rhs[e.a] += e.hist;
        if (e.b >= 0) rhs[e.b] -= e.hist;
      }
    }
    for (int i = 0; i < n; ++i)
    {
      double s = 0.0;
      for (int j = 0; j < n; ++j) s += inv[i][j] * rhs[j];
      v[i] = s;
    }
    for (int i = 0; i < ne; ++i)
    {
      El& e = el[i];
      if (e.c <= 0.0) continue;
      const double va = e.a >= 0 ? v[e.a] : (e.a == SRC ? vin : 0.0);
      const double vb = e.b >= 0 ? v[e.b] : (e.b == SRC ? vin : 0.0);
      const double vc = va - vb, gc = 2.0 * e.c / h;
      const double ic = gc * vc - e.hist;   // current a -> b
      e.hist = gc * vc + ic;
    }
  }

private:
  struct El { int a, b; double g, c, hist, v; };
  int add(int a, int b, double g, double c)
  {
    el[ne] = {a, b, g, c, 0.0, 0.0};
    dirty = true;
    return ne++;
  }
  void build()
  {
    double A[MaxN][2 * MaxN] = {};
    for (int i = 0; i < ne; ++i)
    {
      const El& e = el[i];
      const double gt = e.g + (e.c > 0.0 ? 2.0 * e.c / h : 0.0);
      if (e.a >= 0) A[e.a][e.a] += gt;
      if (e.b >= 0) A[e.b][e.b] += gt;
      if (e.a >= 0 && e.b >= 0) { A[e.a][e.b] -= gt; A[e.b][e.a] -= gt; }
    }
    for (int i = 0; i < n; ++i) A[i][n + i] = 1.0;
    for (int k = 0; k < n; ++k)
    {
      int p = k;
      for (int i = k + 1; i < n; ++i)
        if (std::abs(A[i][k]) > std::abs(A[p][k])) p = i;
      if (p != k)
        for (int j = 0; j < 2 * n; ++j) std::swap(A[k][j], A[p][j]);
      const double d = A[k][k];
      for (int j = 0; j < 2 * n; ++j) A[k][j] /= d;
      for (int i = 0; i < n; ++i)
      {
        if (i == k) continue;
        const double m = A[i][k];
        if (m == 0.0) continue;
        for (int j = 0; j < 2 * n; ++j) A[i][j] -= m * A[k][j];
      }
    }
    for (int i = 0; i < n; ++i)
      for (int j = 0; j < n; ++j) inv[i][j] = A[i][n + j];
    dirty = false;
  }

  El el[MaxE] = {};
  int ne = 0, n = 0;
  double h = 1.0 / 48000.0;
  double inv[MaxN][MaxN] = {};
  double v[MaxN] = {};
  bool dirty = true;
};

} // namespace ems
