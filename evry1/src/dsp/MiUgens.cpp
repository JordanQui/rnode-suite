#include "MiUgens.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>

#include "elements/dsp/dsp.h"
#include "plaits/dsp/dsp.h"
#include "rings/dsp/dsp.h"
#include "ScUgens.h"
#include "samplerate.h"
#include "stmlib/dsp/dsp.h"
#include "stmlib/utils/buffer_allocator.h"
#include "stmlib/utils/dsp.h"

// The sample rates of the mi-UGens copy are globals, set by the UGen
// constructors to the server rate: 48 kHz in the studio, here for good.
float elements::Dsp::kSampleRate = float(evry::kSR);
float elements::Dsp::kSrFactor = 32000.0f / float(evry::kSR);
float elements::Dsp::kIntervalCorrection = std::log(32000.0f / float(evry::kSR)) / std::log(2.0f) * 12.0f;
float rings::Dsp::sr = float(evry::kSR);
float rings::Dsp::a3 = 440.0f / float(evry::kSR);
float kSampleRate = float(evry::kSR);
float a0 = (440.0f / 8.0f) / float(evry::kSR);

namespace evry
{

static constexpr int kBlock = kB;
static inline float cf(double x, float lo, float hi) { return std::min(std::max(float(x), lo), hi); }

// SoftLimit_block2 of MiElements / MiOmi: x * 0.5 through the soft knee
static inline double softLimit(float x)
{
  const float h = x * 0.5f, h2 = h * h;
  return double(h * (27.f + h2) / (27.f + 9.f * h2));
}

// ===========================================================================
// MiPlaits
// ===========================================================================

void MiPlaits::start()
{
  // the engines have virtual functions: rebuilt, not cleared
  voice.~Voice();
  new (&voice) plaits::Voice;
  std::memset(shared, 0, sizeof(shared));
  stmlib::BufferAllocator allocator(shared, sizeof(shared));
  voice.Init(&allocator);
}

void MiPlaits::block(const In& in, double* out, double* aux)
{
  plaits::Patch patch;
  std::memset(&patch, 0, sizeof(patch));
  plaits::Modulations mod;
  std::memset(&mod, 0, sizeof(mod));
  patch.note = cf(std::abs(in.pitch), 0.f, 127.f);
  patch.engine = std::clamp(in.engine, 0, 23);
  patch.harmonics = cf(in.harm, 0.f, 1.f);
  patch.timbre = cf(in.timbre, 0.f, 1.f);
  patch.morph = cf(in.morph, 0.f, 1.f);
  patch.frequency_modulation_amount = cf(in.fmMod, -1.f, 1.f);
  patch.timbre_modulation_amount = cf(in.timbMod, -1.f, 1.f);
  patch.morph_modulation_amount = cf(in.morphMod, -1.f, 1.f);
  patch.decay = cf(in.decay, 0.f, 1.f);
  patch.lpg_colour = cf(in.lpgColour, 0.f, 1.f);
  // in the SynthDefs timbre / morph / trigger are controls (lagged
  // arguments, Trig1.kr): "patched" like the UGen sees them; level only when
  // it is not a constant
  mod.timbre_patched = true;
  mod.morph_patched = true;
  mod.trigger_patched = true;
  mod.level_patched = in.levelPatched;
  mod.frequency_patched = false;
  mod.trigger = float(in.trigger); // control rate trigger: its first sample
  mod.level = float(in.level);
  float o[kBlock], a[kBlock];
  for (int c = 0; c < kBlock; c += int(plaits::kBlockSize))
    voice.Render(patch, mod, o + c, a + c, plaits::kBlockSize);
  for (int i = 0; i < kBlock; ++i)
  {
    out[i] = o[i];
    aux[i] = a[i];
  }
}

// ===========================================================================
// MiRings
// ===========================================================================

void MiRings::start()
{
  std::memset(reverb, 0, sizeof(reverb));
  std::memset(static_cast<void*>(&strummer), 0, sizeof(rings::Strummer));
  std::memset(static_cast<void*>(&part), 0, sizeof(rings::Part));
  std::memset(static_cast<void*>(&stringSynth), 0, sizeof(rings::StringSynthPart));
  std::memset(static_cast<void*>(&patch), 0, sizeof(rings::Patch));
  std::memset(static_cast<void*>(&ps), 0, sizeof(rings::PerformanceState));
  strummer.Init(0.01f, rings::Dsp::getSr() / float(rings::kMaxBlockSize));
  part.Init(reverb);
  stringSynth.Init(reverb);
  part.set_polyphony(1);
  part.set_model(rings::RESONATOR_MODEL_MODAL);
  stringSynth.set_polyphony(1);
  stringSynth.set_fx(rings::FX_FORMANT);
  prevPoly = 0;
  ps.fm = 0.f;
  prevTrig = false;
  ps.internal_exciter = false;
  ps.internal_strum = false; // trig is a control
  ps.internal_note = false;  // pit is a control
}

void MiRings::block(const In& in, const double* input, double* out, double* aux)
{
  float inbuf[kBlock];
  if (in.audioIn && input != nullptr)
  {
    for (int i = 0; i < kBlock; ++i) inbuf[i] = float(input[i]);
    ps.internal_exciter = in.internExciter;
  }
  else
  {
    std::fill(inbuf, inbuf + kBlock, 0.f); // a constant input: silence, internal exciter
    ps.internal_exciter = true;
  }
  const int model = std::clamp(in.model, 0, 5);
  part.set_model(static_cast<rings::ResonatorModel>(model));
  stringSynth.set_fx(static_cast<rings::FxType>(model));
  if (in.poly != prevPoly)
  {
    const int poly = std::clamp(in.poly, 1, 4);
    part.set_polyphony(poly);
    stringSynth.set_polyphony(poly);
    prevPoly = in.poly;
  }
  ps.tonic = 12.f;
  ps.note = cf(in.pit, 0.f, 114.f);
  const float st = cf(in.structure, 0.f, 1.f);
  patch.structure = st;
  ps.chord = int32_t(std::round(st * float(rings::kNumChords - 1)));
  patch.brightness = cf(in.bright, 0.f, 1.f);
  patch.damping = cf(in.damp, 0.f, 1.f);
  patch.position = cf(in.pos, 0.f, 1.f);
  // control rate trigger: strum on a rising edge (the UGen leaves strum
  // untouched while the trigger is low)
  const bool trig = in.trig > 0.0;
  if (trig) ps.strum = !prevTrig;
  prevTrig = trig;
  part.set_bypass(false);
  float o[kBlock], a[kBlock];
  const int size = int(rings::kMaxBlockSize);
  for (int c = 0; c < kBlock; c += size)
  {
    if (in.easterEgg)
    {
      strummer.Process(nullptr, size_t(size), &ps);
      stringSynth.Process(ps, patch, inbuf + c, o + c, a + c, size_t(size));
    }
    else
    {
      strummer.Process(inbuf + c, size_t(size), &ps);
      part.Process(ps, patch, inbuf + c, o + c, a + c, size_t(size));
    }
  }
  for (int i = 0; i < kBlock; ++i)
  {
    out[i] = o[i];
    aux[i] = a[i];
  }
}

// ===========================================================================
// MiBraids
// ===========================================================================

static constexpr float kBraidsScale = float(1.0 / 32756.0); // SAMP_SCALE
static const uint16_t kBitMasks[] = {0xffff, 0xfff0, 0xff00, 0xf800, 0xf000, 0xe000, 0xc000};

static long braidsCallback(void* data, float** audio)
{
  auto* r = static_cast<BraidsResampler*>(data);
  r->osc->Render(r->sync, r->buffer, 32);
  for (int i = 0; i < 32; ++i) r->samps[i] = r->buffer[i] * kBraidsScale;
  *audio = r->samps;
  return 32;
}

BraidsResampler::BraidsResampler()
{
  int error = 0;
  state = src_callback_new(braidsCallback, SRC_SINC_FASTEST, 1, &error, this);
}

BraidsResampler::~BraidsResampler()
{
  if (state != nullptr) src_delete(state);
}

void BraidsResampler::reset(braids::MacroOscillator* o)
{
  osc = o;
  std::fill(std::begin(buffer), std::end(buffer), int16_t(0));
  std::fill(std::begin(sync), std::end(sync), uint8_t(0));
  std::fill(std::begin(samps), std::end(samps), 0.f);
  if (state != nullptr) src_reset(state);
}

void BraidsResampler::read(float* out, int n)
{
  if (state == nullptr || osc == nullptr)
  {
    std::fill(out, out + n, 0.f);
    return;
  }
  const long got = src_callback_read(state, kSR / 96000.0, n, out);
  for (long i = got; i < n; ++i) out[i] = 0.f;
}

void MiBraids::start(int resamp, BraidsResampler* r)
{
  std::memset(static_cast<void*>(&osc), 0, sizeof(osc));
  osc.Init(float(kSR));
  osc.set_pitch(48 << 7);
  osc.set_shape(braids::MACRO_OSC_SHAPE_VOWEL_FOF);
  ws.Init(123774);
  std::fill(std::begin(buffer), std::end(buffer), int16_t(0));
  std::fill(std::begin(sync), std::end(sync), uint8_t(0));
  lastTrig = false;
  mode = std::clamp(resamp, 0, 2);
  res = r;
  // resamp 1 = Braids at its native 96 kHz (MI_SAMPLERATE): the engine runs
  // at 96 kHz, so the oscillator renders directly, no resampling
  if (mode == 1 && kSR == 96000.0) mode = 0;
  if (mode == 1)
  {
    osc.Init(96000.f);
    if (res != nullptr) res->reset(&osc);
    else mode = 0;
  }
}

void MiBraids::block(const In& in, double* out)
{
  const float voct = cf(in.pitch, 0.f, 127.f);
  const int pit = int(voct);
  const float frac = voct - float(pit);
  osc.set_pitch(int16_t((pit << 7) + int(frac * 128.f)));
  const int16_t timbre = int16_t(cf(in.timbre, 0.f, 1.f) * 32767.f);
  const int16_t color = int16_t(cf(in.color, 0.f, 1.f) * 32767.f);
  osc.set_parameters(timbre, color);
  int shape = std::max(0, in.model);
  if (shape >= braids::MACRO_OSC_SHAPE_LAST) shape -= braids::MACRO_OSC_SHAPE_LAST;
  osc.set_shape(static_cast<braids::MacroOscillatorShape>(shape));
  // control rate trigger: Strike on a rising edge
  const bool trigger = in.trig != 0.0;
  if (trigger && !lastTrig) osc.Strike();
  lastTrig = trigger;

  if (mode == 1)
  {
    float o[32];
    for (int c = 0; c < kBlock; c += 32)
    {
      res->read(o, 32);
      for (int i = 0; i < 32; ++i) out[c + i] = o[i];
    }
    return;
  }
  if (mode == 2)
  {
    const int decim = std::clamp(in.decim, 1, 32);
    const int reduc = std::clamp(in.bits, 0, 6);
    const uint16_t mask = kBitMasks[reduc];
    const uint16_t signature = uint16_t(cf(in.ws, 0.f, 1.f) * 65535.f);
    int16_t sample = 0;
    for (int c = 0; c < kBlock; c += 32)
    {
      osc.Render(sync, buffer, 32);
      for (int i = 0; i < 32; ++i)
      {
        if ((i % decim) == 0) sample = int16_t(buffer[i] & mask);
        const int16_t warped = ws.Transform(sample);
        buffer[i] = stmlib::Mix(sample, warped, signature);
        out[c + i] = buffer[i] * kBraidsScale;
      }
    }
    return;
  }
  for (int c = 0; c < kBlock; c += 32)
  {
    osc.Render(sync, buffer, 32);
    for (int i = 0; i < 32; ++i) out[c + i] = buffer[i] * kBraidsScale;
  }
}

// ===========================================================================
// MiElements
// ===========================================================================

void MiElements::start()
{
  std::memset(static_cast<void*>(&part), 0, sizeof(elements::Part));
  std::memset(reverb, 0, sizeof(reverb));
  part.Init(reverb);
  uint32_t seed = 0x1fff7a10;
  part.Seed(&seed, 3);
  part.set_easter_egg(false);
  elements::Patch* p = part.mutable_patch();
  p->exciter_envelope_shape = 0.1f;
  p->exciter_bow_level = 0.f;
  p->exciter_blow_level = 0.f;
  p->exciter_strike_level = 0.5f;
  p->exciter_blow_meta = 0.0f;
  p->exciter_strike_meta = 0.5f;
  p->exciter_bow_timbre = 0.f;
  p->exciter_blow_timbre = 0.f;
  p->exciter_strike_timbre = 0.5f;
  p->resonator_geometry = 0.2f;
  p->resonator_brightness = 0.3f;
  p->resonator_damping = 0.7f;
  part.set_resonator_model(elements::RESONATOR_MODEL_MODAL);
}

void MiElements::block(const In& in, double* outL, double* outR)
{
  elements::PerformanceState ps{};
  ps.strength = 0.5f;
  elements::Patch* p = part.mutable_patch();
  const int model = std::clamp(in.model, 0, 2);
  part.set_resonator_model(static_cast<elements::ResonatorModel>(model));
  ps.note = cf(in.pit, 8.f, 120.f);
  ps.strength = cf(in.strength, 0.f, 1.f);
  ps.modulation = 0.f;
  p->exciter_envelope_shape = cf(in.contour, 0.f, 0.9995f);
  p->exciter_bow_level = cf(in.bowLevel, 0.f, 0.9995f);
  p->exciter_blow_level = cf(in.blowLevel, 0.f, 0.9995f);
  p->exciter_strike_level = cf(in.strikeLevel, 0.f, 0.9995f);
  p->exciter_blow_meta = cf(in.flow, 0.f, 0.9995f);
  p->exciter_strike_meta = cf(in.mallet, 0.f, 0.9995f);
  p->exciter_bow_timbre = cf(in.bowTimb, 0.f, 0.9995f);
  p->exciter_blow_timbre = cf(in.blowTimb, 0.f, 0.9995f);
  p->exciter_strike_timbre = cf(in.strikeTimb, 0.f, 0.9995f);
  p->resonator_geometry = cf(in.geom, 0.f, 0.9995f);
  p->resonator_brightness = cf(in.bright, 0.f, 0.9995f);
  p->resonator_damping = cf(in.damp, 0.f, 0.9995f);
  p->resonator_position = cf(in.pos, 0.f, 0.9995f);
  p->space = cf(in.space, 0.f, 0.9995f) * 1.11f;
  part.set_easter_egg(false);
  ps.gate = in.gate > 0.0; // control rate gate
  float silence[elements::kMaxBlockSize]{};
  float o[kBlock], a[kBlock];
  const int size = int(elements::kMaxBlockSize);
  for (int c = 0; c < kBlock; c += size) part.Process(ps, silence, silence, o + c, a + c, size_t(size));
  for (int i = 0; i < kBlock; ++i)
  {
    outL[i] = softLimit(o[i]);
    outR[i] = softLimit(a[i]);
  }
}

// ===========================================================================
// MiTides
// ===========================================================================

static const tides::Ratio kTidesRatios[19] = {
    {0.0625f, 16}, {0.125f, 8}, {0.1666666f, 6}, {0.25f, 4}, {0.3333333f, 3}, {0.5f, 2}, {0.6666666f, 3},
    {0.75f, 4},    {0.8f, 5},   {1, 1},          {1.25f, 4}, {1.3333333f, 3}, {1.5f, 2}, {2.0f, 1},
    {3.0f, 1},     {4.0f, 1},   {6.0f, 1},       {8.0f, 1},  {16.0f, 1},
};

void MiTides::start()
{
  gen.Init();
  std::fill(std::begin(noGate), std::end(noGate), stmlib::GATE_FLAG_LOW);
  std::fill(std::begin(gateInput), std::end(gateInput), stmlib::GATE_FLAG_LOW);
  prevFlag = stmlib::GATE_FLAG_LOW;
  shapeLp = slopeLp = smoothLp = shiftLp = 0.f;
}

void MiTides::block(const In& in, double* const* out)
{
  constexpr int kTb = 8; // kAudioBlockSize of MiTides
  const auto outputMode = static_cast<tides::OutputMode>(std::clamp(in.outputMode, 0, 3));
  const auto rampMode = static_cast<tides::RampMode>(std::clamp(in.rampMode, 0, 2));
  const auto range = static_cast<tides::Range>(in.range);
  (void)kTidesRatios; // the ratio is only used with a clock
  tides::PolySlopeGenerator::OutputSample buf[kTb];
  for (int count = 0; count < kBlock; count += kTb)
  {
    stmlib::GateFlags* flags = noGate;
    if (in.trigAudio && in.trig != nullptr)
    {
      flags = gateInput;
      for (int i = 0; i < kTb; ++i)
      {
        const bool t = in.trig[count + i] > 0.01;
        prevFlag = stmlib::ExtractGateFlags(prevFlag, t);
        gateInput[i] = prevFlag;
      }
    }
    float frequency = float(in.freq) * float(1.0 / kSR);
    frequency = std::min(std::max(frequency, 0.f), 0.4f);
    const float shape = cf(in.shape, 0.f, 1.f), slope = cf(in.slope, 0.f, 1.f), smooth = cf(in.smooth, 0.f, 1.f),
                shift = cf(in.shift, 0.f, 1.f);
    ONE_POLE(shapeLp, shape, 0.1f);
    ONE_POLE(slopeLp, slope, 0.1f);
    ONE_POLE(smoothLp, smooth, 0.1f);
    ONE_POLE(shiftLp, shift, 0.1f);
    gen.Render(rampMode, outputMode, range, frequency, slopeLp, shapeLp, smoothLp, shiftLp, flags, nullptr, buf,
               kTb);
    for (int i = 0; i < kTb; ++i)
      for (int j = 0; j < 4; ++j) out[j][count + i] = double(buf[i].channel[j] * 0.1f);
  }
}

// ===========================================================================
// MiOmi
// ===========================================================================

void MiOmi::start()
{
  std::memset(static_cast<void*>(&part), 0, sizeof(omi::Part));
  ps = omi::PerformanceState{};
  ps.note = 48;
  ps.strength = 0.5f;
  ps.modulation = 0.f;
  ps.gate = false;
  part.Init(float(kSR));
  uint32_t seed = 0x1fff7a10;
  part.Seed(&seed, 3);
}

void MiOmi::block(const In& in, double* outL, double* outR)
{
  omi::Patch* p = part.mutable_patch();
  p->exciter_envelope_shape = cf(in.contour, 0.f, 1.f);
  p->exciter_bow_level = cf(in.detune, 0.f, 1.f);
  p->exciter_blow_level = cf(in.level1, 0.f, 1.f);
  p->exciter_strike_level = cf(in.level2, 0.f, 1.f);
  p->exciter_blow_meta = cf(in.ratio1, 0.f, 1.f);
  p->exciter_strike_meta = cf(in.ratio2, 0.f, 1.f);
  p->exciter_blow_timbre = cf(in.fm1, 0.f, 1.f);
  p->exciter_strike_timbre = cf(in.fm2, 0.f, 1.f);
  p->exciter_bow_timbre = cf(in.fb, 0.f, 1.f);
  p->cross_fb = cf(in.xfb, 0.f, 1.f);
  p->resonator_geometry = cf(in.filterMode, 0.f, 1.f);
  p->resonator_brightness = cf(in.cutoff, 0.f, 1.f);
  p->resonance = cf(in.reson, 0.f, 1.f) * 10.f;
  p->resonator_damping = cf(in.env, 0.f, 1.f);
  p->resonator_position = cf(in.rotate, 0.f, 1.f);
  p->space = cf(in.space, 0.f, 1.f);
  ps.strength = cf(in.strength, 0.f, 1.f);
  ps.note = cf(in.pit, 0.f, 127.f);
  ps.gate = in.gate > 0.0; // control rate gate: its first sample
  float silence[omi::kMaxBlockSize]{};
  float o[kBlock], a[kBlock];
  const int size = int(omi::kMaxBlockSize);
  for (int c = 0; c < kBlock; c += size) part.Process(ps, silence, o + c, a + c, size_t(size));
  for (int i = 0; i < kBlock; ++i)
  {
    outL[i] = softLimit(o[i]);
    outR[i] = softLimit(a[i]);
  }
}

} // namespace evry
