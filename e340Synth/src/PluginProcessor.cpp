#include "PluginProcessor.h"

#include "PluginEditor.h"
#include "dsp/FactoryPresets.h"

E340Processor::E340Processor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "E340", createLayout())
{
  const auto& defs = e340::paramDefs();
  for (size_t i = 0; i < defs.size(); ++i)
    if (auto* v = apvts.getParameter(defs[i].id))
    {
      bindings.push_back({int(i), dynamic_cast<juce::AudioParameterFloat*>(v),
                          dynamic_cast<juce::AudioParameterChoice*>(v), defs[i].min});
      paramObjs.emplace_back(int(i), v);
    }
  rebuildTuning();
  keyboardState.addListener(this);
  startTimerHz(30);
}

E340Processor::~E340Processor()
{
  stopTimer();
  keyboardState.removeListener(this);
}

juce::AudioProcessorValueTreeState::ParameterLayout E340Processor::createLayout()
{
  juce::AudioProcessorValueTreeState::ParameterLayout layout;
  for (const auto& d : e340::paramDefs())
  {
    const e340::ParamDef def = d;
    if (d.isChoice())
    {
      juce::StringArray items;
      for (const auto& l : e340::choiceLabels(d)) items.add(l);
      layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{d.id, 1}, d.name, items,
                                                              int(d.def - d.min)));
      continue;
    }
    auto attrs = juce::AudioParameterFloatAttributes()
                     .withStringFromValueFunction([def](float v, int) { return juce::String(e340::valueToText(def, v)); })
                     .withValueFromStringFunction([def](const juce::String& s) { return e340::textToValue(def, s.toStdString()); });
    juce::NormalisableRange<float> range(d.min, d.max, d.step);
    if (d.isExp())
      range = juce::NormalisableRange<float>(
          d.min, d.max, [](float s, float e, float t) { return s * std::pow(e / s, t); },
          [](float s, float e, float v) { return std::log(juce::jlimit(s, e, v) / s) / std::log(e / s); },
          [](float s, float e, float v) { return juce::jlimit(s, e, v); });
    layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{d.id, 1}, d.name, range, d.def, attrs));
  }
  return layout;
}

// value in native units (choices: min + item index)
float E340Processor::paramValue(int id) const
{
  const auto& d = e340::paramDefs()[size_t(id)];
  if (auto* prm = apvts.getParameter(d.id))
  {
    const float v = prm->convertFrom0to1(prm->getValue());
    return d.isChoice() ? d.min + v : v;
  }
  return d.def;
}

bool E340Processor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
  const auto out = layouts.getMainOutputChannelSet();
  return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void E340Processor::prepareToPlay(double sampleRate, int)
{
  engine.setParam(e340::oversampling, double(paramValue(e340::oversampling)));
  engine.prepare(sampleRate);
  wantedLatency = reportedLatency = juce::roundToInt(engine.latency());
  setLatencySamples(reportedLatency.load());
}

// ===========================================================================
// Microtuning
// ===========================================================================

void E340Processor::setScala(const juce::String& scl, const juce::String& kbm)
{
  if (scl == sclText && kbm == kbmTextValue) return;
  sclText = scl;
  kbmTextValue = kbm;
  ++sclVersion;
  rebuildTuning();
}

void E340Processor::rebuildTuning()
{
  const int sys = juce::roundToInt(paramValue(e340::tuning)), root = juce::roundToInt(paramValue(e340::tuningRoot));
  if (sys == builtSystem && root == builtRoot && sclVersion == builtSclVersion) return;
  builtSystem = sys;
  builtRoot = root;
  builtSclVersion = sclVersion;
  e340::TuningTable table;
  tuningResult = e340::buildTuning(sys, root, sclText.toStdString(), kbmTextValue.toStdString(), table);
  {
    const juce::SpinLock::ScopedLockType l(tuningLock);
    pendingTable = table;
  }
  ++tableVersion;
}

void E340Processor::pushKey(KeyEvent e)
{
  if (reflectingKeys) return;
  auto slot = keyQueue.write(1);
  if (slot.blockSize1 > 0) keys[size_t(slot.startIndex1)] = e;
  else keyOverflow = true;
}

void E340Processor::handleNoteOn(juce::MidiKeyboardState*, int ch, int note, float velocity)
{
  pushKey({ch, note, velocity});
}

void E340Processor::handleNoteOff(juce::MidiKeyboardState*, int ch, int note, float)
{
  pushKey({ch, note, 0.f});
}

void E340Processor::timerCallback()
{
  if (pendingExtras.load() >= 0) publishProgram();
  reflectingKeys = true;
  for (size_t note = 0; note < hostKeys.size(); ++note)
  {
    unsigned mask = hostKeys[note].load(std::memory_order_relaxed);
    unsigned changed = mask ^ displayedKeys[note];
    for (int ch = 1; changed; ++ch, changed >>= 1)
      if (changed & 1u)
        keyboardState.processNextMidiEvent((mask & (1u << (ch - 1)))
            ? juce::MidiMessage::noteOn(ch, int(note), 1.f)
            : juce::MidiMessage::noteOff(ch, int(note)));
    displayedKeys[note] = mask;
  }
  reflectingKeys = false;
  rebuildTuning();
  if (wantedLatency.load() != reportedLatency.load())
  {
    reportedLatency = wantedLatency.load();
    setLatencySamples(reportedLatency.load());
  }
}

// ===========================================================================
// Audio
// ===========================================================================

void E340Processor::handleMidi(const juce::MidiMessage& m)
{
  const int ch = juce::jlimit(0, 15, m.getChannel() - 1);
  if (m.isNoteOn())
    engine.noteOn(ch, m.getNoteNumber(), m.getFloatVelocity());
  else if (m.isNoteOff())
    engine.noteOff(ch, m.getNoteNumber());
  else if (m.isPitchWheel())
    engine.pitchBend(ch, double(m.getPitchWheelValue() - 8192) / 8192.0);
  else if (m.isController())
    engine.controller(ch, m.getControllerNumber(), double(m.getControllerValue()) / 127.0);
  else if (m.isChannelPressure())
    engine.channelPressure(ch, double(m.getChannelPressureValue()) / 127.0);
  else if (m.isAftertouch())
    engine.polyPressure(ch, m.getNoteNumber(), double(m.getAfterTouchValue()) / 127.0);
}

template <class T>
void E340Processor::render(juce::AudioBuffer<T>& buffer, juce::MidiBuffer& midi)
{
  juce::ScopedNoDenormals noDenormals;
  const int n = buffer.getNumSamples();


  for (const auto& b : bindings)
    engine.setParam(b.id, b.continuous ? b.continuous->get() : b.minimum + float(b.choice->getIndex()));

  {
    bool playing = false;
    double bpm = 120., ppq = 0.;
    if (auto* ph = getPlayHead())
      if (auto info = ph->getPosition())
      {
        playing = info->getIsPlaying();
        if (auto b = info->getBpm()) bpm = *b;
        if (auto q = info->getPpqPosition()) ppq = *q;
      }
    engine.setTransport(playing, bpm, ppq);
  }

  // tuning table: MTS-ESP is read live, the others come from the message thread
  const bool mtsOn = juce::roundToInt(engine.getParam(e340::tuning)) == e340::kTunMtsEsp;
  if (mtsOn)
  {
    if ((mtsPoll++ & 1023) == 0) mts.pollMaster();
    double table[128];
    for (int nn = 0; nn < 128; ++nn) table[nn] = double(nn) + double(mts.retuneSemitones(float(nn), ml::MTSTuning::kNoChannel));
    engine.setTuningTable(table);
    appliedTableVersion = -1;
  }
  else if (tableVersion.load() != appliedTableVersion)
  {
    const juce::SpinLock::ScopedTryLockType l(tuningLock);
    if (l.isLocked())
    {
      engine.setTuningTable(pendingTable.data());
      appliedTableVersion = tableVersion.load();
    }
  }

  {
    const auto pending = keyQueue.read(keyQueue.getNumReady());
    pending.forEach([&](int i) {
      const auto& key = keys[size_t(i)];
      if (key.velocity > 0.f) engine.noteOn(key.channel - 1, key.note, key.velocity);
      else engine.noteOff(key.channel - 1, key.note);
    });
    if (keyOverflow.exchange(false)) engine.allNotesOff();
  }
  T* L = buffer.getWritePointer(0);
  T* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : nullptr;
  T scratch[512]; // mono bus: the right side is rendered aside and summed
  int pos = 0;
  auto renderTo = [&](int from, int to) {
    while (from < to)
    {
      const int len = std::min(512, to - from);
      engine.process(L + from, R != nullptr ? R + from : scratch, len);
      if (R == nullptr)
        for (int i = 0; i < len; ++i) L[from + i] = T(0.5) * (L[from + i] + scratch[i]);
      from += len;
    }
  };
  for (const auto meta : midi)
  {
    const int at = juce::jlimit(0, n, meta.samplePosition);
    if (at > pos)
    {
      renderTo(pos, at);
      pos = at;
    }
    if (meta.numBytes > 0 && meta.data[0] == 0xf0)
    {
      mts.parseSysEx(meta.data, meta.numBytes);
      continue;
    }
    if (meta.numBytes > 3) continue;
    const auto m = meta.getMessage();
    if (m.isNoteOnOrOff())
    {
      auto& key = hostKeys[size_t(m.getNoteNumber())];
      const unsigned bit = 1u << (m.getChannel() - 1);
      if (m.isNoteOn()) key.fetch_or(bit, std::memory_order_relaxed);
      else key.fetch_and(~bit, std::memory_order_relaxed);
    }
    else if (m.isAllNotesOff() || m.isAllSoundOff())
      for (auto& key : hostKeys) key.fetch_and(~(1u << (m.getChannel() - 1)), std::memory_order_relaxed);
    if (m.isProgramChange())
      programChangeRealtime(bankMsb.load() * 128 + m.getProgramChangeNumber());
    else if (m.isController() && m.getControllerNumber() == 0)
      bankSelect(m.getControllerValue());
    else if (mtsOn && m.isNoteOn() && mts.shouldFilterNote(m.getNoteNumber(), ml::MTSTuning::kNoChannel))
      continue; // key left unmapped by the MTS-ESP master
    else
      handleMidi(m);
  }
  if (pos < n) renderTo(pos, n);
  wantedLatency = juce::roundToInt(engine.latency());
  for (int c = 2; c < buffer.getNumChannels(); ++c) buffer.clear(c, 0, n);
}

void E340Processor::processBlock(juce::AudioBuffer<float>& b, juce::MidiBuffer& m) { render(b, m); }
void E340Processor::processBlock(juce::AudioBuffer<double>& b, juce::MidiBuffer& m) { render(b, m); }

// ===========================================================================
// Programs / presets
// ===========================================================================

void E340Processor::programChangeRealtime(int index)
{
  const bool ok = presets.tryWith(index, [this](const E340Preset& pr) {
    for (auto& [id, prm] : paramObjs)
    {
      if (isPerformanceSetting(id)) continue;
      const auto& d = e340::paramDefs()[size_t(id)];
      const float v = pr.values[size_t(id)];
      prm->setValue(prm->convertTo0to1(d.isChoice() ? v - d.min : v));
      engine.setParam(id, v);
    }
  });
  if (ok)
  {
    setCurrentIndex(index);
    pendingExtras = index;

  }
}

// Bank Select MSB (audio thread). It counts for the next program change; in
// VST3 the program change is a host parameter that says nothing when the number
// stays the same and can come before the bank, so there the bank switches at
// once, on the same program number.
void E340Processor::bankSelect(int bank)
{
  bankMsb = bank;
  const int index = currentIndex.load();
  if (wrapperType == wrapperType_VST3 && bank != index / kHostPrograms)
    programChangeRealtime(bank * kHostPrograms + index % kHostPrograms);
}

// what a preset carries besides its parameters: Scala files
void E340Processor::applyExtras(int index)
{
  if (juce::roundToInt(paramValue(e340::tuning)) == e340::kTunScala)
  {
    juce::String scl, kbm;
    if (presets.copyScala(index, scl, kbm) && scl.isNotEmpty()) setScala(scl, kbm);
  }
}

void E340Processor::publishProgram()
{
  for (auto& [id, prm] : paramObjs) prm->setValueNotifyingHost(prm->getValue());
  const int pending = pendingExtras.exchange(-1);
  if (pending >= 0) applyExtras(pending);
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

const juce::String E340Processor::getProgramName(int index)
{
  const auto name = presets.nameOf(currentIndex.load() / kHostPrograms * kHostPrograms + index);
  return name.isNotEmpty() ? name : juce::String("-");
}

void E340Processor::setCurrentProgram(int index)
{
  // hosts echo the current program back after every change: ignore it
  if (index < 0 || index >= kHostPrograms) return;
  index += bankMsb.load() * kHostPrograms;
  if (index == currentPreset()) return;
  if (juce::MessageManager::existsAndIsCurrentThread()) loadPreset(index);
  else programChangeRealtime(index);
}

void E340Processor::loadPreset(int index)
{
  std::vector<float> values;
  if (!presets.copyValues(index, values)) return;
  for (auto& [id, prm] : paramObjs)
  {
    if (isPerformanceSetting(id)) continue;
    const auto& d = e340::paramDefs()[size_t(id)];
    const float v = values[size_t(id)];
    prm->setValueNotifyingHost(prm->convertTo0to1(d.isChoice() ? v - d.min : v));
  }
  applyExtras(index);
  setCurrentIndex(index);
  rebuildTuning();
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

std::vector<float> E340Processor::captureValues() const
{
  const auto& defs = e340::paramDefs();
  std::vector<float> v(defs.size());
  for (size_t i = 0; i < defs.size(); ++i) v[i] = paramValue(int(i));
  return v;
}

int E340Processor::savePreset(const juce::String& name)
{
  if (name.trim().isEmpty()) return -1;
  const auto values = captureValues();
  const bool scala = juce::roundToInt(values[size_t(e340::tuning)]) == e340::kTunScala;
  if (presets.save(name, values, scala ? sclText : juce::String(), scala ? kbmTextValue : juce::String()) == juce::File())
    return -1;
  const int index = presets.indexOf(name.trim(), true);
  if (index >= 0)
  {
    setCurrentIndex(index);
    updateHostDisplay(ChangeDetails().withProgramChanged(true));
  }
  return index;
}

bool E340Processor::replacePreset(int index)
{
  const auto values = captureValues();
  const bool scala = juce::roundToInt(values[size_t(e340::tuning)]) == e340::kTunScala;
  if (!presets.overwrite(index, values, scala ? sclText : juce::String(), scala ? kbmTextValue : juce::String()))
    return false;
  setCurrentIndex(index);
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
  return true;
}

void E340Processor::initSound()
{
  const auto values = e340::factoryValues(e340::factoryPresets().front());
  for (auto& [id, prm] : paramObjs)
  {
    if (isPerformanceSetting(id)) continue;
    const auto& d = e340::paramDefs()[size_t(id)];
    const float v = values[size_t(id)];
    prm->beginChangeGesture();
    prm->setValueNotifyingHost(prm->convertTo0to1(d.isChoice() ? v - d.min : v));
    prm->endChangeGesture();
  }
  setCurrentIndex(0);
  rebuildTuning();
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

bool E340Processor::isPresetModified() const
{
  std::vector<float> stored;
  if (!presets.copyValues(currentIndex.load(), stored)) return false;
  const auto now = captureValues();
  const auto& defs = e340::paramDefs();
  for (auto& [id, prm] : paramObjs)
  {
    if (isPerformanceSetting(id)) continue;
    const auto& d = defs[size_t(id)];
    const float tol = d.step > 0.f ? 0.5f * d.step : 1e-4f * (d.max - d.min);
    const float a = now[size_t(id)], b = stored[size_t(id)];
    const bool diff = d.isExp() ? std::abs(e340::toPos(d, a) - e340::toPos(d, b)) > 1e-4f : std::abs(a - b) > tol;
    if (diff) return true;
  }
  if (juce::roundToInt(now[size_t(e340::tuning)]) == e340::kTunScala)
  {
    juce::String scl, kbm;
    presets.copyScala(currentIndex.load(), scl, kbm);
    if (scl != sclText || kbm != kbmTextValue) return true;
  }
  return false;
}

bool E340Processor::deletePreset(int index)
{
  if (presets.isFactory(index) || !presets.remove(index)) return false;
  setCurrentIndex(juce::jlimit(0, std::max(0, presets.size() - 1), index - 1));
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
  return true;
}

void E340Processor::getStateInformation(juce::MemoryBlock& destData)
{
  auto state = apvts.copyState();
  state.setProperty("presetName", presets.nameOf(currentIndex.load()), nullptr);
  state.setProperty("scl", sclText, nullptr);
  state.setProperty("kbm", kbmTextValue, nullptr);
  if (auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

void E340Processor::setStateInformation(const void* data, int sizeInBytes)
{
  if (auto xml = getXmlFromBinary(data, sizeInBytes))
    if (xml->hasTagName(apvts.state.getType()))
    {
      auto state = juce::ValueTree::fromXml(*xml);
      const auto name = state.getProperty("presetName").toString();
      setScala(state.getProperty("scl").toString(), state.getProperty("kbm").toString());
      apvts.replaceState(state);
      rebuildTuning();
      const int index = presets.indexOf(name);
      if (index >= 0) setCurrentIndex(index);
    }
}

juce::AudioProcessorEditor* E340Processor::createEditor() { return new E340Editor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new E340Processor(); }
