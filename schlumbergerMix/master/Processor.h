#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "dsp/ChannelStrip.h"

namespace airnode {
class Master final : public juce::AudioProcessor {
public:
    Master();
    void prepareToPlay(double, int) override;
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return state.getParameter("bypass"); }
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    const juce::String getName() const override { return "Schlumberger Master"; }
    double getTailLengthSeconds() const override { return 2; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;
    juce::AudioProcessorValueTreeState state;
    std::array<std::atomic<float>,2> peaks{};
private:
    void render(juce::AudioBuffer<float>&, bool);
    StripParameters parameters(bool) const;
    ChannelStrip circuit;
    std::atomic<float>* trimValue = state.getRawParameterValue("trim");
    std::atomic<float>* faderValue = state.getRawParameterValue("fader");
    std::atomic<float>* monoValue = state.getRawParameterValue("mono");
    std::atomic<float>* muteValue = state.getRawParameterValue("mute");
    std::atomic<float>* bypassValue = state.getRawParameterValue("bypass");
    juce::SmoothedValue<float> monoAmount, outputGain, fallbackGain;
    std::array<float,2> envelopes{};
    float release{};
    bool circuitReady{};
};
}
