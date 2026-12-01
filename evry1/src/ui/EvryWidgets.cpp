#include "ui/EvryWidgets.h"

#include "PluginProcessor.h"
#include "dsp/Distortion.h"
#include "dsp/Synths.h"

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

EngineMenu::EngineMenu(EvryProcessor& p, UiContext& u) : proc(p), ui(u)
{
  // the families in the order of the studio catalogue (~mpeSynthDefs)
  StringArray groups;
  for (int e = 0; e < evry::numSynths(); ++e) groups.addIfNotAlreadyThere(evry::synthSpec(e).group);
  for (auto& grp : groups)
  {
    box.addSectionHeading(grp.toUpperCase());
    for (int e = 0; e < evry::numSynths(); ++e)
      if (String(evry::synthSpec(e).group) == grp) box.addItem(evry::synthSpec(e).name, e + 1);
  }
  box.onChange = [this] {
    const int id = box.getSelectedId();
    if (id > 0 && id - 1 != ui.geti(evry::synth)) choose(id - 1);
  };
  const int n = evry::numSynths();
  prev.onClick = [this, n] { choose((ui.geti(evry::synth) + n - 1) % n); };
  next.onClick = [this, n] { choose((ui.geti(evry::synth) + 1) % n); };
  prev.setTooltip("Previous synth (studio catalogue order)");
  next.setTooltip("Next synth (studio catalogue order)");
  addAndMakeVisible(box);
  addAndMakeVisible(prev);
  addAndMakeVisible(next);
  refresh();
}

void EngineMenu::choose(int e)
{
  proc.selectSynth(e);
  refresh();
  const auto& spec = evry::synthSpec(e);
  if (ui.show) ui.show("SYNTH  " + String(spec.name).toUpperCase(), spec.hint);
}

void EngineMenu::refresh()
{
  const int e = ui.geti(evry::synth);
  if (e == shown) return;
  shown = e;
  box.setSelectedId(e + 1, dontSendNotification);
  box.setTooltip(String(evry::synthSpec(e).def) + ": " + evry::synthSpec(e).hint
                 + ". Choosing a synth brings Ctrl 1 / Ctrl 2 back to its SynthDef defaults.");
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
// EQ
// ===========================================================================

static const int kEqFreq[4] = {evry::lowFreq, evry::mid1Freq, evry::mid2Freq, evry::highFreq};
static const int kEqGain[4] = {evry::lowGain, evry::mid1Gain, evry::mid2Gain, evry::highGain};
static const int kEqQ[4] = {evry::lowQ, evry::mid1Q, evry::mid2Q, evry::highQ};
static const char* const kEqNames[4] = {"LOW", "MID 1", "MID 2", "HIGH"};
static constexpr float kDbTop = 20.f, kDbBottom = -36.f;

EqGraph::EqGraph(UiContext& u) : ui(u)
{
  setTooltip("EQ of the mpeStrip: drag a point (frequency in its band / gain), wheel = Q, double click = 0 dB");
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
    const auto& d = evry::paramDefs()[size_t(kEqFreq[b])];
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

  evry::EqSettings s;
  for (int b = 0; b < 4; ++b)
  {
    s.freq[b] = ui.get(kEqFreq[b]);
    s.gain[b] = ui.get(kEqGain[b]);
    s.q[b] = ui.get(kEqQ[b]);
  }
  evry::Biquad bq[4];
  evry::eqDesign(s, 48000.0, bq);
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
  const auto& fd = evry::paramDefs()[size_t(kEqFreq[drag])];
  const float lo = std::log2(20.f), hi = std::log2(20000.f);
  const evry::Real hz = jlimit(fd.min, fd.max, evry::Real(std::exp2(lo + (e.position.x - a.getX()) / a.getWidth() * (hi - lo))));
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
  const auto& qd = evry::paramDefs()[size_t(kEqQ[b])];
  ui.set(kEqQ[b], jlimit(qd.min, qd.max, ui.get(kEqQ[b]) * std::exp2(evry::Real(w.deltaY) * 2.)));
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
  const float v[4] = {ui.live.amp.load(std::memory_order_relaxed), ui.live.mod.load(std::memory_order_relaxed),
                      ui.live.bend.load(std::memory_order_relaxed), ui.live.wheel.load(std::memory_order_relaxed)};
  const int n = ui.live.voices.load(std::memory_order_relaxed);
  bool changed = n != voices;
  for (int k = 0; k < 4; ++k) changed = changed || std::abs(v[k] - vals[k]) > 0.004f;
  if (!changed) return;
  for (int k = 0; k < 4; ++k) vals[k] = v[k];
  voices = n;
  repaint();
}

void PlayMeters::paint(Graphics& g)
{
  auto r = getLocalBounds().toFloat();
  auto bar = [&](Rectangle<float> b, float v, Colour c, const String& name, bool bipolar) {
    auto t = b.removeFromBottom(12.f);
    g.setColour(col::ledBg);
    g.fillRoundedRectangle(b, 3.f);
    g.setColour(col::line);
    g.drawRoundedRectangle(b, 3.f, 1.f);
    auto in = b.reduced(3.f);
    g.setColour(c.withAlpha(0.85f));
    if (bipolar)
    {
      const float mid = in.getCentreY(), y = mid - jlimit(-1.f, 1.f, v) * in.getHeight() * 0.5f;
      g.fillRoundedRectangle(Rectangle<float>(in.getX(), std::min(mid, y), in.getWidth(), std::abs(y - mid) + 1.f), 2.f);
    }
    else
      g.fillRoundedRectangle(in.withTrimmedTop(in.getHeight() * (1.f - jlimit(0.f, 1.f, v))), 2.f);
    g.setColour(col::dim);
    g.setFont(uiFont(8.f));
    g.drawText(name, t, Justification::centred);
  };
  const float w = r.getWidth() / 5.f;
  bar(r.removeFromLeft(w).reduced(4.f, 0.f), std::max(0.f, vals[0]), col::accent, "PRESS", false);
  bar(r.removeFromLeft(w).reduced(4.f, 0.f), std::max(0.f, vals[1]), col::mod, "SLIDE", false);
  bar(r.removeFromLeft(w).reduced(4.f, 0.f), vals[2], col::mod, "BEND", true);
  bar(r.removeFromLeft(w).reduced(4.f, 0.f), std::max(0.f, vals[3]), col::mod, "WHEEL", false);
  auto vr = r.reduced(4.f, 0.f);
  auto t = vr.removeFromBottom(12.f);
  g.setColour(col::dim);
  g.setFont(uiFont(8.f));
  g.drawText("VOICES", t, Justification::centred);
  const float h = (vr.getHeight() - 4.f) / 16.f;
  for (int i = 0; i < 16; ++i)
  {
    const auto d = Rectangle<float>(vr.getX() + 3.f, vr.getBottom() - h * float(i + 1), vr.getWidth() - 6.f, h - 1.5f);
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
  const int amount = ui.geti(evry::distortion);
  const evry::Real drive = evry::DistortionGate::driveFor(evry::Real(amount));
  const bool on = amount > 0, driven = amount >= 2;
  auto X = [&](float x) { return a.getCentreX() + 0.5f * x * a.getWidth(); };
  auto Y = [&](float y) { return a.getCentreY() - 0.5f * y * a.getHeight(); };
  auto shape = [&](float x) { return driven ? float(evry::DistortionGate::kMakeup * std::tanh(drive * x)) : x; };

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

TuningBox::TuningBox(EvryProcessor& p, UiContext& u)
    : proc(p), ui(u), system(u, evry::tuning, "Tuning"), root(u, evry::tuningRoot, "Root")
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
                         ui.set(evry::tuning, float(evry::kTunScala));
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
  const int sys = ui.geti(evry::tuning);
  const auto& info = proc.tuningInfo();
  if (sys == evry::kTunMtsEsp) s = String("MTS-ESP: ") + (proc.mtsMasterConnected() ? "master connected" : "no master");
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
