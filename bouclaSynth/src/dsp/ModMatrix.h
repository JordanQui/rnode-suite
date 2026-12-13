// Modulation matrix of a Boucla voice.
//
// Buchla panels are patched with control voltages; the matrix stands for the
// patch cables and the attenuators of the 200 system. Everything is summed in
// volts at the CV inputs of the modules, then converted by each module's own
// input stage (expo converter, V-I converter of a vactrol driver, ...).
//
// Organisation (same as the RNODE Evolver plug-in):
//   - fixed MIDI routings, each with its amount and destination: velocity,
//     mod wheel (CC1), pressure, breath (CC2), foot (CC4), expression (CC11),
//     slide (CC74)
//   - generic slots: source, amount (-100..100 %), destination. A slot's
//     amount is itself a destination (modulation of modulation).
//   - two rates:
//       control rate: sources evaluated once per block of kBlock host samples,
//         every destination ramped linearly sample by sample at the
//         oversampled rate (no zipper noise, no steps in the CV);
//       audio rate: when the source is an audio signal (oscillators, noise,
//         outputs) and the destination accepts it (pitch, linear FM, timbre,
//         symmetry, order, LPG CV...), the slot is evaluated every
//         oversampled sample with the source's value of the previous sample
//         (one-sample delay, no algebraic loop: what a patch cable between two
//         analogue modules does, minus the delay). An audio source routed to a
//         control-rate destination is sampled at the block rate (as on the
//         Evolver).
//
// Source scaling: every source is normalised to [-1, 1] (bipolar) or [0, 1]
// (unipolar); a destination's `span` is the voltage that a source at 1 with an
// amount of 100 % puts on its input.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace boucla
{

enum class Src : uint8_t
{
  None,
  // MIDI, per voice
  Velocity,
  Key,        // (note - 60) / 60
  Gate,       // 0 / 1
  PolyPressure,
  // MIDI, per channel
  PitchBend,  // -1..1
  ModWheel,   // CC1
  Pressure,   // channel aftertouch
  Breath,     // CC2
  Foot,       // CC4
  Expression, // CC11
  Slide,      // CC74 (MPE timbre)
  // 281 function generators (output / 10.21 V; fast enough to be taken at
  // audio rate) and 266 control voltages
  Fg1,
  Fg2,
  Fg3,
  Fg4,
  SouFluct1,
  SouFluct2,
  SouQuant1,
  SouQuant2,
  SouStored,
  SouIntegr,
  SouStored2,
  SouSample1,
  SouSample2,
  // audio-rate sources (previous oversampled sample)
  MoTri,
  MoSquare,
  PoTri,
  PoSine,
  PoSquare,
  CwgOut,
  LpgOut,
  SouNoise,
  SouFlat,
  SouMinus3,
  SouTriangle,
  Osc258Tri1,
  Osc258Sine1,
  Osc258Out1,
  Osc258Tri2,
  Osc258Sine2,
  Osc258Out2,
  Count
};

enum class Dst : uint8_t
{
  None,
  // 259
  PoPitch,  // V, 1.2 V/oct
  PoLinFm,  // relative frequency deviation (linear FM, through-zero clamped)
  MoPitch,  // V, 1.2 V/oct
  FmIndex,  // V (0..10 V)
  AmIndex,  // V (0..10 V)
  Timbre,   // V (0..10 V)
  Symmetry, // V (-5..5 V)
  Order,    // V (0..10 V)
  Lock,     // V (0..10 V)
  // 292C (the voice's channel)
  LpgCv,     // V (0..10 V)
  LpgOffset, // V (0..10 V: the offset knob)
  LpgAudioIn, // V, injected before the 292C audio path
  // 281: CV inputs of the attack / decay times (V at the jack)
  Fg1Attack,
  Fg1Decay,
  Fg2Attack,
  Fg2Decay,
  Fg3Attack,
  Fg3Decay,
  Fg4Attack,
  Fg4Decay,
  SouFrv1Rate,
  SouFrv2Rate,
  SouQuantCv,
  SouStoredCv,
  SouSampleIn,
  SouIntegrIn,
  SouIntegrRate,
  Osc258Shape1,
  Osc258Shape2,
  Osc258Fm1,
  Osc258Fm2,
  // modulation of modulation
  Slot1Amt,
  Slot2Amt,
  Slot3Amt,
  Slot4Amt,
  Slot5Amt,
  Slot6Amt,
  Slot7Amt,
  Slot8Amt,
  LpgBCv,
  LpgCCv,
  LpgDCv,
  Count
};

constexpr int kNumSrc = int(Src::Count);
constexpr int kNumDst = int(Dst::Count);
constexpr int kNumSlots = 8;

struct SrcInfo
{
  const char* name;
  bool bipolar;
  bool audio;     // can feed audio-rate destinations sample by sample
  bool available; // implemented
  const char* group;
};

inline const SrcInfo& srcInfo(Src s)
{
  static const SrcInfo t[kNumSrc] = {
      {"None", false, false, true, ""},
      {"Velocity", false, false, true, "MIDI"},
      {"Key", true, false, true, "MIDI"},
      {"Gate", false, false, true, "MIDI"},
      {"Poly Pressure", false, false, true, "MIDI"},
      {"Pitch Bend", true, false, true, "MIDI"},
      {"Mod Wheel", false, false, true, "MIDI"},
      {"Pressure", false, false, true, "MIDI"},
      {"Breath", false, false, true, "MIDI"},
      {"Foot", false, false, true, "MIDI"},
      {"Expression", false, false, true, "MIDI"},
      {"Slide", false, false, true, "MIDI"},
      {"281 FG 1", false, true, true, "281"},
      {"281 FG 2", false, true, true, "281"},
      {"281 FG 3", false, true, true, "281"},
      {"281 FG 4", false, true, true, "281"},
      {"266 Fluct 1", false, false, true, "266"},
      {"266 Fluct 2", false, false, true, "266"},
      {"266 2^n", false, false, true, "266"},
      {"266 n+1", false, false, true, "266"},
      {"266 Stored 1", false, false, true, "266"},
      {"266 Integr", true, false, true, "266"},
      {"266 Stored 2", false, false, true, "266"},
      {"266 Sample 1", true, false, true, "266"},
      {"266 Sample 2", true, false, true, "266"},
      {"259 MO Tri", true, true, true, "Audio"},
      {"259 MO Square", true, true, true, "Audio"},
      {"259 PO Tri", true, true, true, "Audio"},
      {"259 PO Sine", true, true, true, "Audio"},
      {"259 PO Square", true, true, true, "Audio"},
      {"259 Out", true, true, true, "Audio"},
      {"292 Out", true, true, true, "Audio"},
      {"266 +3 dB", true, true, true, "266"},
      {"266 Flat", true, true, true, "266"},
      {"266 -3 dB", true, true, true, "266"},
      {"266 Triangle", true, true, true, "266"},
      {"258 Tri 1", true, true, true, "258"},
      {"258 Sine 1", true, true, true, "258"},
      {"258 Out 1", true, true, true, "258"},
      {"258 Tri 2", true, true, true, "258"},
      {"258 Sine 2", true, true, true, "258"},
      {"258 Out 2", true, true, true, "258"},
  };
  return t[int(s)];
}

struct DstInfo
{
  const char* name;
  double span;    // volts (or units) for source 1 x 100 %
  double lo, hi;  // clamp of the summed CV (the input stage's own limits)
  bool audio;     // accepts audio-rate modulation
};

inline const DstInfo& dstInfo(Dst d)
{
  static const DstInfo t[kNumDst] = {
      {"None", 0.0, 0.0, 0.0, false},
      {"PO Pitch", 6.0, -15.0, 15.0, true},
      {"PO Lin FM", 1.0, -2.0, 2.0, true},
      {"MO Pitch", 6.0, -15.0, 15.0, true},
      {"FM Index", 10.0, 0.0, 10.0, true},
      {"AM Index", 10.0, 0.0, 10.0, true},
      {"Timbre", 10.0, 0.0, 10.0, true},
      {"Symmetry", 5.0, -5.0, 5.0, true},
      {"Order", 10.0, 0.0, 10.0, true},
      {"Lock", 10.0, 0.0, 10.0, true},
      {"292 A CV", 10.0, -15.0, 15.0, true},
      {"292 Offset", 10.0, 0.0, 10.0, false},
      {"292 Audio In", 5.0, -10.0, 10.0, true},
      {"281 A Attack", 10.0, -15.0, 15.0, false},
      {"281 A Decay", 10.0, -15.0, 15.0, false},
      {"281 B Attack", 10.0, -15.0, 15.0, false},
      {"281 B Decay", 10.0, -15.0, 15.0, false},
      {"281 C Attack", 10.0, -15.0, 15.0, false},
      {"281 C Decay", 10.0, -15.0, 15.0, false},
      {"281 D Attack", 10.0, -15.0, 15.0, false},
      {"281 D Decay", 10.0, -15.0, 15.0, false},
      {"266 FRV 1 Rate", 10.0, -15.0, 15.0, false},
      {"266 FRV 2 Rate", 10.0, -15.0, 15.0, false},
      {"266 Quant CV", 10.0, -15.0, 15.0, false},
      {"266 Stored CV", 10.0, -15.0, 15.0, false},
      {"266 Sample In", 10.0, -15.0, 15.0, false},
      {"266 Integr In", 10.0, -15.0, 15.0, false},
      {"266 Integr Rate", 10.0, -15.0, 15.0, false},
      {"258 Shape 1", 10.0, -10.0, 10.0, true},
      {"258 Shape 2", 10.0, -10.0, 10.0, true},
      {"258 FM 1", 5.0, -10.0, 10.0, true},
      {"258 FM 2", 5.0, -10.0, 10.0, true},
      {"Slot 1 Amt", 1.0, -1.0, 1.0, false},
      {"Slot 2 Amt", 1.0, -1.0, 1.0, false},
      {"Slot 3 Amt", 1.0, -1.0, 1.0, false},
      {"Slot 4 Amt", 1.0, -1.0, 1.0, false},
      {"Slot 5 Amt", 1.0, -1.0, 1.0, false},
      {"Slot 6 Amt", 1.0, -1.0, 1.0, false},
      {"Slot 7 Amt", 1.0, -1.0, 1.0, false},
      {"Slot 8 Amt", 1.0, -1.0, 1.0, false},
      {"292 B CV", 10.0, -15.0, 15.0, true},
      {"292 C CV", 10.0, -15.0, 15.0, true},
      {"292 D CV", 10.0, -15.0, 15.0, true},
  };
  return t[int(d)];
}

// ---------------------------------------------------------------------------
// MIDI controller state of one channel (or the MPE master), 14-bit aware:
// CC1/2/4/11 with their LSB (CC33/34/36/43) when the controller sends them.
struct MidiControllers
{
  double bend = 0.0, wheel = 0.0, pressure = 0.0, breath = 0.0, foot = 0.0, expression = 1.0, slide = 0.0;

  void controller(int cc, int value)
  {
    value = std::clamp(value, 0, 127);
    switch (cc)
    {
    case 1: msb[0] = value; lsb[0] = 0; wheel = v14(0); break;
    case 2: msb[1] = value; lsb[1] = 0; breath = v14(1); break;
    case 4: msb[2] = value; lsb[2] = 0; foot = v14(2); break;
    case 11: msb[3] = value; lsb[3] = 0; expression = v14(3); break;
    case 33: lsb[0] = value; wheel = v14(0); break;
    case 34: lsb[1] = value; breath = v14(1); break;
    case 36: lsb[2] = value; foot = v14(2); break;
    case 43: lsb[3] = value; expression = v14(3); break;
    case 74: slide = value / 127.0; break;
    default: break;
    }
  }
  void pitchBend(int value14) { bend = std::clamp((value14 - 8192) / 8191.0, -1.0, 1.0); }
  void channelPressure(int v) { pressure = std::clamp(v, 0, 127) / 127.0; }
  void reset()
  {
    *this = MidiControllers{};
  }

private:
  int msb[4] = {0, 0, 0, 127}, lsb[4] = {};
  double v14(int k) const { return (msb[k] * 128 + lsb[k]) / 16383.0; }
};

struct ModSlot
{
  Src src = Src::None;
  double amount = 0.0; // -1..1
  Dst dst = Dst::None;
};

// Fixed MIDI routings (Evolver style): the source is implied.
enum FixedRouting
{
  frVelocity,
  frModWheel,
  frPressure,
  frBreath,
  frFoot,
  frExpression,
  frSlide,
  kNumFixed
};
inline Src fixedSource(int f)
{
  static const Src s[kNumFixed] = {Src::Velocity, Src::ModWheel, Src::Pressure, Src::Breath,
                                   Src::Foot,     Src::Expression, Src::Slide};
  return s[f];
}

struct ModRouting
{
  double amount = 0.0;
  Dst dst = Dst::None;
};

// ---------------------------------------------------------------------------
class ModMatrix
{
public:
  static constexpr int kBlock = 16; // host samples per control block (3 kHz at 48 kHz)

  std::array<ModSlot, kNumSlots> slots{};
  std::array<ModRouting, kNumFixed> fixed{};
  double base[kNumDst] = {}; // panel values (knobs), volts

  void reset()
  {
    for (int d = 0; d < kNumDst; ++d)
    {
      cur[d] = target[d] = base[d];
      inc[d] = 0.0;
    }
    for (double& l : late) l = 0.0;
    nAudio = 0;
    primed = false;
  }

  // Control-rate evaluation. `src` holds every source's current value
  // (normalised). `steps`: number of oversampled samples until the next block.
  void block(const double (&src)[kNumSrc], int steps)
  {
    double sum[kNumDst];
    for (int d = 0; d < kNumDst; ++d) sum[d] = base[d];
    auto add = [&](Dst d, double v) {
      if (d != Dst::None) sum[int(d)] += v * dstInfo(d).span;
    };
    for (int f = 0; f < kNumFixed; ++f)
      if (fixed[size_t(f)].amount != 0.0) add(fixed[size_t(f)].dst, src[int(fixedSource(f))] * fixed[size_t(f)].amount);

    // slots in order; a slot sees the modulation of its own amount by the fixed
    // routings and by earlier slots now, by later slots one block late
    double lateNext[kNumSlots] = {};
    nAudio = 0;
    for (int i = 0; i < kNumSlots; ++i)
    {
      const ModSlot& s = slots[size_t(i)];
      if (s.src == Src::None || s.dst == Dst::None || !srcInfo(s.src).available) continue;
      const int amtDst = int(Dst::Slot1Amt) + i;
      const double amt = std::clamp(s.amount + (sum[amtDst] - base[amtDst]) + late[i], -1.0, 1.0);
      if (srcInfo(s.src).audio && dstInfo(s.dst).audio)
      {
        audioSlots[nAudio++] = {s.src, amt * dstInfo(s.dst).span, s.dst};
        continue;
      }
      const double v = src[int(s.src)] * amt;
      const int d = int(s.dst);
      if (d >= int(Dst::Slot1Amt) && d <= int(Dst::Slot8Amt) && d - int(Dst::Slot1Amt) <= i)
        lateNext[d - int(Dst::Slot1Amt)] += v * dstInfo(s.dst).span;
      else
        add(s.dst, v);
    }
    for (int i = 0; i < kNumSlots; ++i) late[i] = lateNext[i];

    // ramp every destination to its new value over the block
    const double inv = 1.0 / std::max(steps, 1);
    for (int d = 0; d < kNumDst; ++d)
    {
      const DstInfo& di = dstInfo(Dst(d));
      target[d] = d == 0 ? 0.0 : std::clamp(sum[d], di.lo, di.hi);
      if (!primed) cur[d] = target[d];
      inc[d] = (target[d] - cur[d]) * inv;
    }
    primed = true;
  }

  // advance the control ramps by one oversampled sample
  void tick()
  {
    for (int d = 1; d < kNumDst; ++d) cur[d] += inc[d];
  }

  // control-rate value of a destination (volts), ramped
  double ctl(Dst d) const { return cur[int(d)]; }

  // control + audio-rate value; `audio` holds the audio sources' values of the
  // previous oversampled sample (normalised)
  double value(Dst d, const double (&audio)[kNumSrc]) const
  {
    double v = cur[int(d)];
    for (int k = 0; k < nAudio; ++k)
      if (audioSlots[k].dst == d) v += audio[int(audioSlots[k].src)] * audioSlots[k].gain;
    const DstInfo& di = dstInfo(d);
    return std::clamp(v, di.lo, di.hi);
  }
  bool hasAudio(Dst d) const
  {
    for (int k = 0; k < nAudio; ++k)
      if (audioSlots[k].dst == d) return true;
    return false;
  }
  int audioSlotCount() const { return nAudio; }

private:
  struct AudioSlot
  {
    Src src;
    double gain; // amount x span
    Dst dst;
  };
  AudioSlot audioSlots[kNumSlots] = {};
  int nAudio = 0;
  double cur[kNumDst] = {}, target[kNumDst] = {}, inc[kNumDst] = {};
  double late[kNumSlots] = {};
  bool primed = false;
};

} // namespace boucla
