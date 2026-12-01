#include "ui/PadGrid.h"

namespace gui
{

using namespace juce;
using namespace krypt;

PadGrid::PadGrid(UiContext& u) : ui(u)
{
  for (int i = 0; i < kNumPads; ++i) lastHits[size_t(i)] = ui.live().padHits[size_t(i)].load();
}

Rectangle<int> PadGrid::padRect(int pad) const
{
  const int c = pad % 4, r = pad / 4;
  const float cw = float(getWidth()) / 4.f, rh = float(getHeight()) / 4.f;
  return Rectangle<int>(int(float(c) * cw), int(float(3 - r) * rh), int(cw), int(rh)).reduced(3);
}

int PadGrid::padAt(Point<int> p) const
{
  for (int i = 0; i < kNumPads; ++i)
    if (padRect(i).contains(p)) return i;
  return -1;
}

void PadGrid::refresh()
{
  bool dirty = false;
  for (int i = 0; i < kNumPads; ++i)
  {
    const int h = ui.live().padHits[size_t(i)].load(std::memory_order_relaxed);
    auto& f = flash[size_t(i)];
    if (h != lastHits[size_t(i)])
    {
      lastHits[size_t(i)] = h;
      f = 0.35f + 0.65f * ui.live().padVel[size_t(i)].load(std::memory_order_relaxed);
      dirty = true;
    }
    else if (f > 0.f)
    {
      f = std::max(0.f, f - 0.09f);
      dirty = true;
    }
    const float lv = ui.live().padLevel[size_t(i)].load(std::memory_order_relaxed);
    const float ps = ui.live().padPos[size_t(i)].load(std::memory_order_relaxed);
    if (std::abs(lv - shownLevel[size_t(i)]) > 0.01f || std::abs(ps - shownPos[size_t(i)]) > 0.002f)
    {
      shownLevel[size_t(i)] = lv;
      shownPos[size_t(i)] = ps;
      dirty = true;
    }
  }
  if (dirty) repaint();
}

void PadGrid::paint(Graphics& g)
{
  const int sel = ui.pad();
  bool anySolo = false;
  for (int i = 0; i < kNumPads; ++i) anySolo = anySolo || ui.get(padParam(i, pf_solo)) > 0.5f;
  for (int i = 0; i < kNumPads; ++i)
  {
    const auto r = padRect(i).toFloat();
    const bool muted = ui.get(padParam(i, pf_mute)) > 0.5f, solo = ui.get(padParam(i, pf_solo)) > 0.5f;
    const bool silent = muted || (anySolo && !solo);
    const auto* s = ui.proc.padSample(i);
    const float f = flash[size_t(i)];

    g.setColour(col::faceDark);
    g.fillRoundedRectangle(r, 5.f);
    if (f > 0.f)
    {
      g.setColour(col::accent.withAlpha(0.42f * f));
      g.fillRoundedRectangle(r, 5.f);
    }
    // mini waveform
    if (s != nullptr)
    {
      const auto wr = r.reduced(6.f, 0.f).withTrimmedTop(r.getHeight() * 0.52f).withTrimmedBottom(6.f);
      const int cols = std::max(8, int(wr.getWidth() / 2.f));
      float mx = 1e-6f;
      for (float v : s->ovMax) mx = std::max(mx, v);
      for (float v : s->ovMin) mx = std::max(mx, -v);
      g.setColour((i == sel ? col::accent : col::dim).withAlpha(silent ? 0.25f : 0.6f));
      for (int c = 0; c < cols; ++c)
      {
        const int a = c * SampleData::kOverview / cols, b = std::max(a + 1, (c + 1) * SampleData::kOverview / cols);
        float hi = 0.f;
        for (int k = a; k < b; ++k) hi = std::max(hi, std::max(s->ovMax[size_t(k)], -s->ovMin[size_t(k)]));
        const float hh = std::max(0.5f, hi / mx * wr.getHeight() * 0.5f);
        g.fillRect(wr.getX() + float(c) * wr.getWidth() / float(cols), wr.getCentreY() - hh, 1.2f, 2.f * hh);
      }
      // playhead of the voice
      const float ps = shownPos[size_t(i)];
      if (ps >= 0.f && shownLevel[size_t(i)] > 0.001f)
      {
        g.setColour(col::mod.withAlpha(0.4f + 0.6f * std::min(1.f, shownLevel[size_t(i)])));
        g.fillRect(wr.getX() + ps * wr.getWidth() - 0.5f, wr.getY() - 2.f, 1.5f, wr.getHeight() + 4.f);
      }
    }
    // level of the playing voice
    if (shownLevel[size_t(i)] > 0.001f)
    {
      g.setColour(col::mod.withAlpha(0.8f));
      g.fillRoundedRectangle(r.getX() + 6.f, r.getBottom() - 4.f, (r.getWidth() - 12.f) * std::min(1.f, shownLevel[size_t(i)]),
                             2.f, 1.f);
    }
    // texts
    auto t = r.reduced(6.f, 4.f);
    auto top = t.removeFromTop(13.f);
    g.setColour(silent ? col::dim : col::text);
    g.setFont(uiFont(11.f));
    g.drawText(String(i + 1), top, Justification::centredLeft);
    g.setColour(col::dim);
    g.setFont(monoFont(9.5f));
    const int note = ui.proc.padNote(i);
    g.drawText(note < 128 ? String(noteName(note)) : String("-"), top, Justification::centredRight);
    g.setColour(s != nullptr ? col::text.withAlpha(silent ? 0.35f : 0.85f) : col::dim.withAlpha(0.6f));
    g.setFont(FontOptions(10.f));
    g.drawFittedText(ui.padName(i), t.removeFromTop(12.f).toNearestInt(), Justification::centredLeft, 1, 0.8f);
    // badges
    if (muted || solo)
    {
      auto b = Rectangle<float>(r.getRight() - 17.f, r.getY() + 15.f, 13.f, 11.f);
      g.setColour(solo ? col::mod : col::accent);
      g.fillRoundedRectangle(b, 2.f);
      g.setColour(col::bg);
      g.setFont(uiFont(8.5f));
      g.drawText(solo ? "S" : "M", b, Justification::centred);
    }
    if (ui.proc.padError(i).isNotEmpty() && s == nullptr)
    {
      g.setColour(col::accent.withAlpha(0.8f));
      g.setFont(monoFont(9.f, true));
      g.drawText("ERR", r.reduced(6.f, 4.f), Justification::bottomRight);
    }
    // frame: selected / drop target
    if (i == sel || i == dropPad)
    {
      g.setColour(i == dropPad ? col::mod : col::accent);
      g.drawRoundedRectangle(r, 5.f, 1.6f);
    }
    else
    {
      g.setColour(col::line);
      g.drawRoundedRectangle(r, 5.f, 1.f);
    }
  }
}

void PadGrid::mouseDown(const MouseEvent& e)
{
  const int pad = padAt(e.getPosition());
  if (pad < 0) return;
  if (ui.selectPad) ui.selectPad(pad);
  if (e.mods.isPopupMenu())
  {
    padMenu(pad);
    return;
  }
  // higher on the pad = harder hit (velocity drives the Krypt modulations)
  const auto r = padRect(pad);
  const float v = jlimit(0.15f, 1.f, 1.f - float(e.y - r.getY()) / float(std::max(1, r.getHeight())) * 0.85f);
  pressed = pad;
  ui.proc.auditionPad(pad, v);
  if (ui.show) ui.show("PAD " + String(pad + 1) + "  " + String(noteName(ui.proc.padNote(pad))),
                       ui.padName(pad) + "   vel " + String(roundToInt(v * 127.f)));
  repaint();
}

void PadGrid::mouseUp(const MouseEvent&)
{
  if (pressed >= 0) ui.proc.releasePad(pressed);
  pressed = -1;
}

void PadGrid::chooseFile(int pad)
{
  chooser = std::make_unique<FileChooser>("Sample for pad " + String(pad + 1), ui.proc.library.folder(),
                                          SampleLibrary::wildcard());
  chooser->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                       [this, pad](const FileChooser& fc) {
                         const auto f = fc.getResult();
                         if (f.existsAsFile()) ui.proc.loadPadAsync(pad, f);
                       });
}

void PadGrid::padMenu(int pad)
{
  PopupMenu m;
  m.addSectionHeader("PAD " + String(pad + 1) + "  " + ui.padName(pad));
  m.addItem(1, "Load a file...");
  m.addItem(2, "Random sample of the database");
  m.addItem(3, "Next sample");
  m.addItem(4, "Previous sample");
  m.addItem(5, "Clear the pad", ui.proc.padSample(pad) != nullptr);
  m.addSeparator();
  m.addItem(6, "Mute", true, ui.get(padParam(pad, pf_mute)) > 0.5f);
  m.addItem(7, "Solo", true, ui.get(padParam(pad, pf_solo)) > 0.5f);
  m.showMenuAsync(PopupMenu::Options().withTargetComponent(this), [this, pad](int r) {
    switch (r)
    {
      case 1: chooseFile(pad); break;
      case 2: ui.proc.randomPadSample(pad); break;
      case 3: ui.proc.stepPadSample(pad, 1); break;
      case 4: ui.proc.stepPadSample(pad, -1); break;
      case 5: ui.proc.clearPad(pad); break;
      case 6: ui.set(padParam(pad, pf_mute), ui.get(padParam(pad, pf_mute)) > 0.5f ? 0.f : 1.f); break;
      case 7: ui.set(padParam(pad, pf_solo), ui.get(padParam(pad, pf_solo)) > 0.5f ? 0.f : 1.f); break;
      default: break;
    }
    repaint();
  });
}

// ---------------------------------------------------------------------------

bool PadGrid::isInterestedInFileDrag(const StringArray& files)
{
  for (const auto& f : files)
    if (SampleLibrary::isAudioFile(File(f))) return true;
  return false;
}

void PadGrid::fileDragMove(const StringArray&, int x, int y)
{
  const int p = padAt({x, y});
  if (p != dropPad)
  {
    dropPad = p;
    repaint();
  }
}

void PadGrid::fileDragExit(const StringArray&)
{
  dropPad = -1;
  repaint();
}

// several files: on the pad under the mouse and the next ones
void PadGrid::filesDropped(const StringArray& files, int x, int y)
{
  int pad = padAt({x, y});
  dropPad = -1;
  if (pad < 0) pad = ui.pad();
  for (const auto& f : files)
  {
    if (pad >= kNumPads) break;
    if (!SampleLibrary::isAudioFile(File(f))) continue;
    ui.proc.loadPadAsync(pad++, File(f));
  }
  repaint();
}

bool PadGrid::isInterestedInDragSource(const SourceDetails& d)
{
  return d.description.toString().startsWith("krypt-sample:");
}

void PadGrid::itemDragMove(const SourceDetails& d)
{
  const int p = padAt(d.localPosition.toInt());
  if (p != dropPad)
  {
    dropPad = p;
    repaint();
  }
}

void PadGrid::itemDragExit(const SourceDetails&)
{
  dropPad = -1;
  repaint();
}

void PadGrid::itemDropped(const SourceDetails& d)
{
  const int pad = padAt(d.localPosition.toInt());
  dropPad = -1;
  if (pad >= 0)
  {
    ui.proc.loadPadAsync(pad, File(d.description.toString().fromFirstOccurrenceOf("krypt-sample:", false, false)));
    if (ui.selectPad) ui.selectPad(pad);
  }
  repaint();
}

} // namespace gui
