// Linux: the window is a program of its own, on the other end of a pair of sockets.
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <thread>
#include <vector>

#include "window/libraries_linux.h"
#include "window/link.h"

namespace rekit::window {
namespace {

class ProgramLink : public Link {
 public:
  ~ProgramLink() override {
    if (pid_ <= 0) return;
    if (failed) kill(pid_, SIGKILL), reap(0), shutdown(socket_, SHUT_RDWR);
    out_.end();
    writer_.join();                // what was said last is sent first; a window that takes nothing: the socket's time limit
    shutdown(socket_, SHUT_WR);    // the window ends when nothing more can come
    for (int i = 0; i < 300 && !gone_; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10)), reap(WNOHANG);
    if (!gone_) kill(pid_, SIGKILL), reap(0);
    shutdown(socket_, SHUT_RDWR);
    reader_.join();
    close(socket_);
  }

  bool start(const Options& o, Queue* in, std::string* words) override {
    const Libraries libraries = find_libraries(o.program);
    if (!libraries.missing.empty()) {
      code = "libraries", words->clear();
      for (const std::string& l : libraries.missing) *words += (words->empty() ? "" : ", ") + l;
      return false;
    }
    std::vector<std::string> env;
    for (char** e = environ; *e; ++e)
      if (std::strncmp(*e, "LD_LIBRARY_PATH=", 16) != 0) env.emplace_back(*e);
    if (!libraries.path.empty()) env.push_back("LD_LIBRARY_PATH=" + libraries.path);
    std::vector<char*> envp;
    for (std::string& e : env) envp.push_back(e.data());
    envp.push_back(nullptr);
    int two[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, two)) return *words = std::string("no pair of sockets: ") + std::strerror(errno), false;
    const std::string link = "--launcher-link=3";
    const char* const args[] = {o.program.c_str(), link.c_str(), nullptr};
    int told[2];  // why it couldn't be started, or nothing
    if (pipe2(told, O_CLOEXEC)) return close(two[0]), close(two[1]), *words = std::strerror(errno), false;
    const pid_t p = fork();
    if (p == 0) {  // only calls that are safe here
      sigset_t none;
      sigemptyset(&none), sigprocmask(SIG_SETMASK, &none, nullptr);
      const int zero = open("/dev/null", O_RDONLY);
      if (zero >= 0) dup2(zero, 0);
      if (told[1] == 3) told[1] = dup(told[1]), fcntl(told[1], F_SETFD, FD_CLOEXEC);
      if (two[1] == 3) fcntl(3, F_SETFD, 0);
      else dup2(two[1], 3);
      syscall(SYS_close_range, 4u, ~0u, 4u /* CLOSE_RANGE_CLOEXEC */);  // the launcher's open files stay its own; an old Linux goes without
      execve(args[0], const_cast<char* const*>(args), envp.data());
      const int e = errno;
      (void)!write(told[1], &e, sizeof e);
      _exit(127);
    }
    close(two[1]), close(told[1]);
    int e = 0;
    const bool bad = p < 0 || read(told[0], &e, sizeof e) == sizeof e;
    close(told[0]);
    if (bad) {
      if (p > 0) waitpid(p, nullptr, 0);
      return close(two[0]), *words = std::string("the window can't be started: ") + std::strerror(p < 0 ? errno : e), false;
    }
    pid_ = p, socket_ = two[0], in_ = in;
    const timeval limit{3, 0};
    setsockopt(socket_, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof limit);
    reader_ = std::thread([this] { read_all(); });
    writer_ = std::thread([this] { write_all(); });
    return true;
  }

  bool send(std::string line, const std::string& key) override { return out_.push(std::move(line) + "\n", key); }
  void wait(int ms) override { in_->wait(ms); }

 private:
  void reap(int how) {
    if (!gone_ && waitpid(pid_, nullptr, how) == pid_) gone_ = true;
  }
  void read_all() {
    Lines lines(kLongestToLauncher);
    char b[65536];
    for (;;) {
      const ssize_t n = recv(socket_, b, sizeof b, 0);
      if (n < 0 && errno == EINTR) continue;
      if (n <= 0) break;  // half a line at the end is nothing
      bool room = true;
      if (!lines.feed({b, static_cast<size_t>(n)}, [&](std::string l) { room = room && in_->push(std::move(l)); }) || !room) {
        in_->end("failed protocol the window said too much");
        break;
      }
    }
    in_->end();
  }
  void write_all() {
    for (std::string l;;) {
      if (!out_.take(&l)) {
        if (out_.ended()) return;
        out_.wait(-1);
        continue;
      }
      for (size_t at = 0; at < l.size();) {
        const ssize_t n = ::send(socket_, l.data() + at, l.size() - at, MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0 && out_.ended()) return;                                  // closing: it had its three seconds
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) continue;    // it takes nothing for now: the queue says when that is too long
        if (n <= 0) return;
        at += static_cast<size_t>(n);
      }
    }
  }

  pid_t pid_ = -1;
  int socket_ = -1;
  bool gone_ = false;
  Queue* in_ = nullptr;
  Queue out_;
  std::thread reader_, writer_;
};
}  // namespace

std::unique_ptr<Link> make_link() { return std::make_unique<ProgramLink>(); }

}  // namespace rekit::window
