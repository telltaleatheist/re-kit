#include "frontend/sdl/family.h"

#include <SDL3/SDL.h>

#include <cstdio>
#include <cstdlib>

#include "upgrades/update/json_reader.h"

namespace sdlfe::family {
extern const char kFamilyJson[];  // written by rekit_add_launcher from the family's family.json
namespace {

using upgrades::update::detail::Json;

[[noreturn]] void broken(const char* why) {
  std::fprintf(stderr, "the built-in family.json: %s\n", why);
  std::abort();
}

std::string text(const Json& root, const char* key) {
  const Json* v = root.at(key);
  if (!v || v->type != Json::kString || v->s.empty()) broken(key);
  return v->s;
}

std::vector<std::string> texts(const Json& root, const char* key) {
  const Json* v = root.at(key);
  if (!v || v->type != Json::kArray || v->items.empty()) broken(key);
  std::vector<std::string> out;
  for (const Json& i : v->items) {
    if (i.type != Json::kString || i.s.empty()) broken(key);
    out.push_back(i.s);
  }
  return out;
}

const Family& loaded() {
  static const Family f = [] {
    Family f;
    const std::string json = kFamilyJson;  // the Reader holds a reference
    upgrades::update::detail::Reader r(json);
    Json root;
    if (!r.value(&root) || !r.end() || root.type != Json::kObject) broken("not a JSON object");
    f.name = text(root, "name"), f.title = text(root, "title"), f.window_title = text(root, "window_title");
    f.launcher = text(root, "launcher"), f.program = text(root, "program"), f.program_words = text(root, "program_words");
    f.temp_stem = text(root, "temp_stem"), f.user_agent = text(root, "user_agent"), f.env_prefix = text(root, "env_prefix");
    f.owner = text(root, "owner_address"), f.counts_host = text(root, "counts_host"), f.product = text(root, "product"),
      f.app = text(root, "app"), f.box_title = text(root, "box_title"), f.setup_app_id = text(root, "setup_app_id");
    f.self_repos = texts(root, "self_repos"), f.self_stems = texts(root, "self_stems");
    // Held as its GitHub address, so the program holds the owner's name only there (the packages' privacy check).
    if (f.owner.rfind("github.com/", 0) != 0 || f.owner.size() <= 11) broken("owner_address");
    f.owner.erase(0, 11);
    return f;
  }();
  return f;
}

}  // namespace

const Family& get() { return loaded(); }
std::string var(const char* name) { return get().env_prefix + name; }
const char* env(const char* name) { return std::getenv(var(name).c_str()); }
const char* sdl_env(const char* name) { return SDL_getenv(var(name).c_str()); }

}  // namespace sdlfe::family
