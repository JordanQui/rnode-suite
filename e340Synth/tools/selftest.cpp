#include "PluginProcessor.h"
#include "dsp/FactoryPresets.h"

#include <cmath>
#include <cstdlib>
#include <new>
#include <iostream>

// Interpose C++ allocations on this test thread only.
static thread_local bool inCallback = false;
static thread_local size_t allocations = 0;
void* operator new(size_t bytes)
{
  if (inCallback) ++allocations;
  if (auto* ptr = std::malloc(std::max(bytes, size_t(1)))) return ptr;
  throw std::bad_alloc();
}
void operator delete(void* ptr) noexcept { std::free(ptr); }
void operator delete(void* ptr, size_t) noexcept { std::free(ptr); }

int main()
{
  juce::ScopedJuceInitialiser_GUI gui;
  E340Processor p;
  const auto& factory = e340::factoryPresets();
  p.prepareToPlay(48000., 257);
  juce::AudioBuffer<double> buffer(2, 257);
  for (size_t i = 0; i < factory.size(); ++i)
  {
    p.loadPreset(int(i));
    if (p.currentPreset() != int(i) || p.isPresetModified())
    {
      std::cerr << "Preset recall failed: " << factory[i].name << '\n';
      return 1;
    }
    p.prepareToPlay(48000., 257);
    double peak = 0.;
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 48, 0.9f), 37);
    for (int block = 0; block < 120; ++block)
    {
      inCallback = true;
      p.processBlock(buffer, midi);
      inCallback = false;
      midi.clear();
      for (int ch = 0; ch < 2; ++ch)
        for (int n = 0; n < buffer.getNumSamples(); ++n)
        {
          const double x = buffer.getSample(ch, n);
          if (!std::isfinite(x) || std::abs(x) > 1.) return 2;
          peak = std::max(peak, std::abs(x));
        }
    }
    if (peak < 1.e-5) { std::cerr << "Silent preset: " << factory[i].name << '\n'; return 3; }
  }

  p.loadPreset(0);
  p.prepareToPlay(48000., 257);
  juce::MidiBuffer empty;
  p.keyboardState.noteOn(1, 63, 0.9f);
  p.processBlock(buffer, empty);
  if (p.live().note.load() != 63) return 6;
  p.keyboardState.noteOff(1, 63, 0.f);
  juce::MidiBuffer events;
  events.addEvent(juce::MidiMessage::controllerEvent(1, 0, 0), 0);
  events.addEvent(juce::MidiMessage::programChange(1, 127), 29);
  p.processBlock(buffer, events);
  juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
  if (p.currentPreset() != 127 || p.isPresetModified()) return 4;
  juce::MemoryBlock state;
  p.getStateInformation(state);
  E340Processor restored;
  restored.setStateInformation(state.getData(), int(state.getSize()));
  if (restored.currentPreset() != 127 || restored.isPresetModified()) return 5;
  if (allocations != 0) { std::cerr << allocations << " allocations in callback\n"; return 7; }
  std::cout << factory.size() << " factory patches rendered, MIDI bank and saved state verified\n";
}
