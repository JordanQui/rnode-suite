#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

#include "PluginParams.h"
#include "PresetManager.h"
#include "dsp/Engine.h"

class SergeProcessor : public juce::AudioProcessor, private juce::AsyncUpdater, private juce::AudioProcessorValueTreeState::Listener
{
public:
  SergeProcessor();
  ~SergeProcessor() override;
  void prepareToPlay(double, int) override;
  void releaseResources() override {}
  bool isBusesLayoutSupported(const BusesLayout&) const override;
  void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
  juce::AudioProcessorEditor* createEditor() override;
  bool hasEditor() const override { return true; }
  const juce::String getName() const override { return JucePlugin_Name; }
  bool acceptsMidi() const override { return true; }
  bool producesMidi() const override { return false; }
  bool isMidiEffect() const override { return false; }
  double getTailLengthSeconds() const override { return 10.0; }
  int getNumPrograms() override { return std::max(1, presets.size()); }
  int getCurrentProgram() override { return currentProgram.load(); }
  void setCurrentProgram(int index) override { loadPreset(index); }
  const juce::String getProgramName(int index) override { return presets.nameOf(index); }
  void changeProgramName(int, const juce::String&) override {}
  void getStateInformation(juce::MemoryBlock&) override;
  void setStateInformation(const void*, int) override;

  juce::AudioProcessorValueTreeState state;
  juce::MidiKeyboardState keyboard;

  // presets (message thread)
  PresetManager presets;
  void loadPreset(int index);
  void loadProgram(const Program&);
  Program currentProgramData() const;
  int savePreset(const juce::String& name);       // new index, -1 on failure
  bool replacePreset(int index);
  bool deletePreset(int index);
  bool isPresetModified() const;

  // cables: any thread but the audio one
  serge::Patch getPatch() const;
  void setPatch(const serge::Patch&);
  int patchVersion() const { return patchChanged.load(); }
  static juce::String patchToString(const serge::Patch&);
  static serge::Patch patchFromString(const juce::String&);

  // display
  static constexpr int kScopeSize = 1024;
  std::array<std::atomic<float>, kScopeSize> scope{};
  std::atomic<int> scopePos{0};
  std::atomic<float> cpuLoad{0.f};                // share of the block's real time
  std::atomic<int> heldNote{-1};
  float jackLevel(int port) const { return engine.jackLevel[size_t(port)].load(std::memory_order_relaxed); }

private:
  static juce::AudioProcessorValueTreeState::ParameterLayout layout();
  void pullParameters();
  void handleMidi(const juce::MidiMessage&);
  void parameterChanged(const juce::String&, float) override { triggerAsyncUpdate(); }   // unit number
  void handleAsyncUpdate() override;

  serge::Engine engine;
  std::vector<std::atomic<float>*> raw;           // serge::paramList() order
  mutable juce::CriticalSection patchLock;        // never taken by the audio thread
  serge::Patch patch;
  std::atomic<int> patchChanged{0};
  std::atomic<bool> snap{false};
  std::array<float, 128> polyPressure{};
  std::atomic<int> currentProgram{0};
  Program loaded;
  double rate = 0.0;
  int latency = -1, scopeDecim = 0, builtUnit = -1;
  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SergeProcessor)
};
