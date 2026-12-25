#include "core/own_update.h"

#include <cstdio>
#include <utility>

namespace sdlfe::core {
namespace u = upgrades::update;

#define LOOK(f) \
  if (!f) none.push_back(#f)
std::vector<std::string> OwnUpdateWork::missing() const {
  std::vector<std::string> none;
  LOOK(check);
  LOOK(stage);
  LOOK(download);
  LOOK(forget);
  LOOK(install);
  LOOK(folder);
  LOOK(too_old);
  LOOK(taken_back);
  LOOK(cannot);
  LOOK(note);
  LOOK(start);
  return none;
}
std::vector<std::string> OwnUpdateEvents::missing() const {
  std::vector<std::string> none;
  LOOK(may_stage);
  LOOK(staged);
  LOOK(begins);
  LOOK(work_begins);
  LOOK(ended);
  LOOK(may_restart);
  LOOK(leave);
  return none;
}
#undef LOOK

OwnUpdate::OwnUpdate(Jobs* jobs, std::string product, OwnUpdateWork work, OwnUpdateEvents events)
    : jobs_(jobs), product_(std::move(product)), work_(std::move(work)), on_(std::move(events)), missing_(work_.missing()) {
  for (std::string& n : on_.missing()) missing_.push_back(std::move(n));
}

void OwnUpdate::check() {
  if (asked_ || !missing_.empty()) return;
  asked_ = std::make_unique<Asked>();
  Asked* a = asked_.get();  // joined before it goes
  a->th = std::thread([a, check = work_.check] {
    a->verdict = check();
    a->done = true;
  });
}

void OwnUpdate::check_now(bool asked) {
  if (missing_.empty()) answered(work_.check(), asked);
}

bool OwnUpdate::look(bool asked) {
  if (!asked_ || !asked_->done) return false;
  asked_->th.join();
  const Verdict v = std::move(asked_->verdict);
  asked_.reset();
  answered(v, asked);
  return true;
}

void OwnUpdate::stop() {
  if (asked_ && asked_->th.joinable()) asked_->th.join();
  asked_.reset();
}

void OwnUpdate::answered(const Verdict& v, bool asked) {
  failed_ = v.kind == Verdict::kFailed;
  too_old_ = work_.too_old(v, asked);
  if (!too_old_.empty()) std::printf(REKIT_LOG "launcher: update: %s\n", too_old_.c_str());
  std::printf(REKIT_LOG "launcher: update%s: %s\n", asked ? "" : " check at the start", v.words.c_str());  // at the start a failure is in the log only
  if (v.kind != Verdict::kNewer) return;
  newer_ = std::make_shared<const Verdict>(v);
  std::printf(REKIT_LOG "launcher: UPDATE AVAILABLE %s (in UPDATE ALL, bottom left)\n", u::plain_version(v.release.tag).c_str());
  stage();
}

// Once for a run of the launcher, unless what it had was taken back.
void OwnUpdate::stage() {
  if (stage_ != kNone || !on_.may_stage()) return;
  LockGot got;
  if (Locks* l = jobs_->locks()) got = l->own_update();
  if (got.refused) return void(std::printf(REKIT_LOG "launcher: update: another launcher is at it: not downloaded here\n"));
  stage_ = kComing;
  Job& job = jobs_->begin(Job::kUpdateStage, -1, Job::kOwnDownload);
  job.locks.push_back(std::move(got.hold));
  auto staged = std::make_shared<bool>(false);
  job.end = [this, staged, w = &job](const Job::Ended& e) {
    stage_ = *staged ? kStaged : kNotStaged;
    if (*staged || (!w->cancel && !e.closing)) on_.staged(*staged, e.r.summary);
  };
  job.start("The launcher's update", [r = newer_->release, stage = work_.stage, dir = work_.folder(), staged, w = &job](const own::ProgressFn&) {
    own::Result out;
    *staged = stage(dir, r, [w] { return !w->cancel; }, &out.summary);
    std::printf(REKIT_LOG "launcher: update: %s\n", out.summary.c_str());
    return out.ok = *staged, out;
  });
}

const char* OwnUpdate::status() const { return stage_ == kComing ? "downloading" : stage_ == kStaged ? "restart" : "available"; }

bool OwnUpdate::taken_back() {
  if (!newer_ || !work_.taken_back(newer_->release)) return false;
  std::printf(REKIT_LOG "launcher: update: %s was taken back\n", newer_->release.tag.c_str());
  newer_.reset();
  if (stage_ != kComing) stage_ = kNone;  // one still coming stops by itself (stage)
  return true;
}

std::optional<Refused> OwnUpdate::install() {
  if (!missing_.empty()) return Refused{"bad_input", "This can't be done: a part of it is missing."};
  if (!newer_) return Refused{"no_release", "There is no newer version."};
  if (jobs_->now()) return Refused{"busy", "Wait until the work under way has ended."};
  if (const std::string why = work_.cannot(); !why.empty()) return Refused{"not_allowed", why};
  LockGot got;
  if (Locks* l = jobs_->locks()) got = l->own_update();
  if (got.refused) return Refused{"busy_elsewhere", "The launcher is being updated by another launcher. Try again when it has ended."};
  const u::Release release = newer_->release;
  on_.begins(release);
  Job& job = jobs_->begin(Job::kUpdateDownload);
  job.locks.push_back(std::move(got.hold));
  auto next = std::make_shared<std::string>();
  auto github = std::make_shared<bool>(false);
  job.end = [this, release, next, github](const Job::Ended& e) {
    std::printf(REKIT_LOG "launcher: update: %s\n", e.r.summary.c_str());
    if (e.r.ok) work_.note(release, *github);  // before the new one starts: it counts itself, never this one
    if (e.closing) return;
    on_.ended(e.r);
    if (!e.r.ok || !on_.may_restart()) return;
    on_.leave(next->empty() || work_.start(*next));  // empty: Windows' Setup replaces this program once it is gone
  };
  job.job_key = "launcher";
  job.start("DOWNLOADING THE UPDATE", [release, next, github, w = &job, work = work_, dir = work_.folder(), what = "Downloading " + product_ + " " + u::plain_version(release.tag)](const own::ProgressFn& f) {
    const OwnUpdateWork::Got d = work.download(dir, release, [&](double x, uint64_t got, bool checking) {
      w->got = got, w->phase = checking ? 2 : 1;
      return f(own::Progress{checking ? std::string("Checking the download") : what, x * 0.9, ""});
    });
    if (d.cancelled && !w->quitting) work.forget(dir);  // a quit's part is kept for the next time
    w->phase = 2;
    own::Result r;
    r.ok = d.ok, r.cancelled = d.cancelled, r.summary = d.words;
    if (!d.ok) return r;
    *github = d.github;
    std::printf(REKIT_LOG "launcher: update: %s\n", d.words.c_str());
    f(own::Progress{"Installing", 0.95, ""});
    const OwnUpdateWork::In in = work.install(dir, d.path);
    r.ok = in.ok, r.summary = in.words;
    *next = in.restart;
    return r;
  });
  on_.work_begins();
  return {};
}

}  // namespace sdlfe::core
