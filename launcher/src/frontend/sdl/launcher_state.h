#pragma once
// What the launcher shows and can do, as one piece of data (BT-195): the interface's types (docs/plan-launcher-pages.md,
// 2.2, 2.4 and 2.3's notes), their JSON, and the sentences by code. No SDL, no RmlUi, no family. The launcher fills it
// (app/state.cpp); only the checks read it yet. An optional is null in the JSON, an empty name left as "".
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace sdlfe::state {

constexpr int kInterface = 1;

using Text = std::optional<std::string>;
using Number = std::optional<double>;
using Values = std::vector<std::pair<std::string, std::string>>;

struct Error {
  std::string code;  // "" a sentence whose code has not moved here yet
  Values values;
  std::string words;
  std::vector<std::string> next;
};
// Whether an action can be asked for now: yes, no (it doesn't apply), or no with the reason.
struct Can {
  std::string action;
  bool can = false;
  std::string why;
  std::string code;  // the refusal's name; not in the JSON
};
struct FileSet {
  std::string game, name;
  bool own = false;
  std::string status = "missing";  // linked | missing | downloaded | unknown | with_game
  std::string words;
  Text folder, from, version;
  std::vector<std::string> lacks;
  struct Download {
    double bytes = 0;
    std::string from;
  };
  std::optional<Download> download;
};
struct Game {
  std::string key, name, title, heading, description, series;
  std::string system_key, system_name, look;  // the catalog's, for the family's pages; look is JSON, "" none
  int year = 0;
  bool listed = true;  // false: here only because a listed one needs it, or its page is open
  Text featured;  // new | featured
  Text cover, scene;
  std::string status = "available";  // coming | available | unavailable | checking | needs_files | needs_games | ready
  std::string running;               // "" | starting | running
  std::string last_played;           // a day, "" never; never sent
  struct Installed {
    std::string version, from, folder;  // from: launcher | linked | package
  };
  std::optional<Installed> installed;
  bool delisted = false;    // no longer in the games list: it plays, and nothing newer comes
  bool linked_too = false;  // another copy is linked beside the launcher's own
  struct Newest {
    std::string version;
    Number bytes;
  };
  std::optional<Newest> newest;
  struct Update {
    std::string version;
    bool held = false;
    bool alone = false;  // not in UPDATE ALL: its Setup asks for Windows' permission
    Number bytes;        // of its download
  };
  std::optional<Update> update;
  struct Next {
    std::string action = "none";  // play | install | files_open | files_download | cancel | none
    Values input;
    bool can = false;     // it can be asked for now; else why not, "" when there is nothing to ask
    std::string why;
    std::vector<std::string> missing;
  } next;
  std::vector<Can> can;
  std::vector<FileSet> files;
  std::optional<Error> problem;
  bool unseen_notes = false;
};
struct Job {
  std::string id, kind;
  Text game, group;
  std::string status = "working";  // waiting | working | done | skipped | failed | canceled
  std::string title, words, part, code;
  Text from, to;  // the versions of an install or an update
  Number fraction;
  bool background = false, can_cancel = true;
  std::optional<Error> error;
};
// Everything one press started: its jobs name it, and it has the one line and the one bar (docs/launcher.md, One bar for
// a press).
struct Group {
  std::string id, words, part;
  Number fraction;
  Number bytes_done, bytes_all, bytes_a_second, seconds_left;
  bool can_cancel = true;
};
struct Found {
  std::string id, name, words, version, folder;
  bool in_use = false;
  std::vector<std::string> lacks;
};
struct Finder {
  std::string game, words, pick_words;
  std::string copies_words, file_words, folder_words;  // over the copies found, and under its two buttons
  Text in_use;             // a sentence: the copy in use and what it lacks
  bool keeps_data = false;  // this game's saves are in a data folder of the launcher's
  bool searching = false, searched = false;
  std::vector<Found> found;
  std::optional<Error> refused;
  std::vector<std::string> can_add;
  bool can_download = false, takes_folder = true, can_search = true;
};
struct Controls {
  std::string game;
  struct Device {
    std::string id, name, status, words;  // status: set_up | usual | unknown
  };
  std::vector<Device> devices;
  struct SettingUp {
    std::string device, words;
    int step = 0, steps = 0;  // 0: all answered, being saved
    bool can_skip = false, layout = false;  // layout: its own buttons first, one SDL doesn't know
    Number hold;       // how far a held button is to skipping this one
    std::string stop;  // what stops it, the controller's button as printed on it
  };
  std::optional<SettingUp> setting_up;
};
struct Setting {
  std::string key, name, words, brief;
  bool value = false, usual = false;
};
struct Message {
  int id = 0;
  std::string kind, code, words;  // kind: good | info | bad
};
// One of the signed list's (BT-247). art: only those that are here and have the list's own sum.
inline constexpr char kBannerLink[] = "web";  // its link's name for open_link
struct BannerItem {
  std::string id, title, words;
  std::vector<std::pair<std::string, std::string>> art;  // a picture's name and its launcher://art address
  bool link = false, hidden = false;  // hidden: put away by the player
};
// What the player uses, and what its buttons are called; the window knows (App::input).
struct Input {
  std::string using_ = "mouse";  // mouse | keys | pad
  std::string press, back, more, extra, tab_left, tab_right;
};
struct State {
  std::string name, title, version, platform;
  std::optional<bool> online;
  bool checking = false;
  std::optional<Game::Update> update;  // the launcher's own
  std::string update_status;           // available | downloading | restart
  struct Pages {  // its web pages, updated on their own (3.4)
    int number = 0, waiting = 0, offered = 0;  // on the screen; in, for the next start; to be asked for (the switch is off). 0: none
    bool coming = false;
    std::vector<std::pair<int, std::string>> passed;  // passed over, and why
  };
  std::optional<Pages> pages;
  struct DataFolder {
    Text game;  // null: the launcher's own
    std::string folder;
    bool movable = false, elsewhere = false;
  };
  std::vector<DataFolder> data_folders;
  bool front = false, quiet = false;
  bool picking = false, asking = false;
  std::string picking_what;  // file | folder, "" not known
  std::optional<Input> input;
  std::string store = "{}";  // JSON
  std::vector<Game> games;
  std::vector<Job> jobs;
  std::vector<Group> groups;
  std::optional<Finder> finder;
  std::optional<Controls> controls;
  std::vector<Setting> settings;
  std::vector<BannerItem> banner;
  bool banner_hidden = false;  // all of it
  std::vector<Message> messages;
};

// A question (2.4): the page only sees State::asking.
struct Question {
  std::string id, title;
  std::vector<std::string> lines;
  Text folder;  // with CHANGE FOLDER beside it
  struct Choice {
    std::string id, words, more;  // more: a line under it
    bool danger = false;
  };
  std::vector<Choice> choices;
  std::string start_on, back;
};

// notes_get's answer: a game's WHAT'S NEW.
struct Notes {
  std::string credit, words;  // words: said when there are no versions
  struct Version {
    std::string version;
    bool installed = false;
    std::vector<std::pair<std::string, std::string>> lines;  // kind (text, heading, item, blank), text
  };
  std::vector<Version> versions;
};

std::string to_json(const State& s);
std::vector<std::pair<std::string, std::string>> parts(const State& s);  // the same, each of its parts on its own
std::string to_json(const Question& q);
std::string to_json(const Notes& n);

// JSON's pieces, for what is written beside them (the checks' file).
std::string json_text(const std::string& s);
std::string json_object(const std::vector<std::pair<std::string, std::string>>& fields);  // the values already JSON
std::string json_array(const std::vector<std::string>& items);

// The sentence of a code, its {places} filled from `values`; "" a code that has none yet. The one place for them: each
// later step of docs/plan-launcher-core.md moves its own here.
std::string sentence(const std::string& code, const Values& values);
Error error(const std::string& code, Values values, std::vector<std::string> next = {});

}  // namespace sdlfe::state
