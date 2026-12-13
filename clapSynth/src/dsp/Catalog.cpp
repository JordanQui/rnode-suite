#include "Catalog.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace clp
{

// ---------------------------------------------------------------------------
// Slot travel and display

double SlotSpec::value(double p) const
{
  p = std::clamp(p, 0., 1.);
  switch (warp)
  {
    case kExp: return min * std::pow(max / min, p);
    case kInt: return std::round(min + p * (max - min));
    default: return min + p * (max - min);
  }
}

double SlotSpec::pos(double v) const
{
  if (max <= min) return 0.;
  if (warp == kExp)
    return std::clamp(std::log(std::max(v, min) / min) / std::log(max / min), 0., 1.);
  return std::clamp((v - min) / (max - min), 0., 1.);
}

static std::string fmt(const char* f, double v)
{
  char b[40];
  std::snprintf(b, sizeof(b), f, v);
  return b;
}

std::string timeText(double v)
{
  if (v < 0.001) return fmt("%.2f ms", v * 1000.0);
  if (v < 0.1) return fmt("%.1f ms", v * 1000.0);
  if (v < 1.) return fmt("%.0f ms", v * 1000.0);
  return fmt("%.2f s", v);
}

std::string hzText(double v)
{
  if (v < 10.) return fmt("%.2f Hz", v);
  return v < 1000. ? fmt("%.0f Hz", v) : fmt("%.2f kHz", v / 1000.0);
}

std::string SlotSpec::text(double v) const
{
  switch (unit)
  {
    case uTime: return timeText(v);
    case uHz: return hzText(v);
    case uPct: return fmt(min < 0. && v > 0. ? "+%.0f%%" : "%.0f%%", v * 100.0);
    case uRatio: return fmt("x%.2f", v);
    case uInt: return fmt("%.0f", v);
    case uDepth: return fmt("%.1f bit", v);
    case uBits:
    {
      static const char* k[] = {"16 bit", "12 bit", "8 bit", "5 bit", "4 bit", "3 bit", "2 bit"};
      return k[std::clamp(int(std::lround(v)), 0, 6)];
    }
    default: return fmt(std::abs(v) < 10. ? "%.2f" : "%.1f", v);
  }
}

// ---------------------------------------------------------------------------
// Shared slot definitions (MDM1 ranges)

#define TAIL(df) {"Decay", "Decay", 0.02, 2., df, kExp, uTime, "Tail after the last hand (and release of the VCA)"}
#define HANDS(df) {"Hands", "Hands", 1., 8., df, kInt, uInt, "How many hands clap, one burst each"}
#define SPRD(df) {"Sprd", "Hand Spread", 0.001, 0.05, df, kExp, uTime, "Time between two hands"}
#define UNIT(lab, nm, df, tip) {lab, nm, 0., 1., df, kLin, uPct, tip}
#define BI(lab, nm, df, tip) {lab, nm, -1., 1., df, kLin, uPct, tip}
#define TIME(lab, nm, mn, mx, df, tip) {lab, nm, mn, mx, df, kLin, uTime, tip}
#define XTIME(lab, nm, mn, mx, df, tip) {lab, nm, mn, mx, df, kExp, uTime, tip}
#define XHZ(lab, nm, mn, mx, df, tip) {lab, nm, mn, mx, df, kExp, uHz, tip}
#define SHAPE(df) UNIT("Shape", "LFO Shape", df, "LFO: sine > triangle > ramp > square > sample & hold")
#define TONE UNIT("Tone", "Tone", 0.5, "Centre of the noise band, 500 Hz .. 7 kHz")

// ---------------------------------------------------------------------------
// The 14 engines, MDM1 order

static const EngineSpec kEngines[kNumEngines] = {
  {"Burst Clap", "drumClapBurst", kGroupClaps, kPitchNone, 0., 9,
   {TAIL(0.18), HANDS(4.), SPRD(0.009),
    BI("Curve", "Curve", 0., "Where the hands gather: < 0 towards the tail (speeds up), > 0 at the start (slows down)"),
    UNIT("Jitr", "Jitter", 0.3, "Every hand lands a little early or late, differently at every hit"),
    XTIME("BDec", "Burst Decay", 0.00001, 0.04, 0.006, "Length of one hand"), TONE,
    UNIT("Color", "Color", 0.4, "Every hand gets its own filter, up to +-1.5 octave apart: several people clapping"),
    UNIT("Width", "Width", 0.5, "Bandwidth: narrow and nasal .. wide and breathy")},
   "the basic clap: each hand has its own filter"},
  {"Rimshot", "drumRimshot", kGroupRims, kPitchHz, 1200., 8,
   {XTIME("Decay", "Decay", 0.00001, 0.8, 0.08, "Length of the rimshot"),
    UNIT("Tone", "Tone", 0.6, "Highpass that hollows the lows, as the 808 does"),
    UNIT("Drive", "Drive", 0.5, "Transistor stage: clips the pair, hardens the attack"),
    UNIT("Bend", "Bend", 0.3, "Pitch drop at the contact"),
    UNIT("Metal", "Metal", 0.3, "Inharmonic partials of the hoop, and their length"),
    UNIT("Body", "Body", 0.3, "The head under the pair"), UNIT("Snap", "Snap", 0.2, "Snare wires behind the hit"),
    UNIT("Stick", "Stick", 0.6, "Hardness of the stick: harder = shorter and brighter")},
   "808 pair > transistor drive, hoop, head, wires"},
  {"Henon", "drumPercHenon", kGroupChaos, kPitchHz, 800., 4,
   {TIME("Decay", "Decay", 0.03, 1.5, 0.2, "Release of the VCA, ring of the modes"),
    UNIT("A", "Henon A", 0.5, "Henon a 1.2 .. 1.55: too high, the attractor escapes and only its impulse rings"),
    UNIT("B", "Henon B", 0.5, "Henon b 0.2 .. 0.4"),
    UNIT("Tone", "Tone", 0.5, "Ring of the 5 modes")},
   "Henon attractor into 5 modes: clave, agogo, metal", 0.07},
  {"Logistic", "drumPercLogistic", kGroupChaos, kPitchHz, 300., 7,
   {TIME("Decay", "Decay", 0.02, 1., 0.12, "Release of the VCA"),
    UNIT("Chaos", "Chaos", 0.7, "Logistic r 3.5 (cascade of harmonics) .. 4 (dense)"),
    {"FMDpt", "FM Depth", 0., 8., 3., kLin, uNum, "How far the chaos moves the pitch"},
    {"PtAmt", "Pitch Amount", 0., 32., 3., kLin, uNum, "Downward pitch sweep at the hit"},
    XTIME("PtDec", "Pitch Decay", 0.0001, 0.3, 0.03, "Length of the pitch sweep"),
    UNIT("Tone", "Tone", 0.5, "Highpass 0.3 .. 2 x the pitch"),
    {"Drive", "Drive", 0.5, 5., 1.5, kLin, uNum, "tanh drive after the highpass"}},
   "logistic map > FM of a sine"},
  {"Plaits Modal", "drumMiPlaitsCowbell", kGroupMetal, kPitchMidi, 62., 4,
   {UNIT("Harm", "Harmonics", 0.5, "Plaits modal: structure (inharmonicity)"),
    UNIT("Timb", "Timbre", 0.5, "Plaits modal: brightness"), UNIT("Morph", "Morph", 0.5, "Plaits modal: damping"),
    UNIT("Decay", "Decay", 0.5, "Release of the VCA, 0.15 .. 3 s")},
   "Mutable Plaits modal resonator: cowbell, block, bell"},
  {"Dly Clap", "drumClapDelay", kGroupClaps, kPitchNone, 0., 10,
   {TAIL(0.2), HANDS(3.), SPRD(0.011),
    XTIME("Time", "Delay Time", 0.0002, 0.05, 0.004, "The 4 combs: short = metallic resonance, long = echoes"),
    XHZ("Rate", "LFO Rate", 0.1, 2000., 7., "Slow = chorus / flanger, audio rate = FM of the delays, metallic grain"),
    UNIT("Depth", "LFO Depth", 0.4, "How far the LFO moves the delay times"), SHAPE(0.),
    UNIT("Fdbk", "Feedback", 0.4, "Ring of the combs, 5 ms .. 1.5 s"), TONE,
    UNIT("Mix", "Mix", 0.7, "Dry clap .. combs")},
   "hands into 4 combs whose times follow an LFO"},
  {"LFO Clap", "drumClapLfo", kGroupClaps, kPitchNone, 0., 9,
   {TAIL(0.2), XHZ("Rate", "Burst Rate", 10., 400., 90., "Speed of the bursts at the start"),
    {"Ratio", "Rate Ratio", 0.25, 4., 0.6, kExp, uRatio, "Final speed / first speed: < 1 slows down, > 1 speeds up"},
    XTIME("Len", "Burst Length", 0.005, 0.2, 0.04, "Length of the burst zone, before the tail"),
    UNIT("Skew", "Skew", 0., "Shape of a burst: sharp attack .. rising ramp"),
    UNIT("Sharp", "Sharp", 0.5, "Curve of a burst: fat .. very pointed"),
    UNIT("Tone", "Tone", 0.5, "Centre of the noise band, 500 Hz .. 6 kHz"),
    UNIT("Swirl", "Swirl", 0.5, "The filter opens with every burst (rhythmic wah)"),
    UNIT("Res", "Resonance", 0.3, "Narrower band")},
   "a ramp LFO makes the hands, its speed is enveloped"},
  {"Ring Clap", "drumClapRing", kGroupClaps, kPitchHz, 700., 8,
   {TAIL(0.2), HANDS(4.), SPRD(0.009), UNIT("Ring", "Ring", 0.7, "Raw noise .. tuned band"),
    UNIT("Band", "Band", 0.4, "Width of the noise band: whistled .. rough"),
    UNIT("Scatr", "Scatter", 0.3, "Pitch spread of the hands: unison .. +-1 octave"),
    UNIT("Shape", "Osc Shape", 0., "Oscillator: sine > triangle > square"),
    UNIT("Drop", "Drop", 0.3, "Pitch drop on the tail, up to 2 octaves")},
   "tuned clap: a noise band ring modulated, plays the keys"},
  {"Grain Clap", "drumClapGrain", kGroupClaps, kPitchNone, 0., 8,
   {TAIL(0.25), HANDS(4.), SPRD(0.01), {"Dens", "Density", 100., 8000., 2500., kExp, uNum, "Grains per second"},
    XTIME("Grain", "Grain Length", 0.0005, 0.03, 0.003, "Ring of one grain"),
    XHZ("Pitch", "Grain Pitch", 300., 9000., 2500., "Centre of the grain pitches"),
    UNIT("Range", "Range", 0.6, "Spread of the grain pitches, up to +-1.5 octave"),
    UNIT("Air", "Air", 0.3, "Layer of noise under the grains")},
   "every hand frees a cloud of micro resonances"},
  {"Spring Clap", "drumClapSpring", kGroupClaps, kPitchNone, 0., 10,
   {TAIL(0.15), HANDS(3.), SPRD(0.01),
    XTIME("Disp", "Dispersion", 0.0002, 0.01, 0.0015, "Time of the 12 allpasses: small = high chirp, large = diffuse"),
    XTIME("Ring", "Ring Time", 0.01, 2., 0.15, "Ring of the spring"),
    UNIT("Wobl", "Wobble", 0.3, "How far the LFO shakes the spring"), XHZ("Rate", "LFO Rate", 0.1, 500., 12., "Speed of the LFO"),
    SHAPE(0.), TONE, UNIT("Mix", "Mix", 0.7, "Dry clap .. spring")},
   "hands through 12 shaken allpasses: zap, chirp, boing"},
  {"Braids Bell", "drumBraidsBell", kGroupMetal, kPitchMidi, 72., 6,
   {UNIT("Decay", "Decay", 0.4, "Braids timbre: decay of the bell (at the maximum it never dies)"),
    UNIT("Inhrm", "Inharmonicity", 0.5, "Braids color: the partials part"),
    XTIME("Rel", "Release", 0.01, 6., 2., "Release of the VCA"),
    {"Decim", "Decimation", 1., 32., 1., kInt, uInt, "Sample rate reduction (Braids)"},
    {"Bits", "Bits", 0., 6., 0., kInt, uBits, "Bit reduction (Braids)"},
    UNIT("Shape", "Waveshaper", 0., "Braids signature waveshaper")},
   "Mutable Braids STRUCK BELL: 11 partials"},
  {"Modo Rim", "drumModoRim", kGroupRims, kPitchHz, 210., 6,
   {TIME("Decay", "Decay", 0.01, 1., 0.12, "Length of the hit"),
    UNIT("Cross", "Cross", 0.5, "Cross-stick (wood on the hoop, muffled head) .. rimshot (hoop, full head, wires)"),
    UNIT("Rim", "Rim", 0.5, "Tuning of the metal hoop"), UNIT("Body", "Body", 0.5, "Level of the head"),
    UNIT("Wire", "Wires", 0.4, "Snare wires (rimshots only)"),
    UNIT("Stick", "Stick", 0.6, "Hardness of the stick")},
   "acoustic kit: stick on the hoop"},
  {"Vox Clap", "drumClapVox", kGroupClaps, kPitchNone, 0., 9,
   {TAIL(0.2), HANDS(4.), SPRD(0.01), UNIT("Vowel", "Vowel", 0., "First vowel: A > E > I > O > U"),
    BI("Move", "Move", 0.5, "The vowel slides from the first hand to the last"),
    BI("Size", "Size", 0., "Size of the mouth: formants +-1 octave"),
    UNIT("Res", "Resonance", 0.5, "Sharpness of the formants"),
    UNIT("Wob", "Wobble", 0.3, "LFO on the vowel of the tail"), XHZ("Rate", "LFO Rate", 0.5, 60., 9., "Speed of the LFO")},
   "noise through 3 formants, the vowel slides"},
  {"Crush Clap", "drumClapCrush", kGroupClaps, kPitchNone, 0., 9,
   {TAIL(0.18), HANDS(4.), SPRD(0.009),
    XHZ("SRate", "Sample Rate", 500., 40000., 9000., "Resampling rate (24 kHz at most, as in the MDM1)"),
    {"Bits", "Bits", 1., 16., 6., kLin, uDepth, "Resolution"},
    UNIT("Depth", "LFO Depth", 0.3, "LFO on the resampling rate, up to +-3 octaves"),
    XHZ("Rate", "LFO Rate", 0.1, 300., 25., "Speed of the LFO"), SHAPE(0.5), TONE},
   "hands resampled and quantised, the rate is swept"},
};

const EngineSpec& engineSpec(int i) { return kEngines[std::clamp(i, 0, kNumEngines - 1)]; }

const char* groupName(int g)
{
  static const char* k[kNumGroups] = {"CLAPS", "RIMS", "CHAOS", "METAL  (MUTABLE)"};
  return k[std::clamp(g, 0, kNumGroups - 1)];
}

static const int kMenu[kNumEngines] = {kBurst, kDelay, kLfo,     kRing,  kGrain,    kSpring,      kVox,
                                       kCrush, kRimshot, kModoRim, kHenon, kLogistic, kPlaitsModal, kBraidsBell};

int menuEngine(int p) { return kMenu[((p % kNumEngines) + kNumEngines) % kNumEngines]; }

int menuPosition(int e)
{
  for (int i = 0; i < kNumEngines; ++i)
    if (kMenu[i] == e) return i;
  return 0;
}

const SlotSpec* slotSpec(int engine, int slot)
{
  const auto& e = engineSpec(engine);
  return slot >= 0 && slot < e.nSlots ? &e.slots[slot] : nullptr;
}

} // namespace clp
