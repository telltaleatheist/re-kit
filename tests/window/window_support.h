#pragma once
// What the window's tests need of the system (window_support.cpp): processes, Chromium's sandbox as the system sees it, a
// listener that shows whether anything reached the outside, and what stands in for a window that isn't right.
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace window_test {

std::filesystem::path self();
void set_env(const char* name, const std::string& value);
int run_program(const std::filesystem::path& program);  // its exit code; 128 and more: a signal; -1: it didn't start
std::string command_output(const std::string& command);
std::string output_of(const std::string& program);  // started by hand: what it says
double processor_seconds();                         // this process has used

struct Process { long pid; bool renderer, graphics; };
std::vector<Process> processes_of(const std::string& window_program);  // the window's and Chromium's own, from its folder
struct Used { double megabytes = 0, seconds = 0; };
Used used_by(const std::vector<Process>& all);  // memory that is theirs alone or their share of it, and processor time so far
bool sandboxed(long pid);
void end_process(long pid);  // one of processes_of()'s

class Listener {  // 127.0.0.1, TCP and UDP
 public:
  explicit Listener(int port);
  ~Listener();
  bool ok() const;
  std::vector<std::string> heard();

 private:
  struct Side;
  std::unique_ptr<Side> s_;
};

// REKIT_WINDOW_STAND_IN: this program as a window that isn't right. False: it isn't asked for.
bool stand_in(int argc, char** argv, int* code);

#if defined(__linux__)
// Of an X window: its class, as a desktop groups windows by it; and its close button, pressed.
std::string x_class(unsigned long window);
unsigned x_color(unsigned long window, int at_x, int at_y);  // 0xRRGGBB, with what is over it
void x_close(unsigned long window);
// A file dragged over a window as another program does it (XDND), then let go, or taken away again. False: not accepted.
bool x_drag(unsigned long window, const std::string& file, int x, int y, bool let_go);
int in_a_child(const std::function<int()>& f);
bool refuse_namespaces(bool rights_only);  // for this process and all it starts: as a system does that refuses them, or Ubuntu's (no rights in them)
#endif
#if defined(_WIN32)
bool windows_are_seen();  // false: this process's windows are on no screen, as a remote command's aren't
struct Pin { std::string command, name, icon, id; };
Pin pin_of(unsigned long long window);  // what the taskbar is told to pin for it
class HeldLock {  // a named mutex, held by this process
 public:
  explicit HeldLock(const char* name);
  ~HeldLock();
  bool wanted() const;  // another process has it open, to wait for it

 private:
  void* h_;
};
#endif
#if defined(__APPLE__)
bool copy_app(const std::filesystem::path& from, const std::filesystem::path& to);
#endif

}  // namespace window_test
