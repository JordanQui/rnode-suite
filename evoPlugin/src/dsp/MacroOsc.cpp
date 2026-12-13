#include "MacroOsc.h"

#include <algorithm>
#include <cmath>

#include "plaits/dsp/engine/additive_engine.h"
#include "plaits/dsp/engine/bass_drum_engine.h"
#include "plaits/dsp/engine/chord_engine.h"
#include "plaits/dsp/engine/engine.h"
#include "plaits/dsp/engine/fm_engine.h"
#include "plaits/dsp/engine/grain_engine.h"
#include "plaits/dsp/engine/hi_hat_engine.h"
#include "plaits/dsp/engine/modal_engine.h"
#include "plaits/dsp/engine/noise_engine.h"
#include "plaits/dsp/engine/particle_engine.h"
#include "plaits/dsp/engine/snare_drum_engine.h"
#include "plaits/dsp/engine/speech_engine.h"
#include "plaits/dsp/engine/string_engine.h"
#include "plaits/dsp/engine/swarm_engine.h"
#include "plaits/dsp/engine/virtual_analog_engine.h"
#include "plaits/dsp/engine/waveshaping_engine.h"
#include "plaits/dsp/engine/wavetable_engine.h"
#include "plaits/dsp/engine2/chiptune_engine.h"
#include "plaits/dsp/engine2/phase_distortion_engine.h"
#include "plaits/dsp/engine2/six_op_engine.h"
#include "plaits/dsp/engine2/string_machine_engine.h"
#include "plaits/dsp/engine2/virtual_analog_vcf_engine.h"
#include "plaits/dsp/engine2/wave_terrain_engine.h"
#include "plaits/resources.h"
#include "stmlib/dsp/limiter.h"
#include "stmlib/utils/buffer_allocator.h"

namespace evo
{

namespace
{
struct ModelInfo
{
  const char* name;
  const char* hint;
  int engine; // index in the Plaits engine registry (firmware order)
};

// dropdown order: the 16 original Plaits models (green bank), then the 8 of
// firmware 1.2 (red bank)
const ModelInfo kModels[kNumMacroModels + 1] = {
  {"Evolver Waves", "Evolver/Prophet-VS waves 1-128", -1},
  {"VA Pair", "H detune  T pulse  M saw", 8},
  {"Waveshaper", "H curve  T fold  M asymmetry", 9},
  {"2-Op FM", "H ratio  T index  M feedback", 10},
  {"Formant", "H ratio  T formant  M width", 11},
  {"Harmonic", "H bumps  T peak  M bump shape", 12},
  {"Wavetable", "H bank  T row  M column", 13},
  {"Chords", "H chord  T inversion  M wave", 14},
  {"Speech", "H synth/words  T species  M phoneme", 15},
  {"Swarm", "H pitch rnd  T density  M grain", 16},
  {"Noise", "H LP>BP>HP  T clock  M resonance", 17},
  {"Particle", "H freq rnd  T density  M filter", 18},
  {"String", "H inharmonic  T bright  M decay", 19},
  {"Modal", "H material  T bright  M decay", 20},
  {"Bass Drum", "H punch  T bright  M decay", 21},
  {"Snare Drum", "H noise  T modes  M decay", 22},
  {"Hi-Hat", "H noise  T highpass  M decay", 23},
  {"VA + VCF", "H resonance  T cutoff  M wave/sub", 0},
  {"Phase Dist", "H dist freq  T amount  M asymmetry", 1},
  {"6-Op FM 1", "H patch  T mod level  M envelope", 2},
  {"6-Op FM 2", "H patch  T mod level  M envelope", 3},
  {"6-Op FM 3", "H patch  T mod level  M envelope", 4},
  {"Wave Terrain", "H terrain  T radius  M offset", 5},
  {"String Machine", "H chord  T chorus/filter  M wave", 6},
  {"Chiptune", "H chord  T arpeggio  M pulse", 7},
};

// Output trim of each model (dB, dropdown order), so that every engine peaks
// about as high as the Evolver waves through the voice: Plaits' own output
// gains leave up to 10 dB between engines (String, String Machine...).
// Measured at mid settings, note-triggered, capped at +9 dB.
constexpr float kTrimDb[kNumMacroModels + 1] = {0.f, 4.6f, 6.2f, 5.1f, 4.4f, 4.0f, 1.3f, 2.8f, 5.9f, 1.0f, 1.5f,
                                                1.3f, 9.f, 1.2f, 5.2f, 5.7f, 0.f, 7.7f, 3.1f, 2.0f, 3.9f, 0.f, 3.4f,
                                                9.f, 7.0f};

constexpr int kSpeechEngine = 15;
constexpr int kChiptuneEngine = 7;
constexpr float kInternalRate = 48000.f;
// Plaits tunes for the real rate of its codec (47872.34 Hz): correct the
// note so that the engines are in tune at exactly 48 kHz
const float kNoteCorrection = 12.f * std::log2(kInternalRate / plaits::kCorrectedSampleRate);

inline float hermite(const float* h, float t)
{
  const float c = (h[2] - h[0]) * 0.5f;
  const float v = h[1] - h[2];
  const float w = c + v;
  const float a = w + v + (h[3] - h[1]) * 0.5f;
  const float b = w + a;
  return ((a * t - b) * t + c) * t + h[1];
}
} // namespace

const char* macroModelName(int model) { return kModels[std::clamp(model, 0, kNumMacroModels)].name; }
const char* macroModelHint(int model) { return kModels[std::clamp(model, 0, kNumMacroModels)].hint; }

struct MacroOsc::Impl
{
  plaits::VirtualAnalogVCFEngine vaVcf;
  plaits::PhaseDistortionEngine phaseDist;
  plaits::SixOpEngine sixOp;
  plaits::WaveTerrainEngine waveTerrain;
  plaits::StringMachineEngine stringMachine;
  plaits::ChiptuneEngine chiptune;
  plaits::VirtualAnalogEngine va;
  plaits::WaveshapingEngine waveshaping;
  plaits::FMEngine fm;
  plaits::GrainEngine grain;
  plaits::AdditiveEngine additive;
  plaits::WavetableEngine wavetable;
  plaits::ChordEngine chord;
  plaits::SpeechEngine speech;
  plaits::SwarmEngine swarm;
  plaits::NoiseEngine noise;
  plaits::ParticleEngine particle;
  plaits::StringEngine string;
  plaits::ModalEngine modal;
  plaits::BassDrumEngine bassDrum;
  plaits::SnareDrumEngine snareDrum;
  plaits::HiHatEngine hiHat;
  plaits::EngineRegistry<kNumMacroModels> engines;
  alignas(16) char ram[16384];
  stmlib::Limiter limiter;

  int current = -1;
  bool useAux = false;
  bool pendingTrigger = false;
  bool gate = false, freeRun = false;
  plaits::EngineParameters prm{};
  float outBuf[plaits::kBlockSize]{}, auxBuf[plaits::kBlockSize]{}, res[plaits::kBlockSize]{};
  float trim = 1.f;
  size_t pos = plaits::kBlockSize;

  bool direct = true;
  float step = 1.f, frac = 0.f;
  float h[4]{};

  Impl()
  {
    // same registration (and output gains) as plaits::Voice
    engines.Init();
    engines.RegisterInstance(&vaVcf, false, 1.0f, 1.0f);
    engines.RegisterInstance(&phaseDist, false, 0.7f, 0.7f);
    engines.RegisterInstance(&sixOp, true, 1.0f, 1.0f);
    engines.RegisterInstance(&sixOp, true, 1.0f, 1.0f);
    engines.RegisterInstance(&sixOp, true, 1.0f, 1.0f);
    engines.RegisterInstance(&waveTerrain, false, 0.7f, 0.7f);
    engines.RegisterInstance(&stringMachine, false, 0.8f, 0.8f);
    engines.RegisterInstance(&chiptune, false, 0.5f, 0.5f);
    engines.RegisterInstance(&va, false, 0.8f, 0.8f);
    engines.RegisterInstance(&waveshaping, false, 0.7f, 0.6f);
    engines.RegisterInstance(&fm, false, 0.6f, 0.6f);
    engines.RegisterInstance(&grain, false, 0.7f, 0.6f);
    engines.RegisterInstance(&additive, false, 0.8f, 0.8f);
    engines.RegisterInstance(&wavetable, false, 0.6f, 0.6f);
    engines.RegisterInstance(&chord, false, 0.8f, 0.8f);
    engines.RegisterInstance(&speech, false, -0.7f, 0.8f);
    engines.RegisterInstance(&swarm, false, -3.0f, 1.0f);
    engines.RegisterInstance(&noise, false, -1.0f, -1.0f);
    engines.RegisterInstance(&particle, false, -2.0f, 1.0f);
    engines.RegisterInstance(&string, true, -1.0f, 0.8f);
    engines.RegisterInstance(&modal, true, -1.0f, 0.8f);
    engines.RegisterInstance(&bassDrum, true, 0.8f, 0.8f);
    engines.RegisterInstance(&snareDrum, true, 0.8f, 0.8f);
    engines.RegisterInstance(&hiHat, true, 0.8f, 0.8f);
    stmlib::BufferAllocator allocator(ram, sizeof(ram));
    for (int i = 0; i < engines.size(); ++i)
    {
      allocator.Free(); // all the engines share the same RAM, like on the module
      engines.get(i)->Init(&allocator);
    }
    limiter.Init();
    prm.accent = 0.8f;
  }

  void select(int engine)
  {
    if (engine == current) return;
    plaits::Engine* e = engines.get(engine);
    e->LoadUserData(engine >= 2 && engine <= 4 ? plaits::fm_patches_table[engine - 2] : nullptr);
    e->Reset();
    limiter.Init();
    current = engine;
  }

  void renderBlock()
  {
    plaits::Engine* e = engines.get(current);
    if (freeRun) prm.trigger = plaits::TRIGGER_UNPATCHED;
    else
      prm.trigger = (pendingTrigger ? plaits::TRIGGER_RISING_EDGE : plaits::TRIGGER_LOW)
                    | (gate || pendingTrigger ? plaits::TRIGGER_HIGH : plaits::TRIGGER_LOW);
    pendingTrigger = false;
    if (current == kSpeechEngine)
    {
      speech.set_prosody_amount(0.f);
      speech.set_speed(0.f);
    }
    if (current == kChiptuneEngine) chiptune.set_envelope_shape(plaits::ChiptuneEngine::NO_ENVELOPE);
    bool enveloped = e->post_processing_settings.already_enveloped;
    e->Render(prm, outBuf, auxBuf, plaits::kBlockSize, &enveloped);

    float* ch = useAux ? auxBuf : outBuf;
    const float gain = useAux ? e->post_processing_settings.aux_gain : e->post_processing_settings.out_gain;
    if (gain < 0.f) limiter.Process(-gain, ch, plaits::kBlockSize);
    const float post = gain < 0.f ? 1.f : gain;
    for (size_t i = 0; i < plaits::kBlockSize; ++i) res[i] = std::clamp(ch[i] * post, -1.f, 1.f);
    pos = 0;
  }

  float pull()
  {
    if (pos >= plaits::kBlockSize) renderBlock();
    return res[pos++] * trim;
  }
};

MacroOsc::MacroOsc() : impl(std::make_unique<Impl>()) {}
MacroOsc::~MacroOsc() = default;

void MacroOsc::prepare(float hostSampleRate)
{
  impl->direct = std::abs(hostSampleRate - kInternalRate) < 0.5f;
  impl->step = kInternalRate / hostSampleRate;
  reset();
}

void MacroOsc::reset()
{
  impl->current = -1;
  impl->pos = plaits::kBlockSize;
  impl->frac = 1.f;
  std::fill(std::begin(impl->h), std::end(impl->h), 0.f);
  impl->pendingTrigger = false;
  impl->limiter.Init();
}

void MacroOsc::trigger() { impl->pendingTrigger = true; }

void MacroOsc::setParams(int model, float note, float harmonics, float timbre, float morph, bool gate,
                         bool freeRun, bool aux)
{
  auto& m = *impl;
  m.select(kModels[std::clamp(model, 1, kNumMacroModels)].engine);
  m.trim = std::pow(10.f, kTrimDb[std::clamp(model, 1, kNumMacroModels)] / 20.f);
  m.prm.note = std::clamp(note - kNoteCorrection, -119.f, 120.f);
  m.prm.harmonics = std::clamp(harmonics, 0.f, 1.f);
  m.prm.timbre = std::clamp(timbre, 0.f, 1.f);
  m.prm.morph = std::clamp(morph, 0.f, 1.f);
  m.gate = gate;
  m.freeRun = freeRun;
  m.useAux = aux;
}

float MacroOsc::tick()
{
  auto& m = *impl;
  if (m.direct) return m.pull();
  while (m.frac >= 1.f)
  {
    m.h[0] = m.h[1];
    m.h[1] = m.h[2];
    m.h[2] = m.h[3];
    m.h[3] = m.pull();
    m.frac -= 1.f;
  }
  const float y = hermite(m.h, m.frac);
  m.frac += m.step;
  return y;
}

void MacroOsc::render(int model, float note, float harmonics, float timbre, float morph, bool gate, bool freeRun,
                      bool aux, float* out, int n)
{
  setParams(model, note, harmonics, timbre, morph, gate, freeRun, aux);
  for (int i = 0; i < n; ++i) out[i] = tick();
}

} // namespace evo
