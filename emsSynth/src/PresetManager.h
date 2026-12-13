// Factory + user presets (same scheme as the other RNODE plug-ins). Factory
// sounds are the .emspreset files of presets/factory, built into the binary
// (BinaryData) and listed first, read only; user presets are .emspreset files
// in the user folder, sorted by name (natural order). Values follow
// ems::presetList() (plain values: dial units, choice indices): the host
// parameters, then the state slots (extended pins, knob pin amounts).
#pragma once

#include <atomic>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginParams.h"

struct EmsPreset
{
  juce::String name;
  bool factory = false;
  juce::File file;
  std::vector<float> values;
};

class PresetManager
{
public:
  static constexpr const char* kExtension = ".emspreset";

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
  bool overwrite(int index, const std::vector<float>& values);   // user presets only
  bool remove(int index);
  int version() const { return listVersion.load(); }

  static bool parse(const juce::String& xmlText, EmsPreset&);
  static bool write(const juce::File&, const juce::String& name, const std::vector<float>& values);
  static std::vector<float> defaults();
  static juce::String safeFileName(const juce::String& name);

private:
  mutable juce::SpinLock lock;
  std::vector<EmsPreset> list;
  std::atomic<int> listVersion{0};
};
