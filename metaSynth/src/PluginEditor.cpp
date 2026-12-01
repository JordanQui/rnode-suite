#include "PluginEditor.h"

#include "dsp/Presets.h"

using namespace juce;
using namespace meta;
using metaui::Section;

namespace
{
constexpr int kCheek = 24;
constexpr int kHeaderH = 98;
constexpr int kRowY[3] = {104, 326, 548};
constexpr int kRowH = 220;
constexpr int kKeysY = 772;
constexpr int kTag = 30; // A / B letters column

// places n columns of items inside a section; an item may be null (empty column)
void columns(Section& s, const std::vector<Component*>& items)
{
  const auto r = s.inner();
  const float cw = float(r.getWidth()) / float(std::max<size_t>(items.size(), 1));
  for (size_t i = 0; i < items.size(); ++i)
    if (items[i] != nullptr)
      items[i]->setBounds(r.getX() + int(float(i) * cw), r.getY(), int(cw), r.getHeight());
}

// sections of a row share the width according to their number of columns
void row(int x, int y, int w, int h, const std::vector<std::pair<Section*, int>>& secs)
{
  int total = 0;
  for (auto& [s, c] : secs) total += c;
  float px = float(x);
  for (auto& [s, c] : secs)
  {
    const float sw = float(w) * float(c) / float(total);
    s->setBounds(int(px), y, int(sw) - 3, h - 3);
    px += sw;
  }
}
} // namespace

// ===========================================================================

void MetaEditor::Panel::paint(Graphics& g)
{
  using namespace metaui;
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
  g.drawText("META", kCheek + 12, 24, 170, 42, Justification::left);
  g.setColour(col::accent);
  g.fillRect(float(kCheek + 16), 68.f, 26.f, 2.f);
  g.setColour(col::dim);
  g.setFont(FontOptions(9.f, Font::bold).withKerningFactor(0.25f));
  g.drawText("DRAWN AUTOMATION", kCheek + 48, 63, 150, 12, Justification::left);

  // A / B tags
  for (int s = 0; s < 2; ++s)
  {
    const auto r = Rectangle<float>(float(kCheek + 4), float(kRowY[s] + 2), float(kTag - 6), float(kRowH - 7));
    g.setColour(col::face);
    g.fillRoundedRectangle(r, 6.f);
    g.setColour(col::line);
    g.drawRoundedRectangle(r, 6.f, 1.f);
    g.setColour(col::accent);
    g.fillRoundedRectangle(r.getCentreX() - 5.f, r.getY() + 10.f, 10.f, 2.f, 1.f);
    g.setColour(col::text);
    g.setFont(FontOptions(20.f, Font::bold));
    g.drawText(s == 0 ? "A" : "B", r, Justification::centred);
  }

  // header separator
  g.setGradientFill(ColourGradient(col::accent.withAlpha(0.7f), float(kCheek), 0.f, col::accent.withAlpha(0.f),
                                   float(w) * 0.7f, 0.f, false));
  g.fillRect(float(kCheek), float(kHeaderH + 2), float(w - 2 * kCheek), 1.f);

  // output meter
  const auto m = Rectangle<float>(float(w - kCheek - 20), 16.f, 6.f, 70.f);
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

MetaEditor::MetaEditor(MetaProcessor& p)
    : AudioProcessorEditor(p), proc(p), ui{p, nullptr, nullptr},
      keyboard(p.keyboardState, MidiKeyboardComponent::horizontalKeyboard), curveEditor(ui), tuningPopup(ui)
{
  setLookAndFeel(&look);
  ui.show = [this](const String& a, const String& b) { showText(a, b); };
  ui.openCurve = [this](int f) { openCurve(f); };

  addAndMakeVisible(content);
  content.setBounds(0, 0, kW, kH);

  buildHeader();
  buildSection(0, kRowY[0]);
  buildSection(1, kRowY[1]);
  buildBottomRow(kRowY[2]);

  keyboard.setAvailableRange(24, 96);
  keyboard.setOctaveForMiddleC(4); // C4 = 60, like the note names of the panel
  keyboard.setKeyWidth(float(kW - 2 * kCheek - 8) / 43.f);
  keyboard.setColour(MidiKeyboardComponent::whiteNoteColourId, Colour(0xff1a1a22));
  keyboard.setColour(MidiKeyboardComponent::blackNoteColourId, Colour(0xff08080b));
  keyboard.setColour(MidiKeyboardComponent::keySeparatorLineColourId, Colour(0xff2a2a36));
  keyboard.setColour(MidiKeyboardComponent::shadowColourId, Colours::transparentBlack);
  keyboard.setColour(MidiKeyboardComponent::textLabelColourId, metaui::col::dim);
  keyboard.setColour(MidiKeyboardComponent::keyDownOverlayColourId, metaui::col::accent);
  keyboard.setColour(MidiKeyboardComponent::mouseOverKeyOverlayColourId, metaui::col::accent.withAlpha(0.3f));
  content.addAndMakeVisible(keyboard);
  keyboard.setBounds(kCheek + 4, kKeysY, kW - 2 * kCheek - 8, kH - kKeysY - 6);

  content.addChildComponent(curveEditor);
  curveEditor.setBounds(0, 0, kW, kH);
  content.addChildComponent(tuningPopup);
  tuningPopup.setBounds(0, 0, kW, kH);
  content.addChildComponent(dialog);
  dialog.setBounds(0, 0, kW, kH);

  setResizable(true, true);
  setResizeLimits(int(kW * 0.55), int(kH * 0.55), int(kW * 1.6), int(kH * 1.6));
  if (auto* c = getConstrainer()) c->setFixedAspectRatio(double(kW) / double(kH));
  setSize(int(kW * 0.9), int(kH * 0.9));
  lastTouch = 0; // building the panel printed values: back to the idle text
  display.setText(proc.getProgramName(proc.getCurrentProgram()).toUpperCase(), idleLine2());
  startTimerHz(30);
}

MetaEditor::~MetaEditor()
{
  stopTimer();
  setLookAndFeel(nullptr);
}

void MetaEditor::resized()
{
  const float s = float(getWidth()) / float(kW);
  content.setTransform(AffineTransform::scale(s));
}

void MetaEditor::openCurve(int f)
{
  curveEditor.open(f);
  showText("CURVE", String(paramDefs()[size_t(f)].name).toUpperCase());
}

void MetaEditor::showText(const String& a, const String& b)
{
  display.setText(a, b);
  lastTouch = Time::getMillisecondCounter();
}

String MetaEditor::idleLine2() const
{
  int on = 0;
  for (int f = 0; f < kNumFaders; ++f)
    if (ui.curveMode(f) != kModeOff) ++on;
  return String(on) + (on == 1 ? " curve" : " curves") + " running";
}

// ===========================================================================
// Header
// ===========================================================================

void MetaEditor::buildHeader()
{
  content.addAndMakeVisible(display);
  display.live = &proc.live();
  display.setBounds(kCheek + 200, 12, 236, 72);

  // presets: factory programs first, then the user's .metapreset files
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
  programBox.setBounds(kCheek + 444, 16, 282, 26);
  prevBtn.setBounds(kCheek + 444, 50, 30, 26);
  nextBtn.setBounds(kCheek + 477, 50, 30, 26);
  initBtn.setBounds(kCheek + 510, 50, 44, 26);
  saveBtn.setBounds(kCheek + 557, 50, 62, 26);
  replaceBtn.setBounds(kCheek + 622, 50, 66, 26);
  delBtn.setBounds(kCheek + 691, 50, 35, 26);
  initBtn.setTooltip("Reset every fader and curve to the default sound");
  saveBtn.setTooltip("Save the current sound (faders + drawn curves) under a new name");
  replaceBtn.setTooltip("Overwrite the selected user preset with the current sound (lit when the sound was modified)");
  delBtn.setTooltip("Move the selected user preset to the trash");
  refreshPresetList();

  auto* analog = make<Section>(content, "ANALOG");
  auto* drift = make<metaui::Knob>(*analog, ui, meta::drift, "DRIFT");
  auto* cvn = make<metaui::Knob>(*analog, ui, cvNoise, "CV NOISE");
  auto* chr = make<metaui::Knob>(*analog, ui, meta::analog, "ANALOG");
  analog->layout = [drift, cvn, chr](Section& s) {
    auto r = s.inner();
    const int w = r.getWidth() / 3;
    drift->setBounds(r.removeFromLeft(w));
    cvn->setBounds(r.removeFromLeft(w));
    chr->setBounds(r);
  };
  analog->setBounds(kCheek + 734, 6, 130, 92);

  // microtuning, as in evoPlugin: quick choice here, Scala / details in a popup
  auto* tun = make<Section>(content, "TUNING");
  auto* sys = make<metaui::Choice>(*tun, ui, tuning, "SCALE");
  auto* root = make<metaui::Choice>(*tun, ui, tuningRoot, "ROOT");
  tun->addAndMakeVisible(tuningBtn);
  tuningBtn.setTooltip("Scala files (.scl / .kbm), MTS-ESP status and the tuning of each key");
  tuningBtn.onClick = [this] { tuningPopup.open(); };
  tun->layout = [this, sys, root](Section& s) {
    auto r = s.inner().reduced(2, 6);
    sys->setBounds(r.removeFromLeft(118));
    r.removeFromLeft(4);
    root->setBounds(r.removeFromLeft(56));
    r.removeFromLeft(6);
    tuningBtn.setBounds(r.withTrimmedTop(13).withSizeKeepingCentre(r.getWidth(), 22));
  };
  tun->setBounds(kCheek + 868, 6, 252, 92);

  auto* out = make<Section>(content, "OUTPUT");
  auto* ovs = make<metaui::Choice>(*out, ui, oversampling, "OVERSAMPLE");
  auto* vol = make<metaui::Knob>(*out, ui, volume, "VOLUME");
  ovs->setTooltip("Engine oversampling: 8x = maximum analog precision (most CPU), 4x = default, 1x = lightest");
  out->layout = [ovs, vol](Section& s) {
    auto r = s.inner();
    ovs->setBounds(r.removeFromLeft(74).reduced(2, 6));
    vol->setBounds(r);
  };
  out->setBounds(kCheek + 1124, 6, 156, 92);
}

// ===========================================================================
// Sections A and B
// ===========================================================================

void MetaEditor::buildSection(int s, int y)
{
  const int b = s * kSectionFaders;
  const int st = aFltType + s * kSectionSettings;
  auto fader = [&](Section& sec, int off, int toggle = -1) {
    return make<metaui::Fader>(sec, ui, b + off, String(shortName(b + off)), toggle);
  };
  enum { S1P, S2P, S3P, S1L, S2L, S3L, FM, TRIP, TRIL, PLSP, PLSW, PLSL, NOISE, DRIVE, CUT, RES, LVL, PAN };

  auto* sines = make<Section>(content, "SINES  3 > 2 > 1 FM");
  std::vector<Component*> sc = {fader(*sines, S1P, st + 2), fader(*sines, S2P, st + 3), fader(*sines, S3P, st + 4),
                                fader(*sines, S1L), fader(*sines, S2L), fader(*sines, S3L), fader(*sines, FM)};
  sines->layout = [sc](Section& sec) { columns(sec, sc); };

  auto* tri = make<Section>(content, "TRIANGLE");
  std::vector<Component*> tc = {fader(*tri, TRIP, st + 5), fader(*tri, TRIL)};
  tri->layout = [tc](Section& sec) { columns(sec, tc); };

  auto* pls = make<Section>(content, "PULSE");
  std::vector<Component*> pc = {fader(*pls, PLSP, st + 6), fader(*pls, PLSW), fader(*pls, PLSL)};
  pls->layout = [pc](Section& sec) { columns(sec, pc); };

  auto* noise = make<Section>(content, "NOISE");
  std::vector<Component*> nc = {fader(*noise, NOISE)};
  noise->layout = [nc](Section& sec) { columns(sec, nc); };

  auto* drive = make<Section>(content, "DRIVE");
  std::vector<Component*> dc = {fader(*drive, DRIVE)};
  drive->layout = [dc](Section& sec) { columns(sec, dc); };

  auto* filt = make<Section>(content, "FILTER");
  auto* type = make<metaui::Choice>(*filt, ui, st, "TYPE");
  auto* key = make<juce::ToggleButton>(*filt, "KEY");
  buttonAtts.push_back(std::make_unique<AudioProcessorValueTreeState::ButtonAttachment>(
      proc.apvts, paramDefs()[size_t(st + 1)].id, *key));
  key->setTooltip("Filter cutoff follows the keyboard (half tracking)");
  std::vector<Component*> fc = {fader(*filt, CUT), fader(*filt, RES), nullptr};
  filt->layout = [fc, type, key](Section& sec) {
    columns(sec, fc);
    const auto r = sec.inner();
    const int cw = r.getWidth() / 3;
    auto col3 = Rectangle<int>(r.getX() + 2 * cw, r.getY(), cw, r.getHeight()).reduced(3, 0);
    type->setBounds(col3.removeFromTop(40).withTrimmedTop(6));
    col3.removeFromTop(10);
    key->setBounds(col3.removeFromTop(20));
  };

  auto* outS = make<Section>(content, "OUT");
  std::vector<Component*> oc = {fader(*outS, LVL), fader(*outS, PAN)};
  outS->layout = [oc](Section& sec) { columns(sec, oc); };

  const int x = kCheek + 4 + kTag;
  row(x, y, kW - 2 * kCheek - 8 - kTag, kRowH,
      {{sines, 7}, {tri, 2}, {pls, 3}, {noise, 1}, {drive, 1}, {filt, 3}, {outS, 2}});
}

// ===========================================================================
// Mix / Resochord / Delay / Reverb / Play
// ===========================================================================

void MetaEditor::buildBottomRow(int y)
{
  auto group = [&](const String& title, std::vector<int> ids) {
    auto* sec = make<Section>(content, title);
    std::vector<Component*> items;
    for (int id : ids) items.push_back(make<metaui::Fader>(*sec, ui, id, String(shortName(id))));
    sec->layout = [items](Section& s) { columns(s, items); };
    return sec;
  };
  auto* mix = group("A / B", {abMix, ringMod});
  auto* dst = make<Section>(content, "DIST");
  auto* distF = make<metaui::Fader>(*dst, ui, distortion, String(shortName(distortion)));
  distF->setTooltip("The Evolver distortion, per voice after the VCA: drive up to +40 dB with its noise gate "
                    "(chops the tails into crackles, like the hardware)");
  dst->layout = [distF](Section& s) { columns(s, {distF}); };
  auto* reso = group("RESOCHORD", {resoChord, resoPitch, resoDecay, resoDamp, resoMix});
  auto* dly = group("DELAY", {dlyTime, dlyFb, dlyMix});
  auto* rev = group("REVERB", {revSize, revDamp, revMix});

  auto* play = make<Section>(content, "PLAY");
  auto* mode = make<metaui::Choice>(*play, ui, playMode, "MODE");
  std::vector<metaui::Knob*> k1 = {make<metaui::Knob>(*play, ui, voices, "VOICES"),
                                   make<metaui::Knob>(*play, ui, droneNote, "DRONE NOTE"),
                                   make<metaui::Knob>(*play, ui, glide, "GLIDE")};
  std::vector<metaui::Knob*> k2 = {make<metaui::Knob>(*play, ui, ampAttack, "ATTACK"),
                                   make<metaui::Knob>(*play, ui, ampRelease, "RELEASE"),
                                   make<metaui::Knob>(*play, ui, velSens, "VELOCITY"),
                                   make<metaui::Knob>(*play, ui, bendRange, "BEND")};
  play->layout = [mode, k1, k2](Section& s) {
    auto r = s.inner().reduced(2, 0);
    const int cw = r.getWidth() / 4;
    auto top = r.removeFromTop(r.getHeight() / 2);
    mode->setBounds(top.removeFromLeft(cw).reduced(4, 18));
    for (auto* k : k1) k->setBounds(top.removeFromLeft(cw).reduced(4, 2));
    for (auto* k : k2) k->setBounds(r.removeFromLeft(cw).reduced(4, 2));
  };

  row(kCheek + 4, y, kW - 2 * kCheek - 8, kRowH, {{mix, 2}, {dst, 1}, {reso, 5}, {dly, 3}, {rev, 3}, {play, 6}});
}

// ===========================================================================

// ===========================================================================
// Presets
// ===========================================================================

String MetaEditor::programLabel(int index) const
{
  // program number as seen by MIDI: bank / program 1-128
  return String(index / 128) + ":" + String(index % 128 + 1).paddedLeft('0', 3);
}

void MetaEditor::refreshPresetList()
{
  programBox.clear(dontSendNotification);
  const int n = proc.presets.size();
  bool userHeading = false;
  programBox.addSectionHeading("FACTORY");
  for (int i = 0; i < n; ++i)
  {
    if (!proc.presets.isFactory(i) && !userHeading)
    {
      programBox.addSectionHeading("USER");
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

void MetaEditor::savePresetDialog()
{
  const int cur = proc.getCurrentProgram();
  const String suggestion = proc.presets.isFactory(cur) ? proc.presets.nameOf(cur) + " 2" : proc.presets.nameOf(cur);
  dialog.showTextInput(
      "SAVE PRESET AS", suggestion, "SAVE",
      [this](const String& name) -> String {
        if (name.isEmpty()) return "Type a name";
        return proc.presets.indexOf(name, true) >= 0 ? "A preset with this name exists: it will be replaced"
                                                     : "New preset (faders + drawn curves)";
      },
      [this](String name) {
        const int index = proc.savePreset(name);
        refreshPresetList();
        if (index >= 0) showText("SAVED " + programLabel(index), name.toUpperCase());
        else showText("SAVE FAILED", proc.presets.userFolder().getFullPathName());
      });
}

void MetaEditor::replacePreset()
{
  const int cur = proc.getCurrentProgram();
  if (proc.presets.isFactory(cur))
  {
    savePresetDialog(); // factory programs are never overwritten
    return;
  }
  const auto name = proc.presets.nameOf(cur);
  if (proc.replacePreset(cur)) showText("REPLACED " + programLabel(cur), name.toUpperCase());
  else showText("REPLACE FAILED", name.toUpperCase());
  refreshPresetList();
}

void MetaEditor::deletePresetDialog()
{
  const int cur = proc.getCurrentProgram();
  if (proc.presets.isFactory(cur)) return;
  const auto name = proc.presets.nameOf(cur);
  dialog.showConfirm("DELETE PRESET", "Move \"" + name + "\" to the trash?", "DELETE", [this, cur, name] {
    if (proc.deletePreset(cur)) showText("DELETED", name.toUpperCase());
    refreshPresetList();
  });
}

void MetaEditor::initSound()
{
  auto doInit = [this] {
    proc.initSound();
    showText("INIT", "default sound - SAVE AS to keep it");
  };
  if (proc.isPresetModified())
    dialog.showConfirm("INIT SOUND", "The current sound has unsaved changes. Reset every fader and curve?", "INIT",
                       doInit);
  else
    doInit();
}

// ===========================================================================

void MetaEditor::refreshNow() { timerCallback(); }

void MetaEditor::timerCallback()
{
  for (auto* f : faders) f->update();
  for (auto* k : knobs) k->update();
  curveEditor.update();
  tuningPopup.update();

  const int prog = proc.getCurrentProgram();
  if (proc.presets.version() != shownPresetVersion || prog != shownProgram)
  {
    const bool changed = prog != shownProgram && shownProgram >= 0;
    refreshPresetList();
    if (changed) showText("PROGRAM " + programLabel(prog), proc.presets.nameOf(prog).toUpperCase());
  }
  const bool modified = proc.isPresetModified();
  if (modified != shownModified)
  {
    shownModified = modified;
    replaceBtn.setToggleState(modified && !proc.presets.isFactory(prog), dontSendNotification);
  }
  if (Time::getMillisecondCounter() - lastTouch > 2500)
    display.setText(proc.getProgramName(prog).toUpperCase() + (modified ? " *" : ""), idleLine2());
  display.repaint(); // oscilloscope

  const float m = proc.live().peak.load(std::memory_order_relaxed);
  if (std::abs(m - content.meter) > 1e-4f)
  {
    content.meter = m;
    content.repaint(kW - kCheek - 26, 10, 16, 82);
  }
}
