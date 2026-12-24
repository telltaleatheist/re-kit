#include "core/games.h"

#include <algorithm>
#include <chrono>
#include <thread>

namespace sdlfe::core {
namespace u = upgrades::update;

Games::Entry& Games::at(int i) {
  if (static_cast<size_t>(i) >= all_.size()) all_.resize(static_cast<size_t>(i) + 1);
  return all_[static_cast<size_t>(i)];
}

const Game& Games::operator[](int i) const {
  static const Game none;
  const Entry* e = find(i);
  return e ? e->g : none;
}

void Games::drop(Entry& e) {
  const auto over = [](const std::shared_ptr<Asked>& a) { return a->ended.load(); };
  e.old.erase(std::remove_if(e.old.begin(), e.old.end(), over), e.old.end());
  if (!e.now) return;
  e.now->stop = true;
  if (!over(e.now)) e.old.push_back(e.now);
  e.now.reset();
}

void Games::use(int i, Game::Source source, const std::string& bin, const std::string& was) {
  Game& g = at(i).g;
  const bool same = g.bin == bin && !bin.empty();
  g.source = source, g.bin = bin;
  changed(i);
  if (!same || g.tag() != was) forget(i, false);
}

void Games::set_beside(int i, const std::string& bin) {
  Game& g = at(i).g;
  g.beside = !bin.empty();
  use(i, g.beside ? Game::kBeside : Game::kNoCopy, bin, g.tag());
}

void Games::set_copies(int i, const u::InstalledGame& own, const std::string& program, const std::string& linked, const std::string& linked_tag) {
  Game& g = at(i).g;
  const std::string was = g.tag();
  g.has_own = !program.empty(), g.own = own, g.linked = linked, g.linked_tag = linked_tag;
  if (g.beside) return changed(i);
  const bool ours = g.has_own && (linked.empty() || u::compare_game(own.tag, linked_tag) >= 0);
  use(i, ours ? Game::kOwnCopy : !linked.empty() ? Game::kLinked : Game::kNoCopy, ours ? program : linked, was);
}

void Games::set_installed(int i, const u::InstalledGame& own, const std::string& program) {
  Game& g = at(i).g;
  const std::string was = g.tag();
  g.has_own = !program.empty(), g.own = own;
  if (g.has_own && !g.beside) use(i, Game::kOwnCopy, program, was);
  else changed(i);
}

void Games::set_status(int i, const rekit::Status& s) {
  Game& g = at(i).g;
  g.status = s, g.known = true, g.checking = false, g.why.clear();
}

void Games::ask(int i, const Question& q) {
  Entry& e = at(i);
  if (e.now && e.now->q.same(q)) return;
  drop(e);
  e.owed = held(i);
  if (!e.owed) e.now = begin_ask(q, ask_);
}

void Games::changed(int i) {
  drop(at(i));
  at(i).owed = false;
}

void Games::forget(int i, bool checking) {
  Game& g = at(i).g;
  g.known = g.fresh = false, g.checking = checking, g.status = {}, g.why.clear();
}

bool Games::asking(int i) const { return find(i) && (find(i)->now || find(i)->owed); }
bool Games::answered(int i) const { return find(i) && find(i)->now && find(i)->now->done; }

bool Games::take(int i) {
  if (!answered(i)) return false;
  Entry& e = at(i);
  const Answer& a = e.now->a;
  e.g.known = a.ok, e.g.status = a.ok ? a.said : rekit::Status(), e.g.why = a.ok ? "" : a.why.empty() ? "no status" : a.why;
  e.g.fresh = true, e.g.checking = false;
  drop(e);
  return true;
}

void Games::wait(int i) const {
  while (find(i) && find(i)->now && !find(i)->now->done) std::this_thread::sleep_for(std::chrono::milliseconds(5));
}

bool Games::any_asking() const {
  return std::any_of(all_.begin(), all_.end(), [](const Entry& e) { return e.now || e.owed; });
}

void Games::frame() {
  for (Entry& e : all_) e.g.fresh = false;
}

Ending Games::hold(int i) {
  std::vector<std::shared_ptr<Asked>> asks;
  const auto stop = [&](Entry& e) {
    e.owed = e.owed || e.now;
    drop(e);
    asks.insert(asks.end(), e.old.begin(), e.old.end());
  };
  if (i >= 0) {
    ++at(i).holds;
    stop(at(i));
  } else {
    ++holds_all_;
    for (Entry& e : all_) stop(e);
  }
  return Ending(std::move(asks));
}

void Games::release(int i) {
  int& holds = i >= 0 ? at(i).holds : holds_all_;
  if (holds > 0) --holds;
}

bool Games::held(int i) const { return holds_all_ > 0 || (find(i) && find(i)->holds > 0); }
bool Games::owed(int i) const { return find(i) && find(i)->owed; }

void Games::close(int ms) {
  std::vector<std::shared_ptr<Asked>> all;
  for (Entry& e : all_) {
    drop(e);
    e.owed = false;
    all.insert(all.end(), e.old.begin(), e.old.end());
  }
  Ending(std::move(all)).wait(ms);
}

FoundCopy choose_link(const FoundCopy& kept, const std::vector<FoundCopy>& found, const std::string& unlinked) {
  FoundCopy use = kept;
  for (const FoundCopy& f : found) {
    if (f.program == unlinked || f.program == kept.program) continue;
    if (kept.program.empty()) return f;  // the first found
    if (u::compare_game(f.version, use.version) > 0) use = f;
  }
  return use;
}

}  // namespace sdlfe::core
