#pragma once
// What goes between the launcher and its window: lines of text, "<what> <name> <JSON>". A newline ends a line and is
// never inside one. Launcher to window: hello, begin, state, picture, answer, event, ask, unask, input, keys, rest, front, let, close, check, test. Window to launcher:
// hello, action, error, answered, dropped, using, key, handle, drawn, front, close, failed, log, checked, test.
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>

namespace rekit::window {

constexpr size_t kLongestToWindow = 8u << 20;     // all of a large state
constexpr size_t kLongestToLauncher = 160u << 10;  // a page's store (64 KB) and room
constexpr size_t kMostWaiting = 2000;              // lines one side hasn't taken: past it the other is flooding, or stuck

// The next word, taken off the front.
inline std::string_view word(std::string_view* s) {
  const size_t n = s->find(' ');
  const std::string_view w = s->substr(0, n);
  *s = n == std::string_view::npos ? std::string_view() : s->substr(n + 1);
  return w;
}

std::string text_of(std::string_view s);  // as JSON

// Bytes as they come into whole lines. Half a line waits for its rest; one longer than the limit is the end.
class Lines {
 public:
  explicit Lines(size_t longest) : longest_(longest) {}
  template <class F>
  bool feed(std::string_view bytes, F&& line) {
    while (!bytes.empty()) {
      const size_t n = bytes.find('\n');
      if (half_.size() + (n == std::string_view::npos ? bytes.size() : n) > longest_) return false;
      half_ += bytes.substr(0, n);
      if (n == std::string_view::npos) return true;
      bytes.remove_prefix(n + 1);
      line(std::move(half_));
      half_.clear();
    }
    return true;
  }
  size_t half() const { return half_.size(); }

 private:
  const size_t longest_;
  std::string half_;
};

// The starts of Chromium's graphics process, with how often it has failed lately by Chromium's own count. With a graphics
// card the count goes 0, 1, 2, 3, then without it 1, 2; or it is 0 again and again where the card can't be used at all.
// After a third failure without the card Chromium ends the program it is in.
class GraphicsTries {
 public:
  bool last(int failed, bool card, double now) {  // true: this one must not be waited for
    without_ = without_ || !card || (at_ > 0 && now - at_ < 10 && failed <= was_);
    was_ = failed, at_ = now;
    return without_ && failed >= 2;
  }

 private:
  bool without_ = false;
  int was_ = 0;
  double at_ = 0;
};

// Lines waiting for another thread. A line with a key takes the place of one with the same key still waiting: a state's
// part is sent as it is now, not as it was.
class Queue {
 public:
  bool push(std::string line, const std::string& key = {});  // false: full
  bool take(std::string* line);                              // without waiting
  bool wait(int ms);  // until there is a line, wake() or the end; -1: for as long as it takes. True: something to do
  void wake();
  void end(std::string last = {});  // nothing more comes, but for this: what waits can still be taken
  bool ended();
  void reset();  // empty and open again
  void watch(std::function<void()> f);  // called when wait() would end, for one who waits elsewhere (the Mac)

 private:
  struct Item { std::string key, line; };
  std::mutex m_;
  std::condition_variable cv_;
  std::deque<Item> items_;
  bool woken_ = false, ended_ = false;
  std::function<void()> watch_;
};

}  // namespace rekit::window
