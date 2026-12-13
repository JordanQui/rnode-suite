#include "ui/MelowWidgets.h"

#include "PluginProcessor.h"
#include "dsp/Distortion.h"
#include "dsp/Electronics.h"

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

// ===========================================================================
// Tape frame
// ===========================================================================

static constexpr float kMenuW = 190.f, kHeadW = 46.f;

FrameView::FrameView(MelowProcessor& p, UiContext& u) : proc(p), ui(u)
{
  for (int t = 0; t < 3; ++t)
  {
    auto& b = box[size_t(t)];
    for (int i = 0; i <= mlt::kUserTape; ++i)
    {
      if (i == mlt::kUserTape) b.addSeparator();
      b.addItem(mlt::tapeName(i), i + 1);
    }
    addAndMakeVisible(b);
    b.setTooltip("Tape of track " + String::charToString(juce_wchar('A' + t)) + ". User Folder: your own recordings");
    boxAtt[size_t(t)] = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment>(
        ui.apvts, mlt::paramDefs()[size_t(mlt::tapeA + t)].id, b);
    auto& f = folder[size_t(t)];
    f.setButtonText("FOLDER...");
    f.setTooltip("A folder of audio files. Files named after their note (Flute_A#3.wav, C4 = 60) go to their key, the "
                 "missing keys take the nearest one. Without notes in the names: one file per key, in alphabetical order");
    f.onClick = [this, t] { chooseFolder(t); };
    addChildComponent(f);
  }
  headAtt = std::make_unique<ParameterAttachment>(*ui.param(mlt::track), [this](float v) {
    position = v;
    repaint();
  });
  headAtt->sendInitialUpdate();
  setTooltip("The head block: drag it over the tracks, it stops on A, A+B, B, B+C, C (Shift = anywhere). Between two "
             "tracks it reads a bit of both, at a lower level, as on the machine");
}

void FrameView::chooseFolder(int t)
{
  const File now(File::isAbsolutePath(proc.tapeFolder(t)) ? File(proc.tapeFolder(t))
                                                          : File::getSpecialLocation(File::userMusicDirectory));
  chooser = std::make_unique<FileChooser>("Folder of recordings for this track", now);
  chooser->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories,
                       [this, t](const FileChooser& fc) {
                         const auto f = fc.getResult();
                         if (!f.isDirectory()) return;
                         proc.setTapeFolder(t, f.getFullPathName());
                         if (ui.show) ui.show("USER TAPE", f.getFileName().toUpperCase());
                       });
}

Rectangle<float> FrameView::lane(int t) const
{
  const float h = float(getHeight()) / 3.f;
  return Rectangle<float>(kMenuW + 8.f, h * float(t), float(getWidth()) - kMenuW - 8.f, h).reduced(0.f, 2.f);
}

Rectangle<float> FrameView::head(float pos) const
{
  const float h = float(getHeight()) / 3.f;
  return Rectangle<float>(kMenuW + 8.f + 34.f, h * pos + 1.f, kHeadW, h - 2.f);
}

void FrameView::resized()
{
  for (int t = 0; t < 3; ++t)
  {
    const auto l = lane(t);
    auto r = Rectangle<float>(0.f, l.getY(), kMenuW, l.getHeight()).withTrimmedLeft(22.f).toNearestInt();
    r = r.withSizeKeepingCentre(r.getWidth(), 24);
    if (folder[size_t(t)].isVisible())
    {
      folder[size_t(t)].setBounds(r.removeFromRight(64));
      r.removeFromRight(3);
    }
    box[size_t(t)].setBounds(r);
  }
}

void FrameView::buildPeaks()
{
  for (int t = 0; t < 3; ++t)
  {
    auto& pk = peaks[size_t(t)];
    pk.assign(220, 0.f);
    const auto tape = proc.tapes().current(t);
    if (tape == nullptr) continue;
    const int16_t* d = tape->key(shownKey);
    const int step = mlt::kTapeLength / int(pk.size());
    for (size_t i = 0; i < pk.size(); ++i)
    {
      int m = 0;
      for (int k = 0; k < step; k += 3) m = std::max(m, std::abs(int(d[int(i) * step + k])));
      pk[i] = float(m) / 32768.f;
    }
  }
}

void FrameView::tick()
{
  const int note = ui.live.note.load(std::memory_order_relaxed);
  int key = note >= 0 ? jlimit(0, mlt::kKeys - 1, note - mlt::kFirstKey) : shownKey;
  if (key < 0) key = 17;
  if (proc.tapes().version() != shownVersion || key != shownKey)
  {
    shownVersion = proc.tapes().version();
    shownKey = key;
    buildPeaks();
  }
  bool moved = false;
  for (int t = 0; t < 3; ++t)
  {
    const bool user = ui.geti(mlt::tapeA + t) == mlt::kUserTape;
    if (folder[size_t(t)].isVisible() != user)
    {
      folder[size_t(t)].setVisible(user);
      moved = true;
    }
  }
  if (moved) resized();
  repaint();
}

void FrameView::paint(Graphics& g)
{
  const float pos = float(ui.live.headPos.load(std::memory_order_relaxed));
  const auto gains = mlt::trackGains(double(dragging ? position : pos));
  const bool loading = proc.tapes().isLoading();
  for (int t = 0; t < 3; ++t)
  {
    const auto l = lane(t);
    const float on = float(gains[size_t(t)]);
    g.setColour(on > 0.01f ? col::accent.withAlpha(0.35f + 0.65f * on) : col::dim);
    g.setFont(uiFont(15.f));
    g.drawText(String::charToString(juce_wchar('A' + t)), Rectangle<float>(0.f, l.getY(), 20.f, l.getHeight()), Justification::centred);

    // the tape
    g.setColour(Colour(0xff17110f));
    g.fillRoundedRectangle(l, 3.f);
    g.setColour(Colour(0xff3a2620).withAlpha(0.55f));
    g.fillRoundedRectangle(l.reduced(1.f, 4.f), 2.f);
    const auto w = l.withTrimmedLeft(34.f + kHeadW + 8.f).reduced(2.f, 5.f);
    const auto err = proc.tapes().errorOf(t);
    if (loading || err.isNotEmpty())
    {
      g.setColour(loading ? col::dim : col::accent);
      g.setFont(monoFont(10.5f));
      g.drawFittedText(loading ? String("loading...") : err, w.toNearestInt(), Justification::centredLeft, 2);
      continue;
    }
    const auto& pk = peaks[size_t(t)];
    if (!pk.empty())
    {
      const float bw = w.getWidth() / float(pk.size());
      const float played = float(ui.live.keyPos[size_t(shownKey)].load(std::memory_order_relaxed));
      for (size_t i = 0; i < pk.size(); ++i)
      {
        const float h = std::max(1.f, std::min(1.f, 2.2f * pk[i]) * w.getHeight());
        const bool past = float(i) / float(pk.size()) < played;
        g.setColour((past && on > 0.01f ? col::mod : col::text).withAlpha(0.15f + 0.6f * on));
        g.fillRect(w.getX() + bw * float(i), w.getCentreY() - 0.5f * h, std::max(1.f, bw - 0.6f), h);
      }
    }
    if (ui.geti(mlt::tapeA + t) == mlt::kUserTape)
    {
      g.setColour(col::text.withAlpha(0.8f));
      g.setFont(monoFont(9.5f));
      g.drawText(File(proc.tapeFolder(t)).getFileName(), w.toNearestInt(), Justification::topRight);
    }
  }
  // rail and head block
  const auto h = head(dragging ? position : pos);
  g.setColour(col::line.brighter(0.2f));
  g.fillRect(h.getX() - 5.f, 4.f, 2.f, float(getHeight()) - 8.f);
  g.fillRect(h.getRight() + 3.f, 4.f, 2.f, float(getHeight()) - 8.f);
  g.setGradientFill(ColourGradient(Colour(0xffb9bac6), h.getX(), h.getY(), Colour(0xff6d6e7c), h.getX(), h.getBottom(), false));
  g.fillRoundedRectangle(h.expanded(4.f, 0.f), 3.f);
  g.setColour(Colour(0xff15151b));
  g.fillRect(h.getCentreX() - 1.f, h.getY() + 5.f, 2.f, h.getHeight() - 10.f); // the gap
  g.setColour(col::accent);
  g.drawRoundedRectangle(h.expanded(4.f, 0.f), 3.f, isMouseOverOrDragging() ? 1.8f : 1.f);
  g.setColour(Colour(0xff15151b));
  g.setFont(uiFont(7.5f));
  g.drawText("HEAD", h.withTrimmedTop(h.getHeight() - 14.f).translated(-12.f, 0.f), Justification::centred);
}

void FrameView::moveHead(float y, bool free)
{
  const float h = float(getHeight()) / 3.f;
  float p = jlimit(0.f, 2.f, (y - grab) / h);
  if (!free) p = 0.5f * float(roundToInt(p * 2.f));
  headAtt->setValueAsPartOfGesture(p);
  if (ui.show) ui.show("HEAD POSITION", ui.text(mlt::track));
}

void FrameView::mouseDown(const MouseEvent& e)
{
  if (e.position.x < kMenuW + 8.f) return;
  dragging = true;
  headAtt->beginGesture();
  const auto h = head(position);
  grab = h.contains(e.position) ? e.position.y - h.getY() : 0.5f * h.getHeight();
  if (!h.contains(e.position)) moveHead(e.position.y, e.mods.isShiftDown());
}

void FrameView::mouseDrag(const MouseEvent& e)
{
  if (dragging) moveHead(e.position.y, e.mods.isShiftDown());
}

void FrameView::mouseUp(const MouseEvent&)
{
  if (dragging) headAtt->endGesture();
  dragging = false;
}

void FrameView::mouseMove(const MouseEvent& e)
{
  setMouseCursor(e.position.x >= kMenuW + 8.f ? MouseCursor::UpDownResizeCursor : MouseCursor::NormalCursor);
}

// ===========================================================================
// The 35 tapes
// ===========================================================================

void TapesView::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  screen(g, r);
  auto a = r.reduced(6.f, 5.f);
  auto foot = a.removeFromBottom(11.f);
  const float w = a.getWidth() / float(mlt::kKeys);
  static const bool black[12] = {false, true, false, true, false, false, true, false, true, false, true, false};
  const float startAt = ui.get(mlt::start) / 100.f;
  for (int k = 0; k < mlt::kKeys; ++k)
  {
    const float pos = ui.live.keyPos[size_t(k)].load(std::memory_order_relaxed);
    const float con = ui.live.keyContact[size_t(k)].load(std::memory_order_relaxed);
    const auto c = Rectangle<float>(a.getX() + w * float(k), a.getY(), w, a.getHeight()).reduced(2.f, 0.f);
    const int n = (k + mlt::kFirstKey) % 12;
    g.setColour(Colour(0xff3a2620).withAlpha(black[n] ? 0.45f : 0.8f));
    g.fillRoundedRectangle(c.withTrimmedTop(8.f), 1.5f);
    // roller and pad
    g.setColour(con > 0.01f ? col::accent : col::line.brighter(0.25f));
    g.fillEllipse(Rectangle<float>(6.f, 6.f).withCentre({c.getCentreX(), c.getY() + 3.f}));
    if (pos > 0.001f)
    {
      const auto fill = c.withTrimmedTop(8.f);
      g.setColour((con > 0.01f ? col::accent : col::mod).withAlpha(0.8f));
      g.fillRoundedRectangle(fill.withHeight(std::max(1.f, fill.getHeight() * pos)), 1.5f);
    }
    if (startAt > 0.001f)
    {
      const auto f = c.withTrimmedTop(8.f);
      g.setColour(col::mod.withAlpha(0.8f));
      g.fillRect(f.getX(), f.getY() + startAt * f.getHeight(), f.getWidth(), 1.f);
    }
    if (n == 7 || n == 0)
    {
      g.setColour(col::dim);
      g.setFont(monoFont(9.f));
      g.drawText((n == 0 ? "C" : "G") + String((k + mlt::kFirstKey) / 12 - 1),
                 Rectangle<float>(c.getCentreX() - 12.f, foot.getY(), 24.f, foot.getHeight()), Justification::centred);
    }
  }
}

// ===========================================================================
// Capstan speed
// ===========================================================================

void SpeedGraph::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  screen(g, r);
  const auto a = r.reduced(6.f, 12.f);
  const int size = mlt::LiveState::kSpeedSize, head = ui.live.speedPos.load(std::memory_order_relaxed);
  float mx = 8.f;
  for (const auto& v : ui.live.speed) mx = std::max(mx, std::abs(v.load(std::memory_order_relaxed)));
  scale += 0.15f * (mx * 1.15f - scale);
  g.setColour(col::line.withAlpha(0.8f));
  g.drawHorizontalLine(int(a.getCentreY()), a.getX(), a.getRight());
  Path p;
  for (int i = 0; i < size; ++i)
  {
    const float v = ui.live.speed[size_t((head + i) % size)].load(std::memory_order_relaxed);
    const float x = a.getX() + a.getWidth() * float(i) / float(size - 1);
    const float y = a.getCentreY() - 0.5f * a.getHeight() * jlimit(-1.f, 1.f, v / scale);
    if (i == 0) p.startNewSubPath(x, y);
    else p.lineTo(x, y);
  }
  g.setColour(col::mod);
  g.strokePath(p, PathStrokeType(1.4f));
  g.setFont(monoFont(9.f, true));
  g.setColour(col::dim);
  g.drawText("+-" + String(roundToInt(scale)) + " cents", r.reduced(6.f, 2.f), Justification::topLeft);
  const float now = ui.live.speed[size_t((head + size - 1) % size)].load(std::memory_order_relaxed);
  g.setColour(col::text);
  g.drawText((now >= 0.f ? "+" : "") + String(now, 1), r.reduced(6.f, 2.f), Justification::topRight);
  const int keys = ui.live.voices.load(std::memory_order_relaxed);
  g.setColour(keys > 6 && ui.geti(mlt::motor) == 0 ? col::accent : col::dim);
  g.drawText(String(keys) + (keys == 1 ? " key" : " keys"), r.reduced(6.f, 2.f), Justification::bottomRight);
  // the capstan bar
  const float ph = float(ui.live.capstanPhase.load(std::memory_order_relaxed)) * MathConstants<float>::twoPi;
  const auto c = Rectangle<float>(12.f, 12.f).withPosition(r.getX() + 6.f, r.getBottom() - 15.f);
  g.setColour(col::dim);
  g.drawEllipse(c, 1.2f);
  g.drawLine({c.getCentre(), c.getCentre().getPointOnCircumference(6.f, ph)}, 1.2f);
}

// ===========================================================================
// Response
// ===========================================================================

void ToneGraph::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  screen(g, r);
  const auto a = r.reduced(6.f, 6.f).withTrimmedBottom(10.f);
  auto X = [&](float hz) { return a.getX() + a.getWidth() * std::log(hz / 40.f) / std::log(16000.f / 40.f); };
  auto Y = [&](float db) { return a.getY() + a.getHeight() * jlimit(0.f, 1.f, (21.f - db) / 42.f); };
  g.setFont(monoFont(8.5f));
  for (float hz : {100.f, 1000.f, 10000.f})
  {
    g.setColour(col::line.withAlpha(0.6f));
    g.drawVerticalLine(int(X(hz)), a.getY(), a.getBottom());
    g.setColour(col::dim);
    g.drawText(hz < 999.f ? String(int(hz)) : String(int(hz / 1000.f)) + "k", Rectangle<float>(X(hz) - 14.f, a.getBottom() + 1.f, 28.f, 10.f), Justification::centred);
  }
  for (float db : {-12.f, 0.f, 12.f})
  {
    g.setColour(col::line.withAlpha(db == 0.f ? 1.f : 0.5f));
    g.drawHorizontalLine(int(Y(db)), a.getX(), a.getRight());
  }
  // Tape curve included: what the recording becomes at the jack, 0 dB at 400 Hz
  auto curve = [&](double dial) {
    const double ohms = mlt::VolumeToneLine::toneOhms(dial);
    auto db = [&](double hz) {
      return 20. * std::log10(mlt::HeadEmf::magnitude(hz, 1.) * mlt::Preamp::magnitude(hz) * mlt::VolumeToneLine::magnitude(hz, ohms));
    };
    const double ref = db(400.);
    Path p;
    for (int i = 0; i <= 90; ++i)
    {
      const float hz = 40.f * std::pow(400.f, float(i) / 90.f);
      const float y = Y(float(db(double(hz)) - ref));
      if (i == 0) p.startNewSubPath(X(hz), y);
      else p.lineTo(X(hz), y);
    }
    return p;
  };
  g.setColour(col::dim.withAlpha(0.35f));
  g.strokePath(curve(0.), PathStrokeType(1.f));
  g.strokePath(curve(10.), PathStrokeType(1.f));
  g.setColour(col::accent);
  g.strokePath(curve(ui.live.toneDial.load(std::memory_order_relaxed)), PathStrokeType(1.8f));
}

// ===========================================================================
// Levels of the amplifiers
// ===========================================================================

void VoltsGraph::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  screen(g, r);
  auto a = r.reduced(8.f, 4.f);
  const float h = a.getHeight() / 2.f;
  const struct { const char* name; float volts, clip; } stage[2] = {
      {"PREAMP", float(ui.live.preampPeak.load(std::memory_order_relaxed)), float(mlt::Preamp::kHi)},
      {"LINE AMP", float(ui.live.linePeak.load(std::memory_order_relaxed)), float(mlt::VolumeToneLine::kLo)}};
  for (const auto& s : stage)
  {
    auto row = a.removeFromTop(h);
    auto text = row.removeFromTop(13.f);
    g.setFont(monoFont(9.f, true));
    const bool hot = s.volts > 0.97f * s.clip;
    g.setColour(hot ? col::accent : col::dim);
    g.drawText(s.name, text, Justification::left);
    g.drawText(hot ? "CLIP" : String(s.volts, 1) + " V", text, Justification::right);
    const auto bar = row.withHeight(7.f);
    auto pos = [&](float v) { return jlimit(0.f, 1.f, (20.f * std::log10(std::max(v, 1e-4f) / s.clip) + 36.f) / 42.f); };
    g.setColour(Colour(0xff0b0b10).brighter(0.1f));
    g.fillRoundedRectangle(bar, 2.f);
    g.setColour(hot ? col::accent : col::mod);
    g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * pos(s.volts)), 2.f);
    g.setColour(col::text.withAlpha(0.8f));
    g.fillRect(bar.getX() + bar.getWidth() * pos(s.clip), bar.getY() - 2.f, 1.f, bar.getHeight() + 4.f);
  }
}

// ===========================================================================
// Depth bar
// ===========================================================================

DepthBar::DepthBar(UiContext& u, int id, Colour c) : ui(u), paramId(id), colour(c)
{
  att = std::make_unique<ParameterAttachment>(*ui.param(id), [this](float v) {
    value = v / 100.f;
    repaint();
  });
  att->sendInitialUpdate();
}

Rectangle<float> DepthBar::bar() const { return getLocalBounds().toFloat().reduced(1.f, 4.f); }

void DepthBar::paint(Graphics& g)
{
  const bool on = isEnabled();
  const bool hot = isMouseOverOrDragging() && on;
  const auto b = bar();
  g.setColour(Colour(0xff0b0b10));
  g.fillRoundedRectangle(b, 2.f);
  g.setColour(hot ? colour : col::line);
  g.drawRoundedRectangle(b, 2.f, 1.f);
  const float cx = b.getCentreX();
  g.setColour(col::dim.withAlpha(0.6f));
  g.drawVerticalLine(int(cx), b.getY() + 1.f, b.getBottom() - 1.f);
  if (std::abs(value) > 0.004f && on)
  {
    const float x = cx + value * b.getWidth() * 0.5f;
    const auto fill = Rectangle<float>::leftTopRightBottom(std::min(cx, x), b.getY() + 1.f, std::max(cx, x),
                                                           b.getBottom() - 1.f);
    g.setColour(colour.withAlpha(0.85f));
    g.fillRoundedRectangle(fill, 1.5f);
  }
}

void DepthBar::setFromX(float x)
{
  const auto b = bar();
  const float v = jlimit(-1.f, 1.f, (x - b.getCentreX()) / (b.getWidth() * 0.5f));
  att->setValueAsPartOfGesture(std::abs(v) < 0.03f ? 0.f : 100.f * v);
  show();
}

void DepthBar::mouseDown(const MouseEvent& e)
{
  if (!isEnabled()) return;
  att->beginGesture();
  dragStartValue = value;
  if (!e.mods.isShiftDown()) setFromX(e.position.x);
}

void DepthBar::mouseDrag(const MouseEvent& e)
{
  if (!isEnabled()) return;
  if (e.mods.isShiftDown()) // fine
  {
    const auto b = bar();
    att->setValueAsPartOfGesture(
        100.f * jlimit(-1.f, 1.f, dragStartValue + 0.25f * float(e.getDistanceFromDragStartX()) / (b.getWidth() * 0.5f)));
    show();
  }
  else
    setFromX(e.position.x);
}

void DepthBar::mouseUp(const MouseEvent&)
{
  if (isEnabled()) att->endGesture();
}

void DepthBar::mouseDoubleClick(const MouseEvent&)
{
  if (!isEnabled()) return;
  att->setValueAsCompleteGesture(0.f);
  show();
}

void DepthBar::mouseEnter(const MouseEvent&)
{
  repaint();
  if (isEnabled()) show();
}

void DepthBar::show() const
{
  if (ui.show) ui.show(String(mlt::paramDefs()[size_t(paramId)].name).toUpperCase(), ui.text(paramId));
}

ModCell::ModCell(UiContext& u, int d, int a, const String& title, const String& tip) : dest(u, d, title), depth(u, a, col::mod)
{
  addAndMakeVisible(dest);
  addAndMakeVisible(depth);
  dest.setTooltip(tip);
  depth.setTooltip(tip + ". Depth: drag, Shift = fine, double click = 0");
}

void ModCell::resized()
{
  auto r = getLocalBounds();
  depth.setBounds(r.removeFromBottom(18));
  dest.setBounds(r);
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
  return r.withSizeKeepingCentre(r.getWidth(), std::min(r.getHeight(), 24.f));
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
  if (ui.show) ui.show(String(mlt::paramDefs()[size_t(paramId)].name).toUpperCase(), ui.text(paramId));
}

// ===========================================================================
// Distortion curve / meter
// ===========================================================================

void DistGraph::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  screen(g, r);
  auto a = r.reduced(8.f, 8.f).withTrimmedBottom(14.f);
  a = a.withSizeKeepingCentre(std::min(a.getWidth(), a.getHeight()), std::min(a.getWidth(), a.getHeight()));
  const int amount = ui.geti(mlt::distortion);
  const float drive = float(mlt::DistortionGate::driveFor(double(amount)));
  const bool on = amount > 0, driven = amount >= 2;
  auto X = [&](float x) { return a.getCentreX() + 0.5f * x * a.getWidth(); };
  auto Y = [&](float y) { return a.getCentreY() - 0.5f * y * a.getHeight(); };
  auto shape = [&](float x) { return driven ? float(mlt::DistortionGate::kMakeup) * std::tanh(drive * x) : x; };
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
  const float in = std::min(1.f, float(ui.live.distIn.load(std::memory_order_relaxed)));
  if (on && in > 0.002f)
  {
    g.setColour(col::mod.withAlpha(0.5f));
    g.drawVerticalLine(int(X(in)), a.getY(), a.getBottom());
    g.setColour(col::mod);
    g.fillEllipse(Rectangle<float>(6.f, 6.f).withCentre({X(in), Y(shape(in))}));
  }
  auto foot = r.reduced(8.f, 0.f).removeFromBottom(16.f);
  const float gate = on ? float(ui.live.distGate.load(std::memory_order_relaxed)) : 0.f;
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
  g.drawText(driven ? "+" + String(roundToInt(20.f * std::log10(drive))) + " dB" : (on ? "no drive" : "off"), foot,
             Justification::right);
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

// ===========================================================================
// Tuning
// ===========================================================================

TuningBox::TuningBox(MelowProcessor& p, UiContext& u)
    : proc(p), ui(u), system(u, mlt::tuning, "Tuning"), root(u, mlt::tuningRoot, "Root")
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
                         ui.set(mlt::tuning, float(mlt::kTunScala));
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
  const int sys = ui.geti(mlt::tuning);
  const auto& info = proc.tuningInfo();
  if (sys == mlt::kTunMtsEsp) s = String("MTS-ESP: ") + (proc.mtsMasterConnected() ? "master connected" : "no master");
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
