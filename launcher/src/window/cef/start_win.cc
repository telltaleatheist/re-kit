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
#include <cstring>
#include <cwchar>
#include <filesystem>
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

// Chromium reads Google Chrome's own list at every start (HKCU, Software/Google/Common/Rlz: how Chrome was promoted) and
// has no switch for it. Without the list's lock it leaves it alone, so it is told that there is none: its call goes
// through its table of what it takes from Windows, changed here in our process alone (docs/launcher-window.md).
HANDLE WINAPI no_lock_of_chrome(LPSECURITY_ATTRIBUTES how, BOOL mine, LPCWSTR name) {
  if (name && std::wcscmp(name, L"{A946A6A9-917E-4949-B9BC-6BADA8C7FD63}") == 0) return SetLastError(ERROR_ACCESS_DENIED), nullptr;
  return CreateMutexW(how, mine, name);
}
bool keep_from_chrome() {
  auto* const at = reinterpret_cast<BYTE*>(GetModuleHandleW(L"libcef.dll"));
  if (!at) return false;
  const auto* const head = reinterpret_cast<const IMAGE_NT_HEADERS*>(at + reinterpret_cast<const IMAGE_DOS_HEADER*>(at)->e_lfanew);
  const DWORD imports = head->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
  bool found = false;
  for (auto* from = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(at + imports); imports && from->Name; ++from) {
    if (!from->OriginalFirstThunk) continue;
    auto* name = reinterpret_cast<const IMAGE_THUNK_DATA*>(at + from->OriginalFirstThunk);
    for (auto* to = reinterpret_cast<IMAGE_THUNK_DATA*>(at + from->FirstThunk); name->u1.AddressOfData; ++name, ++to) {
      if (IMAGE_SNAP_BY_ORDINAL(name->u1.Ordinal) || std::strcmp(reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(at + name->u1.AddressOfData)->Name, "CreateMutexW")) continue;
      DWORD was = 0;
      if (!VirtualProtect(&to->u1.Function, sizeof to->u1.Function, PAGE_READWRITE, &was)) return false;
      to->u1.Function = reinterpret_cast<ULONG_PTR>(&no_lock_of_chrome);
      VirtualProtect(&to->u1.Function, sizeof to->u1.Function, was, &was);
      found = true;
    }
  }
  return found;
}

// Started by hand, or by a pin to it: the launcher whose window this is, in the folder above.
bool start_launcher() {
#if defined(REKIT_LAUNCHER_PROGRAM)
  int n = 0;
  LPWSTR* const words = CommandLineToArgvW(GetCommandLineW(), &n);
  LocalFree(words);
  std::wstring at(32768, L'\0');
  at.resize(GetModuleFileNameW(nullptr, at.data(), static_cast<DWORD>(at.size())));
  const std::filesystem::path program = std::filesystem::path(at).parent_path().parent_path() / wide(REKIT_LAUNCHER_PROGRAM);
  std::error_code ec;
  if (n != 1 || !std::filesystem::is_regular_file(program, ec)) return false;
  std::wstring line = L"\"" + program.wstring() + L"\"";
  STARTUPINFOW si{sizeof si};
  PROCESS_INFORMATION pi{};
  if (!CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, program.parent_path().c_str(), &si, &pi)) return false;
  AllowSetForegroundWindow(pi.dwProcessId);
  CloseHandle(pi.hThread), CloseHandle(pi.hProcess);
  return true;
#else
  return false;
#endif
}

int run(void* sandbox) {
  const std::wstring line = GetCommandLineW();
  CefMainArgs args(GetModuleHandleW(nullptr));
  if (line.find(L" --type=") != std::wstring::npos) return CefExecuteProcess(args, new App, sandbox);
  const size_t at = line.find(L" --launcher-link=");
  if (at == std::wstring::npos) {
    if (start_launcher()) return 0;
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
  if (!keep_from_chrome()) Host::log("Google Chrome's own list may be read");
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
