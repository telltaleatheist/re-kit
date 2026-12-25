#include "frontend/sdl/launcher_state.h"

#include <cmath>
#include <cstdio>

namespace sdlfe::state {

std::string json_text(const std::string& s) {
  std::string out = "\"";
  for (const char ch : s) {
    const unsigned char c = static_cast<unsigned char>(ch);
    if (c == '"' || c == '\\') out += '\\', out += ch;
    else if (c == '\n') out += "\\n";
    else if (c < 0x20 || c == 0x7f) {
      char u[8];
      std::snprintf(u, sizeof u, "\\u%04x", c);
      out += u;
    } else out += ch;
  }
  return out + "\"";
}

std::string json_object(const std::vector<std::pair<std::string, std::string>>& fields) {
  std::string out = "{";
  for (const auto& [k, v] : fields) out += (out.size() > 1 ? ", " : "") + json_text(k) + ": " + v;
  return out + "}";
}

std::string json_array(const std::vector<std::string>& items) {
  std::string out = "[";
  for (const std::string& i : items) out += (out.size() > 1 ? ", " : "") + i;
  return out + "]";
}

namespace {
const std::string kNull = "null";

std::string t(const std::string& s) { return json_text(s); }
std::string t(const Text& s) { return s ? json_text(*s) : kNull; }
std::string b(bool v) { return v ? "true" : "false"; }
std::string b(const std::optional<bool>& v) { return v ? b(*v) : kNull; }
std::string n(double v) {
  char out[40];
  if (std::floor(v) == v && std::fabs(v) < 9e15) std::snprintf(out, sizeof out, "%.0f", v);
  else std::snprintf(out, sizeof out, "%.4f", v);
  for (char* c = out; *c; ++c)
    if (*c == ',') *c = '.';  // a locale's comma
  return out;
}
std::string n(const Number& v) { return v ? n(*v) : kNull; }
std::string texts(const std::vector<std::string>& v) {
  std::vector<std::string> out;
  for (const std::string& s : v) out.push_back(t(s));
  return json_array(out);
}
std::string values(const Values& v) {
  std::vector<std::pair<std::string, std::string>> out;
  for (const auto& [k, s] : v) out.push_back({k, t(s)});
  return json_object(out);
}
template <class T, class F>
std::string all(const std::vector<T>& v, F one) {
  std::vector<std::string> out;
  for (const T& e : v) out.push_back(one(e));
  return json_array(out);
}
template <class T, class F>
std::string maybe(const std::optional<T>& v, F one) {
  return v ? one(*v) : kNull;
}

std::string json(const Error& e) {
  return json_object({{"code", t(e.code)}, {"values", values(e.values)}, {"words", t(e.words)}, {"next", texts(e.next)}});
}
std::string json(const FileSet& f) {
  return json_object({{"game", t(f.game)}, {"name", t(f.name)}, {"own", b(f.own)}, {"status", t(f.status)}, {"words", t(f.words)},
                      {"folder", t(f.folder)}, {"from", t(f.from)}, {"in_place", b(f.in_place)}, {"version", t(f.version)},
                      {"lacks", texts(f.lacks)}, {"download", maybe(f.download, [](const FileSet::Download& d) {
                         return json_object({{"bytes", n(d.bytes)}, {"from", t(d.from)}});
                       })}});
}
std::string json(const Game& g) {
  std::vector<std::pair<std::string, std::string>> can;
  for (const Can& c : g.can) can.push_back({c.action, c.can ? "true" : c.why.empty() ? "false" : t(c.why)});
  return json_object({
      {"key", t(g.key)}, {"name", t(g.name)}, {"title", t(g.title)}, {"heading", t(g.heading)}, {"description", t(g.description)},
      {"system", kNull}, {"year", kNull}, {"series", t(g.series)}, {"tags", "[]"}, {"listed", b(g.listed)}, {"featured", t(g.featured)},
      {"art", json_object({{"cover", t(g.cover)}, {"scene", t(g.scene)}})}, {"look", "{}"}, {"status", t(g.status)}, {"running", t(g.running)},
      {"installed", maybe(g.installed, [](const Game::Installed& i) {
         return json_object({{"version", t(i.version)}, {"from", t(i.from)}, {"folder", t(i.folder)}, {"bytes", kNull}});
       })},
      {"delisted", b(g.delisted)}, {"linked_too", b(g.linked_too)},
      {"newest", maybe(g.newest, [](const Game::Newest& v) { return json_object({{"version", t(v.version)}, {"download_bytes", n(v.bytes)}}); })},
      {"update", maybe(g.update, [](const Game::Update& u) { return json_object({{"version", t(u.version)}, {"held", b(u.held)}, {"alone", b(u.alone)}, {"download_bytes", n(u.bytes)}}); })},
      {"last_played", g.last_played.empty() ? kNull : t(g.last_played)},
      {"next", json_object({{"action", t(g.next.action)}, {"input", values(g.next.input)},
                           {"can", g.next.can ? "true" : g.next.why.empty() ? "false" : t(g.next.why)}, {"missing", texts(g.next.missing)}})},
      {"can", json_object(can)}, {"files", all(g.files, [](const FileSet& f) { return json(f); })},
      {"problem", maybe(g.problem, [](const Error& e) { return json(e); })}, {"settings", "[]"}, {"links", "[]"}, {"unseen_notes", b(g.unseen_notes)}});
}
std::string json(const Job& j) {
  return json_object({{"id", t(j.id)}, {"kind", t(j.kind)}, {"game", t(j.game)}, {"group", t(j.group)}, {"status", t(j.status)}, {"title", t(j.title)},
                      {"from", t(j.from)}, {"to", t(j.to)}, {"words", t(j.words)}, {"part", t(j.part)}, {"fraction", n(j.fraction)}, {"code", t(j.code)}, {"values", "{}"},
                      {"bytes_done", n(j.bytes_done)}, {"bytes_all", n(j.bytes_all)}, {"bytes_a_second", kNull}, {"seconds_left", kNull},
                      {"background", b(j.background)}, {"can_cancel", b(j.can_cancel)}, {"error", maybe(j.error, [](const Error& e) { return json(e); })}});
}
std::string json(const Finder& f) {
  return json_object({{"game", t(f.game)}, {"words", t(f.words)}, {"pick_words", t(f.pick_words)}, {"copies_words", t(f.copies_words)}, {"file_words", t(f.file_words)}, {"folder_words", t(f.folder_words)},
                      {"in_use", t(f.in_use)}, {"keeps_data", b(f.keeps_data)}, {"searching", b(f.searching)}, {"searched", b(f.searched)},
                      {"found", all(f.found, [](const Found& c) {
                         return json_object({{"id", t(c.id)}, {"name", t(c.name)}, {"words", t(c.words)}, {"version", t(c.version)}, {"folder", t(c.folder)},
                                             {"in_use", b(c.in_use)}, {"in_place", b(c.in_place)}, {"lacks", texts(c.lacks)}});
                       })},
                      {"refused", maybe(f.refused, [](const Error& e) { return json(e); })}, {"can_add", texts(f.can_add)}, {"can_download", b(f.can_download)}, {"takes_folder", b(f.takes_folder)}, {"can_search", b(f.can_search)}});
}
std::string json(const Controls& c) {
  return json_object({{"game", t(c.game)}, {"devices", all(c.devices, [](const Controls::Device& d) {
                         return json_object({{"id", t(d.id)}, {"name", t(d.name)}, {"status", t(d.status)}, {"words", t(d.words)}});
                       })},
                      {"setting_up", maybe(c.setting_up, [](const Controls::SettingUp& s) {
                         return json_object({{"device", t(s.device)}, {"words", t(s.words)}, {"step", n(s.step)}, {"steps", n(s.steps)}, {"can_skip", b(s.can_skip)},
                                             {"layout", b(s.layout)}, {"hold", n(s.hold)}, {"stop", t(s.stop)}});
                       })}});
}

// Every sentence with a code.
struct Sentence {
  const char *code, *words;
};
const Sentence kSentences[] = {
    {"background", "{name} is updating in the background."},
    {"busy", "Wait until the work under way has ended."},
    {"checking", "Checking for the newest version of {name}..."},
    {"held", "{name} updates when it closes."},
    {"linked", "This copy of {name} is linked: UNLINK lets go of it."},
    {"needs_files", "{name} needs its original game files first."},
    {"needs_games", "{name} isn't ready. Missing: {missing}."},
    {"nothing_open", "Open a game's files first."},
    {"no_answer", "{name} did not answer the launcher."},
    {"no_build", "There is no download of {name} for this computer yet."},
    {"no_link", "There is no such link."},
    {"no_release", "There is no newer version of {name}."},
    {"not_listed", "{name} is no longer in the games list."},
    {"not_installed", "{name} isn't installed."},
    {"not_now", "Answer the open question first."},
    {"offline", "{name} can't be downloaded now: the server can't be reached. Check your connection."},
    {"running", "{name} is running. Close it first."},
    {"not_saved", "That couldn't be saved."}, {"store_busy", "Another launcher is saving something. Try again in a moment."},
    {"store_full", "There is no room left for this page's own settings."},
    {"too_late", "That has ended already, or can't be stopped any more."},
    {"too_old", "This {name} is older than the launcher: update it to set up its game files."},
    {"with_launcher", "{name} came with this launcher and stays with it."},
};
}  // namespace

std::string sentence(const std::string& code, const Values& values) {
  for (const Sentence& s : kSentences) {
    if (code != s.code) continue;
    std::string out;
    for (const char* c = s.words; *c;) {
      bool put = false;
      for (const auto& [k, v] : values)
        if (const std::string place = "{" + k + "}"; !put && std::string(c).rfind(place, 0) == 0) out += v, c += place.size(), put = true;
      if (!put) out += *c++;
    }
    return out;
  }
  return {};
}

Error error(const std::string& code, Values values, std::vector<std::string> next) {
  Error e;
  e.code = code, e.words = sentence(code, values), e.values = std::move(values), e.next = std::move(next);
  return e;
}

std::vector<std::pair<std::string, std::string>> parts(const State& s) {
  const auto update = [&](const Game::Update& u) { return json_object({{"version", t(u.version)}, {"status", t(s.update_status)}, {"download_bytes", n(u.bytes)}}); };
  const auto some = [](int v) { return v ? n(v) : kNull; };
  const auto pages = [&](const State::Pages& p) {
    return json_object({{"number", some(p.number)}, {"waiting", some(p.waiting)}, {"offered", some(p.offered)}, {"coming", b(p.coming)},
                        {"passed", all(p.passed, [](const std::pair<int, std::string>& o) { return json_object({{"number", n(o.first)}, {"why", t(o.second)}}); })}});
  };
  const std::string launcher = json_object({
      {"name", t(s.name)}, {"title", t(s.title)}, {"version", t(s.version)}, {"system", t(s.system)}, {"online", b(s.online)}, {"checking", b(s.checking)},
      {"update", maybe(s.update, update)}, {"pages", maybe(s.pages, pages)}, {"data_folders", all(s.data_folders, [](const State::DataFolder& d) {
         return json_object({{"game", t(d.game)}, {"folder", t(d.folder)}, {"movable", b(d.movable)}, {"elsewhere", b(d.elsewhere)}});
       })},
      {"front", b(s.front)}, {"quiet", b(s.quiet)}});
  return {
      {"launcher", launcher}, {"input", maybe(s.input, [](const Input& i) {
         return json_object({{"using", t(i.using_)}, {"hints", json_object({{"press", t(i.press)}, {"back", t(i.back)}, {"more", t(i.more)}, {"extra", t(i.extra)},
                                                                         {"tab_left", t(i.tab_left)}, {"tab_right", t(i.tab_right)}})}});
       })},
      {"picking", b(s.picking)}, {"picking_what", s.picking_what.empty() ? kNull : t(s.picking_what)}, {"asking", b(s.asking)},
      {"games", all(s.games, [](const Game& g) { return json(g); })}, {"jobs", all(s.jobs, [](const Job& j) { return json(j); })},
      {"groups", all(s.groups, [](const Group& g) {
         return json_object({{"id", t(g.id)}, {"words", t(g.words)}, {"part", t(g.part)}, {"fraction", n(g.fraction)}, {"can_cancel", b(g.can_cancel)}});
       })},
      {"finder", maybe(s.finder, [](const Finder& f) { return json(f); })}, {"controls", maybe(s.controls, [](const Controls& c) { return json(c); })},
      {"settings", all(s.settings, [](const Setting& e) {
         return json_object({{"key", t(e.key)}, {"name", t(e.name)}, {"words", t(e.words)}, {"brief", t(e.brief)}, {"kind", t(std::string("switch"))},
                             {"value", b(e.value)}, {"default", b(e.usual)}, {"choices", "[]"}});
       })},
      {"banner", json_object({{"hidden", "false"}, {"items", all(s.banner, [](const BannerItem& i) {
         std::vector<std::pair<std::string, std::string>> art;
         for (const auto& [name, at] : i.art) art.push_back({name, t(at)});
         return json_object({{"id", t(i.id)}, {"title", t(i.title)}, {"words", t(i.words)}, {"art", json_object(art)}, {"game", kNull},
                             {"link", i.link ? t(std::string(kBannerLink)) : kNull}, {"look", "{}"}, {"hidden", "false"}});
       })}})},
      {"messages", all(s.messages, [](const Message& m) {
         return json_object({{"id", n(m.id)}, {"kind", t(m.kind)}, {"code", t(m.code)}, {"values", "{}"}, {"words", t(m.words)}, {"game", kNull}});
       })},
      {"store", s.store}};
}

std::string to_json(const State& s) { return json_object(parts(s)); }

std::string to_json(const Question& q) {
  return json_object({{"id", t(q.id)}, {"title", t(q.title)}, {"lines", texts(q.lines)}, {"folder", t(q.folder)},
                      {"choices", all(q.choices, [](const Question::Choice& c) {
                         return json_object({{"id", t(c.id)}, {"words", t(c.words)}, {"more", t(c.more)}, {"danger", b(c.danger)}});
                       })},
                      {"start_on", t(q.start_on)}, {"back", t(q.back)}});
}

std::string to_json(const Notes& notes) {
  return json_object({{"notes", all(notes.versions, [](const Notes::Version& v) {
                         return json_object({{"version", t(v.version)}, {"installed", b(v.installed)}, {"lines", all(v.lines, [](const auto& l) {
                                                return json_object({{"kind", t(l.first)}, {"text", t(l.second)}});
                                              })}});
                       })},
                      {"words", t(notes.words)}, {"credit", t(notes.credit)}});
}

}  // namespace sdlfe::state
