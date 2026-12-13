#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include "PresetManager.h"
#include "dsp/Engine.h"

class CloudProcessor : public juce::AudioProcessor, private juce::AsyncUpdater
{
public:
  CloudProcessor();
  ~CloudProcessor() override;

  void prepareToPlay(double sampleRate, int samplesPerBlock) override;
  void releaseResources() override {}
  bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
  void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
  void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

  juce::AudioProcessorEditor* createEditor() override;
  bool hasEditor() const override { return true; }

  const juce::String getName() const override { return JucePlugin_Name; }
  bool acceptsMidi() const override { return true; } // note on = TRIGGER
  bool producesMidi() const override { return false; }
  bool isMidiEffect() const override { return false; }
  double getTailLengthSeconds() const override { return 8.0; }

  static constexpr int kHostPrograms = 128;
  int getNumPrograms() override { return kHostPrograms; }
  int getCurrentProgram() override { return currentProgram.load(); }
  void setCurrentProgram(int index) override;
  const juce::String getProgramName(int index) override;
  void changeProgramName(int, const juce::String&) override {}

  void getStateInformation(juce::MemoryBlock& destData) override;
  void setStateInformation(const void* data, int sizeInBytes) override;

  juce::AudioProcessorValueTreeState apvts;
  const cld::LiveState& live() const { return engine.live; }
  int latencyNow() const { return engine.latencySamples(); }

  // TRIGGER pad of the panel (message thread): press = trigger + gate held
  void padPressed()
  {
    engine.trigger();
    padGate = true;
  }
  void padReleased() { padGate = false; }

  // presets (message thread)
  PresetManager presets;
  void loadPreset(int index);
  int savePreset(const juce::String& name); // returns the new index, -1 on failure
  bool deletePreset(int index);
  bool replacePreset(int index); // overwrite a user preset with the current settings
  void initSound();              // every parameter back to its default (FREEZE kept)
  bool isPresetModified() const; // current settings differ from the loaded preset

  // FREEZE is played, not stored: presets neither save nor recall it
  static bool isPerformanceSetting(int id) { return id == cld::freeze; }

private:
  juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
  void handleMidi(const juce::MidiMessage& m);
  void programChangeRealtime(int index); // audio thread
  void handleAsyncUpdate() override;
  std::vector<float> captureValues() const;
  float paramValue(int id) const;
  void pushParams();

  cld::Engine engine;
  std::vector<std::pair<int, std::atomic<float>*>> bindings;
  std::vector<std::pair<int, juce::RangedAudioParameter*>> paramObjs;
  std::vector<float> monoIn;
  std::atomic<int> currentProgram{0};
  std::atomic<int> bankMsb{0};
  std::atomic<bool> padGate{false};
  int heldNotes = 0; // audio thread

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CloudProcessor)
};
