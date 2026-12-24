// The questions as data, with no launcher (docs/plan-launcher-core.md, step 6): their words, their choices, which one is
// picked first and which one Escape gives.
#include <filesystem>

#include "check.h"
#include "core/questions.h"

using namespace sdlfe::core;
using sdlfe::state::Question;

namespace {
// "id|title|line / line|folder|choice=WORDS (more)!, ...|start_on|back"; "!" loses something.
std::string said(const Question& q) {
  std::string s = q.id + "|" + q.title + "|";
  for (size_t i = 0; i < q.lines.size(); ++i) s += (i ? " / " : "") + q.lines[i];
  s += "|" + q.folder.value_or("") + "|";
  for (size_t i = 0; i < q.choices.size(); ++i) {
    const Question::Choice& c = q.choices[i];
    s += (i ? ", " : "") + c.id + "=" + c.words + (c.more.empty() ? "" : " (" + c.more + ")") + (c.danger ? "!" : "");
  }
  return s + "|" + q.start_on + "|" + q.back;
}
std::string said(const Open& o) {
  const auto q = question_of(o);
  return q ? said(*q) : "nothing";
}
Where where(Where::What what, const std::string& folder = "") {
  Where w;
  w.what = what, w.game = 0, w.folder = folder, w.name = "Kite", w.version = "1.2.0", w.file = "kite-v1.3.zip";
  w.usual = "flat/Kite", w.usual_why = "the usual folder is full", w.saves = "scores";
  return w;
}
}  // namespace

TEST(launcher_core_questions_are_data) {
  EXPECT(said(Open()) == "nothing");
  EXPECT(said(UseFiles{"kite.iso", "Click to pick other files", "A disc image of Kite.", "here/install"}) ==
         "use_files|USE THESE GAME FILES?|A disc image of Kite. Your own files are only read, and may be deleted afterwards.|here/install|"
         "other=kite.iso (Click to pick other files), yes=INSTALL, no=BACK|yes|no");
  EXPECT(said(MoveData{"there", 12, 1230000000, 45600000000}) ==
         "move_data||Move your data to there? / 12 files, 1.23 GB, 45.6 GB free there. The old copy stays until you choose.||yes=MOVE, no=BACK|yes|no");
  EXPECT(said(NoMusic{"No music in it."}) ==
         "no_music|NO MUSIC ADDED|No music in it. The game plays fine without its music.||yes=PLAY WITHOUT MUSIC, file=PICK A FILE (An image, a .zip, or any file of it), "
         "folder=PICK A FOLDER (The disc's, or its image's), no=BACK|yes|no");
  EXPECT(said(Graphics{"Kite", "Kite needs Vulkan."}) == "graphics||Kite needs Vulkan.||yes=TRY AGAIN, no=BACK|yes|no");
  EXPECT(said(question_of(BeforePlay{{"One.", "Two."}, ""})) == "before_play|BEFORE YOU PLAY|One. / Two.||yes=OK|yes|no");
  EXPECT(said(question_of(BeforePlay{{"One."}, "A disc"})) == "before_play|BEFORE YOU PLAY|One.||add=ADD FROM MY DISC (A disc), yes=OK|yes|no");
}

// Something to lose: the safe answer is picked first, and Escape gives it.
TEST(launcher_core_questions_with_something_to_lose_start_on_the_safe_answer) {
  const std::vector<Question> all = {question_of(Open(RemoveOldData{"Your data is now in there.", "here"})).value(), question_of(Open(UncheckedFile{"Nothing to check it against."})).value(),
                                     question_of(Uninstall{"Kite", "flat/Kite", "", false, "", false, false, "scores", ""}), question_of(Quit{"Kite is still being installed.", false})};
  for (const Question& q : all) {
    int loses = 0;
    for (const Question::Choice& c : q.choices) {
      if (c.id == q.start_on || c.id == q.back) EXPECT(!c.danger);
      loses += c.danger;
    }
    EXPECT(loses > 0 && q.start_on == "no" && q.back == "no");
  }
  EXPECT(said(all[0]) == "remove_old_data||Your data is now in there. / The old copy is still in here.\nRemove it? Log files stay there.||yes=REMOVE THE OLD COPY!, no=KEEP IT|no|no");
  EXPECT(said(all[1]) == "unchecked_file||Nothing to check it against. Install it anyway? Only install a file from someone you trust.||yes=ADD ANYWAY!, no=BACK|no|no");
  EXPECT(said(all[3]) == "quit|QUIT NOW?|Kite is still being installed.||no=KEEP GOING, yes=QUIT AND STOP!|no|no");
  EXPECT(said(question_of(Quit{"It finishes by itself.", true})) == "quit|QUIT NOW?|It finishes by itself.||no=KEEP GOING, yes=QUIT|no|no");
}

TEST(launcher_core_questions_uninstall_says_what_goes_and_what_stays) {
  Uninstall u;
  u.name = "Kite", u.folder = "flat", u.saves = "scores", u.kept = "Your scores still stay";
  const std::string head = "uninstall|UNINSTALL KITE?|Removes flat / ", stay = "Your scores, settings and mods stay.||";
  EXPECT(said(question_of(u)) == head + stay + "yes=UNINSTALL (Your game files stay)!, no=KEEP IT|no|no");
  u.files_elsewhere = true, u.files_of = "Glider";
  EXPECT(said(question_of(u)) == head + "Glider plays these game files too, so they stay. / " + stay + "yes=UNINSTALL!, no=KEEP IT|no|no");
  u.files_elsewhere = false, u.files = "flat/install", u.other_copy = true;
  EXPECT(said(question_of(u)) == head + "No list says which files are the game's, so these stay: flat/install / Your other copy, scores, settings and mods stay.||"
                                        "yes=UNINSTALL (Your game files stay)!, no=KEEP IT|no|no");
  u.listed = true, u.other_copy = false;
  EXPECT(said(question_of(u)) == head + "Its game files: flat/install / " + stay +
                                     "yes=UNINSTALL (Your game files stay)!, all=UNINSTALL AND REMOVE GAME FILES (Your scores still stay)!, no=KEEP IT|no|no");
}

TEST(launcher_core_questions_where_names_the_folder_it_goes_into) {
  const std::string usual = std::filesystem::path("flat/Kite").make_preferred().string(), picked = std::filesystem::path("mine/Kite").make_preferred().string();
  const std::string goes = "The game and its game files go into this folder. Your scores, settings and mods stay in your user folder.";
  EXPECT(said(where(Where::kGame)) == "where|DOWNLOAD KITE 1.2.0?|" + goes + " / The usual folder is full.|" + usual + "|yes=DOWNLOAD, no=BACK|yes|no");
  EXPECT(said(where(Where::kGame, "mine/Kite")) == "where|DOWNLOAD KITE 1.2.0?|" + goes + "|" + picked + "|yes=DOWNLOAD, no=BACK|yes|no");
  EXPECT(said(where(Where::kFromFile, "mine/Kite")) == "where|INSTALL KITE FROM KITE-V1.3.ZIP?|" + goes + "|" + picked + "|yes=INSTALL, no=BACK|yes|no");
  EXPECT(said(where(Where::kFiles, "mine/Kite")) ==
         "where|DOWNLOAD KITE?|The original game files go into the install folder inside this one. Beside the game unless you change it.|" + picked + "|yes=DOWNLOAD, no=BACK|yes|no");
}

// What a game needs: asked for what can come, said of what can't, and not asked at all while an answer is awaited.
TEST(launcher_core_questions_needs_names_every_game) {
  const Need a{1, "Glider", Need::kReady, ""}, b{2, "Zephyr", Need::kReady, ""}, c{3, "Breeze", Need::kReady, ""};
  const Need gone{4, "Gale", Need::kCannot, "check the internet connection"}, gone2{5, "Gust", Need::kCannot, "no release"}, asking{6, "Squall", Need::kAsking, ""};
  const auto words = [](bool play, const std::vector<Need>& lacking) { return needs_words(needs_of(0, "Kite", play, lacking), "10 MB"); };
  EXPECT(needs_of(0, "Kite", false, {}).none());
  EXPECT(words(false, {a}) == "Kite needs Glider. Install both? Up to 10 MB.");
  EXPECT(words(false, {a, b}) == "Kite needs Glider and Zephyr. Install all three? Up to 10 MB.");
  EXPECT(words(false, {a, b, c}) == "Kite needs Glider, Zephyr and Breeze. Install all 4? Up to 10 MB.");
  EXPECT(words(true, {a}) == "Kite needs Glider. Install it? Up to 10 MB.");
  EXPECT(words(true, {a, b}) == "Kite needs Glider and Zephyr. Install them? Up to 10 MB.");
  EXPECT(words(false, {gone, a, gone2}) ==
         "Kite needs Glider. Install both? Up to 10 MB. It also needs Gale and Gust, which can't be downloaded right now (check the internet connection).");
  EXPECT(words(false, {gone}) == "Kite needs Gale, which can't be downloaded right now (check the internet connection). Install Kite on its own?");
  EXPECT(words(true, {gone}) == "Kite needs Gale, which can't be downloaded right now (check the internet connection).");
  const Needs wait = needs_of(0, "Kite", false, {a, asking, gone});
  EXPECT(wait.waits == "Squall" && wait.missing.empty() && !wait.none());
  EXPECT((needs_of(0, "Kite", false, {b, gone, a}).missing == std::vector<int>{2, 1}));

  const auto ways = [](bool play, const std::vector<Need>& lacking) {
    Needs n = needs_of(0, "Kite", play, lacking);
    n.words = "Words.";
    return said(n);
  };
  EXPECT(ways(false, {a}) == "needs|DOWNLOAD KITE?|Words.||yes=INSTALL ALL, no=CANCEL|yes|no");
  EXPECT(ways(true, {a}) == "needs|DOWNLOAD KITE?|Words.||yes=INSTALL, no=CANCEL|yes|no");
  EXPECT(ways(false, {gone}) == "needs|DOWNLOAD KITE?|Words.||yes=INSTALL ANYWAY, no=CANCEL|yes|no");
  EXPECT(ways(true, {gone}) == "needs|DOWNLOAD KITE?|Words.||no=BACK|no|no");
}
