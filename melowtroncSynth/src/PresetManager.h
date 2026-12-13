// Factory + user presets. Factory sounds are built in (read only) and listed
// first; user presets are XML files (.mltpreset) in the user folder, sorted
// by name (natural order).
// Program numbering (MIDI Program Change + Bank Select CC0):
//   index = bank * 128 + program.
#pragma once

#include <array>
#include <atomic>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

#include "dsp/Params.h"

using TapeFolders = std::array<juce::String, 3>; // user tapes of tracks A, B, C

struct MelowPreset
{
  juce::String name;
  bool factory = false;
  juce::File file;
  std::vector<float> values; // one per mlt::paramDefs() entry
  juce::String scl, kbm;     // Scala tuning carried by the preset (optional)
  TapeFolders folders;       // of the tracks set to User Folder
};

class PresetManager
{
public:
  static constexpr const char* kExtension = ".mltpreset";

  PresetManager();

  // message thread
  void rescan();
  int size() const;
  juce::String nameOf(int index) const;
  bool isFactory(int index) const;
  bool copyValues(int index, std::vector<float>& out) const;
  int indexOf(const juce::String& name, bool userOnly = false) const;
  juce::File userFolder() const;
  bool copyScala(int index, juce::String& scl, juce::String& kbm) const;
  bool copyFolders(int index, TapeFolders& out) const;
  juce::File save(const juce::String& name, const std::vector<float>& values, const juce::String& scl = {},
                  const juce::String& kbm = {}, const TapeFolders& folders = {});
  bool overwrite(int index, const std::vector<float>& values, const juce::String& scl = {},
                 const juce::String& kbm = {}, const TapeFolders& folders = {}); // user presets only, keeps name and file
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

  static bool read(const juce::File&, MelowPreset&);
  static bool write(const juce::File&, const juce::String& name, const std::vector<float>& values,
                    const juce::String& scl, const juce::String& kbm, const TapeFolders& folders);
  static juce::String safeFileName(const juce::String& name);

private:
  mutable juce::SpinLock lock;
  std::vector<MelowPreset> list;
  std::atomic<int> listVersion{0};
};
