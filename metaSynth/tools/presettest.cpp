// Preset self test: save / load / replace (faders + drawn curves), factory
// protection, DAW state. Uses a temporary preset folder.
//   meta_presettest
#include <cstdio>
#include <cstdlib>

#include "PluginProcessor.h"

int main()
{
  juce::ScopedJuceInitialiser_GUI gui;
  const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("metasynth_presettest");
  dir.deleteRecursively();
  setenv("METASYNTH_PRESET_DIR", dir.getFullPathName().toRawUTF8(), 1);
  int failures = 0;
  auto check = [&](bool ok, const char* what) {
    std::printf("%-62s %s\n", what, ok ? "ok" : "FAIL");
    failures += ok ? 0 : 1;
  };
  auto sameCurve = [](const meta::CurvePoints& a, const meta::CurvePoints& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
      if (std::abs(a[i].x - b[i].x) > 1e-4f || std::abs(a[i].y - b[i].y) > 1e-4f) return false;
    return true;
  };

  MetaProcessor proc;
  const int factory = proc.presets.size();
  check(factory == 7, "7 factory programs listed");
  proc.loadProgram(2);
  check(!proc.isPresetModified(), "factory program loaded, not modified");
  {
    // on failure: what differs from the stored program
    MetaPreset pr;
    proc.presets.copy(2, pr);
    const auto& defs = meta::paramDefs();
    for (size_t i = 0; i < defs.size(); ++i)
      if (std::abs(proc.get(int(i)) - pr.values[i]) > 1e-3f * (defs[i].max - defs[i].min))
        std::printf("   differs: %s = %g, program %g\n", defs[i].id.c_str(), double(proc.get(int(i))), double(pr.values[i]));
  }

  // edit: a fader, a drawn curve, its mode
  proc.set(meta::aCutoff, 33.f);
  auto pts = meta::makeShape(meta::kShapeFlat);
  meta::paintRange(pts, 0.25f, 0.9f, 0.5f, 0.9f);
  proc.setCurve(meta::aCutoff, pts);
  proc.set(meta::curveParam(meta::aCutoff, meta::kCurveMode), float(meta::kModeRelative));
  check(proc.isPresetModified(), "edits flag the program as modified");

  const int idx = proc.savePreset("My Drone");
  check(idx == factory, "saved as the first user preset");
  check(dir.getChildFile("My Drone.metapreset").existsAsFile(), "file My Drone.metapreset written");
  check(!proc.isPresetModified(), "not modified right after saving");
  check(proc.getProgramName(idx) == "My Drone", "host program name");

  proc.initSound();
  check(std::abs(proc.get(meta::aCutoff) - 75.f) < 0.01f, "INIT resets the fader");
  proc.loadProgram(idx);
  check(std::abs(proc.get(meta::aCutoff) - 33.f) < 0.01f, "load: fader value back");
  check(std::abs(proc.get(meta::curveParam(meta::aCutoff, meta::kCurveMode)) - 2.f) < 0.01f, "load: curve mode back");
  check(sameCurve(proc.curve(meta::aCutoff), pts), "load: drawn curve back");

  proc.set(meta::bRes, 77.f);
  check(proc.replacePreset(idx), "REPLACE the user preset");
  {
    MetaProcessor other; // another instance reads the file again
    other.loadProgram(other.presets.indexOf("My Drone"));
    check(std::abs(other.get(meta::bRes) - 77.f) < 0.01f, "replaced value read back by another instance");
    check(sameCurve(other.curve(meta::aCutoff), pts), "curve read back by another instance");
  }
  check(!proc.replacePreset(2), "factory programs cannot be overwritten");
  check(!proc.deletePreset(2), "factory programs cannot be deleted");

  // a preset carries its Scala scale
  const juce::String scl = "! test.scl\nPentatonic test\n5\n!\n9/8\n5/4\n3/2\n5/3\n2/1\n";
  proc.setScala(scl, {});
  proc.set(meta::tuning, float(meta::kTunScala));
  const int sIdx = proc.savePreset("Scala Test");
  proc.setScala({}, {});
  proc.initSound();
  proc.loadProgram(sIdx);
  check(proc.scalaText() == scl && std::lround(proc.get(meta::tuning)) == meta::kTunScala,
        "a preset brings its Scala scale back");
  check(proc.tuningInfo().ok && proc.tuningInfo().degrees == 5, "the Scala scale is built (5 notes)");
  proc.loadProgram(idx);

  // DAW state: parameters + curves + preset name
  juce::MemoryBlock state;
  proc.getStateInformation(state);
  {
    MetaProcessor restored;
    restored.setStateInformation(state.getData(), int(state.getSize()));
    check(sameCurve(restored.curve(meta::aCutoff), pts), "DAW state restores the drawn curve");
    check(restored.getCurrentProgram() == restored.presets.indexOf("My Drone"), "DAW state restores the preset");
    check(std::abs(restored.get(meta::bRes) - 77.f) < 0.01f, "DAW state restores the faders");
  }

  dir.deleteRecursively();
  std::printf("\n%s (%d failure%s)\n", failures ? "FAILED" : "ALL OK", failures, failures == 1 ? "" : "s");
  return failures;
}
