#pragma once
// The window's side of the lines (window/lines.h): what the launcher says is done here, what the page asks goes out.
// The same on every system; start_*.cc and library_mac.mm carry the lines.
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>

#include "include/cef_app.h"
#include "include/wrapper/cef_message_router.h"
#include "window/cef/pages.h"
#include "window/lines.h"

namespace rekit::window {

CefMessageRouterConfig router_config();   // the same in the page's process

struct Hello {  // the launcher's first line
  std::string pages, data, title, app_id, icon, start;
  int width = 1280, height = 720;
  bool hidden = false;
};

// What someone who starts the window's program by hand is told.
inline constexpr char kByHand[] = "This is the launcher's window, not a program of its own. Start the launcher instead: it opens this by itself.\n";

class View;
class TestTool;

class Host : public CefMessageRouterBrowserSide::Handler {
 public:
  using Say = std::function<void(std::string line)>;  // to the launcher, from any thread
  static Host* get();
  explicit Host(Say say);
  ~Host() override;

  // The first line. False: it has been said why, and the window ends.
  bool hello(std::string_view line);
  const Hello& options() const { return o_; }
  void line(const std::string& line);  // each later one, on the window's thread
  void end();                          // the launcher closed the window, or is gone

  // Chromium's (app.cc)
  void started();
  void gone();  // the last browser
  std::function<void()> on_gone;

  // any thread
  static void say(std::string line);
  static void page_error(const std::string& words);  // these two limited: a page may say them at every frame
  static void page_log(const std::string& words);
  static void log(const char* format, ...);
  static void failed(const char* code, const std::string& words);

  // the page's (view.cc)
  void front(bool yes);
  void ready();
  bool ending() const { return ending_; }
  bool OnQuery(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, int64_t id, const CefString& request, bool persistent, CefRefPtr<Callback> callback) override;
  void OnQueryCanceled(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame>, int64_t id) override;

 private:
  friend class Tool;  // test_tool.cc
  struct Asked { int64_t query; CefRefPtr<Callback> callback; };
  void flush();
  void later();
  bool too_much();

  const Say say_;
  Hello o_;
  std::unique_ptr<Pages> pages_;
  CefRefPtr<View> view_;
  std::set<std::string> changed_;                                  // parts the page hasn't been told of
  std::pair<int64_t, CefRefPtr<Callback>> listening_{-1, nullptr};  // the page's one ear
  std::map<std::string, Asked> asked_;                             // actions without an answer yet
  int next_action_ = 0, lose_ = 0, lately_ = 0;
  double since_ = 0;
  bool posted_ = false, ending_ = false, told_much_ = false;
  std::unique_ptr<TestTool> test_;
};

}  // namespace rekit::window
