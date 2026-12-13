// Factory + user presets (same scheme as the other RNODE plug-ins). Factory
// sounds are the .sergepreset files of presets/factory, built into the binary
// and listed first, read only; user presets are files in the user folder. A
// program is the plain parameter values (serge::paramList() order) and the cables.
#pragma once

#include <atomic>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginParams.h"

struct Program
{
  std::vector<float> values;
  serge::Patch patch;
};

struct SergePreset
{
  juce::String name;
  bool factory = false;
  juce::File file;
  Program program;
};

class PresetManager
{
public:
  static constexpr const char* kExtension = ".sergepreset";

  PresetManager();

  // message thread
  void rescan();
  int size() const;
  juce::String nameOf(int index) const;
  bool isFactory(int index) const;
  bool copyProgram(int index, Program& out) const;
  int indexOf(const juce::String& name, bool userOnly = false) const;
  juce::File userFolder() const;
  juce::File save(const juce::String& name, const Program& program);
  bool overwrite(int index, const Program& program);   // user presets only
  bool remove(int index);
  int version() const { return listVersion.load(); }

  static bool parse(const juce::String& xmlText, SergePreset&);
  static bool write(const juce::File&, const juce::String& name, const Program& program);
  static Program defaults();
  static juce::String safeFileName(const juce::String& name);

private:
  mutable juce::SpinLock lock;
  std::vector<SergePreset> list;
  std::atomic<int> listVersion{0};
};
