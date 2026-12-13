// The electronics of the Mellotron 400, from the schematics of the owner's
// manual (docs/01-machine.md, spice/m400.inc):
//
//   35 heads of 3 mH in series > pre-amplifier WME 290 LNP > volume (10 k) >
//   tone (25 k) > line amplifier WME 289 LAB
//
// Real-time models reduced from the circuits and compared with ngspice
// (tools/selftest.cpp, docs/02-validation.md). All signals are volts, as
// deviations from the rest point.
#pragma once

#include <algorithm>
#include <cmath>

namespace mlt
{

constexpr double kPi = 3.141592653589793;

// Tape flux to head voltage. The tapes are recorded to the NARTB curve at
// 7.5 ips (3180 us, 50 us) and a head gives the derivative of the flux:
//   s (1 + 1/(s T1)) / (1 + s T2) = (s + 1/T1) / (1 + s T2)
// one zero, one pole. Both belong to the recording, so they move with the
// speed v of the tape (the derivative does not). Unit gain at 1 kHz, v = 1.
class HeadEmf
{
public:
  static constexpr double kT1 = 3180e-6, kT2 = 50e-6;

  void set(double v, double sr)
  {
    v = std::max(v, 0.05);
    const double k = 2. * sr, z = v / kT1, pT = kT2 / v;
    const double a = 1. + pT * k;
    b0 = (k + z) / a / kNorm;
    b1 = (z - k) / a / kNorm;
    a1 = (1. - pT * k) / a;
  }
  void reset() { x1 = y1 = 0.; }
  double process(double x)
  {
    const double y = b0 * x + b1 * x1 - a1 * y1;
    x1 = x;
    y1 = y;
    return y;
  }
  static double magnitude(double hz, double v)
  {
    const double w = 2. * kPi * hz;
    return std::sqrt((w * w + (v / kT1) * (v / kT1)) / (1. + w * w * kT2 * kT2 / (v * v))) / kNorm;
  }

private:
  static constexpr double kNorm = 6002.4; // |H| at 1 kHz, v = 1
  double b0 = 0., b1 = 0., a1 = 0., x1 = 0., y1 = 0.;
};

// Pre-amplifier WME 290 LNP. Q1 (WP109) feeds Q2, whose 50 pF makes it an
// integrator; Q3 (ZTX500) is the output follower. Feedback to the emitter of
// Q1: 82 k in series with 5 nF || 2.2 M, over 100 ohm: the equaliser. The DC
// point is held by a second loop through the 270 ohm || 200 uF of Q3, 220 k
// and the 20 uF input capacitor.
//   vo   output (Miller integrator, bounded by the supply: +7.3 / -11.4 V)
//   vf   5 nF of the equaliser
//   ve   200 uF of Q3
//   vi   20 uF input capacitor
//   vs   160 uF of the supply (2.2 k): it reaches Q1 through its 470 k and
//        damps the DC loop, which would ring for ever without it
// Overdriven, the base current of Q1 and the bounded output charge vi and ve:
// the stage blocks for a moment, then swings back to its rest point in about
// half a second, as the circuit does.
class Preamp
{
public:
  static constexpr double kRe = 100., kRf = 82e3, kRp = 2.2e6, kCf = 5e-9;
  static constexpr double kR4 = 4.7e3, kR5 = 270., kC5 = 200e-6, kRb = 220e3, kCin = 20e-6;
  static constexpr double kVT = 0.02585, kIc1 = 50.4e-6, kIb1 = 0.11e-6, kCm = 50e-12;
  static constexpr double kRs = 2.2e3, kCs = 160e-6, kRc1 = 470e3;
  static constexpr double kA0 = 47000.;   // open-loop gain at DC
  static constexpr double kHi = 7.6, kLo = -11.4;
  static constexpr double kW = 1. / ((kVT / kIc1 + kRe) * kCm); // Q1 transconductance over the Miller capacitor

  static constexpr double kSag = (kVT / kIc1 + kRe) / kRc1;

  void setRate(double sr)
  {
    h = 1. / sr;
    k = kRe / (kRe + kRf);
    loop = kW * (k + 1. / kA0);
    ao = 1. - std::exp(-h * loop);
    af = h / ((kRf + kRe) * kCf);
    ap = h / (kRp * kCf);
    ae = h / (kR5 * kC5);
    ai = h / (kRb * kCin);
    as = h * (1. / kRs + 1. / kR4) / kCs;
    reset();
  }
  void reset() { vo = vf = ve = vi = vs = x1 = 0.; }

  double process(double x)
  {
    const double b = 0.5 * (x + x1) - vi, sag = kSag * vs;
    x1 = x;
    const double target = (b - sag + k * vf) / (k + 1. / kA0);
    const double old = vo;
    vo += ao * (target - vo);
    const bool over = vo > kHi || vo < kLo;
    vo = std::min(std::max(vo, kLo), kHi);
    const double mid = 0.5 * (old + vo);
    vf += af * (mid - vf) - ap * vf;
    ve += ae * ((vs - mid) * (kR5 / kR4) - ve);
    vs += as * (mid * (kRs / (kRs + kR4)) - vs);
    // base current of Q1: negligible in the loop, a rectifier out of it
    double ib = 0.;
    if (over)
    {
      const double d = (b - sag - k * (vo - vf)) / kVT;
      ib = kIb1 * (std::exp(std::min(d, 4.)) - 1.) * h / kCin;
    }
    vi += ai * (b - ve) + ib;
    return vo;
  }
  double output() const { return vo; }
  bool quiet() const { return std::abs(vo) < 1e-4 && std::abs(ve) < 1e-4 && std::abs(vi) < 2e-7; }

  // small-signal gain (linear circuit), for the display and the tests
  static double magnitude(double hz)
  {
    const double w = 2. * kPi * hz;
    // feedback impedance: 82 k + 2.2 M / (1 + j w Rp Cf)
    const double q = w * kRp * kCf, den = 1. + q * q;
    const double zr = kRf + kRe + kRp / den, zi = -kRp * q / den;
    // closed loop: 1 / (1/A + Re/Z)
    const double zm = zr * zr + zi * zi;
    const double br = kRe * zr / zm + 1. / kA0, bi = -kRe * zi / zm + w / kW;
    return 1. / std::sqrt(br * br + bi * bi);
  }

private:
  double h = 0., k = 0., loop = 0., ao = 0., af = 0., ap = 0., ae = 0., ai = 0., as = 0.;
  double vo = 0., vf = 0., ve = 0., vi = 0., vs = 0., x1 = 0.;
};

// Volume and tone network, then the line amplifier WME 289 LAB (class AB
// output pair, feedback 470 k on the 120 k of the network: gain 3.85).
//  - 470 nF into the 10 k volume pot: 34 Hz high-pass;
//  - tone: 25 k rheostat + 470 nF to ground in front of the amplifier, whose
//    input looks like 560 + 210 ohm there: H = (1 + s Rt C) / (1 + s (Rt + 770) C).
//    The pre-amplifier alone is too bright for the NARTB curve by 10 dB and
//    more; the tone control is the rest of the equaliser, as the manual says;
//  - the amplifier clips at +14.1 / -11.3 V, softly over the last volt.
class VolumeToneLine
{
public:
  static constexpr double kRz = 770., kC = 470e-9, kGain = 3.85, kHp = 1. / (10e3 * 449e-9);
  static constexpr double kHi = 14.1, kLo = 11.3;

  // the knobs: log pots
  static double volumeGain(double dial)
  {
    const double x = std::clamp(dial / 10., 0., 1.);
    return (std::pow(50., x) - 1.) / 49.;
  }
  static double toneOhms(double dial) { return 25e3 * (std::pow(1000., std::clamp(dial / 10., 0., 1.)) - 1.) / 999.; }

  void setRate(double sr)
  {
    rate = sr;
    ah = 1. - std::exp(-kHp / sr);
    reset();
  }
  void reset() { hp = x1 = y1 = 0.; }
  void setTone(double ohms)
  {
    const double kk = 2. * rate, z = ohms * kC * kk, pl = (ohms + kRz) * kC * kk;
    b0 = (1. + z) / (1. + pl);
    b1 = (1. - z) / (1. + pl);
    a1 = (1. - pl) / (1. + pl);
  }
  static double clip(double y)
  {
    const double lim = y > 0. ? kHi : kLo, a = std::abs(y);
    constexpr double soft = 0.6;
    if (a <= lim - soft) return y;
    const double e = soft * (1. - std::exp(-(a - lim + soft) / soft)) + lim - soft;
    return y > 0. ? e : -e;
  }
  // volume: gain of the pot; returns volts at the output jack
  double process(double v, double volume)
  {
    hp += ah * (v - hp);
    const double x = (v - hp) * volume;
    const double u = b0 * x + b1 * x1 - a1 * y1;
    x1 = x;
    y1 = u;
    return clip(-kGain * u); // inverting
  }
  static double magnitude(double hz, double ohms)
  {
    const double w = 2. * kPi * hz, z = w * ohms * kC, pl = w * (ohms + kRz) * kC, q = w / kHp;
    return kGain * std::sqrt((1. + z * z) / (1. + pl * pl)) * q / std::sqrt(1. + q * q);
  }

private:
  double rate = 96000., ah = 0., hp = 0., b0 = 1., b1 = 0., a1 = 0., x1 = 0., y1 = 0.;
};

} // namespace mlt
