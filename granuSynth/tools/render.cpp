// Offline renderer: plays every factory program on a sample of the database
// (a chord, then a melody with mod wheel / MPE expression) and writes WAV
// files, with level / NaN / CPU checks.
//   granu_render <outdir> [sample file] [seconds]
#include <chrono>
#include <cmath>
#include <cstdio>

#include <juce_gui_basics/juce_gui_basics.h>

#include "SampleLibrary.h"
#include "dsp/Engine.h"
#include "dsp/Presets.h"

using namespace granu;

int main(int argc, char** argv)
{
  juce::ScopedJuceInitialiser_GUI gui;
  const juce::File out(juce::File::getCurrentWorkingDirectory().getChildFile(argc > 1 ? argv[1] : "renders"));
  out.createDirectory();
  juce::File sampleFile = argc > 2 ? juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]) : juce::File();
  const float seconds = argc > 3 ? float(std::atof(argv[3])) : 10.f;
  if (!sampleFile.existsAsFile())
    for (const auto& e : juce::RangedDirectoryIterator(juce::File(GRANU_DEFAULT_SAMPLE_DIR), false, "*.aif"))
      if (e.getFile().getSize() > 2000000)
      {
        sampleFile = e.getFile();
        break;
      }
  juce::String err;
  auto s = SampleLibrary::load(sampleFile, err);
  if (s == nullptr)
  {
    std::printf("cannot load %s: %s\n", sampleFile.getFullPathName().toRawUTF8(), err.toRawUTF8());
    return 1;
  }
  std::printf("sample: %s (%.2f s, %d ch, %.0f Hz)\n", s->name.c_str(), s->seconds(), s->channels, s->sampleRate);

  int failures = 0;
  const int sr = 48000;
  for (const auto& pr : factoryPresets())
  {
    auto eng = std::make_unique<Engine>();
    for (auto& [id, v] : pr.values) eng->setParam(id, v);
    eng->prepare(sr);
    eng->setSample(s.get());
    const int total = int(seconds * float(sr));
    juce::AudioBuffer<double> buf(2, total); // engine output (64 bit)
    const int chunk = 256;
    const auto t0 = std::chrono::steady_clock::now();
    const int chord[3] = {48, 55, 63};
    for (int pos = 0; pos < total; pos += chunk)
    {
      const float t = float(pos) / float(sr);
      const int step = int(t * 4.f);
      if (pos == 0)
        for (int i = 0; i < 3; ++i) eng->noteOn(1 + i, chord[i], 0.8f);
      // expression: mod wheel ramp, pressure / timbre on the chord channels
      eng->controller(0, 1, 0.5f + 0.5f * std::sin(t * 0.7f));
      for (int i = 0; i < 3; ++i)
      {
        eng->channelPressure(1 + i, 0.5f + 0.5f * std::sin(t * 1.3f + float(i)));
        eng->controller(1 + i, 74, 0.5f + 0.5f * std::sin(t * 0.9f + 2.f * float(i)));
      }
      if (std::abs(t - seconds * 0.55f) < 0.003f)
        for (int i = 0; i < 3; ++i) eng->noteOff(1 + i, chord[i]);
      (void)step;
      const int len = std::min(chunk, total - pos);
      eng->process(buf.getWritePointer(0, pos), buf.getWritePointer(1, pos), len);
    }
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    float peak = 0.f;
    double sum = 0.0;
    bool finite = true;
    for (int c = 0; c < 2; ++c)
      for (int i = 0; i < total; ++i)
      {
        const float v = float(buf.getSample(c, i));
        finite = finite && std::isfinite(v);
        peak = std::max(peak, std::abs(v));
        sum += double(v) * v;
      }
    const double rmsDb = 10.0 * std::log10(sum / (2.0 * total) + 1e-20);
    const bool ok = finite && peak > 0.01f && peak <= 1.f;
    failures += ok ? 0 : 1;
    std::printf("%-16s peak %6.3f  rms %6.1f dB  cpu %5.1f %%  %s\n", pr.name.c_str(), peak, rmsDb,
                secs / seconds * 100.0, ok ? "ok" : "FAIL");
    juce::WavAudioFormat wav;
    auto file = out.getChildFile(juce::File::createLegalFileName(pr.name) + ".wav");
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> os(file.createOutputStream());
    if (auto w = wav.createWriterFor(os, juce::AudioFormatWriterOptions().withSampleRate(sr).withNumChannels(2).withBitsPerSample(24)))
      {
      juce::AudioBuffer<float> out32;
      out32.makeCopyOf(buf);
      w->writeFromAudioSampleBuffer(out32, 0, total);
    }
  }
  std::printf("\n%s\n", failures ? "FAILED" : "ALL OK");
  return failures;
}
