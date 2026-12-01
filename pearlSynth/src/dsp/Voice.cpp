#include "Voice.h"

#include <algorithm>

namespace prl
{

// ---------------------------------------------------------------------------
// OSC MODE switch. A..F are the six positions of the SY-1:
//  A  VCO 1 triangle alone
//  B  VCO 1 frequency-modulates VCO 2, VCO 2 heard ("classic Syncussion")
//  C  VCO 1 + VCO 2 (VCO 2 tuned higher) mixed
//  D  same mix, both VCOs swept by EG2: the sweep follows the hit strength,
//     not the SWEEP controls (Simmons-like kicks)
//  E  VCO 1 FM -> VCO 2 turned into a pseudo saw (rising half forced very
//     fast: ~2x frequency), filter opened higher. No noise in this mode
//     (often mislabelled "FM + noise": the noisy sound is the deep FM).
//  F  noise generator alone, the TUNE moves the filter
static const ModeSpec kModes[kNumModes] = {
  {"A", true, false, false, false, false, false, 0.35f, 0.f, 0.75f, "VCO 1 > VCF"},
  {"B", false, true, false, true, false, false, 0.35f, 0.f, 0.75f, "VCO 1 FM > VCO 2 > VCF"},
  {"C", true, true, false, false, false, false, 7.2f, 0.f, 0.52f, "VCO 1 + VCO 2 > VCF"},
  {"D", true, true, false, false, false, true, 7.2f, 0.f, 0.52f, "VCO 1 + 2 swept by EG2 (hit strength)"},
  {"E", false, true, false, true, true, false, 0.35f, 1.5f, 0.7f, "VCO 1 FM > VCO 2 pseudo saw > VCF"},
  {"F", false, false, true, false, false, false, 0.f, 1.f, 1.f, "NOISE > VCF (TUNE = filter)"},
};

const ModeSpec& modeSpec(int mode) { return kModes[std::clamp(mode, 0, kNumModes - 1)]; }

// circuit constants
namespace
{
constexpr float kFilterRefHz = 420.f;  // first pole at C4, EG2 at rest
constexpr float kFilterTrack = 1.f;    // tune CV -> filter CV
constexpr float kModeDOctaves = 2.f;   // EG2 pitch sweep of mode D at full hit
constexpr float kFmOctaves = 2.4f;     // FM depth 100 %
constexpr float kPseudoSawMul = 12.f;  // mode E: rising half speed-up
constexpr float kOtaRange = 0.9f;      // VCF transistor pair linear range
constexpr float kVcaRange = 2.2f;      // VCA linear range
constexpr float kBleed = 0.02f;        // VCA CV feedthrough ("thump")
} // namespace

float Voice::random()
{
  rng = rng * 1664525u + 1013904223u;
  return float(int32_t(rng)) * 4.6566129e-10f;
}

void Voice::prepare(uint32_t seed)
{
  rng = seed | 1u;
  Cmos4069::get(); // builds the transistor level table (not on the audio thread)
  vca::consts();
  thermal.init();
  // every board is a little different: a fixed component spread per instance
  expo1.scaleErr = 0.f;
  expo2.scaleErr = 0.f;
  setRate(48000.f);
}

void Voice::setRate(float sampleRate)
{
  sr = sampleRate;
  noise.prepare(sr, rng ^ 0x9E3779B9u);
  // white noise spreads over the whole (oversampled) band: keep the level of
  // the band-limited noise independent of the engine rate
  noiseGain = 0.9f * std::sqrt(sr / 48000.f);
  hissGain = 2e-4f * std::sqrt(sr / 48000.f);
  modLag.init(110.f, sr);
  reset();
}

void Voice::reset()
{
  vco1.reset();
  vco2.reset(0.5f);
  vcf.reset();
  eg1.reset();
  eg2.reset();
  sag.reset();
  lfo.restart();
  shHeld = s1Last = e2Slow = 0.f;
  idle = true;
  smInit = false;
}

void Voice::trigger(const float* p, float velocity)
{
  const float sens = clampf(p[velSens] / 100.f, 0.f, 1.f);
  const float hit = (1.f - sens) + sens * std::pow(clampf(velocity, 0.f, 1.f), 1.4f);
  eg2.trigger(hit);
  eg1.trigger();
  if (p[oscReset] >= 0.5f)
  {
    // the classic mod: the integrator caps are shorted by the trigger
    vco1.reset(0.f);
    vco2.reset(0.f);
  }
  if (p[lfoRetrig] >= 0.5f) lfo.restart();
  // the hardware never plays a hit twice the same: tiny pitch offsets
  const float amt = clampf(p[drift] / 100.f, 0.f, 1.f);
  thermal.hit[0] = random() * 0.004f * amt;
  thermal.hit[1] = random() * 0.006f * amt;
  idle = false;
}

void Voice::render(const float* p, float kbdSemis, float bendSemis, float wheel, float* out, int n)
{
  for (int done = 0; done < n;)
  {
    const int len = std::min(kSub, n - done);
    renderSub(p, kbdSemis, bendSemis, wheel, out + done, len);
    done += len;
  }
}

void Voice::renderSub(const float* p, float kbdSemis, float bendSemis, float wheel, float* out, int n)
{
  const float dt = 1.f / sr;
  const float blockDt = float(n) * dt;
  const ModeSpec& m = modeSpec(int(std::lround(p[mode])));
  const bool modeD = m.eg2Pitch;

  // --- panel CVs, RC smoothed ---------------------------------------------------
  const float aSm = 1.f - std::exp(-blockDt / 0.006f);
  auto smooth = [&](float& s, float target) { s = smInit ? s + aSm * (target - s) : target; };
  smooth(tuneSm, tuneSemis(p[tune]));
  smooth(widthSm, widthOctaves(p[width]));
  smooth(fmSm, kFmOctaves * p[fmDepth] / 100.f);
  smooth(spreadSm, p[spread] / 100.f);
  smooth(resSm, p[resonance] / 100.f);
  smooth(driveSm, 0.6f + 1.2f * p[drive] / 100.f);
  smooth(blendSm, p[noiseBlend] / 100.f);
  smooth(offsetSm, m.osc2Semis + p[osc2Offset]);
  smInit = true;

  // --- drift (thermal) ------------------------------------------------------------
  const float dAmt = clampf(p[drift] / 100.f, 0.f, 1.f);
  const float rate = 0.12f * blockDt;
  // room temperature and the junction temperature of each expo pair, kelvin
  const float room = thermal.room.Render(rate) * 1.6f * dAmt;
  const float temp1 = room + thermal.junction[0].Render(rate * 2.1f) * 0.5f * dAmt;
  const float temp2 = room + thermal.junction[1].Render(rate * 2.7f) * 0.5f * dAmt;
  expo1.tempScale = 300.f / (300.f + temp1);
  expo2.tempScale = 300.f / (300.f + temp2);
  // offsets, in octaves: the tune reference follows the room, each pair its own way
  const float dCommon = room * 0.005f;
  const float d1 = thermal.osc[0].Render(rate * 1.7f) * 0.005f * dAmt + thermal.hit[0];
  const float d2 = thermal.osc[1].Render(rate * 2.3f) * 0.007f * dAmt + thermal.hit[1];
  const float dF = thermal.filt.Render(rate * 0.8f) * 0.08f * dAmt;

  // uncompensated expo converters: mistrim, bulk emitter resistance (per Hz
  // of output), comparator delay
  const float vin = clampf(p[vintage] / 100.f, 0.f, 1.f);
  expo1.scaleErr = 0.006f * vin;
  expo2.scaleErr = -0.009f * vin;
  expo1.rho = 0.2e-6f + 1.7e-6f * vin;
  expo2.rho = 0.25e-6f + 2.0e-6f * vin;
  expo1.switchDelay = 0.2e-6f + 0.7e-6f * vin;
  expo2.switchDelay = 0.25e-6f + 0.85e-6f * vin;
  // supply sag: octaves of VCO shift per unit of sag
  const float sagOct = 0.02f + 0.11f * vin;
  const float sagCoef = 1.f - std::exp(-dt / 0.002f);

  // --- pitch --------------------------------------------------------------------
  const float basePitchOct = (tuneSm + kbdSemis + bendSemis) / 12.f;
  const float osc2Oct = offsetSm / 12.f;

  // --- envelopes ------------------------------------------------------------------
  const float e1a = std::exp(-dt / SweepEnvelope::kAttackTau);
  const float e1d = std::exp(-dt / sweepTau(p[sweepSpeed]));
  const float e2a = std::exp(-dt / DynamicEnvelope::kAttackTau);
  const float chargeNorm = 1.f / (1.f - e2a); // charging current, 1 = full hit from rest
  const float e2d = std::exp(-dt / decayTauAt(p[decay], basePitchOct));
  const int dir = int(std::lround(p[sweepDir]));
  const float sweepOct = modeD ? 0.f : (dir == kSweepDown ? 1.f : dir == kSweepUp ? -1.f : 0.f) * sweepOctaves(p[sweepRange]);

  // --- LFO / S&H --------------------------------------------------------------------
  const float lHz = lfoHz(p[lfoSpeed]);
  const int wave = int(std::lround(p[lfoWave]));
  const float depth = clampf(p[lfoDepth] + wheel * p[wheelLfo] / 10.f, 0.f, 10.f);
  const float lfoOct = wave == kLfoOff ? 0.f : lfoOctaves(depth);
  const bool shOn = p[sampleHold] >= 0.5f;
  const float shOct = shOn ? shOctaves(p[shLevel]) : 0.f;

  // --- VCO shape (CMOS bias) --------------------------------------------------------
  const float c = clampf(p[cmos] / 100.f, 0.f, 1.f);
  // 0 = ideal triangle, ~25 % = the natural defect of the hardware (lopsided
  // halves, even harmonics), 100 % = over the top (shark fin, clipped buffer)
  const float riseFrac = 0.5f + 0.06f * c;
  const float curvUp = 0.08f * c + 0.75f * c * c, curvDn = 0.05f * c + 0.45f * c * c;
  const float bufGain = 0.3f + 1.2f * c + 2.0f * c * c, bufBias = 0.4f * c;
  const Cmos4069& inv = Cmos4069::get();
  const float bufNorm = 1.f / inv.stage(bufGain, bufBias);
  const float vcfBias = 0.02f + 0.12f * c;
  auto shape = [&](float v) { return inv.stage(v * bufGain, bufBias) * bufNorm; };

  // --- VCF --------------------------------------------------------------------------
  const float ratio = std::exp2(4.f * spreadSm);    // 4:1 at the factory spread
  const float cvRatio = 1.f + 2.26f * spreadSm;     // 2.13:1
  const float k = 8.f * resSm * resSm;
  const float fMax = std::min(0.45f * sr, 60000.f);
  const float cfBase = kFilterTrack * basePitchOct + m.filterOct + dF;

  // --- live values (also when silent) ---------------------------------------------
  {
    const float cf = cfBase + widthSm * eg2.level + 0.5f * sweepOct * eg1.level;
    liveCut1 = clampf(kFilterRefHz * std::exp2(cf), 8.f, fMax);
    liveCut2 = clampf(kFilterRefHz * ratio * std::exp2(cvRatio * cf), 8.f, fMax);
    liveRes = k;
    livePitchHz = expo1.hz(basePitchOct);
  }

  // silent: only the free-running parts advance
  if (idle)
  {
    for (int i = 0; i < n; ++i)
    {
      lfo.process(lHz, dt, wave);
      if (lfo.wrapped) shHeld = noise.gen.nextFrame();
      out[i] = 0.f;
    }
    liveEg1 = liveEg2 = 0.f;
    liveLfo = 0.f;
    return;
  }

  float peak = 0.f;
  float lv = 0.f;
  const float slowCoef = 1.f - std::exp(-dt / 0.012f);
  for (int i = 0; i < n; ++i)
  {
    const float e1 = eg1.process(dt, e1a, e1d);
    const float e2Before = eg2.level;
    const float e2 = eg2.process(dt, e2a, e2d);
    const float rail = sag.process(std::max(0.f, e2 - e2Before) * chargeNorm, sagCoef);

    lv = lfo.process(lHz, dt, wave);
    const float nz = noise.process();
    if (lfo.wrapped) shHeld = noise.last; // S&H clocked by the LFO, samples the noise
    const float modCv = modLag.process(lv * lfoOct + shHeld * shOct);
    const float sweepCv = modeD ? kModeDOctaves * e2 : sweepOct * e1;
    const float pitchCv = basePitchOct + sweepCv + modCv + dCommon + rail * sagOct;

    // VCO 1
    const float f1 = expo1.hz(pitchCv + d1);
    const float s1 = shape(vco1.process(f1 * dt, riseFrac, curvUp, curvDn, 1.f));
    // VCO 2 (exponential FM from VCO 1 in modes B / E)
    const float fmCv = m.fm ? fmSm * s1Last : 0.f;
    const float f2 = expo2.hz(pitchCv + osc2Oct + d2 + fmCv);
    const float s2 = shape(vco2.process(f2 * dt, riseFrac, curvUp, curvDn, m.pseudoSaw ? kPseudoSawMul : 1.f));
    s1Last = s1;

    float x = 0.f;
    if (m.osc1) x += s1;
    if (m.osc2) x += s2;
    if (m.noise) x += nz * noiseGain;
    x = x * m.level + noise.last * hissGain;

    // VCF: pole 2 sits higher and moves cvRatio times faster
    const float cf = cfBase + widthSm * e2 + 0.5f * sweepCv + 0.5f * modCv;
    const float fc1 = clampf(kFilterRefHz * std::exp2(cf), 8.f, fMax);
    const float fc2 = clampf(kFilterRefHz * ratio * std::exp2(cvRatio * cf), 8.f, fMax);
    const float y = vcf.process(x * driveSm, fc1, fc2, k, kOtaRange, vcfBias, sr) / std::sqrt(driveSm);

    // VCA: transistor pair, the tail current set by EG2 through a transistor
    // current source (soft threshold); noise blend mod after the VCF
    const float vcaIn = y + blendSm * nz * noiseGain * 0.5f;
    const float tail = vca::gain(e2);
    e2Slow += slowCoef * (tail - e2Slow);
    const float v = tail * kVcaRange * softSat(vcaIn / kVcaRange) + kBleed * (tail - e2Slow);
    out[i] = v; // the OUTPUT level is applied by the engine, after the distortion
    peak = std::max(peak, std::abs(v));
  }

  liveEg1 = eg1.level;
  liveEg2 = eg2.level;
  liveLfo = lv * (lfoOct > 0.f ? 1.f : 0.f);
  // back to idle once the envelope and the filter have died out
  if (!eg2.charging() && (eg2.level < 2e-5f || vca::gain(eg2.level) < 2e-6f) && peak < 2e-5f)
  {
    idle = true;
    vcf.reset();
  }
}

} // namespace prl
