// TomSynth computes in 64-bit floating point: every state, coefficient and
// buffer of the engine is a double. The Mutable Instruments cores keep the
// arithmetic of their firmware (float / fixed point), their output is
// converted.
#pragma once

namespace tom
{
using Real = double;
} // namespace tom
