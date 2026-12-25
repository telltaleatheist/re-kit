#include "window_support.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iterator>
#include <mutex>
#include <sstream>
#include <thread>

#if defined(_WIN32)
#define NOMINMAX
#include <winsock2.h>
#include <windows.h>
#include <process.h>
#include <propsys.h>
#include <initguid.h>
#include <propkey.h>
#include <psapi.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <winternl.h>
#else
#include <arpa/inet.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif
#if defined(__APPLE__)
#include <libproc.h>
#include <mach/mach_time.h>
#include <mach-o/dyld.h>
#include <sys/clonefile.h>
#include <sys/sysctl.h>
extern "C" int sandbox_check(pid_t, const char* operation, int type, ...);
#elif defined(__linux__)
#include <dlfcn.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <cstddef>
#endif

namespace fs = std::filesystem;

namespace window_test {

#if defined(_WIN32)
bool windows_are_seen() {
  USEROBJECTFLAGS f{};
  DWORD n = 0;
  return !GetUserObjectInformationW(GetProcessWindowStation(), UOI_FLAGS, &f, sizeof f, &n) || (f.dwFlags & WSF_VISIBLE);
}

Pin pin_of(unsigned long long window) {
  Pin p;
  IPropertyStore* s = nullptr;
  if (FAILED(SHGetPropertyStoreForWindow(reinterpret_cast<HWND>(static_cast<uintptr_t>(window)), IID_PPV_ARGS(&s)))) return p;
  const auto words = [&](const PROPERTYKEY& key) {
    PROPVARIANT v{};
    std::string out;
    if (SUCCEEDED(s->GetValue(key, &v)) && v.vt == VT_LPWSTR) {
      const auto u = fs::path(v.pwszVal).u8string();
      out.assign(u.begin(), u.end());
    }
    PropVariantClear(&v);
    return out;
  };
  p = {words(PKEY_AppUserModel_RelaunchCommand), words(PKEY_AppUserModel_RelaunchDisplayNameResource), words(PKEY_AppUserModel_RelaunchIconResource), words(PKEY_AppUserModel_ID)};
  s->Release();
  return p;
}
#endif

void set_env(const char* name, const std::string& value) {
#if defined(_WIN32)
  _putenv_s(name, value.c_str());
#else
  setenv(name, value.c_str(), 1);
#endif
}

fs::path self() {
#if defined(_WIN32)
  wchar_t b[4096];
  return fs::path(std::wstring(b, GetModuleFileNameW(nullptr, b, 4096)));
#elif defined(__APPLE__)
  char b[4096];
  uint32_t n = sizeof b;
  _NSGetExecutablePath(b, &n);
  return fs::canonical(b);
#else
  return fs::read_symlink("/proc/self/exe");
#endif
}

int run_program(const fs::path& program) {
#if defined(_WIN32)
  const std::wstring quoted = L"\"" + program.wstring() + L"\"";
  return static_cast<int>(_wspawnl(_P_WAIT, program.c_str(), quoted.c_str(), nullptr));
#else
  const std::string name = program.string();
  char* const args[] = {const_cast<char*>(name.c_str()), nullptr};
  pid_t p = 0;
  int s = 0;
  if (posix_spawn(&p, name.c_str(), nullptr, nullptr, args, environ) || waitpid(p, &s, 0) != p) return -1;
  return WIFEXITED(s) ? WEXITSTATUS(s) : 128 + WTERMSIG(s);
#endif
}

#if defined(_WIN32)
#define popen _popen
#define pclose _pclose
#endif
std::string command_output(const std::string& command) {
  FILE* const f = popen(command.c_str(), "r");
  std::string out;
  char b[4096];
  for (size_t n; f && (n = fread(b, 1, sizeof b, f)) > 0;) out.append(b, n);
  if (f) pclose(f);
  return out;
}

std::string output_of(const std::string& program) {
#if defined(_WIN32)
  return command_output("\"\"" + program + "\" 2>&1\"");
#else
  return command_output("'" + program + "' 2>&1");
#endif
}

double processor_seconds() {
#if defined(_WIN32)
  FILETIME made, ended, kernel, user;
  GetProcessTimes(GetCurrentProcess(), &made, &ended, &kernel, &user);
  return static_cast<double>(kernel.dwLowDateTime + static_cast<uint64_t>(user.dwLowDateTime)) / 1e7;
#else
  return static_cast<double>(std::clock()) / CLOCKS_PER_SEC;
#endif
}

std::vector<Process> processes_of(const std::string& window_program) {
  std::vector<Process> out;
  std::error_code ec;
  const fs::path folder = fs::canonical(fs::path(window_program).parent_path(), ec);
#if defined(_WIN32)
  const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  PROCESSENTRY32W e{sizeof e};
  using Query = NTSTATUS(NTAPI*)(HANDLE, int, void*, ULONG, ULONG*);
  const auto query = reinterpret_cast<Query>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess")));
  for (BOOL more = Process32FirstW(all, &e); more; more = Process32NextW(all, &e)) {
    const HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, e.th32ProcessID);
    if (!p) continue;
    wchar_t name[4096];
    DWORD n = 4096;
    if (QueryFullProcessImageNameW(p, 0, name, &n) && fs::equivalent(fs::path(std::wstring(name, n)).parent_path(), folder, ec)) {
      std::vector<char> b(1 << 16);
      ULONG got = 0;
      const bool line = query(p, 60 /* ProcessCommandLineInformation */, b.data(), static_cast<ULONG>(b.size()), &got) >= 0;
      const UNICODE_STRING* s = reinterpret_cast<const UNICODE_STRING*>(b.data());
      const std::wstring words = line ? std::wstring(s->Buffer, s->Length / 2) : std::wstring();
      out.push_back({static_cast<long>(e.th32ProcessID), words.find(L"--type=renderer") != std::wstring::npos, words.find(L"--type=gpu-process") != std::wstring::npos});
    }
    CloseHandle(p);
  }
  CloseHandle(all);
#elif defined(__APPLE__)
  std::vector<pid_t> all(20000);
  all.resize(static_cast<size_t>(std::max(0, proc_listallpids(all.data(), static_cast<int>(all.size() * sizeof(pid_t))))));
  for (const pid_t p : all) {
    char path[PROC_PIDPATHINFO_MAXSIZE];
    if (proc_pidpath(p, path, sizeof path) <= 0 || std::string(path).rfind(folder.string() + "/", 0) != 0) continue;
    int want[] = {CTL_KERN, KERN_PROCARGS2, p};
    std::vector<char> b(1 << 18);
    size_t n = b.size();
    if (sysctl(want, 3, b.data(), &n, nullptr, 0)) n = 0;
    const std::string words(b.data(), n);
    out.push_back({p, words.find("--type=renderer") != std::string::npos, words.find("--type=gpu-process") != std::string::npos});
  }
#else
  for (const fs::directory_entry& d : fs::directory_iterator("/proc", ec)) {
    const long pid = std::atol(d.path().filename().c_str());
    if (pid <= 0) continue;
    std::string exe = fs::read_symlink(d.path() / "exe", ec).string();
    if (ec || exe.rfind(folder.string() + "/", 0) != 0) continue;
    std::ifstream in(d.path() / "cmdline", std::ios::binary);
    const std::string line((std::istreambuf_iterator<char>(in)), {});
    out.push_back({pid, line.find("--type=renderer") != std::string::npos, line.find("--type=gpu-process") != std::string::npos});
  }
#endif
  return out;
}

Used used_by(const std::vector<Process>& all) {
  Used u;
  for (const Process& one : all) {
#if defined(_WIN32)
    const HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, static_cast<DWORD>(one.pid));
    if (!p) continue;
    PROCESS_MEMORY_COUNTERS_EX m{};
    FILETIME made, ended, kernel, user;
    if (GetProcessMemoryInfo(p, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m), sizeof m)) u.megabytes += static_cast<double>(m.PrivateUsage) / 1048576;
    if (GetProcessTimes(p, &made, &ended, &kernel, &user)) u.seconds += static_cast<double>(kernel.dwLowDateTime + static_cast<uint64_t>(user.dwLowDateTime)) / 1e7;
    CloseHandle(p);
#elif defined(__APPLE__)
    rusage_info_v4 r{};
    static const double tick = [] { mach_timebase_info_data_t t; mach_timebase_info(&t); return static_cast<double>(t.numer) / t.denom / 1e9; }();
    if (proc_pid_rusage(static_cast<pid_t>(one.pid), RUSAGE_INFO_V4, reinterpret_cast<rusage_info_t*>(&r))) continue;
    u.megabytes += static_cast<double>(r.ri_phys_footprint) / 1048576, u.seconds += static_cast<double>(r.ri_user_time + r.ri_system_time) * tick;
#else
    const std::string of = "/proc/" + std::to_string(one.pid);
    std::ifstream in(of + "/smaps_rollup"), stat(of + "/stat");
    for (std::string l; std::getline(in, l);)
      if (l.rfind("Pss:", 0) == 0) u.megabytes += std::atof(l.c_str() + 4) / 1024;
    std::string l;
    std::getline(stat, l);
    l = l.substr(std::min(l.size(), l.rfind(')') + 1));  // from the third field on
    std::istringstream fields(l);
    std::string skip;
    double user = 0, kernel = 0;
    for (int i = 3; i < 14; ++i) fields >> skip;
    fields >> user >> kernel;
    u.seconds += (user + kernel) / static_cast<double>(sysconf(_SC_CLK_TCK));
#endif
  }
  return u;
}

void end_process(long pid) {
#if defined(_WIN32)
  if (const HANDLE p = OpenProcess(PROCESS_TERMINATE, FALSE, static_cast<DWORD>(pid))) TerminateProcess(p, 1), CloseHandle(p);
#else
  kill(static_cast<pid_t>(pid), SIGTERM);
#endif
}

bool sandboxed(long pid) {
#if defined(_WIN32)  // the lowest level of rights there is, or a container's
  const HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
  HANDLE t = nullptr;
  if (!p || !OpenProcessToken(p, TOKEN_QUERY, &t)) return p && (CloseHandle(p), false);
  char b[256];
  DWORD n = 0, container = 0;
  bool low = false;
  if (GetTokenInformation(t, TokenIntegrityLevel, b, sizeof b, &n)) {
    const PSID sid = reinterpret_cast<TOKEN_MANDATORY_LABEL*>(b)->Label.Sid;
    low = *GetSidSubAuthority(sid, *GetSidSubAuthorityCount(sid) - 1u) < SECURITY_MANDATORY_LOW_RID;
  }
  GetTokenInformation(t, TokenIsAppContainer, &container, sizeof container, &n);
  CloseHandle(t), CloseHandle(p);
  return low || container;
#elif defined(__APPLE__)
  return sandbox_check(static_cast<pid_t>(pid), "file-read-data", 1 /* a path */, "/etc/hosts") != 0;
#else  // system calls filtered, and in a process numbering of its own
  std::ifstream in("/proc/" + std::to_string(pid) + "/status");
  bool filtered = false, own = false;
  for (std::string l; std::getline(in, l);) {
    filtered = filtered || l == "Seccomp:\t2";
    own = own || (l.rfind("NSpid:", 0) == 0 && std::count(l.begin(), l.end(), '\t') > 1);
  }
  return filtered && own;
#endif
}

#if defined(_WIN32)
using Socket = SOCKET;
#define poll WSAPoll
#define close_socket closesocket
#else
using Socket = int;
#define close_socket ::close
#endif

struct Listener::Side {
  Socket tcp{}, udp{};
  bool ok = false;
  std::atomic<bool> stop{false};
  std::mutex m;
  std::vector<std::string> heard;
  std::thread t;
};

Listener::Listener(int port) : s_(std::make_unique<Side>()) {
#if defined(_WIN32)
  WSADATA d;
  WSAStartup(MAKEWORD(2, 2), &d);
#endif
  sockaddr_in a{};
  a.sin_family = AF_INET, a.sin_port = htons(static_cast<uint16_t>(port)), a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  s_->tcp = socket(AF_INET, SOCK_STREAM, 0), s_->udp = socket(AF_INET, SOCK_DGRAM, 0);
#if !defined(_WIN32)
  const int yes = 1;
  setsockopt(s_->tcp, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
#endif
  s_->ok = !bind(s_->tcp, reinterpret_cast<sockaddr*>(&a), sizeof a) && !listen(s_->tcp, 16) && !bind(s_->udp, reinterpret_cast<sockaddr*>(&a), sizeof a);
  if (!s_->ok) return;
  s_->t = std::thread([s = s_.get()] {
    while (!s->stop) {
      pollfd p[2] = {{s->tcp, POLLIN, 0}, {s->udp, POLLIN, 0}};
      if (poll(p, 2, 50) <= 0) continue;
      char b[300];
      if (p[0].revents) {
        const Socket c = accept(s->tcp, nullptr, nullptr);
        pollfd q = {c, POLLIN, 0};
        const auto n = poll(&q, 1, 300) > 0 ? recv(c, b, sizeof b, 0) : 0;
        std::lock_guard<std::mutex> l(s->m);
        const std::string first(b, n > 0 ? static_cast<size_t>(n) : 0);
        s->heard.push_back("tcp " + first.substr(0, first.find('\r')));
        close_socket(c);
      }
      if (p[1].revents) {
        recv(s->udp, b, sizeof b, 0);
        std::lock_guard<std::mutex> l(s->m);
        s->heard.push_back("udp");
      }
    }
  });
}
Listener::~Listener() {
  s_->stop = true;
  if (s_->t.joinable()) s_->t.join();
  close_socket(s_->tcp), close_socket(s_->udp);
}
bool Listener::ok() const { return s_->ok; }
std::vector<std::string> Listener::heard() {
  std::lock_guard<std::mutex> l(s_->m);
  return s_->heard;
}

bool stand_in(int argc, char** argv, int* code) {
  const char* kind_text = std::getenv("REKIT_WINDOW_STAND_IN");
  if (!kind_text || argc != 2 || std::strncmp(argv[1], "--launcher-link=", 16)) return false;
  const std::string kind = kind_text;
#if defined(_WIN32)
  const HANDLE to = reinterpret_cast<HANDLE>(std::strtoull(std::strchr(argv[1], ',') + 1, nullptr, 10));
  const auto say = [&](const std::string& s) {
    DWORD n = 0;
    return WriteFile(to, s.data(), static_cast<DWORD>(s.size()), &n, nullptr) != 0;
  };
  if (kind.rfind("no_sandbox ", 0) == 0) {  // the real window, begun without what CEF's starter program gives it
    const HMODULE window = LoadLibraryExW(fs::path(kind.substr(11)).replace_extension(".dll").c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    using Run = int (*)(HINSTANCE, LPWSTR, int, void*, void*);
    const auto run = window ? reinterpret_cast<Run>(reinterpret_cast<void*>(GetProcAddress(window, "RunWinMain"))) : nullptr;
    return *code = run ? run(GetModuleHandleW(nullptr), GetCommandLineW(), 0, nullptr, nullptr) : 1, true;
  }
#else
  const auto say = [](const std::string& s) { return send(3, s.data(), s.size(), MSG_NOSIGNAL) == static_cast<ssize_t>(s.size()); };
#endif
  const std::string hello = "hello 1 a stand-in\n";
  if (kind == "version") say("hello 99 a stand-in\n");
  if (kind == "half") say(hello + "log whole\nfailed start half a li");
  if (kind == "unknown") say(hello + "sing a song\n");
  if (kind == "wrong") say(hello + "action 1 format_disk {}\naction 2 play {}\naction 3 quit {}\n");
  if (kind == "long") say(hello + "log " + std::string(1 << 20, 'x'));
  if (kind == "flood" && say(hello)) while (say("log again\n")) {}
  if (kind != "half") std::this_thread::sleep_for(std::chrono::seconds(kind == "stuck" ? 30 : 5));
  return *code = 0, true;
}

#if defined(__linux__)
namespace {
struct X {  // of libX11, without its headers
  void* lib = dlopen("libX11.so.6", RTLD_NOW);
  template <class F>
  F* get(const char* name) const { return lib ? reinterpret_cast<F*>(dlsym(lib, name)) : nullptr; }
  void* display = lib ? get<void*(const char*)>("XOpenDisplay")(nullptr) : nullptr;
  ~X() { if (display) get<int(void*)>("XCloseDisplay")(display); }
};
}  // namespace

std::string x_class(unsigned long window) {
  const X x;
  char* hint[2] = {};  // XClassHint: the name, the class
  if (!x.display || !x.get<int(void*, unsigned long, char**)>("XGetClassHint")(x.display, window, hint)) return {};
  return hint[1];
}

unsigned x_color(unsigned long window, int at_x, int at_y) {
  const X x;
  void* const image = x.display ? x.get<void*(void*, unsigned long, int, int, unsigned, unsigned, unsigned long, int)>("XGetImage")(x.display, window, at_x, at_y, 1, 1, ~0ul, 2 /* ZPixmap */) : nullptr;
  if (!image) return 0;
  const unsigned c = static_cast<unsigned>(x.get<unsigned long(void*, int, int)>("XGetPixel")(image, 0, 0)) & 0xffffff;
  return x.get<int(void*)>("XDestroyImage")(image), c;
}

void x_close(unsigned long window) {
  const X x;
  if (!x.display) return;
  const auto atom = [&](const char* name) { return x.get<unsigned long(void*, const char*, int)>("XInternAtom")(x.display, name, 0); };
  long event[24] = {33 /* ClientMessage */, 0, 1, 0, static_cast<long>(window), static_cast<long>(atom("WM_PROTOCOLS")), 32, static_cast<long>(atom("WM_DELETE_WINDOW"))};
  x.get<int(void*, unsigned long, int, long, void*)>("XSendEvent")(x.display, window, 0, 0, event);
}

bool x_drag(unsigned long window, const std::string& file, int at_x, int at_y, bool let_go) {
  const X x;
  if (!x.display) return false;
  const auto atom = [&](const char* name) { return x.get<unsigned long(void*, const char*, int)>("XInternAtom")(x.display, name, 0); };
  const unsigned long root = x.get<unsigned long(void*)>("XDefaultRootWindow")(x.display), selection = atom("XdndSelection");
  const unsigned long from = x.get<unsigned long(void*, unsigned long, int, int, unsigned, unsigned, unsigned, unsigned long, unsigned long)>("XCreateSimpleWindow")(x.display, root, 0, 0, 1, 1, 0, 0, 0);
  x.get<int(void*, unsigned long, unsigned long, unsigned long)>("XSetSelectionOwner")(x.display, selection, from, 0);
  const auto send = [&](const char* what, long a = 0, long b = 0, long c = 0, long d = 0) {
    long event[24] = {33, 0, 1, 0, static_cast<long>(window), static_cast<long>(atom(what)), 32, static_cast<long>(from), a, b, c, d};
    x.get<int(void*, unsigned long, int, long, void*)>("XSendEvent")(x.display, window, 0, 0, event), x.get<int(void*)>("XFlush")(x.display);
  };
  const std::string uri = "file://" + file + "\r\n";
  bool accepted = false;
  send("XdndEnter", 5L << 24, static_cast<long>(atom("text/uri-list")));
  for (int i = 0; i < 25; ++i) {
    if (i < 15) send("XdndPosition", 0, static_cast<long>(at_x + i) << 16 | at_y, 0, static_cast<long>(atom("XdndActionCopy")));
    if (i == 15) let_go ? send("XdndDrop", 0, 0) : send("XdndLeave");
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    while (x.get<int(void*)>("XPending")(x.display)) {
      long e[24] = {};
      x.get<int(void*, void*)>("XNextEvent")(x.display, e);
      if (static_cast<int>(e[0]) == 33 && static_cast<unsigned long>(e[5]) == atom("XdndStatus")) accepted = e[8] & 1;
      if (static_cast<int>(e[0]) != 30) continue;  // SelectionRequest: owner, requestor, selection, target, property, time
      x.get<int(void*, unsigned long, unsigned long, unsigned long, int, int, const unsigned char*, int)>("XChangeProperty")(
          x.display, static_cast<unsigned long>(e[5]), static_cast<unsigned long>(e[8]), static_cast<unsigned long>(e[7]), 8, 0, reinterpret_cast<const unsigned char*>(uri.data()), static_cast<int>(uri.size()));
      long is[24] = {31 /* SelectionNotify */, 0, 1, 0, e[5], e[6], e[7], e[8], e[9]};
      x.get<int(void*, unsigned long, int, long, void*)>("XSendEvent")(x.display, static_cast<unsigned long>(e[5]), 0, 0, is), x.get<int(void*)>("XFlush")(x.display);
    }
  }
  return accepted;
}

int in_a_child(const std::function<int()>& f) {
  std::fflush(stdout);
  const pid_t p = fork();
  if (p == 0) {
    const int code = f();
    std::fflush(stdout);
    _exit(code);
  }
  int s = 0;
  return waitpid(p, &s, 0) == p && WIFEXITED(s) ? WEXITSTATUS(s) : -1;
}

bool refuse_namespaces(bool rights_only) {
  constexpr unsigned kUser = 0x10000000, kOthers = 0x20000000 | 0x40000000 | 0x00020000 | 0x08000000 | 0x04000000;
  constexpr unsigned kDeny = SECCOMP_RET_ERRNO | EPERM;
  sock_filter f[] = {BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr)),
                     BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_clone3, 0, 1), BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | ENOSYS),
                     BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_chroot, 0, 1), BPF_STMT(BPF_RET | BPF_K, kDeny),
                     BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_clone, 1, 0), BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_unshare, 0, 3),
                     BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, args[0])),
                     BPF_JUMP(BPF_JMP | BPF_JSET | BPF_K, rights_only ? kOthers : kUser | kOthers, 0, 1), BPF_STMT(BPF_RET | BPF_K, kDeny),
                     BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW)};
  sock_fprog p = {static_cast<unsigned short>(std::size(f)), f};
  return !prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) && !prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &p);
}
#endif
#if defined(__APPLE__)
bool copy_app(const fs::path& from, const fs::path& to) { return clonefile(from.c_str(), to.c_str(), 0) == 0; }
#endif

#if defined(_WIN32)
HeldLock::HeldLock(const char* name) : h_(CreateMutexA(nullptr, TRUE, name)) {}
HeldLock::~HeldLock() { CloseHandle(h_); }
bool HeldLock::wanted() const {
  PUBLIC_OBJECT_BASIC_INFORMATION now{};
  static const auto query = reinterpret_cast<decltype(&NtQueryObject)>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryObject")));
  return !h_ || query(h_, ObjectBasicInformation, &now, sizeof now, nullptr) != 0 || now.HandleCount != 1;
}
#endif

}  // namespace window_test
