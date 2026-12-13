// E340 parameters.
//  1. the module: what is on the panel of the Synthesis Technology E340 Cloud
//     Generator, with its units (dials 0..10, density 2 / 4 / 8),
//  2. what RNODE adds around it: spread laws, coupled oscillators, a second
//     oscillator, a non-linear loop, folder, strike, low pass gate, resonant
//     body, envelopes, movement, modulation matrix, back end of the suite.
// docs/01 says which is which, and where each law comes from.
// No "Analog" parameter: the circuits are always there.
// JUCE-independent so the offline tools can use it.
#pragma once

#include <string>
#include <vector>

namespace e340
{

// X-macro: ID, display name, min, max, default, step, format
#define E340_PARAMS(X)                                                        \
  /* === THE MODULE ====================================================== */ \
  X(coarse, "Coarse", -48, 48, 0, 1, kSemis)                                  \
  X(fine, "Fine", -3, 3, 0, 0.01f, kSemis)                                    \
  X(fmAmt, "FM", 0, 10, 0, 0.01f, kDial)                                      \
  X(spread, "Spread", 0, 10, 3, 0.01f, kDial)                                 \
  X(chaos, "Chaos", 0, 10, 1.5f, 0.01f, kDial)                                \
  X(chaosBw, "Chaos BW", 0, 10, 3, 0.01f, kDial)                              \
  X(density, "Density", 0, 2, 2, 1, kDensity)                                 \
  X(syncMode, "Sync", 0, 1, 0, 1, kSync)                                          \
  X(sawLevel, "Saw Out", 0, 100, 70, 0.1f, kPercent)                          \
  X(sineLevel, "Sine Out", 0, 100, 0, 0.1f, kPercent)                         \
  /* === EXTENSIONS ====================================================== */ \
  /* --- cloud ------------------------------------------------------------ */ \
  X(law, "Spread Law", 0, 7, 0, 1, kLaw)                                      \
  X(chaosSrc, "Chaos Source", 0, 1, 0, 1, kChaosSrc)                          \
  X(force, "Ring Force", 0, 100, 60, 0.1f, kPercent)                          \
  X(corr, "Swarm", 0, 100, 0, 0.1f, kPercent)                                 \
  X(bwLaw, "BW Law", 0, 1, 0, 1, kBwLaw)                                      \
  X(lock, "Lock", -100, 100, 0, 0.1f, kPercentBi)                             \
  X(phaseMode, "Phase", 0, 2, 0, 1, kPhase)                                   \
  X(width, "Width", 0, 100, 60, 0.1f, kPercent)                               \
  /* --- second oscillator -------------------------------------------------- */ \
  X(mRatio, "Mod Ratio", 0.05f, 32, 1, 0, kRatio)                             \
  X(mFine, "Mod Fine", -100, 100, 0, 0.1f, kCents)                            \
  X(mKey, "Mod Pitch", 0, 1, 1, 1, kModKey)                                   \
  X(mWave, "Mod Wave", 0, 5, 0, 1, kModWave)                                  \
  X(pm, "Phase Mod", 0, 100, 0, 0.1f, kPercent)                               \
  X(fmLin, "Linear FM", 0, 100, 0, 0.1f, kPercent)                            \
  X(ring, "Ring", 0, 100, 0, 0.1f, kPercent)                                  \
  X(xmod, "Cloud > Mod", 0, 100, 0, 0.1f, kPercent)                           \
  X(modLevel, "Mod Level", 0, 100, 0, 0.1f, kPercent)                         \
  /* --- loop and spectrum ---------------------------------------------------- */ \
  X(fb, "Feedback", -100, 100, 0, 0.1f, kPercentBi)                           \
  X(fbTone, "Loop Tone", 60, 12000, 3000, 0, kHz)                             \
  X(shift, "Freq Shift", -100, 100, 0, 0.1f, kShift)                          \
  X(shiftMix, "Shift Mix", 0, 100, 0, 0.1f, kPercent)                         \
  X(fold, "Fold", 0, 100, 0, 0.1f, kPercent)                                  \
  X(symm, "Symmetry", -100, 100, 0, 0.1f, kPercentBi)                         \
  X(crush, "Decimate", 0, 100, 0, 0.1f, kPercent)                             \
  /* --- strike ------------------------------------------------------------------ */ \
  X(stMode, "Strike Type", 0, 3, 0, 1, kStrike)                               \
  X(stLevel, "Strike", 0, 100, 0, 0.1f, kPercent)                             \
  X(stDecay, "Strike Decay", 0.0005f, 0.25f, 0.008f, 0, kTime)                \
  X(stTone, "Strike Tone", 80, 14000, 2500, 0, kHz)                           \
  X(stDrop, "Strike Drop", -48, 48, 0, 0.1f, kSemis)                          \
  X(stChaos, "Strike Chaos", 0, 100, 0, 0.1f, kPercent)                       \
  /* --- low pass gate -------------------------------------------------------------- */ \
  X(gMode, "Gate Mode", 0, 2, 0, 1, kGateMode)                                \
  X(gOpen, "Gate Open", 0, 100, 75, 0.1f, kPercent)                           \
  X(gVac, "Vactrol", 0, 100, 30, 0.1f, kPercent)                              \
  X(drive, "Gate Drive", 0, 24, 3, 0.1f, kDb)                                  \
  /* --- envelopes --------------------------------------------------------------------- */ \
  X(e1a, "Env 1 Attack", 0.0002f, 12, 0.002f, 0, kTime)                        \
  X(e1d, "Env 1 Decay", 0.002f, 24, 0.6f, 0, kTime)                            \
  X(e1s, "Env 1 Sustain", 0, 100, 80, 0.1f, kPercent)                          \
  X(e1r, "Env 1 Release", 0.002f, 24, 0.3f, 0, kTime)                          \
  X(e1c, "Env 1 Loop", 0, 1, 0, 1, kLoop)                                      \
  X(e2a, "Env 2 Attack", 0.0002f, 12, 0.001f, 0, kTime)                        \
  X(e2d, "Env 2 Decay", 0.002f, 24, 0.25f, 0, kTime)                           \
  X(e2s, "Env 2 Sustain", 0, 100, 0, 0.1f, kPercent)                           \
  X(e2r, "Env 2 Release", 0.002f, 24, 0.2f, 0, kTime)                          \
  X(e2c, "Env 2 Loop", 0, 1, 0, 1, kLoop)                                      \
  X(velAmp, "Vel > Level", 0, 100, 50, 0.1f, kPercent)                        \
  /* --- body ------------------------------------------------------------------------------ */ \
  X(bShape, "Body Shape", 0, 5, 0, 1, kBody)                                  \
  X(bTune, "Body Tune", -36, 36, 0, 0.01f, kSemis)                            \
  X(bDecay, "Body Decay", 0.02f, 20, 0.6f, 0, kTime)                          \
  X(bDamp, "Body Damp", 0, 100, 50, 0.1f, kPercent)                           \
  X(bMix, "Body", 0, 100, 0, 0.1f, kPercent)                                  \
  /* --- movement ------------------------------------------------------------------------------ */ \
  X(l1Rate, "LFO 1 Rate", 0.01f, 100, 0.6f, 0, kHz)                           \
  X(l1Shape, "LFO 1 Shape", 0, 4, 0, 1, kLfoShape)                            \
  X(l1Sync, "LFO 1 Sync", 0, 9, 0, 1, kLfoSync)                               \
  X(l2Rate, "LFO 2 Rate", 0.01f, 100, 5, 0, kHz)                              \
  X(l2Shape, "LFO 2 Shape", 0, 4, 0, 1, kLfoShape)                            \
  X(l2Sync, "LFO 2 Sync", 0, 9, 0, 1, kLfoSync)                               \
  X(oRate, "Orbit Rate", 0.02f, 400, 1, 0, kHz)                               \
  X(oRegime, "Orbit Regime", 0, 100, 70, 0.1f, kPercent)                      \
  /* --- playing ----------------------------------------------------------------------------------- */ \
  X(keyMode, "Keys", 0, 2, 0, 1, kKeyMode)                                    \
  X(voices, "Voices", 1, 8, 8, 1, kInt)                                       \
  X(glide, "Glide", 0, 100, 0, 0.1f, kGlide)                                  \
  X(bendRange, "Bend Range", 0, 24, 2, 1, kSemisInt)                          \
  X(playMode, "Play Mode", 0, 1, 1, 1, kPlayMode)                             \
  X(mpeBendRange, "MPE Bend Range", 1, 96, 48, 1, kSemisInt)                  \
  /* --- back end ------------------------------------------------------------------------------------- */ \
  X(distortion, "Distortion", 0, 99, 0, 1, kDist)                             \
  X(output, "Output", 0, 10, 6, 0.01f, kDial)                                 \
  X(tuning, "Tuning", 0, 17, 0, 1, kTuning)                                   \
  X(tuningRoot, "Tuning Root", 0, 11, 0, 1, kKey)                             \
  X(oversampling, "Oversampling", 0, 2, 1, 1, kOversampling) \
  X(outputRoute, "Output Routing", 0, 1, 0, 1, kOutputRoute)

// --- modulation matrix: one parameter per crossing ---------------------------
enum Source
{
  kSrcLfo1, kSrcLfo2, kSrcEnv2, kSrcOrbitX, kSrcOrbitZ, kSrcVel, kSrcKey, kSrcRandom,
  kSrcTouch, kSrcSlide, kSrcWheel, kSrcBreath, kSrcFoot, kNumSources
};
enum Dest
{
  kDstPitch, kDstSpread, kDstChaos, kDstChaosBw, kDstLock, kDstPm, kDstFmLin, kDstMod, kDstFb,
  kDstRing, kDstFold, kDstShift, kDstGate, kDstVca, kDstHold, kDstBody, kNumDests
};

enum ParamId : int
{
#define E340_ENUM(id, name, mn, mx, df, st, fmt) id,
  E340_PARAMS(E340_ENUM)
#undef E340_ENUM
  kMatrix, // first of the kNumSources * kNumDests amounts
  kNumParams = kMatrix + kNumSources * kNumDests
};
constexpr int modParam(int src, int dst) { return kMatrix + src * kNumDests + dst; }

const char* sourceName(int);
const char* sourceShort(int);
bool sourceIsBipolar(int);
const char* destName(int);
const char* destShort(int);

enum Format
{
  kSemis, kSemisInt, kDial, kDensity, kSync, kPercent, kPercentBi, kLaw, kChaosSrc, kBwLaw, kPhase, kRatio, kCents,
  kModKey, kModWave, kHz, kShift, kStrike, kTime, kGateMode, kDb, kLoop, kBody, kLfoShape, kLfoSync, kKeyMode, kInt, kGlide,
  kPlayMode, kDist, kTuning, kKey, kOversampling, kOutputRoute
};

enum Law { kLawE340, kLawFourths, kLawFifths, kLawHarmonic, kLawOdd, kLawUnder, kLawMetal, kLawGolden, kNumLaws };
enum ModWave { kModSine, kModTri, kModSaw, kModSquare, kModLorenz, kModNoise };
enum StrikeType { kStrClick, kStrNoise, kStrCrackle, kStrScatter };
enum GateMode { kGateBoth, kGateVca, kGateLp };
enum BodyShape { kBodyCloud, kBodyPlate, kBodyBell, kBodyMembrane, kBodyTube, kBodyStiff };
enum LfoShape { kLfoSine, kLfoTri, kLfoSaw, kLfoSquare, kLfoSh };

double shiftHz(double knob);       // -100..100 > -2500..2500 Hz
double glideSeconds(double knob);  // 0..100 > 0..4 s
double lfoBeats(int syncIndex);    // period in quarter notes, 0 = free

struct ParamDef
{
  std::string id;
  std::string name;
  float min, max, def, step;
  Format format;
  bool isChoice() const;
  bool isExp() const { return format == kTime || format == kHz || format == kRatio; } // exponential travel
};

const std::vector<ParamDef>& paramDefs();
int paramIndex(const std::string& id); // -1 = unknown
std::vector<std::string> choiceLabels(const ParamDef& d); // for selectors
std::string valueToText(const ParamDef& d, float value);
float textToValue(const ParamDef& d, const std::string& text);

// knob position (0..1) of a value, and back, following the travel law
float toPos(const ParamDef& d, float value);
float fromPos(const ParamDef& d, float pos);

} // namespace e340
