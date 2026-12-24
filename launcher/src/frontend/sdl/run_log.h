#pragma once
// mw3.log (ours, not original code; docs/program.md, The log): everything mw3
// prints, on stdout and stderr, copied to <write dir>/mw3.log, made new each
// start; the last start's is kept as mw3.old.log, so a crash's log survives
// the restart a player makes before reporting it.
#include <memory>
#include <string>

namespace sdlfe {

// stdout and stderr that lead nowhere (a pipe whose reader has gone, one closed): /dev/null instead, so the next line
// can't end the program (SIGPIPE; BT-199: launchers 2.5.4 and 2.6.0 start their update with their own log's pipe).
// First in main. Nothing on Windows; the signal's own setting is left as it was, for the programs started here.
void live_output();

class RunLog {
 public:
  // The log in `dir`; false (and no log) when it cannot be made. The console
  // keeps every line as before.
  RunLog();
  bool open(const std::string& dir, const std::string& name = "mw3");  // <name>.log, <name>.old.log
  ~RunLog();  // the last lines written, the console's own handles back
  const std::string& path() const { return path_; }
  // Around an execv: the console's own handles back and every line in the log; taken again when the execv failed.
  static void hand_over();
  static void take_back();
  // For a build whose own data is wrong: the lines before it in the log and on the console, then _Exit, no crash report.
  [[noreturn]] static void end(int code);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
  std::string path_;
};

}  // namespace sdlfe
