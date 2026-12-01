// Sample type of the engine. 64-bit floating point by default: the stick,
// every resonator, oscillator, envelope, filter, the delay lines, the drive,
// the MDM1 VCA, the Evolver distortion, the pan and the decimators compute in
// double. Build with SNR_FLOAT32=1 for the 32-bit engine (snr_render_f32,
// comparison renders).
#pragma once

namespace snr
{
#if defined(SNR_FLOAT32) && SNR_FLOAT32
using real = float;
#else
using real = double;
#endif
} // namespace snr
