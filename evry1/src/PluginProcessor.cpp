#include "PluginProcessor.h"

#include "PluginEditor.h"

EvryProcessor::EvryProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "EVRY1", createLayout())
{
  const auto& defs = evry::paramDefs();
  for (size_t i = 0; i < defs.size(); ++i)
    if (auto* v = apvts.getRawParameterValue(defs[i].id))
    {
      bindings.emplace_back(int(i), v);
      paramObjs.emplace_back(int(i), apvts.getParameter(defs[i].id));
    }
  // the first program is the Init sound
  currentProgram = 0;
  rebuildTuning();
  startTimerHz(15);
}

EvryProcessor::~EvryProcessor()
{
  stopTimer();
  cancelPendingUpdate();
}

juce::AudioProcessorValueTreeState::ParameterLayout EvryProcessor::createLayout()
{
  juce::AudioProcessorValueTreeState::ParameterLayout layout;
  const auto& defs = evry::paramDefs();
  for (size_t i = 0; i < defs.size(); ++i)
  {
    // always fully analog: the engine keeps the default (100), no host parameter
    if (int(i) == evry::analog) continue;
    const evry::ParamDef def = defs[i];
    if (def.isChoice())
    {
      juce::StringArray items;
      for (const auto& l : evry::choiceLabels(def)) items.add(l);
      layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{def.id, 1}, def.name, items,
                                                              int(def.def - def.min)));
      continue;
    }
    // JUCE parameters are float: values are converted at this boundary only
    auto toText = [def](float v, int) { return juce::String(evry::valueToText(def, evry::Real(v))); };
    auto fromText = [def](const juce::String& t) { return float(evry::textToValue(def, t.toStdString())); };
    auto attrs = juce::AudioParameterFloatAttributes().withStringFromValueFunction(toText).withValueFromStringFunction(fromText);
    juce::NormalisableRange<float> range(float(def.min), float(def.max), float(def.step));
    if (def.expo)
      range = juce::NormalisableRange<float>(
          float(def.min), float(def.max), [def](float, float, float n) { return float(def.fromNorm(evry::Real(n))); },
          [def](float, float, float v) { return float(def.toNorm(evry::Real(v))); },
          [def](float, float, float v) { return float(juce::jlimit(def.min, def.max, evry::Real(v))); });
    layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{def.id, 1}, def.name, range,
                                                           float(def.def), attrs));
  }
  return layout;
}

int EvryProcessor::currentSynth() const { return juce::roundToInt(paramValue(evry::synth)); }

void EvryProcessor::setParamValue(int id, evry::Real value)
{
  const auto& d = evry::paramDefs()[size_t(id)];
  if (auto* prm = apvts.getParameter(d.id))
  {
    prm->beginChangeGesture();
    prm->setValueNotifyingHost(prm->convertTo0to1(float(d.isChoice() ? value - d.min : value)));
    prm->endChangeGesture();
  }
}

// SYNTH menu (message thread): the new synth comes with the ctrl1 / ctrl2 of
// its SynthDef
void EvryProcessor::selectSynth(int index)
{
  index = juce::jlimit(0, evry::numSynths() - 1, index);
  setParamValue(evry::synth, evry::Real(index));
  setParamValue(evry::ctrl1, evry::synthSpec(index).ctrl1);
  setParamValue(evry::ctrl2, evry::synthSpec(index).ctrl2);
}

// value in native units (choices: min + item index)
evry::Real EvryProcessor::paramValue(int id) const
{
  const auto& d = evry::paramDefs()[size_t(id)];
  if (auto* prm = apvts.getParameter(d.id))
  {
    const evry::Real v = prm->convertFrom0to1(prm->getValue());
    return d.isChoice() ? d.min + v : v;
  }
  return d.def;
}

bool EvryProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
  const auto out = layouts.getMainOutputChannelSet();
  return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void EvryProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
  engine.prepare(sampleRate);
  scratch.setSize(2, std::max(kScratch, samplesPerBlock), false, false, true);
  sliceMidi.ensureSize(4096);
  setLatencySamples(juce::roundToInt(engine.latency()));
}

// ===========================================================================
// Microtuning
// ===========================================================================

void EvryProcessor::setScala(const juce::String& scl, const juce::String& kbm)
{
  if (scl == sclText && kbm == kbmTextValue) return;
  sclText = scl;
  kbmTextValue = kbm;
  ++sclVersion;
  rebuildTuning();
}

void EvryProcessor::rebuildTuning()
{
  const int sys = juce::roundToInt(paramValue(evry::tuning)), root = juce::roundToInt(paramValue(evry::tuningRoot));
  if (sys == builtSystem && root == builtRoot && sclVersion == builtSclVersion) return;
  builtSystem = sys;
  builtRoot = root;
  builtSclVersion = sclVersion;
  evry::TuningTable table;
  tuningResult = evry::buildTuning(sys, root, sclText.toStdString(), kbmTextValue.toStdString(), table);
  {
    const juce::SpinLock::ScopedLockType l(tuningLock);
    pendingTable = table;
  }
  ++tableVersion;
}

void EvryProcessor::timerCallback() { rebuildTuning(); }

// ===========================================================================
// Audio
// ===========================================================================

void EvryProcessor::handleMidi(const juce::MidiMessage& m)
{
  const int ch = m.getChannel();
  if (m.isNoteOn())
    engine.noteOn(ch, m.getNoteNumber(), evry::Real(m.getVelocity()) / 127.);
  else if (m.isNoteOff())
    engine.noteOff(ch, m.getNoteNumber());
  else if (m.isChannelPressure())
    engine.pressure(ch, evry::Real(m.getChannelPressureValue()) / 127.);
  else if (m.isAftertouch())
    engine.polyPressure(ch, m.getNoteNumber(), evry::Real(m.getAfterTouchValue()) / 127.);
  else if (m.isPitchWheel())
    engine.pitchBend(ch, evry::Real(m.getPitchWheelValue() - 8192) / 8192.);
  else if (m.isController())
    engine.controller(ch, m.getControllerNumber(), evry::Real(m.getControllerValue()) / 127.);
  else if (m.isAllSoundOff())
    engine.allSoundOff();
  else if (m.isAllNotesOff())
    engine.allNotesOff();
}

// parameters, tuning table and pending TRIGGER hits, once per host block
void EvryProcessor::prepareBlock(juce::MidiBuffer& midi, int n)
{
  keyboardState.processNextMidiBuffer(midi, 0, n, true);

  for (auto& [id, value] : bindings)
  {
    const auto& d = evry::paramDefs()[size_t(id)];
    const evry::Real v = value->load(std::memory_order_relaxed);
    engine.setParam(id, d.isChoice() ? d.min + v : v);
  }

  // tuning table: MTS-ESP is read live, the others come from the message thread
  if (juce::roundToInt(engine.getParam(evry::tuning)) == evry::kTunMtsEsp)
  {
    if ((mtsPoll++ & 1023) == 0) mts.pollMaster();
    evry::Real table[128];
    for (int nn = 0; nn < 128; ++nn)
      table[nn] = evry::Real(nn) + evry::Real(mts.retuneSemitones(float(nn), ml::MTSTuning::kNoChannel));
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
}

// renders n samples, the MIDI events of the buffer at their sample positions
void EvryProcessor::render(evry::Real* L, evry::Real* R, juce::MidiBuffer& midi, int n)
{
  const bool mtsOn = juce::roundToInt(engine.getParam(evry::tuning)) == evry::kTunMtsEsp;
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
void EvryProcessor::processBlock(juce::AudioBuffer<double>& buffer, juce::MidiBuffer& midi)
{
  juce::ScopedNoDenormals noDenormals;
  const int n = buffer.getNumSamples();
  prepareBlock(midi, n);
  if (buffer.getNumChannels() > 1) render(buffer.getWritePointer(0), buffer.getWritePointer(1), midi, n);
  else renderSliced(buffer, midi, n);
  for (int c = 2; c < buffer.getNumChannels(); ++c) buffer.clear(c, 0, n);
}

void EvryProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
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
void EvryProcessor::renderSliced(juce::AudioBuffer<T>& buffer, juce::MidiBuffer& midi, int n)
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

void EvryProcessor::programChangeRealtime(int index)
{
  const bool ok = presets.tryWith(index, [this](const EvryPreset& pr) {
    for (auto& [id, prm] : paramObjs)
    {
      if (isPerformanceSetting(id)) continue;
      const auto& d = evry::paramDefs()[size_t(id)];
      const evry::Real v = pr.values[size_t(id)];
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

void EvryProcessor::handleAsyncUpdate()
{
  for (auto& [id, prm] : paramObjs) prm->setValueNotifyingHost(prm->getValue());
  const int pending = pendingScalaProgram.exchange(-1);
  if (pending >= 0 && juce::roundToInt(paramValue(evry::tuning)) == evry::kTunScala)
  {
    juce::String scl, kbm;
    if (presets.copyScala(pending, scl, kbm) && scl.isNotEmpty()) setScala(scl, kbm);
  }
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

const juce::String EvryProcessor::getProgramName(int index)
{
  return index < presets.size() ? presets.nameOf(index) : juce::String("-");
}

void EvryProcessor::setCurrentProgram(int index)
{
  // hosts echo the current program back after every change: ignore it
  if (index == currentProgram.load() || index < 0 || index >= presets.size()) return;
  if (juce::MessageManager::existsAndIsCurrentThread()) loadPreset(index);
  else programChangeRealtime(index);
}

void EvryProcessor::loadPreset(int index)
{
  std::vector<evry::Real> values;
  if (!presets.copyValues(index, values)) return;
  for (auto& [id, prm] : paramObjs)
  {
    if (isPerformanceSetting(id)) continue;
    const auto& d = evry::paramDefs()[size_t(id)];
    const evry::Real v = values[size_t(id)];
    prm->setValueNotifyingHost(prm->convertTo0to1(float(d.isChoice() ? v - d.min : v)));
  }
  if (juce::roundToInt(values[size_t(evry::tuning)]) == evry::kTunScala)
  {
    juce::String scl, kbm;
    if (presets.copyScala(index, scl, kbm) && scl.isNotEmpty()) setScala(scl, kbm);
  }
  currentProgram = index;
  rebuildTuning();
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

std::vector<evry::Real> EvryProcessor::captureValues() const
{
  const auto& defs = evry::paramDefs();
  std::vector<evry::Real> v(defs.size());
  for (size_t i = 0; i < defs.size(); ++i) v[i] = paramValue(int(i));
  return v;
}

int EvryProcessor::savePreset(const juce::String& name)
{
  if (name.trim().isEmpty()) return -1;
  const auto values = captureValues();
  const bool scala = juce::roundToInt(values[size_t(evry::tuning)]) == evry::kTunScala;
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

bool EvryProcessor::replacePreset(int index)
{
  const auto values = captureValues();
  const bool scala = juce::roundToInt(values[size_t(evry::tuning)]) == evry::kTunScala;
  if (!presets.overwrite(index, values, scala ? sclText : juce::String(), scala ? kbmTextValue : juce::String()))
    return false;
  currentProgram = index;
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
  return true;
}

void EvryProcessor::initSound()
{
  const auto& defs = evry::paramDefs();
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

bool EvryProcessor::isPresetModified() const
{
  std::vector<evry::Real> stored;
  if (!presets.copyValues(currentProgram.load(), stored)) return false;
  const auto now = captureValues();
  const auto& defs = evry::paramDefs();
  for (auto& [id, prm] : paramObjs)
    if (!isPerformanceSetting(id) && std::abs(now[size_t(id)] - stored[size_t(id)]) > 0.5 * defs[size_t(id)].step)
      return true;
  if (juce::roundToInt(now[size_t(evry::tuning)]) == evry::kTunScala)
  {
    juce::String scl, kbm;
    presets.copyScala(currentProgram.load(), scl, kbm);
    return scl != sclText || kbm != kbmTextValue;
  }
  return false;
}

bool EvryProcessor::deletePreset(int index)
{
  if (presets.isFactory(index) || !presets.remove(index)) return false;
  currentProgram = juce::jlimit(0, std::max(0, presets.size() - 1), index - 1);
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
  return true;
}

void EvryProcessor::getStateInformation(juce::MemoryBlock& destData)
{
  auto state = apvts.copyState();
  state.setProperty("presetName", presets.nameOf(currentProgram.load()), nullptr);
  state.setProperty("scl", sclText, nullptr);
  state.setProperty("kbm", kbmTextValue, nullptr);
  if (auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

void EvryProcessor::setStateInformation(const void* data, int sizeInBytes)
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

juce::AudioProcessorEditor* EvryProcessor::createEditor() { return new EvryEditor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new EvryProcessor(); }
