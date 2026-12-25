#include "core/counts.h"

#include <cstdio>

#include "rekit/update.h"

namespace sdlfe::core {

Counts::Counts(std::string family, std::string version, Clock clock, Send send)
    : family_(std::move(family)), version_(std::move(version)), clock_(std::move(clock)), send_(std::move(send)) {}

void Counts::stop() {
  for (std::thread& t : threads_) t.join();
  threads_.clear();
}

void Counts::update(const CountsTo& to, const Count& c) {
  const char* why = !to.on                                       ? "send_update_counts is off"
                    : to.counts.empty()                          ? "the catalog names no counts address"
                    : to.check_run && to.counts_stand_in.empty() ? "a check run"
                                                                 : nullptr;
  if (why) return (void)std::printf(REKIT_LOG "launcher: counts: %s %s %s to %s not sent (%s)\n", c.kind.c_str(), c.game.c_str(), c.from.c_str(), c.to.c_str(), why);
  const std::string& base = to.counts_stand_in.empty() ? to.counts : to.counts_stand_in;
  threads_.emplace_back([send = send_, url = rekit::count_url(base, c.kind, c.game, c.from, c.to, version_, c.via, c.src, family_)] {
    std::string error;
    if (send(url, 3, &error)) std::printf(REKIT_LOG "launcher: counts: sent %s\n", url.c_str());
    else std::printf(REKIT_LOG "launcher: counts: not sent (%s): %s\n", error.c_str(), url.c_str());
  });
}

// The report's address, or "" with the reason logged. A stand-in's needs no catalog that names one.
std::string Counts::report_base(const CountsTo& to, const char* what) const {
  const char* why = !to.on                        ? "send_update_counts is off"
                    : !to.report_stand_in.empty() ? nullptr
                    : to.report.empty()           ? "the catalog names no report address"
                    : to.check_run                ? "a check run"
                                                  : nullptr;
  if (why) return std::printf(REKIT_LOG "launcher: report: %s not sent (%s)\n", what, why), "";
  return to.report_stand_in.empty() ? to.report : to.report_stand_in;
}

// The subject's date is kept only when its report went.
void Counts::send_report(const CountsTo& to, const std::string& url, const std::string& subject, const report::Date& today) {
  threads_.emplace_back([send = send_, url, subject, dir = to.dir, today] {
    std::string error;
    if (send(url, 5, &error)) {
      report::mark_sent(dir, subject, today);
      std::printf(REKIT_LOG "launcher: report: sent %s\n", url.c_str());
    } else {
      std::printf(REKIT_LOG "launcher: report: not sent (%s): %s\n", error.c_str(), url.c_str());
    }
  });
}

void Counts::start(const CountsTo& to, const std::vector<report::Game>& games, bool final) {
  if (!to.counts.empty() || final)
    for (const Count& c : std::exchange(own_, {})) update(to, c);
  if (!start_ || (to.report.empty() && to.report_stand_in.empty() && !final)) return;
  start_ = false;
  const std::string base = report_base(to, "the start's");
  if (base.empty()) return;
  const report::Date today = clock_.utc_today();
  const std::string url = report::start_url(base, family_, version_, report::flags_for(to.dir, "launcher", today), games, rekit::own_traffic());
  if (url.empty()) return (void)std::printf(REKIT_LOG "launcher: report: the start's not sent (this version, %s, is not a report value)\n", version_.c_str());
  send_report(to, url, "launcher", today);
}

void Counts::play(const CountsTo& to, const report::Game& game) {
  const std::string what = game.key + "'s play", subject = "game." + game.key;
  const std::string base = report_base(to, what.c_str());
  if (base.empty()) return;
  const report::Date today = clock_.utc_today();
  const std::string url = report::play_url(base, family_, version_, report::flags_for(to.dir, subject, today), game, rekit::own_traffic());
  if (url.empty()) return (void)std::printf(REKIT_LOG "launcher: report: %s not sent (its key or version is not a report value)\n", what.c_str());
  send_report(to, url, subject, today);
}

}  // namespace sdlfe::core
