// The launcher's report (BT-100, docs/launcher.md, The report): who uses the launcher and each game, each UTC day, ISO
// week and calendar month, with no ID. The launcher keeps only the last UTC date it sent each subject's report on.
#pragma once
#include <string>
#include <vector>

namespace sdlfe::report {

struct Date {
  int y = 0, m = 0, d = 0;
};
bool operator==(const Date& a, const Date& b);

Date utc_today();  // MW3_REPORT_TODAY=YYYY-MM-DD (checks) stands in for the clock
bool parse_date(const std::string& s, Date* out);
std::string date_text(const Date& d);
void iso_week(const Date& d, int* year, int* week);
// "dwm": 1 where `today` is the first of its UTC day, ISO week, calendar month since `last` (empty: never, "111").
std::string flags(const std::string& last, const Date& today);
bool value_ok(const std::string& v);  // [A-Za-z0-9._-]{1,40}
const char* os_name();                // mac, windows, linux

struct Game {
  std::string key, version;
};
constexpr size_t kMaxGamesList = 1500;
// The site's r=2 URLs, the fields in its order: r=1's with `family` (family.h's report_name) named; "" when it or the
// launcher's version fails the value rule (or, for a play report, the game's key or version does).
std::string start_url(const std::string& base, const std::string& family, const std::string& launcher, const std::string& flags, const std::vector<Game>& games, bool own);
std::string play_url(const std::string& base, const std::string& family, const std::string& launcher, const std::string& flags, const Game& game, bool own);

constexpr const char* kStateFile = "launcher-report.txt";  // in the data folder: "launcher=<date>", "game.<key>=<date>"
std::string last_sent(const std::string& dir, const std::string& subject);
void mark_sent(const std::string& dir, const std::string& subject, const Date& d);
// `flags` of the subject's last date in `dir`; "000" when no new date can be kept there (a read-only folder, a full
// disk): the start or play still counts, never as the day's first again and again (BT-176).
std::string flags_for(const std::string& dir, const std::string& subject, const Date& today);

}  // namespace sdlfe::report
