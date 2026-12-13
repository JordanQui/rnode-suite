#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <chrono>
#include <map>

using namespace juce;

AudioProcessorValueTreeState::ParameterLayout EmsProcessor::layout()
{
  AudioProcessorValueTreeState::ParameterLayout l;
  for (const auto& d : ems::paramList())
  {
    const ParameterID id{d.id, 1};
    switch (d.kind)
    {
    case ems::ParamDesc::Dial:
      l.add(std::make_unique<AudioParameterFloat>(id, d.name, NormalisableRange<float>(d.lo, d.hi, 0.01f), d.def,
          AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) { return String(std::abs(v) < 0.005f ? 0.f : v, 2); })));
      break;
    case ems::ParamDesc::Float:
      if (d.id == "volume")   // 0.5 dB / step, 70 = 0 dB, 0 = mute (Engine.h)
        l.add(std::make_unique<AudioParameterFloat>(id, d.name, NormalisableRange<float>(d.lo, d.hi, 0.5f), d.def,
            AudioParameterFloatAttributes().withLabel("dB").withStringFromValueFunction([](float v, int) {
              return v <= 0.f ? String("Off") : String((v - 70.f) * 0.5f, 1) + " dB"; })));
      else
        l.add(std::make_unique<AudioParameterFloat>(id, d.name, NormalisableRange<float>(d.lo, d.hi, 0.01f), d.def,
            AudioParameterFloatAttributes().withAutomatable(d.automatable)
                .withStringFromValueFunction([](float v, int) { return String(std::abs(v) < 0.005f ? 0.f : v, 2); })));
      break;
    case ems::ParamDesc::Int:
      l.add(std::make_unique<AudioParameterInt>(id, d.name, int(d.lo), int(d.hi), int(d.def),
          AudioParameterIntAttributes().withAutomatable(d.automatable)));
      break;
    case ems::ParamDesc::Choice:
    {
      StringArray c;
      for (const auto& s : d.choices) c.add(s);
      l.add(std::make_unique<AudioParameterChoice>(id, d.name, c, int(d.def),
          AudioParameterChoiceAttributes().withAutomatable(d.automatable)));
      break;
    }
    }
  }
  return l;
}

EmsProcessor::EmsProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", AudioChannelSet::stereo(), false)
                         .withOutput("Output", AudioChannelSet::stereo(), true)),
      state(*this, nullptr, "EMS", layout())
{
  const auto& defs = ems::paramList();
  for (const auto& d : defs) raw.push_back(state.getRawParameterValue(d.id));
  nKnobs = ems::kNumKnobs;
  iGlobal = nKnobs;
  iPin = iGlobal + 7;
  iCtl = iPin + ems::kRows * ems::kCols;
  iExt = iCtl + ems::kNumCtl * ems::kCtlSlots * 2;
  jassert(defs[size_t(iPin)].id == "pin01A" && defs[size_t(iExt)].id == "env2Trig" && iExt + 2 == int(defs.size()));
  const auto& sl = ems::stateSlots().list;
  nSlots = sl.size();
  slots = std::make_unique<std::atomic<float>[]>(nSlots);
  for (size_t i = 0; i < nSlots; ++i) slots[i].store(sl[i].def);
  if (presets.size() > 0) loadPreset(0);
}

bool EmsProcessor::isBusesLayoutSupported(const BusesLayout& l) const
{
  const auto out = l.getMainOutputChannelSet();
  if (out != AudioChannelSet::stereo() && out != AudioChannelSet::mono()) return false;
  const auto in = l.getMainInputChannelSet();
  return in.isDisabled() || in == AudioChannelSet::stereo() || in == AudioChannelSet::mono();
}

void EmsProcessor::prepareToPlay(double sr, int block)
{
  rate = sr;
  pullParameters();
  engine.prepare(sr, block);
  engine.allNotesOff();
  polyPressure.fill(0.f);
  latency = -1;
}

void EmsProcessor::pullParameters()
{
  auto& p = engine.prog;
  for (int k = 0; k < nKnobs; ++k) p.knob[k] = raw[size_t(k)]->load();
  float* g[7] = {&p.volume, &p.bendRange, &p.keyOctave, &p.trigMode, &p.profile, &p.seed, &p.quality};
  for (int i = 0; i < 7; ++i) *g[i] = raw[size_t(iGlobal + i)]->load();
  const auto& ss = ems::stateSlots();
  for (int r = 0; r < ems::kXRows; ++r)
    for (int c = 0; c < ems::kXCols; ++c)
    {
      const float v = ems::isAksPin(r, c) ? raw[size_t(iPin + r * ems::kCols + c)]->load()
                                          : slots[size_t(ss.pin[r][c])].load(std::memory_order_relaxed);
      p.pin[r][c] = uint8_t(int(v + 0.5f));
      p.pinAmt[r][c] = slots[size_t(ss.amt[r][c])].load(std::memory_order_relaxed);
    }
  p.env2Trig = raw[size_t(iExt)]->load();
  p.env3Trig = raw[size_t(iExt + 1)]->load();
  int i = iCtl;
  for (int s = 0; s < ems::kNumCtl; ++s)
    for (int n = 0; n < ems::kCtlSlots; ++n)
    {
      p.ctlDest[s][n] = raw[size_t(i++)]->load();
      p.ctlAmt[s][n] = raw[size_t(i++)]->load();
    }
}

void EmsProcessor::handleMidi(const MidiMessage& m)
{
  if (m.isNoteOn())
  {
    engine.noteOn(m.getNoteNumber(), m.getFloatVelocity());
    heldNote.store(m.getNoteNumber(), std::memory_order_relaxed);
  }
  else if (m.isNoteOff())
  {
    engine.noteOff(m.getNoteNumber());
    polyPressure[size_t(m.getNoteNumber())] = 0.f;
  }
  else if (m.isAllNotesOff() || m.isAllSoundOff())
  {
    engine.allNotesOff();
    polyPressure.fill(0.f);
    heldNote.store(-1, std::memory_order_relaxed);
  }
  else if (m.isPitchWheel())
    engine.pitchBend(float(m.getPitchWheelValue() - 8192) / 8192.f);
  else if (m.isController() && m.getControllerNumber() == 1)
    engine.modWheel(float(m.getControllerValue()) / 127.f);
  else if (m.isController() && m.getControllerNumber() == 2)   // breath: matrix row 36
    engine.breathCtl(float(m.getControllerValue()) / 127.f);
  else if (m.isController() && m.getControllerNumber() == 4)   // foot: matrix row 37
    engine.footCtl(float(m.getControllerValue()) / 127.f);
  else if (m.isChannelPressure())
    engine.aftertouch(float(m.getChannelPressureValue()) / 127.f);
  else if (m.isAftertouch())
  {
    // poly pressure: the highest held key's pressure (Params.h, row 16)
    polyPressure[size_t(m.getNoteNumber())] = float(m.getAfterTouchValue()) / 127.f;
    engine.aftertouch(*std::max_element(polyPressure.begin(), polyPressure.end()));
  }
}

void EmsProcessor::processBlock(AudioBuffer<float>& buffer, MidiBuffer& midi)
{
  ScopedNoDenormals noDenormals;
  const auto t0 = std::chrono::steady_clock::now();
  const int n = buffer.getNumSamples();
  if (n == 0) return;
  pullParameters();
  keyboard.processNextMidiBuffer(midi, 0, n, true);

  // host input (input amplifiers), then the output buffer is overwritten
  const int inCh = getTotalNumInputChannels();
  const float* inL = inCh > 0 ? buffer.getReadPointer(0) : nullptr;
  const float* inR = inCh > 1 ? buffer.getReadPointer(1) : inL;
  // the engine reads the input block before writing: render into local blocks
  float outL[256], outR[256];
  int pos = 0;
  auto render = [&](int end) {
    while (pos < end)
    {
      const int m = std::min(end - pos, 256);
      engine.process(inL ? inL + pos : nullptr, inR ? inR + pos : nullptr, outL, outR, m);
      const int chans = buffer.getNumChannels();
      if (chans > 1)
      {
        std::copy(outL, outL + m, buffer.getWritePointer(0, pos));
        std::copy(outR, outR + m, buffer.getWritePointer(1, pos));
      }
      else
        for (int i = 0; i < m; ++i) buffer.getWritePointer(0, pos)[i] = 0.5f * (outL[i] + outR[i]);
      for (int i = 0; i < m; ++i)
        if ((scopeDecim++ & 1) == 0)
        {
          const int w = scopePos.load(std::memory_order_relaxed);
          scope[size_t(w) & (kScopeSize - 1)].store(0.5f * (outL[i] + outR[i]), std::memory_order_relaxed);
          scopePos.store((w + 1) & (kScopeSize - 1), std::memory_order_relaxed);
        }
      pos += m;
    }
  };
  for (const auto meta : midi)
  {
    render(jlimit(pos, n, meta.samplePosition));
    handleMidi(meta.getMessage());
  }
  render(n);
  for (int c = 2; c < buffer.getNumChannels(); ++c) buffer.clear(c, 0, n);
  midi.clear();

  if (const int lat = engine.latencySamples(); lat != latency)
  {
    latency = lat;
    setLatencySamples(lat);
  }
  const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  const float load = float(secs * rate / n);
  cpuLoad.store(cpuLoad.load(std::memory_order_relaxed) * 0.9f + 0.1f * load, std::memory_order_relaxed);
}

// ------------------------------------------------------------------ presets
bool EmsProcessor::isInstrumentParam(const std::string& id) { return id == "profile" || id == "seed"; }

std::vector<float> EmsProcessor::currentValues() const
{
  std::vector<float> v(raw.size() + nSlots);
  for (size_t i = 0; i < raw.size(); ++i) v[i] = raw[i]->load();
  for (size_t i = 0; i < nSlots; ++i) v[raw.size() + i] = slots[i].load();
  return v;
}

void EmsProcessor::loadValues(const std::vector<float>& values)
{
  const auto& defs = ems::paramList();
  for (size_t i = 0; i < defs.size() && i < values.size(); ++i)
    if (isInstrumentParam(defs[i].id)) continue;   // the analog profile belongs to the instance
    else if (auto* p = state.getParameter(defs[i].id))
    {
      const float norm = p->convertTo0to1(values[i]);
      if (std::abs(p->getValue() - norm) > 1e-6f) p->setValueNotifyingHost(norm);
    }
  const auto& sl = ems::stateSlots().list;
  for (size_t i = 0; i < nSlots; ++i)
    slots[i].store(raw.size() + i < values.size() ? values[raw.size() + i] : sl[i].def);
  ++slotsChanged;
}

int EmsProcessor::getPin(int r, int c) const
{
  if (ems::isAksPin(r, c)) return int(raw[size_t(iPin + r * ems::kCols + c)]->load() + 0.5f);
  return int(slots[size_t(ems::stateSlots().pin[r][c])].load() + 0.5f);
}

void EmsProcessor::setPin(int r, int c, int v)
{
  if (ems::isAksPin(r, c))
  {
    auto* p = state.getParameter(ems::pinId(r, c));
    p->beginChangeGesture();
    p->setValueNotifyingHost(p->convertTo0to1(float(v)));
    p->endChangeGesture();
    return;
  }
  slots[size_t(ems::stateSlots().pin[r][c])].store(float(v));
  ++slotsChanged;
}

float EmsProcessor::getPinAmount(int r, int c) const { return slots[size_t(ems::stateSlots().amt[r][c])].load(); }

void EmsProcessor::setPinAmount(int r, int c, float a)
{
  slots[size_t(ems::stateSlots().amt[r][c])].store(jlimit(-1.f, 1.f, a));
  ++slotsChanged;
}

void EmsProcessor::loadPreset(int index)
{
  std::vector<float> v;
  if (!presets.copyValues(index, v)) return;
  loadValues(v);
  loadedValues = v;
  currentProgram.store(index);
  state.state.setProperty("preset", presets.nameOf(index), nullptr);
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

int EmsProcessor::savePreset(const String& name)
{
  const auto v = currentValues();
  if (presets.save(name, v) == File()) return -1;
  const int idx = presets.indexOf(name, true);
  if (idx >= 0)
  {
    currentProgram.store(idx);
    loadedValues = v;
  }
  return idx;
}

bool EmsProcessor::replacePreset(int index)
{
  const auto v = currentValues();
  if (!presets.overwrite(index, v)) return false;
  loadedValues = v;
  return true;
}

bool EmsProcessor::deletePreset(int index)
{
  if (!presets.remove(index)) return false;
  currentProgram.store(jlimit(0, std::max(0, presets.size() - 1), index));
  loadedValues.clear();
  return true;
}

bool EmsProcessor::isPresetModified() const
{
  if (loadedValues.size() != raw.size() + nSlots) return true;
  const auto& defs = ems::paramList();
  for (size_t i = 0; i < raw.size(); ++i)
    if (!isInstrumentParam(defs[i].id) && std::abs(raw[i]->load() - loadedValues[i]) > 1e-4f) return true;
  for (size_t i = 0; i < nSlots; ++i)
    if (std::abs(slots[i].load() - loadedValues[raw.size() + i]) > 1e-4f) return true;
  return false;
}

// ------------------------------------------------------------------- state
AudioProcessorEditor* EmsProcessor::createEditor() { return new EmsEditor(*this); }

void EmsProcessor::getStateInformation(MemoryBlock& b)
{
  auto s = state.copyState();
  s.setProperty("program", currentProgram.load(), nullptr);
  // state slots that differ from their default: "id=value;..."
  String ext;
  const auto& sl = ems::stateSlots().list;
  for (size_t i = 0; i < nSlots; ++i)
    if (const float v = slots[i].load(); std::abs(v - sl[i].def) > 1e-6f) ext << sl[i].id << "=" << v << ";";
  s.setProperty("slots", ext, nullptr);
  if (auto xml = s.createXml()) copyXmlToBinary(*xml, b);
}

void EmsProcessor::setStateInformation(const void* data, int bytes)
{
  if (auto xml = getXmlFromBinary(data, bytes))
    if (xml->hasTagName(state.state.getType()))
    {
      auto t = ValueTree::fromXml(*xml);
      const int prog = t.getProperty("program", 0);
      const auto& sl = ems::stateSlots().list;
      std::map<String, size_t> index;
      for (size_t i = 0; i < nSlots; ++i)
      {
        index[String(sl[i].id)] = i;
        slots[i].store(sl[i].def);
      }
      for (const auto& item : StringArray::fromTokens(t.getProperty("slots", "").toString(), ";", ""))
        if (const auto it = index.find(item.upToFirstOccurrenceOf("=", false, false)); it != index.end())
          slots[it->second].store(jlimit(sl[it->second].lo, sl[it->second].hi,
                                         item.fromFirstOccurrenceOf("=", false, false).getFloatValue()));
      ++slotsChanged;
      t.removeProperty("slots", nullptr);
      state.replaceState(t);
      currentProgram.store(jlimit(0, std::max(0, presets.size() - 1), prog));
      presets.copyValues(currentProgram.load(), loadedValues);
    }
}

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new EmsProcessor(); }
