// Halfband filters of the oversampled engine: the shared ones of the suite.
#pragma once

#include "../../../common/dsp/Halfband.h"

namespace mlt
{
using HalfbandDecimator = rnode::HalfbandDecimator<double>;
using HalfbandInterpolator = rnode::HalfbandInterpolator<double>;
} // namespace mlt
