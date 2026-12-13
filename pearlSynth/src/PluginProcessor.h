#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include "MLMTSClient.h"
#include "PresetManager.h"
#include "dsp/Engine.h"
#include "dsp/Tuning.h"

class PearlProcessor : public juce::AudioProcessor, private juce::AsyncUpdater, private juce::Timer
{
public:
  PearlProcessor();
  ~PearlProcessor() override;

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
  double getTailLengthSeconds() const override { return 3.0; }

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
  const prl::LiveState& live() const { return engine.live; }

  // TRIGGER button of the panel (message thread)
  void triggerFromUi() { ++pendingHits; }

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
  const prl::TuningResult& tuningInfo() const { return tuningResult; }
  bool mtsMasterConnected() const { return mts.hasMaster(); }

  static bool isPerformanceSetting(int id) { return id == prl::oversampling; }

private:
  static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
  void handleMidi(const juce::MidiMessage& m);
  void programChangeRealtime(int index); // audio thread
  void handleAsyncUpdate() override;
  void timerCallback() override;
  void reportLatency();
  std::vector<float> captureValues() const;
  float paramValue(int id) const;

  prl::Engine engine;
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
  prl::TuningResult tuningResult;
  juce::SpinLock tuningLock;
  prl::TuningTable pendingTable{};
  std::atomic<int> tableVersion{0};
  int appliedTableVersion = -1; // audio thread
  int mtsPoll = 0;              // audio thread

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PearlProcessor)
};
