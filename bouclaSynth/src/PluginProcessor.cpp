#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace juce;
using namespace boucla;

namespace {
using Layout = AudioProcessorValueTreeState::ParameterLayout;
void f(Layout& l, const char* id, const String& name, float lo, float hi, float def, float step = 0.001f)
{ l.add(std::make_unique<AudioParameterFloat>(ParameterID{id, 1}, name, NormalisableRange<float>(lo, hi, step), def)); }
void c(Layout& l, const char* id, const String& name, StringArray choices, int def)
{ l.add(std::make_unique<AudioParameterChoice>(ParameterID{id, 1}, name, choices, def)); }
// Hidden cables of early sessions, moved into the patch matrix on load
// (setStateInformation). Kept for old projects, not offered for automation.
void legacyChoice(Layout& l, const char* id, const String& name, StringArray choices)
{ l.add(std::make_unique<AudioParameterChoice>(ParameterID{id, 1}, name, choices, 0,
      AudioParameterChoiceAttributes().withAutomatable(false))); }
void legacyFloat(Layout& l, const char* id, const String& name)
{ l.add(std::make_unique<AudioParameterFloat>(ParameterID{id, 1}, name, NormalisableRange<float>(0.f, 1.f, 0.001f), 0.f,
      AudioParameterFloatAttributes().withAutomatable(false))); }
// Mixer level in dB, -60 dB = off. Plug-in addition after each 292C channel.
void db(Layout& l, const char* id, const String& name)
{
  l.add(std::make_unique<AudioParameterFloat>(ParameterID{id, 1}, name, NormalisableRange<float>(-60.f, 12.f, 0.1f, 1.8f), 0.f,
      AudioParameterFloatAttributes().withLabel("dB").withStringFromValueFunction([](float v, int)
      { return v <= -59.95f ? String("Off") : (v > 0.f ? "+" : "") + String(v, 1) + " dB"; })));
}
double dbGain(float v) { return v <= -59.95f ? 0.0 : std::pow(10.0, double(v) / 20.0); }
constexpr const char* lpgOutIds[4] = {"lpgouta","lpgoutb","lpgoutc","lpgoutd"};
constexpr const char* fgNames[4] = {"a", "b", "c", "d"};
constexpr const char* attackIds[4] = {"attacka","attackb","attackc","attackd"};
constexpr const char* decayIds[4] = {"decaya","decayb","decayc","decayd"};
constexpr const char* modeIds[4] = {"modea","modeb","modec","moded"};
constexpr const char* trigIds[4] = {"triga","trigb","trigc","trigd"};
constexpr const char* lpgInputIds[3] = {"lpginputb","lpginputc","lpginputd"};
constexpr const char* lpgModeIds[3] = {"lpgmodeb","lpgmodec","lpgmoded"};
constexpr const char* lpgLevelIds[3] = {"lpglevelb","lpglevelc","lpgleveld"};
constexpr const char* lpgSourceIds[3] = {"lpgsrcb","lpgsrcc","lpgsrcd"};
constexpr const char* lpgDepthIds[3] = {"lpgdepthb","lpgdepthc","lpgdepthd"};
constexpr const char* patchSourceIds[8] = {"src1","src2","src3","src4","src5","src6","src7","src8"};
constexpr const char* patchAmountIds[8] = {"amt1","amt2","amt3","amt4","amt5","amt6","amt7","amt8"};
constexpr const char* patchDestinationIds[8] = {"dst1","dst2","dst3","dst4","dst5","dst6","dst7","dst8"};
String pid(const char* root, int i) { return String(root) + fgNames[i]; }
constexpr Src lpgSources[] = {Src::None,Src::Fg1,Src::Fg2,Src::Fg3,Src::Fg4,
                              Src::SouFluct1,Src::SouFluct2,Src::SouQuant1,Src::SouStored};
const StringArray lpgInputChoices{"Off","Selected Osc","258 A","258 B","266 Noise","258 Dual"};
const StringArray lpgCvChoices{"Off","281 A","281 B","281 C","281 D","266 Fluct A",
                                "266 Fluct B","266 Quant","266 Stored"};
}

Layout BouclaProcessor::layout()
{
  Layout l;
  c(l,"osc","Oscillator",{"259 Complex","258 Dual"},0);
  // Auto picks the finest mode that a measured per-voice cost allows for the
  // configured voice count (docs/04): 1 voice Ultra, 2-3 Studio, 4-8 Eco.
  c(l,"qualitymode","Quality",{"Auto","Eco","Studio","Ultra"},0);
  c(l,"playmode","Play Mode",{"Mono","Poly","MPE"},0);
  f(l,"voices","Voices",1,8,4,1);
  c(l,"keymode","Key Priority",{"Low","Low Retrig","High","High Retrig","Last","Last Retrig"},4);
  f(l,"glide","Glide Time",0,2,0);
  c(l,"glidemode","Glide Mode",{"Fixed Rate","Fixed Time","Rate Legato","Time Legato","Exponential"},4);
  f(l,"mpebend","MPE Bend Semitones",1,96,48,1);
  f(l,"master","Master",0,1,0.22f);
  f(l,"po","Principal Hz",20,2000,130.81f,0.01f);
  f(l,"mo","Modulation Hz",20,2000,261.63f,0.01f);
  f(l,"track","MO Key Track",0,1,1);
  f(l,"bend","Bend Semitones",0,24,2,1);
  c(l,"fmtype","FM Type",{"Exponential","Linear"},0);
  f(l,"fmindex","FM Index",0,10,0);
  f(l,"amindex","AM Index",0,10,0);
  f(l,"timbre","Timbre",0,10,2);
  f(l,"symmetry","Symmetry",-5,5,0);
  f(l,"order","Order",0,10,10);
  f(l,"lock","Lock",0,10,0);
  f(l,"shape1","258 Shape A",0,1,0);
  f(l,"shape2","258 Shape B",0,1,0);
  f(l,"mix258","258 Mix",0,1,0.5f);
  f(l,"fm258a","258 FM A",0,1,0);
  f(l,"fm258b","258 FM B",0,1,0);
  c(l,"lpgmode","292 Mode",{"Gate","Both","Lowpass"},1);
  c(l,"lpginputa","292 A Audio Input",lpgInputChoices,1);
  f(l,"lpgoffset","292 Manual Level",0,10,0);
  legacyChoice(l,"lpgsrc","292 CV Source (legacy)",lpgCvChoices);
  legacyFloat(l,"lpgdepth","292 CV Amount (legacy)");
  for (int i=0;i<4;++i)
    db(l,lpgOutIds[i],"292 "+String::charToString(juce_wchar('A'+i))+" Output Level");
  for (int i=1;i<4;++i)
  {
    const String suffix=String::charToString(juce_wchar('a'+i));
    c(l,("lpginput"+suffix).toRawUTF8(),"292 "+suffix+" Audio Input",lpgInputChoices,0);
    c(l,("lpgmode"+suffix).toRawUTF8(),"292 "+suffix+" Mode",{"Gate","Both","Lowpass"},1);
    f(l,("lpglevel"+suffix).toRawUTF8(),"292 "+suffix+" Manual Level",0,10,0);
    legacyChoice(l,("lpgsrc"+suffix).toRawUTF8(),"292 "+suffix+" CV Source (legacy)",lpgCvChoices);
    legacyFloat(l,("lpgdepth"+suffix).toRawUTF8(),"292 "+suffix+" CV Amount (legacy)");
  }
  for (int i=0;i<4;++i)
  {
    f(l,pid("attack",i).toRawUTF8(),"281 Attack " + String(fgNames[i]),0,1,i<2?0.f:0.3f);
    f(l,pid("decay",i).toRawUTF8(),"281 Decay " + String(fgNames[i]),0,1,i==0?0.35f:i==1?0.25f:0.3f);
    c(l,pid("mode",i).toRawUTF8(),"281 Mode " + String(fgNames[i]),{"Cycle","Transient","Sustain"},1);
    c(l,pid("trig",i).toRawUTF8(),"281 Trigger " + String(fgNames[i]),{"Off","Key","Previous"},i<2?1:0);
  }
  f(l,"frv1","266 FRV A",0,15,7.5f); f(l,"frv2","266 FRV B",0,15,7.5f);
  f(l,"quant","266 Quantization",0,15,7.5f);
  f(l,"prob","266 Probability",0,15,7.5f);
  f(l,"integr","266 Integration",0,15,7.5f);
  const StringArray clocks{"Off","Key","281 A","281 B","281 C","281 D","FRV A","FRV B"};
  c(l,"qclock","266 Quant Clock",clocks,1);
  c(l,"sclock","266 Stored Clock",clocks,1);
  c(l,"shclock","266 Sample Clock",clocks,1);
  for(int i=0;i<kNumSlots;++i)
  {
    const String n=String(i+1);
    StringArray src,dst;
    for(int s=0;s<kNumSrc;++s) src.add(srcInfo(Src(s)).name);
    for(int d=0;d<kNumDst;++d) dst.add(dstInfo(Dst(d)).name);
    c(l,("src"+n).toRawUTF8(),"Patch "+n+" Source",src,i==0?int(Src::Fg1):i==1?int(Src::Fg2):0);
    f(l,("amt"+n).toRawUTF8(),"Patch "+n+" Amount",-1,1,i==0?1.f:i==1?0.4f:0.f);
    c(l,("dst"+n).toRawUTF8(),"Patch "+n+" Destination",dst,i==0?int(Dst::LpgCv):i==1?int(Dst::Timbre):0);
  }
  return l;
}

BouclaProcessor::BouclaProcessor() : AudioProcessor(BusesProperties().withOutput("Output",AudioChannelSet::stereo(),true)),
  state(*this,nullptr,"BOUCLA",layout()) {}

bool BouclaProcessor::isBusesLayoutSupported(const BusesLayout& l) const
{ return l.getMainOutputChannelSet()==AudioChannelSet::stereo() || l.getMainOutputChannelSet()==AudioChannelSet::mono(); }

float BouclaProcessor::value(const char* id) const { return state.getRawParameterValue(id)->load(); }

int BouclaProcessor::selectedQuality() const
{
  switch(juce::jlimit(0,3,int(value("qualitymode"))))
  {
  case 1: return int(Quality::Eco);
  case 2: return int(Quality::Studio);
  case 3: return int(Quality::Ultra);
  default: break;
  }
  const int n=voiceCount();
  return n<=1?int(Quality::Ultra):n<=3?int(Quality::Studio):int(Quality::Eco);
}

void BouclaProcessor::prepareToPlay(double sr, int block)
{
  rate=sr; currentQuality=selectedQuality();
  scratch.resize(size_t(std::max(block,1)));
  for(int i=0;i<8;++i) { voices[size_t(i)].setup(rate,Quality(currentQuality),0x258266u+uint32_t(i)*101u); voices[size_t(i)].defaultPatch(); }
  for(auto& c:controllers)c.reset();
  heldCount=deferredCount=0; sustain=false; lastMode=-1; tick=0;
  std::fill(std::begin(age),std::end(age),0);
  setLatencySamples(int(std::ceil(voices[0].latency())));
}

void BouclaProcessor::updatePatch()
{
  for(int voiceIndex=0, count=voiceCount();voiceIndex<count;++voiceIndex)
  {
    auto& v=voices[size_t(voiceIndex)];
    auto& p=v.panel;
    p.oscillator=VoiceOscillator(int(value("osc")));
    p.poTuneHz=value("po"); p.moTuneHz=value("mo"); p.moKeyTrack=value("track"); p.bendSemis=value("bend");
    p.glideSeconds=value("glide");p.glideMode=int(value("glidemode"));
    p.fmLinear=value("fmtype")>0.5f;
    p.shape258[0]=value("shape1"); p.shape258[1]=value("shape2"); p.mix258=value("mix258");
    p.fm258[0]=value("fm258a"); p.fm258[1]=value("fm258b");
    p.lpgMode=LpgMode(int(value("lpgmode")));
    p.lpgInput=LpgInput(int(value("lpginputa")));
    p.lpgCvSource=lpgSources[juce::jlimit(0,int(std::size(lpgSources))-1,int(value("lpgsrc")))];
    p.lpgCvDepth=value("lpgdepth");
    p.lpgOutGain=dbGain(value(lpgOutIds[0]));
    for(int i=1;i<4;++i)
    {
      auto& ch=p.extraLpg[i-1];
      ch.input=LpgInput(int(value(lpgInputIds[i-1])));
      ch.mode=LpgMode(int(value(lpgModeIds[i-1])));
      ch.manualLevel=value(lpgLevelIds[i-1]);
      ch.cvSource=lpgSources[juce::jlimit(0,int(std::size(lpgSources))-1,int(value(lpgSourceIds[i-1])))];
      ch.cvDepth=value(lpgDepthIds[i-1]);
      ch.outGain=dbGain(value(lpgOutIds[i]));
    }
    auto& m=v.matrix;
    m.base[int(Dst::FmIndex)]=value("fmindex"); m.base[int(Dst::AmIndex)]=value("amindex");
    m.base[int(Dst::Timbre)]=value("timbre"); m.base[int(Dst::Symmetry)]=value("symmetry");
    m.base[int(Dst::Order)]=value("order"); m.base[int(Dst::Lock)]=value("lock");
    m.base[int(Dst::LpgOffset)]=value("lpgoffset");
    for(int i=0;i<4;++i)
    {
      auto& fg=p.fg[i];
      fg.attack=value(attackIds[i]); fg.decay=value(decayIds[i]);
      fg.mode=FgMode(int(value(modeIds[i])));
      fg.trig=FgTrig(int(value(trigIds[i])));
    }
    p.sou.frvRate[0]=value("frv1"); p.sou.frvRate[1]=value("frv2");
    p.sou.quantization=value("quant"); p.sou.probability=value("prob"); p.sou.integration=value("integr");
    p.sou.quantClock=SouClock(int(value("qclock"))); p.sou.storedClock=SouClock(int(value("sclock")));
    p.sou.sampleClock=SouClock(int(value("shclock")));
    for(int i=0;i<kNumSlots;++i)
    {
      m.slots[size_t(i)]={Src(int(value(patchSourceIds[i]))),value(patchAmountIds[i]),
                          Dst(int(value(patchDestinationIds[i])))};
    }
  }
}

bool BouclaProcessor::glideAllowed(bool legato) const
{
  if(value("glide")<=0.f)return false;
  const int gm=int(value("glidemode"));
  return (gm!=2 && gm!=3) || legato;
}

int BouclaProcessor::selectHeld() const
{
  if(heldCount==0)return -1;
  const int priority=int(value("keymode"))/2;
  int best=0;
  for(int i=1;i<heldCount;++i)
  {
    if((priority==0 && held[i].note<held[best].note) ||
       (priority==1 && held[i].note>held[best].note) ||
       (priority==2 && held[i].order>held[best].order))best=i;
  }
  return best;
}

void BouclaProcessor::allNotesOff()
{
  heldCount=deferredCount=0; sustain=false;
  for(auto& v:voices)v.noteOff();
}

void BouclaProcessor::syncMode()
{
  const int now=mode();
  if(now!=lastMode)
  {
    allNotesOff();
    for(auto& v:voices)v.reset();
    lastMode=now;
  }
  const int count=voiceCount();
  for(int i=count;i<8;++i)if(voices[size_t(i)].isActive())voices[size_t(i)].reset();
}

void BouclaProcessor::noteOn(int channel,int note,float velocity)
{
  const int count=voiceCount(), m=mode();
  if(m==0 || count==1)
  {
    const bool mpe=m==2;
    const bool wasEmpty=heldCount==0;
    for(int i=0;i<heldCount;)
      if(held[i].note==note && (!mpe || held[i].channel==channel))
      {for(int j=i;j<heldCount-1;++j)held[j]=held[j+1];--heldCount;}
      else ++i;
    if(heldCount==128){for(int i=0;i<127;++i)held[i]=held[i+1];--heldCount;}
    held[heldCount++]={channel,note,velocity,++tick};
    const Held& selected=held[selectHeld()];
    auto& v=voices[0];
    if(selected.note!=note || (mpe && selected.channel!=channel))return;
    if(wasEmpty || !v.keyHeld())
    {
      if(!v.isActive())v.reset();
      v.noteOn(note,velocity,glideAllowed(false));
    }
    else if((int(value("keymode"))&1)!=0) v.noteOn(note,velocity,glideAllowed(true));
    else v.legato(note,glideAllowed(true));
    voiceChannel[0]=channel;age[0]=tick;
    return;
  }
  // Poly/MPE: reuse a repeated held key, then a free voice, then the oldest
  // release. Steal the oldest held voice only when all voices are occupied.
  int pick=-1;
  for(int i=0;i<count;++i)
    if(voices[size_t(i)].keyHeld() && voices[size_t(i)].currentNote()==note &&
       (m!=2 || voiceChannel[i]==channel)){pick=i;break;}
  if(pick<0 && (int(value("keymode"))&1)!=0)
    for(int i=0;i<count;++i)if(voices[size_t(i)].isActive() && !voices[size_t(i)].keyHeld() &&
                                   voices[size_t(i)].currentNote()==note){pick=i;break;}
  if(pick<0)for(int i=0;i<count;++i)if(!voices[size_t(i)].isActive()){pick=i;break;}
  if(pick<0)for(int i=0;i<count;++i)if(!voices[size_t(i)].keyHeld() &&
                                   (pick<0||age[i]<age[pick]))pick=i;
  if(pick<0){pick=0;for(int i=1;i<count;++i)if(age[i]<age[pick])pick=i;}
  auto& v=voices[size_t(pick)];
  const bool sameHeld=v.keyHeld() && v.currentNote()==note && (m!=2||voiceChannel[pick]==channel);
  if(!sameHeld)v.reset();
  v.noteOn(note,velocity,sameHeld&&glideAllowed(true));
  voiceChannel[pick]=channel;age[pick]=++tick;
}

void BouclaProcessor::releaseNote(int channel,int note)
{
  const int m=mode();
  if(m==0 || voiceCount()==1)
  {
    const bool mpe=m==2;
    for(int i=0;i<heldCount;)
      if(held[i].note==note && (!mpe||held[i].channel==channel))
      {for(int j=i;j<heldCount-1;++j)held[j]=held[j+1];--heldCount;}
      else ++i;
    auto& v=voices[0];
    if(heldCount==0){v.noteOff();return;}
    const Held& selected=held[selectHeld()];
    if(v.currentNote()!=selected.note || (mpe&&voiceChannel[0]!=selected.channel))
    {v.legato(selected.note,glideAllowed(true));voiceChannel[0]=selected.channel;}
    return;
  }
  for(int i=0;i<voiceCount();++i)
    if(voices[size_t(i)].keyHeld() && voices[size_t(i)].currentNote()==note &&
       (m!=2||voiceChannel[i]==channel))voices[size_t(i)].noteOff();
}

void BouclaProcessor::noteOff(int channel,int note)
{
  if(sustain)
  {
    if(deferredCount<128)deferred[deferredCount++]={channel,note,0,0};
    return;
  }
  releaseNote(channel,note);
}

void BouclaProcessor::midi(const MidiMessage& msg)
{
  const int channel=juce::jlimit(1,16,msg.getChannel());
  if(msg.isNoteOn())
  {
    for(int i=0;i<deferredCount;)
      if(deferred[i].channel==channel && deferred[i].note==msg.getNoteNumber())
      {for(int j=i;j<deferredCount-1;++j)deferred[j]=deferred[j+1];--deferredCount;}
      else ++i;
    noteOn(channel,msg.getNoteNumber(),msg.getFloatVelocity());
  }
  else if(msg.isNoteOff())noteOff(channel,msg.getNoteNumber());
  else if(msg.isAllNotesOff()||msg.isAllSoundOff())allNotesOff();
  else if(msg.isPitchWheel())controllers[size_t(mode()==2?channel-1:0)].pitchBend(msg.getPitchWheelValue());
  else if(msg.isController())
  {
    const int cc=msg.getControllerNumber(),v=msg.getControllerValue();
    if(cc==64 && (mode()!=2||channel==1))
    {
      const bool on=v>=64;
      if(sustain&&!on)
      {sustain=false;for(int i=0;i<deferredCount;++i)releaseNote(deferred[i].channel,deferred[i].note);deferredCount=0;}
      else sustain=on;
    }
    else if(cc==120||cc==123)allNotesOff();
    else controllers[size_t(mode()==2?channel-1:0)].controller(cc,v);
  }
  else if(msg.isChannelPressure())controllers[size_t(mode()==2?channel-1:0)].channelPressure(msg.getChannelPressureValue());
  else if(msg.isAftertouch())
    for(int i=0;i<voiceCount();++i)
      if(voices[size_t(i)].keyHeld()&&voices[size_t(i)].currentNote()==msg.getNoteNumber()&&
         (mode()!=2||voiceChannel[i]==channel))voices[size_t(i)].setPolyPressure(msg.getAfterTouchValue()/127.0);
}

void BouclaProcessor::render(double* out,int n)
{
  int active=0;
  const int m=mode();
  for(int i=0;i<voiceCount();++i)
  {
    auto& v=voices[size_t(i)];
    if(!v.isActive())continue;
    ++active;
    auto mc=controllers[0];
    if(m==2 && voiceChannel[i]>1)
    {
      const auto& member=controllers[size_t(voiceChannel[i]-1)];
      mc.bend=member.bend;
      mc.pressure=std::max(mc.pressure,member.pressure);
      mc.slide=member.slide;
      if(member.wheel>0.0)mc.wheel=member.wheel;
      v.panel.bendSemis=value("mpebend");
      v.setMasterBendSemis(controllers[0].bend*value("bend"));
    }
    else {v.panel.bendSemis=value("bend");v.setMasterBendSemis(0.0);}
    v.render(mc,out,n);
  }
  activeVoices.store(active,std::memory_order_relaxed);
}

void BouclaProcessor::processBlock(AudioBuffer<float>& buffer, MidiBuffer& messages)
{
  ScopedNoDenormals noDenormals;
  const int n=buffer.getNumSamples(); buffer.clear(); if(n==0)return;
  const int wantedQuality=selectedQuality();
  if(wantedQuality!=currentQuality)
  {
    for(auto& voice:voices) voice.setQuality(Quality(wantedQuality));
    currentQuality=wantedQuality;
    setLatencySamples(int(std::ceil(voices[0].latency())));
  }
  if(scratch.size()<size_t(n)) scratch.resize(size_t(n));
  std::fill_n(scratch.data(),n,0.0); updatePatch(); syncMode();
  keyboard.processNextMidiBuffer(messages,0,n,true);
  int pos=0;
  for(const auto meta:messages)
  {
    const int next=jlimit(pos,n,meta.samplePosition);
    if(next>pos) render(scratch.data()+pos,next-pos);
    midi(meta.getMessage()); pos=next;
  }
  if(pos<n) render(scratch.data()+pos,n-pos);
  const float gain=value("master")/8.f;
  for(int c=0;c<buffer.getNumChannels();++c)
  {
    float* dest=buffer.getWritePointer(c);
    for(int i=0;i<n;++i) dest[i]=float(scratch[size_t(i)])*gain;
  }
  for(int i=0;i<n;++i)
    if((scopeDecim++ & 3)==0)
    {
      const int writePos=scopePos.load(std::memory_order_relaxed);
      scope[size_t(writePos) & (kScopeSize-1)].store(float(scratch[size_t(i)])*gain,std::memory_order_relaxed);
      scopePos.store((writePos+1)&(kScopeSize-1),std::memory_order_relaxed);
    }
  messages.clear();
}

AudioProcessorEditor* BouclaProcessor::createEditor(){return new BouclaEditor(*this);}
void BouclaProcessor::getStateInformation(MemoryBlock& b){auto xml=state.copyState().createXml();copyXmlToBinary(*xml,b);}
void BouclaProcessor::setStateInformation(const void* data,int bytes)
{
  if(auto xml=getXmlFromBinary(data,bytes))
    if(xml->hasTagName(state.state.getType()))
    {
      auto restored=ValueTree::fromXml(*xml);
      auto parameter=[&](const char* id){return restored.getChildWithProperty(Identifier("id"),String(id));};
      auto number=[&](const char* id,float fallback){auto node=parameter(id);
        return node.isValid()?float(node.getProperty("value")):fallback;};
      auto assign=[&](const char* id,float value){auto node=parameter(id);
        if(!node.isValid()){node=ValueTree("PARAM");node.setProperty("id",id,nullptr);restored.addChild(node,-1,nullptr);}
        node.setProperty("value",value,nullptr);};
      // Sessions from before the Auto quality mode: Studio, Ultra, Eco.
      if(!parameter("qualitymode").isValid() && parameter("quality").isValid())
      {
        const int old=juce::jlimit(0,2,int(number("quality",1.f)));
        assign("qualitymode",float(old==0?2:old==1?3:1));
      }
      // Older sessions kept these four CV cables outside the patch matrix.
      // Move each into a visible free slot, preserving a hidden legacy route
      // only if all eight user slots are already occupied.
      const char* oldSources[4]={"lpgsrc","lpgsrcb","lpgsrcc","lpgsrcd"};
      const char* oldDepths[4]={"lpgdepth","lpgdepthb","lpgdepthc","lpgdepthd"};
      for(int channel=0;channel<4;++channel)
      {
        const int selection=int(number(oldSources[channel],0.f));
        const float amount=number(oldDepths[channel],0.f);
        if(selection<=0 || selection>=int(std::size(lpgSources)) || amount<=0.f)continue;
        const int source=int(lpgSources[selection]);
        const int destination=int(channel==0?Dst::LpgCv:Dst(int(Dst::LpgBCv)+channel-1));
        int freeSlot=-1;bool alreadyVisible=false;
        for(int i=0;i<kNumSlots;++i)
        {
          const int slotSource=int(number(patchSourceIds[i],0.f));
          const int slotDest=int(number(patchDestinationIds[i],0.f));
          const float slotAmount=number(patchAmountIds[i],0.f);
          if(slotSource==source && slotDest==destination && std::abs(slotAmount-amount)<1e-4f)
            alreadyVisible=true;
          if(freeSlot<0 && (slotSource==0 || slotDest==0 || slotAmount==0.f))freeSlot=i;
        }
        if(!alreadyVisible && freeSlot>=0)
        {
          assign(patchSourceIds[freeSlot],float(source));
          assign(patchAmountIds[freeSlot],amount);
          assign(patchDestinationIds[freeSlot],float(destination));
          alreadyVisible=true;
        }
        if(alreadyVisible){assign(oldSources[channel],0.f);assign(oldDepths[channel],0.f);}
      }
      state.replaceState(restored);
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter(){return new BouclaProcessor();}
