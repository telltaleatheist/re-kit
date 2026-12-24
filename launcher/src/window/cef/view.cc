#include "window/cef/view.h"

#if !defined(_WIN32)
#include <sys/wait.h>
#endif

#include <chrono>
#include <fstream>
#include <iterator>

#include "include/base/cef_callback.h"
#include "include/cef_image.h"
#include "include/cef_task.h"
#include "include/wrapper/cef_closure_task.h"

namespace rekit::window {
namespace {
constexpr cef_color_t kGround = 0xFF0B0E12;  // before the page is painted
constexpr int kNoSandbox = 71;               // helper_mac.cc

double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

class WindowDelegate : public CefWindowDelegate {
 public:
  WindowDelegate(Host* host, CefRefPtr<CefBrowserView> view) : host_(host), view_(view) {}
  void OnWindowCreated(CefRefPtr<CefWindow> w) override {
    w->AddChildView(view_);
    w->SetTitle(host_->options().title);
    w->SetBackgroundColor(kGround);
    w->CenterWindow(CefSize(host_->options().width, host_->options().height));
    std::ifstream in(host_->options().icon, std::ios::binary);
    const std::string png((std::istreambuf_iterator<char>(in)), {});
    CefRefPtr<CefImage> icon = CefImage::CreateImage();
    if (!png.empty() && icon->AddPNG(1.0f, png.data(), png.size())) w->SetWindowIcon(icon), w->SetWindowAppIcon(icon);
  }
  void OnWindowActivationChanged(CefRefPtr<CefWindow>, bool active) override { host_->front(active); }
  void OnWindowBoundsChanged(CefRefPtr<CefWindow>, const CefRect&) override { host_->sized(); }
  void OnWindowDestroyed(CefRefPtr<CefWindow>) override { view_ = nullptr; }
  bool CanClose(CefRefPtr<CefWindow>) override {  // the launcher decides: a job may be running
    if (!host_->ending()) return Host::say("close"), false;
    CefRefPtr<CefBrowser> b = view_ ? view_->GetBrowser() : nullptr;
    return !b || b->GetHost()->TryCloseBrowser();
  }
  CefSize GetPreferredSize(CefRefPtr<CefView>) override { return CefSize(host_->options().width, host_->options().height); }
  cef_runtime_style_t GetWindowRuntimeStyle() override { return CEF_RUNTIME_STYLE_ALLOY; }
#if defined(OS_LINUX)
  bool GetLinuxWindowProperties(CefRefPtr<CefWindow>, CefLinuxWindowProperties& p) override {
    for (cef_string_t* s : {&p.wayland_app_id, &p.wm_class_class, &p.wm_class_name}) CefString{s} = host_->options().app_id;
    return true;
  }
#endif

 private:
  Host* const host_;
  CefRefPtr<CefBrowserView> view_;
  IMPLEMENT_REFCOUNTING(WindowDelegate);
};

class ViewDelegate : public CefBrowserViewDelegate {
 public:
  cef_runtime_style_t GetBrowserRuntimeStyle() override { return CEF_RUNTIME_STYLE_ALLOY; }

 private:
  IMPLEMENT_REFCOUNTING(ViewDelegate);
};

void refused(const std::string& what) { Host::page_error("the page tried to " + what + ": refused"); }
}  // namespace

View::View(Host* host, std::string site, std::string first, CefMessageRouterBrowserSide::Handler* handler, bool over)
    : host_(host), site_(std::move(site)), first_(std::move(first)), handler_(handler), over_(over), covered_(over), router_(CefMessageRouterBrowserSide::Create(router_config())) {
  router_->AddHandler(handler, false);
}

void View::open(CefRefPtr<View> under) {
  host_->opened();
  CefBrowserSettings s;
  s.windowless_frame_rate = 60;
  s.background_color = over_ ? 0 : kGround;  // the page shows through what is over it
  s.local_storage = STATE_DISABLED;  // a page keeps what it keeps in the launcher's store
  if (host_->options().hidden) {
    CefWindowInfo info;
    info.SetAsWindowless(kNullWindowHandle);
    info.runtime_style = CEF_RUNTIME_STYLE_ALLOY;
    CefBrowserHost::CreateBrowser(info, this, first_, s, nullptr, nullptr);
    return;
  }
  view_ = CefBrowserView::CreateBrowserView(this, first_, s, nullptr, nullptr, new ViewDelegate);
  if (over_) {
    window_ = under->window_;
    overlay_ = window_->AddOverlayView(view_, CEF_DOCKING_MODE_CUSTOM, true);
    sized(), overlay_->SetVisible(true);  // the keyboard once it has drawn: before that it can't take it
    return;
  }
  window_ = CefWindow::CreateTopLevelWindow(new WindowDelegate(host_, view_));
  CefPostDelayedTask(TID_UI, base::BindOnce(&View::show, this), 1500);  // a page that is slow to draw: its ground meanwhile
}

void View::show() {
  if (window_ && !window_->IsVisible() && !host_->ending()) window_->Show(), view_->RequestFocus();
}

void View::come_to_front() {
  if (!window_) return;
  if (window_->IsMinimized()) window_->Restore();
  window_->Show(), window_->Activate(), view_->RequestFocus();
}

void View::close() {
  if (closing_) return;
  closing_ = true;
  if (over_) router_->RemoveHandler(handler_), handler_ = nullptr;
  if (overlay_) overlay_->SetVisible(false), overlay_->Destroy(), overlay_ = nullptr;  // its browser ends with it
  else if (browser_) browser_->GetHost()->CloseBrowser(true);
}

void View::covered(bool yes) {
  if (!yes) return focus();
  covered_ = true;
  if (host_->options().hidden && browser_) browser_->GetHost()->SetFocus(false);
}

void View::focus() {
  covered_ = false;
  if (!host_->options().hidden && view_) view_->RequestFocus();
  if (browser_) browser_->GetHost()->SetFocus(true);
}

void View::sized() {
  if (!overlay_ || !window_) return;
  const CefRect r = window_->GetClientAreaBoundsInScreen();
  overlay_->SetBounds(CefRect(0, 0, r.width, r.height));
}

bool View::OnBeforeBrowse(CefRefPtr<CefBrowser> b, CefRefPtr<CefFrame> f, CefRefPtr<CefRequest> request, bool, bool) {
  const std::string url = request->GetURL();
  if (!own(url)) return refused("go to " + url), true;  // a link in the player's browser is opened by its name: open_link
  router_->OnBeforeBrowse(b, f);
  return false;
}

// about:blank asks no handler: a page that goes there is brought back.
void View::OnAddressChange(CefRefPtr<CefBrowser> b, CefRefPtr<CefFrame> f, const CefString& url) {
  if (!f->IsMain() || own(url)) return;
  refused("go to " + url.ToString());
  CefPostTask(TID_UI, base::BindOnce([](CefRefPtr<CefBrowser> browser, std::string first) { browser->GetMainFrame()->LoadURL(first); }, b, first_));
}

bool View::OnOpenURLFromTab(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame>, const CefString& url, cef_window_open_disposition_t, bool) { return refused("open " + url.ToString()), true; }

bool View::OnBeforePopup(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame>, int, const CefString& url, const CefString&, cef_window_open_disposition_t, bool, const CefPopupFeatures&, CefWindowInfo&,
                         CefRefPtr<CefClient>&, CefBrowserSettings&, CefRefPtr<CefDictionaryValue>&, bool*) {
  return refused("open a window with " + url.ToString()), true;
}

View::ReturnValue View::OnBeforeResourceLoad(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame>, CefRefPtr<CefRequest> request, CefRefPtr<CefCallback>) {
  const std::string url = request->GetURL();
  if (own(url) || (!over_ && url.rfind(kArt, 0) == 0)) return RV_CONTINUE;
  refused("load " + url);
  return RV_CANCEL;
}

bool View::CanDownload(CefRefPtr<CefBrowser>, const CefString& url, const CefString&) { return refused("save " + url.ToString().substr(0, 200)), false; }

// Without this a file dropped on the page would be opened as one. The page isn't told that anything is over it: files get a
// view of their own to be let go on (host.cc).
bool View::OnDragEnter(CefRefPtr<CefBrowser>, CefRefPtr<CefDragData> data, cef_drag_operations_mask_t) {
  std::vector<CefString> paths;
  data->GetFilePaths(paths);
  if (on_files && !paths.empty()) on_files(std::vector<std::string>(paths.begin(), paths.end()));
  return !takes_drops;
}

bool View::OnFileDialog(CefRefPtr<CefBrowser>, FileDialogMode, const CefString&, const CefString&, const std::vector<CefString>&, const std::vector<CefString>&, const std::vector<CefString>&,
                        CefRefPtr<CefFileDialogCallback> c) {
  return refused("open a file window"), c->Cancel(), true;
}

bool View::OnJSDialog(CefRefPtr<CefBrowser>, const CefString&, JSDialogType, const CefString&, const CefString&, CefRefPtr<CefJSDialogCallback> c, bool&) {
  return refused("show a box of the browser's"), c->Continue(false, ""), true;  // answered here: suppress_message still shows Chromium's own
}

bool View::OnConsoleMessage(CefRefPtr<CefBrowser>, cef_log_severity_t severity, const CefString& text, const CefString& source, int line) {
  const std::string from = source.ToString(), where = from.empty() ? "" : " (" + from.substr(from.rfind('/') + 1) + ":" + std::to_string(line) + ")";
  if (text.ToString().find("Permissions-Policy header: Unrecognized feature") != std::string::npos) return true;  // ours names some this Chromium lacks
  if (severity >= LOGSEVERITY_ERROR) Host::page_error(text.ToString() + where);
  else Host::page_log(text.ToString() + where);
  return true;
}

void View::OnAfterCreated(CefRefPtr<CefBrowser> b) {
  browser_ = b;
  if (host_->options().hidden) b->GetHost()->SetAudioMuted(true), b->GetHost()->SetFocus(true);  // the page's own focus: no window's
  if (closing_) b->GetHost()->CloseBrowser(true);
  else if (host_->ending()) close();
}

void View::OnBeforeClose(CefRefPtr<CefBrowser> b) {
  router_->OnBeforeClose(b);
  browser_ = nullptr, window_ = nullptr, view_ = nullptr, overlay_ = nullptr;
  CefPostTask(TID_UI, base::BindOnce([](CefRefPtr<View> me) {  // after the browser's own calls
    if (me->handler_) me->router_->RemoveHandler(me->handler_);
    me->host_->closed();
  }, CefRefPtr<View>(this)));
}

void View::OnRenderProcessTerminated(CefRefPtr<CefBrowser> b, TerminationStatus, int code, const CefString& text) {
  router_->OnRenderProcessTerminated(b);
  if (host_->ending() || closing_) return;
#if !defined(OS_WIN)
  if (WIFEXITED(code)) code = WEXITSTATUS(code);  // as waitpid() has it
#endif
  if (code == kNoSandbox) return Host::failed("sandbox", "Chromium's sandbox can't start on this computer");
  if (on_dead) return on_dead();
  ended_.push_back(now());
  int lately = 0;
  for (const double t : ended_) lately += now() - t < 60;
  Host::page_error("the page's process ended (" + std::to_string(code) + ", " + text.ToString() + ")");
  if (lately > 3) return Host::failed("ended", "the page keeps failing");
  CefPostTask(TID_UI, base::BindOnce([](CefRefPtr<CefBrowser> browser) { browser->Reload(); }, b));
}

void View::OnPaint(CefRefPtr<CefBrowser>, PaintElementType type, const RectList&, const void* buffer, int w, int h) {
  if (type != PET_VIEW) return;
  const unsigned char* p = static_cast<const unsigned char*>(buffer);
  pixels_.bgra.assign(p, p + static_cast<size_t>(w) * h * 4), pixels_.w = w, pixels_.h = h;
}

}  // namespace rekit::window
