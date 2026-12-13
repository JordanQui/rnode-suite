#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include "MLMTSClient.h"
#include "PresetManager.h"
#include "TapeLibrary.h"
#include "dsp/Engine.h"
#include "dsp/Tuning.h"

class MelowProcessor : public juce::AudioProcessor, private juce::AsyncUpdater, private juce::Timer
{
public:
  MelowProcessor();
  ~MelowProcessor() override;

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
  bool supportsMPE() const override { return true; } // as an AU, Live then plays it in MPE by itself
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
  juce::MidiKeyboardState keyboardState;
  const mlt::LiveState& live() const { return engine.live; }

  // tapes (message thread)
  const TapeLoader& tapes() const { return loader; }
  juce::String tapeFolder(int track) const;
  void setTapeFolder(int track, const juce::String& path); // user tape of a track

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
  const mlt::TuningResult& tuningInfo() const { return tuningResult; }
  bool mtsMasterConnected() const { return mts.hasMaster(); }

  // settings of the computer and of the controller: the presets leave them alone
  static bool isPerformanceSetting(int id) { return id == mlt::oversampling || id == mlt::playMode || id == mlt::mpeBendRange; }

private:
  juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
  void requestTapes(); // compares the panel with what is loaded (not realtime)
  void applyExtras(int presetIndex);
  TapeFolders usedFolders(const std::vector<float>& values) const;
  void handleMidi(const juce::MidiMessage& m);
  void programChangeRealtime(int index); // audio thread
  void handleAsyncUpdate() override;
  void timerCallback() override;
  void reportLatency();
  template <class T>
  void render(juce::AudioBuffer<T>&, juce::MidiBuffer&);
  std::vector<float> captureValues() const;
  float paramValue(int id) const;

  mlt::Engine engine;
  std::vector<std::pair<int, std::atomic<float>*>> bindings;
  std::vector<std::pair<int, juce::RangedAudioParameter*>> paramObjs;
  std::atomic<int> currentProgram{0};
  std::atomic<int> bankMsb{0};
  std::atomic<int> pendingExtras{-1}; // program whose Scala and folders are to be applied
  std::array<juce::String, 3> folders;
  mutable juce::CriticalSection folderLock;

  // tuning
  ml::MTSTuning mts;
  juce::String sclText, kbmTextValue;
  int sclVersion = 0, builtSystem = -1, builtRoot = -1, builtSclVersion = -1;
  mlt::TuningResult tuningResult;
  juce::SpinLock tuningLock;
  mlt::TuningTable pendingTable{};
  std::atomic<int> tableVersion{0};
  int appliedTableVersion = -1; // audio thread
  int mtsPoll = 0;              // audio thread

  TapeLoader loader; // last: its thread stops first

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MelowProcessor)
};
