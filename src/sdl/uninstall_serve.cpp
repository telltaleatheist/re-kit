#include "rekit/sdl/uninstall_serve.h"

#include <algorithm>
#include <cstdio>

#include "rekit/status.h"
#include "serve_cancel.h"

namespace rekit::sdl {
namespace {

void send(const UpdateMessage& m) {
  std::fputs((update_message_json(m) + "\n").c_str(), stdout);
  std::fflush(stdout);
}

}  // namespace

bool serves_uninstall(const std::vector<std::string>& args) { return !args.empty() && args[0] == "--uninstall"; }

int served_uninstall() { return kServedUninstall; }

int serve_uninstall(const UpdateSource& src, InstallKind kind, const std::string& user_folder, const std::vector<std::string>& args) {
  UpdateMessage last;
  last.done = true;
  const bool remove_saves = std::find(args.begin(), args.end(), "--remove-saves") != args.end();
  const auto log = [&](const std::string& s) {
    std::fprintf(stderr, "rekit: uninstall: %s\n", s.c_str());
    append_update_log(user_folder, "uninstall: " + s);
  };
  const UninstallPlan plan = uninstall_plan(src, kind);
  if (!plan.why.empty()) {
    last.ok = false, last.why = plan.why;
    log("refused: " + plan.why);
    send(last);
    return 2;
  }
  const auto stop = watch_cancel();
  UpdateMessage step;
  step.step = "remove", step.words = "Removing the game";
  send(step);
  if (stop->load()) {
    last.ok = false, last.cancelled = true;
    log("canceled");
    send(last);
    return 1;
  }
  std::string helper, why;
  if (!uninstall_copy(src, kind, user_folder, remove_saves, &helper, &why)) {
    last.ok = false, last.why = why;
    log("failed: " + why);
    send(last);
    return 2;
  }
  last.ok = true;
  if (!helper.empty()) last.pending = plan.setup.empty() ? "folder" : "setup", last.helper = helper;
  log(std::string(helper.empty() ? "removed" : "handed to its helper") + (remove_saves ? ", the saves with it" : ", the saves kept"));
  send(last);
  return 0;
}

}  // namespace rekit::sdl
