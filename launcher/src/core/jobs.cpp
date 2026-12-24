#include "core/jobs.h"

#include <cstdio>
#include <utility>

namespace sdlfe::core {

Job::~Job() {
  cancel = true;
  if (th_.joinable()) th_.join();
}

void Job::start(std::string t, std::function<own::Result(const own::ProgressFn&)> op) {
  title = std::move(t);
  std::printf("mw3: launcher: work: %s\n", title.c_str());  // the checks follow it
  th_ = std::thread([this, op = std::move(op)] {
    own::Result r = op([this](const own::Progress& p) {
      std::lock_guard<std::mutex> g(m_);
      if (p.stage != progress_.stage) std::printf("mw3: launcher: work stage: %s\n", p.stage.c_str());  // the checks: its words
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

Job& Jobs::begin(Job::Kind kind, int game) {
  now_ = std::make_unique<Job>(++last_, kind, game);
  return *now_;
}

bool Jobs::finish() {
  if (!now_ || !now_->done) return false;
  Job& j = *now_;
  if (!j.settling_) {
    j.settling_ = true;
    if (j.holds != Job::kNothing) games_->release(j.holds);
    if (j.changed) j.asks_ = j.changed(j.result());
    if (j.asks_ >= 0) ask_(j.asks_);
  }
  if (j.asks_ >= 0 && games_->asking(j.asks_)) return false;
  run_end(false);
  return true;
}

void Jobs::leave() {
  if (now_) now_->quitting = true, now_->cancel = true;
}

void Jobs::close() {
  if (!now_) return;
  if (now_->th_.joinable()) now_->th_.join();
  if (now_->result().ok) run_end(true);
}

// The job is gone before its end runs: an end may begin the next one.
void Jobs::run_end(bool closing) {
  if (now_->th_.joinable()) now_->th_.join();
  const std::unique_ptr<Job> j = std::move(now_);
  const Job::Ended e{j->result(), closing, j->alone_};
  if (ending_) ending_(*j, e.r);
  std::printf("mw3: launcher: %s%s%s\n", e.r.summary.c_str(), e.r.detail.empty() ? "" : " | ", e.r.detail.c_str());
  if (j->end) j->end(e);
}

}  // namespace sdlfe::core
