#pragma once

#include <array>
#include <atomic>
#include <memory>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include "MLMTSClient.h"
#include "PresetManager.h"
#include "SampleLibrary.h"
#include "dsp/Engine.h"
#include "dsp/Tuning.h"

class GranuProcessor : public juce::AudioProcessor, private juce::AsyncUpdater, private juce::Timer
{
public:
  GranuProcessor();
  ~GranuProcessor() override;

  void prepareToPlay(double sampleRate, int samplesPerBlock) override;
  void releaseResources() override {}
  bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
  // the engine runs in double: hosts that offer 64 bit buffers get them
  // directly, float buffers go through a double scratch buffer
  bool supportsDoublePrecisionProcessing() const override { return true; }
  void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
  void processBlock(juce::AudioBuffer<double>&, juce::MidiBuffer&) override;

  juce::AudioProcessorEditor* createEditor() override;
  bool hasEditor() const override { return true; }

  const juce::String getName() const override { return JucePlugin_Name; }
  bool acceptsMidi() const override { return true; }
  bool producesMidi() const override { return false; }
  bool isMidiEffect() const override { return false; }
  double getTailLengthSeconds() const override { return 8.0; }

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
  juce::MidiKeyboardState keyboardState;
  const granu::LiveState& live() const { return engine.live; }
  double hostBpm() const { return lastBpm.load(); } // tempo seen by the audio thread

  // ---- sample database / current sample (message thread) ----------------------
  SampleLibrary library;
  void setLibraryFolder(const juce::File& folder); // remembered for the next sessions
  void loadSampleAsync(const juce::File& f);
  bool loadSampleNow(const juce::File& f);
  bool pumpLoader(); // takes a finished background load (timer; tests)
  const granu::SampleData* currentSample() const { return pool.empty() ? nullptr : pool.back().get(); }
  juce::File sampleFile() const { return currentFile; }
  juce::String sampleError() const { return loadError; }
  bool sampleLoading() const;
  int sampleVersion() const { return sampleCounter; }
  int poolSize() const { return int(pool.size()); } // tests

  // ---- presets (message thread) ------------------------------------------------
  PresetManager presets;
  void loadProgram(int index);
  int savePreset(const juce::String& name);
  bool replacePreset(int index);
  bool deletePreset(int index);
  bool isPresetModified() const;
  void initSound();

  // ---- microtuning (message thread), as in evoPlugin ----------------------------
  void rebuildTuning();
  void setScala(const juce::String& scl, const juce::String& kbm);
  const juce::String& scalaText() const { return sclText; }
  const juce::String& kbmText() const { return kbmTextValue; }
  const granu::TuningResult& tuningInfo() const { return tuningResult; }
  int tuningInfoVersion() const { return tuningInfoCounter; }
  bool mtsMasterConnected() const { return mts.hasMaster(); }
  juce::String mtsScaleName() const { return juce::String(mts.scaleName()); }

  // ---- parameter helpers (message thread) ---------------------------------------
  juce::RangedAudioParameter* param(int id) const { return paramObjs[size_t(id)]; }
  float get(int id) const;
  void set(int id, float value);

private:
  class Loader;
  static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
  void handleMidi(const juce::MidiMessage& m);
  void render(double* L, double* R, int n, juce::MidiBuffer& midi);
  void handleAsyncUpdate() override;
  void timerCallback() override;
  void reportLatency();
  static bool isPerformanceSetting(int id) { return id == granu::oversampling || id == granu::volume; }
  std::vector<float> captureValues() const;
  void programChangeFromMidi(int index);
  bool presetScala(const GranuPreset& pr) const;
  void submitSample(std::unique_ptr<granu::SampleData> s, const juce::File& f);
  void collectGarbage();
  juce::File locate(const juce::String& path) const; // a moved sample is searched in the database

  // samples: the newest is pool.back(); the audio thread takes `pending` and
  // publishes the sequence number it plays, older entries are then freed
  std::vector<std::unique_ptr<granu::SampleData>> pool;
  std::atomic<granu::SampleData*> pending{nullptr};
  std::atomic<unsigned long long> inUseSeq{0};
  unsigned long long seqCounter = 0;
  juce::File currentFile;
  juce::String loadError;
  int sampleCounter = 0;
  std::unique_ptr<Loader> loader;
  std::unique_ptr<juce::PropertiesFile> settings;
  bool autoPick = true; // a new instance without state picks the first sample of the database

  granu::Engine engine;
  std::vector<std::atomic<float>*> raw;
  std::vector<juce::RangedAudioParameter*> paramObjs;
  std::atomic<int> currentProgram{0};
  std::atomic<int> pendingProgram{-1};
  std::atomic<int> bankMsb{0};
  std::atomic<double> lastBpm{120.0};

  // tuning
  ml::MTSTuning mts;
  juce::String sclText, kbmTextValue;
  int sclVersion = 0, builtSystem = -1, builtRoot = -1, builtSclVersion = -1;
  granu::TuningResult tuningResult;
  int tuningInfoCounter = 0;
  juce::SpinLock tuningLock;
  granu::TuningTable pendingTable{};
  std::atomic<int> tableVersion{0};
  int appliedTableVersion = -1; // audio thread
  int mtsPoll = 0;              // audio thread
  juce::AudioBuffer<double> scratch; // float hosts (sized in prepareToPlay)

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GranuProcessor)
};
