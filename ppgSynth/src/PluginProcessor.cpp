#include "PluginProcessor.h"

#include "../../common/dsp/Halfband.h"

#include "PluginEditor.h"
#include "dsp/Presets.h"

using namespace ppg;

PpgProcessor::PpgProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "PPGSYNTH", createLayout())
{
  const auto& defs = paramDefs();
  for (const auto& d : defs)
  {
    raw.push_back(apvts.getRawParameterValue(d.id));
    paramObjs.push_back(apvts.getParameter(d.id));
    // Analog Character has no host parameter: always 100 (see createLayout)
    jassert((raw.back() != nullptr && paramObjs.back() != nullptr) || paramObjs.size() == size_t(analog) + 1);
  }
  rebuildTuning();
  rebuildBank(true); // the engine always has a table, even before the first timer tick
  startTimerHz(30);
}

PpgProcessor::~PpgProcessor()
{
  stopTimer();
  cancelPendingUpdate();
}

// ===========================================================================
// Parameters
// ===========================================================================

juce::AudioProcessorValueTreeState::ParameterLayout PpgProcessor::createLayout()
{
  juce::AudioProcessorValueTreeState::ParameterLayout layout;
  const auto& defs = paramDefs();
  for (size_t i = 0; i < defs.size(); ++i)
  {
    // always fully analog: the engine keeps the default (100), no host parameter
    if (int(i) == analog) continue;
    const auto& d = defs[i];
    const int id = int(i);
    const juce::ParameterID pid{d.id, 1};
    if (d.fmt == kChoice)
    {
      juce::StringArray items;
      for (const auto& c : d.choices) items.add(c);
      layout.add(std::make_unique<juce::AudioParameterChoice>(pid, d.name, items, int(d.def - d.min)));
    }
    else if (d.stepped)
    {
      auto attrs = juce::AudioParameterIntAttributes()
                       .withStringFromValueFunction([id](int v, int) { return juce::String(valueToText(id, double(v))); })
                       .withValueFromStringFunction([](const juce::String& s) { return s.getIntValue(); });
      layout.add(std::make_unique<juce::AudioParameterInt>(pid, d.name, int(d.min), int(d.max), int(d.def), attrs));
    }
    else
    {
      auto attrs = juce::AudioParameterFloatAttributes()
                       .withStringFromValueFunction([id](float v, int) { return juce::String(valueToText(id, double(v))); })
                       .withValueFromStringFunction([](const juce::String& s) { return s.getFloatValue(); });
      layout.add(std::make_unique<juce::AudioParameterFloat>(pid, d.name, juce::NormalisableRange<float>(float(d.min), float(d.max)),
                                                             float(d.def), attrs));
    }
  }
  return layout;
}

double PpgProcessor::get(int id) const
{
  auto* p = param(id);
  if (p == nullptr) return paramDefs()[size_t(id)].def;
  return double(p->convertFrom0to1(p->getValue()));
}

void PpgProcessor::set(int id, double value)
{
  auto* p = param(id);
  if (p == nullptr) return;
  p->beginChangeGesture();
  p->setValueNotifyingHost(p->convertTo0to1(float(value)));
  p->endChangeGesture();
}

bool PpgProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
  return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

// Told to the host so that it lines the track up with the others: the decimation filters of the oversampled engine are linear phase. Message thread.
void PpgProcessor::reportLatency()
{
  if (getSampleRate() > 0.0) setLatencySamples(juce::roundToInt(rnode::decimationDelay(rnode::oversamplingFactor(getSampleRate(), juce::roundToInt(raw[size_t(ppg::oversampling)]->load())))));
}

void PpgProcessor::prepareToPlay(double sampleRate, int)
{
  for (size_t i = 0; i < raw.size(); ++i)
    if (raw[i] != nullptr) engine.setParam(int(i), raw[i]->load());
  engine.prepare(sampleRate);
  scratchL.assign(kScratch, 0.0);
  scratchR.assign(kScratch, 0.0);
  reportLatency();
}

// ===========================================================================
// Wavetables
// ===========================================================================

void PpgProcessor::rebuildBank(bool force)
{
  const int t = juce::jlimit(0, kNumTables - 1, juce::roundToInt(get(wavetable)));
  const bool user = t == kTableUser;
  if (!force && t == builtTable && (!user || userVersion == builtUserVersion)) return;
  builtTable = t;
  builtUserVersion = userVersion;

  RawTable rt;
  if (user && userValid) rt = userTable;
  else if (user)
  {
    // no table imported yet: a plain sawtooth -> square table stands in
    rt = factoryTable(3);
    rt.name = "User (empty)";
  }
  else rt = factoryTable(t);
  auto b = buildBank(rt);
  b->tableIndex = t;
  b->userVersion = userVersion;
  b->seq = ++seqCounter;
  WaveBank* rawPtr = b.get();
  pool.push_back(std::move(b));
  // a bank the audio thread never took can go right away
  if (WaveBank* old = pending.exchange(rawPtr))
    pool.erase(std::remove_if(pool.begin(), pool.end(), [old](const auto& u) { return u.get() == old; }), pool.end());
  ++bankCounter;
  collectGarbage();
}

// frees the banks older than the one the audio thread plays
void PpgProcessor::collectGarbage()
{
  const auto inUse = inUseSeq.load();
  if (pool.size() < 2) return;
  pool.erase(std::remove_if(pool.begin(), pool.end() - 1, [inUse](const auto& u) { return u->seq < inUse; }),
             pool.end() - 1);
}

bool PpgProcessor::setUserTable(const RawTable& t)
{
  userTable = t;
  userValid = true;
  ++userVersion;
  if (juce::roundToInt(get(wavetable)) != kTableUser) set(wavetable, double(kTableUser));
  rebuildBank(true);
  return true;
}

bool PpgProcessor::importWavetable(const juce::File& f)
{
  juce::AudioFormatManager fm;
  fm.registerBasicFormats();
  std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(f));
  if (reader == nullptr)
  {
    lastImportError = f.getFileName() + ": unreadable audio file";
    return false;
  }
  const auto len = juce::jmin<juce::int64>(reader->lengthInSamples, 2048 * 256);
  juce::AudioBuffer<float> buf(int(reader->numChannels), int(len)); // the reader is 32 bit
  reader->read(&buf, 0, int(len), 0, true, true);
  std::vector<double> mono(size_t(len), 0.0);
  for (int c = 0; c < buf.getNumChannels(); ++c)
    for (int i = 0; i < int(len); ++i) mono[size_t(i)] += double(buf.getSample(c, i)) / double(buf.getNumChannels());
  RawTable t;
  std::string err;
  if (!tableFromAudio(mono.data(), mono.size(), f.getFileNameWithoutExtension().toStdString(), t, err))
  {
    lastImportError = f.getFileName() + ": " + juce::String(err);
    return false;
  }
  lastImportError = {};
  return setUserTable(t);
}

// 64 waves x 128 points, 16 bit, base64
juce::String PpgProcessor::encodeTable(const RawTable& t)
{
  juce::MemoryBlock mb(size_t(kWavesPerTable * kWavePoints * 2));
  auto* d = static_cast<juce::int16*>(mb.getData());
  for (int w = 0; w < kWavesPerTable; ++w)
    for (int n = 0; n < kWavePoints; ++n)
      d[w * kWavePoints + n] =
          juce::int16(juce::jlimit(-32767, 32767, juce::roundToInt(t.waves[size_t(w)][size_t(n)] * 32767.f)));
  return mb.toBase64Encoding();
}

bool PpgProcessor::decodeTable(const juce::String& s, const juce::String& name, RawTable& out)
{
  juce::MemoryBlock mb;
  if (s.isEmpty() || !mb.fromBase64Encoding(s) || mb.getSize() != size_t(kWavesPerTable * kWavePoints * 2)) return false;
  const auto* d = static_cast<const juce::int16*>(mb.getData());
  out = RawTable{};
  out.name = name.toStdString();
  for (int w = 0; w < kWavesPerTable; ++w)
    for (int n = 0; n < kWavePoints; ++n) out.waves[size_t(w)][size_t(n)] = double(d[w * kWavePoints + n]) / 32767.0;
  return true;
}

juce::String PpgProcessor::userTableText() const
{
  return userValid && juce::roundToInt(get(wavetable)) == kTableUser ? encodeTable(userTable) : juce::String();
}

// ===========================================================================
// Microtuning (as in evoPlugin)
// ===========================================================================

void PpgProcessor::setScala(const juce::String& scl, const juce::String& kbm)
{
  if (scl == sclText && kbm == kbmTextValue) return;
  sclText = scl;
  kbmTextValue = kbm;
  ++sclVersion;
  rebuildTuning();
}

void PpgProcessor::rebuildTuning()
{
  const int sys = juce::roundToInt(get(tuning)), root = juce::roundToInt(get(tuningRoot));
  if (sys == builtSystem && root == builtRoot && sclVersion == builtSclVersion) return;
  builtSystem = sys;
  builtRoot = root;
  builtSclVersion = sclVersion;
  TuningTable table;
  tuningResult = buildTuning(sys, root, sclText.toStdString(), kbmTextValue.toStdString(), table);
  {
    const juce::SpinLock::ScopedLockType l(tuningLock);
    pendingTable = table;
  }
  ++tableVersion;
  ++tuningInfoCounter;
}

void PpgProcessor::timerCallback()
{
  reportLatency();
  rebuildTuning();
  rebuildBank();
  collectGarbage();
}

// ===========================================================================
// Audio
// ===========================================================================

void PpgProcessor::handleMidi(const juce::MidiMessage& m)
{
  const int ch = juce::jlimit(0, 15, m.getChannel() - 1);
  if (m.isNoteOn()) engine.noteOn(ch, m.getNoteNumber(), double(m.getFloatVelocity()));
  else if (m.isNoteOff()) engine.noteOff(ch, m.getNoteNumber());
  else if (m.isPitchWheel()) engine.pitchBend(ch, double(m.getPitchWheelValue() - 8192) / 8192.0);
  else if (m.isController()) engine.controller(ch, m.getControllerNumber(), double(m.getControllerValue()) / 127.0);
  else if (m.isChannelPressure()) engine.channelPressure(ch, double(m.getChannelPressureValue()) / 127.0);
  else if (m.isAftertouch()) engine.polyPressure(ch, m.getNoteNumber(), double(m.getAfterTouchValue()) / 127.0);
  else if (m.isAllNotesOff() || m.isAllSoundOff()) engine.allNotesOff();
}

void PpgProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) { processAudio(buffer, midi); }
void PpgProcessor::processBlock(juce::AudioBuffer<double>& buffer, juce::MidiBuffer& midi) { processAudio(buffer, midi); }

// 64 bit host: straight into the buffer
template <>
void PpgProcessor::render<double>(double* L, double* R, int n)
{
  engine.process(L, R, n);
}

// 32 bit host: the engine renders into a double scratch, rounded once at the end
template <>
void PpgProcessor::render<float>(float* L, float* R, int n)
{
  if (scratchL.size() < kScratch)
  {
    scratchL.assign(kScratch, 0.0); // prepareToPlay not called (should not happen)
    scratchR.assign(kScratch, 0.0);
  }
  for (int done = 0; done < n;)
  {
    const int m = std::min(n - done, int(kScratch));
    engine.process(scratchL.data(), scratchR.data(), m);
    for (int i = 0; i < m; ++i) L[done + i] = float(scratchL[size_t(i)]);
    if (R != L)
      for (int i = 0; i < m; ++i) R[done + i] = float(scratchR[size_t(i)]);
    done += m;
  }
}

template <typename T>
void PpgProcessor::processAudio(juce::AudioBuffer<T>& buffer, juce::MidiBuffer& midi)
{
  juce::ScopedNoDenormals noDenormals;
  const int n = buffer.getNumSamples();
  keyboardState.processNextMidiBuffer(midi, 0, n, true);
  for (size_t i = 0; i < raw.size(); ++i)
    if (raw[i] != nullptr) engine.setParam(int(i), raw[i]->load(std::memory_order_relaxed));

  // a new wavetable bank from the message thread
  if (WaveBank* b = pending.exchange(nullptr))
  {
    engine.setWaveBank(b);
    inUseSeq.store(b->seq);
  }

  // tuning table: MTS-ESP read live, the others come from the message thread
  const bool mtsOn = juce::roundToInt(engine.getParam(tuning)) == kTunMtsEsp;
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

  // tempo / song position (arpeggiator, LFO sync)
  bool playing = false;
  double bpm = 120.0, ppq = 0.0;
  if (auto* ph = getPlayHead())
    if (auto info = ph->getPosition())
    {
      playing = info->getIsPlaying();
      if (auto b = info->getBpm()) bpm = *b;
      if (auto q = info->getPpqPosition()) ppq = *q;
    }
  engine.setTransport(playing, bpm, ppq);

  T* L = buffer.getWritePointer(0);
  T* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : L;
  int pos = 0;
  for (const auto meta : midi)
  {
    const int at = juce::jlimit(0, n, meta.samplePosition);
    if (at > pos)
    {
      render(L + pos, R + pos, at - pos);
      pos = at;
    }
    const auto m = meta.getMessage();
    if (m.isProgramChange()) programChangeFromMidi(bankMsb.load() * 128 + m.getProgramChangeNumber());
    else if (m.isController() && m.getControllerNumber() == 0) bankMsb = m.getControllerValue();
    else if (m.isSysEx()) mts.parseSysEx(m.getRawData(), m.getRawDataSize());
    else if (mtsOn && m.isNoteOn() && mts.shouldFilterNote(m.getNoteNumber(), ml::MTSTuning::kNoChannel))
      continue;
    else handleMidi(m);
  }
  if (pos < n) render(L + pos, R + pos, n - pos);
}

// ===========================================================================
// Programs
// ===========================================================================

const juce::String PpgProcessor::getProgramName(int index)
{
  return index >= 0 && index < presets.size() ? presets.nameOf(index) : juce::String("-");
}

void PpgProcessor::setCurrentProgram(int index)
{
  if (index < 0 || index >= presets.size() || index == currentProgram.load()) return;
  if (juce::MessageManager::existsAndIsCurrentThread()) loadProgram(index);
  else
  {
    pendingProgram = index;
    triggerAsyncUpdate();
  }
}

void PpgProcessor::programChangeFromMidi(int index)
{
  pendingProgram = index;
  triggerAsyncUpdate();
}

void PpgProcessor::handleAsyncUpdate()
{
  const int p = pendingProgram.exchange(-1);
  if (p >= 0 && p < presets.size()) loadProgram(p);
}

void PpgProcessor::initSound()
{
  const auto& defs = paramDefs();
  for (size_t i = 0; i < defs.size(); ++i)
    if (!isPerformanceSetting(int(i))) set(int(i), defs[i].def);
  rebuildTuning();
  rebuildBank();
}

void PpgProcessor::loadProgram(int index)
{
  PpgPreset pr;
  if (!presets.copy(index, pr)) return;
  for (size_t i = 0; i < pr.values.size(); ++i)
    if (!isPerformanceSetting(int(i))) set(int(i), pr.values[i]);
  if (juce::roundToInt(pr.values[size_t(tuning)]) == kTunScala && pr.scl.isNotEmpty()) setScala(pr.scl, pr.kbm);
  RawTable t;
  if (decodeTable(pr.table, pr.tableName, t))
  {
    userTable = t;
    userValid = true;
    ++userVersion;
  }
  currentProgram = index;
  rebuildTuning();
  rebuildBank(); // right away: a host may render just after a program change
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

std::vector<double> PpgProcessor::captureValues() const
{
  std::vector<double> v(paramDefs().size());
  for (size_t i = 0; i < v.size(); ++i) v[i] = get(int(i));
  return v;
}

int PpgProcessor::savePreset(const juce::String& name)
{
  if (name.trim().isEmpty()) return -1;
  const bool scala = juce::roundToInt(get(tuning)) == kTunScala;
  if (presets.save(name, captureValues(), userTableText(), userTableName(), scala ? sclText : juce::String(),
                   scala ? kbmTextValue : juce::String())
      == juce::File())
    return -1;
  const int index = presets.indexOf(name.trim(), true);
  if (index >= 0)
  {
    currentProgram = index;
    updateHostDisplay(ChangeDetails().withProgramChanged(true));
  }
  return index;
}

bool PpgProcessor::replacePreset(int index)
{
  const bool scala = juce::roundToInt(get(tuning)) == kTunScala;
  if (!presets.overwrite(index, captureValues(), userTableText(), userTableName(), scala ? sclText : juce::String(),
                         scala ? kbmTextValue : juce::String()))
    return false;
  currentProgram = index;
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
  return true;
}

bool PpgProcessor::deletePreset(int index)
{
  if (presets.isFactory(index) || !presets.remove(index)) return false;
  currentProgram = juce::jlimit(0, std::max(0, presets.size() - 1), index - 1);
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
  return true;
}

bool PpgProcessor::isPresetModified() const
{
  PpgPreset pr;
  if (!presets.copy(currentProgram.load(), pr)) return false;
  const auto& defs = paramDefs();
  for (size_t i = 0; i < defs.size(); ++i)
    if (param(int(i)) != nullptr && !isPerformanceSetting(int(i)) && std::abs(get(int(i)) - pr.values[i]) > 1e-3 * (defs[i].max - defs[i].min))
      return true;
  if (juce::roundToInt(get(tuning)) == kTunScala && (pr.scl != sclText || pr.kbm != kbmTextValue)) return true;
  return false;
}

// ===========================================================================
// State: parameters + User wavetable + Scala
// ===========================================================================

void PpgProcessor::getStateInformation(juce::MemoryBlock& destData)
{
  auto state = apvts.copyState();
  state.setProperty("presetName", presets.nameOf(currentProgram.load()), nullptr);
  state.setProperty("scl", sclText, nullptr);
  state.setProperty("kbm", kbmTextValue, nullptr);
  state.setProperty("userTable", userValid ? encodeTable(userTable) : juce::String(), nullptr);
  state.setProperty("userTableName", userTableName(), nullptr);
  if (auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

void PpgProcessor::setStateInformation(const void* data, int sizeInBytes)
{
  auto xml = getXmlFromBinary(data, sizeInBytes);
  if (xml == nullptr || !xml->hasTagName(apvts.state.getType())) return;
  auto state = juce::ValueTree::fromXml(*xml);
  const auto name = state.getProperty("presetName").toString();
  setScala(state.getProperty("scl").toString(), state.getProperty("kbm").toString());
  RawTable t;
  if (decodeTable(state.getProperty("userTable").toString(), state.getProperty("userTableName").toString(), t))
  {
    userTable = t;
    userValid = true;
    ++userVersion;
  }
  apvts.replaceState(state);
  rebuildTuning();
  rebuildBank(); // built right away: a host may render offline just after restoring
  if (const int index = presets.indexOf(name); index >= 0) currentProgram = index;
}

juce::AudioProcessorEditor* PpgProcessor::createEditor() { return new PpgEditor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PpgProcessor(); }
