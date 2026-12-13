#pragma once

#include <array>
#include <memory>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include "MLMTSClient.h"
#include "PresetManager.h"
#include "dsp/Curve.h"
#include "dsp/Engine.h"
#include "dsp/Tuning.h"

class MetaProcessor : public juce::AudioProcessor, private juce::AsyncUpdater, private juce::Timer
{
public:
  MetaProcessor();
  ~MetaProcessor() override;

  void prepareToPlay(double sampleRate, int samplesPerBlock) override;
  void releaseResources() override {}
  bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
  void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

  juce::AudioProcessorEditor* createEditor() override;
  bool hasEditor() const override { return true; }

  const juce::String getName() const override { return JucePlugin_Name; }
  bool acceptsMidi() const override { return true; }
  bool producesMidi() const override { return false; }
  bool isMidiEffect() const override { return false; }
  double getTailLengthSeconds() const override { return 8.0; }

  // the host sees a fixed number of programs (see evoPlugin: hosts convert
  // program numbers with the count read when the plug-in was loaded)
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
  const meta::LiveState& live() const { return engine.live; }

  // drawn curves (message thread)
  const meta::CurvePoints& curve(int fader) const { return shapes[size_t(fader)]; }
  void setCurve(int fader, meta::CurvePoints pts);
  int curvesVersion() const { return curveCounter; } // changes with any curve

  // presets (message thread)
  PresetManager presets;
  void loadProgram(int index);
  int savePreset(const juce::String& name); // returns the new index, -1 on failure
  bool replacePreset(int index);            // overwrite a user preset with the current sound
  bool deletePreset(int index);
  bool isPresetModified() const;            // current sound differs from the loaded preset
  void initSound();

  // microtuning (message thread), as in evoPlugin
  void rebuildTuning();
  void setScala(const juce::String& scl, const juce::String& kbm);
  const juce::String& scalaText() const { return sclText; }
  const juce::String& kbmText() const { return kbmTextValue; }
  const meta::TuningResult& tuningInfo() const { return tuningResult; }
  int tuningInfoVersion() const { return tuningInfoCounter; }
  bool mtsMasterConnected() const { return mts.hasMaster(); }
  juce::String mtsScaleName() const { return juce::String(mts.scaleName()); }

  // parameter helpers (message thread)
  juce::RangedAudioParameter* param(int id) const { return paramObjs[size_t(id)]; }
  float get(int id) const;
  void set(int id, float value);

private:
  static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
  void handleMidi(const juce::MidiMessage& m);
  void handleAsyncUpdate() override;
  // not recalled by presets nor reset by INIT
  static bool isPerformanceSetting(int id) { return id == meta::oversampling || id == meta::volume; }
  std::vector<float> captureValues() const;
  void programChangeFromMidi(int index); // audio thread
  void timerCallback() override;
  void reportLatency();
  bool presetScala(const MetaPreset& pr) const;

  meta::Engine engine;
  std::unique_ptr<meta::CurveTables> tables;
  std::array<meta::CurvePoints, meta::kNumFaders> shapes;
  int curveCounter = 0;
  std::vector<std::atomic<float>*> raw;
  std::vector<juce::RangedAudioParameter*> paramObjs;
  std::atomic<int> currentProgram{0};
  std::atomic<int> pendingProgram{-1};
  std::atomic<int> bankMsb{0};

  // tuning
  ml::MTSTuning mts;
  juce::String sclText, kbmTextValue;
  int sclVersion = 0, builtSystem = -1, builtRoot = -1, builtSclVersion = -1;
  meta::TuningResult tuningResult;
  int tuningInfoCounter = 0;
  juce::SpinLock tuningLock;
  meta::TuningTable pendingTable{};
  std::atomic<int> tableVersion{0};
  int appliedTableVersion = -1; // audio thread
  int mtsPoll = 0;              // audio thread

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MetaProcessor)
};
