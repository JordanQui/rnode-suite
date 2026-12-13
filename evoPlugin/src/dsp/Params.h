// Evolver program parameters (mono Evolver, manual v2/v3 ranges).
// Values are kept in the Evolver's native integer units; the engine does the
// conversion to physical quantities. JUCE-independent so the offline renderer
// can use it.
#pragma once

#include <array>
#include <string>
#include <vector>

namespace evo
{

// highest modulation destination (see enum Dest)
constexpr int kDestMax = 94;
// highest modulation source offered in the menus (see enum Source)
constexpr int kSrcMax = 19;

// X-macro: ID, display name, min, max, default, label-set
// label-sets: 0 none, see labelsFor()
#define EVO_PARAMS(X)                                                   \
  /* Oscillator 1 (analog, left) */                                     \
  X(o1Freq, "Osc1 Freq", 0, 120, 48, kNote)                             \
  X(o1Fine, "Osc1 Fine", -50, 50, 0, kNone)                             \
  X(o1Shape, "Osc1 Shape", 0, 102, 0, kAnalogShape)                     \
  X(o1Wave, "Osc1 Wave", 0, 5, 0, kAnalogWave)                          \
  X(o1Level, "Osc1 Level", 0, 100, 50, kNone)                           \
  X(o1Pan, "Osc1 Pan", -50, 50, 0, kPanPos)                         \
  X(o1Glide, "Osc1 Glide", 0, 100, 0, kNone)                            \
  X(sync21, "Sync 2->1", 0, 1, 0, kOffOn)                               \
  /* Oscillator 2 (analog, right) */                                    \
  X(o2Freq, "Osc2 Freq", 0, 120, 48, kNote)                             \
  X(o2Fine, "Osc2 Fine", -50, 50, 0, kNone)                             \
  X(o2Shape, "Osc2 Shape", 0, 102, 0, kAnalogShape)                     \
  X(o2Wave, "Osc2 Wave", 0, 5, 0, kAnalogWave)                          \
  X(o2Level, "Osc2 Level", 0, 100, 50, kNone)                           \
  X(o2Pan, "Osc2 Pan", -50, 50, 0, kPanPos)                         \
  X(o2Glide, "Osc2 Glide", 0, 100, 0, kNone)                            \
  /* Oscillator 3 (digital, left) */                                    \
  X(o3Freq, "Osc3 Freq", 0, 120, 48, kNote)                             \
  X(o3Fine, "Osc3 Fine", -50, 50, 0, kNone)                             \
  X(o3Shape, "Osc3 Wave", 1, 128, 1, kNone)                             \
  /* polymorphic: Evolver waves or a Mutable Instruments Plaits engine */ \
  X(o3Model, "Osc3 Model", 0, 24, 0, kMacroModel)                     \
  X(o3Harm, "Osc3 Harmonics", 0, 100, 50, kNone)                       \
  X(o3Timbre, "Osc3 Timbre", 0, 100, 50, kNone)                        \
  X(o3Morph, "Osc3 Morph", 0, 100, 50, kNone)                          \
  X(o3Out, "Osc3 Output", 0, 1, 0, kMacroOut)                          \
  X(o3Trig, "Osc3 Trigger", 0, 1, 0, kMacroTrig)                       \
  X(o3Level, "Osc3 Level", 0, 100, 0, kNone)                            \
  X(o3Pan, "Osc3 Pan", -50, 50, 0, kPanPos)                         \
  X(o3Glide, "Osc3 Glide", 0, 100, 0, kNone)                            \
  X(fm43, "FM 4->3", 0, 100, 0, kNone)                                  \
  X(o3ShapeSeq, "Osc3 Shape Seq", 0, 4, 0, kShapeSeq)                   \
  X(rm43, "Ring Mod 4->3", 0, 100, 0, kNone)                            \
  /* Oscillator 4 (digital, right) */                                   \
  X(o4Freq, "Osc4 Freq", 0, 120, 48, kNote)                             \
  X(o4Fine, "Osc4 Fine", -50, 50, 0, kNone)                             \
  X(o4Shape, "Osc4 Wave", 1, 128, 1, kNone)                             \
  /* polymorphic: Evolver waves or a Mutable Instruments Plaits engine */ \
  X(o4Model, "Osc4 Model", 0, 24, 0, kMacroModel)                     \
  X(o4Harm, "Osc4 Harmonics", 0, 100, 50, kNone)                       \
  X(o4Timbre, "Osc4 Timbre", 0, 100, 50, kNone)                        \
  X(o4Morph, "Osc4 Morph", 0, 100, 50, kNone)                          \
  X(o4Out, "Osc4 Output", 0, 1, 0, kMacroOut)                          \
  X(o4Trig, "Osc4 Trigger", 0, 1, 0, kMacroTrig)                       \
  X(o4Level, "Osc4 Level", 0, 100, 0, kNone)                            \
  X(o4Pan, "Osc4 Pan", -50, 50, 0, kPanPos)                         \
  X(o4Glide, "Osc4 Glide", 0, 100, 0, kNone)                            \
  X(fm34, "FM 3->4", 0, 100, 0, kNone)                                  \
  X(o4ShapeSeq, "Osc4 Shape Seq", 0, 4, 0, kShapeSeq)                   \
  X(rm34, "Ring Mod 3->4", 0, 100, 0, kNone)                            \
  /* Misc voice */                                                      \
  X(oscSlop, "Osc Slop", 0, 5, 1, kNone)                                \
  X(bendRange, "Bend Range", 0, 12, 2, kNone)                           \
  X(keyMode, "Key Mode", 0, 5, 4, kKeyMode)                             \
  X(voiceMode, "Voice Mode", 0, 2, 0, kVoiceMode)                       \
  X(voices, "Voices", 1, 16, 8, kNone)                                  \
  X(oversampling, "Oversampling", 0, 3, 3, kOversampling)               \
  X(glideMode, "Glide Mode", 0, 4, 0, kGlideMode)                       \
  X(mpeBendRange, "MPE Bend Range", 1, 96, 48, kNone)                   \
  X(tuning, "Tuning", 0, 17, 0, kTuning)                                \
  X(tuningRoot, "Tuning Root", 0, 11, 0, kKey)                          \
  X(noiseVol, "Noise Volume", 0, 100, 0, kNone)                         \
  /* Lowpass (analog, per channel) */                                   \
  X(lpfFreq, "LPF Frequency", 0, 164, 164, kNone)                       \
  X(lpfEnvAmt, "LPF Env Amount", -99, 99, 0, kNone)                     \
  X(lpfAttack, "LPF Attack", 0, 110, 0, kNone)                          \
  X(lpfDecay, "LPF Decay", 0, 110, 50, kNone)                           \
  X(lpfSustain, "LPF Sustain", 0, 100, 0, kNone)                        \
  X(lpfRelease, "LPF Release", 0, 110, 30, kNone)                       \
  X(lpfRes, "LPF Resonance", 0, 100, 0, kNone)                          \
  X(lpfKeyAmt, "LPF Key Amount", 0, 100, 0, kNone)                      \
  X(lpf4Pole, "LPF 2/4 Pole", 0, 1, 1, kPoles)                          \
  X(lpfVel, "LPF Velocity", 0, 100, 0, kNone)                           \
  X(lpfAudioMod, "LPF Audio Mod", 0, 100, 0, kNone)                     \
  X(lpfSplit, "LPF Split", 0, 100, 0, kNone)                            \
  /* Highpass (digital, post VCA) */                                    \
  X(hpfFreq, "HPF Frequency", 0, 99, 0, kNone)                          \
  /* VCA (analog, per channel) */                                       \
  X(vcaLevel, "VCA Level", 0, 100, 0, kNone)                            \
  X(vcaEnvAmt, "VCA Env Amount", 0, 100, 100, kNone)                    \
  X(vcaAttack, "VCA Attack", 0, 110, 0, kNone)                          \
  X(vcaDecay, "VCA Decay", 0, 110, 50, kNone)                           \
  X(vcaSustain, "VCA Sustain", 0, 100, 100, kNone)                      \
  X(vcaRelease, "VCA Release", 0, 110, 30, kNone)                       \
  X(vcaVel, "VCA Velocity", 0, 100, 0, kNone)                           \
  X(outPan, "Output Pan", 0, 6, 0, kPan)                                \
  X(voiceVol, "Volume", 0, 100, 80, kNone)                              \
  X(envShape, "Env Shape", 0, 1, 0, kEnvShape)                          \
  /* not an Evolver parameter: amount of CV noise / feedthrough */      \
  X(cvNoise, "Env CV Noise", 0, 100, 50, kNone)                         \
  /* not Evolver parameters: analog imperfections (component tolerances, \
     asymmetric stages, VCO jitter...; 50 = nominal, 0 = ideal circuit)  \
     and the drive of the mixer in front of the filters */              \
  X(analog, "Analog Character", 0, 100, 100, kNone)                      \
  X(mixDrive, "Mixer Drive", 0, 100, 0, kNone)                          \
  /* Envelope 3 */                                                      \
  X(e3Amt, "Env3 Amount", -99, 99, 0, kNone)                            \
  X(e3Dest, "Env3 Dest", 0, kDestMax, 0, kDest)                               \
  X(e3Delay, "Env3 Delay", 0, 100, 0, kNone)                            \
  X(e3Attack, "Env3 Attack", 0, 110, 0, kNone)                          \
  X(e3Decay, "Env3 Decay", 0, 110, 50, kNone)                           \
  X(e3Sustain, "Env3 Sustain", 0, 100, 0, kNone)                        \
  X(e3Release, "Env3 Release", 0, 110, 30, kNone)                       \
  X(e3Vel, "Env3 Velocity", 0, 100, 0, kNone)                           \
  /* LFOs */                                                            \
  X(l1Freq, "LFO1 Freq", 0, 160, 60, kLfoFreq)                          \
  X(l1Shape, "LFO1 Shape", 0, 5, 0, kLfoShape)                          \
  X(l1Amt, "LFO1 Amount", 0, 100, 0, kNone)                             \
  X(l1Sync, "LFO1 Key Sync", 0, 1, 0, kOffOn)                           \
  X(l1Dest, "LFO1 Dest", 0, kDestMax, 0, kDest)                               \
  X(l2Freq, "LFO2 Freq", 0, 160, 60, kLfoFreq)                          \
  X(l2Shape, "LFO2 Shape", 0, 5, 0, kLfoShape)                          \
  X(l2Amt, "LFO2 Amount", 0, 100, 0, kNone)                             \
  X(l2Sync, "LFO2 Key Sync", 0, 1, 0, kOffOn)                           \
  X(l2Dest, "LFO2 Dest", 0, kDestMax, 0, kDest)                               \
  X(l3Freq, "LFO3 Freq", 0, 160, 60, kLfoFreq)                          \
  X(l3Shape, "LFO3 Shape", 0, 5, 0, kLfoShape)                          \
  X(l3Amt, "LFO3 Amount", 0, 100, 0, kNone)                             \
  X(l3Sync, "LFO3 Key Sync", 0, 1, 0, kOffOn)                           \
  X(l3Dest, "LFO3 Dest", 0, kDestMax, 0, kDest)                               \
  X(l4Freq, "LFO4 Freq", 0, 160, 60, kLfoFreq)                          \
  X(l4Shape, "LFO4 Shape", 0, 5, 0, kLfoShape)                          \
  X(l4Amt, "LFO4 Amount", 0, 100, 0, kNone)                             \
  X(l4Sync, "LFO4 Key Sync", 0, 1, 0, kOffOn)                           \
  X(l4Dest, "LFO4 Dest", 0, kDestMax, 0, kDest)                               \
  /* Tuned feedback */                                                  \
  X(fbFreq, "Feedback Freq", 0, 48, 0, kNone)                           \
  X(fbLevel, "Feedback Level", 0, 100, 0, kNone)                        \
  X(grunge, "Grunge", 0, 1, 0, kOffOn)                                  \
  /* Delay */                                                           \
  X(dTime1, "Delay Time 1", 0, 166, 60, kDelayTime)                     \
  X(dLevel1, "Delay Level 1", 0, 100, 0, kNone)                         \
  X(dTime2, "Delay Time 2", 0, 166, 90, kDelayTime)                     \
  X(dLevel2, "Delay Level 2", 0, 100, 0, kNone)                         \
  X(dTime3, "Delay Time 3", 0, 166, 120, kDelayTime)                    \
  X(dLevel3, "Delay Level 3", 0, 100, 0, kNone)                         \
  X(dFb1, "Delay Feedback 1", 0, 100, 0, kNone)                         \
  X(dFb2, "Delay Feedback 2", 0, 100, 0, kNone)                         \
  /* Digital trash */                                                   \
  X(distortion, "Distortion", 0, 99, 0, kNone)                          \
  X(outHack, "Output Hack", 0, 14, 0, kNone)                            \
  /* not on the Evolver: Juno-style BBD chorus and a Haas delay */      \
  X(chorusMode, "Chorus", 0, 3, 0, kChorusMode)                         \
  X(chorusMix, "Chorus Mix", 0, 100, 100, kNone)                        \
  X(haasTime, "Haas Delay", 0, 300, 0, kHaasTime)                       \
  X(haasSide, "Haas Side", 0, 1, 1, kHaasSide)                          \
  /* Mod slots */                                                       \
  X(m1Src, "Mod1 Source", 0, kSrcMax, 0, kSrc)                               \
  X(m1Amt, "Mod1 Amount", -99, 99, 0, kNone)                            \
  X(m1Dest, "Mod1 Dest", 0, kDestMax, 0, kDest)                               \
  X(m2Src, "Mod2 Source", 0, kSrcMax, 0, kSrc)                               \
  X(m2Amt, "Mod2 Amount", -99, 99, 0, kNone)                            \
  X(m2Dest, "Mod2 Dest", 0, kDestMax, 0, kDest)                               \
  X(m3Src, "Mod3 Source", 0, kSrcMax, 0, kSrc)                               \
  X(m3Amt, "Mod3 Amount", -99, 99, 0, kNone)                            \
  X(m3Dest, "Mod3 Dest", 0, kDestMax, 0, kDest)                               \
  X(m4Src, "Mod4 Source", 0, kSrcMax, 0, kSrc)                               \
  X(m4Amt, "Mod4 Amount", -99, 99, 0, kNone)                            \
  X(m4Dest, "Mod4 Dest", 0, kDestMax, 0, kDest)                               \
  /* MIDI controller routings */                                        \
  X(velAmt, "Velocity Amount", -99, 99, 0, kNone)                       \
  X(velDest, "Velocity Dest", 0, kDestMax, 0, kDest)                          \
  X(mwAmt, "ModWheel Amount", -99, 99, 0, kNone)                        \
  X(mwDest, "ModWheel Dest", 0, kDestMax, 0, kDest)                           \
  X(prAmt, "Pressure Amount", -99, 99, 0, kNone)                        \
  X(prDest, "Pressure Dest", 0, kDestMax, 0, kDest)                           \
  X(brAmt, "Breath Amount", -99, 99, 0, kNone)                          \
  X(brDest, "Breath Dest", 0, kDestMax, 0, kDest)                             \
  X(ftAmt, "Foot Amount", -99, 99, 0, kNone)                            \
  X(ftDest, "Foot Dest", 0, kDestMax, 0, kDest)                               \
  /* Sequencer */                                                       \
  X(seqOn, "Seq Run", 0, 1, 0, kOffOn)                                  \
  X(bpm, "BPM", 30, 250, 120, kNone)                                    \
  X(clockDiv, "Clock Div", 0, 12, 6, kClockDiv)                         \
  X(trigMode, "Trigger Mode", 0, 5, 0, kTrigMode)                       \
  X(s1Dest, "Seq1 Dest", 0, kDestMax, 0, kDest)                               \
  X(s2Dest, "Seq2 Dest", 0, kDestMax, 0, kDest)                               \
  X(s3Dest, "Seq3 Dest", 0, kDestMax, 0, kDest)                               \
  X(s4Dest, "Seq4 Dest", 0, kDestMax, 0, kDest)                               \
  /* not on the Evolver: Nozoid OCS-2 style morphing LFO (shape "Morph") */ \
  X(l1Morph, "LFO1 Morph", 0, 100, 0, kNone)                          \
  X(l1Sym, "LFO1 Sym", 0, 100, 50, kNone)                             \
  X(l2Morph, "LFO2 Morph", 0, 100, 0, kNone)                          \
  X(l2Sym, "LFO2 Sym", 0, 100, 50, kNone)                             \
  X(l3Morph, "LFO3 Morph", 0, 100, 0, kNone)                          \
  X(l3Sym, "LFO3 Sym", 0, 100, 50, kNone)                             \
  X(l4Morph, "LFO4 Morph", 0, 100, 0, kNone)                          \
  X(l4Sym, "LFO4 Sym", 0, 100, 50, kNone)                             \
  /* not on the Evolver: key tracking of the tuned feedback (100 = the  \
     delay follows the played note and the per-note bend, centred on C4) */ \
  X(fbKey, "Feedback Key Track", 0, 100, 0, kNone)                    \
  /* not on the Evolver: fixed routing of the MPE slide (CC74), like     \
     the pressure / breath / foot routings */                            \
  X(slAmt, "Slide Amount", -99, 99, 0, kNone)                           \
  X(slDest, "Slide Dest", 0, kDestMax, 0, kDest)

enum ParamId : int
{
#define EVO_ENUM(id, name, mn, mx, df, lab) id,
  EVO_PARAMS(EVO_ENUM)
#undef EVO_ENUM
  kNumFixedParams,
  // 4 sequences x 16 steps follow (0..100, 101 = "rst" end of sequence)
  kSeqStepBase = kNumFixedParams,
  kNumParams = kSeqStepBase + 64
};

enum LabelSet
{
  kNone, kNote, kAnalogShape, kOffOn, kShapeSeq, kKeyMode, kPoles, kPan,
  kEnvShape, kDest, kSrc, kLfoFreq, kLfoShape, kDelayTime, kClockDiv, kTrigMode,
  kVoiceMode, kGlideMode, kTuning, kKey, kPanPos, kAnalogWave, kMacroModel, kMacroOut,
  kMacroTrig, kChorusMode, kHaasTime, kHaasSide, kOversampling
};

struct ParamDef
{
  std::string id;
  std::string name;
  int min, max, def;
  LabelSet labels;
};

// Modulation destinations, grouped like the dropdown menus (destGroups()).
// LFO freq / LFO amount / osc freq / osc pan / delay / mod slot runs must stay
// consecutive (indexed as dL1f + i...).
enum Dest : int
{
  dOff,
  // oscillator pitch
  dO1Freq, dO2Freq, dO3Freq, dO4Freq, dOAllFreq,
  // oscillator levels
  dO1Lvl, dO2Lvl, dO3Lvl, dO4Lvl, dOAllLvl, dNoiseLvl,
  // oscillator shapes: analog shape/PW, Plaits macro controls
  dO1PW, dO2PW, dOAllPW, dO3Harm, dO3Timbre, dO3Morph, dO4Harm, dO4Timbre, dO4Morph,
  // FM / ring
  dFM43, dFM34, dRM43, dRM34,
  // oscillator pan
  dO1Pan, dO2Pan, dO3Pan, dO4Pan,
  // filters
  dFilter, dF1Freq, dF2Freq, dSplit, dRes, dF1Res, dF2Res, dHpf,
  // amp / output
  dVca, dPan, dDist,
  // tuned feedback
  dFbFreq, dFbAmt,
  // envelopes: filter (1), amp (2), env 3, all
  dE1Amt, dE1a, dE1d, dE1r,
  dE2Amt, dE2a, dE2d, dE2r,
  dE3Amt, dE3a, dE3d, dE3r,
  dEAllAmt, dEAlla, dEAlld, dEAllr,
  // LFOs
  dL1f, dL2f, dL3f, dL4f, dLAllf, dL1a, dL2a, dL3a, dL4a, dLAlla,
  // amounts of the 4 mod slots (not on the Evolver)
  dM1Amt, dM2Amt, dM3Amt, dM4Amt,
  // delay
  dDt1, dDt2, dDt3, dDtAll, dDa1, dDa2, dDa3, dDaAll, dDFb1, dDFb2,
  // effects
  dChorusMix, dHaas,
  // clock (synced LFOs / delays)
  dClockMul,
  // morphing LFO shape (appended: keeps saved destinations valid)
  dL1Morph, dL2Morph, dL3Morph, dL4Morph, dLAllMorph, dL1Sym, dL2Sym, dL3Sym, dL4Sym, dLAllSym,
  kNumDests
};
static_assert(kNumDests - 1 == kDestMax);

// Modulation sources, grouped like the dropdown menus. Sources after
// kSrcMax are not offered (sequencer and external input are not used in the
// plug-in) but stay in the engine.
enum Source : int
{
  sNone,
  sLfo1, sLfo2, sLfo3, sLfo4,
  sFiltEnv, sAmpEnv, sEnv3,
  sVelocity, sNoteNum, sPitchBend, sModWheel, sPressure, sBreath, sFoot, sExpression,
  sTimbre,
  sNoise, sOsc3, sOsc4,
  // hidden
  sSeq1, sSeq2, sSeq3, sSeq4, sExtPeak, sExtEnv,
  kNumSources
};
static_assert(sOsc4 == kSrcMax);

// first item of each group of the dropdown menus
struct MenuGroup
{
  int first;
  const char* title;
};
const std::vector<MenuGroup>& destGroups();
const std::vector<MenuGroup>& sourceGroups();

// native units for a full-scale (1.0) modulation of each destination
inline float destScale(int d)
{
  switch (d)
  {
    case dO1Freq: case dO2Freq: case dO3Freq: case dO4Freq: case dOAllFreq: return 50.f; // 24 steps / octave
    case dFilter: case dF1Freq: case dF2Freq: return 164.f;
    case dHpf: case dDist: case dO1PW: case dO2PW: case dOAllPW: return 99.f;
    case dPan: return 1.f;
    case dM1Amt: case dM2Amt: case dM3Amt: case dM4Amt: return 99.f;
    case dO1Pan: case dO2Pan: case dO3Pan: case dO4Pan: return 50.f;
    case dFbFreq: return 48.f;
    case dHaas: return 300.f;
    case dDt1: case dDt2: case dDt3: case dDtAll: return 150.f;
    case dL1f: case dL2f: case dL3f: case dL4f: case dLAllf: return 150.f;
    case dE1Amt: case dE2Amt: case dE3Amt: case dEAllAmt: return 99.f;
    case dE1a: case dE2a: case dE3a: case dEAlla:
    case dE1d: case dE2d: case dE3d: case dEAlld:
    case dE1r: case dE2r: case dE3r: case dEAllr: return 110.f;
    default: return 100.f;
  }
}

const char* destName(int d);
const char* sourceName(int s);
const std::vector<ParamDef>& paramDefs();
std::vector<std::string> labelsFor(LabelSet set, int min, int max);
std::string valueToText(const ParamDef& d, int value);

} // namespace evo
