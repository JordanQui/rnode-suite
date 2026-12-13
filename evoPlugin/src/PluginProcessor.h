#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include "MLMTSClient.h"
#include "PresetManager.h"
#include "dsp/Tuning.h"
#include "dsp/EvolverEngine.h"

class EvoProcessor : public juce::AudioProcessor, private juce::AsyncUpdater, private juce::Timer
{
public:
  EvoProcessor();
  ~EvoProcessor() override;

  void prepareToPlay(double sampleRate, int samplesPerBlock) override;
  void releaseResources() override {}
  bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
  void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
  void processBlock(juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
  bool supportsDoublePrecisionProcessing() const override { return true; }

  juce::AudioProcessorEditor* createEditor() override;
  bool hasEditor() const override { return true; }

  const juce::String getName() const override { return JucePlugin_Name; }
  bool acceptsMidi() const override { return true; }
  bool producesMidi() const override { return false; }
  bool isMidiEffect() const override { return false; }
  double getTailLengthSeconds() const override { return 2.0; }

  // MIDI style banks: the host sees the 128 programs of the CURRENT bank, the
  // bank comes from Bank Select (CC0) or from the preset picked in the editor
  static constexpr int kHostPrograms = 128;
  int getNumPrograms() override;
  int getCurrentProgram() override { return currentIndex.load() % kHostPrograms; }
  int currentPreset() const { return currentIndex.load(); } // in the whole list: bank * 128 + program
  void setCurrentProgram(int index) override;
  const juce::String getProgramName(int index) override;
  void changeProgramName(int, const juce::String&) override {}

  void getStateInformation(juce::MemoryBlock& destData) override;
  void setStateInformation(const void* data, int sizeInBytes) override;

  juce::AudioProcessorValueTreeState apvts;
  juce::MidiKeyboardState keyboardState;
  const evo::LiveState& live() const { return engine.live; }

  // presets (message thread)
  PresetManager presets;
  void loadPreset(int index);
  int savePreset(const juce::String& name); // returns the new index, -1 on failure
  bool deletePreset(int index);
  bool replacePreset(int index);       // overwrite with the current sound
  void initSound();                    // every sound parameter back to its default
  bool isPresetModified() const;       // current sound differs from the loaded preset
  int currentBank() const { return bankMsb.load(); }

  // microtuning (message thread)
  void rebuildTuning();
  void setScala(const juce::String& scl, const juce::String& kbm);
  const juce::String& scalaText() const { return sclText; }
  const juce::String& kbmText() const { return kbmTextValue; }
  const evo::TuningResult& tuningInfo() const { return tuningResult; }
  int tuningInfoVersion() const { return tuningInfoCounter; }
  bool mtsMasterConnected() const { return mts.hasMaster(); }
  juce::String mtsScaleName() const { return juce::String(mts.scaleName()); }

private:
  static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
  void handleMidi(const juce::MidiMessage& m);
  // shared by the float and double entry points; render(pos, len) writes
  // engine output for samples [pos, pos + len) into the host buffer
  template <typename Render>
  void processCommon(int n, juce::MidiBuffer& midi, Render&& render);
  juce::AudioBuffer<float> scratch; // engine output for the 64-bit path
  void programChangeRealtime(int index); // audio thread
  void bankSelect(int bank);
  void handleAsyncUpdate() override;
  std::vector<int> captureValues() const;
  // not recalled by presets nor reset by INIT
  static bool isPerformanceSetting(int id) { return id == evo::mpeBendRange || id == evo::oversampling; }

  evo::EvolverEngine engine;
  static bool isHidden(const evo::ParamDef& d);
  std::vector<std::pair<int, std::atomic<float>*>> bindings;
  std::vector<std::pair<int, juce::RangedAudioParameter*>> paramObjs;
  void setCurrentIndex(int index)
  {
    currentIndex = index;
    bankMsb = index / kHostPrograms;
  }
  std::atomic<int> currentIndex{0};
  std::atomic<int> bankMsb{0}; // bank of the next program change
  std::atomic<int> pendingScalaProgram{-1};

  // tuning
  void timerCallback() override;
  void reportLatency();
  int paramInt(int id) const;
  ml::MTSTuning mts;
  juce::String sclText, kbmTextValue;
  int sclVersion = 0, builtSystem = -1, builtRoot = -1, builtSclVersion = -1;
  evo::TuningResult tuningResult;
  int tuningInfoCounter = 0;
  juce::SpinLock tuningLock;
  evo::TuningTable pendingTable{};
  std::atomic<int> tableVersion{0};
  int appliedTableVersion = -1; // audio thread
  int mtsPoll = 0;              // audio thread

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EvoProcessor)
};
