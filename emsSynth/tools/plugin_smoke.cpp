// ems_smoke: the plug-in processor and editor without a host.
//   ems_smoke [editor-snapshot.png [page]]
// Checks: the factory bank is built in (64 presets), every factory preset
// renders a hit (finite, not silent, no clipping), the on-screen keyboard path,
// MIDI split inside a block, state save / restore, and writes a snapshot of
// the editor.
#include "PluginEditor.h"
#include "PluginProcessor.h"

#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>

using namespace juce;

static int fail(const String& what, int code)
{
  std::cerr << "FAIL: " << what << "\n";
  return code;
}

int main(int argc, char** argv)
{
  ScopedJuceInitialiser_GUI gui;
  EmsProcessor p;
  // EMS_DUMP=<preset index>: render one hit through the plug-in to dump.wav
  if (const char* dump = std::getenv("EMS_DUMP"))
  {
    p.setPlayConfigDetails(0, 2, 48000.0, 512);
    AudioBuffer<float> all(2, 48000 * 3), blk(2, 512);
    if (const char* pre = std::getenv("EMS_PRE"))   // play another preset first (state carry-over)
    {
      p.loadPreset(std::atoi(pre));
      p.prepareToPlay(48000.0, 512);
      MidiBuffer m;
      m.addEvent(MidiMessage::noteOn(1, 48, 0.8f), 10);
      for (int b = 0; b < 60; ++b) { p.processBlock(blk, m); m.clear(); }
    }
    p.loadPreset(std::atoi(dump));
    p.prepareToPlay(48000.0, 512);
    MidiBuffer midi;
    midi.addEvent(MidiMessage::noteOn(1, 48, 0.8f), 4800 % 512);
    for (int b = 0; b * 512 < all.getNumSamples(); ++b)
    {
      if (b != 4800 / 512) midi.clear();
      else { midi.clear(); midi.addEvent(MidiMessage::noteOn(1, 48, 0.8f), 4800 % 512); }
      p.processBlock(blk, midi);
      const int m = std::min(512, all.getNumSamples() - b * 512);
      for (int c = 0; c < 2; ++c) all.copyFrom(c, b * 512, blk, c, 0, m);
    }
    WavAudioFormat wav;
    auto f = File::getCurrentWorkingDirectory().getChildFile("dump.wav");
    f.deleteFile();
    std::unique_ptr<AudioFormatWriter> w(wav.createWriterFor(new FileOutputStream(f), 48000.0, 2, 32, {}, 0));
    w->writeFromAudioSampleBuffer(all, 0, all.getNumSamples());
    std::cout << "dump.wav: " << p.presets.nameOf(std::atoi(dump)) << " peak " << all.getMagnitude(0, all.getNumSamples()) << "\n";
    return 0;
  }
  if (p.presets.size() < 64) return fail("factory bank missing: " + String(p.presets.size()), 1);
  p.setPlayConfigDetails(0, 2, 48000.0, 512);
  p.prepareToPlay(48000.0, 512);
  AudioBuffer<float> buffer(2, 512);
  int silent = 0, worst = -1;
  float worstPeak = 0.f;
  for (int i = 0; i < 64; ++i)
  {
    p.loadPreset(i);
    p.prepareToPlay(48000.0, 512);
    MidiBuffer midi;
    midi.addEvent(MidiMessage::noteOn(1, 48, 0.8f), 100);
    midi.addEvent(MidiMessage::noteOff(1, 48), 400);    // inside the block
    double e = 0;
    float peak = 0;
    for (int b = 0; b < 60; ++b)
    {
      p.processBlock(buffer, midi);
      midi.clear();
      for (int c = 0; c < 2; ++c)
        for (int s = 0; s < 512; ++s)
        {
          const float v = buffer.getSample(c, s);
          if (!std::isfinite(v)) return fail(p.presets.nameOf(i) + " not finite", 2);
          e += double(v) * v;
          peak = std::max(peak, std::abs(v));
        }
    }
    if (std::getenv("EMS_TRACE")) std::cout << i << " " << p.presets.nameOf(i) << " peak " << peak << "\n";
    if (e < 1e-6) { ++silent; std::cerr << "silent: " << p.presets.nameOf(i) << "\n"; }
    if (peak > worstPeak) { worstPeak = peak; worst = i; }
  }
  std::cout << "64 factory presets rendered, loudest peak " << worstPeak << " (" << p.presets.nameOf(worst) << ")\n";
  if (silent > 0) return fail(String(silent) + " silent presets", 3);
  if (worstPeak > 1.f) return fail("clipping", 4);

  // analog profiles: the profile belongs to the instance (presets leave it),
  // and every factory preset stays finite on Vintage / Experimental instruments
  for (int prof : {1, 2})
    for (int seed : {3, 7})
    {
      p.state.getParameter("profile")->setValueNotifyingHost(p.state.getParameter("profile")->convertTo0to1(float(prof)));
      p.state.getParameter("seed")->setValueNotifyingHost(p.state.getParameter("seed")->convertTo0to1(float(seed)));
      float profPeak = 0.f;
      for (int i = 0; i < 64; ++i)
      {
        p.loadPreset(i);
        if (int(p.state.getRawParameterValue("profile")->load()) != prof || int(p.state.getRawParameterValue("seed")->load()) != seed)
          return fail("a preset changed the analog profile", 8);
        p.prepareToPlay(48000.0, 512);
        MidiBuffer midi;
        midi.addEvent(MidiMessage::noteOn(1, 48, 0.8f), 100);
        for (int b = 0; b < 40; ++b)
        {
          p.processBlock(buffer, midi);
          midi.clear();
          for (int c = 0; c < 2; ++c)
            for (int s = 0; s < 512; ++s)
            {
              const float v = buffer.getSample(c, s);
              if (!std::isfinite(v)) return fail(p.presets.nameOf(i) + " not finite on profile " + String(prof), 9);
              profPeak = std::max(profPeak, std::abs(v));
            }
        }
        if (p.isPresetModified()) return fail("profile counted as a preset change", 10);
      }
      std::cout << "profile " << prof << " seed " << seed << ": 64 presets finite, loudest peak " << profPeak << "\n";
    }
  p.state.getParameter("profile")->setValueNotifyingHost(0.f);

  // on-screen keyboard path
  p.loadPreset(37);
  p.prepareToPlay(48000.0, 512);
  p.keyboard.noteOn(1, 60, 0.8f);
  MidiBuffer none;
  double e = 0;
  for (int b = 0; b < 20; ++b)
  {
    p.processBlock(buffer, none);
    for (int s = 0; s < 512; ++s) e += std::abs(buffer.getSample(0, s));
  }
  p.keyboard.noteOff(1, 60, 0.f);
  if (e < 1e-3) return fail("keyboard note silent", 5);

  // state
  p.state.getParameter("fResp")->setValueNotifyingHost(0.37f);
  p.state.getParameter("pin05N")->setValueNotifyingHost(1.f);
  MemoryBlock st;
  p.getStateInformation(st);
  EmsProcessor q;
  q.setStateInformation(st.getData(), int(st.getSize()));
  for (const char* id : {"fResp", "pin05N", "eDecay", "mw1Dest"})
    if (q.state.getRawParameterValue(id)->load() != p.state.getRawParameterValue(id)->load())
      return fail(String("state lost ") + id, 6);
  if (q.getCurrentProgram() != p.getCurrentProgram()) return fail("program lost", 7);
  std::cout << "keyboard, MIDI in block, state: ok\n";

  // extended matrix (docs/05): state slots, knob pins, INIT, modified flag
  {
    p.loadPreset(0);
    if (p.isPresetModified()) return fail("preset modified right after loading", 11);
    p.setPin(20, 13, ems::kPinKnob);          // noise 2 -> filter 2 in
    p.setPinAmount(20, 13, -0.75f);
    p.setPin(2, 5, ems::kPinKnob);            // AKS block: osc 1 -> filter in, as a knob pin
    p.setPinAmount(2, 5, 0.25f);
    if (!p.isPresetModified()) return fail("extended pin not seen as a change", 12);
    MemoryBlock s2;
    p.getStateInformation(s2);
    EmsProcessor q2;
    q2.setStateInformation(s2.getData(), int(s2.getSize()));
    if (q2.getPin(20, 13) != ems::kPinKnob || std::abs(q2.getPinAmount(20, 13) + 0.75f) > 1e-6f ||
        q2.getPin(2, 5) != ems::kPinKnob || std::abs(q2.getPinAmount(2, 5) - 0.25f) > 1e-6f)
      return fail("extended pin state lost", 13);
    p.loadValues(PresetManager::defaults());
    if (p.getPin(20, 13) != 0 || p.getPin(2, 5) != 0) return fail("INIT kept pins", 14);
    // a knob pin carries the source: osc 4 sine to both outputs
    for (const char* id : {"o4Sine", "out1Level", "out2Level"})
      p.state.getParameter(id)->setValueNotifyingHost(0.7f);
    p.state.getParameter("trigMode")->setValueNotifyingHost(0.f);
    double en[2] = {};
    for (int k = 0; k < 2; ++k)
    {
      p.setPin(16, 0, ems::kPinKnob);
      p.setPin(16, 1, ems::kPinKnob);
      p.setPinAmount(16, 0, k ? 1.f : 0.f);
      p.setPinAmount(16, 1, k ? 1.f : 0.f);
      p.prepareToPlay(48000.0, 512);
      for (int b = 0; b < 40; ++b)
      {
        p.processBlock(buffer, none);
        if (b >= 20)
          for (int s = 0; s < 512; ++s) en[k] += std::abs(buffer.getSample(0, s));
      }
    }
    if (!(en[1] > 100.0 * (en[0] + 1e-9))) return fail("knob pin amount has no effect", 15);
    std::cout << "extended matrix, knob pins, state slots: ok\n";
  }

  if (argc > 1)
  {
    std::unique_ptr<AudioProcessorEditor> ed(p.createEditor());
    ed->setSize(1280, 800);
    if (argc > 2)
    {
      // the tabs live inside the scaled content component: search the whole tree
      std::function<Component*(Component&)> find = [&](Component& c) -> Component* {
        if (c.getComponentID() == "tab" + String(argv[2])) return &c;
        for (auto* ch : c.getChildren())
          if (auto* r = find(*ch)) return r;
        return nullptr;
      };
      if (auto* b = dynamic_cast<Button*>(find(*ed))) b->triggerClick();
    }
    MessageManager::getInstance()->runDispatchLoopUntil(200);
    const auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.f);
    FileOutputStream out{File::getCurrentWorkingDirectory().getChildFile(argv[1])};
    out.setPosition(0);
    out.truncate();
    PNGImageFormat().writeImageToStream(img, out);
    std::cout << "editor snapshot " << argv[1] << "\n";
  }
  return 0;
}
