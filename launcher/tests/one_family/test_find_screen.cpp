// The find screen with a family's own stylesheet (REKIT_FAMILY_ASSETS): no button over another in any mix the screen
// can show (BT-243). The screen is laid out here, without a launcher, so mixes no game asks for yet are checked too.
#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "check.h"
#include "frontend/sdl/launcher_ui.h"

namespace {
struct Box {
  float x = 0, y = 0, w = 0, h = 0;
};
std::vector<Box> boxes(sdlfe::LauncherUi& ui, const char* selector) {
  std::vector<Box> out;
  for (std::string s : ui.boxes(selector)) {
    if (const size_t words = s.find(" | "); words != std::string::npos) s.resize(words);
    Box b;
    if (std::sscanf(s.c_str() + s.find_last_of(' '), "%f,%f,%f,%f", &b.x, &b.y, &b.w, &b.h) == 4) out.push_back(b);
  }
  return out;
}
// Whether one lies on the other; the boxes are rounded to whole pixels.
bool on(const Box& a, const Box& b) { return a.w > 0 && a.h > 0 && b.w > 0 && b.h > 0 && a.x + a.w > b.x + 1 && b.x + b.w > a.x + 1 && a.y + a.h > b.y + 1 && b.y + b.h > a.y + 1; }
bool inside(const Box& in, const Box& b) { return in.y >= b.y - 1 && in.y + in.h <= b.y + b.h + 1; }
}  // namespace

TEST(one_family_find_screen_no_button_over_another) {
  const std::string dir = std::string(ASSETS) + "/launcher";
  const std::string font = dir + "/font.ttf", body = dir + "/font_body.ttf";
  EXPECT(std::filesystem::exists(font) && std::filesystem::exists(body));

  const std::vector<std::vector<const char*>> mixes = {{"FIND THE GAME", "PICK A FILE", "PICK A FOLDER"}, {"FIND THE GAME", "PICK A FILE"},
                                                       {"FIND THE GAME", "PICK A FILE", "PICK A FOLDER", "MY DATA FOLDER"},
                                                       {"PICK A FILE", "PICK A FOLDER"}, {"PICK A FILE"}};
  int shown = 0, bad = 0;
  for (const auto& [w, h] : std::vector<std::pair<int, int>>{{640, 360}, {1000, 562}, {1708, 960}, {900, 1400}}) {
    SDL_Surface* page = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_ARGB8888);
    SDL_Renderer* ren = page ? SDL_CreateSoftwareRenderer(page) : nullptr;
    sdlfe::LauncherUi ui;
    const bool up = ren && ui.init(dir, font, body) && ui.attach(ren);
    EXPECT(up);
    if (!up) return;
    const float dp = std::min(static_cast<float>(w) / 854.0f, static_cast<float>(h) / 480.0f);
    std::string word;  // one to a line of the box, 480 wide
    while (static_cast<float>(ui.width(word, static_cast<int>(13 * dp + 0.5f))) < 330 * dp) word += "copy-";
    const auto lines = [&](int n) {
      std::string s = word;
      while (--n > 0) s += " " + word;
      return s;
    };
    for (int words = 1; words <= 6; ++words)
      for (int status = 0; status <= 2; ++status)
        for (const bool disc : {false, true})
          for (const bool download : {false, true})
            for (const auto& mix : mixes) {  // one after another with the same words
              if (disc && words > 3) continue;  // as Launcher::model() cuts them
              sdlfe::UiModel m;
              m.screen = "find", m.head = "game", m.heading = "KITE", m.words = lines(words);
              if (status > 0) m.status = lines(status), m.status_kind = "bad";
              int i = 0;
              const auto add = [&](const char* group, const char* label, const char* sub) { m.buttons[group].push_back({i++, label, sub}); };
              if (download) add("find", "DOWNLOAD THE GAME FILES", "example.invalid \xc2\xb7 0.3 MB");
              for (size_t b = 0; b < mix.size(); ++b) add(b == 0 ? "find" : "pick", mix[b], b == 0 ? "A download (.zip), or KITE.EXE in an installed copy" : "");
              if (disc) add("disc", "ADD FROM MY DISC", "Music and movies");
              add("foot", "BACK", "");
              ui.show(m, -1);
              const std::vector<Box> plates = boxes(ui, ".find btn"), labels = boxes(ui, ".find btn fit.label"), box = boxes(ui, ".find .box"), slot = boxes(ui, ".find .slot"),
                                     two = boxes(ui, ".find btn.two"), subs = boxes(ui, ".find btn.two fit.sub");  // those whose second line shows
              std::string wrong;
              if (plates.size() != static_cast<size_t>(i) || labels.size() != plates.size() || box.size() != 1 || slot.size() != 1 || two.size() != subs.size()) wrong = "not all there";
              for (size_t a = 0; a < two.size() && wrong.empty(); ++a)
                if (!inside(subs[a], two[a])) wrong = "a second line out of its button";
              for (size_t a = 0; a < plates.size() && wrong.empty(); ++a) {
                if (plates[a].h < 22 * dp - 1 || plates[a].w < 40 * dp) wrong = "too small to read";
                else if (!inside(labels[a], plates[a])) wrong = "a label out of its button";
                else if (plates[a].y + plates[a].h > static_cast<float>(h) - 49 * dp) wrong = "a button off the page";
                else if (on(plates[a], box[0]) || on(plates[a], slot[0])) wrong = "a button over the words";
                for (size_t b = a + 1; b < plates.size() && wrong.empty(); ++b)
                  if (on(plates[a], plates[b])) wrong = "one button over another";
              }
              if (wrong.empty() && on(box[0], slot[0])) wrong = "the status over the words";
              if (wrong.empty() && box[0].h < static_cast<float>(words) * 21 * dp - 1) wrong = "the words cut";
              ++shown;
              if (wrong.empty()) continue;
              if (++bad > 6) continue;
              std::printf("  %dx%d, %s%s%s%s, %d lines of words, %d of status: %s\n", w, h, download ? "download, " : "", mix[0], mix.size() > 2 ? ", folder" : "",
                          disc ? ", disc" : "", words, status, wrong.c_str());
              for (size_t a = 0; a < subs.size(); ++a) std::printf("    second line %.0f,%.0f in %.0f,%.0f\n", subs[a].y, subs[a].h, two[a].y, two[a].h);
              for (const Box& b : plates) std::printf("    button %.0f,%.0f,%.0f,%.0f\n", b.x, b.y, b.w, b.h);
            }
    ui.detach();
    SDL_DestroyRenderer(ren), SDL_DestroySurface(page);
  }
  if (bad > 0) std::printf("  %d of %d screens\n", bad, shown);
  EXPECT(shown == 4 * 5 * 3 * 2 * (6 + 3) && bad == 0);
}
