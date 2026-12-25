#pragma once
// The launcher's web-page window, as the launcher sees it (docs/launcher-window.md). No Chromium here: the window is a
// program of its own on Windows and Linux and a library loaded into the launcher on the Mac, and this talks to either
// by the same lines of text (lines.h). All of it is called on one thread, the one that owns the launcher's logic, but
// for wake().
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace rekit::window {

constexpr int kFace = 1;       // the lines' version: a window of another one is refused
constexpr int kInterface = 1;  // the pages' (docs/plan-launcher-pages.md, 2.11)

// The launcher's pages: a folder with page.json; or, with `sha256`, a package (pages/package.h), used only when that is the
// sum of its bytes as the window reads them.
struct PageSet {
  std::string at, sha256;
};

struct Options {
  std::string program;  // the window program; the Mac: the library
  // Best first. One that doesn't come up is passed over for the next, in the same window; the last are the launcher's own.
  std::vector<PageSet> pages;
  std::string data;     // the folder the window may write in
  std::string title;    // the window's
  std::string app_id;   // whose taskbar button it is: the launcher's AppUserModelID, its app id on Linux
  std::string launcher;  // Windows: the launcher's own program, which a pin of this window to the taskbar starts
  std::string icon;     // a PNG
  int width = 1280, height = 720;
  std::string drop_words;  // said in the box that takes a dragged file; "": the window takes none
  bool hidden = false;  // a test's: no window, no sound, no focus, no graphics card
  bool check = false;   // check.h's: hidden, and check() is taken
};

struct Action {
  std::string id;     // counted from 1 in each window
  std::string name;   // one of actions()
  std::string input;  // a JSON object with what the action takes, checked
};

class Queue;
struct Answers;
// What a page's action is answered with. The page gets one answer, whatever happens: the first give(). When the last copy
// goes without one it is told "failed", so none can wait for ever. Given or dropped on any thread, also when its window or
// its page is gone: then nothing is sent. It goes out within tick(), after what of the state was given before it.
class Answer {
 public:
  Answer(std::shared_ptr<Answers> to, std::string id);
  void give(std::string json) const;  // ok(), refused(), or an object with "ok"

 private:
  struct One;
  std::shared_ptr<One> one_;
};

struct Handlers {  // called inside tick() alone
  // False: this launcher has no such action, and the page is told "unknown_action".
  std::function<bool(const Action&, const Answer&)> action;
  std::function<void(const std::string& words)> page_error;  // the page's own mistake, or what it was refused
  std::function<void(const std::vector<std::string>& files)> dropped;
  // A question of ask()'s: the choice's id. The one the question calls `back` also when it couldn't be shown, or the
  // window has ended (before failed()). Each question gets one answer, or unask() takes it back.
  // "change_folder" is the button beside a question's folder: pick one, then ask again.
  std::function<void(const std::string& question, const std::string& choice)> answered;
  std::function<void(const std::string& what)> using_;  // "keys" or "mouse": the last thing the player touched
  std::function<void(bool)> front;  // the window came to the front or left it
  std::function<void()> close;      // its close button: the launcher asks its question, then calls close()
  // The window can't be opened, or ended by itself. missing | version | no_answer | ended | sandbox | start | pages |
  // graphics | last_time | protocol | stuck; after it the window is closed.
  std::function<void(const std::string& code, const std::string& words)> failed;
  std::function<void(const std::string& line)> log;
  std::function<void(const std::string& reply)> test;  // a test build's window alone
  // Options.pages' n-th came up: drawn, no script failed or missing, and something to press. Or it was passed over for the
  // next, also later when its process keeps ending. error | missing | nothing | late | ended | damaged | pages (its
  // page.json, or what is in it). When the last doesn't come up either: failed().
  std::function<void(size_t n)> up;
  std::function<void(size_t n, const std::string& code, const std::string& words)> passed;
  std::function<void(const std::string& wrong)> checked;  // check()'s question has been looked at: "" it can be read
  // While keys(true): a key of the keyboard went down (no repeats) or up, by where it is: KeyboardEvent.code, "KeyA". Each
  // that went down goes up, also when the window left the front, the page is gone or keys(false) came first.
  std::function<void(const std::string& code, bool down)> key;
};

class Link;
class Window {
 public:
  explicit Window(Handlers handlers);
  ~Window();  // closes it
  Window(const Window&) = delete;
  Window& operator=(const Window&) = delete;

  bool open(const Options& options);  // false: failed() comes at the next tick
  bool is_open() const { return link_ != nullptr; }
  void close();

  void begin();  // every part of the state has been given once: the page is opened, with them in it

  // What the page reads: one of launcher.state's parts, whole. Called as often as it changes: a part the window hasn't
  // taken yet is replaced, not lined up.
  void state(std::string_view part, std::string json);
  // A checked picture, served as launcher://art/<name>. No other file outside the pages' folder can be read by a page.
  void picture(std::string_view name, std::string_view file);
  void event(std::string_view name, std::string json);   // a moment: game_started, back, ...
  // The base's own box over the page (docs/plan-launcher-pages.md, 2.4): launcher_state.h's Question as JSON. False: it
  // isn't one, or another is open.
  bool ask(const std::string& question);
  void unask();
  void front();
  // The program that was just started may come to the front over the window (Windows: only the one that is there can say so).
  void let_front(long process);
  // A controller's press: up, down, left, right, press, back, tab_left, tab_right, more, extra, scroll_up, scroll_down
  // (frontend/sdl/pad_input.h). An open question gets it, else the page. again: it is held.
  void input(std::string_view name, bool again = false);
  // The keyboard is being set up: its keys are Handlers.key's, and no page hears of them. Alt+F4 and the Mac's Cmd with a
  // key stay the system's; an open question's keys its own.
  void keys(bool yes);
  // A game runs: the page is closed, its memory given back, and the window keeps its last picture. The page is back when
  // the player looks at the window, or with rest(false).
  void rest(bool yes);
  unsigned long long handle() const { return handle_; }  // the system's window, for a file window to be over: HWND, X11's number; 0 none
  void test(std::string line);
  // With Options.check: "size W H"; "question JSON": shown, looked at (checked()) and taken away; "next": the pages after
  // these, which are passed over as "checked".
  void check(std::string line);

  // Sleeps until something comes for tick(), wake() is called or the time is over. On the Mac the window's own work is
  // done in here, so the launcher's loop is: wait, tick, its own work. Nothing in it has to look again and again.
  void wait(int ms);
  void wake();  // from any thread
  void tick();

 private:
  void line(const std::string& text);
  void fail(const std::string& code, const std::string& words);
  void send_answers();

  Handlers handlers_;
  std::unique_ptr<Queue> in_;
  std::unique_ptr<Link> link_;
  std::shared_ptr<Answers> answers_;  // this window's: a later one's ids start again
  struct Asked { std::string id, back; std::vector<std::string> choices; };
  void answered(const std::string& choice);
  Asked asked_;  // the open question; id "": none
  int question_ = 0;
  unsigned long long handle_ = 0;
  std::string failed_code_, failed_words_;
  void opening(bool yes);
  std::vector<PageSet> pages_;  // Options.pages; at_: the one it is at
  size_t at_ = 0;
  std::string opening_;   // a file that is there until the page has been drawn: the launcher may end with its window (Mac)
  double hello_by_ = 0;  // when it has to have answered by; 0: it has
};

// The interface's actions and what each takes (docs/plan-launcher-pages.md, 2.3). "" when the input is right, else what
// is wrong with it; *known false for a name that isn't one.
std::string check_action(std::string_view name, const std::string& input, bool* known);

std::vector<std::string> action_names();

// An action's answers.
std::string ok(std::string_view job = {});
std::string refused(std::string_view code, std::string_view words);

}  // namespace rekit::window
