#pragma once
#include "Tme5310.h"
#include <array>
#include <cstddef>
#include <cstdint>

namespace airnode {
struct StripParameters : ToneSettings {
    double inputDb = 0;
    double faderDb = 0; // -infinity mutes. Maximum follows the physical track.
    bool bypass = false;
    bool noise = false;
    bool variations = false;
};

// One instance per strip. prepare() before playback. All calls are owned
// by the audio thread or made while it is stopped. Buffers are planar.
class ChannelStrip {
public:
    enum class SignalPath { tme5310AndTmp5321, tmp5325 };
    bool prepare(double sampleRate, std::uint32_t stripId = 1,
                 StripParameters initial = {},
                 SignalPath path = SignalPath::tme5310AndTmp5321) noexcept;
    void setStripId(std::uint32_t stripId) noexcept;
    int latencySamples() const noexcept { return oversampled ? 63 : 0; }
    void setParameters(StripParameters parameters) noexcept;
    void process(float* left, float* right, std::size_t frames) noexcept;
private:
    struct Controls {
        double gain, position, wet, noise, variation;
    };
    struct Path {
        std::array<double,64> inputHistory{}, evenHistory{}, oddHistory{}, dryHistory{};
        unsigned cursor{};
        std::array<circuit::TmeState,2> tme{};
        double charge12{}, charge8{}, charge7{}, charge17{}, output{};
        double capSpread{}, targetSpread{};
        double divider{}, wiperOhms{}, branchAdmittance{}, charge12Step{};
        std::uint32_t rng{};
    };
    double tick(Path&, double) noexcept;
    void switchTone() noexcept;
    void updateImpedances() noexcept;
    double fader(Path&, double) noexcept;
    double halfBand(const std::array<double,64>&, unsigned) const noexcept;
    std::array<double,32> taps{};
    bool oversampled{};
    SignalPath signalPath{};
    double inputCapacitance{};
    double circuitRate{}, z8{}, alpha7{}, alpha17{}, maxStep{}, stepLinear{}, inverseStepLinear{}, stepCubic{};
    std::array<Path, 2> paths{};
    StripParameters last{};
    bool hasParameters{};
    Controls now{}, target{};
    std::array<circuit::Tme5310,2> cards{};
    ToneSettings activeSettings{}, requestedSettings{};
    int activeCard{}, toneRemaining{};
    double toneBlend{};
    int remaining{}, rampLength{};
    double rate{}, whiteRms{};
};
}
