// Microtuning: built-in historical / exotic tunings, Scala files (.scl/.kbm)
// through the Surge tuning-library shipped with madronalib, and MTS-ESP
// (handled by the processor with ml::MTSTuning).
//
// The result is a table: MIDI note -> fractional MIDI pitch, read by every
// voice (both VCOs and the filter, through the keyboard CV, follow it).
#pragma once

#include <array>
#include <string>

#include "Real.h"

namespace kck
{

enum TuningSystem
{
  kTun12Tet, kTunJust5, kTunJust7, kTunPythagorean, kTunMeantone, kTunWerckmeister, kTunKirnberger,
  kTunVallotti, kTunHarmonic, kTunRast, kTunSlendro, kTunPelog, kTun24Edo, kTun19Edo, kTun31Edo,
  kTunBohlenPierce, kTunScala, kTunMtsEsp, kNumTunings
};

using TuningTable = std::array<real, 128>; // fractional MIDI notes, full precision

struct TuningResult
{
  bool ok = true;
  std::string name;        // scale name for the display
  std::string description;
  std::string error;
  int degrees = 12;        // notes per period
  std::array<float, 12> centsFromEt{}; // deviation of the 12 keys above the root, for the UI
};

// Message thread only (allocates). root: 0..11 = C..B, the root key keeps its
// equal-tempered pitch (middle octave) and receives scale degree 0.
TuningResult buildTuning(int system, int root, const std::string& scl, const std::string& kbm, TuningTable& out);

const char* tuningName(int system);

} // namespace kck
