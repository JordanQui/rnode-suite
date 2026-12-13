#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <chrono>

using namespace juce;

AudioProcessorValueTreeState::ParameterLayout SergeProcessor::layout()
{
  using serge::ParamDesc;
  AudioProcessorValueTreeState::ParameterLayout l;
  for (const auto& d : serge::paramList())
  {
    const ParameterID id{d.id, 1};
    switch (d.kind)
    {
    case ParamDesc::Float:
      if (d.id == "volume")   // 0.5 dB / step, 70 = 0 dB, 0 = mute (Engine.h)
        l.add(std::make_unique<AudioParameterFloat>(id, d.name, NormalisableRange<float>(d.lo, d.hi, 0.5f), d.def,
            AudioParameterFloatAttributes().withLabel("dB").withStringFromValueFunction([](float v, int) {
              return v <= 0.f ? String("Off") : String((v - 70.f) * 0.5f, 1) + " dB"; })));
      else
        // fine enough for tuning a pair of oscillators and for feedback amounts
        l.add(std::make_unique<AudioParameterFloat>(id, d.name, NormalisableRange<float>(d.lo, d.hi, 0.001f), d.def,
            AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) { return String(std::abs(v) < 0.005f ? 0.f : v, 2); })));
      break;
    case ParamDesc::Int:
      l.add(std::make_unique<AudioParameterInt>(id, d.name, int(d.lo), int(d.hi), int(d.def),
          AudioParameterIntAttributes().withAutomatable(d.automatable)));
      break;
    case ParamDesc::Choice:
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

SergeProcessor::SergeProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", AudioChannelSet::stereo(), false)
                         .withOutput("Output", AudioChannelSet::stereo(), true)),
      state(*this, nullptr, "SERGE", layout())
{
  for (const auto& d : serge::paramList()) raw.push_back(state.getRawParameterValue(d.id));
  state.addParameterListener("unit", this);
  if (presets.size() > 0) loadPreset(0);
}

SergeProcessor::~SergeProcessor()
{
  state.removeParameterListener("unit", this);
  cancelPendingUpdate();
}

bool SergeProcessor::isBusesLayoutSupported(const BusesLayout& l) const
{
  const auto out = l.getMainOutputChannelSet();
  if (out != AudioChannelSet::stereo() && out != AudioChannelSet::mono()) return false;
  const auto in = l.getMainInputChannelSet();
  return in.isDisabled() || in == AudioChannelSet::stereo() || in == AudioChannelSet::mono();
}

void SergeProcessor::prepareToPlay(double sr, int)
{
  rate = sr;
  pullParameters();
  builtUnit = int(raw[size_t(serge::numKnobs() + serge::gUnit)]->load());
  engine.prepare(sr, uint64_t(builtUnit));
  engine.allNotesOff();
  polyPressure.fill(0.f);
  latency = engine.latencySamples();
  setLatencySamples(latency);
}

// Another unit number means other component values: tables are rebuilt here, on
// the message thread, with the audio callback held.
void SergeProcessor::handleAsyncUpdate()
{
  if (rate <= 0.0 || int(raw[size_t(serge::numKnobs() + serge::gUnit)]->load()) == builtUnit) return;
  suspendProcessing(true);
  {
    const ScopedLock l(getCallbackLock());
    prepareToPlay(rate, 0);
  }
  suspendProcessing(false);
}

void SergeProcessor::pullParameters()
{
  const int n = serge::numKnobs();
  for (int i = 0; i < n; ++i) engine.knob[size_t(i)] = raw[size_t(i)]->load(std::memory_order_relaxed);
  engine.volume = raw[size_t(n + serge::gVolume)]->load();
  engine.bendRange = raw[size_t(n + serge::gBendRange)]->load();
  engine.keyOctave = raw[size_t(n + serge::gKeyOctave)]->load();
  engine.quality = int(raw[size_t(n + serge::gQuality)]->load() + 0.5f);
  if (snap.exchange(false)) engine.startProgram();
}

void SergeProcessor::handleMidi(const MidiMessage& m)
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
  else if (m.isPitchWheel()) engine.pitchBend(float(m.getPitchWheelValue() - 8192) / 8192.f);
  else if (m.isController())
  {
    const float v = float(m.getControllerValue()) / 127.f;
    switch (m.getControllerNumber())
    {
    case 1: engine.modWheel(v); break;
    case 2: engine.breathCtl(v); break;
    case 4: engine.footCtl(v); break;
    default: break;
    }
  }
  else if (m.isChannelPressure()) engine.aftertouch(float(m.getChannelPressureValue()) / 127.f);
  else if (m.isAftertouch())
  {
    polyPressure[size_t(m.getNoteNumber())] = float(m.getAfterTouchValue()) / 127.f;
    engine.aftertouch(*std::max_element(polyPressure.begin(), polyPressure.end()));
  }
}

void SergeProcessor::processBlock(AudioBuffer<float>& buffer, MidiBuffer& midi)
{
  ScopedNoDenormals noDenormals;
  const auto t0 = std::chrono::steady_clock::now();
  const int n = buffer.getNumSamples();
  if (n == 0) return;
  if (isSuspended()) { buffer.clear(); return; }
  pullParameters();
  keyboard.processNextMidiBuffer(midi, 0, n, true);

  const int inCh = getTotalNumInputChannels();
  const float* inL = inCh > 0 ? buffer.getReadPointer(0) : nullptr;
  const float* inR = inCh > 1 ? buffer.getReadPointer(1) : inL;
  float outL[256], outR[256];
  int pos = 0;
  auto render = [&](int end) {
    while (pos < end)
    {
      const int m = std::min(end - pos, 256);
      engine.process(inL ? inL + pos : nullptr, inR ? inR + pos : nullptr, outL, outR, m);
      if (buffer.getNumChannels() > 1)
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
  cpuLoad.store(cpuLoad.load(std::memory_order_relaxed) * 0.9f + 0.1f * float(secs * rate / n), std::memory_order_relaxed);
}

// ------------------------------------------------------------------- cables
serge::Patch SergeProcessor::getPatch() const
{
  const ScopedLock l(patchLock);
  return patch;
}

void SergeProcessor::setPatch(const serge::Patch& p)
{
  {
    const ScopedLock l(patchLock);
    patch = p;
    engine.setPatch(p);
  }
  ++patchChanged;
}

String SergeProcessor::patchToString(const serge::Patch& p)
{
  String s;
  for (int i = 0; i < p.n; ++i)
  {
    const auto& c = p.c[size_t(i)];
    s << serge::jackId(true, c.src) << "|" << serge::jackId(false, c.dst) << "|" << String(c.amount, 5) << ";";
  }
  return s;
}

serge::Patch SergeProcessor::patchFromString(const String& s)
{
  serge::Patch p;
  for (const auto& item : StringArray::fromTokens(s, ";", ""))
  {
    const auto f = StringArray::fromTokens(item, "|", "");
    if (f.size() == 3)
      p.add(serge::findJack(true, f[0].toStdString()), serge::findJack(false, f[1].toStdString()), jlimit(-1.f, 1.f, f[2].getFloatValue()));
  }
  return p;
}

// ------------------------------------------------------------------ presets
Program SergeProcessor::currentProgramData() const
{
  Program p;
  for (auto* r : raw) p.values.push_back(r->load());
  p.patch = getPatch();
  return p;
}

void SergeProcessor::loadProgram(const Program& pr)
{
  const auto& defs = serge::paramList();
  for (size_t i = 0; i < defs.size() && i < pr.values.size(); ++i)
    if (!defs[i].instrument)
      if (auto* p = state.getParameter(defs[i].id))
      {
        const float norm = p->convertTo0to1(pr.values[i]);
        if (std::abs(p->getValue() - norm) > 1e-7f) p->setValueNotifyingHost(norm);
      }
  setPatch(pr.patch);
  snap.store(true);
}

void SergeProcessor::loadPreset(int index)
{
  Program p;
  if (!presets.copyProgram(index, p)) return;
  loadProgram(p);
  loaded = currentProgramData();
  currentProgram.store(index);
  state.state.setProperty("preset", presets.nameOf(index), nullptr);
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

int SergeProcessor::savePreset(const String& name)
{
  const auto v = currentProgramData();
  if (presets.save(name, v) == File()) return -1;
  const int idx = presets.indexOf(name, true);
  if (idx >= 0)
  {
    currentProgram.store(idx);
    loaded = v;
  }
  return idx;
}

bool SergeProcessor::replacePreset(int index)
{
  const auto v = currentProgramData();
  if (!presets.overwrite(index, v)) return false;
  loaded = v;
  return true;
}

bool SergeProcessor::deletePreset(int index)
{
  if (!presets.remove(index)) return false;
  currentProgram.store(jlimit(0, std::max(0, presets.size() - 1), index));
  loaded = {};
  return true;
}

bool SergeProcessor::isPresetModified() const
{
  if (loaded.values.size() != raw.size()) return true;
  const auto& defs = serge::paramList();
  for (size_t i = 0; i < raw.size(); ++i)
    if (!defs[i].instrument && std::abs(raw[i]->load() - loaded.values[i]) > 1e-4f) return true;
  return !(getPatch() == loaded.patch);
}

// ------------------------------------------------------------------- state
AudioProcessorEditor* SergeProcessor::createEditor() { return new SergeEditor(*this); }

void SergeProcessor::getStateInformation(MemoryBlock& b)
{
  auto s = state.copyState();
  s.setProperty("program", currentProgram.load(), nullptr);
  s.setProperty("cables", patchToString(getPatch()), nullptr);
  if (auto xml = s.createXml()) copyXmlToBinary(*xml, b);
}

void SergeProcessor::setStateInformation(const void* data, int bytes)
{
  if (auto xml = getXmlFromBinary(data, bytes))
    if (xml->hasTagName(state.state.getType()))
    {
      auto t = ValueTree::fromXml(*xml);
      const int prog = t.getProperty("program", 0);
      const auto cables = patchFromString(t.getProperty("cables", "").toString());
      t.removeProperty("cables", nullptr);
      state.replaceState(t);
      setPatch(cables);
      snap.store(true);
      currentProgram.store(jlimit(0, std::max(0, presets.size() - 1), prog));
      Program p;
      if (presets.copyProgram(currentProgram.load(), p)) loaded = p;
    }
}

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SergeProcessor(); }
