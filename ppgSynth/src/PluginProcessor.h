#pragma once

#include <array>
#include <atomic>
#include <memory>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include "MLMTSClient.h"
#include "PresetManager.h"
#include "dsp/Engine.h"
#include "dsp/Tuning.h"
#include "dsp/Wavetables.h"

class PpgProcessor : public juce::AudioProcessor, private juce::AsyncUpdater, private juce::Timer
{
public:
  PpgProcessor();
  ~PpgProcessor() override;

  void prepareToPlay(double sampleRate, int samplesPerBlock) override;
  void releaseResources() override {}
  bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
  // the engine runs in 64 bit; a 32 bit host buffer goes through a double scratch
  bool supportsDoublePrecisionProcessing() const override { return true; }
  void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
  void processBlock(juce::AudioBuffer<double>&, juce::MidiBuffer&) override;

  juce::AudioProcessorEditor* createEditor() override;
  bool hasEditor() const override { return true; }

  const juce::String getName() const override { return JucePlugin_Name; }
  bool acceptsMidi() const override { return true; }
  bool producesMidi() const override { return false; }
  bool isMidiEffect() const override { return false; }
  double getTailLengthSeconds() const override { return 8.0; }

  // fixed program count for the host (see evoPlugin)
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
  const ppg::LiveState& live() const { return engine.live; }

  // ---- wavetables (message thread) ----------------------------------------------
  // the bank of the selected table is built here and handed to the audio thread
  void rebuildBank(bool force = false);
  const ppg::WaveBank* currentBank() const { return pool.empty() ? nullptr : pool.back().get(); }
  int bankVersion() const { return bankCounter; }
  int poolSize() const { return int(pool.size()); } // tests
  bool importWavetable(const juce::File& f);         // selects the User table
  bool setUserTable(const ppg::RawTable& t);
  bool hasUserTable() const { return userValid; }
  juce::String userTableName() const { return juce::String(userTable.name); }
  juce::String importError() const { return lastImportError; }
  static juce::String encodeTable(const ppg::RawTable& t);
  static bool decodeTable(const juce::String& s, const juce::String& name, ppg::RawTable& out);

  // ---- presets (message thread) ------------------------------------------------
  PresetManager presets;
  void loadProgram(int index);
  int savePreset(const juce::String& name);
  bool replacePreset(int index);
  bool deletePreset(int index);
  bool isPresetModified() const;
  void initSound();

  // ---- microtuning (message thread), as in evoPlugin ----------------------------
  void rebuildTuning();
  void setScala(const juce::String& scl, const juce::String& kbm);
  const juce::String& scalaText() const { return sclText; }
  const juce::String& kbmText() const { return kbmTextValue; }
  const ppg::TuningResult& tuningInfo() const { return tuningResult; }
  int tuningInfoVersion() const { return tuningInfoCounter; }
  bool mtsMasterConnected() const { return mts.hasMaster(); }
  juce::String mtsScaleName() const { return juce::String(mts.scaleName()); }

  // ---- parameter helpers (message thread) ---------------------------------------
  juce::RangedAudioParameter* param(int id) const { return paramObjs[size_t(id)]; }
  double get(int id) const; // JUCE parameters are 32 bit: float only at that boundary
  void set(int id, double value);

private:
  static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
  void handleMidi(const juce::MidiMessage& m);
  template <typename T> void processAudio(juce::AudioBuffer<T>& buffer, juce::MidiBuffer& midi);
  template <typename T> void render(T* L, T* R, int n);
  void handleAsyncUpdate() override;
  void timerCallback() override;
  void reportLatency();
  static bool isPerformanceSetting(int id) { return id == ppg::oversampling || id == ppg::volume; }
  std::vector<double> captureValues() const;
  void programChangeFromMidi(int index);
  juce::String userTableText() const; // "" when the User table is not selected
  void collectGarbage();

  // banks: the newest is pool.back(); the audio thread takes `pending` and
  // publishes the sequence number it plays, older entries are then freed
  std::vector<std::unique_ptr<ppg::WaveBank>> pool;
  std::atomic<ppg::WaveBank*> pending{nullptr};
  std::atomic<unsigned long long> inUseSeq{0};
  unsigned long long seqCounter = 0;
  int builtTable = -1, builtUserVersion = -1, bankCounter = 0;
  ppg::RawTable userTable;
  bool userValid = false;
  int userVersion = 0;
  juce::String lastImportError;

  ppg::Engine engine;
  std::vector<std::atomic<float>*> raw;
  std::vector<juce::RangedAudioParameter*> paramObjs;
  std::atomic<int> currentProgram{0};
  std::atomic<int> pendingProgram{-1};
  std::atomic<int> bankMsb{0};

  // tuning
  ml::MTSTuning mts;
  juce::String sclText, kbmTextValue;
  int sclVersion = 0, builtSystem = -1, builtRoot = -1, builtSclVersion = -1;
  ppg::TuningResult tuningResult;
  int tuningInfoCounter = 0;
  juce::SpinLock tuningLock;
  ppg::TuningTable pendingTable{};
  std::atomic<int> tableVersion{0};
  int appliedTableVersion = -1; // audio thread
  int mtsPoll = 0;              // audio thread
  static constexpr size_t kScratch = 512;
  std::vector<double> scratchL, scratchR; // 32 bit host buffers (audio thread)

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PpgProcessor)
};
