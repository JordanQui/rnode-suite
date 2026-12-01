#include "ui/TomWidgets.h"

#include "PluginProcessor.h"
#include "dsp/Distortion.h"
#include "dsp/Toms.h"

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

static String hzText(float hz)
{
  if (hz <= 0.f) return "--";
  return hz >= 1000.f ? String(hz / 1000.f, hz >= 10000.f ? 1 : 2) + "k" : String(roundToInt(hz));
}

// ===========================================================================
// Engine menu
// ===========================================================================

EngineMenu::EngineMenu(TomProcessor& p, UiContext& u) : proc(p), ui(u)
{
  static const char* groups[] = {"DRUM MACHINE", "SYNTH", "PHYSICAL", "MUTABLE"};
  for (auto* grp : groups)
  {
    box.addSectionHeading(grp);
    for (int e = 0; e < tom::kNumEngines; ++e)
      if (String(tom::engineSpec(e).group) == grp) box.addItem(tom::engineSpec(e).name, e + 1);
  }
  box.onChange = [this] {
    const int id = box.getSelectedId();
    if (id > 0 && id - 1 != ui.geti(tom::engine)) choose(id - 1);
  };
  // < > step through the engines in the order of the MDM1 menu
  prev.onClick = [this] { choose((ui.geti(tom::engine) + tom::kNumEngines - 1) % tom::kNumEngines); };
  next.onClick = [this] { choose((ui.geti(tom::engine) + 1) % tom::kNumEngines); };
  prev.setTooltip("Previous engine (MDM1 menu order)");
  next.setTooltip("Next engine (MDM1 menu order)");
  addAndMakeVisible(box);
  addAndMakeVisible(prev);
  addAndMakeVisible(next);
  refresh();
}

void EngineMenu::choose(int e)
{
  proc.selectEngine(e);
  refresh();
  const auto& spec = tom::engineSpec(e);
  if (ui.show) ui.show("ENGINE  " + String(spec.name).toUpperCase(), spec.hint);
}

void EngineMenu::refresh()
{
  const int e = ui.geti(tom::engine);
  if (e == shown) return;
  shown = e;
  box.setSelectedId(e + 1, dontSendNotification);
  box.setTooltip(String(tom::engineSpec(e).name) + ": " + tom::engineSpec(e).hint
                 + ". Choosing an engine brings its faders back to their MDM1 defaults.");
}

void EngineMenu::resized()
{
  auto r = getLocalBounds();
  next.setBounds(r.removeFromRight(28));
  r.removeFromRight(3);
  prev.setBounds(r.removeFromRight(28));
  r.removeFromRight(5);
  box.setBounds(r);
}

// ===========================================================================
// Depth dial / slot column
// ===========================================================================

DepthKnob::DepthKnob(UiContext& u, int id, const String& l, Colour c) : ui(u), paramId(id), label(l), colour(c)
{
  slider.setSliderStyle(Slider::RotaryHorizontalVerticalDrag);
  slider.setRotaryParameters(MathConstants<float>::pi * 1.2f, MathConstants<float>::pi * 2.8f, true);
  slider.setMouseDragSensitivity(160);
  slider.setTextBoxStyle(Slider::NoTextBox, false, 0, 0);
  slider.setPopupMenuEnabled(false);
  slider.setVelocityModeParameters(0.25, 1, 0.0, true, ModifierKeys::shiftModifier);
  slider.setDoubleClickReturnValue(true, 0.0);
  slider.setColour(Slider::rotarySliderFillColourId, colour);
  addAndMakeVisible(slider);
  att = std::make_unique<AudioProcessorValueTreeState::SliderAttachment>(ui.apvts, tom::paramDefs()[size_t(id)].id,
                                                                         slider);
  slider.onValueChange = [this] {
    showValue();
    repaint();
  };
  slider.onHover = [this](bool in) {
    if (in) showValue();
  };
}

void DepthKnob::showValue()
{
  if (ui.show) ui.show(label + " > " + target.toUpperCase(), ui.text(paramId) + " of the fader travel");
}

void DepthKnob::refresh()
{
  const auto t = ui.text(paramId);
  if (t != lastText)
  {
    lastText = t;
    repaint();
  }
}

void DepthKnob::resized()
{
  auto r = getLocalBounds();
  r.removeFromBottom(11);
  const int s = std::min(r.getWidth(), r.getHeight());
  slider.setBounds(r.withSizeKeepingCentre(s, s));
}

void DepthKnob::paint(Graphics& g)
{
  const bool on = std::abs(ui.get(paramId)) > 0.0005f;
  g.setColour(on ? colour : col::dim);
  g.setFont(uiFont(8.f));
  g.drawText(label, getLocalBounds().removeFromBottom(11), Justification::centred);
}

SlotColumn::SlotColumn(UiContext& u, int s)
    : ui(u), slot(s), vel(u, tom::velParam(s), "VEL", col::accent), wheel(u, tom::wheelParam(s), "MW", col::mod)
{
  slider.setSliderStyle(Slider::LinearVertical);
  slider.setMouseDragSensitivity(200);
  slider.setTextBoxStyle(Slider::NoTextBox, false, 0, 0);
  slider.setPopupMenuEnabled(false);
  slider.setVelocityModeParameters(0.25, 1, 0.0, true, ModifierKeys::shiftModifier);
  addAndMakeVisible(slider);
  addAndMakeVisible(vel);
  addAndMakeVisible(wheel);
  att = std::make_unique<AudioProcessorValueTreeState::SliderAttachment>(
      ui.apvts, tom::paramDefs()[size_t(tom::slotParam(s))].id, slider);
  slider.onValueChange = [this] {
    showValue();
    repaint();
  };
  slider.onHover = [this](bool in) {
    if (in) showValue();
  };
  vel.setTooltip("Velocity depth (MDM1 \"vel\"): at velocity 127 the sound is the fader, softer hits move it by up to "
                 "this part of its travel. Right = soft hits lower it, left = soft hits raise it. Double click = 0");
  wheel.setTooltip("Mod wheel depth (MDM1 \"mw\", CC1): the wheel moves the fader by up to this part of its travel, "
                   "also on the hit that is ringing. Double click = 0");
}

void SlotColumn::setEngine(int engine)
{
  const auto& spec = tom::engineSpec(engine);
  if (slot >= int(spec.params.size())) return;
  const auto& p = spec.params[size_t(slot)];
  label = p.label;
  setTooltip(String(p.tip) + ". Shift = fine, double click = MDM1 default");
  slider.setDoubleClickReturnValue(true, double(tom::slotPosition(p, p.def)));
  vel.setTarget(label);
  wheel.setTarget(label);
  lastText.clear();
  repaint();
}

void SlotColumn::showValue()
{
  if (ui.show) ui.show(label.toUpperCase(), ui.text(tom::slotParam(slot)));
}

void SlotColumn::refresh()
{
  const auto t = ui.text(tom::slotParam(slot));
  if (t != lastText)
  {
    lastText = t;
    repaint();
  }
  vel.refresh();
  wheel.refresh();
}

void SlotColumn::resized()
{
  auto r = getLocalBounds();
  r.removeFromTop(16);
  auto bottom = r.removeFromBottom(40);
  r.removeFromBottom(17);
  slider.setBounds(r.withSizeKeepingCentre(std::min(r.getWidth(), 58), r.getHeight()));
  const int w = bottom.getWidth() / 2;
  vel.setBounds(bottom.removeFromLeft(w));
  wheel.setBounds(bottom);
}

void SlotColumn::paint(Graphics& g)
{
  auto r = getLocalBounds();
  const bool hot = slider.isMouseOverOrDragging();
  g.setColour(hot ? col::text : col::dim.brighter(0.45f));
  g.setFont(uiFont(9.5f));
  g.drawFittedText(label.toUpperCase(), r.removeFromTop(14), Justification::centred, 1);
  r.removeFromBottom(40);
  g.setColour(hot ? col::accent : col::text.withAlpha(0.85f));
  g.setFont(monoFont(10.f, true));
  g.drawFittedText(ui.text(tom::slotParam(slot)), r.removeFromBottom(15), Justification::centred, 1);
}

// ===========================================================================
// Trigger pad
// ===========================================================================

void TriggerPad::tick()
{
  const int t = ui.live.triggers.load(std::memory_order_relaxed);
  if (seen >= 0 && t != seen) glow = 1.f;
  seen = t;
  if (glow > 0.f)
  {
    glow = std::max(0.f, glow - 0.12f);
    repaint();
  }
}

void TriggerPad::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat();
  const auto led = Rectangle<float>(10.f, 10.f).withCentre({8.f, r.getCentreY()});
  g.setColour(col::accent.withAlpha(0.15f + 0.85f * glow));
  g.fillEllipse(led);
  if (glow > 0.f)
  {
    g.setColour(col::accent.withAlpha(0.35f * glow));
    g.fillEllipse(led.expanded(5.f * glow));
  }
  const auto btn = Rectangle<float>(r.getX() + 22.f, r.getY() + 2.f, r.getWidth() - 24.f, r.getHeight() - 4.f);
  g.setColour(down ? col::accent.withAlpha(0.35f) : col::faceDark);
  g.fillRoundedRectangle(btn, 5.f);
  g.setColour(down || isMouseOver() ? col::accent : col::line.brighter(0.3f));
  g.drawRoundedRectangle(btn, 5.f, 1.f);
  g.setColour(col::text);
  g.setFont(uiFont(10.f));
  g.drawText("TRIGGER", btn, Justification::centred);
}

void TriggerPad::mouseDown(const MouseEvent&)
{
  down = true;
  if (onHit) onHit();
  repaint();
}

void TriggerPad::mouseUp(const MouseEvent&)
{
  down = false;
  repaint();
}

// ===========================================================================
// Last hit
// ===========================================================================

void HitGraph::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  screen(g, r);
  const auto a = r.reduced(8.f, 8.f).withTrimmedBottom(12.f).withTrimmedTop(10.f);
  constexpr int N = tom::LiveState::kHitSize;
  const int len = std::min(N, ui.live.hitLen.load(std::memory_order_relaxed));
  // pitch grid (log, 20 Hz .. 10 kHz)
  const float lo = std::log2(20.f), hi = std::log2(10000.f);
  auto Yhz = [&](float hz) { return a.getBottom() - (std::log2(std::max(hz, 20.f)) - lo) / (hi - lo) * a.getHeight(); };
  g.setFont(monoFont(8.5f));
  for (float f : {50.f, 100.f, 1000.f})
  {
    g.setColour(col::line.withAlpha(0.6f));
    g.drawHorizontalLine(int(Yhz(f)), a.getX(), a.getRight());
    g.setColour(col::mod.withAlpha(0.45f));
    g.drawText(hzText(f), Rectangle<float>(a.getRight() - 30.f, Yhz(f) - 10.f, 30.f, 10.f), Justification::right);
  }
  if (len < 2)
  {
    g.setColour(col::dim);
    g.setFont(uiFont(10.f));
    g.drawText("PLAY A KEY OR TRIGGER", a, Justification::centred);
    return;
  }
  float amp[N], hz[N];
  float peak = 1e-6f, startHz = 0.f;
  for (int i = 0; i < len; ++i)
  {
    amp[i] = ui.live.hitAmp[size_t(i)].load(std::memory_order_relaxed);
    hz[i] = ui.live.hitHz[size_t(i)].load(std::memory_order_relaxed);
    peak = std::max(peak, amp[i]);
    startHz = std::max(startHz, hz[i]);
  }
  // envelope: the highest peak over the next 40 ms (longer than a period of
  // the lowest kicks), so the display follows the envelope, not the cycles
  {
    const int w = int(0.04f / tom::LiveState::kHitStep);
    for (int i = 0; i < len; ++i)
      for (int j = i + 1; j < std::min(len, i + w); ++j) amp[i] = std::max(amp[i], amp[j]);
  }
  // length to -40 dB of the peak
  int end = 0;
  for (int i = 0; i < len; ++i)
    if (amp[i] > peak * 0.01f) end = i;
  const int span = jlimit(40, N, end + 8);
  auto X = [&](int i) { return a.getX() + a.getWidth() * float(i) / float(span - 1); };
  auto Ya = [&](float v) { return a.getBottom() - v / peak * a.getHeight(); };
  const int shownLen = std::min(len, span);

  Path env;
  env.startNewSubPath(X(0), a.getBottom());
  for (int i = 0; i < shownLen; ++i) env.lineTo(X(i), Ya(amp[i]));
  Path fill(env);
  fill.lineTo(X(shownLen - 1), a.getBottom());
  fill.closeSubPath();
  g.setGradientFill(ColourGradient(col::accent.withAlpha(0.3f), 0.f, a.getY(), col::accent.withAlpha(0.03f), 0.f,
                                   a.getBottom(), false));
  g.fillPath(fill);
  g.setColour(col::accent);
  g.strokePath(env, PathStrokeType(1.4f));

  Path sweep;
  bool started = false;
  for (int i = 0; i < shownLen; ++i)
  {
    if (hz[i] <= 0.f || amp[i] < peak * 0.003f) continue;
    if (!started) sweep.startNewSubPath(X(i), Yhz(hz[i]));
    else sweep.lineTo(X(i), Yhz(hz[i]));
    started = true;
  }
  if (started)
  {
    g.setColour(col::mod.withAlpha(0.2f));
    g.strokePath(sweep, PathStrokeType(4.f));
    g.setColour(col::mod);
    g.strokePath(sweep, PathStrokeType(1.4f));
  }

  const float endHz = hz[std::max(0, std::min(end, len - 1))];
  const float t40 = float(double(end + 1) * tom::LiveState::kHitStep);
  g.setFont(monoFont(9.f, true));
  g.setColour(col::mod);
  g.drawText("SWEEP " + hzText(startHz) + " > " + hzText(endHz) + " Hz",
             Rectangle<float>(r.getX() + 8.f, r.getY() + 3.f, r.getWidth() * 0.6f, 11.f), Justification::left);
  g.setColour(col::accent);
  g.drawText("-40 dB " + (t40 < 1.f ? String(roundToInt(t40 * 1000.f)) + " ms" : String(t40, 2) + " s"),
             Rectangle<float>(r.getX() + 8.f, r.getBottom() - 15.f, r.getWidth() * 0.5f, 11.f), Justification::left);
  g.setColour(col::dim);
  g.drawText("peak " + String(20.f * std::log10(peak), 1) + " dB",
             Rectangle<float>(r.getCentreX(), r.getBottom() - 15.f, r.getWidth() * 0.5f - 8.f, 11.f),
             Justification::right);
}

// ===========================================================================
// EQ
// ===========================================================================

static const int kEqFreq[4] = {tom::lowFreq, tom::mid1Freq, tom::mid2Freq, tom::highFreq};
static const int kEqGain[4] = {tom::lowGain, tom::mid1Gain, tom::mid2Gain, tom::highGain};
static const int kEqQ[4] = {tom::lowQ, tom::mid1Q, tom::mid2Q, tom::highQ};
static const char* const kEqNames[4] = {"LOW", "MID 1", "MID 2", "HIGH"};
static constexpr float kDbTop = 20.f, kDbBottom = -36.f;

EqGraph::EqGraph(UiContext& u) : ui(u)
{
  setTooltip("EQ of the MDM1 strip: drag a point (frequency in its band / gain), wheel = Q, double click = 0 dB");
}

Rectangle<float> EqGraph::plot() const { return getLocalBounds().toFloat().reduced(8.f, 8.f).withTrimmedBottom(10.f); }

float EqGraph::xOf(float hz) const
{
  const auto a = plot();
  const float lo = std::log2(20.f), hi = std::log2(20000.f);
  return a.getX() + (std::log2(std::max(hz, 1.f)) - lo) / (hi - lo) * a.getWidth();
}

float EqGraph::yOf(float db) const
{
  const auto a = plot();
  return a.getY() + (kDbTop - jlimit(kDbBottom, kDbTop, db)) / (kDbTop - kDbBottom) * a.getHeight();
}

int EqGraph::nodeAt(Point<float> p) const
{
  int best = -1;
  float bestD = 14.f;
  for (int b = 0; b < 4; ++b)
  {
    const float d = p.getDistanceFrom({xOf(float(ui.get(kEqFreq[b]))), yOf(float(ui.get(kEqGain[b])))});
    if (d < bestD)
    {
      bestD = d;
      best = b;
    }
  }
  if (best >= 0) return best;
  // else the band whose frequency range is under the mouse
  for (int b = 0; b < 4; ++b)
  {
    const auto& d = tom::paramDefs()[size_t(kEqFreq[b])];
    if (p.x >= xOf(float(d.min)) && p.x <= xOf(float(d.max))) return b;
  }
  return -1;
}

void EqGraph::showBand(int b)
{
  if (b < 0 || !ui.show) return;
  ui.show("EQ " + String(kEqNames[b]),
          ui.text(kEqFreq[b]) + "  " + ui.text(kEqGain[b]) + "  Q " + ui.text(kEqQ[b]));
}

void EqGraph::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  screen(g, r);
  const auto a = plot();
  g.setColour(col::line.withAlpha(0.6f));
  for (float f : {100.f, 1000.f, 10000.f}) g.drawVerticalLine(int(xOf(f)), a.getY(), a.getBottom());
  for (float db : {12.f, 0.f, -12.f, -24.f}) g.drawHorizontalLine(int(yOf(db)), a.getX(), a.getRight());
  g.setColour(col::dim);
  g.setFont(monoFont(8.5f));
  g.drawText("100", Rectangle<float>(xOf(100.f) - 15.f, a.getBottom(), 30.f, 10.f), Justification::centred);
  g.drawText("1k", Rectangle<float>(xOf(1000.f) - 15.f, a.getBottom(), 30.f, 10.f), Justification::centred);
  g.drawText("10k", Rectangle<float>(xOf(10000.f) - 15.f, a.getBottom(), 30.f, 10.f), Justification::centred);

  tom::EqSettings s;
  for (int b = 0; b < 4; ++b)
  {
    s.freq[b] = ui.get(kEqFreq[b]);
    s.gain[b] = ui.get(kEqGain[b]);
    s.q[b] = ui.get(kEqQ[b]);
  }
  tom::Biquad bq[4];
  tom::eqDesign(s, 48000.0, bq);
  Path p;
  const int n = 140;
  for (int i = 0; i <= n; ++i)
  {
    const float hz = std::exp2(std::log2(20.f) + (std::log2(20000.f) - std::log2(20.f)) * float(i) / float(n));
    double mag = 1.0;
    for (auto& b : bq) mag *= b.magnitude(hz, 48000.0);
    const float db = float(20.0 * std::log10(mag + 1e-9));
    if (i == 0) p.startNewSubPath(a.getX(), yOf(db));
    else p.lineTo(xOf(hz), yOf(db));
  }
  Path fill(p);
  fill.lineTo(a.getRight(), yOf(0.f));
  fill.lineTo(a.getX(), yOf(0.f));
  fill.closeSubPath();
  g.setColour(col::accent.withAlpha(0.12f));
  g.fillPath(fill);
  g.setColour(col::accent);
  g.strokePath(p, PathStrokeType(1.6f));

  static const char* tags[4] = {"L", "M1", "M2", "H"};
  for (int b = 0; b < 4; ++b)
  {
    const Point<float> c(xOf(float(s.freq[b])), yOf(float(s.gain[b])));
    const bool hot = b == drag || b == hover;
    const bool on = std::abs(s.gain[b]) > 0.05f;
    if (hot)
    {
      g.setColour(col::mod.withAlpha(0.25f));
      g.fillEllipse(Rectangle<float>(18.f, 18.f).withCentre(c));
    }
    g.setColour(on ? col::mod : col::dim);
    g.fillEllipse(Rectangle<float>(8.f, 8.f).withCentre(c));
    g.setColour(hot ? col::text : col::dim);
    g.setFont(monoFont(8.5f, true));
    g.drawText(tags[b], Rectangle<float>(c.x - 12.f, c.y - 17.f, 24.f, 10.f), Justification::centred);
  }
}

void EqGraph::mouseDown(const MouseEvent& e)
{
  drag = nodeAt(e.position);
  if (drag < 0) return;
  ui.param(kEqFreq[drag])->beginChangeGesture();
  ui.param(kEqGain[drag])->beginChangeGesture();
  mouseDrag(e);
}

void EqGraph::mouseDrag(const MouseEvent& e)
{
  if (drag < 0) return;
  const auto a = plot();
  const auto& fd = tom::paramDefs()[size_t(kEqFreq[drag])];
  const float lo = std::log2(20.f), hi = std::log2(20000.f);
  const tom::Real hz = jlimit(fd.min, fd.max, tom::Real(std::exp2(lo + (e.position.x - a.getX()) / a.getWidth() * (hi - lo))));
  const float db = jlimit(-60.f, 20.f, kDbTop - (e.position.y - a.getY()) / a.getHeight() * (kDbTop - kDbBottom));
  auto* pf = ui.param(kEqFreq[drag]);
  auto* pg = ui.param(kEqGain[drag]);
  pf->setValueNotifyingHost(pf->convertTo0to1(float(hz)));
  pg->setValueNotifyingHost(pg->convertTo0to1(std::abs(db) < 0.4f ? 0.f : db));
  showBand(drag);
  repaint();
}

void EqGraph::mouseUp(const MouseEvent&)
{
  if (drag < 0) return;
  ui.param(kEqFreq[drag])->endChangeGesture();
  ui.param(kEqGain[drag])->endChangeGesture();
  drag = -1;
  repaint();
}

void EqGraph::mouseDoubleClick(const MouseEvent& e)
{
  const int b = nodeAt(e.position);
  if (b < 0) return;
  ui.set(kEqGain[b], 0.f);
  showBand(b);
  repaint();
}

void EqGraph::mouseWheelMove(const MouseEvent& e, const MouseWheelDetails& w)
{
  const int b = nodeAt(e.position);
  if (b < 0) return;
  const auto& qd = tom::paramDefs()[size_t(kEqQ[b])];
  ui.set(kEqQ[b], jlimit(qd.min, qd.max, ui.get(kEqQ[b]) * std::exp2(tom::Real(w.deltaY) * 2.)));
  showBand(b);
  repaint();
}

void EqGraph::mouseMove(const MouseEvent& e)
{
  const int b = nodeAt(e.position);
  if (b != hover)
  {
    hover = b;
    showBand(b);
    repaint();
  }
}

void EqGraph::mouseExit(const MouseEvent&)
{
  hover = -1;
  repaint();
}

// ===========================================================================
// Play meters
// ===========================================================================

void PlayMeters::tick()
{
  const float w = ui.live.wheel.load(std::memory_order_relaxed), t = ui.live.touch.load(std::memory_order_relaxed);
  const int v = ui.live.voices.load(std::memory_order_relaxed);
  if (std::abs(w - wheel) > 0.004f || std::abs(t - touch) > 0.004f || v != voices)
  {
    wheel = w;
    touch = t;
    voices = v;
    repaint();
  }
}

void PlayMeters::paint(Graphics& g)
{
  auto r = getLocalBounds().toFloat();
  auto bar = [&](Rectangle<float> b, float v, Colour c, const String& name) {
    auto t = b.removeFromBottom(12.f);
    g.setColour(col::ledBg);
    g.fillRoundedRectangle(b, 3.f);
    g.setColour(col::line);
    g.drawRoundedRectangle(b, 3.f, 1.f);
    const auto fillR = b.reduced(3.f).withTrimmedTop((b.getHeight() - 6.f) * (1.f - jlimit(0.f, 1.f, v)));
    g.setColour(c.withAlpha(0.85f));
    g.fillRoundedRectangle(fillR, 2.f);
    g.setColour(col::dim);
    g.setFont(uiFont(8.f));
    g.drawText(name, t, Justification::centred);
  };
  const float w = r.getWidth() / 3.f;
  bar(r.removeFromLeft(w).reduced(5.f, 0.f), std::max(0.f, wheel), col::mod, "WHEEL");
  bar(r.removeFromLeft(w).reduced(5.f, 0.f), std::max(0.f, touch), col::accent, "PRESS");
  // ringing hits
  auto vr = r.reduced(5.f, 0.f);
  auto t = vr.removeFromBottom(12.f);
  g.setColour(col::dim);
  g.setFont(uiFont(8.f));
  g.drawText("HITS", t, Justification::centred);
  const float h = (vr.getHeight() - 4.f) / 8.f;
  for (int i = 0; i < 8; ++i)
  {
    const auto d = Rectangle<float>(vr.getX() + 3.f, vr.getBottom() - h * float(i + 1), vr.getWidth() - 6.f, h - 2.f);
    g.setColour(i < voices ? col::accent : col::accent.withAlpha(0.08f));
    g.fillRoundedRectangle(d, 1.5f);
  }
}

// ===========================================================================
// Distortion curve
// ===========================================================================

void DistGraph::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  screen(g, r);
  auto a = r.reduced(8.f, 8.f).withTrimmedBottom(14.f);
  a = a.withSizeKeepingCentre(std::min(a.getWidth(), a.getHeight()), std::min(a.getWidth(), a.getHeight()));
  const int amount = ui.geti(tom::distortion);
  const tom::Real drive = tom::DistortionGate::driveFor(tom::Real(amount));
  const bool on = amount > 0, driven = amount >= 2;
  auto X = [&](float x) { return a.getCentreX() + 0.5f * x * a.getWidth(); };
  auto Y = [&](float y) { return a.getCentreY() - 0.5f * y * a.getHeight(); };
  auto shape = [&](float x) { return driven ? float(tom::DistortionGate::kMakeup * std::tanh(drive * x)) : x; };

  g.setColour(col::line.withAlpha(0.6f));
  g.drawVerticalLine(int(a.getCentreX()), a.getY(), a.getBottom());
  g.drawHorizontalLine(int(a.getCentreY()), a.getX(), a.getRight());

  Path p;
  const int n = 96;
  for (int i = 0; i <= n; ++i)
  {
    const float x = -1.f + 2.f * float(i) / float(n);
    if (i == 0) p.startNewSubPath(X(x), Y(shape(x)));
    else p.lineTo(X(x), Y(shape(x)));
  }
  g.setColour(on ? col::accent : col::dim.withAlpha(0.5f));
  g.strokePath(p, PathStrokeType(on ? 1.6f : 1.f));

  // live input peak on the curve
  const float in = std::min(1.f, ui.live.distIn.load(std::memory_order_relaxed));
  if (on && in > 0.002f)
  {
    g.setColour(col::mod.withAlpha(0.5f));
    g.drawVerticalLine(int(X(in)), a.getY(), a.getBottom());
    g.setColour(col::mod);
    g.fillEllipse(Rectangle<float>(6.f, 6.f).withCentre({X(in), Y(shape(in))}));
  }

  // footer: gate LED, drive
  auto foot = r.reduced(8.f, 0.f).removeFromBottom(16.f);
  const float gate = on ? ui.live.distGate.load(std::memory_order_relaxed) : 0.f;
  const auto led = Rectangle<float>(7.f, 7.f).withCentre({foot.getX() + 4.f, foot.getCentreY()});
  g.setColour(col::accent.withAlpha(0.15f + 0.85f * gate));
  g.fillEllipse(led);
  if (gate > 0.05f)
  {
    g.setColour(col::accent.withAlpha(0.3f * gate));
    g.fillEllipse(led.expanded(3.f));
  }
  g.setFont(monoFont(9.f, true));
  g.setColour(on ? col::text : col::dim);
  g.drawText("GATE", foot.withTrimmedLeft(12.f), Justification::left);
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
    const bool lit = v <= level;
    const Colour c = i >= segs - 2 ? Colours::white : col::accent;
    g.setColour(lit ? c : c.withAlpha(0.08f));
    g.fillRect(s);
  }
}

// ===========================================================================
// Tuning
// ===========================================================================

TuningBox::TuningBox(TomProcessor& p, UiContext& u)
    : proc(p), ui(u), system(u, tom::tuning, "Tuning"), root(u, tom::tuningRoot, "Root")
{
  for (Component* c : {static_cast<Component*>(&system), static_cast<Component*>(&root),
                       static_cast<Component*>(&loadScl), static_cast<Component*>(&loadKbm)})
    addAndMakeVisible(*c);
  loadScl.onClick = [this] { load(false); };
  loadKbm.onClick = [this] { load(true); };
  loadScl.setTooltip("Load a Scala scale (.scl): selects the 'Scala File' tuning");
  loadKbm.setTooltip("Optional Scala keyboard mapping (.kbm) for the loaded scale");
}

void TuningBox::load(bool kbm)
{
  chooser = std::make_unique<FileChooser>(kbm ? "Load a Scala keyboard mapping" : "Load a Scala scale",
                                          File::getSpecialLocation(File::userHomeDirectory), kbm ? "*.kbm" : "*.scl");
  chooser->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                       [this, kbm](const FileChooser& fc) {
                         const auto f = fc.getResult();
                         if (!f.existsAsFile()) return;
                         const auto text = f.loadFileAsString();
                         if (kbm) proc.setScala(proc.scalaText(), text);
                         else proc.setScala(text, proc.kbmText());
                         ui.set(tom::tuning, float(tom::kTunScala));
                         if (ui.show) ui.show("TUNING LOADED", f.getFileName().toUpperCase());
                       });
}

void TuningBox::resized()
{
  auto r = getLocalBounds();
  auto top = r.removeFromTop(38);
  system.setBounds(top.removeFromLeft(top.getWidth() * 64 / 100).reduced(2, 0));
  root.setBounds(top.reduced(2, 0));
  r.removeFromTop(4);
  auto b = r.removeFromTop(22);
  loadScl.setBounds(b.removeFromLeft(b.getWidth() * 64 / 100).reduced(2, 0));
  loadKbm.setBounds(b.reduced(2, 0));
}

void TuningBox::refresh()
{
  String s;
  const int sys = ui.geti(tom::tuning);
  const auto& info = proc.tuningInfo();
  if (sys == tom::kTunMtsEsp) s = String("MTS-ESP: ") + (proc.mtsMasterConnected() ? "master connected" : "no master");
  else if (!info.ok) s = "ERROR " + String(info.error);
  else s = String(info.name) + "  " + String(info.degrees) + " notes";
  if (s != shown)
  {
    shown = s;
    repaint();
  }
}

void TuningBox::paint(Graphics& g)
{
  auto r = getLocalBounds().withTrimmedTop(66).toFloat();
  if (r.getHeight() < 12.f) return;
  g.setColour(col::ledBg);
  g.fillRoundedRectangle(r.withHeight(18.f), 3.f);
  g.setColour(col::led);
  g.setFont(monoFont(10.5f));
  g.drawFittedText(shown, r.withHeight(18.f).reduced(6.f, 0.f).toNearestInt(), Justification::centredLeft, 1);
}

} // namespace rnui
