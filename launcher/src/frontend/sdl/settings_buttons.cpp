#include "frontend/sdl/settings_buttons.h"

namespace sdlfe::settings_list {

std::vector<UiButton> buttons(int first, bool brief) {
  std::vector<UiButton> out;
  const std::vector<Row> shown = rows();
  for (size_t i = 0; i < shown.size(); ++i) {
    const Row& r = shown[i];
    UiButton b;
    b.i = first + static_cast<int>(i);
    const bool on = settings::on(r.id);
    b.kind = on ? "switch set" : "switch";
    b.label = r.name;
    b.sub = brief ? r.brief : r.line;
    b.right = on ? "ON" : "OFF";
    out.push_back(b);
  }
  return out;
}

}  // namespace sdlfe::settings_list
