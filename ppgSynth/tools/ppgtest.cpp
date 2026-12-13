// PpgSynth self test: wavetables (interpolation, 8 bit, upper waves, images,
// aliasing, stepped scan), pitch / tuning, envelope 3, matrix, MPE,
// arpeggiator, presets, wavetable import, DAW state, bank hand-over, CPU.
//   ppg_test
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include <juce_audio_formats/juce_audio_formats.h>

#include "PluginProcessor.h"
#include "dsp/Engine.h"
#include "dsp/Presets.h"

using namespace ppg;

static int failures = 0;
static void check(bool ok, const juce::String& what)
{
  std::printf("%-74s %s\n", what.toRawUTF8(), ok ? "ok" : "FAIL");
  failures += ok ? 0 : 1;
}

// amplitude of one frequency (Goertzel, Hann window)
static double amplitudeAt(const std::vector<double>& x, double hz, double sr)
{
  const double w = 6.283185307179586 * hz / sr, c = 2.0 * std::cos(w);
  double s1 = 0.0, s2 = 0.0;
  const size_t N = x.size();
  for (size_t i = 0; i < N; ++i)
  {
    const double win = 0.5 - 0.5 * std::cos(6.283185307179586 * double(i) / double(N - 1));
    const double s0 = double(x[i]) * win + c * s1 - s2;
    s2 = s1;
    s1 = s0;
  }
  const double re = s1 - s2 * std::cos(w), im = s2 * std::sin(w);
  return 4.0 * std::sqrt(re * re + im * im) / double(N);
}

static double db(double a) { return 20.0 * std::log10(std::max(a, 1e-12)); }
static double hzOf(double pitch) { return 440.0 * std::pow(2.0, (double(pitch) - 69.0) / 12.0); }

struct Rig
{
  std::unique_ptr<Engine> eng = std::make_unique<Engine>();
  std::unique_ptr<WaveBank> bank;
  double sr = 48000.;
  bool finite = true;
  explicit Rig(int table = 0, int os = 1)
  {
    eng->setParam(oversampling, double(os));
    eng->prepare(sr);
    setTable(table);
    // plain and steady: no effects, no analog noise, filter open
    for (int id : {revMix, dlyMix, drift, cvNoise, vcfDrive, emphasis, env1Vcf, vcfVel, vcfKey, panSpread})
      eng->setParam(id, 0.);
    eng->setParam(cutoff, 100.);
    eng->setParam(env2A, 0.);
    eng->setParam(env2S, 100.);
    eng->setParam(vcaVel, 0.);
    for (int s = 0; s < kNumSources; ++s)
      for (int d = 0; d < kNumDests; ++d) eng->setParam(modParam(s, d), 0.);
  }
  void setTable(int t)
  {
    bank = buildBank(factoryTable(t));
    bank->seq = 1;
    eng->setParam(wavetable, double(t));
    eng->setWaveBank(bank.get());
  }
  std::vector<double> run(double seconds, std::vector<double>* right = nullptr)
  {
    const int n = int(seconds * sr);
    std::vector<double> L(static_cast<size_t>(n)), R(static_cast<size_t>(n));
    for (int pos = 0; pos < n; pos += 256) eng->process(L.data() + pos, R.data() + pos, std::min(256, n - pos));
    for (size_t i = 0; i < L.size(); ++i) finite = finite && std::isfinite(L[i]) && std::isfinite(R[i]);
    if (right) *right = R;
    return L;
  }
};

static juce::File writeTestWav(const juce::File& dir, int cycles, int len)
{
  juce::AudioBuffer<float> b(1, cycles * len);
  for (int c = 0; c < cycles; ++c)
    for (int i = 0; i < len; ++i)
    {
      // cycle c: harmonic 1 + harmonic (c + 2) growing
      const double ph = 6.283185307179586 * double(i) / double(len);
      b.setSample(0, c * len + i, float(0.6 * std::sin(ph) + 0.3 * double(c) / cycles * std::sin(double(c + 2) * ph)));
    }
  auto f = dir.getChildFile("table.wav");
  f.deleteFile();
  juce::WavAudioFormat wav;
  std::unique_ptr<juce::OutputStream> os(f.createOutputStream());
  if (auto w = wav.createWriterFor(os, juce::AudioFormatWriterOptions().withSampleRate(48000).withNumChannels(1).withBitsPerSample(24)))
    w->writeFromAudioSampleBuffer(b, 0, b.getNumSamples());
  return f;
}

int main()
{
  juce::ScopedJuceInitialiser_GUI gui;
  const auto tmp = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("ppgsynth_test");
  tmp.deleteRecursively();
  tmp.createDirectory();
  setenv("PPGSYNTH_PRESET_DIR", tmp.getChildFile("presets").getFullPathName().toRawUTF8(), 1);

  // --------------------------------------------------------------------------
  std::printf("-- wavetables\n");
  {
    bool allOk = true;
    for (int t = 0; t < kNumFactoryTables; ++t)
    {
      const auto rt = factoryTable(t);
      for (const auto& w : rt.waves)
        for (double v : w) allOk = allOk && std::isfinite(v) && std::abs(v) <= 1.0001;
    }
    check(allOk, "30 factory tables: 64 waves of 128 points, finite, within +-1");
    const auto saw2sq = factoryTable(3);
    double err = 0.;
    for (int n = 0; n < kWavePoints; ++n)
    {
      const double mid = saw2sq.waves[0][size_t(n)] + (saw2sq.waves[59][size_t(n)] - saw2sq.waves[0][size_t(n)]) * 30. / 59.;
      err = std::max(err, std::abs(saw2sq.waves[30][size_t(n)] - mid));
    }
    check(err < 1e-5, "positions between key waves are interpolated (Saw > Square, wave 30)");
    const auto q = quantize8(factoryTable(0).waves[17]);
    bool grid = true;
    for (double v : q) grid = grid && std::abs(v * 127. - std::round(v * 127.)) < 1e-4;
    check(grid, "8 bit DAC values on the 1/127 grid");
    const auto up = factoryTable(9);
    check(up.waves[62][10] > 0.99 && up.waves[62][70] < -0.99 && up.waves[63][0] > 0.99 && up.waves[60][32] > 0.99,
          "upper waves 60..63 (triangle, pulse, square, saw) in every table");
    const auto t0 = std::chrono::steady_clock::now();
    auto b = buildBank(factoryTable(0));
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    check(b != nullptr && b->data.size() == size_t(2 * 64 * kMipLevels * (kTableLen + 1)),
          "bank built in " + juce::String(ms, 1) + " ms (" + juce::String(double(b->data.size()) * 4e-6, 1) + " MB)");
    check(mipLevel(55., 96000.) == 0 && mipLevel(2000., 48000.) >= 5 && mipLevel(4000., 48000.) == 7,
          "mip level keeps every harmonic below 0.48 x the rate");
  }

  // --------------------------------------------------------------------------
  std::printf("-- oscillators\n");
  {
    // single harmonic table: wave k = harmonic k + 1, clean DAC
    Rig r(16);
    // (and no analog stages: at 100 they add 3 % of harmonics, on purpose)
    r.eng->setParam(oscDac, double(kDacClean));
    r.eng->setParam(analog, 0.);
    r.eng->noteOn(0, 69, 0.8);
    auto x = r.run(0.6);
    std::vector<double> tail(x.end() - 16384, x.end());
    const double a1 = amplitudeAt(tail, 440.0, r.sr);
    check(a1 > 0.05 && db(amplitudeAt(tail, 880.0, r.sr) / a1) < -60.0, "A4 on wave 0 of Single Harm.: a 440 Hz sine (amplitude " + juce::String(a1, 3) + ", 2nd harmonic "
              + juce::String(db(amplitudeAt(tail, 880.0, r.sr) / a1), 1) + " dB)");
    r.eng->setParam(waveA, 2.);
    x = r.run(0.4);
    tail.assign(x.end() - 16384, x.end());
    check(db(amplitudeAt(tail, 1320.0, r.sr) / std::max(1e-9, amplitudeAt(tail, 440.0, r.sr))) > 40.0,
          "WAVE A = 2: the 3rd harmonic (1320 Hz)");
    check(std::abs(r.eng->voice(0).posA - 2.) < 1e-4, "stepped scan plays whole wave positions");
    check(r.finite, "finite");
  }
  {
    // PPG DAC: images of the 128 step staircase around 128 x f0, absent when clean
    auto images = [](int dac) {
      Rig r(16, 2);
      r.eng->setParam(oscDac, double(dac));
      r.eng->noteOn(0, 36, 0.8); // C2, 65.4 Hz: images near 8.3 kHz
      const auto x = r.run(1.0);
      std::vector<double> tail(x.end() - 32768, x.end());
      const double f0 = hzOf(36.);
      return db(amplitudeAt(tail, 127.0 * f0, 48000.0) / amplitudeAt(tail, f0, 48000.0));
    };
    const double ppgImg = images(kDacPpg), cleanImg = images(kDacClean);
    check(ppgImg > -50.0 && ppgImg < -35.0, "PPG 8-bit: image at 127 x f0 at " + juce::String(ppgImg, 1) + " dB (sinc: -42)");
    check(cleanImg < -80.0, "Clean: no image (" + juce::String(cleanImg, 1) + " dB)");
  }
  {
    // aliasing: a high saw (upper wave 63) at 1x, nothing between the harmonics
    Rig r(0, 0);
    r.eng->setParam(waveA, 63.);
    r.eng->noteOn(0, 96, 0.8); // C7, 2093 Hz
    const auto x = r.run(1.0);
    std::vector<double> tail(x.end() - 32768, x.end());
    const double f0 = hzOf(96.), a1 = amplitudeAt(tail, f0, r.sr);
    double worst = -200.0;
    for (int k = 1; k < 10; ++k) worst = std::max(worst, db(amplitudeAt(tail, (double(k) + 0.5) * f0, r.sr) / a1));
    check(worst < -60.0, "C7 sawtooth at 1x: no alias between the harmonics (worst " + juce::String(worst, 1) + " dB)");
  }
  {
    // smooth scan crossfades, stepped waits for the cycle end
    Rig r(16);
    r.eng->setParam(oscDac, double(kDacClean));
    r.eng->setParam(waveScan, double(kScanSmooth));
    r.eng->setParam(modParam(kSrcModWheel, kDstWaveA), 100. * 0.5 / 60.); // half a position
    r.eng->controller(0, 1, 1.);
    r.eng->noteOn(0, 69, 0.8);
    const auto x = r.run(0.6);
    std::vector<double> tail(x.end() - 16384, x.end());
    const double a1 = amplitudeAt(tail, 440.0, r.sr), a2 = amplitudeAt(tail, 880.0, r.sr);
    check(std::abs(db(a1 / a2)) < 1.5, "smooth scan at position 0.5: wave 0 and wave 1 mixed half and half");
  }

  // --------------------------------------------------------------------------
  std::printf("-- modulation\n");
  {
    Rig r(0);
    r.eng->setParam(modParam(kSrcModWheel, kDstWaveA), 50.);
    r.eng->controller(0, 1, 1.);
    r.eng->noteOn(0, 60, 0.8);
    r.run(0.2);
    check(std::abs(r.eng->voice(0).posA - 30.) < 0.01, "MOD WHEEL > WAVE A +50 %: wave 30");
    r.eng->setParam(waveA, 61.);
    r.eng->setParam(env1Wave, 100.);
    r.run(0.1);
    const double p = r.eng->voice(0).posA;
    check(p >= 60. && p <= 63., "a start on the upper waves stays on them (" + juce::String(p, 1) + ")");
  }
  {
    Rig r(0);
    r.eng->setParam(keyWave, 100.);
    r.eng->noteOn(0, 84, 0.8); // 2 octaves up: + 16 positions
    r.run(0.1);
    check(std::abs(r.eng->voice(0).posA - 16.) < 0.01, "KEY > WAVES 100 %: 8 positions per octave");
  }
  {
    Rig r(0);
    r.eng->setParam(env3Amt, 50.); // +12 semitones at the peak
    r.eng->setParam(env3A, 0.);
    r.eng->setParam(env3D, 70.);
    r.eng->setParam(envClock, double(kEnvSmooth));
    r.eng->noteOn(0, 60, 0.8);
    r.run(0.003);
    const double start = r.eng->voice(0).pitchA;
    r.run(2.);
    const double end = r.eng->voice(0).pitchA;
    check(start > 71. && std::abs(end - 60.) < 0.05,
          "ENV 3 > pitch: starts an octave up, decays to the note (" + juce::String(start, 2) + " -> "
              + juce::String(end, 2) + ")");
    r.eng->setParam(env3Dest, double(kE3PitchB));
    r.eng->setParam(semiB, 7.);
    r.eng->noteOn(0, 60, 0.8);
    r.run(0.003);
    check(std::abs(r.eng->voice(0).pitchA - 60.) < 0.05 && r.eng->voice(0).pitchB > 76.,
          "ENV 3 > pitch B only, osc B a fifth up");
  }
  {
    // PPG envelope steps: 8 bit levels, 2 ms ticks
    PpgEnvelope e;
    e.gateOn();
    double v = 0.;
    bool onGrid = true;
    for (int i = 0; i < 300; ++i)
    {
      v = e.process(0.1, 0.2, 0.5, 0.3, 0.00067, true);
      onGrid = onGrid && std::abs(v * 255. - std::round(v * 255.)) < 1e-4;
    }
    check(onGrid && v > 0.1, "PPG Steps envelopes: 8 bit levels");
  }

  // --------------------------------------------------------------------------
  std::printf("-- MPE / tuning\n");
  {
    Rig r(0);
    r.eng->setParam(playMode, double(kPlayMpe));
    r.run(0.01);
    r.eng->noteOn(1, 60, 0.8f);
    r.eng->noteOn(2, 64, 0.8);
    r.eng->pitchBend(1, 1. / 24.); // 48 semitone range: +2 semitones
    r.run(0.2);
    double pa = 0., pb = 0.;
    for (int i = 0; i < Engine::kMaxVoices; ++i)
    {
      if (r.eng->voice(i).note == 60 && !r.eng->voice(i).isFree()) pa = r.eng->voice(i).pitchA;
      if (r.eng->voice(i).note == 64 && !r.eng->voice(i).isFree()) pb = r.eng->voice(i).pitchA;
    }
    check(std::abs(pa - 62.) < 0.05 && std::abs(pb - 64.) < 0.05, "MPE: per note bend moves only its own voice");
    r.eng->setParam(modParam(kSrcTimbre, kDstWaveA), 40.); // as in the init sound
    r.eng->controller(2, 74, 1.);                           // timbre on the 2nd note
    r.run(0.1);
    double wa = -1., wb = -1.;
    for (int i = 0; i < Engine::kMaxVoices; ++i)
    {
      if (r.eng->voice(i).note == 60 && !r.eng->voice(i).isFree()) wa = r.eng->voice(i).posA;
      if (r.eng->voice(i).note == 64 && !r.eng->voice(i).isFree()) wb = r.eng->voice(i).posA;
    }
    check(wa < 0.5 && wb > 20., "MPE: timbre (CC74) scans the wave of its own note only");
  }
  {
    Rig r(0);
    TuningTable t;
    buildTuning(kTun19Edo, 0, {}, {}, t);
    r.eng->setTuningTable(t.data());
    r.eng->noteOn(0, 61, 0.8);
    r.run(0.05);
    check(std::abs(r.eng->voice(0).pitchA - t[61]) < 0.01 && std::abs(t[61] - 60. - 12. / 19.) < 0.01,
          "19-EDO: C#4 plays one 19th of an octave above C4");
  }

  // --------------------------------------------------------------------------
  std::printf("-- arpeggiator\n");
  {
    Rig r(0);
    r.eng->setParam(arpMode, double(kArpUp));
    r.eng->setParam(arpDiv, 12.); // 1/16
    r.eng->setTransport(false, 120.0, 0.0);
    r.run(0.01);
    r.eng->noteOn(0, 64, 0.8);
    r.eng->noteOn(0, 60, 0.8);
    r.eng->noteOn(0, 67, 0.8);
    std::vector<int> seq;
    int last = -1;
    for (int i = 0; i < 2000; ++i)
    {
      r.run(0.001);
      const int a = r.eng->live.arpNote.load();
      if (a >= 0 && a != last) seq.push_back(a);
      if (a >= 0) last = a;
    }
    const int steps = r.eng->arpStepsPlayed();
    check(steps >= 15 && steps <= 17, "120 BPM, 1/16, 2 s: " + juce::String(steps) + " steps (16)");
    check(seq.size() >= 6 && seq[0] == 60 && seq[1] == 64 && seq[2] == 67 && seq[3] == 60,
          "Up: 60 64 67 60 ... whatever the order the keys were pressed");
    r.eng->noteOff(0, 60);
    r.eng->noteOff(0, 64);
    r.eng->noteOff(0, 67);
    r.run(0.3);
    check(r.eng->live.activeVoices.load() == 0 || r.eng->live.arpNote.load() < 0, "keys released: the arpeggio stops");
    r.eng->setParam(arpHold, 1.);
    r.eng->noteOn(0, 48, 0.8);
    r.eng->noteOff(0, 48);
    const int before = r.eng->arpStepsPlayed();
    r.run(1.);
    check(r.eng->arpStepsPlayed() - before >= 7, "HOLD: the arpeggio goes on after the keys are released");
  }

  // --------------------------------------------------------------------------
  std::printf("-- factory programs\n");
  for (const auto& pr : factoryPresets())
  {
    Engine e;
    for (auto& [id, v] : pr.values) e.setParam(id, v);
    auto b = buildBank(factoryTable(int(std::lround(e.getParam(wavetable)))));
    e.prepare(48000.0);
    e.setWaveBank(b.get());
    std::vector<double> L(48000), R(48000);
    for (int k : {48, 55, 60}) e.noteOn(1, k, 0.8);
    double peak = 0.;
    bool finite = true;
    for (int pos = 0; pos < 48000; pos += 256)
    {
      e.process(L.data() + pos, R.data() + pos, std::min(256, 48000 - pos));
      for (int i = pos; i < std::min(pos + 256, 48000); ++i)
      {
        finite = finite && std::isfinite(L[size_t(i)]) && std::isfinite(R[size_t(i)]);
        peak = std::max(peak, std::max(std::abs(L[size_t(i)]), std::abs(R[size_t(i)])));
      }
    }
    check(finite && peak > 0.02 && peak <= 1., juce::String(pr.name) + " (peak " + juce::String(peak, 3) + ")");
  }

  // --------------------------------------------------------------------------
  std::printf("-- processor: presets, import, state\n");
  {
    PpgProcessor proc;
    proc.setPlayConfigDetails(0, 2, 48000.0, 512);
    proc.prepareToPlay(48000.0, 512);
    juce::AudioBuffer<float> buf(2, 512);
    auto block = [&](bool note) {
      juce::MidiBuffer midi;
      if (note) midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.8f), 0);
      buf.clear();
      proc.processBlock(buf, midi);
    };
    check(proc.presets.size() == int(factoryPresets().size()), "factory programs listed: " + juce::String(proc.presets.size()));
    block(true);
    for (int i = 0; i < 8; ++i) block(false);
    check(buf.getMagnitude(0, 512) > 0.001, "plays with the bank built at construction");

    // table changes: the old banks are freed once the audio thread moved on
    for (int t : {4, 8, 12, 4})
    {
      proc.set(wavetable, double(t));
      proc.rebuildBank();
      block(false);
    }
    proc.rebuildBank();
    block(false);
    proc.set(wavetable, 5.);
    proc.rebuildBank();
    block(false);
    proc.rebuildBank(true);
    check(proc.poolSize() <= 2 && proc.currentBank()->tableIndex == 5, "bank hand-over: " + juce::String(proc.poolSize()) + " bank(s) kept");

    // wavetable import: 8 cycles of 2048 -> key waves spread over 0..59
    const auto wavFile = writeTestWav(tmp, 8, 2048);
    check(proc.importWavetable(wavFile), "import of an 8 x 2048 sample .wav " + proc.importError());
    check(juce::roundToInt(proc.get(wavetable)) == kTableUser && proc.currentBank()->name == "table",
          "the import selects the User table");
    // harmonic 9 of the last cycle -> present in wave 59, absent in wave 0
    {
      auto X = [&](int w, int h) {
        double re = 0.0, im = 0.0;
        for (int n = 0; n < kWavePoints; ++n)
        {
          re += proc.currentBank()->shown[size_t(w)][size_t(n)] * std::cos(6.283185307179586 * h * n / kWavePoints);
          im += proc.currentBank()->shown[size_t(w)][size_t(n)] * std::sin(6.283185307179586 * h * n / kWavePoints);
        }
        return std::sqrt(re * re + im * im) / 64.0;
      };
      check(X(59, 9) > 0.2 && X(0, 9) < 0.02, "imported cycles land on their positions");
    }

    // user preset with the imported table, reload after a factory program
    proc.set(cutoff, 33.);
    const int idx = proc.savePreset("Test Import");
    check(idx >= 0 && !proc.presets.isFactory(idx), "user preset saved");
    proc.loadProgram(2);
    check(juce::roundToInt(proc.get(wavetable)) != kTableUser, "factory program loaded");
    proc.loadProgram(proc.presets.indexOf("Test Import", true));
    check(std::abs(proc.get(cutoff) - 33.) < 0.01 && juce::roundToInt(proc.get(wavetable)) == kTableUser
              && proc.currentBank()->name == "table",
          "user preset brings back its parameters and its imported table");
    check(!proc.isPresetModified(), "not modified right after loading");
    proc.set(emphasis, 77.);
    check(proc.isPresetModified(), "modified after a change");
    check(proc.replacePreset(proc.getCurrentProgram()), "REPLACE");

    // DAW state: parameters + table
    juce::MemoryBlock state;
    proc.getStateInformation(state);
    PpgProcessor other;
    other.setStateInformation(state.getData(), int(state.getSize()));
    check(std::abs(other.get(emphasis) - 77.) < 0.01 && other.currentBank() != nullptr
              && other.currentBank()->name == "table" && other.hasUserTable(),
          "DAW state restores the parameters and the imported table");
    check(proc.deletePreset(proc.presets.indexOf("Test Import", true)), "user preset deleted");

    // MIDI program change goes through the message thread
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::programChange(1, 4), 0);
    proc.processBlock(buf, midi);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
    check(proc.getCurrentProgram() == 4, "MIDI program change");
  }

  // --------------------------------------------------------------------------
  std::printf("-- CPU\n");
  for (int os = 0; os < 3; ++os)
  {
    Rig r(0, os);
    r.eng->setParam(voices, 16.);
    r.eng->setParam(waveScan, double(kScanSmooth));
    r.eng->setParam(levelB, 70.);
    r.eng->setParam(vcfDrive, 30.);
    r.eng->setParam(revMix, 30.);
    r.eng->setParam(chorusMode, 1.);
    for (int k = 0; k < 16; ++k) r.eng->noteOn(0, 40 + k * 3, 0.8);
    const auto t0 = std::chrono::steady_clock::now();
    r.run(4.);
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    check(r.finite && s / 4.0 < 0.5, "16 voices, smooth scan, " + juce::String(1 << os) + "x: "
                                         + juce::String(s / 4.0 * 100.0, 1) + " % of one core");
  }

  tmp.deleteRecursively();
  std::printf("\n%s (%d failure%s)\n", failures ? "FAILED" : "ALL OK", failures, failures == 1 ? "" : "s");
  return failures;
}
