#include "frontend/sdl/plain_box.h"

#include <vector>

namespace sdlfe {

state::Question window_failed(const std::string& code, const std::string& launcher, const std::string& words) {
  state::Question q;
  q.id = "window_failed", q.title = "The " + launcher + "'s window can't be opened";
  if (code == "graphics") q.lines = {"The part of it that draws stops again and again on this computer. That is often the graphics driver."};
  else if (code == "sandbox") q.lines = {"The protection its pages run in can't start on this computer, and it doesn't run without."};
  else if (code == "missing" || code == "version" || code == "pages") q.lines = {"A part of it is missing or from another version."};
  else if (code == "last_time") q.lines = {"The launcher ended while its window was opening, the last time it was started."};
  else if (code == "libraries") q.lines = {"This Linux system lacks libraries it needs: " + words + ".", "Install the packages that have them, then try again."};
  else q.lines = {"It stopped by itself."};
  q.lines.push_back("Your games, saves and settings are as they were.");
  if (code != "libraries") q.lines.push_back("An update may put it right. It needs no window: the launcher starts again when it is in.");
  q.choices = {{"update", "Update", "", false}, {"again", "Try again", "", false}, {"quit", "Quit", "", false}};
  q.start_on = code == "libraries" ? "again" : "update", q.back = "quit";
  return q;
}

std::string ask_plainly(const state::Question& q, const ShowBox& show) {
  std::string words;
  const auto add = [&](const std::string& l) { words += (words.empty() ? "" : "\n\n") + l; };
  for (const std::string& l : q.lines) add(l);
  if (q.folder) add(*q.folder);
  std::vector<SDL_MessageBoxButtonData> buttons;
  std::string start = q.start_on;
  for (const auto& c : q.choices) {
    if (!c.more.empty()) add(c.words + ": " + c.more);
    if (c.id == start && c.danger) start = q.back;  // never what can't be undone
  }
  for (size_t i = 0; i < q.choices.size(); ++i) {
    const auto& c = q.choices[i];
    buttons.push_back({(c.id == start ? SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT : 0u) | (c.id == q.back ? SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT : 0u), static_cast<int>(i), c.words.c_str()});
  }
  const SDL_MessageBoxData box{SDL_MESSAGEBOX_WARNING | SDL_MESSAGEBOX_BUTTONS_LEFT_TO_RIGHT, nullptr, q.title.c_str(), words.c_str(), static_cast<int>(buttons.size()), buttons.data(), nullptr};
  int pressed = -1;
  if (!show(&box, &pressed) || pressed < 0 || pressed >= static_cast<int>(q.choices.size())) return q.back;
  return q.choices[static_cast<size_t>(pressed)].id;
}

}  // namespace sdlfe
