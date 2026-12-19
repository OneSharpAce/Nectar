#pragma once

#include "nectar/platform/platform.h"

namespace nectar::core {

// The app: starts the platform, runs frames until quit, shuts down.
// Returns the process exit code.
int run(const platform::Options& options);

} // namespace nectar::core
