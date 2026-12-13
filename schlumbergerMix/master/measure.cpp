#include "dsp/ChannelStrip.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>

using airnode::ChannelStrip;
constexpr double pi = 3.14159265358979323846;

int main() {
    bool passed = true;
    for (int rate : {44100, 48000, 96000, 192000}) {
        for (double trim : {0., 24.}) {
            ChannelStrip circuit;
            airnode::StripParameters params;
            params.inputDb = trim;
            if (!circuit.prepare(rate, 1, params, ChannelStrip::SignalPath::tmp5325)) return 1;
            const size_t count = 2 * rate;
            std::vector<float> left(count), right(count);
            for (size_t i = 0; i < count; ++i)
                left[i] = static_cast<float>(std::sin(2*pi*997*i/rate) * (trim == 0 ? std::pow(10.,-18./20) : .8));
            circuit.process(left.data(), right.data(), count);
            // Coherent one-second window after settling. Fit the fundamental including phase.
            double sine = 0, cosine = 0, energy = 0;
            for (size_t i = rate; i < count; ++i) {
                const double phase = 2*pi*997*i/rate;
                sine += left[i]*std::sin(phase);
                cosine += left[i]*std::cos(phase);
                energy += double(left[i])*left[i];
            }
            const double amplitude = 2*std::hypot(sine,cosine)/rate;
            const double fundamentalPower = amplitude*amplitude/2;
            const double residual = std::sqrt(std::max(0.,energy/rate-fundamentalPower)/fundamentalPower);
            const double input = trim == 0 ? std::pow(10.,-18./20) : .8;
            const double gainDb = 20*std::log10(amplitude/input);
            const bool quietRight = std::all_of(right.begin(), right.end(), [](float v){return v == 0;});
            passed &= quietRight && std::isfinite(gainDb) && std::isfinite(residual);
            passed &= trim == 0 ? std::abs(gainDb)<.05 && residual<.0001 : gainDb<trim-3 && residual>.05;
            std::printf("%d Hz, trim %+.0f dB, gain %+.3f dB, residual %.5f %%\n",rate,trim,gainDb,100*residual);
        }
    }
    return passed ? 0 : 1;
}
