#include "PluginEditor.h"

using namespace juce;

BouclaEditor::BouclaEditor(BouclaProcessor& p)
    : AudioProcessorEditor(p),proc(p),keyboard(p.keyboard,MidiKeyboardComponent::horizontalKeyboard),
      waveform(p),modeControl(p.state,"playmode","MODE"),priorityControl(p.state,"keymode","KEYS"),
      masterControl(p.state,"master","MASTER")
{
  setLookAndFeel(&look);
  for(int i=0;i<4;++i)
  {
    pages[i].setViewedComponent(&pageContent[i],false);
    pages[i].setScrollBarsShown(true,false);
    pages[i].setScrollBarThickness(9);
    content.addAndMakeVisible(pages[i]);
  }
  for(int i=0;i<4;++i)
  {
    content.addAndMakeVisible(tabs[i]);
    tabs[i].setComponentID("tab"+String(i));
    tabs[i].onClick=[this,i]{showPage(i);};
  }
  auto& osc=section(0,"259  /  COMPLEX OSCILLATOR");
  osc.setColumns(5);
  knob(osc,"po","PRINCIPAL Hz");knob(osc,"mo","MODULATION Hz");
  knob(osc,"track","MO TRACK");choice(osc,"fmtype","FM TYPE");
  knob(osc,"fmindex","FM INDEX");knob(osc,"amindex","AM INDEX");
  knob(osc,"timbre","TIMBRE");knob(osc,"symmetry","SYMMETRY");
  knob(osc,"order","ORDER");knob(osc,"lock","LOCK");
  auto& dual=section(0,"258  /  DUAL OSCILLATOR");
  dual.setColumns(5);
  knob(dual,"shape1","SHAPE A");knob(dual,"shape2","SHAPE B");
  knob(dual,"fm258a","FM A");knob(dual,"fm258b","FM B");knob(dual,"mix258","A / B MIX");
  auto& output=section(0,"292C  /  LOW PASS GATE");
  output.setColumns(4);
  choice(output,"lpginputa","AUDIO IN");
  choice(output,"lpgmode","MODE");knob(output,"lpgoffset","MANUAL LEVEL");knob(output,"lpgouta","OUTPUT");
  auto& global=section(0,"VOICE  /  OUTPUT");
  global.setColumns(2);
  choice(global,"osc","OSCILLATOR");choice(global,"qualitymode","QUALITY");

  const char* names[]={"281 A  /  FUNCTION","281 B  /  FUNCTION","281 C  /  FUNCTION","281 D  /  FUNCTION"};
  for(int i=0;i<4;++i)
  {
    auto& s=section(1,names[i]);
    const String suffix=String::charToString(juce_wchar('a'+i));
    knob(s,("attack"+suffix).toRawUTF8(),"ATTACK");
    knob(s,("decay"+suffix).toRawUTF8(),"DECAY");
    choice(s,("mode"+suffix).toRawUTF8(),"MODE");
    choice(s,("trig"+suffix).toRawUTF8(),"TRIGGER");
  }
  auto& fluctuating=section(1,"266  /  FLUCTUATING RANDOM VOLTAGES");
  knob(fluctuating,"frv1","RATE A");knob(fluctuating,"frv2","RATE B");
  auto& quantized=section(1,"266  /  QUANTIZED & STORED");
  knob(quantized,"quant","QUANTIZATION");knob(quantized,"prob","PROBABILITY");
  choice(quantized,"qclock","QUANT CLOCK");choice(quantized,"sclock","STORED CLOCK");
  auto& sample=section(1,"266  /  SAMPLE & INTEGRATE");
  choice(sample,"shclock","SAMPLE CLOCK");knob(sample,"integr","INTEGRATION");
  for(int i=0;i<8;++i)
  {
    const String n=String(i+1);
    auto& s=section(2,"PATCH CABLE  "+n);
    choice(s,("src"+n).toRawUTF8(),"SOURCE");
    knob(s,("amt"+n).toRawUTF8(),"AMOUNT");
    choice(s,("dst"+n).toRawUTF8(),"DESTINATION");
  }
  auto& play=section(3,"VOICE / PLAY MODE");
  choice(play,"playmode","MODE");knob(play,"voices","VOICES");choice(play,"keymode","KEY PRIORITY");
  play.setHint("Mono follows one held note. Poly allocates up to eight voices. MPE gives each note its own MIDI channel.");
  auto& pitch=section(3,"PITCH / GLIDE");
  knob(pitch,"glide","GLIDE TIME");choice(pitch,"glidemode","GLIDE MODE");
  knob(pitch,"bend","BEND RANGE");knob(pitch,"mpebend","MPE BEND");
  pitch.setHint("MPE uses channels 2-16 for notes: pitch bend, pressure and CC74 slide follow each channel.");
  auto& guide=section(3,"START HERE / SIGNAL FLOW");
  auto help=std::make_unique<Label>();
  help->setText("1  Selected Osc follows 259 Complex or 258 Dual. The 292C can also take 258 A, 258 B or their A/B mix directly.\n"
                "2  Matrix slot 1 sends 281 A to 292 A CV by default. Change its source and amount to reshape the strike.\n"
                "3  Manual Level holds the 292C open; Mode sets gate, lowpass or both.\n"
                "4  Patch Matrix adds eight more source > amount > destination connections.",dontSendNotification);
  help->setJustificationType(Justification::centredLeft);
  help->setColour(Label::textColourId,rnui::col::text);
  help->setFont(rnui::font(13.f,false));
  guide.addControl(std::move(help));

  for(int i=1;i<4;++i)
  {
    const String suffix=String::charToString(juce_wchar('a'+i));
    auto& ch=section(0,"292C  /  CHANNEL "+suffix.toUpperCase());
    ch.setColumns(4);
    choice(ch,("lpginput"+suffix).toRawUTF8(),"AUDIO IN");
    choice(ch,("lpgmode"+suffix).toRawUTF8(),"MODE");
    knob(ch,("lpglevel"+suffix).toRawUTF8(),"MANUAL LEVEL");
    knob(ch,("lpgout"+suffix).toRawUTF8(),"OUTPUT");
  }

  keyboard.setAvailableRange(24,96);
  keyboard.setKeyWidth(float(980-76)/43.f);
  keyboard.setColour(MidiKeyboardComponent::whiteNoteColourId,Colour(0xff1a1a22));
  keyboard.setColour(MidiKeyboardComponent::blackNoteColourId,Colour(0xff08080b));
  keyboard.setColour(MidiKeyboardComponent::keySeparatorLineColourId,rnui::col::line);
  keyboard.setColour(MidiKeyboardComponent::shadowColourId,Colours::transparentBlack);
  keyboard.setColour(MidiKeyboardComponent::textLabelColourId,rnui::col::dim);
  keyboard.setColour(MidiKeyboardComponent::keyDownOverlayColourId,rnui::col::accent);
  keyboard.setColour(MidiKeyboardComponent::mouseOverKeyOverlayColourId,rnui::col::accent.withAlpha(.3f));
  content.addAndMakeVisible(keyboard);
  for(Component* c:{static_cast<Component*>(&waveform),static_cast<Component*>(&modeControl),
                     static_cast<Component*>(&priorityControl),static_cast<Component*>(&masterControl)})content.addAndMakeVisible(*c);
  // Same behaviour as the other RNODE editors: free resize, fixed aspect ratio.
  content.setInterceptsMouseClicks(false,true);
  content.setBounds(0,0,kW,kH);
  addAndMakeVisible(content);
  setResizable(true,true);
  setResizeLimits(int(kW*.6),int(kH*.6),int(kW*1.6),int(kH*1.6));
  if(auto* c=getConstrainer())c->setFixedAspectRatio(double(kW)/double(kH));
  setSize(kW,kH);showPage(0);startTimerHz(12);
}

BouclaEditor::~BouclaEditor(){setLookAndFeel(nullptr);}

rnui::Section& BouclaEditor::section(int page,const String& title)
{
  auto s=std::make_unique<rnui::Section>(title);
  auto& ref=*s;
  pageContent[page].addAndMakeVisible(ref);
  sections[page].push_back(std::move(s));
  return ref;
}
void BouclaEditor::knob(rnui::Section& s,const char* id,const char* label)
{s.addControl(std::make_unique<rnui::Knob>(proc.state,id,label));}
void BouclaEditor::choice(rnui::Section& s,const char* id,const char* label)
{s.addControl(std::make_unique<rnui::Choice>(proc.state,id,label));}

void BouclaEditor::showPage(int page)
{
  selected=page;
  for(int i=0;i<4;++i){pages[i].setVisible(i==page);tabs[i].setToggleState(i==page,dontSendNotification);}
  layout();repaint();
}

void BouclaEditor::paint(Graphics& g)
{
  g.addTransform(content.getTransform());
  const int w=kW,h=kH;
  g.fillAll(rnui::col::bg);
  g.setGradientFill(ColourGradient(rnui::col::accent.withAlpha(.12f),40.f,0.f,rnui::col::accent.withAlpha(0.f),600.f,400.f,true));
  g.fillRect(0,0,w,h);
  g.setColour(Colours::white.withAlpha(.035f));
  for(int y=8;y<h;y+=16)for(int x=8;x<w;x+=16)g.fillRect(x,y,1,1);
  g.setColour(rnui::col::accent);
  g.setFont(FontOptions(11.f,Font::bold).withKerningFactor(.45f));
  g.drawText("RNODE",38,13,170,16,Justification::centredLeft);
  g.setColour(rnui::col::text);
  g.setFont(FontOptions(40.f,Font::bold).withKerningFactor(.08f));
  g.drawText("BOUCLA",35,29,270,45,Justification::centredLeft);
  g.setColour(rnui::col::accent);g.fillRect(40,78,28,2);
  g.setColour(rnui::col::dim);g.setFont(rnui::font(10.f));
  g.drawText("OSCILLATOR > 292C > OUTPUT",80,72,245,15,Justification::centredLeft);
  g.setGradientFill(ColourGradient(rnui::col::accent.withAlpha(.7f),24.f,0.f,rnui::col::accent.withAlpha(0.f),float(w)*.75f,0.f,false));
  g.fillRect(24,98,w-48,1);
  g.setColour(rnui::col::dim);g.setFont(rnui::font(9.f));
  g.drawText("RNODE  /  BOUCLA",38,h-19,180,12,Justification::centredLeft);
  g.drawText(String(proc.activeVoiceCount())+" ACTIVE VOICES  /  MIDI",w-230,h-19,190,12,Justification::centredRight);
}

void BouclaEditor::resized()
{
  content.setTransform(AffineTransform::scale(float(getWidth())/float(kW)));
}

void BouclaEditor::layout()
{
  const int w=kW,h=kH;
  waveform.setBounds(310,12,230,74);
  modeControl.setBounds(550,25,108,50);
  masterControl.setBounds(666,8,82,78);
  priorityControl.setBounds(758,25,w-786,50);
  const int tabGap=8,tabW=(w-56-3*tabGap)/4;
  for(int i=0;i<4;++i)tabs[i].setBounds(28+i*(tabW+tabGap),105,tabW,27);
  const auto pageBounds=Rectangle<int>(28,141,w-56,h-141-100);
  const int contentW=pageBounds.getWidth()-12;
  for(int p=0;p<4;++p)
  {
    pages[p].setBounds(pageBounds);
    pageContent[p].setSize(contentW,p==0?558:p==1?658:p==2?600:pageBounds.getHeight());
  }
  {
    auto& ss=sections[0];
    const int left=contentW*57/100,cw=(contentW-8)/2;
    ss[0]->setBounds(0,0,left-4,252);                       // 259
    ss[1]->setBounds(left+4,0,contentW-left-4,136);        // 258
    ss[3]->setBounds(left+4,142,contentW-left-4,110);      // voice
    for(int i=0;i<4;++i)
    {
      const int sectionIndex=i==0?2:i+3;
      ss[size_t(sectionIndex)]->setBounds((i%2)*(cw+8),260+(i/2)*148,cw,142);
    }
  }
  {
    auto& ss=sections[1];
    const int cw=(contentW-8)/2;
    for(int i=0;i<4;++i)ss[size_t(i)]->setBounds((i%2)*(cw+8),(i/2)*170,cw,164);
    ss[4]->setBounds(0,342,cw,152);
    ss[5]->setBounds(cw+8,342,cw,152);
    ss[6]->setBounds(0,502,contentW,150);
  }
  {
    auto& ss=sections[2];
    const int cw=(contentW-8)/2;
    for(int i=0;i<8;++i)ss[size_t(i)]->setBounds((i%2)*(cw+8),(i/2)*150,cw,144);
  }
  {
    auto& ss=sections[3];
    const int top=pageBounds.getHeight()*58/100,cw=(contentW-8)/2;
    ss[0]->setBounds(0,0,cw,top-4);
    ss[1]->setBounds(cw+8,0,cw,top-4);
    ss[2]->setBounds(0,top,contentW,pageBounds.getHeight()-top-4);
  }
  keyboard.setBounds(30,h-82,w-60,60);
}

void BouclaEditor::timerCallback(){pages[selected].repaint();waveform.repaint();
  repaint(Rectangle<float>(float(kW-235),float(kH-20),195.f,14.f).transformedBy(content.getTransform()).getSmallestIntegerContainer());}

void BouclaEditor::WaveDisplay::paint(Graphics& g)
{
  auto r=getLocalBounds().toFloat().reduced(1.f);
  g.setColour(Colour(0xff0c0c11));g.fillRoundedRectangle(r,6.f);
  g.setColour(rnui::col::accent.withAlpha(.08f));
  for(float x=r.getX()+12;x<r.getRight();x+=12)g.drawVerticalLine(int(x),r.getY()+2,r.getBottom()-2);
  for(float y=r.getY()+8;y<r.getBottom();y+=12)g.drawHorizontalLine(int(y),r.getX()+2,r.getRight()-2);
  constexpr int N=BouclaProcessor::kScopeSize,span=N/2;
  float buf[N];
  const int pos=proc.scopePos.load(std::memory_order_relaxed);
  for(int i=0;i<N;++i)buf[i]=proc.scope[size_t((pos+i)&(N-1))].load(std::memory_order_relaxed);
  int start=0;
  for(int i=1;i<N-span;++i)if(buf[i-1]<=0.f&&buf[i]>0.f){start=i;break;}
  float peak=0;
  for(int i=0;i<span;++i)peak=std::max(peak,std::abs(buf[start+i]));
  const float gain=peak>1e-4f?std::min(.9f/peak,30.f):1.f;
  auto area=r.reduced(5.f,8.f);
  Path wave;
  for(int i=0;i<span;++i)
  {
    const float x=area.getX()+area.getWidth()*float(i)/float(span-1);
    const float y=area.getCentreY()-buf[start+i]*gain*area.getHeight()*.5f;
    if(i==0)wave.startNewSubPath(x,y);else wave.lineTo(x,y);
  }
  g.setColour(rnui::col::accent.withAlpha(.12f));g.strokePath(wave,PathStrokeType(5.f));
  g.setColour(rnui::col::accent.withAlpha(.75f));g.strokePath(wave,PathStrokeType(1.3f));
  g.setColour(rnui::col::text);g.setFont(rnui::font(10.f));
  g.drawText("LIVE OUTPUT",10,6,130,16,Justification::centredLeft);
  g.setColour(rnui::col::accent.withAlpha(.5f));g.drawRoundedRectangle(r,6.f,1.f);
}
