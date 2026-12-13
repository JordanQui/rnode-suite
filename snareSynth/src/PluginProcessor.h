#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include "PresetManager.h"
#include "dsp/Engine.h"

class SnareProcessor : public juce::AudioProcessor, private juce::AsyncUpdater, private juce::Timer
{
public:
  SnareProcessor();
  ~SnareProcessor() override;

  void prepareToPlay(double sampleRate, int samplesPerBlock) override;
  void releaseResources() override {}
  bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
  void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
  void processBlock(juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
  bool supportsDoublePrecisionProcessing() const override { return true; } // the engine is 64-bit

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
  const snr::LiveState& live() const { return engine.live; }

  // TRIGGER pad of the panel (message thread), velocity 0..1
  void triggerFromUi(float velocity)
  {
    padVelocity = velocity;
    ++pendingHits;
  }

  // presets (message thread)
  PresetManager presets;
  void loadPreset(int index);
  int savePreset(const juce::String& name); // returns the new index, -1 on failure
  bool deletePreset(int index);
  bool replacePreset(int index); // overwrite a user preset with the current sound
  void initSound();              // every sound parameter back to its default
  bool isPresetModified() const; // current sound differs from the loaded preset

  static bool isPerformanceSetting(int id) { return id == snr::oversampling; }

private:
  static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
  void handleMidi(const juce::MidiMessage& m);
  template <typename T>
  void processAny(juce::AudioBuffer<T>& buffer, juce::MidiBuffer& midi);
  void programChangeRealtime(int index); // audio thread
  void handleAsyncUpdate() override;
  void timerCallback() override { reportLatency(); } // the oversampling setting moves it
  void reportLatency();
  std::vector<float> captureValues() const;
  float paramValue(int id) const;

  snr::Engine engine;
  std::vector<std::pair<int, std::atomic<float>*>> bindings;
  std::vector<std::pair<int, juce::RangedAudioParameter*>> paramObjs;
  std::atomic<int> currentProgram{0};
  std::atomic<int> bankMsb{0};
  std::atomic<int> pendingHits{0};
  std::atomic<float> padVelocity{1.f};

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SnareProcessor)
};
