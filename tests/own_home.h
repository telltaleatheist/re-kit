// Tests' own user folders (BT-119), for the kit's tests and every game's that include tests/.
//
// UserFolders: one test's HOME, USERPROFILE, XDG_DATA_HOME, XDG_CONFIG_HOME, APPDATA, LOCALAPPDATA,
// CFFIXED_USER_HOME (the Mac's: SDL's pref path ignores HOME) and REKIT_APPLICATIONS inside a folder of the test's,
// put back when it goes. It refuses (ok() false, why() says which) when the kit's user-data, settings or family
// folder still resolves outside, so a test checks ok() before it writes anything. SDL_GetPrefPath on Windows reads
// the known folder and no variable: a program a test starts also takes --write-dir or the game's usual-folder variable.
//
// Watch: the real family folders, the record and each named game's user folder by the system's own lookup (no
// variable), noted before the tests; changed() names anything made, removed or changed since. A test main calls
// watch() first and fails the run on changed(). It sets no variable.
//
// point(): the kit's own main points the whole binary at one home (binary_vars(), as since 2026-11-28).
#pragma once

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shlobj.h>
#else
#include <pwd.h>
#include <unistd.h>
#endif

#include "rekit/family_folder.h"
#include "rekit/family_root.h"

namespace rekit_test {
namespace own_home_fs = std::filesystem;

inline void put_env(const char* name, const std::string& value) {
#if defined(_WIN32)
  _putenv_s(name, value.c_str());
#else
  setenv(name, value.c_str(), 1);
#endif
}
inline void drop_env(const char* name) {
#if defined(_WIN32)
  _putenv_s(name, "");
#else
  unsetenv(name);
#endif
}

struct Var {
  const char* name;
  const char* under;  // the folder under the home ("" the home itself)
};
// One test's (UserFolders).
inline const std::vector<Var>& user_vars() {
  static const std::vector<Var> v = {
      {"HOME", ""},          {"USERPROFILE", ""},   {"XDG_DATA_HOME", "share"},
      {"XDG_CONFIG_HOME", "config"}, {"APPDATA", "Roaming"}, {"LOCALAPPDATA", "Local"},
#if defined(__APPLE__)
      {"CFFIXED_USER_HOME", ""},
#endif
      {"REKIT_APPLICATIONS", "Applications-shared"}};
  return v;
}
// The kit's main, the whole binary (as since 2026-11-28).
inline const std::vector<Var>& binary_vars() {
  static const std::vector<Var> v = {{"HOME", ""},
                                     {"USERPROFILE", ""},
                                     {"XDG_DATA_HOME", "share"},
                                     {"APPDATA", "Roaming"},
                                     {"LOCALAPPDATA", "Local"},
                                     {"ProgramFiles", "Program Files"},
                                     {"ProgramW6432", "Program Files"},
                                     {"ProgramFiles(x86)", "Program Files (x86)"},
                                     {"ProgramData", "ProgramData"},
                                     {"REKIT_APPLICATIONS", "Applications-shared"},
                                     {"REKIT_PLACES", "places"}};  // no real drive or folder in a list or a search
  return v;
}

inline void point(const own_home_fs::path& home, const std::vector<Var>& vars) {
  for (const Var& v : vars) {
    const own_home_fs::path at = *v.under ? home / v.under : home;
    std::error_code ec;
    own_home_fs::create_directories(at, ec);
    put_env(v.name, at.string());
  }
}

inline bool inside(const std::string& p, const own_home_fs::path& home) {
  if (p.empty()) return false;
  std::error_code ec;
  const own_home_fs::path a = own_home_fs::weakly_canonical(p, ec), h = own_home_fs::weakly_canonical(home, ec);
  const std::string as = a.generic_string(), hs = h.generic_string();
  return as.size() > hs.size() && as.compare(0, hs.size(), hs) == 0 && as[hs.size()] == '/';
}

// "" when the kit's user-data, settings and per-user family folders all resolve inside `home`; else which doesn't.
inline std::string outside(const own_home_fs::path& home) {
  const std::pair<const char*, std::string> places[] = {{"the user-data folder", rekit::user_data_base()},
                                                       {"the family settings folder", rekit::family_settings_root()},
                                                       {"the family folder", rekit::default_family_root(false)}};
  for (const auto& [what, p] : places)
    if (!inside(p, home)) return std::string(what) + " " + (p.empty() ? "(none)" : p) + " is not inside " + home.string();
  return "";
}

class UserFolders {
 public:
  explicit UserFolders(const own_home_fs::path& home) : home_(home) {
    for (const Var& v : user_vars()) {
      const char* s = std::getenv(v.name);
      was_.push_back({v.name, s ? std::optional<std::string>(s) : std::nullopt});
    }
    point(home_, user_vars());
    why_ = outside(home_);
  }
  ~UserFolders() {
    for (const auto& [n, v] : was_) v ? put_env(n, *v) : drop_env(n);
  }
  UserFolders(const UserFolders&) = delete;
  UserFolders& operator=(const UserFolders&) = delete;
  bool ok() const { return why_.empty(); }
  const std::string& why() const { return why_; }
  const own_home_fs::path& home() const { return home_; }
  // The variables as set, for a program a test starts with its own environment.
  std::vector<std::pair<std::string, std::string>> env() const {
    std::vector<std::pair<std::string, std::string>> out;
    for (const Var& v : user_vars()) out.push_back({v.name, (*v.under ? home_ / v.under : home_).string()});
    return out;
  }

 private:
  own_home_fs::path home_;
  std::vector<std::pair<const char*, std::optional<std::string>>> was_;
  std::string why_;
};

// The user's own folder for user data by the system's lookup, no variable read (the watch's real places).
inline std::string real_user_data_base() {
#if defined(_WIN32)
  PWSTR w = nullptr;
  std::string out;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_DONT_VERIFY, nullptr, &w)) && w)
    out = own_home_fs::path(w).string();
  CoTaskMemFree(w);
  return out;
#else
  const passwd* pw = getpwuid(getuid());
  if (!pw || !pw->pw_dir || !*pw->pw_dir) return "";
#if defined(__APPLE__)
  return (own_home_fs::path(pw->pw_dir) / "Library" / "Application Support").string();
#else
  return (own_home_fs::path(pw->pw_dir) / ".local" / "share").string();
#endif
#endif
}

// A path as UTF-8 text: path::string() throws on Windows for a name outside the code page (a pinned
// Battle.net shortcut, named with a middle dot), which ended the test program before any test (BT-135).
inline std::string own_home_text(const own_home_fs::path& p) {
  const auto s = p.u8string();
  return std::string(s.begin(), s.end());
}
// A real place as it was: whether it was there and when it changed; a deep one, each file under it too.
struct RealPlace {
  own_home_fs::path path;
  bool existed = false;
  own_home_fs::file_time_type changed{};
  bool deep = false;
  std::map<std::string, std::pair<own_home_fs::file_time_type, std::uintmax_t>> files;
};
inline RealPlace look(const own_home_fs::path& p, bool deep = false) {
  std::error_code ec;
  RealPlace r;
  r.path = p;
  r.deep = deep;
  r.existed = !p.empty() && own_home_fs::exists(p, ec);
  if (!r.existed) return r;
  r.changed = own_home_fs::last_write_time(p, ec);
  if (deep && own_home_fs::is_directory(p, ec))
    for (own_home_fs::recursive_directory_iterator it(p, ec), end; !ec && it != end && r.files.size() < 20000; it.increment(ec))
      if (it->is_regular_file(ec)) r.files[own_home_text(it->path())] = {it->last_write_time(ec), it->file_size(ec)};
  return r;
}
// What happened to it since (empty: nothing).
inline std::vector<std::string> touched(const RealPlace& was) {
  std::vector<std::string> out;
  if (was.path.empty()) return out;
  const RealPlace now = look(was.path, was.deep);
  if (now.existed != was.existed) return {own_home_text(was.path) + (now.existed ? " was made" : " was removed")};
  if (!was.deep) {
    if (now.existed && now.changed != was.changed) out.push_back(own_home_text(was.path) + " was changed");
    return out;
  }
  for (const auto& [f, t] : now.files) {
    const auto it = was.files.find(f);
    if (it == was.files.end()) out.push_back(f + " was made");
    else if (it->second != t) out.push_back(f + " was changed");
  }
  for (const auto& [f, t] : was.files)
    if (!now.files.count(f)) out.push_back(f + " was removed");
  return out;
}

// The family's real places, noted before any test points a variable elsewhere: the family folders (on the Mac by
// name, only looked at: its default probes by making a file), the record, the settings folder; deep, each named
// game's user folder under the real user-data folder (BattleTech/<game>, SDL's pref path for it).
inline std::vector<RealPlace> watch(const std::vector<std::string>& games = {}) {
  std::vector<RealPlace> real;
#if defined(__APPLE__)
  const char* real_home = std::getenv("HOME");
  std::vector<std::string> places = {std::string("/Applications/") + rekit::kFamilyOrg};
  if (real_home && *real_home) places.push_back((own_home_fs::path(real_home) / "Applications" / rekit::kFamilyOrg).string());
#else
  std::vector<std::string> places = {rekit::default_family_root(false), rekit::default_family_root(true)};
#endif
  places.push_back(rekit::family_root_record_path());
  places.push_back(rekit::family_settings_root());
  for (const std::string& p : places) real.push_back(look(p));
  if (const char* w = std::getenv("REKIT_GUARD_WATCH"); w && *w) real.push_back(look(w));  // checks of the guard itself
  const std::string base = real_user_data_base();
  if (!base.empty())
    for (const std::string& g : games) real.push_back(look(own_home_fs::path(base) / rekit::kFamilyOrg / g, true));
  return real;
}
inline std::vector<std::string> changed(const std::vector<RealPlace>& was) {
  std::vector<std::string> out;
  for (const RealPlace& r : was)
    for (std::string& t : touched(r)) out.push_back(std::move(t));
  return out;
}

}  // namespace rekit_test
