#pragma once

#include <array>
#include <atomic>
#include <memory>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include "PresetManager.h"
#include "SampleLibrary.h"
#include "dsp/Engine.h"

class KryptProcessor : public juce::AudioProcessor, private juce::AsyncUpdater, private juce::Timer
{
public:
  KryptProcessor();
  ~KryptProcessor() override;

  void prepareToPlay(double sampleRate, int samplesPerBlock) override;
  void releaseResources() override {}
  bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
  void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

  juce::AudioProcessorEditor* createEditor() override;
  bool hasEditor() const override { return true; }

  const juce::String getName() const override { return JucePlugin_Name; }
  bool acceptsMidi() const override { return true; }
  bool producesMidi() const override { return false; }
  bool isMidiEffect() const override { return false; }
  double getTailLengthSeconds() const override { return 10.0; }

  // fixed program count for the host (see evoPlugin)
  static constexpr int kHostPrograms = 128;
  int getNumPrograms() override { return kHostPrograms; }
  int getCurrentProgram() override { return currentProgram.load(); }
  void setCurrentProgram(int index) override;
  const juce::String getProgramName(int index) override;
  void changeProgramName(int, const juce::String&) override {}

  void getStateInformation(juce::MemoryBlock& destData) override;
  void setStateInformation(const void* data, int sizeInBytes) override;

  juce::AudioProcessorValueTreeState apvts;
  juce::MidiKeyboardState keyboardState; // pad clicks of the editor
  const krypt::LiveState& live() const { return engine.live; }
  double hostBpm() const { return lastBpm.load(); }
  bool hostPlaying() const { return lastPlaying.load(); }

  // ---- pads (message thread) -----------------------------------------------------
  std::atomic<int> selectedPad{0};
  int padNote(int pad) const { return juce::roundToInt(get(krypt::baseNote)) + pad; }
  void auditionPad(int pad, float velocity);
  void releasePad(int pad);

  // ---- sample database / pad samples (message thread) ------------------------------
  SampleLibrary library;
  void setLibraryFolder(const juce::File& folder); // remembered for the next sessions
  void loadPadAsync(int pad, const juce::File& f);
  bool loadPadNow(int pad, const juce::File& f);
  void clearPad(int pad);
  bool pumpLoader(); // takes finished background loads (timer; tests)
  const krypt::SampleData* padSample(int pad) const { return slots[size_t(pad)].current.get(); }
  juce::File padFile(int pad) const { return slots[size_t(pad)].file; }
  juce::String padError(int pad) const { return slots[size_t(pad)].error; }
  bool padLoading(int pad) const;
  bool anyLoading() const;
  int sampleVersion() const { return sampleCounter; }
  void stepPadSample(int pad, int delta); // previous / next sample of the database
  void randomPadSample(int pad);
  void randomKit();                       // 16 random samples of the database
  bool autoKit();                         // first start: a kit spread over the database
  int retiredCount() const;               // tests

  // ---- Krypt Val / Mod (message thread): group 0 = START PITCH SPEED GRAIN,
  // 1 = PAN CUTOFF SIZE SEND
  void randomValues(int group);
  void randomMods(int group);

  // ---- presets (message thread) ----------------------------------------------------
  PresetManager presets;
  void loadProgram(int index);
  int savePreset(const juce::String& name);
  bool replacePreset(int index);
  bool deletePreset(int index);
  bool isPresetModified() const;
  void initSound();

  // ---- parameter helpers (message thread) ---------------------------------------------
  juce::RangedAudioParameter* param(int id) const { return paramObjs[size_t(id)]; }
  float get(int id) const;
  void set(int id, float value);

private:
  class Loader;
  struct Slot
  {
    std::unique_ptr<krypt::SampleData> current; // newest submitted (owned here)
    juce::File file;
    juce::String error;
    std::atomic<krypt::SampleData*> pending{nullptr};
    std::atomic<unsigned long long> clearReq{0};
    std::atomic<unsigned long long> inUse{0}; // sequence number the audio thread plays
    std::vector<std::unique_ptr<krypt::SampleData>> retired;
  };

  static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
  void handleMidi(const juce::MidiMessage& m);
  void handleAsyncUpdate() override;
  void timerCallback() override;
  static bool isPerformanceSetting(int id) { return id == krypt::volume; }
  KitPreset capture() const;
  void programChangeFromMidi(int index);
  void submitSample(int pad, std::unique_ptr<krypt::SampleData> s, const juce::File& f);
  void collectGarbage();
  juce::File locate(const juce::String& path) const; // a moved sample is searched in the database
  std::vector<juce::File> candidates(double maxSeconds) const;
  uint32_t nextSeed();

  std::array<Slot, krypt::kNumPads> slots;
  unsigned long long seqCounter = 0;
  int sampleCounter = 0;
  std::unique_ptr<Loader> loader;
  std::unique_ptr<juce::PropertiesFile> settings;
  bool autoPick = true; // a new instance without state builds a kit from the database
  juce::Random random;

  krypt::Engine engine;
  std::vector<std::atomic<float>*> raw;
  std::vector<juce::RangedAudioParameter*> paramObjs;
  std::atomic<int> currentProgram{0};
  std::atomic<int> pendingProgram{-1};
  std::atomic<int> bankMsb{0};
  std::atomic<double> lastBpm{120.0};
  std::atomic<bool> lastPlaying{false};

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(KryptProcessor)
};
