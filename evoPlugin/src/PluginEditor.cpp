#include "PluginEditor.h"

using namespace juce;
using namespace evo;
using evoui::Section;

namespace
{
constexpr int kCheek = 24;   // wood cheeks
constexpr int kHeaderH = 98;
constexpr int kTabsY = 102;
constexpr int kPageY = 132;
constexpr int kRowH = 228;
constexpr int kKeysY = kPageY + 3 * kRowH + 8;

// simple grid inside a section
void grid(Section& s, const std::vector<Component*>& items, int cols, int maxCellH = 100)
{
  const auto r = s.inner();
  const int rows = (int(items.size()) + cols - 1) / cols;
  const int cw = r.getWidth() / cols;
  const int ch = std::min(r.getHeight() / std::max(rows, 1), maxCellH);
  const int y0 = r.getY() + (r.getHeight() - ch * rows) / 2;
  for (size_t i = 0; i < items.size(); ++i)
    if (items[i] != nullptr)
      items[i]->setBounds(r.getX() + int(i % size_t(cols)) * cw, y0 + int(i / size_t(cols)) * ch, cw, ch);
}

void setGrid(Section* s, std::vector<Component*> items, int cols)
{
  s->layout = [items, cols](Section& sec) { grid(sec, items, cols); };
}

// sections of one row share the width according to their weight
void row(int y, int h, const std::vector<std::pair<Section*, float>>& secs)
{
  float total = 0.f;
  for (auto& [s, w] : secs) total += w;
  const float width = float(EvoEditor::kW - 2 * kCheek - 8);
  float x = float(kCheek + 4);
  for (auto& [s, w] : secs)
  {
    const float sw = width * w / total;
    s->setBounds(int(x), y, int(sw) - 4, h - 4);
    x += sw;
  }
}
} // namespace

// ===========================================================================

void EvoEditor::Panel::paint(Graphics& g)
{
  using namespace evoui;
  const int w = getWidth(), h = getHeight();
  g.fillAll(col::bg);
  // soft pink glow behind the header, violet in the far corner
  g.setGradientFill(ColourGradient(col::accent.withAlpha(0.10f), float(kCheek + 60), 20.f, col::accent.withAlpha(0.f),
                                   float(kCheek + 60), 360.f, true));
  g.fillRect(0, 0, w, 360);
  g.setGradientFill(ColourGradient(Colour(0xff6b3cff).withAlpha(0.06f), float(w), float(h), Colour(0x006b3cff),
                                   float(w) - 500.f, float(h) - 400.f, true));
  g.fillRect(0, 0, w, h);
  // dot grid
  g.setColour(Colours::white.withAlpha(0.035f));
  for (int y = 8; y < h; y += 16)
    for (int x = 8; x < w; x += 16) g.fillRect(x, y, 1, 1);

  // RNODE wordmark + product
  g.setColour(col::accent);
  g.setFont(FontOptions(11.f, Font::bold).withKerningFactor(0.45f));
  g.drawText("RNODE", kCheek + 16, 12, 140, 14, Justification::left);
  g.setColour(col::text);
  g.setFont(FontOptions(40.f, Font::bold).withKerningFactor(0.08f));
  g.drawText("EVO", kCheek + 12, 24, 150, 42, Justification::left);
  g.setColour(col::accent);
  g.fillRect(float(kCheek + 16), 68.f, 26.f, 2.f);
  g.setColour(col::dim);
  g.setFont(FontOptions(9.f, Font::bold).withKerningFactor(0.25f));
  g.drawText("HYBRID SYNTH", kCheek + 48, 63, 140, 12, Justification::left);

  // header separator
  g.setGradientFill(ColourGradient(col::accent.withAlpha(0.7f), float(kCheek), 0.f, col::accent.withAlpha(0.f),
                                   float(w) * 0.7f, 0.f, false));
  g.fillRect(float(kCheek), float(kHeaderH), float(w - 2 * kCheek), 1.f);
}

// ===========================================================================

EvoEditor::EvoEditor(EvoProcessor& p)
    : AudioProcessorEditor(p), proc(p), ui{p.apvts, p.live(), nullptr},
      keyboard(p.keyboardState, MidiKeyboardComponent::horizontalKeyboard)
{
  setLookAndFeel(&look);
  ui.show = [this](const String& a, const String& b) { showText(a, b); };

  addAndMakeVisible(content);
  content.setBounds(0, 0, kW, kH);
  content.addAndMakeVisible(synthPage);
  content.addChildComponent(modPage);
  synthPage.setBounds(0, kPageY, kW, 3 * kRowH);
  modPage.setBounds(0, kPageY, kW, 3 * kRowH);

  buildHeader();
  buildSynthPage();
  buildModPage();

  for (auto* t : {&tabSynth, &tabMod})
  {
    content.addAndMakeVisible(*t);
    t->setClickingTogglesState(false);
  }
  tabMod.setComponentID("tabMod");
  tabSynth.onClick = [this] { setPage(0); };
  tabMod.onClick = [this] { setPage(1); };
  tabSynth.setBounds(kCheek + 6, kTabsY, 120, 24);
  tabMod.setBounds(kCheek + 130, kTabsY, 170, 24);
  setPage(0);

  keyboard.setAvailableRange(24, 96);
  keyboard.setKeyWidth(float(kW - 2 * kCheek - 8) / 43.f); // 43 white keys from C1 to C7
  keyboard.setColour(MidiKeyboardComponent::whiteNoteColourId, Colour(0xff1a1a22));
  keyboard.setColour(MidiKeyboardComponent::blackNoteColourId, Colour(0xff08080b));
  keyboard.setColour(MidiKeyboardComponent::keySeparatorLineColourId, Colour(0xff2a2a36));
  keyboard.setColour(MidiKeyboardComponent::shadowColourId, Colours::transparentBlack);
  keyboard.setColour(MidiKeyboardComponent::textLabelColourId, evoui::col::dim);
  keyboard.setColour(MidiKeyboardComponent::keyDownOverlayColourId, evoui::col::accent);
  keyboard.setColour(MidiKeyboardComponent::mouseOverKeyOverlayColourId, evoui::col::accent.withAlpha(0.3f));
  content.addAndMakeVisible(keyboard);
  keyboard.setBounds(kCheek + 4, kKeysY, kW - 2 * kCheek - 8, kH - kKeysY - 6);

  content.addChildComponent(dialog);
  dialog.setBounds(0, 0, kW, kH);

  setResizable(true, true);
  setResizeLimits(int(kW * 0.6), int(kH * 0.6), int(kW * 1.6), int(kH * 1.6));
  if (auto* c = getConstrainer()) c->setFixedAspectRatio(double(kW) / double(kH));
  setSize(int(kW * 0.9), int(kH * 0.9));
  startTimerHz(30);
}

EvoEditor::~EvoEditor()
{
  stopTimer();
  setLookAndFeel(nullptr);
}

void EvoEditor::paint(Graphics& g) { g.fillAll(Colours::black); }

void EvoEditor::resized()
{
  const float s = float(getWidth()) / float(kW);
  content.setTransform(AffineTransform::scale(s));
}

void EvoEditor::setPage(int p)
{
  page = p;
  synthPage.setVisible(p == 0);
  modPage.setVisible(p == 1);
  tabSynth.setToggleState(p == 0, dontSendNotification);
  tabMod.setToggleState(p == 1, dontSendNotification);
}

void EvoEditor::showText(const String& a, const String& b)
{
  display.setText(a, b);
  lastTouch = Time::getMillisecondCounter();
}

String EvoEditor::idleLine2() const
{
  const int m = ui.get(voiceMode);
  const int active = ui.live.activeVoices.load();
  if (m == 0) return "MONO   " + String(active ? "playing" : "");
  return String(m == 1 ? "POLY " : "MPE  ") + String(active) + "/" + String(ui.get(voices)) + " VOICES";
}

void EvoEditor::refreshNow(int p)
{
  setPage(p);
  for (auto* s : polySections)
    if (s != nullptr) s->resized();
  for (auto* k : knobs) k->updateMod();
  if (routeList != nullptr) routeList->refresh();
  if (tuningPanel != nullptr) tuningPanel->refresh();
}

String EvoEditor::programLabel(int index) const
{
  // bank : program, both counted from 1 like in the hosts (bank 1 = CC0 0)
  return String(index / 128 + 1) + ":" + String(index % 128 + 1).paddedLeft('0', 3);
}

void EvoEditor::refreshPresetList()
{
  presetBox.clear(dontSendNotification);
  presetBox.setTextWhenNothingSelected("(no preset - SAVE to create one)");
  const int n = proc.presets.size();
  for (int i = 0; i < n; ++i)
  {
    if (n > 128 && i % 128 == 0) presetBox.addSectionHeading("BANK " + String(i / 128 + 1));
    presetBox.addItem(programLabel(i) + "  " + proc.presets.nameOf(i), i + 1);
  }
  if (n > 0) presetBox.setSelectedId(proc.currentPreset() + 1, dontSendNotification);
  delBtn.setEnabled(n > 0);
  replaceBtn.setEnabled(n > 0);
  prevBtn.setEnabled(n > 1);
  nextBtn.setEnabled(n > 1);
  shownPresetVersion = proc.presets.version();
  shownProgram = proc.currentPreset();
}

void EvoEditor::savePresetDialog()
{
  const int cur = proc.currentPreset();
  const String suggestion = proc.presets.size() > 0 ? proc.presets.nameOf(cur) : String("New preset");
  dialog.showTextInput(
      "SAVE PRESET AS", suggestion, "SAVE",
      [this](const String& name) -> String {
        if (name.isEmpty()) return "Type a name";
        return proc.presets.indexOf(name, true) >= 0 ? "A preset with this name exists: it will be replaced"
                                                     : "New preset";
      },
      [this](String name) {
        const int index = proc.savePreset(name);
        refreshPresetList();
        if (index >= 0) showText("SAVED " + programLabel(index), name.toUpperCase());
        else showText("SAVE FAILED", proc.presets.userFolder().getFullPathName());
      });
}

void EvoEditor::replacePreset()
{
  if (proc.presets.size() == 0)
  {
    savePresetDialog();
    return;
  }
  const int cur = proc.currentPreset();
  const auto name = proc.presets.nameOf(cur);
  if (proc.replacePreset(cur)) showText("REPLACED " + programLabel(cur), name.toUpperCase());
  else showText("REPLACE FAILED", name.toUpperCase());
  refreshPresetList();
}

void EvoEditor::initSound()
{
  auto doInit = [this] {
    proc.initSound();
    showText("INIT", "default sound - SAVE AS to keep it");
  };
  if (proc.presets.size() > 0 && proc.isPresetModified())
    dialog.showConfirm("INIT SOUND", "The current sound has unsaved changes. Reset everything to the default sound?",
                       "INIT", doInit);
  else
    doInit();
}

void EvoEditor::deletePresetDialog()
{
  if (proc.presets.size() == 0) return;
  const int cur = proc.currentPreset();
  const auto name = proc.presets.nameOf(cur);
  dialog.showConfirm("DELETE PRESET", "Move \"" + name + "\" to the trash?", "DELETE", [this, cur, name] {
    if (proc.deletePreset(cur)) showText("DELETED", name.toUpperCase());
    refreshPresetList();
  });
}

void EvoEditor::timerCallback()
{
  if (proc.presets.version() != shownPresetVersion || proc.currentPreset() != shownProgram)
  {
    refreshPresetList();
    if (proc.presets.size() > 0)
      showText("PROGRAM " + programLabel(shownProgram), proc.presets.nameOf(shownProgram).toUpperCase());
  }
  static const int models[2] = {o3Model, o4Model};
  for (int i = 0; i < 2; ++i)
  {
    const int m = ui.get(models[i]);
    if (m != shownModel[i])
    {
      if (shownModel[i] >= 0)
        showText("OSC" + String(i + 3) + " " + String(macroModelName(m)).toUpperCase(), macroModelHint(m));
      shownModel[i] = m;
      if (polySections[size_t(i)] != nullptr) polySections[size_t(i)]->resized();
    }
  }
  for (auto* k : knobs)
    if (k->isShowing()) k->updateMod();
  for (auto* gr : graphs)
    if (gr->isShowing()) gr->repaint();
  static const int lfoShapes[4] = {l1Shape, l2Shape, l3Shape, l4Shape};
  for (size_t i = 0; i < 4; ++i)
    for (auto* k : lfoMorphKnobs[i])
      if (k != nullptr) k->setAlpha(ui.get(lfoShapes[i]) == evo::Lfo::kMorphShape ? 1.f : 0.4f);
  display.repaint();
  if (routeList != nullptr && routeList->isShowing()) routeList->refresh();
  if (tuningPanel != nullptr && tuningPanel->isShowing()) tuningPanel->refresh();
  const bool modified = proc.presets.size() > 0 && proc.isPresetModified();
  if (modified != shownModified)
  {
    shownModified = modified;
    replaceBtn.setToggleState(modified, dontSendNotification);
  }
  if (Time::getMillisecondCounter() - lastTouch > 2500)
    display.setText(proc.presets.nameOf(proc.currentPreset()).toUpperCase() + (modified ? " *" : ""),
                    idleLine2());
}

// ===========================================================================
// Header: LED display, programs, voice / glide settings
// ===========================================================================

void EvoEditor::buildHeader()
{
  content.addAndMakeVisible(display);
  display.live = &ui.live;
  display.setBounds(kCheek + 170, 12, 250, 64);

  presetBox.onChange = [this] {
    const int id = presetBox.getSelectedId();
    if (id > 0 && id - 1 != proc.currentPreset()) proc.loadPreset(id - 1);
  };
  prevBtn.onClick = [this] {
    if (const int n = proc.presets.size(); n > 0) proc.loadPreset((proc.currentPreset() + n - 1) % n);
  };
  nextBtn.onClick = [this] {
    if (const int n = proc.presets.size(); n > 0) proc.loadPreset((proc.currentPreset() + 1) % n);
  };
  saveBtn.onClick = [this] { savePresetDialog(); };
  replaceBtn.onClick = [this] { replacePreset(); };
  initBtn.onClick = [this] { initSound(); };
  delBtn.onClick = [this] { deletePresetDialog(); };
  for (Component* c : {static_cast<Component*>(&presetBox), static_cast<Component*>(&prevBtn),
                       static_cast<Component*>(&nextBtn), static_cast<Component*>(&saveBtn),
                       static_cast<Component*>(&replaceBtn), static_cast<Component*>(&delBtn),
                       static_cast<Component*>(&initBtn)})
    content.addAndMakeVisible(*c);
  presetBox.setBounds(kCheek + 430, 18, 275, 24);
  prevBtn.setBounds(kCheek + 430, 48, 30, 24);
  nextBtn.setBounds(kCheek + 463, 48, 30, 24);
  initBtn.setBounds(kCheek + 496, 48, 42, 24);
  saveBtn.setBounds(kCheek + 541, 48, 60, 24);
  replaceBtn.setBounds(kCheek + 604, 48, 64, 24);
  delBtn.setBounds(kCheek + 671, 48, 34, 24);
  initBtn.setTooltip("Reset the sound to the default (Init) settings");
  saveBtn.setTooltip("Save the current sound under a new name");
  replaceBtn.setTooltip("Overwrite the selected preset with the current sound (lit when the sound was modified)");
  delBtn.setTooltip("Move the selected preset to the trash");
  refreshPresetList();

  // voice section: mode, voices, glide, key priority, bend ranges, CV noise, volume
  voiceSection = section(content, "VOICE / PLAY MODE");
  voiceSection->setBounds(kCheek + 712, 4, kW - 2 * kCheek - 716, kHeaderH - 6);
  auto* mode = make<evoui::EvoChoice>(*voiceSection, ui, voiceMode, "Mode");
  auto* nv = knob(*voiceSection, voices, "Voices");
  auto* gm = make<evoui::EvoChoice>(*voiceSection, ui, glideMode, "Glide Mode");
  auto* km = make<evoui::EvoChoice>(*voiceSection, ui, keyMode, "Keys");
  km->setTooltip("Mono / MPE with 1 voice: note priority (Low, High, Last), Retrig = every new note restarts "
                 "the envelopes, otherwise legato. Poly / MPE: the Retrig modes choke per key (striking a "
                 "ringing key takes its own voice again, like a drum)");
  auto* br = knob(*voiceSection, bendRange, "Bend");
  auto* mb = knob(*voiceSection, mpeBendRange, "MPE Bend");
  auto* cv = knob(*voiceSection, cvNoise, "CV Noise");
  auto* vol = knob(*voiceSection, voiceVol, "Volume");
  voiceSection->layout = [=](Section& s) {
    auto r = s.inner();
    auto choice = [&](Component* c, int w) { c->setBounds(r.removeFromLeft(w).reduced(3, 6)); };
    auto kn = [&](Component* c) { c->setBounds(r.removeFromLeft(54)); };
    choice(mode, 76);
    kn(nv);
    choice(gm, 104);
    choice(km, 94);
    kn(br);
    kn(mb);
    kn(cv);
    kn(vol);
  };
  voiceSection->resized();
}

// ===========================================================================
// SYNTH page: oscillators, filter / amp / envelopes, feedback, delay, FX.
// LFOs and modulation slots live on the MODULATION page.
// ===========================================================================

namespace
{
constexpr int kRow1H = 252, kRow2H = 220, kRow3H = 3 * kRowH - kRow1H - kRow2H;

// components side by side in r (nullptr = empty cell)
void across(Rectangle<int> r, const std::vector<Component*>& items, int pad = 0)
{
  const int w = r.getWidth() / std::max(1, int(items.size()));
  for (auto* c : items)
  {
    auto cell = r.removeFromLeft(w);
    if (c != nullptr) c->setBounds(cell.reduced(pad, 0));
  }
}
} // namespace

void EvoEditor::buildSynthPage()
{
  auto& P = synthPage;

  // --- row 1: two analog oscillators (simple waves) + two polymorphic ones --------
  static const int an[2][7] = {{o1Freq, o1Fine, o1Shape, o1Wave, o1Level, o1Glide, o1Pan},
                               {o2Freq, o2Fine, o2Shape, o2Wave, o2Level, o2Glide, o2Pan}};
  std::vector<std::pair<Section*, float>> r1;
  for (int i = 0; i < 2; ++i)
  {
    const auto* id = an[i];
    auto* s = section(P, "OSC " + String(i + 1) + "  ANALOG");
    auto* wave = make<evoui::EvoChoice>(*s, ui, id[3], "Wave");
    auto* sync = i == 0 ? make<evoui::EvoToggle>(*s, ui, sync21, "Sync 2>1") : nullptr;
    auto* fr = knob(*s, id[0], "Freq", {dO1Freq + i, dOAllFreq});
    auto* fi = knob(*s, id[1], "Fine");
    auto* gl = knob(*s, id[5], "Glide");
    auto* sh = knob(*s, id[2], "Shape/PW", {dO1PW + i, dOAllPW});
    auto* lv = knob(*s, id[4], "Level", {dO1Lvl + i, dOAllLvl});
    auto* pn = knob(*s, id[6], "Pan", {dO1Pan + i});
    const int waveId = id[3], shapeId = id[2];
    sh->textFn = [this, waveId, shapeId](int v) {
      const int w = ui.get(waveId);
      if (w == AnalogOsc::kEvolver) return String(valueToText(paramDefs()[size_t(shapeId)], v));
      const float x = float(v) / 102.f;
      if (w == AnalogOsc::kChipTri) return String(5 - std::min(3, int(x * 4.f))) + " bit";
      return String(roundToInt(x * 100.f)) + "%";
    };
    s->layout = [=](Section& sec) {
      auto r = sec.inner();
      auto top = r.removeFromTop(40);
      wave->setBounds(top.removeFromLeft(top.getWidth() * 58 / 100).reduced(3, 0));
      if (sync != nullptr) sync->setBounds(top.reduced(6, 0).withTrimmedTop(13));
      r.removeFromTop(4);
      const int h = r.getHeight() / 2;
      across(r.removeFromTop(h), {fr, fi, gl});
      across(r, {sh, lv, pn});
    };
    r1.push_back({s, 4.f});
  }

  static const int dg[2][12] = {
    {o3Freq, o3Fine, o3Shape, o3Level, o3Glide, o3Pan, o3Model, o3Harm, o3Timbre, o3Morph, o3Out, o3Trig},
    {o4Freq, o4Fine, o4Shape, o4Level, o4Glide, o4Pan, o4Model, o4Harm, o4Timbre, o4Morph, o4Out, o4Trig}};
  for (int i = 0; i < 2; ++i)
  {
    const auto* id = dg[i];
    const int n = i + 3;
    auto* s = section(P, "OSC " + String(n) + "  POLYMORPH  (EVOLVER / MUTABLE PLAITS)");
    auto* model = make<evoui::EvoChoice>(*s, ui, id[6], "Model");
    auto* out = make<evoui::EvoChoice>(*s, ui, id[10], "Output");
    auto* trig = make<evoui::EvoChoice>(*s, ui, id[11], "Trigger");
    auto* fr = knob(*s, id[0], "Freq", {dO3Freq + i, dOAllFreq});
    auto* fi = knob(*s, id[1], "Fine");
    auto* gl = knob(*s, id[4], "Glide");
    auto* lv = knob(*s, id[3], "Level", {dO3Lvl + i, dOAllLvl});
    auto* pn = knob(*s, id[5], "Pan", {dO3Pan + i});
    auto* wv = knob(*s, id[2], "Wave");
    auto* fm = knob(*s, i == 0 ? fm43 : fm34, i == 0 ? "FM 4>3" : "FM 3>4", {i == 0 ? dFM43 : dFM34});
    auto* rm = knob(*s, i == 0 ? rm43 : rm34, i == 0 ? "Ring 4>3" : "Ring 3>4", {i == 0 ? dRM43 : dRM34});
    auto* ha = knob(*s, id[7], "Harmonics", {i == 0 ? dO3Harm : dO4Harm});
    auto* ti = knob(*s, id[8], "Timbre", {i == 0 ? dO3Timbre : dO4Timbre});
    auto* mo = knob(*s, id[9], "Morph", {i == 0 ? dO3Morph : dO4Morph});
    out->setTooltip("Plaits OUT or AUX output (AUX = the variant of each model)");
    trig->setTooltip("Note: drums / string / modal / 6-op are struck by each note.  Free: continuously "
                     "excited (Plaits with nothing patched in TRIG)");
    const int modelId = id[6];
    s->layout = [=](Section& sec) {
      const bool plaits = ui.get(modelId) > 0;
      auto r = sec.inner();
      auto top = r.removeFromTop(40);
      model->setBounds(top.removeFromLeft(top.getWidth() / 2).reduced(3, 0));
      out->setBounds(top.removeFromLeft(top.getWidth() / 2).reduced(3, 0));
      trig->setBounds(top.reduced(3, 0));
      for (Component* c : {static_cast<Component*>(out), static_cast<Component*>(trig),
                           static_cast<Component*>(ha), static_cast<Component*>(ti), static_cast<Component*>(mo)})
        c->setVisible(plaits);
      wv->setVisible(!plaits);
      fm->setVisible(!plaits); // phase modulation only exists between Evolver waves
      r.removeFromTop(4);
      const int h = r.getHeight() / 2;
      across(r.removeFromTop(h), {fr, fi, gl, lv, pn});
      if (plaits) across(r, {ha, ti, mo, rm});
      else across(r, {wv, fm, rm});
    };
    polySections[size_t(i)] = s;
    r1.push_back({s, 5.f});
  }
  row(0, kRow1H, r1);

  // --- row 2: filter, VCA, envelopes ---------------------------------------------------
  auto* lp = section(P, "LOWPASS FILTER  ANALOG");
  setGrid(lp, {knob(*lp, lpfFreq, "Frequency", {dFilter}), knob(*lp, lpfRes, "Resonance", {dRes}),
               knob(*lp, lpfEnvAmt, "Env Amt", {dE1Amt, dEAllAmt}), knob(*lp, lpfKeyAmt, "Key Amt"),
               knob(*lp, lpfVel, "Velocity"), knob(*lp, lpfAudioMod, "Audio Mod"),
               knob(*lp, lpfSplit, "L/R Split", {dSplit}), make<evoui::EvoToggle>(*lp, ui, lpf4Pole, "4-Pole")},
          4);
  // envelope: its curve on top, then the knobs
  auto envLayout = [this](Section* s, evoui::EnvGraph* gr, std::vector<Component*> items, int cols) {
    graphs.push_back(gr);
    s->layout = [gr, items, cols](Section& sec) {
      auto r = sec.inner();
      gr->setBounds(r.removeFromTop(42).reduced(2, 0));
      r.removeFromTop(2);
      const int rows = (int(items.size()) + cols - 1) / cols;
      const int h = r.getHeight() / rows;
      for (int i = 0; i < rows; ++i)
      {
        std::vector<Component*> line(items.begin() + i * cols,
                                     items.begin() + std::min(int(items.size()), (i + 1) * cols));
        across(r.removeFromTop(h), line);
      }
    };
  };
  auto* fe = section(P, "FILTER ENV");
  envLayout(fe, make<evoui::EnvGraph>(*fe, ui, -1, lpfAttack, lpfDecay, lpfSustain, lpfRelease, 0),
            {knob(*fe, lpfAttack, "Attack", {dE1a, dEAlla}), knob(*fe, lpfDecay, "Decay", {dE1d, dEAlld}),
             knob(*fe, lpfSustain, "Sustain"), knob(*fe, lpfRelease, "Release", {dE1r, dEAllr})},
            2);
  auto* vca = section(P, "VCA  ANALOG");
  setGrid(vca, {knob(*vca, vcaLevel, "Level", {dVca}), knob(*vca, vcaEnvAmt, "Env Amt", {dE2Amt, dEAllAmt}),
                knob(*vca, vcaVel, "Velocity"), make<evoui::EvoChoice>(*vca, ui, outPan, "Output Pan"), nullptr,
                nullptr},
          3);
  auto* ae = section(P, "AMP ENV");
  envLayout(ae, make<evoui::EnvGraph>(*ae, ui, -1, vcaAttack, vcaDecay, vcaSustain, vcaRelease, 1),
            {knob(*ae, vcaAttack, "Attack", {dE2a, dEAlla}), knob(*ae, vcaDecay, "Decay", {dE2d, dEAlld}),
             knob(*ae, vcaSustain, "Sustain"), knob(*ae, vcaRelease, "Release", {dE2r, dEAllr})},
            2);
  auto* e3 = section(P, "ENVELOPE 3");
  envLayout(e3, make<evoui::EnvGraph>(*e3, ui, e3Delay, e3Attack, e3Decay, e3Sustain, e3Release, 2),
            {knob(*e3, e3Amt, "Amount", {dE3Amt, dEAllAmt}), make<evoui::EvoChoice>(*e3, ui, e3Dest, "Destination"),
             knob(*e3, e3Delay, "Delay"), knob(*e3, e3Vel, "Velocity"), knob(*e3, e3Attack, "Attack", {dE3a, dEAlla}),
             knob(*e3, e3Decay, "Decay", {dE3d, dEAlld}), knob(*e3, e3Sustain, "Sustain"),
             knob(*e3, e3Release, "Release", {dE3r, dEAllr})},
            4);
  row(kRow1H, kRow2H, {{lp, 4.f}, {fe, 2.f}, {vca, 3.f}, {ae, 2.f}, {e3, 4.f}});

  // --- row 3: misc, feedback, delay, digital trash, chorus, Haas ------------------------
  auto* mix = section(P, "MISC");
  {
    auto* nz = knob(*mix, noiseVol, "Noise", {dNoiseLvl});
    auto* sl = knob(*mix, oscSlop, "Osc Slop");
    auto* dr = knob(*mix, mixDrive, "Drive");
    dr->setTooltip("Mixer drive: pushes the oscillator mix into the saturating stage in front of the filters");
    auto* ec = make<evoui::EvoChoice>(*mix, ui, envShape, "Env Curve");
    auto* tu = make<evoui::EvoChoice>(*mix, ui, tuning, "Tuning");
    auto* os = make<evoui::EvoChoice>(*mix, ui, oversampling, "Oversampling");
    os->setTooltip("Analog engine oversampling (x the 44.1/48 kHz rate): 8x = most precise (most CPU), "
                  "4x = nearly the same for big poly patches, 1x = lightest");
    mix->layout = [=](Section& sec) {
      auto r = sec.inner();
      across(r.removeFromTop(r.getHeight() - 80), {nz, sl, dr});
      across(r.removeFromTop(40), {ec, tu}, 3);
      os->setBounds(r.reduced(3, 0));
    };
  }
  auto* fb = section(P, "FEEDBACK");
  {
    auto* f = knob(*fb, fbFreq, "Freq", {dFbFreq});
    auto* l = knob(*fb, fbLevel, "Level", {dFbAmt});
    auto* kt = knob(*fb, fbKey, "Key");
    kt->setTooltip("Key tracking: at 100 the feedback loop follows the played note and its per-note bend "
                   "(Freq 36 = in tune). Noise / Osc 3 / Osc 4 routed to Feedback Freq or Amount in a mod "
                   "slot modulate the loop at audio rate");
    auto* gr = make<evoui::EvoToggle>(*fb, ui, grunge, "Grunge");
    fb->layout = [=](Section& sec) {
      auto r = sec.inner();
      auto top = r.removeFromTop(96);
      across(top, {f, kt, l});
      gr->setBounds(r.removeFromTop(30).reduced(8, 0));
    };
  }
  auto* dl = section(P, "DELAY");
  setGrid(dl, {knob(*dl, dTime1, "Time 1", {dDt1, dDtAll}), knob(*dl, dLevel1, "Level 1", {dDa1, dDaAll}),
               knob(*dl, dTime2, "Time 2", {dDt2, dDtAll}), knob(*dl, dLevel2, "Level 2", {dDa2, dDaAll}),
               knob(*dl, dTime3, "Time 3", {dDt3, dDtAll}), knob(*dl, dLevel3, "Level 3", {dDa3, dDaAll}),
               knob(*dl, dFb1, "Fdbk 1", {dDFb1}), knob(*dl, dFb2, "Fdbk 2", {dDFb2})},
          4);
  auto* dig = section(P, "DIGITAL");
  setGrid(dig, {knob(*dig, distortion, "Dist", {dDist}), knob(*dig, hpfFreq, "HPF", {dHpf}),
                knob(*dig, outHack, "Hack"), nullptr},
          2);
  auto* ch = section(P, "JUNO CHORUS");
  {
    auto* m = make<evoui::EvoChoice>(*ch, ui, chorusMode, "Mode");
    auto* k = knob(*ch, chorusMix, "Mix", {dChorusMix});
    m->setTooltip("Juno-60 chorus: I (0.5 Hz), II (0.86 Hz), I+II (fast vibrato-like)");
    ch->layout = [=](Section& sec) {
      auto r = sec.inner();
      m->setBounds(r.removeFromTop(44).reduced(4, 2));
      k->setBounds(r.withSizeKeepingCentre(r.getWidth(), std::min(r.getHeight(), 100)));
    };
  }
  auto* hs = section(P, "HAAS");
  {
    auto* k = knob(*hs, haasTime, "Delay", {dHaas});
    auto* sd = make<evoui::EvoChoice>(*hs, ui, haasSide, "Side");
    k->setTooltip("Delays one channel by 0-30 ms: wide stereo image from a mono source");
    hs->layout = [=](Section& sec) {
      auto r = sec.inner();
      sd->setBounds(r.removeFromTop(44).reduced(4, 2));
      k->setBounds(r.withSizeKeepingCentre(r.getWidth(), std::min(r.getHeight(), 100)));
    };
  }
  row(kRow1H + kRow2H, kRow3H, {{mix, 2.3f}, {fb, 2.f}, {dl, 4.f}, {dig, 2.2f}, {ch, 1.8f}, {hs, 1.8f}});
}

// ===========================================================================
// MODULATION / MIDI page: the 4 mod slots, LFOs, MIDI controllers, tuning
// ===========================================================================

void EvoEditor::buildModPage()
{
  auto& P = modPage;
  const int x0 = kCheek + 4, W = kW - 2 * kCheek - 8;
  const int leftW = 620, rightX = x0 + leftW + 4, rightW = W - leftW - 4;
  const int rowA = 300, rowB = 208, rowC = 3 * kRowH - rowA - rowB;

  // the 4 mod slots
  auto* ms = section(P, "MODULATION SLOTS 1-4   SOURCE  >  AMOUNT  >  DESTINATION");
  static const int slot[4][3] = {{m1Src, m1Amt, m1Dest}, {m2Src, m2Amt, m2Dest},
                                 {m3Src, m3Amt, m3Dest}, {m4Src, m4Amt, m4Dest}};
  std::vector<std::array<Component*, 3>> rows;
  for (int i = 0; i < 4; ++i)
    rows.push_back({make<evoui::EvoChoice>(*ms, ui, slot[i][0], "Mod " + String(i + 1) + " Source"),
                    knob(*ms, slot[i][1], "Amount", {dM1Amt + i}),
                    make<evoui::EvoChoice>(*ms, ui, slot[i][2], "Mod " + String(i + 1) + " Destination")});
  ms->layout = [rows](Section& sec) {
    auto r = sec.inner();
    const int h = r.getHeight() / 4;
    for (auto& rw : rows)
    {
      auto line = r.removeFromTop(h);
      const int w = line.getWidth();
      rw[0]->setBounds(line.removeFromLeft(w * 40 / 100).reduced(6, std::max(0, (h - 40) / 2)));
      rw[1]->setBounds(line.removeFromLeft(w * 20 / 100));
      rw[2]->setBounds(line.reduced(6, std::max(0, (h - 40) / 2)));
    }
  };
  ms->setBounds(x0, 0, leftW, rowA - 4);

  // MIDI controller routings
  auto* mc = section(P, "MIDI CONTROLLERS   AMOUNT  >  DESTINATION");
  const std::array<std::tuple<int, int, const char*>, 6> ctl = {{{velAmt, velDest, "Velocity"},
                                                                 {mwAmt, mwDest, "Mod Wheel"},
                                                                 {prAmt, prDest, "Pressure"},
                                                                 {slAmt, slDest, "Slide"},
                                                                 {brAmt, brDest, "Breath"},
                                                                 {ftAmt, ftDest, "Foot"}}};
  std::vector<std::tuple<Component*, Component*, Component*>> crow;
  for (auto& [a, d, name] : ctl)
  {
    auto* l = make<Label>(*mc, String(), String(name).toUpperCase());
    l->setFont(evoui::uiFont(10.5f));
    l->setColour(Label::textColourId, evoui::col::text);
    crow.push_back({l, knob(*mc, a, ""), make<evoui::EvoChoice>(*mc, ui, d, "")});
  }
  mc->layout = [crow](Section& sec) {
    auto r = sec.inner();
    const int h = r.getHeight() / int(crow.size());
    for (auto& [l, k, c] : crow)
    {
      auto line = r.removeFromTop(h);
      l->setBounds(line.removeFromLeft(100));
      k->setBounds(line.removeFromLeft(80).reduced(0, 2));
      c->setBounds(line.reduced(8, (h - 24) / 2));
    }
  };
  mc->setBounds(rightX, 0, rightW, rowA - 4);

  // the 4 LFOs, complete (frequency, amount, shape, destination, key sync)
  static const int lf[4][5] = {{l1Freq, l1Amt, l1Shape, l1Dest, l1Sync},
                               {l2Freq, l2Amt, l2Shape, l2Dest, l2Sync},
                               {l3Freq, l3Amt, l3Shape, l3Dest, l3Sync},
                               {l4Freq, l4Amt, l4Shape, l4Dest, l4Sync}};
  static const int lfm[4][2] = {{l1Morph, l1Sym}, {l2Morph, l2Sym}, {l3Morph, l3Sym}, {l4Morph, l4Sym}};
  const int envW = 300, lfoW = (W - envW) / 4;
  for (int i = 0; i < 4; ++i)
  {
    auto* s = section(P, "LFO " + String(i + 1));
    auto* f = knob(*s, lf[i][0], "Freq", {dL1f + i, dLAllf});
    auto* a = knob(*s, lf[i][1], "Amount", {dL1a + i, dLAlla});
    auto* mo = knob(*s, lfm[i][0], "Morph", {dL1Morph + i, dLAllMorph});
    auto* sm = knob(*s, lfm[i][1], "Sym", {dL1Sym + i, dLAllSym});
    mo->setTooltip("Morph shape only: sine > triangle > square");
    sm->setTooltip("Morph shape only: rise/fall ratio (ramp > tri > saw, pulse width)");
    lfoMorphKnobs[size_t(i)] = {mo, sm};
    auto* sh = make<evoui::EvoChoice>(*s, ui, lf[i][2], "");
    auto* sy = make<evoui::EvoToggle>(*s, ui, lf[i][4], "Key Sync");
    auto* d = make<evoui::EvoChoice>(*s, ui, lf[i][3], "");
    auto* gr = make<evoui::LfoGraph>(*s, ui, lf[i][2], lf[i][1], lfm[i][0], lfm[i][1], i);
    graphs.push_back(gr);
    s->layout = [=](Section& sec) {
      auto r = sec.inner();
      gr->setBounds(r.removeFromTop(34).reduced(2, 0));
      across(r.removeFromTop(r.getHeight() - 62), {f, a, mo, sm});
      auto mid = r.removeFromTop(30);
      sh->setBounds(mid.removeFromLeft(mid.getWidth() / 2).reduced(3, 3));
      sy->setBounds(mid.reduced(3, 0));
      d->setBounds(r.removeFromTop(30).reduced(3, 3));
    };
    s->setBounds(x0 + i * lfoW, rowA, lfoW - 4, rowB - 4);
    s->resized();
  }
  auto* er = section(P, "ENV 3 ROUTING");
  {
    auto* k = knob(*er, e3Amt, "Amount", {dE3Amt, dEAllAmt});
    auto* d = make<evoui::EvoChoice>(*er, ui, e3Dest, "Destination");
    er->layout = [=](Section& sec) {
      auto r = sec.inner();
      k->setBounds(r.removeFromTop(r.getHeight() - 50));
      d->setBounds(r.reduced(6, 4));
    };
  }
  er->setBounds(x0 + 4 * lfoW, rowA, W - 4 * lfoW, rowB - 4);

  // microtuning
  auto* ts = section(P, "TUNING   JUST INTONATION / HISTORICAL / EDO / SCALA / MTS-ESP");
  tuningPanel = make<evoui::TuningPanel>(*ts, proc, ui);
  ts->layout = [this](Section& sec) { tuningPanel->setBounds(sec.inner()); };
  ts->setBounds(x0, rowA + rowB, leftW, rowC - 4);

  auto* al = section(P, "ACTIVE MODULATIONS");
  routeList = make<evoui::RouteList>(*al, ui);
  al->layout = [this](Section& sec) { routeList->setBounds(sec.inner()); };
  al->setBounds(rightX, rowA + rowB, rightW, rowC - 4);

  for (auto* s : {ms, mc, er, ts, al}) s->resized();
}
