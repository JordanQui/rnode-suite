#include "Toms.h"

#include <cmath>

namespace tom
{

// ===========================================================================
// Catalogue: ~drumSynthCatalog of the tom engines (labels, ranges, defaults
// and warps of the MDM1 sliders, pitch reference)
// ===========================================================================

const std::vector<EngineSpec>& engineSpecs()
{
  static const KParam pitchDecay3{"pitchDecay", "Pitch Dec", 0.0001, 0.3, 0.08, true, uSec, "Time of the pitch drop"};
  auto pDec = [](Real max, Real def) {
    return KParam{"pitchDecay", "Pitch Dec", 0.0001, max, def, true, uSec, "Time of the pitch drop"};
  };
  auto pAmt = [](Real def) {
    return KParam{"pitchAmt", "Pitch Amt", 0., 32., def, false, uOct, "Start of the pitch drop above the note"};
  };
  static const std::vector<EngineSpec> specs = {
    {"Tom", "SYNTH", "Analogue tom: sine with a pitch drop, band-passed noise click", false, 150., kRefNote, true,
     false, 2., 0.001, -4.,
     {{"decay", "Decay", 0.1, 2., 0.3, false, uSec, "Release (gate envelope)"},
      pAmt(1.5),
      pDec(0.3, 0.08),
      {"click", "Click", 0., 1., 0.2, false, uAmt, "Level of the stick click"}}},

    {"606 Tom", "DRUM MACHINE", "TR-606: simple transistor tom, steep sweep, soft drive", false, 150., kRefNote, true,
     false, 2., 0.001, -8.,
     {{"decay", "Decay", 0.1, 1.5, 0.25, false, uSec, "Release (gate envelope)"}, pAmt(2.5), pDec(0.3, 0.04)}},

    {"707 Tom", "DRUM MACHINE", "TR-707: digital and punchy, drive and attack click", false, 150., kRefNote, true,
     false, 2., 0.001, -5.,
     {{"decay", "Decay", 0.1, 1.5, 0.28, false, uSec, "Release (gate envelope)"},
      pAmt(2.),
      pDec(0.3, 0.05),
      {"click", "Click", 0., 1., 0.3, false, uAmt, "Level of the attack click"},
      {"drive", "Drive", 0.5, 4., 1.4, false, uMul, "tanh drive"}}},

    {"808 Tom", "DRUM MACHINE", "TR-808: long musical sine, tone saturation", false, 150., kRefNote, true, false, 2.,
     0.001, -4.,
     {{"decay", "Decay", 0.1, 2., 0.5, false, uSec, "Release (gate envelope)"},
      {"tone", "Tone", 0., 1., 0.5, false, uAmt, "Saturation of the sine (level compensated)"},
      pAmt(2.5),
      pDec(0.4, 0.06)}},

    {"909 Tom", "DRUM MACHINE", "TR-909: aggressive, high-passed attack noise", false, 150., kRefNote, true, false, 2.,
     0.001, -4.,
     {{"decay", "Decay", 0.1, 1.5, 0.3, false, uSec, "Release (gate envelope)"},
      {"attack", "Attack", 0., 1., 0.35, false, uAmt, "Level of the attack noise"},
      pAmt(5.),
      pDec(0.3, 0.045),
      {"tone", "Tone", 0., 1., 0.5, false, uAmt, "High-pass of the attack noise (300 Hz .. 3 kHz)"},
      {"drive", "Drive", 0.5, 4., 1.6, false, uMul, "tanh drive"}}},

    {"Phys Tom", "PHYSICAL", "Circular membrane modes, stick, cylindrical shell", false, 150., kRefNote, true, false, 2.,
     0.001, -4.,
     {{"decay", "Decay", 0.1, 3., 0.4, false, uSec, "Release and ring of the modes"},
      {"tension", "Tension", 0., 1., 0.5, false, uAmt, "Skin stiffness: stretches and shortens the upper modes"},
      {"stick", "Stick", 0., 1., 0.5, false, uAmt, "0 = soft mallet, 1 = hard stick (short contact, noise)"},
      {"shell", "Shell", 0., 1., 0.3, false, uAmt, "Shell resonance (comb)"},
      {"strikePos", "Position", 0., 1., 0.2, false, uAmt, "0 = centre, 1 = edge (asymmetric modes)"}}},

    {"SH4d Tom", "SYNTH", "Roland SH-4d style: FM pitch sweep, modern digital tom", false, 150., kRefNote, true, false,
     2., 0.001, -5.,
     {{"decay", "Decay", 0.1, 2., 0.25, false, uSec, "Release (gate envelope)"},
      {"fmRatio", "Ratio", 0.5, 6., 2., false, uMul, "Modulator / carrier ratio"},
      {"fmAmt", "FM Amt", 0., 8., 3., false, uAmt, "FM index at the hit"},
      {"fmDecay", "FM Dec", 0.0001, 0.3, 0.08, true, uSec, "Decay of the FM and of the sweep"},
      pAmt(1.5),
      {"click", "Click", 0., 1., 0.3, false, uAmt, "Level of the click"}}},

    {"MD EFM SD", "SYNTH", "Elektron MachineDrum EFM: inharmonic FM body + filtered noise", false, 280., 60, true, false,
     2., 0.001, -6.,
     {{"decay", "Decay", 0.03, 0.5, 0.15, false, uSec, "Release (gate envelope)"},
      {"fmRatio", "Ratio", 0.5, 8., 3., false, uMul, "Modulator / carrier ratio"},
      {"fmAmt", "FM Amt", 0., 5., 2.5, false, uAmt, "FM index at the hit"},
      {"fmDecay", "FM Dec", 0.0001, 0.2, 0.04, true, uSec, "Decay of the FM index"},
      {"snappy", "Snap", 0., 1., 0.5, false, uAmt, "FM body <> filtered noise"}}},

    {"Membr Tom", "PHYSICAL", "2D waveguide mesh (MembraneCircle): the tension sets the pitch", false, 0., kRefNote,
     false, false, 2., 0.001, -4.,
     {{"tension", "Tension", 0.001, 0.35, 0.05, true, uAmt, "Stiffness of the mesh = pitch (the key retunes it)"},
      {"loss", "Loss", 0.99, 0.99999, 0.99999, false, uRatio, "Damping of the mesh: length of the tail"},
      {"decay", "Decay", 0.1, 3., 0.6, false, uSec, "Release (gate envelope)"},
      {"stick", "Stick", 0., 1., 0.5, false, uAmt, "0 = felt mallet (broad), 1 = wooden stick (dry noise)"},
      {"tone", "Tone", 0., 1., 0.5, false, uAmt, "Centre of the colouring band-pass (120 Hz .. 3 kHz)"},
      {"drive", "Drive", 0.5, 4., 1.5, false, uMul, "tanh drive"}}},

    {"Bessel Tom", "PHYSICAL", "Exact modes of an ideal membrane (Bessel zeros), detune and drift", false, 150., kRefNote,
     true, false, 2., 0.001, -4.,
     {{"decay", "Decay", 0.05, 4., 0.5, false, uSec, "Release and ring of the fundamental"},
      {"detune", "Detune", 0., 1., 0., false, uAmt, "Random detuning of the modes, growing with the order"},
      {"drift", "Drift", 0., 1., 0., false, uAmt, "0 = drawn at the hit, 1 = wandering while it rings"},
      {"driftRate", "Drift Rate", 0.05, 40., 5., true, uHz, "Speed of the wandering"},
      {"bright", "Bright", 0., 1., 0.5, false, uAmt, "How long the upper modes ring"},
      {"strikePos", "Position", 0., 1., 0.3, false, uAmt, "0 = centre (m = 0 modes only), 1 = edge (all)"},
      {"stick", "Stick", 0., 1., 0.5, false, uAmt, "0 = soft mallet, 1 = hard stick"}}},

    {"MI Elem Tom", "MUTABLE", "Mutable Elements: mallet striking the modal resonator (stereo)", true, 45., kRefNote,
     true, true, 4., 0.001, -5.,
     {{"decay", "Decay", 0.1, 4., 0.6, false, uSec, "Release of the gate envelope"},
      {"strength", "Strength", 0., 1., 0.6, false, uAmt, "STRENGTH: accent of the exciter (velocity target)"},
      {"geom", "Geometry", 0., 1., 0.25, false, uAmt, "GEOMETRY: string > plate > membrane > bell"},
      {"bright", "Bright", 0., 1., 0.5, false, uAmt, "BRIGHTNESS of the resonator"},
      {"damp", "Damping", 0., 1., 0.7, false, uAmt, "DAMPING of the resonator"},
      {"pos", "Position", 0., 1., 0.2, false, uAmt, "POSITION of the strike"},
      {"mallet", "Mallet", 0., 1., 0.5, false, uAmt, "MALLET: felt > wood > hard mallet"}}},

    {"MI Rings Tom", "MUTABLE", "Mutable Rings: modal resonator, internal exciter (stereo)", true, 48., kRefNote, true,
     true, 4., 0.001, -5.,
     {{"decay", "Decay", 0.1, 4., 0.6, false, uSec, "Release of the gate envelope"},
      {"struct", "Structure", 0., 1., 0.35, false, uAmt, "STRUCTURE: harmonic > bell > membrane"},
      {"bright", "Bright", 0., 1., 0.5, false, uAmt, "BRIGHTNESS of the internal exciter (velocity target)"},
      {"damp", "Damping", 0., 1., 0.7, false, uAmt, "DAMPING"},
      {"pos", "Position", 0., 1., 0.25, false, uAmt, "POSITION of the excitation"},
      {"model", "Model", 0., 5., 0., false, uInt, "0 modal, 1 sympathetic strings, 2 string, 3 FM, 4 chords, 5 string + rev"}}},

    {"Plaits Tom", "MUTABLE", "Mutable Plaits modal resonator (engine 12), LPG level", true, 45., kRefNote, true, false,
     2., 0.001, -6.,
     {{"harm", "Harm", 0., 1., 0.4, false, uAmt, "HARMONICS: inharmonicity of the modes"},
      {"timbre", "Timbre", 0., 1., 0.5, false, uAmt, "TIMBRE: excitation"},
      {"morph", "Morph", 0., 1., 0.5, false, uAmt, "MORPH: position / brightness"},
      {"decay", "Decay", 0., 1., 0.5, false, uAmt, "Plaits decay, and gate release 0.1 .. 3 s"},
      {"lpgColour", "LPG", 0., 1., 0.5, false, uAmt, "LPG colour"},
      {"level", "Level", 0., 1., 1., false, uAmt, "LEVEL: opens the LPG, darker and softer (velocity target)"}}},

    {"Braids Tom", "MUTABLE", "Mutable Braids DRUM (model 33): struck membrane partials, lo-fi stage", true, 45.,
     kRefNote, true, false, 4., 0., -6.,
     {{"timbre", "Decay", 0., 1., 0.5, false, uAmt, "TIMBRE: damping of the partials"},
      {"color", "Bright", 0., 1., 0.4, false, uAmt, "COLOR: brightness / noise"},
      {"release", "Release", 0.01, 4., 1.5, true, uSec, "Release of the gate envelope"},
      {"decim", "Decim", 1., 32., 1., false, uInt, "Sample rate decimation (1 = clean)"},
      {"bits", "Bits", 0., 6., 0., false, uBits, "Bit reduction: 16, 12, 8, 5, 4, 3, 2 bits"},
      {"ws", "Shape", 0., 1., 0., false, uAmt, "Signature waveshaper of the module"}}},

    {"Modo Tom", "PHYSICAL", "MODO acoustic tom: two tuned heads, deep shell, skin pitch drop", false, 140., 60, true,
     false, 4., 0., -4.,
     {{"decay", "Decay", 0.05, 4., 0.7, false, uSec, "Release and ring of every part"},
      {"reso", "Reso", 0., 1., 0.5, false, uAmt, "Tuning of the resonant head (and beating of the two heads)"},
      {"muffle", "Muffle", 0., 1., 0.3, false, uAmt, "Damping of the heads"},
      {"shell", "Shell", 0., 1., 0.4, false, uAmt, "Deep shell resonance"},
      {"stick", "Stick", 0., 1., 0.5, false, uAmt, "0 = soft, long contact, 1 = hard stick (grain)"},
      {"strikePos", "Position", 0., 1., 0.35, false, uAmt, "0 = centre (fundamental), 1 = edge (upper modes)"},
      {"pitchAmt", "Pitch Amt", 0., 8., 0.6, false, uOct, "Pitch drop of the skin after the hit"},
      {"pitchDecay", "Pitch Dec", 0.00001, 0.5, 0.05, true, uSec, "Time of the drop"}}},
  };
  (void)pitchDecay3;
  return specs;
}

Real slotValue(const KParam& p, Real pos)
{
  pos = clampf(pos, 0., 1.);
  return p.expo ? p.min * std::pow(p.max / p.min, pos) : p.min + pos * (p.max - p.min);
}

Real slotPosition(const KParam& p, Real v)
{
  v = clampf(v, p.min, p.max);
  return p.expo ? std::log(v / p.min) / std::log(p.max / p.min) : (v - p.min) / (p.max - p.min);
}

Real gateRelease(int engine, const Real* v)
{
  switch (engine)
  {
    case kPlaitsTom: return linlin(v[3], 0., 1., 0.1, 3.);
    case kBraidsTom: return v[2];
    case kMembrTom: return v[2];
    default: return v[0];
  }
}

// ===========================================================================
// DSP: one function per SynthDef
// ===========================================================================

void startTom(int engine, Kit& k, const Ctx& c, Rng& rng)
{
  for (auto& o : k.osc) o.reset();
  for (auto& e : k.env) e.reset();
  k.kr.reset();
  for (auto& f : k.flt) f.reset();
  for (auto& r : k.rz) r.reset();
  k.clock.reset();
  k.leak.setRate(c.sr);
  k.leak.reset();
  k.impulse = k.islandImpulse = true;
  k.gate = true;
  k.liveHz = 0.;
  k.island.setRate(c.sr);
  k.island.reset();
  switch (engine)
  {
    case kPhysTom:
    case kModoTom: k.comb.reset(); break;
    case kBesselTom:
      for (int i = 0; i < 12; ++i)
      {
        k.rnd[i] = rng.bipolar(); // Rand(-1, 1), drawn when the Synth starts
        k.lfn[i].reset(rng);
      }
      break;
    case kMembrTom:
      k.mesh.reset();
      k.meshHpf.reset();
      k.meshEnv.reset();
      break;
    case kElemTom: k.elements.start(); break;
    case kRingsTom: k.rings.start(); break;
    case kPlaitsTom: k.plaits.start(); break;
    case kBraidsTom: k.braids.start(); break;
    default: break;
  }
}

namespace
{

inline Real white(Rng& r, const Ctx& c) { return r.bipolar() * c.noiseGain; }
inline Real impulse(bool& flag)
{
  if (!flag) return 0.;
  flag = false;
  return 1.;
}

// \drumTomAnalog — sine + pitch drop, band-passed noise click
void tomAnalog(Kit& k, const Ctx& c, Rng& rng, const HitInput& in, Real* out, int n)
{
  const Real* v = in.v;
  const Real pitchAmt = v[1], pitchDecay = v[2], click = v[3];
  const Real tune = in.pitch, f0 = clampf(tune, 30., 800.), amp = in.amp;
  k.flt[0].setBpf(clampf(tune * 15., 500., 5000.), 0.8, c.sr);
  Real hz = f0;
  for (int i = 0; i < n; ++i)
  {
    const Real pe = k.env[0].next(0., pitchDecay, -6., c.dt);
    hz = f0 * (1. + pe * pitchAmt);
    const Real s = k.osc[0].next(hz, c.dt);
    const Real cl = k.flt[0].bpf(white(rng, c)) * k.kr.next(0.0002, 0.008, -4., c.sr) * click;
    out[i] = s * in.env[i] * amp * 1.5 + cl * amp * 2.;
  }
  k.liveHz = hz;
}

// \drumTom606 — steep sweep, tanh
void tom606(Kit& k, const Ctx& c, Rng&, const HitInput& in, Real* out, int n)
{
  const Real* v = in.v;
  const Real f0 = clampf(in.pitch, 50., 600.), logB = std::log(1. + v[1]), pitchDecay = v[2];
  Real hz = f0;
  for (int i = 0; i < n; ++i)
  {
    const Real pe = k.env[0].next(0., pitchDecay, -10., c.dt);
    hz = f0 * std::exp(logB * pe);
    out[i] = std::tanh(k.osc[0].next(hz, c.dt) * 2.) * in.env[i] * in.amp;
  }
  k.liveHz = hz;
}

// \drumTom707 — sweep, drive, band-passed click
void tom707(Kit& k, const Ctx& c, Rng& rng, const HitInput& in, Real* out, int n)
{
  const Real* v = in.v;
  const Real logB = std::log(1. + v[1]), pitchDecay = v[2], click = v[3], drive = v[4];
  const Real f0 = clampf(in.pitch, 50., 600.), amp = in.amp;
  k.flt[0].setBpf(clampf(in.pitch * 18., 600., 5000.), 0.7, c.sr);
  Real hz = f0;
  for (int i = 0; i < n; ++i)
  {
    const Real pe = k.env[0].next(0., pitchDecay, -7., c.dt);
    hz = f0 * std::exp(logB * pe);
    const Real s = k.osc[0].next(hz, c.dt);
    const Real cl = k.flt[0].bpf(white(rng, c)) * k.kr.next(0.0002, 0.007, -4., c.sr) * click;
    out[i] = std::tanh(s * in.env[i] * amp * drive) + cl * amp * 1.5;
  }
  k.liveHz = hz;
}

// \drumTom808 — long sine, compensated tone saturation
void tom808(Kit& k, const Ctx& c, Rng&, const HitInput& in, Real* out, int n)
{
  const Real* v = in.v;
  const Real tone = v[1], pitchAmt = v[2], pitchDecay = v[3];
  const Real f0 = clampf(in.pitch, 30., 600.), sat = 1. + tone * 1.5;
  Real hz = f0;
  for (int i = 0; i < n; ++i)
  {
    const Real pe = k.env[0].next(0., pitchDecay, -6., c.dt);
    hz = f0 * (1. + pe * pitchAmt);
    const Real s = std::tanh(k.osc[0].next(hz, c.dt) * sat) / sat;
    out[i] = s * in.env[i] * in.amp * 1.5;
  }
  k.liveHz = hz;
}

// \drumTom909 — sweep, drive, high-passed attack noise
void tom909(Kit& k, const Ctx& c, Rng& rng, const HitInput& in, Real* out, int n)
{
  const Real* v = in.v;
  const Real attack = v[1], pitchAmt = v[2], pitchDecay = v[3], tone = v[4], drive = v[5];
  const Real f0 = clampf(in.pitch, 30., 600.), amp = in.amp;
  k.flt[0].setHpf(linexp(tone, 0., 1., 300., 3000.), c.sr);
  Real hz = f0;
  for (int i = 0; i < n; ++i)
  {
    const Real pe = k.env[0].next(0., pitchDecay, -5., c.dt);
    hz = f0 * (1. + pe * pitchAmt);
    const Real s = k.osc[0].next(hz, c.dt);
    const Real cl = k.flt[0].hpf(white(rng, c)) * k.kr.next(0.0001, 0.010, -4., c.sr) * attack;
    out[i] = std::tanh(s * in.env[i] * amp * drive) + cl * amp * 2.;
  }
  k.liveHz = hz;
}

// \drumTomPhys — membrane modes struck by a stick, shell comb
void tomPhys(Kit& k, const Ctx& c, Rng& rng, const HitInput& in, Real* out, int n)
{
  static const Real ratios[6] = {1.0, 1.593, 2.136, 2.295, 2.653, 2.917};
  static const Real syms[6] = {1., 0., 0., 1., 0., 0.};
  const Real* v = in.v;
  const Real decay = v[0], tension = v[1], stick = v[2], shell = v[3], strikePos = v[4];
  const Real tune = in.pitch, amp = in.amp;
  const Real stiff = linlin(tension, 0., 1., 0., 0.10);
  const Real sWidth = linlin(stick, 0., 1., 0.010, 0.0005);
  const Real decPow = linlin(tension, 0., 1., 1.0, 2.5);
  Real a[6];
  for (int m = 0; m < 6; ++m)
  {
    const Real r = ratios[m], s = syms[m];
    k.rz[m].set(clampf(tune * r * (1. + stiff * r * r), 5., 18000.), clampf(decay / std::pow(r, decPow), 0.02, 6.), c.sr);
    a[m] = s * linlin(strikePos, 0., 1., 1., 0.5) + (1. - s) * linlin(strikePos, 0., 1., 0.05, 1.);
  }
  k.flt[0].setHpf(linexp(stick, 0.001, 1., 200., 2000.), c.sr);
  const Real shellTime = clampf(0.5 / (tune * 2.2), 0.001, 0.025);
  for (int i = 0; i < n; ++i)
  {
    // a continuous excitation: weighted by 48k / rate, the modes ring the
    // same at any engine rate
    const Real excite = (k.env[0].next(sWidth * 0.3, sWidth, -6., c.dt)
                         + k.flt[0].hpf(white(rng, c)) * k.env[1].next(0.0001, sWidth, -4., c.dt) * stick * 0.4)
                        * c.r48;
    Real body = 0.;
    for (int m = 0; m < 6; ++m) body += k.rz[m].next(excite) * a[m];
    body /= 6.;
    const Real shellSig = k.comb.next(body, shellTime, decay * shell, c.sr) * shell * 0.5;
    out[i] = (body + shellSig) * in.env[i] * amp * 3.;
  }
  k.liveHz = tune;
}

// \drumSh4dTom — FM pitch sweep, click
void sh4dTom(Kit& k, const Ctx& c, Rng& rng, const HitInput& in, Real* out, int n)
{
  const Real* v = in.v;
  const Real fmRatio = v[1], fmAmt = v[2], fmDecay = v[3], pitchAmt = v[4], click = v[5];
  const Real t = clampf(in.pitch, 30., 600.), amp = in.amp;
  k.flt[0].setBpf(clampf(in.pitch * 14., 400., 5000.), 0.7, c.sr);
  Real hz = t;
  for (int i = 0; i < n; ++i)
  {
    const Real fe = k.env[0].next(0., fmDecay, -6., c.dt);
    const Real mod = k.osc[1].next(t * fmRatio, c.dt) * fe * fmAmt * t * 0.25;
    hz = t * (1. + fe * pitchAmt);
    const Real s = k.osc[0].next(hz + mod, c.dt);
    const Real cl = k.flt[0].bpf(white(rng, c)) * k.kr.next(0.0001, 0.007, -4., c.sr) * click;
    out[i] = std::tanh(s * in.env[i] * amp * 1.5) + cl * amp * 1.5;
  }
  k.liveHz = hz;
}

// \drumMdEfmSd — inharmonic FM body + band-passed noise
void mdEfmSd(Kit& k, const Ctx& c, Rng& rng, const HitInput& in, Real* out, int n)
{
  const Real* v = in.v;
  const Real decay = v[0], fmRatio = v[1], fmAmt = v[2], fmDecay = v[3], snappy = v[4];
  const Real t = clampf(in.pitch, 80., 800.), amp = in.amp;
  k.flt[0].setHpf(t * 0.8, c.sr);
  k.flt[1].setBpf(t * 8., 1.2, c.sr);
  for (int i = 0; i < n; ++i)
  {
    const Real ne = k.kr.next(0.001, decay * 0.9, -4., c.sr);
    const Real fe = k.env[0].next(0., fmDecay, -8., c.dt);
    const Real mod = k.osc[1].next(t * fmRatio, c.dt) * fe * fmAmt * t;
    const Real body = k.osc[0].next(t + mod, c.dt);
    const Real noise = k.flt[1].bpf(k.flt[0].hpf(white(rng, c)) * ne);
    out[i] = std::tanh((body * (1. - snappy) + noise * snappy) * in.env[i] * amp * 2.);
  }
  k.liveHz = t;
}

// \drumTomMembrane — MembraneCircle at 48 kHz, LeakDC, colour band-pass,
// drive. The MDM1 has no pitch for it: the key retunes the tension
// (frequency of the mesh ~ tension), C1 = the MDM1.
void tomMembrane(Kit& k, const Ctx& c, Rng& rng, const HitInput& in, Real* outL, int n)
{
  const Real* v = in.v;
  const Real tension = clampf(v[0] * std::exp2(in.semis / 12.), 0.0001, 0.5), loss = clampf(v[1], 0.9, 0.99999);
  const Real stick = v[3], tone = v[4], drive = v[5];
  const Real sWidth = linlin(stick, 0., 1., 0.012, 0.0006);
  k.meshHpf.setHpf(linexp(stick, 0.001, 1., 200., 3000.), Real(kIslandRate));
  k.flt[0].setBpf(linexp(tone, 0., 1., 120., 3000.), 1.2, c.sr);
  auto render = [&](Real* L, Real* R) {
    for (int i = 0; i < kScBlock; ++i)
    {
      const Real excite = impulse(k.islandImpulse)
                          + k.meshHpf.hpf(rng.bipolar()) * k.meshEnv.next(0.0001, sWidth, -4., 1. / kIslandRate) * stick
                                * 0.5;
      L[i] = R[i] = k.mesh.cycle(excite, tension, loss);
    }
  };
  for (int i = 0; i < n; ++i)
  {
    Real m, unused;
    k.island.next(render, m, unused);
    Real s = k.leak.next(m);
    s = s * 0.5 + k.flt[0].bpf(s);
    outL[i] = std::tanh(s * drive * in.env[i] * in.amp * 2.);
  }
  k.liveHz = 1110. * tension; // fundamental of the mesh, measured at 48 kHz
}

// \drumTomBessel — exact modes of an ideal circular membrane
void tomBessel(Kit& k, const Ctx& c, Rng& rng, const HitInput& in, Real* out, int n)
{
  static const Real ratios[12] = {1.0, 1.5934, 2.1355, 2.2954, 2.6531, 2.9173,
                                  3.1555, 3.5001, 3.5985, 3.6475, 4.0590, 4.2305};
  static const int orders[12] = {0, 1, 2, 0, 3, 1, 4, 2, 0, 5, 3, 1};
  const Real* v = in.v;
  const Real decay = v[0], detune = v[1], drift = v[2], rate = clampf(v[3], 0.01, 60.), bright = v[4],
             pos = clampf(v[5], 0., 1.), stick = v[6];
  const Real tune = in.pitch, amp = in.amp;
  const Real sWidth = linlin(stick, 0., 1., 0.010, 0.0005);
  const Real decPow = linlin(bright, 0., 1., 2.5, 0.5);
  Real a[12];
  for (int i = 0; i < 12; ++i)
  {
    const int m = orders[i];
    a[i] = (m == 0 ? linlin(pos, 0., 1., 1., 0.45) : std::pow(pos, 0.6 + m * 0.3)) / (1. + i * 0.28);
  }
  k.flt[0].setHpf(linexp(stick, 0.001, 1., 200., 2000.), c.sr);
  for (int s = 0; s < n; ++s)
  {
    int len = 0;
    const bool first = k.clock.left == 0 && k.clock.acc == 0.0;
    if (k.clock.tick(c.sr, len))
      for (int i = 0; i < 12; ++i)
      {
        const Real wander = k.lfn[i].next(rate * (0.7 + i * 0.11), rng);
        const Real offset = k.rnd[i] * (1. - drift) + wander * drift;
        const Real spread = detune * (0.015 + i * 0.014);
        const Real f = clampf(tune * ratios[i] * (1. + offset * spread), 5., 18000.);
        const Real d = clampf(decay / std::pow(ratios[i], decPow), 0.01, 8.);
        if (first) k.rz[i].set(f, d, c.sr);
        else k.rz[i].target(f, d, c.sr, len);
      }
    const Real excite = (k.env[0].next(sWidth * 0.3, sWidth, -6., c.dt)
                         + k.flt[0].hpf(white(rng, c)) * k.env[1].next(0.0001, sWidth, -4., c.dt) * stick * 0.4)
                        * c.r48;
    Real body = 0.;
    for (int i = 0; i < 12; ++i) body += k.rz[i].next(excite) * a[i];
    out[s] = std::tanh(body / 12. * in.env[s] * amp * 5.);
  }
  k.liveHz = tune;
}

// \drumModoTom — batter head (split modes), resonant head, shell, stick grain
void modoTom(Kit& k, const Ctx& c, Rng& rng, const HitInput& in, Real* out, int n)
{
  static const Real modes[6] = {1.0, 1.593, 2.135, 2.295, 2.653, 2.917};
  static const Real resoRatios[3] = {1.0, 1.593, 2.295};
  const Real* v = in.v;
  const Real decay = v[0], reso = v[1], muffle = v[2], shell = v[3], stick = v[4], strikePos = v[5], pitchAmt = v[6],
             pitchDecay = v[7];
  const Real tune = in.pitch, amp = in.amp;
  const Real damp = linlin(muffle, 0., 1., 1., 0.2);
  const Real split = linlin(reso, 0., 1., 0.006, 0.07);
  const Real width = linexp(stick, 0., 1., 0.007, 0.0004);
  const Real resoTune = linlin(reso, 0., 1., 0.8, 1.3);
  k.flt[0].setLpf(linexp(stick, 0., 1., 1500., 9000.), c.sr);
  k.flt[1].setHpf(clampf(tune * 3., 80., 8000.), c.sr);
  k.flt[2].setLpf(2500., c.sr);
  k.flt[3].setBpf(linexp(stick, 0., 1., 1800., 7000.), 0.7, c.sr);
  Real posAmps[6];
  for (int i = 0; i < 6; ++i)
  {
    const Real nulls = std::sin((i + 1) * strikePos * kPi) * 0.3;
    posAmps[i] = i == 0 ? 1. - strikePos * 0.45 : std::max(linlin(strikePos, 0., 1., 0.2, 1.) * (1. + nulls), 0.05);
  }
  const Real shellTime = clampf(0.5 / (tune * 1.8), 0.001, 0.025);
  const Real shellDecay = clampf(decay * shell * 0.35, 0.005, 2.);
  const Real attackDec = clampf(width * 4., 0.001, 0.03);
  Real hz = tune;
  for (int s = 0; s < n; ++s)
  {
    const Real pe = k.env[0].next(0., pitchDecay, -4., c.dt);
    int len = 0;
    const bool first = k.clock.left == 0 && k.clock.acc == 0.0;
    if (k.clock.tick(c.sr, len)) // the Ringz read their frequency once per block
    {
      for (int i = 0; i < 6; ++i)
      {
        const Real r = modes[i];
        const Real f = clampf(tune * r * (1. + 0.01 * r * r) * (1. + pe * pitchAmt), 25., 16000.);
        const Real d = clampf(decay * damp * 0.8 / std::pow(r, 1.3), 0.004, 4.);
        const Real lo = clampf(f * (1. - split), 25., 16000.), hi = clampf(f * (1. + split), 25., 16000.);
        if (first)
        {
          k.rz[2 * i].set(lo, d, c.sr);
          k.rz[2 * i + 1].set(hi, d, c.sr);
        }
        else
        {
          k.rz[2 * i].target(lo, d, c.sr, len);
          k.rz[2 * i + 1].target(hi, d, c.sr, len);
        }
      }
      for (int j = 0; j < 3; ++j)
      {
        const Real r = resoRatios[j];
        const Real f = clampf(tune * resoTune * r * (1. + pe * pitchAmt * 0.5), 25., 14000.);
        const Real d = clampf(decay * damp * 0.9 / r, 0.01, 4.);
        if (first) k.rz[12 + j].set(f, d, c.sr);
        else k.rz[12 + j].target(f, d, c.sr, len);
      }
    }
    hz = tune * (1. + pe * pitchAmt);
    const Real e = in.env[s];
    const Real contact = k.env[1].next(0., width, -6., c.dt);
    const Real excite =
        impulse(k.impulse) + k.flt[1].hpf(k.flt[0].lpf(white(rng, c))) * contact * 1.2 * c.r48;
    Real batter = 0.;
    for (int i = 0; i < 6; ++i) batter += (k.rz[2 * i].next(excite) + k.rz[2 * i + 1].next(excite)) * posAmps[i] * 0.5;
    batter *= 0.13;
    const Real lp = k.flt[2].lpf(batter) * 0.6 * c.r48;
    Real resoHead = 0.;
    for (int j = 0; j < 3; ++j) resoHead += k.rz[12 + j].next(lp);
    resoHead *= 0.11;
    const Real shellSig = k.comb.next(batter, shellTime, shellDecay, c.sr) * shell * 0.4;
    const Real attackSig = k.flt[3].bpf(white(rng, c)) * k.env[2].next(0., attackDec, -6., c.dt) * stick * 2.;
    const Real sig = (batter * 2.4 + resoHead * 2. + shellSig) * e + attackSig * e;
    out[s] = std::tanh(sig * amp * 1.15);
  }
  k.liveHz = hz;
}

// the Mutable wrappers: 48 kHz blocks, the gate envelope and gain of the
// SynthDef at the engine rate
void mutable_(int engine, Kit& k, const Ctx& c, const HitInput& in, Real* outL, Real* outR, int n)
{
  const Real* v = in.v;
  k.gate = in.gate;
  Real gain = in.amp;
  auto render = [&](Real* L, Real* R) {
    switch (engine)
    {
      case kElemTom: k.elements.block(v, in.pitch, k.gate, L, R); break;
      case kRingsTom: k.rings.block(v, in.pitch, L, R); break;
      case kPlaitsTom: k.plaits.block(v, in.pitch, L, R); break;
      default: k.braids.block(v, in.pitch, L, R); break;
    }
  };
  if (engine == kElemTom || engine == kRingsTom) gain *= 1.5;
  for (int i = 0; i < n; ++i)
  {
    Real l, r;
    k.island.next(render, l, r);
    outL[i] = l * in.env[i] * gain;
    outR[i] = r * in.env[i] * gain;
  }
  k.liveHz = 440. * std::exp2((in.pitch - 69.) / 12.);
  (void)c;
}

} // namespace

void renderTom(int engine, Kit& k, const Ctx& c, Rng& rng, const HitInput& in, Real* outL, Real* outR, int n)
{
  switch (engine)
  {
    case kTomAnalog: tomAnalog(k, c, rng, in, outL, n); break;
    case k606Tom: tom606(k, c, rng, in, outL, n); break;
    case k707Tom: tom707(k, c, rng, in, outL, n); break;
    case k808Tom: tom808(k, c, rng, in, outL, n); break;
    case k909Tom: tom909(k, c, rng, in, outL, n); break;
    case kPhysTom: tomPhys(k, c, rng, in, outL, n); break;
    case kSh4dTom: sh4dTom(k, c, rng, in, outL, n); break;
    case kMdEfmSd: mdEfmSd(k, c, rng, in, outL, n); break;
    case kMembrTom: tomMembrane(k, c, rng, in, outL, n); break;
    case kBesselTom: tomBessel(k, c, rng, in, outL, n); break;
    case kModoTom: modoTom(k, c, rng, in, outL, n); break;
    case kElemTom:
    case kRingsTom:
    case kPlaitsTom:
    case kBraidsTom: mutable_(engine, k, c, in, outL, outR, n); return;
    default: std::fill(outL, outL + n, 0.); break;
  }
  std::copy(outL, outL + n, outR);
}

} // namespace tom
