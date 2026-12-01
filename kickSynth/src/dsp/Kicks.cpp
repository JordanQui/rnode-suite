#include "Kicks.h"

#include <cmath>

namespace kck
{

// ===========================================================================
// Catalogue: ~drumSynthCatalog of the kick engines (labels, ranges, defaults
// and warps of the MDM1 sliders, pitch reference)
// ===========================================================================

const std::vector<EngineSpec>& engineSpecs()
{
  static const KParam clkAtk{"clkAtk", "Clk Atk", 0.00001f, 0.05f, 0.0002f, true, uSec, "Click envelope attack (~drumClickEnv)"};
  auto clkDec = [](float def) {
    return KParam{"clkDec", "Clk Dec", 0.00001f, 0.5f, def, true, uSec, "Click envelope decay (~drumClickEnv)"};
  };
  static const std::vector<EngineSpec> specs = {
    {"MI Kick", "SYNTH", "Sine, exponential sweep, FM grain on the body, filtered noise click", false, 50.f, 2.f, -4.f,
     {{"decay", "Decay", 0.05f, 2.f, 0.4f, false, uSec, "Body release (gate envelope)"},
      {"fm", "FM", 0.f, 1.f, 0.3f, false, uAmt, "FM index on the body (follows the sweep, lasts longer than it)"},
      {"click", "Click", 0.f, 1.5f, 0.3f, false, uAmt, "Level of the band-passed noise click"},
      clkAtk,
      clkDec(0.012f),
      {"drive", "Drive", 0.5f, 5.f, 1.5f, false, uMul, "tanh drive of the body"},
      {"pitchAmt", "Pitch Amt", 0.1f, 400.f, 3.f, true, uOct, "Start of the exponential sweep above the pitch"},
      {"pitchDecay", "Pitch Dec", 0.00001f, 0.8f, 0.12f, true, uSec, "Sweep time (very short + large amount = click)"},
      {"clickHpf", "Clk HP", 20.f, 8000.f, 200.f, false, uHz, "High-pass of the click"},
      {"clickLpf", "Clk LP", 200.f, 20000.f, 8000.f, false, uHz, "Low-pass of the click"}}},

    {"Membrane", "PHYSICAL", "Circular membrane modes (Bessel ratios), sweep on a sine, click", false, 60.f, 2.f, -4.f,
     {{"decay", "Decay", 0.05f, 2.f, 0.5f, false, uSec, "Release and ring of the modes"},
      {"tension", "Tension", 0.f, 1.f, 0.5f, false, uAmt, "Skin stiffness: stretches the high modes, raises and lengthens the skin"},
      {"loss", "Loss", 0.f, 1.f, 0.5f, false, uAmt, "How much faster the high modes die"},
      {"click", "Click", 0.f, 1.5f, 0.4f, false, uAmt, "Level of the band-passed noise click"},
      clkAtk,
      clkDec(0.008f),
      {"pitchAmt", "Pitch Amt", 0.1f, 400.f, 2.f, true, uOct, "Start of the sweep (sine layer)"},
      {"pitchDecay", "Pitch Dec", 0.00001f, 0.5f, 0.08f, true, uSec, "Sweep time"}}},

    {"FM Kick", "SYNTH", "Sine carrier with a decaying FM (Plaits model 6 approach)", false, 50.f, 2.f, -4.f,
     {{"decay", "Decay", 0.05f, 2.f, 0.45f, false, uSec, "Release (gate envelope)"},
      {"fmRatio", "Ratio", 0.5f, 6.f, 2.f, false, uMul, "Modulator / carrier ratio"},
      {"fmAmt", "FM Amt", 0.f, 10.f, 4.f, false, uAmt, "FM index at the hit"},
      {"fmDecay", "FM Dec", 0.00001f, 0.5f, 0.1f, true, uSec, "Decay of the FM index"},
      {"click", "Click", 0.f, 1.5f, 0.25f, false, uAmt, "Level of the band-passed noise click"},
      clkAtk,
      clkDec(0.010f),
      {"drive", "Drive", 0.5f, 5.f, 1.5f, false, uMul, "tanh drive"}}},

    {"Plaits BD", "MUTABLE", "Mutable Plaits analog bass drum (engine 13) with a pitch drop", true, 32.f, 2.f, -6.f,
     {{"harm", "Harm", 0.f, 1.f, 0.5f, false, uAmt, "HARMONICS: attack FM, then self FM, then overdrive"},
      {"timbre", "Timbre", 0.f, 1.f, 0.5f, false, uAmt, "TIMBRE: tone (exciter leak + low-pass)"},
      {"morph", "Morph", 0.f, 1.f, 0.5f, false, uAmt, "MORPH: decay of the resonator"},
      {"decay", "Decay", 0.f, 1.f, 0.5f, false, uAmt, "Gate release: 30 ms .. 4 s"},
      {"pitchAmt", "Pitch Amt", 0.f, 48.f, 12.f, false, uSemi, "Pitch drop added on the Plaits pitch input"},
      {"pitchDecay", "Pitch Dec", 0.00001f, 0.4f, 0.04f, true, uSec, "Time of the pitch drop"}}},

    {"606 BD", "DRUM MACHINE", "TR-606: short sweep, soft drive", false, 40.f, 2.f, -8.f,
     {{"decay", "Decay", 0.05f, 2.f, 0.35f, false, uSec, "Release (gate envelope)"},
      {"pitchAmt", "Pitch Amt", 0.1f, 400.f, 7.f, true, uOct, "Start of the sweep"},
      {"pitchDecay", "Pitch Dec", 0.00001f, 0.5f, 0.04f, true, uSec, "Sweep time"},
      {"drive", "Drive", 0.5f, 4.f, 1.8f, false, uMul, "tanh drive (level compensated)"}}},

    {"707 BD", "DRUM MACHINE", "TR-707: sweep and band-passed attack click", false, 40.f, 2.f, -5.f,
     {{"decay", "Decay", 0.1f, 3.f, 0.45f, false, uSec, "Release (gate envelope)"},
      {"attack", "Attack", 0.f, 1.f, 0.35f, false, uAmt, "Level of the attack click"},
      clkAtk,
      clkDec(0.009f),
      {"pitchAmt", "Pitch Amt", 0.1f, 400.f, 5.f, true, uOct, "Start of the sweep"},
      {"pitchDecay", "Pitch Dec", 0.00001f, 0.5f, 0.055f, true, uSec, "Sweep time"},
      {"drive", "Drive", 0.5f, 4.f, 1.6f, false, uMul, "tanh drive"}}},

    {"808 BD", "DRUM MACHINE", "TR-808: long boom, tone saturation, attack click", false, 40.f, 2.f, -4.f,
     {{"decay", "Decay", 0.3f, 6.f, 1.5f, false, uSec, "Release (gate envelope)"},
      {"tone", "Tone", 0.f, 1.f, 0.5f, false, uAmt, "Saturation of the sine (level compensated)"},
      {"attack", "Attack", 0.f, 1.f, 0.3f, false, uAmt, "Level of the attack click"},
      {"clkAtk", "Clk Atk", 0.00001f, 0.05f, 0.0001f, true, uSec, "Click envelope attack"},
      clkDec(0.006f),
      {"sweep", "Sweep", 0.1f, 400.f, 4.f, true, uOct, "Start of the exponential sweep"},
      {"pitchDecay", "Pitch Dec", 0.00001f, 0.5f, 0.08f, true, uSec, "Sweep time"}}},

    {"909 BD", "DRUM MACHINE", "TR-909: slow sweep, high-passed attack noise", false, 35.f, 2.f, -4.f,
     {{"decay", "Decay", 0.15f, 4.f, 0.55f, false, uSec, "Release (gate envelope)"},
      {"attack", "Attack", 0.f, 1.f, 0.4f, false, uAmt, "Level of the attack noise"},
      {"clkAtk", "Clk Atk", 0.00001f, 0.05f, 0.0001f, true, uSec, "Click envelope attack"},
      clkDec(0.012f),
      {"sweep", "Sweep", 0.1f, 400.f, 2.f, true, uOct, "Start of the exponential sweep"},
      {"pitchDecay", "Pitch Dec", 0.00001f, 0.6f, 0.24f, true, uSec, "Sweep time"},
      {"tone", "Tone", 0.f, 1.f, 0.5f, false, uAmt, "Sine saturation and high-pass of the attack noise (400 Hz .. 4 kHz)"}}},

    {"Phys BD", "PHYSICAL", "Physical model: swept skin, beater contact, skin and shell modes", false, 60.f, 2.f, -4.f,
     {{"decay", "Decay", 0.1f, 3.f, 0.5f, false, uSec, "Release and ring of the shell"},
      {"tension", "Tension", 0.f, 1.f, 0.5f, false, uAmt, "Skin stiffness: higher, less pitch drop, ringing modes"},
      {"beater", "Beater", 0.f, 1.f, 0.5f, false, uAmt, "0 = felt (soft, long contact), 1 = wood (short, clacky)"},
      {"shell", "Shell", 0.f, 1.f, 0.3f, false, uAmt, "Cylindrical shell resonance"},
      {"strikePos", "Position", 0.f, 1.f, 0.15f, false, uAmt, "0 = centre, 1 = edge (more upper modes)"},
      {"pitchAmt", "Pitch Amt", 0.1f, 400.f, 2.75f, true, uOct, "Skin pitch drop after the hit"},
      {"pitchDecay", "Pitch Dec", 0.00001f, 0.6f, 0.13f, true, uSec, "Time of the drop"}}},

    {"SH4d BD", "SYNTH", "Roland SH-4d style: sub oscillator, attack FM, precise click", false, 50.f, 2.f, -5.f,
     {{"decay", "Decay", 0.1f, 2.f, 0.4f, false, uSec, "Release and sub length"},
      {"sub", "Sub", 0.f, 1.f, 0.65f, false, uAmt, "Level of the fixed-pitch sub sine"},
      {"attack", "Attack", 0.f, 1.f, 0.4f, false, uAmt, "Level of the click"},
      {"clkAtk", "Clk Atk", 0.00001f, 0.05f, 0.0001f, true, uSec, "Click envelope attack"},
      clkDec(0.008f),
      {"pitchAmt", "Pitch Amt", 0.1f, 400.f, 4.f, true, uOct, "Start of the sweep"},
      {"pitchDecay", "Pitch Dec", 0.00001f, 0.4f, 0.06f, true, uSec, "Sweep and attack FM time"},
      {"punch", "Punch", 0.f, 1.f, 0.5f, false, uAmt, "Attack FM (octave modulator)"}}},

    {"MD EFM BD", "SYNTH", "Elektron MachineDrum EFM: fixed carrier, the FM index sweeps", false, 55.f, 2.f, -5.f,
     {{"decay", "Decay", 0.1f, 2.f, 0.4f, false, uSec, "Release (gate envelope)"},
      {"fmRatio", "Ratio", 0.5f, 6.f, 2.f, false, uMul, "Modulator / carrier ratio"},
      {"fmAmt", "FM Amt", 0.f, 8.f, 4.5f, false, uAmt, "FM index at the hit"},
      {"fmDecay", "FM Dec", 0.00001f, 0.3f, 0.07f, true, uSec, "Decay of the FM index (the punch)"}}},

    {"Braids BD", "MUTABLE", "Mutable Braids KICK (model 34): pulses into a resonant SVF, lo-fi stage", true, 36.f, 4.f,
     -6.f,
     {{"timbre", "Decay", 0.f, 1.f, 0.5f, false, uAmt, "TIMBRE: SVF resonance = length of the body"},
      {"color", "Tone", 0.f, 1.f, 0.5f, false, uAmt, "COLOR: low-pass = brightness of the hit"},
      {"release", "Release", 0.01f, 4.f, 1.5f, true, uSec, "Release of the gate envelope"},
      {"decim", "Decim", 1.f, 32.f, 1.f, false, uInt, "Sample rate decimation (1 = clean)"},
      {"bits", "Bits", 0.f, 6.f, 0.f, false, uBits, "Bit reduction: 16, 12, 8, 5, 4, 3, 2 bits"},
      {"ws", "Shape", 0.f, 1.f, 0.f, false, uAmt, "Signature waveshaper of the module"}}},

    {"Modo BD", "PHYSICAL", "MODO acoustic kick: batter + vented reso head, shell, pillow, beater", false, 55.f, 4.f, -4.f,
     {{"decay", "Decay", 0.05f, 2.5f, 0.6f, false, uSec, "Release and ring of every part"},
      {"reso", "Reso", 0.f, 1.f, 0.5f, false, uAmt, "Tuning of the front head (also sets the beating of the two heads)"},
      {"muffle", "Muffle", 0.f, 1.f, 0.35f, false, uAmt, "Pillow in the shell: damps every head and the fundamental"},
      {"shell", "Shell", 0.f, 1.f, 0.4f, false, uAmt, "Air column of the shell"},
      {"beater", "Beater", 0.f, 1.f, 0.5f, false, uAmt, "0 = felt (long, dull contact), 1 = wood (short, clacky)"},
      {"strikePos", "Position", 0.f, 1.f, 0.3f, false, uAmt, "0 = centre (fundamental), 1 = edge (upper modes)"},
      {"pitchAmt", "Pitch Amt", 0.1f, 400.f, 2.f, true, uOct, "Skin pitch drop after the hit"},
      {"pitchDecay", "Pitch Dec", 0.00001f, 0.6f, 0.05f, true, uSec, "Time of the drop"}}},
  };
  return specs;
}

float slotValue(const KParam& p, float pos)
{
  pos = clampf(pos, 0.f, 1.f);
  return p.expo ? p.min * std::pow(p.max / p.min, pos) : p.min + pos * (p.max - p.min);
}

float slotPosition(const KParam& p, float v)
{
  v = clampf(v, p.min, p.max);
  return p.expo ? std::log(v / p.min) / std::log(p.max / p.min) : (v - p.min) / (p.max - p.min);
}

real gateRelease(int engine, const real* v)
{
  switch (engine)
  {
    case kPlaitsBd: return linlin(v[3], 0, 1, real(0.03), 4);
    case kBraidsBd: return v[2];
    default: return v[0];
  }
}

// ===========================================================================
// DSP: one function per SynthDef
// ===========================================================================

void startKick(int engine, Kit& k, const Ctx& c, Rng&)
{
  for (auto& o : k.osc) o.reset();
  for (auto& e : k.env) e.reset();
  for (auto& f : k.flt) f.reset();
  for (auto& r : k.rz) r.reset();
  k.brown.z = 0.;
  k.impulse = true;
  k.liveHz = 0.;
  if (engine == kPlaitsBd)
  {
    k.plaits.init(c.sr);
    k.plaits.trigger(0.8); // MiPlaits accent with the level input left alone
  }
  else if (engine == kBraidsBd)
  {
    k.braids.setRate(c.sr);
    k.braids.reset();
    k.braids.strike(); // Trig1.kr(gate)
  }
}

namespace
{

inline real white(Rng& r, const Ctx& c) { return r.bipolar() * c.noiseGain; }
inline real impulse(Kit& k)
{
  if (!k.impulse) return 0.;
  k.impulse = false;
  return 1.;
}
// pitch sweep (base ^ env) with log(base) computed once per block
inline real sweepRatio(real logBase, real env) { return std::exp(logBase * env); }

// \drumKick — analogue bass drum: exponential sweep, FM following the sweep
void miKick(Kit& k, const Ctx& c, Rng& rng, const HitInput& in, real* out, int n)
{
  const real* v = in.v;
  const real decay = v[0], fm = v[1], click = v[2], clkA = v[3], clkD = v[4], drive = v[5], pitchAmt = v[6],
              pitchDecay = v[7], clickHpf = v[8], clickLpf = v[9];
  const real freq = in.pitch, amp = in.amp;
  k.flt[0].setBpf(clampr(freq * 20., 800., 4000.), 0.8, c.sr);
  k.flt[1].setHpf(clampr(clickHpf, 20., 10000.), c.sr);
  k.flt[2].setLpf(clampr(clickLpf, 200., 20000.), c.sr);
  const real logB = std::log(1. + pitchAmt);
  const real fmDec = clampr(pitchDecay + decay * 0.35, 0.01, 2.);
  const real fmIndex = fm * fm * 8.;
  real inst = freq;
  for (int i = 0; i < n; ++i)
  {
    const real pe = k.env[0].next(0., pitchDecay, -4., c.dt);
    inst = clampr(freq * sweepRatio(logB, pe), 5., 20000.);
    const real fe = k.env[1].next(0., fmDec, -4., c.dt);
    const real mod = k.osc[1].next(inst * 2., c.dt) * fe * fmIndex * inst;
    const real s = k.osc[0].next(inst + mod, c.dt);
    real cl = k.flt[0].bpf(white(rng, c)) * k.env[2].next(std::max(clkA, real(0.)), std::max(clkD, real(1e-5)), -4., c.dt) * click;
    cl = k.flt[2].lpf(k.flt[1].hpf(cl));
    out[i] = std::tanh(s * in.env[i] * amp * drive) + cl * amp * 2.;
  }
  k.liveHz = inst;
}

// \drumKickMembrane — circular membrane modes + click + pitch env
void membrane(Kit& k, const Ctx& c, Rng& rng, const HitInput& in, real* out, int n)
{
  static const real modes[5] = {1.0, 1.593, 2.136, 2.295, 2.653};
  const real* v = in.v;
  const real decay = v[0], tension = v[1], loss = v[2], click = v[3], clkA = v[4], clkD = v[5], pitchAmt = v[6],
              pitchDecay = v[7];
  const real freq = in.pitch, amp = in.amp;
  const real stiff = linlin(tension, 0., 1., 0., 0.15);
  const real ring = linexp(tension, 0., 1., 0.35, 1.8);
  const real tmul = linlin(tension, 0., 1., 0.92, 1.12);
  const real lossPow = linlin(loss, 0., 1., 0.3, 2.);
  const real hiAmp = linlin(tension, 0., 1., 0.5, 1.3);
  for (int m = 0; m < 5; ++m)
  {
    const real r = modes[m];
    k.rz[m].set(clampr(freq * tmul * r * (1. + stiff * (r - 1.) * r), 5., 18000.),
                clampr(decay * ring / std::pow(r, lossPow), 0.01, 8.), c.sr);
  }
  k.flt[0].setBpf(clampr(freq * 25., 1000., 5000.), 0.8, c.sr);
  const real logB = std::log(pitchAmt + 1.);
  real sweepHz = freq;
  for (int i = 0; i < n; ++i)
  {
    const real pe = k.env[0].next(0., pitchDecay, -4., c.dt);
    const real excite = impulse(k) + white(rng, c) * 0.05 * k.env[1].next(0.0001, 0.003, -4., c.dt);
    real modeSig = 0.;
    for (int m = 0; m < 5; ++m) modeSig += k.rz[m].next(excite) * (m == 0 ? 1. : hiAmp);
    modeSig *= 0.2;
    sweepHz = clampr(freq * sweepRatio(logB, pe), 5., 20000.);
    const real sweep = k.osc[0].next(sweepHz, c.dt) * pe * 0.6;
    const real cl = k.flt[0].bpf(white(rng, c)) * k.env[2].next(std::max(clkA, real(0.)), std::max(clkD, real(1e-5)), -4., c.dt) * click;
    out[i] = std::tanh((modeSig + sweep) * in.env[i] * amp * 3.) + cl * amp * 2.;
  }
  k.liveHz = std::max(sweepHz, freq * tmul);
}

// \drumKickFM — sine carrier, decaying FM
void fmKick(Kit& k, const Ctx& c, Rng& rng, const HitInput& in, real* out, int n)
{
  const real* v = in.v;
  const real fmRatio = v[1], fmAmt = v[2], fmDecay = v[3], click = v[4], clkA = v[5], clkD = v[6], drive = v[7];
  const real freq = in.pitch, amp = in.amp;
  k.flt[0].setBpf(clampr(freq * 20., 800., 4000.), 0.8, c.sr);
  for (int i = 0; i < n; ++i)
  {
    const real fe = k.env[0].next(0., fmDecay, -6., c.dt);
    const real mod = k.osc[1].next(freq * fmRatio, c.dt) * fe * fmAmt * freq;
    const real s = k.osc[0].next(freq + mod, c.dt);
    const real cl = k.flt[0].bpf(white(rng, c)) * k.env[1].next(std::max(clkA, real(0.)), std::max(clkD, real(1e-5)), -4., c.dt) * click;
    out[i] = std::tanh(s * in.env[i] * amp * drive) + cl * amp * 2.;
  }
  k.liveHz = freq;
}

// \drumMiPlaitsKick — MiPlaits engine 13 + pitch drop on the pitch input
void plaitsBd(Kit& k, const Ctx& c, Rng&, const HitInput& in, real* out, int n)
{
  const real* v = in.v;
  const real harm = clampr(v[0], 0., 1.), timbre = clampr(v[1], 0., 1.), morph = clampr(v[2], 0., 1.),
              pitchAmt = v[4], pitchDecay = v[5];
  for (int i = 0; i < n; ++i)
  {
    const real pe = k.env[0].next(0., pitchDecay, -4., c.dt);
    const real note = clampr(in.pitch + pe * pitchAmt, 0., 127.);
    const real hz = 440. * std::exp2((note - 69.) / 12.);
    out[i] = k.plaits.next(hz, harm, timbre, morph) * in.env[i] * in.amp * 1.6;
  }
  k.liveHz = k.plaits.liveHz;
}

// \drum606Kick — short sweep, compensated drive
void tr606(Kit& k, const Ctx& c, Rng&, const HitInput& in, real* out, int n)
{
  const real* v = in.v;
  const real pitchAmt = v[1], pitchDecay = v[2], drive = v[3];
  const real tune = clampr(in.pitch, 5., 200.);
  const real norm = 1. / std::max(drive, real(1.));
  real hz = tune;
  for (int i = 0; i < n; ++i)
  {
    const real pe = k.env[0].next(0., pitchDecay, -12., c.dt);
    hz = clampr(tune * (1. + pe * pitchAmt), 5., 20000.);
    const real s = std::tanh(k.osc[0].next(hz, c.dt) * drive) * norm;
    out[i] = s * in.env[i] * in.amp;
  }
  k.liveHz = hz;
}

// \drum707Kick — sweep + band-passed click
void tr707(Kit& k, const Ctx& c, Rng& rng, const HitInput& in, real* out, int n)
{
  const real* v = in.v;
  const real attack = v[1], clkA = v[2], clkD = v[3], pitchAmt = v[4], pitchDecay = v[5], drive = v[6];
  const real tune = clampr(in.pitch, 5., 200.), amp = in.amp;
  k.flt[0].setBpf(clampr(in.pitch * 22., 800., 5000.), 0.7, c.sr);
  real hz = tune;
  for (int i = 0; i < n; ++i)
  {
    const real pe = k.env[0].next(0., pitchDecay, -7., c.dt);
    hz = clampr(tune * (1. + pe * pitchAmt), 5., 20000.);
    const real s = k.osc[0].next(hz, c.dt);
    const real cl = k.flt[0].bpf(white(rng, c)) * k.env[1].next(std::max(clkA, real(0.)), std::max(clkD, real(1e-5)), -4., c.dt) * attack;
    out[i] = std::tanh(s * in.env[i] * amp * drive) + cl * amp * 2.;
  }
  k.liveHz = hz;
}

// \drum808Kick — long boom, tone saturation, click
void tr808(Kit& k, const Ctx& c, Rng& rng, const HitInput& in, real* out, int n)
{
  const real* v = in.v;
  const real tone = v[1], attack = v[2], clkA = v[3], clkD = v[4], sweep = v[5], pitchDecay = v[6];
  const real tune = clampr(in.pitch, 5., 200.), amp = in.amp;
  k.flt[0].setBpf(clampr(in.pitch * 28., 1000., 6000.), 0.5, c.sr);
  const real logB = std::log(clampr(sweep, 0., 400.) + 1.);
  const real sat = 1. + tone * 2.;
  real hz = tune;
  for (int i = 0; i < n; ++i)
  {
    const real pe = k.env[0].next(0., pitchDecay, -6., c.dt);
    hz = clampr(tune * sweepRatio(logB, pe), 5., 20000.);
    const real s = std::tanh(k.osc[0].next(hz, c.dt) * sat) / sat;
    const real cl = k.flt[0].bpf(white(rng, c)) * k.env[1].next(std::max(clkA, real(0.)), std::max(clkD, real(1e-5)), -4., c.dt) * attack;
    out[i] = s * in.env[i] * amp * 1.5 + cl * amp * 2.;
  }
  k.liveHz = hz;
}

// \drum909Kick — slow sweep, high-passed attack noise
void tr909(Kit& k, const Ctx& c, Rng& rng, const HitInput& in, real* out, int n)
{
  const real* v = in.v;
  const real attack = v[1], clkA = v[2], clkD = v[3], sweep = v[4], pitchDecay = v[5], tone = v[6];
  const real tune = clampr(in.pitch, 5., 200.), amp = in.amp;
  k.flt[0].setHpf(linexp(tone, 0., 1., 400., 4000.), c.sr);
  const real logB = std::log(clampr(sweep, 0., 400.) + 1.);
  const real sat = 1. + tone * 2.;
  real hz = tune;
  for (int i = 0; i < n; ++i)
  {
    const real pe = k.env[0].next(0., pitchDecay, -5., c.dt);
    hz = clampr(tune * sweepRatio(logB, pe), 5., 20000.);
    const real s = std::tanh(k.osc[0].next(hz, c.dt) * sat) / std::max(sat, real(1.));
    const real cl = k.flt[0].hpf(white(rng, c)) * k.env[1].next(std::max(clkA, real(0.)), std::max(clkD, real(1e-5)), -4., c.dt) * attack;
    out[i] = s * in.env[i] * amp + cl * amp * 2.5;
  }
  k.liveHz = hz;
}

// \drumKickPhys — swept skin, beater contact, skin modes, shell
void physBd(Kit& k, const Ctx& c, Rng& rng, const HitInput& in, real* out, int n)
{
  static const real modeRatios[5] = {1.593, 2.136, 2.295, 2.653, 2.917};
  static const real shellRatios[3] = {2.31, 3.62, 5.17};
  const real* v = in.v;
  const real decay = v[0], tension = v[1], beater = v[2], shell = v[3], strikePos = v[4], pitchAmt = v[5],
              pitchDecay = v[6];
  const real tune = in.pitch, amp = in.amp;
  const real stiff = linlin(tension, 0., 1., 0., 0.2);
  const real tmul = linlin(tension, 0., 1., 0.94, 1.08);
  const real drop = pitchAmt * linlin(tension, 0., 1., 1.4, 0.6);
  const real exciteAmp = linlin(beater, 0., 1., 0.5, 1.);
  const real contactDec = linexp(beater, 0., 1., 0.006, 0.002);
  const real contactAmp = linexp(beater, 0., 1., 0.1, 2.);
  k.flt[0].setHpf(linexp(beater, 0., 1., 150., 2500.), c.sr);
  k.flt[1].setLpf(linexp(beater, 0., 1., 900., 12000.), c.sr);
  const real modeDec = linexp(tension, 0., 1., 0.012, 0.18);
  for (int m = 0; m < 5; ++m)
  {
    const real r = modeRatios[m];
    k.rz[m].set(clampr(tune * r * (1. + stiff * r * r), 50., 9000.), clampr(modeDec / std::pow(r, 0.8), 0.002, 0.3),
                c.sr);
  }
  for (int m = 0; m < 3; ++m)
  {
    const real r = shellRatios[m];
    k.rz[5 + m].set(clampr(tune * r, 30., 8000.),
                    clampr(decay * linlin(shell, 0., 1., 0.1, 0.9) / std::sqrt(r), 0.01, 3.), c.sr);
  }
  const real posAmp = linlin(strikePos, 0., 1., 0.15, 1.) * 0.1;
  real hz = tune;
  for (int i = 0; i < n; ++i)
  {
    const real e = in.env[i];
    const real pe = k.env[0].next(0., pitchDecay, -4., c.dt);
    hz = clampr(tune * tmul * (1. + pe * drop), 10., 20000.);
    const real body = k.osc[0].next(hz, c.dt);
    const real excite = impulse(k) * exciteAmp;
    const real clickEnv = k.env[1].next(0., contactDec, -4., c.dt);
    const real contact = k.flt[1].lpf(k.flt[0].hpf(white(rng, c))) * clickEnv * contactAmp;
    real modes = 0.;
    for (int m = 0; m < 5; ++m) modes += k.rz[m].next(excite);
    modes *= posAmp;
    const real shellIn = excite + body * e * 0.01;
    real shellSig = 0.;
    for (int m = 0; m < 3; ++m) shellSig += k.rz[5 + m].next(shellIn);
    shellSig *= shell * 1.2;
    out[i] = std::tanh((body * 2. + shellSig) * e * amp) + modes * e * amp * 1.5 + contact * amp * 1.5;
  }
  k.liveHz = hz;
}

// \drumSh4dKick — sub oscillator, attack FM, click
void sh4d(Kit& k, const Ctx& c, Rng& rng, const HitInput& in, real* out, int n)
{
  const real* v = in.v;
  const real decay = v[0], sub = v[1], attack = v[2], clkA = v[3], clkD = v[4], pitchAmt = v[5], pitchDecay = v[6],
              punch = v[7];
  const real tune = clampr(in.pitch, 5., 150.), amp = in.amp;
  k.flt[0].setBpf(clampr(in.pitch * 18., 600., 4500.), 0.6, c.sr);
  const real punchIdx = linlin(punch, 0., 1., 0., 0.5);
  real hz = tune;
  for (int i = 0; i < n; ++i)
  {
    const real subEnv = k.env[0].next(0.001, decay * 1.1, -4., c.dt);
    const real fe = k.env[1].next(0., pitchDecay, -6., c.dt);
    hz = clampr(tune * (1. + fe * pitchAmt), 5., 20000.);
    const real body = k.osc[0].next(hz + k.osc[1].next(hz * 2., c.dt) * fe * hz * punchIdx, c.dt);
    const real subSig = k.osc[2].next(tune, c.dt) * sub * subEnv;
    const real cl = k.flt[0].bpf(white(rng, c)) * k.env[2].next(std::max(clkA, real(0.)), std::max(clkD, real(1e-5)), -4., c.dt) * attack;
    out[i] = std::tanh((body * in.env[i] + subSig) * amp * 1.6) + cl * amp * 2.;
  }
  k.liveHz = hz;
}

// \drumMdEfmBd — constant carrier, swept FM index
void mdEfm(Kit& k, const Ctx& c, Rng&, const HitInput& in, real* out, int n)
{
  const real* v = in.v;
  const real fmRatio = v[1], fmAmt = v[2], fmDecay = v[3];
  const real tune = clampr(in.pitch, 5., 200.);
  for (int i = 0; i < n; ++i)
  {
    const real fe = k.env[0].next(0., fmDecay, -8., c.dt);
    const real mod = k.osc[1].next(tune * fmRatio, c.dt) * fe * fmAmt * tune;
    out[i] = k.osc[0].next(tune + mod, c.dt) * in.env[i] * in.amp;
  }
  k.liveHz = tune;
}

// \drumBraidsKick — MiBraids model 34 (resamp 2: decimation, bits, signature)
void braidsBd(Kit& k, const Ctx&, Rng&, const HitInput& in, real* out, int n)
{
  const real* v = in.v;
  const int decim = int(std::lround(v[3])), bits = int(std::lround(v[4]));
  for (int i = 0; i < n; ++i)
    out[i] = k.braids.next(in.pitch, v[0], v[1], decim, bits, v[5]) * in.env[i] * in.amp;
  k.liveHz = k.braids.liveHz;
}

// \drumModoKick — batter + vented reso head (coupled modes), shell, pillow,
// beater, air from the port
void modoBd(Kit& k, const Ctx& c, Rng& rng, const HitInput& in, real* out, int n)
{
  static const real modes[5] = {1.0, 1.593, 2.135, 2.295, 2.653};
  static const real shellRatios[3] = {2.2, 3.47, 5.03};
  static const real resoRatios[3] = {1.0, 1.593, 2.295};
  const real* v = in.v;
  const real decay = v[0], reso = v[1], muffle = v[2], shell = v[3], beater = v[4], strikePos = v[5],
              pitchAmt = v[6], pitchDecay = v[7];
  const real tune = in.pitch, amp = in.amp;
  const real damp = linlin(muffle, 0., 1., 1., 0.16);
  const real bodyDec = clampr(decay * linexp(muffle, 0., 1., 3., 0.2), 0.02, 6.);
  const real width = linexp(beater, 0., 1., 0.009, 0.002);
  const real exciteAmp = linlin(beater, 0., 1., 0.5, 1.);
  const real contactAmp = linexp(beater, 0., 1., 0.12, 3.);
  k.flt[0].setHpf(linexp(beater, 0., 1., 120., 3000.), c.sr);
  k.flt[1].setLpf(linexp(beater, 0., 1., 800., 12000.), c.sr);
  k.flt[2].setLpf(240., c.sr);
  const real split = linlin(reso, 0., 1., 0.005, 0.075);
  real posAmps[5];
  for (int i = 0; i < 5; ++i)
  {
    const real nulls = std::sin(real(i + 1) * strikePos * kPi) * 0.3;
    posAmps[i] = i == 0 ? 1. - strikePos * 0.45 : std::max(linlin(strikePos, 0., 1., 0.1, 1.) * (1. + nulls), 0.02);
  }
  // the batter modes follow the skin's pitch drop: like SC (kr input of an
  // .ar envelope), their frequency is read once per block
  const real peNow = k.env[4].next(0., pitchDecay, -4., c.dt * real(n)); // block-rate copy of the drop
  for (int i = 0; i < 5; ++i)
  {
    const real r = modes[i];
    const real f = clampr(tune * r * (1. + 0.012 * r * r) * (1. + peNow * pitchAmt * 0.25), 20., 14000.);
    const real d = clampr(decay * damp * 0.45 / std::pow(r, 1.4), 0.003, 4.);
    k.rz[2 * i].set(clampr(f * (1. - split), 20., 14000.), d, c.sr);
    k.rz[2 * i + 1].set(clampr(f * (1. + split), 20., 14000.), d, c.sr);
  }
  const real resoRatio = linlin(reso, 0., 1., 0.72, 1.35);
  const real resoLen = linlin(reso, 0., 1., 0.25, 1.3);
  for (int i = 0; i < 3; ++i)
  {
    const real r = resoRatios[i];
    k.rz[10 + i].set(clampr(tune * resoRatio * r, 20., 10000.), clampr(decay * damp * resoLen / r, 0.01, 4.), c.sr);
  }
  for (int i = 0; i < 3; ++i)
  {
    const real r = shellRatios[i];
    k.rz[13 + i].set(clampr(tune * r, 30., 8000.),
                     clampr(decay * damp * linlin(shell, 0., 1., 0.1, 0.9) / std::sqrt(r), 0.01, 3.), c.sr);
  }
  const real resoAmp = linlin(reso, 0., 1., 0.05, 0.5);
  const real bodyAmp = 1. - strikePos * 0.4;
  real hz = tune;
  for (int i = 0; i < n; ++i)
  {
    const real e = in.env[i];
    const real pe = k.env[0].next(0., pitchDecay, -4., c.dt);
    hz = clampr(tune * (1. + pe * pitchAmt), 10., 20000.);
    const real bodyEnv = k.env[1].next(0., bodyDec, -2., c.dt);
    const real contact = k.env[2].next(0., width, -4., c.dt);
    const real excite = impulse(k) * exciteAmp;
    const real contactSig = k.flt[1].lpf(k.flt[0].hpf(white(rng, c))) * contact * contactAmp;
    real batter = 0.;
    for (int m = 0; m < 5; ++m) batter += (k.rz[2 * m].next(excite) + k.rz[2 * m + 1].next(excite)) * posAmps[m] * 0.5;
    batter *= 0.12;
    real resoHead = 0.;
    for (int m = 0; m < 3; ++m) resoHead += k.rz[10 + m].next(excite);
    resoHead *= resoAmp;
    const real body = k.osc[0].next(hz, c.dt) * bodyEnv * bodyAmp;
    const real shellIn = excite + body * 0.01;
    real shellSig = 0.;
    for (int m = 0; m < 3; ++m) shellSig += k.rz[13 + m].next(shellIn);
    shellSig *= shell * 0.5;
    const real air = k.flt[2].lpf(k.brown.next(rng, c.brownStep)) * k.env[3].next(0.003, 0.08, -4., c.dt) * 0.6;
    out[i] = std::tanh((body * 1.4 + resoHead * 1.6 + shellSig + air) * e * amp * 1.3) + batter * e * amp * 1.2
             + contactSig * amp;
  }
  k.liveHz = hz;
}

} // namespace

void renderKick(int engine, Kit& k, const Ctx& c, Rng& rng, const HitInput& in, real* out, int n)
{
  switch (engine)
  {
    case kMiKick: miKick(k, c, rng, in, out, n); break;
    case kMembrane: membrane(k, c, rng, in, out, n); break;
    case kFmKick: fmKick(k, c, rng, in, out, n); break;
    case kPlaitsBd: plaitsBd(k, c, rng, in, out, n); break;
    case k606Bd: tr606(k, c, rng, in, out, n); break;
    case k707Bd: tr707(k, c, rng, in, out, n); break;
    case k808Bd: tr808(k, c, rng, in, out, n); break;
    case k909Bd: tr909(k, c, rng, in, out, n); break;
    case kPhysBd: physBd(k, c, rng, in, out, n); break;
    case kSh4dBd: sh4d(k, c, rng, in, out, n); break;
    case kMdEfmBd: mdEfm(k, c, rng, in, out, n); break;
    case kBraidsBd: braidsBd(k, c, rng, in, out, n); break;
    case kModoBd: modoBd(k, c, rng, in, out, n); break;
    default: std::fill(out, out + n, 0.); break;
  }
}

} // namespace kck
