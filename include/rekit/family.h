#pragma once

// A family of games (BT-84, DESIGN.md, A family of games): the names its folders, its root record and its words take.
// One process serves one family, set once at the start before any folder lookup; BattleTech unless a game sets another.
namespace rekit {

struct Family {
  const char* folder;        // <user data>/<folder>/<Game>, and the default roots' last folder
  const char* old_folder;    // an earlier name a player's <user data>/<old_folder>/<Game> is moved from; nullptr: none
  const char* root_record;   // the root record's file name, in the family's settings folder
  const char* launcher;      // the launcher in text: "for the <launcher>", "in the <launcher>"
  const char* example_root;  // the made-up root of the setup screen's example rows
  const char* theme = nullptr;  // its theme file's text (BT-85); nullptr: the one built into this program
  const char* saves = nullptr;  // what its games keep of a player's, in the menu: "Your <saves> stay as they are"; nullptr: "saves"
  const char* report_name = nullptr;  // f= of the counts its games send (docs/counts.md); nullptr: none, as BattleTech's
};

inline constexpr Family kBattleTechFamily{"BattleTech", "MicroProse", "battletech-root.txt", "BattleTech launcher",
                                          "C:/Games/BattleTech", nullptr, "saves and pilots"};

const Family& family();
void use_family(const Family& f);  // `f` must outlive every lookup (a constant)

}  // namespace rekit
