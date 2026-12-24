#pragma once
// A test build's extra lines (REKIT_WINDOW_TEST): a player's presses, a look into the page, a part of the state lost on
// the way. The window a launcher ships has none of it (no_test_tool.cc).
#include <memory>
#include <string_view>

namespace rekit::window {
class Host;
class TestTool {
 public:
  virtual ~TestTool() = default;
  virtual void line(std::string_view l) = 0;
  virtual void ready(bool over) = 0;
};
std::unique_ptr<TestTool> make_test_tool(Host* host);  // null in a shipped one
}  // namespace rekit::window
