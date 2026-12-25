#pragma once
// One browser of the window: the page, or what is over it (over.h). What it is refused, a hidden run's pixels, its process
// ending. The page's has the window.
#include <functional>
#include <string>
#include <vector>

#include "include/cef_client.h"
#include "include/cef_focus_handler.h"
#include "include/views/cef_browser_view.h"
#include "include/views/cef_overlay_controller.h"
#include "include/views/cef_window.h"
#include "window/cef/host.h"
#include "window/words_seen.h"

namespace rekit::window {

class View : public CefClient,
             public CefRequestHandler,
             public CefResourceRequestHandler,
             public CefLifeSpanHandler,
             public CefDownloadHandler,
             public CefPermissionHandler,
             public CefDialogHandler,
             public CefJSDialogHandler,
             public CefContextMenuHandler,
             public CefDragHandler,
             public CefDisplayHandler,
             public CefFocusHandler,
             public CefRenderHandler {
 public:
  // site: where its pages are, and the only place it can go
  View(Host* host, std::string site, std::string first, CefMessageRouterBrowserSide::Handler* handler, bool over);

  void open(CefRefPtr<View> under = nullptr);
  void show();  // the first page is drawn
  void come_to_front();
  void close();
  void rest();  // the page is closed; the window stays, with the page's last picture
  void back();
  void again(const std::string& first);  // other pages, in a browser of their own
  void covered(bool yes);  // something is over it: the keyboard isn't its own
  void focus();            // the keyboard is its own
  void sized();            // the window was: what is over it follows
  void grow(const std::string& jpeg);  // what is over it gets the window's size; until it has drawn, this picture of the page is over it
  void uncover();                      // it has drawn
  // A picture of what is drawn now, "" when there is none; not once what it gives is let go. nullptr: no browser to ask.
  CefRefPtr<CefRegistration> take(const char* format, std::function<void(const std::string& picture)> then);
  std::function<void()> on_dead;                                      // its process ended; without it the page is loaded again
  std::function<void(const std::vector<std::string>& files)> on_files;  // dragged over it
  bool takes_drops = false;
  CefRefPtr<CefBrowser> browser() { return browser_; }
  const Drawn& pixels() const { return pixels_; }  // a hidden run's

  CefRefPtr<CefRequestHandler> GetRequestHandler() override { return this; }
  CefRefPtr<CefLifeSpanHandler> GetLifeSpanHandler() override { return this; }
  CefRefPtr<CefDownloadHandler> GetDownloadHandler() override { return this; }
  CefRefPtr<CefPermissionHandler> GetPermissionHandler() override { return this; }
  CefRefPtr<CefDialogHandler> GetDialogHandler() override { return this; }
  CefRefPtr<CefJSDialogHandler> GetJSDialogHandler() override { return this; }
  CefRefPtr<CefContextMenuHandler> GetContextMenuHandler() override { return this; }
  CefRefPtr<CefDragHandler> GetDragHandler() override { return this; }
  CefRefPtr<CefDisplayHandler> GetDisplayHandler() override { return this; }
  CefRefPtr<CefFocusHandler> GetFocusHandler() override { return this; }
  CefRefPtr<CefRenderHandler> GetRenderHandler() override { return host_->options().hidden ? this : nullptr; }
  bool OnProcessMessageReceived(CefRefPtr<CefBrowser> b, CefRefPtr<CefFrame> f, CefProcessId from, CefRefPtr<CefProcessMessage> m) override {
    return router_->OnProcessMessageReceived(b, f, from, m);
  }

  // where a page can go: nowhere but the launcher's own pages
  bool OnBeforeBrowse(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame>, CefRefPtr<CefRequest>, bool user_gesture, bool is_redirect) override;
  bool OnOpenURLFromTab(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame>, const CefString& url, cef_window_open_disposition_t, bool user_gesture) override;
  bool OnBeforePopup(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame>, int, const CefString& url, const CefString&, cef_window_open_disposition_t, bool user_gesture, const CefPopupFeatures&,
                     CefWindowInfo&, CefRefPtr<CefClient>&, CefBrowserSettings&, CefRefPtr<CefDictionaryValue>&, bool*) override;
  // what it can load
  CefRefPtr<CefResourceRequestHandler> GetResourceRequestHandler(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame>, CefRefPtr<CefRequest>, bool, bool, const CefString&, bool&) override { return this; }
  ReturnValue OnBeforeResourceLoad(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame>, CefRefPtr<CefRequest>, CefRefPtr<CefCallback>) override;
  void OnProtocolExecution(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame>, CefRefPtr<CefRequest>, bool& allow) override { allow = false; }
  bool CanDownload(CefRefPtr<CefBrowser>, const CefString& url, const CefString&) override;
  // what it can ask the player for by itself: nothing
  bool OnRequestMediaAccessPermission(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame>, const CefString&, uint32_t, CefRefPtr<CefMediaAccessCallback> c) override { return c->Cancel(), true; }
  bool OnShowPermissionPrompt(CefRefPtr<CefBrowser>, uint64_t, const CefString&, uint32_t, CefRefPtr<CefPermissionPromptCallback> c) override {
    return c->Continue(CEF_PERMISSION_RESULT_DENY), true;
  }
  bool OnFileDialog(CefRefPtr<CefBrowser>, FileDialogMode, const CefString&, const CefString&, const std::vector<CefString>&, const std::vector<CefString>&, const std::vector<CefString>&,
                    CefRefPtr<CefFileDialogCallback> c) override;
  bool OnJSDialog(CefRefPtr<CefBrowser>, const CefString&, JSDialogType, const CefString&, const CefString&, CefRefPtr<CefJSDialogCallback> c, bool&) override;
  bool OnBeforeUnloadDialog(CefRefPtr<CefBrowser>, const CefString&, bool, CefRefPtr<CefJSDialogCallback> c) override { return c->Continue(true, ""), true; }
  void OnBeforeContextMenu(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame>, CefRefPtr<CefContextMenuParams>, CefRefPtr<CefMenuModel> m) override { m->Clear(); }
  bool OnDragEnter(CefRefPtr<CefBrowser>, CefRefPtr<CefDragData> data, cef_drag_operations_mask_t) override;
  bool OnSetFocus(CefRefPtr<CefBrowser>, FocusSource) override { return covered_; }
  void OnTakeFocus(CefRefPtr<CefBrowser> b, bool) override { b->GetHost()->SetFocus(true); }  // Tab past its last button
  void OnAddressChange(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame>, const CefString& url) override;
  bool OnConsoleMessage(CefRefPtr<CefBrowser>, cef_log_severity_t, const CefString& text, const CefString& source, int line) override;

  void OnAfterCreated(CefRefPtr<CefBrowser> b) override;
  void OnBeforeClose(CefRefPtr<CefBrowser> b) override;
  // The page takes no key or click for 15 seconds: its process is ended, and it is loaded again.
  bool OnRenderProcessUnresponsive(CefRefPtr<CefBrowser>, CefRefPtr<CefUnresponsiveProcessCallback> callback) override;
  void OnRenderProcessTerminated(CefRefPtr<CefBrowser>, TerminationStatus, int code, const CefString& text) override;

  void GetViewRect(CefRefPtr<CefBrowser>, CefRect& r) override { r.Set(0, 0, host_->width(), host_->height()); }
  void OnPaint(CefRefPtr<CefBrowser>, PaintElementType, const RectList&, const void*, int, int) override;

 private:
  void put_page();  // a browser into the window
  void picture(const std::string& png);  // instead of it
  bool own(const std::string& url) const { return url.rfind(site_, 0) == 0; }

  Host* const host_;
  const std::string site_;
  std::string first_;
  CefMessageRouterBrowserSide::Handler* handler_;
  const bool over_;
  bool grown_ = false, uncovered_ = false;
  bool covered_;  // it takes no keyboard: something is over it, or it hasn't drawn yet
  CefRefPtr<CefMessageRouterBrowserSide> router_;
  CefRefPtr<CefBrowser> browser_;
  CefRefPtr<CefBrowserView> view_;
  CefRefPtr<CefWindow> window_;
  CefRefPtr<CefOverlayController> overlay_;
  CefRefPtr<CefView> picture_;
  CefRefPtr<CefOverlayController> still_;
  CefRefPtr<CefRegistration> taking_;  // of the picture
  bool away_ = false;
  bool closing_ = false;
  Drawn pixels_;
  std::vector<double> ended_;  // when its page's process ended
  IMPLEMENT_REFCOUNTING(View);
};

}  // namespace rekit::window
