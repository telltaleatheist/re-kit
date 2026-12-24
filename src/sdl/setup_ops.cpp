#include "setup_ops.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>

#include "rekit/archive.h"
#include "rekit/game_folder.h"
#include "rekit/hash.h"
#include "rekit/manifest.h"
#include "rekit/own_file.h"
#include "rekit/player_files.h"
#include "rekit/sdl/setup_original.h"
#include "../narrow.h"

namespace fs = std::filesystem;

namespace rekit::sdl::detail {
namespace {

std::string lower(std::string s) {
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}
bool has_disc_clue(const SourceRules& r) {
  return std::any_of(r.clues.begin(), r.clues.end(), [](const Clue& c) { return c.kind == Clue::kDisc; });
}

// What the game's find hook makes of `path`: a copy of the game, or nothing.
Found hook_find(const Game& g, const std::string& path) {
  Found f;
  try {
    if (!g.find || !g.find(path, &f)) f = Found{};
  } catch (...) {
    f = Found{};
  }
  if (f.game != g.id) f = Found{};
  if (f.kind != Found::kNothing && f.path.empty()) f.path = path;
  return f;
}

// The files in an install's "kept files" (rekit/player_files.h).
size_t kept_files(const std::string& out) {
  std::vector<fs::path> files, folders;
  keep::walk(fs::path(out) / kKeptFolder, &files, &folders);
  return files.size();
}

bool in_archive(const Found& f) {
  return std::any_of(f.steps.begin(), f.steps.end(), [](const Step& s) { return s.kind == Step::kArchive; }) || (!f.on_disk && !f.steps.empty());
}

// Whether `file` is where the kit or the launcher deletes: a download's folder, the install, the user folder (an
// uninstall with its saves) or the program's own (an update). Never read in place there.
bool cleared_place(const std::string& file, const SetupOptions& o) {
  std::error_code ec;
  const fs::path in = fs::path(file).parent_path();
  for (const char* mark : {kOriginalMark, "rebuild-original-download.txt"})  // the kit's, the launcher's (sdl_games.h)
    if (fs::exists(in / mark, ec)) return true;
  const fs::path at = fs::weakly_canonical(file, ec);
  for (const std::string& dir : {o.default_out, o.user_folder, o.program_dir}) {
    if (dir.empty()) continue;  // no default_out; the other two are asked for by in_place_dir
    const fs::path rel = at.lexically_relative(fs::weakly_canonical(dir, ec));
    if (!rel.empty() && *rel.begin() != fs::path("..")) return true;
  }
  return false;
}

#if defined(__APPLE__)
// In a folder macOS guards: Downloads, the Desktop, Documents, or another drive.
bool mac_guards(const std::string& file) {
  const char* h = std::getenv("HOME");
  for (const char* d : {"Downloads", "Desktop", "Documents"})
    if (h && *h && file.rfind(std::string(h) + "/" + d + "/", 0) == 0) return true;
  return file.rfind("/Volumes/", 0) == 0;
}
#endif

}  // namespace

std::string what_to_pick(const Game& g) {
  if (!g.pick_words.empty()) return g.pick_words;
  if (!g.file_list.folders && g.program.empty() && !has_disc_clue(g.rules))
    return archives_supported() ? "the game's file, or a download holding it" : "the game's file";
  const std::string program = g.program.empty() ? "its program" : g.program;
  std::string s = has_disc_clue(g.rules) ? "a disc image, " : "";
  if (archives_supported()) s += "a download, ";
  return s + "or " + program;
}

std::string find_words(const Game& g) {
  const bool discs = has_disc_clue(g.rules), downloads = archives_supported();
  std::string show = discs ? (downloads ? "your disc, a disc image or download (.iso, .cue, .zip), or the folder where it is installed"
                                        : "your disc, a disc image (.iso, .cue), or the folder where it is installed")
                           : (downloads ? "a download (.zip, .7z) or the folder where it is installed" : "the folder where it is installed");
  if (!g.file_list.folders)
    show = discs ? (downloads ? "your disc, or a disc image or download (.iso, .cue, .zip)" : "your disc, or a disc image (.iso, .cue)")
                 : (downloads ? "the game's file, or a download holding it (.zip, .7z)" : "the game's file");
  if (!g.find_show.empty()) show = g.find_show;
  // Public words name no "we" or "us" (2026-11-27).
  if (g.file_in_place)
    return g.title + " needs your own copy of the game. Pick " + show + ". A plain game file is used where it is and never changed, so keep it there" +
           (downloads ? "; one inside a download is unpacked into your user folder." : ".");
  return g.title + " needs your own copy of the game. Pick " + show +
         ". What the game needs is copied into your user folder; your own copy is left untouched.";
}

std::string own_words(const Game& g) {
  return "Pick " + what_to_pick(g) + (g.file_list.folders ? ", or the folder it is installed in." : ".");
}

bool offers_download(const Game& g) { return !g.original_catalogs.empty() && !g.original_key.empty() && !g.catalog_keys.empty(); }

std::string found_words(const Game& g, const Found& f) {
  if (g.describe) return g.describe(f);
  if (f.kind == Found::kDisc) return "The " + g.title + " disc.";
  return "An installed copy of " + g.title + (f.version.empty() ? std::string() : ", version " + f.version) + ".";
}

std::string megabytes(uint64_t bytes) {
  char buf[32];
  const double mb = static_cast<double>(bytes) / 1e6;
  if (mb < 1) std::snprintf(buf, sizeof buf, "%.0f KB", static_cast<double>(bytes) / 1e3);
  else std::snprintf(buf, sizeof buf, mb < 10 ? "%.1f MB" : "%.0f MB", mb);
  return buf;
}

std::string find_sub(const Game& g) {
  const std::string program = g.program.empty() ? "the game's program" : g.program;
  if (g.find_sub.empty() && !g.file_list.folders)
    return has_disc_clue(g.rules) ? "A disc image or a download (.zip .iso)" : archives_supported() ? "The game's file, or a download (.zip)" : "The game's file";
  return !g.find_sub.empty()      ? g.find_sub
         : has_disc_clue(g.rules) ? "A disc image, a download (.zip .iso), or " + program + " in an installed copy"
         : archives_supported()   ? "A download (.zip), or " + program + " in an installed copy"
                                  : program + " in an installed copy";
}

bool looks_in_downloads(const Game& g) {
  return g.hints.scan_downloads && (has_disc_clue(g.rules) || !g.hints.endings.empty() || (archives_supported() && !g.hints.known_files.empty()));
}

ListFilter list_filter(const Game& g, bool folder, bool need) {
  ListFilter f;
  f.folders_only = folder;
  if (folder || (!need && g.find && g.file_list.extensions.empty())) return f;
  for (std::string e : g.file_list.extensions) f.endings.push_back(lower(e.rfind('.', 0) == 0 ? e : "." + e));
  if (need || has_disc_clue(g.rules)) f.endings.insert(f.endings.end(), {".iso", ".cue", ".bin", ".img", ".nrg"});
  if (archives_supported()) f.endings.insert(f.endings.end(), {".zip", ".7z", ".rar", ".tar", ".tgz", ".txz", ".gz", ".xz"});
  if (need) return f;
  if (!g.program.empty()) f.names.push_back(lower(g.program));
  for (const std::string& p : g.rules.programs) f.names.push_back(lower(p));
  for (const SearchHints::KnownFile& k : g.hints.known_files)
    if (!k.name.empty()) f.names.push_back(lower(k.name));
  return f;
}

std::string search_copy(const Game& g, const std::string& program_dir, const std::string& user_folder, Found* found) {
  if (g.file_in_place)
    if (const OwnFile f = own_file(user_folder); f.state == OwnFile::kReady) return f.path;
  if (g.search) return g.search();
  for (const std::string& place : install_candidates(g.hints, program_dir)) {
    const Found f = find_source(place, g.rules);
    if (f.kind != Found::kNothing && f.game == g.id) return place;
  }
  // No installed copy: a disc in a drive, then a disc image or download in Downloads, the Desktop or Documents,
  // named by the hints' file names and sizes alone (search.h). Only what could be found is looked for: a disc clue,
  // or known files an archive reader can open (BT-103: on the Mac a look in Downloads asks the player).
  const auto ours = [&g, found](const std::string& place) {
    const Found f = find_source(place, g.rules);
    if (f.kind == Found::kNothing || f.game != g.id) return false;
    if (found && f.unpacked) *found = f;
    return true;
  };
  if (g.hints.scan_drives && has_disc_clue(g.rules))
    for (const std::string& place : disc_drive_candidates())
      if (ours(place)) return place;
  SearchHints hints = g.hints;
  hints.scan_usb = hints.scan_usb || g.file_list.on;
  return looks_in_downloads(g) ? find_download(hints, ours) : std::string();
}

void pick_source(const Game& g, const std::string& path, std::string* source, std::string* file) {
  *source = path, file->clear();
  std::error_code ec;
  if (!fs::is_regular_file(path, ec)) return;
  const std::string name = lower(fs::path(path).filename().string());
  const bool program = std::find(g.rules.programs.begin(), g.rules.programs.end(), name) != g.rules.programs.end();
  const bool image = name.size() > 4 && (name.compare(name.size() - 4, 4, ".iso") == 0 || name.compare(name.size() - 4, 4, ".cue") == 0 ||
                                         name.compare(name.size() - 4, 4, ".bin") == 0 || name.compare(name.size() - 4, 4, ".img") == 0 ||
                                         name.compare(name.size() - 4, 4, ".nrg") == 0);
  if (program || image || archive_name(name)) return;
  // A dump a module reads: itself, not the best one in its folder (which on the Mac could bring macOS's question).
  for (const std::string& e : g.rules.reader_extensions)
    if (name.size() > e.size() && name.compare(name.size() - e.size(), e.size(), e) == 0) return;
  *source = fs::path(path).parent_path().string();  // find_source takes the recipe's programs as their folder already
  if (g.find) *file = path;
}

InstallResult look(const Game& g, const std::string& path, const std::string& file, Found* found, const ProgressFn& progress) {
  const std::string name = fs::path(file.empty() ? path : file).filename().string();
  *found = Found{};
  if (!file.empty()) *found = hook_find(g, file);
  if (found->kind == Found::kNothing) {
    *found = find_source(path, g.rules, [&](double at, const std::string& entry) {
      return progress(Progress{"Looking into " + (name.empty() ? path : name), at, entry});
    });
    if (g.find && !found->cancelled && (found->kind == Found::kNothing || found->game != g.id)) {
      const Found other = hook_find(g, path);
      if (other.kind != Found::kNothing) *found = other;
    }
  }
  InstallResult r;
  r.cancelled = found->cancelled;
  r.ok = found->kind != Found::kNothing && found->game == g.id;
  std::string known;  // the game's own words for what was picked
  if (!r.ok && !r.cancelled && g.recognise) {
    try {
      if (!file.empty()) known = g.recognise(file);
      if (known.empty()) known = g.recognise(path);
    } catch (...) {
      known.clear();
    }
  }
  if (!known.empty()) {
    r.summary = known;
  } else if (!r.ok && !r.cancelled) {
    r.summary = "No copy of " + g.title + " was found in " + (name.empty() ? path : name) + ".";
    const std::string why = found->detail.substr(0, found->detail.find('\n'));
    const size_t at = why.find_first_not_of(' ');
    if (at != std::string::npos) {
      r.summary += " " + why.substr(at);
      if (std::strchr(".!?", r.summary.back()) == nullptr) r.summary += ".";
    }
  }
  if (r.cancelled) r.summary = "Stopped. Nothing was changed.";
  return r;
}

std::string out_dir(const std::string& folder, const std::string& default_out) {
  return folder.empty() ? default_out : (fs::path(folder) / "install").make_preferred().string();
}

std::string in_place_dir(const Game& g, const Found& found, const std::string& folder, const SetupOptions& o, bool downloaded) {
  std::error_code ec;
  if (const std::string file = single_file(g, found); !file.empty())
    return downloaded || !folder.empty() || o.user_folder.empty() || o.program_dir.empty() || cleared_place(file, o) || (g.in_place && g.in_place(found).empty()) ? "" : file;
  if (found.kind != Found::kInstall) return "";
  if (found.on_disk && !o.default_out.empty() && fs::equivalent(found.path, o.default_out, ec)) return found.path;
  if (downloaded || !folder.empty() || !g.in_place) return "";
  return g.in_place(found);
}

std::string single_file(const Game& g, const Found& f) {
  if (!g.file_in_place || f.kind != Found::kDisc || !f.on_disk) return "";
  std::error_code ec;
  fs::path p(f.path);
  if (f.steps.size() == 1 && f.steps[0].kind == Step::kDump && fs::is_directory(p, ec)) p /= f.steps[0].entry;  // one in a picked folder
  else if (!f.steps.empty()) return "";
  if (lower(narrow_or(p.extension(), "")) == ".cue" || !fs::is_regular_file(p, ec)) return "";
  return p.make_preferred().string();
}

std::string file_words(const Game& g, const Found& f, const std::string& own) {
  if (!g.file_in_place) return "";
  if (own.empty()) return in_archive(f) ? " It is inside an archive, so it is unpacked and the game plays the unpacked file." : "";
  std::error_code ec;
  if (!fs::is_regular_file(own, ec)) return "";
  std::string s = " It is read where it is, never copied or changed. Keep it there: the game reads it each time you play.";
#if defined(__APPLE__)
  if (mac_guards(own)) s += " If macOS asks whether the game may read files there, allow it.";
#endif
  return s;
}

bool settle_own_file(const Game& g, const std::string& dir, const SetupOptions& o, std::string* why) {
  std::error_code ec;
  if (!g.file_in_place) return true;
  if (!dir.empty() && fs::is_regular_file(dir, ec)) return remember_own_file(o.user_folder, dir, why);
  forget_own_file(o.user_folder);
  return true;
}

InstallResult install(const Game& g, const Found& found, const std::string& folder, const SetupOptions& o, const ProgressFn& progress,
                      bool downloaded) {
  InstallResult r;
  std::string error;
  if (const std::string own = in_place_dir(g, found, folder, o, downloaded); !own.empty()) {
    if (!settle_own_file(g, own, o, &error)) return r.summary = "Nothing was set up: " + own + ": " + error, r;
    r.ok = true, r.install_dir = own;
    if (!single_file(g, found).empty()) return r.summary = g.title + " is set up." + file_words(g, found, own), r;
    r.summary = g.title + " is set up: your copy in " + own + " is played where it is. Nothing is copied or written into it.";
    return r;
  }
  if (!g.install) return r.summary = "Nothing was copied: this game cannot install from here.", r;
  if (!folder.empty() && !claim_game_folder(folder, g.folder_key, &error)) return r.summary = "Nothing was copied: " + error + ".", r;
  const std::string out = out_dir(folder, o.default_out);
  const size_t had = kept_files(out);
  r = g.install(found, out, g.media ? g.media(out, o.user_folder) : media_dir(out, o.user_folder), progress);
  if (r.ok && r.install_dir.empty()) r.install_dir = out;
  if (r.ok) settle_own_file(g, r.install_dir, o, &error);
  if (const size_t now = kept_files(out); r.ok && now > had)
    r.summary += " " + (now - had == 1 ? std::string("1 file of yours is") : std::to_string(now - had) + " files of yours are") +
                 " kept in " + (fs::path(out) / kKeptFolder).make_preferred().string() + ".";
  // The record CHECK MY FILES reads (manifest.h), in the folder this install made only. Without it the menu says it
  // has nothing to check against; the install stands either way.
  std::error_code ec;
  if (r.ok && fs::weakly_canonical(r.install_dir, ec) == fs::weakly_canonical(out, ec)) {
    std::string why;
    write_manifest(out, {}, [&progress](int, int, const std::string& path) {
      if (progress) progress({"Recording the files", 1.0, path});
      return true;
    }, &why);
    // Made from a source the game's own list names (a catalog's download, the launcher's or the setup's): recorded, so
    // another family game sharing it copies these files instead of downloading again (rekit/shared_original.h).
    if (!g.source_files.empty() && fs::is_regular_file(found.path, ec)) {
      const std::string sha = sha256_path_hex(fs::path(found.path));
      for (const SourceFiles& l : g.source_files)
        if (!sha.empty() && l.sha256 == sha) write_source_record(out, sha, l.name, "", &why);
    }
  }
  return r;
}

std::vector<std::string> shared_exclude(const SetupOptions& o, const std::string& out) {
  std::vector<std::string> ex = {o.in_use, out};
  if (!o.user_folder.empty()) ex.push_back((fs::path(o.user_folder) / "install").string());
  return ex;
}

InstallResult shared_copy(const Game& g, const std::vector<SourceFiles>& lists, const std::string& folder,
                          const SetupOptions& o, const ProgressFn& progress) {
  InstallResult r;
  std::string error;
  if (!folder.empty() && !claim_game_folder(folder, g.folder_key, &error)) return r.summary = error, r;
  const std::string out = out_dir(folder, o.default_out);
  const SourceRules rules = g.rules;
  const SharedCopy c = copy_shared_original(
      lists, g.folder_key, out, shared_exclude(o, out),
      [&rules](const std::string& dir, std::string* why) {
        if (find_source(dir, rules).kind != Found::kNothing) return true;
        return *why = "the copied files are not a copy the game reads", false;
      },
      [&progress](double x, const std::string& file) { return !progress || progress({"Copying the game files", x, file}); });
  r.ok = c.ok, r.cancelled = c.cancelled;
  r.summary = c.ok ? "copied from " + c.from : c.cancelled ? "Stopped. Nothing was changed." : c.why;
  if (c.ok) r.install_dir = out, settle_own_file(g, out, o, &error);
  return r;
}

}  // namespace rekit::sdl::detail
