#include "core/jobs.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <utility>

namespace sdlfe::core {

Job::~Job() {
  cancel = true;
  if (th_.joinable()) th_.join();
}

void Job::start(std::string t, std::function<own::Result(const own::ProgressFn&)> op) {
  title = std::move(t);
  if (line == kPlayer) std::printf(REKIT_LOG "launcher: work: %s\n", title.c_str());  // the checks follow it
  th_ = std::thread([this, op = std::move(op)] {
    own::Result r = op([this](const own::Progress& p) {
      std::lock_guard<std::mutex> g(m_);
      if (p.stage != progress_.stage && line == kPlayer) std::printf(REKIT_LOG "launcher: work stage: %s\n", p.stage.c_str());  // the checks: its words
      progress_ = p;
      return !cancel.load();
    });
    std::lock_guard<std::mutex> g(m_);
    result_ = std::move(r);
    done = true;
  });
}

void Job::stop() {
  if (done) alone_ = true;
  cancel = true;
}

bool Job::go_in() {
  goes_in_ = true;  // said first: a page offers no CANCEL that would do nothing
  if (cancel) goes_in_ = false;
  return goes_in_;
}

own::Progress Job::progress() const {
  std::lock_guard<std::mutex> g(m_);
  return progress_;
}

void Job::show(const own::Progress& p) {
  std::lock_guard<std::mutex> g(m_);
  progress_ = p;
}

own::Result Job::result() const {
  std::lock_guard<std::mutex> g(m_);
  return result_;
}

Job::Put Job::wait_to_put(const std::function<Look()>& look, const std::function<void()>& waits) {
  const auto nap = [](int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); };
  for (bool said = false;;) {
    if (given_) return ending_.wait(kAskEndMs) ? kGo : kStuck;  // from here on to the end: a stop comes too late
    if (cancel) return kStopped;
    const Look at = look();
    if (at == kGone) return kNoGame;
    if (at == kClosed && !busy_) {
      held = false, wants_ = true;
      while (!given_ && !cancel && !busy_) nap(20);
      wants_ = false;
      continue;
    }
    held = true;
    if (!std::exchange(said, true)) waits();
    for (int k = 0; k < 25 && !cancel; ++k) nap(20);
  }
}

bool Job::end_first(const own::ProgressFn& f) {
  bool go_on = true;
  for (; !done; std::this_thread::sleep_for(std::chrono::milliseconds(20)))
    if (!f(own::Progress{"Stopping its update", 0.1, ""})) see_out = go_on = false;
  return go_on;
}

Job& Jobs::begin(Job::Kind kind, int game, Job::Line line) {
  let_go(line);
  now_[line] = std::make_shared<Job>(++last_, kind, game, line);
  return *now_[line];
}

Refused Jobs::taken(int game, const LockGot& got) const {
  const std::string name = named_(game).name;
  if (got.shared) return {"running", name + " is running. Close it and try again."};
  return {"busy_elsewhere", name + " is being " + (got.doing.empty() ? "changed" : got.doing) + " by another launcher. Try again when it has ended."};
}

std::optional<Refused> Jobs::elsewhere(int game) const {
  LockGot got;
  if (!locks_ || game < 0 || !locks_->elsewhere(named_(game).key, &got.doing)) return {};
  return taken(game, got);
}

std::optional<Refused> Jobs::claim(int game, const char* doing, std::vector<LockHold>* held, bool downloads) {
  if (!locks_ || game < 0) return {};
  const std::string key = named_(game).key;
  std::vector<LockHold> all;
  if (downloads) {
    LockGot got = locks_->download(key);
    if (got.refused) return got.shared = false, taken(game, got);
    all.push_back(std::move(got.hold));
  }
  LockGot got = locks_->change(key, doing);
  if (got.refused) return taken(game, got);
  all.push_back(std::move(got.hold));
  held->insert(held->end(), all.begin(), all.end());
  return {};
}

void Jobs::let_go(Job::Line line) {
  const std::shared_ptr<Job> j = std::move(now_[line]);
  if (!j) return;
  j->cancel = true;
  if (j->th_.joinable()) j->th_.join();
  if (j->holds != Job::kNothing) games_->release(j->holds);
}

void Jobs::give_up() {
  const std::shared_ptr<Job> j = std::move(now_[Job::kPlayer]);
  if (!j) return;
  j->cancel = true;
  if (j->holds != Job::kNothing) games_->release(j->holds);
  given_up_.push_back(j);
}

std::vector<std::shared_ptr<Job>> Jobs::given_up(int game) const {
  std::vector<std::shared_ptr<Job>> out;
  for (const auto& j : given_up_)
    if (!j->done && (game < 0 || j->game == game)) out.push_back(j);
  return out;
}

bool Jobs::finish(Job::Line line) {
  given_up_.erase(std::remove_if(given_up_.begin(), given_up_.end(), [](const auto& j) { return j->done.load(); }), given_up_.end());
  if (!now_[line] || !now_[line]->done) return false;
  Job& j = *now_[line];
  if (j.taken_by_ && now_[Job::kPlayer] && now_[Job::kPlayer]->id == j.taken_by_) return false;
  if (!j.settling_) {
    j.settling_ = true;
    if (j.holds != Job::kNothing) games_->release(j.holds), j.holds = Job::kNothing;
    if (j.changed) j.asks_ = j.changed(j.result());
    if (j.asks_ >= 0) ask_(j.asks_);
  }
  if (j.asks_ >= 0 && games_->asking(j.asks_)) return false;
  run_end(line, false);
  return true;
}

void Jobs::leave() {
  for (const auto& j : now_)
    if (j) j->quitting = true, j->cancel = true;
}

void Jobs::close() {
  for (const Job::Line line : {Job::kPlayer, Job::kBackground, Job::kOwnDownload}) {
    if (!now_[line]) continue;
    if (now_[line]->th_.joinable()) now_[line]->th_.join();
    if (now_[line]->result().ok) run_end(line, true);
  }
  given_up_.clear();  // each waited for
}

bool Jobs::changing(int game) const {
  const auto holds = [game](const Job* j) { return j && (j->holds == game || j->holds == -1); };  // -1: any game's
  const Job* mine = now(Job::kPlayer);
  const Job* bg = now(Job::kBackground);
  return (mine && mine->game == game) || holds(mine) || holds(bg) || (bg && bg->taken_by_ && bg->game == game);
}

void Jobs::give(const std::function<bool(int)>& running, const std::function<bool(int)>& spoken_for) {
  Job* j = now(Job::kBackground);
  if (!j || j->given_ || j->taken_by_) return;
  const auto now = std::chrono::steady_clock::now();
  j->busy_ = running(j->game) || now < j->again_;
  if (!j->wants_ || j->busy_ || j->cancel || spoken_for(j->game) || changing(j->game)) return;
  // Another launcher is at it, or started the game: waited for as if it ran here.
  if (claim(j->game, Locks::kUpdated, &j->locks)) return j->again_ = now + std::chrono::seconds(1), void(j->busy_ = true);
  j->ending_ = games_->hold(j->holds = j->game), j->given_ = true;
}

std::shared_ptr<Job> Jobs::take(int game) {
  const std::shared_ptr<Job>& j = now_[Job::kBackground];
  const Job* mine = now(Job::kPlayer);
  if (!mine || !j || (game >= 0 && j->game != game)) return nullptr;
  j->taken_by_ = mine->id, j->see_out = true, j->cancel = true;
  if (j->holds != Job::kNothing) games_->release(j->holds), j->holds = Job::kNothing;  // the work holds it from here
  return j;
}

std::shared_ptr<Job> Jobs::being_put(int game) const {
  const std::shared_ptr<Job>& j = now_[Job::kBackground];
  return j && j->game == game && j->given_ && !j->done ? j : nullptr;
}

const Job* Jobs::updating(int game) const {
  const Job* j = now(Job::kBackground);
  return j && j->game == game && !j->taken_by_ ? j : nullptr;
}

// The job is gone before its end runs: an end may begin the next one.
void Jobs::run_end(Job::Line line, bool closing) {
  if (now_[line]->th_.joinable()) now_[line]->th_.join();
  const std::shared_ptr<Job> j = std::move(now_[line]);
  const Job::Ended e{j->result(), closing, j->alone_, j->taken_by_ != 0};
  if (line == Job::kPlayer) {
    if (ending_) ending_(*j, e.r);
    std::printf(REKIT_LOG "launcher: %s%s%s\n", e.r.summary.c_str(), e.r.detail.empty() ? "" : " | ", e.r.detail.c_str());
  }
  if (j->end) j->end(e);
}

}  // namespace sdlfe::core
