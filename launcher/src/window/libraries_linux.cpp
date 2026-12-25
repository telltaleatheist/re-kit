#include "window/libraries_linux.h"

#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <sstream>

namespace rekit::window {
namespace {

// "\tlibnss3.so => not found", each name once.
std::vector<std::string> not_found(const std::string& program, const std::string& path) {
  std::vector<std::string> env{"LD_TRACE_LOADED_OBJECTS=1", "LD_LIBRARY_PATH=" + path};
  for (char** e = environ; *e; ++e)
    if (std::strncmp(*e, "LD_", 3) != 0) env.emplace_back(*e);
  std::vector<char*> envp, argv{const_cast<char*>(program.c_str()), nullptr};
  for (std::string& e : env) envp.push_back(e.data());
  envp.push_back(nullptr);
  int out[2];
  if (pipe2(out, O_CLOEXEC)) return {};
  posix_spawn_file_actions_t files;
  posix_spawn_file_actions_init(&files);
  posix_spawn_file_actions_adddup2(&files, out[1], 1);
  posix_spawn_file_actions_addopen(&files, 2, "/dev/null", O_WRONLY, 0);
  pid_t p = 0;
  const bool ran = posix_spawn(&p, program.c_str(), &files, nullptr, argv.data(), envp.data()) == 0;
  posix_spawn_file_actions_destroy(&files);
  close(out[1]);
  std::string said;
  char b[4096];
  for (ssize_t n; ran && ((n = read(out[0], b, sizeof b)) > 0 || (n < 0 && errno == EINTR));)
    if (n > 0) said.append(b, static_cast<size_t>(n));
  close(out[0]);
  while (ran && waitpid(p, nullptr, 0) < 0 && errno == EINTR) {}
  std::vector<std::string> names;
  std::istringstream lines(said);
  for (std::string l; std::getline(lines, l);) {
    const size_t at = l.find(" => not found"), from = l.find_first_not_of(" \t");
    if (at == std::string::npos || from >= at) continue;
    const std::string name = l.substr(from, at - from);
    if (name.find('/') == std::string::npos && std::find(names.begin(), names.end(), name) == names.end()) names.push_back(name);
  }
  return names;
}

std::string joined(const std::string& a, const std::string& b) { return a.empty() || b.empty() ? a + b : a + ":" + b; }
}  // namespace

Libraries find_libraries(const std::string& program) {
  Libraries l;
  const char* const given = std::getenv("LD_LIBRARY_PATH");
  const std::string own = given ? given : "";
  const std::filesystem::path packed = std::filesystem::path(program).parent_path() / "libraries";
  for (;;) {  // one of the package's may need another
    l.missing = not_found(program, joined(l.path, own));
    bool more = false;
    for (const std::string& name : l.missing) {
      const std::string folder = (packed / name).string();
      std::error_code ec;
      if (!std::filesystem::exists(folder + "/" + name, ec) || (":" + l.path + ":").find(":" + folder + ":") != std::string::npos) continue;
      l.path = joined(l.path, folder), more = true;
    }
    if (!more) break;
  }
  l.path = joined(l.path, own);
  return l;
}

}  // namespace rekit::window
