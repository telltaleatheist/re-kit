#include "core/installs.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <thread>
#include <utility>

#include "rekit/folder_update.h"
#include "rekit/player_files.h"
#include "rekit/status.h"

namespace sdlfe::core {
namespace fs = std::filesystem;
namespace u = upgrades::update;

namespace {
std::string upper(std::string s) {
  for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return s;
}
Started refuse(const char* code, const std::string& words = "", bool good = false) { return {0, Refused{code, words, good}, ""}; }
Refused unfit() { return {"failed", "This launcher can't install or remove games: a part of it is missing. Download the launcher again."}; }
Refused busy() { return {"busy", "Wait until the work under way has ended."}; }
own::Result result_of(const games::Done& d) {
  own::Result r;
  r.ok = d.ok, r.cancelled = d.cancelled, r.summary = d.words;
  if (!d.ok && !d.cancelled) r.code = d.code;
  return r;
}

std::string folder_with(const std::string& program) { return fs::u8path(program).parent_path().u8string(); }

// On a job's thread, before files go into a game's folder. Another launcher is kept off by its lock; a game that runs all
// the same (one whose launcher was closed, one started from its icon) and a game that updates itself know of none.
constexpr int kStatusMs = 2000;
bool runs_on(const FileWork& files, const std::string& bin) {  // given a moment: another launcher asks its status now and then
  if (bin.empty()) return false;
  for (int k = 0; files.program_running(bin); ++k, std::this_thread::sleep_for(std::chrono::milliseconds(100)))
    if (k * 100 >= kStatusMs) return true;
  return false;
}
std::string runs_words(const std::string& name) { return name + " is running. Close it and try again."; }
// Its own update (rekit::FolderLock) under way in `dir`. `waits`: or prepared there for its next start, which would go
// over ours; asked where nothing after this puts such a one right first (the file code's mend).
std::string own_update_words(const std::string& dir, const std::string& name, bool waits, std::unique_ptr<rekit::FolderLock>* hold) {
  std::error_code ec;
  if (dir.empty() || !fs::is_directory(dir, ec)) return {};
  bool busy = false;
  *hold = rekit::FolderLock::take(dir, &busy);
  if (busy) return name + " is putting in an update of its own. Try again in a moment.";
  if (waits && fs::exists(fs::path(dir) / rekit::kUpdateStage / rekit::kUpdateJournal, ec)) return hold->reset(), name + " has an update of its own to finish. Try again.";
  return {};
}
}  // namespace

games::Meter meter(Job* j) {
  return {[j](uint64_t g) { j->got = g, j->phase = 1; }, [j] { j->phase = 2; }, [j] { j->phase = 3; }};
}

std::vector<std::string> FileWork::missing() const {
  std::vector<std::string> none;
  const auto look = [&](const char* name, bool set) {
    if (!set) none.push_back(name);
  };
#define LOOK(f) look(#f, static_cast<bool>(f))
  LOOK(install_release), LOOK(installed), LOOK(check_file), LOOK(install_file), LOOK(fetch_update_file), LOOK(ask_update), LOOK(run_setup), LOOK(ask_uninstall), LOOK(uninstall);
  LOOK(remove_game_files), LOOK(removable), LOOK(drop_folder_if_bare), LOOK(finish_move), LOOK(copy_dir), LOOK(can_place), LOOK(program_running);
  LOOK(program_of_pick), LOOK(identify), LOOK(launchers_own);
  return none;
}

std::vector<std::string> InstallEvents::missing() const {
  std::vector<std::string> none;
  const auto look = [&](const char* name, bool set) {
    if (!set) none.push_back(name);
  };
  LOOK(about), LOOK(running), LOOK(comes_by_itself), LOOK(answer_needed), LOOK(files_will_change), LOOK(work_begins), LOOK(keep), LOOK(keep_entry), LOOK(look_again);
  LOOK(install_ended), LOOK(list_may_be_newer), LOOK(counted), LOOK(game_is_in), LOOK(new_game_goes_on), LOOK(goes_on), LOOK(file_checked), LOOK(game_files_gone);
  LOOK(uninstall_ended), LOOK(ended_by_itself);
#undef LOOK
  return none;
}

Installs::Installs(Games* games, Jobs* jobs, FileWork files, InstallEvents events)
    : games_(games), jobs_(jobs), files_(std::move(files)), on_(std::move(events)), missing_(files_.missing()) {
  for (std::string& n : on_.missing()) missing_.push_back(std::move(n));
}

Started Installs::install(int game, const std::optional<Where>& given) {
  if (!missing_.empty()) return {0, unfit(), ""};
  if (game < 0) return refuse("bad_input");
  if (jobs_->now()) return refuse("busy");
  About a = on_.about(game);
  if (!a.newer) return refuse("no_release");
  if (on_.comes_by_itself(game)) return refuse("busy", a.name + " is updating in the background.", true);
  if (const auto runs = on_.running(game)) {  // never under a running game; begun when it exits
    waits_[game] = true;
    const std::string words = *runs + " updates when it closes.";
    std::printf(REKIT_LOG "launcher: %s\n", words.c_str());
    return {0, std::nullopt, words};
  }
  if ((*games_)[game].checking) on_.answer_needed(game), a = on_.about(game);  // just linked or put in: whether it updates itself is its answer
  const Game& at = (*games_)[game];
  const bool update = !at.bin.empty();
  // A linked copy (its Setup's, one the player unpacked) whose status says it answers --update (re-setup-kit G3,
  // 2026-11-28): updated in place by the game itself, which checks the tag and counts it; else, as before, the
  // release goes into the launcher's folder and takes over from it.
  // Its own copy too when the game takes those (BT-99, "update": 2): the game rewrites the launcher's record.
  const bool asks = update && at.known &&
                    (at.source == Game::kLinked ? at.status.update >= rekit::kServedUpdate
                                                : at.source == Game::kOwnCopy && at.status.update >= rekit::kServedUpdateLauncherCopy);
  const bool setup = update && !asks && a.setup;  // BT-223: its own Setup, into the same folder
  std::vector<LockHold> held;
  if (const auto no = jobs_->claim(game, update ? Locks::kUpdated : Locks::kInstalled, &held, true)) return {0, no, ""};
  Job& job = jobs_->begin(Job::kGameInstall, game);
  job.locks = std::move(held);
  auto done = std::make_shared<games::Done>();
  done->game = a.id;  // also when nothing got as far as its files
  std::optional<Where> placed = given;
  if (placed && placed->game != game) placed.reset();
  job.end = [this, w = Work{game, asks || setup, asks ? "" : update ? "update" : "install", update && !asks ? at.tag() : std::string(),
                            asks ? std::string() : a.release.tag, placed, done}](const Job::Ended& e) { ended(e, w); };
  // Into the game's folder L (2026-11-28): the picked one, else the family folder's. An older launcher's copy elsewhere
  // (<games>/<key>, <L>/<key>) is updated where it is only while L can't take the new one; else it goes once the new
  // copy in L answers (finish_move).
  std::string root = placed ? (placed->folder.empty() ? at.family : placed->folder) : a.place, why, older;
  bool folder = !root.empty();
  if (at.has_own && !asks && !setup) {
    if (const std::string is_at = files_.copy_dir(a.root, a.id); is_at != root) {
      if (folder && files_.can_place(root, a.id, &why)) {
        older = is_at;
        std::printf(REKIT_LOG "launcher: games: %s: the update goes into %s; the copy at %s then goes\n", a.key.c_str(), root.c_str(), is_at.c_str());
      } else {
        std::printf(REKIT_LOG "launcher: games: %s: %s, so the update stays in %s\n", a.key.c_str(), folder ? why.c_str() : "no game's folder", is_at.c_str());
        root = a.root, folder = files_.copy_dir(root, a.id) == root;
      }
    }
  }
  if (root.empty()) root = a.games_root, folder = false;
  // A copy put there by hand: never written over; said before a download (BT-223).
  std::string by_hand;
  if (at.source == Game::kLinked && !asks && !setup && folder && a.in_place && !files_.can_place(root, a.id, &why)) {
    by_hand = "Nothing was changed: the launcher didn't install this copy of " + a.name +
              ". Put the new version in its folder yourself, or move the copy elsewhere and press DOWNLOAD.";
    std::printf(REKIT_LOG "launcher: games: %s: not updated: %s\n", a.key.c_str(), why.c_str());
  }
  on_.work_begins(game, update);
  job.job_key = "game:" + a.key;
  if (asks) std::printf(REKIT_LOG "launcher: games: %s: the %s copy updates itself (its status serves --update)\n", a.key.c_str(), at.source == Game::kLinked ? "linked" : "launcher's");
  const std::string bin = asks || setup ? at.bin : std::string();
  const std::string runs = asks || setup || at.source == Game::kOwnCopy ? at.bin : std::string();  // the program in the folder it changes
  job.start(upper((update ? "UPDATING " : "DOWNLOADING ") + a.name),
            [files = files_, a, done, w = &job, asks, setup, bin, runs, root, folder, older, by_hand, ending = hold(job, game)](const own::ProgressFn& f) {
    if (!ending.wait(kAskEndMs)) return done->words = a.stuck, result_of(*done);
    const games::Meter m = meter(w);
    const auto progress = [&](double x, const std::string& words) { return f(own::Progress{words, x, ""}); };
    std::unique_ptr<rekit::FolderLock> own;
    std::string no;
    bool late = false;  // a CANCEL once it was unpacked, before its files went in
    if (runs_on(files, runs)) return done->words = "Nothing was changed: " + runs_words(a.name), result_of(*done);
    if (asks) {  // from the launcher's download (BT-151)
      const auto got = files.fetch_update_file(a.id, a.release, [&](double x, const std::string& words) { return progress(x * 0.5, words); }, nullptr, false, folder_with(bin));
      std::vector<std::string> with = a.args;
      for (const std::string& arg : got.args) with.push_back(arg);
      if (got.cancelled) done->cancelled = true, done->words = "Canceled.";
      else if (got.path.empty() && !got.code.empty()) done->words = got.words, done->code = got.code;  // the game's own download would only fill the disk
      else if (runs_on(files, runs)) done->words = "Nothing was changed: " + runs_words(a.name);
      else *done = files.ask_update(bin, a.id, a.release.tag, with, progress, &w->by_itself);
    } else if (!by_hand.empty()) {
      done->words = by_hand;
    } else if (setup) {
      const auto got = files.fetch_update_file(a.id, a.release, progress, &m, true, folder_with(bin));
      if (got.cancelled) done->cancelled = true, done->words = "Canceled.";
      else if (got.path.empty()) done->words = got.words, done->code = got.code;
      else if (runs_on(files, runs)) done->words = "Nothing was changed: " + runs_words(a.name);
      else *done = files.run_setup(got, a.id, a.release.tag, bin, a.setup, progress, &w->by_itself);
    } else {
      *done = files.install_release(root, a.id, a.release, progress, &m, folder, [&] {
        no = runs_on(files, runs) ? runs_words(a.name) : own_update_words(folder ? root : (fs::path(root) / a.key).string(), a.name, true, &own);
        return no.empty() && !(late = !w->go_in());
      });
      own.reset();
      if (!no.empty()) done->ok = done->cancelled = false, done->words = "Nothing was changed: " + no;
      if (late) done->words = "Canceled. Nothing was installed.";
    }
    if (done->ok && !older.empty()) done->moved = files.finish_move(root, a.id, older, a.repoint);
    return result_of(*done);
  });
  return {job.id, std::nullopt, ""};
}

// An install or update done (docs/launcher.md, Games on demand): in use at once, or why not on the status line.
void Installs::ended(const Job::Ended& e, const Work& w) {
  const own::Result& r = e.r;
  const games::Done& d = *w.done;
  const int g = static_cast<int>(d.game);
  const bool file = w.count == "file";
  if (e.closing) {  // a copy that updated itself: as it says at the next start
    if (!w.itself) on_.game_is_in(d, w.placed, file, true);
    return;
  }
  on_.install_ended(r);
  if (r.ok) on_.list_may_be_newer();
  // An UPDATE or a DOWNLOAD, installed and checked (docs/launcher.md, Counts); a file's below, its game known then.
  if (r.ok && w.game == g && !w.to.empty() && !w.count.empty() && !file)
    on_.counted({w.count, on_.about(g).key, u::game_version(w.from), u::game_version(w.to), d.github ? "github" : "mirror"});
  if (w.itself) {  // the game's own: its linked copy read again (version, card)
    on_.look_again(g);
    return on_.goes_on(r);
  }
  if (r.ok) {
    const bool first = !(*games_)[g].has_own && w.game == g;  // a card's DOWNLOAD: not an UPDATE, not a file of the player's
    on_.game_is_in(d, w.placed, file, false);
    if (file)  // INSTALL FROM A FILE: the player downloaded it, so src=none; the version its record names
      on_.counted({"install", on_.about(g).key, "", u::game_version((*games_)[g].tag()), "none"});
    if (first && on_.new_game_goes_on(g)) return;  // its original files first; the queue after them
  }
  on_.goes_on(r);
}

// BT-136 (docs/launcher.md, Updates on their own). A copy that takes updates itself ("update": 2, BT-99) does it once
// closed, from the launcher's download (BT-151).
Started Installs::update_by_itself(int game) {
  if (!missing_.empty()) return {0, unfit(), ""};
  if (game < 0) return refuse("bad_input");
  if (jobs_->now(Job::kBackground) || changing(game)) return refuse("busy");
  const About a = on_.about(game);
  const Game& at = (*games_)[game];
  if (!a.newer || !at.has_own || at.source != Game::kOwnCopy) return refuse("no_release");
  const bool asks = at.known && at.status.update >= rekit::kServedUpdateLauncherCopy;
  const std::string from = u::game_version(at.tag()), to = u::game_version(a.release.tag);
  LockGot comes;  // its download alone: the game is only taken when its files go in (Jobs::give)
  if (Locks* l = jobs_->locks()) comes = l->download(a.key);
  if (comes.refused) return {0, jobs_->taken(game, comes), ""};
  Job& job = jobs_->begin(Job::kGameInstall, game, Job::kBackground);
  job.locks.push_back(std::move(comes.hold));
  auto done = std::make_shared<games::Done>();
  job.end = [this, game, key = a.key, asks, from, to, done, w = &job](const Job::Ended& e) {
    if (e.closing || (e.taken && !e.r.ok && !w->by_itself)) return;
    std::printf(REKIT_LOG "launcher: games: %s: background update: %s\n", key.c_str(), e.r.summary.c_str());
    if (e.taken && !e.r.ok) return on_.look_again(game);  // its helper has it, and nobody waits for that
    if (!e.r.ok) return e.r.cancelled ? void() : on_.ended_by_itself(game, false, from, to, e.r);
    // Taken over, it went in all the same; the player's work may have changed the game since, so it is read again.
    if (asks || e.taken) on_.look_again(game);
    else on_.game_is_in(*done, std::nullopt, false, false);
    if (!asks) on_.counted({"update", key, from, to, done->github ? "github" : "mirror"});  // else the game counted itself
    if (!e.taken) on_.ended_by_itself(game, true, from, to, e.r);
  };
  std::printf(REKIT_LOG "launcher: games: %s: %s downloads in the background (%s)\n", a.key.c_str(), a.release.tag.c_str(),
              asks ? "the game updates itself once it is closed" : "put in place once it is closed");
  job.start("UPDATING " + upper(a.name), [files = files_, a, done, w = &job, asks, bin = at.bin](const own::ProgressFn& f) {
    Job::Put put = Job::kStopped;
    std::unique_ptr<rekit::FolderLock> own;
    std::string no;
    const auto may_put = [&] {
      put = w->wait_to_put([&] { return !files.installed(a.place, a.id) ? Job::kGone : !bin.empty() && files.program_running(bin) ? Job::kRuns : Job::kClosed; },
                           [&] { std::printf(REKIT_LOG "launcher: games: %s: its update waits for the game to be closed\n", a.key.c_str()); });
      if (put == Job::kGo && !asks) no = own_update_words(a.place, a.name, true, &own);  // one that updates itself takes that lock itself
      return put == Job::kGo && no.empty();
    };
    const auto progress = [&](double x, const std::string&) { return f(own::Progress{"", x, ""}); };
    if (asks) {
      const Fetched got = files.fetch_update_file(a.id, a.release, progress, nullptr, false, folder_with(bin));
      std::vector<std::string> with = a.args;
      for (const std::string& arg : got.args) with.push_back(arg);
      if (!got.cancelled && got.path.empty() && !got.code.empty()) done->words = got.words, done->code = got.code;
      else if (got.cancelled || !may_put()) done->cancelled = true, done->words = "the launcher closed first";
      else *done = files.ask_update(bin, a.id, a.release.tag, with, [&](double, const std::string&) { return !w->cancel || w->see_out; }, &w->by_itself);
    } else {
      *done = files.install_release(a.place, a.id, a.release, progress, nullptr, true, may_put);
      own.reset();
    }
    if (!no.empty()) done->cancelled = false, done->words = "Nothing was changed: " + no;
    done->game = a.id;
    if (put == Job::kStuck) done->cancelled = false, done->words = a.stuck;
    if (put == Job::kNoGame) done->words = "the game has gone, so nothing was put in place";
    return result_of(*done);
  });
  return {job.id, std::nullopt, ""};
}

// UNINSTALL: the launcher's copy (only its marked folder), and, when asked and allowed, its game files.
Started Installs::uninstall(const UninstallAsk& ask) {
  const int i = ask.game;
  if (!missing_.empty()) return {0, unfit(), ""};
  if (i < 0) return refuse("bad_input");
  if (jobs_->now()) return refuse("busy");
  if (!(*games_)[i].has_own) return refuse("no_uninstaller");
  if ((*games_)[i].checking) on_.answer_needed(i);  // whether it removes itself is its answer
  const Game& at = (*games_)[i];
  const About a = on_.about(i);
  std::vector<LockHold> held;
  if (const auto no = jobs_->claim(i, Locks::kRemoved, &held)) return {0, no, ""};
  Job& job = jobs_->begin(Job::kUninstall, i);
  job.locks = std::move(held);
  job.end = [this, i, with_files = !ask.files.empty()](const Job::Ended& e) {
    if (with_files && e.r.ok) on_.game_files_gone(i);  // no longer named as the ones in use
    if (e.closing) return;
    if (e.r.ok) drop_waiting(i, "the game was uninstalled");
    on_.look_again(i);
    on_.uninstall_ended(i, e.r);
  };
  // The launcher's copy of a game that removes itself (BT-99, "uninstall": 1): asked, its saves kept.
  const bool asks = at.source == Game::kOwnCopy && at.known && at.status.uninstall >= rekit::kServedUninstall;
  if (asks) std::printf(REKIT_LOG "launcher: games: %s: the launcher's copy removes itself (its status serves --uninstall)\n", a.key.c_str());
  const auto stop = on_.files_will_change(i);  // else it would put the game back
  job.start(upper("UNINSTALLING " + a.name), [files = files_, a, fdir = ask.files, asks, bin = at.bin, stop, w = &job,
                                               ending = hold(job, i)](const own::ProgressFn& f) {
    own::Result res;
    if (!ending.wait(kAskEndMs)) return res.summary = a.stuck, res;
    if (stop && !stop(f)) return res.cancelled = true, res.summary = "Canceled. Nothing was removed.", res;
    // Never under a running game started elsewhere (BT-175): a running program can be moved, on Windows too.
    if (runs_on(files, bin)) return res.summary = "Nothing was removed: " + runs_words(a.name), res;
    if (std::unique_ptr<rekit::FolderLock> own; !asks)
      if (const std::string no = own_update_words(a.root, a.name, false, &own); !no.empty()) return res.summary = "Nothing was removed: " + no, res;
    std::string error;
    f(own::Progress{"Removing the game", 0.2, ""});
    if (asks) {
      const games::Done d = files.ask_uninstall(bin, a.id, a.args, [&](double x, const std::string& say) { return f(own::Progress{say, x, ""}); }, &w->by_itself);
      if (!d.ok) return res.cancelled = d.cancelled, res.summary = "Nothing was removed: " + d.words, res;
      files.drop_folder_if_bare(a.root);
    } else if (!files.uninstall(a.root, a.id, &error)) {
      return res.summary = "Nothing was removed: " + error + ".", res;
    }
    int kept = 0;
    if (!fdir.empty()) {
      f(own::Progress{"Removing the game files", 0.5, ""});
      if (!files.removable(fdir))  // asked again at the removal
        return res.summary = "The game was removed; its game files were left alone: " + fdir, res;
      std::string why;  // only the game's go (BT-193)
      if (!files.remove_game_files(fdir, &kept, &why))
        return res.summary = "The game was removed; its game files could not be (" + why + "): " + fdir, res;
      files.drop_folder_if_bare(fs::path(fdir).parent_path().string());  // L with nothing left in it (2026-11-28)
    }
    res.ok = true;
    res.summary = a.name + (fdir.empty() ? " was uninstalled." : " was uninstalled, with its game files.") + " Your " + a.saves + ", settings and mods are kept.";
    if (kept) res.summary += " Files that weren't the game's are in " + (fs::path(fdir).parent_path() / rekit::kKeptFolder).make_preferred().string();
    return res;
  });
  return {job.id, std::nullopt, ""};
}

Started Installs::check_file(const FilePicked& file) {
  if (!missing_.empty()) return {0, unfit(), ""};
  if (jobs_->now()) return {0, busy(), ""};
  if (file.path.empty()) return refuse("bad_input");
  Job& job = jobs_->begin(Job::kGameFileCheck);
  auto check = std::make_shared<games::FileCheck>();
  job.end = [this, check, file](const Job::Ended& e) {
    if (e.closing) return;
    FilePicked checked = file;
    checked.sha256 = check->sha256;
    on_.file_checked(checked, *check);
  };
  job.start("CHECKING THE FILE", [files = files_, path = file.path, check](const own::ProgressFn& f) {
    f(own::Progress{"Checking " + fs::path(path).filename().string(), 0.5, ""});
    *check = files.check_file(path);
    own::Result r;
    r.ok = check->kind != games::FileCheck::kMismatch, r.summary = check->words;
    return r;
  });
  return {job.id, std::nullopt, ""};
}

Started Installs::install_file(const FilePicked& file, const std::optional<Where>& placed, const std::string& games_root, std::vector<std::string> folders) {
  if (!missing_.empty()) return {0, unfit(), ""};
  if (jobs_->now()) return refuse("busy");
  if (file.path.empty()) return refuse("bad_input");
  Job& job = jobs_->begin(Job::kGameInstall);
  auto done = std::make_shared<games::Done>();
  // BT-117: the folder LOCATE's install was given, for its page's game; unpacked inside it (one disk for the move)
  std::string stage;
  if (placed && !placed->folder.empty() && static_cast<size_t>(placed->game) < folders.size()) folders[static_cast<size_t>(placed->game)] = stage = placed->folder;
  auto held = std::make_shared<std::vector<LockHold>>();
  job.end = [this, held, w = Work{-1, false, "file", "", "", placed, done}](const Job::Ended& e) { ended(e, w); };
  const std::string stuck = on_.about(-1).stuck;
  const auto stop = on_.files_will_change(-1);  // the file may be the same game's (BT-174)
  // Which game's it is shows once it is unpacked: its lock is taken then, and goes with the job.
  struct Of {
    About about;
    std::string bin;
  };
  std::vector<Of> of;
  for (int i = 0; i < static_cast<int>(folders.size()); ++i) of.push_back({on_.about(i), (*games_)[i].source == Game::kOwnCopy ? (*games_)[i].bin : std::string()});
  job.start("INSTALLING FROM A FILE", [w = &job, files = files_, jobs = jobs_, of = std::move(of), held, done, games_root, file, folders = std::move(folders), stage, placed_at = placed ? placed->game : -1, stuck, stop, ending = hold(job, -1)](const own::ProgressFn& f) {
    if (!ending.wait(kAskEndMs)) return done->words = stuck, result_of(*done);
    if (stop && !stop(f)) return done->cancelled = true, done->words = "Canceled. Nothing was installed.", result_of(*done);
    bool late = false;
    const auto folder_of = [&](u::Game g) { return static_cast<size_t>(g) < folders.size() ? folders[static_cast<size_t>(g)] : std::string(); };
    *done = files.install_file(games_root, folder_of, file.path, file.sha256, [&](double x, const std::string& say) { return f(own::Progress{say, x, ""}); }, stage, [&](u::Game g) -> std::string {
      const int i = static_cast<int>(g);
      const auto stopped = [&] { return w->go_in() ? "" : (late = true, "Canceled. Nothing was installed."); };
      if (i < 0 || i >= static_cast<int>(of.size())) return stopped();
      if (const auto no = jobs->claim(i, Locks::kInstalled, held.get())) return "Nothing was installed: " + no->words;
      if (runs_on(files, of[i].bin)) return "Nothing was installed: " + runs_words(of[i].about.name);
      std::unique_ptr<rekit::FolderLock> own;  // let go of again: the install takes it itself when there is one to put right
      const std::string no = own_update_words(folder_of(g), of[i].about.name, false, &own);
      return no.empty() ? stopped() : "Nothing was installed: " + no;
    });
    done->cancelled = done->cancelled || late;
    // An older launcher's copy in the games folder goes as an update's would.
    if (const int i = static_cast<int>(done->game); done->ok && i >= 0 && i < static_cast<int>(of.size()) && i != placed_at) {
      const std::string root = folder_of(done->game), older = files.copy_dir(games_root, done->game);
      if (!root.empty() && files.copy_dir(root, done->game) == root && older != games_root) done->moved = files.finish_move(root, done->game, older, of[static_cast<size_t>(i)].about.repoint);
    }
    return result_of(*done);
  });
  return {job.id, std::nullopt, ""};
}

std::optional<Refused> Installs::locate(int game, const std::string& pick, std::string* version) {
  if (!missing_.empty()) return unfit();
  if (changing(game)) return busy();
  const About a = on_.about(game);
  const std::string prog = files_.program_of_pick(pick, a.id);
  const std::string v = prog.empty() ? std::string() : files_.identify(prog, a.id);
  std::printf(REKIT_LOG "launcher: games: %s: link %s: %s\n", a.key.c_str(), pick.c_str(), v.empty() ? "not this game" : (prog + " " + v).c_str());
  if (v.empty()) return Refused{"not_this_game", "That isn't the rebuilt " + a.name + ". For your own copy of the original game, use GAME FILES."};
  if (files_.launchers_own(prog)) return Refused{"launchers_own", "That is a copy the launcher installed: there is nothing to link.", true};
  on_.keep("link_" + a.key, prog), on_.keep("unlinked_" + a.key, "");
  on_.keep_entry(a.key);  // should a catalog drop it
  drop_waiting(game, "another copy was linked");
  on_.look_again(game);
  if (version) *version = u::game_version(v);
  return std::nullopt;
}

// The launcher forgets the copy (its folder is never touched) and does not link it again by itself.
std::optional<Refused> Installs::unlink(int game) {
  if (!missing_.empty()) return unfit();
  if (game < 0 || (*games_)[game].linked.empty()) return Refused{"bad_input", ""};
  if (changing(game)) return busy();
  const std::string key = on_.about(game).key, prog = (*games_)[game].linked;
  on_.keep("link_" + key, ""), on_.keep("unlinked_" + key, prog);
  drop_waiting(game, "its copy was unlinked");
  std::printf(REKIT_LOG "launcher: games: %s: unlinked %s\n", key.c_str(), prog.c_str());
  on_.look_again(game);
  return std::nullopt;
}

bool Installs::changing(int game) const {
  return jobs_->changing(game);
}

void Installs::drop_waiting(int game, const char* why) {
  if (!std::exchange(waits_[game], false)) return;
  std::printf(REKIT_LOG "launcher: games: %s: its waiting update is dropped: %s\n", on_.about(game).key.c_str(), why);
}

Installs::Turn Installs::turn(int game) {
  if (!waits_[game] || on_.running(game)) return kNotYet;
  std::error_code ec;  // never put back what the player took away; nothing else is made of it: a drive may be unplugged
  if (!fs::exists((*games_)[game].bin, ec)) return drop_waiting(game, "its program is not there"), kDropped;
  waits_[game] = false;
  return kNow;
}

}  // namespace sdlfe::core
