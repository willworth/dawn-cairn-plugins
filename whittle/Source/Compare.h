#pragma once

#include "Params.h"
#include <string>

namespace whittle {

// Offline/worker thread only. Similarities run from 0 to 1. The listening
// verdict is independent of recipe and Output. Cue is safe for blind listening.
struct Score {
    bool valid = false, match = false;
    double sound = 0, parameters = 0;
    std::string cue;
    double tone = 0, shape = 0, movement = 0, space = 0;
    double levelDb = 0; // A relative to B, common trim excluded
    double uncertainty = 0; // variation across repeated noise probes
};

Score compare(const Patch& a, const Patch& b, int stage);

} // namespace whittle
