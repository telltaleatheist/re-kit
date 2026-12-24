#pragma once
#include <memory>
#include <string>
#include <vector>

// A game that is a plain folder, updated in place (BT-250; DESIGN.md, A folder's update). The folder is never renamed
// and only what the game's record (rebuild-files.sha256) or the new release names is touched. In the folder, while an
// update is under way: kUpdateStage, with `new/` (the release), `old/` (what each file replaced), `aside/` (what stood in
// a file's or a folder's way), `record` (the launcher's, for after) and the journal. Each new file is renamed over the
// old one, the program last: before that a stop is put back, after it finished, by the next start.
namespace rekit {

// Their names begin as the launcher's own (".rebuild-"): it passes them over at an update and an uninstall.
inline constexpr const char* kUpdateStage = ".rebuild-update";
inline constexpr const char* kUpdateLock = ".rebuild-update.lock";
inline constexpr const char* kUpdateJournal = "journal.txt";

// One update or mend of a folder at a time, over processes. The system frees it when its process ends.
class FolderLock {
 public:
  // Null: held by another (`busy`), or it can't be made there.
  static std::unique_ptr<FolderLock> take(const std::string& folder, bool* busy);
  ~FolderLock();
  FolderLock(const FolderLock&) = delete;
  FolderLock& operator=(const FolderLock&) = delete;

 private:
  FolderLock() = default;
  std::string path_;
#if defined(_WIN32)
  void* file_ = nullptr;
#else
  int file_ = -1;
#endif
};

// Why `folder` can't be updated in place ("" it can): no record of the game's files, the top of a drive, a folder the
// record names that can't be read or written. What the record doesn't name is not looked at.
std::string folder_update_refused(const std::string& folder);

// The stage made, empty, and its `new` (not made): where the release is unpacked. "" with `error`.
std::string stage_folder_update(const std::string& folder, std::string* error);

// `new` checked (all its own record names there, with its sum; none of `stay` in it; every place on the same disk and
// writable) and the journal written; nothing of the copy itself changed. `program`: its path in the folder. `record`:
// the launcher's record's new text, for `record_at` (a path from the folder); "": none. On failure the stage is gone.
bool prepare_folder_update(const std::string& folder, const std::string& program, const std::vector<std::string>& stay,
                           const std::string& record, const std::string& record_at, std::string* error);

// The prepared update put in place by this process. False with `error`: put back as it was.
bool swap_folder_update(const std::string& folder, std::string* error);

// What an update that was swapped or stopped leaves to do. Safe to stop and repeat; nothing without a stage. The caller
// holds the lock.
struct FolderMend {
  enum State { kNothing, kFinished, kPutBack, kNotYet } state = kNothing;  // kNotYet: a file is held; a later start goes on
  std::vector<std::string> kept;  // the player's, now in "kept files": their paths there
  std::vector<std::string> said;  // lines for the log
};
FolderMend mend_folder_update(const std::string& folder);

// Windows: the prepared update put in place by a hidden cmd script once `pid` has ended, under the same lock, and put back
// when a file can't be replaced (kUpdateFailedName beside the script says so); then `restart` is started. The rest is
// mend_folder_update's, at the next start. "" when a path holds a character the script can't carry (% or ").
std::string windows_folder_script(const std::string& folder, unsigned long pid, const std::string& restart);

}  // namespace rekit
