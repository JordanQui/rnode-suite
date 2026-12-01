// Polymorphic oscillator for Osc 3/4: the 24 synthesis engines of Mutable
// Instruments Plaits (firmware 1.2), used as an oscillator of the Evolver
// voice. What Plaits does around its engines is left to the Evolver:
//  - no low pass gate / internal decay envelope (the Evolver VCA + envelopes
//    shape the sound), the engines that are "already enveloped" (drums,
//    string, modal, 6-op FM, speech words) are struck by the note-on;
//  - "Free" trigger mode = Plaits with nothing patched in TRIG: drums,
//    string and modal are continuously excited (sustained).
// The engines run at 48 kHz like the module and are resampled to the host
// rate when needed.
#pragma once

#include <memory>

namespace evo
{

constexpr int kNumMacroModels = 24; // model 0 = Evolver waves, 1..24 = Plaits

const char* macroModelName(int model);
// what HARMONICS / TIMBRE / MORPH (and AUX) do on this model
const char* macroModelHint(int model);

class MacroOsc
{
public:
  MacroOsc();
  ~MacroOsc();
  MacroOsc(const MacroOsc&) = delete;
  MacroOsc& operator=(const MacroOsc&) = delete;

  void prepare(float hostSampleRate);
  void reset();
  void trigger(); // note-on: strikes the percussive engines

  // model 1..24, note in MIDI semitones (fractional), h/t/m 0..1.
  void setParams(int model, float note, float harmonics, float timbre, float morph, bool gate, bool freeRun,
                 bool aux);
  // one sample (-1..1) at the rate given to prepare()
  float tick();
  // setParams + n ticks
  void render(int model, float note, float harmonics, float timbre, float morph, bool gate, bool freeRun,
              bool aux, float* out, int n);

private:
  struct Impl;
  std::unique_ptr<Impl> impl;
};

} // namespace evo
