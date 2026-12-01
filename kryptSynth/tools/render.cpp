// Offline renderer: every factory kit played by MIDI notes (a fixed groove of
// 1/16 notes over the 16 pads, varied velocities) on the kit the processor
// builds from the database -> one WAV per kit, peak / rms levels and CPU.
//   krypt_render <out folder> [seconds] [first kit] [last kit]
#include <chrono>
#include <cmath>
#include <cstdio>

#include "PluginProcessor.h"
#include "dsp/Presets.h"

int main(int argc, char** argv)
{
  juce::ScopedJuceInitialiser_GUI gui;
  const juce::File outDir = juce::File::getCurrentWorkingDirectory().getChildFile(argc > 1 ? argv[1] : "renders");
  const double seconds = argc > 2 ? juce::String(argv[2]).getDoubleValue() : 8.0;
  outDir.createDirectory();
  const double sr = 48000.0;
  const int block = 512;

  KryptProcessor proc;
  for (int i = 0; i < 400; ++i)
  {
    juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    if (!proc.library.isScanning() && !proc.anyLoading() && proc.padSample(15) != nullptr) break;
  }
  for (int p = 0; p < krypt::kNumPads; ++p)
    std::printf("pad %2d  %s\n", p + 1, proc.padFile(p).getFileName().toRawUTF8());
  proc.setPlayConfigDetails(0, 2, sr, block);
  proc.prepareToPlay(sr, block);

  const auto& kits = krypt::factoryKits();
  const size_t firstKit = argc > 3 ? size_t(juce::String(argv[3]).getIntValue()) : 0;
  const size_t lastKit = argc > 4 ? size_t(juce::String(argv[4]).getIntValue()) : kits.size() - 1;
  for (size_t k = firstKit; k <= lastKit && k < kits.size(); ++k)
  {
    proc.loadProgram(int(k));
    juce::MessageManager::getInstance()->runDispatchLoopUntil(30);
    juce::AudioBuffer<float> all(2, int(seconds * sr));
    juce::AudioBuffer<float> buf(2, block);
    const int stepLen = int(sr * 0.125); // 1/16 at 120 BPM
    auto hits = [](int step, std::vector<std::pair<int, float>>& out) {
      out.clear();
      const int s = step % 16;
      if (s % 4 == 0) out.emplace_back(0, s == 0 ? 1.f : 0.8f);
      if (s == 4 || s == 12) out.emplace_back(1, 0.9f);
      if (s % 2 == 1) out.emplace_back(2, 0.35f + 0.1f * float(s % 5));
      if (s == 3 || s == 11) out.emplace_back(3, 0.7f);
      if (s == 6 || s == 14) out.emplace_back(4 + (step / 16) % 12, 0.6f + 0.05f * float(step % 7));
    };
    std::vector<std::pair<int, float>> h;
    const auto t0 = std::chrono::steady_clock::now();
    for (int pos = 0; pos < all.getNumSamples(); pos += block)
    {
      const int n = std::min(block, all.getNumSamples() - pos);
      buf.setSize(2, n, false, false, true);
      buf.clear();
      juce::MidiBuffer midi;
      for (int st = (pos + stepLen - 1) / stepLen * stepLen; st < pos + n; st += stepLen)
      {
        hits(st / stepLen, h);
        for (auto [pad, vel] : h) midi.addEvent(juce::MidiMessage::noteOn(1, proc.padNote(pad), vel), st - pos);
      }
      proc.processBlock(buf, midi);
      for (int c = 0; c < 2; ++c) all.copyFrom(c, pos, buf, c, 0, n);
    }
    const double cpu = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / seconds;
    float peak = 0.f;
    double sq = 0.0;
    bool finite = true;
    for (int c = 0; c < 2; ++c)
      for (int i = 0; i < all.getNumSamples(); ++i)
      {
        const float v = all.getSample(c, i);
        finite = finite && std::isfinite(v);
        peak = std::max(peak, std::abs(v));
        sq += double(v) * v;
      }
    const double rms = std::sqrt(sq / (2.0 * all.getNumSamples()));
    const auto f = outDir.getChildFile(juce::String(int(k)).paddedLeft('0', 2) + " " + kits[k].name + ".wav");
    f.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os = f.createOutputStream();
    if (os != nullptr)
      if (auto w = wav.createWriterFor(os, juce::AudioFormatWriterOptions().withSampleRate(sr).withNumChannels(2).withBitsPerSample(24)))
        w->writeFromAudioSampleBuffer(all, 0, all.getNumSamples());
    std::printf("%-16s peak %6.1f dBFS  rms %6.1f dBFS  cpu %5.2f %%  %s\n", kits[k].name.c_str(),
                20.0 * std::log10(std::max(1e-9f, peak)), 20.0 * std::log10(std::max(1e-12, rms)), cpu * 100.0,
                finite ? "" : "NOT FINITE");
  }
  return 0;
}
