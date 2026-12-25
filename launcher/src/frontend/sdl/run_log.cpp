#include "frontend/sdl/run_log.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <system_error>
#include <thread>

#if defined(_WIN32)
#include <fcntl.h>
#include <io.h>
#else
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace sdlfe {

void live_output() {
#if !defined(_WIN32)
  for (const int fd : {1, 2}) {
    struct stat st {};
    bool dead = fstat(fd, &st) != 0;  // closed: the next file opened would take its number, and our lines
    if (!dead && (S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode))) {  // only these: the Mac's poll knows no devices
      struct pollfd q {fd, POLLOUT, 0};
      dead = poll(&q, 1, 0) > 0 && (q.revents & (POLLERR | POLLHUP | POLLNVAL));
    }
    if (!dead) continue;
    const int null = ::open("/dev/null", O_WRONLY);
    if (null >= 0 && null != fd) dup2(null, fd), ::close(null);
  }
#endif
}

namespace {
#if defined(_WIN32)
int fd_dup(int fd) { return _dup(fd); }
int fd_dup2(int from, int to) { return _dup2(from, to); }
int fd_pipe(int p[2]) { return _pipe(p, 1 << 16, _O_BINARY); }
void fd_private(int) {}  // _dup2 onto 1 and 2 also sets the std handles a child inherits
long fd_read(int fd, char* b, unsigned n) { return _read(fd, b, n); }
void fd_write(int fd, const char* b, long n) { (void)_write(fd, b, static_cast<unsigned>(n)); }
void fd_close(int fd) { _close(fd); }
#else
int fd_dup(int fd) { return dup(fd); }
int fd_dup2(int from, int to) { return dup2(from, to); }
int fd_pipe(int p[2]) { return pipe(p); }
long fd_read(int fd, char* b, unsigned n) { return static_cast<long>(read(fd, b, n)); }
void fd_write(int fd, const char* b, long n) {
  while (n > 0) {
    const ssize_t w = write(fd, b, static_cast<size_t>(n));
    if (w <= 0) return;
    b += w, n -= w;
  }
}
void fd_close(int fd) { close(fd); }
void fd_private(int fd) { fcntl(fd, F_SETFD, FD_CLOEXEC); }  // not in the programs mw3 starts
#endif
}  // namespace

// stdout and stderr each through a pipe; a thread per pipe passes what comes
// to the console's handle and to the log.
struct RunLog::Impl {
  std::FILE* file = nullptr;
  std::mutex lock;
  struct Tee {
    int fd = -1, console = -1, read = -1, enough = -1;  // enough: closed, it ends the reading
    std::thread thread;
  } tees[2];

  void pass(Tee& t, int enough) {
#if !defined(_WIN32)
    sigset_t pipe_gone;  // this thread's alone: a console that goes away ends its lines, not the program
    sigemptyset(&pipe_gone), sigaddset(&pipe_gone, SIGPIPE);
    pthread_sigmask(SIG_BLOCK, &pipe_gone, nullptr);
#endif
    char buf[4096];
    for (;;) {
#if !defined(_WIN32)
      // The end may never come: a program started meanwhile can still have the pipe (Chromium's, on the Mac).
      struct pollfd q[2] = {{t.read, POLLIN, 0}, {enough, POLLIN, 0}};
      if (poll(q, 2, -1) < 0 && errno == EINTR) continue;
      if (!q[0].revents && q[1].revents && poll(q, 1, 0) <= 0) return fd_close(enough);  // told to end, and all read
#endif
      const long n = fd_read(t.read, buf, sizeof buf);
      if (n <= 0) return enough < 0 ? void() : fd_close(enough);
      if (t.console >= 0) fd_write(t.console, buf, n);
      std::lock_guard<std::mutex> g(lock);
      std::fwrite(buf, 1, static_cast<size_t>(n), file);
      std::fflush(file);
    }
  }

  void start() {
    std::fflush(stdout);
    std::fflush(stderr);
    for (int i = 0; i < 2; ++i) {
      Tee& t = tees[i];
      int p[2];
      if (fd_pipe(p) != 0) continue;
      t.fd = i + 1;
      t.console = fd_dup(t.fd);  // -1 without a console: the log only
      t.read = p[0];
      fd_private(t.read);
      if (t.console >= 0) fd_private(t.console);
      fd_dup2(p[1], t.fd);
      fd_close(p[1]);
      // Unbuffered (2026-11-27): a pipe makes stdio buffer 4 KB, and a crash lost every line still in it (a 1.8.0
      // launcher's log held only the crash handler's own lines). _IONBF, as MSVC's _IOLBF buffers fully.
      std::setvbuf(i == 0 ? stdout : stderr, nullptr, _IONBF, 0);
      int e[2] = {-1, -1};
#if !defined(_WIN32)
      if (fd_pipe(e) == 0) fd_private(e[0]), fd_private(e[1]);
#endif
      t.enough = e[1];
      t.thread = std::thread([this, &t, enough = e[0]] { pass(t, enough); });
    }
  }

  void stop() {
    std::fflush(stdout);
    std::fflush(stderr);
    for (Tee& t : tees) {
      if (t.fd < 0) continue;
      // The console's handle back closes the pipe's last writer of ours: the
      // thread reads what is left, then ends.
      if (t.console >= 0) fd_dup2(t.console, t.fd);
      else fd_close(t.fd);
      if (t.enough >= 0) fd_close(t.enough);
      if (t.thread.joinable()) t.thread.join();
      fd_close(t.read);
      if (t.console >= 0) fd_close(t.console);
      t.fd = t.console = t.read = t.enough = -1;
    }
    live_output();
  }

  static Impl* open_one;  // the program's log, for hand_over
};
RunLog::Impl* RunLog::Impl::open_one = nullptr;

bool RunLog::open(const std::string& dir, const std::string& name) {
  namespace fs = std::filesystem;
  std::error_code ec;
  const fs::path log = fs::path(dir) / (name + ".log"), old = fs::path(dir) / (name + ".old.log");
  if (fs::exists(log, ec)) {
    fs::remove(old, ec);
    fs::rename(log, old, ec);
  }
  auto impl = std::make_unique<Impl>();
  impl->file = std::fopen(log.string().c_str(), "wb");
  if (!impl->file) return false;
  impl->start();
  Impl::open_one = impl.get();
  impl_ = std::move(impl);
  path_ = log.string();
  return true;
}

RunLog::RunLog() = default;

RunLog::~RunLog() {
  if (!impl_) return;
  impl_->stop();
  if (Impl::open_one == impl_.get()) Impl::open_one = nullptr;
  std::fclose(impl_->file);
}

void RunLog::hand_over() {
  if (Impl::open_one) Impl::open_one->stop();
}
void RunLog::take_back() {
  if (Impl::open_one) Impl::open_one->start();
}

void RunLog::end(int code) {
  hand_over();
  std::fflush(stdout);  // no log yet
  std::_Exit(code);
}

}  // namespace sdlfe
