// emsSynth real-time engine: the reduced models of the AKS modules wired by
// the pin matrix network, MIDI sources and controller maps (docs/03, docs/04).
// JUCE-independent (tools/ems_render.cpp and the plugin share it).
// Runs at the host rate x 2 / 4 / 8 (quality eco / normal / high) and
// decimates with the suite's halfband cascade. No allocation in process():
// the three decimator cascades are built in prepare().
#pragma once

#include "Envelope.h"
#include "Ext.h"
#include "Filter.h"
#include "Matrix.h"
#include "Modules.h"
#include "Osc.h"
#include "Oversampling.h"
#include "Params.h"
#include "Profile.h"

#include <cstdio>
#include <cstring>
#include <map>
#include <string>

namespace ems
{

// one program: panel, pins, globals, controller maps
struct Program
{
  float knob[kNumKnobs];
  float volume = 70, bendRange = 2, keyOctave = 0, trigMode = 1, profile = 0, seed = 1, quality = 1;
  float env2Trig = 1, env3Trig = 1;
  uint8_t pin[kXRows][kXCols] = {};
  float pinAmt[kXRows][kXCols];
  float ctlDest[kNumCtl][kCtlSlots] = {}, ctlAmt[kNumCtl][kCtlSlots] = {};

  Program() { reset(); }
  void reset()
  {
    for (int k = 0; k < kNumKnobs; ++k) knob[k] = knobInfo()[size_t(k)].def;
    volume = 70; bendRange = 2; keyOctave = 0; trigMode = 1; profile = 0; seed = 1; quality = 1;
    env2Trig = 1; env3Trig = 1;
    std::memset(pin, 0, sizeof(pin));
    for (auto& r : pinAmt)
      for (float& a : r) a = kPinAmtDefault;
    std::memset(ctlDest, 0, sizeof(ctlDest));
    std::memset(ctlAmt, 0, sizeof(ctlAmt));
  }
  // parameter ids of Params.h / make_presets.py; returns false if unknown
  bool set(const std::string& id, float v)
  {
    for (int k = 0; k < kNumKnobs; ++k)
      if (id == knobInfo()[size_t(k)].id) { knob[k] = v; return true; }
    static const std::map<std::string, float Program::*> g = {
        {"volume", &Program::volume}, {"bendRange", &Program::bendRange}, {"keyOctave", &Program::keyOctave},
        {"trigMode", &Program::trigMode}, {"profile", &Program::profile}, {"seed", &Program::seed},
        {"quality", &Program::quality}, {"env2Trig", &Program::env2Trig}, {"env3Trig", &Program::env3Trig}};
    if (auto it = g.find(id); it != g.end()) { this->*(it->second) = v; return true; }
    int r = 0, c = 0;
    if (parsePinId(id, r, c)) { pin[r][c] = uint8_t(std::clamp(int(v + 0.5f), 0, 3)); return true; }
    if (parsePinId(id, r, c, "amt")) { pinAmt[r][c] = std::clamp(v, -1.0f, 1.0f); return true; }
    for (int s = 0; s < kNumCtl; ++s)
    {
      const std::string pre = ctlPrefix(s);
      for (int n = 0; n < kCtlSlots; ++n)
      {
        const std::string base = pre + std::to_string(n + 1);
        if (id == base + "Dest") { ctlDest[s][n] = v; return true; }
        if (id == base + "Amt") { ctlAmt[s][n] = v; return true; }
      }
    }
    return false;
  }
};

class Engine
{
public:
  Program prog;

  void prepare(double hostRate, int /*maxBlock*/)
  {
    host = hostRate;
    for (int q = 0; q < 3; ++q)
      for (int c = 0; c < 2; ++c) dec[q][c].setup(factorFor(q), q == 2);
    drive[0].reset(); drive[1].reset();
    curQ = -1;
    configure();
    settle(1.0);
  }

  // Runs the circuit with no key and no input for `seconds`, output discarded:
  // the coupling capacitors (C22 100 uF: tau 0.15 s) charge to their operating
  // point, as on an instrument switched on before it is played. Without it, a
  // note in the first ~50 ms adds the power-up thump (measured: peak x2).
  void settle(double seconds)
  {
    controlUpdate();
    bool b[3];
    int p[3];
    for (int e = 0; e < 3; ++e) { b[e] = button[e]; p[e] = pulse[e]; button[e] = false; pulse[e] = 0; }
    const int os = factorFor(curQ);
    double yl, yr, bl[8], br[8];
    for (int s = 0, n = int(seconds * host); s < n; ++s)
    {
      for (int k = 0; k < os; ++k) { tick(0.0, 0.0, yl, yr); bl[k] = yl; br[k] = yr; }
      dec[curQ][0].process(bl);
      dec[curQ][1].process(br);
    }
    for (int e = 0; e < 3; ++e) { button[e] = b[e]; pulse[e] = p[e]; }
  }

  // the settings stand for a rate: at 96 and 192 kHz the host already runs there
  int factorFor(int q) const { return rnode::oversamplingFactor(host, q); }
  int latencySamples() const { return int(std::lround(dec[curQ][0].latency())); }

  // ------------------------------------------------------------ MIDI
  // trigger modes of envelopes 1..3 (trigMode, env2Trig, env3Trig): 1 the key
  // holds the Attack button, 2 one shot (3 ms press), 0 the key does not trigger
  int trigOf(int e) const { return int(e == 0 ? prog.trigMode : (e == 1 ? prog.env2Trig : prog.env3Trig)); }
  void noteOn(int note, float vel)
  {
    if (nHeld < 32) held[nHeld++] = note;
    curNote = note;
    velocity = clampd(vel, 0.0, 1.0);
    for (int e = 0; e < 3; ++e)
    {
      if (trigOf(e) == 1) button[e] = true;
      else if (trigOf(e) == 2) pulse[e] = int(0.003 * fs);
    }
    rnd.trigger();
  }
  void noteOff(int note)
  {
    int w = 0;
    for (int i = 0; i < nHeld; ++i)
      if (held[i] != note) held[w++] = held[i];
    nHeld = w;
    if (nHeld > 0) curNote = held[nHeld - 1];
    else
      for (int e = 0; e < 3; ++e)
        if (trigOf(e) == 1) button[e] = false;
  }
  void allNotesOff()
  {
    nHeld = 0;
    for (int e = 0; e < 3; ++e) { button[e] = false; pulse[e] = 0; }
  }
  void pitchBend(float v) { bend = clampd(v, -1.0, 1.0); }
  void modWheel(float v) { wheel = clampd(v, 0.0, 1.0); }
  void aftertouch(float v) { pressure = clampd(v, 0.0, 1.0); }
  void breathCtl(float v) { breath = clampd(v, 0.0, 1.0); }
  void footCtl(float v) { foot = clampd(v, 0.0, 1.0); }

  // ------------------------------------------------------------ audio
  void process(const float* inL, const float* inR, float* outL, float* outR, int n)
  {
    if (int(prog.quality) != curQ || profileKey() != curProfile)
    {
      configure();      // on the audio thread: a short settle only (eco 3 ms .. high 12 ms of CPU)
      settle(0.1);
    }
    controlUpdate();
    const int os = factorFor(curQ);
    double bufL[8], bufR[8];
    const double vg = prog.volume <= 0.0f ? 0.0 : std::pow(10.0, (prog.volume - 70.0) / 40.0);   // 0.5 dB / step
    // output drive (not EMS, docs/05), faded in over its first division
    const double dw = clampd(effKnob[k_fxDrive], 0.0, 1.0);
    for (int s = 0; s < n; ++s)
    {
      const double a = inL ? inL[s] : 0.0, b = inR ? inR[s] : (inL ? inL[s] : 0.0);
      for (int k = 0; k < os; ++k)
      {
        const double t = double(k + 1) / os;
        tick(lastInL + t * (a - lastInL), lastInR + t * (b - lastInR), bufL[k], bufR[k]);
      }
      lastInL = a; lastInR = b;
      double l = dec[curQ][0].process(bufL), r = dec[curQ][1].process(bufR);
      const double dl = drive[0].process(l, effKnob[k_fxDrive], effKnob[k_fxBias]);
      const double dr = drive[1].process(r, effKnob[k_fxDrive], effKnob[k_fxBias]);
      l += dw * (dl - l);
      r += dw * (dr - r);
      outL[s] = float(vg * l);
      outR[s] = float(vg * r);
    }
  }

  // effective knob after the controller maps (dial units)
  double eff(int k) const { return effKnob[k]; }
  // profile inspection (tools/profile_check.py, tools/profile_dump.cpp): AKS instances
  const Profile& components() const { return profile; }
  const double* oscDeviation(int i) const { return oscDev[i]; }
  const FilterParams& filterParams() const { return flt[0].p; }
  const EnvParams& envParams() const { return env[0].p; }
  double trim(int i) const { return i < 3 ? oscTrim[i] : fltTrim[0]; }
  double scaleTrim(int i) const { return oscScale[i]; }
  double gateDivider() const { return gateScale[0]; }
  double ladderImbalance() const { return ladderU[0]; }

private:
  long profileKey() const { return long(std::lround(prog.profile)) * 100000L + long(std::lround(prog.seed)); }

  // instance suffix of the profile draws: the AKS module, then its Synthi 100
  // copies (docs/05: "/2", "/3")
  static const char* sfx(int instance) { return instance == 0 ? nullptr : (instance == 1 ? "/2" : "/3"); }

  // oscillator i (0..5; type i % 3): law deviation from the ngspice
  // sensitivities; Vintage: the frequency trim (PR15 / PR19 / PR21) puts the
  // reference dial back (osc 1 / 2: 261.6 Hz at 6, osc 3: 63 Hz at 8; service
  // manual). Scale ("3 octaves for 2 divisions", dial 8): osc 1 by R290
  // (select on test, in series with R180: can only add, 0..10k), osc 2 by PR20
  // (0..100 ohm in series with R209 1k, mid travel nominal); osc 3 has no scale
  // preset. Two-point solve at dials 6 and 8 (H-PROF4).
  void oscProfile(int i)
  {
    static const tables::SensPart* part[3] = {tables::kSensOsc1, tables::kSensOsc2, tables::kSensOsc3};
    static const int nPart[3] = {tables::kSensOsc1Parts, tables::kSensOsc2Parts, tables::kSensOsc3Parts};
    static const double* trimT[3] = {tables::kSensOsc1Trim, tables::kSensOsc2Trim, tables::kSensOsc3Trim};
    static const int ref[3] = {2, 2, 3};
    static const char* scalePart[3] = {"R180", "R209", nullptr};
    static const double scaleR[3] = {47e3, 1e3, 0.0}, scaleLo[3] = {0.0, -50.0, 0.0}, scaleHi[3] = {10e3, 50.0, 0.0};
    const int ty = i % 3;
    double* d = oscDev[i];
    profile.deviation(part[ty], nPart[ty], 0, tables::kSensOscN, d, false, nullptr, sfx(i / 3));
    oscTrim[i] = oscScale[i] = 0.0;
    if (!profile.aligned()) return;
    double L[tables::kSensOscN] = {};   // d log2 f per ohm of the scale element
    if (scalePart[ty])
      for (int p = 0; p < nPart[ty]; ++p)
        if (std::strcmp(part[ty][p].name, scalePart[ty]) == 0)
          for (int k = 0; k < tables::kSensOscN; ++k) L[k] = part[ty][p].s[k] / scaleR[ty];
    const double* T = trimT[ty];
    const int a = ref[ty], b = 3;
    double tr = -d[a] / T[a], x = 0.0;
    if (scalePart[ty])
    {
      const double det = T[a] * L[b] - T[b] * L[a];
      if (std::abs(det) > 1e-12)
      {
        x = clampd((T[a] * -d[b] - T[b] * -d[a]) / det, scaleLo[ty], scaleHi[ty]);
        tr = (-d[a] - x * L[a]) / T[a];
      }
    }
    oscTrim[i] = clampd(tr, -0.5, 0.5);
    oscScale[i] = x;
    for (int k = 0; k < tables::kSensOscN; ++k) d[k] += oscTrim[i] * T[k] + x * L[k];
  }

  // filter k: frequency law and damping (Response 6) from the sensitivities;
  // the damping change becomes the equivalent Response shift, and the
  // frequency change it carries is taken out of the law deviation (the
  // real-time model moves the frequency with Response itself).
  // Electrolytics (C32, C37, C39) go to the model's time constants instead.
  void filterProfile(int fk)
  {
    const char* s = sfx(fk);
    auto sc = [&](const char* name, Tol t) { return profile.scale(name, t, s); };
    FilterParams& fp = flt[fk].p;
    fp = FilterParams();
    constexpr int n = tables::kSensFltN;
    double df[n], dz[n], dR[n], r[n], tR[n], tF[n];
    // R89 / R90: the gate divider of Q26 (w2 -> R90 -> gate -> R89 -> 0 V) scales the
    // Response voltage at the gate exactly: applied to the model, not to first order
    static const char* const direct[] = {"R89", "R90", nullptr};
    profile.deviation(tables::kSensFlt, tables::kSensFltParts, 0, n, df, true, direct, s);
    profile.deviation(tables::kSensFlt, tables::kSensFltParts, n, n, dz, true, direct, s);
    // second order along the ladder imbalance (the output amplifier offset
    // nulled by the DC loop, extract_sens.py): C(u), clamped to its table
    ladderU[fk] = profile.imbalance(tables::kSensFlt, tables::kSensFltParts, s);
    {
      const double u = clampd(ladderU[fk], tables::kSensFltU[0], tables::kSensFltU[tables::kSensFltUN - 1]);
      int j = 0;
      while (j < tables::kSensFltUN - 2 && u > tables::kSensFltU[j + 1]) ++j;
      const double w = (u - tables::kSensFltU[j]) / (tables::kSensFltU[j + 1] - tables::kSensFltU[j]);
      for (int k = 0; k < n; ++k)
        df[k] += tables::kSensFltUCorr[k][j] + w * (tables::kSensFltUCorr[k][j + 1] - tables::kSensFltUCorr[k][j]);
    }
    for (int k = 0; k < n; ++k)
    {
      dR[k] = dz[k] / tables::kSensFltResp[n + k];
      r[k] = df[k] - tables::kSensFltResp[k] * dR[k];
      tR[k] = tables::kSensFltTrim[n + k] / tables::kSensFltResp[n + k];
      tF[k] = tables::kSensFltTrim[k] - tables::kSensFltResp[k] * tR[k];
    }
    fltTrim[fk] = profile.aligned() ? clampd(-r[1] / tF[1], -0.5, 0.5) : 0.0;   // PR6: 261 Hz at F 5 (manual p.50)
    for (int k = 0; k < n; ++k)
    {
      fp.devOct[k] = r[k] + fltTrim[fk] * tF[k];
      fp.respShift[k] = dR[k] + fltTrim[fk] * tR[k];
    }
    const double s89 = sc("R89", Tol::R5), s90 = sc("R90", Tol::R5);
    gateScale[fk] = 2.0 * s89 / (s89 + s90);   // nominal R89 = R90 = 220k: 1/2 of the wiper
    fp.gatePerDiv *= gateScale[fk];
    fp.C37 *= sc("C37", Tol::Elec);
    fp.tauIn *= sc("C32", Tol::Elec);
    fp.tauOut *= sc("C39", Tol::Elec);
  }

  // envelope e: the model holds the components
  void envProfile(int e)
  {
    const char* s = sfx(e);
    auto sc = [&](const char* name, Tol t) { return profile.scale(name, t, s); };
    EnvParams& p = env[e].p;
    p = EnvParams();
    p.C46 *= sc("C46", Tol::Tant); p.C48 *= sc("C48", Tol::Elec); p.C51 *= sc("C51", Tol::Elec);
    p.R135 *= sc("R135", Tol::R5); p.R143 *= sc("R143", Tol::R5); p.R306 *= sc("R306", Tol::R5);
    p.R146 *= sc("R146", Tol::R5); p.R129 *= sc("R129", Tol::R5); p.R130 *= sc("R130", Tol::R5);
    p.R131 *= sc("R131", Tol::R5); p.R132 *= sc("R132", Tol::R5); p.R133 *= sc("R133", Tol::R5);
    p.R134 *= sc("R134", Tol::R5);
    p.VR7 *= sc("VR7", Tol::Pot); p.VR9 *= sc("VR9", Tol::Pot); p.VR10 *= sc("VR10", Tol::Pot);
    p.VR11 *= sc("VR11", Tol::Pot);
  }

  // Component draws of the profile (Profile.h, docs/03 "Profils") into the
  // module parameters, before the modules are prepared.
  void applyProfile()
  {
    curProfile = profileKey();
    profile.set(int(std::lround(prog.profile)), uint64_t(std::max(0L, std::lround(prog.seed))));
    auto sc = [&](const char* name, Tol t) { return profile.scale(name, t); };
    for (int i = 0; i < 6; ++i) oscProfile(i);
    for (int k = 0; k < 2; ++k) filterProfile(k);
    for (int e = 0; e < 3; ++e) envProfile(e);
    // noise colour networks (the level is aligned by PR22 in every profile)
    for (int k = 0; k < 2; ++k)
    {
      const char* s = sfx(k);
      auto sn = [&](const char* name, Tol t) { return profile.scale(name, t, s); };
      noise[k].part = Noise::Parts();
      Noise::Parts& n = noise[k].part;
      n.R285 *= sn("R285", Tol::R5); n.R286 *= sn("R286", Tol::R5); n.R287 *= sn("R287", Tol::R5);
      n.C73 *= sn("C73", Tol::Film); n.C74 *= sn("C74", Tol::Film); n.C75 *= sn("C75", Tol::Elec);
      n.VR27 *= sn("VR27", Tol::Pot); n.VR26 *= sn("VR26", Tol::Pot);
    }
    // output channels (channel 2: same parts, names suffixed /2)
    for (int c = 0; c < 2; ++c)
    {
      out[c].part = OutputChannel::Parts();
      OutputChannel::Parts& o = out[c].part;
      auto s2 = [&](const char* nm, Tol t) { return profile.scale(nm, t, sfx(c)); };
      o.C16 *= s2("C16", Tol::Elec); o.R36 *= s2("R36", Tol::R5); o.R37 *= s2("R37", Tol::R5);
      o.R38 *= s2("R38", Tol::R5); o.C17 *= s2("C17", Tol::Film); o.C18 *= s2("C18", Tol::Film);
      o.VR29 *= s2("VR29", Tol::Pot); o.C107 *= s2("C107", Tol::Film); o.R309 *= s2("R309", Tol::R5);
      o.C22 *= s2("C22", Tol::Elec);
    }
    // matrix: row level pots (total track), series resistors, one resistor per
    // pin hole (white 2k7 5 %, red 2k7 2 %; Hinton)
    char b[24];
    for (int r = 0; r < kXRows; ++r)
    {
      std::snprintf(b, sizeof(b), "pot:row%d", r + 1);
      rowPot[r] = 5e3 * sc(b, Tol::Pot);
    }
    for (int k = 0; k < 2; ++k)
    {
      const char* s = sfx(k);
      pairSer[2 * k][0] = 3.3e3 * profile.scale("R292", Tol::R5, s);
      pairSer[2 * k][1] = 2.7e3 * profile.scale("R293", Tol::R5, s);
      pairSer[2 * k + 1][0] = 2.7e3 * profile.scale("R294", Tol::R5, s);
      pairSer[2 * k + 1][1] = 2.7e3 * profile.scale("R295", Tol::R5, s);
      inSer[k] = 220.0 * profile.scale("R163", Tol::R5, s);
    }
    for (int r = 0; r < kXRows; ++r)
      for (int c = 0; c < kXCols; ++c)
      {
        if (isAksPin(r, c)) std::snprintf(b, sizeof(b), "pin:%d%c", r + 1, kColLetters[c]);
        else std::snprintf(b, sizeof(b), "pin:%d.%d", r + 1, c + 1);
        pinR[0][r][c] = 2.7e3 * sc(b, Tol::R5);
        pinR[1][r][c] = 2.7e3 * sc(b, Tol::R2);
      }
  }

  void configure()
  {
    curQ = std::clamp(int(prog.quality), 0, 2);
    fs = host * factorFor(curQ);   // eco x1, normal x2, high x4 (of 44.1 / 48 kHz)
    applyProfile();
    static const double phase0[6] = {0.0, 0.33, 0.71, 0.58, 0.47, 0.12};
    for (int i = 0; i < 6; ++i)
    {
      osc[i].setup(i % 3);
      osc[i].setDeviation(oscDev[i], tables::kSensOscDial, tables::kSensOscN);
      osc[i].prepare(fs);
      osc[i].reset(phase0[i]);
    }
    const uint64_t sd = uint64_t(prog.seed);
    for (int k = 0; k < 2; ++k)
    {
      flt[k].prepare(fs);
      flt[k].seed(sd * 104729 + 3 + 2 * uint64_t(k));
      noise[k].prepare(fs);
      noise[k].seed(sd * 7919 + 17 + 12 * uint64_t(k));
      ring[k].prepare(fs);
      out[k].prepare(fs);
      slew[k].prepare(fs);
    }
    for (int e = 0; e < 3; ++e)
    {
      env[e].prepare(fs);
      env[e].prepareControl(host / kEnvDiv, factorFor(curQ) * kEnvDiv);
    }
    hpf.prepare(fs);
    rnd.prepare(fs);
    rnd.seed(sd * 6151 + 11);
    comb.prepare(fs);
    folder.prepare(fs);
    dec[curQ][0].reset(); dec[curQ][1].reset();
    for (double& v : mod) v = 0.0;
    std::memset(lastPin, 0xff, sizeof(lastPin));
    for (double& r : lastRrow) r = -1.0;
    for (int& p : pulse) p = 0;
  }

  // ---- matrix rows (docs/04, docs/05)
  // rows fed by two level pots (osc 1, 2, 4, 5): row, knobs, module outputs
  struct PairRow { int row, k0, k1, m0, m1; };
  static const PairRow* pairRows()
  {
    static const PairRow t[4] = {{2, k_o1Sine, k_o1Saw, 2, 3}, {3, k_o2Tri, k_o2Sq, 4, 5},
                                 {16, k_o4Sine, k_o4Saw, 13, 14}, {17, k_o5Tri, k_o5Sq, 15, 16}};
    return t;
  }
  // rows with one level pot: row, knob, module output (-1: input amplifier)
  struct PotRow { int row, knob, m; };
  static constexpr int kPotRows = 22;
  static const PotRow* potRows()
  {
    static const PotRow t[kPotRows] = {
        {4, k_o3Sq, 7}, {5, k_o3Tri, 6}, {6, k_nzLevel, 8}, {7, k_in1Level, -1}, {8, k_in2Level, -1},
        {9, k_fLevel, 9}, {10, k_eTrap, 10}, {11, k_eSignal, 11}, {12, k_rmLevel, 12},
        {18, k_o6Sq, 18}, {19, k_o6Tri, 17}, {20, k_n2Level, 19}, {21, k_f2Level, 20}, {22, k_hpLevel, 21},
        {23, k_e2Trap, 22}, {24, k_e2Signal, 23}, {25, k_e3Trap, 24}, {26, k_e3Signal, 25},
        {27, k_rm2Level, 26}, {30, k_rndLevel, 29}, {31, k_cmbLevel, 30}, {32, k_fldLevel, 31}};
    return t;
  }

  void controlUpdate()
  {
    // controller maps
    for (int k = 0; k < kNumKnobs; ++k) effKnob[k] = prog.knob[k];
    const double src[kNumCtl] = {wheel, pressure, bend, velocity};
    for (int s = 0; s < kNumCtl; ++s)
      for (int n = 0; n < kCtlSlots; ++n)
      {
        const int d = int(prog.ctlDest[s][n] + 0.5f) - 1;
        if (d >= 0 && d < kNumKnobs) effKnob[d] += prog.ctlAmt[s][n] * src[s];
      }
    for (double& v : effKnob) v = clampd(v, 0.0, 10.0);
    // row resistances (level pot wipers + series resistors) and pins
    auto wiper = [&](int row, double dial) { const double a = logPot(dial); return rowPot[row] * a * (1.0 - a) + 1.0; };
    double rr[kXRows];
    for (double& v : rr) v = 1.0;                          // MIDI rows: ideal sources (docs/04)
    rr[0] = out[0].part.R309; rr[1] = out[1].part.R309;    // row 1 / 2 from A11 through C107
    for (int p = 0; p < 4; ++p)
    {
      // osc 1: sine wiper + R292 3k3, ramp wiper + R293 2k7, summed (osc 2: R294 / R295)
      const PairRow& q = pairRows()[p];
      half[p][0] = logPot(effKnob[q.k0]); half[p][1] = logPot(effKnob[q.k1]);
      ra[p][0] = wiper(q.row, effKnob[q.k0]) + pairSer[p][0];
      ra[p][1] = wiper(q.row, effKnob[q.k1]) + pairSer[p][1];
      rr[q.row] = 1.0 / (1.0 / ra[p][0] + 1.0 / ra[p][1]);
    }
    for (int i = 0; i < kPotRows; ++i)
    {
      const PotRow& q = potRows()[i];
      lvl[q.row] = logPot(effKnob[q.knob]);
      rr[q.row] = wiper(q.row, effKnob[q.knob]);            // H-ROW1: no series resistor read
    }
    rr[7] += inSer[0] * lvl[7]; rr[8] += inSer[1] * lvl[8];
    rr[28] = rr[29] = 100.0;                               // slew outputs: buffers (H-EXT1)
    bool changed = false;
    for (int i = 0; i < kXRows; ++i)
    {
      if (std::abs(rr[i] - lastRrow[i]) > 1e-6 * rr[i]) { changed = true; lastRrow[i] = rr[i]; }
      for (int j = 0; j < kXCols; ++j)
      {
        if (prog.pin[i][j] != lastPin[i][j]) { changed = true; lastPin[i][j] = prog.pin[i][j]; }
        if (prog.pin[i][j] == kPinKnob && !sameValue(prog.pinAmt[i][j], lastAmt[i][j]))
        {
          changed = true;
          lastAmt[i][j] = prog.pinAmt[i][j];
        }
      }
    }
    if (changed)
    {
      for (int i = 0; i < kXRows; ++i)
      {
        matrix.rrow[i] = rr[i];
        for (int j = 0; j < kXCols; ++j)
        {
          const int pv = prog.pin[i][j];
          matrix.gpin[i][j] = pv ? 1.0 / pinR[pv == 2][i][j] : 0.0;
          // a knob pin at 0 is open (a zero amount would read as a passive pin)
          matrix.amt[i][j] = pv == kPinKnob ? prog.pinAmt[i][j] : 0.0;
          if (pv == kPinKnob && std::abs(prog.pinAmt[i][j]) < 1e-6f) matrix.gpin[i][j] = 0.0;
        }
      }
      matrix.solve();
    }
    // KEY: semitones from C3, octave switch, bend
    keySemis = double(curNote - 48) + 12.0 * prog.keyOctave + bend * prog.bendRange;
    pan.update(effKnob[k_out1Pan], effKnob[k_out2Pan]);
    auto rowUsed = [&](int r) {
      for (int j = 0; j < kXCols; ++j)
        if (prog.pin[r][j]) return true;
      return false;
    };
    // module activity: a module whose output rows carry no pin is not heard and
    // is not computed (its state is frozen; its outputs read 0)
    static const int rows[kNumM][2] = {{2, 2}, {3, 3}, {4, 5}, {6, 6}, {9, 9}, {10, 11}, {12, 12},
                                       {16, 16}, {17, 17}, {18, 19}, {20, 20}, {21, 21}, {22, 22},
                                       {23, 24}, {25, 26}, {27, 27}, {28, 28}, {29, 29}, {30, 30},
                                       {31, 31}, {32, 32}};
    static const int outs[kNumM][2] = {{2, 3}, {4, 5}, {6, 7}, {8, 8}, {9, 9}, {10, 11}, {12, 12},
                                       {13, 14}, {15, 16}, {17, 18}, {19, 19}, {20, 20}, {21, 21},
                                       {22, 23}, {24, 25}, {26, 26}, {27, 27}, {28, 28}, {29, 29},
                                       {30, 30}, {31, 31}};
    for (int m = 0; m < kNumM; ++m)
    {
      const bool was = active[m];
      active[m] = rowUsed(rows[m][0]) || rowUsed(rows[m][1]);
      if (was && !active[m]) mod[outs[m][0]] = mod[outs[m][1]] = 0.0;
    }
  }

  // local slope of a dial law (octaves per division) for the KEY row
  static double slope(const double* t, int n, double dial)
  {
    const double d = clampd(dial, 0.25, 9.75);
    return std::log2(dialTableLog(t, n, d + 0.25) / dialTableLog(t, n, d - 0.25)) / 0.5;
  }

  // columns
  enum
  {
    A, C, D, E, F, H, I, J, K, L, N, O, P,
    F2In, HpIn, E2In, E3In, R2A, R2B, Sl1In, Sl2In, CmbIn, FldIn,
    O4F, O5F, O6F, F2F, HpF, CmbF, E2Dec, E3Dec,
    O1Sh, O2Sh, O3Sh, O4Sh, O5Sh, F1Resp, F2Resp, HpResp, NzCol, CmbFb, FldGain, RndRate
  };
  // control of the extension dials (docs/05, H-EXT2): one division per volt,
  // inverted like the AKS columns (a positive voltage lowers the frequency;
  // the trapezoid, which falls from its rest, raises it)
  static constexpr double kExtDivPerVolt = -1.0;

  void tick(double inL, double inR, double& yL, double& yR)
  {
    // ---- rows (module outputs of the previous sample)
    double rowSrc[kXRows];
    rowSrc[0] = mod[0]; rowSrc[1] = mod[1];
    for (int p = 0; p < 4; ++p)
    {
      const PairRow& q = pairRows()[p];
      rowSrc[q.row] = (half[p][0] * mod[q.m0] / ra[p][0] + half[p][1] * mod[q.m1] / ra[p][1]) * lastRrow[q.row];
    }
    for (int i = 0; i < kPotRows; ++i)
    {
      const PotRow& q = potRows()[i];
      rowSrc[q.row] = q.m >= 0 ? lvl[q.row] * mod[q.m] : 0.0;
    }
    rowSrc[7] = lvl[7] * InputAmp::process(inL);
    rowSrc[8] = lvl[8] * InputAmp::process(inR);
    rowSrc[13] = keySemis / 12.0 * 0.25;     // KEY on non-frequency columns: 0.25 V / octave (H-MIDI2)
    rowSrc[14] = 3.0 * wheel; rowSrc[15] = 3.0 * pressure;
    rowSrc[28] = mod[27]; rowSrc[29] = mod[28];
    rowSrc[33] = 3.0 * velocity;
    rowSrc[34] = nHeld > 0 ? 3.0 : 0.0;
    rowSrc[35] = 3.0 * breath; rowSrc[36] = 3.0 * foot;
    double c[kXCols];
    matrix.process(rowSrc, c);
    // KEY on the frequency columns: dial shift, one semitone per semitone
    auto keyAmt = [&](int col) { return prog.pin[13][col] == kPinKnob ? double(prog.pinAmt[13][col]) : 1.0; };
    auto keyShift = [&](int col, const double* t, int n, double dial) {
      if (!prog.pin[13][col]) return 0.0;
      c[col] -= matrix.coef(col, 13) * rowSrc[13];
      return keyAmt(col) * keySemis / 12.0 / std::max(slope(t, n, dial), 0.05);
    };
    auto keyShiftExt = [&](int col) {        // extension laws: one octave per division
      if (!prog.pin[13][col]) return 0.0;
      c[col] -= matrix.coef(col, 13) * rowSrc[13];
      return keyAmt(col) * keySemis / 12.0;
    };
    auto ext = [&](int col) { return kExtDivPerVolt * (c[col] - columnLoad(col).rest); };
    // ---- oscillators
    {
      static const int fk[6] = {k_o1Freq, k_o2Freq, k_o3Freq, k_o4Freq, k_o5Freq, k_o6Freq};
      static const int sk[6] = {k_o1Shape, k_o2Shape, k_o3Shape, k_o4Shape, k_o5Shape, k_o6Shape};
      static const int fc[6] = {I, J, K, O4F, O5F, O6F};
      static const int sc[6] = {O1Sh, O2Sh, O3Sh, O4Sh, O5Sh, -1};
      static const int mo[6] = {2, 4, 6, 13, 15, 17};
      static const double rest[3] = {tables::kOsc1ColRest, tables::kOsc2ColRest, tables::kOsc3ColRest};
      static const double dpv[3] = {tables::kOsc1DivPerVolt, tables::kOsc2DivPerVolt, tables::kOsc3DivPerVolt};
      static const int am[6] = {kOsc1M, kOsc2M, kOsc3M, kOsc4M, kOsc5M, kOsc6M};
      for (int i = 0; i < 6; ++i)
      {
        if (!active[am[i]]) continue;
        const double d = effKnob[fk[i]];
        const double s = keyShift(fc[i], osc[i].law(), tables::kOscDials, d);
        const double shape = effKnob[sk[i]] + (sc[i] >= 0 ? ext(sc[i]) : 0.0);
        osc[i].process(d + s + (c[fc[i]] - rest[i % 3]) * dpv[i % 3], shape, mod[mo[i]], mod[mo[i] + 1]);
      }
    }
    // ---- noise
    if (active[kNoiseM]) mod[8] = noise[0].process(effKnob[k_nzColour] + ext(NzCol));
    if (active[kNoise2M]) mod[19] = noise[1].process(effKnob[k_n2Colour]);
    // ---- filters
    if (active[kFiltM])
    {
      const double df = effKnob[k_fFreq];
      const double sf = keyShift(N, flt[0].law(), tables::kFltDials, df);
      flt[0].process(c[H], df + sf + (c[N] - tables::kFltColRest) * tables::kFltDivPerVolt,
                     effKnob[k_fResp] + ext(F1Resp), mod[9]);
    }
    if (active[kFilt2M])
    {
      const double df = effKnob[k_f2Freq];
      const double sf = keyShift(F2F, flt[1].law(), tables::kFltDials, df);
      flt[1].process(c[F2In], df + sf + (c[F2F] - tables::kFltColRest) * tables::kFltDivPerVolt,
                     effKnob[k_f2Resp] + ext(F2Resp), mod[20]);
    }
    if (active[kHpM])
      mod[21] = hpf.process(c[HpIn], effKnob[k_hpFreq] + keyShiftExt(HpF) + ext(HpF), effKnob[k_hpResp] + ext(HpResp));
    // ---- envelopes (control at host / kEnvDiv, shared phase)
    {
      static const int kn[3][4] = {{k_eAttack, k_eOn, k_eDecay, k_eOff}, {k_e2Attack, k_e2On, k_e2Decay, k_e2Off},
                                   {k_e3Attack, k_e3On, k_e3Decay, k_e3Off}};
      static const int colDec[3] = {L, E2Dec, E3Dec}, colIn[3] = {D, E2In, E3In}, mo[3] = {10, 22, 24};
      static const int am[3] = {kEnvM, kEnv2M, kEnv3M};
      for (int e = 0; e < 3; ++e)
      {
        if (!active[am[e]]) continue;
        if (envSub == 0)
          env[e].control(effKnob[kn[e][0]], effKnob[kn[e][1]], effKnob[kn[e][2]], effKnob[kn[e][3]], c[colDec[e]],
                         button[e] || pulse[e] > 0);
        env[e].audio(c[colIn[e]], mod[mo[e]], mod[mo[e] + 1]);
      }
      if (++envSub >= factorFor(curQ) * kEnvDiv) envSub = 0;
      for (int& p : pulse)
        if (p > 0) --p;
    }
    // ---- ring modulators
    if (active[kRingM]) mod[12] = ring[0].process(c[E], c[F]);
    if (active[kRing2M]) mod[26] = ring[1].process(c[R2A], c[R2B]);
    // ---- slew limiters, random, comb, folder
    if (active[kSlew1M]) mod[27] = slew[0].process(c[Sl1In], effKnob[k_sl1Rate]);
    if (active[kSlew2M]) mod[28] = slew[1].process(c[Sl2In], effKnob[k_sl2Rate]);
    if (active[kRndM]) mod[29] = rnd.process(effKnob[k_rndRate] + ext(RndRate), effKnob[k_rndGlide]);
    if (active[kCombM])
      mod[30] = comb.process(c[CmbIn], effKnob[k_cmbFreq] + keyShiftExt(CmbF) + ext(CmbF),
                             effKnob[k_cmbFb] + ext(CmbFb), effKnob[k_cmbDamp]);
    if (active[kFoldM]) mod[31] = folder.process(c[FldIn], effKnob[k_fldFold] + ext(FldGain), effKnob[k_fldSym]);
    // ---- output channels
    double j1, j2;
    out[0].process(c[A], effKnob[k_out1Level], effKnob[k_out1Filter], c[O], mod[0], j1);
    out[1].process(c[C], effKnob[k_out2Level], effKnob[k_out2Filter], c[P], mod[1], j2);
    // signal outputs (J7 left, J8 right), 0 dBFS = 1 V (H-OUT3)
    yL = pan.l[0] * j1 + pan.l[1] * j2;
    yR = pan.r[0] * j1 + pan.r[1] * j2;
  }

  double host = 48000.0, fs = 192000.0;
  int curQ = -1;
  Decimator dec[3][2];
  Oscillator osc[6];
  Filter flt[2];
  Envelope env[3];
  Noise noise[2];
  RingMod ring[2];
  HpFilter hpf;
  Slew slew[2];
  Random rnd;
  Comb comb;
  Folder folder;
  Drive drive[2];
  OutputChannel out[2];
  PanNetwork pan;
  Matrix matrix;
  double effKnob[kNumKnobs] = {};
  // profile (component draws)
  Profile profile;
  long curProfile = -1;
  double oscDev[6][tables::kSensOscN] = {};
  double oscTrim[6] = {};     // alignment trims from mid travel: PR15, PR19, PR21 (and copies)
  double oscScale[6] = {};    // scale alignment (ohm): R290 (osc 1), PR20 from mid (osc 2)
  double fltTrim[2] = {};     // PR6
  double gateScale[2] = {1.0, 1.0};   // Q26 gate divider R89 / R90 against nominal
  double ladderU[2] = {};     // filter ladder imbalance (V)
  double rowPot[kXRows];
  double pairSer[4][2] = {{3.3e3, 2.7e3}, {2.7e3, 2.7e3}, {3.3e3, 2.7e3}, {2.7e3, 2.7e3}};
  double inSer[2] = {220.0, 220.0};
  double pinR[2][kXRows][kXCols];
  double lvl[kXRows] = {}, half[4][2] = {}, ra[4][2] = {{1, 1}, {1, 1}, {1, 1}, {1, 1}};
  static constexpr int kMods = 32;
  double mod[kMods] = {};   // module outputs (previous sample)
  uint8_t lastPin[kXRows][kXCols];
  float lastAmt[kXRows][kXCols] = {};
  double lastRrow[kXRows];
  double lastInL = 0.0, lastInR = 0.0;
  static constexpr int kEnvDiv = 4;     // envelope control at host / 4
  int envSub = 0;
  enum
  {
    kOsc1M, kOsc2M, kOsc3M, kNoiseM, kFiltM, kEnvM, kRingM,
    kOsc4M, kOsc5M, kOsc6M, kNoise2M, kFilt2M, kHpM, kEnv2M, kEnv3M, kRing2M,
    kSlew1M, kSlew2M, kRndM, kCombM, kFoldM, kNumM
  };
  bool active[kNumM] = {};
  // MIDI state
  int held[32] = {}, nHeld = 0, curNote = 48, pulse[3] = {};
  bool button[3] = {};
  double velocity = 0.0, bend = 0.0, wheel = 0.0, pressure = 0.0, breath = 0.0, foot = 0.0, keySemis = 0.0;
};

} // namespace ems
