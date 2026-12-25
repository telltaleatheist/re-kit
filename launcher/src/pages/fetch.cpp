#include "pages/fetch.h"

#include <utility>

namespace rekit::pages {
namespace {
// Long enough for a slow line (20 KB a second), and an address that never answers isn't waited for much longer.
int seconds_for(uint64_t size) { return 30 + static_cast<int>(size / 20000); }
std::string host_of(const std::string& url) {
  const size_t at = url.find("://"), from = at == std::string::npos ? 0 : at + 3;
  return url.substr(from, url.find('/', from) - from);
}
bool same(const std::vector<LauncherPages>& a, const std::vector<LauncherPages>& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i)
    if (a[i].number != b[i].number || a[i].launcher != b[i].launcher || a[i].sha256 != b[i].sha256 || a[i].size != b[i].size || a[i].sig != b[i].sig || a[i].urls != b[i].urls) return false;
  return true;
}
}  // namespace

Fetch::Fetch(Keeper* keeper, bool by_itself, Get get) : keeper_(keeper), get_(std::move(get)), on_(by_itself) {}

void Fetch::list(std::vector<LauncherPages> entries) {
  const bool was_asked = round_ && round_->asked;
  if (round_ && same(entries, entries_)) return;
  end();  // what it fetches may have been taken back
  entries_ = std::move(entries), failed_ = false;
  if (on_ || was_asked) begin(was_asked);
  look();
}

void Fetch::by_itself(bool on) {
  if (std::exchange(on_, on) == on) return;
  if (!on && round_ && !round_->asked) end();
  if (on) failed_ = false, begin(false);
  look();
}

bool Fetch::ask() {
  if (round_) return round_->asked = true;
  begin(true), look();
  return round_ != nullptr;
}

void Fetch::stop() { stopped_ = true, end(), look(); }

void Fetch::go_on() {
  stopped_ = false;
  if (on_) begin(false);
  look();
}

void Fetch::look() {
  const auto e = on_ || round_ || stopped_ ? std::nullopt : keeper_->wanted(entries_);
  offered_ = e ? e->number : 0;
}

void Fetch::begin(bool asked) {
  if (round_ || stopped_ || !keeper_->wanted(entries_)) return;
  failed_ = false;
  round_ = std::make_unique<Round>();
  round_->asked = asked;
  round_->th = std::thread([this, r = round_.get(), entries = entries_] { run(r, entries), r->done = true; });
}

void Fetch::end() {
  if (!round_) return;
  round_->stop = true, round_->th.join(), round_.reset();
}

std::optional<Fetch::Ended> Fetch::tick(uint64_t now) {
  if (round_ && round_->done) {
    round_->th.join();
    Ended e = std::move(round_->ended);
    round_.reset();
    failed_ = !e.came, next_ = now + kAgainMs;
    look();
    return e;
  }
  // Also when a package kept before was damaged or given up on since.
  if (!round_ && on_ && (!failed_ || now >= next_)) begin(false);
  if (!on_) look();
  return {};
}

// The best there is; when that turns out to be no good at all, the next best.
void Fetch::run(Round* r, const std::vector<LauncherPages>& entries) {
  int before = 0;
  for (auto e = keeper_->wanted(entries); e && e->number != before && !r->stop; e = keeper_->wanted(entries)) {
    before = e->number;
    const std::string why = keeper_->hold(*e);
    if (!why.empty()) r->ended.lines.push_back("pages " + std::to_string(e->number) + ": not fetched: " + why);
    else if (!keeper_->wanted({*e})) r->ended.came = true;  // another launcher has fetched it since
    else r->ended.came = one(r, *e);
    keeper_->let_go();
    if (!why.empty() || r->ended.came) return;
  }
}

bool Fetch::one(Round* r, const LauncherPages& e) {
  const std::string name = "pages " + std::to_string(e.number);
  for (const std::string& url : e.urls) {
    if (r->stop) return false;
    std::string bytes, why;
    const bool got = get_(url, seconds_for(e.size), e.size, &r->stop, &bytes, &why);
    if (r->stop) return false;
    if (got) why = keeper_->take(e, bytes);
    r->ended.lines.push_back(name + " from " + host_of(url) + ": " + (why.empty() ? "in, for the next start" : why));
    if (got && why != Keeper::kNotTheFile) return why.empty();  // the file it is: no other address has a better one
  }
  return false;
}

}  // namespace rekit::pages
