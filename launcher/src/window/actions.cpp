// What a page can ask for (docs/plan-launcher-pages.md, 2.3). Both sides check: the window, so that a page's mistakes go
// no further, and the launcher, which trusts nothing the window says.
#include <algorithm>
#include <iterator>
#include <vector>

#include "json.h"
#include "window/lines.h"
#include "window/window.h"

namespace rekit::window {
namespace {

struct Takes { const char *name, *input; };  // input: "name:type", ? after a name: may be left out
// Types: s text, b yes or no, n number, l list of texts, * anything.
constexpr Takes kActions[] = {
    {"play", "game:s"}, {"install", "game:s change_folder?:b"}, {"update", "game:s"}, {"update_all", "games:l launcher:b"}, {"uninstall", "game:s"},
    {"repair", "game:s"}, {"cancel", "job?:s group?:s"}, {"job_close", "job:s"}, {"install_file", "game:s"}, {"locate", "game:s"}, {"unlink", "game:s"},
    {"open_folder", "game:s"}, {"configure", "game:s"}, {"files_open", "game:s"}, {"files_close", "game:s"}, {"files_search", ""},
    {"files_pick", "kind:s"}, {"files_use", "found:s"}, {"files_add", "kind:s"}, {"files_download", "game:s"}, {"notes_get", "game:s"},
    {"setting_set", "key:s value:* game?:s"}, {"setting_reset", "key:s game?:s"}, {"controls_open", "game:s"}, {"controls_start", "game?:s device:s"},
    {"controls_cancel", ""}, {"controls_close", ""}, {"data_move", "to:s game?:s"}, {"check_updates", ""}, {"update_launcher", ""}, {"open_link", "item:s link:s"},
    {"banner_hide", "hidden:b item?:s"}, {"message_close", "id:n"}, {"store_set", "key:s value:*"}, {"full_screen", "on:b"}, {"quit", ""}};

bool is(const detail::Json& v, char type) {
  using J = detail::Json;
  switch (type) {
    case 's': return v.type == J::kString;
    case 'b': return v.type == J::kBool;
    case 'n': return v.type == J::kNumber;
    case 'l': return v.type == J::kArray && std::all_of(v.items.begin(), v.items.end(), [](const J& i) { return i.type == J::kString; });
    default: return true;
  }
}

const char* type_words(char type) {
  return type == 's' ? "a text" : type == 'b' ? "true or false" : type == 'n' ? "a number" : "a list of texts";
}
}  // namespace

std::vector<std::string> action_names() {
  std::vector<std::string> all;
  for (const Takes& t : kActions) all.push_back(t.name);
  return all;
}

std::string check_action(std::string_view name, const std::string& input, bool* known) {
  const Takes* const end = std::end(kActions);
  const Takes* a = std::find_if(std::begin(kActions), end, [&](const Takes& t) { return name == t.name; });
  *known = a != end;
  if (!*known) return "there is no action " + std::string(name);
  detail::Json v;
  detail::Reader r(input);
  if (!r.value(&v) || !r.end()) return "its input isn't JSON: " + r.error;
  if (v.type != detail::Json::kObject) return "its input isn't an object";
  std::vector<std::string> takes;
  for (std::string_view rest = a->input; !rest.empty();) {
    const std::string_view one = word(&rest);
    const char type = one.back();
    std::string key(one.substr(0, one.size() - 2));
    const bool optional = key.back() == '?';
    if (optional) key.pop_back();
    const detail::Json* have = v.at(key.c_str());
    if (have && have->type == detail::Json::kNull && type != '*') have = nullptr;
    if (!have && !optional) return "it needs " + key;
    if (have && !is(*have, type)) return key + " isn't " + type_words(type);
    takes.push_back(key);
  }
  for (const auto& [key, value] : v.fields)
    if (std::find(takes.begin(), takes.end(), key) == takes.end()) return "it takes no " + key.substr(0, 60);
  return {};
}

}  // namespace rekit::window
