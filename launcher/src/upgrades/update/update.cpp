#include "upgrades/update/update.h"
#include "frontend/sdl/family.h"

#include "upgrades/update/json_reader.h"
#include "upgrades/update/whats_new.h"

#include <cctype>
#include <filesystem>
#include <system_error>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <utility>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#elif defined(__APPLE__)
#include <sys/sysctl.h>
#elif defined(__GLIBC__)
#include <gnu/libc-version.h>
#endif

namespace upgrades::update {
namespace {

using detail::Json;



}  // namespace

bool package_tag(const std::string& tag) { return rekit::release_tag("v", tag); }

const Release* newest_package(const std::vector<Release>& releases, Platform p) {
  const Release* best = nullptr;
  for (const Release& r : releases)
    if (!r.draft && !r.prerelease && package_tag(r.tag) && platform_asset(r, p) && (!best || compare_versions(r.tag, best->tag) > 0))
      best = &r;
  return best;
}

Platform this_platform() {
#if defined(_WIN32)
  return Platform::kWindows;
#elif defined(__APPLE__)
  return Platform::kMac;
#else
  return Platform::kLinux;
#endif
}

namespace {
// The launcher's own downloads: BattleTech-Launcher-<v>-... from 2.3.0, MW3-Rebuild-<v>-... before (2.3.0 carries
// both, so 2.2.0 finds its update); the new name first.
bool ends_with(const std::string& s, const char* e) {
  const size_t n = std::strlen(e);
  return s.size() >= n && s.compare(s.size() - n, n, e) == 0;
}
const Asset* self_named(const Release& r, const std::string& middle, const char* end) {
  for (const std::string& stem : sdlfe::family::get().self_stems)
    for (const Asset& a : r.assets)
      if (a.name.rfind(stem + middle, 0) == 0 && ends_with(a.name, end) && !a.url.empty()) return &a;
  return nullptr;
}
const Asset* next_named(const Release& r, const char* end) {
  for (const std::string& stem : sdlfe::family::get().self_stems)
    for (const Asset& a : r.assets)
      if (a.name == stem + r.tag + "-" + end && !a.url.empty()) return &a;
  return nullptr;
}

#if defined(__APPLE__)
std::string sysctl_text(const char* name) {
  char buf[64] = {};
  size_t n = sizeof buf - 1;
  return sysctlbyname(name, buf, &n, nullptr, 0) == 0 ? std::string(buf) : std::string();
}
#endif
}  // namespace

bool mac_arm64() {
  if (const char* c = sdlfe::family::env("MAC_CPU"); c && *c) return std::string(c) == "arm64";
#if defined(__APPLE__)
  int yes = 0;  // hw.optional.arm64: 1 on Apple silicon whatever this program was built for
  size_t n = sizeof yes;
  return sysctlbyname("hw.optional.arm64", &yes, &n, nullptr, 0) == 0 && yes == 1;
#else
  return false;
#endif
}

std::string system_version() {
  if (const char* v = sdlfe::family::env("SYSTEM_VERSION")) return v;
#if defined(_WIN32)
  using Get = LONG(WINAPI*)(OSVERSIONINFOW*);  // GetVersionEx gives a program without a manifest an old one
  const HMODULE nt = GetModuleHandleW(L"ntdll.dll");
  const Get get = nt ? reinterpret_cast<Get>(reinterpret_cast<void*>(GetProcAddress(nt, "RtlGetVersion"))) : nullptr;
  OSVERSIONINFOW v{};
  v.dwOSVersionInfoSize = sizeof v;
  if (!get || get(&v) != 0) return {};
  return std::to_string(v.dwMajorVersion) + "." + std::to_string(v.dwMinorVersion) + "." + std::to_string(v.dwBuildNumber);
#elif defined(__APPLE__)
  return sysctl_text("kern.osproductversion");
#elif defined(__GLIBC__)
  return gnu_get_libc_version();
#else
  return {};
#endif
}

Fits system_fits(const std::string& needs, const std::string& here) {
  const auto dotted = [](const std::string& v) {
    return !v.empty() && v.size() <= 24 && std::isdigit(static_cast<unsigned char>(v.front())) && std::isdigit(static_cast<unsigned char>(v.back())) &&
           v.find("..") == std::string::npos && v.find_first_not_of("0123456789.") == std::string::npos;
  };
  if (!dotted(needs) || !dotted(here)) return Fits::kUnknown;
  return compare_versions(here, needs) >= 0 ? Fits::kYes : Fits::kTooOld;
}

std::string too_old_words(const std::string& version, const std::string& needs, const std::string& here, Platform p) {
  std::string n = needs;
  while (n.size() > 2 && n.compare(n.size() - 2, 2, ".0") == 0) n.resize(n.size() - 2);  // "macOS 13"
  const std::string start = "Version " + version + " of the " + sdlfe::family::get().launcher + " needs ";
  const std::string end = " You keep this version, and it goes on updating your games.";
  if (p == Platform::kMac) return start + "macOS " + n + " or newer, and this Mac has " + here + "." + end;
  if (p == Platform::kWindows) return start + "a newer Windows than this computer has." + end;
  return start + "a newer Linux than this computer has (glibc " + n + ", and this is " + here + ")." + end;
}

const Asset* platform_asset(const Release& r, Platform p) {
  if (!r.next.empty())
    return next_named(r, p == Platform::kWindows ? "windows-setup.exe" : p == Platform::kLinux ? "linux.AppImage"
                         : mac_arm64()           ? "mac-arm64.dmg"
                                                 : "mac-intel.dmg");
  return p == Platform::kWindows ? self_named(r, "Setup-", ".exe")
         : p == Platform::kMac   ? self_named(r, "", "-mac.dmg")
                                 : self_named(r, "", "-x86_64.AppImage");
}

const Asset* portable_zip(const Release& r) { return r.next.empty() ? self_named(r, "", "-win64.zip") : next_named(r, "windows.zip"); }

const char* platform_package_words(Platform p) {
  return p == Platform::kWindows ? "the Windows Setup" : p == Platform::kMac ? "the Mac app (.dmg)" : "the Linux AppImage";
}


bool swap_in(const std::string& fresh, const std::string& target, std::string* error, const std::string& kept) {
  return rekit::swap_in(fresh, target, "Contents/MacOS/" + sdlfe::family::get().program, error, {}, kept);
}

std::string plain_version(const std::string& tag) {
  return tag.size() > 1 && tag[0] == 'v' && std::isdigit(static_cast<unsigned char>(tag[1])) ? tag.substr(1) : tag;
}

Verdict judge(const std::string& current, const std::string& json, const std::string& fetch_error) {
  return judge(current, std::vector<Answer>{{json, fetch_error}}, this_platform());
}

Verdict judge(const std::string& current, const std::vector<Answer>& answers) { return judge(current, answers, this_platform()); }

Homes read_homes(const std::vector<Answer>& answers) {
  Homes h;
  for (const Answer& a : answers) {
    std::vector<Release> some;
    std::string error;
    if (a.json.empty()) {
      if (!h.failed) h.failed = &a;
    } else if (!parse_releases(a.json, &some, &error)) {
      if (!h.failed) h.failed = &a, h.parse_error = error;
    } else {
      ++h.read;
      for (Release& r : some) r.unsigned_sums = a.unsigned_sums, h.releases.push_back(std::move(r)), h.first.push_back(a.download_first);
    }
  }
  return h;
}

Release with_homes(const Homes& h, const std::string& tag, const std::function<bool(const Release&)>& usable) {
  std::vector<size_t> order;
  for (bool first : {true, false})
    for (size_t i = 0; i < h.releases.size(); ++i)
      if (h.first[i] == first && h.releases[i].tag == tag && !h.releases[i].draft && !h.releases[i].prerelease) order.push_back(i);
  Release out;
  size_t base = h.releases.size();
  for (size_t i : order)
    if (usable(h.releases[i])) {
      base = i, out = h.releases[i];
      break;
    }
  if (base == h.releases.size()) return {};
  out.first_home = h.first[base];
  out.other_homes.clear(), out.other_unsigned_sums.clear();
  for (size_t i : order)
    if (i != base && !h.releases[i].assets.empty())
      out.other_homes.push_back(h.releases[i].assets), out.other_unsigned_sums.push_back(h.releases[i].unsigned_sums);
  return out;
}

Verdict judge(const std::string& current, const std::vector<Answer>& answers, Platform p) {
  Verdict v;
  const Homes h = read_homes(answers);
  if (h.read == 0) {
    if (!h.failed) v.words = "Could not check for updates.";
    else if (!h.parse_error.empty()) v.words = "Could not check for updates: " + h.parse_error + ".";
    else
      v.words = "Could not check for updates" + (h.failed->fetch_error.empty() ? std::string(".") : ": " + h.failed->fetch_error + ".") +
                " Is this computer online?";
    return v;
  }
  const Release* newest = newest_package(h.releases, p);
  if (!newest) {
    v.words = "Could not check for updates: no release of " + sdlfe::family::get().product + " was found.";
    return v;
  }
  v.release = with_homes(h, newest->tag, [p](const Release& r) { return platform_asset(r, p) != nullptr; });
  v.notes = collect_notes(h.releases, [p](const Release& r) { return package_tag(r.tag) && platform_asset(r, p) != nullptr; });
  if (numbers(current).empty() || compare_versions(newest->tag, current) > 0) {
    v.kind = Verdict::kNewer;
    v.words = sdlfe::family::get().product + " " + plain_version(newest->tag) + " is out (this is " + plain_version(current) + ").";
  } else {
    v.kind = Verdict::kUpToDate;
    v.words = "This is the newest " + sdlfe::family::get().product + " (" + plain_version(current) + ").";
  }
  return v;
}

}  // namespace upgrades::update
