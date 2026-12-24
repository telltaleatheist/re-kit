#include "window/cef/app.h"

#include "include/cef_preference.h"
#include "window_base.h"  // written by the build: kTextOnlyScript, from base/text_only.js

namespace rekit::window {
namespace {
// Chromium's own services: each calls somebody, keeps something, or asks the player something.
constexpr const char* kOff[] = {
    "disable-background-networking", "disable-component-update", "disable-sync", "disable-domain-reliability", "disable-default-apps", "disable-extensions", "disable-breakpad",
    "disable-field-trial-config", "disable-print-preview", "disable-speech-api", "disable-notifications", "disable-search-engine-choice-screen", "metrics-recording-only", "no-pings",
    "no-first-run", "no-default-browser-check",
    "use-mock-keychain",  // the Mac's "wants to use your confidential information" question: it would keep cookies' key there
};
constexpr char kFeaturesOff[] =
    "OptimizationHints,OnDeviceModelBackgroundDownload,MediaRouter,DialMediaRouteProvider,Translate,AutofillServerCommunication,NetworkTimeServiceQuerying,"
    "SegmentationPlatform,DnsOverHttpsUpgrade,AsyncDns,HardwareMediaKeyHandling,AimEnabled,AimServerEligibilityEnabled,"
    "SpareRendererForSitePerProcess,"           // a second page process kept ready for a page that never comes
    "MacAppCodeSignClone,"                      // the Mac: a copy of the whole app kept in the system's temporary folder
    "WebUsbDeviceDetection,"                    // a watch on every USB device
    "NativeNotifications,SystemNotifications";  // the Mac: a helper process for them, started again and again when its app isn't there
}  // namespace

void App::settings(CefSettings* s, bool no_sandbox) const {
  const Hello& o = host_->options();
  s->no_sandbox = no_sandbox;
  s->windowless_rendering_enabled = o.hidden;
  s->external_message_pump = on_work != nullptr;
  s->command_line_args_disabled = true;  // nobody turns a limit off, or a debugging port on, from outside
  s->remote_debugging_port = 0;
  s->background_color = 0xFF0B0E12;
  s->log_severity = LOGSEVERITY_WARNING;
  CefString(&s->root_cache_path) = o.data + "/chromium";
  CefString(&s->cache_path) = "";  // cookies, storage and the like in memory only: the pages keep nothing
  CefString(&s->log_file) = o.data + "/chromium.log";
  CefString(&s->locale) = "en-US";
}

void App::OnBeforeCommandLineProcessing(const CefString& process_type, CefRefPtr<CefCommandLine> line) {
  if (!host_ || !process_type.empty()) return;
  for (const char* s : kOff) line->AppendSwitch(s);
  line->AppendSwitch("disable-backgrounding-occluded-windows");  // the page under a question: it takes the view over it for a solid one
  line->AppendSwitchWithValue("disable-features", kFeaturesOff);
  line->AppendSwitchWithValue("disable-blink-features", "SanitizerAPI");  // setHTML, parseHTML: markup from a text; the latter comes after text_only.js has run
  line->AppendSwitchWithValue("component-updater", "url-source=http://127.0.0.1:1/");  // it asks on even with the preference off
  line->AppendSwitchWithValue("host-resolver-rules", "MAP * ~NOTFOUND");               // under the view's own refusals: no name is looked up, no address reached
  line->AppendSwitchWithValue("password-store", "basic");                              // Linux: no keyring question
  if (!host_->options().hidden) return;
  for (const char* s : {"disable-gpu", "disable-gpu-compositing", "disable-software-rasterizer", "mute-audio"}) line->AppendSwitch(s);
  line->AppendSwitchWithValue("autoplay-policy", "user-gesture-required");
#if defined(OS_LINUX)
  line->AppendSwitchWithValue("ozone-platform", "headless");  // no display asked for
#endif
}

void App::OnContextInitialized() {
  CefRefPtr<CefValue> no = CefValue::Create(), proxied = CefValue::Create();
  no->SetBool(false), proxied->SetString("disable_non_proxied_udp");
  const auto prefer = [](CefRefPtr<CefPreferenceManager> in, const char* name, CefRefPtr<CefValue> value) {
    if (CefString why; !in->SetPreference(name, value, why)) Host::log("Chromium's setting %s: %s", name, why.ToString().c_str());
  };
  prefer(CefPreferenceManager::GetGlobalPreferenceManager(), "component_updates.component_updates_enabled", no);
  CefRefPtr<CefRequestContext> profile = CefRequestContext::GetGlobalContext();
  prefer(profile, "webrtc.ip_handling_policy", proxied);
  for (const char* p : {"printing.enabled",  // window.print() opens the system's print panel, from a hidden run too
                        "browser.enable_spellchecking", "safebrowsing.enabled", "search.suggest_enabled", "translate.enabled", "autofill.profile_enabled", "autofill.credit_card_enabled",
                        "credentials_enable_service", "alternate_error_pages.enabled"})
    prefer(profile, p, no);
}

void App::OnContextCreated(CefRefPtr<CefBrowser> b, CefRefPtr<CefFrame> f, CefRefPtr<CefV8Context> c) {
  if (f->GetURL().ToString().rfind("chrome-error:", 0) == 0) return;  // Chromium's own page where a frame was refused
  CefRefPtr<CefV8Value> value;
  CefRefPtr<CefV8Exception> wrong;
  if (!c->Eval(kTextOnlyScript, "launcher", 1, value, wrong)) c->GetGlobal()->DeleteValue("document");  // a page without its limits: none
  if (!page_side_) page_side_ = CefMessageRouterRendererSide::Create(router_config());
  page_side_->OnContextCreated(b, f, c);
}
void App::OnContextReleased(CefRefPtr<CefBrowser> b, CefRefPtr<CefFrame> f, CefRefPtr<CefV8Context> c) {
  if (page_side_) page_side_->OnContextReleased(b, f, c);
}
bool App::OnProcessMessageReceived(CefRefPtr<CefBrowser> b, CefRefPtr<CefFrame> f, CefProcessId from, CefRefPtr<CefProcessMessage> m) {
  return page_side_ && page_side_->OnProcessMessageReceived(b, f, from, m);
}

}  // namespace rekit::window
