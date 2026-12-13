#include "PluginProcessor.h"

#include "../../common/dsp/Halfband.h"

#include "PluginEditor.h"

// The sequencer is not exposed (not wanted in the plug-in): its parameters
// stay at their defaults (sequencer off) inside the engine. Neither is the
// Analog Character: the synth is always fully analog (default, 100).
bool EvoProcessor::isHidden(const evo::ParamDef& d)
{
  static const char* hidden[] = {"bpm", "clockDiv", "trigMode", "s1Dest", "s2Dest", "s3Dest", "s4Dest",
                                 "o3ShapeSeq", "o4ShapeSeq", "analog"};
  if (d.id.rfind("seq", 0) == 0) return true; // seqOn + 64 steps
  for (auto* h : hidden)
    if (d.id == h) return true;
  return false;
}

EvoProcessor::EvoProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "EVOLVER", createLayout())
{
  const auto& defs = evo::paramDefs();
  for (size_t i = 0; i < defs.size(); ++i)
    if (auto* v = apvts.getRawParameterValue(defs[i].id))
    {
      bindings.emplace_back(int(i), v);
      paramObjs.emplace_back(int(i), apvts.getParameter(defs[i].id));
    }
  rebuildTuning();
  startTimerHz(15);
}

EvoProcessor::~EvoProcessor()
{
  stopTimer();
  cancelPendingUpdate();
}

int EvoProcessor::paramInt(int id) const
{
  if (auto* prm = apvts.getParameter(evo::paramDefs()[size_t(id)].id))
    return juce::roundToInt(prm->convertFrom0to1(prm->getValue()));
  return evo::paramDefs()[size_t(id)].def;
}

// ===========================================================================
// Microtuning
// ===========================================================================

void EvoProcessor::setScala(const juce::String& scl, const juce::String& kbm)
{
  if (scl == sclText && kbm == kbmTextValue) return;
  sclText = scl;
  kbmTextValue = kbm;
  ++sclVersion;
  rebuildTuning();
}

// message thread: (re)computes the tuning table when its settings change
void EvoProcessor::rebuildTuning()
{
  const int sys = paramInt(evo::tuning), root = paramInt(evo::tuningRoot);
  if (sys == builtSystem && root == builtRoot && sclVersion == builtSclVersion) return;
  builtSystem = sys;
  builtRoot = root;
  builtSclVersion = sclVersion;
  evo::TuningTable table;
  tuningResult = evo::buildTuning(sys, root, sclText.toStdString(), kbmTextValue.toStdString(), table);
  {
    const juce::SpinLock::ScopedLockType l(tuningLock);
    pendingTable = table;
  }
  ++tableVersion;
  ++tuningInfoCounter;
}

void EvoProcessor::timerCallback()
{
  rebuildTuning();
  reportLatency();
}

juce::AudioProcessorValueTreeState::ParameterLayout EvoProcessor::createLayout()
{
  juce::AudioProcessorValueTreeState::ParameterLayout layout;
  for (const auto& d : evo::paramDefs())
  {
    if (isHidden(d)) continue;
    const evo::ParamDef def = d;
    auto attrs = juce::AudioParameterIntAttributes()
                     .withStringFromValueFunction([def](int v, int) { return juce::String(evo::valueToText(def, v)); })
                     .withValueFromStringFunction([def](const juce::String& s) {
                       for (int v = def.min; v <= def.max; ++v)
                         if (s.equalsIgnoreCase(juce::String(evo::valueToText(def, v)))) return v;
                       return s.getIntValue();
                     });
    layout.add(std::make_unique<juce::AudioParameterInt>(juce::ParameterID{d.id, 1}, d.name, d.min, d.max,
                                                         d.def, attrs));
  }
  return layout;
}

bool EvoProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
  return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

// Told to the host so that it lines the track up with the others: the decimation filters of the oversampled engine are linear phase. Message thread.
void EvoProcessor::reportLatency()
{
  if (getSampleRate() > 0.0) setLatencySamples(juce::roundToInt(rnode::decimationDelay(rnode::oversamplingFactor(getSampleRate(), paramInt(evo::oversampling)))));
}

void EvoProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
  engine.prepare(sampleRate);
  // the 64-bit path renders through this buffer in chunks, so a host that
  // sends larger blocks than announced never makes it allocate
  scratch.setSize(2, juce::jmax(samplesPerBlock, 512), false, true, false);
  reportLatency();
}

void EvoProcessor::handleMidi(const juce::MidiMessage& m)
{
  const int ch = juce::jlimit(0, 15, m.getChannel() - 1);
  if (m.isNoteOn())
    engine.noteOn(ch, m.getNoteNumber(), m.getFloatVelocity());
  else if (m.isNoteOff())
    engine.noteOff(ch, m.getNoteNumber());
  else if (m.isPitchWheel())
    engine.pitchBend(ch, float(m.getPitchWheelValue() - 8192) / 8192.f);
  else if (m.isController())
    engine.controller(ch, m.getControllerNumber(), float(m.getControllerValue()) / 127.f);
  else if (m.isChannelPressure())
    engine.channelPressure(ch, float(m.getChannelPressureValue()) / 127.f);
  else if (m.isAftertouch())
    engine.polyPressure(ch, m.getNoteNumber(), float(m.getAfterTouchValue()) / 127.f);
  else if (m.isAllNotesOff() || m.isAllSoundOff())
    engine.allNotesOff();
}

void EvoProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
  float* L = buffer.getWritePointer(0);
  float* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : L;
  processCommon(buffer.getNumSamples(), midi, [&](int pos, int len) { engine.process(L + pos, R + pos, len); });
}

// 64-bit host buffers: the engine renders in float (Plaits / stmlib are
// float only, the precision-critical states are double internally) and the
// result is widened here.
void EvoProcessor::processBlock(juce::AudioBuffer<double>& buffer, juce::MidiBuffer& midi)
{
  double* L = buffer.getWritePointer(0);
  double* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : nullptr;
  float* sL = scratch.getWritePointer(0);
  float* sR = scratch.getWritePointer(1);
  const int cap = scratch.getNumSamples();
  processCommon(buffer.getNumSamples(), midi, [&](int pos, int len) {
    while (len > 0)
    {
      const int k = juce::jmin(len, cap);
      if (R != nullptr)
      {
        std::copy(R + pos, R + pos + k, sR); // the engine adds to the buffer like the float path
        std::copy(L + pos, L + pos + k, sL);
        engine.process(sL, sR, k);
        std::copy(sL, sL + k, L + pos);
        std::copy(sR, sR + k, R + pos);
      }
      else
      {
        std::copy(L + pos, L + pos + k, sL);
        engine.process(sL, sL, k);
        std::copy(sL, sL + k, L + pos);
      }
      pos += k;
      len -= k;
    }
  });
}

template <typename Render>
void EvoProcessor::processCommon(int n, juce::MidiBuffer& midi, Render&& render)
{
  juce::ScopedNoDenormals noDenormals;
  keyboardState.processNextMidiBuffer(midi, 0, n, true);

  for (auto& [id, value] : bindings)
    engine.setParam(id, value->load(std::memory_order_relaxed));

  // tuning table: MTS-ESP is read live, the others come from the message thread
  const bool mtsOn = juce::roundToInt(engine.getParam(evo::tuning)) == evo::kTunMtsEsp;
  if (mtsOn)
  {
    if ((mtsPoll++ & 1023) == 0) mts.pollMaster();
    float table[128];
    for (int nn = 0; nn < 128; ++nn)
      table[nn] = float(nn) + mts.retuneSemitones(float(nn), ml::MTSTuning::kNoChannel);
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

  bool playing = false;
  double bpm = 120.0, ppq = 0.0;
  if (auto* ph = getPlayHead())
    if (auto pos = ph->getPosition())
    {
      playing = pos->getIsPlaying();
      if (auto b = pos->getBpm()) bpm = *b;
      if (auto q = pos->getPpqPosition()) ppq = *q;
    }
  engine.setTransport(playing, bpm, ppq);

  int pos = 0;
  for (const auto meta : midi)
  {
    const int at = juce::jlimit(0, n, meta.samplePosition);
    if (at > pos)
    {
      render(pos, at - pos);
      pos = at;
    }
    const auto m = meta.getMessage();
    if (m.isProgramChange())
      programChangeRealtime(bankMsb.load() * 128 + m.getProgramChangeNumber());
    else if (m.isController() && m.getControllerNumber() == 0)
      bankSelect(m.getControllerValue());
    else if (m.isSysEx())
      mts.parseSysEx(m.getRawData(), m.getRawDataSize()); // MIDI Tuning Standard
    else if (mtsOn && m.isNoteOn() && mts.shouldFilterNote(m.getNoteNumber(), ml::MTSTuning::kNoChannel))
      continue; // key left unmapped by the MTS-ESP master
    else
      handleMidi(m);
  }
  if (pos < n) render(pos, n - pos);
}

// ===========================================================================
// Programs / presets
// ===========================================================================

// MIDI Program Change: applied immediately on the audio thread (parameters
// + engine), the host and the editor are told afterwards.
void EvoProcessor::programChangeRealtime(int index)
{
  const bool ok = presets.tryWith(index, [this](const EvoPreset& pr) {
    for (auto& [id, prm] : paramObjs)
    {
      if (isPerformanceSetting(id)) continue;
      const float v = float(pr.values[size_t(id)]);
      prm->setValue(prm->convertTo0to1(v));
      engine.setParam(id, v);
    }
  });
  if (ok)
  {
    setCurrentIndex(index);
    pendingScalaProgram = index;
    triggerAsyncUpdate();
  }
}

// Bank Select MSB (audio thread). It counts for the next program change; in
// VST3 the program change is a host parameter that says nothing when the number
// stays the same and can come before the bank, so there the bank switches at
// once, on the same program number.
void EvoProcessor::bankSelect(int bank)
{
  bankMsb = bank;
  const int index = currentIndex.load();
  if (wrapperType == wrapperType_VST3 && bank != index / kHostPrograms)
    programChangeRealtime(bank * kHostPrograms + index % kHostPrograms);
}

void EvoProcessor::handleAsyncUpdate()
{
  for (auto& [id, prm] : paramObjs) prm->setValueNotifyingHost(prm->getValue());
  const int pending = pendingScalaProgram.exchange(-1);
  if (pending >= 0 && paramInt(evo::tuning) == evo::kTunScala)
  {
    juce::String scl, kbm;
    if (presets.copyScala(pending, scl, kbm) && scl.isNotEmpty()) setScala(scl, kbm);
  }
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

// The host sees a FIXED number of programs. Hosts (VST3 in particular) convert
// the program number with the count they read when the plug-in was loaded:
// if the count changed after a save, the number coming back from the host
// pointed at another preset and the sound reverted.
int EvoProcessor::getNumPrograms() { return kHostPrograms; }

const juce::String EvoProcessor::getProgramName(int index)
{
  if (presets.size() == 0 && index == 0) return "Init";
  const auto name = presets.nameOf(currentIndex.load() / kHostPrograms * kHostPrograms + index);
  return name.isNotEmpty() ? name : juce::String("-");
}

void EvoProcessor::setCurrentProgram(int index)
{
  // hosts echo the current program back after every change: ignore it,
  // reloading would throw away what was just saved or edited
  if (index == getCurrentProgram() || index < 0 || index >= kHostPrograms) return;
  index += bankMsb.load() * kHostPrograms;
  if (index >= presets.size()) return;
  if (juce::MessageManager::existsAndIsCurrentThread()) loadPreset(index);
  else programChangeRealtime(index); // VST3 program parameter, audio thread
}

void EvoProcessor::loadPreset(int index)
{
  std::vector<int> values;
  if (!presets.copyValues(index, values)) return;
  for (auto& [id, prm] : paramObjs)
  {
    if (isPerformanceSetting(id)) continue;
    prm->setValueNotifyingHost(prm->convertTo0to1(float(values[size_t(id)])));
  }
  if (values[size_t(evo::tuning)] == evo::kTunScala)
  {
    juce::String scl, kbm;
    if (presets.copyScala(index, scl, kbm) && scl.isNotEmpty()) setScala(scl, kbm);
  }
  setCurrentIndex(index);
  rebuildTuning();
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

std::vector<int> EvoProcessor::captureValues() const
{
  const auto& defs = evo::paramDefs();
  std::vector<int> v(defs.size());
  for (size_t i = 0; i < defs.size(); ++i) v[i] = defs[i].def;
  for (auto& [id, prm] : paramObjs) v[size_t(id)] = juce::roundToInt(prm->convertFrom0to1(prm->getValue()));
  return v;
}

int EvoProcessor::savePreset(const juce::String& name)
{
  if (name.trim().isEmpty()) return -1;
  const auto values = captureValues();
  const bool scala = values[size_t(evo::tuning)] == evo::kTunScala;
  if (presets.save(name, values, scala ? sclText : juce::String(), scala ? kbmTextValue : juce::String())
      == juce::File())
    return -1;
  const int index = presets.indexOf(name.trim(), true);
  if (index >= 0)
  {
    setCurrentIndex(index);
    updateHostDisplay(ChangeDetails().withProgramChanged(true));
  }
  return index;
}

bool EvoProcessor::replacePreset(int index)
{
  const auto values = captureValues();
  const bool scala = values[size_t(evo::tuning)] == evo::kTunScala;
  if (!presets.overwrite(index, values, scala ? sclText : juce::String(), scala ? kbmTextValue : juce::String()))
    return false;
  setCurrentIndex(index);
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
  return true;
}

void EvoProcessor::initSound()
{
  const auto& defs = evo::paramDefs();
  for (auto& [id, prm] : paramObjs)
  {
    if (isPerformanceSetting(id)) continue;
    prm->beginChangeGesture();
    prm->setValueNotifyingHost(prm->convertTo0to1(float(defs[size_t(id)].def)));
    prm->endChangeGesture();
  }
  rebuildTuning();
}

bool EvoProcessor::isPresetModified() const
{
  std::vector<int> stored;
  if (!presets.copyValues(currentIndex.load(), stored)) return false;
  const auto now = captureValues();
  for (auto& [id, prm] : paramObjs)
    if (!isPerformanceSetting(id) && now[size_t(id)] != stored[size_t(id)]) return true;
  if (now[size_t(evo::tuning)] == evo::kTunScala)
  {
    juce::String scl, kbm;
    presets.copyScala(currentIndex.load(), scl, kbm);
    return scl != sclText || kbm != kbmTextValue;
  }
  return false;
}

bool EvoProcessor::deletePreset(int index)
{
  if (presets.isFactory(index) || !presets.remove(index)) return false;
  setCurrentIndex(juce::jlimit(0, std::max(0, presets.size() - 1), index - 1));
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
  return true;
}

void EvoProcessor::getStateInformation(juce::MemoryBlock& destData)
{
  auto state = apvts.copyState();
  state.setProperty("presetName", presets.nameOf(currentIndex.load()), nullptr);
  state.setProperty("scl", sclText, nullptr);
  state.setProperty("kbm", kbmTextValue, nullptr);
  if (auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

void EvoProcessor::setStateInformation(const void* data, int sizeInBytes)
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

juce::AudioProcessorEditor* EvoProcessor::createEditor() { return new EvoEditor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new EvoProcessor(); }
