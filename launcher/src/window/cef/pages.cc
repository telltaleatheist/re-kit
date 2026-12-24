#include "window/cef/pages.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "include/cef_parser.h"
#include "include/cef_stream.h"
#include "include/wrapper/cef_stream_resource_handler.h"
#include "window/cef/host.h"
#include "window_base.h"  // written by the build: base/ as text

namespace fs = std::filesystem;

namespace rekit::window {
namespace {
// Everything from the launcher's own folder and pictures, no connection of any kind, no code but the folder's files,
// and nothing made into markup from a text.
constexpr char kRules[] =
    "default-src 'none'; script-src 'self'; style-src 'self'; img-src 'self' launcher://art; font-src 'self'; media-src 'self'; connect-src 'none'; "
    "frame-src 'none'; worker-src 'none'; object-src 'none'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'; "
    "require-trusted-types-for 'script'; trusted-types 'none'";

// The same for the box over the page: the base's own script and style, and the launcher's stylesheet, fonts and pictures.
constexpr char kAskRules[] =
    "default-src 'none'; script-src launcher://ask/ask.js; style-src launcher://ask/ask.css launcher://ask/launcher/; img-src launcher://ask/launcher/; "
    "font-src launcher://ask/launcher/; base-uri 'none'; form-action 'none'; frame-ancestors 'none'; require-trusted-types-for 'script'; trusted-types 'none'";
constexpr char kLauncherStyle[] = "/launcher/";

// What a page may not use at all. Chromium's own reading of controllers is off: the launcher reads them.
constexpr char kNotAllowed[] =
    "gamepad=(), camera=(), microphone=(), geolocation=(), usb=(), hid=(), serial=(), bluetooth=(), midi=(), "
    "display-capture=(), clipboard-read=(), local-fonts=(), payment=(), publickey-credentials-get=()";

constexpr char kStart[] = "/.launcher/start.js";

const char* mime_type(const std::string& ext) {
  static constexpr const char* kTypes[][2] = {{".html", "text/html"}, {".js", "text/javascript"}, {".css", "text/css"}, {".json", "application/json"}, {".png", "image/png"}, {".jpg", "image/jpeg"},
                                              {".webp", "image/webp"}, {".svg", "image/svg+xml"}, {".ttf", "font/ttf"}, {".otf", "font/otf"}, {".woff2", "font/woff2"}, {".ogg", "audio/ogg"}, {".wav", "audio/wav"}};
  for (const auto& t : kTypes)
    if (ext == t[0]) return t[1];
  return nullptr;
}

// The first thing in a page: the state is there before its own scripts run.
void put_start(std::string* html) {
  size_t at = 0;
  for (size_t i = html->find('<'); i != std::string::npos && html->compare(i, 4, "<!--") == 0; i = html->find('<', at)) {  // comments before the doctype
    const size_t end = html->find("-->", i);
    if (end == std::string::npos) break;
    at = end + 3;
  }
  const size_t i = html->find('<', at);
  if (i != std::string::npos && html->compare(i, 2, "<!") == 0) at = std::min(html->find('>', i), html->size() - 1) + 1;
  html->insert(at, std::string("<script src=\"") + kStart + "\"></script>");
}

class Factory : public CefSchemeHandlerFactory {
 public:
  explicit Factory(Pages* pages) : pages_(pages) {}

  CefRefPtr<CefResourceHandler> Create(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame>, const CefString&, CefRefPtr<CefRequest> request) override {
    CefURLParts parts;
    const std::string url = request->GetURL();
    std::string text, type;
    const char* rules = kRules;
    if (request->GetMethod() == "GET" && CefParseURL(url, parts)) {
      const std::string path = CefURIDecode(CefString(&parts.path), true, static_cast<cef_uri_unescape_rule_t>(UU_SPACES | UU_PATH_SEPARATORS | UU_URL_SPECIAL_CHARS_EXCEPT_PATH_SEPARATORS));
      const bool art = url.rfind(kArt, 0) == 0, ask = url.rfind(kAsk, 0) == 0;
      if (ask) {
        rules = kAskRules;
        if (path == "/ask.html") text = kAskPage, type = "text/html";
        if (path == "/ask.css") text = kAskStyle, type = "text/css";
        if (path == "/ask.js") text = pages_->ask_script(), type = "text/javascript";
        if (path.rfind(kLauncherStyle, 0) == 0) {
          const std::string name = path.substr(sizeof kLauncherStyle - 1);
          const fs::path file = inside(name);
          const char* t = mime_type(file.extension().string());
          const std::string kind = t ? t : "";
          if ((name == pages_->questions() ? kind == "text/css" : kind.rfind("font/", 0) == 0 || kind.rfind("image/", 0) == 0) && read(file, &text)) type = kind;
          if (name == pages_->questions())
            for (const auto by = std::chrono::steady_clock::now() + std::chrono::milliseconds(pages_->slow_ms); std::chrono::steady_clock::now() < by;) {}
        }
      } else if (!art && path == kStart) text = pages_->start_script(), type = "text/javascript";
      else {
        const fs::path file = art ? fs::u8path(pages_->file_of(path.substr(std::min<size_t>(1, path.size())))) : inside(path);
        const char* t = mime_type(file.extension().string());
        if (t && read(file, &text)) type = t;
        if (type == "text/html") put_start(&text);
      }
    }
    CefResponse::HeaderMap headers;
    headers.emplace("X-Content-Type-Options", "nosniff");
    headers.emplace("Cache-Control", "no-store");  // the files are here already: no second copy
    headers.emplace("Permissions-Policy", kNotAllowed);
    headers.emplace("Content-Security-Policy", rules);
    if (!type.empty()) return new CefStreamResourceHandler(200, "OK", type, headers, stream(text));
    Host::page_error("the page asked for a file that isn't there: " + url);
    return new CefStreamResourceHandler(404, "Not Found", "text/plain", headers, stream("Not found"));
  }

 private:
  // It takes a copy. An empty file is served as an empty line: CEF makes no reader for nothing, then reads from it.
  static CefRefPtr<CefStreamReader> stream(const std::string& s) { return s.empty() ? stream("\n") : CefStreamReader::CreateForData(const_cast<char*>(s.data()), s.size()); }

  static bool read(const fs::path& file, std::string* text) {
    std::ifstream in(file, std::ios::binary);
    return in && (text->assign(std::istreambuf_iterator<char>(in), {}), !in.bad());
  }

  fs::path inside(const std::string& path) const {
    std::error_code ec;  // the real path, links followed, must be inside the folder
    const fs::path root = fs::canonical(fs::u8path(pages_->folder()), ec);
    if (ec) return {};
    const fs::path real = fs::canonical(root / fs::u8path(path).relative_path(), ec);
    if (ec || !fs::is_regular_file(real, ec)) return {};
    const auto [r, f] = std::mismatch(root.begin(), root.end(), real.begin(), real.end());
    return r == root.end() ? real : fs::path();
  }

  Pages* const pages_;  // as long as Chromium runs
  IMPLEMENT_REFCOUNTING(Factory);
};
}  // namespace

void register_scheme(CefRawPtr<CefSchemeRegistrar> registrar) {
  registrar->AddCustomScheme(kScheme, CEF_SCHEME_OPTION_STANDARD | CEF_SCHEME_OPTION_SECURE | CEF_SCHEME_OPTION_CORS_ENABLED);
}

void Pages::serve() {
  CefRegisterSchemeHandlerFactory(kScheme, "ui", new Factory(this));
  CefRegisterSchemeHandlerFactory(kScheme, "art", new Factory(this));
  CefRegisterSchemeHandlerFactory(kScheme, "ask", new Factory(this));
}

void Pages::picture(const std::string& name, const std::string& file) {
  std::lock_guard<std::mutex> l(m_);
  pictures_[name] = file;
}

std::string Pages::file_of(const std::string& name) {
  std::lock_guard<std::mutex> l(m_);
  const auto i = pictures_.find(name);
  return i == pictures_.end() ? std::string() : i->second;
}

void Pages::state(const std::string& part, const std::string& json) {
  std::lock_guard<std::mutex> l(m_);
  parts_[part] = json;
}

void Pages::told(int n) {
  std::lock_guard<std::mutex> l(m_);
  n_ = n;
}

void Pages::question(const std::string& json) {
  std::lock_guard<std::mutex> l(m_);
  question_ = json;
}

std::string Pages::ask_script() {
  std::lock_guard<std::mutex> l(m_);
  return "(" + std::string(kAskScript) + ")(JSON.parse(" + text_of(question_) + "), " + text_of(questions_) + ");\n";
}

std::string Pages::whole() {
  std::string out = "{";
  for (const auto& [part, json] : parts_) out += (out.size() > 1 ? "," : "") + text_of(part) + ":" + json;
  return out + "}";
}

std::string Pages::some(const std::set<std::string>& parts) {
  std::lock_guard<std::mutex> l(m_);
  std::string out = "{";
  for (const std::string& p : parts) out += (out.size() > 1 ? "," : "") + text_of(p) + ":" + parts_[p];
  return out + "}";
}

std::string Pages::all() {
  std::lock_guard<std::mutex> l(m_);
  return "{\"n\":" + std::to_string(n_) + ",\"all\":" + whole() + "}";
}

std::string Pages::start_script() {
  std::lock_guard<std::mutex> l(m_);
  return "(" + std::string(kPageScript) + ")(" + std::to_string(n_) + ", " + text_of(whole()) + ");\n";
}

}  // namespace rekit::window
