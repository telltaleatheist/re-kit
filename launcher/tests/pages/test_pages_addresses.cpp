// The launcher's pages fetched with its own curl from a stand-in server on this computer: addresses that send too much,
// stop halfway, refuse or never answer (docs/plan-launcher-pages.md, 3.5).
#include <SDL3/SDL.h>

#include <atomic>
#include <chrono>
#include <functional>
#include <thread>

#include "check.h"
#include "count_server.h"
#include "frontend/sdl/sdl_update.h"
#include "pages/fetch.h"
#include "pages_support.h"

using namespace pages_support;
using namespace count_server;
using rekit::pages::Fetch;

namespace {
// One address: each request is answered with `head` and `body`; `endless`: the body again and again until it hangs up.
class Address {
 public:
  Address(std::string head, std::string body, bool endless = false) : head_(std::move(head)), body_(std::move(body)), endless_(endless) {
    start_sockets();
    listen_ = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET, a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    bind(listen_, reinterpret_cast<sockaddr*>(&a), sizeof a);
    socklen_t n = sizeof a;
    getsockname(listen_, reinterpret_cast<sockaddr*>(&a), &n);
    port_ = ntohs(a.sin_port);
    listen(listen_, 8);
    thread_ = std::thread([this] { serve(); });
  }
  ~Address() {
    stop_ = true;
#if defined(_WIN32)
    shutdown(listen_, SD_BOTH);
#else
    shutdown(listen_, SHUT_RDWR);
#endif
    close_socket(listen_), thread_.join();
  }
  std::string url() const { return "http://127.0.0.1:" + std::to_string(port_) + "/zephyr-pages.zip"; }
  int asked() const { return asked_; }
  uint64_t sent() const { return sent_; }

 private:
  bool put(Socket c, const std::string& s) {
#if defined(MSG_NOSIGNAL)
    constexpr int kFlags = MSG_NOSIGNAL;
#else
    constexpr int kFlags = 0;
#endif
    for (size_t at = 0; at < s.size();) {
      const auto n = send(c, s.data() + at, static_cast<int>(s.size() - at), kFlags);
      if (n <= 0) return false;
      at += static_cast<size_t>(n), sent_ += static_cast<uint64_t>(n);
    }
    return true;
  }
  void serve() {
    while (!stop_) {
      const Socket c = accept(listen_, nullptr, nullptr);
      if (c == kNone) return;
#if defined(SO_NOSIGPIPE)
      const int on = 1;
      setsockopt(c, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#endif
      ++asked_;
      char buf[4096];
      recv(c, buf, sizeof buf, 0);
      if (put(c, head_ + "\r\nConnection: close\r\n\r\n"))
        while (put(c, body_) && endless_ && !stop_) std::this_thread::sleep_for(std::chrono::milliseconds(1));
      close_socket(c);
    }
  }
  std::string head_, body_;
  bool endless_;
  Socket listen_ = kNone;
  int port_ = 0;
  std::atomic<bool> stop_{false};
  std::atomic<int> asked_{0};
  std::atomic<uint64_t> sent_{0};
  std::thread thread_;
};

Fetch::Get curl() {
  SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "MEADOW_DOWNLOAD_LOCAL_HTTP", "1", true);
  sdlfe::stop_asking(false);
  return sdlfe::curl_get_pages;
}
double seconds_of(const std::function<void()>& f) {
  const auto from = std::chrono::steady_clock::now();
  f();
  return std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count();
}
std::optional<Fetch::Ended> ended(Fetch& f) {
  for (int i = 0; i < 4000; ++i, std::this_thread::sleep_for(std::chrono::milliseconds(10)))
    if (auto e = f.tick(0)) return e;
  return {};
}
}  // namespace

TEST(launcher_pages_come_from_the_first_address_that_has_them) {
  Place p("addresses");
  const std::string z = zip(page_json(14, "3.0.0")), ok = "HTTP/1.1 200 OK", size = "\r\nContent-Length: ";
  Server dead(Server::kDead);
  Address gone("HTTP/1.1 404 Not Found" + size + "4", "gone"), wrong(ok + size + std::to_string(z.size()), std::string(z.size(), 'x'));
  Address large(ok, std::string(64u << 10, 'x'), true), half(ok + size + std::to_string(z.size()), z.substr(0, z.size() / 2));
  Address good(ok + size + std::to_string(z.size()), z), never(ok, "");
  auto e = entry(14, "3.0.0", z);
  e.urls = {dead.url(), gone.url(), wrong.url(), large.url(), half.url(), good.url(), never.url()};
  Keeper k(p.setup);
  k.order(), k.up(0);
  Fetch f(&k, true, curl());
  f.list({e});
  const auto end = ended(f);
  EXPECT(end && end->came && end->lines.size() == 6 && p.files() == "14");
  if (end)
    for (const std::string& l : end->lines) std::printf("    %s\n", l.c_str());
  EXPECT(end && end->lines.size() == 6 && end->lines[2].find("not the file the list names") != std::string::npos && end->lines[3].find("larger than it should be") != std::string::npos);
  EXPECT(gone.asked() == 1 && large.asked() == 1 && half.asked() == 1 && good.asked() == 1 && never.asked() == 0);
  EXPECT(large.sent() < 64u << 20);  // left as it came, not once it had ended
  EXPECT(start(p) == "14 own13");
}

// No connection, or blocked for good: refused at once, or no answer ever. The start has its pages all the same.
TEST(launcher_pages_with_every_address_refused_or_silent) {
  for (const auto mode : {Server::kDead, Server::kHold}) {
    Place p(mode == Server::kDead ? "refused" : "silent");
    Server a(mode), b(mode), c(mode);
    auto e = entry(14, "3.0.0", zip(page_json(14, "3.0.0")));
    e.urls = {a.url(), b.url(), c.url()};
    Keeper k(p.setup);
    Fetch f(&k, true, curl());
    EXPECT(seconds_of([&] { f.list({e}); }) < 1);
    EXPECT(seconds_of([&] { EXPECT(said(k.order()) == "own13"); k.up(0); }) < 1 && k.said() == "pages 13");
    if (mode == Server::kDead) {
      const auto end = ended(f);
      EXPECT(end && !end->came && end->lines.size() == 3 && k.said() == "pages 13");
    } else {
      for (int i = 0; i < 1000 && a.asked().empty(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
      EXPECT(a.asked().size() == 1 && f.asking() && !f.tick(0));
      EXPECT(seconds_of([&] { f.stop(); }) < 1 && b.asked().empty());  // a quit
    }
    EXPECT(p.files().empty());
  }
}
