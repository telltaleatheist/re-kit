#include "core/asks.h"

#include <chrono>
#include <thread>

namespace sdlfe::core {

std::shared_ptr<Asked> begin_ask(const Question& q, const AskFn& ask) {
  auto a = std::make_shared<Asked>();
  a->q = q;
  if (!q.never.empty()) {
    a->a.why = q.never, a->done = a->ended = true;
    return a;
  }
  std::thread([a, ask] {
    a->a = ask(a->q, a->stop);
    const auto see_out = a->a.see_out;
    a->done = true;
    if (see_out) see_out();
    a->ended = true;
  }).detach();
  return a;
}

bool Ending::wait(int ms) const {
  const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
  for (const auto& a : asks_)
    while (!a->ended) {
      if (std::chrono::steady_clock::now() >= until) return false;
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
  return true;
}

bool PlayWait::pressed(int id) {
  if (!on() || (press_ && id == press_)) return false;
  end();
  return true;
}

}  // namespace sdlfe::core
