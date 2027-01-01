// Controller and keyboard setup (rekit/controls.h; BT-163). The capture's rules (hold to skip, an input taken twice
// refused except the hotkey, the hotkey asked last) follow EmulationStation's GuiInputConfig.cpp (RetroPie's fork,
// MIT, Copyright (c) 2014 Alec Lofquist; third_party/emulationstation/LICENSE); the code is the kit's own.
#include "rekit/controls.h"

#include <cstdio>
#include <filesystem>

#include "rekit/status.h"

#include <algorithm>
#include <cctype>

namespace rekit {
namespace {

std::string trim(const std::string& s) {
  size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
  return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
// The text before a # that is outside quotes.
std::string uncomment(const std::string& s) {
  bool q = false;
  char quote = 0;
  for (size_t i = 0; i < s.size(); ++i) {
    const char c = s[i];
    if (q) {
      if (c == '\\' && quote == '"') ++i;
      else if (c == quote) q = false;
    } else if (c == '"' || c == '\'') {
      q = true, quote = c;
    } else if (c == '#') {
      return s.substr(0, i);
    }
  }
  return s;
}
// Brackets still open in a value (outside quotes): a list carried over to the next lines.
int open_brackets(const std::string& s) {
  int n = 0;
  bool q = false;
  char quote = 0;
  for (size_t i = 0; i < s.size(); ++i) {
    const char c = s[i];
    if (q) {
      if (c == '\\' && quote == '"') ++i;
      else if (c == quote) q = false;
    } else if (c == '"' || c == '\'') {
      q = true, quote = c;
    } else if (c == '[') {
      ++n;
    } else if (c == ']') {
      --n;
    }
  }
  return n;
}
std::string unquote_key(std::string k) {
  k = trim(k);
  if (k.size() >= 2 && (k[0] == '"' || k[0] == '\'') && k.back() == k[0]) return k.substr(1, k.size() - 2);
  return k;
}
// A table's name with its parts trimmed and unquoted: [ gamepad_device . "03ab" ] is gamepad_device.03ab.
std::string table_name(const std::string& inside) {
  std::string out, part;
  bool q = false;
  char quote = 0;
  auto flush = [&] {
    if (!out.empty()) out += '.';
    out += unquote_key(part);
    part.clear();
  };
  for (const char c : inside) {
    if (q) {
      part += c;
      if (c == quote) q = false;
    } else if (c == '"' || c == '\'') {
      part += c, q = true, quote = c;
    } else if (c == '.') {
      flush();
    } else {
      part += c;
    }
  }
  flush();
  return out;
}

struct Line {
  std::string table;  // the table it is in ("" before any)
  std::string key;    // "" for a header, a blank or a comment
  std::string value;  // as written, comments dropped, a list's lines joined
  size_t first = 0, last = 0;
  bool header = false;
};
std::vector<std::string> split_lines(const std::string& text) {
  std::vector<std::string> out;
  size_t a = 0;
  while (a <= text.size()) {
    size_t b = text.find('\n', a);
    if (b == std::string::npos) {
      if (a < text.size()) out.push_back(text.substr(a));
      break;
    }
    out.push_back(text.substr(a, b - a));
    a = b + 1;
  }
  return out;
}
std::vector<Line> scan(const std::vector<std::string>& lines) {
  std::vector<Line> out;
  std::string table;
  for (size_t i = 0; i < lines.size(); ++i) {
    const std::string s = trim(uncomment(lines[i]));
    Line l;
    l.first = l.last = i;
    if (s.size() >= 2 && s[0] == '[' && s[1] != '[' && s.back() == ']') {
      table = table_name(s.substr(1, s.size() - 2));
      l.header = true, l.table = table;
      out.push_back(l);
      continue;
    }
    l.table = table;
    const size_t eq = s.find('=');
    if (!s.empty() && eq != std::string::npos) {
      l.key = unquote_key(s.substr(0, eq));
      std::string v = trim(s.substr(eq + 1));
      while (open_brackets(v) > 0 && i + 1 < lines.size()) v += " " + trim(uncomment(lines[++i]));
      l.value = v, l.last = i;
    }
    out.push_back(l);
  }
  return out;
}
bool bare_key(const std::string& k) {
  if (k.empty()) return false;
  for (const char c : k)
    if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '-') return false;
  return true;
}
std::string key_text(const std::string& k) { return bare_key(k) ? k : toml_quote(k); }
std::string table_text(const std::string& t) {
  std::string out, part;
  for (size_t a = 0; a <= t.size();) {
    size_t b = t.find('.', a);
    if (b == std::string::npos) b = t.size();
    if (!out.empty()) out += '.';
    out += key_text(t.substr(a, b - a));
    a = b + 1;
  }
  return out;
}
// A TOML string's contents (basic or literal); false when `v` is not one string.
bool string_value(const std::string& v, std::string* out) {
  if (v.size() < 2) return false;
  if (v[0] == '\'' && v.back() == '\'') return *out = v.substr(1, v.size() - 2), true;
  if (v[0] != '"' || v.back() != '"') return false;
  std::string s;
  for (size_t i = 1; i + 1 < v.size(); ++i) {
    char c = v[i];
    if (c == '\\' && i + 2 < v.size()) {
      c = v[++i];
      if (c == 'n') c = '\n';
      else if (c == 't') c = '\t';
    }
    s += c;
  }
  return *out = s, true;
}

}  // namespace

std::string toml_quote(const std::string& s) {
  std::string out = "\"";
  for (const char c : s) {
    if (c == '"' || c == '\\') out += '\\';
    out += c;
  }
  return out + "\"";
}
std::string toml_list(const std::vector<std::string>& v) {
  std::string out = "[";
  for (size_t i = 0; i < v.size(); ++i) out += (i ? ", " : "") + toml_quote(v[i]);
  return out + "]";
}

bool Toml::raw(const std::string& table, const std::string& key, std::string* value) const {
  for (const Line& l : scan(split_lines(text)))
    if (!l.header && l.table == table && l.key == key) return *value = l.value, true;
  return false;
}
bool Toml::strings(const std::string& table, const std::string& key, std::vector<std::string>* out) const {
  std::string v, one;
  if (!raw(table, key, &v)) return false;
  if (string_value(v, &one)) return *out = {one}, true;
  if (v.size() < 2 || v[0] != '[' || v.back() != ']') return false;
  std::vector<std::string> items;
  std::string inner = v.substr(1, v.size() - 2), part;
  bool q = false;
  char quote = 0;
  auto flush = [&]() -> bool {
    const std::string p = trim(part);
    part.clear();
    if (p.empty()) return true;  // a trailing comma, or []
    std::string s;
    if (!string_value(p, &s)) return false;
    items.push_back(s);
    return true;
  };
  for (size_t i = 0; i < inner.size(); ++i) {
    const char c = inner[i];
    if (q) {
      part += c;
      if (c == '\\' && quote == '"' && i + 1 < inner.size()) part += inner[++i];
      else if (c == quote) q = false;
    } else if (c == '"' || c == '\'') {
      part += c, q = true, quote = c;
    } else if (c == ',') {
      if (!flush()) return false;
    } else {
      part += c;
    }
  }
  if (!flush()) return false;
  *out = items;
  return true;
}
bool Toml::has_table(const std::string& table) const {
  for (const Line& l : scan(split_lines(text)))
    if (l.header && l.table == table) return true;
  return false;
}
std::vector<std::string> Toml::subtables(const std::string& prefix) const {
  std::vector<std::string> out;
  const std::string p = prefix + ".";
  for (const Line& l : scan(split_lines(text)))
    if (l.header && l.table.compare(0, p.size(), p) == 0 &&
        std::find(out.begin(), out.end(), l.table.substr(p.size())) == out.end())
      out.push_back(l.table.substr(p.size()));
  return out;
}
void Toml::set(const std::string& table, const std::string& key, const std::string& value) {
  std::vector<std::string> lines = split_lines(text);
  const bool ends_nl = !text.empty() && text.back() == '\n';
  const std::vector<Line> ls = scan(lines);
  const std::string line = key_text(key) + " = " + value;
  long header = -1, after = -1;  // the table's header, the last key line in it
  for (const Line& l : ls) {
    if (l.table != table) continue;
    if (l.header) {
      if (header < 0) header = static_cast<long>(l.first), after = header;
      continue;
    }
    if (l.key == key) {  // in place: a list over several lines becomes one
      lines[l.first] = line;
      lines.erase(lines.begin() + static_cast<long>(l.first) + 1, lines.begin() + static_cast<long>(l.last) + 1);
      goto done;
    }
    if (header >= 0 && !l.key.empty()) after = static_cast<long>(l.last);
  }
  if (header >= 0) {
    lines.insert(lines.begin() + after + 1, line);
  } else {
    if (!lines.empty() && !trim(lines.back()).empty()) lines.push_back("");
    lines.push_back("[" + table_text(table) + "]");
    lines.push_back(line);
  }
done:
  std::string out;
  for (size_t i = 0; i < lines.size(); ++i) out += (i ? "\n" : "") + lines[i];
  if (ends_nl || text.empty() || header < 0) out += "\n";
  text = out;
}

bool controls_strings(const Toml& f, Input::Device device, const std::string& guid, const std::string& key,
                      std::vector<std::string>* out) {
  if (device == Input::kKeyboard) return f.strings(kKeyboardTable, key, out);
  if (!guid.empty() && f.strings(std::string(kDeviceTable) + "." + guid, key, out)) return true;
  return f.strings(kPadTable, key, out);
}

std::vector<std::string> controls_hotkey(const Toml& f, const std::string& guid, const std::vector<std::string>& defaults,
                                         const std::function<bool(const std::string&)>& has, bool home_taken) {
  std::vector<std::string> v;
  if (controls_strings(f, Input::kPad, guid, kHotkeyId, &v)) return v;
  for (const std::string& d : defaults) {
    if (has && !has(d)) continue;
    v.push_back(d);
    if (!home_taken || d != "guide") break;
  }
  return v;
}

bool is_pad_button(const std::string& name) {
  static const char* const kNames[] = {"south", "east", "west", "north", "back", "guide", "start", "leftstick", "rightstick",
                                       "leftshoulder", "rightshoulder", "dpup", "dpdown", "dpleft", "dpright", "misc1", "paddle1",
                                       "paddle2", "paddle3", "paddle4", "touchpad", "lefttrigger", "righttrigger"};
  return std::any_of(std::begin(kNames), std::end(kNames), [&](const char* n) { return name == n; });
}
bool read_pad_input(const std::string& s, PadInput* out) {
  PadInput in;
  const size_t at = s.find(kComboJoin);
  if (at != std::string::npos) in.held = s.substr(0, at);
  in.pressed = at == std::string::npos ? s : s.substr(at + 1);
  if (!is_pad_button(in.pressed) || (at != std::string::npos && (!is_pad_button(in.held) || in.held == in.pressed))) return false;
  *out = in;
  return true;
}
std::string pad_input(const PadInput& in) { return in.held.empty() ? in.pressed : in.held + kComboJoin + in.pressed; }

std::vector<CaptureStep> capture_steps(const Controls& c, Input::Device device) {
  static const char* const kDir[4] = {" UP", " DOWN", " LEFT", " RIGHT"};
  std::vector<CaptureStep> out;
  const bool pad = device != Input::kKeyboard;
  for (const ControlEntry& e : c.entries) {
    if (pad && !e.on_pad) continue;
    if (e.kind == ControlEntry::kStick && !pad) {
      for (int d = 0; d < 4; ++d)
        if (!e.keys[static_cast<size_t>(d)].empty())
          out.push_back({e.keys[static_cast<size_t>(d)], e.label + kDir[d], e.skippable, false});
      continue;
    }
    out.push_back({e.id, e.label, e.skippable, e.kind == ControlEntry::kStick,
                   e.combo && device == Input::kPad && e.kind == ControlEntry::kButton});
  }
  if (pad) out.push_back({kHotkeyId, "HOTKEY", true, false});
  return out;
}

Capture::Capture(std::vector<CaptureStep> steps, Input::Device device) : steps_(std::move(steps)), device_(device) {}

std::string Capture::press(const Input& in, uint64_t now) {
  if (done() || in.device != device_) return "";
  if (holding_) {
    if (in == held_) held_down_ = true;
    else if (in == second_) second_down_ = true;
    else if (second_.name.empty() && !skipped_held_ && steps_[at_].combo && is_pad_button(held_.name) && is_pad_button(in.name))
      second_ = in, second_down_ = true;
    return "";
  }
  holding_ = held_down_ = true, skipped_held_ = false, held_ = in, held_from_ = now, second_ = Input{}, second_down_ = false;
  return "";
}
std::string Capture::tick(uint64_t now) {
  if (done() || !holding_ || skipped_held_ || !second_.name.empty() || !steps_[at_].skippable || now - held_from_ < kHoldToSkipMs) return "";
  const CaptureStep& s = steps_[at_];
  if (s.id == kHotkeyId) hotkey_skipped_ = true;
  taken_.erase(s.id);
  skipped_held_ = true, ++at_;
  return "SKIPPED";
}
std::string Capture::release(const Input& in, uint64_t now) {
  if (holding_ && !second_.name.empty()) {  // a combination: taken once both are up
    if (in == held_) held_down_ = false;
    else if (in == second_) second_down_ = false;
    if (held_down_ || second_down_) return "";
    holding_ = false;
    return take({device_, pad_input({held_.name, second_.name})});
  }
  if (!holding_ || !(in == held_)) return "";
  const std::string skip = tick(now);  // a release seen after the hold's time, with no tick between
  holding_ = false;
  if (skipped_held_) return skipped_held_ = false, skip;
  return take(in);
}
std::string Capture::take(const Input& in) {
  if (done()) return "";
  const CaptureStep& s = steps_[at_];
  const bool moved = device_ == Input::kPad && (in.name == "left" || in.name == "right");
  if (s.stick != moved) return s.stick ? "MOVE A STICK" : "";
  for (size_t i = 0; i < at_; ++i) {  // EmulationStation: an input is one action's (the hotkey may share one)
    const auto t = taken_.find(steps_[i].id);
    if (t != taken_.end() && t->second == in.name && s.id != kHotkeyId && steps_[i].id != kHotkeyId)
      return "ALREADY TAKEN BY " + steps_[i].label;
    PadInput two;  // the same two the other way round; and the kit's own, the hotkey with North or Start
    if (t == taken_.end() || steps_[i].id == kHotkeyId || !read_pad_input(t->second, &two) || two.held.empty()) continue;
    if (in.name == pad_input({two.pressed, two.held}) || (s.id == kHotkeyId && in.name == two.held && (two.pressed == "north" || two.pressed == "start")))
      return "ALREADY TAKEN BY " + steps_[i].label;
  }
  taken_[s.id] = in.name;
  if (s.id == kHotkeyId) hotkey_skipped_ = false;
  ++at_;
  return "";
}
double Capture::hold(uint64_t now) const {
  if (done() || !holding_ || skipped_held_ || !second_.name.empty() || !steps_[at_].skippable) return 0;
  return std::min(1.0, static_cast<double>(now - held_from_) / kHoldToSkipMs);
}

void save_capture(Toml* f, const Capture& c, Input::Device device, const std::string& guid, const std::string& name) {
  const std::string dev = std::string(kDeviceTable) + "." + guid;
  const bool pad = device != Input::kKeyboard;
  if (pad && !guid.empty()) f->set(dev, "name", toml_quote(name));
  for (const CaptureStep& s : c.steps()) {
    const auto t = c.taken().find(s.id);
    std::string value;
    if (t != c.taken().end()) value = s.stick ? toml_quote(t->second) : toml_list({t->second});
    else if (s.id == kHotkeyId && c.hotkey_skipped()) value = "[]";
    else continue;  // skipped: the game's default (or what the file had) stays
    if (!pad) {
      f->set(kKeyboardTable, s.id, value);
      continue;
    }
    f->set(kPadTable, s.id, value);
    if (!guid.empty()) f->set(dev, s.id, value);
  }
}

std::vector<Hotkey::Out> Hotkey::button(const std::string& name, bool down, uint64_t now) {
  (void)now;
  std::vector<Out> out;
  auto pass = [&](const std::string& b, bool d) { out.push_back({kDeliver, b, d}); };
  switch (state_) {
    case kIdle:
      if (down && is_hotkey(name)) state_ = kHeld, down_ = name;
      else pass(name, down);
      break;
    case kHeld:
      if (!down && name == down_) {  // a lone tap: the game's, press and release, now
        pass(down_, true), pass(down_, false), state_ = kIdle;
      } else if (down && name == "north") {
        out.push_back({kMenu, "", false});
        eat_ = {name, down_}, state_ = kSwallow;
      } else if (down && name == "start" && quit_) {
        state_ = kStartHeld, start_from_ = now;
      } else if (down) {
        pass(down_, true), pass(name, true), state_ = kPassing;
      } else {
        pass(name, false);  // a button that was down before the hotkey
      }
      break;
    case kStartHeld:
      if (!down && name == "start") {  // too short to quit: the game's Select+Start
        pass(down_, true), pass("start", true), pass("start", false), state_ = kPassing;
      } else if (!down && name == down_) {
        pass(down_, true), pass("start", true), pass(down_, false), state_ = kIdle;
      } else if (down) {
        pass(down_, true), pass("start", true), pass(name, true), state_ = kPassing;
      } else {
        pass(name, false);
      }
      break;
    case kSwallow: {
      const auto e = std::find(eat_.begin(), eat_.end(), name);
      if (!down && e != eat_.end()) {
        eat_.erase(e);
        if (eat_.empty()) state_ = kIdle;
      } else {
        pass(name, down);
      }
      break;
    }
    case kPassing:
      pass(name, down);
      if (!down && name == down_) state_ = kIdle;
      break;
  }
  return out;
}
std::vector<Hotkey::Out> Hotkey::tick(uint64_t now) {
  if (state_ != kStartHeld || now - start_from_ < kQuitHoldMs) return {};
  eat_ = {"start", down_}, state_ = kSwallow;
  return {{kQuit, "", false}};
}
bool Hotkey::is_hotkey(const std::string& b) const {
  return std::find(hotkey_.begin(), hotkey_.end(), b) != hotkey_.end();
}

const std::vector<GenericStep>& generic_steps() {
  // EmulationStation's order (GuiInputConfig's list), its Hotkey left to the game's own pass.
  static const std::vector<GenericStep> steps = {
      {"dpup", "D-PAD UP", false},          {"dpdown", "D-PAD DOWN", false},
      {"dpleft", "D-PAD LEFT", false},      {"dpright", "D-PAD RIGHT", false},
      {"start", "START", false},            {"back", "SELECT", true},
      {"a", "BOTTOM FACE BUTTON", false},   {"b", "RIGHT FACE BUTTON", false},
      {"x", "LEFT FACE BUTTON", true},      {"y", "TOP FACE BUTTON", true},
      {"leftshoulder", "LEFT SHOULDER", true},  {"rightshoulder", "RIGHT SHOULDER", true},
      {"lefttrigger", "LEFT TRIGGER", true},    {"righttrigger", "RIGHT TRIGGER", true},
      {"leftstick", "LEFT STICK PRESS", true},  {"rightstick", "RIGHT STICK PRESS", true},
      {"leftx-", "LEFT STICK LEFT", true},      {"lefty-", "LEFT STICK UP", true},
      {"rightx-", "RIGHT STICK LEFT", true},    {"righty-", "RIGHT STICK UP", true},
      {"guide", "HOME", true},
  };
  return steps;
}
std::vector<CaptureStep> generic_capture_steps() {
  std::vector<CaptureStep> out;
  for (const GenericStep& g : generic_steps()) out.push_back({g.target, g.label, g.skippable, false});
  return out;
}
std::string generic_mapping(const Capture& c, const std::string& guid, const std::string& name) {
  std::string clean;
  for (const char ch : name) clean += ch == ',' ? ' ' : ch;  // a comma would end the name field
  std::string out = guid + "," + clean;
  for (const GenericStep& g : generic_steps()) {
    const auto t = c.taken().find(g.target);
    if (t == c.taken().end()) continue;
    std::string target = g.target, src = t->second;
    const bool dir = target.back() == '-';
    const bool axis = src.size() > 2 && src[0] == 'a' && (src.back() == '+' || src.back() == '-');
    if (dir) {
      target.pop_back();
      if (!axis) continue;  // a stick direction answered by a button: SDL can't map half an axis to one
      out += "," + target + ":" + src.substr(0, src.size() - 1) + (src.back() == '+' ? "~" : "");
    } else if (axis) {  // a button on half an axis (a D-pad on an axis, a trigger)
      const bool trigger = target == "lefttrigger" || target == "righttrigger";
      out += "," + target + ":" + (trigger ? "" : std::string(1, src.back())) + src.substr(0, src.size() - 1);
    } else {
      out += "," + target + ":" + src;
    }
  }
  return out + ",";
}

bool serves_controls(const std::vector<std::string>& args) { return !args.empty() && args[0] == "--controls"; }

int served_controls(const Controls& c) { return c.entries.empty() ? 0 : kServedControls; }

std::string controls_file(const Controls& c, const std::string& user_folder) {
  return user_folder.empty() ? std::string() : (std::filesystem::path(user_folder) / c.file).string();
}

int serve_controls(const Controls& c, const std::string& user_folder) {
  if (c.entries.empty() || user_folder.empty()) {
    std::printf("{\"kit\": %d, \"error\": \"%s\"}\n", kStatusVersion,
                c.entries.empty() ? "this game has no controller setup" : "this game has no user folder");
    std::fflush(stdout);
    return 2;
  }
  std::printf("%s\n", controls_json(c, controls_file(c, user_folder)).c_str());
  std::fflush(stdout);
  return 0;
}

}  // namespace rekit
