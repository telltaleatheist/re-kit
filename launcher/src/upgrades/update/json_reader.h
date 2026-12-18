#pragma once
// The kit's JSON reader (src/json.h): one copy for the kit and the launcher (BT-95).
#include "../../../../src/json.h"

namespace upgrades::update::detail {
using rekit::detail::Json;
using rekit::detail::Reader;
}  // namespace upgrades::update::detail
