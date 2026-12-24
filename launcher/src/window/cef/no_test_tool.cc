#include "window/cef/test_tool.h"

#include "window/cef/host.h"

namespace rekit::window {
std::unique_ptr<TestTool> make_test_tool(Host*) { return nullptr; }
}  // namespace rekit::window
