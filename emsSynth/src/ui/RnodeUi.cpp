#include "RnodeUi.h"
#include <cmath>

namespace rnui {
using namespace juce;
Font font(float size,bool bold) {return FontOptions(size,bold?Font::bold:Font::plain).withKerningFactor(0.06f);}

Look::Look()
{
  setColour(ComboBox::backgroundColourId,col::faceDark);
  setColour(ComboBox::textColourId,col::text);
  setColour(ComboBox::outlineColourId,col::line);
  setColour(ComboBox::arrowColourId,col::accent);
  setColour(PopupMenu::backgroundColourId,col::faceDark);
  setColour(PopupMenu::textColourId,col::text);
  setColour(PopupMenu::highlightedBackgroundColourId,col::accent);
  setColour(PopupMenu::highlightedTextColourId,Colours::white);
  setColour(TextButton::textColourOffId,col::text);
  setColour(TextButton::textColourOnId,col::accent);
}

void Look::drawRotarySlider(Graphics& g,int x,int y,int w,int h,float pos,float start,float end,Slider& s)
{
  auto b=Rectangle<float>(float(x),float(y),float(w),float(h)).reduced(5.f);
  const auto c=b.getCentre(); const float r=std::min(b.getWidth(),b.getHeight())*0.5f-2.f;
  const float a=start+pos*(end-start);
  Path track;track.addCentredArc(c.x,c.y,r,r,0.f,start,end,true);
  g.setColour(col::line);g.strokePath(track,PathStrokeType(3.f,PathStrokeType::curved,PathStrokeType::rounded));
  const float zero=s.getMinimum()<0&&s.getMaximum()>0
       ?start+float(-s.getMinimum()/(s.getMaximum()-s.getMinimum()))*(end-start):start;
  Path value;value.addCentredArc(c.x,c.y,r,r,0.f,std::min(a,zero),std::max(a,zero),true);
  g.setColour(col::accent.withAlpha(0.2f));g.strokePath(value,PathStrokeType(8.f));
  g.setColour(col::accent);g.strokePath(value,PathStrokeType(3.f,PathStrokeType::curved,PathStrokeType::rounded));
  const float kr=r*0.62f;
  g.setGradientFill(ColourGradient(Colour(0xff242430),c.x,c.y-kr,Colour(0xff121218),c.x,c.y+kr,false));
  g.fillEllipse(c.x-kr,c.y-kr,2*kr,2*kr);
  g.setColour(Colour(0xff343442));g.drawEllipse(c.x-kr,c.y-kr,2*kr,2*kr,1.f);
  Path pointer;pointer.addRoundedRectangle(-1.3f,-kr+3.f,2.6f,kr*0.55f,1.f);
  g.setColour(s.isMouseOverOrDragging()?col::accent:col::text);
  g.fillPath(pointer,AffineTransform::rotation(a).translated(c.x,c.y));
}

void Look::drawComboBox(Graphics& g,int w,int h,bool,int,int,int,int,ComboBox& b)
{
  auto r=Rectangle<float>(0,0,float(w),float(h)).reduced(.5f);
  g.setColour(col::faceDark);g.fillRoundedRectangle(r,4.f);
  g.setColour(b.isMouseOver(true)?col::accent:col::line);g.drawRoundedRectangle(r,4.f,1.f);
  Path p;const float xx=float(w)-12.f, yy=float(h)*.5f;
  p.startNewSubPath(xx-4,yy-2);p.lineTo(xx,yy+2);p.lineTo(xx+4,yy-2);
  g.setColour(col::accent);g.strokePath(p,PathStrokeType(1.5f));
}
Font Look::getComboBoxFont(ComboBox&){return font(11.f,false);}
void Look::positionComboBoxText(ComboBox& b,Label& l){l.setBounds(7,0,b.getWidth()-26,b.getHeight());l.setFont(getComboBoxFont(b));}
void Look::drawButtonBackground(Graphics& g,Button& b,const Colour&,bool over,bool down)
{
  auto r=b.getLocalBounds().toFloat().reduced(.5f);
  g.setColour(b.getToggleState()?col::accent.withAlpha(.18f):down?col::accent.withAlpha(.13f):col::faceDark);
  g.fillRoundedRectangle(r,4.f);
  g.setColour(b.getToggleState()||over?col::accent:col::line);g.drawRoundedRectangle(r,4.f,1.f);
}
Font Look::getTextButtonFont(TextButton&,int){return font(11.f);}

Knob::Knob(AudioProcessorValueTreeState& s,const String& id,const String& name):label(name)
{
  slider.setSliderStyle(Slider::RotaryHorizontalVerticalDrag);
  slider.setTextBoxStyle(Slider::NoTextBox,false,0,0);
  slider.setPopupMenuEnabled(false);
  slider.setDoubleClickReturnValue(true,s.getParameter(id)->getNormalisableRange().convertFrom0to1(s.getParameter(id)->getDefaultValue()));
  addAndMakeVisible(slider);
  attachment=std::make_unique<AudioProcessorValueTreeState::SliderAttachment>(s,id,slider);
}
void Knob::paint(Graphics& g)
{
  g.setColour(col::dim);g.setFont(font(10.f));g.drawText(label,getLocalBounds().removeFromTop(17),Justification::centred);
  g.setColour(col::mod);g.setFont(FontOptions(Font::getDefaultMonospacedFontName(),10.f,Font::plain));
  g.drawText(slider.getTextFromValue(slider.getValue()),getLocalBounds().removeFromBottom(17),Justification::centred);
}
void Knob::resized()
{
  auto area=getLocalBounds().withTrimmedTop(17).withTrimmedBottom(17);
  slider.setBounds(area.withSizeKeepingCentre(std::min(area.getWidth()-4,104),std::min(area.getHeight(),104)));
}

Choice::Choice(AudioProcessorValueTreeState& s,const String& id,const String& name):label(name)
{
  if(auto* p=dynamic_cast<AudioParameterChoice*>(s.getParameter(id)))
    for(int i=0;i<p->choices.size();++i)box.addItem(p->choices[i],i+1);
  addAndMakeVisible(box);
  attachment=std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment>(s,id,box);
}
void Choice::paint(Graphics& g)
{g.setColour(col::dim);g.setFont(font(10.f));g.drawText(label,getLocalBounds().removeFromTop(17),Justification::centredLeft);}
void Choice::resized(){box.setBounds(getLocalBounds().withTrimmedTop(18).withHeight(27));}

void Section::addControl(std::unique_ptr<Component> c){addAndMakeVisible(*c);controls.push_back(std::move(c));resized();}
void Section::paint(Graphics& g)
{
  auto r=getLocalBounds().toFloat().reduced(.5f);
  g.setColour(col::face);g.fillRoundedRectangle(r,6.f);
  g.setColour(col::line);g.drawRoundedRectangle(r,6.f,1.f);
  g.setColour(col::accent);g.fillRect(12.f,16.f,3.f,10.f);
  g.setColour(col::text);g.setFont(font(13.f));
  g.drawText(title,21,11,getWidth()-30,20,Justification::centredLeft);
  g.setColour(col::line);g.fillRect(12,36,getWidth()-24,1);
  if(hint.isNotEmpty())
  {
    g.setColour(col::dim);g.setFont(font(10.f,false));
    g.drawFittedText(hint,getLocalBounds().reduced(12).removeFromBottom(30),Justification::centredLeft,2);
  }
}
void Section::resized()
{
  if(controls.empty())return;
  auto area=getLocalBounds().reduced(12).withTrimmedTop(38).withTrimmedBottom(hint.isNotEmpty()?30:0);
  const int count=int(controls.size());
  const int cols=columns>0?std::min(count,columns):std::min(count,std::max(1,area.getWidth()/80));
  const int rows=(count+cols-1)/cols;
  const int cw=area.getWidth()/cols, ch=area.getHeight()/rows;
  for(int i=0;i<count;++i) controls[size_t(i)]->setBounds(area.getX()+(i%cols)*cw,area.getY()+(i/cols)*ch,cw,ch);
}
}
