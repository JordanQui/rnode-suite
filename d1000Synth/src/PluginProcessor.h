#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include "PresetManager.h"
#include "dsp/Engine.h"

// D-1K: the four voices of the D-1000 as MIDI pads. Main output = the tube
// preamp mix (mono on both channels); four optional aux outputs = the direct
// voice outputs of the hardware.
class D1kProcessor : public juce::AudioProcessor, private juce::AsyncUpdater, private juce::Timer
{
public:
  D1kProcessor();
  ~D1kProcessor() override;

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
  double getTailLengthSeconds() const override { return 4.0; }

  static constexpr int kHostPrograms = 128;
  int getNumPrograms() override { return kHostPrograms; }
  int getCurrentProgram() override { return currentProgram.load(); }
  void setCurrentProgram(int index) override;
  const juce::String getProgramName(int index) override;
  void changeProgramName(int, const juce::String&) override {}

  void getStateInformation(juce::MemoryBlock& destData) override;
  void setStateInformation(const void* data, int sizeInBytes) override;

  juce::AudioProcessorValueTreeState apvts;
  const d1k::LiveState& live() const { return engine.live; }

  // pads of the editor (message thread): velocity 0..1
  void hitFromUi(int voice, float velocity);
  // MIDI learn of a voice's note: the next note-on is assigned to it
  void learnNote(int voice) { learnVoice = voice; }
  int learningVoice() const { return learnVoice.load(); }

  // presets (message thread)
  PresetManager presets;
  void loadPreset(int index);
  int savePreset(const juce::String& name);
  bool deletePreset(int index);
  bool replacePreset(int index);
  void initSound();
  bool isPresetModified() const;

  // not stored in presets: the pad mapping and the engine settings follow
  // the project, not the kit
  static bool isPerformanceSetting(int id)
  {
    return id == d1k::oversampling || id == d1k::d1Note || id == d1k::d2Note || id == d1k::snNote || id == d1k::cyNote;
  }

  void applyPendingUpdates() { handleUpdateNowIfNeeded(); } // tests

private:
  static BusesProperties buses();
  static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
  void programChangeRealtime(int index);
  void handleAsyncUpdate() override;
  void timerCallback() override { reportLatency(); } // the oversampling setting moves it
  void reportLatency();
  std::vector<float> captureValues() const;
  float paramValue(int id) const;

  d1k::Engine engine;
  std::vector<std::pair<int, std::atomic<float>*>> bindings;
  std::vector<std::pair<int, juce::RangedAudioParameter*>> paramObjs;
  std::atomic<int> currentProgram{0};
  std::atomic<int> bankMsb{0};
  std::array<std::atomic<float>, d1k::kNumVoices> pendingPad{}; // velocity, 0 = none
  std::atomic<int> learnVoice{-1};
  std::atomic<int> learnedNote{-1}, learnedVoice{-1};
  std::vector<float> auxBuf[d1k::kNumVoices];

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(D1kProcessor)
};
