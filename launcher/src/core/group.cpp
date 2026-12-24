#include "core/group.h"

#include <algorithm>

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

void Group::failed(const std::string& why) {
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

}  // namespace sdlfe::core
