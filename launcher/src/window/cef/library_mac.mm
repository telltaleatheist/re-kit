// The Mac's library: Chromium in the launcher's process, its work done inside the launcher's own loop. Chromium says when
// it has work (OnScheduleMessagePumpWork, from any thread); a timer on the main run loop does it, also while a menu is
// open or the window is being sized, when macOS runs a loop of its own.
#include "window/cef/library_mac.h"

#import <Cocoa/Cocoa.h>
#import <objc/runtime.h>
#include <libproc.h>
#include <signal.h>

#include <algorithm>
#include <memory>
#include <mutex>

#include "include/cef_application_mac.h"
#include "include/wrapper/cef_library_loader.h"
#include "window/cef/app.h"

using namespace rekit::window;

@interface RekitWindowApplication : NSApplication <CefAppProtocol> {
  BOOL handling_;
}
@end
@implementation RekitWindowApplication
- (BOOL)isHandlingSendEvent { return handling_; }
- (void)setHandlingSendEvent:(BOOL)handling { handling_ = handling; }
- (void)sendEvent:(NSEvent*)event {
  CefScopedSendingEvent scope;
  [super sendEvent:event];
}
- (void)terminate:(id)sender { Host::say("close"); }  // the menu's Quit: the launcher decides. NSApplication's own would exit()
@end

namespace {
struct Library {
  std::unique_ptr<Host> host;
  CefRefPtr<App> app;
  std::unique_ptr<CefScopedLibraryLoader> loader;
  NSTimer* timer = nil;
  std::mutex says;
  bool over = false;  // the launcher hears no more
  bool running = false, working = false, again = false, gone = false, broken = false;
};
Library* g = nullptr;
constexpr double kLongest = 1 / 30.0;

// Chromium asks the program's application object whether it is in sendEvent:. One that is there already (SDL's, with its
// menu and the way it quits) is taught to say so.
bool g_sending = false;
void (*g_send)(id, SEL, NSEvent*) = nullptr;
void send_event(id app, SEL s, NSEvent* e) {
  CefScopedSendingEvent scope;
  g_send(app, s, e);
}
void teach(NSApplication* app) {
  const Class c = app.class;
  if (class_conformsToProtocol(c, @protocol(CrAppControlProtocol))) return;
  class_addMethod(c, @selector(isHandlingSendEvent), imp_implementationWithBlock(^BOOL(id) { return g_sending; }), "c@:");
  class_addMethod(c, @selector(setHandlingSendEvent:), imp_implementationWithBlock(^(id, BOOL yes) { g_sending = yes; }), "v@:c");
  const Method m = class_getInstanceMethod(c, @selector(sendEvent:));
  g_send = reinterpret_cast<decltype(g_send)>(method_getImplementation(m));
  class_replaceMethod(c, @selector(sendEvent:), reinterpret_cast<IMP>(send_event), method_getTypeEncoding(m));  // its class's own alone
  class_addProtocol(c, @protocol(CrAppControlProtocol)), class_addProtocol(c, @protocol(CefAppProtocol));
}

void work();

void after(double seconds) {
  seconds = std::min(seconds, g->host->resting() ? 1 : kLongest);  // the page away: next to nothing to do
  if (g->timer && g->timer.fireDate.timeIntervalSinceNow <= seconds) return;  // sooner already
  [g->timer invalidate];
  g->timer = [NSTimer timerWithTimeInterval:seconds repeats:NO block:^(NSTimer*) { work(); }];
  for (NSRunLoopMode mode in @[ NSRunLoopCommonModes, NSEventTrackingRunLoopMode ]) [NSRunLoop.currentRunLoop addTimer:g->timer forMode:mode];
}

void work() {
  if (!g || !g->running || g->broken) return;
  if (g->working) return static_cast<void>(g->again = true);  // asked for from inside itself
  g->working = true;
  [g->timer invalidate], g->timer = nil;  // one that fires is still valid in here
  CefDoMessageLoopWork();
  g->working = false;
  if (g->again) g->again = false, after(0);
  else if (!g->timer) after(1);  // it doesn't say when it stops with work left for later
}

void wake() {
  [NSApp postEvent:[NSEvent otherEventWithType:NSEventTypeApplicationDefined location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:0 context:nil subtype:0 data1:0 data2:0] atStart:NO];
}

using Swap = id (^)(IMP was);
void swap_method(Class c, SEL name, Swap with) {
  if (const Method m = class_getInstanceMethod(c, name)) method_setImplementation(m, imp_implementationWithBlock(with(method_getImplementation(m))));
}

// Some seconds after its start Chromium asks macOS whether it may use the camera and the microphone, only to count it.
// The answer can take macOS seconds, on a thread that Chromium needs. No page may use either, so the answer is no.
void no_camera_or_microphone() {
  if (const Class device = objc_getClass("AVCaptureDevice")) {
    [device class];  // its first use puts other methods in, over any set before
    swap_method(object_getClass(device), sel_registerName("authorizationStatusForMediaType:"), ^id(IMP) { return ^NSInteger(Class, NSString*) { return 2; }; });  // AVAuthorizationStatusDenied
  }
}

// Chromium opens Google Chrome's own list at every start (Google/RLZ/RlzStore.plist: how Chrome was promoted), makes its
// folder when there is none, and has no switch for it. It is in this process, so it is told that the list is in our data
// folder, and that there is no file with Chrome's brand (docs/launcher-window.md).
void keep_from_chrome(const std::string& data) {
  NSString* const ours = [@(data.c_str()) stringByAppendingPathComponent:@"chromium/list"];
  NSString* (^const where)(NSString*) = ^(NSString* at) { return [at hasSuffix:@"/Application Support/Google/RLZ"] ? ours : at; };
  const SEL make = @selector(createDirectoryAtPath:withIntermediateDirectories:attributes:error:), url = @selector(fileURLWithPath:), there = @selector(fileExistsAtPath:);
  swap_method(NSFileManager.class, make, ^id(IMP was) {
    return ^BOOL(NSFileManager* me, NSString* at, BOOL all, NSDictionary* how, NSError** why) {
      return reinterpret_cast<BOOL (*)(id, SEL, NSString*, BOOL, NSDictionary*, NSError**)>(was)(me, make, where(at), all, how, why);
    };
  });
  swap_method(object_getClass(NSURL.class), url, ^id(IMP was) {
    return ^NSURL*(Class me, NSString* at) { return reinterpret_cast<NSURL* (*)(id, SEL, NSString*)>(was)(me, url, where(at)); };
  });
  swap_method(NSFileManager.class, there, ^id(IMP was) {
    return ^BOOL(NSFileManager* me, NSString* at) { return ![at hasSuffix:@"/Library/Google/Google Chrome Brand.plist"] && reinterpret_cast<BOOL (*)(id, SEL, NSString*)>(was)(me, there, at); };
  });
}

// The first line: Chromium starts with what is in it.
void begin(const std::string& hello) {
  if (!g->host->hello(hello)) return;
  g->loader = std::make_unique<CefScopedLibraryLoader>();
  if (!g->loader->LoadInMain()) return Host::failed("missing", "a part of the launcher is missing: Chromium");
  const bool hidden = g->host->options().hidden;
#if defined(REKIT_WINDOW_TEST)
  // What Chromium keeps goes to the player's own Library, whatever HOME says.
  if (!getenv("CFFIXED_USER_HOME")) return Host::failed("start", "a test build's window needs a home of the test's own: CFFIXED_USER_HOME");
#endif
  if (NSApp) {
    teach(NSApp);
  } else {
    [RekitWindowApplication sharedApplication];
    if (!hidden) NSApp.activationPolicy = NSApplicationActivationPolicyRegular;
    [NSApp finishLaunching];
  }
  g->app = new App(g->host.get());
  g->app->on_work = [](int64_t ms) {
    dispatch_async(dispatch_get_main_queue(), ^{
      if (g && g->running) after(ms <= 0 ? 0 : ms / 1000.0);
    });
  };
  g->host->on_gone = [] { g->gone = true, wake(); };
  g->host->on_broken = [] { g->broken = true; };
  CefSettings settings;
  g->app->settings(&settings);
  keep_from_chrome(g->host->options().data);
  no_camera_or_microphone();
  CefString(&settings.browser_subprocess_path) = std::string(NSBundle.mainBundle.privateFrameworksPath.UTF8String) + "/Launcher Window Helper.app/Contents/MacOS/Launcher Window Helper";
  char name[] = "launcher";
  char* argv[] = {name, nullptr};
  settings.disable_signal_handlers = true;  // or it drops the launcher's own, and its log would say nothing of a crash
  g->running = CefInitialize(CefMainArgs(1, argv), settings, g->app, nullptr);
  if (!g->running) return Host::failed("start", "Chromium didn't start (" + std::to_string(CefGetExitCode()) + ")");
  g->host->started();
}
}  // namespace

extern "C" __attribute__((visibility("default"))) bool rekit_window_start(void (*line)(void*, const char*, size_t), void* me, const char** why) {
  if (g) return *why = "the window can't be opened again: the launcher has to be started again", false;
  g = new Library;
  g->host = std::make_unique<Host>([=](std::string l) {
    std::lock_guard<std::mutex> one(g->says);
    if (!g->over) line(me, l.data(), l.size());
  });
  return true;
}

extern "C" __attribute__((visibility("default"))) void rekit_window_send(const char* text, size_t n) {
  @autoreleasepool {
    const std::string l(text, n);
    if (!g->app && !g->loader) begin(l);
    else if (g->running) g->host->line(l);
  }
}

// Until an event of wake()'s comes, or the time is over. Everything else of the program's is done on the way.
extern "C" __attribute__((visibility("default"))) void rekit_window_wait(int ms) {
  NSDate* until = ms < 0 ? NSDate.distantFuture : [NSDate dateWithTimeIntervalSinceNow:ms / 1000.0];
  for (;;) {
    @autoreleasepool {
      NSEvent* e = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:until inMode:NSDefaultRunLoopMode dequeue:YES];
      if (!e || e.type == NSEventTypeApplicationDefined) return;
      [NSApp sendEvent:e];
    }
  }
}

extern "C" __attribute__((visibility("default"))) void rekit_window_wake() {
  @autoreleasepool { wake(); }
}

// Chromium's own, which would only end with the launcher. It isn't given another turn, so it starts none again.
static void end_processes() {
  char path[PROC_PIDPATHINFO_MAXSIZE];
  if (proc_pidpath(getpid(), path, sizeof path) <= 0) return;
  const std::string own = path, ours = own.substr(0, own.rfind("/MacOS/")) + "/Frameworks/";  // the app's; a game's is elsewhere
  pid_t all[256];
  const int n = proc_listchildpids(getpid(), all, sizeof all);
  for (int i = 0; i < n; ++i)
    if (proc_pidpath(all[i], path, sizeof path) > 0 && std::string(path).rfind(ours, 0) == 0) kill(all[i], SIGKILL);
}

// Chromium isn't shut down: it goes with the program. CefShutdown waits up to ten seconds for a process of Chromium's to
// end, and after ten Chromium's own watchdog ends the launcher, whatever it still had to do (docs/launcher-window.md).
static void stop() {
  if (g->broken) {  // Chromium isn't given another turn: with it the program would end
    [g->timer invalidate], g->running = false;
    for (NSWindow* w in NSApp.windows) [w orderOut:nil];
    return end_processes();
  }
  g->host->end();
  for (NSDate* until = [NSDate dateWithTimeIntervalSinceNow:3]; !g->gone && until.timeIntervalSinceNow > 0;) rekit_window_wait(100);
  [g->timer invalidate];
  g->running = false;
  end_processes();
}

extern "C" __attribute__((visibility("default"))) void rekit_window_stop() {
  if (!g) return;
  if (g->running) stop();
  std::lock_guard<std::mutex> one(g->says);  // Chromium's threads go on
  g->over = true;
}
