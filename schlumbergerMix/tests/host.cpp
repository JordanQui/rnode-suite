#include <juce_audio_processors/juce_audio_processors.h>
#include <cmath>
#include <cstdio>

int main(int argc,char** argv) {
    if(argc<2) return 2;
    juce::ScopedJuceInitialiser_GUI initialise;
    juce::AudioPluginFormatManager formats;
    juce::addDefaultFormatsToManager(formats);
    juce::OwnedArray<juce::PluginDescription> types;
    for(auto* format : formats.getFormats())
        if(format->getName()=="VST3") format->findAllTypesForFile(types,argv[1]);
    if(types.size()!=1 || types[0]->isInstrument) return 1;
    juce::String error;
    auto effect=formats.createPluginInstance(*types[0],48000,128,error);
    if(!effect) { std::fprintf(stderr,"%s\n",error.toRawUTF8()); return 1; }
    juce::AudioProcessorParameter* bass=nullptr;
    for(auto* param:effect->getParameters())
        if(param->getName(64)=="Bass") bass=param;
    if(!bass || effect->getParameters().size()<14) return 1;
    bass->setValueNotifyingHost(1);
    juce::MemoryBlock preset;
    effect->getStateInformation(preset);
    bass->setValueNotifyingHost(0);
    effect->setStateInformation(preset.getData(),int(preset.getSize()));
    if(std::abs(bass->getValue()-1)>.001) return 1;
    for(int channels : {1,2}) for(double rate : {44100.,96000.,192000.}) {
        effect->setPlayConfigDetails(channels,channels,rate,128);
        effect->prepareToPlay(rate,128);
        if(effect->getLatencySamples()!=(rate<88200 ? 63 : 0)) return 1;
        juce::AudioBuffer<float> buffer(channels,128);
        juce::MidiBuffer midi;
        double energy=0;
        for(int b=0;b<100;++b) {
            for(int c=0;c<channels;++c) for(int i=0;i<128;++i)
                buffer.setSample(c,i,float(.1*std::sin((128*b+i)*.04)));
            effect->processBlock(buffer,midi);
            energy+=buffer.getRMSLevel(0,0,128);
        }
        if(!std::isfinite(energy) || energy<.1) return 1;
        effect->releaseResources();
    }
    std::unique_ptr<juce::AudioProcessorEditor> editor(effect->createEditorIfNeeded());
    if(!editor || editor->getWidth()<400 || editor->getHeight()<200) return 1;
    std::puts("VST3: parameters, state recall, mono/stereo render, latency and editor OK");
}
