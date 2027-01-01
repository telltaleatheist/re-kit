#include "rekit/status.h"
#include "rekit/controls.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <map>

namespace rekit {
namespace {

std::string quoted(const std::string& s) {
  std::string o = "\"";
  for (const char ch : s) {
    const unsigned char c = static_cast<unsigned char>(ch);
    if (c == '"' || c == '\\') o += '\\', o += ch;
    else if (c == '\n') o += "\\n";
    else if (c == '\r') o += "\\r";
    else if (c == '\t') o += "\\t";
    else if (c < 0x20) {
      char b[8];
      std::snprintf(b, sizeof b, "\\u%04x", c);
      o += b;
    } else {
      o += ch;  // UTF-8 as it is
    }
  }
  return o + "\"";
}
std::string list(const std::vector<std::string>& v) {
  std::string o = "[";
  for (size_t i = 0; i < v.size(); ++i) o += (i ? ", " : "") + quoted(v[i]);
  return o + "]";
}

// A small reader for the JSON status_json writes, and any equal JSON: objects,
// arrays, strings, numbers, true/false/null. Values are kept as text (a
// string's unescaped, anything else's as written); arrays of strings as lists,
// any other element under its index ("entries[2].id").
struct Reader {
  explicit Reader(const std::string& text) : s(text) {}
  const std::string& s;
  size_t i = 0;
  std::string error;
  std::map<std::string, std::string> scalars;             // "files.state" -> "ready"
  std::map<std::string, std::vector<std::string>> lists;  // "needs" -> [...]

  void ws() {
    while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
  }
  bool fail(const char* why) {
    if (error.empty()) error = std::string(why) + " at " + std::to_string(i);
    return false;
  }
  bool hex4(unsigned* out) {
    if (i + 4 > s.size()) return false;
    *out = 0;
    for (int k = 0; k < 4; ++k) {
      const char c = s[i++];
      *out = *out * 16 + (std::isdigit(static_cast<unsigned char>(c)) ? c - '0' : (std::tolower(c) - 'a' + 10));
      if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
    }
    return true;
  }
  void utf8(unsigned cp, std::string* o) {
    if (cp < 0x80) *o += static_cast<char>(cp);
    else if (cp < 0x800) *o += static_cast<char>(0xc0 | cp >> 6), *o += static_cast<char>(0x80 | (cp & 0x3f));
    else if (cp < 0x10000)
      *o += static_cast<char>(0xe0 | cp >> 12), *o += static_cast<char>(0x80 | (cp >> 6 & 0x3f)),
          *o += static_cast<char>(0x80 | (cp & 0x3f));
    else
      *o += static_cast<char>(0xf0 | cp >> 18), *o += static_cast<char>(0x80 | (cp >> 12 & 0x3f)),
          *o += static_cast<char>(0x80 | (cp >> 6 & 0x3f)), *o += static_cast<char>(0x80 | (cp & 0x3f));
  }
  bool str(std::string* o) {
    if (i >= s.size() || s[i] != '"') return fail("a string expected");
    ++i;
    while (i < s.size() && s[i] != '"') {
      char c = s[i++];
      if (c != '\\') {
        *o += c;
        continue;
      }
      if (i >= s.size()) return fail("a broken escape");
      c = s[i++];
      switch (c) {
        case 'n': *o += '\n'; break;
        case 'r': *o += '\r'; break;
        case 't': *o += '\t'; break;
        case 'b': *o += '\b'; break;
        case 'f': *o += '\f'; break;
        case 'u': {
          unsigned cp;
          if (!hex4(&cp)) return fail("a broken \\u");
          if (cp >= 0xd800 && cp < 0xdc00 && i + 6 <= s.size() && s[i] == '\\' && s[i + 1] == 'u') {
            i += 2;
            unsigned lo;
            if (!hex4(&lo)) return fail("a broken \\u");
            cp = 0x10000 + ((cp - 0xd800) << 10) + (lo - 0xdc00);
          }
          utf8(cp, o);
          break;
        }
        default: *o += c;
      }
    }
    if (i >= s.size()) return fail("an unended string");
    ++i;
    return true;
  }
  bool value(const std::string& path, int depth) {
    if (depth > 16) return fail("too deep");
    ws();
    if (i >= s.size()) return fail("a value expected");
    if (s[i] == '{') {
      ++i;
      ws();
      if (i < s.size() && s[i] == '}') return ++i, true;
      for (;;) {
        ws();
        std::string key;
        if (!str(&key)) return false;
        ws();
        if (i >= s.size() || s[i] != ':') return fail("':' expected");
        ++i;
        if (!value(path.empty() ? key : path + "." + key, depth + 1)) return false;
        ws();
        if (i < s.size() && s[i] == ',') { ++i; continue; }
        if (i < s.size() && s[i] == '}') return ++i, true;
        return fail("',' or '}' expected");
      }
    }
    if (s[i] == '[') {
      ++i;
      std::vector<std::string>& l = lists[path];
      ws();
      if (i < s.size() && s[i] == ']') return ++i, true;
      for (size_t n = 0;; ++n) {
        ws();
        if (i < s.size() && s[i] == '"') {
          std::string v;
          if (!str(&v)) return false;
          l.push_back(v);
        } else if (!value(path + "[" + std::to_string(n) + "]", depth + 1)) {  // an object's: "entries[0].id"
          return false;
        }
        ws();
        if (i < s.size() && s[i] == ',') { ++i; continue; }
        if (i < s.size() && s[i] == ']') return ++i, true;
        return fail("',' or ']' expected");
      }
    }
    if (s[i] == '"') {
      std::string v;
      if (!str(&v)) return false;
      scalars[path] = v;
      return true;
    }
    const size_t from = i;
    while (i < s.size() && (std::isalnum(static_cast<unsigned char>(s[i])) || s[i] == '-' || s[i] == '+' || s[i] == '.')) ++i;
    if (i == from) return fail("a value expected");
    scalars[path] = s.substr(from, i - from);
    return true;
  }
};

}  // namespace

std::string state_name(Status::State s) {
  return s == Status::kReady ? "ready" : s == Status::kIncomplete ? "incomplete" : "missing";
}

std::string status_json(const Status& s) {
  std::string o = "{\"kit\": " + std::to_string(kStatusVersion) + ", \"game\": " + quoted(s.game) +
                  ", \"version\": " + quoted(s.version) + ", \"files\": {\"state\": " + quoted(state_name(s.state));
  if (!s.where.empty()) o += ", \"where\": " + quoted(s.where);
  if (s.in_place) o += ", \"in_place\": true";
  if (!s.data.empty()) o += ", \"data\": " + quoted(s.data);
  if (!s.missing.empty()) o += ", \"missing\": " + list(s.missing);
  if (!s.lacks.empty()) o += ", \"lacks\": " + list(s.lacks);
  o += "}, \"first_run\": {\"pending\": " + list(s.pending) + "}, \"needs\": " + list(s.needs);
  if (!s.note.empty()) o += ", \"note\": " + quoted(s.note);
  if (s.setup) o += ", \"setup\": " + std::to_string(s.setup);
  if (!s.notes.empty()) o += ", \"notes\": " + list(s.notes);
  if (!s.user.empty()) o += ", \"user\": " + quoted(s.user);
  if (s.play) o += ", \"play\": " + std::to_string(s.play);
  if (s.notes_once > 0 && !s.notes.empty()) o += ", \"notes_once\": " + std::to_string(std::min<size_t>(static_cast<size_t>(s.notes_once), s.notes.size()));
  if (s.update) o += ", \"update\": " + std::to_string(s.update);
  if (!s.update_failed.empty()) o += ", \"update_failed\": " + quoted(s.update_failed);
  if (s.uninstall) o += ", \"uninstall\": " + std::to_string(s.uninstall);
  if (s.controls) o += ", \"controls\": " + std::to_string(s.controls);
  if (s.configure) o += ", \"configure\": " + std::to_string(s.configure);
  return o + "}";
}

std::string setup_message_json(const SetupMessage& m) {
  std::string o = std::string("{\"done\": ") + (m.done ? "true" : "false");
  if (!m.done && !m.copy.empty()) {  // a --copies row
    o += ", \"copy\": " + quoted(m.copy);
    if (!m.copy_data.empty()) o += ", \"data\": " + quoted(m.copy_data);
    if (m.copy_in_use) o += ", \"in_use\": true";
    return o + ", \"missing\": " + list(m.copy_missing) + "}";
  }
  if (!m.done) {
    char f[32];
    std::snprintf(f, sizeof f, "%d", static_cast<int>(m.fraction * 1000000.0));  // whole millionths: no locale's comma
    return o + ", \"at\": " + f + ", \"stage\": " + quoted(m.stage) + ", \"message\": " + quoted(m.message) + "}";
  }
  o += std::string(", \"ok\": ") + (m.ok ? "true" : "false");
  if (m.cancelled) o += ", \"cancelled\": true";
  if (m.in_place) o += ", \"in_place\": true";
  for (const auto& [key, v] : {std::pair<const char*, const std::string*>{"path", &m.path}, {"words", &m.words}, {"into", &m.into},
                               {"where", &m.where}, {"summary", &m.summary}, {"title", &m.title}, {"pick_words", &m.pick_words},
                               {"find_sub", &m.find_sub}, {"find_words", &m.find_words}})
    if (!v->empty()) o += std::string(", \"") + key + "\": " + quoted(*v);
  if (!m.folders) o += ", \"folders\": false";
  if (!m.warnings.empty()) o += ", \"warnings\": " + list(m.warnings);
  return o + "}";
}

std::string summary_alone(const SetupMessage& m) {
  std::string tail;
  for (const std::string& w : m.warnings) tail += " " + w;
  const std::string& s = m.summary;
  return s.size() >= tail.size() && s.compare(s.size() - tail.size(), tail.size(), tail) == 0 ? s.substr(0, s.size() - tail.size()) : s;
}

bool parse_setup_message(const std::string& json, SetupMessage* out) {
  Reader r(json);
  r.ws();
  if (r.i >= json.size() || json[r.i] != '{' || !r.value("", 0)) return false;
  r.ws();
  if (r.i != json.size() || !r.scalars.count("done")) return false;
  SetupMessage m;
  m.done = r.scalars["done"] == "true", m.ok = r.scalars["ok"] == "true", m.cancelled = r.scalars["cancelled"] == "true";
  m.in_place = r.scalars["in_place"] == "true", m.folders = r.scalars["folders"] != "false";
  m.fraction = std::atoi(r.scalars["at"].c_str()) / 1000000.0;
  m.stage = r.scalars["stage"], m.message = r.scalars["message"], m.path = r.scalars["path"], m.words = r.scalars["words"];
  m.into = r.scalars["into"], m.where = r.scalars["where"], m.summary = r.scalars["summary"], m.title = r.scalars["title"];
  m.pick_words = r.scalars["pick_words"], m.find_sub = r.scalars["find_sub"], m.find_words = r.scalars["find_words"];
  m.copy = r.scalars["copy"], m.copy_data = r.scalars["data"], m.copy_in_use = r.scalars["in_use"] == "true";
  m.copy_missing = r.lists["missing"], m.warnings = r.lists["warnings"];
  *out = m;
  return true;
}

std::string update_message_json(const UpdateMessage& m) {
  std::string o = std::string("{\"done\": ") + (m.done ? "true" : "false");
  if (!m.done) {
    char f[48];  // "0.420000": written by hand, so no locale's comma
    const long long millionths = static_cast<long long>(std::min(1.0, std::max(0.0, m.fraction)) * 1000000.0 + 0.5);
    std::snprintf(f, sizeof f, "%lld.%06lld", millionths / 1000000, millionths % 1000000);
    o += ", \"step\": " + quoted(m.step) + ", \"fraction\": " + f;
    if (m.got) o += ", \"got\": " + std::to_string(m.got);
    if (!m.words.empty()) o += ", \"words\": " + quoted(m.words);
    return o + "}";
  }
  o += std::string(", \"ok\": ") + (m.ok ? "true" : "false");
  if (m.cancelled) o += ", \"cancelled\": true";
  for (const auto& [key, v] : {std::pair<const char*, const std::string*>{"version", &m.version}, {"pending", &m.pending}, {"why", &m.why}, {"helper", &m.helper}})
    if (!v->empty()) o += std::string(", \"") + key + "\": " + quoted(*v);
  return o + "}";
}

bool parse_update_message(const std::string& json, UpdateMessage* out) {
  Reader r(json);
  r.ws();
  if (r.i >= json.size() || json[r.i] != '{' || !r.value("", 0)) return false;
  r.ws();
  if (r.i != json.size() || !r.scalars.count("done")) return false;
  UpdateMessage m;
  m.done = r.scalars["done"] == "true", m.ok = r.scalars["ok"] == "true", m.cancelled = r.scalars["cancelled"] == "true";
  m.step = r.scalars["step"], m.words = r.scalars["words"], m.version = r.scalars["version"], m.pending = r.scalars["pending"];
  m.why = r.scalars["why"], m.helper = r.scalars["helper"];
  const std::string f = r.scalars["fraction"];  // "0.42": read by hand, as written
  const size_t dot = f.find('.');
  double frac = std::atoi(f.substr(0, dot).c_str());
  if (dot != std::string::npos) {
    double scale = 0.1;
    for (size_t i = dot + 1; i < f.size() && i < dot + 10 && f[i] >= '0' && f[i] <= '9'; ++i, scale /= 10) frac += (f[i] - '0') * scale;
  }
  m.fraction = std::min(1.0, std::max(0.0, frac));
  m.got = std::strtoull(r.scalars["got"].c_str(), nullptr, 10);
  *out = m;
  return true;
}

bool parse_status(const std::string& json, Status* out, std::string* error) {
  Reader r(json);
  auto bad = [&](const std::string& why) {
    if (error) *error = why;
    return false;
  };
  r.ws();
  if (r.i >= json.size() || json[r.i] != '{') return bad("not a JSON object");
  if (!r.value("", 0)) return bad(r.error);
  r.ws();
  if (r.i != json.size()) return bad("more after the object");
  auto get = [&](const char* k) {
    const auto it = r.scalars.find(k);
    return it == r.scalars.end() ? std::string() : it->second;
  };
  const std::string kit = get("kit");
  if (kit.empty()) return bad("no \"kit\"");
  if (std::atoi(kit.c_str()) > kStatusVersion) return bad("a newer kit (" + kit + ")");
  Status s;
  s.game = get("game"), s.version = get("version"), s.where = get("files.where"), s.data = get("files.data");
  s.in_place = get("files.in_place") == "true";
  s.note = get("note"), s.setup = std::atoi(get("setup").c_str());
  s.user = get("user"), s.play = std::atoi(get("play").c_str()), s.notes = r.lists["notes"];
  const std::string st = get("files.state");
  s.state = st == "ready" ? Status::kReady : st == "incomplete" ? Status::kIncomplete : Status::kMissing;
  s.missing = r.lists["files.missing"], s.pending = r.lists["first_run.pending"], s.needs = r.lists["needs"];
  s.lacks = r.lists["files.lacks"];
  // Within the notes there are: a game's larger number, or a negative one, read as the notes it has, or none.
  s.notes_once = std::max(0, std::min(std::atoi(get("notes_once").c_str()), static_cast<int>(s.notes.size())));
  s.update = std::max(0, std::atoi(get("update").c_str())), s.update_failed = get("update_failed");
  s.uninstall = std::max(0, std::atoi(get("uninstall").c_str()));
  s.controls = std::max(0, std::atoi(get("controls").c_str()));
  s.configure = std::max(0, std::atoi(get("configure").c_str()));
  *out = s;
  return true;
}

std::string controls_json(const Controls& c, const std::string& file_path) {
  std::string o = "{\"kit\": " + std::to_string(kStatusVersion) + ", \"controls\": {\"file\": " + quoted(file_path) +
                  ", \"keyboard_first\": " + (c.keyboard_first ? "true" : "false") + ", \"hotkey_default\": " +
                  list(c.hotkey_default) + ", \"entries\": [";
  for (size_t k = 0; k < c.entries.size(); ++k) {
    const ControlEntry& e = c.entries[k];
    o += std::string(k ? ", " : "") + "{\"id\": " + quoted(e.id) + ", \"label\": " + quoted(e.label) +
         ", \"kind\": " + (e.kind == ControlEntry::kStick ? "\"stick\"" : "\"button\"") +
         ", \"skippable\": " + (e.skippable ? "true" : "false") + ", \"on_pad\": " + (e.on_pad ? "true" : "false");
    if (e.combo) o += ", \"combo\": true";
    if (e.kind == ControlEntry::kStick) o += ", \"keys\": " + list({e.keys.begin(), e.keys.end()});
    o += "}";
  }
  return o + "]}}";
}

bool parse_controls(const std::string& json, Controls* out, std::string* file_path, std::string* error) {
  Reader r(json);
  auto bad = [&](const std::string& why) {
    if (error) *error = why;
    return false;
  };
  r.ws();
  if (r.i >= json.size() || json[r.i] != '{') return bad("not a JSON object");
  if (!r.value("", 0)) return bad(r.error);
  r.ws();
  if (r.i != json.size()) return bad("more after the object");
  const std::string kit = r.scalars["kit"];
  if (kit.empty()) return bad("no \"kit\"");
  if (std::atoi(kit.c_str()) > kStatusVersion) return bad("a newer kit (" + kit + ")");
  if (!r.scalars.count("controls.file")) return bad("no \"controls\"");
  Controls c;
  c.keyboard_first = r.scalars["controls.keyboard_first"] != "false";
  c.hotkey_default = r.lists["controls.hotkey_default"];
  for (size_t k = 0;; ++k) {
    const std::string at = "controls.entries[" + std::to_string(k) + "].";
    if (!r.scalars.count(at + "id")) break;
    ControlEntry e;
    e.id = r.scalars[at + "id"], e.label = r.scalars[at + "label"];
    if (e.id.empty()) return bad("an entry without an id");
    e.kind = r.scalars[at + "kind"] == "stick" ? ControlEntry::kStick : ControlEntry::kButton;
    e.skippable = r.scalars[at + "skippable"] == "true";
    e.on_pad = r.scalars[at + "on_pad"] != "false";
    e.combo = r.scalars[at + "combo"] == "true";
    if (e.kind == ControlEntry::kStick) {
      const std::vector<std::string>& keys = r.lists[at + "keys"];
      if (keys.size() != 4) return bad("the stick " + e.id + " without its four keys");
      std::copy(keys.begin(), keys.end(), e.keys.begin());
    }
    c.entries.push_back(e);
  }
  if (c.entries.empty()) return bad("no entries");
  *out = c;
  if (file_path) *file_path = r.scalars["controls.file"];
  return true;
}

}  // namespace rekit
