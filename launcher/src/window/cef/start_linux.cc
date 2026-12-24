// Linux's window program, and each of Chromium's processes. The launcher starts it with one end of a pair of sockets.
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

#include "include/base/cef_callback.h"
#include "include/cef_task.h"
#include "include/wrapper/cef_closure_task.h"
#include "window/cef/app.h"
#include "window/cef/sandbox_linux.h"

using namespace rekit::window;

namespace {
int g_link = -1;

void say(std::string line) {
  static std::mutex m;
  std::lock_guard<std::mutex> l(m);
  line += '\n';
  for (size_t at = 0; at < line.size();) {
    const ssize_t n = send(g_link, line.data() + at, line.size() - at, MSG_NOSIGNAL);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) return;  // the launcher is gone: read_all() sees it too
    at += static_cast<size_t>(n);
  }
}

// The launcher's lines, until it closes the link or is gone; then the window ends, whatever it is doing.
void read_all(Lines* lines) {
  char b[65536];
  for (;;) {
    const ssize_t n = recv(g_link, b, sizeof b, 0);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0 || !lines->feed({b, static_cast<size_t>(n)}, [](std::string l) {
          CefPostTask(TID_UI, base::BindOnce([](std::string l) {
            if (Host::get()) Host::get()->line(l);
          }, std::move(l)));
        })) break;
  }
  CefPostTask(TID_UI, base::BindOnce([] {
    if (Host::get()) Host::get()->end();
  }));
  std::this_thread::sleep_for(std::chrono::milliseconds(2500));
  _exit(1);
}
}  // namespace

int main(int argc, char** argv) {
  CefMainArgs args(argc, argv);
  for (int i = 1; i < argc; ++i)
    if (!std::strncmp(argv[i], "--type=", 7)) return CefExecuteProcess(args, new App, nullptr);
  if (argc != 2 || std::strncmp(argv[1], "--launcher-link=", 16)) return std::fprintf(stderr, "%s", kByHand), 2;
  g_link = std::atoi(argv[1] + 16);
  fcntl(g_link, F_SETFD, FD_CLOEXEC);  // Chromium's own processes don't hold it open after the launcher is gone

  // Chromium puts a socket in the temporary folder and ends when its path is longer than a socket's may be.
  if (const char* t = std::getenv("TMPDIR"); t && std::strlen(t) > 60) unsetenv("TMPDIR");

  // The first line, before Chromium: it is started with what is in it.
  static Lines lines(kLongestToWindow);
  std::string hello, more;
  for (char c; hello.empty() && recv(g_link, &c, 1, 0) == 1;) lines.feed({&c, 1}, [&](std::string l) { hello = std::move(l); });
  Host host(say);
  if (hello.empty() || !host.hello(hello)) return 1;
  const std::string refused = sandbox_refused();
  Host::log(refused.empty() ? "Chromium's sandbox: on" : "Chromium's sandbox: off, %s", refused.c_str());
  CefSettings settings;
  CefRefPtr<App> app = new App(&host);
  app->settings(&settings, !refused.empty());
  char* only[] = {argv[0], nullptr};
  host.on_broken = [] { _exit(1); };
  if (!CefInitialize(CefMainArgs(1, only), settings, app, nullptr)) return Host::failed("start", "Chromium didn't start (" + std::to_string(CefGetExitCode()) + ")"), 1;
  host.on_gone = [] { CefQuitMessageLoop(); };
  host.started();
  std::thread(read_all, &lines).detach();
  CefRunMessageLoop();
  CefShutdown();
  std::fflush(nullptr);
  _exit(0);  // read_all() may still be waiting
}
