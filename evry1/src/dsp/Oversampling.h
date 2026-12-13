// Halfband filters of the oversampled engine: the shared ones of the suite.
#pragma once

#include "../../../common/dsp/Halfband.h"
#include "Real.h"

namespace evry
{
using HalfbandDecimator = rnode::HalfbandDecimator<Real>;
} // namespace evry
