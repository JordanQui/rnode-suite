// Factory sounds to WAV, levels and CPU.
//   mlt_render bank                      level and CPU of every factory sound
//   mlt_render cpu                       CPU with 1, 4, 10 keys (best of 5 runs)
//   mlt_render wav <folder> [program]    a short phrase per sound
#include <cstdio>
#include <ctime>

#include "PluginProcessor.h"

namespace
{
// time spent by this thread only: the load of the computer does not count
double cpuTime()
{
  timespec t;
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
  return double(t.tv_sec) + 1e-9 * double(t.tv_nsec);
}

struct Event { double t; int note; bool on; };
// a melody then a four-note chord
const std::vector<Event> kPhrase = {{0.1, 67, true}, {0.75, 67, false}, {0.75, 69, true}, {1.4, 69, false}, {1.4, 72, true}, {2.4, 72, false},
                                    {2.8, 48, true}, {2.8, 55, true}, {2.8, 64, true}, {2.8, 72, true},
                                    {6.0, 48, false}, {6.0, 55, false}, {6.0, 64, false}, {6.0, 72, false}};
} // namespace

int main(int argc, char** argv)
{
  juce::ScopedJuceInitialiser_GUI gui;
  const juce::String mode = argc > 1 ? argv[1] : "bank";
  MelowProcessor p;
  p.setNonRealtime(true);
  const double sr = 48000.;
  const int block = 128, total = int(8.0 * sr);
  p.setPlayConfigDetails(0, 2, sr, block);
  if (mode == "cpu")
  {
    p.setNonRealtime(false);
    for (int program : {0, 12, 31})
      for (int keys : {0, 1, 4, 10})
      {
        double best = 1e9, bestWorst = 1e9;
        p.loadPreset(program);
        for (int run = 0; run < 5; ++run)
        {
          p.prepareToPlay(sr, block);
          juce::AudioBuffer<float> b(2, block);
          double sum = 0., worst = 0.;
          const int blocks = int(3. * sr) / block;
          for (int k = 0; k < blocks; ++k)
          {
            juce::MidiBuffer m;
            if (k == 0)
              for (int n = 0; n < keys; ++n) m.addEvent(juce::MidiMessage::noteOn(1, 48 + 3 * n, 0.8f), 0);
            const double t0 = cpuTime();
            p.processBlock(b, m);
            const double dt = cpuTime() - t0;
            sum += dt;
            worst = std::max(worst, dt);
          }
          best = std::min(best, sum / 3.);
          bestWorst = std::min(bestWorst, worst / (block / sr));
        }
        std::printf("%-20s %2d keys: %.2f %% of real time, worst block %.1f %%\n", p.presets.nameOf(program).toRawUTF8(), keys, 100. * best, 100. * bestWorst);
      }
    return 0;
  }
  const int only = argc > 3 ? juce::String(argv[3]).getIntValue() : -1;
  for (int i = 0; i < p.presets.size(); ++i)
  {
    if (!p.presets.isFactory(i) || (only >= 0 && only != i)) continue;
    p.loadPreset(i);
    p.prepareToPlay(sr, block);
    juce::AudioBuffer<float> out(2, total), b(2, block);
    double worst = 0., sum = 0.;
    for (int pos = 0; pos + block <= total; pos += block)
    {
      juce::MidiBuffer m;
      for (const auto& e : kPhrase)
      {
        const int at = int(e.t * sr);
        if (at >= pos && at < pos + block)
          m.addEvent(e.on ? juce::MidiMessage::noteOn(1, e.note, 0.8f) : juce::MidiMessage::noteOff(1, e.note), at - pos);
      }
      const double t0 = cpuTime();
      p.processBlock(b, m);
      const double dt = cpuTime() - t0;
      worst = std::max(worst, dt);
      sum += dt;
      for (int c = 0; c < 2; ++c) out.copyFrom(c, pos, b, c, 0, block);
    }
    auto db = [](double x) { return 20. * std::log10(x + 1e-9); };
    std::printf("%2d %-22s note %6.1f dB rms  chord %6.1f dB rms  peak %5.1f dBFS  end %6.1f  cpu %4.2f %% (worst %4.1f)\n", i,
                p.presets.nameOf(i).toRawUTF8(), db(out.getRMSLevel(0, int(1.5 * sr), int(0.8 * sr))), db(out.getRMSLevel(0, int(3.5 * sr), int(2. * sr))),
                db(out.getMagnitude(0, total)), db(out.getRMSLevel(0, int(7.5 * sr), int(0.4 * sr))), 100. * sum / (total / sr), 100. * worst / (block / sr));
    if (mode == "wav" && argc > 2)
    {
      const auto f = juce::File(argv[2]).getChildFile(juce::String(i).paddedLeft('0', 2) + " " + juce::File::createLegalFileName(p.presets.nameOf(i)) + ".wav");
      f.getParentDirectory().createDirectory();
      f.deleteFile();
      std::unique_ptr<juce::OutputStream> os = std::make_unique<juce::FileOutputStream>(f);
      auto w = juce::WavAudioFormat().createWriterFor(os, juce::AudioFormatWriterOptions().withSampleRate(sr).withNumChannels(2).withBitsPerSample(24));
      if (w != nullptr) w->writeFromAudioSampleBuffer(out, 0, total);
    }
  }
  return 0;
}
