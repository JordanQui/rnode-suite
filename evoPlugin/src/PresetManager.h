// Factory + user presets. User presets are XML files (.evopreset) holding the
// native Evolver values of every exposed parameter.
//
// Only the user's presets are loaded (no factory bank).
// Program numbering (also used by MIDI Program Change + Bank Select CC0):
//   index = bank * 128 + program, presets sorted by name (natural order, so
//   "001 Bass", "002 Lead"... gives explicit numbers).
#pragma once

#include <atomic>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

#include "dsp/Params.h"

struct EvoPreset
{
  juce::String name;
  bool factory = false;
  juce::File file;
  std::vector<int> values; // one per evo::paramDefs() entry
  juce::String scl, kbm;   // Scala tuning carried by the preset (optional)
};

class PresetManager
{
public:
  static constexpr const char* kExtension = ".evopreset";

  PresetManager();

  // message thread
  void rescan();
  int size() const;
  juce::String nameOf(int index) const;
  bool isFactory(int index) const;
  bool copyValues(int index, std::vector<int>& out) const;
  int indexOf(const juce::String& name, bool userOnly = false) const;
  juce::File userFolder() const;
  bool copyScala(int index, juce::String& scl, juce::String& kbm) const;
  juce::File save(const juce::String& name, const std::vector<int>& values, const juce::String& scl = {},
                  const juce::String& kbm = {});
  bool overwrite(int index, const std::vector<int>& values, const juce::String& scl = {},
                 const juce::String& kbm = {}); // keeps the preset's name and file
  bool remove(int index);
  int version() const { return listVersion.load(); }

  // audio thread: never blocks, returns false if the list is being rebuilt
  template <class F>
  bool tryWith(int index, F&& f) const
  {
    const juce::SpinLock::ScopedTryLockType l(lock);
    if (!l.isLocked() || index < 0 || index >= int(list.size())) return false;
    f(list[size_t(index)]);
    return true;
  }

  static bool read(const juce::File&, EvoPreset&);
  static bool write(const juce::File&, const juce::String& name, const std::vector<int>& values,
                    const juce::String& scl, const juce::String& kbm);
  static juce::String safeFileName(const juce::String& name);

private:
  mutable juce::SpinLock lock;
  std::vector<EvoPreset> list;
  std::atomic<int> listVersion{0};
};
