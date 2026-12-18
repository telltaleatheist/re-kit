#pragma once
// The family's settings (BT-94, docs/plan-family-launcher.md): its family.json, built into the program by
// rekit_add_launcher. Every name, address and word that says which family this launcher is comes from here; the
// module itself names no family.
#include <string>
#include <vector>

namespace sdlfe::family {

struct Family {
  std::string name;            // "BattleTech": the family folder, SDL's pref-path organisation
  std::string title;           // the main screen's heading
  std::string window_title;
  std::string launcher;        // the launcher in a sentence ("BattleTech launcher"): "the <launcher>", "<launcher> 2.5.3"
  std::string program;         // the program's file, its log's and its Mac bundle's executable ("mw3launcher")
  std::string program_words;   // --version's and the log's first words ("mw3launcher (MechWarrior 3 rebuild)")
  std::string temp_stem;       // its temporary folders' names start with it ("MW3-Rebuild-")
  std::string user_agent;      // the downloads' User-Agent, before "/<version>"
  std::string env_prefix;      // its check and setting variables' ("MW3_": MW3_CATALOG_URL)
  std::string owner;           // the GitHub owner of its repos and games (family.json's owner_address: github.com/<owner>)
  std::string product;         // its older name, still in its update words and its folders' marks ("MechWarrior 3 Rebuild")
  std::string app;             // its Mac app in a sentence ("MW3 Rebuild": "the MW3 Rebuild app")
  std::string box_title;       // its error boxes' title ("MechWarrior 3")
  std::string counts_host;     // the counts' site, in the settings' words
  std::string setup_app_id;    // its Windows Setup's AppId (no braces)
  std::vector<std::string> self_repos;  // the repos its own releases come from, newest first
  std::vector<std::string> self_stems;  // its own release files' name stems, the old ones still served included
};

const Family& get();

// The family's variable `name` (without the prefix): std::getenv's, or SDL_getenv's (SDL's copy of the environment).
const char* env(const char* name);
const char* sdl_env(const char* name);
std::string var(const char* name);  // its full name

}  // namespace sdlfe::family
