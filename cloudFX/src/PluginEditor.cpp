#include "PluginEditor.h"

using namespace juce;
using namespace cld;
using rnui::Section;

namespace
{
constexpr int kCheek = 24;
constexpr int kHeaderH = 98;
constexpr int kRow1Y = 104, kRow1H = 262;
constexpr int kRow2Y = kRow1Y + kRow1H, kRow2H = 228;

// sections of one row share the width according to their weight
void row(int y, int h, const std::vector<std::pair<Section*, float>>& secs)
{
  float total = 0.f;
  for (auto& [s, w] : secs) total += w;
  const float width = float(CloudEditor::kW - 2 * kCheek - 8);
  float x = float(kCheek + 4);
  for (auto& [s, w] : secs)
  {
    const float sw = width * w / total;
    s->setBounds(int(x), y, int(sw) - 4, h - 4);
    x += sw;
  }
}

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

// ===========================================================================

void CloudEditor::Panel::paint(Graphics& g)
{
  using namespace rnui;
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
  g.drawText("CLD-1", kCheek + 12, 24, 160, 42, Justification::left);
  g.setColour(col::accent);
  g.fillRect(float(kCheek + 16), 68.f, 26.f, 2.f);
  g.setColour(col::dim);
  g.setFont(FontOptions(9.f, Font::bold).withKerningFactor(0.25f));
  g.drawText("TEXTURE SYNTH", kCheek + 48, 63, 140, 12, Justification::left);
  g.setFont(FontOptions(8.f, Font::bold).withKerningFactor(0.2f));
  g.drawText("AFTER MI CLOUDS", kCheek + 48, 76, 140, 11, Justification::left);

  // header separator
  g.setGradientFill(ColourGradient(col::accent.withAlpha(0.7f), float(kCheek), 0.f, col::accent.withAlpha(0.f),
                                   float(w) * 0.7f, 0.f, false));
  g.fillRect(float(kCheek), float(kHeaderH), float(w - 2 * kCheek), 1.f);
}

// ===========================================================================

CloudEditor::CloudEditor(CloudProcessor& p) : AudioProcessorEditor(p), proc(p), ui{p.apvts, p.live(), nullptr}
{
  setLookAndFeel(&look);
  ui.show = [this](const String& a, const String& b) { showText(a, b); };

  addAndMakeVisible(content);
  content.setBounds(0, 0, kW, kH);

  buildHeader();
  buildPanel();

  content.addChildComponent(dialog);
  dialog.setBounds(0, 0, kW, kH);

  setResizable(true, true);
  setResizeLimits(int(kW * 0.6), int(kH * 0.6), int(kW * 1.6), int(kH * 1.6));
  if (auto* c = getConstrainer()) c->setFixedAspectRatio(double(kW) / double(kH));
  setSize(int(kW * 0.9), int(kH * 0.9));
  startTimerHz(30);
}

CloudEditor::~CloudEditor()
{
  stopTimer();
  setLookAndFeel(nullptr);
}

void CloudEditor::paint(Graphics& g) { g.fillAll(Colours::black); }

void CloudEditor::resized()
{
  const float s = float(getWidth()) / float(kW);
  content.setTransform(AffineTransform::scale(s));
}

void CloudEditor::showText(const String& a, const String& b)
{
  display.setText(a, b);
  lastTouch = Time::getMillisecondCounter();
}

String CloudEditor::idleLine2() const
{
  const auto& live = ui.live;
  String line = String(modeShortName(live.mode.load())) + "  " + String(qualityName(live.quality.load())).toUpperCase();
  if (live.frozen.load()) line << "  FROZEN";
  return line;
}

void CloudEditor::modeChanged(int m)
{
  for (auto& [id, k] : pots) k->setTooltip(String(potRole(m, id)));
  if (potSection != nullptr)
  {
    potSection->title = String(modeName(m)).toUpperCase() + "   -   POSITION / SIZE / PITCH / DENSITY / TEXTURE";
    potSection->repaint();
  }
  if (hint != nullptr) hint->setText(modeHint(m), dontSendNotification);
  shownMode = m;
}

void CloudEditor::refreshNow()
{
  modeChanged(ui.geti(cld::mode));
  for (auto* k : knobs) k->refresh();
  for (auto* f : faders) f->refresh();
  for (auto* r : radios) r->refresh();
  if (meters != nullptr) meters->tick();
  if (freezePad != nullptr) freezePad->tick(ui.geti(cld::freeze) != 0);
  if (bufferView != nullptr) bufferView->repaint();
  display.repaint();
}

String CloudEditor::programLabel(int index) const
{
  return String(index / 128) + ":" + String(index % 128 + 1).paddedLeft('0', 3);
}

void CloudEditor::refreshPresetList()
{
  presetBox.clear(dontSendNotification);
  const int n = proc.presets.size();
  bool userHeader = false;
  presetBox.addSectionHeading("FACTORY");
  for (int i = 0; i < n; ++i)
  {
    if (!proc.presets.isFactory(i) && !userHeader)
    {
      presetBox.addSectionHeading("USER");
      userHeader = true;
    }
    presetBox.addItem(programLabel(i) + "  " + proc.presets.nameOf(i), i + 1);
  }
  if (n > 0) presetBox.setSelectedId(proc.getCurrentProgram() + 1, dontSendNotification);
  const bool user = !proc.presets.isFactory(proc.getCurrentProgram());
  delBtn.setEnabled(user);
  replaceBtn.setEnabled(user);
  prevBtn.setEnabled(n > 1);
  nextBtn.setEnabled(n > 1);
  shownPresetVersion = proc.presets.version();
  shownProgram = proc.getCurrentProgram();
}

void CloudEditor::savePresetDialog()
{
  const int cur = proc.getCurrentProgram();
  const String suggestion = proc.presets.isFactory(cur) ? proc.presets.nameOf(cur) + " 2" : proc.presets.nameOf(cur);
  dialog.showTextInput(
      "SAVE PRESET AS", suggestion, "SAVE",
      [this](const String& name) -> String {
        if (name.isEmpty()) return "Type a name";
        return proc.presets.indexOf(name, true) >= 0 ? "A user preset with this name exists: it will be replaced"
                                                     : "New user preset";
      },
      [this](String name) {
        const int index = proc.savePreset(name);
        refreshPresetList();
        if (index >= 0) showText("SAVED " + programLabel(index), name.toUpperCase());
        else showText("SAVE FAILED", proc.presets.userFolder().getFullPathName());
      });
}

void CloudEditor::replacePreset()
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

void CloudEditor::initSound()
{
  auto doInit = [this] {
    proc.initSound();
    showText("INIT", "default settings - SAVE AS to keep them");
  };
  if (proc.isPresetModified())
    dialog.showConfirm("INIT", "The current settings have unsaved changes. Reset everything to the defaults?", "INIT",
                       doInit);
  else
    doInit();
}

void CloudEditor::deletePresetDialog()
{
  const int cur = proc.getCurrentProgram();
  if (proc.presets.isFactory(cur)) return;
  const auto name = proc.presets.nameOf(cur);
  dialog.showConfirm("DELETE PRESET", "Move \"" + name + "\" to the trash?", "DELETE", [this, cur, name] {
    if (proc.deletePreset(cur)) showText("DELETED", name.toUpperCase());
    refreshPresetList();
  });
}

void CloudEditor::timerCallback()
{
  if (proc.presets.version() != shownPresetVersion || proc.getCurrentProgram() != shownProgram)
  {
    refreshPresetList();
    showText("PROGRAM " + programLabel(shownProgram), proc.presets.nameOf(shownProgram).toUpperCase());
  }
  const int m = ui.geti(cld::mode);
  if (m != shownMode) modeChanged(m);
  for (auto* k : knobs)
    if (k->isShowing()) k->refresh();
  for (auto* f : faders)
    if (f->isShowing()) f->refresh();
  for (auto* r : radios) r->refresh();
  if (meters != nullptr) meters->tick();
  if (bufferView != nullptr) bufferView->repaint();
  if (freezePad != nullptr) freezePad->tick(ui.geti(cld::freeze) != 0);
  if (triggerPad != nullptr)
  {
    const int t = ui.live.triggers.load();
    if (t != shownTriggers)
    {
      shownTriggers = t;
      triggerPad->flash();
    }
    triggerPad->tick(false);
  }
  display.repaint();
  const bool modified = proc.isPresetModified();
  if (modified != shownModified)
  {
    shownModified = modified;
    replaceBtn.setToggleState(modified && !proc.presets.isFactory(proc.getCurrentProgram()), dontSendNotification);
  }
  if (Time::getMillisecondCounter() - lastTouch > 2500)
    display.setText(proc.getProgramName(proc.getCurrentProgram()).toUpperCase() + (modified ? " *" : ""), idleLine2());
}

// ===========================================================================
// Header: LED display, programs, quality
// ===========================================================================

void CloudEditor::buildHeader()
{
  content.addAndMakeVisible(display);
  display.live = &ui.live;
  display.setBounds(kCheek + 180, 12, 250, 64);

  presetBox.onChange = [this] {
    const int id = presetBox.getSelectedId();
    if (id > 0 && id - 1 != proc.getCurrentProgram()) proc.loadPreset(id - 1);
  };
  prevBtn.onClick = [this] {
    if (const int n = proc.presets.size(); n > 0) proc.loadPreset((proc.getCurrentProgram() + n - 1) % n);
  };
  nextBtn.onClick = [this] {
    if (const int n = proc.presets.size(); n > 0) proc.loadPreset((proc.getCurrentProgram() + 1) % n);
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
  const int px = kCheek + 440;
  presetBox.setBounds(px, 18, 275, 24);
  prevBtn.setBounds(px, 48, 30, 24);
  nextBtn.setBounds(px + 33, 48, 30, 24);
  initBtn.setBounds(px + 66, 48, 42, 24);
  saveBtn.setBounds(px + 111, 48, 60, 24);
  replaceBtn.setBounds(px + 174, 48, 64, 24);
  delBtn.setBounds(px + 241, 48, 34, 24);
  initBtn.setTooltip("Reset every setting to the defaults (Init)");
  saveBtn.setTooltip("Save the current settings as a user preset");
  replaceBtn.setTooltip("Overwrite the selected user preset with the current settings (lit when modified)");
  delBtn.setTooltip("Move the selected user preset to the trash");
  refreshPresetList();

  // QUALITY button of the module: buffer resolution and channels
  auto* qs = section(content, "QUALITY  -  BUFFER");
  const int qx = px + 286;
  qs->setBounds(qx, 4, kW - kCheek - 4 - qx, kHeaderH - 6);
  auto* q = make<rnui::RadioGroup>(*qs, ui, cld::quality,
                                   StringArray{"16 BIT  STEREO", "16 BIT  MONO", "8 BIT  STEREO", "8 BIT  MONO"}, 2);
  radios.push_back(q);
  q->tooltipFor = [](int i) {
    return String(qualityName(i)) + ": " + String(Engine::bufferSeconds(i), 2) +
           " s of buffer" + ((i & 2) ? ", mu-law 8 bit at 16 kHz (grittier, longer)" : ", 16 bit at 32 kHz") +
           ". Changing it empties the buffer, like on the module";
  };
  qs->layout = [q](Section& s) { q->setBounds(s.inner()); };
  qs->resized();
}

// ===========================================================================
// Row 1: mode, buffer + freeze / trigger, levels. Row 2: the five pots, the
// blend parameters.
// ===========================================================================

void CloudEditor::buildPanel()
{
  auto& P = content;

  auto* ms = section(P, "MODE");
  {
    auto* mg = make<rnui::RadioGroup>(*ms, ui, cld::mode,
                                      StringArray{"GRANULAR", "STRETCH", "LOOPING DELAY", "SPECTRAL"}, 1);
    radios.push_back(mg);
    mg->tooltipFor = [](int i) { return String(modeHint(i)); };
    auto* h = make<Label>(*ms);
    hint = h;
    h->setFont(FontOptions(11.5f));
    h->setColour(Label::textColourId, rnui::col::dim.brighter(0.4f));
    h->setJustificationType(Justification::topLeft);
    h->setMinimumHorizontalScale(0.9f);
    ms->layout = [mg, h](Section& s) {
      auto r = s.inner();
      mg->setBounds(r.removeFromTop(136));
      r.removeFromTop(8);
      h->setBounds(r);
    };
  }

  auto* bs = section(P, "BUFFER  -  FREEZE  /  TRIGGER");
  {
    auto* bv = make<rnui::BufferView>(*bs, ui);
    bufferView = bv;
    bv->setTooltip("The recording buffer, the most recent audio on the right. Cyan: what the current mode reads "
                   "(grains, window, delay tap or frozen loop). Drag to set POSITION, double click = default");
    auto* fz = make<rnui::Pad>(*bs, ui, "FREEZE", rnui::col::mod);
    freezePad = fz;
    fz->onPress = [this] { ui.set(cld::freeze, ui.geti(cld::freeze) ? 0.f : 1.f); };
    fz->setTooltip("FREEZE: stops recording, the buffer keeps playing (looping delay: captures the loop). Not "
                   "stored in presets. Automatable");
    auto* tg = make<rnui::Pad>(*bs, ui, "TRIGGER", rnui::col::accent);
    triggerPad = tg;
    tg->onPress = [this] { proc.padPressed(); };
    tg->onRelease = [this] { proc.padReleased(); };
    tg->setTooltip("TRIGGER input of the module (a MIDI note does the same): fires a grain (granular, best with "
                   "DENSITY at noon), restarts the window (stretch), sets the delay to the time between two "
                   "triggers (looping delay). Held = gate: glitches the spectral mode");
    bs->layout = [bv, fz, tg](Section& s) {
      auto r = s.inner();
      auto pads = r.removeFromRight(112);
      r.removeFromRight(6);
      bv->setBounds(r);
      const int ph = (pads.getHeight() - 6) / 2;
      fz->setBounds(pads.removeFromTop(ph));
      pads.removeFromTop(6);
      tg->setBounds(pads.removeFromTop(ph));
    };
  }

  auto* ls = section(P, "LEVELS");
  {
    auto* ig = fader(*ls, cld::inGain, "In Gain");
    auto* og = fader(*ls, cld::output, "Output");
    auto* mt = make<rnui::LevelMeters>(*ls, ui);
    meters = mt;
    ig->setTooltip("IN GAIN of the module: level into its 16-bit codec (0 dBFS = full scale, CLIP lights above). "
                   "The dry signal is not affected");
    og->setTooltip("Output level, after the dry / wet mix");
    ls->layout = [ig, og, mt](Section& s) {
      auto r = s.inner();
      mt->setBounds(r.removeFromRight(50).reduced(0, 4));
      r.removeFromRight(4);
      const int w = r.getWidth() / 2;
      ig->setBounds(r.removeFromLeft(w));
      og->setBounds(r);
    };
  }
  row(kRow1Y, kRow1H, {{ms, 2.2f}, {bs, 6.3f}, {ls, 2.0f}});

  // --- row 2 ------------------------------------------------------------------
  potSection = section(P, "POTS");
  {
    const int ids[5] = {cld::position, cld::size, cld::pitch, cld::density, cld::texture};
    static const char* names[5] = {"Position", "Size", "Pitch", "Density", "Texture"};
    std::vector<Component*> cells;
    for (int k = 0; k < 5; ++k)
    {
      auto* kn = knob(*potSection, ids[k], names[k]);
      pots.emplace_back(ids[k], kn);
      cells.push_back(kn);
    }
    potSection->layout = [cells](Section& s) {
      auto r = s.inner();
      across(r.withSizeKeepingCentre(r.getWidth(), std::min(r.getHeight(), 150)), cells, 4);
    };
  }

  auto* bl = section(P, "BLEND");
  {
    auto* dw = knob(*bl, cld::dryWet, "Dry/Wet");
    auto* sp = knob(*bl, cld::spread, "Spread");
    auto* fb = knob(*bl, cld::feedback, "Feedback");
    auto* rv = knob(*bl, cld::reverb, "Reverb");
    dw->setTooltip("Dry / wet, equal power like the module (unity at both ends). The dry signal stays at the host "
                   "rate, full band, delayed by the latency of the 32 kHz path");
    sp->setTooltip("Stereo spread: random pan of every grain (granular mode only, like the module)");
    fb->setTooltip("Feedback of the output into the buffer, high-passed and soft-limited. With FREEZE on it feeds "
                   "the reverb instead");
    rv->setTooltip("The module's reverb, after the effect (not fed back)");
    bl->layout = [dw, sp, fb, rv](Section& s) {
      auto r = s.inner();
      across(r.withSizeKeepingCentre(r.getWidth(), std::min(r.getHeight(), 150)), {dw, sp, fb, rv}, 4);
    };
  }
  row(kRow2Y, kRow2H, {{potSection, 6.0f}, {bl, 4.5f}});

  modeChanged(ui.geti(cld::mode));
  for (auto& c : owned)
    if (auto* s = dynamic_cast<Section*>(c.get())) s->resized();
}
