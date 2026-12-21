// The runner itself (tests/main.cpp).
#include <stdexcept>
#include <string>

#include "check.h"

// A test that throws is that test failing, with what it said; the run goes on.
TEST(check_runner_counts_a_throw) {
  const int before = check::failures;
  std::string std_what, other_what, none_what;
  const bool std_ok = check::guarded([] { throw std::runtime_error("thrown on purpose"); }, &std_what);
  const bool other_ok = check::guarded([] { throw 7; }, &other_what);
  const bool none_ok = check::guarded([] {}, &none_what);
  const int added = check::failures - before;
  check::failures = before;  // the throws above are this test's subject, not its failures
  EXPECT(!std_ok && std_what == "thrown on purpose");
  EXPECT(!other_ok && !other_what.empty());
  EXPECT(none_ok && none_what.empty());
  EXPECT(added == 2);
}
