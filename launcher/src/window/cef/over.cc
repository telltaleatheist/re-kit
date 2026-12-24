#include "window/cef/over.h"

#include "include/base/cef_callback.h"
#include "include/cef_task.h"
#include "include/wrapper/cef_closure_task.h"
#include "window/cef/host.h"
#include "window/cef/view.h"

namespace rekit::window {
namespace {
constexpr int kDrawnMs = 5000;  // by when it has to be on the screen
int g_shown = 0;                // so that a timer knows whether it is still about the same one
}  // namespace

Over::Over(Host* host, Done done) : host_(host), done_(std::move(done)) {
  view_ = new View(host, kAsk, std::string(kAsk) + "ask.html", this, true);
  view_->on_dead = [this] { Host::page_error("the question's process ended"), this->done(""); };
  view_->open(host->view());
  CefPostDelayedTask(TID_UI, base::BindOnce([](int n) {
    if (n != g_shown || !Host::get() || !Host::get()->over() || Host::get()->over()->drawn_) return;
    Host::page_error("a question couldn't be shown: it took too long"), Host::get()->over()->done("");
  }, ++g_shown), kDrawnMs);
}

Over::~Over() { view_->on_dead = nullptr, view_->close(); }

bool Over::OnQuery(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame>, int64_t, const CefString& request, bool persistent, CefRefPtr<Callback> callback) {
  if (persistent) return ear_ = callback, true;
  const std::string all = request;
  std::string_view rest = all;
  const std::string_view what = word(&rest);
  callback->Success("");
  if (what == "drawn") drawn_ = true, view_->focus(), host_->ready(true);
  else if (what == "style") Host::page_error("the launcher's stylesheet for questions isn't used: " + std::string(rest));
  else if (what == "cannot") Host::page_error("a question couldn't be shown: " + std::string(rest)), done("");
  else if (what == "answer") done(std::string(rest));
  return true;
}

void Over::done(const std::string& answer) {
  if (!done_) return;
  CefPostTask(TID_UI, base::BindOnce([](Done then, std::string a) { then(a); }, std::exchange(done_, nullptr), answer));  // it takes this away: after its own calls
}

}  // namespace rekit::window
