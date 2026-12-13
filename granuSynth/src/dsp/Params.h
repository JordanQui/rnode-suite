// GranuSynth parameters (JUCE independent, shared by the engine, the UI and the
// console tools).
//
// Layout of the parameter array (doubles in the engine, native units;
// the host parameters themselves stay float):
//   [0 .. kNumFixed)                      panel parameters (GRANU_PARAMS)
//   [kNumFixed .. kNumFixed + S * D)      modulation matrix: amount of every
//                                         source (row) on every destination
//                                         (column), -100 .. 100 %
#pragma once

#include <string>
#include <vector>

namespace granu
{

enum Fmt
{
  kPlain,      // integer value
  kPercent,    // 0..100
  kBipolar,    // -100..100, signed
  kPos,        // position in the sample, %
  kSpray,      // cubic, % of the sample
  kScan,       // scan speed, -2x .. +2x
  kSize,       // grain size, 5 ms .. 5 s
  kRate,       // grain rate, 0.2 .. 500 Hz
  kDirection,  // % of grains played forward
  kPitchSpray, // +- semitones
  kSemis,      // semitone offset
  kCents,      // cents
  kNote,       // MIDI note name
  kCutoff,     // 0..100 -> 20 Hz .. 20 kHz
  kTime,       // 0..100 -> 1 ms .. 20 s (envelopes)
  kLfoRate,    // 0..100 -> 0.02 .. 40 Hz
  kDlyTime,    // 0..100 -> 5 ms .. 2 s
  kDecay,      // 0..100 -> reverb time
  kChoice,     // label from ParamDef::choices
  kMod         // matrix amount, -100..100 %
};

// X(id, name, min, max, default, format, stepped)
#define GRANU_PARAMS(X)                                                \
  /* playhead (every engine) */                                        \
  X(position, "Position", 0, 100, 30, kPos, false)                     \
  X(spray, "Spray", 0, 100, 25, kSpray, false)                         \
  X(scan, "Scan", -100, 100, 0, kScan, false)                          \
  X(panSpray, "Pan Spray", 0, 100, 35, kPercent, false)                \
  X(scanSync, "Scan Key Sync", 0, 2, 1, kChoice, true)                 \
  X(scanTempo, "Scan Tempo Sync", 0, 1, 0, kChoice, true)              \
  X(scanDiv, "Scan Division", 0, 13, 6, kChoice, true)                 \
  X(engine, "Engine", 0, 1, 0, kChoice, true)                          \
  /* granular engine (GR-1 / GR-2 like) */                             \
  X(grainSize, "Grain Size", 0, 100, 45, kSize, false)                 \
  X(grainRate, "Grain Rate", 0, 100, 64, kRate, false)                 \
  X(grainSync, "Grain Sync", 0, 1, 0, kChoice, true)                   \
  X(grainDiv, "Grain Division", 0, 17, 10, kChoice, true)              \
  X(direction, "Direction", 0, 100, 100, kDirection, false)            \
  X(pitchSpray, "Pitch Spray", 0, 100, 0, kPitchSpray, false)          \
  X(winTilt, "Window Tilt", -100, 100, 0, kBipolar, false)             \
  X(winCurve, "Window Curve", -100, 100, 0, kBipolar, false)           \
  X(compress, "Grain Compression", 0, 1, 1, kChoice, true)             \
  /* spectral engine (phase vocoder, GR-2 like) */                     \
  X(fftSize, "FFT Size", 0, 4, 2, kChoice, true)                       \
  X(threshold, "Amp Threshold", 0, 100, 0, kPercent, false)            \
  X(phaseSmear, "Phase Smear", 0, 100, 0, kPercent, false)             \
  X(ampSmear, "Amp Smear", -100, 100, 0, kBipolar, false)              \
  X(freeze, "Freeze", 0, 100, 0, kPercent, false)                      \
  X(specBend, "Spectral Bend", -100, 100, 0, kBipolar, false)          \
  X(fold, "Fold", -100, 100, 0, kBipolar, false)                       \
  X(formant, "Formant Shift", -24, 24, 0, kSemis, false)               \
  X(formantLock, "Formant Lock", 0, 1, 0, kChoice, true)               \
  X(specDepth, "Spectral Window", 0, 100, 0, kPercent, false)          \
  /* sample / pitch */                                                 \
  X(rootKey, "Root Key", 24, 96, 60, kNote, true)                      \
  X(transpose, "Transpose", -24, 24, 0, kSemis, true)                  \
  X(fine, "Fine", -100, 100, 0, kCents, false)                         \
  X(normalize, "Normalize", 0, 1, 1, kChoice, true)                    \
  /* analog filter */                                                  \
  X(fltType, "Filter Type", 0, 3, 0, kChoice, true)                    \
  X(cutoff, "Cutoff", 0, 100, 80, kCutoff, false)                      \
  X(reso, "Resonance", 0, 100, 12, kPercent, false)                    \
  X(drive, "Drive", 0, 100, 10, kPercent, false)                       \
  X(keyTrack, "Key Track", 0, 100, 50, kPercent, false)                \
  /* amp */                                                            \
  X(ampA, "Attack", 0, 100, 30, kTime, false)                          \
  X(ampD, "Decay", 0, 100, 55, kTime, false)                           \
  X(ampS, "Sustain", 0, 100, 85, kPercent, false)                      \
  X(ampR, "Release", 0, 100, 68, kTime, false)                         \
  X(level, "Level", 0, 100, 80, kPercent, false)                       \
  /* aux envelope (matrix source) */                                   \
  X(auxA, "Aux Attack", 0, 100, 50, kTime, false)                      \
  X(auxD, "Aux Decay", 0, 100, 70, kTime, false)                       \
  X(auxS, "Aux Sustain", 0, 100, 30, kPercent, false)                  \
  X(auxR, "Aux Release", 0, 100, 68, kTime, false)                     \
  /* LFOs (matrix sources) */                                          \
  X(lfo1Rate, "LFO 1 Rate", 0, 100, 40, kLfoRate, false)               \
  X(lfo1Shape, "LFO 1 Shape", 0, 6, 0, kChoice, true)                  \
  X(lfo1Key, "LFO 1 Key Sync", 0, 1, 0, kChoice, true)                 \
  X(lfo1Sync, "LFO 1 Tempo Sync", 0, 1, 0, kChoice, true)              \
  X(lfo1Div, "LFO 1 Division", 0, 17, 4, kChoice, true)                \
  X(lfo2Rate, "LFO 2 Rate", 0, 100, 25, kLfoRate, false)               \
  X(lfo2Shape, "LFO 2 Shape", 0, 6, 6, kChoice, true)                  \
  X(lfo2Key, "LFO 2 Key Sync", 0, 1, 0, kChoice, true)                 \
  X(lfo2Sync, "LFO 2 Tempo Sync", 0, 1, 0, kChoice, true)              \
  X(lfo2Div, "LFO 2 Division", 0, 17, 9, kChoice, true)                \
  /* effects */                                                        \
  X(dlyTime, "Delay Time", 0, 100, 62, kDlyTime, false)                \
  X(dlyFb, "Delay Feedback", 0, 100, 35, kPercent, false)              \
  X(dlyMix, "Delay Mix", 0, 100, 0, kPercent, false)                   \
  X(revSize, "Reverb Size", 0, 100, 65, kDecay, false)                 \
  X(revDamp, "Reverb Damp", 0, 100, 40, kPercent, false)               \
  X(revMix, "Reverb Mix", 0, 100, 25, kPercent, false)                 \
  /* play */                                                           \
  X(playMode, "Play Mode", 0, 2, 1, kChoice, true)                     \
  X(voices, "Voices", 1, 16, 8, kPlain, true)                          \
  X(glide, "Glide", 0, 100, 0, kPercent, false)                        \
  X(velSens, "Velocity", 0, 100, 40, kPercent, false)                  \
  X(bendRange, "Bend Range", 0, 24, 2, kPlain, true)                   \
  X(mpeBendRange, "MPE Bend Range", 1, 96, 48, kPlain, true)           \
  /* microtuning (as in evoPlugin), analog, output */                  \
  X(tuning, "Tuning", 0, 17, 0, kChoice, true)                         \
  X(tuningRoot, "Tuning Root", 0, 11, 0, kChoice, true)                \
  X(drift, "Drift", 0, 100, 30, kPercent, false)                       \
  X(cvNoise, "CV Noise", 0, 100, 40, kPercent, false)                  \
  X(oversampling, "Oversampling", 0, 2, 1, kChoice, true)              \
  X(volume, "Volume", 0, 100, 75, kPercent, false)                     \
  /* analog character of evoPlugin (tolerances, asymmetric mixer / VCA, \
     output stage): always 100, not a host parameter */                    \
  X(analog, "Analog Character", 0, 100, 100, kPercent, false)

enum ParamId : int
{
#define GRANU_ENUM(id, ...) id,
  GRANU_PARAMS(GRANU_ENUM)
#undef GRANU_ENUM
  kNumFixed
};

enum EngineType { kEngineGranular, kEngineSpectral };
enum PlayMode { kPlayPoly, kPlayMpe, kPlayMono };
enum FilterType { kLp24, kLp12, kBp, kHp };
enum ScanSync { kScanFree, kScanKey, kScanLegato };
enum LfoShape { kLfoSine, kLfoTri, kLfoSaw, kLfoRamp, kLfoSquare, kLfoSH, kLfoSmooth, kNumLfoShapes };

// ---------------------------------------------------------------------------
// Modulation matrix (a grid: sources = rows, destinations = columns)
enum ModSource
{
  kSrcLfo1, kSrcLfo2, kSrcAux, kSrcModWheel, kSrcVelocity, kSrcKey, kSrcBend, kSrcPressure, kSrcTimbre,
  kSrcRandom, kNumSources
};
enum ModDest
{
  kDstPosition, kDstSpray, kDstScan, kDstSize, kDstRate, kDstPitch, kDstPanSpray, kDstThreshold, kDstSmear,
  kDstFreeze, kDstFold, kDstCutoff, kDstReso, kDstLevel, kNumDests
};
constexpr int kNumParams = kNumFixed + kNumSources * kNumDests;
constexpr int modParam(int src, int dst) { return kNumFixed + src * kNumDests + dst; }

const char* sourceName(int s);      // "MOD WHEEL"
const char* sourceShort(int s);     // grid row label
const char* destName(int d);        // "Position"
const char* destShort(int d);       // grid column label
int destParam(int d);               // panel parameter it offsets (-1: pitch)
bool sourceIsBipolar(int s);
constexpr double kPitchModSemis = 12.0; // PITCH column: 100 % = one octave

struct ParamDef
{
  std::string id;
  std::string name;
  float min, max, def;
  Fmt fmt;
  bool stepped;
  std::vector<std::string> choices;
};

const std::vector<ParamDef>& paramDefs();
std::string valueToText(int paramId, double value);
inline double normOf(int id, double v)
{
  const auto& d = paramDefs()[size_t(id)];
  return (v - double(d.min)) / (double(d.max) - double(d.min));
}
inline double nativeOf(int id, double n)
{
  const auto& d = paramDefs()[size_t(id)];
  return double(d.min) + n * (double(d.max) - double(d.min));
}

// value mappings shared by the engine and the UI
double sprayAmount(double v);   // fraction of the sample (cubic)
double scanSpeed(double v);     // x real time (-2 .. 2)
double grainSeconds(double v);  // 5 ms .. 5 s
double grainHz(double v);       // 0.2 .. 500 Hz
// tempo synced grain rate (GR-2 "grain clock sync"): divisions from slow to
// fast, in quarter notes per grain
constexpr int kNumGrainDivs = 18;
double grainDivBeats(int index);
const char* grainDivName(int index);
// LFO cycle (16 bars .. 1/32) and scan cycle = time to go through the whole
// sample (64 bars .. 1/16), quarter notes
constexpr int kNumLfoDivs = 18;
double lfoDivBeats(int index);
const char* lfoDivName(int index);
constexpr int kNumScanDivs = 14;
double scanDivBeats(int index);
const char* scanDivName(int index);
// LFO parameters relative to lfo1Rate / lfo2Rate
enum LfoField { kLfRate, kLfShape, kLfKey, kLfSync, kLfDiv };
static_assert(lfo1Shape == lfo1Rate + kLfShape && lfo1Key == lfo1Rate + kLfKey && lfo1Sync == lfo1Rate + kLfSync
                  && lfo1Div == lfo1Rate + kLfDiv && lfo2Shape == lfo2Rate + kLfShape && lfo2Key == lfo2Rate + kLfKey
                  && lfo2Sync == lfo2Rate + kLfSync && lfo2Div == lfo2Rate + kLfDiv,
              "LFO parameters must keep the LfoField order");
double pitchSpraySemis(double v);
double cutoffHz(double v);
double envSeconds(double v);
double lfoHz(double v);
double delaySeconds(double v);
double decaySeconds(double v);
int fftSizeOf(double v);       // 512 .. 8192
std::string noteName(int note);

} // namespace granu
