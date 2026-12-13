#include "Spectral.h"

#include <algorithm>


namespace granu
{

// atan2 in cycles (-0.5 .. 0.5), error ~1e-5 rad
static inline double atan2Cycles(double y, double x)
{
  const double ax = std::abs(x), ay = std::abs(y);
  const double mx = std::max(ax, ay), mn = std::min(ax, ay);
  const double a = mn / (mx + 1e-30);
  const double s = a * a;
  double r = ((-0.0464964749 * s + 0.15931422) * s - 0.327622764) * s * a + a;
  if (ay > ax) r = 1.57079637 - r;
  if (x < 0.0) r = 3.14159274 - r;
  if (y < 0.0) r = -r;
  return r * 0.159154943;
}

static inline double wrap01(double x) { return x - std::floor(x); }

void fillGrainWindow(double tilt, double curve, double* out)
{
  const double a = 0.5 + 0.45 * double(clampf(tilt, -1.0, 1.0));
  const double c = double(clampf(curve, -1.0, 1.0));
  for (int i = 0; i <= kWinSize; ++i)
  {
    const double x = double(i) / double(kWinSize);
    const double t = x < a ? x / a : (1.0 - x) / (1.0 - a);
    const double rc = 0.5 - 0.5 * std::cos(3.141592653589793 * std::clamp(t, 0.0, 1.0));
    const double w = c < 0.0 ? std::pow(rc, 1.0 - 3.0 * c) : 1.0 - std::pow(1.0 - rc, 1.0 + 10.0 * c);
    out[i] = double(w);
  }
  out[0] = out[kWinSize] = 0.0;
}

// ===========================================================================

SpectralShared::SpectralShared() = default;
SpectralShared::~SpectralShared() = default;

void SpectralShared::prepare()
{
  if (!ffts.empty()) return;
  for (int o = kMinFftOrder; o <= kMaxFftOrder; ++o)
  {
    ffts.push_back(std::make_unique<FftD>(o));
    const int n = 1 << o;
    std::vector<double> w(static_cast<size_t>(n), 0.0);
    for (int i = 0; i < n; ++i) w[size_t(i)] = double(0.5 - 0.5 * std::cos(6.283185307179586 * double(i) / double(n)));
    hannTables.push_back(std::move(w));
  }
  const size_t K = size_t(kMaxFft / 2 + 1);
  bufA.assign(size_t(2 * kMaxFft), 0.0);
  bufB.assign(size_t(2 * kMaxFft), 0.0);
  for (auto* v : {&mag, &freq, &phIn, &env, &tmp, &outMag, &outRel}) v->assign(K + 2, 0.0);
  outPeak.assign(K + 2, -1);
  peaks.assign(K + 2, 0);
}

FftD& SpectralShared::fft(int order) const { return *ffts[size_t(order - kMinFftOrder)]; }

// ===========================================================================

void SpectralVoice::prepare(uint32_t seed)
{
  const size_t bins = size_t(kMaxFft / 2 + 1);
  for (int c = 0; c < 2; ++c)
  {
    auto& C = ch[c];
    C.ola.assign(size_t(kMaxFft), 0.0);
    for (auto* v : {&C.held, &C.heldFreq, &C.prevPhase, &C.prevFreq, &C.curPhase, &C.curFreq}) v->assign(bins, 0.0);
    C.prevValid.assign(bins, 0);
    C.curValid.assign(bins, 0);
    C.rng.s = seed * 2654435761u + uint32_t(c) * 40503u + 7u;
  }
  rng.s = seed ^ 0xA5A5A5A5u;
  reset(11);
}

void SpectralVoice::reset(int order)
{
  ord = std::clamp(order, kMinFftOrder, kMaxFftOrder);
  N = 1 << ord;
  K = N / 2 + 1;
  hop = N / 4;
  olaPos = 0;
  untilFrame = 0;
  first = true;
  for (auto& C : ch)
  {
    if (C.ola.empty()) continue;
    std::fill(C.ola.begin(), C.ola.end(), 0.0);
    std::fill(C.held.begin(), C.held.end(), 0.0);
    std::fill(C.heldFreq.begin(), C.heldFreq.end(), 0.0);
    std::fill(C.prevValid.begin(), C.prevValid.end(), uint8_t(0));
    std::fill(C.curValid.begin(), C.curValid.end(), uint8_t(0));
  }
  std::fill(shown.begin(), shown.end(), -120.0);
}

void SpectralVoice::render(const SampleData& s, SpectralShared& sh, const SpectralParams& p, double centre,
                           double jitter, double* outL, double* outR, int n)
{
  if (p.order != ord) reset(p.order);
  const bool stereo = s.channels > 1;
  if (first)
  {
    untilFrame = sh.startDelay(hop);
    first = false;
  }
  for (int i = 0; i < n; ++i)
  {
    if (untilFrame <= 0)
    {
      const double c = centre + jitter * double(rng.bipolar());
      lastFrameCentre = c;
      frame(s, sh, p, 0, c, true);
      if (stereo) frame(s, sh, p, 1, c, false);
      untilFrame = hop;
    }
    outL[i] = ch[0].ola[size_t(olaPos)];
    ch[0].ola[size_t(olaPos)] = 0.0;
    if (stereo)
    {
      outR[i] = ch[1].ola[size_t(olaPos)];
      ch[1].ola[size_t(olaPos)] = 0.0;
    }
    else
      outR[i] = outL[i];
    if (++olaPos >= N) olaPos = 0;
    --untilFrame;
  }
}

void SpectralVoice::frame(const SampleData& s, SpectralShared& sh, const SpectralParams& p, int c, double centre,
                          bool display)
{
  auto& C = ch[c];
  auto& fft = sh.fft(ord);
  const double* w = sh.hann(ord);
  const int hopA = N / 4;
  double* A = sh.bufA.data();
  double* B = sh.bufB.data();
  double* mag = sh.mag.data();
  double* freq = sh.freq.data();
  double* phIn = sh.phIn.data();

  // --- analysis: two blocks a quarter block apart ------------------------------
  const int64_t startB = int64_t(std::llround(centre)) - N / 2;
  const int64_t startA = startB - hopA;
  const float* d = s.data(0, c); // stored float (lossless for the files), computed in double
  const int64_t len = s.length;
  for (int i = 0; i < N; ++i)
  {
    const int64_t ia = startA + i, ib = startB + i;
    A[i] = (ia >= 0 && ia < len) ? d[ia] * w[i] : 0.0;
    B[i] = (ib >= 0 && ib < len) ? d[ib] * w[i] : 0.0;
  }
  fft.forward(A);
  fft.forward(B);
  double maxMag = 0.0;
  const double expect = double(hopA) / double(N);
  for (int k = 0; k < K; ++k)
  {
    const double ra = A[2 * k], ia = A[2 * k + 1], rb = B[2 * k], ib = B[2 * k + 1];
    const double m = std::sqrt(rb * rb + ib * ib);
    const double pa = atan2Cycles(ia, ra), pb = atan2Cycles(ib, rb);
    double dp = pb - pa - double(k) * expect;
    dp -= std::round(dp);
    mag[k] = m;
    freq[k] = double(k) + dp * double(N) / double(hopA);
    phIn[k] = pb;
    maxMag = std::max(maxMag, m);
  }
  mag[0] = mag[K - 1] = 0.0;

  // --- amplitude threshold: only the strongest partials remain ----------------
  if (p.threshold > 0.0 && maxMag > 0.0)
  {
    const double t = p.threshold;
    const double cut = maxMag * std::pow(10.0, (-80.0 * (1.0 - t) * (1.0 - t) - 3.0 * t) / 20.0);
    for (int k = 0; k < K; ++k)
      if (mag[k] < cut) mag[k] = 0.0;
  }

  // --- amp smear: + blur across frequency, - sharpen (contrast) ---------------
  if (p.ampSmear > 0.001)
  {
    const int W = 1 + int(p.ampSmear * p.ampSmear * double(N) / 64.0);
    double* t = sh.tmp.data();
    double acc = 0.0;
    // running box sum of width 2W+1
    for (int k = 0; k < std::min(W, K); ++k) acc += mag[k];
    for (int k = 0; k < K; ++k)
    {
      if (k + W < K) acc += mag[k + W];
      if (k - W - 1 >= 0) acc -= mag[k - W - 1];
      t[k] = double(std::max(acc, 0.0) / double(2 * W + 1));
    }
    std::copy(t, t + K, mag);
  }
  else if (p.ampSmear < -0.001 && maxMag > 0.0)
  {
    const double e = 1.0 + 3.0 * -p.ampSmear;
    double e0 = 0.0, e1 = 0.0;
    for (int k = 0; k < K; ++k)
    {
      e0 += double(mag[k]) * mag[k];
      mag[k] = maxMag * std::pow(mag[k] / maxMag, e);
      e1 += double(mag[k]) * mag[k];
    }
    if (e1 > 0.0)
    {
      const double g = double(std::sqrt(e0 / e1));
      for (int k = 0; k < K; ++k) mag[k] *= g;
    }
  }

  // --- freeze: peak hold, decay growing to infinite, louder input overrides ---
  if (p.freeze > 0.001)
  {
    const double hopSec = double(hop) / p.hostSr;
    const double decay = p.freeze >= 0.999 ? 1.0 : std::exp(-hopSec / (0.1 * std::pow(300.0, p.freeze)));
    for (int k = 0; k < K; ++k)
    {
      const double held = C.held[size_t(k)] * decay;
      if (mag[k] >= held)
      {
        C.held[size_t(k)] = mag[k];
        C.heldFreq[size_t(k)] = freq[k];
      }
      else
      {
        C.held[size_t(k)] = held;
        mag[k] = held;
        freq[k] = C.heldFreq[size_t(k)];
      }
    }
  }
  else
  {
    std::copy(mag, mag + K, C.held.begin());
    std::copy(freq, freq + K, C.heldFreq.begin());
  }

  // --- spectral envelope for the formant shift --------------------------------
  const bool formantOn = p.formantLock || std::abs(p.formantRatio - 1.0) > 1e-4;
  double* env = sh.env.data();
  if (formantOn)
  {
    const int W = std::max(2, N / 256);
    double acc = 0.0;
    for (int k = 0; k < std::min(W, K); ++k) acc += mag[k];
    for (int k = 0; k < K; ++k)
    {
      if (k + W < K) acc += mag[k + W];
      if (k - W - 1 >= 0) acc -= mag[k - W - 1];
      env[k] = double(std::max(acc, 0.0) / double(2 * W + 1)) + 1e-9;
    }
  }

  // --- peaks and their regions, moved to the new pitch ------------------------
  double* outMag = sh.outMag.data();
  double* outRel = sh.outRel.data();
  int* outPeak = sh.outPeak.data();
  int* peaks = sh.peaks.data();
  std::fill(outMag, outMag + K, 0.0);
  std::fill(outPeak, outPeak + K, -1);
  std::fill(C.curValid.begin(), C.curValid.begin() + K, uint8_t(0));
  const double floorMag = std::max(maxMag * 1e-5, 1e-9);
  int np = 0;
  for (int k = 1; k < K - 1; ++k)
    if (mag[k] > floorMag && mag[k] > mag[k - 1] && mag[k] >= mag[k + 1]) peaks[np++] = k;

  const double kref = 1000.0 * double(N) / p.hostSr; // bend pivot: 1 kHz
  const double top = double(K - 1);
  const double hopCycles = double(hop) / double(N);
  for (int i = 0; i < np; ++i)
  {
    const int pk = peaks[i];
    const int lo = i == 0 ? 1 : (peaks[i - 1] + pk) / 2 + 1;
    const int hi = i == np - 1 ? K - 2 : (pk + peaks[i + 1]) / 2;
    double t = freq[pk] * p.ratio;
    if (p.bendExp != 0.0 && t > 0.5) t = kref * std::pow(t / kref, 1.0 + p.bendExp);
    // FOLD reflects what it pushes past 0 or Nyquist. A partial that the pitch (or
    // the bend) alone has taken above Nyquist is not reflected: that was plain
    // aliasing, loud and out of tune on every note played far above the root key
    const bool above = t > top;
    t += p.foldBins;
    if (above && t > top) continue;
    bool mirrored = false;
    for (int r = 0; r < 4 && (t < 0.0 || t > top); ++r)
    {
      if (t < 0.0) t = -t;
      else t = 2.0 * top - t;
      mirrored = !mirrored;
    }
    const int jp = int(std::lround(t));
    if (jp < 1 || jp > K - 2) continue;
    const double sign = mirrored ? -1.0 : 1.0;
    for (int k = lo; k <= hi; ++k)
    {
      const int j = mirrored ? jp - (k - pk) : jp + (k - pk);
      if (j < 1 || j > K - 2) continue;
      if (mag[k] > outMag[j])
      {
        outMag[j] = mag[k];
        outPeak[j] = jp;
        outRel[j] = sign * (phIn[k] - phIn[pk]);
      }
    }
    // phase of the moved peak: continues the nearest peak of the last block
    double ph = sign * phIn[pk];
    static const int near[5] = {0, -1, 1, -2, 2};
    for (int dd : near)
    {
      const int q = jp + dd;
      if (q >= 0 && q < K && C.prevValid[size_t(q)])
      {
        ph = C.prevPhase[size_t(q)] + 0.5 * (C.prevFreq[size_t(q)] + t) * hopCycles;
        break;
      }
    }
    C.curPhase[size_t(jp)] = wrap01(ph);
    C.curFreq[size_t(jp)] = t;
    C.curValid[size_t(jp)] = 1;
  }
  std::swap(C.prevPhase, C.curPhase);
  std::swap(C.prevFreq, C.curFreq);
  std::swap(C.prevValid, C.curValid);
  // (prev* now hold this block's peaks)

  // --- formant shift / lock -----------------------------------------------------
  if (formantOn)
  {
    const double D = (p.formantLock ? p.rateRatio : p.ratio) * p.formantRatio;
    auto envAt = [&](double x) {
      if (x >= top) return env[K - 1];
      const int i0 = int(x);
      const double f = x - double(i0);
      return env[i0] + f * (env[i0 + 1] - env[i0]);
    };
    for (int j = 1; j < K - 1; ++j)
      if (outMag[j] > 0.0)
      {
        const double g = envAt(double(j) / D) / envAt(double(j) / p.ratio);
        outMag[j] *= std::min(g, 4.0);
      }
  }

  // --- spectral window (grain window shape across log frequency) --------------
  if (p.specDepth > 0.001 && p.window != nullptr)
  {
    const double binHz = p.hostSr / double(N);
    const double inv = 1.0 / std::log(1000.0);
    for (int j = 1; j < K - 1; ++j)
      if (outMag[j] > 0.0)
      {
        const double x = std::log(std::max(double(j) * binHz, 20.0) / 20.0) * inv;
        outMag[j] *= 1.0 - p.specDepth + p.specDepth * windowAt(p.window, x);
      }
  }

  // --- display (log bands, dB, normalised to a full scale sine) ---------------
  if (display)
  {
    const double norm = 4.0 / double(N);
    const double binHz = p.hostSr / double(N);
    for (int b = 0; b < kSpecBands; ++b)
    {
      const double f0 = 20.0 * std::pow(1000.0, double(b) / double(kSpecBands));
      const double f1 = 20.0 * std::pow(1000.0, double(b + 1) / double(kSpecBands));
      const int j0 = std::clamp(int(f0 / binHz), 1, K - 2), j1 = std::clamp(int(f1 / binHz), j0, K - 2);
      double m = 0.0;
      for (int j = j0; j <= j1; ++j) m = std::max(m, outMag[j]);
      const double db = 20.0 * std::log10(std::max(m * norm * p.gain, 1e-6));
      shown[size_t(b)] = shown[size_t(b)] * 0.6 + db * 0.4;
    }
  }

  // --- synthesis ---------------------------------------------------------------
  const double smear = p.phaseSmear > 0.0 ? 0.5 * std::pow(p.phaseSmear, 1.5) : 0.0;
  double* Y = A;
  std::fill(Y, Y + 2 * N, 0.0);
  for (int j = 1; j < K - 1; ++j)
  {
    const int pk = outPeak[j];
    if (pk < 0 || outMag[j] <= 0.0) continue;
    double ph = C.prevPhase[size_t(pk)] + outRel[j];
    if (smear > 0.0) ph += smear * C.rng.bipolar();
    Y[2 * j] = outMag[j] * sin2pi(ph + 0.25);
    Y[2 * j + 1] = outMag[j] * sin2pi(ph);
  }
  fft.inverse(Y);
  const double g = p.gain / 1.5; // Hann^2 overlap-add at hop N/4 sums to 1.5
  for (int i = 0; i < N; ++i)
  {
    int q = olaPos + i;
    if (q >= N) q -= N;
    C.ola[size_t(q)] += Y[i] * w[i] * g;
  }
}

} // namespace granu
