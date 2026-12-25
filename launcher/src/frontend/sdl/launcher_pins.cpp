#include "frontend/sdl/launcher_pins.h"
#include "frontend/sdl/family.h"

#if defined(_WIN32)
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <system_error>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <shlobj.h>
#include <shobjidl.h>
#endif

namespace sdlfe::pins {

namespace {
// Windows paths compare without case (ASCII is enough: the program's own name and the folders a Setup picks).
std::string lower(std::string s) {
  for (char& c : s)
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  return s;
}
std::string slashes(std::string s) {
  for (char& c : s)
    if (c == '/') c = '\\';
  return s;
}
}  // namespace

bool needs_repoint(const std::string& target, bool target_exists, Root root, const std::string& own_exe) {
  if (target.empty() || own_exe.empty() || target_exists || root != Root::local) return false;
  const std::string t = lower(slashes(target));
  if (t.rfind("\\\\", 0) == 0) return false;  // a share (or \\?\): never judged from here
  const size_t cut = t.find_last_of('\\');
  if ((cut == std::string::npos ? t : t.substr(cut + 1)) != sdlfe::family::get().program + ".exe") return false;
  return t != lower(slashes(own_exe));
}

#if defined(_WIN32)
namespace fs = std::filesystem;
namespace {
std::string narrow(const wchar_t* w) { return fs::path(w).u8string(); }

// A shortcut's icon as stored (GetIconLocation gives it unexpanded and as written: %LOCALAPPDATA%, '/' and all),
// as a path to compare with its target (GetPath gives that expanded, with '\\').
std::string icon_path(const wchar_t* icon) {
  wchar_t full[MAX_PATH * 4] = {};
  const DWORD n = ExpandEnvironmentStringsW(icon, full, MAX_PATH * 4);
  return lower(slashes(narrow(n > 0 && n <= MAX_PATH * 4 ? full : icon)));
}

// One shortcut: repointed when needs_repoint. Never Resolve: it would search the disk for a moved target itself.
bool repoint_one(const fs::path& lnk, const std::string& own_exe) {
  IShellLinkW* link = nullptr;
  if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, reinterpret_cast<void**>(&link))))
    return false;
  bool changed = false;
  IPersistFile* file = nullptr;
  if (SUCCEEDED(link->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&file)))) {
    wchar_t target[MAX_PATH * 4] = {};
    wchar_t icon[MAX_PATH * 4] = {};
    int icon_index = 0;
    if (SUCCEEDED(file->Load(lnk.wstring().c_str(), STGM_READWRITE)) &&
        SUCCEEDED(link->GetPath(target, MAX_PATH * 4, nullptr, 0))) {
      std::error_code ec;
      const std::string old = narrow(target);
      const Root root = root_of(old);  // first: an absent drive is never asked about the file
      if (needs_repoint(old, root == Root::local && fs::exists(fs::path(target), ec), root, own_exe)) {
        const fs::path to = fs::u8path(own_exe);
        link->SetPath(to.wstring().c_str());
        link->SetWorkingDirectory(to.parent_path().wstring().c_str());
        if (SUCCEEDED(link->GetIconLocation(icon, MAX_PATH * 4, &icon_index)) && icon_path(icon) == lower(slashes(old)))
          link->SetIconLocation(to.wstring().c_str(), icon_index);
        changed = SUCCEEDED(file->Save(nullptr, TRUE));
        std::printf(REKIT_LOG "launcher: taskbar pin %s %s (it went to %s, which is gone)\n", lnk.filename().u8string().c_str(),
                    changed ? "now goes to this launcher" : "could not be changed", old.c_str());
      }
    }
    file->Release();
  }
  link->Release();
  return changed;
}
}  // namespace

Root root_of(const std::string& target) {
  const std::string t = slashes(target);
  if (t.rfind("\\\\", 0) == 0) return Root::remote;
  if (t.size() < 2 || t[1] != ':') return Root::absent;  // not a drive path: nothing to judge by
  const wchar_t drive[] = {static_cast<wchar_t>(t[0]), L':', L'\\', 0};
  switch (GetDriveTypeW(drive)) {
    case DRIVE_FIXED: case DRIVE_REMOVABLE: case DRIVE_CDROM: case DRIVE_RAMDISK: return Root::local;
    case DRIVE_REMOTE: return Root::remote;
    default: return Root::absent;  // DRIVE_NO_ROOT_DIR, DRIVE_UNKNOWN
  }
}

int repoint_missing(const std::string& dir, const std::string& own_exe) {
  std::error_code ec;
  const fs::path folder = fs::u8path(dir);
  if (dir.empty() || !fs::is_directory(folder, ec)) return 0;
  // COM may be up already (SDL, another apartment): then used as it is, and left up.
  const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  int n = 0;
  for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
    std::error_code ec2;
    if (lower(it->path().extension().u8string()) == ".lnk" && it->is_regular_file(ec2) && repoint_one(it->path(), own_exe)) ++n;
  }
  if (SUCCEEDED(init)) CoUninitialize();
  return n;
}

std::string start_dir() {
  if (const char* d = sdlfe::family::env("PINS_DIR")) return d;
  if (const char* id = sdlfe::family::env("LAUNCHER_APP_ID"); id && *id) return std::string();  // a twin: no real pins
  PWSTR roaming = nullptr;
  std::string dir;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &roaming)))
    dir = (fs::path(roaming) / L"Microsoft" / L"Internet Explorer" / L"Quick Launch" / L"User Pinned" / L"TaskBar").u8string();
  CoTaskMemFree(roaming);
  return dir;
}
#else
Root root_of(const std::string&) { return Root::local; }
int repoint_missing(const std::string&, const std::string&) { return 0; }
std::string start_dir() { return std::string(); }
#endif

}  // namespace sdlfe::pins
