// The four voices of the D-1K and the mix preamp, at component level.
//
//  DrumCircuit : pentode + LDR-tuned twin-T ringing filter (DRUM 1, DRUM 2,
//                SNARE), 7-node nonlinear MNA solved by Newton every sample.
//  NoiseGate   : avalanche noise into a pentode whose suppressor grid is
//                driven by an RC envelope (CYMBAL, and the snare "snap" mod).
//  Preamp      : the single triode of the mix output, overdriven by the mix
//                levels (grid current, starved plate, cathode bias shift).
#pragma once

#include <cstdint>

#include "Circuits.h"

namespace d1k
{

// Trigger pulse of the hardware: 0..+5 V, a few ms. Velocity scales the
// pulse (the hardware input only knows one level: 5 V = velocity 127).
struct TriggerPulse
{
  float v = 0.f;      // current pulse voltage
  float amp = 0.f;    // voltage of the pulse being sent
  int left = 0;       // samples left at high level
  float edge = 0.f;   // edge smoothing coefficient (driver slew)
  float shaped = 0.f; // slewed output

  void setRate(float fs) { edge = 1.f - std::exp(-1.f / (25e-6f * fs)); }
  void fire(float volts, int samples)
  {
    amp = volts;
    left = std::max(1, samples);
  }
  float next()
  {
    v = left > 0 ? amp : 0.f;
    if (left > 0) --left;
    shaped += edge * (v - shaped);
    return shaped;
  }
};

// ---------------------------------------------------------------------------
class DrumCircuit
{
public:
  // Component values of one voice (ECF82-class triode-pentode per voice)
  struct Design
  {
    double rp = 100e3, rk = 8.2e3, ck = 22e-6, rg = 4.7e6; // pentode gain stage
    double rcf = 27e3;                                     // cathode follower load
    double cc = 1e-6, c = 10e-9;                           // twin-T: C1 = C2 = c, C3 = 2c
    double cStray = 30e-12;
    double rDec = 2.2e3, cDec = 47e-6;                     // stage decoupling
    double screen = 0.88;                                  // screen voltage / stage supply
  };

  void setDesign(const Design& d) { des = d; }
  Pentode tube;
  Triode follower{21.5, 1.3, 1180.0, 84.0, 300.0, 1.0 / 2500.0, 1.0}; // 12AU7-class section
  Ldr ldr[3]; // R1, R2 (series arm), R3 (shunt arm, with the trimmer)

  void setRate(double fs);
  // tune: frequency asked by the CV (Hz, already corrected: see Calibration),
  // rho: trimmer (R3 = rho R / 2). n: samples since the last call (LDR lag)
  void setNetwork(double hz, double rho, int n);
  void jumpNetwork(double hz, double rho); // no LDR lag (reset)
  void dcInit(double supply);

  // one sample; trig: base voltage of the trigger transistor (it sinks
  // current from the pentode plate), supply: shared B+ rail. Returns the
  // follower (output) voltage, DC included.
  double step(double trig, double supply);
  TriggerTransistor kicker;

  double current() const { return lastI; } // drawn from the rail
  double outDc() const { return dcOut; }
  double iterations = 0.0, samples = 0.0;  // Newton statistics
  double hzNow() const;                    // twin-T frequency set by the LDRs now
  void debugOp(double* out) const { for (int i = 0; i < N; ++i) out[i] = x[i]; out[7] = vb; out[8] = opGm; out[9] = opGp; out[10] = opGmF; out[11] = opGpF; }

  // Small-signal analysis at the DC operating point: dominant pole pair of
  // the loop for a twin-T frequency f0 and a trimmer rho. Returns false if
  // no complex pair was found. sigma: decay rate (1/s, < 0 = oscillates),
  // ring: ringing frequency (Hz).
  bool linearPole(double f0, double rho, double& sigma, double& ring, double guessRe = 0.0, double guessIm = 0.0) const;

  // Trimmer and twin-T frequency giving a ringing frequency and a 60 dB
  // decay time (small signal), tabulated from linearPole() for this circuit
  // (its operating point and the spread of its LDR cells).
  struct Calibration
  {
    static constexpr int kF = 40, kR = 160;
    double fLo = 12.0, fHi = 3600.0, rLo = 0.2, rHi = 10.0;
    float sigma[kF][kR]{}, ratio[kF][kR]{};
    bool ok[kF][kR]{};
    void build(const DrumCircuit& c);
    // ring Hz + T60 -> twin-T Hz + rho
    void lookup(double ringHz, double t60, double& f0, double& rho) const;
  } cal;

private:
  static constexpr int N = 7;
  enum Node { G = 0, K, P, O, A, M1, M2 };
  double stageCurrent() const;
  double vb = 40.0;               // stage supply (after the decoupling filter)
  double followerI = 0.0, screenI = 0.0;
  double xPrev[N]{};
  void buildLinear();
  void newton(double trig, double supply, bool dc);

  Design des;
  double fs = 96000.0;
  double rho = 1.0;
  double x[N]{};
  double Glin[N][N]{};
  TrapCap caps[6];
  int nCaps = 0;
  double lastI = 0.0, dcOut = 20.0, dcSupply = 44.0;
  double opGm = 0, opGp = 0, opGmF = 0, opGpF = 0, opGk = 0, opGkF = 0; // linearised tubes at the DC point
  bool dirty = true;
};

// ---------------------------------------------------------------------------
// Pentode noise gate (6AS6-style dual control pentode): noise on grid 1, the
// envelope on the suppressor grid. The suppressor cuts the plate current
// below about -10 V. Envelope: the trigger pulse charges a hold capacitor
// through a diode, which discharges through DECAY; the gate capacitor follows
// the hold capacitor through ATTACK (RC chain: a click when short, a swelling
// "whoosh" when long). Plate: load resistor, stray / tone capacitor.
class NoiseGate
{
public:
  void setRate(float fs);
  void reset();
  // attack / decay time constants (s)
  void setTimes(float attack, float decay)
  {
    aCoef = 1.f - std::exp(-1.f / (std::max(attack, 2e-5f) * sr));
    dCoef = std::exp(-1.f / (std::max(decay, 1e-3f) * sr));
  }
  // one sample: trigger voltage, noise sample (volts on grid 1), supply
  float step(float trig, float noise, float supply);
  float gateLevel() const { return vGate; }
  double plateCurrent() const { return ip; }

  Pentode tube;
  float rp = 47e3f, cPlate = 120e-12f, bias = -0.9f;

private:
  float sr = 96000.f;
  float vHold = 0.f, vGate = 0.f;
  float aCoef = 0.1f, dCoef = 0.999f, chargeCoef = 0.1f;
  double vp = 30.0, ip = 0.0;
  double capS = 0.0; // trapezoidal state of the plate capacitor
};

// ---------------------------------------------------------------------------
// Mix preamp: a starved 12AX7-class triode. The mix bus (passive summing of
// the level pots) drives the grid through the bus resistance and a coupling
// capacitor; the grid conducts on the positive peaks and charges it (bias
// shift: the "breathing" after a loud hit), the plate swings into cutoff and
// saturation asymmetrically.
class Preamp
{
public:
  void setRate(double fs);
  void dcInit(double supply);
  double step(double vin, double supply); // returns the plate voltage
  double plateCurrent() const { return lastIp; }
  double plateDc() const { return dcPlate; }
  void setDecoupling(double c) { cDec = c; } // hum: a dried out capacitor
  Triode tube;
  double iterations = 0.0, samples = 0.0;

private:
  static constexpr int N = 4;
  enum Node { S = 0, G, K, P };
  void newton(double vin, bool dc);
  double fs = 96000.0;
  double rs = 33e3, cin = 47e-9, rg = 1e6, rk = 1.8e3, ck = 10e-6, rp = 100e3, rDec = 4.7e3, cDec = 47e-6,
         cMiller = 1.7e-12;
  double x[N]{}, xPrev[N]{};
  double vb = 44.0;
  double Glin[N][N]{};
  TrapCap caps[3];
  double lastIp = 0.0, dcPlate = 30.0;
};

} // namespace d1k
