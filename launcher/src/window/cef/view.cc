#include "window/cef/view.h"
#if defined(OS_MAC)
#include "window/cef/over_mac.h"
#endif

#if defined(_WIN32)
#include "window/cef/taskbar_win.h"
#else
#include <sys/wait.h>
#endif

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iterator>
#include <utility>

#include "include/base/cef_callback.h"
#include "include/cef_devtools_message_observer.h"
#include "include/cef_image.h"
#include "include/cef_parser.h"
#include "include/cef_task.h"
#include "include/views/cef_display.h"
#include "include/views/cef_label_button.h"
#include "include/wrapper/cef_closure_task.h"

namespace rekit::window {
namespace {
constexpr cef_color_t kGround = 0xFF0B0E12;  // before the page is painted
constexpr int kNoSandbox = 71;               // helper_mac.cc

double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

class WindowDelegate : public CefWindowDelegate {
 public:
  explicit WindowDelegate(Host* host) : host_(host) {}
  void OnWindowCreated(CefRefPtr<CefWindow> w) override {
    host_->opened();
    w->SetTitle(host_->options().title);
    w->SetBackgroundColor(kGround);
    w->CenterWindow(CefSize(host_->options().width, host_->options().height));
#if defined(OS_WIN)
    // There the size is the whole window's, with its title and the borders that nobody sees: the page is to have it, if there is room.
    const CefRect all = w->GetBoundsInScreen(), page = w->GetClientAreaBoundsInScreen(), room = w->GetDisplay()->GetWorkArea();
    w->CenterWindow(CefSize(std::min(all.width * 2 - page.width, room.width), std::min(all.height * 2 - page.height, room.height)));
    if (!pins_the_launcher(w->GetWindowHandle(), host_->options())) Host::log("the taskbar wasn't told what to pin");
#endif
    std::ifstream in(host_->options().icon, std::ios::binary);
    const std::string png((std::istreambuf_iterator<char>(in)), {});
    CefRefPtr<CefImage> icon = CefImage::CreateImage();
    if (!png.empty() && icon->AddPNG(1.0f, png.data(), png.size())) w->SetWindowIcon(icon), w->SetWindowAppIcon(icon);
    Host::say("handle " + std::to_string((unsigned long long)w->GetWindowHandle()));
  }
  void OnWindowActivationChanged(CefRefPtr<CefWindow>, bool active) override { host_->front(active); }
  void OnWindowBoundsChanged(CefRefPtr<CefWindow>, const CefRect&) override { host_->sized(); }
#if defined(OS_WIN)
  void OnWindowClosing(CefRefPtr<CefWindow> w) override { pins_nothing(w->GetWindowHandle()); }
#endif
  void OnWindowDestroyed(CefRefPtr<CefWindow>) override {
    CefPostTask(TID_UI, base::BindOnce([] {
      if (Host::get()) Host::get()->closed();
    }));
  }
  bool CanClose(CefRefPtr<CefWindow>) override {  // the launcher decides: a job may be running
    if (!host_->ending()) return Host::say("close"), false;
    CefRefPtr<CefBrowser> b = host_->view() ? host_->view()->browser() : nullptr;  // none: the page is away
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
  IMPLEMENT_REFCOUNTING(WindowDelegate);
};

// The page's last picture, while it is away: a press on it is a look at the window.
class PictureDelegate : public CefButtonDelegate {
 public:
  void OnButtonPressed(CefRefPtr<CefButton>) override { Host::get()->look(); }

 private:
  IMPLEMENT_REFCOUNTING(PictureDelegate);
};

// Page.captureScreenshot's answer.
class Taken : public CefDevToolsMessageObserver {
 public:
  int id = 0;
  explicit Taken(std::function<void(const std::string& png)> then) : then_(std::move(then)) {}
  void OnDevToolsMethodResult(CefRefPtr<CefBrowser>, int of, bool success, const void* result, size_t n) override {
    if (of != id) return;  // of one before it
    CefRefPtr<CefValue> v = success ? CefParseJSON(result, n, JSON_PARSER_RFC) : nullptr;
    CefRefPtr<CefBinaryValue> b = v && v->GetType() == VTYPE_DICTIONARY ? CefBase64Decode(v->GetDictionary()->GetString("data")) : nullptr;
    std::string png(b ? b->GetSize() : 0, '\0');
    if (b) b->GetData(png.data(), png.size(), 0);
    CefPostTask(TID_UI, base::BindOnce([](std::function<void(const std::string&)> then, std::string png) { then(png); }, then_, png));
  }

 private:
  const std::function<void(const std::string& png)> then_;
  IMPLEMENT_REFCOUNTING(Taken);
};

class ViewDelegate : public CefBrowserViewDelegate {
 public:
  cef_runtime_style_t GetBrowserRuntimeStyle() override { return CEF_RUNTIME_STYLE_ALLOY; }

 private:
  IMPLEMENT_REFCOUNTING(ViewDelegate);
};

CefRefPtr<CefView> picture_of(CefRefPtr<CefWindow> w, const std::string& data) {
  CefRefPtr<CefLabelButton> b = CefLabelButton::CreateLabelButton(new PictureDelegate, "");
  CefRefPtr<CefImage> image = CefImage::CreateImage();
  const float scale = w->GetDisplay()->GetDeviceScaleFactor();
  if (!data.empty() && (data[0] == '\xff' ? image->AddJPEG(scale, data.data(), data.size()) : image->AddPNG(scale, data.data(), data.size()))) b->SetImage(CEF_BUTTON_STATE_NORMAL, image);
  b->SetHorizontalAlignment(CEF_HORIZONTAL_ALIGNMENT_CENTER), b->SetInkDropEnabled(false), b->SetFocusable(false);
  b->SetInsets(CefInsets(0, 0, 0, 0)), b->SetBackgroundColor(kGround);  // else a button's margins, white, show at its sides
  return b;
}

void refused(const std::string& what) { Host::page_error("the page tried to " + what + ": refused"); }
}  // namespace

View::View(Host* host, std::string site, std::string first, CefMessageRouterBrowserSide::Handler* handler, bool over)
    : host_(host), site_(std::move(site)), first_(std::move(first)), handler_(handler), over_(over), covered_(over), router_(CefMessageRouterBrowserSide::Create(router_config())) {
  router_->AddHandler(handler, false);
}

void View::open(CefRefPtr<View> under) {
  if (over_) window_ = under->window_;
  else if (!host_->options().hidden) window_ = CefWindow::CreateTopLevelWindow(new WindowDelegate(host_));
  put_page();
  if (!over_) CefPostDelayedTask(TID_UI, base::BindOnce(&View::show, this), 1500);  // a page that is slow to draw: its ground meanwhile
}

void View::put_page() {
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
    overlay_ = window_->AddOverlayView(view_, CEF_DOCKING_MODE_CUSTOM, true);
    sized(), overlay_->SetVisible(true), sized();  // the keyboard once it has drawn: before that it can't take it
    return;
  }
  window_->AddChildView(view_), window_->Layout();
}

void View::rest() {
  if (away_) return;
  away_ = true;
  if (!browser_) return;  // being made: OnAfterCreated
  if (host_->options().hidden) return static_cast<void>(browser_->GetHost()->CloseBrowser(true));
  taking_ = take("png", [me = CefRefPtr<View>(this)](const std::string& png) { me->picture(png); });
  CefPostDelayedTask(TID_UI, base::BindOnce(&View::picture, this, std::string()), 2000);  // no picture: the ground
}

CefRefPtr<CefRegistration> View::take(const char* format, std::function<void(const std::string& picture)> then) {
  if (!browser_) return nullptr;
  CefRefPtr<CefDictionaryValue> how = CefDictionaryValue::Create();
  how->SetString("format", format);
  CefRefPtr<Taken> taken = new Taken(std::move(then));
  CefRefPtr<CefRegistration> r = browser_->GetHost()->AddDevToolsMessageObserver(taken);
  taken->id = browser_->GetHost()->ExecuteDevToolsMethod(0, "Page.captureScreenshot", how);
  return r;
}

void View::picture(const std::string& png) {
  if (!away_ || !taking_ || closing_) return;
  taking_ = nullptr;
  const CefRefPtr<CefView> b = picture_of(window_, png);
  window_->RemoveChildView(view_), view_ = nullptr;  // its browser ends with it
  picture_ = b, window_->AddChildView(b), window_->Layout();
}

void View::back() {
  if (!away_) return;
  away_ = false;
  if (std::exchange(taking_, nullptr)) return;  // it was still there
  if (picture_) window_->RemoveChildView(picture_), picture_ = nullptr;
  put_page();
  if (view_) view_->RequestFocus();
}

void View::again(const std::string& first) {
  first_ = first, ended_.clear();
  if (closing_ || away_) return;
  const CefRefPtr<CefBrowser> old = std::exchange(browser_, nullptr);
  if (view_) window_->RemoveChildView(view_), view_ = nullptr;  // its browser ends with it
  else if (old) old->GetHost()->CloseBrowser(true);
  put_page();
  if (view_ && !covered_) view_->RequestFocus();
}

void View::show() {
  if (window_ && !window_->IsVisible() && !host_->ending()) window_->Show(), view_ ? view_->RequestFocus() : void();
}

void View::come_to_front() {
  if (!window_) return;
  if (window_->IsMinimized()) window_->Restore();
  window_->Show(), window_->Activate(), view_ ? view_->RequestFocus() : void();
}

void View::close() {
  if (closing_) return;
  closing_ = true, uncover();
  if (over_) router_->RemoveHandler(handler_), handler_ = nullptr;
  if (overlay_) overlay_->SetVisible(false), overlay_->Destroy(), overlay_ = nullptr, view_ = nullptr;  // its browser ends with the last hold on the view
  else if (browser_) browser_->GetHost()->CloseBrowser(true);
  else if (window_) window_->Close();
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

// A line of one point is left free at the bottom. Chromium takes the view over the page for a solid one, and stops drawing
// a page that is covered whole.
void View::sized() {
  if (!overlay_ || !window_) return;
  const CefRect r = window_->GetClientAreaBoundsInScreen();
#if defined(OS_MAC)
  overlay_->SetBounds(CefRect(0, 0, r.width, grown_ ? r.height - 1 : 1)), lay_over(window_->GetWindowHandle(), grown_, uncovered_);
#else
  overlay_->SetBounds(CefRect(0, grown_ ? 0 : r.height - 1, r.width, grown_ ? r.height - 1 : 1));
  if (still_) still_->SetBounds(CefRect(0, 0, r.width, r.height));
#endif
}

void View::grow(const std::string& jpeg) {
  if (grown_ || !overlay_ || !window_) return;
#if !defined(OS_MAC)  // there it isn't seen until it has drawn
  if (!jpeg.empty()) still_ = window_->AddOverlayView(picture_of(window_, jpeg), CEF_DOCKING_MODE_CUSTOM, false);
  if (still_) sized(), still_->SetVisible(true);  // before what is under it grows
#endif
  grown_ = true, sized();
}

void View::uncover() {
  uncovered_ = true;
#if defined(OS_MAC)
  if (!closing_) sized();
#endif
  if (still_) still_->SetVisible(false), still_->Destroy(), still_ = nullptr;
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
  if (closing_ || away_ || host_->ending())  // not wanted any more; closed after its own calls
    CefPostTask(TID_UI, base::BindOnce([](CefRefPtr<View> me, CefRefPtr<CefBrowser> b) {
      if (me->closing_ || (me->away_ && me->host_->options().hidden)) b->GetHost()->CloseBrowser(true);
      else if (me->host_->ending()) me->close();
      else if (std::exchange(me->away_, false)) me->rest();
    }, CefRefPtr<View>(this), b));
}

void View::OnBeforeClose(CefRefPtr<CefBrowser> b) {
  router_->OnBeforeClose(b);
  if (browser_ && browser_->IsSame(b)) browser_ = nullptr;
  if (over_ || host_->ending()) window_ = nullptr, view_ = nullptr, overlay_ = nullptr, still_ = nullptr;
  CefPostTask(TID_UI, base::BindOnce([](CefRefPtr<View> me) {  // after the browser's own calls
    if (me->handler_ && (me->over_ || me->host_->ending())) me->router_->RemoveHandler(me->handler_);
    me->host_->closed();
  }, CefRefPtr<View>(this)));
}

bool View::OnRenderProcessUnresponsive(CefRefPtr<CefBrowser>, CefRefPtr<CefUnresponsiveProcessCallback> callback) {
  Host::page_error("the page hangs: its process is ended");
  return callback->Terminate(), true;
}

void View::OnRenderProcessTerminated(CefRefPtr<CefBrowser> b, TerminationStatus, int code, const CefString& text) {
  router_->OnRenderProcessTerminated(b);
  if (host_->ending() || closing_ || away_ || !browser_ || !browser_->IsSame(b)) return;
#if !defined(OS_WIN)
  if (WIFEXITED(code)) code = WEXITSTATUS(code);  // as waitpid() has it
#endif
  if (code == kNoSandbox) return Host::failed("sandbox", "Chromium's sandbox can't start on this computer");
  if (on_dead) return on_dead();
  ended_.push_back(now());
  int lately = 0;
  for (const double t : ended_) lately += now() - t < 60;
  Host::page_error("the page's process ended (" + std::to_string(code) + ", " + text.ToString() + ")");
  if (lately > 3 || (!host_->up() && !host_->last_pages())) return host_->next_pages("ended", lately > 3 ? "the page keeps failing" : "the page's process ended while it opened");
  CefPostTask(TID_UI, base::BindOnce([](CefRefPtr<CefBrowser> browser) { browser->Reload(); }, b));
}

void View::OnPaint(CefRefPtr<CefBrowser>, PaintElementType type, const RectList&, const void* buffer, int w, int h) {
  if (type != PET_VIEW) return;
  const unsigned char* p = static_cast<const unsigned char*>(buffer);
  pixels_.bgra.assign(p, p + static_cast<size_t>(w) * h * 4), pixels_.w = w, pixels_.h = h;
}

}  // namespace rekit::window
