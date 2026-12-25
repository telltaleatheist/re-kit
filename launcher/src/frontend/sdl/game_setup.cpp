#include "frontend/sdl/game_setup.h"

#include "frontend/sdl/family.h"
#include "frontend/sdl/family_games.h"
#include "frontend/sdl/sdl_update.h"
#include "rekit/portable.h"

#include <SDL3/SDL.h>

#include <cstdio>
#include <filesystem>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace sdlfe::games {

bool setup_stand_ins() {
  const char* e = sdlfe::family::env("GAME_APP_IDS");
  return e && *e;
}

std::vector<std::string> setup_ids(u::Game g) {
  const std::string key = u::game_info(g).key;
  if (setup_stand_ins()) {
    const std::string all = std::string(";") + sdlfe::family::env("GAME_APP_IDS") + ";";
    const size_t at = all.find(";" + key + "=");
    if (at == std::string::npos) return {};
    const size_t from = at + key.size() + 2;
    return {"{" + all.substr(from, all.find(';', from) - from) + "}_is1"};
  }
  for (const sdlfe::family::GamePlace& p : sdlfe::family::game_places())
    if (p.key == key) return p.setups;
  return {};
}

std::vector<SetupCopy> registered(const std::string& id) {
  std::vector<SetupCopy> out;
#if defined(_WIN32)
  const std::wstring key = fs::u8path("Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\" + id).wstring();
  for (HKEY hive : {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE})
    for (DWORD view : {static_cast<DWORD>(KEY_WOW64_64KEY), static_cast<DWORD>(KEY_WOW64_32KEY)}) {
      wchar_t buf[2048];
      DWORD size = sizeof buf;
      if (RegGetValueW(hive, key.c_str(), L"InstallLocation", RRF_RT_REG_SZ | view, nullptr, buf, &size) != ERROR_SUCCESS) continue;
      std::string dir = fs::path(buf).u8string();
      while (dir.size() > 3 && (dir.back() == '\\' || dir.back() == '/')) dir.pop_back();
      if (!dir.empty()) out.push_back({dir, hive == HKEY_LOCAL_MACHINE});
    }
#else
  (void)id;
#endif
  return out;
}

SetupCopy setup_copy(u::Game g, const std::string& prog, bool system, const Registered& look) {
  std::error_code ec;
  if (!system || prog.empty() || rekit::portable().on || !fs::is_regular_file(fs::u8path(prog), ec)) return {};
  const std::vector<std::string> ids = setup_ids(g);
  if (ids.empty()) return {};
  // The newest Setup's AppId alone: an older one's (MechWarrior 3's, shared with the launcher) isn't the one it replaces.
  const fs::path in = fs::u8path(prog).parent_path();
  for (const SetupCopy& c : look(ids.front()))
    if (fs::is_directory(fs::u8path(c.dir), ec) && fs::equivalent(fs::u8path(c.dir), in, ec)) return c;
  return {};
}

std::vector<std::string> setup_args(const SetupCopy& copy) {
  // /SILENT: its progress window, so Windows' question about an all-users copy has a window behind it.
  return {"/SILENT", "/SUPPRESSMSGBOXES", "/NORESTART", "/NOCLOSEAPPLICATIONS", copy.all_users ? "/ALLUSERS" : "/CURRENTUSER", "/DIR=" + copy.dir};
}

const u::Asset* setup_asset(u::Game g, const u::Release& r) {
  const std::string& pattern = u::catalog_game(g).windows_setup;
  return pattern.empty() ? nullptr : u::release_asset(r, {rekit::release_file_name(pattern, r.tag)});
}

Done run_setup(UpdateFile* file, u::Game g, const std::string& tag, const std::string& prog, const SetupCopy& copy, const Progress& progress,
               std::atomic<bool>* by_itself) {
  Done d;
  d.game = g;
  const std::string name = u::game_info(g).name, want = u::game_version(tag);
  if (program_running(prog)) return d.words = "Nothing was changed: " + name + " is running. Close it and try again.", d;
  const std::string step = name + "'s own Setup is updating it" + (copy.all_users ? ". Windows asks for your permission" : "");
  if (progress && !progress(1, step)) return d.cancelled = true, d.words = "Canceled.", d;
  const std::vector<std::string> args = setup_args(copy);
  std::vector<const char*> argv{file->path.c_str()};
  std::string line;
  for (const std::string& a : args) argv.push_back(a.c_str()), line += " " + a;
  argv.push_back(nullptr);
  std::printf(REKIT_LOG "launcher: games: %s: its own Setup runs: %s%s\n", u::game_info(g).key, file->path.c_str(), line.c_str());
  const SDL_PropertiesID props = SDL_CreateProperties();
  SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data());
  SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
  SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_NULL);
  SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_NULL);
  SDL_Process* p = create_process(props);
  SDL_DestroyProperties(props);
  if (!p) {
    std::printf(REKIT_LOG "launcher: games: %s: its Setup did not start: %s\n", u::game_info(g).key, SDL_GetError());
    return d.words = "Nothing was changed: " + name + "'s Setup could not be started.", d;
  }
  if (by_itself) *by_itself = true;
  int code = 0;
  while (!SDL_WaitProcess(p, false, &code)) {
    if (progress && !progress(1, step)) {
      SDL_DestroyProcess(p);  // the wait only: it runs on, from its file
      file->path.clear();
      std::printf(REKIT_LOG "launcher: games: %s: stopped waiting for its Setup, which goes on\n", u::game_info(g).key);
      return d.cancelled = true, d.words = name + "'s Setup goes on by itself; look again in a moment.", d;
    }
    SDL_Delay(50);
  }
  SDL_DestroyProcess(p);
  const std::string now = identify(prog, g, true);
  std::printf(REKIT_LOG "launcher: games: %s: its Setup ended with code %d; the copy says %s\n", u::game_info(g).key, code, now.empty() ? "nothing" : now.c_str());
  if (code == 0 && !now.empty() && u::compare_game(now, tag) == 0) {
    d.ok = true, d.program = prog, d.github = file->github, d.words = name + " is updated to " + want + ".";
    return d;
  }
  const std::string have = now.empty() ? " Its program doesn't answer now: download its Setup from its page and run it."
                                       : " You have version " + u::game_version(now) + ".";
  // Inno Setup's 1 and 2: ended before it changed anything (a "No" to Windows' question among them).
  if (code == 1 || code == 2)
    d.words = name + " was not updated: its Setup ended before it began." + (copy.all_users ? " If Windows asks for permission, answer Yes." : "") + have;
  else
    d.words = name + " was not updated: its Setup did not finish." + have;
  return d;
}

}  // namespace sdlfe::games
