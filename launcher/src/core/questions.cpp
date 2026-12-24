#include "core/questions.h"

#include <cctype>
#include <cstdio>
#include <filesystem>
#include <utility>

namespace sdlfe::core {

namespace {
using Choice = state::Question::Choice;

std::string caps(std::string s) {
  for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return s;
}
std::string preferred(const std::string& dir) { return std::filesystem::path(dir).make_preferred().string(); }

// One way on ("yes") and one back ("no").
state::Question two(const char* id, std::string title, std::vector<std::string> lines, const char* yes, const char* no) {
  state::Question q;
  q.id = id, q.title = std::move(title), q.lines = std::move(lines);
  q.choices = {{"yes", yes, "", false}, {"no", no, "", false}};
  q.start_on = "yes", q.back = "no";
  return q;
}
// Something is lost by it: the safe answer picked first.
state::Question risky(state::Question q) {
  q.choices[0].danger = true, q.start_on = "no";
  return q;
}

std::optional<state::Question> ask(const std::monostate&) { return {}; }

std::optional<state::Question> ask(const UseFiles& f) {
  auto q = two("use_files", "USE THESE GAME FILES?", {f.words + " Your own files are only read, and may be deleted afterwards."}, "INSTALL", "BACK");
  q.folder = f.into;
  q.choices.insert(q.choices.begin(), Choice{"other", f.name, f.more, false});
  return q;
}

std::optional<state::Question> ask(const MoveData& m) {
  char size[64];
  std::snprintf(size, sizeof size, "%.2f GB, %.1f GB free there", static_cast<double>(m.bytes) / 1e9, static_cast<double>(m.free) / 1e9);
  return two("move_data", "", {"Move your data to " + m.to + "?", std::to_string(m.files) + " files, " + size + ". The old copy stays until you choose."}, "MOVE", "BACK");
}

std::optional<state::Question> ask(const RemoveOldData& r) {
  return risky(two("remove_old_data", "", {r.moved, "The old copy is still in " + r.from + ".\nRemove it? Log files stay there."}, "REMOVE THE OLD COPY", "KEEP IT"));
}

std::optional<state::Question> ask(const UncheckedFile& f) {
  return risky(two("unchecked_file", "", {f.words + " Install it anyway? Only install a file from someone you trust."}, "ADD ANYWAY", "BACK"));
}

std::optional<state::Question> ask(const Where& w) {
  auto q = two("where", "", {}, w.what == Where::kFromFile ? "INSTALL" : "DOWNLOAD", "BACK");
  switch (w.what) {
    case Where::kGame: q.title = "DOWNLOAD " + caps(w.name) + " " + w.version + "?"; break;
    case Where::kFromFile: q.title = "INSTALL " + caps(w.name) + " FROM " + caps(w.file) + "?"; break;
    case Where::kFiles: q.title = "DOWNLOAD " + caps(w.name) + "?"; break;
  }
  q.lines = {w.what == Where::kFiles ? "The original game files go into the install folder inside this one. Beside the game unless you change it."
                                     : "The game and its game files go into this folder. Your " + w.saves + ", settings and mods stay in your user folder."};
  if (std::string why = w.folder.empty() ? w.usual_why : std::string(); !why.empty()) {
    why[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(why[0])));
    q.lines.push_back(why + ".");
  }
  q.folder = preferred(w.goes_into());
  return q;
}

std::optional<state::Question> ask(const NoMusic& n) {
  auto q = two("no_music", "NO MUSIC ADDED", {n.said + " The game plays fine without its music."}, "PLAY WITHOUT MUSIC", "BACK");
  q.choices.insert(q.choices.begin() + 1, {{"file", "PICK A FILE", "An image, a .zip, or any file of it", false}, {"folder", "PICK A FOLDER", "The disc's, or its image's", false}});
  return q;
}

std::optional<state::Question> ask(const Needs& n) {
  const bool nothing = n.missing.empty();  // none of them to be had now: the game alone, or no way on
  auto q = two("needs", "DOWNLOAD " + caps(n.name) + "?", {n.words}, nothing ? "INSTALL ANYWAY" : n.play ? "INSTALL" : "INSTALL ALL", nothing && n.play ? "BACK" : "CANCEL");
  if (nothing && n.play) q.choices.erase(q.choices.begin()), q.start_on = "no";
  return q;
}

std::optional<state::Question> ask(const Graphics& g) { return two("graphics", "", {g.words}, "TRY AGAIN", "BACK"); }
}  // namespace

std::string and_list(const std::vector<std::string>& names) {
  std::string out;
  for (size_t k = 0; k < names.size(); ++k) out += (k == 0 ? "" : k + 1 == names.size() ? " and " : ", ") + names[k];
  return out;
}

Needs needs_of(int game, const std::string& name, bool play, const std::vector<Need>& lacking) {
  Needs n;
  n.game = game, n.name = name, n.play = play;
  std::vector<std::string> asking, ready, cannot;
  for (const Need& l : lacking) {
    if (l.state == Need::kAsking) asking.push_back(l.name);
    else if (l.state == Need::kReady) n.missing.push_back(l.game), ready.push_back(l.name);
    else if (cannot.push_back(l.name); n.why.empty()) n.why = l.why;
  }
  if (!asking.empty()) n.missing.clear(), ready.clear();
  n.waits = and_list(asking), n.names = and_list(ready), n.cannot = and_list(cannot);
  return n;
}

std::string needs_words(const Needs& n, const std::string& up_to) {
  std::string text;
  if (!n.missing.empty()) {
    const size_t all = n.missing.size() + (n.play ? 0 : 1);
    const std::string which = n.play ? (n.missing.size() == 1 ? "it" : "them") : all == 2 ? "both" : all == 3 ? "all three" : "all " + std::to_string(all);
    text = n.name + " needs " + n.names + ". Install " + which + "? Up to " + up_to + ".";
  }
  if (n.cannot.empty()) return text;
  text += (text.empty() ? n.name + " needs " : std::string(" It also needs ")) + n.cannot + ", which can't be downloaded right now (" + n.why + ")";
  return text + (n.missing.empty() && !n.play ? ". Install " + n.name + " on its own?" : ".");
}

std::optional<state::Question> question_of(const Open& o) {
  return std::visit([](const auto& q) { return ask(q); }, o);
}

state::Question question_of(const BeforePlay& b) {
  state::Question q;
  q.id = "before_play", q.title = "BEFORE YOU PLAY", q.lines = b.notes;
  if (!b.add.empty()) q.choices.push_back({"add", "ADD FROM MY DISC", b.add, false});
  q.choices.push_back({"yes", "OK", "", false}), q.start_on = "yes", q.back = "no";
  return q;
}

std::vector<PathLine> lines_of(const Uninstall& u) {
  std::vector<PathLine> lines{{"Removes ", preferred(u.folder)}};
  if (!u.files.empty()) lines.push_back({u.listed ? "Its game files: " : "No list says which files are the game's, so these stay: ", u.files});
  else if (!u.files_of.empty()) lines.push_back({u.files_of + " plays these game files too, so they stay.", ""});
  lines.push_back({(u.other_copy ? "Your other copy, " : "Your ") + u.saves + ", settings and mods stay.", ""});
  return lines;
}

state::Question question_of(const Uninstall& u) {
  state::Question q;
  q.id = "uninstall", q.title = "UNINSTALL " + caps(u.name) + "?";
  for (const PathLine& l : lines_of(u)) q.lines.push_back(l.words + l.path);
  q.choices.push_back({"yes", "UNINSTALL", u.files_elsewhere ? "" : "Your game files stay", true});
  if (u.listed) q.choices.push_back({"all", "UNINSTALL AND REMOVE GAME FILES", u.kept, true});
  q.choices.push_back({"no", "KEEP IT", "", false}), q.start_on = q.back = "no";
  return q;
}

state::Question question_of(const Quit& quit) {
  state::Question q;
  q.id = "quit", q.title = "QUIT NOW?", q.lines = {quit.words};
  q.choices = {{"no", "KEEP GOING", "", false}, {"yes", quit.by_itself ? "QUIT" : "QUIT AND STOP", "", !quit.by_itself}};
  q.start_on = q.back = "no";
  return q;
}

}  // namespace sdlfe::core
