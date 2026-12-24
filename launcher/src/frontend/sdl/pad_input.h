#pragma once
// A controller's buttons and sticks as the words the launcher's page takes (window/window.h, input()). A and B go by the
// letter printed on them (BT-198, rekit::sdl::pad_press). The launcher's thread hands it SDL's events.
#include <SDL3/SDL.h>

#include <functional>
#include <string>

namespace sdlfe {

class PadInput {
 public:
  using Send = std::function<void(const std::string& name, bool again)>;
  explicit PadInput(Send send) : send_(std::move(send)) {}

  void event(const SDL_Event& e);
  // Held: said again. The milliseconds until it wants the next call; -1 none.
  int tick(Uint64 now = SDL_GetTicks());
  // False: nothing is passed on, and what is held is let go. The window isn't in front, a game starts, a file window is
  // open, or a controller is being set up.
  void listen(bool yes);

 private:
  void hold(const char* name, bool stick, int again_ms);
  const Send send_;
  bool on_ = true, stick_ = false, scrolls_ = false;
  std::string held_;
  Uint64 next_ = 0;
  int again_ms_ = 0;
};

}  // namespace sdlfe
