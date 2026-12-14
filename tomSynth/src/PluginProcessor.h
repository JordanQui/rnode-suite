#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include "MLMTSClient.h"
#include "PresetManager.h"
#include "dsp/Engine.h"
#include "dsp/Tuning.h"

class TomProcessor : public juce::AudioProcessor, private juce::AsyncUpdater, private juce::Timer
{
public:
  TomProcessor();
  ~TomProcessor() override;

  void prepareToPlay(double sampleRate, int samplesPerBlock) override;
  void releaseResources() override {}
  bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
  // the engine computes in double: hosts that offer 64-bit buffers get them
  // directly, 32-bit buffers go through a double scratch buffer
  bool supportsDoublePrecisionProcessing() const override { return true; }
  void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
  void processBlock(juce::AudioBuffer<double>&, juce::MidiBuffer&) override;

  juce::AudioProcessorEditor* createEditor() override;
  bool hasEditor() const override { return true; }

  const juce::String getName() const override { return JucePlugin_Name; }
  bool acceptsMidi() const override { return true; }
  bool producesMidi() const override { return false; }
  bool isMidiEffect() const override { return false; }
  double getTailLengthSeconds() const override { return 4.0; }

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
  const tom::LiveState& live() const { return engine.live; }

  // TRIGGER button of the panel (message thread)
  void triggerFromUi() { ++pendingHits; }

  // ENGINE menu (message thread): like ~switchDrumSynth, the faders of the new
  // engine come back to their defaults, velocity / wheel depths to 0
  void selectEngine(int index);

  // presets (message thread)
  PresetManager presets;
  void loadPreset(int index);
  int savePreset(const juce::String& name); // returns the new index, -1 on failure
  bool deletePreset(int index);
  bool replacePreset(int index); // overwrite a user preset with the current sound
  void initSound();              // every sound parameter back to its default
  bool isPresetModified() const; // current sound differs from the loaded preset

  // microtuning (message thread)
  void rebuildTuning();
  void setScala(const juce::String& scl, const juce::String& kbm);
  const juce::String& scalaText() const { return sclText; }
  const juce::String& kbmText() const { return kbmTextValue; }
  const tom::TuningResult& tuningInfo() const { return tuningResult; }
  bool mtsMasterConnected() const { return mts.hasMaster(); }

  static bool isPerformanceSetting(int id) { return id == tom::oversampling; }
  int currentEngine() const;

private:
  juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
  void handleMidi(const juce::MidiMessage& m);
  void programChangeRealtime(int index); // audio thread
  void handleAsyncUpdate() override;
  void timerCallback() override;
  void reportLatency();
  std::vector<tom::Real> captureValues() const;
  tom::Real paramValue(int id) const;
  void setParamValue(int id, tom::Real value); // native units, with a gesture
  void prepareBlock(juce::MidiBuffer& midi, int n);           // parameters, tuning, keyboard
  void render(tom::Real* L, tom::Real* R, juce::MidiBuffer& midi, int n); // MIDI split rendering
  template <typename T>
  void renderSliced(juce::AudioBuffer<T>& buffer, juce::MidiBuffer& midi, int n);

  tom::Engine engine;
  static constexpr int kScratch = 1024; // float path: double scratch, rendered in slices
  juce::AudioBuffer<double> scratch{2, kScratch};
  juce::MidiBuffer sliceMidi;
  std::atomic<float>* engineRaw = nullptr; // for the slot texts
  std::vector<std::pair<int, std::atomic<float>*>> bindings;
  std::vector<std::pair<int, juce::RangedAudioParameter*>> paramObjs;
  std::atomic<int> currentProgram{0};
  std::atomic<int> bankMsb{0};
  std::atomic<int> pendingScalaProgram{-1};
  std::atomic<int> pendingHits{0};

  // tuning
  ml::MTSTuning mts;
  juce::String sclText, kbmTextValue;
  int sclVersion = 0, builtSystem = -1, builtRoot = -1, builtSclVersion = -1;
  tom::TuningResult tuningResult;
  juce::SpinLock tuningLock;
  tom::TuningTable pendingTable{};
  std::atomic<int> tableVersion{0};
  int appliedTableVersion = -1; // audio thread
  int mtsPoll = 0;              // audio thread

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TomProcessor)
};
