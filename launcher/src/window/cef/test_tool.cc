#include "window/cef/test_tool.h"

#include <functional>
#include <map>

#include "include/base/cef_callback.h"
#include "include/cef_devtools_message_observer.h"
#include "include/cef_parser.h"
#include "include/cef_task.h"
#include "include/wrapper/cef_closure_task.h"
#include "window/cef/view.h"

namespace rekit::window {

// "eval ID JS" -> "ID <JSON>" (or "ID threw ..."), "click ID SELECTOR" -> "ID true", "lose": the next piece of the state
// isn't told, "ready ID" -> "ID true" once the page has drawn. Through DevTools' own protocol in the process: no port.
class Tool : public TestTool, public CefDevToolsMessageObserver {
 public:
  explicit Tool(Host* h) : h_(h) {}

  void line(std::string_view l) override {
    const std::string_view what = word(&l);
    if (what == "lose") return static_cast<void>(lose(h_));
    const std::string id(word(&l));
    if (what == "ready") return ready_ ? Host::say("test " + id + " true") : static_cast<void>(waits_ = id);
    if (!browser(h_)) return Host::say("test " + id + " threw no page");
    if (what == "eval") evaluate(std::string(l), [id](const std::string& answer) { Host::say("test " + id + " " + answer); });
    if (what == "click") click(id, std::string(l));
  }
  void ready() override {
    ready_ = true;
    if (!waits_.empty()) Host::say("test " + std::exchange(waits_, {}) + " true");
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
  static CefRefPtr<CefBrowser> browser(Host* h);

  void evaluate(const std::string& js, std::function<void(const std::string&)> then) {
    CefRefPtr<CefDictionaryValue> p = CefDictionaryValue::Create();
    p->SetString("expression", js), p->SetBool("awaitPromise", true), p->SetBool("returnByValue", true);
    registration_ = browser(h_)->GetHost()->AddDevToolsMessageObserver(this);
    then_[++id_] = std::move(then);
    browser(h_)->GetHost()->ExecuteDevToolsMethod(id_, "Runtime.evaluate", p);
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
  int id_ = 0;
  bool ready_ = false;
  std::string waits_;
  std::map<int, std::function<void(const std::string&)>> then_;
  CefRefPtr<CefRegistration> registration_;
  IMPLEMENT_REFCOUNTING(Tool);
};

namespace {
class Held : public TestTool {  // CEF counts the tool's holders; the host has it by pointer
 public:
  explicit Held(Host* h) : t_(new Tool(h)) {}
  void line(std::string_view l) override { t_->line(l); }
  void ready() override { t_->ready(); }

 private:
  CefRefPtr<Tool> t_;
};
}  // namespace

void Tool::lose(Host* h) { ++h->lose_; }
CefRefPtr<CefBrowser> Tool::browser(Host* h) { return h->view_ ? h->view_->browser() : nullptr; }

std::unique_ptr<TestTool> make_test_tool(Host* host) { return std::make_unique<Held>(host); }

}  // namespace rekit::window
