// Factory + user presets. Factory sounds are built in (read only) and listed
// first; user presets are XML files (.snrpreset) in the user folder, sorted
// by name (natural order).
// Program numbering (MIDI Program Change + Bank Select CC0):
//   index = bank * 128 + program.
#pragma once

#include <atomic>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

#include "dsp/Params.h"

struct SnarePreset
{
  juce::String name;
  bool factory = false;
  juce::File file;
  std::vector<float> values; // one per snr::paramDefs() entry
};

class PresetManager
{
public:
  static constexpr const char* kExtension = ".snrpreset";

  PresetManager();

  // message thread
  void rescan();
  int size() const;
  juce::String nameOf(int index) const;
  bool isFactory(int index) const;
  bool copyValues(int index, std::vector<float>& out) const;
  int indexOf(const juce::String& name, bool userOnly = false) const;
  juce::File userFolder() const;
  juce::File save(const juce::String& name, const std::vector<float>& values);
  bool overwrite(int index, const std::vector<float>& values); // user presets only, keeps name and file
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

  static bool read(const juce::File&, SnarePreset&);
  static bool write(const juce::File&, const juce::String& name, const std::vector<float>& values);
  static juce::String safeFileName(const juce::String& name);

private:
  mutable juce::SpinLock lock;
  std::vector<SnarePreset> list;
  std::atomic<int> listVersion{0};
};
