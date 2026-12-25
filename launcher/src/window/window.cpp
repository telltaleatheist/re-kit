#include "window/window.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <utility>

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
}  // namespace

// Answers on their way to one window.
struct Answers {
  std::mutex m;
  Queue* wakes = nullptr;  // null: the window is gone
  std::vector<std::pair<std::string, std::string>> given;  // id, JSON
  void put(const std::string& id, std::string json) {
    const std::lock_guard lock(m);
    if (wakes) given.emplace_back(id, std::move(json)), wakes->wake();
  }
};

struct Answer::One {
  std::shared_ptr<Answers> to;
  std::string id;
  std::atomic<bool> given = false;
  ~One() {
    if (!given) to->put(id, refused("failed", "That didn't work."));
  }
};

Answer::Answer(std::shared_ptr<Answers> to, std::string id) : one_(std::make_shared<One>()) { one_->to = std::move(to), one_->id = std::move(id); }

void Answer::give(std::string json) const {
  if (!one_->given.exchange(true)) one_->to->put(one_->id, std::move(json));
}

Window::Window(Handlers handlers) : handlers_(std::move(handlers)), in_(std::make_unique<Queue>()) {}
Window::~Window() { close(); }

bool Window::open(const Options& o) {
  close();
  asked_ = {};
  failed_code_.clear(), failed_words_.clear();
  std::error_code ec;
  if (!std::filesystem::exists(std::filesystem::path(std::u8string(o.program.begin(), o.program.end())), ec)) return fail("missing", "a part of the launcher is missing: " + o.program), false;
  opening_ = o.data + "/window-opening";
  if (o.pages.empty()) return fail("pages", "the launcher has no pages"), false;
  pages_ = o.pages, at_ = 0;
  // A package that was being opened: the keeper has noted it and chosen again (docs/plan-launcher-pages.md, 3.4).
  std::string was;
  if (std::ifstream(std::filesystem::u8path(opening_)) >> was, was != "package" && std::filesystem::exists(std::filesystem::u8path(opening_), ec)) return fail("last_time", "the launcher ended while its window was opening, the last time"), opening(false), false;
  opening(true);
  std::string words;
  link_ = make_link();
  if (!link_->start(o, in_.get(), &words)) {
    const char* const code = link_->code;
    return link_.reset(), in_->reset(), opening(false), fail(code, words), false;
  }
  answers_ = std::make_shared<Answers>(), answers_->wakes = in_.get();
  hello_by_ = now() + kHelloSeconds;
  std::string pages;
  for (const PageSet& p : o.pages) pages += (pages.empty() ? "" : ",") + ("{\"at\":" + text_of(p.at) + ",\"sha256\":" + text_of(p.sha256) + "}");
  link_->send("hello " + std::to_string(kFace) + " {\"pages\":[" + pages + "],\"data\":" + text_of(o.data) + ",\"title\":" + text_of(o.title) + ",\"app_id\":" + text_of(o.app_id) + ",\"launcher\":" + text_of(o.launcher) +
                  ",\"icon\":" + text_of(o.icon) + ",\"drop\":" + text_of(o.drop_words) + ",\"width\":" + std::to_string(o.width) + ",\"height\":" + std::to_string(o.height) + ",\"hidden\":" + (o.hidden || o.check ? "true" : "false") + ",\"check\":" + (o.check ? "true" : "false") + "}",
              {});
  return true;
}

void Window::close() {
  if (answers_) {
    const std::lock_guard lock(answers_->m);
    answers_->wakes = nullptr, answers_->given.clear();
  }
  answers_.reset();
  link_.reset();  // its threads are done before the queue is emptied
  in_->reset();
  hello_by_ = 0, handle_ = 0;
  opening(false);
}

void Window::opening(bool yes) {
  std::error_code ec;
  const std::filesystem::path file = std::filesystem::u8path(opening_);
  if (opening_.empty()) return;
  if (yes) std::filesystem::create_directories(file.parent_path(), ec), std::ofstream(file) << (pages_[at_].sha256.empty() ? "pages\n" : "package\n");
  else std::filesystem::remove(file, ec), opening_.clear();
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
void Window::send_answers() {
  if (!answers_ || !link_) return;
  std::vector<std::pair<std::string, std::string>> all;
  {
    const std::lock_guard lock(answers_->m);
    all.swap(answers_->given);
  }
  for (auto& [id, json] : all)
    if (!link_->send("answer " + id + " " + flat(std::move(json)), {})) return fail("stuck", "the window has stopped taking what it is sent");
}
void Window::event(std::string_view name, std::string json) {
  if (link_ && !link_->send("event " + std::string(name) + " " + flat(std::move(json)), {})) fail("stuck", "the window has stopped taking what it is sent");
}
bool Window::ask(const std::string& question) {
  detail::Json v;
  if (!link_ || !asked_.id.empty() || !detail::Reader(question).value(&v)) return false;
  const auto text = [](const detail::Json& in, const char* key) { return in.at(key) && in.at(key)->type == detail::Json::kString ? in.at(key)->s : std::string(); };
  Asked a{text(v, "id"), text(v, "back"), {}};
  if (const detail::Json* all = v.at("choices"))
    for (const detail::Json& c : all->items) a.choices.push_back(text(c, "id"));
  if (!text(v, "folder").empty()) a.choices.push_back("change_folder");
  if (a.id.empty() || std::find(a.choices.begin(), a.choices.end(), a.back) == a.choices.end()) return false;
  asked_ = std::move(a);
  link_->send("ask " + std::to_string(++question_) + " " + flat(question), {});
  return true;
}

void Window::unask() {
  if (link_ && !asked_.id.empty()) link_->send("unask " + std::to_string(question_), {});
  asked_ = {};
}

void Window::answered(const std::string& choice) {
  if (asked_.id.empty()) return;
  const Asked a = std::exchange(asked_, {});
  const bool real = std::find(a.choices.begin(), a.choices.end(), choice) != a.choices.end();
  if (handlers_.answered) handlers_.answered(a.id, real ? choice : a.back);
}

void Window::let_front(long process) {
  if (link_) link_->send("let " + std::to_string(process), {});
}

void Window::keys(bool yes) {
  if (link_) link_->send(yes ? "keys true" : "keys false", "keys");
}

void Window::front() {
  if (link_) link_->send("front", "front");
}
void Window::input(std::string_view name, bool again) {
  if (link_) link_->send("input " + std::string(name) + (again ? " again" : ""), {});
}
void Window::rest(bool yes) {
  if (link_) link_->send(yes ? "rest true" : "rest false", "rest");
}
void Window::test(std::string line) {
  if (link_) link_->send("test " + flat(std::move(line)), {});
}

void Window::check(std::string line) {
  if (link_) link_->send("check " + flat(std::move(line)), {});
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
  if (failed_code_.empty()) send_answers();
  if (link_ && hello_by_ > 0 && now() > hello_by_) fail("no_answer", "the window didn't answer");
  if (failed_code_.empty()) return;
  if (link_) link_->failed = true;
  close();
  const std::string code = std::exchange(failed_code_, {}), words = std::exchange(failed_words_, {});
  answered({});
  if (handlers_.log) handlers_.log("window: " + code + ": " + words);
  if (handlers_.failed) handlers_.failed(code, words);
}

void Window::line(const std::string& whole) {
  std::string_view rest = whole;
  const std::string_view what = word(&rest);
  if (hello_by_ > 0 && what != "log" && what != "failed" && what != "passed") {  // the first thing it says is who it is
    if (what != "hello" || word(&rest) != std::to_string(kFace)) return fail("version", "the window is from another version of the launcher");
    hello_by_ = 0;
    if (handlers_.log) handlers_.log("window: open, " + std::string(rest));
    return;
  }
  if (what == "action") {
    Action a;
    a.id = word(&rest), a.name = word(&rest), a.input = rest;
    bool known = false;
    std::string wrong = check_action(a.name, a.input, &known);
    const Answer answer(answers_, a.id);
    if (wrong.empty() && handlers_.action && handlers_.action(a, answer)) return;
    if (wrong.empty()) known = false, wrong = "this launcher can't do that";
    const std::string words = "the page asked for " + a.name + ": " + wrong;
    answer.give(refused(known ? "bad_input" : "unknown_action", wrong));
    if (handlers_.log) handlers_.log("window: " + words);
    if (handlers_.page_error) handlers_.page_error(words);
  } else if (what == "error") {
    if (handlers_.log) handlers_.log("window: the page: " + std::string(rest));
    if (handlers_.page_error) handlers_.page_error(std::string(rest));
  } else if (what == "log") {
    if (handlers_.log) handlers_.log("window: " + std::string(rest));
  } else if (what == "key") {
    const std::string code(word(&rest));
    if (handlers_.key) handlers_.key(code, rest == "down");
  } else if (what == "front") {
    if (handlers_.front) handlers_.front(rest == "true");
  } else if (what == "using") {
    if (handlers_.using_ && (rest == "keys" || rest == "mouse")) handlers_.using_(std::string(rest));
  } else if (what == "drawn") {
    opening(false);
  } else if (what == "up" || what == "passed") {
    const size_t n = std::strtoul(std::string(word(&rest)).c_str(), nullptr, 10);
    if (n >= pages_.size()) return fail("protocol", "the window named pages it wasn't given");
    if (what == "up") {
      if (handlers_.up) handlers_.up(n);
      return;
    }
    const std::string code(word(&rest));
    if (at_ = std::min(n + 1, pages_.size() - 1); !opening_.empty()) opening(true);
    if (handlers_.log) handlers_.log("window: pages passed over (" + code + "): " + std::string(rest));
    if (handlers_.passed) handlers_.passed(n, code, std::string(rest));
  } else if (what == "handle") {
    handle_ = std::strtoull(std::string(rest).c_str(), nullptr, 10);
  } else if (what == "close") {
    if (handlers_.close) handlers_.close();
  } else if (what == "dropped") {
    detail::Json v;
    std::vector<std::string> files;
    if (detail::Reader(std::string(rest)).value(&v))
      for (const detail::Json& i : v.items) files.push_back(i.s);
    if (handlers_.dropped && !files.empty()) handlers_.dropped(files);
  } else if (what == "answered") {
    if (word(&rest) == std::to_string(question_)) answered(std::string(rest));  // an older one was taken back
  } else if (what == "failed") {
    const std::string code(word(&rest));
    fail(code, std::string(rest));
  } else if (what == "checked") {
    if (handlers_.checked) handlers_.checked(std::string(rest));
  } else if (what == "test") {
    if (handlers_.test) handlers_.test(std::string(rest));
  } else {
    fail("protocol", "the window said something the launcher doesn't know: " + std::string(what.substr(0, 40)));
  }
}

}  // namespace rekit::window
