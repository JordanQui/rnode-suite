#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

#include "PluginParams.h"
#include "PresetManager.h"
#include "dsp/Engine.h"

class EmsProcessor : public juce::AudioProcessor
{
public:
  EmsProcessor();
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
  void loadValues(const std::vector<float>&);
  std::vector<float> currentValues() const;
  int savePreset(const juce::String& name);       // new index, -1 on failure
  bool replacePreset(int index);
  bool deletePreset(int index);
  bool isPresetModified() const;
  static bool isInstrumentParam(const std::string& id);   // profile, seed: kept across presets

  // matrix pins of the whole extended matrix (message thread): the AKS block
  // goes through the host parameters, the rest through the state slots
  int getPin(int row, int col) const;
  void setPin(int row, int col, int value);
  float getPinAmount(int row, int col) const;
  void setPinAmount(int row, int col, float amount);
  int slotVersion() const { return slotsChanged.load(); }

  // display
  static constexpr int kScopeSize = 1024;
  std::array<std::atomic<float>, kScopeSize> scope{};
  std::atomic<int> scopePos{0};
  std::atomic<float> cpuLoad{0.f};               // share of the block's real time
  std::atomic<int> heldNote{-1};

private:
  static juce::AudioProcessorValueTreeState::ParameterLayout layout();
  void pullParameters();
  void handleMidi(const juce::MidiMessage&);

  ems::Engine engine;
  std::vector<std::atomic<float>*> raw;           // ems::paramList() order
  std::unique_ptr<std::atomic<float>[]> slots;    // ems::stateSlots() order
  size_t nSlots = 0;
  std::atomic<int> slotsChanged{0};
  int nKnobs = 0, iGlobal = 0, iPin = 0, iCtl = 0, iExt = 0;
  std::array<float, 128> polyPressure{};
  std::atomic<int> currentProgram{0};
  std::vector<float> loadedValues;
  double rate = 48000.0;
  int latency = -1, scopeDecim = 0;
  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EmsProcessor)
};
