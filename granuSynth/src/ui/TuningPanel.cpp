#include "ui/TuningPanel.h"

namespace gui
{

using namespace juce;

TuningPanel::TuningPanel(UiContext& u) : ui(u), system(u, granu::tuning, "TUNING"), root(u, granu::tuningRoot, "ROOT")
{
  for (Component* c : {static_cast<Component*>(&system), static_cast<Component*>(&root),
                       static_cast<Component*>(&loadScl), static_cast<Component*>(&loadKbm),
                       static_cast<Component*>(&clearKbm)})
    addAndMakeVisible(*c);
  loadScl.onClick = [this] { load(false); };
  loadKbm.onClick = [this] { load(true); };
  clearKbm.onClick = [this] { ui.proc.setScala(ui.proc.scalaText(), {}); };
  loadScl.setTooltip("Load a Scala scale (.scl) - selects the 'Scala File' tuning");
  loadKbm.setTooltip("Optional Scala keyboard mapping (.kbm) for the loaded scale");
}

void TuningPanel::load(bool kbm)
{
  chooser = std::make_unique<FileChooser>(kbm ? "Load a Scala keyboard mapping" : "Load a Scala scale",
                                          File::getSpecialLocation(File::userHomeDirectory),
                                          kbm ? "*.kbm" : "*.scl");
  chooser->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                       [this, kbm](const FileChooser& fc) {
                         const auto f = fc.getResult();
                         if (!f.existsAsFile()) return;
                         const auto text = f.loadFileAsString();
                         if (kbm) ui.proc.setScala(ui.proc.scalaText(), text);
                         else ui.proc.setScala(text, ui.proc.kbmText());
                         ui.set(granu::tuning, float(granu::kTunScala));
                         ui.proc.rebuildTuning();
                         if (ui.show) ui.show("TUNING LOADED", f.getFileName().toUpperCase());
                       });
}

void TuningPanel::resized()
{
  auto r = getLocalBounds();
  auto left = r.removeFromLeft(250);
  auto top = left.removeFromTop(40);
  system.setBounds(top.removeFromLeft(166).reduced(2, 0));
  root.setBounds(top.reduced(2, 0));
  left.removeFromTop(10);
  auto b1 = left.removeFromTop(26);
  loadScl.setBounds(b1.removeFromLeft(b1.getWidth() / 2).reduced(2, 0));
  loadKbm.setBounds(b1.reduced(2, 0));
  left.removeFromTop(6);
  clearKbm.setBounds(left.removeFromTop(26).removeFromLeft(124).reduced(2, 0));
  r.removeFromLeft(12);
  infoArea = r.removeFromTop(64);
  barsArea = r.withTrimmedTop(8);
}

void TuningPanel::refresh()
{
  const int sys = roundToInt(ui.get(granu::tuning));
  const int rt = roundToInt(ui.get(granu::tuningRoot));
  const bool mts = ui.proc.mtsMasterConnected();
  if (ui.proc.tuningInfoVersion() != shownVersion || sys != shownSystem || rt != shownRoot || mts != shownMts)
  {
    shownVersion = ui.proc.tuningInfoVersion();
    shownSystem = sys;
    shownRoot = rt;
    shownMts = mts;
    clearKbm.setEnabled(ui.proc.kbmText().isNotEmpty());
    repaint();
  }
}

void TuningPanel::paint(Graphics& g)
{
  const auto& info = ui.proc.tuningInfo();
  const int sys = roundToInt(ui.get(granu::tuning));

  // info screen
  g.setColour(col::ledBg);
  g.fillRoundedRectangle(infoArea.toFloat(), 6.f);
  g.setColour(col::line);
  g.drawRoundedRectangle(infoArea.toFloat().reduced(0.5f), 6.f, 1.f);
  auto t = infoArea.reduced(12, 8);
  String l1, l2;
  if (sys == granu::kTunMtsEsp)
  {
    l1 = "MTS-ESP: " + String(ui.proc.mtsMasterConnected() ? "master connected" : "no master");
    l2 = ui.proc.mtsMasterConnected() ? ui.proc.mtsScaleName() : "12-TET or MIDI Tuning SysEx";
  }
  else if (!info.ok)
  {
    l1 = "TUNING ERROR";
    l2 = String(info.error);
  }
  else
  {
    l1 = String(info.name) + "  (" + String(info.degrees) + " notes)";
    l2 = info.description.empty() ? String(granu::tuningName(sys)) : String(info.description);
    if (sys == granu::kTunScala && ui.proc.kbmText().isNotEmpty()) l2 = "+ .kbm  " + l2;
  }
  g.setColour(col::text);
  g.setFont(monoFont(14.f, true));
  g.drawFittedText(l1, t.removeFromTop(t.getHeight() / 2), Justification::centredLeft, 1);
  g.setColour(col::accent);
  g.setFont(monoFont(12.5f));
  g.drawFittedText(l2, t, Justification::centredLeft, 1);

  // cents deviation from 12-TET of the 12 keys above the root
  if (sys == granu::kTunMtsEsp) return;
  static const char* names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  const int rootKey = roundToInt(ui.get(granu::tuningRoot));
  const int w = barsArea.getWidth() / 12;
  const float mid = float(barsArea.getCentreY() - 6);
  const float halfH = float(barsArea.getHeight()) * 0.5f - 12.f;
  float maxDev = 50.f;
  for (double c : info.centsFromEt) maxDev = std::max(maxDev, float(std::abs(c)));
  g.setColour(col::line.brighter(0.2f));
  g.drawHorizontalLine(int(mid), float(barsArea.getX()), float(barsArea.getRight()));
  for (int k = 0; k < 12; ++k)
  {
    const float c = float(info.centsFromEt[size_t(k)]);
    const float h = c / maxDev * halfH;
    const auto x = float(barsArea.getX() + k * w + 4);
    const auto bar = Rectangle<float>(x, std::min(mid, mid - h), float(w - 8), std::max(1.f, std::abs(h)));
    g.setColour(col::accent.withAlpha(0.2f));
    g.fillRoundedRectangle(bar.expanded(2.f, 0.f), 2.f);
    g.setColour(col::accent);
    g.fillRoundedRectangle(bar, 1.5f);
    g.setColour(col::dim);
    g.setFont(uiFont(9.5f));
    g.drawText(names[(rootKey + k) % 12], int(x) - 4, barsArea.getBottom() - 12, w, 12, Justification::centred);
    if (std::abs(c) >= 0.5f)
    {
      g.setColour(col::text);
      g.setFont(monoFont(10.f));
      g.drawText(String(roundToInt(c)), int(x) - 4, int(c > 0 ? mid - h - 13 : mid - h + 1), w, 12,
                 Justification::centred);
    }
  }
}

// ===========================================================================

TuningPopup::TuningPopup(UiContext& u) : panel(u)
{
  setVisible(false);
  setWantsKeyboardFocus(true);
  addAndMakeVisible(panel);
  addAndMakeVisible(closeBtn);
  closeBtn.onClick = [this] { close(); };
}

void TuningPopup::open()
{
  setVisible(true);
  toFront(true);
  grabKeyboardFocus();
  panel.refresh();
}

void TuningPopup::resized()
{
  auto r = frame().reduced(18);
  auto title = r.removeFromTop(28);
  closeBtn.setBounds(title.removeFromRight(80).reduced(0, 2));
  r.removeFromTop(12);
  panel.setBounds(r);
}

void TuningPopup::paint(Graphics& g)
{
  g.fillAll(Colours::black.withAlpha(0.65f));
  const auto p = frame().toFloat();
  g.setColour(col::accent.withAlpha(0.12f));
  g.fillRoundedRectangle(p.expanded(6.f), 10.f);
  g.setColour(col::face);
  g.fillRoundedRectangle(p, 8.f);
  g.setColour(col::accent.withAlpha(0.8f));
  g.drawRoundedRectangle(p, 8.f, 1.2f);
  auto title = frame().reduced(18).removeFromTop(28);
  g.setColour(col::accent);
  g.fillRoundedRectangle(float(title.getX()), float(title.getCentreY()) - 5.f, 3.f, 10.f, 1.5f);
  g.setColour(col::text);
  g.setFont(uiFont(14.f));
  g.drawText("TUNING   JUST INTONATION / HISTORICAL / EDO / SCALA / MTS-ESP", title.withTrimmedLeft(10),
             Justification::centredLeft);
}

void TuningPopup::mouseDown(const MouseEvent& e)
{
  if (!frame().contains(e.getPosition())) close();
}

bool TuningPopup::keyPressed(const KeyPress& k)
{
  if (k == KeyPress::escapeKey)
  {
    close();
    return true;
  }
  return false;
}

} // namespace gui
