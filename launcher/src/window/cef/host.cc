#include "window/cef/host.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <utility>

#include "include/base/cef_callback.h"
#include "include/cef_task.h"
#include "include/cef_version.h"
#include "include/wrapper/cef_closure_task.h"
#include "include/wrapper/cef_helpers.h"
#include "json.h"
#include "rekit/hash.h"
#include "window/cef/over.h"
#include "window/cef/test_tool.h"
#include "window/cef/view.h"
#include "window/lines.h"
#include "window/window.h"

namespace rekit::window {
namespace {
Host* g_host = nullptr;
constexpr size_t kLongestRequest = 128u << 10;  // the page's: its store (64 KB) and room
constexpr size_t kMostAsked = 64;               // actions without an answer
constexpr int kMostASecond = 200;               // whatever it asks
constexpr int kReadySeconds = 10;
constexpr int kRestAgainSeconds = 5;            // after the player looked away again

double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
std::string field(const detail::Json& v, const char* key) {
  const detail::Json* f = v.at(key);
  return f ? f->s : std::string();
}
bool read_json(const std::string& text, detail::Json* v) { return detail::Reader(text).value(v) && v->type == detail::Json::kObject; }
// One line, cut where a page went on and on.
std::string one_line(std::string s, size_t most) {
  if (s.size() > most) s = s.substr(0, most) + "...";
  for (char& c : s)
    if (static_cast<unsigned char>(c) < 0x20) c = ' ';
  return s;
}
}  // namespace

CefMessageRouterConfig router_config() {
  CefMessageRouterConfig c;
  c.js_query_function = "launcherQuery", c.js_cancel_function = "launcherQueryCancel";
  return c;
}

Host* Host::get() { return g_host; }
Host::Host(Say say) : say_(std::move(say)) { g_host = this; }
Host::~Host() { g_host = nullptr; }

void Host::say(std::string line) {
  if (g_host) g_host->say_(std::move(line));
}

void Host::log(const char* format, ...) {
  char b[2000];
  va_list a;
  va_start(a, format);
  std::vsnprintf(b, sizeof b, format, a);
  va_end(a);
  say("log " + one_line(b, sizeof b));
}

// A page that says something at every frame would fill the launcher's log, and in a tight loop the queue: a hundred in
// five seconds, then how many more there were.
namespace {
constexpr int kMostSaid = 100;
constexpr int kSaidMs = 5000;
class Some {
 public:
  explicit Some(const char* what) : what_(what) {}
  void say(const std::string& words) {
    {
      std::lock_guard<std::mutex> l(m_);
      if (said_++ == 0) CefPostDelayedTask(TID_UI, base::BindOnce(&Some::rest, base::Unretained(this)), kSaidMs);
      if (said_ > kMostSaid) return;
    }
    Host::say(what_ + one_line(words, 500));
  }
  void rest() {
    std::unique_lock<std::mutex> l(m_);
    const int more = std::exchange(said_, 0) - kMostSaid;
    l.unlock();
    if (more > 0) Host::say(what_ + "and " + std::to_string(more) + " more");
  }

 private:
  const std::string what_;
  std::mutex m_;
  int said_ = 0;
};
Some g_errors("error "), g_logs("log page: ");
}  // namespace

void Host::page_error(const std::string& words) { g_errors.say(words); }
void Host::page_log(const std::string& words) { g_logs.say(words); }

void Host::failed(const char* code, const std::string& words) { say(std::string("failed ") + code + " " + one_line(words, 1000)); }

bool Host::hello(std::string_view rest) {
  detail::Json v;
  if (word(&rest) != "hello" || word(&rest) != std::to_string(kFace) || !read_json(std::string(rest), &v)) return failed("version", "the launcher is from another version than its window"), false;
  o_.data = field(v, "data"), o_.title = field(v, "title"), o_.app_id = field(v, "app_id"), o_.launcher = field(v, "launcher"), o_.icon = field(v, "icon"), o_.drop = field(v, "drop");
  o_.width = std::max(320, std::atoi(field(v, "width").c_str())), o_.height = std::max(240, std::atoi(field(v, "height").c_str()));
  o_.hidden = field(v, "hidden") == "true", o_.check = o_.hidden && field(v, "check") == "true";

  if (const detail::Json* all = v.at("pages"))
    for (const detail::Json& p : all->items) o_.pages.emplace_back(field(p, "at"), field(p, "sha256"));
  pages_ = std::make_unique<Pages>(), pages_->check = o_.check;
  if (!use_pages()) return false;

  std::error_code ec;
  const std::filesystem::path data = std::filesystem::u8path(o_.data);
  std::filesystem::create_directories(data, ec);
  const auto real = std::filesystem::canonical(data, ec).u8string();
  o_.data.assign(real.begin(), real.end());
  if (ec) return failed("start", "the window has no folder to write in: " + ec.message()), false;
  return true;
}

bool Host::use_pages() {
  for (; at_ < o_.pages.size(); ++at_) {
    const auto& [at, sum] = o_.pages[at_];
    std::ifstream in(sum.empty() ? std::filesystem::u8path(at) / "page.json" : std::filesystem::u8path(at), std::ios::binary);
    std::string bytes((std::istreambuf_iterator<char>(in)), {}), why, code = "pages";
    pages::Package p;
    if (sum.empty()) {
      if (!in.is_open()) why = "the launcher's pages are missing: no page.json in " + at;
      else pages::read_about(bytes, &p.about, &why);
    } else if (!in.is_open() || sha256_hex(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size()) != sum) {
      code = "damaged", why = in.is_open() ? "its file isn't the one that was checked" : "its file can't be read";
    } else {
      pages::read_package(std::move(bytes), &p, &why);
    }
    if (why.empty() && p.about.interface_no > kInterface) why = "the pages are written for interface " + std::to_string(p.about.interface_no) + ", this launcher has " + std::to_string(kInterface);
    if (why.empty()) {
      pages_->use(sum.empty() ? at : std::string(), std::move(p.files), p.about.questions);
      start_ = p.about.start;
      return true;
    }
    if (last_pages()) return failed("pages", why), false;
    say("passed " + std::to_string(at_) + " " + code + " " + one_line(why, 500));
  }
  return failed("pages", "the launcher has no pages"), false;
}

void Host::begin_pages() {
  up_ = drew_ = false, ++tries_;
  CefPostDelayedTask(TID_UI, base::BindOnce([](int n) {
    if (get()) get()->too_late(n, false);
  }, tries_), up_ms_);
}

// Not up in time. `drawn`: it has been there for a while and there is nothing to press.
void Host::too_late(int tries, bool drawn) {
  if (tries != tries_ || up_ || ending_) return;
  if (resting_ || !view_->browser()) {  // away, or Chromium itself isn't ready yet
    CefPostDelayedTask(TID_UI, base::BindOnce([](int n) {
      if (get()) get()->too_late(n, false);
    }, tries), up_ms_);
    return;
  }
  if (drawn && last_pages()) return;  // its whole time
  drew_ ? next_pages("nothing", "there is nothing on it to press") : next_pages("late", "it wasn't there after " + std::to_string(up_ms_ / 1000) + " seconds");
}

void Host::next_pages(const std::string& code, const std::string& words) {
  if (ending_ || changing_) return;
  if (last_pages()) return failed(code == "ended" ? "ended" : "pages", words);
  say("passed " + std::to_string(at_) + " " + code + " " + one_line(words, 500));
  up_ = false, changing_ = true, ++at_, ++tries_;
  if (!use_pages()) return;
  CefPostTask(TID_UI, base::BindOnce([] {  // after the browser's own calls
    if (!get() || get()->ending_) return;
    get()->changing_ = false, get()->begin_pages();
    get()->view_->again(kPages + get()->start_);
  }));
}

// Something to press is there. The last pages are shown as soon as they are drawn, and an error in them is only said: there
// is nothing behind them.
void Host::came_up() {
  if (up_) return;
  up_ = true;
  if (!last_pages()) show();
  say("up " + std::to_string(at_));
}

void Host::started() {
  pages_->serve();
  say("hello " + std::to_string(kFace) + " Chromium " + std::to_string(CHROME_VERSION_MAJOR) + "." + std::to_string(CHROME_VERSION_MINOR) + "." + std::to_string(CHROME_VERSION_BUILD) + "." +
      std::to_string(CHROME_VERSION_PATCH));
  if (ending_) return static_cast<void>(on_gone ? on_gone() : void());
  test_ = make_test_tool(this);
}

void Host::line(const std::string& whole) {
  CEF_REQUIRE_UI_THREAD();
  std::string_view rest = whole;
  const std::string_view what = word(&rest);
  if (what == "state") {
    const std::string part(word(&rest));
    pages_->state(part, std::string(rest));
    changed_.insert(part);
    later();
  } else if (what == "begin") {
    if (!view_ && !ending_) {
      view_ = new View(this, kPages, kPages + start_, this, false);
      view_->on_files = [this](const std::vector<std::string>& files) { files_over(files); };
      view_->open(), begin_pages();
      CefPostDelayedTask(TID_UI, base::BindOnce([] {
        if (get() && !get()->ready_ && !get()->ending_) page_error("the page isn't ready after " + std::to_string(kReadySeconds) + " seconds");
      }), kReadySeconds * 1000);
    }
  } else if (what == "picture") {
    const std::string name(word(&rest));
    detail::Json v;
    const std::string file(rest);
    if (detail::Reader(file).value(&v)) pages_->picture(name, v.s);
  } else if (what == "answer") {
    const auto i = asked_.find(std::string(word(&rest)));
    if (i == asked_.end()) return log("an answer to a page that is gone");
    flush();  // the state an action changed comes before its answer
    const CefRefPtr<Callback> c = i->second.callback;
    asked_.erase(i);
    c->Success(std::string(rest));
  } else if (what == "event") {
    flush();
    const std::string name(word(&rest));
    if (listening_.second) listening_.second->Success("{\"event\":" + text_of(name) + ",\"data\":" + (rest.empty() ? "null" : std::string(rest)) + "}");
  } else if (what == "ask") {
    question_ = std::string(word(&rest));
    if (!view_ || ending_) return say("answered " + question_ + " ");
    look();
    const std::string n = question_;
    put_over(std::string(rest), false, [n](const std::string& answer) { say("answered " + n + " " + answer), get()->take_over(); });
  } else if (what == "unask") {
    if (!question_.empty() && word(&rest) == question_) take_over();
  } else if (what == "input") {
    const std::string name(word(&rest));
    if (resting_) look();  // that press only brings the page back
    else if (over_) over_->input(name);
    else if (listening_.second) listening_.second->Success("{\"input\":" + text_of(name) + ",\"again\":" + (rest == "again" ? "true" : "false") + "}");
  } else if (what == "keys") {
    keys(rest == "true");
  } else if (what == "rest") {
    this->rest(rest == "true");
  } else if (what == "front") {
    if (!view_) return;
    look();
    if (!options().hidden) view_->come_to_front();
  } else if (what == "let") {
#if defined(OS_WIN)
    AllowSetForegroundWindow(static_cast<DWORD>(std::strtoul(std::string(rest).c_str(), nullptr, 10)));
#endif
  } else if (what == "close") {
    end();
  } else if (what == "check" && o_.check && view_ && !ending_) {
    check(rest);
  } else if (what == "test" && test_) {
    test_->line(rest);
  } else {
    log("the launcher said something this window doesn't know: %s", std::string(what.substr(0, 40)).c_str());
  }
}

// A check of the pages (window/check.h).
void Host::check(std::string_view rest) {
  const std::string_view what = word(&rest);
  if (what == "size") {
    size_[0] = std::atoi(std::string(word(&rest)).c_str()), size_[1] = std::atoi(std::string(rest).c_str());
    if (view_->browser()) view_->browser()->GetHost()->WasResized();
  } else if (what == "question") {
    put_over(std::string(rest), false, [](const std::string& answer) {  // "proved <words>": what can't be seen
      say("checked " + (answer.rfind("proved", 0) == 0 ? one_line(answer.substr(std::min<size_t>(answer.size(), 7)), 500) : "it can't be shown")), get()->take_over();
    });
  } else if (what == "next") {
    next_pages("checked", "");
  }
}

void Host::later() {
  if (posted_) return;
  posted_ = true;
  CefPostTask(TID_UI, base::BindOnce([] {
    if (get()) get()->flush();
  }));
}

// What changed since the page was last told, in one piece.
void Host::flush() {
  posted_ = false;
  if (changed_.empty()) return;
  const int n = pages_->number() + 1;
  std::string message = "{\"n\":" + std::to_string(n) + ",\"parts\":" + pages_->some(changed_) + "}";
  changed_.clear();
  pages_->told(n);
  if (lose_ > 0) return static_cast<void>(--lose_);  // a test's
  if (listening_.second) listening_.second->Success(message);
}

bool Host::too_much() {
  if (now() - since_ > 1) since_ = now(), lately_ = 0, told_much_ = false;
  if (++lately_ <= kMostASecond && asked_.size() < kMostAsked) return false;
  if (!told_much_) page_error("the page asks too much at once"), told_much_ = true;
  return true;
}

bool Host::OnQuery(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, int64_t id, const CefString& request, bool persistent, CefRefPtr<Callback> callback) {
  CEF_REQUIRE_UI_THREAD();
  if (!frame->IsMain() || frame->GetURL().ToString().rfind(kPages, 0) != 0) return callback->Failure(403, "not one of the launcher's pages"), true;
  const std::string all = request;
  std::string_view rest = all;
  const std::string_view what = word(&rest);
  if (what == "listen" && persistent) {
    listening_ = {id, callback};
    if (std::atoi(std::string(rest).c_str()) != pages_->number()) callback->Success(pages_->all());  // something changed since it was served
    if (keys_) keys(true);
  } else if (persistent) {
    callback->Failure(400, "only listening goes on");
  } else if (what == "using") {
    if (rest == "keys" || rest == "mouse") say("using " + std::string(rest));
    callback->Success("true");
  } else if (what == "key") {
    const std::string code(word(&rest));
    const bool down = rest == "down", named = !code.empty() && code.size() <= 30 && std::all_of(code.begin(), code.end(), [](unsigned char c) { return std::isalnum(c); });
    if (keys_ && named && (down ? held_.insert(code).second : held_.erase(code) > 0)) say("key " + code + (down ? " down" : " up"));
    callback->Success("true");
  } else if (what == "all") {
    callback->Success(pages_->all());
  } else if (what == "ready" || what == "up" || what == "bad") {
    callback->Success("true");
    if (changing_ || !view_ || !view_->browser() || !view_->browser()->IsSame(browser)) return true;  // of pages passed over
    if (what == "ready") ready(false);
    else if (what == "up") came_up();
    else if (const std::string code(word(&rest)); !up_ && !last_pages()) next_pages(code == "missing" ? "missing" : "error", one_line(std::string(rest), 300));
  } else if (what == "action") {
    const std::string name(word(&rest));
    const bool named = !name.empty() && name.size() <= 40 && name.find_first_not_of("abcdefghijklmnopqrstuvwxyz_") == std::string::npos;
    if (all.size() > kLongestRequest) page_error("the page sent too much with an action"), callback->Success(refused("bad_input", "too much at once"));
    else if (too_much()) callback->Success(refused("too_many", "too much at once"));
    else if (!named) page_error("the page asked for something that isn't an action: " + one_line(name, 60)), callback->Success(refused("unknown_action", "there is no action of that name"));
    else {
      std::string input(rest);
      std::replace_if(input.begin(), input.end(), [](char c) { return c == '\n' || c == '\r'; }, ' ');  // it is JSON; inside a line it can't start another
      bool known = false;
      if (const std::string wrong = check_action(name, input, &known); !wrong.empty()) {
        page_error("the page asked for " + name + ": " + wrong), callback->Success(refused(known ? "bad_input" : "unknown_action", wrong));
      } else {
        const std::string n = std::to_string(++next_action_);
        asked_[n] = {id, callback};
        say("action " + n + " " + name + " " + input);
      }
    }
  } else {
    page_error("the page sent something that isn't a request"), callback->Failure(400, "not a request");
  }
  return true;
}

// The page is gone, or another: what it asked has nobody to answer.
void Host::OnQueryCanceled(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame>, int64_t id) {
  if (listening_.first == id) listening_ = {-1, nullptr}, keys_up();
  for (auto i = asked_.begin(); i != asked_.end();) i = i->second.query == id ? asked_.erase(i) : std::next(i);
}

void Host::front(bool yes) {
  front_ = yes;
  say(yes ? "front true" : "front false");
  if (yes) return look();
  if (rest_ && !resting_)
    CefPostDelayedTask(TID_UI, base::BindOnce([] {
      if (get() && !get()->front_) get()->try_rest();
    }), kRestAgainSeconds * 1000);
}

void Host::keys(bool yes) {
  if (!(keys_ = yes)) keys_up();
  if (listening_.second) listening_.second->Success(yes ? "{\"keys\":true}" : "{\"keys\":false}");
}

void Host::keys_up() {
  for (const std::string& code : std::exchange(held_, {})) say("key " + code + " up");
}

void Host::rest(bool yes) {
  rest_ = yes;
  yes ? try_rest() : look();
}

void Host::try_rest() {
  if (!rest_ || resting_ || !view_ || over_ || ending_) return;
  resting_ = true, view_->rest();
}

void Host::look() {
  if (!resting_ || ending_) return;
  resting_ = false, view_->back();
}

// Chromium starts its graphics process again when it fails, and at last ends the program it is in: on the Mac the launcher.
void Host::graphics(int failed_) {
  if (!graphics_.last(failed_, !o_.hidden, now())) return;
  failed("graphics", "the part of the launcher that draws its window keeps stopping");
  if (on_broken) on_broken();
}

void Host::ready(bool over) {
  if (over) return static_cast<void>(test_ ? test_->ready(true) : void());
  drew_ = true;
  if (up_ || last_pages()) show();  // else once it is up
  if (!up_)
    CefPostDelayedTask(TID_UI, base::BindOnce([](int n) {
      if (get()) get()->too_late(n, true);
    }, tries_), nothing_ms_);
}

void Host::show() {
  view_->show();
  if (++ready_ == 1) say("drawn");
  if (test_) test_->ready(false);
}

CefRefPtr<View> Host::view() const { return view_; }

void Host::sized() {
  if (over_) over_->sized();
}

void Host::put_over(const std::string& json, bool files, std::function<void(const std::string& answer)> then) {
  over_ = nullptr;
  pages_->question(json);
  view_->covered(true);
  over_ = std::make_unique<Over>(this, files, [n = ++over_n_, then = std::move(then)](const std::string& answer) {
    if (get() && get()->over_ && get()->over_n_ == n) then(answer);  // not one that was taken back meanwhile
  });
}

void Host::take_over() {
  over_ = nullptr, question_.clear();
  if (view_) view_->covered(false);
  if (!front_) try_rest();  // it waited for the answer; looked at, it waits on
}

// Files dragged over the page: the box that takes them, over it. A question that is open keeps its place.
void Host::files_over(const std::vector<std::string>& files) {
  if (o_.drop.empty() || over_ || ending_) return;
  files_ = files;
  std::string names;
  for (size_t i = 0; i < files.size() && i < 4; ++i) names += (i ? "," : "") + text_of(files[i].substr(files[i].find_last_of("/\\") + 1));
  put_over("{\"id\":\"drop\",\"title\":" + text_of(o_.drop) + ",\"lines\":[" + names + "],\"drop\":true}", true, [](const std::string& answer) {
    Host* const h = get();
    std::string all;
    for (const std::string& f : h->files_) all += (all.empty() ? "" : ",") + text_of(f);
    h->take_over();
    if (answer == "drop") say("dropped [" + all + "]");
  });
  over_->view()->takes_drops = true;
  over_->view()->on_files = [this](const std::vector<std::string>& now) { files_ = now; };
}

void Host::end() {
  if (ending_) return;
  ending_ = true;
  g_errors.rest(), g_logs.rest();
  over_ = nullptr;
  if (view_) view_->close();
  if (!browsers_ && on_gone) on_gone();
}

void Host::closed() {
  if (--browsers_ || !ending_) return;
  view_ = nullptr;
  if (on_gone) on_gone();
}

}  // namespace rekit::window
