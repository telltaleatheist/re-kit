#include <algorithm>
#include "rekit/sdl/theme.h"

#include <fstream>
#include <iterator>

#include "../json.h"
#include "kit_assets.h"
#include "setup_text.h"
#include "rekit/family.h"

namespace rekit::sdl {
namespace {

bool refused(std::string* why, const std::string& what) {
  if (why) *why = what;
  return false;
}

std::vector<unsigned char> file_or(const std::string& path, detail::Asset kit) {
  if (!path.empty()) {
    std::ifstream f(path, std::ios::binary);
    std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (f.good() || f.eof())
      if (!bytes.empty()) return bytes;
  }
  return std::vector<unsigned char>(kit.data, kit.data + kit.size);
}

}  // namespace

std::vector<unsigned char> theme_font(const Theme& t, bool body) {
  std::vector<unsigned char> bytes = body ? file_or(t.font_body.empty() ? t.font : t.font_body, detail::kit_font_body()) : file_or(t.font, detail::kit_font_bold());
  return bytes.empty() ? file_or(detail::system_font(), {}) : bytes;
}

std::vector<unsigned char> theme_sound(const Theme& t, bool hover) {
  return hover ? file_or(t.hover_wav, detail::kit_hover_wav()) : file_or(t.click_wav, detail::kit_click_wav());
}

bool theme_from_json(const std::string& text, Theme* out, bool files, std::string* why) {
  rekit::detail::Json j;
  if (!rekit::detail::parse_json(text, &j, why)) return false;
  if (j.type != rekit::detail::Json::kObject || !j.at("theme")) return refused(why, "not a theme file");
  if (const rekit::detail::Json* c = j.at("colours")) {
    const std::pair<const char*, SDL_Color*> names[] = {
        {"bg", &out->bg}, {"band", &out->band_colour}, {"rule", &out->rule}, {"panel", &out->panel}, {"text", &out->text},
        {"dim", &out->dim}, {"accent", &out->accent}, {"plate", &out->plate_colour}, {"plate_off", &out->plate_off},
        {"plate_edge", &out->plate_edge}, {"plate_text", &out->plate_text}, {"on_accent", &out->on_accent},
        {"good", &out->good}, {"bad", &out->bad}, {"ready", &out->ready}, {"scrim", &out->scrim},
        {"nav_on", &out->nav_on}, {"well", &out->well}};
    for (const auto& [name, to] : names) {
      const rekit::detail::Json* v = c->at(name);
      if (!v) continue;
      const std::string& s = v->s;
      unsigned rgba[4] = {0, 0, 0, 255};
      const bool hex = v->type == rekit::detail::Json::kString && (s.size() == 7 || s.size() == 9) && s[0] == '#' &&
                       s.find_first_not_of("0123456789abcdefABCDEF", 1) == std::string::npos;
      if (!hex) return refused(why, std::string("colour ") + name + " isn't #rrggbb or #rrggbbaa");
      for (size_t i = 0; 1 + 2 * i < s.size(); ++i) rgba[i] = static_cast<unsigned>(std::stoul(s.substr(1 + 2 * i, 2), nullptr, 16));
      *to = SDL_Color{static_cast<Uint8>(rgba[0]), static_cast<Uint8>(rgba[1]), static_cast<Uint8>(rgba[2]), static_cast<Uint8>(rgba[3])};
    }
  }
  if (files) {
    const std::pair<const char*, std::string*> paths[] = {
        {"font", &out->font}, {"font_body", &out->font_body}, {"click", &out->click_wav}, {"hover", &out->hover_wav}};
    for (const auto& [name, to] : paths)
      if (const rekit::detail::Json* v = j.at(name); v && v->type == rekit::detail::Json::kString) *to = v->s;
  }
  return true;
}

Theme family_theme() {
  Theme t;
  if (const char* own = rekit::family().theme) {
    theme_from_json(own, &t, true);
    return t;
  }
  const detail::Asset a = detail::kit_theme_json();
  theme_from_json(std::string(reinterpret_cast<const char*>(a.data), a.size), &t, false);
  return t;
}

Theme one_look(const Theme& game, std::string* dropped) {
  Theme t = family_theme();
  t.header = game.header, t.badge = game.badge;
  if (dropped) {
    std::string d;
    const auto said = [&](bool differs, const char* name) {
      if (differs) d += (d.empty() ? "" : ", ") + std::string(name);
    };
    const auto colour = [](const SDL_Color& a, const SDL_Color& b) { return a.r != b.r || a.g != b.g || a.b != b.b || a.a != b.a; };
    said(!game.font.empty() || !game.font_body.empty(), "font");
    said(!game.background.empty() || !game.band.empty() || !game.plate.empty(), "art");
    said(!game.click_wav.empty() || !game.hover_wav.empty(), "sounds");
    said(colour(game.bg, t.bg) || colour(game.band_colour, t.band_colour) || colour(game.rule, t.rule) ||
             colour(game.panel, t.panel) || colour(game.text, t.text) || colour(game.dim, t.dim) ||
             colour(game.accent, t.accent) || colour(game.plate_colour, t.plate_colour) ||
             colour(game.plate_off, t.plate_off) || colour(game.plate_edge, t.plate_edge) ||
             colour(game.plate_text, t.plate_text) || colour(game.on_accent, t.on_accent) || colour(game.good, t.good) ||
             colour(game.bad, t.bad) || colour(game.ready, t.ready) || colour(game.scrim, t.scrim) ||
             colour(game.nav_on, t.nav_on) || colour(game.well, t.well),
         "colours");
    *dropped = d;
  }
  return t;
}

SDL_FRect badge_fit(SDL_Texture* badge, const SDL_FRect& box) {
  float w = 0, h = 0;
  if (!badge || !SDL_GetTextureSize(badge, &w, &h) || w <= 0 || h <= 0) return box;
  const float k = std::min(box.w / w, box.h / h);
  return {box.x + (box.w - w * k) / 2, box.y + (box.h - h * k) / 2, w * k, h * k};
}

}  // namespace rekit::sdl
