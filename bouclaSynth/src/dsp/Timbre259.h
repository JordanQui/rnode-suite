// Buchla 259a timbre circuit (drawing B2590-3A rev 11/78, "Symmetry + Timbre").
//
// Five folding cells (IC36-40, CA3160 on +-6 V, 47 pF supplementary
// compensation each) in parallel with a direct path, summed by IC31 (TL082):
//   cell k: Vin -R1-> Vk <-R2- op-amp out, Vk -R3-> summing node; op-amp in
//   inverting configuration with R2 as its only feedback: it holds Vk at 0 V
//   (dead band) until its output hits a rail, then Vk follows Vin.
//   lower summer IC31B: cells 4, 5 (R228 68k, R224 33k), Vin (R220 240k) and
//     the sine through C22A 100 pF + R220A 10k; feedback R242 24.9k -> V7
//   upper summer IC31A: cells 1-3 (R240 100k, R236 43.2k, R232 56k) and
//     V7 through R243 24.9k + 10 uF (AC coupling); feedback R245 1.2 MOhm ||
//     C84 100 pF (1.33 kHz integrator) || a 4-diode bridge around a 1N5228
//     zener pre-biased at ~13 uA by R245A/B (1 MOhm to +-15 V) and C24A 50 nF.
// Values: drawing B2590-3A, identical to Esqueda et al. DAFx-17 table 1 for the
// cells. Items the paper leaves out and that are modelled here: the 10 uF
// coupling of V7, the C22A/R220A path, the output limiter, op-amp output
// resistance, and (Reference quality) the CA3160 bandwidth and slew rate.
//
// Static cells (Studio, Ultra): ideal op-amp clipping at the rails, exact
// piecewise-linear map, first-order antiderivative anti-aliasing (ADAA) of the
// whole memoryless part. Dynamic cells (Reference): op-amp macromodel
// (Components.h, OpAmpDyn) integrated per cell by implicit trapezoidal rule,
// with the oversampling as the only anti-aliasing.
#pragma once

#include "Components.h"

namespace boucla
{

class Timbre259
{
public:
  struct Cell
  {
    double R1, R2, R3;
  };
  // B2590-3A: (R238,R239,R240) (R234,R235,R236) (R230,R231,R232) (R226,R227,R228) (R222,R223,R224)
  Cell cells[5] = {{10e3, 100e3, 100e3}, {49.9e3, 100e3, 43.2e3}, {91e3, 100e3, 56e3}, {30e3, 100e3, 68e3},
                   {68e3, 100e3, 33e3}};
  double Vrail = 6.0;                         // CA3160 supply
  double RoutCell = 250.0;                    // CA3160 output resistance
  double R220 = 240e3, RF1 = 24.9e3, R243 = 24.9e3, C10 = 10e-6;
  double RF2 = 1.2e6, C84 = 100e-12;
  double C22A = 100e-12, R220A = 10e3;
  double R245A = 1e6, R245B = 1e6, C24A = 50e-9, Vplus = 15.0, Vminus = -15.0;
  DiodeLaw dio;
  ZenerLaw zen;
  OpAmpDynParams cellOp = ca3160Dyn();
  OpAmpDynParams sumOp = tl082Dyn(); // IC31A (upper summer)

  bool dynamicCells = false; // Reference quality
  bool adaa = true;
  double theta = 1.0; // summer op-amp integration: 1 = backward Euler, 0.5 = trapezoidal

  void setup(Rng* rng)
  {
    if (rng)
    {
      // 1 % resistors where the drawing says 1 % (all cell and summing
      // resistors except R220/R220A/R221-R237 bias); 10 % for C84/C22A.
      for (auto& c : cells)
      {
        c.R1 *= rng->tol(0.01);
        c.R2 *= rng->tol(0.01);
        c.R3 *= rng->tol(0.01);
      }
      RF1 *= rng->tol(0.01);
      R243 *= rng->tol(0.01);
      R220 *= rng->tol(0.05);
      RF2 *= rng->tol(0.05);
      C84 *= rng->tol(0.10);
      C22A *= rng->tol(0.10);
    }
    prepare();
    reset();
  }

  void prepare()
  {
    for (int k = 0; k < 5; ++k)
    {
      const double R1 = cells[k].R1, R2 = cells[k].R2 + RoutCell, R3 = cells[k].R3;
      thr[k] = R1 / R2 * Vrail;
      slope[k] = R2 * R3 / (R1 * R3 + R2 * R3 + R1 * R2);
    }
    // conductance of the sources seen from the upper summing node: cells 1-3
    // in their dead band (node held at 0 V by the cell op-amp) and the V7 branch
    // (R243, 10 uF is a short at audio frequencies). In a saturated cell the
    // node impedance is R1||R2 instead of 0: neglected (vsu is a few mV).
    GcellsUp = 1.0 / cells[0].R3 + 1.0 / cells[1].R3 + 1.0 / cells[2].R3;
    Glo = 1.0 / cells[3].R3 + 1.0 / cells[4].R3 + 1.0 / R220;
  }

  void reset()
  {
    xPrev = 0.0;
    sPrev = 0.0;
    Fprev = antiderivative(0.0);
    vout = 0.0;
    vbb = 0.0;
    vaa = 0.0;
    vsu = 0.0;
    wSum = 0.0;
    sumClamp = 0;
    vsl = 0.0;
    v7 = 0.0;
    w7 = 0.0;
    lowClamp = 0;
    fSum = 0.0;
    f7 = 0.0;
    i84 = 0.0;
    i24 = 0.0;
    iC22 = 0.0;
    vC22 = 0.0;
    i7 = 0.0;
    vC10 = 0.0;
    for (double& w : wCell) w = 0.0;
    for (double& f : fCell) f = 0.0;
    for (int& c : clampCell) c = 0;
    xDyn = 0.0;
    first = true;
    // bias the limiter bridge at its rest point
    solveBridgeRest();
  }

  // ---- memoryless part (static cells) ------------------------------------
  // returns the currents into the upper and lower virtual grounds
  void staticCurrents(double x, double& iUp, double& iLo) const
  {
    double v[5];
    for (int k = 0; k < 5; ++k)
    {
      const double a = std::abs(x) - thr[k];
      v[k] = a > 0.0 ? slope[k] * (x > 0 ? a : -a) : 0.0;
    }
    iUp = v[0] / cells[0].R3 + v[1] / cells[1].R3 + v[2] / cells[2].R3;
    iLo = v[3] / cells[3].R3 + v[4] / cells[4].R3 + x / R220;
  }
  struct Pair
  {
    double up, lo;
  };
  Pair antiderivative(double x) const
  {
    double F[5];
    for (int k = 0; k < 5; ++k)
    {
      const double a = std::abs(x) - thr[k];
      F[k] = a > 0.0 ? 0.5 * slope[k] * a * a : 0.0;
    }
    return {F[0] / cells[0].R3 + F[1] / cells[1].R3 + F[2] / cells[2].R3,
            F[3] / cells[3].R3 + F[4] / cells[4].R3 + 0.5 * x * x / R220};
  }

  // Cell node voltages for a DC input (static model), for validation
  void cellVoltages(double x, double v[5]) const
  {
    for (int k = 0; k < 5; ++k)
    {
      const double a = std::abs(x) - thr[k];
      v[k] = a > 0.0 ? slope[k] * (x > 0 ? a : -a) : 0.0;
    }
  }

  // ---- one sample ---------------------------------------------------------
  // vin: folder input (V), vsine: principal-oscillator sine feeding C22A.
  double step(double vin, double vsine, double dt)
  {
    double iUp, iLo, sMid;
    if (!dynamicCells)
    {
      if (adaa)
      {
        const Pair F = antiderivative(vin);
        const double dx = vin - xPrev;
        if (std::abs(dx) > 1e-9)
        {
          iUp = (F.up - Fprev.up) / dx;
          iLo = (F.lo - Fprev.lo) / dx;
        }
        else
          staticCurrents(0.5 * (vin + xPrev), iUp, iLo);
        Fprev = F;
        sMid = 0.5 * (vsine + sPrev); // same half-sample delay for the side path
      }
      else
      {
        staticCurrents(vin, iUp, iLo);
        sMid = vsine;
      }
    }
    else
    {
      dynamicCurrents(vin, dt, iUp, iLo);
      sMid = vsine;
    }
    xPrev = vin;
    sPrev = vsine;

    // Series R-C branches as Norton equivalents of their trapezoidal companion:
    // i = a + b * (v_from - v_to), b = 1/(R + h), h = dt/(2C).
    // C22A + R220A: PO sine -> lower summing node
    const double h22 = dt / (2.0 * C22A), b22 = 1.0 / (R220A + h22);
    const double a22 = (sMid - vC22 - h22 * iC22) * b22; // at vsl = 0
    // R243 + C10: V7 -> upper summing node
    const double h10 = dt / (2.0 * C10), b10 = 1.0 / (R243 + h10);
    const double a10 = -(vC10 + h10 * i7) * b10;
    GloEff = dynamicCells ? GloDyn : Glo;
    solveLower(iLo + a22, b22, a10, b10, dt);
    // upper summer: sources = cells 1-3 + the V7 branch (at vsu = 0)
    const double i7sc = a10 + b10 * v7;
    Gsrc = (dynamicCells ? GupDyn : GcellsUp) + b10;
    solveOutput(iUp + i7sc, dt);
    ++solves;
    // commit the branch states with the solved node voltages
    {
      const double i22n = a22 - b22 * vsl;
      vC22 += h22 * (i22n + iC22);
      iC22 = i22n;
      const double i7n = a10 + b10 * (v7 - vsu);
      vC10 += h10 * (i7n + i7);
      i7 = i7n;
    }
    return vout;
  }

  double output() const { return vout; }
  double bridgeB() const { return vbb; }
  double bridgeA() const { return vaa; }
  long newtonFailures = 0;
  long itersUp = 0, itersLo = 0, solves = 0; // convergence statistics

private:
  // dynamic CA3160 cells: dw/dt = SR*tanh(wt*(0 - Vk)/SR) - (wt/A) w
  void dynamicCurrents(double x, double dt, double& iUp, double& iLo)
  {
    const double wt = kTwoPi * cellOp.fT, SR = cellOp.SR, A = cellOp.A;
    const double xs = first ? x : xDyn; // input at the start of the step
    double v[5];
    for (int k = 0; k < 5; ++k)
    {
      const double G1 = 1.0 / cells[k].R1, G2 = 1.0 / (cells[k].R2 + RoutCell), G3 = 1.0 / cells[k].R3;
      const double Gs = G1 + G2 + G3;
      const double beta = G2 / Gs;
      auto f = [&](double w, double xin, double& df) {
        const double vk = (xin * G1 + w * G2) / Gs;
        const double t = std::tanh(-wt * vk / SR);
        df = -wt * (1.0 - t * t) * beta - wt / A;
        return SR * t - wt / A * w;
      };
      // trapezoidal step of length h from (w0, f0) with the input reaching xe
      auto trap = [&](double w0, double f0, double xe, double h) {
        double w = w0;
        for (int it = 0; it < 50; ++it)
        {
          double df;
          const double fw = f(w, xe, df);
          const double F = w - w0 - 0.5 * h * (f0 + fw);
          const double d = F / (1.0 - 0.5 * h * df);
          w -= d;
          if (std::abs(d) < 1e-12) break;
        }
        return w;
      };
      double df;
      double w = wCell[k];
      if (clampCell[k] == 0)
      {
        const double f0 = first ? 0.0 : fCell[k];
        const double w1 = trap(w, f0, x, dt);
        if (std::abs(w1) > Vrail)
        {
          // hits the rail inside the step: clamped from the crossing on
          clampCell[k] = w1 > 0 ? 1 : -1;
          w = clampCell[k] * Vrail;
          fCell[k] = 0.0;
        }
        else
        {
          w = w1;
          fCell[k] = f(w, x, df);
        }
      }
      else
      {
        const double r = clampCell[k] * Vrail;
        const double fe = f(r, x, df);
        if (fe * clampCell[k] < 0.0)
        {
          // leaves the rail inside the step: locate the instant where the
          // drive changes sign (input linear over the step), integrate the rest
          const double fs0 = f(r, xs, df);
          double tau = 0.0;
          if (fs0 * clampCell[k] > 0.0) tau = fs0 / (fs0 - fe);
          tau = std::clamp(tau, 0.0, 1.0);
          const double xm = xs + tau * (x - xs);
          const double fm = f(r, xm, df);
          clampCell[k] = 0;
          w = trap(r, fm, x, (1.0 - tau) * dt);
          if (std::abs(w) > Vrail) w = (w > 0 ? 1.0 : -1.0) * Vrail;
          fCell[k] = f(w, x, df);
        }
        else
          w = r;
      }
      wCell[k] = w;
      v[k] = (x * G1 + w * G2) / Gs;
    }
    xDyn = x;
    first = false;
    // exact Norton conductance of each cell node seen from its summing node
    // (with the op-amp state w frozen within the sample): G3 (G1 + G2) / Gs
    double gN[5];
    for (int k = 0; k < 5; ++k)
    {
      const double G1 = 1.0 / cells[k].R1, G2 = 1.0 / (cells[k].R2 + RoutCell), G3 = 1.0 / cells[k].R3;
      gN[k] = G3 * (G1 + G2) / (G1 + G2 + G3);
    }
    GupDyn = gN[0] + gN[1] + gN[2];
    GloDyn = gN[3] + gN[4] + 1.0 / R220;
    iUp = v[0] / cells[0].R3 + v[1] / cells[1].R3 + v[2] / cells[2].R3;
    iLo = v[3] / cells[3].R3 + v[4] / cells[4].R3 + x / R220;
  }

  // Lower summer IC31B (TL082 macromodel, as IC31A). Unknowns vsl, v7, w7.
  // iSc: short-circuit current into the node (cells 4-5, R220, C22A branch);
  // the node sees Glo (cells in dead band + R220) + b22 (C22A branch). v7
  // drives RF1 and the R243/C10 branch (load a10 + b10*v7, upper node at 0).
  void solveLower(double iSc, double b22, double a10, double b10, double dt)
  {
    const double wt = kTwoPi * sumOp.fT, SR = sumOp.SR, Aol = sumOp.A, Rout = sumOp.Rout, rail = sumOp.Vrail;
    double x[3] = {vsl, v7, w7};
    bool ok = false;
    for (int pass = 0; pass < 3; ++pass)
    {
      ok = false;
      for (int it = 0; it < 40; ++it)
      {
        const double th = std::tanh(-wt * x[0] / SR);
        double F[3], J[3][3] = {};
        F[0] = iSc - (GloEff + b22) * x[0] + (x[1] - x[0]) / RF1;
        J[0][0] = -(GloEff + b22) - 1.0 / RF1;
        J[0][1] = 1.0 / RF1;
        F[1] = (x[2] - x[1]) / Rout - (x[1] - x[0]) / RF1 - (a10 + b10 * x[1]);
        J[1][0] = 1.0 / RF1;
        J[1][1] = -1.0 / Rout - 1.0 / RF1 - b10;
        J[1][2] = 1.0 / Rout;
        if (lowClamp == 0)
        {
          F[2] = x[2] - w7 - dt * (theta * (SR * th - wt / Aol * x[2]) + (1.0 - theta) * f7);
          J[2][0] = theta * dt * wt * (1.0 - th * th);
          J[2][2] = 1.0 + theta * dt * wt / Aol;
        }
        else
        {
          F[2] = x[2] - lowClamp * rail;
          J[2][2] = 1.0;
        }
        double d[3];
        solveN<3>(J, F, d);
        const double mx = std::max({std::abs(d[0]), std::abs(d[1]), std::abs(d[2])});
        const double sc = mx > 1.0 ? 1.0 / mx : 1.0;
        for (int k = 0; k < 3; ++k) x[k] -= sc * d[k];
        ++itersLo;
        if (sc == 1.0 && mx < 1e-9)
        {
          ok = true;
          break;
        }
      }
      if (lowClamp == 0 && std::abs(x[2]) > rail)
      {
        lowClamp = x[2] > 0 ? 1 : -1;
        continue;
      }
      if (lowClamp != 0)
      {
        const double f = SR * std::tanh(-wt * x[0] / SR) - wt / Aol * x[2];
        if (f * lowClamp < 0.0)
        {
          lowClamp = 0;
          continue;
        }
      }
      break;
    }
    if (!ok) ++newtonFailures;
    vsl = x[0];
    v7 = x[1];
    w7 = x[2];
    f7 = lowClamp ? 0.0 : SR * std::tanh(-wt * x[0] / SR) - wt / Aol * x[2];
  }

  // Upper summer IC31A with C84, R245 and the limiter bridge, the op-amp being
  // a real one (TL082 macromodel: finite gain-bandwidth, slew rate, rails,
  // output resistance). Its noise gain is ~100 (RF2 1.2 MOhm against ~10 kOhm
  // of sources), so the loop gain is only ~30 at 1 kHz and ~3 at 10 kHz: an
  // ideal virtual ground is off by 3 % at 1 kHz (measured against SPICE).
  // Unknowns: vsu (summing node), vout, vbb, vaa, w (op-amp internal state).
  // Sources are entered as their short-circuit current iIn (summing node at 0)
  // plus the conductance Gsrc they present to the node.
  // w is integrated by backward Euler (L-stable: when the bridge conducts the
  // loop closes with noise gain ~1, wT*dt >> 1, and the trapezoidal rule would
  // ring at Nyquist); everything else by the trapezoidal rule.
  void solveOutput(double iIn, double dt)
  {
    const double wt = kTwoPi * sumOp.fT, SR = sumOp.SR, Aol = sumOp.A, Rout = sumOp.Rout, rail = sumOp.Vrail;
    const double Gc84 = 2.0 * C84 / dt, J84 = Gc84 * (vout - vsu) + i84;
    const double Gc24 = 2.0 * C24A / dt, J24 = Gc24 * (vbb - vaa) + i24;
    double x[5] = {vsu, vout, vbb, vaa, wSum};
    bool ok = false;
    for (int pass = 0; pass < 3; ++pass)
    {
      ok = false;
      for (int it = 0; it < 60; ++it)
      {
        double i1, g1, i2, g2, i3, g3, i4, g4, iz, gz;
        dio.eval(x[0] - x[2], i1, g1); // D1: su -> bb
        dio.eval(x[1] - x[2], i2, g2); // D2: vout -> bb
        dio.eval(x[3] - x[0], i3, g3); // D3: aa -> su
        dio.eval(x[3] - x[1], i4, g4); // D4: aa -> vout
        zen.eval(x[3] - x[2], iz, gz); // zener anode aa, cathode bb
        const double ic84 = Gc84 * (x[1] - x[0]) - J84;
        const double ic24 = Gc24 * (x[2] - x[3]) - J24;
        const double th = std::tanh(-wt * x[0] / SR);
        double F[5], J[5][5] = {};
        F[0] = iIn - Gsrc * x[0] + (x[1] - x[0]) / RF2 + ic84 + i3 - i1;
        J[0][0] = -Gsrc - 1.0 / RF2 - Gc84 - g3 - g1;
        J[0][1] = 1.0 / RF2 + Gc84;
        J[0][2] = g1;
        J[0][3] = g3;
        F[1] = (x[4] - x[1]) / Rout - (x[1] - x[0]) / RF2 - ic84 - i2 + i4;
        J[1][0] = 1.0 / RF2 + Gc84;
        J[1][1] = -1.0 / Rout - 1.0 / RF2 - Gc84 - g2 - g4;
        J[1][2] = g2;
        J[1][3] = g4;
        J[1][4] = 1.0 / Rout;
        F[2] = i1 + i2 + (Vplus - x[2]) / R245A + iz - ic24;
        J[2][0] = g1;
        J[2][1] = g2;
        J[2][2] = -g1 - g2 - 1.0 / R245A - gz - Gc24;
        J[2][3] = gz + Gc24;
        F[3] = -i3 - i4 + (Vminus - x[3]) / R245B - iz + ic24;
        J[3][0] = g3;
        J[3][1] = g4;
        J[3][2] = gz + Gc24;
        J[3][3] = -g3 - g4 - 1.0 / R245B - gz - Gc24;
        if (sumClamp == 0)
        {
          F[4] = x[4] - wSum - dt * (theta * (SR * th - wt / Aol * x[4]) + (1.0 - theta) * fSum);
          J[4][0] = theta * dt * wt * (1.0 - th * th);
          J[4][4] = 1.0 + theta * dt * wt / Aol;
        }
        else
        {
          F[4] = x[4] - sumClamp * rail;
          J[4][4] = 1.0;
        }
        double d[5];
        solveN<5>(J, F, d);
        const double mx = std::max({std::abs(d[0]), std::abs(d[1]), std::abs(d[2]), std::abs(d[3]), std::abs(d[4])});
        const double sc = mx > 0.3 ? 0.3 / mx : 1.0;
        for (int k = 0; k < 5; ++k) x[k] -= sc * d[k];
        ++itersUp;
        if (sc == 1.0 && mx < 1e-9)
        {
          ok = true;
          break;
        }
      }
      // rail clamp of the op-amp internal state (SPICE: two sharp diodes)
      if (sumClamp == 0 && std::abs(x[4]) > rail)
      {
        sumClamp = x[4] > 0 ? 1 : -1;
        continue;
      }
      if (sumClamp != 0)
      {
        const double f = SR * std::tanh(-wt * x[0] / SR) - wt / Aol * x[4];
        if (f * sumClamp < 0.0)
        {
          sumClamp = 0;
          continue;
        }
      }
      break;
    }
    if (!ok) ++newtonFailures;
    if (!std::isfinite(x[0] + x[1] + x[2] + x[3] + x[4]))
    {
      reset();
      return;
    }
    i84 = Gc84 * (x[1] - x[0]) - J84;
    i24 = Gc24 * (x[2] - x[3]) - J24;
    vsu = x[0];
    vout = x[1];
    vbb = x[2];
    vaa = x[3];
    wSum = x[4];
    fSum = sumClamp ? 0.0 : SR * std::tanh(-wt * x[0] / SR) - wt / Aol * x[4];
  }

  template <int N>
  static void solveN(double (&A)[N][N], const double (&b)[N], double (&x)[N])
  {
    double M[N][N + 1];
    for (int r = 0; r < N; ++r)
    {
      for (int c = 0; c < N; ++c) M[r][c] = A[r][c];
      M[r][N] = b[r];
    }
    for (int c = 0; c < N; ++c)
    {
      int piv = c;
      for (int r = c + 1; r < N; ++r)
        if (std::abs(M[r][c]) > std::abs(M[piv][c])) piv = r;
      if (piv != c)
        for (int k = 0; k <= N; ++k) std::swap(M[c][k], M[piv][k]);
      for (int r = c + 1; r < N; ++r)
      {
        const double f = M[r][c] / M[c][c];
        for (int k = c; k <= N; ++k) M[r][k] -= f * M[c][k];
      }
    }
    for (int r = N - 1; r >= 0; --r)
    {
      double acc = M[r][N];
      for (int k = r + 1; k < N; ++k) acc -= M[r][k] * x[k];
      x[r] = acc / M[r][r];
    }
  }

  // DC rest point of the bridge with vout = 0 (C24A charged by R245A/B).
  void solveBridgeRest()
  {
    // symmetric: vbb = -vaa = u, zener reverse voltage 2u, current (15-u)/1M
    double lo = 0.0, hi = 7.0;
    for (int it = 0; it < 200; ++it)
    {
      const double u = 0.5 * (lo + hi);
      double iz, gz, i1, g1, i3, g3;
      zen.eval(-2.0 * u, iz, gz);
      dio.eval(-u, i1, g1);
      dio.eval(-u, i3, g3);
      const double f = (Vplus - u) / R245A + iz + 2.0 * i1; // into bb
      (f > 0 ? lo : hi) = u;
    }
    vbb = 0.5 * (lo + hi);
    vaa = -vbb;
  }

  double thr[5] = {}, slope[5] = {};
  double xPrev = 0.0, sPrev = 0.0;
  Pair Fprev{0.0, 0.0};
  double vout = 0.0, vbb = 0.0, vaa = 0.0, i84 = 0.0, i24 = 0.0, vsu = 0.0, wSum = 0.0, Gsrc = 0.0;
  int sumClamp = 0, lowClamp = 0;
  double fSum = 0.0, f7 = 0.0;
  double vsl = 0.0, v7 = 0.0, w7 = 0.0, GcellsUp = 0.0, Glo = 0.0, GupDyn = 0.0, GloDyn = 0.0, GloEff = 0.0;
  double iC22 = 0.0, vC22 = 0.0, i7 = 0.0, vC10 = 0.0;
  double wCell[5] = {}, fCell[5] = {}, xDyn = 0.0;
  int clampCell[5] = {};
  bool first = true;
};

} // namespace boucla
