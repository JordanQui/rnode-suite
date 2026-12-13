#include "ui/D1kWidgets.h"

#include "PluginProcessor.h"
#include "dsp/Distortion.h"

namespace rnui
{

using namespace juce;

static void screen(Graphics& g, Rectangle<float> r)
{
  g.setColour(col::ledBg);
  g.fillRoundedRectangle(r, 4.f);
  g.setColour(col::line.withAlpha(0.7f));
  g.drawRoundedRectangle(r, 4.f, 1.f);
}

const Colour kTubeGlow{0xffff7a2e}; // heater / plate glow

// ===========================================================================
// Pad
// ===========================================================================

Pad::Pad(D1kProcessor& p, UiContext& u, int v) : proc(p), ui(u), voice(v) {}

Rectangle<float> Pad::learnBox() const
{
  return getLocalBounds().toFloat().reduced(6.f).removeFromTop(16.f).removeFromRight(44.f);
}

void Pad::tick()
{
  const int t = ui.live.hits[size_t(voice)].load(std::memory_order_relaxed);
  if (seen >= 0 && t != seen) glow = 1.f;
  seen = t;
  const String note = ui.text(d1k::noteParam(voice));
  const bool learning = proc.learningVoice() == voice;
  if (glow > 0.f || learning || note != shownNote)
  {
    glow = std::max(0.f, glow - 0.08f);
    shownNote = note;
    repaint();
  }
}

void Pad::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  const bool learning = proc.learningVoice() == voice;
  const float blink = learning ? (0.5f + 0.5f * std::sin(float(Time::getMillisecondCounter()) * 0.012f)) : 0.f;
  // body
  ColourGradient grad(col::faceDark.brighter(0.08f), r.getX(), r.getY(), col::faceDark.darker(0.25f), r.getX(),
                      r.getBottom(), false);
  g.setGradientFill(grad);
  g.fillRoundedRectangle(r, 7.f);
  if (glow > 0.f || down)
  {
    const float a = std::max(glow, down ? 0.6f : 0.f);
    g.setColour(col::accent.withAlpha(0.42f * a));
    g.fillRoundedRectangle(r, 7.f);
  }
  g.setColour(learning ? col::mod.withAlpha(0.4f + 0.6f * blink)
                       : (isMouseOver() || glow > 0.f ? col::accent : col::line.brighter(0.25f)));
  g.drawRoundedRectangle(r, 7.f, learning ? 2.f : 1.2f);

  // LED
  const auto led = Rectangle<float>(8.f, 8.f).withCentre({r.getX() + 13.f, r.getY() + 14.f});
  g.setColour(col::accent.withAlpha(0.18f + 0.82f * glow));
  g.fillEllipse(led);
  if (glow > 0.f)
  {
    g.setColour(col::accent.withAlpha(0.35f * glow));
    g.fillEllipse(led.expanded(5.f * glow));
  }

  // learn box
  const auto lb = learnBox();
  g.setColour(learning ? col::mod.withAlpha(0.25f + 0.3f * blink) : col::bg.withAlpha(0.5f));
  g.fillRoundedRectangle(lb, 3.f);
  g.setColour(learning ? col::mod : col::dim);
  g.setFont(uiFont(8.5f));
  g.drawText("LEARN", lb, Justification::centred);

  // name + note
  auto t = r.reduced(10.f, 6.f);
  t.removeFromTop(18.f);
  g.setColour(col::text);
  g.setFont(uiFont(13.f));
  g.drawText(d1k::voiceName(voice), t.removeFromTop(t.getHeight() * 0.55f), Justification::centredBottom);
  g.setColour(learning ? col::mod : col::dim.brighter(0.3f));
  g.setFont(monoFont(10.5f, true));
  g.drawText(learning ? String("PLAY A NOTE") : shownNote, t, Justification::centredTop);
}

void Pad::mouseDown(const MouseEvent& e)
{
  if (learnBox().contains(e.position))
  {
    proc.learnNote(proc.learningVoice() == voice ? -1 : voice);
    if (ui.show) ui.show(String(d1k::voiceName(voice)) + " NOTE", "MIDI learn: play a note");
    repaint();
    return;
  }
  down = true;
  const float vel = jlimit(0.05f, 1.f, 1.f - e.position.y / float(std::max(1, getHeight())) * 0.85f + 0.1f);
  proc.hitFromUi(voice, vel);
  if (ui.show) ui.show(String(d1k::voiceName(voice)), "hit  vel " + String(roundToInt(vel * 127.f)));
  repaint();
}

void Pad::mouseUp(const MouseEvent&)
{
  down = false;
  repaint();
}

// ===========================================================================
// Tube
// ===========================================================================

void TubeView::tick()
{
  float target;
  if (voice >= 0)
  {
    const float v = ui.live.level[size_t(voice)].load(std::memory_order_relaxed);
    target = jlimit(0.f, 1.f, std::sqrt(v / 14.f));
  }
  else
    target = jlimit(0.f, 1.f, std::sqrt(ui.live.preampIn.load(std::memory_order_relaxed) / 0.6f));
  flicker = 0.97f + 0.03f * rng.nextFloat();
  const float g2 = glow + (target > glow ? 0.6f : 0.12f) * (target - glow);
  if (std::abs(g2 - glow) > 0.002f || target > 0.01f)
  {
    glow = g2;
    repaint();
  }
}

void TubeView::paint(Graphics& g)
{
  const auto all = getLocalBounds().toFloat();
  auto r = all;
  auto readout = r.removeFromBottom(15.f);
  // glass envelope
  const float h = r.getHeight() - 4.f;
  const float w = std::min(r.getWidth() * 0.42f, h * 0.48f);
  auto glass = Rectangle<float>(w, h).withCentre({r.getCentreX(), r.getCentreY()});
  auto base = glass.removeFromBottom(h * 0.14f);

  // halo
  if (glow > 0.02f)
  {
    g.setGradientFill(ColourGradient(kTubeGlow.withAlpha(0.28f * glow), glass.getCentreX(), glass.getCentreY(),
                                     kTubeGlow.withAlpha(0.f), glass.getCentreX(),
                                     glass.getCentreY() - glass.getWidth() * 1.4f, true));
    g.fillEllipse(glass.expanded(glass.getWidth() * 0.6f, glass.getWidth() * 0.4f));
  }
  Path env;
  env.addRoundedRectangle(glass.getX(), glass.getY(), glass.getWidth(), glass.getHeight(), glass.getWidth() * 0.5f,
                          glass.getWidth() * 0.5f, true, true, false, false);
  g.setGradientFill(ColourGradient(Colour(0x22ffffff), glass.getX(), glass.getY(), Colour(0x06ffffff), glass.getRight(),
                                   glass.getY(), false));
  g.fillPath(env);
  g.setColour(Colour(0x55c8c8d8));
  g.strokePath(env, PathStrokeType(1.f));
  // getter tip
  g.setColour(Colour(0x66a0a0b0));
  g.fillEllipse(Rectangle<float>(5.f, 4.f).withCentre({glass.getCentreX(), glass.getY() + 3.f}));
  // plate (grey box), heater glow inside
  auto plate = glass.reduced(glass.getWidth() * 0.22f, glass.getHeight() * 0.18f).withTrimmedBottom(2.f);
  g.setColour(Colour(0xff3a3a44));
  g.fillRect(plate);
  const float heat = 0.35f * flicker + 0.65f * glow;
  auto slot = plate.withSizeKeepingCentre(plate.getWidth() * 0.22f, plate.getHeight() * 0.86f);
  g.setGradientFill(ColourGradient(kTubeGlow.withAlpha(0.95f * heat), slot.getCentreX(), slot.getCentreY(),
                                   kTubeGlow.withAlpha(0.15f * heat), slot.getCentreX(), slot.getY(), true));
  g.fillRect(slot);
  g.setColour(Colour(0xff55555f));
  g.drawRect(plate, 1.f);
  // micas
  g.setColour(Colour(0x55b0b0c0));
  g.drawHorizontalLine(int(plate.getY() - 3.f), glass.getX() + 3.f, glass.getRight() - 3.f);
  g.drawHorizontalLine(int(plate.getBottom() + 3.f), glass.getX() + 3.f, glass.getRight() - 3.f);
  // base
  g.setColour(Colour(0xff1e1e26));
  g.fillRoundedRectangle(base.reduced(1.f, 0.f), 2.f);
  g.setColour(col::line.brighter(0.2f));
  g.drawRoundedRectangle(base.reduced(1.f, 0.f), 2.f, 1.f);

  // type label next to the tube
  g.setColour(col::dim);
  g.setFont(monoFont(8.5f, true));
  g.drawText(type, Rectangle<float>(all.getX(), glass.getY(), glass.getX() - all.getX() - 6.f, 12.f),
             Justification::right);

  // readout
  String txt;
  if (voice >= 0 && voice < 3)
  {
    const float hz = ui.live.ringHz[size_t(voice)].load(std::memory_order_relaxed);
    txt = (hz < 100.f ? String(hz, 1) : String(roundToInt(hz))) + " Hz  " +
          String(ui.live.current[size_t(voice)].load(std::memory_order_relaxed), 2) + " mA";
  }
  else if (voice == 3)
    txt = "gate " + String(ui.live.current[3].load(std::memory_order_relaxed), 2) + " mA";
  else
    txt = "B+ " + String(ui.live.supply.load(std::memory_order_relaxed), 1) + " V  " +
          String(roundToInt(ui.live.preampI.load(std::memory_order_relaxed) * 1000.f)) + " uA";
  g.setColour(glow > 0.05f ? col::mod : col::dim);
  g.setFont(monoFont(9.5f, true));
  g.drawText(txt, readout, Justification::centred);
}

// ===========================================================================
// Distortion curve
// ===========================================================================

void DistGraph::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  screen(g, r);
  auto a = r.reduced(6.f, 6.f).withTrimmedBottom(12.f);
  a = a.withSizeKeepingCentre(std::min(a.getWidth(), a.getHeight()), std::min(a.getWidth(), a.getHeight()));
  const int amount = ui.geti(d1k::distortion);
  const float drive = d1k::DistortionGate::driveFor(float(amount));
  const bool on = amount > 0, driven = amount >= 2;
  auto X = [&](float x) { return a.getCentreX() + 0.5f * x * a.getWidth(); };
  auto Y = [&](float y) { return a.getCentreY() - 0.5f * y * a.getHeight(); };
  auto shape = [&](float x) { return driven ? d1k::DistortionGate::kMakeup * std::tanh(drive * x) : x; };
  g.setColour(col::line.withAlpha(0.6f));
  g.drawVerticalLine(int(a.getCentreX()), a.getY(), a.getBottom());
  g.drawHorizontalLine(int(a.getCentreY()), a.getX(), a.getRight());
  Path p;
  for (int i = 0; i <= 64; ++i)
  {
    const float x = -1.f + 2.f * float(i) / 64.f;
    if (i == 0) p.startNewSubPath(X(x), Y(shape(x)));
    else p.lineTo(X(x), Y(shape(x)));
  }
  g.setColour(on ? col::accent : col::dim.withAlpha(0.5f));
  g.strokePath(p, PathStrokeType(on ? 1.5f : 1.f));
  const float in = std::min(1.f, ui.live.distIn.load(std::memory_order_relaxed));
  if (on && in > 0.002f)
  {
    g.setColour(col::mod);
    g.fillEllipse(Rectangle<float>(5.f, 5.f).withCentre({X(in), Y(shape(in))}));
  }
  auto foot = r.reduced(6.f, 0.f).removeFromBottom(14.f);
  const float gate = on ? ui.live.distGate.load(std::memory_order_relaxed) : 0.f;
  const auto led = Rectangle<float>(6.f, 6.f).withCentre({foot.getX() + 4.f, foot.getCentreY()});
  g.setColour(col::accent.withAlpha(0.15f + 0.85f * gate));
  g.fillEllipse(led);
  g.setFont(monoFont(8.5f, true));
  g.setColour(on ? col::text : col::dim);
  g.drawText("GATE", foot.withTrimmedLeft(11.f), Justification::left);
  g.setColour(driven ? col::accent : col::dim);
  g.drawText(driven ? "+" + String(20.f * std::log10(drive), 0) + " dB" : (on ? "no drive" : "off"), foot,
             Justification::right);
}

// ===========================================================================
// Meter
// ===========================================================================

void Meter::tick()
{
  const float p = ui.live.peak.load(std::memory_order_relaxed);
  const float v = jlimit(0.f, 1.f, (20.f * std::log10(p + 1e-6f) + 48.f) / 48.f);
  if (std::abs(v - level) > 0.004f)
  {
    level = v;
    repaint();
  }
}

void Meter::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat();
  g.setColour(col::ledBg);
  g.fillRoundedRectangle(r, 3.f);
  const int segs = 24;
  const float h = (r.getHeight() - 4.f) / float(segs);
  for (int i = 0; i < segs; ++i)
  {
    const float v = float(i + 1) / float(segs);
    const auto s = Rectangle<float>(r.getX() + 2.f, r.getBottom() - 2.f - h * float(i + 1), r.getWidth() - 4.f, h - 1.f);
    const Colour c = i >= segs - 2 ? Colours::white : col::accent;
    g.setColour(v <= level ? c : c.withAlpha(0.08f));
    g.fillRect(s);
  }
}

// ===========================================================================
// Segment switch
// ===========================================================================

SegmentSwitch::SegmentSwitch(UiContext& u, int id, StringArray l, const String& t)
    : ui(u), paramId(id), labels(std::move(l)), title(t)
{
  att = std::make_unique<ParameterAttachment>(*ui.param(id), [this](float v) {
    value = roundToInt(v);
    repaint();
  });
  att->sendInitialUpdate();
}

Rectangle<float> SegmentSwitch::track() const
{
  auto r = getLocalBounds().toFloat();
  if (title.isNotEmpty()) r.removeFromTop(14.f);
  return r.withSizeKeepingCentre(r.getWidth(), std::min(r.getHeight(), 22.f));
}

void SegmentSwitch::paint(Graphics& g)
{
  if (title.isNotEmpty())
  {
    g.setColour(col::dim.brighter(0.35f));
    g.setFont(uiFont(9.5f));
    g.drawFittedText(title.toUpperCase(), getLocalBounds().removeFromTop(13), Justification::centred, 1);
  }
  const auto t = track();
  g.setColour(col::faceDark);
  g.fillRoundedRectangle(t, 5.f);
  g.setColour(col::line.brighter(0.15f));
  g.drawRoundedRectangle(t, 5.f, 1.f);
  const int n = labels.size();
  const float w = t.getWidth() / float(n);
  for (int i = 0; i < n; ++i)
  {
    const auto seg = Rectangle<float>(t.getX() + w * float(i), t.getY(), w, t.getHeight()).reduced(2.f);
    const bool on = i == value;
    if (on)
    {
      g.setColour(col::accent.withAlpha(0.22f));
      g.fillRoundedRectangle(seg, 4.f);
      g.setColour(col::accent);
      g.drawRoundedRectangle(seg, 4.f, 1.f);
    }
    g.setColour(on ? col::text : col::dim);
    g.setFont(uiFont(9.5f));
    g.drawFittedText(labels[i], seg.toNearestInt(), Justification::centred, 1);
  }
}

void SegmentSwitch::mouseDown(const MouseEvent& e)
{
  const auto t = track();
  if (!t.contains(e.position)) return;
  const int i = jlimit(0, labels.size() - 1, int((e.position.x - t.getX()) / t.getWidth() * float(labels.size())));
  att->setValueAsCompleteGesture(float(i));
  if (ui.show) ui.show(String(d1k::paramDefs()[size_t(paramId)].name).toUpperCase(), ui.text(paramId));
}

} // namespace rnui
