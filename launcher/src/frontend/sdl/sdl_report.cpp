#include "frontend/sdl/sdl_report.h"

#include <cctype>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>

#include "frontend/sdl/family.h"

namespace sdlfe::report {
namespace fs = std::filesystem;

bool operator==(const Date& a, const Date& b) { return a.y == b.y && a.m == b.m && a.d == b.d; }

bool parse_date(const std::string& s, Date* out) {
  int y = 0, m = 0, d = 0;
  char tail = 0;
  if (s.size() != 10 || std::sscanf(s.c_str(), "%4d-%2d-%2d%c", &y, &m, &d, &tail) != 3 || m < 1 || m > 12 || d < 1 || d > 31) return false;
  *out = {y, m, d};
  return true;
}

std::string date_text(const Date& d) {
  char b[16];
  std::snprintf(b, sizeof b, "%04d-%02d-%02d", d.y, d.m, d.d);
  return b;
}

Date utc_today() {
  if (const char* s = sdlfe::family::env("REPORT_TODAY"); s && *s)
    if (Date d; parse_date(s, &d)) return d;
  const std::time_t now = std::time(nullptr);
  std::tm t{};
#if defined(_WIN32)
  gmtime_s(&t, &now);
#else
  gmtime_r(&now, &t);
#endif
  return {t.tm_year + 1900, t.tm_mon + 1, t.tm_mday};
}

namespace {
long days_from_civil(int y, int m, int d) {  // days since 1970-01-01 (proleptic Gregorian)
  y -= m <= 2;
  const long era = (y >= 0 ? y : y - 399) / 400;
  const long yoe = y - era * 400;
  const long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}
int weekday(long days) { return static_cast<int>(((days % 7) + 7 + 3) % 7) + 1; }  // 1970-01-01 a Thursday; Monday 1
}  // namespace

void iso_week(const Date& d, int* year, int* week) {
  const long n = days_from_civil(d.y, d.m, d.d);
  const long thursday = n + 4 - weekday(n);  // the week's Thursday decides its year
  long y = d.y + 1;
  while (days_from_civil(static_cast<int>(y), 1, 1) > thursday) --y;
  *year = static_cast<int>(y);
  *week = static_cast<int>((thursday - days_from_civil(static_cast<int>(y), 1, 1)) / 7 + 1);
}

std::string flags(const std::string& last, const Date& today) {
  Date l;
  if (!parse_date(last, &l)) return "111";
  int ly, lw, ty, tw;
  iso_week(l, &ly, &lw), iso_week(today, &ty, &tw);
  const bool d = !(l == today), w = ly != ty || lw != tw, m = l.y != today.y || l.m != today.m;
  return std::string(d ? "1" : "0") + (w ? "1" : "0") + (m ? "1" : "0");
}

bool value_ok(const std::string& v) {
  if (v.empty() || v.size() > 40) return false;
  for (unsigned char c : v)
    if (!std::isalnum(c) && c != '.' && c != '_' && c != '-') return false;
  return true;
}

const char* os_name() {
#if defined(_WIN32)
  return "windows";
#elif defined(__APPLE__)
  return "mac";
#else
  return "linux";
#endif
}

namespace {
std::string head(const std::string& base, const std::string& family, const char* e, const std::string& launcher, const std::string& f) {
  return base + "?r=2&f=" + family + "&e=" + e + "&launcher=" + launcher + "&os=" + os_name() + "&d=" + f.substr(0, 1) + "&w=" + f.substr(1, 1) + "&m=" + f.substr(2, 1);
}
}  // namespace

std::string start_url(const std::string& base, const std::string& family, const std::string& launcher, const std::string& f, const std::vector<Game>& games, bool own) {
  if (!value_ok(family) || !value_ok(launcher) || f.size() != 3) return "";
  std::string g;
  for (const Game& x : games) {
    if (!value_ok(x.key) || !value_ok(x.version)) continue;  // left out (docs/launcher.md, The report)
    const std::string item = x.key + "." + x.version + ".000";
    if (g.size() + (g.empty() ? 0 : 1) + item.size() > kMaxGamesList) break;
    g += (g.empty() ? "" : ",") + item;
  }
  return head(base, family, "start", launcher, f) + (g.empty() ? "" : "&g=" + g) + (own ? "&own=1" : "");
}

std::string play_url(const std::string& base, const std::string& family, const std::string& launcher, const std::string& f, const Game& game, bool own) {
  if (!value_ok(family) || !value_ok(launcher) || f.size() != 3 || !value_ok(game.key) || !value_ok(game.version)) return "";
  return head(base, family, "play", launcher, f) + "&g=" + game.key + "." + game.version + ".000" + (own ? "&own=1" : "");
}

namespace {
std::map<std::string, std::string> read_state(const std::string& dir) {
  std::map<std::string, std::string> m;
  std::ifstream f(fs::u8path(dir) / kStateFile, std::ios::binary);
  for (std::string line; std::getline(f, line);) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const size_t eq = line.find('=');
    if (eq != std::string::npos && line[0] != '#') m[line.substr(0, eq)] = line.substr(eq + 1);
  }
  return m;
}
}  // namespace

std::string last_sent(const std::string& dir, const std::string& subject) {
  if (dir.empty()) return "";
  const auto m = read_state(dir);
  const auto it = m.find(subject);
  return it == m.end() ? "" : it->second;
}

namespace {
// The dates in `dir`, `subject`'s set to `date` ("": as they are), written beside the file and moved over it.
bool write_state(const std::string& dir, const std::string& subject, const std::string& date) {
  static std::mutex mu;  // a start's and a play's report may answer at once
  std::lock_guard<std::mutex> lock(mu);
  auto m = read_state(dir);
  if (!date.empty()) m[subject] = date;
  const fs::path p = fs::u8path(dir) / kStateFile, part = fs::u8path(dir) / (std::string(kStateFile) + ".part");
  std::error_code ec;
  bool wrote = false;
  {
    std::ofstream f(part, std::ios::binary | std::ios::trunc);
    f << "# The last UTC date each report was sent on (docs/launcher.md, The report): no ID, nothing else\n";
    for (const auto& [k, v] : m) f << k << "=" << v << "\n";
    f.close();
    wrote = static_cast<bool>(f);
  }
  if (wrote) fs::rename(part, p, ec);
  if (wrote && !ec) return true;
  fs::remove(part, ec);
  return false;
}
}  // namespace

void mark_sent(const std::string& dir, const std::string& subject, const Date& d) {
  if (!dir.empty()) write_state(dir, subject, date_text(d));
}

std::string flags_for(const std::string& dir, const std::string& subject, const Date& today) {
  if (dir.empty() || !write_state(dir, subject, "")) return "000";
  return flags(last_sent(dir, subject), today);
}

}  // namespace sdlfe::report
