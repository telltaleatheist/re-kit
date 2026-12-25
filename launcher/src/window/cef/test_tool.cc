#include "window/cef/test_tool.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <utility>
#include <vector>

#include "include/base/cef_callback.h"
#include "include/cef_devtools_message_observer.h"
#include "include/cef_drag_data.h"
#include "include/cef_image.h"
#include "include/cef_parser.h"
#include "include/cef_task.h"
#include "include/wrapper/cef_closure_task.h"
#include "window/cef/over.h"
#include "window/cef/view.h"

namespace rekit::window {

// "eval ID JS" -> "ID <JSON>" (or "ID threw ..."), "click ID SELECTOR" -> "ID true", "lose": the next piece of the state
// isn't told, "ready ID" -> "ID true" once the page has drawn, "ready-over ID" once what is over it has. "at over" and
// "at page": where the next ones go. "hang". "fail CODE": as if the window couldn't go on. "key ID NAME" (after it " down" or " up" alone), "drag ID FILE[|FILE...]", "drop ID", "leave ID", "hide ID true|false", "size ID W H", "slow ID MS",
// "patience ID MS MS": how long pages may take to come up, and to have something to press.
// "picture ID FILE.png": of both together. Through DevTools' own protocol in the process: no port.
class Tool : public TestTool, public CefDevToolsMessageObserver {
 public:
  explicit Tool(Host* h) : h_(h) {}

  void line(std::string_view l) override {
    const std::string_view what = word(&l);
    if (what == "lose") return static_cast<void>(lose(h_));
    if (what == "hang") return browser(h_)->GetMainFrame()->ExecuteJavaScript("for (;;) {}", "", 0);  // not by DevTools: a page they are on may hang
    if (what == "fail") return Host::failed(std::string(l).c_str(), "a test wants it");
    if (what == "at") return static_cast<void>(at_over_ = l == "over");
    const std::string id(word(&l));
    if (what == "patience") {
      const int up = std::atoi(std::string(word(&l)).c_str());  // first: a call's arguments are read in any order
      patience(h_, up, std::atoi(std::string(l).c_str())), later(id, 0);
    }
    if (what == "slow") slow(h_, std::atoi(std::string(l).c_str())), later(id, 0);
    if (what == "ready-over") return std::exchange(over_ready_, false) ? Host::say("test " + id + " true") : static_cast<void>(waits_over_ = id);  // each once
    if (what == "ready") return std::exchange(ready_, false) ? Host::say("test " + id + " true") : static_cast<void>(waits_ = id);
    if (what == "slow" || what == "patience") return;
    if (!browser(h_)) return Host::say("test " + id + " threw no page");
    if (what == "eval") evaluate(std::string(l), [id](const std::string& answer) { Host::say("test " + id + " " + answer); });
    if (what == "click") click(id, std::string(l));
    if (what == "key") key(l), later(id, 60);
    if (what == "drag") {  // as a window passes it on: to the page, then to what is over it by then
      drag_ = CefDragData::Create();
      for (size_t at = 0; at <= l.size();) {
        const size_t end = std::min(l.find('|', at), l.size());
        drag_->AddFile(std::string(l.substr(at, end - at)), ""), at = end + 1;
      }
      h_->view()->browser()->GetHost()->DragTargetDragEnter(drag_, middle(), DRAG_OPERATION_COPY), later(id, 0);
    }
    if (what == "drop" && drag_) {
      const CefRefPtr<CefBrowserHost> b = browser(h_)->GetHost();
      b->DragTargetDragEnter(drag_, middle(), DRAG_OPERATION_COPY), b->DragTargetDragOver(middle(), DRAG_OPERATION_COPY);
      CefPostDelayedTask(TID_UI, base::BindOnce([](CefRefPtr<CefBrowserHost> b, CefMouseEvent e) { b->DragTargetDrop(e); }, b, middle()), 150);
      later(id, 300);
    }
    if (what == "hide") {  // the window hidden with its page still there: the other way to rest
      if (h_->options().hidden) browser(h_)->GetHost()->WasHidden(l == "true");
      else if (CefRefPtr<CefWindow> w = CefBrowserView::GetForBrowser(browser(h_))->GetWindow()) l == "true" ? w->Hide() : w->Show();
      later(id, 0);
    }
    if (what == "leave" && drag_) {
      const CefRefPtr<CefBrowserHost> b = browser(h_)->GetHost();
      b->DragTargetDragEnter(drag_, middle(), DRAG_OPERATION_COPY), b->DragTargetDragOver(middle(), DRAG_OPERATION_COPY);
      CefPostDelayedTask(TID_UI, base::BindOnce([](CefRefPtr<CefBrowserHost> b) { b->DragTargetDragLeave(); }, b), 150), later(id, 300);
    }
    if (what == "size") {
      const int width = std::atoi(std::string(word(&l)).c_str());
      size(h_, width, std::atoi(std::string(l).c_str()));
      for (const CefRefPtr<View>& v : {h_->view(), h_->over() ? h_->over()->view() : nullptr})
        if (v && v->browser()) v->browser()->GetHost()->WasResized();
      later(id, 300);
    }
    if (what == "picture") {
      for (const CefRefPtr<View>& v : {h_->view(), h_->over() ? h_->over()->view() : nullptr})
        if (v && v->browser()) v->browser()->GetHost()->Invalidate(PET_VIEW);
      CefPostDelayedTask(TID_UI, base::BindOnce([](CefRefPtr<Tool> t, std::string id, std::string file) { Host::say("test " + id + (t->picture(file) ? " true" : " false")); },
                                                CefRefPtr<Tool>(this), id, std::string(l)), 300);
    }
  }
  void ready(bool over) override {
    if (over) {
      if (waits_over_.empty()) over_ready_ = true;
      else Host::say("test " + std::exchange(waits_over_, {}) + " true");
      return;
    }
    if (waits_.empty()) ready_ = true;
    else Host::say("test " + std::exchange(waits_, {}) + " true");
  }

  void OnDevToolsMethodResult(CefRefPtr<CefBrowser>, int id, bool, const void* result, size_t size) override {
    const auto i = then_.find(id);
    if (i == then_.end()) return;
    const auto then = std::move(i->second);
    then_.erase(i);
    CefRefPtr<CefValue> v = CefParseJSON(result, size, JSON_PARSER_RFC);
    CefRefPtr<CefDictionaryValue> d = v && v->GetType() == VTYPE_DICTIONARY ? v->GetDictionary() : nullptr;
    if (!d || d->HasKey("exceptionDetails")) return then("threw " + (d ? CefWriteJSON(d->GetValue("exceptionDetails"), JSON_WRITER_DEFAULT).ToString().substr(0, 600) : ""));
    CefRefPtr<CefValue> value = d->GetType("result") == VTYPE_DICTIONARY ? d->GetDictionary("result")->GetValue("value") : nullptr;
    then(value ? CefWriteJSON(value, JSON_WRITER_DEFAULT).ToString() : "null");
  }

 private:
  static void lose(Host* h);
  static void size(Host* h, int w, int height);
  static void slow(Host* h, int ms);
  static void patience(Host* h, int up, int nothing);
  CefRefPtr<CefBrowser> browser(Host* h);

  static void later(const std::string& id, int ms) { CefPostDelayedTask(TID_UI, base::BindOnce([](std::string id) { Host::say("test " + id + " true"); }, id), ms); }
  CefMouseEvent middle() const {
    CefMouseEvent e;
    e.x = h_->width() / 2, e.y = h_->height() / 2;
    return e;
  }

  void key(std::string_view l) {
    const std::string name(word(&l));
    struct Key { const char* name; int windows, mac; char16_t character; int scan, x11; };  // scan: 0x100 and more, an extended one
    static constexpr Key kKeys[] = {{"Up", 0x26, 126, 0xF700, 0x148, 111}, {"Down", 0x28, 125, 0xF701, 0x150, 116}, {"Left", 0x25, 123, 0xF702, 0x14B, 113}, {"Right", 0x27, 124, 0xF703, 0x14D, 114},
                                    {"PageDown", 0x22, 121, 0xF72D, 0x151, 117}, {"F1", 0x70, 122, 0xF704, 0x3B, 67}, {"Enter", 0x0D, 36, 13, 0x1C, 36}, {"Escape", 0x1B, 53, 27, 0x01, 9}, {"Tab", 0x09, 48, 9, 0x0F, 23}, {"Space", 0x20, 49, 32, 0x39, 65},
                                    {"A", 0x41, 0, u'a', 0x1E, 38}, {"PrintScreen", 0x2C, 105, 0xF72E, 0x137, 107}};
    CefKeyEvent e;
    e.size = sizeof e;
    for (const Key& k : kKeys)
      if (name == k.name) {
        e.windows_key_code = k.windows, e.character = e.unmodified_character = k.character;
#if defined(OS_WIN)
        e.native_key_code = (k.scan & 0xFF) | (k.scan > 0xFF ? 0xE000 : 0);
#elif defined(OS_LINUX)
        e.native_key_code = k.x11;
#else
        e.native_key_code = k.mac;
#endif
      }
    CefRefPtr<CefBrowserHost> b = browser(h_)->GetHost();
    if (l != "up") e.type = KEYEVENT_RAWKEYDOWN, b->SendKeyEvent(e);
    if (l.empty() && e.character < 0xF700) e.type = KEYEVENT_CHAR, b->SendKeyEvent(e);
    if (l != "down") e.type = KEYEVENT_KEYUP, b->SendKeyEvent(e);
  }

  bool picture(const std::string& file) {
    Drawn p = h_->view()->pixels();
    if (h_->over() && h_->over()->view()->pixels().bgra.size() == p.bgra.size()) {
      const std::vector<unsigned char>& over = h_->over()->view()->pixels().bgra;
      for (size_t i = 0; i < p.bgra.size(); ++i) p.bgra[i] = static_cast<unsigned char>(std::min(255, over[i] + p.bgra[i] * (255 - over[i | 3]) / 255));  // multiplied by its alpha already
    }
    CefRefPtr<CefImage> image = CefImage::CreateImage();
    int w = 0, h = 0;
    if (p.bgra.empty() || !image->AddBitmap(1.0f, p.w, p.h, CEF_COLOR_TYPE_BGRA_8888, CEF_ALPHA_TYPE_OPAQUE, p.bgra.data(), p.bgra.size())) return false;
    CefRefPtr<CefBinaryValue> png = image->GetAsPNG(1.0f, false, w, h);
    std::vector<char> bytes(png ? png->GetSize() : 0);
    if (png) png->GetData(bytes.data(), bytes.size(), 0);
    std::ofstream out(std::filesystem::u8path(file), std::ios::binary);
    return png && out.write(bytes.data(), static_cast<std::streamsize>(bytes.size())).good();
  }

  void evaluate(const std::string& js, std::function<void(const std::string&)> then) {
    CefRefPtr<CefDictionaryValue> p = CefDictionaryValue::Create();
    p->SetString("expression", js), p->SetBool("awaitPromise", true), p->SetBool("returnByValue", true);
    registration_ = browser(h_)->GetHost()->AddDevToolsMessageObserver(this);
    then_[browser(h_)->GetHost()->ExecuteDevToolsMethod(0, "Runtime.evaluate", p)] = std::move(then);  // 0: the next number; the launcher's own pictures take some
  }

  void click(const std::string& id, const std::string& selector) {
    evaluate("(() => { const e = document.querySelector(" + text_of(selector) + "); if (!e) return null; e.scrollIntoView({block: 'nearest'}); const r = e.getBoundingClientRect(); return [Math.round(r.x + r.width / 2), Math.round(r.y + r.height / 2)]; })()",
             [this, id](const std::string& at) {
               CefMouseEvent e;
               if (!browser(h_) || std::sscanf(at.c_str(), "[%d,%d]", &e.x, &e.y) != 2) return Host::say("test " + id + " threw nothing to click");
               CefRefPtr<CefBrowserHost> b = browser(h_)->GetHost();
               b->SendMouseMoveEvent(e, false), b->SendMouseClickEvent(e, MBT_LEFT, false, 1), b->SendMouseClickEvent(e, MBT_LEFT, true, 1);
               CefPostDelayedTask(TID_UI, base::BindOnce([](std::string id) { Host::say("test " + id + " true"); }, id), 60);
             });
  }

  Host* const h_;
  bool ready_ = false, over_ready_ = false, at_over_ = false;
  std::string waits_, waits_over_;
  CefRefPtr<CefDragData> drag_;
  std::map<int, std::function<void(const std::string&)>> then_;
  CefRefPtr<CefRegistration> registration_;
  IMPLEMENT_REFCOUNTING(Tool);
};

namespace {
class Held : public TestTool {  // CEF counts the tool's holders; the host has it by pointer
 public:
  explicit Held(Host* h) : t_(new Tool(h)) {}
  void line(std::string_view l) override { t_->line(l); }
  void ready(bool over) override { t_->ready(over); }

 private:
  CefRefPtr<Tool> t_;
};
}  // namespace

void Tool::lose(Host* h) { ++h->lose_; }
void Tool::patience(Host* h, int up, int nothing) { h->up_ms_ = up, h->nothing_ms_ = nothing; }
void Tool::slow(Host* h, int ms) { h->pages_->slow_ms = ms; }
void Tool::size(Host* h, int w, int height) { h->size_[0] = w, h->size_[1] = height; }
CefRefPtr<CefBrowser> Tool::browser(Host* h) {
  if (at_over_) return h->over() ? h->over()->view()->browser() : nullptr;
  return h->view_ ? h->view_->browser() : nullptr;
}

std::unique_ptr<TestTool> make_test_tool(Host* host) { return std::make_unique<Held>(host); }

}  // namespace rekit::window
