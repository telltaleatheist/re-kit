#include "core/runs.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <utility>

#include "frontend/sdl/log_start.h"

namespace sdlfe::core {
namespace fs = std::filesystem;

namespace {
// The last n lines with words in a file (its last 64 KB), oldest first.
std::vector<std::string> last_lines(const std::string& path, size_t n) {
  std::ifstream in(path, std::ios::binary);
  in.seekg(0, std::ios::end);
  const std::streamoff size = in.tellg();
  if (!in || size <= 0) return {};
  const std::streamoff from = std::max<std::streamoff>(0, size - 65536);
  in.seekg(from);
  std::string text(static_cast<size_t>(size - from), '\0');
  in.read(&text[0], static_cast<std::streamsize>(text.size()));
  std::vector<std::string> lines;
  size_t at = 0;
  while (at < text.size()) {
    size_t end = text.find('\n', at);
    if (end == std::string::npos) end = text.size();
    std::string line = text.substr(at, end - at);
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
    if (!line.empty()) lines.push_back(line);
    at = end + 1;
  }
  if (from > 0 && !lines.empty()) lines.erase(lines.begin());  // cut in the middle
  if (lines.size() > n) lines.erase(lines.begin(), lines.end() - static_cast<std::ptrdiff_t>(n));
  return lines;
}

void drop_ready_files(const RunAsk& ask) {
  if (ask.ready_file.empty()) return;
  std::error_code ec;
  fs::remove(ask.ready_file, ec), fs::remove(ask.ready_file + ".status", ec);
}

std::string line_of(const std::vector<std::string>& args) {
  std::string out;
  for (const std::string& a : args) out += (out.empty() ? "" : " ") + a;
  return out;
}
}  // namespace

bool Runs::start(RunAsk ask) {
  if (ask.game < 0 || running(ask.game)) return false;
  const bool signals = ask.kind == RunAsk::kSignals;
  Run r;
  drop_ready_files(ask);
  r.began = do_.now_ms(), r.since = fs::file_time_type::clock::now();
  std::string why;
  r.program = do_.start(ask, &why);
  const std::string line = line_of(ask.args), to = ask.output.empty() ? "" : ", its output to " + ask.output;
  if (!r.program) {
    const std::string words = ask.name + " did not start: " + why;
    if (signals) std::printf("%s: %s (%s)\n", program_.c_str(), words.c_str(), line.c_str());
    else std::printf(REKIT_LOG "launcher: %s\n", words.c_str());
    on_.said(words, false);
    return false;
  }
  // FIX (A), playtest W4 (sdl_focus.h): the game's window may come to the front over ours (Windows gives the
  // foreground only to a process the foreground one allows), so it starts with the keyboard and the mouse.
  const bool front = do_.let_to_front(r.program);
  if (signals) std::printf("%s: started %s%s\n", program_.c_str(), line.c_str(), front ? " (it may take the foreground)" : "");
  else if (ask.kind == RunAsk::kConfigure) std::printf(REKIT_LOG "launcher: configure %s: %s started%s\n", ask.key.c_str(), line.c_str(), to.c_str());
  else std::printf(REKIT_LOG "launcher: %s started%s\n", ask.name.c_str(), to.c_str());
  r.ready = !signals;
  on_.said(signals ? "Starting " + ask.name + "..." : ask.kind == RunAsk::kConfigure ? "The settings window is open." : ask.name + " is running.", true);
  r.ask = std::move(ask);
  const int game = r.ask.game;
  runs_[game] = std::move(r);
  return true;
}

bool Runs::any() const {
  for (const Run& r : runs_)
    if (r.program) return true;
  return false;
}

bool Runs::any_starting() const {
  for (const Run& r : runs_)
    if (r.program && !r.ready) return true;
  return false;
}

void Runs::look() {
  for (int i = 0; i < runs_.size(); ++i) {
    Run& r = runs_[i];
    if (!r.program) continue;
    int code = 0;
    if (do_.ended(r.program, &code)) {
      over(i, code);
      continue;
    }
    if (r.ready) continue;
    std::error_code ec;
    const double at = ms(r);
    if (fs::exists(r.ask.ready_file, ec)) {
      std::printf("%s: the game's first frame %.0f ms after %s was started: the launcher stays open\n", program_.c_str(), at, r.ask.name.c_str());
      drop_ready_files(r.ask);
      r.ready = true;
      on_.said(r.ask.name + " is running.", true), on_.changed();
      continue;
    }
    // What the game says it is doing before its first frame (its first start's movie import, sdl_child.h), read four
    // times a second: said instead of the wait.
    if (at - r.words_read >= 250.0) {
      r.words_read = at;
      std::ifstream in(r.ask.ready_file + ".status");
      std::string line;
      std::getline(in, line);
      if (!line.empty() && line != r.words) {
        r.words = line;
        std::printf("%s: the game says: %s\n", program_.c_str(), line.c_str());
        on_.said(line, true), on_.changed();
      }
    }
    if (!r.slow && r.words.empty() && at > do_.slow_ms()) {
      r.slow = true;
      std::printf("%s: no first frame from the game after %.0f s: the launcher stays\n", program_.c_str(), do_.slow_ms() / 1000.0);
      on_.said(r.ask.name + " has not shown a picture yet: still waiting (see mw3.log).", false), on_.changed();
    }
  }
}

void Runs::over(int game, int code) {
  const Run r = std::exchange(runs_[game], Run());
  RunEnd e;
  e.ask = r.ask, e.code = code, e.seconds = ms(r) / 1000;
  const std::string& name = r.ask.name;
  const bool signals = r.ask.kind == RunAsk::kSignals, configure = r.ask.kind == RunAsk::kConfigure;
  drop_ready_files(r.ask);
  if (code == kStartedAgainExit && signals) {  // Windows, into or out of a MODS campaign (sdl_restart.h)
    std::printf("%s: %s started itself again after %.1f s (the game goes on, no longer watched)\n", program_.c_str(), name.c_str(), e.seconds);
    e.again = true, e.words = name + " started itself again: it runs on, but its panel can't follow it.";
    return on_.ended(e);
  }
  if (configure) std::printf(REKIT_LOG "launcher: configure %s: exit %d\n", r.ask.key.c_str(), code);
  else if (!signals) std::printf(REKIT_LOG "launcher: %s exited (%d)\n", name.c_str(), code);
  else std::printf("%s: %s exited (%d) after %.1f s\n", program_.c_str(), name.c_str(), code, e.seconds);
  if (code < 0 && r.ask.in_our_mount) on_.crashed(r.ask, code, false);  // the game's own box is off while we watch
  // Its last lines into our log. Failed at its start (one that signals: before its first frame): its last line said,
  // theirs from this run's log (2026-11-28: "closed with an error (1): see its log" said nothing of why).
  const std::vector<std::string> said = signals || r.ask.output.empty() ? std::vector<std::string>() : last_lines(r.ask.output, 40);
  if (!said.empty()) std::printf(REKIT_LOG "launcher: %s's last lines (%s):\n", name.c_str(), r.ask.output.c_str());
  for (const std::string& l : said) std::printf("  | %s\n", l.c_str());
  e.at_start = code != 0 && !configure && (signals ? !r.ready : e.seconds < kAtStartSeconds);
  std::string why = said.empty() ? std::string() : said.back();
  std::error_code ec;
  if (e.at_start && signals && !r.ask.log.empty() && fs::last_write_time(r.ask.log, ec) >= r.since && !ec)
    if (const std::vector<std::string> last = last_lines(r.ask.log, 1); !last.empty()) why = last.back();
  if (why.size() > 200) why = why.substr(0, 197) + "...";
  if (e.at_start && !why.empty()) e.words = name + " stopped at its start: " + why;
  else if (code != 0) e.words = name + " " + do_.exit_words(code) + (signals ? ": see mw3.log." : ": see its log.");  // the code: "exited (N)" above
  else if (!configure && r.ready) e.words = name + " closed.";
  on_.ended(e);
}

// FIX (A): an AppImage unmounts when its first process (this) ends, with the game still paging its code and libraries
// from there: it would die when it reaches a page not yet read, after the intro (mw3-re's docs/linux.md, Packaging).
void Runs::leave(const std::function<void()>& hide) {
  for (Run& at : runs_) {
    if (!at.program) continue;
    const Run r = std::exchange(at, Run());
    if (!r.ask.in_our_mount) continue;
    hide();
    std::fflush(stdout);  // a long wait: the log has this far
    const int code = do_.wait(r.program);
    std::printf("%s: %s exited (%d) after %.1f s\n", program_.c_str(), r.ask.name.c_str(), code, ms(r) / 1000);
    std::fflush(stdout);
    if (code < 0) on_.crashed(r.ask, code, true);
  }
}

}  // namespace sdlfe::core
