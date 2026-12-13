#include <juce_audio_utils/juce_audio_utils.h>
#include "Snare.h"

namespace {
using namespace juce;
using State = AudioProcessorValueTreeState;
State::ParameterLayout parameters() {
    State::ParameterLayout layout;
    auto add = [&](const char* id, const char* name, NormalisableRange<float> range,
                   float initial, const char* unit) {
        layout.add(std::make_unique<AudioParameterFloat>(ParameterID{id,1}, String::fromUTF8(name), range, initial,
                   AudioParameterFloatAttributes{}.withLabel(unit)));
    };
    NormalisableRange<float> pitch(80, 720, .1f);
    pitch.setSkewForCentre(240);
    add("centre","Centre tonal",pitch,240,"Hz");
    add("stick","Volume baguette",{0,200,.1f},100,"%");
    add("hardness","Dureté de l'olive",{0,100,.1f},65,"%");
    add("wires","Volume du timbre",{0,200,.1f},100,"%");
    return layout;
}

class Processor final : public AudioProcessor {
public:
    Processor() : AudioProcessor(BusesProperties().withOutput("Output",AudioChannelSet::stereo(),true)) {}
    State state{*this,nullptr,"Acousnr",parameters()};
    std::atomic<bool> preview{false};
    const String getName() const override { return "Acousnr"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return model::frames*model::hop; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const String getProgramName(int) override { return {}; }
    void changeProgramName(int,const String&) override {}
    bool hasEditor() const override { return true; }
    AudioProcessorEditor* createEditor() override;
    bool isBusesLayoutSupported(const BusesLayout& layout) const override {
        auto out = layout.getMainOutputChannelSet();
        return out == AudioChannelSet::mono() || out == AudioChannelSet::stereo();
    }
    void prepareToPlay(double rate,int) override {
        voices = {};
        cursor = 0;
        for (auto* gain : {&stickLevel,&wireLevel}) gain->reset(rate,.006);
        stickLevel.setCurrentAndTargetValue(stick->load()*.01f);
        wireLevel.setCurrentAndTargetValue(wires->load()*.01f);
    }
    void releaseResources() override { voices = {}; }
    void processBlock(AudioBuffer<float>& buffer, MidiBuffer& midi) override {
        ScopedNoDenormals guard;
        buffer.clear();
        snare::Settings p{centre->load(),stick->load()*.01f,hardness->load()*.01f,wires->load()*.01f};
        for (auto& v : voices) if (v.active) v.tune(p.centre);
        stickLevel.setTargetValue(p.stick);
        wireLevel.setTargetValue(p.wires);
        auto hit = [&](float velocity) {
            seed = 1664525u*seed+1013904223u;
            voices[cursor].hit(getSampleRate(),velocity,p,seed);
            cursor = (cursor+1)%voices.size();
        };
        if (preview.exchange(false)) hit(1);
        int offset = 0;
        auto renderTo = [&](int end) {
            for (; offset<end; ++offset) {
                float sum = 0, direct = stickLevel.getNextValue(), wire = wireLevel.getNextValue();
                for (auto& v : voices) if (v.active) sum += v.next(direct,wire);
                buffer.setSample(0,offset,.85f*sum);
            }
        };
        for (const auto event : midi) {
            renderTo(jlimit(0,buffer.getNumSamples(),event.samplePosition));
            const auto msg = event.getMessage();
            if (msg.isNoteOn()) hit(msg.getFloatVelocity());
            if (msg.isAllSoundOff() || msg.isAllNotesOff()) voices = {};
        }
        renderTo(buffer.getNumSamples());
        if (buffer.getNumChannels()>1)
            buffer.copyFrom(1,0,buffer,0,0,buffer.getNumSamples());
        midi.clear();
    }
    void getStateInformation(MemoryBlock& dest) override {
        if (auto xml = state.copyState().createXml()) copyXmlToBinary(*xml,dest);
    }
    void setStateInformation(const void* data,int bytes) override {
        if (auto xml = getXmlFromBinary(data,bytes); xml && xml->hasTagName("Acousnr"))
            state.replaceState(ValueTree::fromXml(*xml));
    }
private:
    std::atomic<float>* centre = state.getRawParameterValue("centre");
    std::atomic<float>* stick = state.getRawParameterValue("stick");
    std::atomic<float>* hardness = state.getRawParameterValue("hardness");
    std::atomic<float>* wires = state.getRawParameterValue("wires");
    SmoothedValue<float> stickLevel,wireLevel;
    std::array<snare::Voice,12> voices{};
    size_t cursor = 0;
    uint32_t seed = 7907;
};

class Editor final : public AudioProcessorEditor {
public:
    explicit Editor(Processor& processor) : AudioProcessorEditor(processor), panel(processor) {
        addAndMakeVisible(panel);
        addAndMakeVisible(strike);
        strike.onClick = [&processor] { processor.preview.store(true); };
        setSize(440,panel.getHeight()+52);
    }
    void resized() override {
        auto area = getLocalBounds();
        strike.setBounds(area.removeFromBottom(52).reduced(12,7));
        panel.setBounds(area);
    }
private:
    GenericAudioProcessorEditor panel;
    TextButton strike{"Frapper"};
};
AudioProcessorEditor* Processor::createEditor() { return new Editor(*this); }
}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Processor; }
