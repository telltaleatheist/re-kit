// The disc module's part of the walk (rekit/disc_images.h): disc images and cue sheets inside archives and on disk.
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <sstream>

#include "rekit/cue_audio.h"
#include "rekit/disc.h"
#include "rekit/disc_images.h"
#include "rekit/nrg.h"
#include "source_modules.h"

namespace rekit {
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

std::vector<detail::CueTrackAt> parse_cue(const std::string& text) {
  std::vector<detail::CueTrackAt> out;
  std::istringstream in(text);
  std::string line, file, type;
  while (std::getline(in, line)) {
    std::istringstream w(line);
    std::string kw;
    w >> kw;
    kw = lower(kw);
    if (kw == "file") {
      const size_t a = line.find('"'), b = line.rfind('"');
      file = a != std::string::npos && b > a ? line.substr(a + 1, b - a - 1) : "";
      type.clear();
      if (b != std::string::npos) std::istringstream(line.substr(b + 1)) >> type;
      for (char& c : type) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    } else if (kw == "track") {
      std::string num, mode;
      w >> num >> mode;
      detail::CueTrackAt t;
      t.file = file;
      t.number = std::atoi(num.c_str());
      t.audio = lower(mode) == "audio";
      t.kind = detail::cue_kind_by_name(file, type);
      for (detail::CueTrackAt& o : out)
        if (o.file == file) o.alone = t.alone = false;
      out.push_back(t);
    } else if (kw == "index" && !out.empty()) {
      std::string num, msf;
      w >> num >> msf;
      int m = 0, sec = 0, fr = 0;
      if (std::atoi(num.c_str()) == 1 && std::sscanf(msf.c_str(), "%d:%d:%d", &m, &sec, &fr) == 3)
        out.back().start = (static_cast<int64_t>(m) * 60 * 75 + sec * 75 + fr) * 2352;
    }
  }
  return out;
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

bool on_disk(const std::string& path, const SourceRules& rules, std::vector<Found>* finds, std::string* detail) {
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
      for (const CueTrack& t : tracks) {
        if (!t.audio) continue;
        const detail::CueSound s = detail::cue_sound((std::filesystem::path(disc.cue).parent_path() / t.file).string(), t.type);
        if (s.kind.empty()) {
          f.audio.push_back(t.file), f.audio_track.push_back(t.number), f.audio_start.push_back(s.start + std::max<int64_t>(0, t.index1) * 2352);
          continue;
        }
        const auto in_file = std::count_if(tracks.begin(), tracks.end(), [&](const CueTrack& o) { return o.file == t.file; });
        f.audio_other.push_back({t.file, t.number, s.kind, in_file == 1});
      }
    finds->push_back(f);
  }
  return true;
}

const detail::DiscModule kDiscModule = {image_entry, parse_cue, on_disk, detail::cue_wav_start, cue_left_words};

}  // namespace

void register_disc_images() { detail::disc_module() = &kDiscModule; }

}  // namespace rekit
