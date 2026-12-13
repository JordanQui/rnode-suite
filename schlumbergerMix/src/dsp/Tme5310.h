#pragma once
#include <array>
#include <cstdint>

namespace airnode {
enum class LowCut { off, hz40, hz80, hz120 };
enum class HighCut { off, khz6, khz12 };
enum class Presence { hz700, hz1200, hz2000, hz2800, hz4000, hz5600 };
struct ToneSettings {
    LowCut lowCut{};
    HighCut highCut{};
    int bassDb{}, midDb{}, trebleDb{}; // detents -12, -9, ... +12
    bool bass100Hz{}, treble12kHz{}, eqOut{};
    Presence presence = Presence::hz2000;
    bool operator==(const ToneSettings&) const noexcept;
};

namespace circuit {
// Trapezoidal capacitor histories in volts. Matrices and histories are
// separate so the stereo pair shares the factorisation and coefficients.
constexpr int maxCaps=8;
double uniform(std::uint32_t&) noexcept;
struct History { std::array<double,maxCaps> v{}; };
struct Transfer {
    struct Amp {
        std::array<double,maxCaps+1> sense{}, correction{};
        std::array<double,2> response{};
        bool atOutput{};
    };
    int count{}, ampCount{};
    double swing=13.;
    std::array<Amp,2> amps{};
    std::array<std::array<double,maxCaps+1>,maxCaps+1> coefficient{};
};
struct TmeState { History input,cuts,shelves,presence; double bypassCharge{}; };
class Tme5310 {
public:
    void configure(double rate,const ToneSettings&) noexcept;
    double step(double primary,TmeState&,double noise,std::uint32_t&) const noexcept;
private:
    Transfer input,cuts,shelves,presence;
    double bypassAlpha{};
    bool eqOut{};
};
}
}
