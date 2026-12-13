// PpgSynth parameters (JUCE independent, shared by the engine, the UI and the
// console tools).
//
// Layout of the parameter array (floats, native units):
//   [0 .. kNumFixed)                      panel parameters (PPG_PARAMS)
//   [kNumFixed .. kNumFixed + S * D)      modulation matrix: amount of every
//                                         source (row) on every destination
//                                         (column), -100 .. 100 %
#pragma once

#include <string>
#include <vector>

namespace ppg
{

enum Fmt
{
  kPlain,    // integer value
  kPercent,  // 0..100
  kBipolar,  // -100..100, signed
  kWave,     // wavetable position 0..63 (60..63: upper waves)
  kSemis,    // semitone offset
  kCents,    // cents
  kOctave,   // octave shift
  kCutoff,   // 0..100 -> 20 Hz .. 20 kHz
  kTime,     // 0..100 -> 1 ms .. 20 s (envelopes)
  kLfoRate,  // 0..100 -> 0.02 .. 50 Hz
  kLfoDelay, // 0..100 -> 0 .. 5 s
  kDlyTime,  // 0..100 -> 5 ms .. 2 s
  kDecay,    // 0..100 -> reverb time
  kChoice,   // label from ParamDef::choices
  kMod       // matrix amount, -100..100 %
};

constexpr int kNumDivs = 16; // tempo divisions (LFO sync, arpeggiator)

// X(id, name, min, max, default, format, stepped)
#define PPG_PARAMS(X)                                                  \
  /* wavetable oscillators */                                          \
  X(wavetable, "Wavetable", 0, 30, 0, kChoice, true)                   \
  X(waveA, "Wave A", 0, 63, 0, kWave, true)                            \
  X(waveB, "Wave B", 0, 63, 0, kWave, true)                            \
  X(levelA, "Osc A Level", 0, 100, 80, kPercent, false)                \
  X(levelB, "Osc B Level", 0, 100, 0, kPercent, false)                 \
  X(octave, "Octave", -2, 2, 0, kOctave, true)                         \
  X(semiB, "Osc B Semitone", -24, 24, 0, kSemis, true)                 \
  X(detuneB, "Osc B Detune", -50, 50, 0, kCents, false)                \
  X(keyWave, "Key > Waves", -100, 100, 0, kBipolar, false)             \
  X(oscDac, "Osc DAC", 0, 1, 0, kChoice, true)                         \
  X(waveScan, "Wave Scan", 0, 1, 0, kChoice, true)                     \
  /* envelope 1: filter / waves */                                     \
  X(env1A, "Env1 Attack", 0, 100, 0, kTime, false)                     \
  X(env1D, "Env1 Decay", 0, 100, 55, kTime, false)                     \
  X(env1S, "Env1 Sustain", 0, 100, 35, kPercent, false)                \
  X(env1R, "Env1 Release", 0, 100, 50, kTime, false)                   \
  X(env1Vcf, "Env1 > VCF", -100, 100, 35, kBipolar, false)             \
  X(env1Wave, "Env1 > Waves", -100, 100, 0, kBipolar, false)           \
  /* envelope 2: loudness */                                           \
  X(env2A, "Env2 Attack", 0, 100, 0, kTime, false)                     \
  X(env2D, "Env2 Decay", 0, 100, 55, kTime, false)                     \
  X(env2S, "Env2 Sustain", 0, 100, 85, kPercent, false)                \
  X(env2R, "Env2 Release", 0, 100, 48, kTime, false)                   \
  /* envelope 3: attack / decay with attenuation */                    \
  X(env3A, "Env3 Attack", 0, 100, 0, kTime, false)                     \
  X(env3D, "Env3 Decay", 0, 100, 45, kTime, false)                     \
  X(env3Amt, "Env3 Amount", -100, 100, 0, kBipolar, false)             \
  X(env3Dest, "Env3 Dest", 0, 3, 0, kChoice, true)                     \
  X(envClock, "Env Clock", 0, 1, 0, kChoice, true)                     \
  /* LFO (PPG routings) */                                             \
  X(lfoShape, "LFO Shape", 0, 5, 0, kChoice, true)                     \
  X(lfoRate, "LFO Rate", 0, 100, 48, kLfoRate, false)                  \
  X(lfoDelay, "LFO Delay", 0, 100, 0, kLfoDelay, false)                \
  X(lfoSync, "LFO Sync", 0, 2, 0, kChoice, true)                       \
  X(lfoDiv, "LFO Division", 0, 15, 6, kChoice, true)                   \
  X(lfoWave, "LFO > Waves", 0, 100, 0, kPercent, false)                \
  X(lfoPitch, "LFO > Pitch", 0, 100, 0, kPercent, false)               \
  X(lfoVcf, "LFO > VCF", 0, 100, 0, kPercent, false)                   \
  X(lfoVca, "LFO > VCA", 0, 100, 0, kPercent, false)                   \
  X(lfoWheel, "Wheel > LFO", 0, 100, 0, kPercent, false)               \
  /* LFO 2 (matrix source) */                                          \
  X(lfo2Rate, "LFO 2 Rate", 0, 100, 30, kLfoRate, false)               \
  X(lfo2Shape, "LFO 2 Shape", 0, 5, 5, kChoice, true)                  \
  X(lfo2Key, "LFO 2 Key Sync", 0, 1, 0, kChoice, true)                 \
  /* VCF (SSM 2044 type, 24 dB) */                                     \
  X(cutoff, "Cutoff", 0, 100, 62, kCutoff, false)                      \
  X(emphasis, "Emphasis", 0, 100, 18, kPercent, false)                 \
  X(vcfKey, "VCF Key Track", 0, 100, 50, kPercent, false)              \
  X(vcfVel, "Velocity > VCF", 0, 100, 20, kPercent, false)             \
  X(vcfDrive, "VCF Drive", 0, 100, 15, kPercent, false)                \
  /* VCA */                                                            \
  X(vcaVel, "Velocity > VCA", 0, 100, 40, kPercent, false)             \
  X(level, "Level", 0, 100, 80, kPercent, false)                       \
  X(panSpread, "Pan Spread", 0, 100, 30, kPercent, false)              \
  /* arpeggiator (the Wave 2.2 had one) */                             \
  X(arpMode, "Arp Mode", 0, 5, 0, kChoice, true)                       \
  X(arpDiv, "Arp Division", 0, 15, 12, kChoice, true)                  \
  X(arpOct, "Arp Octaves", 1, 4, 1, kPlain, true)                      \
  X(arpGate, "Arp Gate", 5, 100, 60, kPercent, false)                  \
  X(arpHold, "Arp Hold", 0, 1, 0, kChoice, true)                       \
  /* effects (not on the PPG) */                                       \
  X(chorusMode, "Chorus", 0, 3, 0, kChoice, true)                      \
  X(chorusMix, "Chorus Mix", 0, 100, 100, kPercent, false)             \
  X(dlyTime, "Delay Time", 0, 100, 62, kDlyTime, false)                \
  X(dlyFb, "Delay Feedback", 0, 100, 35, kPercent, false)              \
  X(dlyMix, "Delay Mix", 0, 100, 0, kPercent, false)                   \
  X(revSize, "Reverb Size", 0, 100, 60, kDecay, false)                 \
  X(revDamp, "Reverb Damp", 0, 100, 45, kPercent, false)               \
  X(revMix, "Reverb Mix", 0, 100, 15, kPercent, false)                 \
  /* play */                                                           \
  X(playMode, "Play Mode", 0, 2, 0, kChoice, true)                     \
  X(voices, "Voices", 1, 16, 8, kPlain, true)                          \
  X(glide, "Glide", 0, 100, 0, kPercent, false)                        \
  X(bendRange, "Bend Range", 0, 24, 2, kPlain, true)                   \
  X(mpeBendRange, "MPE Bend Range", 1, 96, 48, kPlain, true)           \
  /* microtuning (as in evoPlugin), analog, output */                  \
  X(tuning, "Tuning", 0, 17, 0, kChoice, true)                         \
  X(tuningRoot, "Tuning Root", 0, 11, 0, kChoice, true)                \
  X(drift, "Drift", 0, 100, 25, kPercent, false)                       \
  X(cvNoise, "CV Noise", 0, 100, 35, kPercent, false)                  \
  X(oversampling, "Oversampling", 0, 2, 1, kChoice, true)              \
  X(volume, "Volume", 0, 100, 75, kPercent, false)                     \
  /* analog character of evoPlugin (tolerances, asymmetric mixer / VCA, \
     output stage): always 100, not a host parameter */                    \
  X(analog, "Analog Character", 0, 100, 100, kPercent, false)

enum ParamId : int
{
#define PPG_ENUM(id, ...) id,
  PPG_PARAMS(PPG_ENUM)
#undef PPG_ENUM
  kNumFixed
};

enum PlayMode { kPlayPoly, kPlayMpe, kPlayMono };
enum OscDac { kDacPpg, kDacClean };
enum WaveScanMode { kScanStepped, kScanSmooth };
enum Env3Dest { kE3PitchAB, kE3PitchB, kE3WavesAB, kE3WavesB };
enum EnvClock { kEnvPpg, kEnvSmooth };
enum LfoShape { kLfoTri, kLfoSawDown, kLfoSawUp, kLfoSquare, kLfoSH, kLfoSine, kNumLfoShapes };
enum LfoSync { kLfoFree, kLfoKey, kLfoTempo };
enum ArpMode { kArpOff, kArpUp, kArpDown, kArpUpDown, kArpRandom, kArpOrder };

// ---------------------------------------------------------------------------
// Modulation matrix (a grid: sources = rows, destinations = columns)
enum ModSource
{
  kSrcLfo1, kSrcLfo2, kSrcEnv1, kSrcEnv3, kSrcModWheel, kSrcVelocity, kSrcKey, kSrcBend, kSrcPressure, kSrcTimbre,
  kSrcRandom, kNumSources
};
enum ModDest
{
  kDstWaveA, kDstWaveB, kDstPitch, kDstPitchB, kDstMix, kDstCutoff, kDstEmph, kDstLevel, kDstPan, kDstLfoRate,
  kDstLfoAmt, kNumDests
};
constexpr int kNumParams = kNumFixed + kNumSources * kNumDests;
constexpr int modParam(int src, int dst) { return kNumFixed + src * kNumDests + dst; }

const char* sourceName(int s);  // "MOD WHEEL"
const char* sourceShort(int s); // grid row label
const char* destName(int d);    // "Wave A"
const char* destShort(int d);   // grid column label
int destParam(int d);           // panel parameter it offsets (-1: none)
bool sourceIsBipolar(int s);

// scaling of the modulations (full scale = 100 %)
constexpr double kWaveModPositions = 60.; // waves (matrix, env 1, env 3, LFO)
constexpr double kPitchModSemis = 12.;    // PITCH / PITCH B columns
constexpr double kEnv3PitchSemis = 24.;   // env 3 > pitch
constexpr double kLfoPitchSemis = 2.;     // LFO > pitch (vibrato)
constexpr double kEnv1VcfOctaves = 7.;
constexpr double kLfoVcfOctaves = 2.;
constexpr double kVelVcfOctaves = 3.;
constexpr double kKeyWavePerOctave = 8.;  // Key > Waves 100 % = 8 positions / octave

struct ParamDef
{
  std::string id;
  std::string name;
  double min, max, def;
  Fmt fmt;
  bool stepped;
  std::vector<std::string> choices;
};

const std::vector<ParamDef>& paramDefs();
std::string valueToText(int paramId, double value);
inline double normOf(int id, double v)
{
  const auto& d = paramDefs()[size_t(id)];
  return (v - d.min) / (d.max - d.min);
}
inline double nativeOf(int id, double n)
{
  const auto& d = paramDefs()[size_t(id)];
  return d.min + n * (d.max - d.min);
}

// value mappings shared by the engine and the UI
double cutoffHz(double v);
double envSeconds(double v);
double lfoHz(double v);
double lfoDelaySeconds(double v);
double delaySeconds(double v);
double decaySeconds(double v);
double divBeats(int index); // quarter notes per step
const char* divName(int index);
std::string noteName(int note);
const char* waveLabel(int position); // "TRI" for the upper waves, "" otherwise

} // namespace ppg
