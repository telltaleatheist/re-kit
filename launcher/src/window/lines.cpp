#include "window/lines.h"

#include "window/window.h"

#include <chrono>

namespace rekit::window {

std::string text_of(std::string_view s) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string out = "\"";
  for (const char ch : s) {
    const unsigned char c = static_cast<unsigned char>(ch);
    if (c == '"' || c == '\\') out += '\\', out += ch;
    else if (c < 0x20) out += "\\u00", out += kHex[c >> 4], out += kHex[c & 15];
    else out += ch;
  }
  return out + "\"";
}

std::string ok(std::string_view job) { return job.empty() ? "{\"ok\":true}" : "{\"ok\":true,\"job\":" + text_of(job) + "}"; }

std::string refused(std::string_view code, std::string_view words) {
  return "{\"ok\":false,\"error\":{\"code\":" + text_of(code) + ",\"values\":{},\"words\":" + text_of(words) + ",\"next\":[]}}";
}

bool Queue::push(std::string line, const std::string& key) {
  std::lock_guard<std::mutex> l(m_);
  if (ended_) return true;  // nobody is there any more: said elsewhere
  if (!key.empty())
    for (Item& i : items_)
      if (i.key == key) return i.line = std::move(line), true;
  if (items_.size() >= kMostWaiting) return false;
  items_.push_back({key, std::move(line)});
  cv_.notify_all();
  if (watch_) watch_();
  return true;
}

bool Queue::take(std::string* line) {
  std::lock_guard<std::mutex> l(m_);
  if (items_.empty()) return false;
  *line = std::move(items_.front().line);
  items_.pop_front();
  return true;
}

bool Queue::wait(int ms) {
  std::unique_lock<std::mutex> l(m_);
  const auto ready = [this] { return !items_.empty() || woken_ || ended_; };
  if (ms < 0) cv_.wait(l, ready);
  else cv_.wait_for(l, std::chrono::milliseconds(ms), ready);
  const bool yes = ready();
  woken_ = false;
  return yes;
}

void Queue::wake() {
  std::lock_guard<std::mutex> l(m_);
  woken_ = true;
  cv_.notify_all();
  if (watch_) watch_();
}

void Queue::end(std::string last) {
  std::lock_guard<std::mutex> l(m_);
  if (!last.empty() && !ended_) items_.push_back({{}, std::move(last)});
  ended_ = true;
  cv_.notify_all();
  if (watch_) watch_();
}

bool Queue::ended() {
  std::lock_guard<std::mutex> l(m_);
  return ended_;
}

void Queue::watch(std::function<void()> f) {
  std::lock_guard<std::mutex> l(m_);
  watch_ = std::move(f);
}

void Queue::reset() {
  std::lock_guard<std::mutex> l(m_);
  items_.clear();
  woken_ = ended_ = false;
}

}  // namespace rekit::window
