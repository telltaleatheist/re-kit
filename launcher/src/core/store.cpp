#include "core/store.h"

#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace sdlfe::core {
namespace fs = std::filesystem;

namespace {
// JSON's own numbers alone: the reader takes any of their characters ("1-2"), and a page would not.
bool number(const std::string& s) {
  size_t i = 0;
  const auto digits = [&] {
    const size_t from = i;
    while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) ++i;
    return i > from;
  };
  if (i < s.size() && s[i] == '-') ++i;
  if (i < s.size() && s[i] == '0') ++i;
  else if (!digits()) return false;
  if (i < s.size() && s[i] == '.' && (++i, !digits())) return false;
  if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
    if (++i < s.size() && (s[i] == '+' || s[i] == '-')) ++i;
    if (!digits()) return false;
  }
  return i == s.size();
}
bool numbers(const Json& v) {
  if (v.type == Json::kNumber) return number(v.s);
  for (const Json& x : v.items)
    if (!numbers(x)) return false;
  for (const auto& [name, x] : v.fields)
    if (!numbers(x)) return false;
  return true;
}
bool parse(const std::string& text, Json* out) {
  upgrades::update::detail::Reader r(text);
  return r.value(out) && r.end() && numbers(*out);
}
}  // namespace

void Store::read(const std::string& dir) {
  if (read_ || dir.empty()) return;
  read_ = true;
  std::error_code ec;
  const fs::path file = fs::path(dir) / kFile;
  if (fs::symlink_status(file, ec).type() == fs::file_type::not_found) return;
  std::ifstream f(file, std::ios::binary);
  std::string text(kLongest + 1, '\0');
  f.read(text.data(), static_cast<std::streamsize>(text.size()));
  text.resize(static_cast<size_t>(f.gcount()));
  Json got;
  broken_ = text.size() > kLongest || !parse(text, &got) || got.type != Json::kObject;
  if (!broken_) values_ = std::move(got);
}

std::string Store::all(const std::string& dir) {
  read(dir);
  return values_.fields.empty() ? "{}" : text_of(values_);
}

Store::Result Store::set(const std::string& dir, const std::string& name, const std::string& value) {
  read_ = false, read(dir);  // again: another launcher may have written since
  Json v, next = values_;
  if (!parse(value, &v)) return Result::kNotJson;
  next.type = Json::kObject;
  size_t at = 0;
  while (at < next.fields.size() && next.fields[at].first != name) ++at;
  const bool there = at < next.fields.size();
  if (v.type == Json::kNull) {
    if (!there) return Result::kDone;
    next.fields.erase(next.fields.begin() + static_cast<std::ptrdiff_t>(at));
  } else if (there) {
    next.fields[at].second = std::move(v);
  } else {
    next.fields.emplace_back(name, std::move(v));
  }
  const std::string text = text_of(next);
  if (text.size() > kLongest) return Result::kFull;
  if (Json again; !parse(text, &again)) return Result::kNotJson;  // nested so deep that the next start could not read it
  if (dir.empty()) return Result::kNotSaved;
  std::error_code ec;
  const fs::path file = fs::path(dir) / kFile, part = file.string() + ".part";
  if (broken_) {
    fs::rename(file, file.string() + ".bad", ec);
    if (ec && fs::symlink_status(file, ec).type() != fs::file_type::not_found) return Result::kNotSaved;
    broken_ = false;
  }
  fs::create_directories(dir, ec);
  bool wrote = false;
  {
    std::ofstream f(part, std::ios::binary | std::ios::trunc);
    wrote = static_cast<bool>(f << text) && static_cast<bool>(f.flush());
  }
  ec.clear();
  if (wrote) fs::rename(part, file, ec);
  if (!wrote || ec) return fs::remove(part, ec), Result::kNotSaved;
  values_ = std::move(next);
  return Result::kDone;
}

}  // namespace sdlfe::core
