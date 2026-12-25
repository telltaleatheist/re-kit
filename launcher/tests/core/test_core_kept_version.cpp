// core/kept_version.h: what holds a game at the older version the player put in (BT-261).
#include "check.h"
#include "core/kept_version.h"

using sdlfe::core::kept_until;
using sdlfe::core::kept_version;

TEST(launcher_core_kept_version_holds_only_what_makes_sense) {
  EXPECT(kept_version("btx-v1.8.0", "mw1-v2.0.0") == "1.8.0 2.0.0" && kept_until("1.8.0 2.0.0", "btx-v1.8.0") == "2.0.0");
  EXPECT(kept_version("unknown", "v2.0.0") == "unknown 2.0.0" && kept_until("unknown 2.0.0", "unknown") == "2.0.0");
  EXPECT(kept_until("unknown 2.0.0", "1.8.0").empty() && kept_version("1.8.0", "unknown").empty());
  EXPECT(kept_version("1.10.0", "1.9.0").empty() && kept_version("1.9.0", "1.9.0").empty());  // the newest there is
  EXPECT(kept_version("1.8.0", "").empty() && kept_version("a build", "2.0.0").empty() && kept_version("", "2.0.0").empty());
  EXPECT(kept_until("1.8.0 2.0.0", "1.9.0").empty() && kept_until("1.8.0 2.0.0", "").empty());  // changed since
  for (const char* bad : {"", " ", "1.8.0", "1.8.0 ", " 2.0.0", "1.8.0 2.0.0 ", "1.8.0  2.0.0", "1.8.0 1.8.0", "1.8.0 1.0.0", "1.8.0 x", "1.8.0 9", "1.8.0 \x01.0", "2.0.0 1.8.0"})
    EXPECT(kept_until(bad, "1.8.0").empty());
}
