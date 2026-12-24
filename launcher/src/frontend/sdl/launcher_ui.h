// Ours: the launcher's screens as RmlUi draws them (third_party/rmlui; docs/launcher.md, How it is drawn): the
// document and its styles in assets/launcher/ui (launcher.rml, launcher.rcss), what they show in a UiModel the
// launcher fills, drawn by an SDL_Renderer. The launcher keeps its logic: the buttons by number, what is hot.
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

struct SDL_Renderer;

namespace sdlfe {

// The home screen's bottom-left button, every update's (2026-11-30, the owner: "an update all button"; was the
// launcher's own, 2026-11-29): CHECKING... while asked; UPDATE ALL (N) (amber, pulsing; it opens the box that asks
// which) once N updates are known, the games' and the launcher's; else CHECK FOR UPDATES (also after a failed check,
// which the status line says). Always 176 dp wide, so QUIT stays put; its words shrink to fit (launcher.rcss).
struct UpdatesButton {
  std::string label;
  const char* kind = "flat updates";  // the button's classes
  bool on = true;
  bool opens_update = false;  // pressed: the box over the games, not another check
};
UpdatesButton updates_button(bool checking, int updates, bool busy);

// The pulse of a waiting update: 0 (its low point) to 1 and back, a 2 s sine, by the clock (not by frames).
float update_pulse(uint64_t ms);
// Its colour at that level: #b07414 (dark text still reads on it) to #ffb84d (the lit amber), 0xRRGGBB.
uint32_t update_pulse_rgb(float level);

// A button: `i` its number in the launcher's list.
struct UiButton {
  int i = 0;
  std::string label, sub;
  std::string kind = "plate";  // plate, amber, flat, seg (a split button's UPDATE), gear, tick (UPDATE ALL's rows): its class
  bool on = true;
  int keep = 0;  // the sub's start kept whole when it is cut in the middle to fit
  std::string right;  // a tick row's words at its right end ("running: close it to update"); a cover's action word
  std::string img, tag, act;  // a cover's (2.5.0): its picture, its tag ("FEATURED" or ""), its action word's class
  bool operator==(const UiButton& o) const {
    return std::tie(i, label, sub, kind, on, keep, right, img, tag, act) == std::tie(o.i, o.label, o.sub, o.kind, o.on, o.keep, o.right, o.img, o.tag, o.act);
  }
};
struct UiLine {
  std::string text, kind;  // kind: its class (amber, dim, soft, ...)
  int keep = 0;
  bool operator==(const UiLine& o) const { return std::tie(text, kind, keep) == std::tie(o.text, o.kind, o.keep); }
};
struct UiItem {  // UPDATE ALL's box at work and after: a name, its versions, how it went (kind: good, bad, going, dim, gray)
  std::string name, version, state, kind;
  bool operator==(const UiItem& o) const { return std::tie(name, version, state, kind) == std::tie(o.name, o.version, o.state, o.kind); }
};
struct UiPanel {
  std::string badge, title, buttons;  // the badge's picture ("" none), the group its buttons are
  std::string section;                // a heading above it ("": none)
  bool on = true;                     // false: not out yet
  std::vector<UiLine> lines;
  // The main screen's banner (2.5.0, BT-102): the picked game's wide shot, its tag (NEW RELEASE, FEATURED or ""), the
  // line over its name (its series) and its description.
  std::string banner, tag, eyebrow, desc;
  bool operator==(const UiPanel& o) const {
    return std::tie(badge, title, buttons, section, on, lines, banner, tag, eyebrow, desc) ==
           std::tie(o.badge, o.title, o.buttons, o.section, o.on, o.lines, o.banner, o.tag, o.eyebrow, o.desc);
  }
};
// What the document shows. Every string is a data variable of its name (launcher.rml).
struct UiModel {
  std::string screen;                     // main, find, confirm, work, notes, data, update, copies, game
  std::string head;                       // the header: main, launcher, game (a game's own start)
  std::string heading, heading_kind, game, badge;  // its name (kind: with, a game under it), the game under it, the game's badge
  std::string title, words, text, path;   // a screen's words, as its part of the document places them
  std::string status, status_kind;        // the status line; good, bad or use (the files in use)
  std::string package, stage, message, percent, picker, variant;
  float fraction = 0;                     // the work's bar, 0 to 1
  int notes_size = 14, notes_width = 470, notes_gap = 14, notes_line = 20;  // BEFORE YOU PLAY's measure
  std::vector<UiLine> lines;
  std::vector<UiItem> items;              // UPDATE ALL's box at work and after: each update and how it went
  std::vector<std::string> notes;         // paragraphs
  std::vector<UiPanel> panels;
  UiPanel banner;     // the main screen's picked game (2.5.0): its buttons are the group "banner", every cover the group "covers"
  std::string empty;  // said in the list's place when there is no panel ("": nothing)
  std::string quit, quit_text;  // the box over any screen before a quit that stops work (BT-196), "" none
  float quit_fraction = 0;      // its bar
  std::string drop;   // "settings": the launcher's settings dropped down from the top bar's gear (BT-152), "" none
  std::vector<UiPanel> rows;              // a game's page: its copies
  std::vector<UiPanel> files;             // a game's page: its GAME FILES rows (BT-112: title, tag ready/missing, desc)
  std::vector<UiLine> page_notes;         // its WHAT'S NEW (2.2.0): kind version, heading, item, text or blank
  std::map<std::string, std::vector<UiButton>> buttons;  // by group: <x buttons="group"> in the document
  bool operator==(const UiModel& o) const { return std::tie(screen, head, heading, heading_kind, game, badge, title, words, text, path, status, status_kind, package, stage, message, percent, picker, variant, fraction, notes_size, notes_width, notes_gap, notes_line, lines, items, notes, panels, banner, rows, files, page_notes, buttons, quit, quit_text, quit_fraction) == std::tie(o.screen, o.head, o.heading, o.heading_kind, o.game, o.badge, o.title, o.words, o.text, o.path, o.status, o.status_kind, o.package, o.stage, o.message, o.percent, o.picker, o.variant, o.fraction, o.notes_size, o.notes_width, o.notes_gap, o.notes_line, o.lines, o.items, o.notes, o.panels, o.banner, o.rows, o.files, o.page_notes, o.buttons, o.quit, o.quit_text, o.quit_fraction); }
};

class LauncherUi {
 public:
  LauncherUi();
  ~LauncherUi();
  // The fonts, for measuring too (before there is a window); `dir` assets/launcher.
  bool init(const std::string& dir, const std::string& font, const std::string& body_font);
  void art_from(const std::string& dir);  // a second folder for pictures not in `dir` (a fetched catalog's cache)
  bool attach(SDL_Renderer* ren);
  void detach();  // before the renderer goes
  bool ready() const;

  // In the layout's units (dp: pixels on the 854x480 canvas).
  int width(const std::string& s, int size, bool body = false);
  int line_skip(int size, bool body = false);

  void show(const UiModel& m, int hot);  // hot: the button lit, -1 none
  bool update();                         // the renderer's size followed, the layout done; true: show() again (a new size)
  void render();

  void mouse_move(float x, float y);  // in the renderer's pixels
  void mouse_button(bool down);
  void mouse_wheel(float notches);
  void mouse_leave();
  int over() const;              // the button under the mouse, -1 none
  bool over_any(const std::string& selector) const;  // the mouse on an element `selector` matches, or inside one
  void into_view(int button);    // its panel scrolled into the list
  // Where a button is drawn, in the renderer's pixels (its list's scroll counted); false when it isn't drawn.
  bool button_box(int button, float* x, float* y, float* w, float* h);
  void scroll_list(float y);     // the panels' list, in dp (checks)
  // Checks: each element `selector` matches, as "<its class> x,y,w,h" in the renderer's pixels (BT-107), a <fit>'s
  // words as drawn after " | " (BT-110).
  std::string text(const std::string& selector);  // checks: the first match's words
  std::vector<std::string> boxes(const std::string& selector);
  void scroll_notes(float lines);  // a game page's WHAT'S NEW, by lines (2.2.0: the keys and the d-pad)
  int notes_top();  // WHAT'S NEW's scroll in lines (checks)
  bool reload();                 // the document and its styles read again

 private:
  struct Impl;
  std::unique_ptr<Impl> p_;
};

}  // namespace sdlfe
