// Windows: the window is a program of its own, on the other end of two pipes. Chromium's sandbox works only in a process
// that CEF's starter program began, so it can't be a library of the launcher.
#define NOMINMAX
#include <windows.h>

#include <filesystem>
#include <thread>
#include <vector>

#include "window/link.h"

namespace rekit::window {
namespace {

std::string last_error(const char* what) { return std::string(what) + " (" + std::to_string(GetLastError()) + ")"; }

class ProgramLink : public Link {
 public:
  ~ProgramLink() override {
    if (process_) {
      if (failed) TerminateJobObject(job_, 1);
      out_.end();
      if (WaitForSingleObject(writer_.native_handle(), 3000) != WAIT_OBJECT_0) CancelSynchronousIo(writer_.native_handle());
      writer_.join();
      CloseHandle(to_), to_ = nullptr;  // the window ends when nothing more can come
      if (WaitForSingleObject(process_, 3000) != WAIT_OBJECT_0) TerminateJobObject(job_, 1), WaitForSingleObject(process_, 3000);
      while (WaitForSingleObject(reader_.native_handle(), 100) != WAIT_OBJECT_0) CancelSynchronousIo(reader_.native_handle());
      reader_.join();
    }
    for (const HANDLE h : {from_, to_, process_, job_})  // the job last: whatever of the window is left ends with it
      if (h) CloseHandle(h);
  }

  bool start(const Options& o, Queue* in, std::string* words) override {
    SECURITY_ATTRIBUTES mine{sizeof mine, nullptr, FALSE};
    HANDLE its[2] = {};  // what the window reads from and writes to
    if (!CreatePipe(&its[0], &to_, &mine, 1 << 16) || !CreatePipe(&from_, &its[1], &mine, 1 << 16)) return *words = last_error("no pipes"), false;
    job_ = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
    limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;  // the launcher gone, however: the window goes too
    if (!job_ || !SetInformationJobObject(job_, JobObjectExtendedLimitInformation, &limit, sizeof limit)) return *words = last_error("no job"), false;

    const std::filesystem::path program = std::filesystem::u8path(o.program);
    std::wstring line = L"\"" + program.wstring() + L"\" --launcher-link=" + std::to_wstring(reinterpret_cast<uintptr_t>(its[0])) + L"," + std::to_wstring(reinterpret_cast<uintptr_t>(its[1]));
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<char> room(size);
    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof si;
    si.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(room.data());
    InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &size);
    UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, its, sizeof its, nullptr, nullptr);  // these two and nothing else
    PROCESS_INFORMATION pi{};
    BOOL started = FALSE;
    for (int i = 0; i < 3 && !started; ++i) {  // again: another start clears every handle's mark meanwhile (rekit/sdl/child.h)
      for (const HANDLE h : its) SetHandleInformation(h, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
      started = CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, TRUE, EXTENDED_STARTUPINFO_PRESENT | CREATE_SUSPENDED | CREATE_NO_WINDOW, nullptr, program.parent_path().c_str(),
                               &si.StartupInfo, &pi);
    }
    if (!started) *words = last_error("the window can't be started");
    DeleteProcThreadAttributeList(si.lpAttributeList);
    for (const HANDLE h : its) CloseHandle(h);
    if (!started) return false;
    AssignProcessToJobObject(job_, pi.hProcess);
    AllowSetForegroundWindow(pi.dwProcessId);  // the launcher was just started by the player: its window may come to the front
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    process_ = pi.hProcess, in_ = in;
    reader_ = std::thread([this] { read_all(); });
    writer_ = std::thread([this] { write_all(); });
    return true;
  }

  bool send(std::string line, const std::string& key) override {
    if (key == "front") AllowSetForegroundWindow(GetProcessId(process_));  // Windows lets only the program in front hand that on
    return out_.push(std::move(line) + "\n", key);
  }
  void wait(int ms) override { in_->wait(ms); }

 private:
  void read_all() {
    Lines lines(kLongestToLauncher);
    std::vector<char> b(65536);
    DWORD n = 0;
    while (ReadFile(from_, b.data(), static_cast<DWORD>(b.size()), &n, nullptr)) {  // half a line at the end is nothing
      bool room = true;
      if (!lines.feed({b.data(), n}, [&](std::string l) { room = room && in_->push(std::move(l)); }) || !room) {
        in_->end("failed protocol the window said too much");
        break;
      }
    }
    in_->end();
  }
  void write_all() {
    for (std::string l;;) {
      if (!out_.take(&l)) {
        if (out_.ended()) return;
        out_.wait(-1);
        continue;
      }
      DWORD n = 0;
      if (!WriteFile(to_, l.data(), static_cast<DWORD>(l.size()), &n, nullptr)) return;
    }
  }

  HANDLE to_ = nullptr, from_ = nullptr, process_ = nullptr, job_ = nullptr;
  Queue* in_ = nullptr;
  Queue out_;
  std::thread reader_, writer_;
};
}  // namespace

std::unique_ptr<Link> make_link() { return std::make_unique<ProgramLink>(); }

}  // namespace rekit::window
