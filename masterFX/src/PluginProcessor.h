#pragma once

#include <array>
#include <atomic>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

#include "dsp/Engine.h"
#include "dsp/Presets.h"

// Stereo master bus effect. The engine runs oversampled with a linear phase
// filter: its latency is reported to the host (and follows the OVERSAMPLING
// setting), the bypassed path is delayed by the same amount.
class MasterProcessor : public juce::AudioProcessor, private juce::AsyncUpdater
{
public:
  MasterProcessor();
  ~MasterProcessor() override;

  void prepareToPlay(double sampleRate, int samplesPerBlock) override;
  void releaseResources() override {}
  bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
  void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
  void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

  juce::AudioProcessorEditor* createEditor() override;
  bool hasEditor() const override { return true; }

  const juce::String getName() const override { return JucePlugin_Name; }
  bool acceptsMidi() const override { return false; }
  bool producesMidi() const override { return false; }
  bool isMidiEffect() const override { return false; }
  double getTailLengthSeconds() const override { return 2.0; }

  int getNumPrograms() override { return int(mfx::factoryPrograms().size()); }
  int getCurrentProgram() override { return currentProgram.load(); }
  void setCurrentProgram(int index) override;
  const juce::String getProgramName(int index) override;
  void changeProgramName(int, const juce::String&) override {}

  void getStateInformation(juce::MemoryBlock& destData) override;
  void setStateInformation(const void* data, int sizeInBytes) override;

  juce::AudioProcessorValueTreeState apvts;
  const mfx::LiveState& live() const { return engine.live; }
  mfx::LiveState& liveState() { return engine.live; }
  int latencyNow() const { return reportedLatency.load(); }

  // message thread helpers
  juce::RangedAudioParameter* param(int id) const { return paramObjs[size_t(id)]; }
  float get(int id) const;
  void set(int id, float value);
  void loadProgram(int index);
  bool isProgramModified() const;

private:
  static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
  void handleAsyncUpdate() override;
  void pushParams();

  mfx::Engine engine;
  std::vector<std::atomic<float>*> raw;
  std::vector<juce::RangedAudioParameter*> paramObjs;
  std::atomic<int> currentProgram{0};
  std::atomic<int> pendingProgram{-1};
  std::atomic<int> reportedLatency{0};

  // bypass: the dry signal delayed by the latency
  std::array<std::vector<float>, 2> bypassLine;
  int bypassPos = 0;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MasterProcessor)
};
