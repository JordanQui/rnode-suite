// CloudFX processor self test (JUCE, no host): parameters, factory programs,
// state round trip, FREEZE kept out of presets, MIDI note = TRIGGER,
// reported latency, bypass delayed by the latency, mono layouts, editor.
//   cld_selftest
#include <cmath>
#include <cstdio>

#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "dsp/FactoryPresets.h"

static int failures = 0;
#define CHECK(cond, ...)                   \
  do                                       \
  {                                        \
    if (!(cond))                           \
    {                                      \
      std::printf("  FAIL: " __VA_ARGS__); \
      std::printf("\n");                   \
      ++failures;                          \
    }                                      \
  } while (0)

static void fill(juce::AudioBuffer<float>& b, double& t, double sr)
{
  for (int i = 0; i < b.getNumSamples(); ++i)
  {
    const double tn = std::fmod(t, 0.375);
    const float s = float(0.4 * std::exp(-tn * 6.0) * std::sin(2.0 * M_PI * 330.0 * t));
    for (int c = 0; c < b.getNumChannels(); ++c) b.setSample(c, i, s);
    t += 1.0 / sr;
  }
}

static float nativeValue(CloudProcessor& p, int id)
{
  const auto& d = cld::paramDefs()[size_t(id)];
  auto* prm = p.apvts.getParameter(d.id);
  const float v = prm->convertFrom0to1(prm->getValue());
  return d.isChoice() ? d.min + v : v;
}

static void setNative(CloudProcessor& p, int id, float v)
{
  const auto& d = cld::paramDefs()[size_t(id)];
  auto* prm = p.apvts.getParameter(d.id);
  prm->setValueNotifyingHost(prm->convertTo0to1(d.isChoice() ? v - d.min : v));
}

int main()
{
  juce::ScopedJuceInitialiser_GUI gui;
  std::printf("CloudFX processor self test\n");

  CloudProcessor p;
  p.setPlayConfigDetails(2, 2, 48000.0, 256);
  p.prepareToPlay(48000.0, 256);

  // --- parameters / programs ----------------------------------------------
  std::printf("  %d parameters, %d presets, latency %d samples\n", p.getParameters().size(), p.presets.size(),
              p.getLatencySamples());
  CHECK(p.getParameters().size() == cld::kNumParams, "parameter count");
  CHECK(p.presets.size() == int(cld::factoryPresets().size()) || p.presets.size() > int(cld::factoryPresets().size()),
        "factory presets missing");
  CHECK(p.getLatencySamples() == 120, "latency at 48 kHz: %d", p.getLatencySamples());

  // every program loads and plays finite audio
  juce::AudioBuffer<float> buf(2, 256);
  double t = 0.0;
  bool finite = true;
  for (int k = 0; k < int(cld::factoryPresets().size()); ++k)
  {
    p.setCurrentProgram(k);
    CHECK(p.getCurrentProgram() == k, "program %d not selected", k);
    for (int b = 0; b < 60; ++b)
    {
      fill(buf, t, 48000.0);
      juce::MidiBuffer midi;
      p.processBlock(buf, midi);
      for (int c = 0; c < 2; ++c)
        for (int i = 0; i < 256; ++i)
          if (!std::isfinite(buf.getSample(c, i))) finite = false;
    }
  }
  CHECK(finite, "non finite output in a program");
  p.setCurrentProgram(3);
  CHECK(std::abs(nativeValue(p, cld::pitch) - 12.f) < 0.01f, "Octave Shimmer pitch not recalled");

  // FREEZE: neither recalled nor stored
  setNative(p, cld::freeze, 1.f);
  p.setCurrentProgram(1);
  CHECK(nativeValue(p, cld::freeze) > 0.5f, "a program changed FREEZE");
  CHECK(!p.isPresetModified(), "FREEZE counts as a modification");
  setNative(p, cld::freeze, 0.f);

  // state round trip
  setNative(p, cld::mode, float(cld::kSpectral));
  setNative(p, cld::texture, 77.f);
  juce::MemoryBlock state;
  p.getStateInformation(state);
  CloudProcessor q;
  q.setStateInformation(state.getData(), int(state.getSize()));
  CHECK(int(std::lround(nativeValue(q, cld::mode))) == cld::kSpectral, "mode not restored");
  CHECK(std::abs(nativeValue(q, cld::texture) - 77.f) < 0.02f, "texture not restored");
  CHECK(q.getCurrentProgram() == 1, "program not restored (%d)", q.getCurrentProgram());

  // MIDI note on = TRIGGER
  {
    const int before = p.live().triggers.load();
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.8f), 100);
    fill(buf, t, 48000.0);
    p.processBlock(buf, midi);
    juce::MidiBuffer off;
    off.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
    fill(buf, t, 48000.0);
    p.processBlock(buf, off);
    CHECK(p.live().triggers.load() == before + 1, "a note on did not trigger");
  }

  // bypass: the input delayed by the latency
  {
    CloudProcessor b;
    b.setPlayConfigDetails(2, 2, 44100.0, 512);
    b.prepareToPlay(44100.0, 512);
    const int lat = b.getLatencySamples();
    juce::AudioBuffer<float> x(2, 512);
    x.clear();
    x.setSample(0, 10, 1.f);
    x.setSample(1, 10, 0.5f);
    juce::MidiBuffer midi;
    b.processBlockBypassed(x, midi);
    CHECK(lat == 110, "latency at 44.1 kHz: %d", lat);
    CHECK(x.getSample(0, 10 + lat) == 1.f && x.getSample(1, 10 + lat) == 0.5f, "bypass not delayed by the latency");
  }

  // mono in -> stereo out, mono -> mono
  {
    CloudProcessor m;
    juce::AudioProcessor::BusesLayout l;
    l.inputBuses.add(juce::AudioChannelSet::mono());
    l.outputBuses.add(juce::AudioChannelSet::stereo());
    CHECK(m.setBusesLayout(l), "mono -> stereo refused");
    m.prepareToPlay(48000.0, 256);
    juce::AudioBuffer<float> x(2, 256);
    double tt = 0.0;
    bool ok = true;
    for (int b = 0; b < 200; ++b)
    {
      fill(x, tt, 48000.0);
      x.clear(1, 0, 256); // what a host may leave in the second channel
      juce::MidiBuffer midi;
      m.processBlock(x, midi);
      for (int i = 0; i < 256; ++i) ok = ok && std::isfinite(x.getSample(0, i)) && std::isfinite(x.getSample(1, i));
    }
    CHECK(ok, "mono -> stereo output not finite");
    juce::AudioProcessor::BusesLayout l2;
    l2.inputBuses.add(juce::AudioChannelSet::mono());
    l2.outputBuses.add(juce::AudioChannelSet::mono());
    CloudProcessor mm;
    CHECK(mm.setBusesLayout(l2), "mono -> mono refused");
    mm.prepareToPlay(48000.0, 256);
    juce::AudioBuffer<float> y(1, 256);
    fill(y, tt, 48000.0);
    juce::MidiBuffer midi;
    mm.processBlock(y, midi);
  }

  // editor builds and paints
  {
    std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
    ed->setSize(CloudEditor::kW, CloudEditor::kH);
    dynamic_cast<CloudEditor*>(ed.get())->refreshNow();
    auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
    CHECK(img.isValid(), "editor snapshot");
  }

  std::printf("%s (%d failure%s)\n", failures ? "FAILED" : "ALL PASSED", failures, failures == 1 ? "" : "s");
  return failures ? 1 : 0;
}
