// Pin matrix as a resistive network (docs/04): each row is a Thevenin source
// (level pot wiper resistance + series resistors of the panel wiring), each pin
// a resistor (2k7), each column its measured input impedance to its open
// (rest) voltage (ngspice, docs/02). Columns are not virtual earths: pins load
// one another, a row with its level at 0 grounds the columns it is pinned to.
// The network is solved when a pin, a pin value or a row resistance changes
// (block rate, no allocation); per sample the column voltages are a sparse
// matrix-vector product c = M v + c0.
#pragma once

#include "Common.h"
#include "Params.h"

namespace ems
{

// column input impedance (ohm) and open (rest) voltage (V), spice/tb column
// probes. Extended columns (docs/05, H-EXT2): the S100 complement takes the
// measured load of the AKS column of the same circuit; functional and non-EMS
// inputs are 10k to 0 V.
struct ColumnLoad { double z, rest; };
inline const ColumnLoad& columnLoad(int c)
{
  static const ColumnLoad t[kXCols] = {
      {9770.0, -0.1059},   // A out 1 in
      {9770.0, -0.1059},   // C out 2 in
      {10139.0, -0.0047},  // D envelope signal in
      {9900.0, -0.0458},   // E ring A
      {9909.0, -0.0458},   // F ring B
      {10195.0, 0.0},      // H filter in
      {13016.0, 0.0079},   // I osc 1
      {13019.0, 0.0051},   // J osc 2
      {10969.0, -0.0621},  // K osc 3
      {10934.0, 0.0475},   // L decay
      {10027.0, 0.0599},   // N filter frequency
      {10978.0, 0.0333},   // O out 1 level
      {10978.0, 0.0333},   // P out 2 level
      // extensions
      {10195.0, 0.0},      // filter 2 in (H)
      {10000.0, 0.0},      // HP in
      {10139.0, -0.0047},  // env 2 in (D)
      {10139.0, -0.0047},  // env 3 in (D)
      {9900.0, -0.0458},   // ring 2 A (E)
      {9909.0, -0.0458},   // ring 2 B (F)
      {10000.0, 0.0},      // slew 1 in
      {10000.0, 0.0},      // slew 2 in
      {10000.0, 0.0},      // comb in
      {10000.0, 0.0},      // folder in
      {13016.0, 0.0079},   // osc 4 (I)
      {13019.0, 0.0051},   // osc 5 (J)
      {10969.0, -0.0621},  // osc 6 (K)
      {10027.0, 0.0599},   // filter 2 frequency (N)
      {10000.0, 0.0},      // HP frequency
      {10000.0, 0.0},      // comb frequency
      {10934.0, 0.0475},   // env 2 decay (L)
      {10934.0, 0.0475},   // env 3 decay (L)
      {10000.0, 0.0}, {10000.0, 0.0}, {10000.0, 0.0}, {10000.0, 0.0}, {10000.0, 0.0},   // shapes
      {10000.0, 0.0}, {10000.0, 0.0}, {10000.0, 0.0},                                    // responses
      {10000.0, 0.0}, {10000.0, 0.0}, {10000.0, 0.0}, {10000.0, 0.0},                    // colour, comb fb, fold, rate
  };
  return t[c];
}

// The network is solved on its connected part only: a row without a pin does
// not load anything, a column without a pin sits at its rest voltage.
class Matrix
{
public:
  static constexpr int R = kXRows, C = kXCols, NMax = R + C;

  // pin conductances (0 = no pin), knob pin amounts (0 = passive pin: a
  // buffered pin injects amt * V(row) through gpin, without loading the row),
  // row resistances; call solve() after changes
  double gpin[R][C] = {};
  double amt[R][C] = {};
  double rrow[R] = {};

  void solve()
  {
    int ri[R], ci[C], nr = 0, nc = 0;
    for (int i = 0; i < R; ++i)
      for (int j = 0; j < C; ++j)
        if (gpin[i][j] > 0.0) { ri[nr++] = i; break; }
    for (int j = 0; j < C; ++j)
      for (int i = 0; i < R; ++i)
        if (gpin[i][j] > 0.0) { ci[nc++] = j; break; }
    const int n = nr + nc, nb = nr + 1;
    for (int k = 0; k < n; ++k)
    {
      for (int j = 0; j < n; ++j) A[k][j] = 0.0;
      for (int j = 0; j < nb; ++j) B[k][j] = 0.0;
    }
    for (int a = 0; a < nr; ++a)
    {
      const int i = ri[a];
      const double gr = 1.0 / std::max(rrow[i], 1e-3);
      A[a][a] += gr;
      B[a][a] = gr;
      for (int b = 0; b < nc; ++b)
      {
        const double g = gpin[i][ci[b]];
        if (g <= 0.0) continue;
        const double k = amt[i][ci[b]];
        if (k != 0.0)
        {
          A[nr + b][a] -= g * k;
          A[nr + b][nr + b] += g;
          continue;
        }
        A[a][a] += g;
        A[a][nr + b] -= g;
        A[nr + b][a] -= g;
        A[nr + b][nr + b] += g;
      }
    }
    for (int b = 0; b < nc; ++b)
    {
      const ColumnLoad& c = columnLoad(ci[b]);
      A[nr + b][nr + b] += 1.0 / c.z;
      B[nr + b][nr] = c.rest / c.z;
    }
    // Gauss-Jordan on [A | B]
    for (int k = 0; k < n; ++k)
    {
      int p = k;
      for (int i = k + 1; i < n; ++i)
        if (std::abs(A[i][k]) > std::abs(A[p][k])) p = i;
      if (p != k)
      {
        for (int j = 0; j < n; ++j) std::swap(A[k][j], A[p][j]);
        for (int j = 0; j < nb; ++j) std::swap(B[k][j], B[p][j]);
      }
      const double d = 1.0 / A[k][k];
      for (int j = k; j < n; ++j) A[k][j] *= d;
      for (int j = 0; j < nb; ++j) B[k][j] *= d;
      for (int i = 0; i < n; ++i)
      {
        if (i == k) continue;
        const double m = A[i][k];
        if (m == 0.0) continue;
        for (int j = k; j < n; ++j) A[i][j] -= m * A[k][j];
        for (int j = 0; j < nb; ++j) B[i][j] -= m * B[k][j];
      }
    }
    for (int j = 0; j < C; ++j)
    {
      c0[j] = columnLoad(j).rest;
      for (int i = 0; i < R; ++i) M[j][i] = 0.0;
    }
    nnz = 0;
    for (int b = 0; b < nc; ++b)
    {
      const int j = ci[b];
      c0[j] = B[nr + b][nr];
      for (int a = 0; a < nr; ++a)
      {
        const double m = B[nr + b][a];
        M[j][ri[a]] = m;
        if (std::abs(m) > 1e-12) { nzCol[nnz] = j; nzRow[nnz] = ri[a]; nzVal[nnz] = m; ++nnz; }
      }
    }
  }

  void process(const double* rowV, double* colV) const
  {
    for (int j = 0; j < C; ++j) colV[j] = c0[j];
    for (int k = 0; k < nnz; ++k) colV[nzCol[k]] += nzVal[k] * rowV[nzRow[k]];
  }
  double coef(int col, int row) const { return M[col][row]; }
  double open(int col) const { return c0[col]; }

private:
  double A[NMax][NMax] = {};
  double B[NMax][R + 1] = {};
  double M[C][R] = {};
  double c0[C] = {};
  int nnz = 0;
  int nzCol[R * C] = {}, nzRow[R * C] = {};
  double nzVal[R * C] = {};
};

} // namespace ems
