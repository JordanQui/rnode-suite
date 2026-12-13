#pragma once
#include "ModelData.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iterator>

namespace snare {
constexpr double pi = 3.141592653589793;
struct Settings {
    float centre = 240, stick = 1, hardness = .65f, wires = 1;
};

struct Oscillator {
    double x = 1, y = 0, c = 1, s = 0;
    void tune(double hz, double rate, double damping = 1) {
        const double angle = 2*pi*hz/rate;
        c = damping*std::cos(angle);
        s = damping*std::sin(angle);
    }
    void advance() {
        const auto next = x*c-y*s;
        y = x*s+y*c;
        x = next;
    }
};

// A bandpass resonator driven by unit-variance white noise. Its output
// variance is alpha/(1+alpha) before normalization.
struct NoiseBand {
    double z1 = 0, z2 = 0, b = 0, a1 = 0, a2 = 0, norm = 0;
    void tune(double hz, double rate) {
        const double w = 2*pi*std::min(hz, .46*rate)/rate;
        const double alpha = std::sin(w)/2.4;
        b = alpha/(1+alpha);
        a1 = -2*std::cos(w)/(1+alpha);
        a2 = 1-2*b;
        norm = hz < .48*rate ? 1/std::sqrt(b) : 0;
    }
    float next(float input) {
        const auto out = b*input+z1;
        z1 = z2-a1*out;
        z2 = -b*input-a2*out;
        return float(out*norm);
    }
};

class Voice {
public:
    bool active = false;
    void hit(double sr, float vel, const Settings& p, uint32_t seed) {
        *this = Voice{};
        rate = sr;
        velocity = vel;
        rng = seed ? seed : 1;
        // A harder tip and a faster strike shorten the contact pulse.
        contact = (.00019 + .0013*std::pow(1-p.hardness, 2))*(1.16-.24*vel);
        force.tune(.5/contact, rate);
        const double base = 760*(.97+.06*uniform());
        constexpr double ratios[] = {1, 2.756, 5.404, 8.933};
        for (size_t i=0; i<wood.size(); ++i) {
            double hz = base*ratios[i];
            wood[i].x = 0;
            wood[i].tune(hz, rate, std::exp(-1/(rate*(.009+.009*p.hardness)/(1+.42*i))));
            woodGain[i] = hz < rate*.46 ? float(.24/(1+.85*i)) : 0;
        }
        active = true;
        tune(p.centre);
    }
    void tune(float centre) {
        if (centre == previousCentre) return;
        previousCentre = centre;
        double pitch = centre/240.;
        for (size_t i=0; i<modes.size(); ++i) {
            const auto hz = model::modes[i].hz*pitch;
            modes[i].tune(hz,rate);
            // Finite tip contact suppresses modes faster than its duration.
            const auto loss = hz*contact;
            modeGain[i] = hz < .47*rate ? float(1/std::sqrt(1+loss*loss)) : 0;
        }
        for (size_t i=0; i<bands.size(); ++i)
            bands[i].tune(model::bands[i].hz*std::sqrt(pitch),rate);
    }
    float next(float stick, float wires) {
        if (!active) return 0;
        const double seconds = age++/rate;
        const double pos = seconds/model::hop;
        const int frame = int(pos);
        if (frame >= model::frames-1) { active=false; return 0; }
        const float frac = float(pos-frame);
        auto envelope = [frame,frac](const float* a) {
            return a[frame]+frac*(a[frame+1]-a[frame]);
        };
        float body = 0, impact = 0, buzz = 0;
        for (size_t i=0; i<modes.size(); ++i) {
            auto& o = modes[i];
            auto& m = model::modes[i];
            body += modeGain[i]*float(o.x*envelope(m.real)-o.y*envelope(m.imag));
            o.advance();
        }
        const double impulse = seconds < contact ? force.y*pi/(2*contact*rate) : 0;
        if (seconds < contact) force.advance();
        for (size_t i=0; i<wood.size(); ++i) {
            wood[i].x += impulse;
            wood[i].advance();
            impact += woodGain[i]*float(wood[i].y);
        }
        // The early broadband tip noise gives way to the sustained wire buzz.
        const float tip = float(std::max(0.,1-seconds/.014));
        for (size_t i=0; i<bands.size(); ++i) {
            float n = bands[i].next((uniform()-.5f)*3.464102f)*envelope(model::bands[i].level);
            const float share = i>=3 ? tip*tip : 0;
            impact += share*n;
            buzz += (1-share)*n;
        }
        return velocity*(body+stick*impact+wires*buzz);
    }
private:
    float uniform() {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return float(rng >> 8)/16777216.f;
    }
    std::array<Oscillator,std::size(model::modes)> modes{};
    std::array<float,std::size(model::modes)> modeGain{};
    std::array<NoiseBand,std::size(model::bands)> bands{};
    std::array<Oscillator,4> wood{};
    std::array<float,4> woodGain{};
    Oscillator force;
    uint32_t rng = 1;
    int age = 0;
    double rate = 44100, contact = .0004;
    float velocity = 1, previousCentre = -1;
};
}
