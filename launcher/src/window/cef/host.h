#pragma once
// The window's side of the lines (window/lines.h): what the launcher says is done here, what the page asks goes out.
// The same on every system; start_*.cc and library_mac.mm carry the lines.
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "include/cef_app.h"
#include "include/wrapper/cef_message_router.h"
#include "window/cef/pages.h"
#include "window/lines.h"

namespace rekit::window {

CefMessageRouterConfig router_config();   // the same in the page's process

struct Hello {  // the launcher's first line
  std::string data, title, app_id, launcher, icon;
  std::string drop;  // what is said while a file is dragged over, "" when none is taken
  std::vector<std::pair<std::string, std::string>> pages;  // best first: a folder, or a package and its sum
  int width = 1280, height = 720;
  bool hidden = false, check = false;
};

// What someone who starts the window's program by hand is told.
inline constexpr char kByHand[] = "This is the launcher's window, not a program of its own. Start the launcher instead: it opens this by itself.\n";

class Over;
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
  void opened() { ++browsers_; }
  void closed();  // a browser
  std::function<void()> on_gone;
  bool resting() const { return resting_; }
  void graphics(int failed);          // Chromium starts its graphics process, which has failed so often lately
  std::function<void()> on_broken;    // the next one that fails would end the program: Chromium has to stop now

  // any thread
  static void say(std::string line);
  static void page_error(const std::string& words);  // these two limited: a page may say them at every frame
  static void page_log(const std::string& words);
  static void log(const char* format, ...);
  static void failed(const char* code, const std::string& words);

  // the page's (view.cc)
  void front(bool yes);
  void ready(bool over);  // it has been drawn
  // The pages it is at can't be used: the next, or failed(). Also once they are up, when their process keeps ending.
  void next_pages(const std::string& code, const std::string& words);
  bool up() const { return up_; }
  bool last_pages() const { return at_ + 1 >= o_.pages.size(); }
  void sized();
  void look();  // the player looks at the window
  CefRefPtr<View> view() const;
  Over* over() const { return over_.get(); }
  int width() const { return size_[0] ? size_[0] : o_.width; }  // a hidden run's
  int height() const { return size_[1] ? size_[1] : o_.height; }
  bool ending() const { return ending_; }
  bool OnQuery(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, int64_t id, const CefString& request, bool persistent, CefRefPtr<Callback> callback) override;
  void OnQueryCanceled(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame>, int64_t id) override;

 private:
  friend class Tool;  // test_tool.cc
  struct Asked { int64_t query; CefRefPtr<Callback> callback; };
  bool use_pages();  // o_.pages[at_], or the first after it that can be read; false: none, and it has been said why
  void begin_pages();
  void too_late(int tries, bool drawn);
  void came_up();
  void show();
  void flush();
  void keys(bool yes);
  void keys_up();  // those held
  void put_over(const std::string& json, bool files, std::function<void(const std::string& answer)> then);
  void take_over();
  void check(std::string_view line);
  void rest(bool yes);
  void try_rest();
  void files_over(const std::vector<std::string>& files);
  void later();
  bool too_much();

  const Say say_;
  Hello o_;
  std::unique_ptr<Pages> pages_;
  size_t at_ = 0;           // of o_.pages
  std::string start_;       // their first page
  bool up_ = false, drew_ = false, changing_ = false;  // changing_: the next ones are about to be opened
  int tries_ = 0;           // counts the pages opened, so that a timer knows whose it is
  int up_ms_ = 20000, nothing_ms_ = 3000;
  CefRefPtr<View> view_;
  std::unique_ptr<Over> over_;
  std::string question_;  // its number; "" while what is over the page is a place to drop, or nothing
  std::vector<std::string> files_;
  int browsers_ = 0, over_n_ = 0, size_[2] = {};
  std::set<std::string> changed_;                                  // parts the page hasn't been told of
  std::pair<int64_t, CefRefPtr<Callback>> listening_{-1, nullptr};  // the page's one ear
  bool keys_ = false;                                              // the keyboard is being set up
  std::set<std::string> held_;                                     // its keys that are down, as the launcher knows
  std::map<std::string, Asked> asked_;                             // actions without an answer yet
  int next_action_ = 0, lose_ = 0, lately_ = 0;
  double since_ = 0;
  bool posted_ = false, ending_ = false, told_much_ = false;
  bool front_ = false, rest_ = false, resting_ = false;  // a game runs; the page is away
  int ready_ = 0;
  GraphicsTries graphics_;
  std::unique_ptr<TestTool> test_;
};

}  // namespace rekit::window
