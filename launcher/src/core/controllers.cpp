#include "core/controllers.h"

#include <algorithm>
#include <cstdio>
#include <utility>

namespace sdlfe::core {
namespace {
const Refused kHalf{"bad_input", "This launcher can't do that.", false};
}

std::vector<std::string> ControllersWork::missing() const {
  std::vector<std::string> m;
  if (!recipe) m.push_back("recipe");
  if (!read) m.push_back("read");
  if (!write) m.push_back("write");
  return m;
}

std::vector<std::string> ControllersEvents::missing() const {
  std::vector<std::string> m;
  if (!about) m.push_back("about");
  if (!opened) m.push_back("opened");
  if (!not_opened) m.push_back("not_opened");
  if (!starts) m.push_back("starts");
  if (!learn) m.push_back("learn");
  if (!asks) m.push_back("asks");
  if (!ended) m.push_back("ended");
  return m;
}

Controllers::Controllers(Jobs* jobs, ControllersWork work, ControllersEvents events)
    : jobs_(jobs), work_(std::move(work)), on_(std::move(events)), missing_(work_.missing()) {
  for (std::string& e : on_.missing()) missing_.push_back(std::move(e));
}

std::optional<Refused> Controllers::open(int game) {
  if (!missing_.empty() || game < 0) return kHalf;
  const ControllersGame g = on_.about(game);
  if (!g.serves || g.bin.empty()) return Refused{"too_old", "This version of " + g.name + " has no controller setup here: update it first.", false};
  if (jobs_->being_put(game)) return Refused{"busy", "Wait until the work under way has ended.", false};
  close();
  ask_ = std::make_unique<Ask>();
  ask_->game = game, ask_->about = g;
  Ask* a = ask_.get();  // joined before it goes
  a->th = std::thread([a, recipe = work_.recipe] {
    a->got = recipe(a->about.bin, a->stop);
    a->done = true;
  });
  return {};
}

void Controllers::close() {
  drop_ask();
  cancel("");
  game_ = -1;
}

void Controllers::drop_ask() {
  if (!ask_) return;
  ask_->stop = true;
  given_up_.push_back(std::move(ask_));
}

void Controllers::frame() {
  given_up_.erase(std::remove_if(given_up_.begin(), given_up_.end(), [](const auto& a) { return a->done.load(); }), given_up_.end());
  if (ask_ && ask_->done) tell();
}

void Controllers::wait() {
  if (ask_) tell();
}

void Controllers::tell() {
  const std::unique_ptr<Ask> a = std::move(ask_);
  a->th.join();
  const Recipe& r = a->got;
  if (r.how != Recipe::kRead) {
    std::printf(REKIT_LOG "launcher: controls: %s gave no setup (%s)\n", a->about.key.c_str(), r.why.c_str());
    return on_.not_opened(a->game, {r.how == Recipe::kNoAnswer ? "no_answer" : "failed", "This game's controller setup could not be read.", false});
  }
  controls_ = r.controls, file_ = r.file, game_ = a->game, toml_ = rekit::Toml{}, said_.clear();
  toml_.text = work_.read(file_);
  on_.opened(game_, toml_);
}

void Controllers::leave() {
  if (ask_) ask_->stop = true;
}

void Controllers::end() {
  drop_ask();
  given_up_.clear();
}

bool Controllers::at_work(int game) const {
  const auto on = [game](const auto& a) { return a->game == game && !a->done; };
  return (ask_ && on(ask_)) || std::any_of(given_up_.begin(), given_up_.end(), on);
}

void Controllers::set_controllers(std::vector<Controller> c) {
  if (!cap_) pads_ = std::move(c);  // one being set up keeps its place
}

std::optional<Refused> Controllers::start(int device) {
  if (!missing_.empty()) return kHalf;
  if (game_ < 0 || device < 0 || device > static_cast<int>(pads_.size())) return Refused{"bad_input", "That controller isn't connected.", false};
  if (cap_) return Refused{"busy", "One is being set up.", false};
  if (on_.about(game_).running) return Refused{"running", "Close the game first", false};
  begin(device);
  return {};
}

void Controllers::begin(int device) {
  device_ = device, said_.clear(), asked_.clear();
  const Controller* c = device ? &pads_[static_cast<size_t>(device - 1)] : nullptr;
  layout_ = c && !c->known;
  const rekit::Input::Device kind = !c ? rekit::Input::kKeyboard : layout_ ? rekit::Input::kJoystick : rekit::Input::kPad;
  cap_ = std::make_unique<rekit::Capture>(layout_ ? rekit::generic_capture_steps() : rekit::capture_steps(controls_, kind), kind);
  std::printf(REKIT_LOG "launcher: controls: set up %s%s\n", c ? c->name.c_str() : "the keyboard", layout_ ? " (its layout first)" : "");
  on_.starts(device);
}

void Controllers::cancel(const std::string& why) {
  if (!cap_) return;
  if (!why.empty()) std::printf(REKIT_LOG "launcher: controls: setting up stopped (%s)\n", why.c_str());
  finish(ControllersEvents::kStopped, "");
}

void Controllers::finish(ControllersEvents::End how, const std::string& words) {
  const int device = std::exchange(device_, -1);
  cap_.reset(), said_.clear(), layout_ = false;
  on_.ended(device, how, words);
}

void Controllers::input(const rekit::Input& in, bool down, uint64_t now) {
  if (!cap_ || in.name.empty()) return;
  const std::string said = down ? cap_->press(in, now) : cap_->release(in, now);
  if (said.empty() && down) said_.clear();
  after(said);
}

void Controllers::tick(uint64_t now) {
  if (!cap_) return;
  const std::string said = cap_->tick(now);
  if (!said.empty()) said_ = said, said_bad_ = said != "SKIPPED";
  if (!said.empty() && !cap_->done()) return step();
  if (!said.empty() || cap_->hold(now) > 0) on_.asks();
}

void Controllers::after(const std::string& said) {
  if (!said.empty()) said_ = said, said_bad_ = said != "SKIPPED";
  step();
}

// The next button asked for; or, all of them in: an unknown controller's layout learnt, then the game's buttons on what it
// has become; or the bindings saved.
void Controllers::step() {
  if (!cap_->done()) {
    const rekit::CaptureStep& s = cap_->steps()[cap_->at()];
    if (s.label != asked_) {
      asked_ = s.label;
      std::printf(REKIT_LOG "launcher: controls: asks %s (step %zu of %zu)\n", s.label.c_str(), cap_->at() + 1, cap_->steps().size());
    }
    return on_.asks();
  }
  Controller* c = device_ ? &pads_[static_cast<size_t>(device_ - 1)] : nullptr;
  if (layout_) {
    const std::string mapping = rekit::generic_mapping(*cap_, c->guid, c->name);
    const std::string before = toml_.text;
    toml_.set(rekit::kMappingTable, c->guid, rekit::toml_quote(mapping));
    const ControllersEvents::Learnt got = on_.learn(static_cast<size_t>(device_ - 1), mapping);
    std::printf(REKIT_LOG "launcher: controls: %s's layout %s\n", c->name.c_str(), got == ControllersEvents::kRefused ? "refused by SDL" : "added");
    if (got == ControllersEvents::kRefused) toml_.text = before;  // else the next save would keep it
    else if (!work_.write(file_, toml_.text)) std::printf(REKIT_LOG "launcher: controls: the layout not saved\n");
    c->known = got == ControllersEvents::kKnown;
    if (!c->known) return finish(ControllersEvents::kNoLayout, "This controller could not be set up.");
    begin(device_);
    said_ = "LAYOUT SAVED", said_bad_ = false;
    return on_.asks();
  }
  rekit::save_capture(&toml_, *cap_, c ? rekit::Input::kPad : rekit::Input::kKeyboard, c ? c->guid : "", c ? c->name : "");
  const std::string who = c ? c->name : "The keyboard";
  const bool saved = work_.write(file_, toml_.text);
  if (saved) std::printf(REKIT_LOG "launcher: controls: %s saved in %s\n", who.c_str(), file_.c_str());
  else std::printf(REKIT_LOG "launcher: controls: not saved\n");
  finish(saved ? ControllersEvents::kSaved : ControllersEvents::kNotSaved, saved ? who + " is set up." : "Could not save " + file_ + ".");
}

}  // namespace sdlfe::core
