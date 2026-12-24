#include "pages/package.h"

#include <cctype>
#include <cstdlib>
#include <vector>

#include "json.h"
#include "rekit/zip.h"

namespace rekit::pages {
namespace {

bool ends(const std::string& s, const std::string& with) { return s.size() > with.size() && s.compare(s.size() - with.size(), with.size(), with) == 0; }

// Letters, digits, '-', '_', '.' and '/'; no empty part, none beginning with a dot.
bool good_name(const std::string& n) {
  if (n.empty() || n.size() > kLongestName || n.back() == '/') return false;
  for (size_t i = 0; i < n.size(); ++i) {
    const char c = n[i];
    if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_' && c != '.' && c != '/') return false;
    if ((i == 0 || n[i - 1] == '/') && (c == '/' || c == '.')) return false;
  }
  return true;
}

// Digits and dots: "3.0.0".
bool good_version(const std::string& v) {
  return !v.empty() && v.size() <= 24 && v.front() != '.' && v.back() != '.' && v.find("..") == std::string::npos && v.find_first_not_of("0123456789.") == std::string::npos;
}

}  // namespace

const char* mime_type(const std::string& file) {
  static constexpr const char* kTypes[][2] = {
      {".html", "text/html"}, {".js", "text/javascript"}, {".css", "text/css"}, {".json", "application/json"}, {".png", "image/png"},
      {".jpg", "image/jpeg"}, {".webp", "image/webp"},    {".svg", "image/svg+xml"}, {".ttf", "font/ttf"},     {".otf", "font/otf"},
      {".woff2", "font/woff2"}, {".ogg", "audio/ogg"},    {".wav", "audio/wav"}};
  for (const auto& t : kTypes)
    if (ends(file, t[0])) return t[1];
  return nullptr;
}

bool read_about(const std::string& page_json, About* out, std::string* why) {
  using detail::Json;
  Json v;
  detail::Reader r(page_json);
  if (!r.value(&v) || !r.end() || v.type != Json::kObject) return *why = "page.json can't be read", false;
  About a;
  const auto whole = [&](const char* key, int* to) {
    const Json* n = v.at(key);
    if (!n) return true;
    if (n->type != Json::kNumber || n->s.empty() || n->s.size() > 9 || n->s.find_first_not_of("0123456789") != std::string::npos)
      return *why = std::string("page.json: ") + key + " is not a whole number", false;
    return *to = std::atoi(n->s.c_str()), true;
  };
  const auto text = [&](const char* key, std::string* to) {
    const Json* s = v.at(key);
    if (!s) return true;
    if (s->type != Json::kString) return *why = std::string("page.json: ") + key + " is not a text", false;
    return *to = s->s, true;
  };
  if (!whole("interface", &a.interface_no) || !whole("number", &a.number) || !text("start", &a.start) || !text("questions", &a.questions) ||
      !text("pages", &a.name) || !text("launcher", &a.launcher)) return false;
  if (a.start.empty()) a.start = "index.html";
  if (a.interface_no < 1) return *why = "page.json names no interface", false;
  if (!a.launcher.empty() && !good_version(a.launcher)) return *why = "page.json: launcher is not a version (\"3.0.0\")", false;
  return *out = std::move(a), true;
}

bool read_package(std::string zip, Package* out, std::string* why) {
  if (zip.size() > kMostZip) return *why = "more than " + std::to_string(kMostZip >> 20) + " MB", false;
  Zip z;
  if (!z.open_bytes(std::move(zip), {kMostFiles, kMostUnpacked}, why)) return false;
  for (const Zip::Entry& e : z.entries) {
    if (!good_name(e.name)) return *why = "a file's name that may not be in it: " + e.name.substr(0, kLongestName), false;
    if (!mime_type(e.name) && !ends(e.name, ".txt")) return *why = "a type that may not be in it: " + e.name, false;
  }
  Package p;
  for (const Zip::Entry& e : z.entries) {
    std::vector<uint8_t> bytes;
    if (!z.read(e, &bytes, why)) return false;
    p.files.emplace(e.name, std::string(bytes.begin(), bytes.end()));
  }
  const auto about = p.files.find("page.json");
  if (about == p.files.end()) return *why = "it has no page.json", false;
  if (!read_about(about->second, &p.about, why)) return false;
  if (p.about.name.empty() || p.about.number < 1 || p.about.launcher.empty()) return *why = "page.json doesn't say whose pages these are, their number or the oldest launcher", false;
  for (const auto& [file, type] : {std::pair<const std::string&, const char*>{p.about.start, ".html"}, {p.about.questions, ".css"}})
    if (!file.empty() && (!ends(file, type) || !p.files.count(file))) return *why = "page.json names " + file.substr(0, kLongestName) + ", which isn't there or isn't a " + type, false;
  return *out = std::move(p), true;
}

}  // namespace rekit::pages
