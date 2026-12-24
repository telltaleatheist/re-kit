#include "window/window.h"

#include <algorithm>
#include <chrono>
#include <filesystem>

#include "json.h"
#include "window/link.h"
#include "window/lines.h"

namespace rekit::window {
namespace {

constexpr double kHelloSeconds = 20;

double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// JSON on one line: a newline can only be space between its pieces.
std::string flat(std::string json) {
  for (char& c : json)
    if (c == '\n' || c == '\r') c = ' ';
  return json;
}

struct Takes { const char *name, *input; };  // input: "name:type", ? after a name: may be left out
// Types: s text, b yes or no, n number, l list of texts, * anything.
constexpr Takes kActions[] = {
    {"play", "game:s"}, {"install", "game:s change_folder?:b"}, {"update", "game:s"}, {"update_all", "games:l launcher:b"}, {"uninstall", "game:s"},
    {"repair", "game:s"}, {"cancel", "job?:s group?:s"}, {"job_close", "job:s"}, {"install_file", "game:s"}, {"locate", "game:s"}, {"unlink", "game:s"},
    {"open_folder", "game:s"}, {"configure", "game:s"}, {"files_open", "game:s"}, {"files_close", "game:s"}, {"files_search", ""},
    {"files_pick", "kind:s"}, {"files_use", "found:s"}, {"files_add", "kind:s"}, {"files_download", "game:s"}, {"notes_get", "game:s"},
    {"setting_set", "key:s value:* game?:s"}, {"setting_reset", "key:s game?:s"}, {"controls_open", "game:s"}, {"controls_start", "game?:s device:s"},
    {"controls_cancel", ""}, {"controls_close", ""}, {"data_move", "to:s"}, {"check_updates", ""}, {"update_launcher", ""}, {"open_link", "item:s link:s"},
    {"banner_hide", "hidden:b item?:s"}, {"message_close", "id:n"}, {"store_set", "key:s value:*"}, {"full_screen", "on:b"}, {"quit", ""}};

bool is(const detail::Json& v, char type) {
  using J = detail::Json;
  switch (type) {
    case 's': return v.type == J::kString;
    case 'b': return v.type == J::kBool;
    case 'n': return v.type == J::kNumber;
    case 'l': return v.type == J::kArray && std::all_of(v.items.begin(), v.items.end(), [](const J& i) { return i.type == J::kString; });
    default: return true;
  }
}

const char* type_words(char type) {
  return type == 's' ? "a text" : type == 'b' ? "true or false" : type == 'n' ? "a number" : "a list of texts";
}
}  // namespace

std::string check_action(std::string_view name, const std::string& input, bool* known) {
  const Takes* const end = std::end(kActions);
  const Takes* a = std::find_if(std::begin(kActions), end, [&](const Takes& t) { return name == t.name; });
  *known = a != end;
  if (!*known) return "there is no action " + std::string(name);
  detail::Json v;
  detail::Reader r(input);
  if (!r.value(&v) || !r.end()) return "its input isn't JSON: " + r.error;
  if (v.type != detail::Json::kObject) return "its input isn't an object";
  std::vector<std::string> takes;
  for (std::string_view rest = a->input; !rest.empty();) {
    const std::string_view one = word(&rest);
    const char type = one.back();
    std::string key(one.substr(0, one.size() - 2));
    const bool optional = key.back() == '?';
    if (optional) key.pop_back();
    const detail::Json* have = v.at(key.c_str());
    if (have && have->type == detail::Json::kNull && type != '*') have = nullptr;
    if (!have && !optional) return "it needs " + key;
    if (have && !is(*have, type)) return key + " isn't " + type_words(type);
    takes.push_back(key);
  }
  for (const auto& [key, value] : v.fields)
    if (std::find(takes.begin(), takes.end(), key) == takes.end()) return "it takes no " + key.substr(0, 60);
  return {};
}

Window::Window(Handlers handlers) : handlers_(std::move(handlers)), in_(std::make_unique<Queue>()) {}
Window::~Window() { close(); }

bool Window::open(const Options& o) {
  close();
  failed_code_.clear(), failed_words_.clear();
  std::error_code ec;
  if (!std::filesystem::exists(std::filesystem::path(std::u8string(o.program.begin(), o.program.end())), ec)) return fail("missing", "a part of the launcher is missing: " + o.program), false;
  std::string words;
  link_ = make_link();
  if (!link_->start(o, in_.get(), &words)) return link_.reset(), in_->reset(), fail("start", words), false;
  hello_by_ = now() + kHelloSeconds;
  link_->send("hello " + std::to_string(kFace) + " {\"pages\":" + text_of(o.pages) + ",\"data\":" + text_of(o.data) + ",\"title\":" + text_of(o.title) + ",\"app_id\":" + text_of(o.app_id) +
                  ",\"icon\":" + text_of(o.icon) + ",\"width\":" + std::to_string(o.width) + ",\"height\":" + std::to_string(o.height) + ",\"hidden\":" + (o.hidden ? "true" : "false") + "}",
              {});
  return true;
}

void Window::close() {
  link_.reset();  // its threads are done before the queue is emptied
  in_->reset();
  hello_by_ = 0;
}

void Window::begin() {
  if (link_) link_->send("begin", {});
}

void Window::state(std::string_view part, std::string json) {
  if (link_ && !link_->send("state " + std::string(part) + " " + flat(std::move(json)), "state " + std::string(part))) fail("stuck", "the window has stopped taking what it is sent");
}
void Window::picture(std::string_view name, std::string_view file) {
  if (link_) link_->send("picture " + std::string(name) + " " + text_of(file), "picture " + std::string(name));
}
void Window::answer(const std::string& id, std::string json) {
  if (link_ && !link_->send("answer " + id + " " + flat(std::move(json)), {})) fail("stuck", "the window has stopped taking what it is sent");
}
void Window::event(std::string_view name, std::string json) {
  if (link_ && !link_->send("event " + std::string(name) + " " + flat(std::move(json)), {})) fail("stuck", "the window has stopped taking what it is sent");
}
void Window::front() {
  if (link_) link_->send("front", "front");
}
void Window::test(std::string line) {
  if (link_) link_->send("test " + flat(std::move(line)), {});
}

void Window::wait(int ms) {
  if (!failed_code_.empty()) return;  // to be told at the next tick
  if (hello_by_ > 0) ms = std::clamp(static_cast<int>((hello_by_ - now()) * 1000) + 1, 0, ms < 0 ? 1 << 30 : ms);
  if (link_) link_->wait(ms);
  else in_->wait(ms);
}

void Window::wake() { in_->wake(); }

void Window::fail(const std::string& code, const std::string& words) {
  if (failed_code_.empty()) failed_code_ = code, failed_words_ = words;  // the first reason is the one
}

void Window::tick() {
  std::string l;
  size_t most = kMostWaiting;  // one that never stops talking can't keep the launcher in here
  while (link_ && failed_code_.empty() && most > 0 && in_->take(&l)) line(l), --most;
  if (most == 0) in_->wake();  // the rest at the next one
  if (link_ && failed_code_.empty() && in_->ended()) {
    while (link_ && failed_code_.empty() && in_->take(&l)) line(l);  // what came just before the end: it may say why
    fail("ended", "the window ended by itself");
  }
  if (link_ && hello_by_ > 0 && now() > hello_by_) fail("no_answer", "the window didn't answer");
  if (failed_code_.empty()) return;
  if (link_) link_->failed = true;
  close();
  const std::string code = std::exchange(failed_code_, {}), words = std::exchange(failed_words_, {});
  if (handlers_.log) handlers_.log("window: " + code + ": " + words);
  if (handlers_.failed) handlers_.failed(code, words);
}

void Window::line(const std::string& whole) {
  std::string_view rest = whole;
  const std::string_view what = word(&rest);
  if (hello_by_ > 0 && what != "log" && what != "failed") {  // the first thing it says is who it is
    if (what != "hello" || word(&rest) != std::to_string(kFace)) return fail("version", "the window is from another version of the launcher");
    hello_by_ = 0;
    if (handlers_.log) handlers_.log("window: open, " + std::string(rest));
    return;
  }
  if (what == "action") {
    Action a;
    a.id = word(&rest), a.name = word(&rest), a.input = rest;
    bool known = false;
    const std::string wrong = check_action(a.name, a.input, &known);
    if (wrong.empty()) return handlers_.action ? handlers_.action(a) : answer(a.id, refused("failed", "nothing here answers actions"));
    const std::string words = "the page asked for " + a.name + ": " + wrong;
    answer(a.id, refused(known ? "bad_input" : "unknown_action", wrong));
    if (handlers_.log) handlers_.log("window: " + words);
    if (handlers_.page_error) handlers_.page_error(words);
  } else if (what == "error") {
    if (handlers_.log) handlers_.log("window: the page: " + std::string(rest));
    if (handlers_.page_error) handlers_.page_error(std::string(rest));
  } else if (what == "log") {
    if (handlers_.log) handlers_.log("window: " + std::string(rest));
  } else if (what == "front") {
    if (handlers_.front) handlers_.front(rest == "true");
  } else if (what == "close") {
    if (handlers_.close) handlers_.close();
  } else if (what == "dropped") {
    detail::Json v;
    std::vector<std::string> files;
    if (detail::Reader(std::string(rest)).value(&v))
      for (const detail::Json& i : v.items) files.push_back(i.s);
    if (handlers_.dropped && !files.empty()) handlers_.dropped(files);
  } else if (what == "failed") {
    const std::string code(word(&rest));
    fail(code, std::string(rest));
  } else if (what == "test") {
    if (handlers_.test) handlers_.test(std::string(rest));
  } else {
    fail("protocol", "the window said something the launcher doesn't know: " + std::string(what.substr(0, 40)));
  }
}

}  // namespace rekit::window
