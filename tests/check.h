#pragma once
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

// A minimal test runner, as mw3-re's: no dependencies.
namespace check {
struct Test {
  const char* name;
  std::function<void()> fn;
};
std::vector<Test>& registry();
extern int failures;
// A test's body run so that a throw is a failed check, not an aborted run: false and *what set when it threw.
bool guarded(const std::function<void()>& fn, std::string* what);
struct Register {
  Register(const char* name, std::function<void()> fn) { registry().push_back({name, std::move(fn)}); }
};
}  // namespace check

// The tests' scratch folder: <build>/test-tmp/<pid>, made at the first ask, removed at exit.
const char* rekit_test_tmp();
#define REKIT_TEST_TMP rekit_test_tmp()

#define CHECK_CAT2(a, b) a##b
#define CHECK_CAT(a, b) CHECK_CAT2(a, b)
#define TEST(name)                                           \
  static void name();                                        \
  static check::Register CHECK_CAT(reg_, name)(#name, name); \
  static void name()
#define EXPECT(cond)                                                  \
  do {                                                                \
    if (!(cond)) {                                                    \
      std::printf("  FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond); \
      ++check::failures;                                              \
    }                                                                 \
  } while (0)
