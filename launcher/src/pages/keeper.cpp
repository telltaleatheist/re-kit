#include "pages/keeper.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <utility>

#include "core/json_text.h"
#include "rekit/files.h"
#include "rekit/hash.h"
#include "rekit/sign.h"
#include "upgrades/update/update.h"

namespace rekit::pages {
namespace fs = std::filesystem;
namespace {
using sdlfe::core::Json;
using upgrades::update::compare_versions;

constexpr size_t kLongestWhy = 300, kMostPassed = 8;
constexpr char kNote[] = "note";
constexpr char kOwnOnly[] = "this start shows the launcher's own pages";

std::optional<std::string> read_file(const fs::path& at, size_t most) {
  std::ifstream f(at, std::ios::binary);
  if (!f) return {};
  std::string text(most + 1, '\0');
  f.read(text.data(), static_cast<std::streamsize>(text.size()));
  text.resize(static_cast<size_t>(f.gcount()));
  if (f.bad() || text.size() > most) return {};
  return text;
}
// Whole or not at all.
bool write_file(const fs::path& at, const std::string& bytes) {
  std::error_code ec;
  fs::path part = at;
  part += ".part";
  bool wrote = false;
  {
    std::ofstream f(part, std::ios::binary | std::ios::trunc);
    wrote = f.write(bytes.data(), static_cast<std::streamsize>(bytes.size())) && f.flush();
  }
  if (wrote) fs::rename(part, at, ec);
  if (wrote && !ec) return true;
  return fs::remove(part, ec), false;
}
// One line of at most kLongestWhy, no letter cut in two.
std::string one_line(std::string s) {
  if (s.size() > kLongestWhy) {
    s.resize(kLongestWhy);
    while (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xc0) == 0x80) s.pop_back();
    if (!s.empty() && static_cast<unsigned char>(s.back()) >= 0xc0) s.pop_back();
  }
  for (char& c : s)
    if (static_cast<unsigned char>(c) < 0x20) c = ' ';
  return s;
}
// "3.0.0", "v3.0.0"; not "3.0.0-dev-g1a2b3c4", nor nothing.
bool released(const std::string& v) {
  const std::string plain = upgrades::update::plain_version(v);
  return !plain.empty() && plain.find_first_not_of("0123456789.") == std::string::npos;
}
// Of two packages, whether `a` is the worse: by the oldest launcher they name, then by their number.
bool worse(const std::string& launcher_a, int a, const std::string& launcher_b, int b) {
  const int by = compare_versions(launcher_a, launcher_b);
  return by != 0 ? by < 0 : a < b;
}
}  // namespace

bool Keeper::Kept::operator<(const Kept& o) const { return worse(launcher, number, o.launcher, o.number); }

Keeper::Keeper(Setup setup) : s_(std::move(setup)), development_(!released(s_.launcher)) {
  s_.dir = folder(s_.dir);
  std::string why;
  const auto text = read_file(fs::path(s_.own) / "page.json", 64u << 10);
  if (text) read_about(*text, &own_, &why);
  if (own_.launcher.empty() && !development_) own_.launcher = s_.launcher;  // they came with it
}

Keeper::~Keeper() { note_done(); }

std::string Keeper::file(int number) const { return (fs::path(s_.dir) / (s_.name + "-pages-" + std::to_string(number) + ".zip")).string(); }

bool Keeper::usable(int number, const std::string& launcher) const {
  if (number < 1 || launcher.empty() || (!development_ && compare_versions(launcher, s_.launcher) > 0) || !worse(own_.launcher, own_.number, launcher, number)) return false;
  return std::none_of(passed_.begin(), passed_.end(), [&](const Passed& p) { return p.number == number; });
}

// Once, at the first call: pages.json, a note left by a launcher that ended, the zips.
void Keeper::load() {
  if (std::exchange(loaded_, true)) return;
  read_state();
  if (s_.own_only) return void(kept_ = read_kept());
  if (hold_trying()) {
    std::error_code ec;
    const fs::path at = fs::path(s_.dir) / "trying" / kNote;
    if (const auto left = read_file(at, 200)) {
      Set s;
      char launcher[32] = "";
      if (std::sscanf(left->c_str(), "%9d %31s", &s.number, launcher) == 2 && usable(s.number, s.launcher = launcher)) {
        if (std::find(late_.begin(), late_.end(), s.number) == late_.end()) late_.push_back(s.number);
        else give_up(s, "the launcher ended while it opened them, twice");
        save();
      }
    }
    note_done();
  }
  kept_ = read_kept();
  tidy();
}

void Keeper::read_state() {
  const auto text = read_file(fs::path(s_.dir) / "pages.json", 64u << 10);
  if (!text) return;
  Json v;
  upgrades::update::detail::Reader r(*text);
  if (!r.value(&v) || !r.end() || v.type != Json::kObject) return;  // damaged: all count as untried
  const auto number = [](const Json* n) { return n && n->type == Json::kNumber && n->s.size() <= 9 ? std::atoi(n->s.c_str()) : 0; };
  const auto words = [](const Json* s) { return s && s->type == Json::kString ? s->s : std::string(); };
  good_ = number(v.at("good")), before_ = number(v.at("before"));
  if (words(v.at("launcher")) != s_.launcher) return;  // given up on by another launcher: this one tries them itself
  if (const Json* l = v.at("late"))
    for (const Json& n : l->items) late_.push_back(number(&n));
  if (const Json* l = v.at("passed"))
    for (const Json& p : l->items)
      if (const int n = number(p.at("number")); n > 0 && passed_.size() < kMostPassed) passed_.push_back({n, words(p.at("launcher")), one_line(words(p.at("why")))});
}

bool Keeper::save() {
  std::error_code ec;
  fs::create_directories(s_.dir, ec);
  std::string late, passed;
  for (const int n : late_) late += (late.empty() ? "" : ", ") + std::to_string(n);
  for (const Passed& p : passed_)
    passed += (passed.empty() ? "" : ", ") + ("{\"number\": " + std::to_string(p.number) + ", \"launcher\": " + sdlfe::core::json_quote(p.launcher) + ", \"why\": " + sdlfe::core::json_quote(p.why) + "}");
  return write_file(fs::path(s_.dir) / "pages.json", "{\"launcher\": " + sdlfe::core::json_quote(s_.launcher) + ", \"good\": " + std::to_string(good_) + ", \"before\": " + std::to_string(before_) +
                                                         ", \"late\": [" + late + "], \"passed\": [" + passed + "]}\n");
}

std::vector<Keeper::Kept> Keeper::read_kept() {
  std::vector<Kept> all;
  std::error_code ec;
  const std::string first = s_.name + "-pages-", last = ".zip";
  for (fs::directory_iterator i(s_.dir, ec), end; !ec && i != end; i.increment(ec)) {
    const std::string name = i->path().filename().string();
    if (name.size() <= first.size() + last.size() || name.compare(0, first.size(), first) != 0) continue;
    const int number = std::atoi(name.c_str() + first.size());
    if (name != first + std::to_string(number) + last) continue;
    const auto zip = read_file(i->path(), kMostZip), sig = read_file(i->path().string() + ".sig", 4096);
    if (!zip || !sig || signed_by(*zip, *sig, s_.keys).empty()) continue;
    Package p;
    std::string why;
    if (!read_package(*zip, &p, &why) || p.about.number != number || p.about.name != s_.name || p.about.interface_no > s_.interface_no || !usable(number, p.about.launcher)) continue;
    Kept k;
    k.number = number, k.launcher = p.about.launcher, k.at = i->path().string();
    k.sha256 = sha256_hex(reinterpret_cast<const uint8_t*>(zip->data()), zip->size());
    all.push_back(std::move(k));
  }
  std::sort(all.rbegin(), all.rend());
  return all;
}

// What stays: the best, the one that came up last, the one before it, and those the window may still open. All else
// goes, a half-written file too.
void Keeper::tidy() {
  const auto opening = [&](int n) { return shown_ == SIZE_MAX && std::any_of(order_.begin(), order_.end(), [&](const Set& s) { return !s.sha256.empty() && s.number == n; }); };
  std::vector<Kept> all;
  for (size_t i = 0; i < kept_.size(); ++i)
    if (i == 0 || kept_[i].number == good_ || kept_[i].number == before_ || opening(kept_[i].number)) all.push_back(kept_[i]);
  kept_ = std::move(all);
  std::error_code ec;
  if (!fs::is_directory(s_.dir, ec)) return;
  bool busy = false;
  const auto lock = held_ ? nullptr : FolderLock::take(s_.dir, &busy);
  if (!lock && !held_) return;  // another launcher is at it
  std::vector<std::string> stay;
  for (const Kept& k : kept_) stay.push_back(k.at), stay.push_back(k.at + ".sig");
  std::vector<fs::path> go;
  for (fs::directory_iterator i(s_.dir, ec), end; !ec && i != end; i.increment(ec)) {
    const std::string at = i->path().string();
    const auto is = [&](const char* e) { return at.size() > std::strlen(e) && at.compare(at.size() - std::strlen(e), std::string::npos, e) == 0; };
    if ((is(".zip") || is(".zip.sig") || is(".part")) && std::find(stay.begin(), stay.end(), at) == stay.end()) go.push_back(i->path());
  }
  for (const fs::path& p : go) fs::remove(p, ec);
}

// Whether this launcher may note what it opens. `busy`: another one is opening some now.
bool Keeper::hold_trying(bool* busy) {
  std::error_code ec;
  bool held = false;
  const fs::path at = fs::path(s_.dir) / "trying";
  if (!trying_ && fs::is_directory(s_.dir, ec)) fs::create_directories(at, ec), trying_ = FolderLock::take(at.string(), &held);
  if (busy) *busy = held;
  return trying_ != nullptr;
}

bool Keeper::note(const Set& s) { return write_file(fs::path(s_.dir) / "trying" / kNote, std::to_string(s.number) + " " + s.launcher + "\n"); }

void Keeper::note_done() {
  std::error_code ec;
  if (!trying_) return;
  fs::remove(fs::path(s_.dir) / "trying" / kNote, ec);
  trying_.reset();
}

void Keeper::give_up(const Set& s, const std::string& why) {
  late_.erase(std::remove(late_.begin(), late_.end(), s.number), late_.end());
  passed_.erase(std::remove_if(passed_.begin(), passed_.end(), [&](const Passed& p) { return p.number == s.number; }), passed_.end());
  passed_.push_back({s.number, s.launcher, one_line(why)});
  if (passed_.size() > kMostPassed) passed_.erase(passed_.begin());
  kept_.erase(std::remove_if(kept_.begin(), kept_.end(), [&](const Kept& k) { return k.number == s.number; }), kept_.end());
}

std::vector<Keeper::Set> Keeper::order() {
  const std::lock_guard l(m_);
  load();
  if (order_.empty()) {
    if (!s_.own_only) order_.assign(kept_.begin(), kept_.end());
    Set own;
    own.number = own_.number, own.launcher = own_.launcher, own.at = s_.own;
    order_.push_back(std::move(own));
  }
  // The same again for a window opened again, less those passed over since.
  bool busy = false;
  const bool noted = order_.size() > 1 && hold_trying(&busy);
  order_.erase(std::remove_if(order_.begin(), order_.end() - 1, [&](const Set& s) { return !usable(s.number, s.launcher) || (!noted && !(busy && s.number == good_)); }), order_.end() - 1);
  if (noted && order_.size() > 1 && !note(order_[0])) order_.erase(order_.begin(), order_.end() - 1);
  if (order_.size() == 1) note_done();
  shown_ = SIZE_MAX;
  return order_;
}

void Keeper::up(size_t n) {
  const std::lock_guard l(m_);
  if (n >= order_.size()) return;
  note_done();
  shown_ = n;
  if (s_.own_only) return;
  const Set& s = order_[n];
  const auto had = passed_.size() + late_.size();
  passed_.erase(std::remove_if(passed_.begin(), passed_.end(), [&](const Passed& p) { return worse(p.launcher, p.number, s.launcher, s.number); }), passed_.end());
  late_.erase(std::remove(late_.begin(), late_.end(), s.number), late_.end());
  const bool came = !s.sha256.empty() && good_ != s.number;
  if (came) before_ = std::exchange(good_, s.number);
  if (came || had != passed_.size() + late_.size()) save();
}

void Keeper::passed(size_t n, const std::string& code, const std::string& words) {
  const std::lock_guard l(m_);
  if (n >= order_.size() || order_[n].sha256.empty()) return;  // the app's own are never given up on
  const Set s = order_[n];
  std::error_code ec;
  if (shown_ == n) shown_ = SIZE_MAX;
  if (code == "damaged") {
    kept_.erase(std::remove_if(kept_.begin(), kept_.end(), [&](const Kept& k) { return k.number == s.number; }), kept_.end());
    fs::remove(s.at, ec);
  } else if (code == "late" && std::find(late_.begin(), late_.end(), s.number) == late_.end()) {
    late_.push_back(s.number), save();
  } else {
    give_up(s, words), save();
  }
  if (!order_[n + 1].sha256.empty() && hold_trying()) note(order_[n + 1]);
  else note_done();
}

std::optional<LauncherPages> Keeper::wanted(const std::vector<LauncherPages>& entries) {
  const std::lock_guard l(m_);
  load();
  if (s_.own_only) return {};
  const LauncherPages* best = nullptr;
  for (const LauncherPages& e : entries) {
    if (!usable(e.number, e.launcher) || (best && !worse(best->launcher, best->number, e.launcher, e.number))) continue;
    if (std::none_of(kept_.begin(), kept_.end(), [&](const Kept& k) { return !worse(k.launcher, k.number, e.launcher, e.number); })) best = &e;
  }
  return best ? std::optional(*best) : std::nullopt;
}

std::string Keeper::hold(const LauncherPages& e) {
  const std::lock_guard l(m_);
  load();
  if (s_.own_only) return kOwnOnly;
  std::error_code ec;
  fs::create_directories(s_.dir, ec);
  bool busy = false;
  if (!held_) held_ = FolderLock::take(s_.dir, &busy);
  if (!held_) return busy ? "another launcher is at it" : "the folder can't be written: " + s_.dir;
  if (!has_room(s_.dir, static_cast<int64_t>(e.size))) return held_.reset(), "no room on the disk";
  kept_ = read_kept();
  return {};
}

void Keeper::let_go() {
  const std::lock_guard l(m_);
  held_.reset();
}

std::string Keeper::take(const LauncherPages& e, const std::string& zip) {
  const std::string sum = sha256_hex(reinterpret_cast<const uint8_t*>(zip.data()), zip.size());
  if (zip.size() != e.size || sum != e.sha256) return kNotTheFile;
  std::string lines, why;
  for (const std::string& s : e.sig) lines += s + "\n";
  const std::lock_guard l(m_);
  load();
  if (s_.own_only) return kOwnOnly;
  if (signed_by(zip, lines, s_.keys).empty()) return "its signature is not good";
  if (!usable(e.number, e.launcher)) return "not for this launcher";
  Kept k;
  k.number = e.number, k.launcher = e.launcher, k.at = file(e.number), k.sha256 = sum;
  Package p;
  bool good = read_package(zip, &p, &why);
  if (good && (p.about.number != e.number || p.about.launcher != e.launcher || p.about.name != s_.name)) good = false, why = "its page.json is not what the list says";
  if (good && p.about.interface_no > s_.interface_no) good = false, why = "written for interface " + std::to_string(p.about.interface_no);
  if (!good) return give_up(k, "not a good package: " + why), save(), why;  // the right file, so it won't get better
  std::error_code ec;
  fs::create_directories(s_.dir, ec);
  if (!has_room(s_.dir, static_cast<int64_t>(zip.size()))) return "no room on the disk";
  {
    bool busy = false;
    const auto lock = held_ ? nullptr : FolderLock::take(s_.dir, &busy);
    if (!lock && !held_) return busy ? "another launcher is at it" : "the folder can't be written: " + s_.dir;
    if (!write_file(k.at + ".sig", lines) || !write_file(k.at, zip)) return fs::remove(k.at + ".sig", ec), "the folder can't be written: " + s_.dir;
  }
  kept_.erase(std::remove_if(kept_.begin(), kept_.end(), [&](const Kept& o) { return o.number == k.number; }), kept_.end());
  kept_.push_back(std::move(k));
  std::sort(kept_.rbegin(), kept_.rend());
  tidy();
  return {};
}

Keeper::State Keeper::state() {
  const std::lock_guard l(m_);
  State s;
  s.passed = passed_;
  if (shown_ >= order_.size()) return s;
  const Set& now = order_[shown_];
  s.number = now.number;
  if (!kept_.empty() && worse(now.launcher, now.number, kept_[0].launcher, kept_[0].number)) s.waiting = kept_[0].number;
  return s;
}

std::string Keeper::said() {
  const State s = state();
  std::string words = s.number ? "pages " + std::to_string(s.number) : std::string("pages without a number");
  if (s.waiting) words += "; " + std::to_string(s.waiting) + " waiting";
  for (const Passed& p : s.passed) words += "; passed over " + std::to_string(p.number) + ": " + p.why;
  return words;
}

void Keeper::keys(std::vector<std::string> now) {
  const std::lock_guard l(m_);
  s_.keys = std::move(now);
}

void Keeper::move_to(const std::string& dir) {
  const std::lock_guard l(m_);
  note_done();
  s_.dir = folder(dir);
  for (Kept& k : kept_) k.at = file(k.number);
  for (Set& s : order_)
    if (!s.sha256.empty()) s.at = file(s.number);
}

}  // namespace rekit::pages
