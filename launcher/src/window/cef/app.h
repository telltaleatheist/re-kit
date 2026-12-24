#pragma once
// CEF's application object, the same class in every process: Chromium's settings and switches, the pages' addresses, and
// in the page's process what a page has and hasn't.
#include <cstdlib>
#include <functional>

#include "include/base/cef_callback.h"
#include "include/cef_app.h"
#include "include/cef_task.h"
#include "include/wrapper/cef_closure_task.h"
#include "window/cef/host.h"

namespace rekit::window {

class App : public CefApp, public CefBrowserProcessHandler, public CefRenderProcessHandler {
 public:
  App() = default;  // a helper process
  explicit App(Host* host) : host_(host) {}

  // no_sandbox: Linux alone, where the system refuses what it needs (sandbox_linux.h).
  void settings(CefSettings* s, bool no_sandbox = false) const;
  std::function<void(int64_t ms)> on_work;  // the Mac: Chromium has work, to be done in the launcher's own loop

  CefRefPtr<CefBrowserProcessHandler> GetBrowserProcessHandler() override { return this; }
  CefRefPtr<CefRenderProcessHandler> GetRenderProcessHandler() override { return this; }
  void OnBeforeCommandLineProcessing(const CefString& process_type, CefRefPtr<CefCommandLine> line) override;
  void OnRegisterCustomSchemes(CefRawPtr<CefSchemeRegistrar> registrar) override { register_scheme(registrar); }
  void OnContextInitialized() override;
  void OnScheduleMessagePumpWork(int64_t ms) override {
    if (on_work) on_work(ms);
  }
  void OnBeforeChildProcessLaunch(CefRefPtr<CefCommandLine> line) override {
    if (!host_ || line->GetSwitchValue("type") != "gpu-process") return;
    CefPostTask(TID_UI, base::BindOnce([](int failed) {
      if (Host::get()) Host::get()->graphics(failed);
    }, std::atoi(line->GetSwitchValue("gpu-recent-crash-count").ToString().c_str())));
  }
  bool OnAlreadyRunningAppRelaunch(CefRefPtr<CefCommandLine>, const CefString&) override { return true; }

  void OnContextCreated(CefRefPtr<CefBrowser> b, CefRefPtr<CefFrame> f, CefRefPtr<CefV8Context> c) override;
  void OnContextReleased(CefRefPtr<CefBrowser> b, CefRefPtr<CefFrame> f, CefRefPtr<CefV8Context> c) override;
  bool OnProcessMessageReceived(CefRefPtr<CefBrowser> b, CefRefPtr<CefFrame> f, CefProcessId from, CefRefPtr<CefProcessMessage> m) override;

 private:
  Host* const host_ = nullptr;
  CefRefPtr<CefMessageRouterRendererSide> page_side_;
  IMPLEMENT_REFCOUNTING(App);
};

}  // namespace rekit::window
