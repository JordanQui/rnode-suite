// One Boucla voice: 259 complex oscillator and 266 uncertainty source -> one
// 292C channel, driven by the modulation matrix.
//
// Rates:
//   host rate (fs):      MIDI, vactrol LED drivers (259 index/order, 292C
//                        control path), 292C offset
//   control blocks:      matrix evaluation every ModMatrix::kBlock host samples,
//                        linear ramps of every destination
//   oversampled (fs*os): oscillator cores, folder, 292C audio path, and every
//                        audio-rate matrix slot
// The vactrol-driven destinations (FM/AM index, order, 292C CV) take the
// audio-rate modulation once per host sample: their LED drivers and cells are
// far slower than the host rate (cell bandwidth < 1 kHz, see docs/02).
//
// 281: four function generators per voice, at the host rate. Their pulse
// inputs take, per section, the keyboard pulse (10 V for 1 ms, then 5 V while
// the key is held: a 10/5 V trigger/gate, with which TRANSIENT works as
// designed, see docs/06), the end pulse of the previous section (chains,
// "A triggers B"), or nothing. The 266 is at host rate except for its
// independent MM5837 clock grid, advanced during the oversampled audio loop.
#pragma once

#include "Cwg259.h"
#include "Fg281.h"
#include "Lpg292C.h"
#include "ModMatrix.h"
#include "Oversampling.h"
#include "Osc258.h"
#include "Quality.h"
#include "Sou266.h"

#include <vector>

namespace boucla
{

enum class FgTrig
{
  Off = 0,
  Key = 1,      // keyboard trigger/gate
  Previous = 2  // end pulse of the previous section (A takes D's)
};

struct FgPanel
{
  double attack = 0.2, decay = 0.4; // pot positions
  FgMode mode = FgMode::Transient;
  FgTrig trig = FgTrig::Key;
};

enum class SouClock : uint8_t { Off, Key, Fg1, Fg2, Fg3, Fg4, Frv1, Frv2 };
enum class VoiceOscillator : uint8_t { Complex259, Dual258 };
// Keep existing numeric choices stable for saved host sessions.
enum class LpgInput : uint8_t { Off, Oscillator, Osc258A, Osc258B, Noise266, Osc258Dual };

struct ExtraLpgPanel
{
  LpgInput input = LpgInput::Off;
  LpgMode mode = LpgMode::Both;
  double manualLevel = 0.0;
  Src cvSource = Src::None;
  double cvDepth = 0.0;
  double outGain = 1.0; // virtual mixer level after the channel (plug-in, not on the 292C)
};

struct SouPanel
{
  double frvRate[2] = {7.5, 7.5};
  double quantization = 7.5, probability = 7.5, integration = 7.5;
  SouClock quantClock = SouClock::Key, storedClock = SouClock::Key, sampleClock = SouClock::Key;
};

struct VoicePanel
{
  FgPanel fg[4];
  SouPanel sou;
  VoiceOscillator oscillator = VoiceOscillator::Complex259;
  double shape258[2] = {0.0, 0.0}; // sine → saw / square
  double mix258 = 0.5;            // 0 = oscillator 1, 1 = oscillator 2
  double fm258[2] = {0.0, 0.0};   // linear FM attenuators
  double poTuneHz = 130.81; // PO frequency at C4 with all CVs at 0 V
  double moTuneHz = 261.63;
  double moKeyTrack = 1.0;  // 0..1: MO follows the keyboard CV
  double bendSemis = 2.0;
  double glideSeconds = 0.0;
  int glideMode = 4; // rate, time, legato rate/time, exponential
  bool fmLinear = false;
  LpgMode lpgMode = LpgMode::Both;
  LpgInput lpgInput = LpgInput::Oscillator;
  Src lpgCvSource = Src::None; // optional normalled CV patch on the voice panel
  double lpgCvDepth = 0.0;
  // Virtual mixer level after channel A (plug-in addition: in a Buchla system
  // the 292C outputs go to a mixer; the module itself has no output pot).
  double lpgOutGain = 1.0;
  ExtraLpgPanel extraLpg[3];
};

class Voice
{
public:
  ModMatrix matrix;
  VoicePanel panel;

  void setup(double hostRate, Quality q, uint32_t seed)
  {
    fs = hostRate;
    configureQuality(q);
    // Keep the original module tolerances stable when new modules are added.
    Rng rng(seed);
    cwg.setup(fs * os, spec, &rng);
    lpg.setup(PhotocellParams{}, &rng);
    for (auto& f : fgs) f.setup(&rng);
    uncertainty.setup(&rng);
    Rng expansion(seed ^ 0x5A8266u);
    dual258.setup(fs * os, &expansion);
    for (auto& channel : extraLpg) channel.setup(PhotocellParams{}, &expansion);
    for (int i = 0; i < 3; ++i)
    {
      const auto mode = i == 0 ? Quality::Studio : i == 1 ? Quality::Ultra : Quality::Eco;
      const auto cfg = cappedQuality(mode);
      decModes[size_t(i)].setup(cfg.oversampling, cfg.longDecimator);
    }
    if (q == Quality::Reference) referenceDec.setup(os, spec.longDecimator);
    dec = q == Quality::Reference ? &referenceDec : &decModes[size_t(qualityIndex(q))];
    blk.assign(size_t(q == Quality::Reference ? 32 : 8), 0.0);
    reset();
  }
  void setQuality(Quality q)
  {
    if (q == currentQuality || q == Quality::Reference) return;
    configureQuality(q);
    cwg.setSampleRate(fs * os);
    dual258.setSampleRate(fs * os);
    dec = &decModes[size_t(qualityIndex(q))];
    dec->reset();
    blockLeft = 0;
  }
  // Decimator group delay, in host samples (for latency compensation)
  double latency() const { return dec->latency(); }

  void reset()
  {
    cwg.reset();
    dual258.reset();
    lpg.reset();
    for (auto& channel : extraLpg) channel.reset();
    for (auto& f : fgs) f.reset();
    uncertainty.reset();
    souWasUsed = false;
    frvClocks[0] = frvClocks[1] = 0;
    frvPulse[0] = frvPulse[1] = false;
    sinceOn = 1e9;
    syncOutGains();
    for (auto& d : decModes) d.reset();
    if (currentQuality == Quality::Reference) referenceDec.reset();
    matrix.reset();
    blockLeft = 0;
    for (double& a : audio) a = 0.0;
    gate = 0.0;
    active = false;
    velocity = 0.0;
    polyPressure = 0.0;
    pitchNote = double(note);
    glideOn = false;
    glideStep = 0.0;
    retriggerLow = 0;
    masterBendSemis = 0.0;
    lastKeyV = 0.0;
  }

  void noteOn(int n, double vel, bool glide = false)
  {
    const bool wasHeld = gate > 0.0;
    const bool hadPitch = active;
    // A released voice can still be audible through the slow photocell. Its
    // previous CV ramp and audio-rate sources must not drive the next strike.
    if (!wasHeld && hadPitch && fgs[0].output() < 0.01 && !fgs[0].attacking())
    {
      matrix.reset();
      blockLeft = 0;
      for (double& a : audio) a = 0.0;
      for (auto& f : fgs) f.reset();
      cwg.resetModulation();
    }
    note = n;
    velocity = vel;
    gate = 1.0;
    sinceOn = 0.0;
    active = true;
    retriggerLow = wasHeld ? 1 : 0;
    beginGlide(glide && hadPitch);
  }
  void legato(int n, bool glide)
  {
    note = n;
    beginGlide(glide);
  }
  void noteOff() { gate = 0.0; }
  bool keyHeld() const { return gate > 0.0; }
  void setMasterBendSemis(double v) { masterBendSemis = v; }
  void setPolyPressure(double v) { polyPressure = v; }
  bool isActive() const { return active; }
  int currentNote() const { return note; }
  double pitchVoltage() const { return lastKeyV; }
  double functionVoltage(int i) const { return fgs[i].output(); }
  double gateResistance() const { return lpg.vactrol().r1(); }
  const Sou266& sou() const { return uncertainty; }

  // Renders n host samples, added to out
  void render(const MidiControllers& mc, double* out, int n)
  {
    bool useA = panel.lpgInput != LpgInput::Off || matrix.base[int(Dst::LpgAudioIn)] != 0.0;
    for (const auto& slot : matrix.slots)
      if (slot.dst == Dst::LpgAudioIn && slot.src != Src::None && slot.amount != 0.0) useA = true;
    if (useA) lpg.setMode(panel.lpgMode);
    bool extraUsed[3];
    for (int j = 0; j < 3; ++j)
    {
      extraUsed[j] = panel.extraLpg[j].input != LpgInput::Off;
      if (extraUsed[j]) extraLpg[j].setMode(panel.extraLpg[j].mode);
    }
    auto is258Input = [](LpgInput input) {
      return input == LpgInput::Osc258A || input == LpgInput::Osc258B || input == LpgInput::Osc258Dual;
    };
    bool use258 = panel.oscillator == VoiceOscillator::Dual258 || (useA && is258Input(panel.lpgInput));
    for (int j = 0; j < 3; ++j)
      if (extraUsed[j] && is258Input(panel.extraLpg[j].input)) use258 = true;
    for (const auto& slot : matrix.slots)
      if (slot.amount != 0.0 && slot.dst != Dst::None &&
          slot.src >= Src::Osc258Tri1 && slot.src <= Src::Osc258Out2) use258 = true;
    // A disconnected module cannot affect the output. This matters for the
    // 266: its exact noise network clocks at 198.8 kHz even when unpatched.
    bool useSou = false;
    bool useFg[4] = {};
    for (const auto& slot : matrix.slots)
    {
      if (slot.amount == 0.0 || slot.dst == Dst::None) continue;
      const int s = int(slot.src);
      useSou |= (s >= int(Src::SouFluct1) && s <= int(Src::SouSample2)) ||
                (s >= int(Src::SouNoise) && s <= int(Src::SouTriangle));
      if (s >= int(Src::Fg1) && s <= int(Src::Fg4)) useFg[s - int(Src::Fg1)] = true;
    }
    if (useA)
    {
      const int normalled = int(panel.lpgCvSource);
      useSou |= panel.lpgCvDepth != 0.0 && ((normalled >= int(Src::SouFluct1) && normalled <= int(Src::SouSample2)) ||
                (normalled >= int(Src::SouNoise) && normalled <= int(Src::SouTriangle)));
      if (panel.lpgCvDepth != 0.0 && normalled >= int(Src::Fg1) && normalled <= int(Src::Fg4))
        useFg[normalled - int(Src::Fg1)] = true;
      useSou |= panel.lpgInput == LpgInput::Noise266;
    }
    for (int j = 0; j < 3; ++j)
      if (extraUsed[j])
      {
        const int cs = int(panel.extraLpg[j].cvSource);
        useSou |= panel.extraLpg[j].input == LpgInput::Noise266 || (panel.extraLpg[j].cvDepth != 0.0 && (
                  (cs >= int(Src::SouFluct1) && cs <= int(Src::SouSample2)) ||
                  (cs >= int(Src::SouNoise) && cs <= int(Src::SouTriangle))));
        if (panel.extraLpg[j].cvDepth != 0.0 && cs >= int(Src::Fg1) && cs <= int(Src::Fg4))
          useFg[cs - int(Src::Fg1)] = true;
      }
    if (useSou)
      for (SouClock c : {panel.sou.quantClock, panel.sou.storedClock, panel.sou.sampleClock})
        if (c >= SouClock::Fg1 && c <= SouClock::Fg4) useFg[int(c) - int(SouClock::Fg1)] = true;
    for (int pass = 0; pass < 4; ++pass)
      for (int k = 0; k < 4; ++k)
        if (useFg[k] && panel.fg[k].trig == FgTrig::Previous) useFg[(k + 3) % 4] = true;
    bool normalledStrike = useA && panel.lpgCvDepth == 0.0 &&
                          matrix.base[int(Dst::LpgCv)] == 0.0 && matrix.base[int(Dst::LpgOffset)] == 0.0;
    int strikeRoutes = 0;
    for (const auto& slot : matrix.slots)
      if (slot.amount != 0.0)
      {
        if (slot.dst == Dst::LpgOffset) normalledStrike = false;
        if (slot.dst == Dst::LpgCv)
        {
          ++strikeRoutes;
          if (slot.src != Src::Fg1 || slot.amount <= 0.0) normalledStrike = false;
        }
      }
    normalledStrike = normalledStrike && strikeRoutes == 1;
    if (useSou && !souWasUsed) uncertainty.reset();
    souWasUsed = useSou;
    const double dtH = 1.0 / fs, dtO = 1.0 / (fs * os);
    for (int i = 0; i < n; ++i)
    {
      if (blockLeft == 0)
      {
        fillControlSources(mc);
        matrix.block(src, ModMatrix::kBlock * os);
        blockLeft = ModMatrix::kBlock;
      }
      // 266: host-rate control sections. The noise source runs on its own
      // 198.8 kHz clock and is advanced in the oversampled audio loop below.
      if (useSou)
      {
        Sou266Inputs in;
        for (int k = 0; k < 2; ++k)
        {
          in.frvPot[k] = panel.sou.frvRate[k];
          in.frvCv[k] = matrix.ctl(k == 0 ? Dst::SouFrv1Rate : Dst::SouFrv2Rate);
        }
        in.qrvPulse = souPulse(panel.sou.quantClock);
        in.srvPulse = souPulse(panel.sou.storedClock);
        in.shPulse = souPulse(panel.sou.sampleClock);
        in.qrvPot = panel.sou.quantization;
        in.qrvCv = matrix.ctl(Dst::SouQuantCv);
        in.srvPot = panel.sou.probability;
        in.srvCv = matrix.ctl(Dst::SouStoredCv);
        in.shIn = matrix.ctl(Dst::SouSampleIn);
        in.intIn = matrix.ctl(Dst::SouIntegrIn);
        in.intPot = panel.sou.integration;
        in.intCv = matrix.ctl(Dst::SouIntegrRate);
        uncertainty.stepControl(in, dtH);
        audio[int(Src::SouFluct1)] = uncertainty.frv[0].output() / 10.0;
        audio[int(Src::SouFluct2)] = uncertainty.frv[1].output() / 10.0;
        audio[int(Src::SouQuant1)] = uncertainty.qrv.out2n() / 10.0;
        audio[int(Src::SouQuant2)] = uncertainty.qrv.outN1() / 10.0;
        audio[int(Src::SouStored)] = uncertainty.srv.out1() / 10.0;
        audio[int(Src::SouStored2)] = uncertainty.srv.out2() / 10.0;
        audio[int(Src::SouSample1)] = uncertainty.sh.out1() / 10.0;
        audio[int(Src::SouSample2)] = uncertainty.sh.out2() / 10.0;
        audio[int(Src::SouIntegr)] = uncertainty.integ.output() / 13.0;
        for (int k = 0; k < 2; ++k)
        {
          const long count = uncertainty.frv[k].clockCount();
          frvPulse[k] = count != frvClocks[k];
          frvClocks[k] = count;
        }
      }
      --blockLeft;
      // 281 sections (host rate): keyboard 10/5 V pulse, chains
      {
        const double key = retriggerLow > 0 ? 0.0 : gate > 0.0 ? (sinceOn < 0.001 ? 10.0 : 5.0) : 0.0;
        if (retriggerLow > 0) --retriggerLow;
        sinceOn += dtH;
        double pulses[4];
        for (int k = 0; k < 4; ++k) pulses[k] = fgs[k].pulseOut();
        for (int k = 0; k < 4; ++k)
        {
          if (!useFg[k]) continue;
          const FgPanel& fp = panel.fg[k];
          Fg281Params q;
          q.attack = fp.attack;
          q.decay = fp.decay;
          q.mode = fp.mode;
          q.attackCv = matrix.ctl(Dst(int(Dst::Fg1Attack) + 2 * k));
          q.decayCv = matrix.ctl(Dst(int(Dst::Fg1Decay) + 2 * k));
          const double vin = fp.trig == FgTrig::Key ? key : fp.trig == FgTrig::Previous ? pulses[(k + 3) % 4] : 0.0;
          fgs[k].step(q, vin, dtH);
          audio[int(Src::Fg1) + k] = fgs[k].output() / (480.0 / 47.0);
        }
      }
      // host-rate parts: LED drivers of the vactrols, 292C control path
      Cwg259Params& p = params;
      p.fmIndex = matrix.value(Dst::FmIndex, audio) / 10.0;
      p.amIndex = matrix.value(Dst::AmIndex, audio) / 10.0;
      p.order = matrix.value(Dst::Order, audio) / 10.0;
      p.fmLinear = panel.fmLinear;
      if (panel.oscillator == VoiceOscillator::Complex259) cwg.control(p, dtH);
      if (useA)
      {
        lpg.setOffset(matrix.ctl(Dst::LpgOffset) / 10.0);
        lpg.controlStep(matrix.value(Dst::LpgCv, audio) +
                        10.0 * panel.lpgCvDepth * audio[int(panel.lpgCvSource)], dtH);
      }
      for (int j = 0; j < 3; ++j)
        if (extraUsed[j])
        {
          const auto& ep = panel.extraLpg[j];
          extraLpg[j].setOffset(ep.manualLevel / 10.0);
          extraLpg[j].controlStep(matrix.value(Dst(int(Dst::LpgBCv) + j), audio) +
                                  10.0 * ep.cvDepth * audio[int(ep.cvSource)], dtH);
        }
      // oversampled parts
      if (glideOn)
      {
        if (panel.glideMode == 4)
        {
          const double a = 1.0 - std::exp(-1.0 / (fs * panel.glideSeconds));
          pitchNote += a * (double(note) - pitchNote);
        }
        else
        {
          pitchNote += glideStep;
          if ((glideStep > 0.0 && pitchNote > double(note)) ||
              (glideStep < 0.0 && pitchNote < double(note))) pitchNote = double(note);
        }
        if (std::abs(pitchNote - double(note)) < 1e-4) { pitchNote = double(note); glideOn = false; }
      }
      const double keyV = (pitchNote - 60.0) * 0.1 +
                          (mc.bend * panel.bendSemis + masterBendSemis) * 0.1; // 1.2 V/oct
      lastKeyV = keyV;
      // 10 ms smoothing of the mixer levels (no zipper noise when automated)
      const double gainCoef = 1.0 - std::exp(-dtO / 0.01);
      for (int k = 0; k < os; ++k)
      {
        outGainNow[0] += gainCoef * (panel.lpgOutGain - outGainNow[0]);
        for (int j = 0; j < 3; ++j) outGainNow[j + 1] += gainCoef * (panel.extraLpg[j].outGain - outGainNow[j + 1]);
        matrix.tick();
        p.poHz = panel.poTuneHz * std::exp2((keyV + matrix.value(Dst::PoPitch, audio)) / 1.2);
        p.moHz = panel.moTuneHz *
                 std::exp2((panel.moKeyTrack * keyV + matrix.value(Dst::MoPitch, audio)) / 1.2);
        p.linFm = matrix.value(Dst::PoLinFm, audio);
        p.timbre = matrix.value(Dst::Timbre, audio) / 10.0;
        p.symmetry = matrix.value(Dst::Symmetry, audio) / 5.0;
        p.lock = matrix.value(Dst::Lock, audio) / 10.0;
        double oscOut = 0.0;
        if (panel.oscillator == VoiceOscillator::Complex259)
          oscOut = cwg.step(p);
        if (use258)
        {
          Osc258Params q[2];
          q[0].baseHz = p.poHz;
          q[1].baseHz = p.moHz;
          for (int j = 0; j < 2; ++j)
          {
            q[j].shape = panel.shape258[j];
            q[j].shapeCv = matrix.value(j == 0 ? Dst::Osc258Shape1 : Dst::Osc258Shape2, audio);
            q[j].fmDepth = panel.fm258[j];
            q[j].fmIn = matrix.value(j == 0 ? Dst::Osc258Fm1 : Dst::Osc258Fm2, audio);
          }
          dual258.step(q);
        }
        const double mix = std::clamp(panel.mix258, 0.0, 1.0);
        const double dualOut = (1.0 - mix) * dual258.osc[0].output() + mix * dual258.osc[1].output();
        if (panel.oscillator == VoiceOscillator::Dual258) oscOut = dualOut;
        auto channelInput = [&](LpgInput source) -> double {
          switch (source)
          {
          case LpgInput::Off: return 0.0;
          case LpgInput::Oscillator: return oscOut;
          case LpgInput::Osc258A: return dual258.osc[0].output();
          case LpgInput::Osc258B: return dual258.osc[1].output();
          case LpgInput::Osc258Dual: return dualOut;
          case LpgInput::Noise266: return audio[int(Src::SouNoise)] * 5.0;
          }
          return 0.0;
        };
        double y = 0.0;
        if (useA)
        {
          const double audioIn = channelInput(panel.lpgInput) + matrix.value(Dst::LpgAudioIn, audio);
          y = lpg.audioStep(audioIn, dtO);
          // A normalled keyboard strike has no continuously driven CV. Once
          // the 281 has finished, taper the last part of the photocell tail so
          // the voice reaches silence before it is returned to the allocator.
          if (normalledStrike && gate == 0.0 && fgs[0].output() < 0.01 && !fgs[0].attacking())
            y *= std::clamp((3.0e6 - lpg.vactrol().r1()) / 2.5e6, 0.0, 1.0);
          y *= outGainNow[0];
        }
        for (int j = 0; j < 3; ++j)
          if (extraUsed[j]) y += extraLpg[j].audioStep(channelInput(panel.extraLpg[j].input), dtO) * outGainNow[j + 1];
        blk[size_t(k)] = y;
        // audio sources for the next oversampled sample (normalised)
        if (panel.oscillator == VoiceOscillator::Complex259)
        {
          audio[int(Src::MoTri)] = cwg.moTri() / 2.0;
          audio[int(Src::MoSquare)] = cwg.moSquare() / 4.29;
          audio[int(Src::PoTri)] = cwg.tri() / 2.5;
          audio[int(Src::PoSine)] = cwg.sine() / 2.5;
          audio[int(Src::PoSquare)] = cwg.square() / 4.29;
          audio[int(Src::CwgOut)] = cwg.out() / 5.0;
        }
        else
        {
          for (int s = int(Src::MoTri); s <= int(Src::CwgOut); ++s) audio[s] = 0.0;
        }
        if (use258)
        {
          audio[int(Src::Osc258Tri1)] = dual258.osc[0].triangle() / 2.5;
          audio[int(Src::Osc258Sine1)] = dual258.osc[0].sine() / 5.0;
          audio[int(Src::Osc258Out1)] = dual258.osc[0].output() / 5.0;
          audio[int(Src::Osc258Tri2)] = dual258.osc[1].triangle() / 2.5;
          audio[int(Src::Osc258Sine2)] = dual258.osc[1].sine() / 5.0;
          audio[int(Src::Osc258Out2)] = dual258.osc[1].output() / 5.0;
        }
        else
          for (int s = int(Src::Osc258Tri1); s <= int(Src::Osc258Out2); ++s) audio[s] = 0.0;
        audio[int(Src::LpgOut)] = y / 5.0;
        if (useSou)
        {
          uncertainty.noise.advance(dtO);
          audio[int(Src::SouNoise)] = uncertainty.noise.white() / 5.0;
          audio[int(Src::SouFlat)] = uncertainty.noise.pink() / 5.0;
          audio[int(Src::SouMinus3)] = uncertainty.noise.brown() / 5.0;
          audio[int(Src::SouTriangle)] = (uncertainty.noise.triangle() - 4.5) / 5.0;
        }
      }
      const double y = dec->process(blk.data());
      out[i] += y;
      // a voice is free once the gate is off and the cell has closed
      bool closed = !useA || lpg.vactrol().r1() > (normalledStrike ? 3e6 : 5e6);
      for (int j = 0; j < 3; ++j)
        if (extraUsed[j]) closed = closed && extraLpg[j].vactrol().r1() > 5e6;
      if (gate == 0.0 && closed &&
          (!useFg[0] || (fgs[0].output() < 0.01 && !fgs[0].attacking()))) active = false;
    }
  }

  // default patch: 281 A (transient, keyboard) strikes the 292C, 281 B
  // sweeps the timbre, velocity on timbre
  void defaultPatch()
  {
    matrix.slots = {};
    matrix.fixed = {};
    for (double& b : matrix.base) b = 0.0;
    panel.fg[0] = {0.0, 0.35, FgMode::Transient, FgTrig::Key};
    panel.fg[1] = {0.0, 0.25, FgMode::Transient, FgTrig::Key};
    panel.fg[2] = {0.3, 0.3, FgMode::Transient, FgTrig::Off};
    panel.fg[3] = {0.3, 0.3, FgMode::Transient, FgTrig::Off};
    matrix.slots[0] = {Src::Fg1, 1.0, Dst::LpgCv};
    matrix.slots[1] = {Src::Fg2, 0.4, Dst::Timbre};
    matrix.fixed[frVelocity] = {0.4, Dst::Timbre};
    matrix.base[int(Dst::Order)] = 10.0;
    matrix.base[int(Dst::Timbre)] = 2.0;
  }

private:
  static int qualityIndex(Quality q)
  {
    return q == Quality::Ultra ? 1 : q == Quality::Eco ? 2 : 0;
  }
  QualitySpec cappedQuality(Quality q) const
  {
    auto cfg = qualitySpec(q);
    const double ceiling = q == Quality::Eco ? 100000.0 : q == Quality::Studio ? 200000.0 : 400000.0;
    if (q != Quality::Reference)
      while (cfg.oversampling > 1 && fs * cfg.oversampling > ceiling) cfg.oversampling /= 2;
    return cfg;
  }
  void configureQuality(Quality q)
  {
    currentQuality = q;
    spec = cappedQuality(q);
    os = spec.oversampling;
  }
  void beginGlide(bool enabled)
  {
    glideOn = enabled && panel.glideSeconds > 0.0 && std::abs(double(note) - pitchNote) > 1e-4;
    if (!glideOn) { pitchNote = double(note); glideStep = 0.0; return; }
    if (panel.glideMode == 4) return;
    const bool fixedRate = panel.glideMode == 0 || panel.glideMode == 2;
    const double duration = panel.glideSeconds * (fixedRate ? std::abs(double(note)-pitchNote)/12.0 : 1.0);
    glideStep = (double(note)-pitchNote) / std::max(1.0, duration * fs);
  }
  void fillControlSources(const MidiControllers& mc)
  {
    src[int(Src::Velocity)] = velocity;
    src[int(Src::Key)] = (note - 60) / 60.0;
    src[int(Src::Gate)] = gate;
    src[int(Src::PolyPressure)] = polyPressure;
    src[int(Src::PitchBend)] = mc.bend;
    src[int(Src::ModWheel)] = mc.wheel;
    src[int(Src::Pressure)] = std::max(mc.pressure, polyPressure);
    src[int(Src::Breath)] = mc.breath;
    src[int(Src::Foot)] = mc.foot;
    src[int(Src::Expression)] = mc.expression;
    src[int(Src::Slide)] = mc.slide;
    // audio sources sampled at block rate for control-rate destinations
    for (int s = int(Src::MoTri); s <= int(Src::LpgOut); ++s) src[s] = audio[s];
    for (int k = 0; k < 4; ++k) src[int(Src::Fg1) + k] = audio[int(Src::Fg1) + k];
    for (int s = int(Src::SouFluct1); s <= int(Src::SouSample2); ++s) src[s] = audio[s];
    for (int s = int(Src::SouNoise); s <= int(Src::SouTriangle); ++s) src[s] = audio[s];
    for (int s = int(Src::Osc258Tri1); s <= int(Src::Osc258Out2); ++s) src[s] = audio[s];
  }

  double souPulse(SouClock clock) const
  {
    switch (clock)
    {
    case SouClock::Off: return 0.0;
    case SouClock::Key: return gate > 0.0 && sinceOn < 0.001 ? 10.0 : 0.0;
    case SouClock::Fg1: case SouClock::Fg2: case SouClock::Fg3: case SouClock::Fg4:
      return fgs[int(clock) - int(SouClock::Fg1)].pulseOut();
    case SouClock::Frv1: case SouClock::Frv2:
      return frvPulse[int(clock) - int(SouClock::Frv1)] ? 10.0 : 0.0;
    default: return 0.0;
    }
  }

  Cwg259 cwg;
  Dual258 dual258;
  Lpg292C lpg;
  Lpg292C extraLpg[3];
  Fg281 fgs[4];
  Sou266 uncertainty;
  long frvClocks[2] = {};
  bool frvPulse[2] = {};
  double sinceOn = 1e9;
  std::array<Decimator, 3> decModes;
  Decimator referenceDec;
  Decimator* dec = nullptr;
  Quality currentQuality = Quality::Studio;
  QualitySpec spec{};
  Cwg259Params params;
  std::vector<double> blk;
  double outGainNow[4] = {1.0, 1.0, 1.0, 1.0}; // smoothed mixer levels, channels A-D
  void syncOutGains()
  {
    outGainNow[0] = panel.lpgOutGain;
    for (int j = 0; j < 3; ++j) outGainNow[j + 1] = panel.extraLpg[j].outGain;
  }
  double fs = 48000.0;
  int os = 4;
  int blockLeft = 0;
  double src[kNumSrc] = {};
  double audio[kNumSrc] = {};
  int note = 60;
  double velocity = 0.0, gate = 0.0, polyPressure = 0.0;
  bool active = false;
  bool souWasUsed = false;
  double pitchNote = 60.0, masterBendSemis = 0.0;
  double lastKeyV = 0.0;
  double glideStep = 0.0;
  bool glideOn = false;
  int retriggerLow = 0;
};

} // namespace boucla
