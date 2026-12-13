#include "Voices.h"

#include <algorithm>
#include <cmath>
#include <complex>

namespace d1k
{

// ===========================================================================
// DrumCircuit
// ===========================================================================

void DrumCircuit::setRate(double rate)
{
  fs = rate;
  nCaps = 0;
  auto add = [&](int a, int b, double c) {
    caps[nCaps].a = a;
    caps[nCaps].b = b;
    caps[nCaps].c = c;
    caps[nCaps].setRate(fs);
    ++nCaps;
  };
  add(K, -1, des.ck);
  add(P, -1, des.cStray);
  add(O, A, des.cc);
  add(M1, -1, 2.0 * des.c);
  add(A, M2, des.c);
  add(M2, G, des.c);
  for (auto& l : ldr) l.setRate(fs, 0.004, 0.035);
  dirty = true;
}

// LDR conductance for a twin-T frequency: R = 1 / (2 pi f C)
static inline double gFor(double hz, double c) { return 2.0 * 3.141592653589793 * hz * c; }

void DrumCircuit::setNetwork(double hz, double r, int n)
{
  const double g = gFor(hz, des.c);
  for (auto& l : ldr) l.track(g, n);
  rho = r;
  dirty = true;
}

void DrumCircuit::jumpNetwork(double hz, double r)
{
  const double g = gFor(hz, des.c);
  for (auto& l : ldr) l.jump(g);
  rho = r;
  dirty = true;
}

double DrumCircuit::hzNow() const
{
  return std::sqrt(ldr[0].g * ldr[1].g) / (2.0 * 3.141592653589793 * des.c);
}

void DrumCircuit::buildLinear()
{
  for (auto& r : Glin)
    for (auto& v : r) v = 0.0;
  stampG(Glin, P, -1, 1.0 / des.rp); // to the stage supply (a source here)
  stampG(Glin, K, -1, 1.0 / des.rk);
  stampG(Glin, G, -1, 1.0 / des.rg);
  stampG(Glin, O, -1, 1.0 / des.rcf);
  stampG(Glin, A, M1, ldr[0].g);
  stampG(Glin, M1, G, ldr[1].g);
  stampG(Glin, M2, -1, 2.0 * ldr[2].g / rho); // R3 = rho R / 2
  dirty = false;
}

void DrumCircuit::newton(double trig, double supply, bool dc)
{
  if (dirty) buildLinear();
  (void)supply;
  double I[N]{};
  const double ie = kicker.emitter(trig);
  I[P] += vb / des.rp;
  if (!dc)
    for (int c = 0; c < nCaps; ++c) caps[c].rhs(I);
  int it = 0;
  for (; it < (dc ? 300 : 12); ++it)
  {
    double J[N][N], F[N];
    for (int r = 0; r < N; ++r)
    {
      double s = -I[r];
      for (int c = 0; c < N; ++c)
      {
        J[r][c] = Glin[r][c];
        s += Glin[r][c] * x[c];
      }
      F[r] = s;
    }
    if (!dc)
      for (int c = 0; c < nCaps; ++c)
      {
        caps[c].stamp(J);
        const double i = caps[c].g * caps[c].v(x);
        if (caps[c].a >= 0) F[caps[c].a] += i;
        if (caps[c].b >= 0) F[caps[c].b] -= i;
      }
    // pentode: grid G, cathode K, plate P, screen from the stage supply
    TubeI t;
    tube.eval(x[G] - x[K], x[P] - x[K], std::max(5.0, des.screen * vb), t);
    {
      const double a = t.dIpDg, b = t.dIpDp, d = t.dIgDg;
      F[P] += t.ip;
      F[K] -= t.ip + t.ig;
      F[G] += t.ig;
      J[P][G] += a;
      J[P][P] += b;
      J[P][K] -= a + b;
      J[K][G] -= a + d;
      J[K][P] -= b;
      J[K][K] += a + b + d;
      J[G][G] += d;
      J[G][K] -= d;
    }
    // cathode follower: grid P, cathode O, plate on the stage supply
    TubeI f;
    follower.eval(x[P] - x[O], vb - x[O], f);
    {
      const double a = f.dIpDg, b = f.dIpDp, d = f.dIgDg;
      F[O] -= f.ip + f.ig;
      F[P] += f.ig;
      J[O][P] -= a + d;
      J[O][O] += a + b + d;
      J[P][P] += d;
      J[P][O] -= d;
    }
    followerI = f.ip;
    // trigger transistor pulling the plate down
    if (ie > 0.0)
    {
      double di = 0.0;
      F[P] += kicker.collector(ie, x[P], di);
      J[P][P] += di;
    }
    screenI = 0.25 * t.ip; // screen current ~ 25 % of the plate current
    if (dc && it > 0)
    {
      opGm = t.dIpDg;
      opGp = t.dIpDp;
      opGk = t.dIgDg;
      opGmF = f.dIpDg;
      opGpF = f.dIpDp;
      opGkF = f.dIgDg;
    }
    for (double& v : F) v = -v;
    if (!solveLinear<N>(J, F)) break;
    double worst = 0.0;
    for (int r = 0; r < N; ++r)
    {
      const double lim = dc ? 2.0 : 10.0;
      const double dx = std::clamp(F[r], -lim, lim);
      x[r] += dx;
      worst = std::max(worst, std::abs(dx));
    }
    if (worst < (dc ? 1e-9 : 2e-5)) break;
  }
  iterations += it + 1;
  samples += 1.0;
}

// current drawn through the decoupling resistor by the stage
double DrumCircuit::stageCurrent() const { return (vb - x[P]) / des.rp + followerI + screenI; }

void DrumCircuit::dcInit(double supply)
{
  if (dirty) buildLinear();
  x[G] = 0.0;
  x[K] = 2.0;
  x[P] = supply * 0.45;
  x[O] = supply * 0.5;
  x[A] = x[M1] = x[M2] = 0.0;
  vb = supply * 0.93;
  // the stage supply sits one decoupling drop below the rail
  for (int pass = 0; pass < 30; ++pass)
  {
    newton(0.0, supply, true);
    vb = 0.5 * vb + 0.5 * (supply - des.rDec * stageCurrent());
  }
  newton(0.0, supply, true); // tube slopes at the converged point
  for (int c = 0; c < nCaps; ++c) caps[c].init(x);
  for (int r = 0; r < N; ++r) xPrev[r] = x[r];
  dcOut = x[O];
  dcSupply = supply;
  lastI = (supply - vb) / des.rDec;
  iterations = samples = 0.0;
}

double DrumCircuit::step(double trig, double supply)
{
  // linear prediction of the solution: Newton starts closer
  for (int r = 0; r < N; ++r)
  {
    const double xn = x[r];
    x[r] += 0.8 * (x[r] - xPrev[r]);
    xPrev[r] = xn;
  }
  newton(trig, supply, false);
  for (int c = 0; c < nCaps; ++c) caps[c].update(x);
  // decoupling capacitor of the stage (slow: integrated outside Newton)
  const double iDraw = stageCurrent();
  lastI = (supply - vb) / des.rDec;
  vb += ((supply - vb) / des.rDec - iDraw) / (des.cDec * fs);
  return x[O];
}

// ---------------------------------------------------------------------------
// Small-signal poles: det(G + J_tubes + s C) = 0 near j w0, complex Newton.

namespace
{
using cd = std::complex<double>;
template <int N>
cd detOf(cd (&A)[N][N])
{
  cd det = 1.0;
  for (int c = 0; c < N; ++c)
  {
    int piv = c;
    double best = std::abs(A[c][c]);
    for (int r = c + 1; r < N; ++r)
      if (std::abs(A[r][c]) > best)
      {
        best = std::abs(A[r][c]);
        piv = r;
      }
    if (best == 0.0) return 0.0;
    if (piv != c)
    {
      for (int k = 0; k < N; ++k) std::swap(A[c][k], A[piv][k]);
      det = -det;
    }
    det *= A[c][c];
    const cd inv = 1.0 / A[c][c];
    for (int r = c + 1; r < N; ++r)
    {
      const cd f = A[r][c] * inv;
      for (int k = c + 1; k < N; ++k) A[r][k] -= f * A[c][k];
    }
  }
  return det;
}
} // namespace

bool DrumCircuit::linearPole(double f0, double r, double& sigma, double& ring, double gRe, double gIm) const
{
  constexpr int n = N;
  // linear part with the LDRs of this circuit set for f0
  const double g = gFor(f0, des.c);
  double Gm[n][n]{}, Cm[n][n]{};
  stampG(Gm, P, -1, 1.0 / des.rp);
  stampG(Gm, K, -1, 1.0 / des.rk);
  stampG(Gm, G, -1, 1.0 / des.rg);
  stampG(Gm, O, -1, 1.0 / des.rcf);
  stampG(Gm, A, M1, g * ldr[0].sens);
  stampG(Gm, M1, G, g * ldr[1].sens);
  stampG(Gm, M2, -1, 2.0 * g * ldr[2].sens / r);
  // tubes, linearised at the operating point (the stage supply is an AC
  // ground: decoupling capacitor)
  auto vccs = [&](int out, int in, int ref, double gm, int ret) {
    // current gm (v_in - v_ref) from node out to node ret
    Gm[out][in] += gm;
    Gm[out][ref] -= gm;
    Gm[ret][in] -= gm;
    Gm[ret][ref] += gm;
  };
  vccs(P, G, K, opGm, K);
  vccs(P, P, K, opGp, K);
  vccs(G, G, K, opGk, K);
  Gm[O][P] -= opGmF; // follower current into O: gm (vP - vO) - gp vO
  Gm[O][O] += opGmF + opGpF;
  vccs(P, P, O, opGkF, O);
  for (int c = 0; c < nCaps; ++c) stampG(Cm, caps[c].a, caps[c].b, caps[c].c);

  auto det = [&](cd s) {
    cd A[n][n];
    for (int i = 0; i < n; ++i)
      for (int j = 0; j < n; ++j) A[i][j] = cd(Gm[i][j]) + s * Cm[i][j];
    return detOf<n>(A);
  };
  const double w0 = 2.0 * 3.141592653589793 * f0;
  cd s = (gRe != 0.0 || gIm != 0.0) ? cd(gRe, gIm) : cd(-0.05 * w0, w0);
  for (int it = 0; it < 60; ++it)
  {
    const cd h = std::abs(s) * 1e-6;
    const cd d0 = det(s);
    const cd dd = (det(s + h) - det(s - h)) / (2.0 * h);
    if (std::abs(dd) == 0.0) return false;
    cd step = d0 / dd;
    // keep the iteration near the axis region of interest
    if (std::abs(step) > 0.3 * w0) step *= 0.3 * w0 / std::abs(step);
    s -= step;
    if (std::abs(step) < 1e-10 * w0)
    {
      sigma = -s.real();
      ring = std::abs(s.imag()) / (2.0 * 3.141592653589793);
      return std::abs(s.imag()) > 0.25 * w0 && std::abs(s.imag()) < 4.0 * w0;
    }
  }
  return false;
}

void DrumCircuit::Calibration::build(const DrumCircuit& c)
{
  for (int i = 0; i < kF; ++i)
  {
    const double f0 = fLo * std::pow(fHi / fLo, double(i) / (kF - 1));
    const double w0 = 2.0 * 3.141592653589793 * f0;
    // start near the balanced network, walk both ways along rho
    const int j0 = int(std::round((kR - 1) * std::log(1.0 / rLo) / std::log(rHi / rLo)));
    for (int dir : {1, -1})
    {
      double gr = -0.05 * w0, gi = w0;
      for (int j = j0; j >= 0 && j < kR; j += dir)
      {
        const double r = rLo * std::pow(rHi / rLo, double(j) / (kR - 1));
        double sg = 0, ring = 0;
        const bool good = c.linearPole(f0, r, sg, ring, gr, gi);
        ok[i][j] = good;
        if (good)
        {
          sigma[i][j] = float(sg);
          ratio[i][j] = float(ring / f0);
          gr = -sg;
          gi = 2.0 * 3.141592653589793 * ring;
        }
        else
        {
          gr = -0.05 * w0;
          gi = w0;
        }
      }
    }
  }
}

void DrumCircuit::Calibration::lookup(double ringHz, double t60, double& f0, double& rhoOut) const
{
  const double sT = 6.907755 / std::max(t60, 1e-3);
  const double lf = std::log(fHi / fLo), lr = std::log(rHi / rLo);
  // in one row: rho giving the decay rate (sigma grows with rho)
  auto rowRho = [&](int i, double& rr, double& ra) {
    for (int j = kR - 2; j >= 0; --j)
    {
      if (!ok[i][j] || !ok[i][j + 1]) continue;
      const double s0 = sigma[i][j], s1 = sigma[i][j + 1];
      if ((s0 - sT) * (s1 - sT) <= 0.0 && std::abs(s1 - s0) > 1e-12)
      {
        const double t = (sT - s0) / (s1 - s0);
        rr = (double(j) + t) / (kR - 1);
        ra = ratio[i][j] + t * (ratio[i][j + 1] - ratio[i][j]);
        return;
      }
    }
    // out of range: the most damped valid setting if asking for shorter,
    // the least damped stable one if asking for longer
    int jb = -1;
    double sb = 1e30;
    for (int j = 0; j < kR; ++j)
      if (ok[i][j] && std::abs(sigma[i][j] - sT) < sb)
      {
        sb = std::abs(sigma[i][j] - sT);
        jb = j;
      }
    if (jb < 0) jb = kR / 2;
    rr = double(jb) / (kR - 1);
    ra = ok[i][jb] ? ratio[i][jb] : 1.0;
  };
  f0 = ringHz;
  double rn = 0.5;
  for (int pass = 0; pass < 3; ++pass)
  {
    const double p = std::clamp(std::log(f0 / fLo) / lf, 0.0, 1.0) * (kF - 1);
    const int i = std::min(int(p), kF - 2);
    const double t = p - i;
    double r0, a0, r1, a1;
    rowRho(i, r0, a0);
    rowRho(i + 1, r1, a1);
    rn = r0 + t * (r1 - r0);
    const double ratioNow = std::max(0.3, a0 + t * (a1 - a0));
    f0 = ringHz / ratioNow;
  }
  rhoOut = rLo * std::exp(rn * lr);
}

// ===========================================================================
// NoiseGate
// ===========================================================================

void NoiseGate::setRate(float fs)
{
  sr = fs;
  chargeCoef = 1.f - std::exp(-1.f / (0.0002f * sr)); // diode + 1 k into the hold cap
  reset();
}

void NoiseGate::reset()
{
  vHold = vGate = 0.f;
  // quiescent plate: gate closed, almost no current
  TubeI t;
  tube.eval(bias, 30.0, 40.0, t);
  vp = 42.0;
  capS = 2.0 * double(cPlate) * double(sr) * vp;
  ip = 0.0;
}

// suppressor grid transfer: normalised gate voltage 0..1 -> -12 V .. 0 V.
// Plate current fraction: exponential tail at cutoff, rounded knee near 0 V.
static inline double suppressor(double vg3)
{
  const double z = (vg3 + 7.5) / 1.6;
  const double open = 1.6 * softplus(z), full = 1.6 * softplus(7.5 / 1.6);
  const double f = open / full;
  return f > 1.0 ? 1.0 + 0.15 * std::tanh((f - 1.0) / 0.15) : f;
}

float NoiseGate::step(float trig, float noise, float supply)
{
  // envelope: diode charges the hold cap during the pulse, then it leaks
  const float target = trig * 0.2f; // 5 V pulse -> 1.0
  if (target > vHold) vHold += chargeCoef * (target - vHold);
  vHold *= dCoef;
  vGate += aCoef * (vHold - vGate);
  const double vg3 = -12.0 + 12.0 * double(std::min(vGate, 1.15f));
  const double gate = suppressor(vg3);

  // plate node: Rp to the supply, plate capacitor, plate current (knee)
  const double g = 2.0 * double(cPlate) * double(sr);
  const double gr = 1.0 / double(rp);
  double v = vp;
  TubeI t;
  for (int it = 0; it < 6; ++it)
  {
    tube.eval(double(bias + noise), v, 0.88 * double(supply), t);
    const double i = t.ip * gate;
    const double di = t.dIpDp * gate;
    // KCL: (v - Vs) gr + g v - capS + i = 0
    const double f = (v - double(supply)) * gr + g * v - capS + i;
    const double dv = -f / (gr + g + di);
    v += dv;
    if (std::abs(dv) < 1e-7) break;
  }
  vp = v;
  capS = 2.0 * g * v - capS;
  ip = t.ip * gate;
  return float(vp);
}

// ===========================================================================
// Preamp
// ===========================================================================

void Preamp::setRate(double rate)
{
  fs = rate;
  cMiller = 1.7e-12;
  auto set = [&](TrapCap& c, int a, int b, double v) {
    c.a = a;
    c.b = b;
    c.c = v;
    c.setRate(fs);
  };
  set(caps[0], S, G, cin);
  set(caps[1], K, -1, ck);
  set(caps[2], G, P, cMiller);
  for (auto& r : Glin)
    for (auto& v : r) v = 0.0;
  stampG(Glin, S, -1, 1.0 / rs); // bus source resistance (source in the rhs)
  stampG(Glin, G, -1, 1.0 / rg);
  stampG(Glin, K, -1, 1.0 / rk);
  stampG(Glin, P, -1, 1.0 / rp); // to the stage supply
}

void Preamp::newton(double vin, bool dc)
{
  double I[N]{};
  I[S] += vin / rs;
  I[P] += vb / rp;
  if (!dc)
    for (auto& c : caps) c.rhs(I);
  int it = 0;
  for (; it < (dc ? 300 : 12); ++it)
  {
    double J[N][N], F[N];
    for (int r = 0; r < N; ++r)
    {
      double s = -I[r];
      for (int c = 0; c < N; ++c)
      {
        J[r][c] = Glin[r][c];
        s += Glin[r][c] * x[c];
      }
      F[r] = s;
    }
    if (!dc)
      for (auto& c : caps)
      {
        c.stamp(J);
        const double i = c.g * c.v(x);
        if (c.a >= 0) F[c.a] += i;
        if (c.b >= 0) F[c.b] -= i;
      }
    TubeI t;
    tube.eval(x[G] - x[K], x[P] - x[K], t);
    const double a = t.dIpDg, b = t.dIpDp, d = t.dIgDg;
    F[P] += t.ip;
    F[K] -= t.ip + t.ig;
    F[G] += t.ig;
    J[P][G] += a;
    J[P][P] += b;
    J[P][K] -= a + b;
    J[K][G] -= a + d;
    J[K][P] -= b;
    J[K][K] += a + b + d;
    J[G][G] += d;
    J[G][K] -= d;
    lastIp = t.ip;
    for (double& f : F) f = -f;
    if (!solveLinear<N>(J, F)) break;
    double worst = 0.0;
    for (int r = 0; r < N; ++r)
    {
      const double dx = std::clamp(F[r], -4.0, 4.0);
      x[r] += dx;
      worst = std::max(worst, std::abs(dx));
    }
    if (worst < (dc ? 1e-9 : 2e-5)) break;
  }
  iterations += it + 1;
  samples += 1.0;
}

void Preamp::dcInit(double supply)
{
  x[S] = 0.0;
  x[G] = 0.0;
  x[K] = 0.3;
  x[P] = supply * 0.7;
  vb = supply * 0.98;
  for (int pass = 0; pass < 30; ++pass)
  {
    newton(0.0, true);
    vb = 0.5 * vb + 0.5 * (supply - rDec * (vb - x[P]) / rp);
  }
  for (auto& c : caps) c.init(x);
  for (int r = 0; r < N; ++r) xPrev[r] = x[r];
  dcPlate = x[P];
  iterations = samples = 0.0;
}

double Preamp::step(double vin, double supply)
{
  for (int r = 0; r < N; ++r)
  {
    const double xn = x[r];
    x[r] += 0.8 * (x[r] - xPrev[r]);
    xPrev[r] = xn;
  }
  newton(vin, false);
  for (auto& c : caps) c.update(x);
  // decoupling filter of the stage: the supply ripple reaches the plate
  const double iDraw = (vb - x[P]) / rp;
  vb += ((supply - vb) / rDec - iDraw) / (cDec * fs);
  return x[P];
}

} // namespace d1k
