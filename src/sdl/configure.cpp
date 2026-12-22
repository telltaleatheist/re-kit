#include "rekit/sdl/configure.h"

#include <SDL3/SDL.h>

#include <functional>
#include <sstream>

#include "rekit/sdl/setup_original.h"
#include "rekit/status.h"

namespace rekit::sdl {

bool serves_configure(const std::vector<std::string>& args) { return !args.empty() && args[0] == "--configure"; }

namespace {
std::vector<SDL_Keycode> scripted_keys() {
  std::vector<SDL_Keycode> keys;
  const char* v = SDL_getenv("REKIT_CONFIGURE_KEYS");
  if (!kit_test_mode() || !v || !*v) return keys;
  std::stringstream in(v);
  for (std::string name; std::getline(in, name, ',');)
    if (const SDL_Keycode k = SDL_GetKeyFromName(name.c_str()); k != SDLK_UNKNOWN) keys.push_back(k);
  return keys;
}

SDL_Event key_event(bool down, SDL_Keycode k, SDL_WindowID win) {
  SDL_Event e{};
  e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
  e.key.type = static_cast<SDL_EventType>(e.type);
  e.key.windowID = win, e.key.key = k, e.key.scancode = SDL_GetScancodeFromKey(k, nullptr), e.key.down = down;
  return e;
}
}  // namespace

int run_configure(MenuHooks h, const Theme& theme) {
  if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
    if (h.log) h.log(std::string("configure: no video: ") + SDL_GetError());
    return kSetupFailed;
  }
  std::function<void(const std::string&)> log = h.log;
  if (!log) log = [](const std::string& l) { SDL_Log("rekit: %s", l.c_str()); };
  const std::string title = h.title + " settings";
  SDL_Window* win = SDL_CreateWindow(title.c_str(), 1280, 720, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
  SDL_Renderer* ren = win ? SDL_CreateRenderer(win, nullptr) : nullptr;
  if (!ren) {
    log(std::string("configure: no window: ") + SDL_GetError());
    if (win) SDL_DestroyWindow(win);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    return kSetupFailed;
  }
  SDL_SetRenderVSync(ren, 1);
  SDL_Texture* tex = nullptr;
  uint64_t serial = 0;
  bool done = false;
  h.window = win, h.settings_only = true;
  h.draw = [&](const MenuImage& im) {
    if (tex && (tex->w != im.w || tex->h != im.h)) SDL_DestroyTexture(tex), tex = nullptr;
    if (!tex) {
      tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, im.w, im.h);
      if (tex) SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
      serial = 0;
    }
    if (!tex) return;
    if (im.serial != serial || serial == 0) SDL_UpdateTexture(tex, nullptr, im.pixels, im.pitch), serial = im.serial;
    SDL_RenderTexture(ren, tex, nullptr, nullptr);
  };
  h.deliver = [](const SDL_Event&) {};
  h.pause = h.resume = nullptr, h.runs_on = nullptr;
  h.quit = [&done] { done = true; };  // a pad's Hotkey + Start: the window closes, as Esc's DONE
  const std::vector<SDL_Keycode> keys = scripted_keys();
  size_t next = 0;
  bool scripted = !keys.empty();
  log("configure: the settings window opens (" + title + ")");
  {
    GameMenu menu(std::move(h), theme);
    menu.show();
    for (int frame = 0; !done; ++frame) {
      SDL_Event e;
      while (SDL_PollEvent(&e)) {
        if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) done = true;
        else menu.event(e);
      }
      if (scripted && frame > 0) {
        if (next < keys.size()) {
          menu.event(key_event(true, keys[next], SDL_GetWindowID(win)));
          menu.event(key_event(false, keys[next], SDL_GetWindowID(win)));
          ++next;
        } else {
          done = true;
        }
      }
      if (!menu.is_open()) done = true;
      SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
      SDL_RenderClear(ren);
      menu.frame();
      SDL_RenderPresent(ren);
    }
  }
  log("configure: done");
  if (tex) SDL_DestroyTexture(tex);
  SDL_DestroyRenderer(ren);
  SDL_DestroyWindow(win);
  SDL_QuitSubSystem(SDL_INIT_VIDEO);
  return kSetupReady;
}

}  // namespace rekit::sdl
