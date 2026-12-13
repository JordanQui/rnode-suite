#include "ChannelStrip.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace airnode {
namespace {
constexpr double pi = 3.14159265358979323846;
constexpr double voltsPerFs = 2.753021; // -18 dBFS peak sine = -10 dBu at A12 (host alignment)
constexpr double feedbackGain = 3920.0 / 1780.0;
constexpr double sourceOhms = 50; // assumed source driving A12
double parallel(double a, double b) { return a * b / (a + b); }
double potDivider(double position) {
    double lower = parallel(5000 * position, 150000);
    return lower / (sourceOhms + 5000 * (1-position) + lower);
}
double positionFor(double db) {
    if (db == -std::numeric_limits<double>::infinity()) return 0;
    const double gain = std::pow(10., std::clamp(std::isfinite(db) ? db : 0., -160., 12.)/20.);
    double lo = 0, hi = 1;
    for (int i=0; i<32; ++i) {
        const double mid = (lo+hi)*0.5;
        if ((1+feedbackGain)*potDivider(mid) < gain) lo = mid;
        else hi = mid;
    }
    return (lo+hi)*0.5;
}
// Trapezoidal capacitor voltage from its stored history.
double lowpass(double input, double alpha, double& history) {
    const double delta = alpha*(input-history);
    const double out = history + delta;
    history = out + delta;
    return out;
}

}

bool ChannelStrip::prepare(double sr, std::uint32_t id, StripParameters initial, SignalPath path) noexcept {
    if (!std::isfinite(sr) || sr<44100 || sr>192000) return false;
    signalPath = path;
    // TMP 5325 sheet 30 108: input coupling capacitors C11 and C12.
    inputCapacitance = path == SignalPath::tmp5325 ? 47e-6 : 22e-6;
    rate = sr;
    oversampled = sr < 88200;
    circuitRate = oversampled ? 2*sr : sr;
    // 127-tap Blackman half-band. Odd polyphase branch is a pure delay.
    // Symmetry halves the MAC count of the even branch.
    if (oversampled) {
        double sum = 0;
        for (int k=0; k<32; ++k) {
            const int n = 2*k;
            const double a = 2*pi*n/126;
            const double window = 0.42 - 0.5*std::cos(a) + 0.08*std::cos(2*a);
            taps[k] = window*std::sin((n-63)*pi/2)/(pi*(n-63));
            sum += taps[k];
        }
        for (auto& tap : taps) tap *= 0.25/sum;
    }
    rampLength = static_cast<int>(std::ceil(0.005*sr));
    z8 = 1/(2*circuitRate*470e-12);
    alpha7 = 1/(1+2*circuitRate*1780*47e-6);
    alpha17 = 1/(1+2*circuitRate*3920*200e-12);
    maxStep = 12e6/circuitRate;
    // LF356/NS, second-stage compensation current and cubic source F1.
    // Refer the current error to the differential input using gm = 2*pi*ft*C3.
    constexpr double comp=49.9798e-12, ft=5e6, noiseGain=1+feedbackGain;
    stepLinear=1+noiseGain*circuitRate/(2*pi*ft);
    inverseStepLinear=1/stepLinear;
    stepCubic=noiseGain*1.5944e7*std::pow(comp*circuitRate,3)/(2*pi*ft*comp);
    whiteRms = 12e-9 * std::sqrt(circuitRate/2); // one-sided LF356 input voltage noise
    paths = {};
    setStripId(id);
    for (auto& path : paths) path.capSpread = path.targetSpread;
    activeCard=0;
    toneRemaining=0;
    activeSettings=requestedSettings=initial;
    if (signalPath == SignalPath::tme5310AndTmp5321) cards[0].configure(circuitRate,initial);
    hasParameters = false;
    setParameters(initial);
    now = target;
    updateImpedances();
    remaining = 0;
    return true;
}

void ChannelStrip::setStripId(std::uint32_t id) noexcept {
    for (auto& path : paths) {
        id = id * 1664525u + 1013904223u;
        path.rng = id ? id : 1;
        path.targetSpread = 0.05*(2*circuit::uniform(path.rng)-1);
    }
    remaining = rampLength;
}

void ChannelStrip::setParameters(StripParameters p) noexcept {
    if (!rate) return;
    if (hasParameters && p.inputDb==last.inputDb && p.faderDb==last.faderDb &&
        static_cast<const ToneSettings&>(p)==last && p.bypass==last.bypass &&
        p.noise==last.noise && p.variations==last.variations) return;
    last = p;
    hasParameters = true;
    requestedSettings=p;
    if (signalPath == SignalPath::tme5310AndTmp5321 && !toneRemaining && !(requestedSettings==activeSettings)) switchTone();
    Controls next {std::pow(10.,std::clamp(std::isfinite(p.inputDb) ? p.inputDb : 0.,-60.,36.)/20.),
        positionFor(p.faderDb), double(!p.bypass), double(p.noise),
        double(p.variations)};
    if (next.gain==target.gain && next.position==target.position && next.wet==target.wet &&
        next.noise==target.noise && next.variation==target.variation) return;
    target = next;
    remaining = rampLength;
}

double ChannelStrip::tick(Path& p, double dry) noexcept {
    double v = dry * now.gain * voltsPerFs;

    double delayedDry = dry;
    double wet;
    if (oversampled) {
        const unsigned k = p.cursor;
        p.inputHistory[k] = v;
        p.dryHistory[k] = dry;
        delayedDry = p.dryHistory[(k-63)&63];
        p.evenHistory[k] = fader(p,2*halfBand(p.inputHistory,k));
        p.oddHistory[k] = fader(p,p.inputHistory[(k-31)&63]);
        wet = halfBand(p.evenHistory,k) + 0.5*p.oddHistory[(k-32)&63];
        p.cursor = (k+1)&63;
    } else {
        wet = fader(p,v);
    }
    if (now.wet == 0) return delayedDry;
    if (now.wet == 1) return wet/voltsPerFs;
    return (1-now.wet)*delayedDry + now.wet*(wet/voltsPerFs);
}

double ChannelStrip::halfBand(const std::array<double,64>& history, unsigned k) const noexcept {
    double sum=0;
    for (unsigned i=0; i<taps.size(); ++i)
        sum += taps[i]*(history[(k-i)&63] + history[(k-63+i)&63]);
    return sum;
}

void ChannelStrip::switchTone() noexcept {
    const int next=1-activeCard;
    cards[next].configure(circuitRate,requestedSettings);
    for(auto& path: paths) path.tme[next]=path.tme[activeCard];
    activeSettings=requestedSettings;
    toneRemaining=rampLength;
}

void ChannelStrip::updateImpedances() noexcept {
    const double lower = parallel(5000*now.position, 150000);
    for (auto& path : paths) {
        const double capScale = 1 + now.variation*path.capSpread;
        const double z12 = 1/(2*circuitRate*inputCapacitance*capScale);
        const double upper = sourceOhms + 5000*(1-now.position) + z12;
        path.divider = lower/(upper+lower);
        path.wiperOhms = parallel(upper,lower);
        path.branchAdmittance = 1/(path.wiperOhms+560+z8);
        path.charge12Step = 2*z12/upper;
    }
}

double ChannelStrip::fader(Path& p,double v) noexcept {
    if (signalPath == SignalPath::tme5310AndTmp5321) {
        // 0 dBu line reference to the nominal -10 dB fader input.
        const double primary=v*3.16227766016838;
        v=cards[activeCard].step(primary,p.tme[activeCard],now.noise*whiteRms,p.rng);
        if (toneRemaining) {
            const int next=1-activeCard;
            const double changed=cards[next].step(primary,p.tme[next],now.noise*whiteRms,p.rng);
            v+=toneBlend*(changed-v);
        }
    }
    // C12 and C8 trapezoidal companions. S2 in pass, R1 bridged.
    const double openWiper = (v-p.charge12)*p.divider;
    const double i8 = (openWiper-p.charge8)*p.branchAdmittance;
    const double wiper = openWiper-p.wiperOhms*i8;
    const double plusInput = p.charge8 + z8*i8;
    p.charge8 = plusInput + z8*i8;
    p.charge12 += p.charge12Step*(v-p.charge12-wiper);

    double plus = plusInput;
    if (now.noise>0)
        plus += now.noise * whiteRms * 3.4641016151377544 * (circuit::uniform(p.rng)-0.5);
    // Vout/V+ = 1 + (Rf/Rg) HP(Rg*C7) LP(Rf*C17).
    const double feedback = plus - lowpass(plus, alpha7, p.charge7);
    const double linear = plus + feedbackGain*lowpass(feedback,alpha17,p.charge17);
    const double delta=linear-p.output;
    double step=delta*inverseStepLinear;
    const double epsilon=stepCubic*inverseStepLinear*step*step;
    if(epsilon<.001) {
        // Series reversion of x + k*x^3 = target. The first omitted term
        // is 12*epsilon^3, below float audio precision in this interval.
        step*=1+epsilon*(3*epsilon-1);
    } else {
        step=std::clamp(step,-maxStep,maxStep);
        for(int i=0;i<3;++i) {
            const double nonlinear=stepCubic*step*step;
            step-=(step*(stepLinear+nonlinear)-delta)/(stepLinear+3*nonlinear);
        }
    }
    p.output=std::clamp(p.output+std::clamp(step,-maxStep,maxStep),-13.,13.);
    return p.output;
}

void ChannelStrip::process(float* left, float* right, std::size_t frames) noexcept {
    if (!rate || !left) return;
    for (std::size_t i=0; i<frames; ++i) {
        if (remaining) {
            const double step = 1./remaining--;
            auto advance = [step](double& a, double b) { a += step*(b-a); };
            advance(now.gain,target.gain);
            advance(now.position,target.position);
            advance(now.noise,target.noise);
            advance(now.wet,target.wet);
            advance(now.variation,target.variation);
            for (auto& path : paths) advance(path.capSpread,path.targetSpread);
            if (!remaining) now=target;
            updateImpedances();
        }
        if (toneRemaining) toneBlend=1.-double(toneRemaining-1)/rampLength;
        left[i] = static_cast<float>(tick(paths[0],std::isfinite(left[i]) ? left[i] : 0));
        if (right)
            right[i] = static_cast<float>(tick(paths[1],std::isfinite(right[i]) ? right[i] : 0));
        if (toneRemaining && --toneRemaining==0) {
            activeCard=1-activeCard;
            if (!(requestedSettings==activeSettings)) switchTone();
        }
    }
}
}
