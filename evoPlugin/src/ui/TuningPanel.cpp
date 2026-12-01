#include "ui/TuningPanel.h"

namespace evoui
{

using namespace juce;

TuningPanel::TuningPanel(EvoProcessor& p, UiContext& u)
    : proc(p), ui(u), system(u, evo::tuning, "Tuning"), root(u, evo::tuningRoot, "Root")
{
  for (Component* c : {static_cast<Component*>(&system), static_cast<Component*>(&root),
                       static_cast<Component*>(&loadScl), static_cast<Component*>(&loadKbm),
                       static_cast<Component*>(&clearKbm)})
    addAndMakeVisible(*c);
  loadScl.onClick = [this] { load(false); };
  loadKbm.onClick = [this] { load(true); };
  clearKbm.onClick = [this] { proc.setScala(proc.scalaText(), {}); };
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
                         if (kbm) proc.setScala(proc.scalaText(), text);
                         else proc.setScala(text, proc.kbmText());
                         ui.set(evo::tuning, evo::kTunScala);
                         if (ui.show) ui.show("TUNING LOADED", f.getFileName().toUpperCase());
                       });
}

void TuningPanel::resized()
{
  auto r = getLocalBounds();
  auto left = r.removeFromLeft(250);
  auto top = left.removeFromTop(44);
  system.setBounds(top.removeFromLeft(166).reduced(2, 0));
  root.setBounds(top.reduced(2, 0));
  left.removeFromTop(6);
  auto b1 = left.removeFromTop(26);
  loadScl.setBounds(b1.removeFromLeft(b1.getWidth() / 2).reduced(2, 0));
  loadKbm.setBounds(b1.reduced(2, 0));
  left.removeFromTop(4);
  clearKbm.setBounds(left.removeFromTop(26).removeFromLeft(124).reduced(2, 0));
  r.removeFromLeft(8);
  infoArea = r.removeFromTop(r.getHeight() / 2);
  barsArea = r.withTrimmedTop(4);
}

void TuningPanel::refresh()
{
  const int sys = ui.get(evo::tuning);
  const bool mts = proc.mtsMasterConnected();
  if (proc.tuningInfoVersion() != shownVersion || sys != shownSystem || mts != shownMts)
  {
    shownVersion = proc.tuningInfoVersion();
    shownSystem = sys;
    shownMts = mts;
    clearKbm.setEnabled(proc.kbmText().isNotEmpty());
    repaint();
  }
}

void TuningPanel::paint(Graphics& g)
{
  const auto& info = proc.tuningInfo();
  const int sys = ui.get(evo::tuning);

  // info LED
  g.setColour(col::ledBg);
  g.fillRoundedRectangle(infoArea.toFloat(), 4.f);
  auto t = infoArea.reduced(8, 4);
  g.setFont(monoFont(13.f, true));
  g.setColour(col::led);
  String l1, l2;
  if (sys == evo::kTunMtsEsp)
  {
    l1 = "MTS-ESP: " + String(proc.mtsMasterConnected() ? "master connected" : "no master");
    l2 = proc.mtsMasterConnected() ? proc.mtsScaleName() : "12-TET or MIDI Tuning SysEx";
  }
  else if (!info.ok)
  {
    l1 = "TUNING ERROR";
    l2 = String(info.error);
  }
  else
  {
    l1 = String(info.name) + "  (" + String(info.degrees) + " notes)";
    l2 = info.description.empty() ? String(evo::tuningName(sys)) : String(info.description);
    if (sys == evo::kTunScala && proc.kbmText().isNotEmpty()) l2 = "+ .kbm  " + l2;
  }
  g.drawFittedText(l1, t.removeFromTop(t.getHeight() / 2), Justification::centredLeft, 1);
  g.setFont(monoFont(12.f));
  g.drawFittedText(l2, t, Justification::centredLeft, 1);

  // cents deviation from 12-TET of the 12 keys above the root
  if (sys == evo::kTunMtsEsp) return;
  static const char* names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  const int rootKey = ui.get(evo::tuningRoot);
  const int w = barsArea.getWidth() / 12;
  const float mid = float(barsArea.getCentreY() - 6);
  const float halfH = float(barsArea.getHeight()) * 0.5f - 10.f;
  float maxDev = 50.f;
  for (float c : info.centsFromEt) maxDev = std::max(maxDev, std::abs(c));
  g.setColour(col::line.withAlpha(0.3f));
  g.drawHorizontalLine(int(mid), float(barsArea.getX()), float(barsArea.getRight()));
  for (int k = 0; k < 12; ++k)
  {
    const float c = info.centsFromEt[size_t(k)];
    const float h = c / maxDev * halfH;
    const auto x = float(barsArea.getX() + k * w + 3);
    g.setColour(col::accent);
    g.fillRect(Rectangle<float>(x, std::min(mid, mid - h), float(w - 6), std::max(1.f, std::abs(h))));
    g.setColour(col::dim);
    g.setFont(FontOptions(9.5f));
    g.drawText(names[(rootKey + k) % 12], int(x) - 2, barsArea.getBottom() - 12, w - 2, 12, Justification::centred);
    if (std::abs(c) >= 0.5f)
    {
      g.setColour(col::text);
      g.drawText(String(roundToInt(c)), int(x) - 4, int(c > 0 ? mid - h - 12 : mid - h), w, 11, Justification::centred);
    }
  }
}

} // namespace evoui
