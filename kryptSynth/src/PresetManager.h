// Factory + user kits (same scheme as evoPlugin / granuSynth). A user kit
// holds every parameter value (the 16 pads included, their START / END) and
// the sample of every pad. Files: .kryptkit (XML) in the user preset folder.
//
// Program numbering (host programs, MIDI Program Change + Bank Select CC0):
//   index = bank * 128 + program. Factory kits first, then the user's kits
//   sorted by name.
#pragma once

#include <array>
#include <atomic>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

#include "dsp/Params.h"

struct KitPreset
{
  juce::String name;
  bool factory = false;
  juce::File file;
  std::vector<float> values;                                // one per krypt::paramDefs() entry
  std::array<juce::String, krypt::kNumPads> samples;        // full paths ("" = keep the pad's sample)
};

class PresetManager
{
public:
  static constexpr const char* kExtension = ".kryptkit";

  PresetManager();

  void rescan();
  int size() const;
  juce::String nameOf(int index) const;
  bool isFactory(int index) const;
  bool copy(int index, KitPreset& out) const;
  int indexOf(const juce::String& name, bool userOnly = false) const;
  juce::File userFolder() const;
  // kit: name ignored (given separately), values / samples used
  juce::File save(const juce::String& name, const KitPreset& kit);
  bool overwrite(int index, const KitPreset& kit);
  bool remove(int index);
  int version() const { return listVersion.load(); }

  static bool read(const juce::File&, KitPreset&);
  static bool write(const juce::File&, const juce::String& name, const KitPreset& kit);
  static juce::String safeFileName(const juce::String& name);
  static void setDefaults(KitPreset& p);

private:
  mutable juce::SpinLock lock;
  std::vector<KitPreset> list;
  std::atomic<int> listVersion{0};
};
