#pragma once
// launcher://ui/<file>: the launcher's own pages, from a folder or from a package in memory. launcher://art/<name>: the pictures the launcher named. Nothing else.
#include <map>
#include <mutex>
#include <set>
#include <string>

#include "include/cef_scheme.h"
#include "pages/package.h"

namespace rekit::window {

inline constexpr char kScheme[] = "launcher";
inline constexpr char kPages[] = "launcher://ui/";
inline constexpr char kAsk[] = "launcher://ask/";  // the base's own box over the page, and the launcher's style for it
inline constexpr char kArt[] = "launcher://art/";

void register_scheme(CefRawPtr<CefSchemeRegistrar> registrar);  // in every process, before anything else

// What the pages are served from. Read on Chromium's own thread, written on the window's.
class Pages {
 public:
  void serve();  // once Chromium has started
  // These from now on: a folder, or a package's files (then `folder` is empty). `questions`: their stylesheet for questions.
  void use(std::string folder, std::map<std::string, std::string> files, std::string questions);
  bool file(const std::string& path, std::string* bytes);  // one of theirs; false: there is none

  void picture(const std::string& name, const std::string& file);
  void state(const std::string& part, const std::string& json);
  int number() const { return n_; }    // of the state as the pages were last told it
  void told(int n);
  std::string all();                   // {"n":3,"all":{...}}
  std::string some(const std::set<std::string>& parts);

  void question(const std::string& json);
  std::string ask_script();  // ask.js, with the question in it
  bool check = false;        // each question proves that it can be read (window/check.h)
  int slow_ms = 0;  // a test's: how long that stylesheet takes
  std::string questions();  // the launcher's stylesheet for them

  std::string file_of(const std::string& name);  // a picture's
  std::string start_script();                    // page.js, with the state in it

 private:
  std::string whole();
  std::mutex m_;
  std::string folder_, questions_;
  std::map<std::string, std::string> files_;
  int n_ = 0;
  std::map<std::string, std::string> parts_, pictures_;
  std::string question_ = "null";
};

}  // namespace rekit::window
