#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "dsp/Voice.h"

class BouclaProcessor : public juce::AudioProcessor
{
public:
  BouclaProcessor();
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
  double getTailLengthSeconds() const override { return 5.0; }
  int getNumPrograms() override { return 1; }
  int getCurrentProgram() override { return 0; }
  void setCurrentProgram(int) override {}
  const juce::String getProgramName(int) override { return "Default"; }
  void changeProgramName(int, const juce::String&) override {}
  void getStateInformation(juce::MemoryBlock&) override;
  void setStateInformation(const void*, int) override;

  juce::AudioProcessorValueTreeState state;
  juce::MidiKeyboardState keyboard;
  int activeVoiceCount() const { return activeVoices.load(std::memory_order_relaxed); }
  int soundingNote(int i) const { return voices[size_t(i)].currentNote(); }
  bool voiceHeld(int i) const { return voices[size_t(i)].keyHeld(); }
  int voiceMidiChannel(int i) const { return voiceChannel[i]; }
  double voicePitchVoltage(int i) const { return voices[size_t(i)].pitchVoltage(); }
  static constexpr int kScopeSize=1024;
  std::array<std::atomic<float>,kScopeSize> scope{};
  std::atomic<int> scopePos{0};

private:
  static juce::AudioProcessorValueTreeState::ParameterLayout layout();
  float value(const char*) const;
  int selectedQuality() const;
  void updatePatch();
  void midi(const juce::MidiMessage&);
  void noteOn(int channel,int note,float velocity);
  void noteOff(int channel,int note);
  void releaseNote(int channel,int note);
  void allNotesOff();
  void syncMode();
  int selectHeld() const;
  int mode() const { return juce::jlimit(0,2,int(value("playmode"))); }
  int voiceCount() const { return mode()==0?1:juce::jlimit(1,8,int(value("voices"))); }
  bool glideAllowed(bool legato) const;
  void render(double*, int);
  struct Held { int channel=1,note=60; float velocity=.8f; uint64_t order=0; };
  std::array<boucla::Voice, 8> voices;
  std::array<boucla::MidiControllers,16> controllers;
  std::vector<double> scratch;
  uint64_t age[8]{};
  int voiceChannel[8]{};
  Held held[128]{}, deferred[128]{};
  int heldCount=0,deferredCount=0;
  bool sustain=false;
  int lastMode=-1;
  std::atomic<int> activeVoices{0};
  int scopeDecim=0;
  uint64_t tick = 0;
  int currentQuality = 0;
  double rate = 48000.0;
  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BouclaProcessor)
};
