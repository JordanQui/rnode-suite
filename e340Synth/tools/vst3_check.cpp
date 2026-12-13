// Loads a built E340.vst3 through JUCE's VST3 hosting layer, the way a DAW
// does, and checks: instantiation, bus layout, parameters, rendering at 44.1 /
// 48 / 96 kHz with several block sizes (including 1 and odd sizes), finite
// output, silence after release, state save / restore, editor creation,
// random parameter automation while playing, and release / re-prepare.
//
//   e340_vst3_check [path/to/E340.vst3 [editor-snapshot.png]]
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <cmath>
#include <iostream>

static int fails = 0;
static void expect(bool ok, const juce::String& what)
{
  std::cout << (ok ? "[PASS] " : "[FAIL] ") << what << "\n";
  if (!ok) ++fails;
}

struct RenderStats
{
  double energy = 0.0, peak = 0.0;
  bool finite = true;
};

static RenderStats render(juce::AudioPluginInstance& p, double sr, int block, double seconds, juce::MidiBuffer first)
{
  RenderStats s;
  juce::AudioBuffer<float> buf(p.getTotalNumOutputChannels(), block);
  const int n = int(seconds * sr / block);
  for (int b = 0; b < n; ++b)
  {
    buf.clear();
    juce::MidiBuffer m;
    if (b == 0) m = first;
    p.processBlock(buf, m);
    for (int c = 0; c < buf.getNumChannels(); ++c)
      for (int i = 0; i < block; ++i)
      {
        const double v = buf.getSample(c, i);
        if (!std::isfinite(v)) s.finite = false;
        s.energy += v * v;
        s.peak = std::max(s.peak, std::abs(v));
      }
  }
  return s;
}

int main(int argc, char** argv)
{
  juce::ScopedJuceInitialiser_GUI gui;
  const juce::String path = argc > 1 ? juce::String(argv[1])
                                     : juce::File::getSpecialLocation(juce::File::userHomeDirectory)
                                           .getChildFile("Library/Audio/Plug-Ins/VST3/E340.vst3")
                                           .getFullPathName();
  juce::VST3PluginFormat fmt;
  juce::OwnedArray<juce::PluginDescription> found;
  fmt.findAllTypesForFile(found, path);
  expect(found.size() == 1, "plug-in scanned: " + path);
  if (found.isEmpty()) return 1;
  const auto& d = *found[0];
  expect(d.isInstrument && d.name == "E340" && d.manufacturerName == "RNODE",
         "description: " + d.name + " / " + d.manufacturerName + (d.isInstrument ? " (instrument)" : " (not instrument)"));

  juce::String err;
  auto p = fmt.createInstanceFromDescription(d, 48000.0, 512, err);
  expect(p != nullptr, "instantiation " + err);
  if (!p) return 1;
  expect(p->getTotalNumInputChannels() == 0 && p->getTotalNumOutputChannels() == 2, "stereo output, no audio input");
  expect(p->acceptsMidi(), "accepts MIDI");
  const auto& params = p->getParameters();
  expect(params.size() > 20, "parameters exposed: " + juce::String(params.size()));
  std::cout << "latency " << p->getLatencySamples() << " samples, tail " << p->getTailLengthSeconds() << " s\n";

  juce::MemoryBlock initialState;
  p->getStateInformation(initialState);

  // rendering at several rates / block sizes
  for (double sr : {44100.0, 48000.0, 96000.0})
    for (int block : {1, 64, 333, 512, 2048})
    {
      if (block == 1 && sr > 48000.0) continue;
      p->releaseResources();
      p->setRateAndBufferSizeDetails(sr, block);
      p->prepareToPlay(sr, block);
      juce::MidiBuffer on;
      on.addEvent(juce::MidiMessage::noteOn(1, 48, 0.9f), 0);
      const auto s = render(*p, sr, block, 0.5, on);
      juce::MidiBuffer off;
      off.addEvent(juce::MidiMessage::allNotesOff(1), 0);
      const auto t = render(*p, sr, block, block == 1 ? 3.0 : 6.0, off);
      // last half second after release: the closed VCA (-96 dB) and the noise of the output stage
      const auto u = render(*p, sr, block, 0.5, {});
      expect(s.finite && t.finite && s.energy > 1e-6 && s.peak <= 1.0 && u.peak < 1e-3,
             juce::String::formatted("%.1f kHz, block %d: peak %.3f, after release %.2e", sr / 1000.0, block, s.peak, u.peak));
    }

  // state round trip into a second instance
  {
    p->prepareToPlay(48000.0, 512);
    juce::Random rnd(1234);
    for (auto* prm : params)
      if (prm->isAutomatable()) prm->setValueNotifyingHost(rnd.nextFloat());
    juce::MemoryBlock st;
    p->getStateInformation(st);
    auto q = fmt.createInstanceFromDescription(d, 48000.0, 512, err);
    if (!q) { expect(false, err); return 1; }
    q->setStateInformation(st.getData(), int(st.getSize()));
    int diff = 0;
    for (int i = 0; i < params.size(); ++i)
      {
        // compare what the user sees: the value as text (choices and stepped
        // ranges snap the raw value the host sent)
        auto* r = q->getParameters()[i];
        const auto ta = params[i]->getText(params[i]->getValue(), 64), tb = r->getText(r->getValue(), 64);
        if (ta != tb && ++diff <= 12) std::cout << "  differs: " << params[i]->getName(40) << " " << ta << " -> " << tb << "\n";
      }
    expect(st.getSize() > 0 && diff == 0, "state save / restore: " + juce::String(int(st.getSize())) + " bytes, " + juce::String(diff) + " differences");
    q->prepareToPlay(48000.0, 512);
    juce::MidiBuffer on;
    on.addEvent(juce::MidiMessage::noteOn(1, 60, 0.8f), 0);
    const auto s = render(*q, 48000.0, 512, 1.0, on);
    expect(s.finite && s.peak <= 1.0, juce::String::formatted("random patch renders finite output (peak %.3f)", s.peak));
  }

  // Automate audible cloud controls on a sounding patch.
  {
    p->prepareToPlay(48000.0, 256);
    p->setStateInformation(initialState.getData(), int(initialState.getSize()));
    juce::Array<juce::AudioProcessorParameter*> cloudControls;
    for (auto* prm : params)
      if (juce::StringArray{"Spread", "Chaos", "Chaos BW", "Fold"}.contains(prm->getName(64)))
        cloudControls.add(prm);
    if (cloudControls.size() != 4) { expect(false, "cloud automation parameters"); return 1; }
    juce::Random rnd(99);
    juce::AudioBuffer<float> buf(2, 256);
    bool finite = true;
    double peak = 0.0;
    for (int b = 0; b < 400; ++b)
    {
      juce::MidiBuffer m;
      if (b % 20 == 0) m.addEvent(juce::MidiMessage::noteOn(1, 36 + rnd.nextInt(48), 0.2f + 0.8f * rnd.nextFloat()), rnd.nextInt(256));
      if (b % 20 == 10) m.addEvent(juce::MidiMessage::allNotesOff(1), 0);
      auto* prm = cloudControls[rnd.nextInt(cloudControls.size())];
      prm->setValueNotifyingHost(rnd.nextFloat());
      buf.clear();
      p->processBlock(buf, m);
      for (int c = 0; c < 2; ++c)
        for (int i = 0; i < 256; ++i)
        {
          finite = finite && std::isfinite(buf.getSample(c, i));
          peak = std::max(peak, double(std::abs(buf.getSample(c, i))));
        }
    }
    expect(finite && peak > 1e-4 && peak <= 1., juce::String::formatted("random automation while playing: finite output (peak %.3f)", peak));
  }

  // editor
  {
    std::unique_ptr<juce::AudioProcessorEditor> ed(p->createEditorIfNeeded());
    expect(ed != nullptr && ed->getWidth() > 200 && ed->getHeight() > 200,
           ed ? juce::String::formatted("editor %d x %d", ed->getWidth(), ed->getHeight()) : juce::String("no editor"));
    if (ed)
    {
      // the window must scale with a fixed aspect ratio (RNODE editors)
      ed->setSize(992, 733);
      expect(ed->isResizable() && ed->getWidth() == 992 && ed->getHeight() == 733, "editor resizes to 80 %");
      if (argc > 2)
      {
        juce::PNGImageFormat png;
        juce::File out(argv[2]);
        out.deleteFile();
        juce::FileOutputStream os(out);
        png.writeImageToStream(ed->createComponentSnapshot(ed->getLocalBounds()), os);
      }
      p->editorBeingDeleted(ed.get());
    }
  }
  p->releaseResources();
  p.reset();
  std::cout << (fails == 0 ? "VST3 host check: all passed\n" : "VST3 host check: FAILURES\n");
  return fails == 0 ? 0 : 1;
}
