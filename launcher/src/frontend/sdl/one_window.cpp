#include "frontend/sdl/one_window.h"

#include <SDL3/SDL.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <unistd.h>
#endif

#include <cstdio>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;
namespace sdlfe {
namespace {
constexpr Uint64 kAnswerMs = 8000;   // the first looks at least once a second
constexpr Uint64 kEndingMs = 60000;  // one that ends: its work stopped, its last page gone
constexpr int kStaleS = 120;         // left by a start that was killed
constexpr char kCome[] = "come-";

fs::path in(const std::string& folder) { return fs::u8path(folder) / core::Locks::kFolder; }
fs::path state(const std::string& folder) { return in(folder) / "window.txt"; }  // beside window.lock, and true only while that is held

void say(const std::string& folder, const char* what) {
  std::ofstream(state(folder), std::ios::binary | std::ios::trunc) << what;
}

bool ending(const std::string& folder) {
  std::ifstream f(state(folder), std::ios::binary);
  std::string s;
  return std::getline(f, s) && s == "ending";
}
}  // namespace

long process() {
#if defined(_WIN32)
  return static_cast<long>(GetCurrentProcessId());
#else
  return static_cast<long>(getpid());
#endif
}

Only only_launcher(core::Locks* locks, const Came& what) {
  const std::string folder = locks->folder();
  std::error_code ec;
  const fs::path ask = in(folder) / (kCome + std::to_string(process()) + ".txt"), half = in(folder) / ("half-" + std::to_string(process()) + ".txt");
  bool asked = false;
  for (const Uint64 since = SDL_GetTicks();;) {
    if (locks->only_window(asked ? 100 : 0)) {
      if (asked) fs::remove(ask, ec), std::printf(REKIT_LOG "launcher: the one before it has ended: %.1f s waited\n", static_cast<double>(SDL_GetTicks() - since) / 1000);
      return say(folder, "open"), Only::kFirst;
    }
    if (!asked) {
#if defined(_WIN32)
      AllowSetForegroundWindow(ASFW_ANY);  // the player started this one: its right to the front is for the first's window
#endif
      {
        std::ofstream f(half, std::ios::binary | std::ios::trunc);
        for (const std::string& g : what.games) f << "play=" << g << "\n";
        f << "end\n";
      }
      fs::rename(half, ask, ec);
      if (ec) return std::printf(REKIT_LOG "launcher: the other launcher can't be asked: %s\n", ec.message().c_str()), Only::kNoAnswer;
      asked = true;
    } else if (!fs::exists(ask, ec) && !ec) {
      return Only::kHanded;
    }
    if (SDL_GetTicks() - since > (ending(folder) ? kEndingMs : kAnswerMs)) {
      if (!fs::remove(ask, ec) && !ec) return Only::kHanded;  // taken just now
      return Only::kNoAnswer;
    }
  }
}

std::vector<Came> others_came(const std::string& folder) {
  std::vector<Came> all;
  std::error_code ec;
  for (fs::directory_iterator it(in(folder), ec), end; !ec && it != end; it.increment(ec)) {
    if (it->path().filename().string().rfind(kCome, 0) != 0) continue;
    std::error_code no;
    const auto age = fs::file_time_type::clock::now() - fs::last_write_time(it->path(), no);
    const bool stale = !no && age > std::chrono::seconds(kStaleS);
    Came came;
    {
      std::ifstream f(it->path(), std::ios::binary);
      for (std::string line; std::getline(f, line);)
        if (line.rfind("play=", 0) == 0) came.games.push_back(line.substr(5));
    }
    if (fs::remove(it->path(), no) && !stale) all.push_back(std::move(came));  // else it took it back
  }
  return all;
}

void say_ending(const std::string& folder) { say(folder, "ending"); }

}  // namespace sdlfe
