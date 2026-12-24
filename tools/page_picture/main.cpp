// A picture of a launcher's page, for its author (docs/launcher-window.md, A picture of a page): the real window's Chromium,
// hidden and silent, without the graphics card, in a folder of its own that is gone afterwards.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#if defined(_WIN32)
#define NOMINMAX
#include <process.h>
#include <windows.h>
#else
#include <unistd.h>
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif
#endif

#include "json.h"
#include "page_picture_state.h"  // docs/examples/launcher-state.json
#include "window/lines.h"
#include "window/window.h"

namespace fs = std::filesystem;
using namespace rekit::window;
using rekit::detail::Json;
using rekit::detail::Reader;

namespace {
constexpr char kHow[] =
    "page-picture PAGES PICTURE.png [...]\n"
    "Shows the launcher page in the folder PAGES (the one with page.json) and saves a picture of it. No window opens.\n\n"
    "  --state FILE.json     what the page reads as launcher.state, or only the parts that differ from the made-up state\n"
    "  --size 1280x720       the page's size\n"
    "  --art FOLDER          pictures: FOLDER/one/cover.png is launcher://art/one/cover\n"
    "  --press down,press    a controller's presses first: up down left right press back tab_left tab_right more extra\n"
    "  --question FILE.json  a question over the page\n"
    "  --wait 500            milliseconds before the picture, for what moves\n\n"
    "page-picture --made-up-state    prints the made-up state, to change and give to --state\n\n"
    "Prints the page's errors, its console.log, and what it asked the launcher for. Ends with 0; 2: a picture, but the page had errors;\n"
    "1: no picture.\n";

double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
std::string utf8(const fs::path& p) { const auto s = p.generic_u8string(); return {s.begin(), s.end()}; }

fs::path self() {
#if defined(_WIN32)
  std::wstring b(32768, L'\0');
  b.resize(GetModuleFileNameW(nullptr, b.data(), static_cast<DWORD>(b.size())));
  return b;
#elif defined(__APPLE__)
  char b[4096];
  uint32_t n = sizeof b;
  return _NSGetExecutablePath(b, &n) ? fs::path() : fs::canonical(b);
#else
  return fs::read_symlink("/proc/self/exe");
#endif
}

std::string window_program() {
#if defined(__APPLE__)
  return utf8(self().parent_path().parent_path() / "Frameworks/launcher-window.dylib");
#elif defined(_WIN32)
  return utf8(self().parent_path() / REKIT_WINDOW_CHROMIUM / "launcher-window.exe");
#else
  return utf8(self().parent_path() / REKIT_WINDOW_CHROMIUM / "launcher-window");
#endif
}

int bad(const std::string& words) { return std::fprintf(stderr, "page-picture: %s\n", words.c_str()), 1; }

bool read(const std::string& file, std::string* text, Json* v) {
  std::ifstream in(fs::u8path(file), std::ios::binary);
  if (!in) return bad("can't read " + file), false;
  text->assign(std::istreambuf_iterator<char>(in), {});
  *v = {};
  Reader r(*text);
  if (!r.value(v) || !r.end()) return bad(file + ": " + r.error), false;
  return v->type == Json::kObject || (bad(file + " isn't an object"), false);
}

std::string json(const Json& v) {
  std::string s;
  switch (v.type) {
    case Json::kNull: return "null";
    case Json::kBool: return v.b ? "true" : "false";
    case Json::kNumber: return v.s;
    case Json::kString: return text_of(v.s);
    case Json::kArray:
      for (const Json& i : v.items) s += (s.empty() ? "" : ",") + json(i);
      return "[" + s + "]";
    case Json::kObject:
      for (const auto& [k, i] : v.fields) s += (s.empty() ? "" : ",") + text_of(k) + ":" + json(i);
      return "{" + s + "}";
  }
  return s;
}

Json* field(Json* in, const std::string& key) {
  for (auto& [k, v] : in->fields)
    if (k == key) return &v;
  return nullptr;
}

struct Asked {
  std::string pages, picture, art, question;
  Json state;
  std::vector<std::string> presses;
  int width = 1280, height = 720, wait = 500;
};

// Chromium looks for its places in these: everything it writes stays in the folder that is removed.
void live_in(const fs::path& home) {
  fs::create_directories(home / "tmp");
  const auto set = [](const char* name, const fs::path& to) {
#if defined(_WIN32)
    _wputenv_s(std::wstring(name, name + std::char_traits<char>::length(name)).c_str(), to.c_str());
#else
    setenv(name, to.c_str(), 1);
#endif
  };
  for (const char* v : {"HOME", "USERPROFILE", "APPDATA", "LOCALAPPDATA", "XDG_CONFIG_HOME", "XDG_CACHE_HOME", "XDG_DATA_HOME", "CFFIXED_USER_HOME"}) set(v, home);
  for (const char* v : {"TMPDIR", "TEMP", "TMP"}) set(v, home / "tmp");
}

int take(Asked& a, const fs::path& home) {
  std::string failed, reply;
  int errors = 0;
  Window* w = nullptr;
  Handlers h;
  h.action = [&](const Action& x, const Answer& answer) {
    std::printf("asked: %s %s\n", x.name.c_str(), x.input.c_str());
    Json in;
    if (x.name == "store_set" && Reader(x.input).value(&in)) {  // the one a page can't show itself without
      Json& store = *field(&a.state, "store");
      const std::string key = field(&in, "key")->s;
      if (Json* have = field(&store, key)) *have = *field(&in, "value");
      else store.fields.push_back({key, *field(&in, "value")});
      store.fields.erase(std::remove_if(store.fields.begin(), store.fields.end(), [](const auto& f) { return f.second.type == Json::kNull; }), store.fields.end());
      w->state("store", json(store));
    }
    answer.give(ok());
    return true;
  };
  h.page_error = [&](const std::string& words) { ++errors, std::fprintf(stderr, "error: %s\n", words.c_str()); };
  h.log = [](const std::string& l) {
    if (l.rfind("window: page: ", 0) == 0) std::printf("log: %s\n", l.c_str() + 14);
  };
  h.answered = [](const std::string& q, const std::string& c) { std::printf("answered: %s %s\n", q.c_str(), c.c_str()); };
  h.failed = [&](const std::string& code, const std::string& words) { failed = code + ": " + words; };
  h.test = [&](const std::string& r) { reply = r; };
  Window window(h);
  w = &window;

  Options o;
  o.program = window_program(), o.pages = {{a.pages, {}}}, o.data = utf8(home / "data"), o.title = "page-picture", o.app_id = "re-setup-kit.page-picture";
  o.width = a.width, o.height = a.height, o.hidden = true;
  const auto run = [&](double seconds, const std::function<bool()>& done) {
    for (const double by = now() + seconds; !done() && failed.empty();) {
      const double left = by - now();
      if (left <= 0) return false;
      window.wait(static_cast<int>(left * 1000) + 1), window.tick();
    }
    return failed.empty();
  };
  const auto pause = [&](int ms) { run(ms / 1000.0, [] { return false; }); };
  const auto tool = [&](const std::string& line, const std::string& id) {  // cef/test_tool.cc
    reply.clear(), window.test(line);
    return run(30, [&] { return reply.rfind(id + " ", 0) == 0; }) && reply == id + " true";
  };
  const auto why = [&](const char* words) { return bad(failed.empty() ? words : failed); };

  if (!window.open(o)) return window.tick(), why("the window can't be opened");
  if (!a.art.empty())
    for (const auto& f : fs::recursive_directory_iterator(fs::u8path(a.art)))
      if (f.is_regular_file()) window.picture(utf8(fs::relative(f.path(), fs::u8path(a.art)).replace_extension()), utf8(fs::absolute(f.path())));
  for (const auto& [part, v] : a.state.fields) window.state(part, json(v));
  window.begin();
  if (!tool("ready 1", "1")) return why("the page hasn't drawn after 30 seconds");
  for (const std::string& p : a.presses) window.input(p), pause(150);
  if (!a.question.empty()) {
    if (!window.ask(a.question)) return why("the question needs an id, choices, and back: one of them");
    if (!tool("ready-over 2", "2")) return why("the question can't be shown");
  }
  pause(a.wait);
  if (!tool("picture 3 " + a.picture, "3")) return why("the picture can't be saved");
  window.close();
  return errors ? 2 : 0;
}

int run(const std::vector<std::string>& args) {
  if (args.size() == 1 && args[0] == "--made-up-state") return std::fputs(kMadeUpState, stdout), 0;
  if (args.size() < 2) return std::fputs(kHow, stderr), 1;
  Asked a;
  Json own;
  std::string text;
  Reader(kMadeUpState).value(&a.state);
  std::vector<std::string> plain;
  for (size_t i = 0; i < args.size(); ++i) {
    if (args[i].rfind("--", 0)) {
      plain.push_back(args[i]);
      continue;
    }
    if (i + 1 == args.size()) return bad(args[i] + " needs something after it");
    const std::string name = args[i], v = args[++i];
    if (name == "--state") {
      if (!read(v, &text, &own)) return 1;
      for (auto& [part, value] : own.fields) {
        Json* const to = field(&a.state, part);
        if (!to) return bad(v + ": launcher.state has no \"" + part + "\"");
        *to = value;
      }
    } else if (name == "--size") {
      if (std::sscanf(v.c_str(), "%dx%d", &a.width, &a.height) != 2 || a.width < 320 || a.height < 240 || a.width > 7680 || a.height > 4320) return bad("--size: 320x240 to 7680x4320");
    } else if (name == "--art") {
      if (!fs::is_directory(fs::u8path(a.art = v))) return bad("no folder " + v);
    } else if (name == "--press") {
      static constexpr char kNames[] = " up down left right press back tab_left tab_right more extra scroll_up scroll_down ";
      for (size_t at = 0; at <= v.size();) {
        const size_t end = std::min(v.find(',', at), v.size());
        a.presses.push_back(v.substr(at, end - at)), at = end + 1;
        if (a.presses.back().empty() || std::string(kNames).find(" " + a.presses.back() + " ") == std::string::npos) return bad("--press: no \"" + a.presses.back() + "\"");
      }
    } else if (name == "--question") {
      if (!read(v, &a.question, &own)) return 1;
      field(&a.state, "asking")->type = Json::kBool, field(&a.state, "asking")->b = true;
    } else if (name == "--wait") {
      a.wait = std::clamp(std::atoi(v.c_str()), 0, 60000);
    } else {
      return bad("no " + name + "\n\n" + kHow);
    }
  }
  if (plain.size() != 2) return bad("two things are needed: the pages' folder and the picture's name");
  a.pages = utf8(fs::absolute(fs::u8path(plain[0])));
  const fs::path picture = fs::absolute(fs::u8path(plain[1]));
  if (picture.extension() != ".png") return bad("the picture is a .png");
  a.picture = utf8(picture);
  fs::create_directories(picture.parent_path());
  fs::remove(picture);  // an old one isn't taken for the new

  const fs::path home = fs::canonical(fs::temp_directory_path()) / ("page-picture-" + std::to_string(getpid()));
  live_in(home);
  std::thread([&a] {  // whatever hangs, it ends
    std::this_thread::sleep_for(std::chrono::milliseconds(120000 + a.wait));
    std::_Exit(bad("still not done after two minutes"));
  }).detach();
  const int code = take(a, home);
  std::error_code ec;
  for (int i = 0; i < 20 && (fs::remove_all(home, ec), ec); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));  // Windows: until Chromium's last process has let go
  std::fflush(stdout);
  return code;
}
}  // namespace

#if defined(_WIN32)
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
  std::vector<std::string> args;
#if defined(_WIN32)
  SetConsoleOutputCP(CP_UTF8);
  for (int i = 1; i < argc; ++i) {
    const auto s = fs::path(argv[i]).u8string();
    args.emplace_back(s.begin(), s.end());
  }
#else
  args.assign(argv + 1, argv + argc);
#endif
  try {
    return run(args);
  } catch (const std::exception& e) {
    return bad(e.what());
  }
}
