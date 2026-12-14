#include "ui/ClapWidgets.h"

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

clp::Settings settingsOf(const UiContext& ui)
{
  std::array<double, clp::kNumParams> v{};
  for (int i = 0; i < clp::kNumParams; ++i) v[size_t(i)] = double(ui.get(i));
  return clp::Engine::settingsOf(v);
}

// ===========================================================================
// Strikes
// ===========================================================================

static std::vector<double> onsets(const clp::Settings& s)
{
  std::vector<double> t{0.};
  for (int i = 0; i + 1 < s.hands; ++i) t.push_back(t.back() + clp::strikeGap(i, s.hands) * s.spacing);
  return t;
}

static double lengthOf(const clp::Settings& s) { return onsets(s).back() + 0.145 * s.decay; }

void StrikesView::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  screen(g, r);
  const auto a = r.reduced(8.f, 6.f).withTrimmedBottom(11.f);
  const clp::Settings now = settingsOf(ui), reference;
  const double span = std::max(0.18, 1.02 * lengthOf(now));
  const double step = span > 0.45 ? 0.1 : span > 0.25 ? 0.05 : 0.02;
  g.setFont(monoFont(9.f));
  for (double t = 0.; t < span; t += step)
  {
    const float x = a.getX() + float(t / span) * a.getWidth();
    g.setColour(col::line.withAlpha(0.5f));
    g.drawVerticalLine(int(x), a.getY(), a.getBottom());
    if (x + 22.f > a.getRight()) continue; // no room for its label
    g.setColour(col::dim);
    g.drawText(String(roundToInt(t * 1000.)) + (t == 0. ? " ms" : ""), Rectangle<float>(x + 2.f, a.getBottom() + 1.f, 40.f, 10.f),
               Justification::left);
  }
  auto shape = [&](const clp::Settings& s) {
    const auto on = onsets(s);
    const int n = int(a.getWidth());
    std::vector<float> h(static_cast<size_t>(n) + 1);
    size_t k = 0;
    for (int i = 0; i <= n; ++i)
    {
      const double t = span * double(i) / double(n);
      while (k + 1 < on.size() && t >= on[k + 1]) ++k;
      const double lv = std::exp(clp::strikeLevel(clp::strikeSource(int(k), s.hands).measured, t - on[k], s.decay));
      h[size_t(i)] = float(std::pow(std::min(1., lv * 1.3), 0.6)) * 0.5f * a.getHeight();
    }
    Path p;
    p.startNewSubPath(a.getX(), a.getCentreY());
    for (int i = 0; i <= n; ++i) p.lineTo(a.getX() + float(i), a.getCentreY() - h[size_t(i)]);
    for (int i = n; i >= 0; --i) p.lineTo(a.getX() + float(i), a.getCentreY() + h[size_t(i)]);
    p.closeSubPath();
    return p;
  };
  const auto p = shape(now);
  g.setColour(col::accent.withAlpha(0.28f));
  g.fillPath(p);
  g.setColour(col::accent);
  g.strokePath(p, PathStrokeType(1.2f));
  g.setColour(col::text.withAlpha(0.3f));
  g.strokePath(shape(reference), PathStrokeType(1.f));
  const double since = ui.live.since.load(std::memory_order_relaxed);
  if (since >= 0. && since < span)
  {
    g.setColour(col::mod);
    g.fillRect(a.getX() + float(since / span) * a.getWidth(), a.getY(), 1.5f, a.getHeight());
  }
}

// ===========================================================================
// Sines
// ===========================================================================

void SinesView::paint(Graphics& g)
{
  namespace d = clp::data;
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  screen(g, r);
  const auto a = r.reduced(8.f, 6.f).withTrimmedBottom(11.f);
  const clp::Settings s = settingsOf(ui);
  const float lo = std::log2(80.f), hi = std::log2(22050.f);
  auto X = [&](float hz) { return a.getX() + (std::log2(hz) - lo) / (hi - lo) * a.getWidth(); };
  auto H = [&](double amp) {
    return jlimit(0.f, 1.f, (float(20. * std::log10(amp + 1e-6)) + 48.f) / 48.f) * a.getHeight();
  };
  g.setFont(monoFont(9.f));
  for (auto [f, name] : {std::pair{100.f, "100"}, {1000.f, "1k"}, {10000.f, "10k"}})
  {
    g.setColour(col::line.withAlpha(0.5f));
    g.drawVerticalLine(int(X(f)), a.getY(), a.getBottom());
    g.setColour(col::dim);
    g.drawText(name, Rectangle<float>(X(f) - 15.f, a.getBottom() + 1.f, 30.f, 10.f), Justification::centred);
  }
  // mean of the first frames of the last strike, one line per sine
  constexpr int kFrames = 6;
  const double delta = d::kRate / d::kFrame;
  Path ghost;
  for (int k = 1; k < d::kPartials; ++k)
  {
    double e = 0.;
    for (int m = 0; m < kFrames; ++m)
    {
      const int i = (d::kFrameAt[3] + m) * d::kPartials + k;
      e += double(d::kCos[i]) * double(d::kCos[i]) + double(d::kSin[i]) * double(d::kSin[i]);
    }
    const double hz = k * delta, amp = 2. * std::sqrt(e / kFrames);
    const float x = X(float(hz)), y = a.getBottom() - H(amp);
    if (k == 1) ghost.startNewSubPath(x, y);
    else ghost.lineTo(x, y);
    const float h = H(amp * clp::sineGain(3, 0.01, 0.01, hz, s));
    g.setColour(col::accent.withAlpha(0.35f + 0.6f * h / a.getHeight()));
    g.fillRect(x - 0.5f, a.getBottom() - h, 1.f, h);
  }
  g.setColour(col::text.withAlpha(0.3f));
  g.strokePath(ghost, PathStrokeType(1.f));
}

// ===========================================================================
// Hands
// ===========================================================================

HandsPicker::HandsPicker(UiContext& u) : ui(u)
{
  att = std::make_unique<ParameterAttachment>(*ui.param(clp::hands), [this](float v) {
    value = roundToInt(v);
    repaint();
  });
  att->sendInitialUpdate();
}

void HandsPicker::paint(Graphics& g)
{
  g.setColour(isMouseOver() ? col::text : col::dim.brighter(0.35f));
  g.setFont(uiFont(9.5f));
  g.drawText("HANDS", getLocalBounds().removeFromTop(13), Justification::centred);
  const auto c = cells();
  const float w = c.getWidth() / float(clp::kMaxHands);
  g.setFont(monoFont(11.f, true));
  for (int h = 1; h <= clp::kMaxHands; ++h)
  {
    const auto cell = Rectangle<float>(c.getX() + w * float(h - 1), c.getY(), w, c.getHeight()).reduced(1.5f, 0.f);
    const bool lit = h <= value, sel = h == value;
    g.setColour(sel ? col::accent.withAlpha(0.85f) : lit ? col::accent.withAlpha(0.28f) : col::faceDark);
    g.fillRoundedRectangle(cell, 3.f);
    g.setColour(lit ? col::accent : col::line.brighter(0.15f));
    g.drawRoundedRectangle(cell, 3.f, 1.f);
    g.setColour(sel ? Colours::white : lit ? col::text : col::dim);
    g.drawText(String(h), cell, Justification::centred);
  }
}

void HandsPicker::pick(float x)
{
  const auto c = cells();
  const int h = jlimit(1, clp::kMaxHands, 1 + int(std::floor((x - c.getX()) / c.getWidth() * float(clp::kMaxHands))));
  if (h != value) att->setValueAsPartOfGesture(float(h));
  if (ui.show) ui.show("HANDS", String(h));
}

void HandsPicker::mouseDown(const MouseEvent& e)
{
  att->beginGesture();
  pick(e.position.x);
}
void HandsPicker::mouseDrag(const MouseEvent& e) { pick(e.position.x); }
void HandsPicker::mouseUp(const MouseEvent&) { att->endGesture(); }
void HandsPicker::mouseDoubleClick(const MouseEvent&)
{
  att->setValueAsCompleteGesture(clp::paramDefs()[size_t(clp::hands)].def);
}

// ===========================================================================
// Trigger pad / meter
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

void Meter::tick()
{
  const float p = float(ui.live.peak.load(std::memory_order_relaxed));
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

} // namespace rnui
