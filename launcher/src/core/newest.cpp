#include "core/newest.h"

#include <utility>

namespace sdlfe::core {

using upgrades::update::GameCheck;

void Newest::ask(std::vector<Ask> asks, CheckFn check) {
  stop();
  round_ = std::make_unique<Round>();
  Round* r = round_.get();
  r->asks = std::move(asks), r->answers.resize(r->asks.size());
  r->th = std::thread([r, check = std::move(check)] {
    std::vector<std::thread> each;
    for (size_t k = 0; k < r->asks.size(); ++k)
      if (r->asks[k].asked) each.emplace_back([r, k, &check] { r->answers[k] = check(r->asks[k].game, r->asks[k].tag); });
    for (std::thread& t : each) t.join();
    r->done = true;
  });
}

void Newest::installed(int i, const std::string& tag) {
  GameCheck& c = checks_[i];
  if ((c.kind == GameCheck::kNewer || c.kind == GameCheck::kUpToDate) && !c.release.tag.empty())
    c.kind = tag.empty() || upgrades::update::compare_game(c.release.tag, tag) > 0 ? GameCheck::kNewer : GameCheck::kUpToDate;
}

bool Newest::take(const std::function<std::string(int)>& tag_now, const std::function<void(int, const Check&)>& took) {
  if (!round_ || !round_->done) return false;
  round_->th.join();
  const std::unique_ptr<Round> r = std::move(round_);
  bool any = false, answered = false;
  for (size_t k = 0; k < r->asks.size(); ++k) {
    const int i = r->asks[k].game;
    GameCheck& c = checks_[i];
    if (r->answers[k].kind != GameCheck::kFailed || (c.kind != GameCheck::kNewer && c.kind != GameCheck::kUpToDate)) {
      c = r->answers[k];
      installed(i, tag_now(i));
      took(i, c);
    }
    if (r->asks[k].asked) any = any || r->asks[k].counts, answered = answered || c.kind != GameCheck::kFailed;
  }
  offline_ = any && !answered;
  return true;
}

void Newest::stop() {
  if (round_ && round_->th.joinable()) round_->th.join();
  round_.reset();
}

bool CatalogFetch::begin(std::function<bool()> fetch) {
  if (asking()) return false;
  done_ = false, newer_ = false;
  th_ = std::thread([this, fetch = std::move(fetch)] {
    newer_ = fetch();
    done_ = true;
  });
  return true;
}

void CatalogFetch::collect() {
  if (asking() && done_) {
    th_.join();
    pending_ = pending_ || newer_;
  }
  if (!asking() && !pending_) start_ = false;
}

bool CatalogFetch::waits(const std::string& why) {
  if (why_ == why) return false;
  why_ = why;
  return true;
}

void CatalogFetch::stop() {
  if (th_.joinable()) th_.join();
}

}  // namespace sdlfe::core
