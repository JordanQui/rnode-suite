// Factory + user presets (same scheme as evoPlugin / metaSynth / granuSynth).
// A user preset holds every parameter value (matrix included) and, when they
// are used, the imported User wavetable and the Scala tuning. Files: .ppgpreset (XML) in the user
// preset folder.
//
// Program numbering (host programs, MIDI Program Change + Bank Select CC0):
//   index = bank * 128 + program. Factory programs first, then the user's
//   presets sorted by name.
#pragma once

#include <atomic>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

#include "dsp/Params.h"

struct PpgPreset
{
  juce::String name;
  bool factory = false;
  juce::File file;
  std::vector<double> values; // one per ppg::paramDefs() entry
  juce::String table;        // imported User wavetable (encoded, "" = none)
  juce::String tableName;
  juce::String scl, kbm;
};

class PresetManager
{
public:
  static constexpr const char* kExtension = ".ppgpreset";

  PresetManager();

  void rescan();
  int size() const;
  juce::String nameOf(int index) const;
  bool isFactory(int index) const;
  bool copy(int index, PpgPreset& out) const;
  int indexOf(const juce::String& name, bool userOnly = false) const;
  juce::File userFolder() const;
  juce::File save(const juce::String& name, const std::vector<double>& values, const juce::String& table, const juce::String& tableName,
                  const juce::String& scl = {}, const juce::String& kbm = {});
  bool overwrite(int index, const std::vector<double>& values, const juce::String& table, const juce::String& tableName, const juce::String& scl = {},
                 const juce::String& kbm = {});
  bool remove(int index);
  int version() const { return listVersion.load(); }

  static bool read(const juce::File&, PpgPreset&);
  static bool write(const juce::File&, const juce::String& name, const std::vector<double>& values,
                    const juce::String& table, const juce::String& tableName, const juce::String& scl, const juce::String& kbm);
  static juce::String safeFileName(const juce::String& name);

private:
  mutable juce::SpinLock lock;
  std::vector<PpgPreset> list;
  std::atomic<int> listVersion{0};
};
