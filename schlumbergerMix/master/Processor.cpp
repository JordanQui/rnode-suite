#include "Processor.h"
#include <cmath>

namespace airnode {
namespace {
juce::AudioProcessorValueTreeState::ParameterLayout layout() {
    juce::AudioProcessorValueTreeState::ParameterLayout result;
    auto gain = [&](const char* id, const char* name, float low, float high) {
        result.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id,1}, name,
            juce::NormalisableRange<float>(low, high, 0.1f), 0.f,
            juce::AudioParameterFloatAttributes().withLabel("dB")));
    };
    gain("trim", "Input trim", -24, 24);
    gain("fader", "Master fader", -80, 10);
    for (auto [id,name] : {std::pair{"mono","Mono"}, {"mute","Mute"}, {"bypass","Bypass"}})
        result.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{id,1},name,false));
    return result;
}
}

Master::Master() : AudioProcessor(BusesProperties().withInput("Bus", juce::AudioChannelSet::stereo(), true)
    .withOutput("Master", juce::AudioChannelSet::stereo(), true)), state(*this,nullptr,"MasterState",layout()) {}

bool Master::isBusesLayoutSupported(const BusesLayout& buses) const {
    return buses.getMainInputChannelSet() == juce::AudioChannelSet::stereo() &&
           buses.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

StripParameters Master::parameters(bool bypass) const {
    StripParameters p;
    p.inputDb = trimValue->load();
    p.faderDb = faderValue->load();
    if (p.faderDb <= -80) p.faderDb = -std::numeric_limits<double>::infinity();
    p.bypass = bypass;
    return p;
}

static float linearGain(const StripParameters& p) {
    return p.bypass ? 1.f : static_cast<float>(std::pow(10., (p.inputDb+p.faderDb)/20.));
}

void Master::prepareToPlay(double rate, int) {
    const bool bypass = bypassValue->load() > .5f;
    const auto initial = parameters(bypass);
    circuitReady = circuit.prepare(rate, 1, initial, ChannelStrip::SignalPath::tmp5325);
    fallbackGain.reset(rate, .005);
    fallbackGain.setCurrentAndTargetValue(linearGain(initial));
    setLatencySamples(circuitReady ? circuit.latencySamples() : 0);
    monoAmount.reset(rate, .005);
    outputGain.reset(rate, .005);
    monoAmount.setCurrentAndTargetValue(!bypass && monoValue->load() > .5f);
    outputGain.setCurrentAndTargetValue(bypass || muteValue->load() < .5f);
    envelopes = {};
    for (auto& peak : peaks) peak.store(0);
    release = static_cast<float>(std::exp(-1. / (.4 * rate)));
}

void Master::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) {
    render(audio, bypassValue->load() > .5f);
}
void Master::processBlockBypassed(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) {
    render(audio,true);
}
void Master::render(juce::AudioBuffer<float>& audio, bool bypass) {
    juce::ScopedNoDenormals noDenormals;
    auto* l = audio.getWritePointer(0);
    auto* r = audio.getWritePointer(1);
    const auto p = parameters(bypass);
    if (circuitReady) {
        circuit.setParameters(p);
        circuit.process(l,r,audio.getNumSamples());
    } else {
        fallbackGain.setTargetValue(linearGain(p));
    }
    monoAmount.setTargetValue(!bypass && monoValue->load() > .5f);
    outputGain.setTargetValue(bypass || muteValue->load() < .5f);
    for (int i=0; i<audio.getNumSamples(); ++i) {
        const float side = .5f*(r[i]-l[i])*monoAmount.getNextValue();
        const float gain = outputGain.getNextValue() * (circuitReady ? 1.f : fallbackGain.getNextValue());
        l[i] = (l[i]+side)*gain;
        r[i] = (r[i]-side)*gain;
        envelopes[0] = std::max(std::abs(l[i]), envelopes[0]*release);
        envelopes[1] = std::max(std::abs(r[i]), envelopes[1]*release);
    }
    for (size_t c=0; c<2; ++c) peaks[c].store(envelopes[c],std::memory_order_relaxed);
}

void Master::getStateInformation(juce::MemoryBlock& block) {
    if (auto xml = state.copyState().createXml()) copyXmlToBinary(*xml,block);
}
void Master::setStateInformation(const void* data, int bytes) {
    if (auto xml = getXmlFromBinary(data,bytes); xml && xml->hasTagName(state.state.getType()))
        state.replaceState(juce::ValueTree::fromXml(*xml));
}
}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new airnode::Master(); }
