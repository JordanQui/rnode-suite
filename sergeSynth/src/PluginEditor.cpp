#include "PluginEditor.h"

using namespace juce;

// =============================================================== patch list
namespace
{
void fillJacks(ComboBox& b, bool output)
{
  const auto& pt = serge::ports();
  for (int m = 0; m < serge::kModules; ++m)
  {
    const auto& t = serge::typeDef(serge::rack()[size_t(m)].type);
    const auto& l = output ? t.out : t.in;
    if (l.empty()) continue;
    b.addSectionHeading(serge::rack()[size_t(m)].title);
    for (size_t i = 0; i < l.size(); ++i)
      b.addItem(String(serge::rack()[size_t(m)].title) + "  " + l[i].name, (output ? pt.firstOut[m] : pt.firstIn[m]) + int(i) + 1);
  }
}
} // namespace

PatchList::PatchList(SergeProcessor& p) : proc(p)
{
  addAndMakeVisible(view);
  view.setViewedComponent(&holder, false);
  view.setScrollBarsShown(true, false);
  view.getVerticalScrollBar().setColour(ScrollBar::thumbColourId, rnui::col::accent.withAlpha(.6f));
}
void PatchList::Row::resized()
{
  auto r = getLocalBounds().reduced(4, 2);
  del.setBounds(r.removeFromRight(80));
  r.removeFromRight(10);
  amount.setBounds(r.removeFromRight(380));
  r.removeFromRight(10);
  const int w = (r.getWidth() - 10) / 2;
  src.setBounds(r.removeFromLeft(w));
  r.removeFromLeft(10);
  dst.setBounds(r);
}
void PatchList::refresh()
{
  if (shown == proc.patchVersion()) return;
  for (auto& r : rows)
    if (r->amount.isMouseButtonDown() || r->src.isPopupActive() || r->dst.isPopupActive()) return;
  shown = proc.patchVersion();
  const auto patch = proc.getPatch();
  const size_t want = size_t(std::min(patch.n + 1, serge::kMaxCables));
  while (rows.size() > want) rows.pop_back();
  while (rows.size() < want)
  {
    auto r = std::make_unique<Row>();
    const int i = int(rows.size());
    fillJacks(r->src, true);
    fillJacks(r->dst, false);
    r->src.setTextWhenNothingSelected("+  output jack");
    r->dst.setTextWhenNothingSelected("input jack");
    r->amount.setSliderStyle(Slider::LinearBar);
    r->amount.setRange(-100.0, 100.0, 0.1);
    r->amount.setTextValueSuffix(" %");
    r->amount.setColour(Slider::trackColourId, rnui::col::accent.withAlpha(.35f));
    r->amount.setColour(Slider::textBoxTextColourId, rnui::col::text);
    r->amount.setColour(Slider::textBoxOutlineColourId, rnui::col::line);
    r->src.onChange = [this, i] { commit(i); };
    r->dst.onChange = [this, i] { commit(i); };
    r->amount.onValueChange = [this, i] { commit(i); };
    r->del.onClick = [this, i] {
      auto p = proc.getPatch();
      p.remove(i);
      MessageManager::callAsync([self = SafePointer<PatchList>(this), p] { if (self != nullptr) self->proc.setPatch(p); });
    };
    for (Component* c : {static_cast<Component*>(&r->src), static_cast<Component*>(&r->dst), static_cast<Component*>(&r->amount), static_cast<Component*>(&r->del)})
      r->addAndMakeVisible(*c);
    holder.addAndMakeVisible(*r);
    rows.push_back(std::move(r));
  }
  for (int i = 0; i < int(rows.size()); ++i)
  {
    auto& r = *rows[size_t(i)];
    const bool real = i < patch.n;
    r.src.setSelectedId(real ? patch.c[size_t(i)].src + 1 : 0, dontSendNotification);
    r.dst.setSelectedId(real ? patch.c[size_t(i)].dst + 1 : 0, dontSendNotification);
    r.amount.setValue(real ? 100.0 * patch.c[size_t(i)].amount : 100.0, dontSendNotification);
    r.amount.setVisible(real);
    r.del.setVisible(real);
  }
  resized();
  repaint();
}
void PatchList::commit(int i)
{
  auto& r = *rows[size_t(i)];
  const int s = r.src.getSelectedId() - 1, d = r.dst.getSelectedId() - 1;
  if (s < 0 || d < 0) return;                    // the new row is not complete yet
  auto p = proc.getPatch();
  const float a = float(r.amount.getValue() / 100.0);
  if (i < p.n)
  {
    if (const int other = p.find(s, d); other >= 0 && other != i) { shown = -1; return; }   // already a cable
    p.c[size_t(i)] = {int16_t(s), int16_t(d), a};
  }
  else p.add(s, d, 1.f);
  proc.setPatch(p);
}
void PatchList::resized()
{
  view.setBounds(getLocalBounds().reduced(12).withTrimmedTop(34));
  holder.setSize(view.getWidth() - 12, int(rows.size()) * 30);
  for (size_t i = 0; i < rows.size(); ++i) rows[i]->setBounds(0, int(i) * 30, holder.getWidth(), 30);
}
void PatchList::paint(Graphics& g)
{
  auto r = getLocalBounds().toFloat().reduced(.5f);
  g.setColour(rnui::col::face);
  g.fillRoundedRectangle(r, 6.f);
  g.setColour(rnui::col::line);
  g.drawRoundedRectangle(r, 6.f, 1.f);
  g.setColour(rnui::col::accent);
  g.fillRect(12.f, 16.f, 3.f, 10.f);
  g.setColour(rnui::col::text);
  g.setFont(rnui::font(13.f));
  g.drawText("CABLES  " + String(proc.getPatch().n) + " / " + String(serge::kMaxCables), 21, 11, 400, 20, Justification::centredLeft);
}

// =================================================================== editor
SergeEditor::SergeEditor(SergeProcessor& p)
    : AudioProcessorEditor(p), proc(p), rackView(p), list(p), scope(p), volumeControl(p.state, "volume", "VOLUME"),
      qualityControl(p.state, "quality", "QUALITY"), keyboard(p.keyboard, MidiKeyboardComponent::horizontalKeyboard)
{
  setLookAndFeel(&look);
  for (int i = 0; i < kPages; ++i)
  {
    content.addAndMakeVisible(tabs[i]);
    tabs[i].setComponentID("tab" + String(i));
    tabs[i].onClick = [this, i] { showPage(i); };
  }
  content.addAndMakeVisible(rackView);
  content.addAndMakeVisible(list);
  content.addAndMakeVisible(play);
  rackView.onHint = [this](const String& s) { hint = s; repaint(Rectangle<float>(200.f, float(kH - 22), 840.f, 18.f).transformedBy(content.getTransform()).getSmallestIntegerContainer()); };
  cableBtn.setTooltip("How the patch cords are drawn: full, soft (readable knobs) or hidden (hover a jack to see its cords)");
  cableBtn.onClick = [this] {
    cordView = (cordView + 1) % 3;
    rackView.setCableView(RackView::CableView(cordView));
    cableBtn.setButtonText(cordView == 0 ? "CORDS: FULL" : (cordView == 1 ? "CORDS: SOFT" : "CORDS: HIDDEN"));
  };
  unplugBtn.setTooltip("Remove every patch cord, keep the knobs");
  unplugBtn.onClick = [this] { proc.setPatch({}); };
  content.addAndMakeVisible(cableBtn);
  content.addAndMakeVisible(unplugBtn);

  keySection.setColumns(2);
  keySection.addControl(std::make_unique<rnui::Knob>(p.state, "bendRange", "BEND RANGE"));
  keySection.addControl(std::make_unique<rnui::Knob>(p.state, "keyOctave", "OCTAVE"));
  keySection.setHint("PITCH is 0 V at C2 (MIDI 48), 1 V per octave, last note priority. Both move the PITCH jack only.");
  unitSection.setColumns(1);
  unitSection.addControl(std::make_unique<rnui::Knob>(p.state, "unit", "UNIT"));
  unitSection.setHint("Serial number: draws every component inside its tolerance. 0 = nominal parts. Presets keep it.");
  play.addAndMakeVisible(keySection);
  play.addAndMakeVisible(unitSection);
  play.addAndMakeVisible(notes);

  // ---- header
  presetBox.onChange = [this] {
    const int id = presetBox.getSelectedId();
    if (id > 0 && id - 1 != proc.getCurrentProgram()) proc.loadPreset(id - 1);
  };
  prevBtn.onClick = [this] { if (const int n = proc.presets.size(); n > 0) proc.loadPreset((proc.getCurrentProgram() + n - 1) % n); };
  nextBtn.onClick = [this] { if (const int n = proc.presets.size(); n > 0) proc.loadPreset((proc.getCurrentProgram() + 1) % n); };
  initBtn.onClick = [this] { proc.loadProgram(PresetManager::defaults()); };
  saveBtn.onClick = [this] { savePresetDialog(); };
  replaceBtn.onClick = [this] { proc.replacePreset(proc.getCurrentProgram()); };
  delBtn.onClick = [this] { deletePresetDialog(); };
  initBtn.setTooltip("Reset the knobs and remove every cable");
  saveBtn.setTooltip("Save the current patch as a user preset");
  replaceBtn.setTooltip("Overwrite the selected user preset with the current patch");
  delBtn.setTooltip("Move the selected user preset to the trash");
  for (Component* c : {static_cast<Component*>(&presetBox), static_cast<Component*>(&prevBtn), static_cast<Component*>(&nextBtn),
                       static_cast<Component*>(&initBtn), static_cast<Component*>(&saveBtn), static_cast<Component*>(&replaceBtn),
                       static_cast<Component*>(&delBtn), static_cast<Component*>(&scope), static_cast<Component*>(&volumeControl),
                       static_cast<Component*>(&qualityControl)})
    content.addAndMakeVisible(*c);

  keyboard.setAvailableRange(24, 96);
  keyboard.setKeyWidth(float(kW - 60) / 43.f);
  keyboard.setColour(MidiKeyboardComponent::whiteNoteColourId, Colour(0xff1a1a22));
  keyboard.setColour(MidiKeyboardComponent::blackNoteColourId, Colour(0xff08080b));
  keyboard.setColour(MidiKeyboardComponent::keySeparatorLineColourId, rnui::col::line);
  keyboard.setColour(MidiKeyboardComponent::shadowColourId, Colours::transparentBlack);
  keyboard.setColour(MidiKeyboardComponent::textLabelColourId, rnui::col::dim);
  keyboard.setColour(MidiKeyboardComponent::keyDownOverlayColourId, rnui::col::accent);
  keyboard.setColour(MidiKeyboardComponent::mouseOverKeyOverlayColourId, rnui::col::accent.withAlpha(.3f));
  content.addAndMakeVisible(keyboard);

  // same behaviour as the other RNODE editors: free resize, fixed aspect ratio
  content.setBounds(0, 0, kW, kH);
  addAndMakeVisible(content);
  setResizable(true, true);
  setResizeLimits(int(kW * .55), int(kH * .55), int(kW * 1.6), int(kH * 1.6));
  if (auto* c = getConstrainer()) c->setFixedAspectRatio(double(kW) / double(kH));
  setSize(kW, kH);
  layout();
  refreshPresetList();
  rackView.refresh();
  showPage(0);
  startTimerHz(20);
}

SergeEditor::~SergeEditor() { setLookAndFeel(nullptr); }

void SergeEditor::showPage(int page)
{
  selected = page;
  rackView.setVisible(page == 0);
  list.setVisible(page == 1);
  play.setVisible(page == 2);
  for (int i = 0; i < kPages; ++i) tabs[i].setToggleState(i == page, dontSendNotification);
  if (page == 1) list.refresh();
  repaint();
}

void SergeEditor::refreshPresetList()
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
    presetBox.addItem(String(i + 1).paddedLeft('0', 3) + "  " + proc.presets.nameOf(i), i + 1);
  }
  if (n > 0) presetBox.setSelectedId(proc.getCurrentProgram() + 1, dontSendNotification);
  const bool user = !proc.presets.isFactory(proc.getCurrentProgram());
  delBtn.setEnabled(user);
  replaceBtn.setEnabled(user);
  shownPresetVersion = proc.presets.version();
  shownProgram = proc.getCurrentProgram();
}

void SergeEditor::savePresetDialog()
{
  const int cur = proc.getCurrentProgram();
  const String suggestion = proc.presets.isFactory(cur) ? proc.presets.nameOf(cur) + " 2" : proc.presets.nameOf(cur);
  alert = std::make_unique<AlertWindow>("SAVE PRESET", "Name of the user preset", MessageBoxIconType::NoIcon, this);
  alert->addTextEditor("name", suggestion);
  alert->addButton("SAVE", 1, KeyPress(KeyPress::returnKey));
  alert->addButton("CANCEL", 0, KeyPress(KeyPress::escapeKey));
  alert->enterModalState(true, ModalCallbackFunction::create([this](int r) {
    if (r == 1 && alert != nullptr)
    {
      const String name = alert->getTextEditorContents("name").trim();
      if (name.isNotEmpty() && proc.savePreset(name) >= 0) refreshPresetList();
    }
    alert.reset();
  }));
}

void SergeEditor::deletePresetDialog()
{
  const int cur = proc.getCurrentProgram();
  if (proc.presets.isFactory(cur)) return;
  alert = std::make_unique<AlertWindow>("DELETE PRESET", "Move \"" + proc.presets.nameOf(cur) + "\" to the trash?",
                                        MessageBoxIconType::NoIcon, this);
  alert->addButton("DELETE", 1, KeyPress(KeyPress::returnKey));
  alert->addButton("CANCEL", 0, KeyPress(KeyPress::escapeKey));
  alert->enterModalState(true, ModalCallbackFunction::create([this, cur](int r) {
    if (r == 1 && proc.deletePreset(cur)) refreshPresetList();
    alert.reset();
  }));
}

void SergeEditor::paint(Graphics& g)
{
  g.addTransform(content.getTransform());
  const int w = kW, h = kH;
  g.fillAll(rnui::col::bg);
  g.setGradientFill(ColourGradient(rnui::col::accent.withAlpha(.12f), 40.f, 0.f, rnui::col::accent.withAlpha(0.f), 600.f, 400.f, true));
  g.fillRect(0, 0, w, h);
  g.setColour(Colours::white.withAlpha(.035f));
  for (int y = 8; y < h; y += 16)
    for (int x = 8; x < w; x += 16) g.fillRect(x, y, 1, 1);
  g.setColour(rnui::col::accent);
  g.setFont(FontOptions(11.f, Font::bold).withKerningFactor(.45f));
  g.drawText("RNODE", 38, 13, 170, 16, Justification::centredLeft);
  g.setColour(rnui::col::text);
  g.setFont(FontOptions(40.f, Font::bold).withKerningFactor(.08f));
  g.drawText("SERGE", 35, 29, 270, 45, Justification::centredLeft);
  g.setColour(rnui::col::accent);
  g.fillRect(40, 78, 28, 2);
  g.setColour(rnui::col::dim);
  g.setFont(rnui::font(10.f));
  g.drawText("PATCHABLE CIRCUIT MODELS", 80, 72, 245, 15, Justification::centredLeft);
  g.setGradientFill(ColourGradient(rnui::col::accent.withAlpha(.7f), 24.f, 0.f, rnui::col::accent.withAlpha(0.f), float(w) * .75f, 0.f, false));
  g.fillRect(24, 98, w - 48, 1);
  g.setColour(rnui::col::dim);
  g.setFont(rnui::font(9.f));
  g.drawText("RNODE  /  SERGE", 38, h - 19, 160, 12, Justification::centredLeft);
  g.setColour(rnui::col::text);
  g.drawText(hint, 200, h - 20, 840, 14, Justification::centred);
  g.setColour(rnui::col::dim);
  const int note = proc.heldNote.load(std::memory_order_relaxed);
  g.drawText("DSP " + String(proc.cpuLoad.load(std::memory_order_relaxed) * 100.f, 1) + " %" +
                 (note >= 0 ? "   /   LAST NOTE " + MidiMessage::getMidiNoteName(note, true, true, 3) : String()),
             w - 330, h - 19, 290, 12, Justification::centredRight);
}

void SergeEditor::resized() { content.setTransform(AffineTransform::scale(float(getWidth()) / float(kW))); }

void SergeEditor::layout()
{
  const int w = kW, h = kH;
  scope.setBounds(350, 12, 260, 74);
  const int px = 640;
  presetBox.setBounds(px, 18, 340, 26);
  prevBtn.setBounds(px, 52, 36, 24);
  nextBtn.setBounds(px + 40, 52, 36, 24);
  initBtn.setBounds(px + 80, 52, 56, 24);
  saveBtn.setBounds(px + 140, 52, 64, 24);
  replaceBtn.setBounds(px + 208, 52, 82, 24);
  delBtn.setBounds(px + 294, 52, 46, 24);
  volumeControl.setBounds(px + 366, 8, 84, 82);
  qualityControl.setBounds(px + 476, 25, w - 28 - (px + 476), 50);
  const int tabW = 330;
  for (int i = 0; i < kPages; ++i) tabs[i].setBounds(28 + i * (tabW + 8), 105, tabW, 25);
  cableBtn.setBounds(w - 28 - 270, 105, 150, 25);
  unplugBtn.setBounds(w - 28 - 112, 105, 112, 25);
  const Rectangle<int> page(28, 137, w - 56, h - 137 - 102);
  rackView.setBounds(page);
  list.setBounds(page);
  play.setBounds(page);
  keySection.setBounds(0, 0, 400, 250);
  unitSection.setBounds(0, 258, 400, 250);
  notes.setBounds(408, 0, page.getWidth() - 408, page.getHeight());
  keyboard.setBounds(30, h - 96, w - 60, 72);
}

void SergeEditor::timerCallback()
{
  if (proc.presets.version() != shownPresetVersion || proc.getCurrentProgram() != shownProgram) refreshPresetList();
  const bool modified = proc.isPresetModified();
  if (modified != shownModified)
  {
    shownModified = modified;
    replaceBtn.setColour(TextButton::textColourOffId, modified && !proc.presets.isFactory(proc.getCurrentProgram())
                                                          ? rnui::col::accent : rnui::col::text);
    presetBox.setColour(ComboBox::textColourId, modified ? rnui::col::mod : rnui::col::text);
  }
  if (selected == 0) rackView.refresh();
  if (selected == 1) list.refresh();
  scope.repaint();
  repaint(Rectangle<float>(float(kW - 335), float(kH - 20), 300.f, 14.f).transformedBy(content.getTransform()).getSmallestIntegerContainer());
}

void SergeEditor::Notes::paint(Graphics& g)
{
  auto r = getLocalBounds().toFloat().reduced(.5f);
  g.setColour(rnui::col::face);
  g.fillRoundedRectangle(r, 6.f);
  g.setColour(rnui::col::line);
  g.drawRoundedRectangle(r, 6.f, 1.f);
  g.setColour(rnui::col::accent);
  g.fillRect(12.f, 16.f, 3.f, 10.f);
  g.setColour(rnui::col::text);
  g.setFont(rnui::font(13.f));
  g.drawText("PATCHING", 21, 11, 400, 20, Justification::centredLeft);
  static const char* lines[][2] = {
      {"JACKS", "Grey: AC coupled audio. Cyan: DC coupled, audio or control. Pink: pulses (0 / 5 V). Any output goes to any input. Outputs sit on a light plate."},
      {"CORDS", "An output feeds as many inputs as you like; several cords in one input are summed. The bead of a cord is an attenuverter, -100 to +100 %."},
      {"SLOPE", "END to TRIG: cycles, an oscillator up to about 2.8 kHz. A signal in IN: slew limiter, envelope follower. A pulse in TRIG: envelope; END is a delayed pulse. Higher voltage is slower."},
      {"VCFQ", "A pulse in TRIG strikes the filter: a drum. BAND to IN: sine oscillator. AGC IN is inside the resonance loop. RANGE SUB: 450 times lower, an LFO or a lag."},
      {"SMOOTH / STEPPED", "CYCLE to its own IN: triangle. A signal in IN and a pulse in SAMPLE: sample and hold, with a slew while the gate is open. COUPLER compares the two halves."},
      {"MULTIPLIERS", "SQUEEZE: VCA in LO, soft limiter in HI. ODD: six folding cells, the sound moves with VC. EVEN: 2nd, then 4th, then 8th harmonic; SQUARE for hard sub-bodies."},
      {"RESONANT EQ", "Knobs in the middle are nearly flat. To the right the band escapes the output feedback and rings, to the left it is cut. COMB UP / DN: half of the bands each."},
      {"COMPARATORS", "A NTO or a slope in + IN, another in - IN: pulse width, ring of pulses, clock dividers with the slopes. The output is sharp enough for SYNC and TRIG."},
      {"MIDI", "TOUCH: channel or poly pressure. WHEEL: CC 1. BREATH: CC 2. FOOT: CC 4. BEND: -5 to +5 V. The others 0 to 5 V. TRIG: 1.5 ms pulse per note."},
      {"FEEDBACK", "Loops run sample by sample at the internal rate; only the cord that closes the loop is one internal sample late. QUALITY sets this rate."}};
  auto a = getLocalBounds().reduced(20).withTrimmedTop(28);
  const int rh = a.getHeight() / int(std::size(lines));
  for (const auto& l : lines)
  {
    auto row = a.removeFromTop(rh);
    g.setColour(rnui::col::mod);
    g.setFont(rnui::font(11.f));
    g.drawText(l[0], row.removeFromLeft(150), Justification::topLeft);
    g.setColour(rnui::col::text.withAlpha(.85f));
    g.setFont(rnui::font(12.f, false));
    g.drawFittedText(l[1], row, Justification::topLeft, 3, 1.f);
  }
}

void SergeEditor::Scope::paint(Graphics& g)
{
  auto r = getLocalBounds().toFloat().reduced(1.f);
  g.setColour(Colour(0xff0c0c11));
  g.fillRoundedRectangle(r, 6.f);
  g.setColour(rnui::col::accent.withAlpha(.08f));
  for (float x = r.getX() + 12; x < r.getRight(); x += 12) g.drawVerticalLine(int(x), r.getY() + 2, r.getBottom() - 2);
  for (float y = r.getY() + 8; y < r.getBottom(); y += 12) g.drawHorizontalLine(int(y), r.getX() + 2, r.getRight() - 2);
  constexpr int N = SergeProcessor::kScopeSize, span = N / 2;
  float buf[N];
  const int pos = proc.scopePos.load(std::memory_order_relaxed);
  for (int i = 0; i < N; ++i) buf[i] = proc.scope[size_t((pos + i) & (N - 1))].load(std::memory_order_relaxed);
  int start = 0;
  for (int i = 1; i < N - span; ++i)
    if (buf[i - 1] <= 0.f && buf[i] > 0.f) { start = i; break; }
  float peak = 0;
  for (int i = 0; i < span; ++i) peak = std::max(peak, std::abs(buf[start + i]));
  const float gain = peak > 1e-4f ? std::min(.9f / peak, 30.f) : 1.f;
  auto area = r.reduced(5.f, 8.f);
  Path wave;
  for (int i = 0; i < span; ++i)
  {
    const float x = area.getX() + area.getWidth() * float(i) / float(span - 1);
    const float y = area.getCentreY() - buf[start + i] * gain * area.getHeight() * .5f;
    if (i == 0) wave.startNewSubPath(x, y);
    else wave.lineTo(x, y);
  }
  g.setColour(rnui::col::accent.withAlpha(.12f));
  g.strokePath(wave, PathStrokeType(5.f));
  g.setColour(rnui::col::accent.withAlpha(.75f));
  g.strokePath(wave, PathStrokeType(1.3f));
  g.setColour(rnui::col::text);
  g.setFont(rnui::font(10.f));
  g.drawText("LIVE OUTPUT", 10, 6, 130, 16, Justification::centredLeft);
  g.setColour(rnui::col::accent.withAlpha(.5f));
  g.drawRoundedRectangle(r, 6.f, 1.f);
}
