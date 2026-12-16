#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "rekit/sources.h"

// The 3DS module: a player's own game dump, decrypted on their own console (a .3ds/.cci cartridge image, a .cxi, or a
// .cia), read forward as a source like a disc image (rekit/disc.h). Its files are the ExeFS ("exefs/code.bin", the
// .code section decompressed, "exefs/icon", ...) and the RomFS tree ("romfs/a/b.bin"), '/'-separated.
//
// It never writes, never decrypts and holds no keys. Whether a dump is encrypted is decided by content: the NCCH header is
// never encrypted, so its hashes are trusted, and a section is plaintext when its own hash matches. Every present
// section failing means "encrypted, or damaged" and the dump is refused with kEncryptedMessage. The NoCrypto flag is
// reported, never relied on.
//
// A game's recipe makes ONE call, register_ds_dump(rules); a game that never calls it carries no 3DS reading.
namespace rekit::ds {

// What the player is told when a dump is encrypted (or too damaged to tell).
inline constexpr const char* kEncryptedMessage =
    "This dump is encrypted, or damaged. Decrypt it on your own 3DS with GodMode9, then pick it again.";

struct Info {
  std::string kind;        // "3DS cartridge image", "3DS CXI", "3DS CIA"
  std::string product;     // "CTR-P-BZLE"
  std::string region;      // from the product code's last letter: "USA", "Europe", ... or "unknown"
  uint64_t program_id = 0;
  std::string version;     // a cartridge's remaster version, a CIA's title version; "" when not read
  std::string title;       // the SMDH's English title, when the ExeFS has an icon
  bool no_crypto_flag = false;  // the header's flag, information only
};

// One check of verify(): a hash the dump carries against the bytes.
struct Check {
  std::string what;
  bool ok = false;
};

class Dump {
 public:
  struct File {
    std::string path;     // "exefs/code.bin", "romfs/dir/file"
    uint64_t size = 0;
    // where the bytes are (the reader's own)
    uint64_t at = 0;
    bool code = false;    // the decompressed .code
    bool packed = false;
  };
  Dump();
  ~Dump();
  Dump(const Dump&) = delete;
  Dump& operator=(const Dump&) = delete;

  // Reads the headers and file tables and checks the hashes that tell encrypted from plaintext. False with `error`: not a
  // 3DS game image, cut short, or kEncryptedMessage (`encrypted()` true).
  bool open(const std::string& path, std::string* error);
  bool encrypted() const { return encrypted_; }
  const Info& info() const { return info_; }
  const std::vector<File>& files() const { return files_; }
  // What open() left out and why ("" when nothing): RomFS names that are not safe path parts, files placed outside the RomFS.
  const std::string& notes() const { return notes_; }
  const File* find(const std::string& path) const;  // any case
  // `n` bytes of `f` from `off`; false when it runs past the file or the dump is cut short.
  bool read(const File& f, uint64_t off, size_t n, uint8_t* out);

  // Every hash the dump carries (exheader, ExeFS and each of its files, the RomFS tree, a CIA's content), reading all of
  // it once. `progress` gets 0..1; false stops it (the result is then incomplete and `cancelled` is set).
  bool verify(std::vector<Check>* checks, bool* cancelled = nullptr, const std::function<bool(double)>& progress = nullptr);

 struct Impl;  // the reader's own

 private:
  std::unique_ptr<Impl> p_;
  bool encrypted_ = false;
  Info info_;
  std::string notes_;
  std::vector<File> files_;
};

// The one call a recipe makes: rules.readers gets a reader that finds the recipe's disc clues inside a dump.
void register_ds_dump(SourceRules& rules);

}  // namespace rekit::ds
