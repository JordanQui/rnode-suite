#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include "PresetManager.h"
#include "dsp/Engine.h"

class ClapProcessor : public juce::AudioProcessor, private juce::AsyncUpdater
{
public:
  ClapProcessor();
  ~ClapProcessor() override;

  void prepareToPlay(double sampleRate, int samplesPerBlock) override;
  void releaseResources() override {}
  bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
  // the engine runs in 64-bit float: double-precision hosts get it untouched
  bool supportsDoublePrecisionProcessing() const override { return true; }
  void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
  void processBlock(juce::AudioBuffer<double>&, juce::MidiBuffer&) override;

  juce::AudioProcessorEditor* createEditor() override;
  bool hasEditor() const override { return true; }

  const juce::String getName() const override { return JucePlugin_Name; }
  bool acceptsMidi() const override { return true; }
  bool producesMidi() const override { return false; }
  bool isMidiEffect() const override { return false; }
  double getTailLengthSeconds() const override { return 1.0; } // longest clap: 0.9 s

  static constexpr int kHostPrograms = 128;
  int getNumPrograms() override { return kHostPrograms; }
  int getCurrentProgram() override { return currentProgram.load(); }
  void setCurrentProgram(int index) override;
  const juce::String getProgramName(int index) override;
  void changeProgramName(int, const juce::String&) override {}

  void getStateInformation(juce::MemoryBlock& destData) override;
  void setStateInformation(const void* data, int sizeInBytes) override;

  juce::AudioProcessorValueTreeState apvts;
  const clp::LiveState& live() const { return engine.live; }

  // TRIGGER button of the panel (message thread)
  void triggerFromUi() { ++pendingHits; }

  // presets (message thread)
  PresetManager presets;
  void loadPreset(int index);
  int savePreset(const juce::String& name); // returns the new index, -1 on failure
  bool deletePreset(int index);
  bool replacePreset(int index); // overwrite a user preset with the current sound
  bool isPresetModified() const; // current sound differs from the loaded preset

private:
  static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
  void programChangeRealtime(int index); // audio thread
  void handleAsyncUpdate() override;
  template <class T>
  void render(juce::AudioBuffer<T>&, juce::MidiBuffer&);
  std::vector<float> captureValues() const;

  clp::Engine engine;
  std::vector<juce::RangedAudioParameter*> params; // one per clp::paramDefs() entry
  std::atomic<int> currentProgram{0}, bankMsb{0}, pendingHits{0};

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ClapProcessor)
};
