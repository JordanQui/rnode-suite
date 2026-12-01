// Factory + user presets (same scheme as evoPlugin). A preset holds every
// parameter value AND the drawn curve of every fader. User presets are XML
// files (.metapreset) in the user preset folder.
//
// Program numbering (host programs, MIDI Program Change + Bank Select CC0):
//   index = bank * 128 + program. Factory programs come first, then the
//   user's presets sorted by name (natural order: "001 Pad", "002 Lead"...).
#pragma once

#include <array>
#include <atomic>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

#include "dsp/Curve.h"
#include "dsp/Params.h"

struct MetaPreset
{
  juce::String name;
  bool factory = false;
  juce::File file;
  std::vector<float> values;                               // one per meta::paramDefs() entry
  std::array<meta::CurvePoints, meta::kNumFaders> curves;  // one per fader
  juce::String scl, kbm;                                   // Scala tuning carried by the preset (optional)
};

class PresetManager
{
public:
  static constexpr const char* kExtension = ".metapreset";

  PresetManager();

  // message thread (nameOf / size may be called from any thread)
  void rescan();
  int size() const;
  juce::String nameOf(int index) const;
  bool isFactory(int index) const;
  bool copy(int index, MetaPreset& out) const;
  int indexOf(const juce::String& name, bool userOnly = false) const;
  juce::File userFolder() const;
  juce::File save(const juce::String& name, const std::vector<float>& values,
                  const std::array<meta::CurvePoints, meta::kNumFaders>& curves, const juce::String& scl = {},
                  const juce::String& kbm = {});
  bool overwrite(int index, const std::vector<float>& values,
                 const std::array<meta::CurvePoints, meta::kNumFaders>& curves, const juce::String& scl = {},
                 const juce::String& kbm = {}); // keeps name and file
  bool remove(int index);                                                       // user presets only
  int version() const { return listVersion.load(); }

  static bool read(const juce::File&, MetaPreset&);
  static bool write(const juce::File&, const juce::String& name, const std::vector<float>& values,
                    const std::array<meta::CurvePoints, meta::kNumFaders>& curves, const juce::String& scl,
                    const juce::String& kbm);
  static juce::String safeFileName(const juce::String& name);

private:
  mutable juce::SpinLock lock;
  std::vector<MetaPreset> list;
  std::atomic<int> listVersion{0};
};
