#include "frontend/sdl/sdl_quit.h"

#if defined(__APPLE__)
#include <CoreServices/CoreServices.h>
#include <SDL3/SDL.h>
#include <objc/message.h>
#include <objc/runtime.h>

#include <csignal>
#include <initializer_list>
#endif

namespace sdlfe {

#if defined(__APPLE__)
namespace {
volatile std::sig_atomic_t g_signaled = 0;
void (*g_int_was)(int) = nullptr;
void (*g_term_was)(int) = nullptr;
void on_signal(int sig) {
  g_signaled = 1;
  (sig == SIGINT ? g_int_was : g_term_was)(sig);
}

bool g_ending = false;  // while an event with the computer's reason sends its quit
void on_quit_event(id, SEL, id event, id) {
  auto msg_key = reinterpret_cast<id (*)(id, SEL, AEKeyword)>(objc_msgSend);
  auto msg_code = reinterpret_cast<OSType (*)(id, SEL)>(objc_msgSend);
  const id reason = msg_key(event, sel_registerName("attributeDescriptorForKeyword:"), kAEQuitReason);
  switch (reason ? msg_code(reason, sel_registerName("typeCodeValue")) : 0) {  // loginwindow names one, the Dock none
    case kAELogOut:
    case kAEReallyLogOut:
    case kAEShowRestartDialog:
    case kAERestart:
    case kAEShowShutdownDialog:
    case kAEShutDown: g_ending = true; break;
    default: break;
  }
  SDL_Event e{};
  e.type = SDL_EVENT_QUIT;  // as SDL's own terminate:
  SDL_PushEvent(&e);
  g_ending = false;
}
}  // namespace

void listen_for_quits() {
  for (const int sig : {SIGINT, SIGTERM}) {
    struct sigaction was {};
    sigaction(sig, nullptr, &was);
    if ((was.sa_flags & SA_SIGINFO) || was.sa_handler == SIG_DFL || was.sa_handler == SIG_IGN || was.sa_handler == on_signal) continue;
    (sig == SIGINT ? g_int_was : g_term_was) = was.sa_handler;
    was.sa_handler = on_signal;
    sigaction(sig, &was, nullptr);
  }
  static id handler = nullptr;
  if (handler) return;
  Class cls = objc_allocateClassPair(objc_getClass("NSObject"), "RekitQuitEvent", 0);
  if (!cls) return;
  const SEL on = sel_registerName("quit:reply:");
  class_addMethod(cls, on, reinterpret_cast<IMP>(on_quit_event), "v@:@@");
  objc_registerClassPair(cls);
  auto msg = reinterpret_cast<id (*)(id, SEL)>(objc_msgSend);
  handler = msg(reinterpret_cast<id>(cls), sel_registerName("new"));
  const id manager = msg(reinterpret_cast<id>(objc_getClass("NSAppleEventManager")), sel_registerName("sharedAppleEventManager"));
  reinterpret_cast<void (*)(id, SEL, id, SEL, AEEventClass, AEEventID)>(objc_msgSend)(
      manager, sel_registerName("setEventHandler:andSelector:forEventClass:andEventID:"), handler, on, kCoreEventClass, kAEQuitApplication);
}

bool system_quits() { return g_signaled || g_ending; }
#else
void listen_for_quits() {}
bool system_quits() { return true; }
#endif

}  // namespace sdlfe
