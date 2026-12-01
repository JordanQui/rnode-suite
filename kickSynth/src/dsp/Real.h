// Sample type of the engine. 64-bit floating point by default: every
// oscillator, envelope, filter, resonator, the distortion, the strip and the
// decimators compute in double. Build with KCK_FLOAT32=1 for the 32-bit
// engine (comparison renders, see tools/render.cpp).
#pragma once

namespace kck
{
#if defined(KCK_FLOAT32) && KCK_FLOAT32
using real = float;
#else
using real = double;
#endif
} // namespace kck
