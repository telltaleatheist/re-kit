// Windows' window program, and each of Chromium's processes: a library that CEF's starter program (bootstrap.exe, under
// the window's name, beside it) loads. Chromium's sandbox comes only that way. The launcher starts it with two pipes.
#if !defined(NOMINMAX)
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <shobjidl.h>

#include <chrono>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "include/base/cef_callback.h"
#include "include/cef_sandbox_win.h"
#include "include/cef_task.h"
#include "include/wrapper/cef_closure_task.h"
#include "window/cef/app.h"

using namespace rekit::window;

namespace {
HANDLE g_from = nullptr, g_to = nullptr;

void say(std::string line) {
  static std::mutex m;
  std::lock_guard<std::mutex> l(m);
  line += '\n';
  DWORD n = 0;
  WriteFile(g_to, line.data(), static_cast<DWORD>(line.size()), &n, nullptr);
}

void read_all(Lines* lines) {
  std::vector<char> b(65536);
  DWORD n = 0;
  while (ReadFile(g_from, b.data(), static_cast<DWORD>(b.size()), &n, nullptr) && lines->feed({b.data(), n}, [](std::string l) {
    CefPostTask(TID_UI, base::BindOnce([](std::string l) {
      if (Host::get()) Host::get()->line(l);
    }, std::move(l)));
  })) {}
  CefPostTask(TID_UI, base::BindOnce([] {
    if (Host::get()) Host::get()->end();
  }));
  Sleep(2500);
  TerminateProcess(GetCurrentProcess(), 1);
}

std::wstring wide(const std::string& s) {
  std::wstring w(static_cast<size_t>(MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0)), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), static_cast<int>(w.size()));
  return w;
}

int run(void* sandbox) {
  const std::wstring line = GetCommandLineW();
  CefMainArgs args(GetModuleHandleW(nullptr));
  if (line.find(L" --type=") != std::wstring::npos) return CefExecuteProcess(args, new App, sandbox);
  const size_t at = line.find(L" --launcher-link=");
  if (at == std::wstring::npos) {
    if (GetFileType(GetStdHandle(STD_ERROR_HANDLE)) != FILE_TYPE_UNKNOWN) std::fprintf(stderr, "%s", kByHand), std::fflush(stderr);
    else MessageBoxW(nullptr, wide(kByHand).c_str(), L"The launcher's window", MB_OK | MB_ICONINFORMATION);
    return 2;
  }
  wchar_t* next = nullptr;
  g_from = reinterpret_cast<HANDLE>(std::wcstoull(line.c_str() + at + 17, &next, 10));
  g_to = reinterpret_cast<HANDLE>(std::wcstoull(next + 1, nullptr, 10));
  for (const HANDLE h : {g_from, g_to}) SetHandleInformation(h, HANDLE_FLAG_INHERIT, 0);

  static Lines lines(kLongestToWindow);
  std::string hello;
  DWORD n = 0;
  for (char c; hello.empty() && ReadFile(g_from, &c, 1, &n, nullptr) && n == 1;) lines.feed({&c, 1}, [&](std::string l) { hello = std::move(l); });
  Host host(say);
  if (hello.empty() || !host.hello(hello)) return 1;
  if (host.options().hidden) SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);  // no box for a crash: Chromium's other processes take this over
  if (!sandbox) return Host::failed("sandbox", "Chromium's sandbox can't start on this computer"), 1;  // never without it
  SetCurrentProcessExplicitAppUserModelID(wide(host.options().app_id).c_str());
  CefSettings settings;
  CefRefPtr<App> app = new App(&host);
  app->settings(&settings);
  host.on_broken = [] { TerminateProcess(GetCurrentProcess(), 1); };
  if (!CefInitialize(args, settings, app, sandbox)) return Host::failed("start", "Chromium didn't start (" + std::to_string(CefGetExitCode()) + ")"), 1;
  Host::log("Chromium's sandbox: on");
  host.on_gone = [] { CefQuitMessageLoop(); };
  host.started();
  std::thread(read_all, &lines).detach();
  CefRunMessageLoop();
  CefShutdown();
  TerminateProcess(GetCurrentProcess(), 0);  // read_all() may still be waiting
  return 0;
}
}  // namespace

CEF_BOOTSTRAP_EXPORT int RunWinMain(HINSTANCE, LPWSTR, int, void* sandbox_info, cef_version_info_t*) { return run(sandbox_info); }
