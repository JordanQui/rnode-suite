#include "PluginProcessor.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <cmath>
#include <chrono>
#include <functional>
#include <iostream>

int main(int argc,char** argv)
{
  juce::ScopedJuceInitialiser_GUI gui;
  BouclaProcessor p;
  p.prepareToPlay(48000.0,512);
  juce::MidiBuffer midi;
  midi.addEvent(juce::MidiMessage::noteOn(1,60,0.8f),0);
  juce::AudioBuffer<float> buffer(2,512);
  double energy=0;
  for(int block=0;block<24;++block)
  {
    p.processBlock(buffer,midi);
    for(int i=0;i<512;++i)energy+=double(buffer.getSample(0,i))*buffer.getSample(0,i);
    midi.clear();
  }
  if(!(energy>1e-8)||!std::isfinite(energy)) {std::cerr<<"silent or invalid output\n";return 1;}
  juce::MemoryBlock state;
  p.getStateInformation(state);
  BouclaProcessor restored;
  restored.setStateInformation(state.getData(),int(state.getSize()));
  if(restored.state.getRawParameterValue("po")->load()!=p.state.getRawParameterValue("po")->load())
    return 2;
  restored.state.getParameter("osc")->setValueNotifyingHost(1.f); // exercise the 258 signal path
  restored.prepareToPlay(48000.0,512);
  juce::MidiBuffer note258;
  note258.addEvent(juce::MidiMessage::noteOn(1,60,0.8f),0);
  double energy258=0;
  for(int block=0;block<24;++block)
  {
    restored.processBlock(buffer,note258);
    for(int i=0;i<512;++i)energy258+=double(buffer.getSample(0,i))*buffer.getSample(0,i);
    note258.clear();
  }
  if(!(energy258>1e-8)||!std::isfinite(energy258)) {std::cerr<<"258 silent or invalid\n";return 3;}
  BouclaProcessor playing;
  playing.prepareToPlay(48000.0,512);
  auto send=[&](juce::MidiBuffer& events){playing.processBlock(buffer,events);events.clear();};
  auto set=[&](const char* id,float normalized){playing.state.getParameter(id)->setValueNotifyingHost(normalized);};
  juce::MidiBuffer events;
  set("playmode",.5f); // Poly
  events.addEvent(juce::MidiMessage::noteOn(1,60,.8f),0);
  events.addEvent(juce::MidiMessage::noteOn(1,64,.8f),40);
  send(events);
  if(playing.activeVoiceCount()!=2 || !playing.voiceHeld(0) || !playing.voiceHeld(1))return 4;
  set("playmode",1.f); // MPE: same key on two member channels uses two voices
  events.addEvent(juce::MidiMessage::noteOn(2,60,.8f),0);
  events.addEvent(juce::MidiMessage::noteOn(3,60,.8f),40);
  send(events);
  if(playing.activeVoiceCount()!=2 || playing.voiceMidiChannel(0)!=2 || playing.voiceMidiChannel(1)!=3)
  {std::cerr<<"MPE state: active="<<playing.activeVoiceCount()<<" channels="
            <<playing.voiceMidiChannel(0)<<","<<playing.voiceMidiChannel(1)
            <<" notes="<<playing.soundingNote(0)<<","<<playing.soundingNote(1)
            <<" held="<<playing.voiceHeld(0)<<","<<playing.voiceHeld(1)
            <<" mode="<<playing.state.getRawParameterValue("playmode")->load()<<"\n";return 5;}
  events.addEvent(juce::MidiMessage::pitchWheel(2,16383),0);
  send(events);
  if(playing.voicePitchVoltage(0)<4.5 || std::abs(playing.voicePitchVoltage(1))>.1)return 11;
  events.addEvent(juce::MidiMessage::noteOff(2,60),0);
  send(events);
  if(playing.voiceHeld(0)||!playing.voiceHeld(1))return 6;
  set("playmode",0.f);set("keymode",0.f); // Mono, low-note priority
  events.addEvent(juce::MidiMessage::noteOn(1,64,.8f),0);
  events.addEvent(juce::MidiMessage::noteOn(1,60,.8f),40);
  send(events);
  if(playing.activeVoiceCount()!=1 || playing.soundingNote(0)!=60)return 7;
  events.addEvent(juce::MidiMessage::noteOff(1,60),0);
  send(events);
  if(!playing.voiceHeld(0)||playing.soundingNote(0)!=64)return 8;
  BouclaProcessor keys;
  keys.prepareToPlay(48000.0,512);
  keys.keyboard.noteOn(1,72,.8f); // same path as the editor's piano keys
  juce::MidiBuffer uiEvents;
  keys.processBlock(buffer,uiEvents);
  if(!keys.voiceHeld(0)||keys.soundingNote(0)!=72)return 9;
  keys.keyboard.noteOff(1,72,.8f);
  keys.processBlock(buffer,uiEvents);
  if(keys.voiceHeld(0))return 10;
  BouclaProcessor quad;
  quad.state.getParameter("lpginputa")->setValueNotifyingHost(0.f);
  quad.state.getParameter("lpginputb")->setValueNotifyingHost(.2f); // selected oscillator -> channel B
  quad.state.getParameter("src3")->setValueNotifyingHost(float(int(boucla::Src::Fg1))/float(boucla::kNumSrc-1));
  quad.state.getParameter("amt3")->setValueNotifyingHost(1.f);
  quad.state.getParameter("dst3")->setValueNotifyingHost(float(int(boucla::Dst::LpgBCv))/float(boucla::kNumDst-1));
  quad.prepareToPlay(48000.0,512);
  juce::MidiBuffer noteB;
  noteB.addEvent(juce::MidiMessage::noteOn(1,60,.8f),0);
  double energyB=0;
  for(int block=0;block<24;++block)
  {
    quad.processBlock(buffer,noteB);noteB.clear();
    for(int i=0;i<512;++i)energyB+=double(buffer.getSample(0,i))*buffer.getSample(0,i);
  }
  if(!(energyB>1e-8)||!std::isfinite(energyB))return 12;
  double dualInputs[3]{};
  for(int route=0;route<3;++route)
  {
    BouclaProcessor test;
    test.state.getParameter("lpginputa")->setValueNotifyingHost(0.f);
    test.state.getParameter("lpginputb")->setValueNotifyingHost((route==0?2.f:route==1?3.f:5.f)/5.f);
    test.state.getParameter("src3")->setValueNotifyingHost(float(int(boucla::Src::Fg1))/float(boucla::kNumSrc-1));
    test.state.getParameter("amt3")->setValueNotifyingHost(1.f);
    test.state.getParameter("dst3")->setValueNotifyingHost(float(int(boucla::Dst::LpgBCv))/float(boucla::kNumDst-1));
    test.prepareToPlay(48000.0,512); // main oscillator remains the 259
    juce::MidiBuffer note;
    note.addEvent(juce::MidiMessage::noteOn(1,60,.8f),0);
    for(int block=0;block<24;++block)
    {
      test.processBlock(buffer,note);note.clear();
      for(int i=0;i<512;++i)dualInputs[route]+=double(buffer.getSample(0,i))*buffer.getSample(0,i);
    }
    if(!(dualInputs[route]>1e-8)||!std::isfinite(dualInputs[route]))
    {std::cerr<<"258 LPG input "<<route<<" silent\n";return 17;}
  }
  if(std::abs(dualInputs[2]-dualInputs[0])<1e-4 || std::abs(dualInputs[2]-dualInputs[1])<1e-4)
  {std::cerr<<"258 Dual input does not mix A and B\n";return 18;}
  BouclaProcessor legacy;
  legacy.state.getParameter("src1")->setValueNotifyingHost(0.f);
  legacy.state.getParameter("amt1")->setValueNotifyingHost(.5f);
  legacy.state.getParameter("dst1")->setValueNotifyingHost(0.f);
  legacy.state.getParameter("lpgsrc")->setValueNotifyingHost(.125f);
  legacy.state.getParameter("lpgdepth")->setValueNotifyingHost(1.f);
  legacy.state.getParameter("lpgsrcb")->setValueNotifyingHost(.125f);
  legacy.state.getParameter("lpgdepthb")->setValueNotifyingHost(1.f);
  juce::MemoryBlock oldState;
  legacy.getStateInformation(oldState);
  BouclaProcessor migrated;
  migrated.setStateInformation(oldState.getData(),int(oldState.getSize()));
  if(int(migrated.state.getRawParameterValue("src1")->load())!=int(boucla::Src::Fg1) ||
     int(migrated.state.getRawParameterValue("dst1")->load())!=int(boucla::Dst::LpgCv) ||
     int(migrated.state.getRawParameterValue("src3")->load())!=int(boucla::Src::Fg1) ||
     int(migrated.state.getRawParameterValue("dst3")->load())!=int(boucla::Dst::LpgBCv) ||
     migrated.state.getRawParameterValue("lpgdepth")->load()!=0.f ||
     migrated.state.getRawParameterValue("lpgdepthb")->load()!=0.f)
  {std::cerr<<"legacy LPG CV migration failed\n";return 19;}
  boucla::Voice legacyVoice;
  legacyVoice.setup(48000,boucla::Quality::Studio,0xB0C1Au);
  legacyVoice.defaultPatch();
  legacyVoice.panel.sou.quantClock=boucla::SouClock::Frv1;
  legacyVoice.panel.sou.storedClock=boucla::SouClock::Fg1;
  legacyVoice.panel.sou.sampleClock=boucla::SouClock::Frv2;
  legacyVoice.matrix.slots[2]={boucla::Src::SouNoise,.2,boucla::Dst::LpgAudioIn};
  legacyVoice.matrix.slots[3]={boucla::Src::SouFluct1,.15,boucla::Dst::PoPitch};
  legacyVoice.matrix.slots[4]={boucla::Src::SouQuant1,.1,boucla::Dst::Timbre};
  legacyVoice.matrix.slots[5]={boucla::Src::SouStored2,.1,boucla::Dst::Symmetry};
  legacyVoice.matrix.slots[6]={boucla::Src::SouStored2,1.0,boucla::Dst::SouSampleIn};
  legacyVoice.noteOn(48,.8);
  boucla::MidiControllers legacyControllers;
  double legacySum=0,legacyPower=0;
  for(int i=0;i<2400;++i){double sample=0;legacyVoice.render(legacyControllers,&sample,1);sample*=.1;
    legacySum+=sample;legacyPower+=sample*sample;}
  if(std::abs(legacySum+89.2184364)>.01 || std::abs(legacyPower-172.805324)>.01)
  {std::cerr<<"original voice sound signature changed\n";return 20;}
  {
    // 292C mixer level: 0 dB is the original sound, +12 dB is x3.98, Off is silent
    auto strike=[&](float normalized){
      BouclaProcessor level;
      level.state.getParameter("lpgouta")->setValueNotifyingHost(normalized);
      level.prepareToPlay(48000.0,512);
      juce::MidiBuffer on; on.addEvent(juce::MidiMessage::noteOn(1,48,.9f),0);
      double e=0;
      for(int block=0;block<16;++block){level.processBlock(buffer,on);on.clear();
        for(int i=0;i<512;++i)e+=double(buffer.getSample(0,i))*buffer.getSample(0,i);}
      return std::sqrt(e);};
    auto* out=p.state.getParameter("lpgouta");
    const double unity=strike(out->convertTo0to1(0.f)),boost=strike(1.f),off=strike(0.f);
    if(!(std::abs(boost/unity-3.981)<.02 && off==0.0))
    {std::cerr<<"292C output level: ratio "<<boost/unity<<" off "<<off<<"\n";return 22;}
  }
  BouclaProcessor qualityProbe;
  qualityProbe.state.getParameter("qualitymode")->setValueNotifyingHost(1.f/3.f); // Eco
  qualityProbe.prepareToPlay(48000.0,512);
  const int ecoLatency=qualityProbe.getLatencySamples();
  juce::MidiBuffer qualityNotes;
  qualityNotes.addEvent(juce::MidiMessage::noteOn(1,60,.8f),0);
  qualityProbe.processBlock(buffer,qualityNotes); qualityNotes.clear();
  qualityProbe.state.getParameter("qualitymode")->setValueNotifyingHost(1.f); // Ultra while held
  qualityProbe.processBlock(buffer,qualityNotes);
  double switchedEnergy=0;
  for(int i=0;i<512;++i)switchedEnergy+=double(buffer.getSample(0,i))*buffer.getSample(0,i);
  if(!(qualityProbe.getLatencySamples()>ecoLatency && qualityProbe.voiceHeld(0) && switchedEnergy>1e-8))
  {std::cerr<<"live quality switch failed\n";return 15;}
  boucla::Voice idleFunction;
  idleFunction.setup(48000.0,boucla::Quality::Studio,0x258266u);
  idleFunction.defaultPatch();
  idleFunction.matrix.slots[1].amount=0.0; // 281 B has no destination
  idleFunction.noteOn(60,.8);
  boucla::MidiControllers idleControllers;
  double idleAudio[512]{};
  idleFunction.render(idleControllers,idleAudio,512);
  if(idleFunction.functionVoltage(1)!=0.0)
  {std::cerr<<"unused 281 section still running\n";return 16;}
  BouclaProcessor glide;
  glide.state.getParameter("glide")->setValueNotifyingHost(.5f); // 1 second
  glide.state.getParameter("glidemode")->setValueNotifyingHost(.25f); // fixed time
  glide.prepareToPlay(48000.0,512);
  juce::MidiBuffer glideEvents;
  glideEvents.addEvent(juce::MidiMessage::noteOn(1,60,.8f),0);
  glide.processBlock(buffer,glideEvents);glideEvents.clear();
  glideEvents.addEvent(juce::MidiMessage::noteOn(1,72,.8f),0);
  glide.processBlock(buffer,glideEvents);glideEvents.clear();
  if(!(glide.voicePitchVoltage(0)>0.0 && glide.voicePitchVoltage(0)<0.1))return 13;
  for(int i=0;i<100;++i)glide.processBlock(buffer,glideEvents);
  if(glide.voicePitchVoltage(0)<1.19)return 14;
  if(argc>1 && juce::String(argv[1])=="--bench")
  {
    for(int sampleRate:{48000,96000})
    for(int polyphony:{1,4})
    for(int quality:{1,2,3,0}) // Eco, Studio, Ultra, Auto
    {
      BouclaProcessor bench;
      bench.state.getParameter("qualitymode")->setValueNotifyingHost(quality/3.f);
      bench.prepareToPlay(double(sampleRate),512);
      if(polyphony==4)bench.state.getParameter("playmode")->setValueNotifyingHost(.5f);
      juce::AudioBuffer<float> audio(2,512);
      juce::MidiBuffer notes;
      for(int k=0;k<polyphony;++k)notes.addEvent(juce::MidiMessage::noteOn(1,60+k*3,.8f),k*40);
      const int loops=sampleRate*3/512;
      const auto start=std::chrono::steady_clock::now();
      double worstBlock=0.0;
      for(int i=0;i<loops;++i){const auto t=std::chrono::steady_clock::now();bench.processBlock(audio,notes);notes.clear();
        worstBlock=std::max(worstBlock,std::chrono::duration<double>(std::chrono::steady_clock::now()-t).count());}
      const auto elapsed=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
      const double audioSeconds=double(loops*512)/double(sampleRate);
      std::cout<<(quality==1?"Eco ":quality==2?"Studio ":quality==3?"Ultra ":"Auto ")<<polyphony<<" voice(s): "<<elapsed/audioSeconds*100.0
               <<"% of one core, "<<elapsed/audioSeconds*100.0/polyphony
               <<"% per voice at "<<sampleRate<<" Hz; worst block "
               <<worstBlock/(512.0/sampleRate)*100.0<<"% of deadline\n";
    }
  }
  else if(argc>1)
  {
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
    juce::PNGImageFormat png;
    std::function<juce::Component*(juce::Component&,const juce::String&)> find=
      [&](juce::Component& c,const juce::String& id)->juce::Component*
      {
        if(auto* direct=c.findChildWithID(id))return direct;
        for(auto* child:c.getChildren())if(auto* hit=find(*child,id))return hit;
        return nullptr;
      };
    for(int page=0;page<5;++page)
    {
      if(page==4) editor->setSize(784,560); // scaled window, Synth page
      if(auto* tab=dynamic_cast<juce::TextButton*>(find(*editor,"tab"+juce::String(page%4))))
      {
        tab->triggerClick();
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
      }
      else {std::cerr<<"tab "<<page<<" not found\n";return 21;}
      auto image=editor->createComponentSnapshot(editor->getLocalBounds());
      auto out=juce::File(juce::String(argv[1]).replace(".png","-"+juce::String(page)+".png"));
      out.getParentDirectory().createDirectory();
      out.deleteFile(); // createOutputStream appends to an existing file
      if(auto stream=out.createOutputStream())png.writeImageToStream(image,*stream);
    }
  }
  std::cout<<"plugin smoke: 259, 258, Mono/Poly/MPE, piano, glide, 292C B, state, editor OK; energy="
           <<energy<<", "<<energy258<<", "<<energyB<<"\n";
}
