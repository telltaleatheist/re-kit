// The SDL layer (rekit/sdl): no picker in an unattended run; a helper's whole output read through its pipe; a child
// holds none of the program's files, yet still writes to the program's own log (Windows); a start marks the program's
// files close-on-exec, its stdio and what it hands the child kept (elsewhere).
#include <csignal>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "check.h"
#include "rekit/sdl/child.h"
#include "rekit/sdl/pickers.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#include <vector>
#endif

TEST(sdl_no_picker_opens_unattended) {
  int opened = 0, cancelled = 0;
  auto keep_open = rekit::sdl::picker_opener();
  auto keep_un = rekit::sdl::unattended();
  rekit::sdl::picker_opener() = [&](const rekit::sdl::PickerAsk&) { ++opened; };
  rekit::sdl::PickerAsk a;
  a.user = &cancelled;
  a.done = [](void* u, const char* const* files, int) {
    if (files && !files[0]) ++*static_cast<int*>(u);
  };
  rekit::sdl::unattended() = [] { return true; };
  EXPECT(!rekit::sdl::open_picker(a) && opened == 0 && cancelled == 1);
  rekit::sdl::unattended() = [] { return false; };
  EXPECT(rekit::sdl::open_picker(a) && opened == 1 && cancelled == 1);
  rekit::sdl::picker_opener() = keep_open;
  rekit::sdl::unattended() = keep_un;
}

#if defined(_WIN32)
// A child started while the program holds a file it opened the C runtime's way (inheritable, as fopen and
// std::ofstream open them) holds none of it: once the program closes the file, it can be moved while the child still
// runs. The child's own pipe still reaches it. (SDL alone hands the child every inheritable handle: the rename fails.)
TEST(sdl_child_holds_none_of_the_programs_files) {
  namespace fs = std::filesystem;
  const fs::path dir = fs::path(REKIT_TEST_TMP) / "sdl" / "no-inherit";
  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir);
  const fs::path file = dir / "held.log", moved = dir / "moved.log";
  std::FILE* f = _wfopen(file.c_str(), L"wb");
  EXPECT(f != nullptr);
  if (!f) return;
  std::fputs("the program's log\n", f);
  const char* args[] = {"C:\\Windows\\System32\\cmd.exe", "/d", "/c", "echo started& ping -n 6 127.0.0.1 >nul", nullptr};
  SDL_Process* p = rekit::sdl::start_child(args);
  EXPECT(p != nullptr);
  if (!p) return (void)std::fclose(f);
  std::string out;
  char buf[64];
  for (size_t n; out.find("started") == std::string::npos &&
                 (n = rekit::sdl::read_child(SDL_GetProcessOutput(p), buf, sizeof buf)) > 0;)
    out.append(buf, n);
  std::fclose(f);
  int code = -1;
  const bool running = !SDL_WaitProcess(p, false, &code);
  fs::rename(file, moved, ec);
  EXPECT(out.find("started") != std::string::npos);
  EXPECT(running);
  EXPECT(!ec);  // the break: "The process cannot access the file because it is being used by another process."
  if (ec) std::printf("  rename while the child runs: %s\n", ec.message().c_str());
  SDL_KillProcess(p, true);
  SDL_WaitProcess(p, true, &code);
  SDL_DestroyProcess(p);
}

// A child started with SDL's default stdio writes to the program's own stderr even when that is a log file whose
// handle the sweep made non-inheritable (a game's or the launcher's log, put there by _wfreopen): SDL hands the child a
// fresh inheritable copy of each std handle, made inside the start. The --setup and --status children's errors reach
// the parent's log this way.
TEST(sdl_child_still_writes_to_the_programs_log) {
  namespace fs = std::filesystem;
  const fs::path dir = fs::path(REKIT_TEST_TMP) / "sdl" / "child-log";
  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir);
  const fs::path file = dir / "program.log";
  SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};  // inheritable, as _wfreopen's
  HANDLE log = CreateFileW(file.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, &sa,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  EXPECT(log != INVALID_HANDLE_VALUE);
  if (log == INVALID_HANDLE_VALUE) return;
  const HANDLE was = GetStdHandle(STD_ERROR_HANDLE);
  SetStdHandle(STD_ERROR_HANDLE, log);
  const char* args[] = {"C:\\Windows\\System32\\cmd.exe", "/d", "/c", "echo from the child 1>&2", nullptr};
  const SDL_PropertiesID props = SDL_CreateProperties();
  SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, const_cast<char**>(args));
  SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
  SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_NULL);
  SDL_Process* p = rekit::sdl::create_process(props);  // stderr: SDL's default, the program's
  SDL_DestroyProperties(props);
  SetStdHandle(STD_ERROR_HANDLE, was);
  DWORD flags = 0;
  const bool swept = GetHandleInformation(log, &flags) && !(flags & HANDLE_FLAG_INHERIT);
  int code = -1;
  if (p) SDL_WaitProcess(p, true, &code), SDL_DestroyProcess(p);
  CloseHandle(log);
  std::ifstream in(file, std::ios::binary);
  const std::string said((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  EXPECT(p != nullptr && code == 0);
  EXPECT(swept);
  EXPECT(said.find("from the child") != std::string::npos);
  if (said.find("from the child") == std::string::npos) std::printf("  the log: \"%s\"\n", said.c_str());
}
#endif

#if !defined(_WIN32)
// A start marks every descriptor the program has open close-on-exec first (BT-131): SDL's start lists each one open
// without it for the child to close, and on macOS one another thread closes before the spawn fails the whole start.
// Files and a pipe opened without it are marked by the start, stdin, stdout and stderr are left as they are, and a
// file SDL hands the child as its stdout (dup2) still gets the child's output.
TEST(sdl_child_start_marks_the_programs_files) {
  namespace fs = std::filesystem;
  const fs::path dir = fs::path(REKIT_TEST_TMP) / "sdl" / "cloexec";
  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir);
  std::vector<int> held;
  for (int i = 0; i < 3; ++i) held.push_back(::open("/dev/null", O_RDONLY));
  int p[2] = {-1, -1};
  EXPECT(::pipe(p) == 0);
  held.push_back(p[0]), held.push_back(p[1]);
  int std_was[3];
  for (int fd = 0; fd < 3; ++fd) std_was[fd] = fcntl(fd, F_GETFD);
  for (const int fd : held) EXPECT(fd > 2 && !(fcntl(fd, F_GETFD) & FD_CLOEXEC));
  const std::string out = (dir / "child.out").string();
  SDL_IOStream* io = SDL_IOFromFile(out.c_str(), "wb");
  EXPECT(io != nullptr);
  const char* args[] = {"/bin/sh", "-c", "echo from the child", nullptr};
  const SDL_PropertiesID props = SDL_CreateProperties();
  SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, const_cast<char**>(args));
  SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_REDIRECT);
  SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_POINTER, io);
  SDL_Process* child = rekit::sdl::create_process(props);
  SDL_DestroyProperties(props);
  int code = -1;
  if (child) SDL_WaitProcess(child, true, &code), SDL_DestroyProcess(child);
  if (io) SDL_CloseIO(io);
  for (const int fd : held) EXPECT(fcntl(fd, F_GETFD) & FD_CLOEXEC);
  for (int fd = 0; fd < 3; ++fd) EXPECT(fcntl(fd, F_GETFD) == std_was[fd]);
  EXPECT(rekit::sdl::stop_inheriting() == 0);  // nothing left to mark
  std::ifstream in(out, std::ios::binary);
  const std::string said((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  EXPECT(child != nullptr && code == 0 && said == "from the child\n");
  for (const int fd : held) ::close(fd);
  if (!check::failures) fs::remove_all(dir, ec);
}

// A child that writes slowly, in pieces, is read to its end (not to the first empty read).
#if !defined(_WIN32)
// A handler for ended children that interrupts, as Chromium's does: a program started detached still counts as started.
TEST(sdl_child_start_goes_on_after_a_signal) {
  struct sigaction mine {}, before {};
  mine.sa_handler = [](int) {};
  sigaction(SIGCHLD, &mine, &before);
  const char* args[] = {"/bin/sh", "-c", "exit 0", nullptr};
  int started = 0;
  for (int i = 0; i < 20; ++i) {
    const SDL_PropertiesID p = SDL_CreateProperties();
    SDL_SetPointerProperty(p, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, args);
    SDL_SetBooleanProperty(p, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
    if (SDL_Process* c = rekit::sdl::create_process(p)) ++started, SDL_DestroyProcess(c);
    else std::printf("  %s\n", SDL_GetError());
    SDL_DestroyProperties(p);
  }
  sigaction(SIGCHLD, &before, nullptr);
  EXPECT(started == 20);
}
#endif

TEST(sdl_child_output_read_to_the_end) {
  const char* args[] = {"/bin/sh", "-c", "for i in 1 2 3; do printf 'line %s\\n' $i; sleep 0.2; done", nullptr};
  SDL_Process* p = rekit::sdl::start_child(args);
  EXPECT(p != nullptr);
  if (!p) return;
  std::string out;
  char buf[64];
  for (size_t n; (n = rekit::sdl::read_child(SDL_GetProcessOutput(p), buf, sizeof buf)) > 0;) out.append(buf, n);
  int code = -1;
  SDL_WaitProcess(p, true, &code);
  SDL_DestroyProcess(p);
  EXPECT(out == "line 1\nline 2\nline 3\n" && code == 0);
}
#endif
