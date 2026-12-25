#include "window/check.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <set>
#include <thread>
#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

#include "pages/package.h"
#include "rekit/hash.h"
#include "window/made_up.h"

namespace rekit::window {
namespace fs = std::filesystem;
namespace {
constexpr int kSizes[][2] = {{640, 480}, {1280, 720}, {2560, 1440}};
constexpr double kUpSeconds = 60, kQuestionSeconds = 30, kSettleSeconds = 1.5;

double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

struct Check {
  MadeUp made_up;
  Window window;
  std::set<std::string> wrong, asked;
  std::string where, failed, question;
  bool refuses = false, proved = false;
  int came = -1, passed = -1;  // of the pages, which

  std::function<void(const std::string&)> say;

  explicit Check(std::function<void(const std::string&)> s) : window(handlers()), say(std::move(s)) {}
  void bad(const std::string& words) {
    if (wrong.insert(where + words).second) say("wrong: " + where + words);
  }
  Handlers handlers() {
    Handlers h;
    h.action = [this](const Action& a, const Answer& answer) {
      asked.insert(a.name);
      answer.give(refuses ? refused("offline", "There is no connection.") : made_up.answer(&window, a));
      return true;
    };
    h.page_error = [this](const std::string& words) { bad(words); };
    h.failed = [this](const std::string& code, const std::string& words) { failed = code + ": " + words; };
    h.up = [this](size_t n) { came = static_cast<int>(n); };
    h.passed = [this](size_t n, const std::string& code, const std::string& words) {
      passed = static_cast<int>(n);
      if (code != "checked") bad(words);
    };
    h.checked = [this](const std::string& words) {
      proved = true;
      if (!words.empty()) bad(words);
    };
    return h;
  }
  bool run(double seconds, const std::function<bool()>& done) {
    for (const double by = now() + seconds; !done() && failed.empty();) {
      const double left = by - now();
      if (left <= 0) return false;
      window.wait(static_cast<int>(left * 1000) + 1), window.tick();
    }
    return failed.empty();
  }
  void settle() { run(kSettleSeconds, [] { return false; }); }

  void questions() {
    detail::Json all;
    detail::Reader(MadeUp::questions()).value(&all);
    int shown = 0;
    std::set<std::string> failed_at;  // one that is wrong at one size isn't tried at the next
    for (const auto& [w, h] : kSizes) {
      window.check("size " + std::to_string(w) + " " + std::to_string(h));
      for (const detail::Json& q : all.items) {
        if (failed_at.count(q.at("id")->s)) continue;
        const size_t before = wrong.size();
        where = "the question " + q.at("id")->s + " at " + std::to_string(w) + "x" + std::to_string(h) + ": ", proved = false;
        window.check("question " + json(q));
        if (!run(kQuestionSeconds, [&] { return proved; })) return failed.empty() ? bad("it isn't shown") : void();
        ++shown;
        if (wrong.size() > before) failed_at.insert(q.at("id")->s);
      }
    }
    where.clear();
    say("questions: " + std::to_string(shown) + " shown, " + std::to_string(all.items.size()) + " kinds at " + std::to_string(std::size(kSizes)) + " sizes");
  }

  int all(const Options& o) {
    if (!window.open(o)) return window.tick(), 2;
    made_up.give(&window), window.begin();
    for (int n = 0; n < 2; ++n) {  // the package twice: every action done, then every one refused
      refuses = n == 1, where = refuses ? "with every action refused: " : "";
      if (!run(kUpSeconds, [&] { return came >= n || passed >= n; })) return failed.empty() ? (bad("it didn't come up"), 1) : 2;
      if (passed >= n) continue;
      settle();
      say(std::string("came up, every action ") + (refuses ? "refused" : "done"));
      if (n == 0) questions(), window.check("next");
      if (!failed.empty()) return 2;
    }
    window.close();
    return wrong.empty() ? 0 : 1;
  }
};
}  // namespace

int check_pages(const std::vector<std::string>& args, Options o, std::function<void(const std::string&)> say) {
  if (!say) say = [](const std::string& l) { std::printf("%s\n", l.c_str()), std::fflush(stdout); };
  if (args.size() != 1) return say("--check-pages PACKAGE.zip, or --check-pages --names"), 2;
  if (args[0] == "--names") {
    for (const std::string& n : action_names()) say(n);
    return 0;
  }
  std::ifstream in(fs::u8path(args[0]), std::ios::binary);
  std::string bytes((std::istreambuf_iterator<char>(in)), {}), why;
  if (!in.is_open()) return say("can't read " + args[0]), 2;
  const std::string sum = sha256_hex(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size());
  pages::Package p;
  if (!pages::read_package(std::move(bytes), &p, &why)) return say("wrong: " + why), say("not good"), 1;
  say("pages " + std::to_string(p.about.number) + " of " + p.about.name + ", for launcher " + p.about.launcher + ", interface " + std::to_string(p.about.interface_no));
  say("sha256 " + sum);

  std::error_code ec;
  const fs::path data = fs::temp_directory_path(ec) / ("check-pages-" + std::to_string(getpid()));
  if (o.pages.empty()) return say("this launcher has no pages of its own"), 2;
  const auto whole = fs::absolute(fs::u8path(args[0]), ec).u8string();  // the window's program has a folder of its own
  const std::string at(whole.begin(), whole.end());
  o.pages = {{at, sum}, {at, sum}, o.pages.back()};  // the last are shown whatever is wrong with them: never the package
  const auto text = data.u8string();
  o.data.assign(text.begin(), text.end()), o.check = o.hidden = true, o.width = kSizes[1][0], o.height = kSizes[1][1];
  int code = 2;
  {
    Check c(say);
    code = c.all(o);
    std::string asked;
    for (const std::string& a : c.asked) asked += (asked.empty() ? "" : ", ") + a;
    say("asked for: " + (asked.empty() ? "nothing" : asked));
    if (code == 2) say("not checked: " + c.failed);
  }
  for (int i = 0; i < 20 && (fs::remove_all(data, ec), ec); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));  // Windows: until Chromium's last process has let go
  say(code == 0 ? "good" : "not good");
  return code;
}

}  // namespace rekit::window
