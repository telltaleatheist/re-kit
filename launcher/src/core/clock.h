// The time as the launcher's core sees it (docs/plan-launcher-core.md, 1.2): given at the start, so a test moves it.
#pragma once
#include <cstdint>
#include <functional>

#include "frontend/sdl/sdl_report.h"

namespace sdlfe::core {

struct Clock {
  std::function<uint64_t()> now_ms;           // for waits: only the difference of two means anything
  std::function<report::Date()> utc_today;
};

}  // namespace sdlfe::core
