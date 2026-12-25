#pragma once
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>

// A search that nobody waits for any more (the setup window's; DESIGN.md, "The window is there before the search ends").
// Set on the search's thread, and by the kit on those it starts: the kit's looks on them end soon after it is true.
namespace rekit::detail {

using SearchStop = std::shared_ptr<std::atomic<bool>>;

inline SearchStop& search_stop() {
  thread_local SearchStop stop;  // null: a search that is waited for
  return stop;
}
inline bool search_stopped() { return search_stop() && *search_stop(); }

// cv.wait_until(g, until, ready), ended by the stop as well: false then.
template <class Ready>
bool wait_search(std::condition_variable& cv, std::unique_lock<std::mutex>& g, std::chrono::steady_clock::time_point until, Ready ready) {
  if (!search_stop()) return cv.wait_until(g, until, ready);
  while (!ready()) {
    const auto now = std::chrono::steady_clock::now();
    if (search_stopped() || now >= until) return false;
    cv.wait_until(g, std::min(until, now + std::chrono::milliseconds(30)));
  }
  return true;
}

}  // namespace rekit::detail
