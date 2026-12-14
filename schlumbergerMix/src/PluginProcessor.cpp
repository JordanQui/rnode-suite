#include "dsp/ChannelStrip.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <limits>

namespace {
using namespace juce;
using Tree = AudioProcessorValueTreeState;
constexpr const char* ids[]{"input","fader","lowcut","highcut","noise","variation","bypass",
                            "bass","presence","treble","bassFreq","presenceFreq","trebleFreq","eqOut"};
static_assert(std::atomic<float>::is_always_lock_free && std::atomic<int>::is_always_lock_free);

Tree::ParameterLayout layout() {
    Tree::ParameterLayout result;
    result.add(std::make_unique<AudioParameterFloat>(ParameterID{ids[0],1},"Input",
        NormalisableRange<float>{-60,36,.1f},0,AudioParameterFloatAttributes{}.withLabel("dB")));
    result.add(std::make_unique<AudioParameterFloat>(ParameterID{ids[1],1},"Fader",
        NormalisableRange<float>{-90,10,.1f},0,AudioParameterFloatAttributes{}.withLabel("dB")
        .withStringFromValueFunction([](float db,int){return db<=-90 ? String("-inf") : String(db,1);})));
    result.add(std::make_unique<AudioParameterChoice>(ParameterID{ids[2],1},"Low cut",
        StringArray{"Off","40 Hz","80 Hz","120 Hz"},0));
    result.add(std::make_unique<AudioParameterChoice>(ParameterID{ids[3],1},"High cut",
        StringArray{"Off","6 kHz","12 kHz"},0));
    for (int i=4; i<7; ++i)
        result.add(std::make_unique<AudioParameterBool>(ParameterID{ids[i],1},
            StringArray{"LF356 noise","Component variation","Bypass"}[i-4],false));
    const StringArray levels{"-12 dB","-9 dB","-6 dB","-3 dB","0 dB","+3 dB","+6 dB","+9 dB","+12 dB"};
    for (int i=7;i<=9;++i)
        result.add(std::make_unique<AudioParameterChoice>(ParameterID{ids[i],1},
            StringArray{"Bass","Presence","Treble"}[i-7],levels,4));
    result.add(std::make_unique<AudioParameterChoice>(ParameterID{ids[10],1},"Bass frequency",
        StringArray{"50 Hz","100 Hz"},0));
    result.add(std::make_unique<AudioParameterChoice>(ParameterID{ids[11],1},"Presence frequency",
        StringArray{"700 Hz","1.2 kHz","2 kHz","2.8 kHz","4 kHz","5.6 kHz"},2));
    result.add(std::make_unique<AudioParameterChoice>(ParameterID{ids[12],1},"Treble frequency",
        StringArray{"6 kHz","12 kHz"},0));
    result.add(std::make_unique<AudioParameterBool>(ParameterID{ids[13],1},"Equalizer out (S8)",false));
    return result;
}

class StripEditor final : public AudioProcessorEditor {
public:
    StripEditor(AudioProcessor& processor, Tree& parameters) : AudioProcessorEditor(processor) {
        theme.setColour(Slider::rotarySliderFillColourId,pink);
        theme.setColour(Slider::thumbColourId,cyan);
        theme.setColour(Slider::trackColourId,pink);
        theme.setColour(ComboBox::backgroundColourId,Colour(0xff18181f));
        theme.setColour(ToggleButton::tickColourId,cyan);
        setLookAndFeel(&theme);
        input.setSliderStyle(Slider::RotaryHorizontalVerticalDrag);
        fader.setSliderStyle(Slider::LinearVertical);
        for(auto* slider : {&input,&fader}) {
            slider->setTextBoxStyle(Slider::TextBoxBelow,false,78,22);
            slider->setDoubleClickReturnValue(true,0);
            addAndMakeVisible(*slider);
        }
        inputLink=std::make_unique<Tree::SliderAttachment>(parameters,ids[0],input);
        faderLink=std::make_unique<Tree::SliderAttachment>(parameters,ids[1],fader);
        const int choiceIds[]{2,3,7,10,8,11,9,12};
        for(size_t i=0;i<choices.size();++i) {
            const char* id=ids[choiceIds[i]];
            const auto* param=parameters.getParameter(id);
            choices[i].addItemList(param->getAllValueStrings(),1);
            choices[i].setTitle(param->getName(64));
            addAndMakeVisible(choices[i]);
            choiceLinks[i]=std::make_unique<Tree::ComboBoxAttachment>(parameters,id,choices[i]);
        }
        const int toggles[]{4,5,13,6};
        const char* names[]{"Bruit","Variations","EQ hors","Bypass"};
        for(size_t i=0;i<buttons.size();++i) {
            buttons[i].setButtonText(CharPointer_UTF8(names[i]));
            addAndMakeVisible(buttons[i]);
            buttonLinks[i]=std::make_unique<Tree::ButtonAttachment>(parameters,ids[toggles[i]],buttons[i]);
        }
        input.setTitle("Gain ligne"); fader.setTitle("Fader");
        setSize(650,302);
    }
    ~StripEditor() override { setLookAndFeel(nullptr); }
    void paint(Graphics& g) override {
        g.fillAll(Colour(0xff09090d));
        g.setColour(pink); g.setFont(FontOptions(13,Font::bold)); g.drawText("RNODE",20,10,80,22,Justification::centredLeft);
        g.setColour(Colours::white); g.setFont(FontOptions(25,Font::bold));
        g.drawText("schlumbergerMasterFX",20,32,300,35,Justification::centredLeft);
        g.setColour(Colour(0xffa4a4b0)); g.setFont(FontOptions(14));
        g.drawText("TME 5310  /  TMP 5321",330,39,180,25,Justification::centredLeft);
        g.setColour(Colour(0xff272733)); g.drawHorizontalLine(77,20,630);
        for(int x : {122,528}) g.drawVerticalLine(x,90,248);
        g.setColour(Colour(0xffecebf3)); g.setFont(FontOptions(14,Font::bold));
        g.drawText(String::fromUTF8("Entrée"),20,90,83,24,Justification::centred);
        g.drawText("Fader",546,90,83,24,Justification::centred);
        for(int i=0;i<3;++i)
            g.drawText(StringArray{"Graves",String::fromUTF8("Présence"),"Aigus"}[i],140+128*i,90,112,24,Justification::centredLeft);
        g.setColour(Colour(0xffa4a4b0)); g.setFont(FontOptions(13));
        g.drawText("Coupe-bas",140,194,110,20,Justification::centredLeft);
        g.drawText("Coupe-haut",268,194,110,20,Justification::centredLeft);
    }
    void resized() override {
        input.setBounds(20,114,83,120); fader.setBounds(548,114,80,131);
        choices[0].setBounds(140,215,112,26); choices[1].setBounds(268,215,112,26);
        for(int band=0;band<3;++band) {
            choices[2+band*2].setBounds(140+128*band,118,112,29);
            choices[3+band*2].setBounds(140+128*band,153,112,28);
        }
        buttons[0].setBounds(140,261,90,25); buttons[1].setBounds(268,261,125,25);
        buttons[2].setBounds(396,215,112,26); buttons[3].setBounds(541,32,90,28);
    }
private:
    const Colour pink{0xffff2d8a},cyan{0xff2de2ff};
    LookAndFeel_V4 theme;
    Slider input,fader;
    std::array<ComboBox,8> choices;
    std::array<ToggleButton,4> buttons;
    std::unique_ptr<Tree::SliderAttachment> inputLink,faderLink;
    std::array<std::unique_ptr<Tree::ComboBoxAttachment>,8> choiceLinks;
    std::array<std::unique_ptr<Tree::ButtonAttachment>,4> buttonLinks;
};

class Insert final : public AudioProcessor {
public:
    Insert() : AudioProcessor(BusesProperties().withInput("Input",AudioChannelSet::stereo(),true)
                                              .withOutput("Output",AudioChannelSet::stereo(),true)),
               state(*this,nullptr,"SchlumbergerStrip",layout()) {
        for (size_t i=0;i<raw.size();++i) raw[i]=state.getRawParameterValue(ids[i]);
        static std::atomic<int> next{1};
        seed.store(next.fetch_add(1));
    }
    const String getName() const override { return JucePlugin_Name; }
    bool hasEditor() const override { return true; }
    AudioProcessorEditor* createEditor() override { return new StripEditor(*this,state); }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 2; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const String getProgramName(int) override { return {}; }
    void changeProgramName(int,const String&) override {}
    bool isBusesLayoutSupported(const BusesLayout& bus) const override {
        const auto output=bus.getMainOutputChannelSet();
        return output==bus.getMainInputChannelSet() &&
               (output==AudioChannelSet::mono() || output==AudioChannelSet::stereo());
    }
    void prepareToPlay(double rate,int) override {
        activeSeed=seed.load();
        ready=strip.prepare(rate,activeSeed,parameters(false));
        setLatencySamples(ready ? strip.latencySamples() : 0);
    }
    void releaseResources() override { ready=false; }
    AudioProcessorParameter* getBypassParameter() const override { return state.getParameter("bypass"); }
    void processBlock(AudioBuffer<float>& buffer,MidiBuffer&) override { render(buffer,false); }
    void processBlockBypassed(AudioBuffer<float>& buffer,MidiBuffer&) override { render(buffer,true); }
    void getStateInformation(MemoryBlock& out) override {
        auto tree=state.copyState();
        tree.setProperty("stripId",seed.load(),nullptr);
        if (auto xml=tree.createXml()) copyXmlToBinary(*xml,out);
    }
    void setStateInformation(const void* data,int bytes) override {
        if(auto xml=getXmlFromBinary(data,bytes); xml && xml->hasTagName(state.state.getType())) {
            auto tree=ValueTree::fromXml(*xml);
            seed.store(static_cast<int>(tree.getProperty("stripId",seed.load())));
            state.replaceState(tree);
        }
    }
private:
    airnode::StripParameters parameters(bool forceDry) const {
        airnode::StripParameters p;
        p.inputDb=raw[0]->load();
        p.faderDb=raw[1]->load();
        if (p.faderDb<=-90) p.faderDb=-std::numeric_limits<double>::infinity();
        p.lowCut=static_cast<airnode::LowCut>(int(raw[2]->load()));
        p.highCut=static_cast<airnode::HighCut>(int(raw[3]->load()));
        p.noise=raw[4]->load()>.5f;
        p.variations=raw[5]->load()>.5f;
        p.bypass=forceDry || raw[6]->load()>.5f;
        p.bassDb=(int(raw[7]->load())-4)*3;
        p.midDb=(int(raw[8]->load())-4)*3;
        p.trebleDb=(int(raw[9]->load())-4)*3;
        p.bass100Hz=raw[10]->load()>.5f;
        p.presence=static_cast<airnode::Presence>(int(raw[11]->load()));
        p.treble12kHz=raw[12]->load()>.5f;
        p.eqOut=raw[13]->load()>.5f;
        return p;
    }
    void render(AudioBuffer<float>& buffer,bool forceDry) {
        ScopedNoDenormals noDenormals;
        if (!ready || !buffer.getNumChannels()) return;
        const int requestedSeed=seed.load();
        if (activeSeed!=requestedSeed) {
            activeSeed=requestedSeed;
            strip.setStripId(activeSeed);
        }
        strip.setParameters(parameters(forceDry));
        strip.process(buffer.getWritePointer(0),
                      buffer.getNumChannels()>1 ? buffer.getWritePointer(1) : nullptr,
                      static_cast<size_t>(buffer.getNumSamples()));
    }
    Tree state;
    std::array<std::atomic<float>*,14> raw{};
    std::atomic<int> seed{1};
    int activeSeed{};
    bool ready{};
    airnode::ChannelStrip strip;
};
}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Insert; }
