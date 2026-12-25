// The Mac: the window is a library in the launcher's own process, so the Dock icon, the menu and the window are one app's.
#include <dlfcn.h>
#include <mach/mach.h>
#include <malloc/malloc.h>
#include <pthread.h>

#include "window/cef/library_mac.h"
#include "window/link.h"

namespace rekit::window {
namespace {

// Chromium's library makes its own memory the program's as it loads. It takes the system's zone out of the list and puts it
// back, and a thread that frees something in between ends the program. So, as Google Chrome does, a zone by the name that
// Chromium looks for is the first before any thread runs: it passes everything on to the system's, which then stays in the
// list, and Chromium takes this one out instead (docs/launcher-window.md, BT-273).
malloc_zone_t* g_system = nullptr;

__attribute__((constructor)) void stand_in_zone() {
#if !__has_feature(address_sanitizer) && !__has_feature(thread_sanitizer)
  static malloc_introspection_t about;
  static malloc_zone_t zone;
  malloc_zone_t* const purgeable = malloc_default_purgeable_zone();  // made now, and after the system's in the list, as it is
  vm_address_t* all = nullptr;
  unsigned n = 0;
  // The first in the list: malloc_default_zone() gives one that only stands for it.
  if (malloc_get_all_zones(mach_task_self(), nullptr, &all, &n) != KERN_SUCCESS || n == 0) return;
  g_system = reinterpret_cast<malloc_zone_t*>(all[0]);
  if (g_system->version < 9) return;

  zone.malloc = [](malloc_zone_t*, size_t size) { return g_system->malloc(g_system, size); };
  zone.calloc = [](malloc_zone_t*, size_t count, size_t size) { return g_system->calloc(g_system, count, size); };
  zone.valloc = [](malloc_zone_t*, size_t size) { return g_system->valloc(g_system, size); };
  zone.realloc = [](malloc_zone_t*, void* p, size_t size) { return g_system->realloc(g_system, p, size); };
  zone.memalign = [](malloc_zone_t*, size_t align, size_t size) { return g_system->memalign(g_system, align, size); };
  zone.batch_malloc = [](malloc_zone_t*, size_t size, void** to, unsigned count) { return g_system->batch_malloc(g_system, size, to, count); };
  zone.size = [](malloc_zone_t*, const void*) -> size_t { return 0; };  // nothing is this one's: the system's answers for it
  zone.free = [](malloc_zone_t*, void* p) { g_system->free(g_system, p); };
  zone.free_definite_size = [](malloc_zone_t*, void* p, size_t size) { g_system->free_definite_size(g_system, p, size); };
  zone.batch_free = [](malloc_zone_t*, void** p, unsigned count) { g_system->batch_free(g_system, p, count); };
  zone.pressure_relief = [](malloc_zone_t*, size_t) -> size_t { return 0; };
  // Asked of every zone in turn: the system's answers for itself.
  about.enumerator = [](task_t, void*, unsigned, vm_address_t, memory_reader_t, vm_range_recorder_t) -> kern_return_t { return KERN_SUCCESS; };
  about.good_size = [](malloc_zone_t*, size_t size) { return g_system->introspect->good_size(g_system, size); };
  about.check = [](malloc_zone_t*) -> boolean_t { return true; };
  about.print = [](malloc_zone_t*, boolean_t) {};
  about.log = [](malloc_zone_t*, void*) {};
  about.force_lock = about.force_unlock = about.reinit_lock = [](malloc_zone_t*) {};
  about.statistics = [](malloc_zone_t*, malloc_statistics_t*) {};
  about.zone_locked = [](malloc_zone_t*) -> boolean_t { return false; };
  about.enable_discharge_checking = [](malloc_zone_t*) -> boolean_t { return false; };
  about.disable_discharge_checking = [](malloc_zone_t*) {};
  about.discharge = [](malloc_zone_t*, void*) {};
  zone.introspect = &about;
  zone.version = 9;  // the fields above
  zone.zone_name = "DelegatingDefaultZoneForPartitionAlloc";

  // A zone taken out has the last one put in its place.
  malloc_zone_register(&zone);
  malloc_zone_unregister(g_system), malloc_zone_register(g_system);
  if (purgeable && purgeable != g_system) malloc_zone_unregister(purgeable), malloc_zone_register(purgeable);
#endif
}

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
