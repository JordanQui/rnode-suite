// The MPE synths of the studio (studio/modules/synths/mpe_synths.scd,
// mpe_mi_synths.scd, mpe_piano_synths.scd: 61 + 48 + 22), in the order of the
// catalogue of studio/modules/mpe_window.scd (~mpeSynthDefs).
// Each one is the C++ port of its SynthDef, computed like the server does:
// 96 kHz, blocks of 128 samples (control rate 750 Hz like the studio), the SynthDef arguments read once per block.
//
// Arguments of every SynthDef (set by ~makeMpeVoice):
//   freq  note.midicps at the start (here: the tuned note)
//   amp   pressure (aftertouch), vel / 127 until the first aftertouch
//   mod   CC74 slide, bend (semitones), wheel (CC1, global to the voice)
//   pan   width of the random position of the note (spread)
//   rls   release time, ctrl1 / ctrl2 fixed settings of the patch
//   gate  1 while the key is down
// SC evaluates binary operators from left to right, without precedence: the
// ports keep the studio's actual arithmetic (e.g. juno_pad's mix).
#pragma once

#include <cstdint>
#include <memory>

#include "Real.h"

namespace evry
{

class BraidsResampler;

struct Ctl
{
  double freq = 261.6; // Hz
  double amp = 0.0, mod = 0.0, bend = 0.0, wheel = 0.0, vel = 0.0;
  double pan = 0.5, rls = 3.0, ctrl1 = 0.5, ctrl2 = 0.5;
  double timeScale = 1.0; // analog character: envelope tolerance of the voice
  bool gate = true;
};

class Synth
{
public:
  virtual ~Synth() = default;
  // the Synth node is created (s_new): seed of its random generators
  virtual void start(const Ctl& c, uint32_t seed) = 0;
  // one block of kB samples into L / R (overwritten). false: the synth freed
  // itself (doneAction 2) at the end of this block
  virtual bool block(const Ctl& c, double* L, double* R) = 0;
  // the voice's 96 -> 48 kHz converter (MiBraids resamp 1), set before start
  BraidsResampler* braids = nullptr;
};

struct SynthSpec
{
  const char* name;  // menu entry (mpe_window.scd)
  const char* group; // menu heading (family)
  const char* def;   // SynthDef name
  double rls;        // default rls of the SynthDef
  double ctrl1, ctrl2;
  bool usesCtrl1, usesCtrl2;
  bool wheel;        // exposes \wheel: CC1 morphs instead of sliding
  const char* hint;  // what amp / mod / ctrl do
};

int numSynths();
const SynthSpec& synthSpec(int index);

// Storage of one voice: big enough for any synth, constructed in place at
// note on (no allocation on the audio thread)
class SynthSlot
{
public:
  SynthSlot();
  ~SynthSlot();
  Synth* create(int index); // destroys the previous one
  Synth* get() const { return current; }
  void destroy();

private:
  struct Storage;
  std::unique_ptr<Storage> storage;
  std::unique_ptr<BraidsResampler> braids;
  Synth* current = nullptr;
};

} // namespace evry
