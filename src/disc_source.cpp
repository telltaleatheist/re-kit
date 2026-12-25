// The disc module's part of the walk (rekit/disc_images.h): disc images and cue sheets inside archives and on disk.
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>

#include "rekit/cue_audio.h"
#include "rekit/disc.h"
#include "rekit/disc_images.h"
#include "rekit/nrg.h"
#include "narrow.h"
#include "source_modules.h"

namespace rekit {
namespace fs = std::filesystem;
namespace {

std::string lower(std::string s) {
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}
bool ends(const std::string& s, const std::string& e) {
  return s.size() >= e.size() && s.compare(s.size() - e.size(), e.size(), e) == 0;
}
void take(Found& f, const Identity& id) {
  f.game = id.game, f.version = id.version, f.rank = id.rank;
}

// A forward reader of a disc image's 2048-byte sectors from a stream.
class SectorStream {
 public:
  explicit SectorStream(ArchiveReader::ReadFn read) : read_(std::move(read)) {}
  // Sector `n` (not before the last one read), into `out`.
  bool get(uint64_t n, uint8_t* out) {
    if (n < next_) return false;
    while (next_ <= n) {
      size_t got = 0;
      while (got < 2048) {
        const int64_t r = read_(out + got, 2048 - got);
        if (r <= 0) return false;
        got += static_cast<size_t>(r);
      }
      ++next_;
    }
    return true;
  }

 private:
  ArchiveReader::ReadFn read_;
  uint64_t next_ = 0;
};

// A ReadFn that gives `prefix` first, then the rest of `rest`.
ArchiveReader::ReadFn prefixed(std::vector<uint8_t> prefix, ArchiveReader::ReadFn rest) {
  auto st = std::make_shared<std::pair<std::vector<uint8_t>, size_t>>(std::move(prefix), 0);
  return [st, rest](uint8_t* buf, size_t n) -> int64_t {
    if (st->second < st->first.size()) {
      const size_t k = std::min(n, st->first.size() - st->second);
      std::memcpy(buf, st->first.data() + st->second, k);
      st->second += k;
      return static_cast<int64_t>(k);
    }
    return rest(buf, n);
  };
}

// A disc image read from a stream: its kind (raw or 2048-byte sectors), its
// volume label, and the first disc clue its top folder lists (read when the
// stream reaches it).
struct ImageInfo {
  bool image = false, raw = false;
  int offset = 0;
  std::string label;
  const Clue* clue = nullptr;
  std::vector<uint8_t> bytes;
};
ImageInfo read_image(ArchiveReader::ReadFn read, const std::vector<const Clue*>& clues) {
  ImageInfo info;
  std::vector<uint8_t> head;
  head.resize(17 * 2352);
  size_t got = 0;
  while (got < head.size()) {
    const int64_t r = read(head.data() + got, head.size() - got);
    if (r <= 0) break;
    got += static_cast<size_t>(r);
  }
  head.resize(got);
  static const uint8_t sync[12] = {0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0};
  ArchiveReader::ReadFn cooked;
  if (head.size() >= 2352 && std::memcmp(head.data(), sync, 12) == 0) {
    info.raw = true;
    info.offset = head[15] == 2 ? 24 : 16;
    cooked = cooked_sectors(prefixed(head, read), info.offset);
  } else if (head.size() > 0x8006 && std::memcmp(head.data() + 0x8001, "CD001", 5) == 0) {
    cooked = prefixed(head, read);
  } else {
    return info;  // not a data track (an audio track, or not an image)
  }
  SectorStream s(cooked);
  uint8_t pvd[2048];
  if (!s.get(16, pvd) || std::memcmp(pvd + 1, "CD001", 5) != 0) return info;
  info.image = true;
  info.label.assign(reinterpret_cast<char*>(pvd + 40), 32);
  while (!info.label.empty() && info.label.back() == ' ') info.label.pop_back();
  uint32_t root, root_size;
  std::memcpy(&root, pvd + 156 + 2, 4);
  std::memcpy(&root_size, pvd + 156 + 10, 4);
  // The root directory: the clue's extent and size.
  uint32_t at = 0, size = 0;
  uint8_t sec[2048];
  for (uint32_t i = 0; i < (root_size + 2047) / 2048 && !at; ++i) {
    if (!s.get(root + i, sec)) return info;
    for (uint32_t o = 0; o < 2048 && sec[o];) {
      const uint8_t len = sec[o];
      const uint8_t nl = sec[o + 32];
      std::string name(reinterpret_cast<char*>(sec + o + 33), nl);
      name = lower(name.substr(0, name.find(';')));
      for (const Clue* c : clues)
        if (name == c->path) {
          std::memcpy(&at, sec + o + 2, 4);
          std::memcpy(&size, sec + o + 10, 4);
          info.clue = c;
          break;
        }
      if (at) break;
      o += len;
    }
  }
  if (!at || size > info.clue->limit) {
    info.clue = nullptr;
    return info;
  }
  info.bytes.resize(size);
  for (uint32_t i = 0; i * 2048 < size; ++i) {
    if (!s.get(at + i, sec)) {
      info.bytes.clear();
      info.clue = nullptr;
      return info;
    }
    std::memcpy(info.bytes.data() + i * 2048, sec, std::min<size_t>(2048, size - i * 2048));
  }
  return info;
}

// What the walk lists of a cue's AUDIO tracks: each once, where it is in its file.
std::vector<detail::CueTrackAt> audio_tracks(const std::vector<CueTrack>& tracks) {
  std::vector<detail::CueTrackAt> out;
  for (size_t i = 0; i < tracks.size(); ++i) {
    const CueTrack& t = tracks[i];
    if (!t.audio) continue;
    detail::CueTrackAt a;
    a.file = t.file, a.number = t.number, a.start = t.index1 * 2352, a.high_first = t.motorola, a.type = t.type;
    if (i + 1 < tracks.size() && tracks[i + 1].file == t.file)
      a.end = (tracks[i + 1].index0 >= 0 ? tracks[i + 1].index0 : tracks[i + 1].index1) * 2352;
    a.kind = detail::cue_kind_by_name(t.file, t.type);
    a.alone = std::count_if(tracks.begin(), tracks.end(), [&](const CueTrack& o) { return o.file == t.file; }) == 1;
    out.push_back(a);
  }
  return out;
}

detail::CueText cue_text(const std::string& text) {
  detail::CueText c;
  std::istringstream in(text);
  std::vector<CueTrack> tracks;
  if (!detail::parse_cue(in, "the cue sheet", &tracks, &c.error)) return c;
  for (const CueTrack& t : tracks) c.files.push_back(t.file);
  c.audio = audio_tracks(tracks);
  return c;
}

bool image_entry(ArchiveReader::ReadFn stream, const std::string& entry, const std::string& base,
                 const std::vector<const Clue*>& clues, Found* f, std::string* detail) {
  uint64_t skip = 0;
  if (ends(base, ".nrg")) {
    // A Nero image: its data track starts at the sniffed place (nrg.h); the footer, at the end, is read on extraction.
    std::vector<uint8_t> head(kNrgSniffBytes);
    size_t got = 0;
    while (got < head.size()) {
      const int64_t n = stream(head.data() + got, head.size() - got);
      if (n <= 0) break;
      got += static_cast<size_t>(n);
    }
    head.resize(got);
    const int64_t at = nrg_sniff_start(head.data(), head.size());
    if (at < 0) {
      *detail += "  " + entry + ": a Nero image whose data track is not at its usual place\n";
      return false;
    }
    skip = static_cast<uint64_t>(at);
    stream = prefixed(std::vector<uint8_t>(head.begin() + at, head.end()), stream);
  }
  const ImageInfo info = read_image(stream, clues);
  if (!info.image) return false;
  Identity id;
  id.why = "it holds none of the game's files";
  if (info.clue) id = info.clue->judge(info.bytes);
  *detail += "  " + entry + ": a disc image labelled \"" + info.label + "\"" + (id.game.empty() ? ", but " + id.why : "") + "\n";
  if (id.game.empty()) return false;
  Step s;
  s.kind = info.raw ? Step::kRawImage : Step::kImage, s.entry = entry, s.raw_offset = info.offset;
  s.skip = skip;
  take(*f, id);
  f->kind = Found::kDisc, f->label = info.label;
  f->steps = {s};
  f->data_track = entry, f->raw = info.raw, f->raw_offset = info.offset;
  return true;
}

// A folder's file at `rel` in any case ("" when it has none): only the folders on the way are listed (BT-279).
fs::path file_in(const fs::path& dir, const std::string& rel) {
  const size_t cut = rel.find('/');
  const std::string part = rel.substr(0, cut), rest = cut == std::string::npos ? std::string() : rel.substr(cut + 1);
  std::error_code ec;
  const auto take = [&](const fs::path& at) {
    std::error_code e;
    if (rest.empty()) return fs::is_regular_file(at, e) ? at : fs::path();
    return !fs::is_symlink(at, e) && fs::is_directory(at, e) ? file_in(at, rest) : fs::path();
  };
  if (const fs::path at = take(dir / part); !at.empty()) return at;
  const std::string want = lower(part);
  for (auto it = fs::directory_iterator(dir, fs::directory_options::skip_permission_denied, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
    std::string name;
    if (!narrow(it->path().filename(), &name) || name == part || lower(name) != want) continue;
    if (const fs::path at = take(it->path()); !at.empty()) return at;
  }
  return {};
}

bool folder_on_disk(const std::string& path, const SourceRules& rules, std::vector<Found>* finds, std::string* detail) {
  for (const Clue& c : rules.clues) {
    if (c.kind != Clue::kDisc) continue;
    const fs::path at = file_in(path, c.path);
    std::error_code ec;
    const uint64_t size = at.empty() ? 0 : static_cast<uint64_t>(fs::file_size(at, ec));
    if (at.empty() || ec || size > c.limit) continue;
    std::vector<uint8_t> b(static_cast<size_t>(size));
    std::ifstream in(at, std::ios::binary);
    Identity id;
    if (in.read(reinterpret_cast<char*>(b.data()), static_cast<std::streamsize>(b.size()))) id = c.judge(b);
    else id.why = c.path + " could not be read";
    if (id.game.empty()) {
      if (!id.why.empty()) *detail += "  " + id.why + "\n";
      continue;
    }
    Found f;
    take(f, id);
    f.kind = Found::kDisc;
    finds->push_back(f);
  }
  return true;
}

bool on_disk(const std::string& path, const SourceRules& rules, std::vector<Found>* finds, std::string* detail) {
  std::error_code ec;
  if (fs::is_directory(path, ec)) return folder_on_disk(path, rules, finds, detail);
  Disc disc;
  std::string err;
  if (!disc.open(path, &err)) return false;
  for (const Clue& c : rules.clues) {
    if (c.kind != Clue::kDisc) continue;
    const Disc::File* file = disc.find(c.path);
    if (!file || file->size > c.limit) continue;
    std::vector<uint8_t> b(static_cast<size_t>(file->size));
    Identity id;
    if (disc.read(*file, 0, b.size(), b.data())) id = c.judge(b);
    else id.why = c.path + " could not be read";
    if (id.game.empty()) {
      if (!id.why.empty()) *detail += "  " + id.why + "\n";
      continue;
    }
    Found f;
    take(f, id);
    f.kind = Found::kDisc;
    std::vector<CueTrack> tracks;
    std::string cue_err;
    if (!disc.cue.empty() && read_cue(disc.cue, &tracks, &cue_err))
      for (const detail::CueTrackAt& t : audio_tracks(tracks)) {
        const detail::CueSound s = detail::cue_sound((std::filesystem::path(disc.cue).parent_path() / t.file).string(), t.type);
        if (s.kind.empty()) detail::list_audio(&f, t, t.file, s);
        else f.audio_other.push_back({t.file, t.number, s.kind, t.alone});
      }
    finds->push_back(f);
  }
  return true;
}

const detail::DiscModule kDiscModule = {image_entry, cue_text, on_disk, detail::cue_wav_sound, cue_left_words, detail::list_audio};

}  // namespace

void register_disc_images() { detail::disc_module() = &kDiscModule; }

}  // namespace rekit
