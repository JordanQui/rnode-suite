#include "PluginEditor.h"

using namespace juce;
using namespace krypt;
using gui::Section;

namespace
{
constexpr int kCheek = 20;
constexpr int kHeaderH = 98;
constexpr int kLeftX = kCheek, kLeftW = 270;
constexpr int kRightX = kLeftX + kLeftW + 4; // 294
constexpr int kRow1Y = 104, kRow1H = 342;
constexpr int kRow2Y = kRow1Y + kRow1H + 2, kRow2H = KryptEditor::kH - kRow1Y - kRow1H - 6;
constexpr int kRight = KryptEditor::kW - kCheek; // 1380

// n columns x rows grid; null = empty slot
void grid(Rectangle<int> r, const std::vector<Component*>& items, int cols, int rows)
{
  const float cw = float(r.getWidth()) / float(cols), rh = float(r.getHeight()) / float(rows);
  for (size_t i = 0; i < items.size(); ++i)
    if (items[i] != nullptr)
    {
      const int c = int(i) % cols, w = int(i) / cols;
      items[i]->setBounds(Rectangle<int>(r.getX() + int(float(c) * cw), r.getY() + int(float(w) * rh), int(cw), int(rh))
                              .reduced(2, 1));
    }
}

// a choice / toggle laid out in a knob slot (vertically centred)
struct Slot : public Component
{
  explicit Slot(Component* c, int h = 40) : child(c), height(h) { addAndMakeVisible(child); }
  void resized() override { child->setBounds(getLocalBounds().withSizeKeepingCentre(getWidth(), height)); }
  Component* child;
  int height;
};
} // namespace

// ===========================================================================

void KryptEditor::Panel::paint(Graphics& g)
{
  using namespace gui;
  const int w = getWidth(), h = getHeight();
  g.fillAll(col::bg);
  // soft pink glow behind the header, violet in the far corner (RNODE look)
  g.setGradientFill(ColourGradient(col::accent.withAlpha(0.10f), float(kCheek + 60), 20.f, col::accent.withAlpha(0.f),
                                   float(kCheek + 60), 360.f, true));
  g.fillRect(0, 0, w, 360);
  g.setGradientFill(ColourGradient(Colour(0xff6b3cff).withAlpha(0.06f), float(w), float(h), Colour(0x006b3cff),
                                   float(w) - 500.f, float(h) - 400.f, true));
  g.fillRect(0, 0, w, h);
  g.setColour(Colours::white.withAlpha(0.035f));
  for (int y = 8; y < h; y += 16)
    for (int x = 8; x < w; x += 16) g.fillRect(x, y, 1, 1);

  // RNODE wordmark + product
  g.setColour(col::accent);
  g.setFont(FontOptions(11.f, Font::bold).withKerningFactor(0.45f));
  g.drawText("RNODE", kCheek + 16, 12, 140, 14, Justification::left);
  g.setColour(col::text);
  g.setFont(FontOptions(40.f, Font::bold).withKerningFactor(0.08f));
  g.drawText("KRYPT", kCheek + 12, 24, 190, 42, Justification::left);
  g.setColour(col::accent);
  g.fillRect(float(kCheek + 16), 68.f, 26.f, 2.f);
  g.setColour(col::dim);
  g.setFont(FontOptions(9.f, Font::bold).withKerningFactor(0.25f));
  g.drawText("GRANULAR DRUM SAMPLER", kCheek + 48, 63, 200, 12, Justification::left);
  g.drawText("16 PADS / 16 NOTES", kCheek + 48, 76, 200, 12, Justification::left);

  // header separator
  g.setGradientFill(ColourGradient(col::accent.withAlpha(0.7f), float(kCheek), 0.f, col::accent.withAlpha(0.f),
                                   float(w) * 0.7f, 0.f, false));
  g.fillRect(float(kCheek), float(kHeaderH + 2), float(w - 2 * kCheek), 1.f);

  // output meter
  const auto m = Rectangle<float>(float(w - kCheek - 14), 16.f, 6.f, 70.f);
  g.setColour(col::ledBg);
  g.fillRoundedRectangle(m.expanded(2.f), 3.f);
  const float lvl = jlimit(0.f, 1.f, (20.f * std::log10(std::max(meter, 1e-5f)) + 48.f) / 48.f);
  if (lvl > 0.f)
  {
    const auto bar = m.withTop(m.getBottom() - lvl * m.getHeight());
    g.setColour((meter > 0.89f ? Colours::white : col::accent).withAlpha(0.25f));
    g.fillRoundedRectangle(bar.expanded(2.f, 0.f), 3.f);
    g.setColour(meter > 0.89f ? Colours::white : col::accent);
    g.fillRoundedRectangle(bar, 2.f);
  }
}

// ===========================================================================

KryptEditor::KryptEditor(KryptProcessor& p) : AudioProcessorEditor(p), proc(p), ui{p, nullptr, nullptr}
{
  setLookAndFeel(&look);
  ui.show = [this](const String& a, const String& b) { showText(a, b); };
  ui.selectPad = [this](int pad) { selectPad(pad); };

  addAndMakeVisible(content);
  content.setBounds(0, 0, kW, kH);

  buildHeader();
  buildLeft();
  buildPads();
  buildPadEditor();
  buildValues();
  buildLfo("LFO 1", lfo1Dest, 1102);
  buildLfo("LFO 2", lfo2Dest, 1243);
  rebindPadEditor();

  content.addChildComponent(dialog);
  dialog.setBounds(0, 0, kW, kH);

  setResizable(true, true);
  setResizeLimits(int(kW * 0.55), int(kH * 0.55), int(kW * 1.6), int(kH * 1.6));
  if (auto* c = getConstrainer()) c->setFixedAspectRatio(double(kW) / double(kH));
  setSize(int(kW * 0.86), int(kH * 0.86));
  lastTouch = 0;
  display.setText(proc.getProgramName(proc.getCurrentProgram()).toUpperCase(), idleLine2());
  timerCallback();
  startTimerHz(30);
}

KryptEditor::~KryptEditor()
{
  stopTimer();
  setLookAndFeel(nullptr);
}

void KryptEditor::resized()
{
  const float s = float(getWidth()) / float(kW);
  content.setTransform(AffineTransform::scale(s));
}

TextButton* KryptEditor::button(Component& parent, const String& text, const String& tip, std::function<void()> onClick)
{
  auto* b = make<TextButton>(parent, text);
  b->setTooltip(tip);
  b->onClick = std::move(onClick);
  return b;
}

void KryptEditor::showText(const String& a, const String& b)
{
  display.setText(a, b);
  lastTouch = Time::getMillisecondCounter();
}

String KryptEditor::idleLine2() const
{
  const int pad = proc.selectedPad.load();
  String s = "PAD " + String(pad + 1) + " " + String(noteName(proc.padNote(pad))) + "  " + ui.padName(pad);
  if (proc.anyLoading()) s = "loading samples...";
  return s;
}

void KryptEditor::selectPad(int pad)
{
  pad = jlimit(0, kNumPads - 1, pad);
  if (pad == proc.selectedPad.load() && pad == shownPad) return;
  proc.selectedPad = pad;
  rebindPadEditor();
}

void KryptEditor::rebindPadEditor()
{
  const int pad = proc.selectedPad.load();
  shownPad = pad;
  for (auto& [k, f] : padKnobs) k->rebind(padParam(pad, f));
  for (auto& [c, f] : padChoices) c->rebind(padParam(pad, f));
  for (auto& [t, f] : padToggles) t->rebind(padParam(pad, f));
  if (padSec != nullptr) padSec->setTitle("PAD " + String(pad + 1) + "   " + String(noteName(proc.padNote(pad))));
  if (pads != nullptr) pads->repaint();
  if (wave != nullptr) wave->repaint();
  for (auto* v : values)
    if (v != nullptr) v->repaint();
}

// ===========================================================================
// Header: kits, screen, global sampler settings, reverb, output
// ===========================================================================

void KryptEditor::buildHeader()
{
  content.addAndMakeVisible(display);
  display.live = &proc.live();
  display.setBounds(kCheek + 200, 14, 236, 72);

  programBox.onChange = [this] {
    const int id = programBox.getSelectedId();
    if (id > 0 && id - 1 != proc.getCurrentProgram()) proc.loadProgram(id - 1);
  };
  prevBtn.onClick = [this] {
    if (const int n = proc.presets.size(); n > 0) proc.loadProgram((proc.getCurrentProgram() + n - 1) % n);
  };
  nextBtn.onClick = [this] {
    if (const int n = proc.presets.size(); n > 0) proc.loadProgram((proc.getCurrentProgram() + 1) % n);
  };
  initBtn.onClick = [this] { initSound(); };
  saveBtn.onClick = [this] { savePresetDialog(); };
  replaceBtn.onClick = [this] { replacePreset(); };
  delBtn.onClick = [this] { deletePresetDialog(); };
  for (Component* c : {static_cast<Component*>(&programBox), static_cast<Component*>(&prevBtn),
                       static_cast<Component*>(&nextBtn), static_cast<Component*>(&initBtn),
                       static_cast<Component*>(&saveBtn), static_cast<Component*>(&replaceBtn),
                       static_cast<Component*>(&delBtn)})
    content.addAndMakeVisible(*c);
  programBox.setBounds(466, 16, 282, 26);
  prevBtn.setBounds(466, 50, 30, 26);
  nextBtn.setBounds(499, 50, 30, 26);
  initBtn.setBounds(532, 50, 44, 26);
  saveBtn.setBounds(579, 50, 62, 26);
  replaceBtn.setBounds(644, 50, 66, 26);
  delBtn.setBounds(713, 50, 35, 26);
  programBox.setTooltip("Kits: factory kits (settings, the samples stay) and your kits (with their samples)");
  initBtn.setTooltip("Reset every setting (the samples stay)");
  saveBtn.setTooltip("Save the kit (16 samples, every setting) under a new name");
  replaceBtn.setTooltip("Overwrite the selected user kit (lit when it was modified)");
  delBtn.setTooltip("Move the selected user kit to the trash");
  refreshPresetList();

  auto* smp = make<Section>(content, "SAMPLER   GLOBAL");
  std::vector<Component*> si = {make<gui::Knob>(*smp, ui, tune, "TUNE"),
                                make<gui::Knob>(*smp, ui, pitchJitter, "P-JTR"),
                                make<gui::Knob>(*smp, ui, timeJitter, "T-JTR"),
                                make<gui::Knob>(*smp, ui, smooth, "SMOOTH"),
                                make<gui::Knob>(*smp, ui, velLevel, "VEL > LVL"),
                                make<Slot>(*smp, make<gui::Toggle>(*smp, ui, normalize, "NORMALIZE"), 40)};
  smp->layout = [si](Section& s) { grid(s.inner(), si, 6, 1); };
  smp->setBounds(756, 6, 392, 92);

  auto* rev = make<Section>(content, "REVERB");
  std::vector<Component*> ri = {make<gui::Knob>(*rev, ui, revMix, "MIX"), make<gui::Knob>(*rev, ui, revDamp, "DAMP")};
  rev->layout = [ri](Section& s) { grid(s.inner(), ri, 2, 1); };
  rev->setBounds(1152, 6, 124, 92);

  auto* out = make<Section>(content, "OUT");
  auto* vol = make<gui::Knob>(*out, ui, volume, "VOLUME");
  out->layout = [vol](Section& s) { vol->setBounds(s.inner()); };
  out->setBounds(1280, 6, 72, 92);
}

// ===========================================================================
// Left column: sample database
// ===========================================================================

void KryptEditor::buildLeft()
{
  auto* samples = make<Section>(content, "SAMPLES   DATABASE");
  browser = make<gui::SampleBrowser>(*samples, ui);
  samples->layout = [this](Section& s) { browser->setBounds(s.inner().reduced(4, 2)); };
  samples->setBounds(kLeftX, kRow1Y, kLeftW, kRow2Y + kRow2H - kRow1Y);
}

// ===========================================================================
// Row 1: pads + selected pad
// ===========================================================================

void KryptEditor::buildPads()
{
  auto* sec = make<Section>(content, "PADS   16 NOTES");
  pads = make<gui::PadGrid>(*sec, ui);
  auto* base = make<gui::Choice>(*sec, ui, baseNote, "PAD 1 NOTE");
  base->combo().setTooltip("MIDI note of pad 1; the 16 pads follow chromatically (C1 = 36, the drum rack range)");
  auto* off = make<gui::Choice>(*sec, ui, noteMode, "NOTE OFF");
  off->combo().setTooltip("One Shot: a hit plays out (decay). Gate: a note off fades the hit");
  auto* kit = button(*sec, "RND KIT", "16 random samples of the database on the 16 pads", [this] {
    proc.randomKit();
    showText("RANDOM KIT", "16 samples of the database");
  });
  sec->layout = [this, base, off, kit](Section& s) {
    auto r = s.inner();
    auto foot = r.removeFromBottom(38);
    pads->setBounds(r.reduced(1, 2));
    base->setBounds(foot.removeFromLeft(96).reduced(2, 0));
    off->setBounds(foot.removeFromLeft(100).reduced(2, 0));
    kit->setBounds(foot.withTrimmedTop(13).reduced(4, 0));
  };
  sec->setBounds(kRightX, kRow1Y, 316, kRow1H);
}

void KryptEditor::buildPadEditor()
{
  padSec = make<Section>(content, "PAD 1");
  auto& sec = *padSec;
  wave = make<gui::PadWave>(sec, ui);
  auto* zoom = button(sec, "ZOOM", "Zoom on the selection START .. END (double click on the waveform)",
                      [this] { wave->zoomToSelection(); });
  auto* fit = button(sec, "FIT", "The whole sample", [this] { wave->zoomToFit(); });
  auto* play = button(sec, "PLAY", "Play the pad (alt + click on the waveform)", [this] {
    proc.auditionPad(proc.selectedPad, 0.85f);
    proc.releasePad(proc.selectedPad);
  });
  auto* prev = button(sec, "<", "Previous sample of the database", [this] { proc.stepPadSample(proc.selectedPad, -1); });
  auto* next = button(sec, ">", "Next sample of the database", [this] { proc.stepPadSample(proc.selectedPad, 1); });
  auto* rnd = button(sec, "RND", "A random sample of the database", [this] { proc.randomPadSample(proc.selectedPad); });
  auto* clr = button(sec, "CLEAR", "Remove the sample of this pad", [this] { proc.clearPad(proc.selectedPad); });

  auto knob = [&](int field, const String& label, int dyn = -1) {
    auto* k = make<gui::Knob>(sec, ui, padParam(0, field), label, dyn);
    padKnobs.emplace_back(k, field);
    return k;
  };
  auto choice = [&](int field, const String& label, const String& tip) {
    auto* c = make<gui::Choice>(sec, ui, padParam(0, field), label);
    c->combo().setTooltip(tip);
    padChoices.emplace_back(c, field);
    return c;
  };
  auto toggle = [&](int field, const String& label, const String& text) {
    auto* t = make<gui::Toggle>(sec, ui, padParam(0, field), label, text);
    padToggles.emplace_back(t, field);
    return t;
  };
  // START / END read in seconds of the pad's sample
  auto inSeconds = [this](int field) {
    return [this, field]() -> String {
      const int pad = proc.selectedPad;
      const auto* s = proc.padSample(pad);
      if (s == nullptr) return {};
      const float v = proc.get(padParam(pad, field));
      if (field == pf_end && v >= 99.95f) return "END";
      const double t = double(v) / 100.0 * s->seconds();
      return String(t, t < 10.0 ? 3 : 2) + " s";
    };
  };
  auto* mode = choice(pf_mode, "MODE",
                      "Grain: granular player (speed and pitch apart). Slice: the sample is a loop stretched to the song "
                      "tempo, START picks the slice. Tape: classic sampler (speed and pitch together)");
  slicesChoice = choice(pf_slices, "SLICES", "Slice mode: number of slices of the loop (Krypt Quan)");
  barsChoice = choice(pf_bars, "LOOP", "Slice mode: length of the loop in the song (auto: the tempo lands in 85..170 BPM)");
  grainKnob = knob(pf_grain, "GRAIN", kDynGrain);
  auto* startK = knob(pf_start, "START", kDynStart);
  startK->textOverride = inSeconds(pf_start);
  auto* endK = knob(pf_end, "END");
  endK->textOverride = inSeconds(pf_end);
  std::vector<Component*> rowA = {make<Slot>(sec, mode),
                                  startK,
                                  endK,
                                  knob(pf_pitch, "PITCH", kDynPitch),
                                  knob(pf_speed, "SPEED", kDynSpeed),
                                  grainKnob,
                                  make<Slot>(sec, slicesChoice),
                                  make<Slot>(sec, barsChoice),
                                  make<Slot>(sec, toggle(pf_reverse, "REVERSE", "REV")),
                                  make<Slot>(sec, toggle(pf_mute, "MUTE", "M")),
                                  make<Slot>(sec, toggle(pf_solo, "SOLO", "S"))};
  auto* clipBox = make<Component>(sec);
  auto* copy = button(*clipBox, "COPY", "Copy the settings of this pad", [this] { copyPad(); });
  auto* paste = button(*clipBox, "PASTE", "Paste the copied settings into this pad", [this] { pastePad(false); });
  auto* all = button(*clipBox, "TO ALL", "Paste the copied settings into the 16 pads", [this] { pastePad(true); });
  std::vector<Component*> rowB = {knob(pf_level, "LEVEL"),
                                  knob(pf_pan, "PAN", kDynPan),
                                  knob(pf_decay, "DECAY"),
                                  knob(pf_cutoff, "CUTOFF", kDynCutoff),
                                  knob(pf_reso, "RESO"),
                                  knob(pf_fenv, "F.ENV"),
                                  knob(pf_fdecay, "F.DECAY"),
                                  knob(pf_size, "REV SIZE", kDynSize),
                                  knob(pf_send, "REV SEND", kDynSend),
                                  nullptr,
                                  clipBox};
  std::vector<TextButton*> top = {zoom, fit, play, prev, next, rnd, clr};
  sec.layout = [this, rowA, rowB, top, copy, paste, all, clipBox](Section& s) {
    auto r = s.inner();
    // buttons on the title line
    auto bt = Rectangle<int>(s.getWidth() - 8 - int(top.size()) * 50, 3, int(top.size()) * 50, 17);
    for (auto* b : top) b->setBounds(bt.removeFromLeft(50).reduced(2, 0));
    const int rowH = 68;
    wave->setBounds(r.removeFromTop(r.getHeight() - 2 * rowH - 4).reduced(2, 2));
    r.removeFromTop(4);
    grid(r.removeFromTop(rowH), rowA, 11, 1);
    grid(r, rowB, 11, 1);
    auto cb = clipBox->getLocalBounds().reduced(4, 2);
    const int h = cb.getHeight() / 3;
    copy->setBounds(cb.removeFromTop(h).reduced(0, 1));
    paste->setBounds(cb.removeFromTop(h).reduced(0, 1));
    all->setBounds(cb.reduced(0, 1));
  };
  sec.setBounds(614, kRow1Y, kRight - 614, kRow1H);
}

// ===========================================================================
// Row 2: Krypt value displays, LFOs
// ===========================================================================

void KryptEditor::buildValues()
{
  for (int g = 0; g < 2; ++g)
  {
    auto* sec = make<Section>(content, g == 0 ? "VALUES   SAMPLE  x 16 PADS" : "VALUES   EFFECT  x 16 PADS");
    values[g] = make<gui::ValuePanel>(*sec, ui, g);
    auto* v = values[g];
    sec->layout = [v](Section& s) { v->setBounds(s.inner().reduced(3, 2)); };
    sec->setBounds(kRightX + g * 404, kRow2Y, 400, kRow2H);
  }
}

void KryptEditor::buildLfo(const String& title, int base, int x)
{
  auto* sec = make<Section>(content, title);
  auto* dest = make<gui::Choice>(*sec, ui, base + kLfDest, "DEST");
  dest->combo().setTooltip("Dynamic parameter moved by the LFO (in every pad)");
  auto* len = make<gui::Choice>(*sec, ui, base + kLfLen, "LEN");
  len->combo().setTooltip("One cycle, locked to the song position (Krypt Len)");
  auto* shape = make<gui::Choice>(*sec, ui, base + kLfShape, "SHAPE");
  auto* phase = make<gui::Knob>(*sec, ui, base + kLfPhase, "PHS");
  auto* depth = make<gui::Knob>(*sec, ui, base + kLfDepth, "DEPTH");
  auto* spread = make<gui::Knob>(*sec, ui, base + kLfSpread, "SPRD");
  sec->layout = [dest, len, shape, phase, depth, spread](Section& s) {
    auto r = s.inner();
    dest->setBounds(r.removeFromTop(36).reduced(2, 0));
    r.removeFromTop(2);
    auto row = r.removeFromTop(36);
    len->setBounds(row.removeFromLeft(row.getWidth() / 2).reduced(2, 0));
    shape->setBounds(row.reduced(2, 0));
    r.removeFromTop(4);
    grid(r, {phase, depth, spread}, 3, 1);
  };
  sec->setBounds(x, kRow2Y, 137, kRow2H);
}

// ===========================================================================
// Pad clipboard
// ===========================================================================

void KryptEditor::copyPad()
{
  const int pad = proc.selectedPad;
  for (int f = 0; f < kNumPadFields; ++f) clip[size_t(f)] = proc.get(padParam(pad, f));
  hasClip = true;
  showText("PAD " + String(pad + 1) + " COPIED", "PASTE into another pad, or TO ALL");
}

void KryptEditor::pastePad(bool toAll)
{
  if (!hasClip) return;
  for (int pad = 0; pad < kNumPads; ++pad)
  {
    if (!toAll && pad != proc.selectedPad) continue;
    for (int f = 0; f < kNumPadFields; ++f)
      if (f != pf_mute && f != pf_solo) proc.set(padParam(pad, f), clip[size_t(f)]);
  }
  showText(toAll ? "PASTED TO ALL PADS" : "PASTED", toAll ? "16 pads" : "pad " + String(proc.selectedPad + 1));
}

// ===========================================================================
// Kits
// ===========================================================================

String KryptEditor::programLabel(int index) const
{
  return String(index / 128) + ":" + String(index % 128 + 1).paddedLeft('0', 3);
}

void KryptEditor::refreshPresetList()
{
  programBox.clear(dontSendNotification);
  const int n = proc.presets.size();
  bool userHeading = false;
  programBox.addSectionHeading("FACTORY KITS");
  for (int i = 0; i < n; ++i)
  {
    if (!proc.presets.isFactory(i) && !userHeading)
    {
      programBox.addSectionHeading("USER KITS");
      userHeading = true;
    }
    programBox.addItem(programLabel(i) + "  " + proc.presets.nameOf(i), i + 1);
  }
  programBox.setSelectedId(proc.getCurrentProgram() + 1, dontSendNotification);
  const bool user = !proc.presets.isFactory(proc.getCurrentProgram());
  delBtn.setEnabled(user);
  replaceBtn.setEnabled(user);
  shownPresetVersion = proc.presets.version();
  shownProgram = proc.getCurrentProgram();
}

void KryptEditor::savePresetDialog()
{
  const int cur = proc.getCurrentProgram();
  const String suggestion = proc.presets.isFactory(cur) ? proc.presets.nameOf(cur) + " 2" : proc.presets.nameOf(cur);
  dialog.showTextInput(
      "SAVE KIT AS", suggestion, "SAVE",
      [this](const String& name) -> String {
        if (name.isEmpty()) return "Type a name";
        return proc.presets.indexOf(name, true) >= 0 ? "A kit with this name exists: it will be replaced"
                                                     : "New kit (16 samples and every setting)";
      },
      [this](String name) {
        const int index = proc.savePreset(name);
        refreshPresetList();
        if (index >= 0) showText("SAVED " + programLabel(index), name.toUpperCase());
        else showText("SAVE FAILED", proc.presets.userFolder().getFullPathName());
      });
}

void KryptEditor::replacePreset()
{
  const int cur = proc.getCurrentProgram();
  if (proc.presets.isFactory(cur))
  {
    savePresetDialog();
    return;
  }
  const auto name = proc.presets.nameOf(cur);
  if (proc.replacePreset(cur)) showText("REPLACED " + programLabel(cur), name.toUpperCase());
  else showText("REPLACE FAILED", name.toUpperCase());
  refreshPresetList();
}

void KryptEditor::deletePresetDialog()
{
  const int cur = proc.getCurrentProgram();
  if (proc.presets.isFactory(cur)) return;
  const auto name = proc.presets.nameOf(cur);
  dialog.showConfirm("DELETE KIT", "Move \"" + name + "\" to the trash?", "DELETE", [this, cur, name] {
    if (proc.deletePreset(cur)) showText("DELETED", name.toUpperCase());
    refreshPresetList();
  });
}

void KryptEditor::initSound()
{
  auto doInit = [this] {
    proc.initSound();
    showText("INIT", "default settings - the samples stay");
  };
  if (proc.isPresetModified())
    dialog.showConfirm("INIT", "The kit has unsaved changes. Reset every setting?", "INIT", doInit);
  else
    doInit();
}

// ===========================================================================

void KryptEditor::refreshNow() { timerCallback(); }

void KryptEditor::timerCallback()
{
  if (proc.selectedPad.load() != shownPad) rebindPadEditor();
  const int pad = proc.selectedPad.load();
  const int mode = roundToInt(proc.get(padParam(pad, pf_mode)));
  if (grainKnob != nullptr) grainKnob->setDimmed(mode == kModeTape);
  if (slicesChoice != nullptr) slicesChoice->setAlpha(mode == kModeSlice ? 1.f : 0.35f);
  if (barsChoice != nullptr) barsChoice->setAlpha(mode == kModeSlice ? 1.f : 0.35f);
  if (padSec != nullptr) padSec->setTitle("PAD " + String(pad + 1) + "   " + String(noteName(proc.padNote(pad))));

  for (auto* k : knobs) k->update();
  if (browser != nullptr) browser->refresh();
  if (pads != nullptr) pads->refresh();
  if (wave != nullptr) wave->refresh();
  for (auto* v : values)
    if (v != nullptr) v->refresh();

  const int prog = proc.getCurrentProgram();
  if (proc.presets.version() != shownPresetVersion || prog != shownProgram)
  {
    const bool changed = prog != shownProgram && shownProgram >= 0;
    refreshPresetList();
    if (changed) showText("KIT " + programLabel(prog), proc.presets.nameOf(prog).toUpperCase());
  }
  const bool modified = proc.isPresetModified();
  if (modified != shownModified)
  {
    shownModified = modified;
    replaceBtn.setToggleState(modified && !proc.presets.isFactory(prog), dontSendNotification);
  }
  if (Time::getMillisecondCounter() - lastTouch > 2500)
    display.setText(proc.getProgramName(prog).toUpperCase() + (modified ? " *" : ""), idleLine2());
  display.repaint();

  const float m = proc.live().peak.load(std::memory_order_relaxed);
  if (std::abs(m - content.meter) > 1e-4f)
  {
    content.meter = m;
    content.repaint(kW - kCheek - 20, 10, 16, 82);
  }
}
