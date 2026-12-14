#include "Catalog.h"

#include "HatModes.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace hht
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

std::string SlotSpec::text(double v) const
{
  switch (unit)
  {
    case uTime:
      if (v < 0.001) return fmt("%.2f ms", v * 1000.0);
      if (v < 0.1) return fmt("%.1f ms", v * 1000.0);
      if (v < 1.) return fmt("%.0f ms", v * 1000.0);
      return fmt("%.2f s", v);
    case uFoldHz:
      if (v >= max - 0.01) return "Off";
      [[fallthrough]];
    case uHz: return v < 1000. ? fmt("%.0f Hz", v) : fmt("%.2f kHz", v / 1000.0);
    case uPct: return fmt("%.0f%%", v * 100.0);
    case uRatio: return fmt("x%.2f", v);
    case uSemitones: return fmt("%.0f st", v);
    case uInt: return fmt("%.0f", v);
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

#define ATK {"Atk", "Attack", 0.00001, 1., 0.001, kExp, uTime, "Attack of the VCA envelope (minimum = click)"}
#define DEC(mx, df) {"Dec", "Decay", 0.00001, mx, df, kExp, uTime, "Decay of the VCA envelope (no sustain: AT > VCA holds the sound)"}
#define REL(mx, df) {"Rel", "Release", 0.001, mx, df, kExp, uTime, "Release after the key is let go (also the choke time)"}
#define TONE(df, tip) {"Tone", "Tone", 0., 1., df, kLin, uPct, tip}
#define AMT(lab, nm, mx, df, tip) {lab, nm, 0., mx, df, kLin, uNum, tip}
#define UNIT(lab, nm, df, tip) {lab, nm, 0., 1., df, kLin, uPct, tip}
#define TIME(lab, nm, mn, mx, df, tip) {lab, nm, mn, mx, df, kLin, uTime, tip}
#define SWELL(mn, df) {"Swell", "Swell", mn, 8., df, kExp, uTime, "Attack: past ~0.3 s it becomes a reversed crash"}
// 808 HH / 909 HH (AdditiveHats.cpp): the defaults are what was measured
#define OPENING(df, tip) {"Decay", "Decay", 0.015, 4., df, kExp, uTime, tip}
#define FILTER {"Tone", "Tone", -24., 24., 0., kLin, uSemitones, "Moves the filter, darker or brighter. The sines keep their pitch, the hat its volume"}
#define METAL {"Metal", "Metal", -1., 1., 0., kLin, uPct, "Up: pure steady sines, ringing. Down: each one spreads into noise. 0 = the machine"}
#define SPREAD(tip) {"Spread", "Spread", 0., 2., 1., kLin, uRatio, tip}
#define PING {"Ping", "Ping", 0., 1.5, 0., kLin, uNum, ""}

static const SlotSpec kFilter[5] = {
  {"HPF", "Highpass", 20., 18000., 20., kExp, uHz, "Hat filter: resonant highpass (MDM1 RHPF)"},
  {"Res", "Resonance", 0., 1., 0., kLin, uPct, "Resonance shared by the highpass and the lowpass"},
  {"LPF", "Lowpass", 200., 20000., 20000., kExp, uHz, "Hat filter: resonant lowpass (MDM1 RLPF)"},
  {"FEnv", "Filter Env", -1., 1., 0., kLin, uNum,
   "Filter envelope (no attack, FDec decay) moving both cutoffs: +-1 = +-6 octaves at its peak"},
  {"FDec", "Filter Decay", 0.00001, 2., 0.1, kExp, uTime, "Decay of the filter envelope"},
};

const SlotSpec& filterSpec(int i) { return kFilter[std::clamp(i, 0, 4)]; }

// ---------------------------------------------------------------------------
// The 28 engines, MDM1 menu order, then the Crucible

static const EngineSpec kEngines[kNumEngines] = {
  {"MI HiHat", "drumHihat", kGroupHats, kPitchHz, 414., 2., kEnvAdsr, 5,
   {ATK, DEC(1.5, 0.08), REL(3., 0.05),
    TONE(0.5, "Bandpass of the metallic noise, 150 Hz .. 8 kHz"),
    AMT("Noise", "Noise", 0.5, 0., "White noise added to the 6 square oscillators")},
   20., "6 squares at the MI ratios > bandpass > highpass", 0, 1, -1, 2, 2, 0.0},
  {"Noise HH", "drumHihatNoise", kGroupHats, kPitchHz, 8000., 2., kEnvAdsr, 5,
   {ATK, DEC(1.5, 0.06), REL(3., 0.05),
    TONE(0.6, "Opens the noise band both ways (lower highpass, higher lowpass)"),
    UNIT("Body", "Body", 0.3, "Square an octave below the pitch, under the noise")},
   20., "filtered white noise, no oscillator (pitch = band)", 0, 1, -1, 2, 2, 0.0},
  {"Plaits HH", "drumMiPlaitsHat", kGroupHats, kPitchMidi, 60., 2., kEnvAdsr, 6,
   {UNIT("Harm", "Harmonics", 0.5, "Plaits: metallic noise > clocked noise"),
    UNIT("Timb", "Timbre", 0.5, "Plaits: bandpass (tone)"),
    UNIT("Morph", "Morph", 0.5, "Plaits: decay of the hat"),
    ATK, DEC(2., 1.5),
    REL(3., 0.45)},
   20., "Mutable Plaits analog hi-hat engine (2 models, out)", 3, 4, -1, 5, 5, 1.0},
  {"Lorenz", "drumPercLorenz", kGroupHats, kPitchHz, 600., 2., kEnvAsr, 7,
   {TIME("Decay", "Decay", 0.02, 1., 0.1, "Release of the VCA (one-shot)"),
    UNIT("Sigma", "Sigma", 0.5, "Lorenz sigma 8 .. 18"),
    UNIT("Rho", "Rho", 0.5, "Lorenz rho 22 .. 36 (chaos)"),
    AMT("PtAmt", "Pitch Amount", 32., 2., "Downward sweep of the bandpass at the hit"),
    {"PtDec", "Pitch Decay", 0.0001, 0.3, 0.03, kExp, uTime, "Length of the bandpass sweep"},
    TONE(0.5, "Bandwidth of the bandpass"),
    {"Drive", "Drive", 0.5, 5., 1.5, kLin, uNum, "tanh drive after the filter"}},
   800., "Lorenz attractor > swept bandpass > tanh", -1, 0, -1, -1},
  {"606 HH", "drum606Hihat", kGroupHats, kPitchHz, 7500., 2., kEnvAdsr, 4,
   {ATK, DEC(0.8, 0.05), REL(3., 0.05), TONE(0.6, "Bandpass position 0.6 .. 2.5 x the pitch")},
   20., "raw transistor noise > highpass > bandpass", 0, 1, -1, 2, 2, 0.0},
  {"707 HH", "drum707Hihat", kGroupHats, kPitchHz, 480., 2., kEnvAdsr, 5,
   {ATK, DEC(1.2, 0.06), REL(3., 0.05), TONE(0.5, "Bandpass 2 .. 8 x the pitch"),
    AMT("Noise", "Noise", 0.6, 0.25, "Highpassed noise under the squares")},
   20., "6 squares (707 ratios) + noise, metallic", 0, 1, -1, 2, 2, 0.0},
  {"808 HH", "", kGroupHats, kPitchHz, modes::k808Pitch, 600., kEnvAsr, 5,
   {OPENING(modes::k808Closed.decay, "Closed to open: 53 ms = the closed hat of the TR-808, 570 ms = its open hat with DECAY full up"),
    FILTER, METAL, SPREAD("Gaps between the six oscillators: 0 = unison, x1 = the machine"),
    UNIT("Vary", "Vary", 0., "Each hit draws other levels and another pitch")},
   20., "TR-808 model: 6 oscillators, 166 sines > filter > VCA", -1, 0, -1, -1},
  {"909 HH", "", kGroupHats, kPitchHz, modes::k909Pitch, 600., kEnvAsr, 6,
   {OPENING(modes::k909.decay, "Closed to open. 121 ms = the hat that was measured"),
    FILTER, METAL, SPREAD("Gaps between the modes of the plate: below x1 = a tighter cluster, above = wider"),
    UNIT("Vary", "Vary", 0., "0 = every hit the same, like the ROM. Up: each hit draws other phases, levels and pitch"),
    {"Image", "Image", 0., 2., 1., kLin, uPct, "Level of the mirror images above 14.7 kHz, the digital edge of the 909. 0 = none, 100 % = the machine"}},
   20., "TR-909 model: 180 plate modes + their images > filter > VCA", -1, 0, -1, -1},
  {"Phys HH", "drumHihatPhys", kGroupHats, kPitchHz, 350., 2., kEnvAdsr, 6,
   {ATK, DEC(3., 0.15), REL(3., 0.05),
    UNIT("Wght", "Weight", 0.5, "Light (bright, short) .. heavy (dark, long) plate"),
    UNIT("Bow", "Bow", 0.5, "Strike position: centre (even modes) .. edge (odd modes, bright)"),
    UNIT("Wash", "Wash", 0.3, "High noise texture of the cymbal")},
   20., "10 plate modes (Ringz) + wash, strike position", 0, 1, -1, 2, 2, 0.0},
  {"SH4d HH", "drumSh4dHihat", kGroupHats, kPitchHz, 480., 2., kEnvAdsr, 5,
   {ATK, DEC(1.2, 0.07), REL(3., 0.05), TONE(0.5, "Bandpass 2 .. 8 x the pitch"),
    UNIT("Metal", "Metal", 0.65, "Saws (metal) .. noise")},
   20., "6 saws at geometric ratios, bright VA", 0, 1, -1, 2, 2, 0.0},
  {"MD EFM HH", "drumMdEfmHh", kGroupHats, kPitchHz, 420., 2., kEnvAdsr, 6,
   {ATK, DEC(1.2, 0.07), REL(3., 0.05),
    {"Ratio", "FM Ratio", 1., 8., 3.5, kLin, uRatio, "Modulator / carrier ratio"},
    AMT("FMAmt", "FM Amount", 4., 2., "FM index"),
    UNIT("Noise", "Noise", 0.4, "FM .. highpassed noise")},
   20., "FM pair (inharmonic ratio) + noise", 0, 1, -1, 2, 2, 0.0},
  {"MD EFM CY", "drumMdEfmCy", kGroupHats, kPitchHz, 300., 2., kEnvAsr, 4,
   {TIME("Decay", "Decay", 0.1, 4., 0.8, "Release of the VCA"),
    {"Ratio", "FM Ratio", 0.5, 6., 2.7, kLin, uRatio, "Modulator ratio (x1.387, x1.731 on the others)"},
    AMT("FMAmt", "FM Amount", 5., 3., "FM index of the 3 pairs"),
    TONE(0.5, "Highpass 0.8 .. 3 x the pitch")},
   20., "3 FM pairs at crossed inharmonic ratios", -1, 0, -1, -1},
  {"MD GND", "drumMdGnd", kGroupHats, kPitchHz, 600., 2., kEnvAsr, 4,
   {TIME("Decay", "Decay", 0.02, 1.5, 0.12, "Release of the VCA"),
    UNIT("Q", "Q", 0.15, "Width of the two resonant lowpasses (0 = narrowest)"),
    TONE(0.5, "Highpass 0.1 .. 0.8 x the pitch"),
    UNIT("Color", "Noise Color", 0.5, "White .. pink noise")},
   20., "resonant noise: 2 inharmonic resonant lowpasses", -1, 0, -1, -1},
  {"Ride Acou", "drumRideAcoustic", kGroupRides, kPitchHz, 520., 8., kEnvAsr, 5,
   {TIME("Decay", "Decay", 0.2, 8., 2.5, "Ring of the bronze disc"),
    {"Ping", "Ping", 0., 1.5, 0.6, kLin, uNum, "Stick ping: the definition of the pattern"},
    UNIT("Bell", "Bell", 0.25, "Towards the bell: low partials, long sustain"),
    UNIT("Wash", "Wash", 0.35, "Noise wash over the modes"),
    UNIT("Bow", "Bow", 0.5, "Towards the edge: dense, diffuse")},
   20., "12 disc modes + stick ping + wash", -1, 0, -1, -1},
  {"808 Ride", "drumRide808", kGroupRides, kPitchHz, 500., 8., kEnvAsr, 4,
   {TIME("Decay", "Decay", 0.1, 6., 1.6, "Release (the 808 cymbal let ring)"),
    TONE(0.55, "Bandpass 2 .. 9 x the pitch"),
    {"Ping", "Ping", 0., 1.5, 0.4, kLin, uNum, "Stick ping"},
    UNIT("Wash", "Wash", 0.25, "Highpassed noise")},
   20., "6 squares of the 808 CY, long decay + ping", -1, 0, -1, -1},
  {"909 Ride", "drumRide909", kGroupRides, kPitchHz, 540., 8., kEnvAsr, 4,
   {TIME("Decay", "Decay", 0.1, 6., 1.8, "Release"),
    TONE(0.6, "Body bandpass 2 .. 7 x the pitch"),
    {"Ping", "Ping", 0., 1.5, 0.45, kLin, uNum, "Stick ping"},
    UNIT("Sizzl", "Sizzle", 0.45, "High sizzle band (the 909 grain)")},
   20., "909 ratios, body + sizzle bands, bright", -1, 0, -1, -1},
  {"707 Ride", "drumRide707", kGroupRides, kPitchHz, 560., 8., kEnvAsr, 4,
   {TIME("Decay", "Decay", 0.1, 5., 1.1, "Release, short and dry"),
    TONE(0.5, "Bandpass 2.5 .. 8 x the pitch"),
    {"Ping", "Ping", 0., 1.5, 0.5, kLin, uNum, "Stick ping"},
    UNIT("Grit", "Grit", 0.4, "Noise + soft quantisation (the 707 sample grain)")},
   20., "6 saws, narrow band, quantised grain", -1, 0, -1, -1},
  {"FM Ride", "drumRideFM", kGroupRides, kPitchHz, 480., 8., kEnvAsr, 5,
   {TIME("Decay", "Decay", 0.1, 6., 2., "Release"),
    {"Ratio", "FM Ratio", 0.5, 8., 2.7, kLin, uRatio, "Modulator ratio"},
    AMT("FMAmt", "FM Amount", 8., 2.2, "FM index (falls fast after the hit)"),
    {"Ping", "Ping", 0., 1.5, 0.45, kLin, uNum, "Stick ping"},
    TONE(0.5, "Highpass 0.8 .. 3 x the pitch")},
   20., "3 detuned FM pairs, long sustain", -1, 0, -1, -1},
  {"Plaits Ride", "drumRideMiPlaits", kGroupRides, kPitchMidi, 74., 8., kEnvAsr, 4,
   {UNIT("Harm", "Harmonics", 0.75, "Plaits modal: structure (inharmonicity)"),
    UNIT("Timb", "Timbre", 0.6, "Plaits modal: brightness"),
    UNIT("Morph", "Morph", 0.55, "Plaits modal: damping"),
    UNIT("Decay", "Decay", 0.8, "Release of the VCA, 0.2 .. 6 s")},
   20., "Mutable Plaits modal resonator tuned high", -1, 3, -1, -1},
  {"Braids CY", "drumBraidsCymbal", kGroupCymbal, kPitchMidi, 60., 8., kEnvAdsr, 8,
   {UNIT("Cut", "Cutoff", 0.6, "Braids timbre: cutoff of both filters"),
    UNIT("Noise", "Noise", 0.4, "Braids color: metallic squares .. noise"),
    {"Atk", "Attack", 0.00001, 1., 0.00001, kExp, uTime, "Attack"}, DEC(4., 0.08), REL(6., 0.05),
    {"Decim", "Decimation", 1., 32., 1., kInt, uInt, "Sample rate reduction (Braids)"},
    {"Bits", "Bits", 0., 6., 0., kInt, uBits, "Bit reduction (Braids)"},
    UNIT("Shape", "Waveshaper", 0., "Braids signature waveshaper")},
   20., "Mutable Braids CYMBAL: closed by default, open Dec/Rel", 2, 3, -1, 4, 4, 0.0},
  {"Crash Acou", "drumCrashAcoustic", kGroupCrashes, kPitchHz, 380., 12., kEnvSwell, 5,
   {TIME("Decay", "Decay", 0.3, 12., 4., "Release: the hits pile up"), SWELL(0.001, 0.002),
    UNIT("Size", "Size", 0.5, "Diameter: bigger = lower and longer"),
    UNIT("Wash", "Wash", 0.55, "Broadband wash"), TONE(0.5, "Wash band 4 .. 16 x the pitch")},
   20., "16 dense modes + wide wash, swell", 1, 0, -1, -1},
  {"808 Crash", "drumCrash808", kGroupCrashes, kPitchHz, 400., 12., kEnvSwell, 4,
   {TIME("Decay", "Decay", 0.2, 10., 3., "Release"), SWELL(0.001, 0.002),
    TONE(0.5, "Bandpass 2 .. 12 x the pitch"), UNIT("Wash", "Wash", 0.45, "Highpassed noise")},
   20., "8 squares of the 808 CY let ring, swell", 1, 0, -1, -1},
  {"909 Crash", "drumCrash909", kGroupCrashes, kPitchHz, 430., 12., kEnvSwell, 4,
   {TIME("Decay", "Decay", 0.2, 10., 3.5, "Release (the sizzle rings 35 % longer)"), SWELL(0.001, 0.002),
    TONE(0.6, "Body bandpass 2 .. 9 x the pitch"), UNIT("Sizzl", "Sizzle", 0.6, "High sizzle tail")},
   20., "909 squares + noise, long sizzle tail", 1, 0, -1, -1},
  {"FM Crash", "drumCrashFM", kGroupCrashes, kPitchHz, 330., 12., kEnvSwell, 5,
   {TIME("Decay", "Decay", 0.2, 10., 4., "Release"), SWELL(0.001, 0.002),
    {"Ratio", "FM Ratio", 0.5, 8., 3.3, kLin, uRatio, "Modulator ratio"},
    AMT("FMAmt", "FM Amount", 8., 3.5, "FM index"), TONE(0.5, "Highpass 0.8 .. 3.5 x the pitch")},
   20., "inharmonic FM cloud, synthetic", 1, 0, -1, -1},
  {"Rise Crash", "drumCrashRise", kGroupCrashes, kPitchHz, 420., 16., kEnvRise, 5,
   {{"Rise", "Rise", 0.05, 16., 2., kExp, uTime, "Length of the rise (runs while the key is held)"},
    TIME("Decay", "Decay", 0.1, 10., 3., "Release after the key"),
    {"Sweep", "Sweep", 0., 20., 5., kLin, uNum, "How far the band and the partials climb"},
    UNIT("Metal", "Metal", 0.45, "Partials .. pure noise rise"),
    TONE(0.5, "Band width (higher = narrower)")},
   20., "build-up: filter, partials and level rise together", 0, 1, -1, -1},
  {"Modo HH", "drumModoHihat", kGroupModo, kPitchHz, 340., 8., kEnvAdsr, 6,
   {ATK, DEC(3., 0.09), REL(4., 0.06),
    UNIT("Open", "Open", 0.15, "Pedal: closed (chick) .. open (both plates ring free)"),
    UNIT("Tght", "Tight", 0.5, "Clutch tightness: beating and mutual damping"),
    UNIT("Bow", "Bow", 0.5, "Strike: centre .. edge (denser, brighter)")},
   20., "two coupled bronze plates on the pedal", 0, 1, -1, 2, 2, 0.0},
  {"Modo Ride", "drumModoRide", kGroupModo, kPitchHz, 500., 12., kEnvAsr, 6,
   {TIME("Decay", "Decay", 0.1, 10., 2.6, "Ring of the disc"),
    {"Ping", "Ping", 0., 1.5, 0.6, kLin, uNum, "Stick ping"},
    UNIT("Bell", "Bell", 0.3, "Bell: thick dome, low long partials"),
    UNIT("Bow", "Bow", 0.5, "Towards the edge: dense, diffuse"),
    UNIT("Wash", "Wash", 0.35, "Noise wash"), UNIT("Size", "Size", 0.5, "Diameter: bigger = lower, longer")},
   20., "bronze disc: split modes, bell, ping, wash", -1, 0, -1, -1},
  {"Modo Crash", "drumModoCrash", kGroupModo, kPitchHz, 370., 16., kEnvSwell, 6,
   {TIME("Decay", "Decay", 0.1, 12., 4., "Long tail"), SWELL(0.0005, 0.006),
    UNIT("Size", "Size", 0.5, "Diameter: bigger = lower, longer"),
    UNIT("Bow", "Bow", 0.6, "Towards the edge: brighter"), UNIT("Wash", "Wash", 0.5, "Wash"),
    TONE(0.5, "Wash band 4 .. 16 x the pitch")},
   20., "thin plate: 16 split dense modes, swell", 1, 0, -1, -1},
  {"Crucible", "crucible", kGroupCrucible, kPitchHz, 420., 600., kEnvAsr, 9,
   {{"Size", "Size", 0., 1., 0.5, kLin, uPct, "Size of the plate: longer decay, decay spectrum"},
    {"Decay", "Decay", 0., 1., 0.7, kLin, uPct, "Frequency independent damping: up = less damping, longer"},
    {"Tone", "Tone", 0., 1., 0.6, kLin, uPct, "Frequency dependent damping: up = brighter"},
    {"Excit", "Excite", 0., 1., 0.3, kLin, uPct, "Stick: nylon .. wood tip, then a flatter angle (wider, louder)"},
    {"Deform", "Deform", 0., 1., 0.3, kLin, uPct, "Thickness: up = thinner plate, crashier"},
    {"Model", "Model", 1., 3., 1., kInt, uInt, "1 curved plate with hole, 2 + ghost transients, 3 no hole"},
    {"Strike", "Strike", 0., 1., 0., kLin, uPct, "Where the stick hits: edge 0 %, mid 50 %, bell 100 %"},
    {"Hand", "Hand", 0., 1., 0., kLin, uPct, "Key up = CHOKE gate: damping while the key is up"},
    {"Choke", "Choke Time", 0.005, 2., 0.08, kExp, uTime, "Damping time of the hand / pressure choke"}},
   20., "WMD Crucible: stick + curved plate of delay lines, no VCA", -1, -1, -1, -1},
  {"Istanbul Ride", "additiveRide", kGroupAdditive, kPitchHz, 600., 7., kEnvAsr, 6,
   {UNIT("Stick", "Stick Hardness", 1., "Felt mallet to hard stick. Softer contact takes longer and excites fewer high partials"),
    UNIT("Vel", "Velocity to Hardness", 0.45, "Softer hits excite the plate with a softer contact"),
    {"Disp", "Dispersion", 0., 2., 1., kLin, uRatio, "Compress or expand partial spacing around each group centre"},
    {"Group", "Group Width", 1., 24., 6., kInt, uSemitones, "Width of each logarithmic group in semitones, centred on 600 Hz"},
    {"Fold", "Spectral Fold", 400., 24000., 24000., kExp, uFoldHz, "Mirror partials at this frequency. Maximum bypasses folding"},
    REL(12., 5.)},
   20., "Istanbul Mehmet 20-inch bow / stereo additive resynthesis", -1, -1, -1, 5},
  {"Dust Hat", "dustHat", kGroupHybridHats, kPitchHz, 740., 5., kEnvAdsr, 9,
   {UNIT("Metal", "Metal Level", 0.42, "Level of the six inharmonic pulse oscillators"),
    UNIT("Dust", "Dust Level", 0.55, "Level of the random unipolar impulses"),
    UNIT("Noise", "Noise Level", 0.65, "Level of the white noise and its modulated delay"),
    {"Density", "Dust Density", 30., 24000., 7200., kExp, uHz, "Mean number of random impulses per second"},
    UNIT("Erode", "Erosion Amount", 0.65, "From dry white noise to a mix with a moving sub-millisecond delay"),
    {"Freq", "Erosion Frequency", 120., 16000., 5600., kExp, uHz, "Centre frequency of the noise modulating the delay"},
    UNIT("Width", "Erosion Bandwidth", 0.4, "Narrow to broad modulation band"),
    DEC(4., 0.24), REL(4., 0.09)},
   2400., "Metal + high-density Dust + white noise through a noise-modulated delay", -1, 7, -1, 8},
};

const EngineSpec& engineSpec(int i) { return kEngines[std::clamp(i, 0, kNumEngines - 1)]; }

const char* groupName(int g)
{
  static const char* k[kNumGroups] = {"HI-HATS", "RIDES", "CYMBAL", "CRASHES", "MODO  (ACOUSTIC KIT)", "CRUCIBLE  (PLATE MODEL)", "ADDITIVE", "HYBRID HI-HATS"};
  return k[std::clamp(g, 0, kNumGroups - 1)];
}

const SlotSpec* slotSpec(int engine, int slot)
{
  if (slot >= 9) return &kFilter[std::clamp(slot - 9, 0, 4)];
  const auto& e = engineSpec(engine);
  return slot >= 0 && slot < e.nSlots ? &e.slots[slot] : nullptr;
}

} // namespace hht
