// Offline renderer: plays every factory program (a chord, mod wheel and MPE
// expression) and writes WAV files, with level / NaN / CPU checks.
//   ppg_render <outdir> [seconds]
#include <chrono>
#include <cmath>
#include <cstdio>

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "dsp/Engine.h"
#include "dsp/Presets.h"

using namespace ppg;

int main(int argc, char** argv)
{
  juce::ScopedJuceInitialiser_GUI gui;
  const juce::File out(juce::File::getCurrentWorkingDirectory().getChildFile(argc > 1 ? argv[1] : "renders"));
  out.createDirectory();
  const double seconds = argc > 2 ? double(std::atof(argv[2])) : 6.;

  int failures = 0;
  const int sr = 48000;
  for (const auto& pr : factoryPresets())
  {
    auto eng = std::make_unique<Engine>();
    for (auto& [id, v] : pr.values) eng->setParam(id, v);
    auto bank = buildBank(factoryTable(int(std::lround(eng->getParam(wavetable)))));
    eng->prepare(sr);
    eng->setWaveBank(bank.get());
    const int total = int(seconds * double(sr));
    juce::AudioBuffer<double> buf(2, total);
    const int chunk = 256;
    const bool mono = std::lround(eng->getParam(playMode)) == kPlayMono;
    const int chord[3] = {48, 55, 63};
    const int melody[6] = {48, 51, 55, 58, 60, 55};
    int melodyNote = -1;
    const auto t0 = std::chrono::steady_clock::now();
    for (int pos = 0; pos < total; pos += chunk)
    {
      const double t = double(pos) / double(sr);
      if (mono)
      {
        // a melody, one note every 0.5 s
        const int step = int(t * 2.);
        if (t < seconds * 0.7 && step < 64 && (melodyNote < 0 || melody[step % 6] != melodyNote || pos == 0))
        {
          if (melodyNote >= 0 && melody[step % 6] != melodyNote) eng->noteOff(1, melodyNote);
          if (melody[step % 6] != melodyNote)
          {
            melodyNote = melody[step % 6];
            eng->noteOn(1, melodyNote, 0.85);
          }
        }
        else if (t >= seconds * 0.7 && melodyNote >= 0)
        {
          eng->noteOff(1, melodyNote);
          melodyNote = -1;
        }
      }
      else
      {
        if (pos == 0)
          for (int i = 0; i < 3; ++i) eng->noteOn(1 + i, chord[i], 0.8);
        if (std::abs(t - seconds * 0.6) < 0.003)
          for (int i = 0; i < 3; ++i) eng->noteOff(1 + i, chord[i]);
      }
      // expression: mod wheel ramp, pressure / timbre on the chord channels
      eng->controller(0, 1, 0.5 + 0.5 * std::sin(t * 0.7));
      for (int i = 0; i < 3; ++i)
      {
        eng->channelPressure(1 + i, 0.5 + 0.5 * std::sin(t * 1.3 + double(i)));
        eng->controller(1 + i, 74, 0.5 + 0.5 * std::sin(t * 0.9 + 2. * double(i)));
      }
      const int len = std::min(chunk, total - pos);
      eng->process(buf.getWritePointer(0, pos), buf.getWritePointer(1, pos), len);
    }
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    double peak = 0.;
    double sum = 0.0;
    bool finite = true;
    for (int c = 0; c < 2; ++c)
      for (int i = 0; i < total; ++i)
      {
        const double v = buf.getSample(c, i);
        finite = finite && std::isfinite(v);
        peak = std::max(peak, std::abs(v));
        sum += double(v) * v;
      }
    const double rmsDb = 10.0 * std::log10(sum / (2.0 * total) + 1e-20);
    const bool ok = finite && peak > 0.05 && peak <= 1.;
    failures += ok ? 0 : 1;
    std::printf("%-16s peak %6.3f  rms %6.1f dB  cpu %5.1f %%  %s\n", pr.name.c_str(), peak, rmsDb,
                secs / seconds * 100.0, ok ? "ok" : "FAIL");
    juce::WavAudioFormat wav;
    auto file = out.getChildFile(juce::File::createLegalFileName(pr.name) + ".wav");
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> os(file.createOutputStream());
    if (auto w = wav.createWriterFor(os, juce::AudioFormatWriterOptions().withSampleRate(sr).withNumChannels(2).withBitsPerSample(24)))
      {
        juce::AudioBuffer<float> out32; // the .wav writer is 32 bit
        out32.makeCopyOf(buf);
        w->writeFromAudioSampleBuffer(out32, 0, total);
      }
  }
  std::printf("\n%s\n", failures ? "FAILED" : "ALL OK");
  return failures;
}
