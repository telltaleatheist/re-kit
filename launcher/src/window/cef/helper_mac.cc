// The Mac: the program of Chromium's other processes. Its sandbox first, then the framework.
#include <unistd.h>

#include <cstring>

#include "include/cef_sandbox_mac.h"
#include "include/wrapper/cef_library_loader.h"
#include "window/cef/app.h"
#include "window/cef/trap_mac.h"

int main(int argc, char** argv) {
  CefScopedSandboxContext sandbox;
  if (!sandbox.Initialize(argc, argv)) {  // never without it
    // The page's process says so to the launcher (view.cc). Another's end would be counted: at the sixth Chromium ends
    // the program it is in, the launcher.
    bool page = false;
    for (int i = 1; i < argc; ++i) page = page || !std::strcmp(argv[i], "--type=renderer");
    if (!page) sleep(5);
    return 71;
  }
#if defined(REKIT_WINDOW_TEST)
  exit_on_trap("helper");
#endif
  CefScopedLibraryLoader loader;
  if (!loader.LoadInHelper()) return 1;
  return CefExecuteProcess(CefMainArgs(argc, argv), new rekit::window::App, nullptr);
}
