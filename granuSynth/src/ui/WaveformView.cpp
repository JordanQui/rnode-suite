#include "ui/WaveformView.h"

#include "SampleLibrary.h"

namespace gui
{

using namespace juce;

WaveformView::WaveformView(UiContext& u) : ui(u) { setMouseCursor(MouseCursor::IBeamCursor); }

Rectangle<float> WaveformView::waveArea() const
{
  return getLocalBounds().toFloat().reduced(10.f, 0.f).withTrimmedTop(26.f).withTrimmedBottom(18.f);
}

static String timeText(double s)
{
  if (s < 60.0) return String(s, s < 10.0 ? 2 : 1) + " s";
  const int m = int(s / 60.0);
  return String(m) + ":" + String(int(s - m * 60.0)).paddedLeft('0', 2);
}

void WaveformView::paint(Graphics& g)
{
  const auto all = getLocalBounds().toFloat().reduced(1.f);
  g.setColour(col::ledBg);
  g.fillRoundedRectangle(all, 6.f);
  g.setColour(dropHover ? col::accent : col::line);
  g.drawRoundedRectangle(all, 6.f, dropHover ? 2.f : 1.f);

  const auto area = waveArea();
  // faint grid
  g.setColour(col::accent.withAlpha(0.04f));
  for (float x = area.getX(); x < area.getRight(); x += 24.f) g.drawVerticalLine(int(x), area.getY(), area.getBottom());
  for (float y = area.getY(); y < area.getBottom(); y += 24.f) g.drawHorizontalLine(int(y), area.getX(), area.getRight());

  const auto* s = ui.proc.currentSample();
  const auto& live = ui.live();
  const auto rl = std::memory_order_relaxed;
  const bool spectral = roundToInt(ui.get(granu::engine)) == granu::kEngineSpectral;

  // --- title line ----------------------------------------------------------------
  auto head = getLocalBounds().reduced(12, 5).removeFromTop(18);
  if (s != nullptr)
  {
    g.setColour(col::text);
    g.setFont(monoFont(13.f, true));
    const String name(s->name);
    g.drawText(name, head.removeFromLeft(head.getWidth() / 2), Justification::centredLeft, true);
    String info = timeText(s->seconds()) + "   " + String(s->sampleRate / 1000.0, 1) + " kHz   "
                  + (s->channels > 1 ? "STEREO" : "MONO");
    if (roundToInt(ui.get(granu::normalize)) != 0)
      info += "   NORM " + String(20.0 * std::log10(std::max(1e-6, double(s->normGain))), 1) + " dB";
    g.setColour(col::dim.brighter(0.2f));
    g.setFont(monoFont(11.f));
    g.drawText(info, head, Justification::centredRight, true);
  }
  if (ui.proc.sampleLoading())
  {
    g.setColour(col::mod);
    g.setFont(monoFont(11.f, true));
    g.drawText("LOADING...", getLocalBounds().reduced(12, 5).removeFromTop(18), Justification::centred);
  }
  else if (ui.proc.sampleError().isNotEmpty())
  {
    g.setColour(col::accent);
    g.setFont(monoFont(11.f, true));
    g.drawText(ui.proc.sampleError(), getLocalBounds().reduced(12, 5).removeFromTop(18).translated(0, 0),
               Justification::centred, true);
  }

  if (s == nullptr || s->length <= 0)
  {
    g.setColour(col::dim);
    g.setFont(uiFont(12.f));
    g.drawText("CHOOSE A SAMPLE IN THE DATABASE OR DROP AN AUDIO FILE HERE", area, Justification::centred);
    return;
  }

  // --- waveform ------------------------------------------------------------------
  const float cy = area.getCentreY();
  const float hh = area.getHeight() * 0.46f;
  const float gain = roundToInt(ui.get(granu::normalize)) != 0 ? float(s->normGain) : 1.f;
  const int cols = int(area.getWidth());
  Path env, core;
  for (int pass = 0; pass < 2; ++pass)
  {
    Path& p = pass == 0 ? env : core;
    for (int x = 0; x <= cols; ++x)
    {
      const int b0 = std::min(granu::SampleData::kOverview - 1, x * granu::SampleData::kOverview / std::max(cols, 1));
      const int b1 = std::max(b0, std::min(granu::SampleData::kOverview - 1,
                                           (x + 1) * granu::SampleData::kOverview / std::max(cols, 1) - 1));
      float v = 0.f;
      for (int b = b0; b <= b1; ++b)
        v = std::max(v, pass == 0 ? std::max(-s->ovMin[size_t(b)], s->ovMax[size_t(b)]) : s->ovRms[size_t(b)] * 1.41f);
      v = std::min(1.f, v * gain);
      const float px = area.getX() + float(x);
      if (x == 0) p.startNewSubPath(px, cy - v * hh);
      else p.lineTo(px, cy - v * hh);
    }
    for (int x = cols; x >= 0; --x)
    {
      const int b0 = std::min(granu::SampleData::kOverview - 1, x * granu::SampleData::kOverview / std::max(cols, 1));
      const int b1 = std::max(b0, std::min(granu::SampleData::kOverview - 1,
                                           (x + 1) * granu::SampleData::kOverview / std::max(cols, 1) - 1));
      float v = 0.f;
      for (int b = b0; b <= b1; ++b)
        v = std::max(v, pass == 0 ? std::max(-s->ovMin[size_t(b)], s->ovMax[size_t(b)]) : s->ovRms[size_t(b)] * 1.41f);
      v = std::min(1.f, v * gain);
      p.lineTo(area.getX() + float(x), cy + v * hh);
    }
    p.closeSubPath();
  }
  g.setColour(col::accent.withAlpha(0.22f));
  g.fillPath(env);
  g.setColour(col::accent.withAlpha(0.5f));
  g.fillPath(core);
  g.setColour(col::accent.withAlpha(0.25f));
  g.drawHorizontalLine(int(cy), area.getX(), area.getRight());

  auto xOf = [&](double n) { return area.getX() + float(n) * area.getWidth(); };

  // --- spray area around the display voice's playhead (or the position) ----------
  const int dv = live.displayVoice.load(rl);
  float centre = float(live.playhead[size_t(jlimit(0, 15, dv))].load(rl));
  const bool playing = centre >= 0.f;
  if (!playing) centre = ui.get(granu::position) / 100.f;
  float spray = float(live.sprayWidth.load(rl));
  if (!playing)
    spray = spectral ? 0.f : float(granu::sprayAmount(ui.get(granu::spray)));
  if (spray > 0.0005f)
  {
    auto band = [&](float a, float b) {
      const auto r = Rectangle<float>(xOf(a), area.getY(), std::max(1.f, xOf(b) - xOf(a)), area.getHeight());
      g.setColour(col::accent.withAlpha(0.10f));
      g.fillRect(r);
    };
    float a = centre - spray * 0.5f, b = centre + spray * 0.5f;
    if (spray >= 1.f)
      band(0.f, 1.f);
    else
    {
      if (a < 0.f)
      {
        band(a + 1.f, 1.f);
        a = 0.f;
      }
      if (b > 1.f)
      {
        band(0.f, b - 1.f);
        b = 1.f;
      }
      band(a, b);
    }
  }

  // --- position (panel value) --------------------------------------------------------
  {
    const float x = xOf(ui.get(granu::position) / 100.f);
    g.setColour(col::accent.withAlpha(0.25f));
    g.fillRect(x - 2.f, area.getY(), 4.f, area.getHeight());
    g.setColour(col::accent);
    g.fillRect(x - 0.75f, area.getY() - 4.f, 1.5f, area.getHeight() + 8.f);
    Path tri;
    tri.addTriangle(x - 5.f, area.getY() - 8.f, x + 5.f, area.getY() - 8.f, x, area.getY() - 2.f);
    g.fillPath(tri);
  }

  // --- voices: playheads, FFT blocks ------------------------------------------------
  const double len = double(s->length);
  for (int v = 0; v < granu::LiveState::kMaxVoices; ++v)
  {
    const float ph = float(live.playhead[size_t(v)].load(rl));
    if (ph < 0.f) continue;
    const float amp = jlimit(0.f, 1.f, float(live.voiceAmp[size_t(v)].load(rl)));
    const float x = xOf(ph);
    g.setColour(col::mod.withAlpha(0.25f + 0.6f * amp));
    g.fillRect(x - 0.5f, area.getY(), 1.f, area.getHeight());
    const float fr = float(live.frame[size_t(v)].load(rl));
    if (spectral && fr >= 0.f)
    {
      const double halfN = double(granu::fftSizeOf(ui.get(granu::fftSize))) * 0.5 / len;
      const float x0 = xOf(fr - halfN), x1 = xOf(fr + halfN);
      const auto r = Rectangle<float>(x0, area.getY() + 6.f, std::max(2.f, x1 - x0), area.getHeight() - 12.f);
      g.setColour(col::mod.withAlpha(0.12f + 0.2f * amp));
      g.fillRect(r);
      g.setColour(col::mod.withAlpha(0.5f + 0.4f * amp));
      g.drawRect(r, 1.f);
    }
  }

  // --- grains ---------------------------------------------------------------------
  if (!spectral)
  {
    const int count = live.grainCount.load(rl);
    for (int i = 0; i < count; ++i)
    {
      const float pos = float(live.grainPos[size_t(i)].load(rl));
      if (pos < -0.05f || pos > 1.05f) continue;
      const float amp = jlimit(0.f, 1.f, float(live.grainAmp[size_t(i)].load(rl)));
      const float lane = float(live.grainLane[size_t(i)].load(rl));
      const Point<float> c(xOf(jlimit(0.f, 1.f, pos)), area.getY() + 8.f + lane * (area.getHeight() - 16.f));
      const float r = 1.5f + 4.f * amp;
      g.setColour(col::mod.withAlpha(0.18f * amp + 0.04f));
      g.fillEllipse(Rectangle<float>(r * 3.f, r * 3.f).withCentre(c));
      g.setColour(col::mod.withAlpha(0.35f + 0.65f * amp));
      g.fillEllipse(Rectangle<float>(r, r).withCentre(c));
    }
  }
  else
  {
    // live spectrum of the last played voice, across the screen (20 Hz .. 20 kHz)
    Path sp;
    bool any = false;
    for (int b = 0; b < granu::kSpecBands; ++b)
    {
      const float db = float(live.spectrum[size_t(b)].load(rl));
      any = any || db > -100.f;
      const float y = area.getBottom() - jlimit(0.f, 1.f, (db + 90.f) / 90.f) * area.getHeight() * 0.9f;
      const float x = area.getX() + area.getWidth() * float(b) / float(granu::kSpecBands - 1);
      if (b == 0) sp.startNewSubPath(x, y);
      else sp.lineTo(x, y);
    }
    if (any)
    {
      g.setColour(col::mod.withAlpha(0.15f));
      g.strokePath(sp, PathStrokeType(5.f, PathStrokeType::curved, PathStrokeType::rounded));
      g.setColour(col::mod.withAlpha(0.8f));
      g.strokePath(sp, PathStrokeType(1.3f, PathStrokeType::curved, PathStrokeType::rounded));
      g.setFont(monoFont(9.5f));
      g.drawText("SPECTRUM 20 Hz - 20 kHz", area.reduced(4.f).removeFromBottom(12.f), Justification::bottomRight);
    }
  }

  // --- time ruler ----------------------------------------------------------------------
  const double secs = s->seconds();
  static const double steps[] = {0.01, 0.02, 0.05, 0.1, 0.2, 0.5, 1, 2, 5, 10, 15, 30, 60, 120, 300};
  double step = steps[0];
  for (double st : steps)
    if (secs / st <= 12.0)
    {
      step = st;
      break;
    }
  g.setFont(monoFont(9.5f));
  for (double t = 0.0; t <= secs + 1e-9; t += step)
  {
    const float x = xOf(t / secs);
    g.setColour(col::line.brighter(0.3f));
    g.drawVerticalLine(int(x), area.getBottom() + 1.f, area.getBottom() + 5.f);
    g.setColour(col::dim);
    if (x < area.getRight() - 30.f) g.drawText(timeText(t), int(x) + 2, int(area.getBottom()) + 3, 60, 12, Justification::left);
  }
  // grains / voices count
  g.setColour(col::mod.withAlpha(0.8f));
  g.setFont(monoFont(10.f, true));
  const int voices = live.activeVoices.load(rl);
  String status = String(voices) + (voices == 1 ? " VOICE" : " VOICES");
  if (const int sd = live.scanDiv.load(rl); sd >= 0 && voices > 0) status += "   SCAN " + String(granu::scanDivName(sd));
  if (!spectral) status += "   " + String(live.activeGrains.load(rl)) + " GRAINS";
  else status += "   PV " + String(granu::fftSizeOf(ui.get(granu::fftSize)));
  g.drawText(status, area.reduced(4.f, 2.f).removeFromTop(12.f), Justification::topRight);
}

void WaveformView::setPositionFrom(float x)
{
  const auto a = waveArea();
  const float v = jlimit(0.f, 100.f, (x - a.getX()) / a.getWidth() * 100.f);
  if (auto* p = ui.param(granu::position)) p->setValueNotifyingHost(p->convertTo0to1(v));
  if (ui.show) ui.show("POSITION", String(granu::valueToText(granu::position, v)));
}

void WaveformView::mouseDown(const MouseEvent& e)
{
  if (ui.proc.currentSample() == nullptr) return;
  dragging = true;
  if (auto* p = ui.param(granu::position)) p->beginChangeGesture();
  setPositionFrom(float(e.x));
}

void WaveformView::mouseDrag(const MouseEvent& e)
{
  if (dragging) setPositionFrom(float(e.x));
}

void WaveformView::mouseUp(const MouseEvent&)
{
  if (!dragging) return;
  dragging = false;
  if (auto* p = ui.param(granu::position)) p->endChangeGesture();
}

bool WaveformView::isInterestedInFileDrag(const StringArray& files)
{
  for (auto& f : files)
    if (SampleLibrary::isAudioFile(File(f))) return true;
  return false;
}

void WaveformView::filesDropped(const StringArray& files, int, int)
{
  dropHover = false;
  for (auto& f : files)
    if (SampleLibrary::isAudioFile(File(f)))
    {
      ui.proc.loadSampleAsync(File(f));
      if (ui.show) ui.show("LOADING", File(f).getFileName());
      break;
    }
  repaint();
}

void WaveformView::fileDragEnter(const StringArray&, int, int)
{
  dropHover = true;
  repaint();
}

void WaveformView::fileDragExit(const StringArray&)
{
  dropHover = false;
  repaint();
}

// ===========================================================================

void EngineScreen::paint(Graphics& g)
{
  const auto r = getLocalBounds().toFloat().reduced(1.f);
  g.setColour(col::ledBg);
  g.fillRoundedRectangle(r, 5.f);
  g.setColour(col::line);
  g.drawRoundedRectangle(r, 5.f, 1.f);
  const auto area = r.reduced(8.f, 6.f).withTrimmedBottom(16.f);
  const bool spectral = roundToInt(ui.get(granu::engine)) == granu::kEngineSpectral;
  const auto rl = std::memory_order_relaxed;

  double win[granu::kWinSize + 1];
  granu::fillGrainWindow(ui.get(granu::winTilt) / 100.0, ui.get(granu::winCurve) / 100.0, win);
  auto windowPath = [&](Rectangle<float> a) {
    Path p;
    for (int i = 0; i <= 64; ++i)
    {
      const float x = float(i) / 64.f;
      const Point<float> pt(a.getX() + x * a.getWidth(), a.getBottom() - float(granu::windowAt(win, x)) * a.getHeight());
      if (i == 0) p.startNewSubPath(pt);
      else p.lineTo(pt);
    }
    return p;
  };

  g.setFont(monoFont(10.5f, true));
  if (!spectral)
  {
    auto p = windowPath(area);
    Path fill = p;
    fill.lineTo(area.getRight(), area.getBottom());
    fill.lineTo(area.getX(), area.getBottom());
    fill.closeSubPath();
    g.setColour(col::accent.withAlpha(0.15f));
    g.fillPath(fill);
    g.setColour(col::accent);
    g.strokePath(p, PathStrokeType(1.5f, PathStrokeType::curved, PathStrokeType::rounded));
    // density = rate x size (the values played, modulation included)
    const bool on = ui.live().activeVoices.load(rl) > 0;
    const double rateV = on ? granu::nativeOf(granu::grainRate, ui.live().dst[granu::kDstRate].load(rl))
                           : ui.get(granu::grainRate);
    const double sizeV = on ? granu::nativeOf(granu::grainSize, ui.live().dst[granu::kDstSize].load(rl))
                           : ui.get(granu::grainSize);
    const bool synced = roundToInt(ui.get(granu::grainSync)) != 0;
    const float sec = float(granu::grainSeconds(sizeV));
    const String size = sec < 1.f ? String(roundToInt(sec * 1000.f)) + " ms" : String(sec, 2) + " s";
    String line;
    if (synced)
    {
      // density at the current DAW tempo
      const int liveDiv = ui.live().grainDiv.load(rl);
      const int div = on && liveDiv >= 0 ? liveDiv : roundToInt(ui.get(granu::grainDiv));
      const float perSec = float(ui.proc.hostBpm() / 60.0 / granu::grainDivBeats(div));
      const float dens = perSec * sec;
      line = (dens < 10.f ? String(dens, 1) : String(roundToInt(dens))) + " = " + granu::grainDivName(div) + " x " + size;
    }
    else
    {
      const float hz = float(granu::grainHz(rateV));
      const float dens = hz * sec;
      line = (dens < 10.f ? String(dens, 1) : String(roundToInt(dens))) + " = "
             + (hz < 10.f ? String(hz, 2) : (hz < 100.f ? String(hz, 1) : String(roundToInt(hz)))) + " Hz x " + size;
    }
    g.setColour(on ? col::mod : col::text.withAlpha(0.85f));
    g.drawText(line, r.reduced(6.f, 3.f).removeFromBottom(14.f), Justification::centred);
  }
  else
  {
    // live spectrum (bars) + spectral window shape when used
    const int bands = granu::kSpecBands;
    const float bw = area.getWidth() / float(bands);
    for (int b = 0; b < bands; ++b)
    {
      const float db = float(ui.live().spectrum[size_t(b)].load(rl));
      const float h = jlimit(0.f, 1.f, (db + 90.f) / 90.f) * area.getHeight();
      if (h < 0.5f) continue;
      g.setColour(col::mod.withAlpha(0.75f));
      g.fillRect(area.getX() + float(b) * bw, area.getBottom() - h, std::max(1.f, bw - 0.6f), h);
    }
    const float depth = ui.get(granu::specDepth) / 100.f;
    if (depth > 0.001f)
    {
      Path p;
      for (int i = 0; i <= 64; ++i)
      {
        const float x = float(i) / 64.f;
        const float v = 1.f - depth + depth * float(granu::windowAt(win, x));
        const Point<float> pt(area.getX() + x * area.getWidth(), area.getBottom() - v * area.getHeight());
        if (i == 0) p.startNewSubPath(pt);
        else p.lineTo(pt);
      }
      g.setColour(col::accent);
      g.strokePath(p, PathStrokeType(1.4f, PathStrokeType::curved, PathStrokeType::rounded));
    }
    const int n = granu::fftSizeOf(ui.get(granu::fftSize));
    g.setColour(col::text.withAlpha(0.85f));
    g.drawText("PV  FFT " + String(n) + "  HOP " + String(n / 4), r.reduced(6.f, 3.f).removeFromBottom(14.f),
               Justification::centred);
  }
}

} // namespace gui
