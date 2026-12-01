#include "ui/SampleBrowser.h"

namespace gui
{

using namespace juce;

SampleBrowser::SampleBrowser(UiContext& u) : ui(u)
{
  list.setRowHeight(28);
  list.setColour(ListBox::backgroundColourId, col::ledBg);
  list.setColour(ListBox::outlineColourId, col::line);
  list.setOutlineThickness(1);
  list.getVerticalScrollBar().setColour(ScrollBar::thumbColourId, col::accent.withAlpha(0.5f));
  addAndMakeVisible(list);

  search.setTextToShowWhenEmpty("search...", col::dim);
  search.setFont(monoFont(13.f));
  search.setColour(TextEditor::backgroundColourId, col::ledBg);
  search.setColour(TextEditor::textColourId, col::text);
  search.setColour(TextEditor::outlineColourId, col::line);
  search.setColour(TextEditor::focusedOutlineColourId, col::accent);
  search.setColour(TextEditor::highlightColourId, col::accent.withAlpha(0.35f));
  search.setColour(CaretComponent::caretColourId, col::accent);
  search.onTextChange = [this] { rebuildRows(); };
  search.onEscapeKey = [this] { search.setText({}, true); };
  addAndMakeVisible(search);

  folderBtn.setTooltip("Choose the folder of the sample database (remembered)");
  prevBtn.setTooltip("Previous sample into the selected pad");
  nextBtn.setTooltip("Next sample into the selected pad");
  folderBtn.onClick = [this] { chooseFolder(); };
  prevBtn.onClick = [this] { step(-1); };
  nextBtn.onClick = [this] { step(1); };
  for (auto* b : {&folderBtn, &prevBtn, &nextBtn}) addAndMakeVisible(*b);
  refresh();
}

SampleBrowser::~SampleBrowser() { list.setModel(nullptr); }

void SampleBrowser::resized()
{
  auto r = getLocalBounds();
  auto top = r.removeFromTop(24);
  folderBtn.setBounds(top.removeFromRight(64));
  top.removeFromRight(6);
  folderArea = top;
  r.removeFromTop(6);
  auto line = r.removeFromTop(26);
  nextBtn.setBounds(line.removeFromRight(30));
  line.removeFromRight(3);
  prevBtn.setBounds(line.removeFromRight(30));
  line.removeFromRight(6);
  search.setBounds(line);
  r.removeFromTop(6);
  statusArea = r.removeFromBottom(16);
  r.removeFromBottom(2);
  list.setBounds(r);
  // a row selected before the list had its size was scrolled wrongly
  if (const int sel = list.getSelectedRow(); sel >= 0) list.scrollToEnsureRowIsOnscreen(sel);
}

void SampleBrowser::paint(Graphics& g)
{
  const auto folder = ui.proc.library.folder();
  g.setColour(col::dim);
  g.setFont(uiFont(9.f));
  g.drawText("FOLDER", folderArea.withHeight(11), Justification::left);
  g.setColour(col::text.withAlpha(0.85f));
  g.setFont(monoFont(11.5f));
  g.drawFittedText(folder.getFileName().isEmpty() ? folder.getFullPathName() : folder.getFileName(),
                   folderArea.withTrimmedTop(11), Justification::centredLeft, 1);

  int ok = 0, total = ui.proc.library.size();
  for (int i = 0; i < total; ++i)
  {
    SampleLibrary::Entry e;
    if (ui.proc.library.entry(i, e) && e.ok) ++ok;
  }
  String status = String(int(rows.size())) + " shown  /  " + String(total) + " files  /  " + String(ok) + " readable";
  if (ui.proc.library.isScanning()) status = "scanning...  " + status;
  g.setColour(col::dim.brighter(0.2f));
  g.setFont(monoFont(10.f));
  g.drawText(status, statusArea, Justification::centredLeft, true);
}

void SampleBrowser::paintListBoxItem(int row, Graphics& g, int w, int h, bool selected)
{
  if (row < 0 || row >= int(rows.size())) return;
  SampleLibrary::Entry e;
  if (!ui.proc.library.entry(rows[size_t(row)], e)) return;
  const bool loaded = e.file == ui.proc.padFile(ui.pad());
  auto r = Rectangle<int>(0, 0, w, h);
  if (selected || loaded)
  {
    g.setColour(col::accent.withAlpha(selected ? 0.16f : 0.08f));
    g.fillRect(r);
    g.setColour(col::accent);
    g.fillRect(0, 3, 3, h - 6);
  }
  else if (row % 2 == 1)
  {
    g.setColour(Colours::white.withAlpha(0.015f));
    g.fillRect(r);
  }
  r.removeFromLeft(9);
  r.removeFromRight(6);

  // duration
  auto dur = r.removeFromRight(48);
  g.setFont(monoFont(10.5f));
  if (e.scanned && e.ok)
  {
    const double s = e.seconds;
    const String t = s < 60.0 ? String(s, s < 10.0 ? 2 : 1) + "s"
                              : String(int(s / 60.0)) + ":" + String(int(std::fmod(s, 60.0))).paddedLeft('0', 2);
    g.setColour(col::dim.brighter(0.3f));
    g.drawText(t, dur, Justification::centredRight);
  }
  else if (e.scanned)
  {
    g.setColour(col::accent.withAlpha(0.7f));
    g.drawText("ERR", dur, Justification::centredRight);
  }

  // thumbnail
  auto th = r.removeFromRight(64).reduced(2, 6).toFloat();
  if (e.ok)
  {
    if (!e.thumbReady) ui.proc.library.requestThumb(rows[size_t(row)]);
    else
    {
      float mx = 1e-6f;
      for (float v : e.thumb) mx = std::max(mx, v);
      const float bw = th.getWidth() / float(SampleLibrary::kThumb);
      g.setColour((loaded ? col::accent : col::dim).withAlpha(0.8f));
      for (int i = 0; i < SampleLibrary::kThumb; ++i)
      {
        const float v = std::max(0.06f, e.thumb[size_t(i)] / mx) * th.getHeight() * 0.5f;
        g.fillRect(th.getX() + float(i) * bw, th.getCentreY() - v, std::max(0.8f, bw - 0.4f), 2.f * v);
      }
    }
  }
  r.removeFromRight(6);

  // pads playing this file
  String used;
  for (int pd = 0; pd < krypt::kNumPads; ++pd)
    if (ui.proc.padFile(pd) == e.file) used << (used.isEmpty() ? "" : " ") << String(pd + 1);
  if (used.isNotEmpty())
  {
    auto badge = r.removeFromRight(std::min(70, 12 + 9 * used.length())).reduced(0, 7);
    g.setColour(col::mod.withAlpha(0.14f));
    g.fillRoundedRectangle(badge.toFloat(), 3.f);
    g.setColour(col::mod);
    g.setFont(monoFont(9.5f, true));
    g.drawFittedText(used, badge, Justification::centred, 1);
    r.removeFromRight(4);
  }

  // name (+ sub folder)
  g.setColour(!e.scanned || e.ok ? (loaded ? col::text : col::text.withAlpha(0.82f)) : col::dim);
  g.setFont(FontOptions(12.5f, loaded ? Font::bold : Font::plain));
  if (e.folder.isNotEmpty())
  {
    g.drawFittedText(e.name, r.removeFromTop(h / 2 + 2).withTrimmedTop(2), Justification::bottomLeft, 1);
    g.setColour(col::dim);
    g.setFont(monoFont(9.5f));
    g.drawFittedText(e.folder, r, Justification::topLeft, 1);
  }
  else
    g.drawFittedText(e.name, r, Justification::centredLeft, 1);
}

void SampleBrowser::selectedRowsChanged(int row)
{
  if (selecting || row < 0 || row >= int(rows.size())) return;
  SampleLibrary::Entry e;
  if (!ui.proc.library.entry(rows[size_t(row)], e)) return;
  if (e.file == ui.proc.padFile(ui.pad())) return;
  ui.proc.loadPadAsync(ui.pad(), e.file);
  if (ui.show) ui.show("PAD " + String(ui.pad() + 1), e.name.toUpperCase());
}

var SampleBrowser::getDragSourceDescription(const SparseSet<int>& sel)
{
  if (sel.isEmpty()) return {};
  const int row = sel[0];
  if (row < 0 || row >= int(rows.size())) return {};
  SampleLibrary::Entry e;
  if (!ui.proc.library.entry(rows[size_t(row)], e) || !e.ok) return {};
  return "krypt-sample:" + e.file.getFullPathName();
}

void SampleBrowser::step(int delta)
{
  if (rows.empty()) return;
  int cur = list.getSelectedRow();
  int next = cur < 0 ? 0 : cur;
  // skip unreadable files
  for (int i = 0; i < int(rows.size()); ++i)
  {
    next = (next + delta + int(rows.size())) % int(rows.size());
    SampleLibrary::Entry e;
    if (ui.proc.library.entry(rows[size_t(next)], e) && (!e.scanned || e.ok)) break;
  }
  list.selectRow(next);
  list.scrollToEnsureRowIsOnscreen(next);
}

void SampleBrowser::rebuildRows()
{
  const auto q = search.getText().trim();
  rows.clear();
  const int n = ui.proc.library.size();
  for (int i = 0; i < n; ++i)
  {
    SampleLibrary::Entry e;
    if (!ui.proc.library.entry(i, e)) continue;
    if (q.isEmpty() || e.name.containsIgnoreCase(q) || e.folder.containsIgnoreCase(q)) rows.push_back(i);
  }
  list.updateContent();
  selectCurrent();
  list.repaint();
  repaint();
}

void SampleBrowser::selectCurrent()
{
  const auto f = ui.proc.padFile(ui.pad());
  int row = -1;
  for (size_t i = 0; i < rows.size(); ++i)
  {
    SampleLibrary::Entry e;
    if (ui.proc.library.entry(rows[i], e) && e.file == f)
    {
      row = int(i);
      break;
    }
  }
  selecting = true;
  if (row >= 0)
  {
    if (list.getSelectedRow() != row)
    {
      list.selectRow(row, true, true);
      list.scrollToEnsureRowIsOnscreen(row);
    }
  }
  else if (!ui.proc.padLoading(ui.pad()))
    list.deselectAllRows();
  selecting = false;
}

void SampleBrowser::refresh()
{
  const int v = ui.proc.library.version();
  if (v != shownVersion)
  {
    const bool listChanged = ui.proc.library.size() != getNumRows() || shownVersion < 0;
    shownVersion = v;
    if (listChanged || search.getText().isNotEmpty()) rebuildRows();
    else
    {
      list.repaint(); // headers / thumbnails arrived
      repaint();
    }
  }
  if ((ui.proc.sampleVersion() != shownSample || ui.pad() != shownPad) && !ui.proc.padLoading(ui.pad()))
  {
    shownSample = ui.proc.sampleVersion();
    shownPad = ui.pad();
    selectCurrent();
    list.repaint();
  }
}

void SampleBrowser::chooseFolder()
{
  chooser = std::make_unique<FileChooser>("Sample database folder", ui.proc.library.folder());
  chooser->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories,
                       [this](const FileChooser& fc) {
                         const auto f = fc.getResult();
                         if (!f.isDirectory()) return;
                         ui.proc.setLibraryFolder(f);
                         if (ui.show) ui.show("SAMPLE FOLDER", f.getFileName().toUpperCase());
                         shownVersion = -1;
                       });
}

} // namespace gui
