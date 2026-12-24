#include "window/cef/sandbox_linux.h"

#include <sched.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>

namespace rekit::window {

std::string sandbox_refused() {
  const pid_t p = fork();
  if (p == 0) _exit(unshare(CLONE_NEWUSER) ? 1 : unshare(CLONE_NEWPID | CLONE_NEWNET) ? 2 : 0);
  int s = 0;
  while (p > 0 && waitpid(p, &s, 0) < 0 && errno == EINTR) {}
  if (p < 0 || !WIFEXITED(s)) return "the check for it couldn't run";
  return WEXITSTATUS(s) == 0 ? "" : WEXITSTATUS(s) == 1 ? "this system refuses user namespaces" : "this system gives a user namespace no rights (AppArmor)";
}

}  // namespace rekit::window
