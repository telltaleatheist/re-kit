#include "rekit/places.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <sstream>
#include <system_error>

#include "narrow.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <knownfolders.h>
#include <shlobj.h>
#include <winioctl.h>
#elif defined(__APPLE__)
#include <sys/mount.h>
#include <sys/param.h>
#endif

namespace fs = std::filesystem;

namespace rekit {
namespace {

std::string u8(const fs::path& p) {
  try {
    const std::u8string s = p.u8string();
    return std::string(s.begin(), s.end());
  } catch (const std::exception&) {  // not valid UTF-16
    return kUnnarrowed;
  }
}

// REKIT_PLACES' folders; false when nothing stands in.
bool stand_in(std::vector<Place>* out) {
  const char* at = std::getenv("REKIT_PLACES");
  if (!at || !*at) return std::getenv("RE_KIT_TEST") != nullptr;
  std::error_code ec;
  const fs::path root(at);
  if (fs::is_directory(root / "home", ec)) out->push_back({"Home", root / "home"});
  if (fs::is_directory(root / "downloads", ec)) out->push_back({"Downloads", root / "downloads"});
  std::vector<Place> drives;
  for (auto it = fs::directory_iterator(root / "drives", ec); !ec && it != fs::directory_iterator(); it.increment(ec))
    drives.push_back({u8(it->path().filename()), it->path(), true, true});
  std::sort(drives.begin(), drives.end(), [](const Place& a, const Place& b) { return a.name < b.name; });
  out->insert(out->end(), drives.begin(), drives.end());
  return true;
}

#if defined(_WIN32)
fs::path known(const KNOWNFOLDERID& id) {
  PWSTR w = nullptr;
  fs::path p;
  if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DONT_VERIFY, nullptr, &w)) && w) p = w;
  CoTaskMemFree(w);
  return p;
}
// A disk behind USB, a big one too (those say DRIVE_FIXED). Asked with no access rights, so no administrator is needed.
bool on_usb(wchar_t letter) {
  const std::wstring at = std::wstring(L"\\\\.\\") + letter + L":";
  const HANDLE h = CreateFileW(at.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
  STORAGE_PROPERTY_QUERY q{};
  q.PropertyId = StorageDeviceProperty, q.QueryType = PropertyStandardQuery;
  alignas(STORAGE_DEVICE_DESCRIPTOR) char buf[1024] = {};
  DWORD n = 0;
  const bool ok = DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof q, buf, sizeof buf, &n, nullptr) != 0;
  CloseHandle(h);
  return ok && reinterpret_cast<const STORAGE_DEVICE_DESCRIPTOR*>(buf)->BusType == BusTypeUsb;
}
std::vector<Place> drives() {
  std::vector<Place> out;
  // An empty card reader would raise the system's "There is no disk in the drive" box: the thread's error mode stops it.
  DWORD old_mode = 0;
  const BOOL moded = SetThreadErrorMode(SEM_FAILCRITICALERRORS, &old_mode);
  const DWORD there = GetLogicalDrives();
  for (int i = 0; i < 26; ++i) {
    if (!(there & (1u << i))) continue;
    const wchar_t letter = static_cast<wchar_t>(L'A' + i), root[4] = {letter, L':', L'\\', 0};
    const UINT type = GetDriveTypeW(root);
    if (type == DRIVE_NO_ROOT_DIR || type == DRIVE_UNKNOWN) continue;
    Place p;
    p.path = root, p.drive = true, p.usb = type == DRIVE_REMOVABLE || (type == DRIVE_FIXED && on_usb(letter));
    std::string label = type == DRIVE_REMOTE ? "Network drive" : type == DRIVE_CDROM ? "Disc" : p.usb ? "USB drive" : "Drive";
    if (type != DRIVE_REMOTE) {  // a network drive that is away would be waited for
      wchar_t name[MAX_PATH + 1] = {};
      if (!GetVolumeInformationW(root, name, MAX_PATH + 1, nullptr, nullptr, nullptr, nullptr, 0)) continue;  // empty
      if (*name) label = u8(fs::path(name));
    }
    p.name = label + " (" + static_cast<char>('A' + i) + ":)";
    out.push_back(p);
  }
  if (moded) SetThreadErrorMode(old_mode, nullptr);
  return out;
}
#elif defined(__APPLE__)
std::vector<Place> drives() {
  std::vector<Place> out;
  const int n = getfsstat(nullptr, 0, MNT_NOWAIT);  // what is mounted, as last known: no drive is asked
  if (n <= 0) return out;
  std::vector<struct statfs> m(static_cast<size_t>(n) + 8);
  const int got = getfsstat(m.data(), static_cast<int>(m.size() * sizeof(struct statfs)), MNT_NOWAIT);
  for (int i = 0; i < got; ++i) {
    const fs::path at(m[static_cast<size_t>(i)].f_mntonname);
    if ((m[static_cast<size_t>(i)].f_flags & MNT_DONTBROWSE) || at.parent_path() != fs::path("/Volumes")) continue;
    out.push_back({u8(at.filename()), at, true, false});
  }
  return out;
}
#else
std::string text_of(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}
std::vector<Place> drives() { return mounted_places(text_of("/proc/self/mountinfo")); }
// The desktop's own name for it ("Téléchargements"), from its user-dirs.dirs; else "Downloads".
fs::path downloads_in(const fs::path& home) {
  const char* config = std::getenv("XDG_CONFIG_HOME");
  std::istringstream in(text_of((config && *config ? fs::path(config) : home / ".config") / "user-dirs.dirs"));
  const std::string key = "XDG_DOWNLOAD_DIR=\"", h = "$HOME/";
  for (std::string line; std::getline(in, line);) {
    if (line.rfind(key, 0) != 0) continue;
    std::string v = line.substr(key.size());
    v = v.substr(0, v.find('"'));
    if (v.rfind(h, 0) == 0 && v.size() > h.size()) return home / v.substr(h.size());
    if (v.rfind('/', 0) == 0) return v;
  }
  return home / "Downloads";
}
#endif

}  // namespace

namespace {
struct Mount {
  std::string at, type, source;
};
std::vector<Mount> mounts(const std::string& mountinfo) {
  std::vector<Mount> out;
  std::istringstream lines(mountinfo);
  for (std::string line; std::getline(lines, line);) {
    // "36 35 8:1 / /media/me/STICK rw - vfat /dev/sda1 rw": the 5th field, and the 2nd after " - "
    std::istringstream in(line);
    std::string f[5];
    Mount m;
    for (std::string& x : f) in >> x;
    const size_t dash = line.find(" - ");
    if (dash == std::string::npos || f[4].empty()) continue;
    std::istringstream rest(line.substr(dash + 3));
    rest >> m.type >> m.source;
    for (size_t i = 0; i < f[4].size(); ++i) {  // a space is \040
      if (f[4][i] == '\\' && i + 3 < f[4].size()) {
        int c = 0;
        for (int k = 1; k <= 3; ++k) c = c * 8 + (f[4][i + static_cast<size_t>(k)] - '0');
        m.at += static_cast<char>(c), i += 3;
      } else {
        m.at += f[4][i];
      }
    }
    out.push_back(m);
  }
  return out;
}
}  // namespace

std::vector<Place> mounted_places(const std::string& mountinfo) {
  std::vector<Place> out;
  std::vector<std::string> seen;  // every mount in those folders: one inside another is reached through that one
  for (const Mount& m : mounts(mountinfo)) {
    bool under = false;
    for (const char* p : {"/media/", "/run/media/", "/mnt/"}) under = under || m.at.rfind(p, 0) == 0;
    if (!under || std::any_of(seen.begin(), seen.end(), [&](const std::string& s) { return m.at == s || m.at.rfind(s + "/", 0) == 0; })) continue;
    seen.push_back(m.at);
    if (m.type == "tmpfs" || m.type == "overlay") continue;  // the system's own, no drive
    out.push_back({u8(fs::path(m.at).filename()), m.at, true, m.source.rfind("/dev/", 0) == 0});
  }
  return out;
}

bool disc_mounted(const std::string& mountinfo, const std::string& folder) {
  bool disc = false;  // the last one mounted there counts
  for (const Mount& m : mounts(mountinfo))
    if (m.at == folder) disc = m.type == "iso9660" || m.type == "udf" || (m.type.rfind("fuse", 0) == 0 && m.type.find("iso") != std::string::npos);
  return disc;
}

std::vector<Place> list_places(bool with_drives) {
  std::vector<Place> out;
  if (stand_in(&out)) return out;
#if defined(_WIN32)
  if (const fs::path home = known(FOLDERID_Profile); !home.empty()) out.push_back({"Home", home});
  if (const fs::path d = known(FOLDERID_Downloads); !d.empty()) out.push_back({"Downloads", d});
#else
  if (const char* h = std::getenv("HOME"); h && *h) {
    out.push_back({"Home", h});
#if defined(__APPLE__)
    out.push_back({"Downloads", fs::path(h) / "Downloads"});
#else
    std::error_code ec;
    if (const fs::path d = downloads_in(h); d != fs::path(h) && fs::is_directory(d, ec)) out.push_back({"Downloads", d});
#endif
  }
#endif
  std::vector<Place> all;
  if (with_drives) all = drives();
  std::stable_sort(all.begin(), all.end(), [](const Place& a, const Place& b) { return a.usb && !b.usb; });
  out.insert(out.end(), all.begin(), all.end());
#if !defined(_WIN32)
  out.push_back({"This computer", "/"});
#endif
  return out;
}

std::vector<std::string> usb_places() {
  std::vector<std::string> out;
#if !defined(__APPLE__)
  std::vector<Place> all;
  if (!stand_in(&all)) all = drives();
  for (const Place& p : all)
    if (std::string at; p.usb && narrow(p.path, &at)) out.push_back(at);
#endif
  return out;
}

}  // namespace rekit
