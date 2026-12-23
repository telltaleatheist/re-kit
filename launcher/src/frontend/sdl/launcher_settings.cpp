#include "frontend/sdl/launcher_settings.h"
#include "frontend/sdl/family.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "upgrades/update/json_reader.h"

namespace sdlfe::settings {
namespace fs = std::filesystem;
using upgrades::update::detail::Json;

namespace {
// Today's values as defaults, the ranges from docs/launcher-config.md. Servers' floors: the catalog's 4 h, the counts.
const std::vector<Key> kKeys = {
    {kCatalogEveryHours, "catalog_every_hours", 4, 4, 168, false, true, "hours", "the games catalog fetched again while the launcher stays open"},
    {kCatalogAtStart, "catalog_at_start", 1, 0, 1, true, false, "1 on, 0 off", "the games catalog fetched at the start (off: new games only on CHECK FOR UPDATES)"},
    {kCatalogSeconds, "catalog_seconds", 15, 5, 120, true, false, "seconds", "time allowed for the catalog, and again for its signature"},
    {kArtSeconds, "art_seconds", 15, 5, 120, true, false, "seconds", "time allowed for a badge or card the catalog names"},
    {kReleasesSeconds, "releases_seconds", 15, 5, 120, true, false, "seconds", "time allowed for a game's releases list"},
    {kReleasesCount, "releases_count", 20, 10, 40, true, false, "releases", "releases asked for in each game's list"},
    {kUpdateSeconds, "update_check_seconds", 20, 5, 120, true, false, "seconds", "time allowed for the launcher's own releases list"},
    {kUpdateCount, "update_check_count", 40, 20, 100, true, false, "releases", "releases asked for in the launcher's list"},
    {kSumsSeconds, "sums_seconds", 60, 15, 300, true, false, "seconds", "time allowed for a package's SHA256SUMS"},
    {kSumsSigSeconds, "sums_signature_seconds", 30, 10, 300, true, false, "seconds", "time allowed for its signature"},
    {kConnectSeconds, "download_connect_seconds", 20, 5, 120, true, false, "seconds", "a download gives up when it cannot connect in this long"},
    {kSlowBytesPerSecond, "download_slow_bytes_per_second", 1024, 1, 65536, true, false, "bytes a second", "a download slower than this..."},
    {kSlowSeconds, "download_slow_seconds", 60, 15, 600, true, false, "seconds", "...for this long is given up"},
    // A game's original files from the next source the catalog lists (2.3.1): re-setup-kit's own names, defaults and
    // ranges (rekit/settings.h, rekit/slow_watch.h), so a game's own download and the launcher's leave a source alike.
    {kSwitchAfterSeconds, "download_switch_after_seconds", 60, 15, 1800, true, false, "seconds",
     "a game's original files: a source is left for the next one listed only after this long..."},
    {kSwitchWindowSeconds, "download_switch_window_seconds", 30, 10, 300, true, false, "seconds", "...its speed the average over this long..."},
    {kSwitchBytesPerSecond, "download_switch_bytes_per_second", 262144, 0, 10485760, true, false, "bytes a second",
     "...when slower than this (0: never)..."},
    {kSwitchMaxSeconds, "download_switch_max_seconds", 1200, 0, 7200, true, false, "seconds",
     "...or when at that speed it would end after this long (0: never). The last source is never left"},
    {kFirstFrameSeconds, "game_first_frame_seconds", 20, 5, 300, false, false, "seconds", "after PLAY, how long before the status line says the game is slow to start"},
    {kStatusSecondsStart, "game_status_seconds", 10, 3, 120, true, false, "seconds", "time allowed for a game's status at the start"},
    {kStatusSecondsPress, "game_status_press_seconds", 30, 5, 300, true, false, "seconds", "the same, asked again when PLAY finds it unknown"},
    {kDescribeSeconds, "game_setup_describe_seconds", 10, 3, 60, true, false, "seconds", "time allowed for a game to say what its setup offers"},
    {kSearchSeconds, "game_setup_search_seconds", 120, 30, 600, true, false, "seconds", "time allowed for a game's search for its files"},
    {kDmgMountSeconds, "mac_disk_image_seconds", 120, 30, 600, true, false, "seconds", "Mac: time allowed to open an update's or a game's disk image"},
    {kAppImageSeconds, "linux_appimage_seconds", 600, 60, 3600, true, false, "seconds", "Linux: time allowed to unpack a game's AppImage"},
    {kUninstallerSeconds, "windows_uninstaller_seconds", 300, 60, 1800, true, false, "seconds", "Windows: time allowed for a game's own uninstaller"},
    {kSetupShare, "bar_setup_share", 0.15, 0, 0.5, false, false, "fraction", "the setting-up step's share of one progress bar"},
    {kSpeedWindowSeconds, "bar_speed_seconds", 5, 1, 30, false, false, "seconds", "the speed shown is the average over this long"},
    {kSettleSeconds, "bar_starting_seconds", 2, 0, 10, false, false, "seconds", "\"starting...\" until the bytes have come this long"},
    {kStallSeconds, "bar_waiting_seconds", 10, 3, 120, false, false, "seconds", "\"waiting for the server...\" after this long without a byte"},
    {kProgressLogSeconds, "log_progress_seconds", 1, 1, 60, false, false, "seconds", "a running download's log line at most this often"},
    {kWindowWidth, "window_width", 1280, 640, 7680, true, false, "pixels", "the window's width at the start (--window WxH wins)"},
    {kWindowHeight, "window_height", 720, 360, 4320, true, false, "pixels", "its height"},
    {kVsync, "vsync", 1, 0, 1, true, false, "1 on, 0 off", "frames paced to the display"},
    {kFramesWithoutVsync, "frames_without_vsync", 60, 30, 240, true, false, "a second", "frames a second when vsync is off"},
    {kHiddenWakeMs, "hidden_wake_ms", 100, 50, 500, true, false, "milliseconds", "while covered, minimized or behind a game, the launcher wakes this often"},
    {kSendUpdateCounts, "send_update_counts", 1, 0, 1, true, false, "1 on, 0 off (or true, false)",
     "tell {counts} which games and versions you have, play and update (counts only, nothing about you; 0 sends nothing)"},
    {kAutoUpdateLauncher, "update_launcher_automatically", 1, 0, 1, true, false, "1 on, 0 off (or true, false)",
     "a newer launcher downloaded in the background and put in place at the next start"},
    {kAutoUpdateGames, "update_games_automatically", 1, 0, 1, true, false, "1 on, 0 off (or true, false)",
     "a game's update downloaded in the background and put in place while the game isn't running"},
};

double g_values[kCount];
bool g_set = false;

void defaults() {
  for (const Key& k : kKeys) g_values[k.id] = k.def;
  g_set = true;
}

std::string num(double v) {
  char b[32];
  std::snprintf(b, sizeof b, "%.10g", v);  // whole numbers in full (10485760, not 1.04858e+07)
  return b;
}

const Key* key_of(Id id) {
  for (const Key& k : kKeys)
    if (k.id == id) return &k;
  return nullptr;
}

// A value as `apply` takes it: rounded when whole, then clamped (0 kept where it means off).
double fit(const Key& k, double x) {
  double use = std::isfinite(x) ? x : k.def;
  if (k.whole) use = std::round(use);
  if (!(k.off_zero && use == 0)) use = use < k.min ? k.min : use > k.max ? k.max : use;
  return use;
}

// JSON text again (save's): strings escaped, numbers as they were written, objects and arrays below the top on one line.
std::string json_quote(const std::string& s) {
  std::string o = "\"";
  for (const unsigned char c : s) {
    if (c == '"' || c == '\\') o += '\\', o += static_cast<char>(c);
    else if (c == '\n') o += "\\n";
    else if (c == '\r') o += "\\r";
    else if (c == '\t') o += "\\t";
    else if (c < 0x20) {
      char b[8];
      std::snprintf(b, sizeof b, "\\u%04x", c);
      o += b;
    } else o += static_cast<char>(c);
  }
  return o + "\"";
}

// A file's text less the byte-order mark an editor put before it (BT-176).
std::string unmarked(std::string text) {
  if (text.rfind("\xef\xbb\xbf", 0) == 0) text.erase(0, 3);
  return text;
}

std::string text_of(const Json& v) {
  switch (v.type) {
    case Json::kNull: return "null";
    case Json::kBool: return v.b ? "true" : "false";
    case Json::kNumber: return v.s;
    case Json::kString: return json_quote(v.s);
    case Json::kArray: {
      std::string o = "[";
      for (size_t i = 0; i < v.items.size(); ++i) o += (i ? ", " : "") + text_of(v.items[i]);
      return o + "]";
    }
    case Json::kObject: {
      std::string o = "{";
      for (size_t i = 0; i < v.fields.size(); ++i) o += (i ? ", " : "") + json_quote(v.fields[i].first) + ": " + text_of(v.fields[i].second);
      return o + "}";
    }
  }
  return "null";
}
}  // namespace

const std::vector<Key>& keys() { return kKeys; }

double get(Id id) {
  if (!g_set) defaults();
  return id >= 0 && id < kCount ? g_values[id] : 0;
}

void reset() { defaults(); }

void apply(const std::string& given, const std::string& from, std::vector<std::string>* lines) {
  if (!g_set) defaults();
  Json root;
  const std::string text = unmarked(given);
  upgrades::update::detail::Reader r(text);
  if (!r.value(&root) || !r.end() || root.type != Json::kObject) {
    g_values[kSendUpdateCounts] = 0;  // it may have said no (BT-176)
    lines->push_back("settings: " + from + " does not read (" + (r.error.empty() ? "not an object" : r.error) + "): nothing in it used, no usage counts sent");
    return;
  }
  if (const Json* v = root.at("version"); v && (v->type != Json::kNumber || std::atof(v->s.c_str()) > kFormatVersion))
    lines->push_back("settings: " + from + ": version " + v->s + " is newer than this launcher's " + std::to_string(kFormatVersion) +
                     ": the keys it knows are read");
  int used = 0;
  for (const auto& [name, v] : root.fields) {
    if (name == "version" || (!name.empty() && name[0] == '_')) continue;
    const Key* k = nullptr;
    for (const Key& x : kKeys)
      if (name == x.name) k = &x;
    if (!k) {
      lines->push_back("settings: " + from + ": " + name + " is not a setting: ignored");
      continue;
    }
    double x;
    if (v.type == Json::kNumber) x = std::atof(v.s.c_str());
    else if (v.type == Json::kBool && k->max == 1 && k->min == 0 && k->whole) x = v.b ? 1 : 0;
    else {
      g_values[k->id] = k->id == kSendUpdateCounts ? 0 : k->def;  // a choice that does not read sends nothing (BT-176)
      lines->push_back("settings: " + from + ": " + name + " is not a number: " + num(g_values[k->id]) + " used");
      continue;
    }
    double use = std::isfinite(x) ? x : k->def;
    if (k->whole) use = std::round(use);
    const double rounded = use;
    if (!(k->off_zero && use == 0)) use = use < k->min ? k->min : use > k->max ? k->max : use;
    if (use == rounded && rounded != x) lines->push_back("settings: " + from + ": " + name + " " + v.s + " is a whole number: " + num(use) + " used");
    if (use != rounded) lines->push_back("settings: " + from + ": " + name + " " + v.s + " is outside " + num(k->min) + " to " + num(k->max) +
                                   (k->off_zero ? " (or 0)" : "") + ": " + num(use) + " used");
    g_values[k->id] = use;
    ++used;
  }
  lines->push_back("settings: " + from + ": " + std::to_string(used) + " read");
}

std::vector<std::string> load(const std::string& shipped_dir, const std::string& data_dir) {
  defaults();
  std::vector<std::string> lines;
  for (const std::string& dir : {shipped_dir, data_dir}) {
    if (dir.empty()) continue;
    const fs::path p = fs::path(dir) / kFileName;
    std::ifstream f(p, std::ios::binary);
    std::error_code ec;
    if (!f && fs::symlink_status(p, ec).type() == fs::file_type::not_found) continue;
    const std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (!f.is_open() || f.bad() || text.size() > (1 << 20)) {
      g_values[kSendUpdateCounts] = 0;  // as a file that does not read
      lines.push_back("settings: " + p.string() + (text.size() > (1 << 20) ? " is over 1 MB: not read" : " could not be opened") + ", no usage counts sent");
      continue;
    }
    apply(text, p.string(), &lines);
  }
  for (const Key& k : kKeys)
    if (g_values[k.id] != k.def) lines.push_back("settings: " + std::string(k.name) + " " + num(g_values[k.id]) + " (default " + num(k.def) + ")");
  return lines;
}

std::string shipped_text() {
  std::string s = "{\n  \"version\": " + std::to_string(kFormatVersion) + ",\n";
  s += "  \"_read_me\": \"The launcher's settings, each at its default. To change one, copy this file into the launcher's "
       "data folder and edit that copy (this one is replaced by every update). Out of range: the nearest end is used; "
       "anything else wrong: the default (send_update_counts: 0). The log says which.\",\n";
  for (size_t i = 0; i < kKeys.size(); ++i) {
    const Key& k = kKeys[i];
    std::string what = k.what;
    if (const size_t at = what.find("{counts}"); at != std::string::npos) what.replace(at, 8, sdlfe::family::get().counts_host);
    for (size_t at = 0; (at = what.find('"', at)) != std::string::npos; at += 2) what.insert(at, "\\");
    s += "  \"" + std::string(k.name) + "\": " + num(k.def) + ",\n";
    s += "  \"_" + std::string(k.name) + "\": \"" + num(k.min) + " to " + num(k.max) + (k.off_zero ? " (or 0, off)" : "") + ", " +
         k.unit + ": " + what + "\"" + (i + 1 < kKeys.size() ? ",\n" : "\n");
  }
  return s + "}\n";
}

bool save(Id id, double value, const std::string& data_dir, std::vector<std::string>* lines) {
  if (!g_set) defaults();
  const Key* k = key_of(id);
  if (!k) return false;
  const double use = fit(*k, value);
  g_values[id] = use;
  if (data_dir.empty()) {
    lines->push_back("settings: " + std::string(k->name) + " " + num(use) + ": no data folder, not saved");
    return false;
  }
  const fs::path file = fs::path(data_dir) / kFileName;
  std::error_code ec;
  bool lost = false;  // the player's file did not read
  Json root;
  root.type = Json::kObject;
  if (fs::symlink_status(file, ec).type() != fs::file_type::not_found) {
    std::ifstream f(file, std::ios::binary);
    const std::string text = unmarked(std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()));
    f.close();
    Json read;
    upgrades::update::detail::Reader r(text);
    if (text.size() <= (1 << 20) && r.value(&read) && r.end() && read.type == Json::kObject) {
      root = std::move(read);
    } else {
      const fs::path bad = file.string() + ".bad";
      fs::remove(bad, ec);
      fs::rename(file, bad, ec);
      lost = true;
      lines->push_back("settings: " + file.string() + " does not read: kept as " + bad.filename().string() + ", a new one started");
    }
  }
  if (root.fields.empty()) {
    Json v;
    v.type = Json::kNumber, v.s = std::to_string(kFormatVersion);
    root.fields.emplace_back("version", v);
    if (lost && id != kSendUpdateCounts) {  // its unread choice stays "send nothing" in the new file (BT-176)
      v.s = "0", g_values[kSendUpdateCounts] = 0;
      root.fields.emplace_back(key_of(kSendUpdateCounts)->name, v);
    }
  }
  Json* at = nullptr;
  for (auto& [name, v] : root.fields)
    if (name == k->name) at = &v;
  if (!at) at = &root.fields.emplace_back(k->name, Json()).second;
  const bool as_bool = at->type == Json::kBool && k->min == 0 && k->max == 1 && k->whole;
  *at = Json();
  if (as_bool) at->type = Json::kBool, at->b = use != 0, at->s = use != 0 ? "true" : "false";
  else at->type = Json::kNumber, at->s = num(use);
  std::string text = "{\n";
  for (size_t i = 0; i < root.fields.size(); ++i)
    text += "  " + json_quote(root.fields[i].first) + ": " + text_of(root.fields[i].second) + (i + 1 < root.fields.size() ? ",\n" : "\n");
  text += "}\n";
  fs::create_directories(data_dir, ec);
  const fs::path part = file.string() + ".part";
  bool wrote = false;
  {
    std::ofstream o(part, std::ios::binary | std::ios::trunc);
    wrote = static_cast<bool>(o << text) && static_cast<bool>(o.flush());
  }
  if (wrote) fs::rename(part, file, ec);
  if (!wrote || ec) {
    fs::remove(part, ec);
    lines->push_back("settings: " + std::string(k->name) + " " + num(use) + ": " + file.string() + " could not be written");
    return false;
  }
  lines->push_back("settings: " + std::string(k->name) + " " + num(use) + " saved to " + file.string());
  return true;
}

}  // namespace sdlfe::settings
