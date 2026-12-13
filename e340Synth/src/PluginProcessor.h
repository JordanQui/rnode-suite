#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include "MLMTSClient.h"
#include "PresetManager.h"
#include "dsp/Engine.h"
#include "dsp/Tuning.h"

class E340Processor : public juce::AudioProcessor, private juce::MidiKeyboardState::Listener, private juce::Timer
{
public:
  E340Processor();
  ~E340Processor() override;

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
  double getTailLengthSeconds() const override { return 20.0; }

  // MIDI style banks (as in evoPlugin): the host sees the 128 programs of the
  // CURRENT bank, the bank comes from Bank Select (CC0) or from the editor
  static constexpr int kHostPrograms = 128;
  int getNumPrograms() override { return kHostPrograms; }
  int getCurrentProgram() override { return currentIndex.load() % kHostPrograms; }
  int currentPreset() const { return currentIndex.load(); }
  void setCurrentProgram(int index) override;
  const juce::String getProgramName(int index) override;
  void changeProgramName(int, const juce::String&) override {}

  void getStateInformation(juce::MemoryBlock& destData) override;
  void setStateInformation(const void* data, int sizeInBytes) override;

  juce::AudioProcessorValueTreeState apvts;
  juce::MidiKeyboardState keyboardState;
  const e340::LiveState& live() const { return engine.live; }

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
  const e340::TuningResult& tuningInfo() const { return tuningResult; }
  bool mtsMasterConnected() const { return mts.hasMaster(); }

  // settings of the computer and of the controller: the presets leave them alone
  static bool isPerformanceSetting(int id) { return id == e340::oversampling || id == e340::playMode || id == e340::mpeBendRange; }

private:
  juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
  void applyExtras(int presetIndex);
  void bankSelect(int bank);
  void setCurrentIndex(int index)
  {
    currentIndex = index;
    bankMsb = index / kHostPrograms;
  }
  void handleMidi(const juce::MidiMessage& m);
  void programChangeRealtime(int index); // audio thread
  void publishProgram();
  void handleNoteOn(juce::MidiKeyboardState*, int, int, float) override;
  void handleNoteOff(juce::MidiKeyboardState*, int, int, float) override;
  struct KeyEvent { int channel, note; float velocity; };
  static constexpr int keyCapacity = 256;
  std::array<KeyEvent, keyCapacity> keys{};
  juce::AbstractFifo keyQueue{keyCapacity};
  std::atomic<bool> keyOverflow{false};
  std::array<std::atomic<unsigned>, 128> hostKeys{};
  std::array<unsigned, 128> displayedKeys{};
  bool reflectingKeys = false;
  void pushKey(KeyEvent);
  void timerCallback() override;
  template <class T>
  void render(juce::AudioBuffer<T>&, juce::MidiBuffer&);
  std::vector<float> captureValues() const;
  float paramValue(int id) const;

  e340::Engine engine;
  struct Binding
  {
    int id;
    juce::AudioParameterFloat* continuous;
    juce::AudioParameterChoice* choice;
    float minimum;
  };
  std::vector<Binding> bindings;
  std::vector<std::pair<int, juce::RangedAudioParameter*>> paramObjs;
  std::atomic<int> currentIndex{0};   // in the whole list: bank * 128 + program
  std::atomic<int> bankMsb{0};        // bank of the next program change
  std::atomic<int> pendingExtras{-1}; // preset whose Scala files are to be applied
  std::atomic<int> reportedLatency{0}, wantedLatency{0};

  // tuning
  ml::MTSTuning mts;
  juce::String sclText, kbmTextValue;
  int sclVersion = 0, builtSystem = -1, builtRoot = -1, builtSclVersion = -1;
  e340::TuningResult tuningResult;
  juce::SpinLock tuningLock;
  e340::TuningTable pendingTable{};
  std::atomic<int> tableVersion{0};
  int appliedTableVersion = -1; // audio thread
  int mtsPoll = 0;              // audio thread

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(E340Processor)
};
