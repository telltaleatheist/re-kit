#include "frontend/sdl/file_work.h"

#include <cstdlib>
#include <filesystem>

#include "frontend/sdl/family.h"
#include "frontend/sdl/sdl_update.h"
#include "rekit/player_files.h"

namespace sdlfe::games {

int update_wait_seconds() {
  const char* e = sdlfe::family::sdl_env("LAUNCHER_UPDATE_WAIT");
  const int s = e && *e ? std::atoi(e) : 0;
  return s > 0 && s < 600 ? s : 600;
}

core::FileWork file_work() {
  core::FileWork w;
  w.install_release = [](const std::string& root, u::Game g, const u::Release& r, const Progress& p, const Meter* m, bool folder) {
    return install_release(root, g, r, p, m, folder);
  };
  w.install_when = [](const std::string& root, u::Game g, const u::Release& r, const Progress& p, const std::function<bool()>& may_put) {
    return install_release(root, g, r, p, nullptr, true, may_put);
  };
  w.installed = [](const std::string& root, u::Game g) { return installed(root, g, nullptr, nullptr); };
  w.check_file = check_file;
  w.install_file = install_file;
  w.fetch_update_file = [](u::Game g, const u::Release& r, const Progress& p, const Meter* m, bool setup) {
    std::shared_ptr<UpdateFile> file = fetch_update_file(g, r, p, setup ? setup_asset(g, r) : nullptr, m);
    return core::Fetched{file->path, file->words, file->cancelled, file->args(), file};
  };
  w.ask_update = [](const std::string& bin, u::Game g, const std::string& tag, const std::vector<std::string>& more, const Progress& p, std::atomic<bool>* by_itself) {
    return ask_update(bin, g, tag, more, p, update_wait_seconds(), by_itself);
  };
  w.run_setup = [](const core::Fetched& file, u::Game g, const std::string& tag, const std::string& bin, const SetupCopy& copy, const Progress& p, std::atomic<bool>* by_itself) {
    return run_setup(static_cast<UpdateFile*>(file.keep.get()), g, tag, bin, copy, p, by_itself);
  };
  w.ask_uninstall = [](const std::string& bin, u::Game g, const std::vector<std::string>& more, const Progress& p, std::atomic<bool>* by_itself) {
    return ask_uninstall(bin, g, more, p, update_wait_seconds(), by_itself);
  };
  w.uninstall = uninstall;
  w.remove_game_files = [](const std::string& install, int* kept, std::string* why) { return rekit::remove_install(install, kInstallMark, kept, why); };
  w.removable = [](const std::string& install) {
    std::error_code ec;
    return std::filesystem::is_regular_file(std::filesystem::path(install) / kInstallMark, ec);
  };
  w.drop_folder_if_bare = drop_folder_if_bare;
  w.finish_move = finish_move;
  w.copy_dir = copy_dir;
  w.can_place = can_place;
  w.program_running = program_running;
  w.program_of_pick = program_of_pick;
  w.identify = [](const std::string& program, u::Game g) { return identify(program, g, true); };
  w.launchers_own = launchers_own;
  return w;
}

}  // namespace sdlfe::games
