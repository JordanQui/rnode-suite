// Processor self test: the default sound against the reference recording,
// MIDI (triggers, velocity, choke, program change), every setting at its ends
// and at several rates, presets, state, projects of the MDM1 version.
//   clp_selftest [clapmeter.aiff]
#include <cmath>
#include <cstdio>
#include <vector>

#include "PluginProcessor.h"
#include "dsp/FactoryPresets.h"

static int failures = 0;
static void check(bool ok, const juce::String& what)
{
  std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.toRawUTF8());
  if (!ok) ++failures;
}

static void set(ClapProcessor& p, int id, float v)
{
  auto* prm = p.apvts.getParameter(clp::paramDefs()[size_t(id)].id);
  prm->setValueNotifyingHost(prm->convertTo0to1(v));
}
static float get(ClapProcessor& p, int id)
{
  auto* prm = p.apvts.getParameter(clp::paramDefs()[size_t(id)].id);
  return prm->convertFrom0to1(prm->getValue());
}

using Events = std::vector<std::pair<int, juce::MidiMessage>>;
static juce::MidiMessage key(float v = 1.f, int n = 60) { return juce::MidiMessage::noteOn(1, n, v); }

static std::vector<float> play(ClapProcessor& p, double sr, int n, const Events& ev, int block = 256)
{
  p.prepareToPlay(sr, block);
  std::vector<float> out;
  juce::AudioBuffer<float> b(2, block);
  for (int pos = 0; pos < n; pos += block)
  {
    juce::MidiBuffer m;
    for (const auto& [t, e] : ev)
      if (t >= pos && t < pos + block) m.addEvent(e, t - pos);
    p.processBlock(b, m);
    out.insert(out.end(), b.getReadPointer(0), b.getReadPointer(0) + block);
  }
  return out;
}

static float peak(const std::vector<float>& x)
{
  float a = 0.f;
  for (float v : x) a = std::isfinite(v) ? std::max(a, std::abs(v)) : 99.f;
  return a;
}
static double diffDb(const std::vector<float>& a, const std::vector<float>& b, size_t n, size_t offA = 0, float gainB = 1.f)
{
  double d = 0., r = 0.;
  for (size_t i = 0; i < n; ++i)
  {
    const double x = double(a[i + offA]), y = double(b[i]) * double(gainB);
    d += (x - y) * (x - y);
    r += y * y;
  }
  return 10. * std::log10(d / r + 1e-30);
}

int main(int argc, char** argv)
{
  juce::ScopedJuceInitialiser_GUI gui;
  const int n = 16384;
  ClapProcessor p;
  const auto base = play(p, 44100., n, {{0, key()}});

  if (argc > 1)
  {
    juce::AudioFormatManager f;
    f.registerBasicFormats();
    const auto file = juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]);
    std::unique_ptr<juce::AudioFormatReader> rd(f.createReaderFor(file));
    check(rd != nullptr, "reference file read");
    if (rd != nullptr)
    {
      juce::AudioBuffer<float> b(2, int(rd->lengthInSamples));
      rd->read(&b, 0, b.getNumSamples(), 0, true, true);
      std::vector<float> ref;
      for (int i = 0; i < b.getNumSamples(); ++i) ref.push_back(0.5f * (b.getSample(0, i) + b.getSample(1, i)));
      const double d = diffDb(base, ref, ref.size());
      check(d < -90., "default sound = the recording, difference " + juce::String(d, 1) + " dB");
    }
  }

  // MIDI
  const auto off = play(p, 44100., n, {{1000, key(1.f, 36)}, {1000, juce::MidiMessage::noteOff(1, 36)}}, 64);
  check(diffDb(off, base, 8000, 1000) < -120., "any key, zero length note, other block size: same clap, on time");
  check(diffDb(play(p, 44100., n, {{0, key(0.5f)}}), base, 8000, 0, 64.f / 127.f) < -80.
            || diffDb(play(p, 44100., n, {{0, key(0.5f)}}), base, 8000, 0, 0.5f) < -80., "velocity = level");
  const auto two = play(p, 44100., n, {{0, key()}, {3000, key()}});
  check(diffDb(two, base, 8000, 3100) > -400. && peak(two) < 1.05f, "a new hit chokes the previous one (no piling up)");
  {
    std::vector<float> shifted(base.begin() + 100, base.end());
    check(diffDb(two, shifted, 7000, 3100) < -100., "2 ms after a retrigger only the new hit is heard");
  }
  set(p, clp::variation, 40.f);
  const auto v1 = play(p, 44100., 2 * n, {{0, key()}, {n, key()}});
  check(diffDb(v1, std::vector<float>(v1.begin() + n, v1.end()), 7000) > -10., "Variation: two hits differ");
  set(p, clp::variation, 0.f);
  check(diffDb(play(p, 44100., n, {{0, key()}}), base, 8000) < -120., "back to 0: the reference again");

  // every setting at its ends, with and without Variation, at 5 rates
  for (double sr : {22050., 44100., 48000., 96000., 192000.})
  {
    float worst = 0.f, least = 9.f;
    for (int id = 0; id < clp::kNumParams; ++id)
      for (float pos : {0.f, 1.f})
        for (float var : {0.f, 100.f})
        {
          for (const auto& d : clp::paramDefs()) p.apvts.getParameter(d.id)->setValueNotifyingHost(p.apvts.getParameter(d.id)->getDefaultValue());
          set(p, clp::variation, var);
          if (id != clp::variation) set(p, id, clp::fromPos(clp::paramDefs()[size_t(id)], pos));
          const float pk = peak(play(p, sr, int(sr * 1.2), {{0, key()}, {int(sr * 0.02), key()}}));
          worst = std::max(worst, pk);
          if (id != clp::level) least = std::min(least, pk);
        }
    check(worst < 1.26f && least > 0.3f, juce::String(sr, 0) + " Hz, settings at their ends: peaks " + juce::String(least, 2)
                                             + " .. " + juce::String(worst, 2));
  }
  p.loadPreset(0);

  // programs, state
  for (int i = 0; i < int(clp::factoryPresets().size()); ++i)
  {
    p.loadPreset(i);
    const float pk = peak(play(p, 48000., 48000, {{0, key()}}));
    check(pk > 0.3f && pk < 1.26f && !p.isPresetModified(), "preset " + p.getProgramName(i) + ", peak " + juce::String(pk, 2));
  }
  play(p, 48000., 512, {{0, juce::MidiMessage::programChange(1, 4)}});
  check(p.getCurrentProgram() == 4 && std::abs(get(p, clp::decay) - 260.f) < 0.5f, "MIDI program change");
  juce::MemoryBlock st;
  set(p, clp::tone, 3.5f);
  p.getStateInformation(st);
  ClapProcessor q;
  q.setStateInformation(st.getData(), int(st.getSize()));
  check(std::abs(get(q, clp::tone) - 3.5f) < 0.02f && std::abs(get(q, clp::decay) - 260.f) < 0.5f && q.getCurrentProgram() == 4,
        "state saved and restored");
  {
    const auto xml = juce::parseXML("<CLAP presetName=\"Init\"><PARAM id=\"engine\" value=\"5\"/><PARAM id=\"p1\" value=\"0.2\"/>"
                                    "<PARAM id=\"output\" value=\"6.5\"/></CLAP>");
    juce::MemoryBlock old;
    juce::AudioProcessor::copyXmlToBinary(*xml, old);
    q.setStateInformation(old.getData(), int(old.getSize()));
    check(diffDb(play(q, 44100., n, {{0, key()}}), base, 8000) < -100., "project of the MDM1 version: opens on the reference");
  }
  juce::TemporaryFile tmp(PresetManager::kExtension);
  ClapPreset back;
  auto vals = clp::factoryValues(clp::factoryPresets()[3]);
  check(PresetManager::write(tmp.getFile(), "Test", vals) && PresetManager::read(tmp.getFile(), back) && back.name == "Test"
            && std::abs(back.values[clp::spacing] - 175.f) < 0.01f, "preset file written and read");

  std::printf("%s (%d failures)\n", failures ? "FAILED" : "ALL OK", failures);
  return failures;
}
