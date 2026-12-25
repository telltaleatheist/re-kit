#include "core/group.h"

#include <algorithm>
#include <cctype>
#include <utility>

namespace sdlfe::core {

const char* Group::name(State s) {
  switch (s) {
    case kWaiting: return "waiting";
    case kWorking: return "working";
    case kDone: return "done";
    case kFailed: return "failed";
    case kCanceled: return "canceled";
    case kSkipped: return "skipped";
  }
  return "";
}

Group::Group(Rule rule, const std::vector<int>& games) : rule_(rule) {
  for (const int g : games) items_.push_back({g, kWaiting, ""});
  std::stable_partition(items_.begin(), items_.end(), [](const Item& i) { return i.game != kLauncher; });
}

int Group::turn() const {
  for (size_t k = 0; k < items_.size(); ++k)
    if (items_[k].state == kWaiting) return items_[k].game == kLauncher && any(kFailed) && !launcher_go_ ? -1 : static_cast<int>(k);
  return -1;
}

Group::Item* Group::next() {
  if (at_ >= 0 || (at_ = turn()) < 0) return nullptr;
  items_[at_].state = kWorking;
  return &items_[at_];
}

Group::Item* Group::at_work() { return at_ >= 0 ? &items_[at_] : nullptr; }

void Group::end(State s, const std::string& why) {
  if (at_ < 0) return;
  items_[at_].state = s, items_[at_].words = why, at_ = -1;
}

void Group::leave_out(State s, const std::string& why) {
  for (Item& i : items_)
    if (i.state == kWaiting) i.state = s, i.words = why;
}

void Group::done() { end(kDone, ""); }

void Group::failed(const std::string& why, const std::string& code) {
  if (Item* i = at_work()) i->code = code;
  end(kFailed, why);
  if (rule_ == kNeeded) leave_out(kSkipped, "a game it needs could not be installed");
}

void Group::canceled() {
  end(kCanceled, "");
  leave_out(kCanceled, "");
}

void Group::skipped(const std::string& why) { end(kSkipped, why); }

void Group::again() { end(kWaiting, ""); }

bool Group::any(State s) const {
  return std::any_of(items_.begin(), items_.end(), [s](const Item& i) { return i.state == s; });
}

bool Group::over() const { return at_ < 0 && turn() < 0; }

std::vector<int> Group::waiting() const {
  std::vector<int> out;
  for (const Item& i : items_)
    if (i.state == kWaiting) out.push_back(i.game);
  return out;
}

void GroupRun::begin(Group::Rule rule, const std::vector<int>& games) {
  clear();
  group_ = Group(rule, games);
  go_on();
}

void GroupRun::go_on() {
  while (Group::Item* i = group_.next()) {
    const bool launcher = i->game == Group::kLauncher;
    if (const std::string why = launcher ? "" : on_.leave(i->game); !why.empty()) {
      group_.skipped(why), on_.said(*i);
      continue;
    }
    const Coming c = launcher ? kNo : on_.coming(i->game);
    if (c == kHeld) {
      group_.skipped("it updates once it's closed"), on_.said(*i);
      continue;
    }
    background_ = c == kNow;
    on_.said(*i);
    if (background_ || on_.start(i->game)) return;
    group_.failed("it could not start"), on_.said(*i);
  }
  on_.over();
}

void GroupRun::ended(bool ok, bool canceled, const std::string& why, const std::string& code) {
  Group::Item* i = group_.at_work();
  if (!i) return;
  std::string w = why;
  while (!w.empty() && (w.back() == '.' || w.back() == ' ')) w.pop_back();
  if (!w.empty()) w[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(w[0])));
  if (ok) group_.done();
  else if (!canceled) group_.failed(w.empty() ? "it did not finish" : w, code);
  if (canceled || canceled_) group_.canceled();
  background_ = canceled_ = false;
  on_.said(*i);
  go_on();
}

void GroupRun::look() {
  Group::Item* i = group_.at_work();
  if (!background_ || !i || on_.coming(i->game) == kNow) return;
  if (on_.is_in(i->game)) return ended(true, false, "");
  background_ = false, group_.again();  // stopped or failed, or its game was started: its own turn again
  go_on();
}

bool GroupRun::cancel() {
  if (background_) return ended(false, true, ""), true;
  canceled_ = group_.at_work() != nullptr;
  return false;
}

void GroupRun::launcher_go() {
  group_.launcher_go();
  go_on();
}

}  // namespace sdlfe::core
