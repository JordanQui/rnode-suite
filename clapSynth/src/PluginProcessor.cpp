#include "PluginProcessor.h"

#include "PluginEditor.h"
#include "dsp/FactoryPresets.h"

ClapProcessor::ClapProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "CLAP", createLayout())
{
  for (const auto& d : clp::paramDefs()) params.push_back(apvts.getParameter(d.id));
}

ClapProcessor::~ClapProcessor() { cancelPendingUpdate(); }

juce::AudioProcessorValueTreeState::ParameterLayout ClapProcessor::createLayout()
{
  juce::AudioProcessorValueTreeState::ParameterLayout layout;
  for (const auto& d : clp::paramDefs())
  {
    const clp::ParamDef def = d;
    auto attrs = juce::AudioParameterFloatAttributes()
                     .withStringFromValueFunction([def](float v, int) { return juce::String(clp::valueToText(def, v)); })
                     .withValueFromStringFunction(
                         [def](const juce::String& s) { return clp::textToValue(def, s.toStdString()); });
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

bool ClapProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
  const auto out = layouts.getMainOutputChannelSet();
  return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void ClapProcessor::prepareToPlay(double sampleRate, int) { engine.prepare(sampleRate); }

// ===========================================================================
// Audio
// ===========================================================================

template <class T>
void ClapProcessor::render(juce::AudioBuffer<T>& buffer, juce::MidiBuffer& midi)
{
  juce::ScopedNoDenormals noDenormals;
  const int n = buffer.getNumSamples();
  // from the parameters themselves: the values kept by apvts lag behind a
  // Program Change until the message thread runs
  for (size_t i = 0; i < params.size(); ++i) engine.setParam(int(i), double(params[i]->convertFrom0to1(params[i]->getValue())));
  for (int h = pendingHits.exchange(0); h > 0; --h) engine.hit(1.0);

  T* L = buffer.getWritePointer(0);
  T* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : nullptr;
  T scratch[512]; // mono bus: both sides are the same
  int pos = 0;
  auto renderTo = [&](int to) {
    while (pos < to)
    {
      const int len = std::min(512, to - pos);
      engine.process(L + pos, R != nullptr ? R + pos : scratch, len);
      pos += len;
    }
  };
  for (const auto meta : midi)
  {
    renderTo(juce::jlimit(0, n, meta.samplePosition));
    const auto m = meta.getMessage();
    // a trigger: the clap is the same on every key and note-offs are ignored
    if (m.isNoteOn()) engine.hit(double(m.getFloatVelocity()));
    else if (m.isProgramChange()) programChangeRealtime(bankMsb.load() * 128 + m.getProgramChangeNumber());
    else if (m.isController() && m.getControllerNumber() == 0) bankMsb = m.getControllerValue(); // Bank Select MSB
    else if (m.isAllSoundOff()) engine.reset();
  }
  renderTo(n);
  for (int c = 2; c < buffer.getNumChannels(); ++c) buffer.clear(c, 0, n);
}

void ClapProcessor::processBlock(juce::AudioBuffer<float>& b, juce::MidiBuffer& m) { render(b, m); }
void ClapProcessor::processBlock(juce::AudioBuffer<double>& b, juce::MidiBuffer& m) { render(b, m); }

// ===========================================================================
// Programs / presets
// ===========================================================================

void ClapProcessor::programChangeRealtime(int index)
{
  const bool ok = presets.tryWith(index, [this](const ClapPreset& pr) {
    for (size_t i = 0; i < params.size(); ++i)
    {
      params[i]->setValue(params[i]->convertTo0to1(pr.values[i]));
      engine.setParam(int(i), double(pr.values[i]));
    }
  });
  if (ok)
  {
    currentProgram = index;
    triggerAsyncUpdate();
  }
}

void ClapProcessor::handleAsyncUpdate()
{
  for (auto* p : params) p->setValueNotifyingHost(p->getValue());
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

const juce::String ClapProcessor::getProgramName(int index)
{
  return index < presets.size() ? presets.nameOf(index) : juce::String("-");
}

void ClapProcessor::setCurrentProgram(int index)
{
  // hosts echo the current program back after every change: ignore it
  if (index == currentProgram.load() || index < 0 || index >= presets.size()) return;
  if (juce::MessageManager::existsAndIsCurrentThread()) loadPreset(index);
  else programChangeRealtime(index);
}

void ClapProcessor::loadPreset(int index)
{
  std::vector<float> v;
  if (!presets.copyValues(index, v)) return;
  for (size_t i = 0; i < params.size(); ++i) params[i]->setValueNotifyingHost(params[i]->convertTo0to1(v[i]));
  currentProgram = index;
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

std::vector<float> ClapProcessor::captureValues() const
{
  std::vector<float> v;
  for (auto* p : params) v.push_back(p->convertFrom0to1(p->getValue()));
  return v;
}

int ClapProcessor::savePreset(const juce::String& name)
{
  if (name.trim().isEmpty() || presets.save(name, captureValues()) == juce::File()) return -1;
  const int index = presets.indexOf(name.trim(), true);
  if (index >= 0)
  {
    currentProgram = index;
    updateHostDisplay(ChangeDetails().withProgramChanged(true));
  }
  return index;
}

bool ClapProcessor::replacePreset(int index)
{
  if (!presets.overwrite(index, captureValues())) return false;
  currentProgram = index;
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
  return true;
}

bool ClapProcessor::isPresetModified() const
{
  std::vector<float> stored;
  if (!presets.copyValues(currentProgram.load(), stored)) return false;
  const auto now = captureValues();
  const auto& defs = clp::paramDefs();
  for (size_t i = 0; i < defs.size(); ++i)
    if (std::abs(clp::toPos(defs[i], now[i]) - clp::toPos(defs[i], stored[i])) > 2e-4f) return true;
  return false;
}

bool ClapProcessor::deletePreset(int index)
{
  if (presets.isFactory(index) || !presets.remove(index)) return false;
  currentProgram = juce::jlimit(0, std::max(0, presets.size() - 1), index - 1);
  updateHostDisplay(ChangeDetails().withProgramChanged(true));
  return true;
}

void ClapProcessor::getStateInformation(juce::MemoryBlock& destData)
{
  juce::ValueTree state(apvts.state.getType());
  const auto now = captureValues();
  for (size_t i = 0; i < now.size(); ++i)
    state.appendChild(juce::ValueTree("PARAM", {{"id", juce::String(clp::paramDefs()[i].id)}, {"value", now[i]}}), nullptr);
  state.setProperty("presetName", presets.nameOf(currentProgram.load()), nullptr);
  if (auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

// A project of the MDM1 version (14 engines) has none of these settings: it
// opens on the reference clap.
void ClapProcessor::setStateInformation(const void* data, int sizeInBytes)
{
  auto xml = getXmlFromBinary(data, sizeInBytes);
  if (xml == nullptr || !xml->hasTagName(apvts.state.getType())) return;
  const auto from = juce::ValueTree::fromXml(*xml);
  juce::ValueTree to(apvts.state.getType());
  for (const auto& d : clp::paramDefs())
  {
    const auto p = from.getChildWithProperty("id", juce::String(d.id));
    to.appendChild(juce::ValueTree("PARAM", {{"id", juce::String(d.id)}, {"value", p.isValid() ? float(p["value"]) : d.def}}),
                   nullptr);
  }
  apvts.replaceState(to);
  currentProgram = std::max(0, presets.indexOf(from.getProperty("presetName").toString()));
}

juce::AudioProcessorEditor* ClapProcessor::createEditor() { return new ClapEditor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ClapProcessor(); }
