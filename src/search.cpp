#include "rekit/search.h"

#include "rekit/archive.h"
#include "rekit/places.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <set>

#include "narrow.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <knownfolders.h>
#include <shlobj.h>
#endif

namespace rekit {
namespace fs = std::filesystem;
namespace {

std::string lower(std::string s) {
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}
std::string trimmed(std::string s) {
  while (!s.empty() && (s.back() == '/' || s.back() == '\\' || s.back() == ' ')) s.pop_back();
  return s;
}
#if !defined(_WIN32)
// A folder's entries, those whose names are text.
std::vector<std::string> entries(const std::string& dir) {
  std::vector<std::string> out;
  std::error_code ec;
  for (auto it = fs::directory_iterator(dir, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
    std::string at;
    if (narrow(it->path(), &at)) out.push_back(at);
  }
  return out;
}
#endif

std::string parent(const std::string& p) { return fs::path(p).parent_path().string(); }

#if defined(_WIN32)
// A string value, empty when the key or value is not there. `flags` picks the
// registry view (RRF_SUBKEY_WOW6432KEY: a 32-bit installer's).
std::string reg_string(HKEY root, const std::string& key, const char* name, DWORD flags) {
  char buf[1024];
  DWORD size = sizeof(buf);
  if (RegGetValueA(root, key.c_str(), name, RRF_RT_REG_SZ | flags, nullptr, buf, &size) != ERROR_SUCCESS) return {};
  return buf;
}
std::string win(std::string n) {
  for (char& c : n) c = c == '/' ? '\\' : c;
  return n;
}
#endif

bool ends(const std::string& s, const char* suffix) {
  const std::string x(suffix);
  return s.size() >= x.size() && s.compare(s.size() - x.size(), x.size(), x) == 0;
}
bool image_name(const std::string& l) { return ends(l, ".iso") || ends(l, ".bin") || ends(l, ".img") || ends(l, ".nrg"); }

bool fits(const SearchHints& h, const std::string& lname, uint64_t size) {
  for (const SearchHints::KnownFile& k : h.known_files)
    if ((!k.name.empty() && lower(k.name) == lname) || (k.size != 0 && k.size == size)) return true;
  return false;
}

// One of the game's own endings (SearchHints::endings).
bool named_ending(const SearchHints& h, const std::string& lname) {
  return std::any_of(h.endings.begin(), h.endings.end(), [&](const std::string& e) {
    return !e.empty() && ends(lname, ((e[0] == '.' ? "" : ".") + lower(e)).c_str());
  });
}

// A folder's files and folders, as the directory gives them: names, sizes and kinds only.
struct Entry {
  std::string path, lname;
  uint64_t size = 0;
  bool dir = false;
};
std::vector<Entry> listing(const fs::path& dir) {
  std::vector<Entry> out;
  std::error_code ec;
  for (auto it = fs::directory_iterator(dir, fs::directory_options::skip_permission_denied, ec);
       !ec && it != fs::directory_iterator() && out.size() < 200; it.increment(ec)) {
    std::error_code e;
    if (it->is_symlink(e)) continue;
    Entry en;
    std::string name;
    if (!narrow(it->path().filename(), &name) || !narrow(it->path(), &en.path)) continue;
    en.lname = lower(name);
    if (it->is_directory(e)) {
      if (name.rfind('.', 0) == 0) continue;
      en.dir = true;
    } else if (it->is_regular_file(e)) {
      en.size = it->file_size(e);
      if (e) continue;
    } else {
      continue;
    }
    out.push_back(en);
  }
  std::sort(out.begin(), out.end(), [](const Entry& a, const Entry& b) { return a.lname < b.lname; });
  return out;
}

void candidates_in(const SearchHints& h, const fs::path& dir, std::vector<std::string>* out) {
  const std::vector<Entry> files = listing(dir);
  auto stem = [](const std::string& l) { return l.substr(0, l.rfind('.')); };
  auto bin_beside = [&](const Entry& cue) -> const Entry* {
    for (const Entry& e : files)
      if (!e.dir && ends(e.lname, ".bin") && stem(e.lname) == stem(cue.lname)) return &e;
    return nullptr;
  };
  for (const Entry& e : files) {
    if (e.dir) continue;
    bool take = false;
    if (ends(e.lname, ".cue")) {
      // Its .bin is the track data: it is the one whose name or size is known (a cue is a few hundred bytes).
      const Entry* bin = bin_beside(e);
      take = bin && (h.known_files.empty() || fits(h, bin->lname, bin->size) || fits(h, e.lname, e.size) || named_ending(h, e.lname));
    } else if (ends(e.lname, ".bin")) {
      const bool cue_beside = std::any_of(files.begin(), files.end(), [&](const Entry& c) {
        return !c.dir && ends(c.lname, ".cue") && stem(c.lname) == stem(e.lname);
      });
      take = !cue_beside && (h.known_files.empty() || fits(h, e.lname, e.size) || named_ending(h, e.lname));
    } else if (image_name(e.lname)) {
      take = h.known_files.empty() || fits(h, e.lname, e.size) || named_ending(h, e.lname);
    } else if (ends(e.lname, ".zip") || ends(e.lname, ".7z")) {
      take = fits(h, e.lname, e.size) || named_ending(h, e.lname);
    } else {
      take = named_ending(h, e.lname);
    }
    if (take && std::find(out->begin(), out->end(), e.path) == out->end()) out->push_back(e.path);
  }
}

#if defined(_WIN32)
std::vector<fs::path> known_folder(const KNOWNFOLDERID& id) {
  std::vector<fs::path> r;
  PWSTR w = nullptr;
  if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DONT_VERIFY, nullptr, &w)) && w) r.push_back(fs::path(w));
  CoTaskMemFree(w);
  return r;
}
#endif

}  // namespace

std::vector<std::string> download_candidates(const SearchHints& h, const std::string& given) {
  std::vector<std::string> out;
  std::vector<fs::path> places;
  std::string home = given;
  const std::vector<std::string> usb = given.empty() && h.scan_usb ? usb_places() : std::vector<std::string>();
  if (const char* stand_in = std::getenv("RE_KIT_TEST") ? std::getenv("REKIT_SEARCH_HOME") : nullptr; home.empty() && stand_in && *stand_in)
    home = stand_in;
#if defined(__APPLE__)
  if (!h.mac_downloads) return out;
  if (home.empty())
    if (const char* h_env = std::getenv("HOME")) home = h_env;
  if (!home.empty()) places.push_back(fs::path(home) / "Downloads");
#else
  if (!home.empty()) {
    for (const char* n : {"Downloads", "Desktop", "Documents"}) places.push_back(fs::path(home) / n);
  } else {
#if defined(_WIN32)
    for (const KNOWNFOLDERID* id : {&FOLDERID_Downloads, &FOLDERID_Desktop, &FOLDERID_Documents})
      for (const fs::path& p : known_folder(*id)) places.push_back(p);
#else
    const char* h_env = std::getenv("HOME");
    if (h_env && *h_env)
      for (const char* n : {"Downloads", "Desktop", "Documents"}) places.push_back(fs::path(h_env) / n);
#endif
  }
#endif
  places.insert(places.end(), usb.begin(), usb.end());
  std::set<std::string> seen;
  for (const fs::path& place : places) {
    std::error_code ec;
    std::string at;
    if (!fs::is_directory(place, ec) || !narrow(place, &at) || !seen.insert(at).second) continue;
    candidates_in(h, place, &out);
    for (const Entry& e : listing(place))
      if (e.dir) candidates_in(h, fs::path(e.path), &out);
  }
  return out;
}

std::string find_download(const SearchHints& h, const std::function<bool(const std::string&)>& accept) {
  if (!h.scan_downloads || !accept) return {};
  const auto zipped = [](const SearchHints::KnownFile& k) {
    std::string n = k.name;
    for (char& c : n) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return ends(n, ".zip") || ends(n, ".7z");
  };
  const auto other = [&](const std::string& e) { return !e.empty() && !zipped({"x" + std::string(e[0] == '.' ? "" : ".") + e, 0}); };
  if (!archives_supported() && !h.known_files.empty() && std::none_of(h.endings.begin(), h.endings.end(), other) && std::all_of(h.known_files.begin(), h.known_files.end(), zipped))
    return {};
  for (const std::string& place : download_candidates(h)) {
    try {
      if (accept(place)) return place;
    } catch (const std::exception& e) {
      std::fprintf(stderr, "rekit: %s can't be looked at: %s\n", place.c_str(), e.what());
    }
  }
  return {};
}

std::vector<std::string> disc_drive_candidates() {
  std::vector<std::string> out;
  auto add = [&](const std::string& d) {
    if (!d.empty() && std::find(out.begin(), out.end(), d) == out.end()) out.push_back(d);
  };
  if (const char* at = std::getenv("REKIT_DISC_DRIVES")) {
    for (const Entry& e : listing(at))
      if (e.dir) add(e.path);
    return out;
  }
#if defined(_WIN32)
  // An empty drive would raise the system's "There is no disk in the drive" box: the thread's error mode stops that.
  DWORD old_mode = 0;
  const BOOL moded = SetThreadErrorMode(SEM_FAILCRITICALERRORS, &old_mode);
  const DWORD drives = GetLogicalDrives();
  for (int i = 0; i < 26; ++i) {
    if (!(drives & (1u << i))) continue;
    const char root[4] = {static_cast<char>('A' + i), ':', '\\', 0};
    if (GetDriveTypeA(root) != DRIVE_CDROM) continue;
    // An empty drive fails here (no disc) and is skipped.
    if (GetVolumeInformationA(root, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0)) add(root);
  }
  if (moded) SetThreadErrorMode(old_mode, nullptr);
#elif defined(__APPLE__)
  return out;
#else
  std::vector<std::string> parents;
  if (const char* user = std::getenv("USER"); user && *user) {
    parents.push_back(std::string("/media/") + user);
    parents.push_back(std::string("/run/media/") + user);
  }
  parents.push_back("/media");
  parents.push_back("/mnt");
  for (const std::string& p : parents)
    for (const Entry& e : listing(p))
      if (e.dir) add(e.path);
#endif
  return out;
}

std::string install_of_program_value(std::string value) {
  if (value.size() >= 2 && value.front() == '"' && value.back() == '"') value = value.substr(1, value.size() - 2);
  value = trimmed(value);
  const std::string l = lower(value);
  if (l.size() > 4 && l.compare(l.size() - 4, 4, ".exe") == 0) value = parent(value);
  return value;
}

std::vector<std::string> install_candidates(const SearchHints& h, const std::string& program_dir) {
  std::vector<std::string> out;
  auto add = [&](const std::string& d) {
    if (!d.empty() && std::find(out.begin(), out.end(), d) == out.end()) out.push_back(d);
  };
  std::vector<std::string> all = h.installer_folders;
  all.insert(all.end(), h.other_folders.begin(), h.other_folders.end());
  auto installers = [&](const std::string& n) {
    return std::find(h.installer_folders.begin(), h.installer_folders.end(), n) != h.installer_folders.end();
  };
#if defined(_WIN32)
  // InstallShield's SOFTWARE\PUBLISHER\PRODUCT\VERSION values and App Paths
  // entry. A 32-bit installer on 64-bit Windows wrote the WOW6432Node view,
  // or, without admin rights, the user's VirtualStore copy.
  for (DWORD view : {static_cast<DWORD>(RRF_SUBKEY_WOW6432KEY), static_cast<DWORD>(RRF_SUBKEY_WOW6464KEY)}) {
    for (const SearchHints::RegistryValue& r : h.registry)
      add(install_of_program_value(reg_string(HKEY_LOCAL_MACHINE, "SOFTWARE\\" + r.key, r.value.c_str(), view)));
    for (const std::string& exe : h.app_paths) {
      const std::string app = "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\" + exe;
      add(install_of_program_value(reg_string(HKEY_LOCAL_MACHINE, app, "Path", view)));
      add(install_of_program_value(reg_string(HKEY_LOCAL_MACHINE, app, nullptr, view)));
    }
  }
  for (const char* store : {"Software\\Classes\\VirtualStore\\MACHINE\\SOFTWARE\\WOW6432Node\\",
                            "Software\\Classes\\VirtualStore\\MACHINE\\SOFTWARE\\"})
    for (const SearchHints::RegistryValue& r : h.registry)
      add(install_of_program_value(reg_string(HKEY_CURRENT_USER, store + r.key, r.value.c_str(), 0)));
  // The installer's defaults under Program Files, then the system drive's top.
  for (const char* env : {"ProgramFiles(x86)", "ProgramFiles", "ProgramW6432"})
    if (const char* pf = std::getenv(env))
      for (const std::string& n : h.installer_folders) add(std::string(pf) + "\\" + win(n));
  const char* sd = std::getenv("SystemDrive");
  const std::string drive = sd ? sd : "C:";
  for (const std::string& n : all) add(drive + "\\" + win(n));
#else
  // A Windows install under Wine, Proton or Lutris, and on the Mac CrossOver's
  // and Whisky's bottles: each prefix's drive_c with the installer's defaults
  // and the hand-picked folders. A Proton prefix is a non-Steam game's
  // (compatdata/<id>/pfx).
  const char* home_env = std::getenv("HOME");
  const std::string home = home_env ? home_env : "";
  std::vector<std::string> prefixes;
  if (const char* wp = std::getenv("WINEPREFIX")) prefixes.push_back(wp);
  std::error_code ec;
  if (!home.empty()) {
    prefixes.push_back(home + "/.wine");
    for (const char* many : {"/.steam/steam/steamapps/compatdata", "/.local/share/Steam/steamapps/compatdata",
                             "/.var/app/com.valvesoftware.Steam/data/Steam/steamapps/compatdata"})
      for (const std::string& d : entries(home + many)) prefixes.push_back(d + "/pfx");
    for (const char* many : {"/Games", "/Library/Application Support/CrossOver/Bottles"})
      for (const std::string& d : entries(home + many)) prefixes.push_back(d);
  }
  for (const std::string& pfx : prefixes)
    for (const std::string& n : all)
      for (const char* pf : {"/drive_c/Program Files (x86)/", "/drive_c/Program Files/", "/drive_c/"})
        if ((installers(n) || std::string(pf) == "/drive_c/") && fs::is_directory(pfx + pf + n, ec)) add(pfx + pf + n);
  if (!home.empty())
    for (const std::string& n : h.other_folders) add(home + "/" + n);
#endif
  (void)installers;
  // The program's places (the rebuild beside or inside the install): its folder and the one above, beside the
  // Mac's .app, the folder holding an AppImage (the program itself runs from a mount).
  std::vector<std::string> places;
  if (!program_dir.empty()) {
    const std::string b = trimmed(program_dir);
    places.push_back(b);
    places.push_back(parent(b));
    const size_t app = lower(b).find(".app/contents/");
    if (app != std::string::npos) places.push_back(parent(b.substr(0, app + 4)));
  }
#if !defined(_WIN32)
  if (const char* image = std::getenv("APPIMAGE"); image && *image) places.push_back(parent(image));
#endif
  for (const std::string& place : places) {
    if (place.empty()) continue;
    add(place);
    if (!h.drop_in) continue;
    std::vector<std::string> subs;
    std::error_code e;
    for (auto it = fs::directory_iterator(place, fs::directory_options::skip_permission_denied, e);
         !e && it != fs::directory_iterator() && subs.size() < 200; it.increment(e)) {
      std::error_code e2;
      std::string name, at;
      if (it->is_directory(e2) && narrow(it->path().filename(), &name) && name.rfind('.', 0) != 0 && narrow(it->path(), &at)) subs.push_back(at);
    }
    std::sort(subs.begin(), subs.end());
    for (const std::string& d : subs) add(d);
  }
  return out;
}

}  // namespace rekit
