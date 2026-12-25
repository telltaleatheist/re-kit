#pragma once
// The base's own view over the page: a question, or the place to let a dragged file go. The page can't see it, answer it
// or cover it: it is another browser, in a process of its own, on an address the pages can't reach.
#include <functional>
#include <string>

#include "include/wrapper/cef_message_router.h"
#include "window/words_seen.h"

namespace rekit::window {
class Host;
class View;

class Over : public CefMessageRouterBrowserSide::Handler {
 public:
  // What it was answered; "" when it couldn't be shown, or its process ended. Called once, on the window's thread.
  using Done = std::function<void(const std::string& answer)>;
  Over(Host* host, Done done);
  ~Over() override;  // it is taken away, answered or not

  CefRefPtr<View> view() const { return view_; }
  void input(const std::string& name) { if (ear_) ear_->Success(name); }  // a controller's press
  bool OnQuery(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame>, int64_t, const CefString& request, bool persistent, CefRefPtr<Callback> callback) override;

 private:
  void done(const std::string& answer);
  void prove(std::string rest, CefRefPtr<Callback> callback);

  Host* const host_;
  Done done_;
  CefRefPtr<View> view_;
  CefRefPtr<Callback> ear_;
  bool drawn_ = false;
  Drawn words_;  // --check-pages: as it is with its words
};

}  // namespace rekit::window
