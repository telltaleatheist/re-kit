#include "core/data_move.h"

#include <memory>
#include <utility>

namespace sdlfe::core {
namespace folder = rekit::data_folder;

#define LOOK(f) \
  if (!f) none.push_back(#f)
std::vector<std::string> DataMoveEvents::missing() const {
  std::vector<std::string> none;
  LOOK(about);
  LOOK(files_will_change);
  LOOK(work_begins);
  LOOK(not_moved);
  LOOK(moved);
  LOOK(removed);
  return none;
}
#undef LOOK

std::optional<Refused> DataMove::unfit(int game) const {
  if (!missing_.empty() || game < 0) return Refused{"bad_input", "This can't be done: a part of it is missing."};
  if (jobs_->now()) return Refused{"busy", "Wait until the work under way has ended."};
  if (const DataFolder d = on_.about(game); d.running) return Refused{"running", d.name + " is running. Close it first."};
  return {};
}

std::optional<Refused> DataMove::look(int game, const std::string& to, MoveData* question) const {
  if (auto no = unfit(game)) return no;
  const DataFolder d = on_.about(game);
  const folder::Plan p = folder::plan(d.at, to, d.usual, data_);
  if (!p.error.empty()) return Refused{p.free && p.free < p.bytes + (16u << 20) ? "disk_full" : "bad_input", p.error};
  *question = MoveData{to, p.files, p.bytes, p.free};
  return {};
}

std::optional<Refused> DataMove::move(int game, const std::string& to) {
  if (auto no = unfit(game)) return no;
  const DataFolder d = on_.about(game);
  auto copied = std::make_shared<std::vector<std::string>>();
  std::vector<LockHold> held;
  if (Locks* l = jobs_->locks(); l && l->folder() == d.at) {  // the launchers' own folder: this one alone may be open in it
    LockGot all = l->everything();
    if (all.refused) return Refused{"busy_elsewhere", "Another launcher is open. Close it and try again."};
    held.push_back(std::move(all.hold));
  } else if (auto no = jobs_->claim(game, Locks::kMoved, &held)) {
    return no;
  }
  Job& job = jobs_->begin(Job::kMoveData, game);
  job.locks = std::move(held);
  job.end = [this, m = DataMoved{game, d.at, to, ""}, copied](const Job::Ended& e) mutable {
    if (!e.r.ok) return on_.not_moved(m.game, e.r);
    m.words = e.r.summary;
    old_ = m, copied_ = *copied;
    on_.moved(m, e.closing);
  };
  job.holds = game;
  job.start("MOVING YOUR DATA", [d, to, copied, data = &data_, ending = games_->hold(game), first = on_.files_will_change(game)](const own::ProgressFn& f) {
    own::Result r;
    if (!ending.wait(Job::kAskEndMs)) return r.summary = d.stuck, r;
    if (first && !first(f)) return r.cancelled = true, r.summary = "Stopped. Nothing was changed.", r;
    const folder::Moved m =
        folder::move_data(d.at, to, d.usual, *data, [&](double at, const std::string& name) { return f(own::Progress{"Copying and checking", at, name}); });
    *copied = m.copied;
    r.ok = m.ok, r.cancelled = m.cancelled;
    r.summary = m.ok ? "Your data is now in " + to + "." : m.cancelled ? "Stopped. Nothing was changed." : m.error;
    return r;
  });
  on_.work_begins();
  return {};
}

std::optional<Refused> DataMove::remove_old() {
  if (old_.from.empty()) return Refused{"bad_input", "There is no old copy to remove."};
  if (jobs_->now()) return Refused{"busy", "Wait until the work under way has ended."};
  const DataFolder d = on_.about(old_.game);
  if (Locks* l = jobs_->locks(); l && l->folder() == d.at) {  // one started on the old folder by its name
    Locks old;
    if (!old.open(old_.from) || old.everything().refused) return Refused{"busy_elsewhere", "Another launcher is open in the old folder. Close it and try again."};
  }
  Job& job = jobs_->begin(Job::kRemoveData, old_.game);
  job.end = [this](const Job::Ended& e) {
    if (!e.closing) on_.removed(e.r);
  };
  job.start("REMOVING THE OLD COPY", [old = old_.from, now = d.at, usual = d.usual, copied = copied_, data = &data_](const own::ProgressFn&) {
    own::Result r;
    const folder::Removed x = folder::remove_old(old, now, copied, usual, *data);
    r.ok = x.error.empty() && x.failed.empty();
    r.summary = !x.error.empty()   ? x.error
                : x.failed.empty() ? "The old copy is removed."
                                   : std::to_string(x.failed.size()) + " files of the old copy could not be removed, in " + old + ".";
    return r;
  });
  on_.work_begins();
  return {};
}

}  // namespace sdlfe::core
