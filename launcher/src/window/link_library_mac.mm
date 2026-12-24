// The Mac: the window is a library in the launcher's own process, so the Dock icon, the menu and the window are one app's.
#include <dlfcn.h>
#include <pthread.h>

#include "window/cef/library_mac.h"
#include "window/link.h"

namespace rekit::window {
namespace {

class LibraryLink : public Link {
 public:
  ~LibraryLink() override {
    if (in_) in_->watch({});
    if (started_) stop_();
    // The library stays loaded: Chromium's threads and classes can't be taken out of a process.
  }

  bool start(const Options& o, Queue* in, std::string* words) override {
    if (!pthread_main_np()) return *words = "the window has to be opened on the main thread", false;
    void* const lib = dlopen(o.program.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!lib) return *words = std::string("the window's library can't be loaded: ") + dlerror(), false;
    const auto get = [&](auto* f, const char* name) { return (*f = reinterpret_cast<std::remove_pointer_t<decltype(f)>>(dlsym(lib, name))) != nullptr; };
    decltype(&rekit_window_start) begin = nullptr;
    decltype(&rekit_window_wake) wake = nullptr;
    if (!get(&begin, "rekit_window_start") || !get(&send_, "rekit_window_send") || !get(&wait_, "rekit_window_wait") || !get(&wake, "rekit_window_wake") || !get(&stop_, "rekit_window_stop"))
      return *words = "the window's library is from another version", false;
    in_ = in;
    in->watch(wake);
    const char* why = "";
    started_ = begin([](void* me, const char* text, size_t n) { static_cast<LibraryLink*>(me)->said(std::string(text, n)); }, this, &why);
    if (!started_) *words = why;
    return started_;
  }

  bool send(std::string line, const std::string&) override { return send_(line.data(), line.size()), true; }
  void wait(int ms) override { wait_(ms); }

 private:
  void said(std::string line) {
    if (!in_->push(std::move(line))) in_->end("failed protocol the window said too much");
  }

  Queue* in_ = nullptr;
  bool started_ = false;
  decltype(&rekit_window_send) send_ = nullptr;
  decltype(&rekit_window_wait) wait_ = nullptr;
  decltype(&rekit_window_stop) stop_ = nullptr;
};
}  // namespace

std::unique_ptr<Link> make_link() { return std::make_unique<LibraryLink>(); }

}  // namespace rekit::window
