#include "PluginEditor.h"

using namespace juce;

// =========================================================== pin matrix
MatrixView::MatrixView(EmsProcessor& p, int rows, int cols, String t) : proc(p), nRows(rows), nCols(cols), title(std::move(t)) {}

String MatrixView::colLabel(int c) const
{
  return c < ems::kCols ? String::charToString(juce_wchar(ems::kColLetters[c])) : String(c + 1);
}
Rectangle<float> MatrixView::cell(int r, int c) const
{
  const float cw = (float(getWidth()) - labelW() - 6.f) / float(nCols);
  const float ch = (float(getHeight()) - headH() - kFootH) / float(nRows);
  return {labelW() + float(c) * cw, headH() + float(r) * ch, cw, ch};
}
bool MatrixView::hit(Point<float> p, int& r, int& c) const
{
  const float cw = (float(getWidth()) - labelW() - 6.f) / float(nCols);
  const float ch = (float(getHeight()) - headH() - kFootH) / float(nRows);
  c = int(std::floor((p.x - labelW()) / cw));
  r = int(std::floor((p.y - headH()) / ch));
  return p.x >= labelW() && p.y >= headH() && r >= 0 && r < nRows && c >= 0 && c < nCols;
}
void MatrixView::mouseDown(const MouseEvent& e)
{
  dragR = dragC = -1;
  dragged = false;
  int r, c;
  if (!hit(e.position, r, c)) return;
  const int v = proc.getPin(r, c);
  if (e.mods.isPopupMenu())
  {
    proc.setPin(r, c, v == ems::kPinNone ? ems::kPinWhite : ems::kPinNone);
    repaint();
    return;
  }
  if (v == ems::kPinKnob && e.mods.isAltDown())
  {
    proc.setPinAmount(r, c, ems::kPinAmtDefault);
    repaint();
    return;
  }
  dragR = r; dragC = c;
  dragStart = proc.getPinAmount(r, c);
}
void MatrixView::mouseDrag(const MouseEvent& e)
{
  if (dragR < 0 || proc.getPin(dragR, dragC) != ems::kPinKnob) return;
  if (!dragged && std::abs(e.getDistanceFromDragStartY()) < 3) return;
  dragged = true;
  const float sens = e.mods.isShiftDown() ? 600.f : 150.f;   // shift: fine
  proc.setPinAmount(dragR, dragC, dragStart - float(e.getDistanceFromDragStartY()) / sens);
  repaint();
}
void MatrixView::mouseUp(const MouseEvent& e)
{
  if (dragR >= 0 && !dragged && !e.mods.isPopupMenu())
  {
    const int v = proc.getPin(dragR, dragC);
    proc.setPin(dragR, dragC, v == ems::kPinNone || v == ems::kPinKnob ? ems::kPinWhite : v + 1);
    repaint();
  }
  dragR = dragC = -1;
}
void MatrixView::mouseMove(const MouseEvent& e)
{
  int r = -1, c = -1;
  if (!hit(e.position, r, c)) r = c = -1;
  if (r != hoverR || c != hoverC) { hoverR = r; hoverC = c; repaint(); }
}
void MatrixView::mouseExit(const MouseEvent&) { hoverR = hoverC = -1; repaint(); }

namespace
{
// colour of a module family (Params.h rowGroup / colGroup)
Colour groupColour(int g)
{
  switch (g)
  {
  case 1: return Colour(0xffc9b8ff);   // Synthi 100 complement (AKS circuits)
  case 2: return Colour(0xffffc46b);   // Synthi 100 function, no schematic
  case 3: return Colour(0xff8affb0);   // not EMS
  case 4: return rnui::col::mod;       // MIDI
  default: return rnui::col::dim;      // AKS
  }
}
} // namespace

void MatrixView::paint(Graphics& g)
{
  auto bounds = getLocalBounds().toFloat().reduced(.5f);
  g.setColour(rnui::col::face);
  g.fillRoundedRectangle(bounds, 6.f);
  g.setColour(rnui::col::line);
  g.drawRoundedRectangle(bounds, 6.f, 1.f);
  g.setColour(rnui::col::accent);
  g.fillRect(12.f, 14.f, 3.f, 10.f);
  g.setColour(rnui::col::text);
  g.setFont(rnui::font(13.f));
  g.drawText(title, 21, 9, 260, 20, Justification::centredLeft);
  if (nCols > ems::kCols)
  {
    // legend of the families
    static const char* names[5] = {"AKS", "SYNTHI 100 (AKS CIRCUITS)", "SYNTHI 100 FUNCTION", "NOT EMS", "MIDI"};
    float x = 290.f;
    g.setFont(rnui::font(8.5f));
    for (int k = 0; k < 5; ++k)
    {
      g.setColour(groupColour(k));
      g.fillEllipse(x, 16.f, 6.f, 6.f);
      const float w = GlyphArrangement::getStringWidth(rnui::font(8.5f), names[k]) + 22.f;
      g.drawText(names[k], int(x + 10), 12, int(w), 14, Justification::centredLeft);
      x += w + 6.f;
    }
  }
  const float fsz = nCols > ems::kCols ? 9.f : 11.f;
  for (int c = 0; c < nCols; ++c)
  {
    const auto r = cell(0, c);
    g.setColour(c == hoverC ? rnui::col::accent : (nCols > ems::kCols ? groupColour(ems::colGroup(c)) : rnui::col::text));
    g.setFont(rnui::font(fsz));
    g.drawText(colLabel(c), int(r.getX()), int(headH() - 18), int(r.getWidth()), 14, Justification::centred);
  }
  // module groups of the destinations
  struct Group { int c0, c1; const char* name; };
  static const Group groups[] = {{0, 1, "OUT"}, {2, 2, "ENV"}, {3, 4, "RING"}, {5, 5, "FLT"}, {6, 8, "OSC"},
                                 {9, 9, "DEC"}, {10, 10, "F"}, {11, 12, "LVL"},
                                 {13, 13, "FL2"}, {14, 14, "HP"}, {15, 16, "ENV"}, {17, 18, "RING2"}, {19, 20, "SLEW"},
                                 {21, 21, "CMB"}, {22, 22, "FLD"}, {23, 25, "OSC F"}, {26, 26, "F2"}, {27, 27, "HP"},
                                 {28, 28, "CMB"}, {29, 30, "DEC"}, {31, 35, "SHAPE"}, {36, 38, "RESP"}, {39, 39, "COL"},
                                 {40, 40, "FB"}, {41, 41, "GN"}, {42, 42, "RATE"}};
  g.setFont(rnui::font(nCols > ems::kCols ? 7.f : 8.f));
  for (const auto& gr : groups)
  {
    if (gr.c1 >= nCols) break;
    const auto a = cell(0, gr.c0), b = cell(0, gr.c1);
    g.setColour(rnui::col::dim);
    g.drawText(gr.name, int(a.getX()), int(headH() - 32), int(b.getRight() - a.getX()), 12, Justification::centred);
    g.setColour(rnui::col::line);
    g.fillRect(a.getX() + 2, headH() - 20.f, b.getRight() - a.getX() - 4, 1.f);
  }
  for (int r = 0; r < nRows; ++r)
  {
    const auto rr = cell(r, 0);
    const Colour rc = nCols > ems::kCols ? groupColour(ems::rowGroup(r)) : (r >= 13 ? rnui::col::mod : rnui::col::dim);
    g.setColour(r == hoverR ? rnui::col::accent : rc);
    g.setFont(rnui::font(nCols > ems::kCols ? 8.5f : 9.5f));
    g.drawText(String(r + 1) + "  " + String(ems::rowName(r)).toUpperCase(), 10, int(rr.getY()), int(labelW() - 14),
               int(rr.getHeight()), Justification::centredLeft);
    for (int c = 0; c < nCols; ++c)
    {
      const auto cr = cell(r, c);
      if (r == hoverR || c == hoverC)
      {
        g.setColour(rnui::col::accent.withAlpha(.06f));
        g.fillRect(cr);
      }
      const float d = std::min(cr.getWidth(), cr.getHeight()) * (nCols > ems::kCols ? .78f : .62f);
      const auto hole = cr.withSizeKeepingCentre(d, d);
      const int v = proc.getPin(r, c);
      if (v == ems::kPinNone)
      {
        g.setColour(Colour(0xff07070a));
        g.fillEllipse(hole.reduced(hole.getWidth() * .22f));
        g.setColour(rnui::col::line);
        g.drawEllipse(hole.reduced(hole.getWidth() * .22f), 1.f);
      }
      else if (v == ems::kPinKnob)
      {
        // knob pin: a small knob, arc from the top to the amount (+ accent, - cyan)
        const float a = proc.getPinAmount(r, c);
        const Colour kc = a >= 0.f ? rnui::col::accent : rnui::col::mod;
        g.setColour(Colour(0xff26262f));
        g.fillEllipse(hole);
        Path arc;
        const float rad = hole.getWidth() * .5f;
        arc.addCentredArc(hole.getCentreX(), hole.getCentreY(), rad, rad, 0.f, 0.f, a * MathConstants<float>::pi * .85f, true);
        g.setColour(kc);
        g.strokePath(arc, PathStrokeType(std::max(1.5f, rad * .3f)));
        const float ang = a * MathConstants<float>::pi * .85f;
        g.setColour(rnui::col::text);
        g.drawLine(hole.getCentreX(), hole.getCentreY(), hole.getCentreX() + std::sin(ang) * rad * .75f,
                   hole.getCentreY() - std::cos(ang) * rad * .75f, 1.2f);
      }
      else
      {
        const Colour pc = v == ems::kPinWhite ? Colour(0xffecebf3) : rnui::col::accent;
        g.setColour(pc.withAlpha(.22f));
        g.fillEllipse(hole.expanded(2.f));
        g.setGradientFill(ColourGradient(pc, hole.getCentreX(), hole.getY(), pc.darker(.6f), hole.getCentreX(),
                                         hole.getBottom(), false));
        g.fillEllipse(hole);
        g.setColour(Colours::black.withAlpha(.35f));
        g.fillEllipse(hole.withSizeKeepingCentre(hole.getWidth() * .3f, hole.getHeight() * .3f));
      }
    }
    if (r == 12 || (nCols > ems::kCols && r == 15))
    {
      g.setColour(rnui::col::line);
      g.fillRect(10.f, rr.getBottom() - .5f, float(getWidth()) - 20.f, 1.f);
    }
  }
  if (nCols > ems::kCols)
  {
    // AKS block boundary
    const auto a = cell(0, 0), b = cell(ems::kRows - 1, ems::kCols - 1);
    g.setColour(rnui::col::accent.withAlpha(.35f));
    g.drawRect(Rectangle<float>(a.getTopLeft(), b.getBottomRight()).expanded(1.f), 1.f);
  }
  // route under the mouse
  auto foot = getLocalBounds().removeFromBottom(int(kFootH)).reduced(12, 4);
  g.setFont(rnui::font(10.f, false));
  if (hoverR >= 0)
  {
    String s = String(ems::rowName(hoverR)).toUpperCase() + "  >  " + String(ems::colName(hoverC)).toUpperCase() + "   (" +
               String(hoverR + 1) + (hoverC < ems::kCols ? "" : "/") + colLabel(hoverC) + ")";
    if (proc.getPin(hoverR, hoverC) == ems::kPinKnob)
      s << "   AMOUNT " << String(proc.getPinAmount(hoverR, hoverC) * 100.f, 0) << " %";
    g.setColour(rnui::col::text);
    g.drawText(s, foot, Justification::centredLeft);
  }
  else
  {
    g.setColour(rnui::col::dim);
    g.drawText("RIGHT CLICK: ADD / REMOVE   CLICK: WHITE > RED > KNOB   DRAG A KNOB PIN: AMOUNT (SHIFT FINE, ALT-CLICK 50 %)",
               foot, Justification::centredLeft);
  }
}

// =============================================================== editor
EmsEditor::EmsEditor(EmsProcessor& p)
    : AudioProcessorEditor(p), proc(p), matrix(p, ems::kRows, ems::kCols, "PIN MATRIX"),
      bigMatrix(p, ems::kXRows, ems::kXCols, "MATRIX 100"), scope(p), volumeControl(p.state, "volume", "VOLUME"),
      qualityControl(p.state, "quality", "QUALITY"), keyboard(p.keyboard, MidiKeyboardComponent::horizontalKeyboard)
{
  setLookAndFeel(&look);
  for (int i = 0; i < kPages; ++i)
  {
    content.addAndMakeVisible(pageContent[i]);
    content.addAndMakeVisible(tabs[i]);
    tabs[i].setComponentID("tab" + String(i));
    tabs[i].onClick = [this, i] { showPage(i); };
  }
  // ---- panel: the AKS modules, in the order of the front panel
  auto& o1 = section(0, "OSCILLATOR 1", 4);
  knob(o1, "o1Freq", "FREQ"); knob(o1, "o1Shape", "SHAPE"); knob(o1, "o1Sine", "SINE"); knob(o1, "o1Saw", "RAMP");
  auto& o2 = section(0, "OSCILLATOR 2", 4);
  knob(o2, "o2Freq", "FREQ"); knob(o2, "o2Shape", "SHAPE"); knob(o2, "o2Sq", "SQUARE"); knob(o2, "o2Tri", "TRIANGLE");
  auto& o3 = section(0, "OSCILLATOR 3", 4);
  knob(o3, "o3Freq", "FREQ"); knob(o3, "o3Shape", "SHAPE"); knob(o3, "o3Sq", "SQUARE"); knob(o3, "o3Tri", "TRIANGLE");
  auto& nz = section(0, "NOISE", 2);
  knob(nz, "nzColour", "COLOUR"); knob(nz, "nzLevel", "LEVEL");
  auto& in = section(0, "INPUTS", 2);
  knob(in, "in1Level", "LEVEL 1"); knob(in, "in2Level", "LEVEL 2");
  auto& flt = section(0, "FILTER / OSCILLATOR", 3);
  knob(flt, "fFreq", "FREQ"); knob(flt, "fResp", "RESPONSE"); knob(flt, "fLevel", "LEVEL");
  auto& rm = section(0, "RING", 1);
  knob(rm, "rmLevel", "LEVEL");
  auto& env = section(0, "ENVELOPE SHAPER", 6);
  knob(env, "eAttack", "ATTACK"); knob(env, "eOn", "ON"); knob(env, "eDecay", "DECAY"); knob(env, "eOff", "OFF");
  knob(env, "eTrap", "TRAPEZOID"); knob(env, "eSignal", "SIGNAL");
  auto& out = section(0, "OUTPUT CHANNELS", 6);
  knob(out, "out1Level", "LEVEL 1"); knob(out, "out1Filter", "FILTER 1"); knob(out, "out1Pan", "PAN 1");
  knob(out, "out2Level", "LEVEL 2"); knob(out, "out2Filter", "FILTER 2"); knob(out, "out2Pan", "PAN 2");
  pageContent[0].addAndMakeVisible(matrix);

  // ---- Synthi 100 modules and extensions (docs/05)
  auto& o4 = section(1, "OSCILLATOR 4  (S100)", 4);
  knob(o4, "o4Freq", "FREQ"); knob(o4, "o4Shape", "SHAPE"); knob(o4, "o4Sine", "SINE"); knob(o4, "o4Saw", "RAMP");
  auto& o5 = section(1, "OSCILLATOR 5  (S100)", 4);
  knob(o5, "o5Freq", "FREQ"); knob(o5, "o5Shape", "SHAPE"); knob(o5, "o5Sq", "SQUARE"); knob(o5, "o5Tri", "TRIANGLE");
  auto& o6 = section(1, "OSCILLATOR 6  (S100)", 4);
  knob(o6, "o6Freq", "FREQ"); knob(o6, "o6Shape", "SHAPE"); knob(o6, "o6Sq", "SQUARE"); knob(o6, "o6Tri", "TRIANGLE");
  auto& n2 = section(1, "NOISE 2", 2);
  knob(n2, "n2Colour", "COLOUR"); knob(n2, "n2Level", "LEVEL");
  auto& f2 = section(1, "FILTER 2  (S100)", 3);
  knob(f2, "f2Freq", "FREQ"); knob(f2, "f2Resp", "RESPONSE"); knob(f2, "f2Level", "LEVEL");
  auto& hp = section(1, "HIGH PASS  (S100 FN)", 3);
  knob(hp, "hpFreq", "FREQ"); knob(hp, "hpResp", "RESPONSE"); knob(hp, "hpLevel", "LEVEL");
  auto& r2 = section(1, "RING 2", 1);
  knob(r2, "rm2Level", "LEVEL");
  auto& sl = section(1, "SLEW  (S100 FN)", 2);
  knob(sl, "sl1Rate", "TIME 1"); knob(sl, "sl2Rate", "TIME 2");
  auto& e2 = section(1, "ENVELOPE SHAPER 2  (S100)", 7);
  choice(e2, "env2Trig", "TRIGGER");
  knob(e2, "e2Attack", "ATTACK"); knob(e2, "e2On", "ON"); knob(e2, "e2Decay", "DECAY"); knob(e2, "e2Off", "OFF");
  knob(e2, "e2Trap", "TRAPEZOID"); knob(e2, "e2Signal", "SIGNAL");
  auto& e3 = section(1, "ENVELOPE SHAPER 3  (S100)", 7);
  choice(e3, "env3Trig", "TRIGGER");
  knob(e3, "e3Attack", "ATTACK"); knob(e3, "e3On", "ON"); knob(e3, "e3Decay", "DECAY"); knob(e3, "e3Off", "OFF");
  knob(e3, "e3Trap", "TRAPEZOID"); knob(e3, "e3Signal", "SIGNAL");
  auto& rn = section(1, "RANDOM  (NOT EMS)", 3);
  knob(rn, "rndRate", "RATE"); knob(rn, "rndGlide", "GLIDE"); knob(rn, "rndLevel", "LEVEL");
  auto& cb = section(1, "COMB RESONATOR  (NOT EMS)", 4);
  knob(cb, "cmbFreq", "FREQ"); knob(cb, "cmbFb", "FEEDBACK"); knob(cb, "cmbDamp", "DAMPING"); knob(cb, "cmbLevel", "LEVEL");
  auto& fd = section(1, "WAVE FOLDER  (NOT EMS)", 3);
  knob(fd, "fldFold", "GAIN"); knob(fd, "fldSym", "SYMMETRY"); knob(fd, "fldLevel", "LEVEL");
  auto& dr = section(1, "OUTPUT DRIVE  (NOT EMS)", 2);
  knob(dr, "fxDrive", "DRIVE"); knob(dr, "fxBias", "BIAS");
  pageContent[2].addAndMakeVisible(bigMatrix);

  // ---- expression / MIDI
  static const char* srcTitle[ems::kNumCtl] = {"MOD WHEEL", "AFTERTOUCH", "PITCH BEND", "VELOCITY"};
  for (int s = 0; s < ems::kNumCtl; ++s)
  {
    auto& sec = section(3, srcTitle[s], 4);
    for (int n = 0; n < ems::kCtlSlots; ++n)
    {
      const String base = String(ems::ctlPrefix(s)) + String(n + 1);
      choice(sec, (base + "Dest").toRawUTF8(), ("DESTINATION " + String(n + 1)).toRawUTF8());
      knob(sec, (base + "Amt").toRawUTF8(), ("AMOUNT " + String(n + 1)).toRawUTF8());
    }
    sec.setHint(s == 2 ? "Bend also moves row 14 KEY by the bend range. Amounts are in dial divisions, both ways."
                       : s == 3 ? "Sampled at each note-on. Amounts are in dial divisions."
                                : "Moves up to two panel dials. Amounts are in dial divisions; rows 15 / 16 carry it in the matrix.");
  }
  auto& play = section(3, "KEY / TRIGGER", 3);
  choice(play, "trigMode", "TRIGGER"); knob(play, "bendRange", "BEND RANGE"); knob(play, "keyOctave", "OCTAVE");
  play.setHint("Key Held: the key is the Attack button. One Shot: a 3 ms press per note (percussion). "
               "Row 14 KEY tunes the frequency columns one semitone per key (a knob pin scales it). Envelopes 2 and 3 have their own trigger.");
  auto& prof = section(3, "ANALOG PROFILE", 2);
  choice(prof, "profile", "PROFILE"); knob(prof, "seed", "SEED");
  prof.setHint("Factory: nominal parts. Vintage: parts drawn in their tolerances, aligned as in the service manual, "
               "aged electrolytics. Experimental: 3 x the tolerances, not aligned. The seed is this instrument; "
               "presets do not change it.");

  // ---- header
  presetBox.onChange = [this] {
    const int id = presetBox.getSelectedId();
    if (id > 0 && id - 1 != proc.getCurrentProgram()) proc.loadPreset(id - 1);
  };
  prevBtn.onClick = [this] { if (const int n = proc.presets.size(); n > 0) proc.loadPreset((proc.getCurrentProgram() + n - 1) % n); };
  nextBtn.onClick = [this] { if (const int n = proc.presets.size(); n > 0) proc.loadPreset((proc.getCurrentProgram() + 1) % n); };
  initBtn.onClick = [this] { proc.loadValues(PresetManager::defaults()); };
  saveBtn.onClick = [this] { savePresetDialog(); };
  replaceBtn.onClick = [this] { proc.replacePreset(proc.getCurrentProgram()); };
  delBtn.onClick = [this] { deletePresetDialog(); };
  initBtn.setTooltip("Reset the panel and the matrix (no pins)");
  saveBtn.setTooltip("Save the current sound as a user preset");
  replaceBtn.setTooltip("Overwrite the selected user preset with the current sound");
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
  refreshPresetList();
  showPage(0);
  startTimerHz(15);
}

EmsEditor::~EmsEditor() { setLookAndFeel(nullptr); }

rnui::Section& EmsEditor::section(int page, const String& title, int columns)
{
  auto s = std::make_unique<rnui::Section>(title);
  s->setColumns(columns);
  auto& ref = *s;
  pageContent[page].addAndMakeVisible(ref);
  sections[page].push_back(std::move(s));
  return ref;
}
void EmsEditor::knob(rnui::Section& s, const char* id, const char* label)
{ s.addControl(std::make_unique<rnui::Knob>(proc.state, id, label)); }
void EmsEditor::choice(rnui::Section& s, const char* id, const char* label)
{ s.addControl(std::make_unique<rnui::Choice>(proc.state, id, label)); }

void EmsEditor::showPage(int page)
{
  selected = page;
  for (int i = 0; i < kPages; ++i)
  {
    pageContent[i].setVisible(i == page);
    tabs[i].setToggleState(i == page, dontSendNotification);
  }
  layout();
  repaint();
}

void EmsEditor::refreshPresetList()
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

void EmsEditor::savePresetDialog()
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

void EmsEditor::deletePresetDialog()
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

void EmsEditor::paint(Graphics& g)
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
  g.drawText("SINTHI", 35, 29, 270, 45, Justification::centredLeft);
  g.setColour(rnui::col::accent);
  g.fillRect(40, 78, 28, 2);
  g.setColour(rnui::col::dim);
  g.setFont(rnui::font(10.f));
  g.drawText("AKS CIRCUIT MODEL  /  SYNTHI 100", 80, 72, 245, 15, Justification::centredLeft);
  g.setGradientFill(ColourGradient(rnui::col::accent.withAlpha(.7f), 24.f, 0.f, rnui::col::accent.withAlpha(0.f), float(w) * .75f, 0.f, false));
  g.fillRect(24, 98, w - 48, 1);
  g.setColour(rnui::col::dim);
  g.setFont(rnui::font(9.f));
  g.drawText("RNODE  /  SINTHI", 38, h - 19, 180, 12, Justification::centredLeft);
  const int note = proc.heldNote.load(std::memory_order_relaxed);
  g.drawText("DSP " + String(proc.cpuLoad.load(std::memory_order_relaxed) * 100.f, 1) + " %" +
                 (note >= 0 ? "   /   LAST NOTE " + MidiMessage::getMidiNoteName(note, true, true, 3) : String()),
             w - 330, h - 19, 290, 12, Justification::centredRight);
}

void EmsEditor::resized() { content.setTransform(AffineTransform::scale(float(getWidth()) / float(kW))); }

void EmsEditor::layout()
{
  const int w = kW, h = kH;
  // header
  scope.setBounds(330, 12, 230, 74);
  const int px = 580;
  presetBox.setBounds(px, 18, 300, 26);
  prevBtn.setBounds(px, 52, 32, 24);
  nextBtn.setBounds(px + 36, 52, 32, 24);
  initBtn.setBounds(px + 72, 52, 48, 24);
  saveBtn.setBounds(px + 124, 52, 56, 24);
  replaceBtn.setBounds(px + 184, 52, 72, 24);
  delBtn.setBounds(px + 260, 52, 40, 24);
  volumeControl.setBounds(px + 316, 8, 84, 82);
  qualityControl.setBounds(px + 412, 25, w - 28 - (px + 412), 50);
  const int tabGap = 8, tabW = (w - 56 - (kPages - 1) * tabGap) / kPages;
  for (int i = 0; i < kPages; ++i) tabs[i].setBounds(28 + i * (tabW + tabGap), 105, tabW, 27);
  const Rectangle<int> page(28, 140, w - 56, h - 140 - 104);
  for (auto& pc : pageContent) pc.setBounds(page);
  const int pw = page.getWidth(), ph = page.getHeight();
  {
    auto& s = sections[0];
    const int mw = 470;                       // matrix width
    const int lw = pw - mw - 8, gap = 8;
    const int rh = (ph - 2 * gap) / 3;
    const int ow = (lw - 2 * gap) / 3;
    for (int i = 0; i < 3; ++i) s[size_t(i)]->setBounds(i * (ow + gap), 0, ow, rh);
    // noise 2, inputs 2, filter 3, ring 1 knob widths
    const int units = 8, uw = (lw - 3 * gap) / units;
    int x = 0;
    const int span[4] = {2, 2, 3, 1};
    for (int i = 0; i < 4; ++i)
    {
      const int ww = i == 3 ? lw - x : span[i] * uw;
      s[size_t(3 + i)]->setBounds(x, rh + gap, ww, rh);
      x += ww + gap;
    }
    const int hw = (lw - gap) / 2;
    s[7]->setBounds(0, 2 * (rh + gap), hw, rh);
    s[8]->setBounds(hw + gap, 2 * (rh + gap), lw - hw - gap, rh);
    matrix.setBounds(lw + gap, 0, mw, ph);
  }
  {
    // modules: four rows, section widths in proportion to their knob counts
    auto& s = sections[1];
    const int gap = 8, rh = (ph - 3 * gap) / 4;
    static const int rowOf[4][5] = {{0, 1, 2, -1, -1}, {3, 4, 5, 6, 7}, {8, 9, -1, -1, -1}, {10, 11, 12, 13, -1}};
    static const int units[14] = {4, 4, 4, 2, 3, 3, 1, 2, 7, 7, 3, 4, 3, 2};
    for (int row = 0; row < 4; ++row)
    {
      int n = 0, u = 0;
      for (int k = 0; k < 5 && rowOf[row][k] >= 0; ++k, ++n) u += units[rowOf[row][k]];
      const double uw = double(pw - (n - 1) * gap) / u;
      int x = 0;
      for (int k = 0; k < n; ++k)
      {
        const int i = rowOf[row][k];
        const int ww = k == n - 1 ? pw - x : int(std::lround(units[i] * uw));
        s[size_t(i)]->setBounds(x, row * (rh + gap), ww, rh);
        x += ww + gap;
      }
    }
  }
  bigMatrix.setBounds(0, 0, pw, ph);
  {
    auto& s = sections[3];
    const int gap = 8, cw = (pw - gap) / 2, rh = (ph - 2 * gap) / 3;
    for (int i = 0; i < 4; ++i) s[size_t(i)]->setBounds((i % 2) * (cw + gap), (i / 2) * (rh + gap), cw, rh);
    s[4]->setBounds(0, 2 * (rh + gap), cw, rh);
    s[5]->setBounds(cw + gap, 2 * (rh + gap), pw - cw - gap, rh);
  }
  keyboard.setBounds(30, h - 96, w - 60, 72);
}

void EmsEditor::timerCallback()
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
  pageContent[selected].repaint();
  scope.repaint();
  repaint(Rectangle<float>(float(kW - 335), float(kH - 20), 300.f, 14.f).transformedBy(content.getTransform()).getSmallestIntegerContainer());
}

void EmsEditor::Scope::paint(Graphics& g)
{
  auto r = getLocalBounds().toFloat().reduced(1.f);
  g.setColour(Colour(0xff0c0c11));
  g.fillRoundedRectangle(r, 6.f);
  g.setColour(rnui::col::accent.withAlpha(.08f));
  for (float x = r.getX() + 12; x < r.getRight(); x += 12) g.drawVerticalLine(int(x), r.getY() + 2, r.getBottom() - 2);
  for (float y = r.getY() + 8; y < r.getBottom(); y += 12) g.drawHorizontalLine(int(y), r.getX() + 2, r.getRight() - 2);
  constexpr int N = EmsProcessor::kScopeSize, span = N / 2;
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
