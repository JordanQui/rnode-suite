#include "PluginProcessor.h"

#include "../../common/dsp/Halfband.h"

#include "PluginEditor.h"

TomProcessor::TomProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "KICK", createLayout())
{
  const auto& defs = tom::paramDefs();
  for (size_t i = 0; i < defs.size(); ++i)
    if (auto* v = apvts.getRawParameterValue(defs[i].id))
    {
      bindings.emplace_back(int(i), v);
      paramObjs.emplace_back(int(i), apvts.getParameter(defs[i].id));
    }
  engineRaw = apvts.getRawParameterValue(tom::paramDefs()[tom::engine].id);
  // the first program is the Init sound
  currentProgram = 0;
  rebuildTuning();
  startTimerHz(15);
}

TomProcessor::~TomProcessor()
{
  stopTimer();
  cancelPendingUpdate();
}

juce::AudioProcessorValueTreeState::ParameterLayout TomProcessor::createLayout()
{
  juce::AudioProcessorValueTreeState::ParameterLayout layout;
  const auto& defs = tom::paramDefs();
  for (size_t i = 0; i < defs.size(); ++i)
  {
    // always fully analog: the engine keeps the default (100), no host parameter
    if (int(i) == tom::analog) continue;
    const tom::ParamDef def = defs[i];
    if (def.isChoice())
    {
      juce::StringArray items;
      for (const auto& l : tom::choiceLabels(def)) items.add(l);
      layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{def.id, 1}, def.name, items,
                                                              int(def.def - def.min)));
      continue;
    }
    const int id = int(i);
    // the slots read and print their value in the units of the selected engine
    // JUCE parameters are float: values are converted at this boundary only
    auto toText = [this, def, id](float v, int) {
      if (tom::isSlot(id) && engineRaw != nullptr)
        return juce::String(tom::slotText(juce::roundToInt(engineRaw->load()), id - tom::p1, tom::Real(v)));
      return juce::String(tom::valueToText(def, tom::Real(v)));
    };
    auto fromText = [this, def, id](const juce::String& t) {
      if (tom::isSlot(id) && engineRaw != nullptr)
        return float(tom::slotTextToPosition(juce::roundToInt(engineRaw->load()), id - tom::p1, t.toStdString()));
      return float(tom::textToValue(def, t.toStdString()));
    };
    auto attrs = juce::AudioParameterFloatAttributes().withStringFromValueFunction(toText).withValueFromStringFunction(fromText);
    juce::NormalisableRange<float> range(float(def.min), float(def.max), float(def.step));
    if (def.expo)
      range = juce::NormalisableRange<float>(
          float(def.min), float(def.max), [def](float, float, float n) { return float(def.fromNorm(tom::Real(n))); },
          [def](float, float, float v) { return float(def.toNorm(tom::Real(v))); },
          [def](float, float, float v) { return float(juce::jlimit(def.min, def.max, tom::Real(v))); });
    layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{def.id, 1}, def.name, range,
                                                           float(def.def), attrs));
  }
  return layout;
}

int TomProcessor::currentEngine() const { return juce::roundToInt(paramValue(tom::engine)); }

void TomProcessor::setParamValue(int id, tom::Real value)
{
  const auto& d = tom::paramDefs()[size_t(id)];
  if (auto* prm = apvts.getParameter(d.id))
  {
    prm->beginChangeGesture();
    prm->setValueNotifyingHost(prm->convertTo0to1(float(d.isChoice() ? value - d.min : value)));
    prm->endChangeGesture();
  }
}

void TomProcessor::selectEngine(int index)
{
  index = juce::jlimit(0, int(tom::kNumEngines) - 1, index);
  setParamValue(tom::engine, tom::Real(index));
  const auto& spec = tom::engineSpec(index);
  for (int k = 0; k < tom::kNumSlots; ++k)
  {
    const tom::Real pos = k < int(spec.params.size())
                              ? tom::slotPosition(spec.params[size_t(k)], spec.params[size_t(k)].def)
                              : 0.5;
    setParamValue(tom::slotParam(k), pos);
    setParamValue(tom::velParam(k), 0.);
    setParamValue(tom::wheelParam(k), 0.);
  }
}

// value in native units (choices: min + item index)
tom::Real TomProcessor::paramValue(int id) const
{
  const auto& d = tom::paramDefs()[size_t(id)];
  if (auto* prm = apvts.getParameter(d.id))
  {
    const tom::Real v = prm->convertFrom0to1(prm->getValue());
    return d.isChoice() ? d.min + v : v;
  }
  return d.def;
}

bool TomProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
  const auto out = layouts.getMainOutputChannelSet();
  return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

// Told to the host so that it lines the track up with the others: the decimation filters of the oversampled engine are linear phase. Message thread.
void TomProcessor::reportLatency()
{
  if (getSampleRate() > 0.0) setLatencySamples(juce::roundToInt(rnode::decimationDelay(rnode::oversamplingFactor(getSampleRate(), juce::roundToInt(paramValue(tom::oversampling))))));
}

void TomProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
  engine.prepare(sampleRate);
  scratch.setSize(2, std::max(kScratch, samplesPerBlock), false, false, true);
  sliceMidi.ensureSize(4096);
  reportLatency();
}

// ===========================================================================
// Microtuning
// ===========================================================================

void TomProcessor::setScala(const juce::String& scl, const juce::String& kbm)
{
  if (scl == sclText && kbm == kbmTextValue) return;
  sclText = scl;
  kbmTextValue = kbm;
  ++sclVersion;
  rebuildTuning();
}

void TomProcessor::rebuildTuning()
{
  const int sys = juce::roundToInt(paramValue(tom::tuning)), root = juce::roundToInt(paramValue(tom::tuningRoot));
  if (sys == builtSystem && root == builtRoot && sclVersion == builtSclVersion) return;
  builtSystem = sys;
  builtRoot = root;
  builtSclVersion = sclVersion;
  tom::TuningTable table;
  tuningResult = tom::buildTuning(sys, root, sclText.toStdString(), kbmTextValue.toStdString(), table);
  {
    const juce::SpinLock::ScopedLockType l(tuningLock);
    pendingTable = table;
  }
  ++tableVersion;
}

void TomProcessor::timerCallback()
{
  rebuildTuning();
  reportLatency();
}

// ===========================================================================
// Audio
// ===========================================================================

void TomProcessor::handleMidi(const juce::MidiMessage& m)
{
  if (m.isNoteOn())
    engine.noteOn(m.getNoteNumber(), tom::Real(m.getVelocity()) / 127.);
  else if (m.isNoteOff())
    engine.noteOff(m.getNoteNumber());
  else if (m.isChannelPressure())
    engine.channelPressure(tom::Real(m.getChannelPressureValue()) / 127.);
  else if (m.isAftertouch())
    engine.polyPressure(m.getNoteNumber(), tom::Real(m.getAfterTouchValue()) / 127.);
  else if (m.isPitchWheel())
    engine.pitchBend(tom::Real(m.getPitchWheelValue() - 8192) / 8192.);
  else if (m.isController())
    engine.controller(m.getControllerNumber(), tom::Real(m.getControllerValue()) / 127.);
  else if (m.isAllNotesOff() || m.isAllSoundOff())
    engine.allNotesOff();
}

// parameters, tuning table and pending TRIGGER hits, once per host block
void TomProcessor::prepareBlock(juce::MidiBuffer& midi, int n)
{
  keyboardState.processNextMidiBuffer(midi, 0, n, true);

  for (auto& [id, value] : bindings)
  {
    const auto& d = tom::paramDefs()[size_t(id)];
    const tom::Real v = value->load(std::memory_order_relaxed);
    engine.setParam(id, d.isChoice() ? d.min + v : v);
  }

  // tuning table: MTS-ESP is read live, the others come from the message thread
  if (juce::roundToInt(engine.getParam(tom::tuning)) == tom::kTunMtsEsp)
  {
    if ((mtsPoll++ & 1023) == 0) mts.pollMaster();
    tom::Real table[128];
    for (int nn = 0; nn < 128; ++nn)
      table[nn] = tom::Real(nn) + tom::Real(mts.retuneSemitones(float(nn), ml::MTSTuning::kNoChannel));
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

  for (int h = pendingHits.exchange(0); h > 0; --h) engine.hit(1.);
}

// renders n samples, the MIDI events of the buffer at their sample positions
void TomProcessor::render(tom::Real* L, tom::Real* R, juce::MidiBuffer& midi, int n)
{
  const bool mtsOn = juce::roundToInt(engine.getParam(tom::tuning)) == tom::kTunMtsEsp;
  int pos = 0;
  for (const auto meta : midi)
  {
    const int at = juce::jlimit(0, n, meta.samplePosition);
    if (at > pos)
    {
      engine.process(L + pos, R + pos, at - pos);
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
  if (pos < n) engine.process(L + pos, R + pos, n - pos);
}

// 64-bit host buffers: the engine writes straight into them (mono bus: sliced)
void TomProcessor::processBlock(juce::AudioBuffer<double>& buffer, juce::MidiBuffer& midi)
{
  juce::ScopedNoDenormals noDenormals;
  const int n = buffer.getNumSamples();
  prepareBlock(midi, n);
  if (buffer.getNumChannels() > 1) render(buffer.getWritePointer(0), buffer.getWritePointer(1), midi, n);
  else renderSliced(buffer, midi, n);
  for (int c = 2; c < buffer.getNumChannels(); ++c) buffer.clear(c, 0, n);
}

void TomProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
  juce::ScopedNoDenormals noDenormals;
  const int n = buffer.getNumSamples();
  prepareBlock(midi, n);
  renderSliced(buffer, midi, n);
  for (int c = 2; c < buffer.getNumChannels(); ++c) buffer.clear(c, 0, n);
}

// 32-bit host buffers or a mono bus: rendered in double, in slices of the
// scratch buffer, converted on output only. Mono = the sum of both sides (one
// side alone would be coloured by Wide)
template <typename T>
void TomProcessor::renderSliced(juce::AudioBuffer<T>& buffer, juce::MidiBuffer& midi, int n)
{
  const int chunk = scratch.getNumSamples();
  double* sL = scratch.getWritePointer(0);
  double* sR = scratch.getWritePointer(1);
  T* L = buffer.getWritePointer(0);
  T* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : nullptr;
  for (int start = 0; start < n; start += chunk)
  {
    const int len = std::min(chunk, n - start);
    juce::MidiBuffer* events = &midi;
    if (len < n) // the host block is larger than the scratch: this slice's events only
    {
      sliceMidi.clear();
      sliceMidi.addEvents(midi, start, len, -start);
      events = &sliceMidi;
    }
    render(sL, sR, *events, len);
    if (R != nullptr)
      for (int i = 0; i < len; ++i)
      {
        L[start + i] = T(sL[i]);
        R[start + i] = T(sR[i]);
      }
    else
      for (int i = 0; i < len; ++i) L[start + i] = T(0.5 * (sL[i] + sR[i]));
  }
}

// ===========================================================================
// Programs / presets
// ===========================================================================

void TomProcessor::programChangeRealtime(int index)
{
  const bool ok = presets.tryWith(index, [this](const TomPreset& pr) {
    for (auto& [id, prm] : paramObjs)
    {
      if (isPerformanceSetting(id)) continue;
      const auto& d = tom::paramDefs()[size_t(id)];
      const tom::Real v = pr.values[size_t(id)];
      prm->setValue(prm->convertTo0to1(float(d.isChoice() ? v - d.min : v)));
      engine.setParam(id, v);
    }
  });
  if (ok)
  {
    currentProgram = index;
    pendingScalaProgram = index;
    triggerAsyncUpdate();
  }
}

void TomProcessor::handleAsyncUpdate()
{
  for (auto& [id, prm] : paramObjs) prm->setValueNotifyingHost(prm->getValue());
  const int pending = pendingScalaProgram.exchange(-1);
  if (pending >= 0 && juce::roundToInt(paramValue(tom::tuning)) == tom::kTunScala)
  {
    juce::String scl, kbm;
    if (presets.copyScala(pending, scl, kbm) && scl.isNotEmpty()) setScala(scl, kbm);
  }
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

const juce::String TomProcessor::getProgramName(int index)
{
  return index < presets.size() ? presets.nameOf(index) : juce::String("-");
}

void TomProcessor::setCurrentProgram(int index)
{
  // hosts echo the current program back after every change: ignore it
  if (index == currentProgram.load() || index < 0 || index >= presets.size()) return;
  if (juce::MessageManager::existsAndIsCurrentThread()) loadPreset(index);
  else programChangeRealtime(index);
}

void TomProcessor::loadPreset(int index)
{
  std::vector<tom::Real> values;
  if (!presets.copyValues(index, values)) return;
  for (auto& [id, prm] : paramObjs)
  {
    if (isPerformanceSetting(id)) continue;
    const auto& d = tom::paramDefs()[size_t(id)];
    const tom::Real v = values[size_t(id)];
    prm->setValueNotifyingHost(prm->convertTo0to1(float(d.isChoice() ? v - d.min : v)));
  }
  if (juce::roundToInt(values[size_t(tom::tuning)]) == tom::kTunScala)
  {
    juce::String scl, kbm;
    if (presets.copyScala(index, scl, kbm) && scl.isNotEmpty()) setScala(scl, kbm);
  }
  currentProgram = index;
  rebuildTuning();
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

std::vector<tom::Real> TomProcessor::captureValues() const
{
  const auto& defs = tom::paramDefs();
  std::vector<tom::Real> v(defs.size());
  for (size_t i = 0; i < defs.size(); ++i) v[i] = paramValue(int(i));
  return v;
}

int TomProcessor::savePreset(const juce::String& name)
{
  if (name.trim().isEmpty()) return -1;
  const auto values = captureValues();
  const bool scala = juce::roundToInt(values[size_t(tom::tuning)]) == tom::kTunScala;
  if (presets.save(name, values, scala ? sclText : juce::String(), scala ? kbmTextValue : juce::String()) == juce::File())
    return -1;
  const int index = presets.indexOf(name.trim(), true);
  if (index >= 0)
  {
    currentProgram = index;
    updateHostDisplay(ChangeDetails().withProgramChanged(true));
  }
  return index;
}

bool TomProcessor::replacePreset(int index)
{
  const auto values = captureValues();
  const bool scala = juce::roundToInt(values[size_t(tom::tuning)]) == tom::kTunScala;
  if (!presets.overwrite(index, values, scala ? sclText : juce::String(), scala ? kbmTextValue : juce::String()))
    return false;
  currentProgram = index;
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
  return true;
}

void TomProcessor::initSound()
{
  const auto& defs = tom::paramDefs();
  for (auto& [id, prm] : paramObjs)
  {
    if (isPerformanceSetting(id)) continue;
    const auto& d = defs[size_t(id)];
    prm->beginChangeGesture();
    prm->setValueNotifyingHost(prm->convertTo0to1(float(d.isChoice() ? d.def - d.min : d.def)));
    prm->endChangeGesture();
  }
  currentProgram = 0;
  rebuildTuning();
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

bool TomProcessor::isPresetModified() const
{
  std::vector<tom::Real> stored;
  if (!presets.copyValues(currentProgram.load(), stored)) return false;
  const auto now = captureValues();
  const auto& defs = tom::paramDefs();
  for (auto& [id, prm] : paramObjs)
    if (!isPerformanceSetting(id) && std::abs(now[size_t(id)] - stored[size_t(id)]) > 0.5 * defs[size_t(id)].step)
      return true;
  if (juce::roundToInt(now[size_t(tom::tuning)]) == tom::kTunScala)
  {
    juce::String scl, kbm;
    presets.copyScala(currentProgram.load(), scl, kbm);
    return scl != sclText || kbm != kbmTextValue;
  }
  return false;
}

bool TomProcessor::deletePreset(int index)
{
  if (presets.isFactory(index) || !presets.remove(index)) return false;
  currentProgram = juce::jlimit(0, std::max(0, presets.size() - 1), index - 1);
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
  return true;
}

void TomProcessor::getStateInformation(juce::MemoryBlock& destData)
{
  auto state = apvts.copyState();
  state.setProperty("presetName", presets.nameOf(currentProgram.load()), nullptr);
  state.setProperty("scl", sclText, nullptr);
  state.setProperty("kbm", kbmTextValue, nullptr);
  if (auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

void TomProcessor::setStateInformation(const void* data, int sizeInBytes)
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
      if (index >= 0) currentProgram = index;
    }
}

juce::AudioProcessorEditor* TomProcessor::createEditor() { return new TomEditor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new TomProcessor(); }
