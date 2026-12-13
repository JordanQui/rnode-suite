#include "PluginProcessor.h"

#include "../../common/dsp/Halfband.h"

#include "PluginEditor.h"
#include "dsp/FactoryPresets.h"

MelowProcessor::MelowProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "MELOWTRONC", createLayout())
{
  const auto& defs = mlt::paramDefs();
  for (size_t i = 0; i < defs.size(); ++i)
    if (auto* v = apvts.getRawParameterValue(defs[i].id))
    {
      bindings.emplace_back(int(i), v);
      paramObjs.emplace_back(int(i), apvts.getParameter(defs[i].id));
    }
  currentProgram = 0; // the first program is the Init sound
  rebuildTuning();
  requestTapes();
  startTimerHz(15);
}

MelowProcessor::~MelowProcessor()
{
  stopTimer();
  cancelPendingUpdate();
}

juce::AudioProcessorValueTreeState::ParameterLayout MelowProcessor::createLayout()
{
  juce::AudioProcessorValueTreeState::ParameterLayout layout;
  for (const auto& d : mlt::paramDefs())
  {
    const mlt::ParamDef def = d;
    if (d.isChoice())
    {
      juce::StringArray items;
      for (const auto& l : mlt::choiceLabels(d)) items.add(l);
      layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{d.id, 1}, d.name, items,
                                                              int(d.def - d.min)));
      continue;
    }
    auto attrs = juce::AudioParameterFloatAttributes()
                     .withStringFromValueFunction([def](float v, int) { return juce::String(mlt::valueToText(def, v)); })
                     .withValueFromStringFunction([def](const juce::String& s) { return mlt::textToValue(def, s.toStdString()); });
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
float MelowProcessor::paramValue(int id) const
{
  const auto& d = mlt::paramDefs()[size_t(id)];
  if (auto* prm = apvts.getParameter(d.id))
  {
    const float v = prm->convertFrom0to1(prm->getValue());
    return d.isChoice() ? d.min + v : v;
  }
  return d.def;
}

bool MelowProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
  const auto out = layouts.getMainOutputChannelSet();
  return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

// Told to the host so that it lines the track up with the others: one halfband chain up, one down, both linear phase. Message thread.
void MelowProcessor::reportLatency()
{
  if (getSampleRate() > 0.0) setLatencySamples(juce::roundToInt(2.0 * rnode::decimationDelay(rnode::oversamplingFactor(getSampleRate(), juce::roundToInt(paramValue(mlt::oversampling))))));
}

void MelowProcessor::prepareToPlay(double sampleRate, int)
{
  // the first note must find its tapes
  requestTapes();
  loader.waitUntilReady(20000);
  std::array<const mlt::TapeData*, 3> t{};
  int version = 0;
  if (loader.fetch(t, version)) engine.setTapes(t, version);
  engine.prepare(sampleRate);
  reportLatency();
}

// ===========================================================================
// Tapes
// ===========================================================================

void MelowProcessor::requestTapes()
{
  const std::array<int, 3> t{{juce::roundToInt(paramValue(mlt::tapeA)), juce::roundToInt(paramValue(mlt::tapeB)),
                              juce::roundToInt(paramValue(mlt::tapeC))}};
  std::array<juce::String, 3> f;
  {
    const juce::ScopedLock l(folderLock);
    f = folders;
  }
  loader.request(t, f);
}

juce::String MelowProcessor::tapeFolder(int track) const
{
  const juce::ScopedLock l(folderLock);
  return folders[size_t(track)];
}

void MelowProcessor::setTapeFolder(int track, const juce::String& path)
{
  {
    const juce::ScopedLock l(folderLock);
    folders[size_t(track)] = path;
  }
  requestTapes();
}

// ===========================================================================
// Microtuning
// ===========================================================================

void MelowProcessor::setScala(const juce::String& scl, const juce::String& kbm)
{
  if (scl == sclText && kbm == kbmTextValue) return;
  sclText = scl;
  kbmTextValue = kbm;
  ++sclVersion;
  rebuildTuning();
}

void MelowProcessor::rebuildTuning()
{
  const int sys = juce::roundToInt(paramValue(mlt::tuning)), root = juce::roundToInt(paramValue(mlt::tuningRoot));
  if (sys == builtSystem && root == builtRoot && sclVersion == builtSclVersion) return;
  builtSystem = sys;
  builtRoot = root;
  builtSclVersion = sclVersion;
  mlt::TuningTable table;
  tuningResult = mlt::buildTuning(sys, root, sclText.toStdString(), kbmTextValue.toStdString(), table);
  {
    const juce::SpinLock::ScopedLockType l(tuningLock);
    pendingTable = table;
  }
  ++tableVersion;
}

void MelowProcessor::timerCallback()
{
  reportLatency();
  rebuildTuning();
  requestTapes();
  loader.release([this] { return engine.tapesInUse(); });
}

// ===========================================================================
// Audio
// ===========================================================================

void MelowProcessor::handleMidi(const juce::MidiMessage& m)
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
void MelowProcessor::render(juce::AudioBuffer<T>& buffer, juce::MidiBuffer& midi)
{
  juce::ScopedNoDenormals noDenormals;
  const int n = buffer.getNumSamples();
  keyboardState.processNextMidiBuffer(midi, 0, n, true);

  for (auto& [id, value] : bindings)
  {
    const auto& d = mlt::paramDefs()[size_t(id)];
    const float v = value->load(std::memory_order_relaxed);
    engine.setParam(id, d.isChoice() ? d.min + v : v);
  }
  // bouncing: wait for the tapes rather than render blank ones
  if (isNonRealtime())
  {
    requestTapes();
    loader.waitUntilReady(20000);
  }
  {
    std::array<const mlt::TapeData*, 3> t{};
    int version = 0;
    if (loader.fetch(t, version)) engine.setTapes(t, version);
  }

  // tuning table: MTS-ESP is read live, the others come from the message thread
  const bool mtsOn = juce::roundToInt(engine.getParam(mlt::tuning)) == mlt::kTunMtsEsp;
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
    const auto m = meta.getMessage();
    if (m.isProgramChange())
      programChangeRealtime(bankMsb.load() * 128 + m.getProgramChangeNumber());
    else if (m.isController() && m.getControllerNumber() == 0)
      bankMsb = m.getControllerValue(); // Bank Select MSB
    else if (m.isSysEx())
      mts.parseSysEx(m.getRawData(), m.getRawDataSize()); // MIDI Tuning Standard
    else if (mtsOn && m.isNoteOn() && mts.shouldFilterNote(m.getNoteNumber(), ml::MTSTuning::kNoChannel))
      continue; // key left unmapped by the MTS-ESP master
    else
      handleMidi(m);
  }
  if (pos < n) renderTo(pos, n);
  for (int c = 2; c < buffer.getNumChannels(); ++c) buffer.clear(c, 0, n);
}

void MelowProcessor::processBlock(juce::AudioBuffer<float>& b, juce::MidiBuffer& m) { render(b, m); }
void MelowProcessor::processBlock(juce::AudioBuffer<double>& b, juce::MidiBuffer& m) { render(b, m); }

// ===========================================================================
// Programs / presets
// ===========================================================================

void MelowProcessor::programChangeRealtime(int index)
{
  const bool ok = presets.tryWith(index, [this](const MelowPreset& pr) {
    for (auto& [id, prm] : paramObjs)
    {
      if (isPerformanceSetting(id)) continue;
      const auto& d = mlt::paramDefs()[size_t(id)];
      const float v = pr.values[size_t(id)];
      prm->setValue(prm->convertTo0to1(d.isChoice() ? v - d.min : v));
      engine.setParam(id, v);
    }
  });
  if (ok)
  {
    currentProgram = index;
    pendingExtras = index;
    triggerAsyncUpdate();
  }
}

// what a preset carries besides its parameters: Scala files, user tapes
void MelowProcessor::applyExtras(int index)
{
  if (juce::roundToInt(paramValue(mlt::tuning)) == mlt::kTunScala)
  {
    juce::String scl, kbm;
    if (presets.copyScala(index, scl, kbm) && scl.isNotEmpty()) setScala(scl, kbm);
  }
  TapeFolders f;
  if (presets.copyFolders(index, f))
  {
    const juce::ScopedLock l(folderLock);
    for (size_t t = 0; t < 3; ++t)
      if (f[t].isNotEmpty()) folders[t] = f[t];
  }
}

void MelowProcessor::handleAsyncUpdate()
{
  for (auto& [id, prm] : paramObjs) prm->setValueNotifyingHost(prm->getValue());
  const int pending = pendingExtras.exchange(-1);
  if (pending >= 0) applyExtras(pending);
  requestTapes();
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

const juce::String MelowProcessor::getProgramName(int index)
{
  return index < presets.size() ? presets.nameOf(index) : juce::String("-");
}

void MelowProcessor::setCurrentProgram(int index)
{
  // hosts echo the current program back after every change: ignore it
  if (index == currentProgram.load() || index < 0 || index >= presets.size()) return;
  if (juce::MessageManager::existsAndIsCurrentThread()) loadPreset(index);
  else programChangeRealtime(index);
}

void MelowProcessor::loadPreset(int index)
{
  std::vector<float> values;
  if (!presets.copyValues(index, values)) return;
  for (auto& [id, prm] : paramObjs)
  {
    if (isPerformanceSetting(id)) continue;
    const auto& d = mlt::paramDefs()[size_t(id)];
    const float v = values[size_t(id)];
    prm->setValueNotifyingHost(prm->convertTo0to1(d.isChoice() ? v - d.min : v));
  }
  applyExtras(index);
  requestTapes();
  currentProgram = index;
  rebuildTuning();
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

std::vector<float> MelowProcessor::captureValues() const
{
  const auto& defs = mlt::paramDefs();
  std::vector<float> v(defs.size());
  for (size_t i = 0; i < defs.size(); ++i) v[i] = paramValue(int(i));
  return v;
}

// the folders of the tracks set to User
TapeFolders MelowProcessor::usedFolders(const std::vector<float>& values) const
{
  const juce::ScopedLock l(folderLock);
  TapeFolders f;
  for (size_t t = 0; t < 3; ++t)
    if (juce::roundToInt(values[size_t(mlt::tapeA) + t]) == mlt::kUserTape) f[t] = folders[t];
  return f;
}

int MelowProcessor::savePreset(const juce::String& name)
{
  if (name.trim().isEmpty()) return -1;
  const auto values = captureValues();
  const bool scala = juce::roundToInt(values[size_t(mlt::tuning)]) == mlt::kTunScala;
  if (presets.save(name, values, scala ? sclText : juce::String(), scala ? kbmTextValue : juce::String(), usedFolders(values)) == juce::File())
    return -1;
  const int index = presets.indexOf(name.trim(), true);
  if (index >= 0)
  {
    currentProgram = index;
    updateHostDisplay(ChangeDetails().withProgramChanged(true));
  }
  return index;
}

bool MelowProcessor::replacePreset(int index)
{
  const auto values = captureValues();
  const bool scala = juce::roundToInt(values[size_t(mlt::tuning)]) == mlt::kTunScala;
  if (!presets.overwrite(index, values, scala ? sclText : juce::String(), scala ? kbmTextValue : juce::String(), usedFolders(values)))
    return false;
  currentProgram = index;
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
  return true;
}

void MelowProcessor::initSound()
{
  const auto values = mlt::factoryValues(mlt::factoryPresets().front());
  for (auto& [id, prm] : paramObjs)
  {
    if (isPerformanceSetting(id)) continue;
    const auto& d = mlt::paramDefs()[size_t(id)];
    const float v = values[size_t(id)];
    prm->beginChangeGesture();
    prm->setValueNotifyingHost(prm->convertTo0to1(d.isChoice() ? v - d.min : v));
    prm->endChangeGesture();
  }
  currentProgram = 0;
  rebuildTuning();
  requestTapes();
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

bool MelowProcessor::isPresetModified() const
{
  std::vector<float> stored;
  if (!presets.copyValues(currentProgram.load(), stored)) return false;
  const auto now = captureValues();
  const auto& defs = mlt::paramDefs();
  for (auto& [id, prm] : paramObjs)
  {
    if (isPerformanceSetting(id)) continue;
    const auto& d = defs[size_t(id)];
    const float tol = d.step > 0.f ? 0.5f * d.step : 1e-4f * (d.max - d.min);
    const float a = now[size_t(id)], b = stored[size_t(id)];
    const bool diff = d.isExp() ? std::abs(mlt::toPos(d, a) - mlt::toPos(d, b)) > 1e-4f : std::abs(a - b) > tol;
    if (diff) return true;
  }
  if (juce::roundToInt(now[size_t(mlt::tuning)]) == mlt::kTunScala)
  {
    juce::String scl, kbm;
    presets.copyScala(currentProgram.load(), scl, kbm);
    if (scl != sclText || kbm != kbmTextValue) return true;
  }
  TapeFolders f;
  return presets.copyFolders(currentProgram.load(), f) && f != usedFolders(now);
}

bool MelowProcessor::deletePreset(int index)
{
  if (presets.isFactory(index) || !presets.remove(index)) return false;
  currentProgram = juce::jlimit(0, std::max(0, presets.size() - 1), index - 1);
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
  return true;
}

void MelowProcessor::getStateInformation(juce::MemoryBlock& destData)
{
  auto state = apvts.copyState();
  state.setProperty("presetName", presets.nameOf(currentProgram.load()), nullptr);
  state.setProperty("scl", sclText, nullptr);
  state.setProperty("kbm", kbmTextValue, nullptr);
  for (int t = 0; t < 3; ++t) state.setProperty("folder" + juce::String(t), tapeFolder(t), nullptr);
  if (auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

void MelowProcessor::setStateInformation(const void* data, int sizeInBytes)
{
  if (auto xml = getXmlFromBinary(data, sizeInBytes))
    if (xml->hasTagName(apvts.state.getType()))
    {
      auto state = juce::ValueTree::fromXml(*xml);
      const auto name = state.getProperty("presetName").toString();
      setScala(state.getProperty("scl").toString(), state.getProperty("kbm").toString());
      {
        const juce::ScopedLock l(folderLock);
        for (int t = 0; t < 3; ++t) folders[size_t(t)] = state.getProperty("folder" + juce::String(t)).toString();
      }
      // projects from before MPE: the unused aftertouch had no depth, so that choosing VCA did nothing
      auto at = state.getChildWithProperty("id", "atAmt");
      if (!state.getChildWithProperty("id", "slDest").isValid() && at.isValid() && std::abs(float(at.getProperty("value"))) < 0.05f)
        at.setProperty("value", 100.f, nullptr);
      apvts.replaceState(state);
      rebuildTuning();
      requestTapes();
      const int index = presets.indexOf(name);
      if (index >= 0) currentProgram = index;
    }
}

juce::AudioProcessorEditor* MelowProcessor::createEditor() { return new MelowEditor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new MelowProcessor(); }
