#include "HatModels.h"

#include <BinaryData.h>
#include <juce_dsp/juce_dsp.h>

#include <complex>
#include <cstring>

namespace hht
{
namespace
{
using Complex = std::complex<float>;
constexpr double analysisRate = 48000.;

// Stereo Fourier coefficients, with adjacent bins belonging to the same measured peak.
struct Band { int end; float hz; };
struct Bin { Complex positive, negative; };

template <typename T>
T read(const char*& data)
{
  T value;
  std::memcpy(&value, data, sizeof(value));
  data += sizeof(value);
  return value;
}

struct Layer
{
  int size, hop, frames;
  std::vector<Band> bands;
  std::vector<Bin> bins;
  std::vector<float> window;
  std::vector<bool> silent;

  explicit Layer(const char*& data)
      : size(int(read<uint32_t>(data))), hop(size/4), frames(int(read<uint32_t>(data)))
  {
    const auto count = read<uint32_t>(data);
    for (unsigned i = 0; i < count; ++i)
    {
      const int end = int(read<uint32_t>(data));
      bands.push_back({end, read<float>(data)});
    }
    std::vector<float> scales(size_t(frames), 0.f);
    for (auto& scale : scales) scale = read<float>(data);
    bins.reserve(size_t(frames) * size_t(size/2+1));
    for (float scale : scales)
    {
      silent.push_back(scale <= 1.01e-15f);
      for (int k = 0; k <= size/2; ++k)
      {
        const float lr = scale*read<int16_t>(data), li = scale*read<int16_t>(data);
        const float rr = scale*read<int16_t>(data), ri = scale*read<int16_t>(data);
        // Pack the real left and right inverse transforms into one complex transform.
        bins.push_back({{lr-ri, li+rr}, {lr+ri, rr-li}});
      }
    }
    for (int i = 0; i < size; ++i)
      window.push_back(float((1.-std::cos(kTwoPi*i/size))/3.)); // Hann / overlapping squared sum
  }
};

struct Bank
{
  const char* cursor = RideBank::IstanbulRide_bin;
  int duration = int(read<uint32_t>(cursor));
  Layer attack{cursor}, body{cursor};
};

const Bank& bank()
{
  static const Bank shared;
  return shared;
}

struct Partial
{
  double cycles = 0., increment = 0.;
  float gain = 1.f;
  int shift = 0;
};

class LayerVoice
{
public:
  explicit LayerVoice(const Layer& layer)
      : source(layer), fft(int(std::log2(layer.size))), partials(layer.bands.size()),
        spectrum(size_t(layer.size)), wave(size_t(layer.size)), overlap(size_t(layer.size)) {}

  void reset(Rng& rng, double softness)
  {
    std::fill(overlap.begin(), overlap.end(), Complex{});
    std::fill(partials.begin(), partials.end(), Partial{});
    // Change the excitation phase slightly under a broad mallet contact.
    // Close bins of a resonance keep the same phase shift on both channels.
    for (auto& partial : partials) partial.cycles = 0.13*softness*rng.bi();
    position = frame = 0;
    previousPitch = -1.;
  }

  Complex next(const HitParams& p, double softness)
  {
    if (frame == source.frames && position >= source.frames*source.hop) return {};
    if (position % source.hop == 0)
    {
      update(p, softness);
      // The first three windows start before the strike. Synthesize only their audible suffix.
      if (position == 0)
        for (int skip = 3; skip > 0; --skip) addFrame(skip*source.hop);
      if (frame < source.frames) addFrame(0);
    }
    const size_t index = size_t(position++ & (source.size-1));
    const auto result = overlap[index];
    overlap[index] = {};
    return result;
  }

private:
  void update(const HitParams& p, double soft)
  {
    const double pitch = p.hz/600., spread = p.s[2], width = p.s[3]/12., fold = p.s[4];
    if (pitch == previousPitch && spread == previousSpread && width == previousWidth
        && fold == previousFold && soft == previousSoft) return;
    previousPitch = pitch;
    previousSpread = spread;
    previousWidth = width;
    previousFold = fold;
    previousSoft = soft;
    const double binHz = analysisRate/source.size;
    // The longer contact of felt suppresses high plate modes at excitation.
    const double contact = soft*soft*0.00055;
    for (size_t i = 0; i < partials.size(); ++i)
    {
      const double hz = source.bands[i].hz;
      const double centre = 600.*std::exp2(width*std::round(std::log2(hz/600.)/width));
      const double moved = pitch * (spread == 1. ? hz : centre*std::pow(hz/centre, spread));
      const double dest = fold >= 23999. ? moved : std::remainder(moved, 2.*fold);
      auto& part = partials[i];
      const double delta = (dest-hz)/binHz;
      part.shift = int(std::round(delta));
      part.increment = delta*source.hop/source.size;
      const double loss = hz*pitch*contact;
      part.gain = float(1./(1.+loss*loss));
      if (frame == 0) part.cycles -= part.increment; // centre of earliest analysis window
    }
  }

  void addFrame(int skip)
  {
    const int n = source.size, half = n/2;
    const int current = frame++;
    if (source.silent[size_t(current)])
    {
      for (auto& part : partials) part.cycles = std::remainder(part.cycles+part.increment, 1.);
      return;
    }
    const Bin* bins = source.bins.data() + size_t(current)*size_t(half+1);
    std::fill(spectrum.begin(), spectrum.end(), Complex{});
    int begin = 0;
    for (size_t i = 0; i < partials.size(); ++i)
    {
      auto& part = partials[i];
      const int end = source.bands[i].end;
      const float phase = float(kTwoPi*part.cycles);
      const auto rotate = std::polar(part.gain, phase) * ((part.shift % 2) ? -1.f : 1.f);
      part.cycles = std::remainder(part.cycles+part.increment, 1.);
      const int first = std::max(begin, -half+1-part.shift);
      const int last = std::min(end, half-part.shift);
      for (int k = first; k < last; ++k)
      {
        const int to = k+part.shift;
        spectrum[size_t(to & (n-1))] += bins[k].positive*rotate;
        if (k != 0 && k != half)
          spectrum[size_t((-to) & (n-1))] += bins[k].negative*std::conj(rotate);
      }
      begin = end;
    }
    fft.perform(spectrum.data(), wave.data(), true);
    for (int i = skip; i < n; ++i)
      overlap[size_t((position+i-skip) & (n-1))] += wave[size_t(i)]*source.window[size_t(i)];
  }

  const Layer& source;
  juce::dsp::FFT fft;
  std::vector<Partial> partials;
  std::vector<Complex> spectrum, wave, overlap;
  int position = 0, frame = 0;
  double previousPitch = -1., previousSpread = 0., previousWidth = 0., previousFold = 0., previousSoft = 0.;
};

class AdditiveRide final : public ModelBase
{
public:
  EnvSpec envelope(const HitParams& p) const override { return EnvSpec::asr(0.00001, 1., p.s[5], -4.); }
  double life(const HitParams&) const override { return bank().duration/analysisRate; }

  void strike(VoiceCore& c, const HitParams& p) override
  {
    age = 0;
    c.gateSpec = envelope(p);
    c.gate.start(c.gateSpec, p.touchTime, c.r.sr);
    c.filter.strike(p, c.r);
    rightFilter.sc = c.filter.sc;
    rightFilter.strike(p, c.r);
    // Velocity changes the implement at impact. A mallet excites the plate over a longer contact.
    softness = 1.-p.s[0]*(1.-p.s[1]*(1.-p.velocity));
    attack.reset(c.rng, softness);
    body.reset(c.rng, softness);
    contactSamples = std::max(1., softness*softness*0.055*analysisRate);
  }

  void renderStereo(VoiceCore& c, const HitParams& p, double* left, double* right, int n) override
  {
    c.gateSpec = envelope(p);
    for (int i = 0; i < n; ++i)
    {
      const Complex x = attack.next(p, softness) + body.next(p, softness);
      const double contact = std::min(1., ++age/contactSamples);
      const double amp = p.amp*c.vca(p)*contact*(2.-contact);
      left[i] = c.hatFilter(x.real()*amp, p);
      right[i] = rightFilter.process(x.imag()*amp, p, c.r);
    }
  }

  void render(VoiceCore& c, const HitParams& p, double* out, int n) override
  {
    double right[64];
    while (n > 0)
    {
      const int count = std::min(n, 64);
      renderStereo(c, p, out, right, count);
      for (int i = 0; i < count; ++i) out[i] = 0.5*(out[i]+right[i]);
      n -= count;
      out += count;
    }
  }

private:
  LayerVoice attack{bank().attack}, body{bank().body};
  HatFilter rightFilter;
  int age = 0;
  double softness = 0., contactSamples = 1.;
};
} // namespace

std::unique_ptr<ModelBase> makeAdditiveRide() { return std::make_unique<AdditiveRide>(); }
} // namespace hht
