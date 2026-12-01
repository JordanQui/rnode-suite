// Engine quality bench: renders critical test sounds (high notes, FM, drive,
// ring mod, filter self-oscillation, filter response on noise) at every
// oversampling factor, as 32-bit float WAVs for the spectral analysis, and
// measures the CPU cost of a full 8 voice patch.
//   meta_quality <outdir> [maxOsIndex=4] [seconds=2]
//   meta_quality --filters        filter alone vs the analog prototype
//   meta_quality --clicks         automation clicks (exit code = clicks found)
//   meta_quality --dist           Evolver distortion vs evoPlugin's, level calibration
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <complex>

#include "dsp/Engine.h"
#include "dsp/Presets.h"
#include "legacy_filters.h"
#include "evo_distortion.h"

using namespace meta;

static void writeWavF(const std::string& path, const std::vector<float>& L, const std::vector<float>& R, int sr)
{
  FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) return;
  const uint32_t n = uint32_t(L.size());
  const uint32_t dataBytes = n * 8;
  auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
  auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
  std::fwrite("RIFF", 1, 4, f);
  u32(36 + dataBytes);
  std::fwrite("WAVEfmt ", 1, 8, f);
  u32(16);
  u16(3); // IEEE float
  u16(2);
  u32(uint32_t(sr));
  u32(uint32_t(sr) * 8);
  u16(8);
  u16(32);
  std::fwrite("data", 1, 4, f);
  u32(dataBytes);
  for (uint32_t i = 0; i < n; ++i)
  {
    std::fwrite(&L[i], 4, 1, f);
    std::fwrite(&R[i], 4, 1, f);
  }
  std::fclose(f);
}

struct Test
{
  std::string name;
  int note;
  std::function<void(Engine&)> setup;
};

// a clean, mono, dry starting point: section A only, every level at 0,
// no drift / CV noise / effects, filter open
static void base(Engine& e)
{
  const auto& defs = paramDefs();
  for (size_t i = 0; i < defs.size(); ++i) e.setParam(int(i), defs[i].def);
  for (int id : {int(drift), int(cvNoise), int(revMix), int(dlyMix), int(resoMix), int(glide), int(velSens), int(ampAttack), int(abMix), int(ringMod)})
    e.setParam(id, 0.f);
  e.setParam(ampRelease, 20.f);
  e.setParam(playMode, float(kPlayMono));
  for (int id : {aS1Lvl, aS2Lvl, aS3Lvl, aTriLvl, aPlsLvl, aNoise, aFm, aDrive, aRes}) e.setParam(id, 0.f);
  e.setParam(aCutoff, 100.f);
  e.setParam(aKeyTrack, 0.f);
  e.setParam(aLevel, 80.f);
}


// ---------------------------------------------------------------------------
// Direct filter bench: self-oscillation pitch, and the small signal response
// against the analog prototype (1 + k) / ((1 + s/wc)^4 + 1.2 k), at the rates
// the engine runs the filter (1x = 48 kHz with 2x inside the filter).
using FilterFn = std::function<float(float x, float hz, float k)>;
struct FilterMaker
{
  std::string name;
  std::function<FilterFn(float rate, int ovs)> make;
};

static float selfOscHz(const FilterFn& f, float rate, float hz, float& rms)
{
  const int n = int(rate * 1.5f);
  std::vector<float> y(static_cast<size_t>(n));
  for (int i = 0; i < n; ++i) y[size_t(i)] = f(0.f, hz, OtaLowpass::loopGain(1.f, true));
  double first = -1, last = -1;
  int count = 0;
  double sum = 0;
  for (int i = n / 2; i < n - 1; ++i)
  {
    sum += double(y[size_t(i)]) * y[size_t(i)];
    if (y[size_t(i)] < 0.f && y[size_t(i + 1)] >= 0.f)
    {
      const double t = i + y[size_t(i)] / (y[size_t(i)] - y[size_t(i + 1)]);
      if (first < 0) first = t;
      last = t;
      ++count;
    }
  }
  rms = float(std::sqrt(sum / (n / 2)));
  return count > 2 && rms > 1e-3f ? float((count - 1) / (last - first) * rate) : 0.f;
}

static std::complex<double> dft(const std::vector<float>& h, double f, double rate)
{
  std::complex<double> acc = 0, w = 1;
  const std::complex<double> step = std::polar(1.0, -2.0 * 3.141592653589793 * f / rate);
  for (float v : h)
  {
    acc += double(v) * w;
    w *= step;
  }
  return acc;
}

static void filterBench()
{
  const std::vector<FilterMaker> makers = {
    {"old", [](float rate, int ovs) {
       auto st = std::make_shared<LegacyOtaLowpass>();
       st->reset();
       return FilterFn([st, rate, ovs](float x, float hz, float k) { return st->process(x, hz, k, true, rate, ovs); });
     }},
    {"zdf1", [](float rate, int ovs) {
       auto st = std::make_shared<OtaLowpass>();
       st->reset();
       return FilterFn([st, rate, ovs](float x, float hz, float k) { return st->process(x, hz, k, true, rate, ovs, 1); });
     }},
    {"zdf2", [](float rate, int ovs) {
       auto st = std::make_shared<OtaLowpass>();
       st->reset();
       return FilterFn([st, rate, ovs](float x, float hz, float k) { return st->process(x, hz, k, true, rate, ovs, 2); });
     }},
    {"zdf4", [](float rate, int ovs) {
       auto st = std::make_shared<OtaLowpass>();
       st->reset();
       return FilterFn([st, rate, ovs](float x, float hz, float k) { return st->process(x, hz, k, true, rate, ovs, 4); });
     }},
  };
  const int factors[] = {1, 2, 4, 8, 16};
  std::printf("SELF-OSCILLATION (res 100): measured pitch in cents from the cutoff, rms\n");
  for (const auto& m : makers)
    for (int fa : factors)
    {
      const float rate = 48000.f * float(fa);
      const int ovs = fa == 1 ? 2 : 1;
      std::printf("%-5s %2dx ", m.name.c_str(), fa);
      for (float hz : {250.f, 1000.f, 4000.f, 8000.f, 12000.f, 16000.f})
      {
        auto f = m.make(rate, ovs);
        float rms = 0.f;
        const float got = selfOscHz(f, rate, hz, rms);
        if (got > 0.f) std::printf(" %5.0fHz %+5.0fc %.2f |", hz, 1200.f * std::log2(got / hz), rms);
        else std::printf(" %5.0fHz   none      |", hz);
      }
      std::printf("\n");
    }
  std::printf("\nSMALL SIGNAL RESPONSE: dB error vs analog at fc/2, fc, 2fc  (res 0 / res 70)\n");
  for (const auto& m : makers)
    for (int fa : factors)
    {
      const float rate = 48000.f * float(fa);
      const int ovs = fa == 1 ? 2 : 1;
      std::printf("%-5s %2dx ", m.name.c_str(), fa);
      for (float res : {0.f, 0.7f})
        for (float hz : {1000.f, 8000.f, 16000.f})
        {
          const float k = OtaLowpass::loopGain(res, true);
          auto f = m.make(rate, ovs);
          // settle the start-up state, then a tiny impulse (linear region)
          for (int i = 0; i < int(rate); ++i) f(0.f, hz, 0.f);
          for (int i = 0; i < int(rate * 0.5f); ++i) f(0.f, hz, k);
          std::vector<float> h(static_cast<size_t>(rate * 0.5f));
          for (size_t i = 0; i < h.size(); ++i) h[i] = f(i == 0 ? 1e-3f : 0.f, hz, k) * 1e3f;
          float worst = 0.f;
          for (float r : {0.5f, 1.f, 2.f})
          {
            const double fr = double(hz * r);
            if (fr > 21000.0) continue;
            const std::complex<double> sa(0.0, fr / hz);
            const auto p = (1.0 + sa) * (1.0 + sa) * (1.0 + sa) * (1.0 + sa);
            const double ana = std::abs((1.0 + k) / (p + 1.2 * k));
            const double dig = std::abs(dft(h, fr, rate));
            const float e = float(20.0 * std::log10(dig / ana));
            if (std::abs(e) > std::abs(worst)) worst = e;
          }
          std::printf(" %s%5.0f %+5.1fdB", res > 0.f ? "r" : " ", hz, worst);
        }
      std::printf("\n");
    }
}


// ---------------------------------------------------------------------------
// Effect automation clicks: a sustained sine through an effect whose fader is
// moved by a curve (jumps included). A click is a jump in the waveform: the
// 4th difference of a 220 Hz sine is ~ -120 dB, a step shows at once.
struct ClickCase
{
  std::string name;
  int fader;
  int shape;
  float hz;
  float depth = 100.f;
};

// held: -1 = the curve plays its shape, 0 / 1 = the curve held at its bottom / top
static float clickScore(const ClickCase& cc, std::vector<float>* keep = nullptr, int held = -1)
{
  auto tables = std::make_unique<CurveTables>();
  float tab[kCurveTable + 1];
  for (int f = 0; f < kNumFaders; ++f)
  {
    renderTable(defaultCurve(f), tab);
    tables->store(f, tab);
  }
  auto eng = std::make_unique<Engine>();
  base(*eng);
  eng->setParam(aS1Lvl, 100.f);
  eng->setParam(aLevel, 70.f);
  // section B: a pure sine too (A/B mix, ring mod)
  for (int id : {bS2Lvl, bS3Lvl, bTriLvl, bPlsLvl, bNoise, bFm, bDrive, bRes}) eng->setParam(id, 0.f);
  eng->setParam(bS1Lvl, 100.f);
  eng->setParam(bS1Pitch, 7.f);
  eng->setParam(bCutoff, 100.f);
  eng->setParam(bKeyTrack, 0.f);
  eng->setParam(revMix, cc.fader == -2 ? 0.f : 60.f);
  if (cc.fader >= 0)
  {
    if (held < 0) renderTable(makeShape(cc.shape), tab);
    else renderTable(CurvePoints{{0.f, float(held), 0.f}, {1.f, float(held), 0.f}}, tab);
    tables->store(cc.fader, tab);
    eng->setParam(curveParam(cc.fader, kCurveMode), float(kModeAbsolute));
    eng->setParam(curveParam(cc.fader, kCurveTrig), float(kTrigFree));
    eng->setParam(curveParam(cc.fader, kCurveRate), kRateFreeMax * std::log(cc.hz * 600.f) / std::log(24000.f));
    eng->setParam(curveParam(cc.fader, kCurveDepth), cc.depth);
  }
  eng->setCurves(tables.get());
  eng->prepare(48000.0);
  eng->noteOn(57, 1.f); // 220 Hz
  const int total = 48000 * 6;
  std::vector<float> L(static_cast<size_t>(total)), R(static_cast<size_t>(total));
  for (int pos = 0; pos < total; pos += 256) eng->process(L.data() + pos, R.data() + pos, 256);
  // energy above 3 kHz (two 2nd order Butterworth high-pass): a pure sine
  // leaves nothing, a smooth fade almost nothing, a click a broadband burst
  struct Biquad
  {
    double b0, b1, b2, a1, a2, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    double run(double x)
    {
      const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
      x2 = x1;
      x1 = x;
      y2 = y1;
      y1 = y;
      return y;
    }
  };
  const double w0 = 2.0 * 3.141592653589793 * 3000.0 / 48000.0, al = std::sin(w0) / (2.0 * 0.7071), cw = std::cos(w0);
  const double a0 = 1.0 + al;
  const Biquad hp{(1 + cw) / 2 / a0, -(1 + cw) / a0, (1 + cw) / 2 / a0, -2 * cw / a0, (1 - al) / a0};
  float worst = 0.f;
  for (const auto* x : {&L, &R})
  {
    Biquad h1 = hp, h2 = hp;
    for (int i = 0; i < total; ++i)
    {
      const double y = h2.run(h1.run(double((*x)[size_t(i)])));
      if (i >= 48000) worst = std::max(worst, float(std::abs(y)));
    }
  }
  if (keep) *keep = L;
  return float(20.0 * std::log10(std::max(double(worst), 1e-9))); // peak dBFS above 3 kHz
}

static int clickBench(float limitDb)
{
  const std::vector<ClickCase> cases = {
    {"no curve", -1, 0, 1.f},
    {"no curve, reverb off", -2, 0, 1.f},
    {"reverb size, square 2 Hz", revSize, kShapeSquare, 2.f},
    {"reverb size, ramp 4 Hz (loops)", revSize, kShapeRampUp, 4.f},
    {"reverb size, sine 8 Hz", revSize, kShapeSine, 8.f},
    {"reverb damp, square 2 Hz", revDamp, kShapeSquare, 2.f},
    {"reverb mix, square 2 Hz", revMix, kShapeSquare, 2.f},
    {"reverb mix, random steps 4 Hz", revMix, kShapeRandomSteps, 4.f},
    {"delay mix, square 2 Hz", dlyMix, kShapeSquare, 2.f},
    {"delay feedback, square 2 Hz", dlyFb, kShapeSquare, 2.f},
    {"delay time, square 1 Hz", dlyTime, kShapeSquare, 1.f},
    {"resochord mix, square 2 Hz", resoMix, kShapeSquare, 2.f},
    {"resochord decay, square 2 Hz", resoDecay, kShapeSquare, 2.f},
    {"resochord damp, square 2 Hz", resoDamp, kShapeSquare, 2.f},
    {"A/B mix, square 2 Hz", abMix, kShapeSquare, 2.f},
    {"ring mod, square 2 Hz", ringMod, kShapeSquare, 2.f},
    {"A sine 1 level, square 2 Hz", aS1Lvl, kShapeSquare, 2.f},
    {"A level, square 2 Hz", aLevel, kShapeSquare, 2.f},
    {"A pan, square 2 Hz", aPan, kShapeSquare, 2.f},
    {"A cutoff, square 2 Hz", aCutoff, kShapeSquare, 2.f},
    {"A FM (0..30 %), square 2 Hz", aFm, kShapeSquare, 2.f, 30.f},
    {"A drive (0..30 %), square 2 Hz", aDrive, kShapeSquare, 2.f, 30.f},
    {"A noise, square 2 Hz", aNoise, kShapeSquare, 2.f, 0.f},
    {"distortion, square 2 Hz", distortion, kShapeSquare, 2.f},
    {"distortion (0..20 %), square 2 Hz", distortion, kShapeSquare, 2.f, 20.f},
  };
  int bad = 0;
  std::printf("peak level above 3 kHz (dBFS), 220 Hz sines through the automated fader\n");
  std::printf("  (moving: the curve plays; held: the same sound with the curve held at each end;\n"
              "   a click is what the moving curve adds above the held sound)\n");
  for (const auto& c : cases)
  {
    const float sc = clickScore(c);
    const float held = c.fader >= 0 ? std::max(clickScore(c, nullptr, 0), clickScore(c, nullptr, 1)) : sc;
    const float excess = sc - held;
    const bool click = excess > limitDb && sc > -70.f; // audible: a burst above -70 dBFS
    bad += click ? 1 : 0;
    std::printf("  %-34s moving %7.1f  held %7.1f  excess %+6.1f dB %s\n", c.name.c_str(), sc, held, excess,
                click ? "<-- click" : "");
  }
  return bad;
}

// ---------------------------------------------------------------------------
// Evolver distortion: MetaSynth's stage against evoPlugin's DistortionGate,
// sample for sample, and the level a MetaSynth voice brings to it (kLevel).
static int distBench()
{
  int bad = 0;
  // bursts of a decaying 220 Hz sine with gaps, at the 4x engine rate: the
  // gate opens, chops the tail into crackles, closes
  const float sr = 192000.f;
  const int n = int(sr * 2.f);
  std::vector<float> x(static_cast<size_t>(n));
  for (int i = 0; i < n; ++i)
  {
    const double t = double(i) / double(sr), tb = std::fmod(t, 0.5);
    x[size_t(i)] = tb < 0.4 ? float(0.5 * std::exp(-tb * 20.0) * std::sin(2.0 * 3.141592653589793 * 220.0 * t)) : 0.f;
  }
  std::printf("same stage as evoPlugin (decaying bursts, gate opening and closing, 192 kHz):\n");
  for (float amount : {2.f, 20.f, 60.f, 99.f})
  {
    evoref::DistortionGate ref;
    EvoDistortion mine;
    double err = 0.0, peak = 0.0;
    int gated = 0;
    float l[64], r[64];
    for (int pos = 0; pos < n; pos += 64)
    {
      for (int k = 0; k < 64; ++k) l[k] = r[k] = x[size_t(pos + k)] / EvoDistortion::kLevel;
      mine.process(l, r, 64, amount, sr, pos == 0);
      for (int k = 0; k < 64; ++k)
      {
        float a = x[size_t(pos + k)], b = a;
        ref.process(a, b, amount, sr);
        err = std::max(err, double(std::abs(a - l[k] * EvoDistortion::kLevel)));
        peak = std::max(peak, double(std::abs(a)));
        gated += std::abs(a) < 0.05f * std::abs(x[size_t(pos + k)]) ? 1 : 0; // tail cut by the gate
      }
    }
    const double db = 20.0 * std::log10(std::max(err, 1e-12) / peak);
    const bool ok = db < -100.0;
    bad += ok ? 0 : 1;
    std::printf("  amount %4.0f: max difference %7.1f dB of the peak (%.3f), %5.1f ms gated %s\n", amount, db, peak,
                1000.0 * gated / sr, ok ? "" : "<-- differs");
  }

  // level a MetaSynth voice brings to the stage (voice output, before the
  // engine's mono / poly gain and the volume), against an Evolver voice at
  // its A/D: Init (2 saws, filter open) peak 0.42 rms 0.24, Basic Saw 0.36 / 0.13
  std::printf("voice level at the distortion input (x kLevel = %.1f, Evolver Init: peak 0.42 rms 0.24):\n",
              double(EvoDistortion::kLevel));
  float tab[kCurveTable + 1];
  std::vector<double> peaks;
  for (const auto& pr : factoryPresets())
  {
    auto tables = std::make_unique<CurveTables>();
    for (int f = 0; f < kNumFaders; ++f)
    {
      renderTable(defaultCurve(f), tab);
      tables->store(f, tab);
    }
    for (auto& [f, pts] : pr.curves)
    {
      renderTable(pts, tab);
      tables->store(f, tab);
    }
    auto e = std::make_unique<Engine>();
    const auto& defs = paramDefs();
    for (size_t i = 0; i < defs.size(); ++i) e->setParam(int(i), defs[i].def);
    for (auto& [id, v] : pr.values) e->setParam(id, v);
    for (int id : {int(revMix), int(dlyMix), int(resoMix), int(distortion)}) e->setParam(id, 0.f);
    for (int id : {int(revMix), int(dlyMix), int(resoMix), int(distortion)}) e->setParam(curveParam(id, kCurveMode), 0.f);
    e->setParam(playMode, float(kPlayMono));
    e->setCurves(tables.get());
    e->prepare(48000.0);
    e->noteOn(48, 0.8f);
    const int total = 48000 * 3;
    std::vector<float> L(static_cast<size_t>(total)), R(static_cast<size_t>(total));
    for (int pos = 0; pos < total; pos += 256) e->process(L.data() + pos, R.data() + pos, 256);
    const float v = e->getParam(volume) / 100.f;
    const double g = 2.0 * double(v * v * 1.6f); // mono gain x volume
    double pk = 0.0, ss = 0.0;
    for (int i = 48000; i < total; ++i)
    {
      const double m = std::max(std::abs(double(L[size_t(i)])), std::abs(double(R[size_t(i)]))) / g;
      pk = std::max(pk, m);
      ss += m * m;
    }
    const double rms = std::sqrt(ss / double(total - 48000));
    peaks.push_back(pk);
    std::printf("  %-22s peak %.3f rms %.3f  -> at the stage peak %.2f rms %.2f\n", pr.name.c_str(), pk, rms,
                pk * EvoDistortion::kLevel, rms * EvoDistortion::kLevel);
  }
  std::sort(peaks.begin(), peaks.end());
  std::printf("  median voice peak %.3f -> %.2f at the stage\n", peaks[peaks.size() / 2],
              peaks[peaks.size() / 2] * EvoDistortion::kLevel);
  return bad;
}

static float cutoffValue(float hz) { return 100.f * std::log(hz / 20.f) / std::log(1000.f); }

int main(int argc, char** argv)
{
  if (argc > 1 && std::string(argv[1]) == "--clickdump")
  {
    std::vector<float> L;
    clickScore({"no curve", -1, 0, 1.f}, &L);
    writeWavF(argc > 2 ? argv[2] : "click.wav", L, L, 48000);
    return 0;
  }
  if (argc > 1 && std::string(argv[1]) == "--dist") return distBench();
  if (argc > 1 && std::string(argv[1]) == "--clicks") return clickBench(argc > 2 ? float(std::atof(argv[2])) : 6.f);
  if (argc > 1 && std::string(argv[1]) == "--filters")
  {
    filterBench();
    return 0;
  }
  const std::string out = argc > 1 ? argv[1] : ".";
  const int maxOs = argc > 2 ? std::atoi(argv[2]) : 4;
  const float seconds = argc > 3 ? float(std::atof(argv[3])) : 2.f;
  const int sr = 48000;
  auto tables = std::make_unique<CurveTables>();
  float tab[kCurveTable + 1];
  for (int f = 0; f < kNumFaders; ++f)
  {
    renderTable(defaultCurve(f), tab);
    tables->store(f, tab);
  }

  std::vector<Test> tests = {
    {"pulse_C7", 96, [](Engine& e) { e.setParam(aPlsLvl, 100.f); e.setParam(aPlsWidth, 30.f); }},
    {"pulse_C8", 108, [](Engine& e) { e.setParam(aPlsLvl, 100.f); e.setParam(aPlsWidth, 30.f); }},
    // oscillator alone: linear high pass at 20 Hz instead of the lowpass
    {"pulse_C7_nofilter", 96, [](Engine& e) {
       e.setParam(aPlsLvl, 100.f); e.setParam(aPlsWidth, 30.f); e.setParam(aFltType, float(kHp)); e.setParam(aCutoff, 0.f); }},
    {"fm30_C5", 72, [](Engine& e) {
       e.setParam(aS1Lvl, 100.f); e.setParam(aS2Pitch, 12.f); e.setParam(aS3Pitch, 24.f); e.setParam(aFm, 30.f); }},
    {"fm50_C4", 60, [](Engine& e) {
       e.setParam(aS1Lvl, 100.f); e.setParam(aS2Pitch, 12.f); e.setParam(aS3Pitch, 24.f); e.setParam(aFm, 50.f); }},
    {"fm50_C6", 84, [](Engine& e) {
       e.setParam(aS1Lvl, 100.f); e.setParam(aS2Pitch, 12.f); e.setParam(aS3Pitch, 24.f); e.setParam(aFm, 50.f); }},
    {"fm70_C4", 60, [](Engine& e) {
       e.setParam(aS1Lvl, 100.f); e.setParam(aS2Pitch, 12.f); e.setParam(aS3Pitch, 24.f); e.setParam(aFm, 70.f); }},
    {"tri_C8", 108, [](Engine& e) { e.setParam(aTriLvl, 100.f); }},
    {"fm_C6", 84, [](Engine& e) {
       e.setParam(aS1Lvl, 100.f); e.setParam(aS2Pitch, 12.f); e.setParam(aS3Pitch, 24.f); e.setParam(aFm, 100.f); }},
    {"fm_C7", 96, [](Engine& e) {
       e.setParam(aS1Lvl, 100.f); e.setParam(aS2Pitch, 12.f); e.setParam(aS3Pitch, 24.f); e.setParam(aFm, 100.f); }},
    {"fm_wide_C5", 72, [](Engine& e) {
       e.setParam(aS1Lvl, 100.f); e.setParam(aS2Pitch, 36.f); e.setParam(aS3Pitch, 48.f); e.setParam(aFm, 100.f); }},
    {"drive_C6", 84, [](Engine& e) {
       e.setParam(aS1Lvl, 70.f); e.setParam(aPlsLvl, 70.f); e.setParam(aPlsWidth, 50.f); e.setParam(aDrive, 100.f); }},
    {"ring_C6", 84, [](Engine& e) {
       e.setParam(aS1Lvl, 100.f); e.setParam(bS1Lvl, 100.f); e.setParam(bS1Pitch, 24.f);
       for (int id : {bS2Lvl, bS3Lvl, bTriLvl, bPlsLvl, bNoise, bFm, bDrive, bRes}) e.setParam(id, 0.f);
       e.setParam(bCutoff, 100.f); e.setParam(bKeyTrack, 0.f); e.setParam(bPan, 0.f); e.setParam(aPan, 0.f);
       e.setParam(abMix, 50.f); e.setParam(ringMod, 100.f); }},
    // filter alone, self-oscillating at ~2 / 8 kHz (nominal), no input
    {"selfosc_2k", 60, [](Engine& e) { e.setParam(aRes, 100.f); e.setParam(aCutoff, cutoffValue(2000.f)); }},
    {"selfosc_8k", 60, [](Engine& e) { e.setParam(aRes, 100.f); e.setParam(aCutoff, cutoffValue(8000.f)); }},
    // driven resonant filter on a saw-like pulse
    {"reso_drive_C4", 60, [](Engine& e) {
       e.setParam(aPlsLvl, 100.f); e.setParam(aPlsWidth, 50.f); e.setParam(aDrive, 60.f); e.setParam(aRes, 85.f);
       e.setParam(aCutoff, cutoffValue(3000.f)); }},
    // filter response on white noise (res 0 / 70), LP24 / LP12
    {"noise_lp24_8k", 60, [](Engine& e) { e.setParam(aNoise, 100.f); e.setParam(aCutoff, cutoffValue(8000.f)); }},
    {"noise_lp24_8k_res70", 60, [](Engine& e) {
       e.setParam(aNoise, 100.f); e.setParam(aCutoff, cutoffValue(8000.f)); e.setParam(aRes, 70.f); }},
    {"noise_lp24_2k_res70", 60, [](Engine& e) {
       e.setParam(aNoise, 100.f); e.setParam(aCutoff, cutoffValue(2000.f)); e.setParam(aRes, 70.f); }},
    {"noise_lp12_8k", 60, [](Engine& e) {
       e.setParam(aNoise, 100.f); e.setParam(aCutoff, cutoffValue(8000.f)); e.setParam(aFltType, float(kLp12)); }},
    {"noise_bp_4k", 60, [](Engine& e) {
       e.setParam(aNoise, 100.f); e.setParam(aCutoff, cutoffValue(4000.f)); e.setParam(aRes, 60.f);
       e.setParam(aFltType, float(kBp)); }},
    // Evolver distortion at full drive (+40 dB): ADAA tanh at the engine rate
    {"dist_C6", 84, [](Engine& e) { e.setParam(aS1Lvl, 100.f); e.setParam(distortion, 100.f); }},
    {"dist60_pulse_C5", 72, [](Engine& e) {
       e.setParam(aPlsLvl, 100.f); e.setParam(aPlsWidth, 30.f); e.setParam(distortion, 60.f); }},
    // low sine: pitch precision of the phase accumulators (drone range)
    {"sine_C1", 24, [](Engine& e) { e.setParam(aS1Lvl, 100.f); }},
  };

  for (int os = 0; os <= maxOs; ++os)
    for (const auto& t : tests)
    {
      auto eng = std::make_unique<Engine>();
      base(*eng);
      t.setup(*eng);
      eng->setParam(oversampling, float(os));
      eng->setCurves(tables.get());
      eng->prepare(sr);
      const int total = int(seconds * float(sr));
      std::vector<float> L(size_t(total), 0.f), R(size_t(total), 0.f);
      eng->noteOn(t.note, 1.f);
      for (int pos = 0; pos < total; pos += 256)
        eng->process(L.data() + pos, R.data() + pos, std::min(256, total - pos));
      writeWavF(out + "/" + t.name + "_" + std::to_string(1 << os) + "x.wav", L, R, sr);
    }

  // CPU: 8 voices, both sections fully loaded, every effect on
  for (int os = 0; os <= std::min(maxOs, 3); ++os)
  {
    auto eng = std::make_unique<Engine>();
    const auto& defs = paramDefs();
    for (size_t i = 0; i < defs.size(); ++i) eng->setParam(int(i), defs[i].def);
    for (int s = 0; s < 2; ++s)
    {
      const int o = s * kSectionFaders;
      for (int id : {aS1Lvl, aS2Lvl, aS3Lvl, aTriLvl, aPlsLvl, aNoise}) eng->setParam(id + o, 60.f);
      eng->setParam(aFm + o, 50.f);
      eng->setParam(aDrive + o, 50.f);
      eng->setParam(aRes + o, 50.f);
    }
    eng->setParam(ringMod, 30.f);
    eng->setParam(distortion, 40.f);
    eng->setParam(resoMix, 40.f);
    eng->setParam(dlyMix, 30.f);
    eng->setParam(revMix, 30.f);
    eng->setParam(playMode, float(kPlayPoly));
    eng->setParam(voices, 8.f);
    eng->setParam(oversampling, float(os));
    eng->setCurves(tables.get());
    eng->prepare(sr);
    for (int nn : {48, 52, 55, 59, 62, 65, 69, 72}) eng->noteOn(nn, 0.8f);
    const int total = sr * 4;
    std::vector<float> L(static_cast<size_t>(total)), R(static_cast<size_t>(total));
    const auto t0 = std::chrono::steady_clock::now();
    for (int pos = 0; pos < total; pos += 256) eng->process(L.data() + pos, R.data() + pos, 256);
    const double cpu = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("cpu %2dx : %5.1f%% of one core (8 voices, everything on)\n", 1 << os, 100.0 * cpu / 4.0);
  }
  return 0;
}
