#include "rekit/cue_stream.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>

#include "source_modules.h"

namespace rekit {
namespace fs = std::filesystem;

namespace {
std::string lower(std::string s) {
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}
}  // namespace

struct CueStream::Impl {
  struct Track {
    std::string entry;  // lower case
    int number = 0;
    int64_t start = 0, end = -1;  // in the entry; -1 its end
    int order = 0;                // Found::audio_order
    std::string kind;             // "" raw: a WAV is made
    bool done = false;
    uint64_t bytes = 0;
    std::ofstream out;
  };
  fs::path dir;
  std::vector<Track> tracks;
  std::string left, error;
  bool cannot_write = false;

  std::vector<Track*> open;  // the watched entry's
  ArchiveReader::ReadFn read;
  int64_t at = 0;
  bool ended = false;

  fs::path path(const Track& t) const {
    char name[32];
    std::snprintf(name, sizeof name, "track%02d.", t.number);
    return dir / (name + (t.kind.empty() ? std::string("wav") : t.kind));
  }
  bool fail(const Track& t) {
    if (!cannot_write) error = "cannot write " + path(t).string(), cannot_write = true;
    return false;
  }
  void take(const uint8_t* b, int64_t n) {
    for (Track* t : open) {
      const int64_t from = std::max<int64_t>(0, t->start - at), to = t->end < 0 ? n : std::min(n, t->end - at);
      if (from >= to || cannot_write) continue;
      if (!t->out.is_open()) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        t->out.open(path(*t), std::ios::binary);
        const char head[44] = {};
        if (t->kind.empty()) t->out.write(head, sizeof head);
      }
      if (!t->out.write(reinterpret_cast<const char*>(b) + from, to - from)) fail(*t);
      t->bytes += static_cast<uint64_t>(to - from);
    }
    at += n;
  }
  bool close(Track& t) {
    if (!t.out.is_open()) return true;
    if (t.kind.empty()) {
      char head[44];
      detail::cue_wav_header(head, static_cast<uint32_t>(t.bytes));
      t.out.seekp(0), t.out.write(head, sizeof head);
    }
    t.out.close();
    if (!t.out) return fail(t);
    if (t.kind.empty() && t.order >= 0 && !in_order(t)) return fail(t);
    return t.done = true;
  }
  bool in_order(const Track& t) {
    // Known only now: which byte is first (write_cue_audio looks before it copies).
    std::fstream f(path(t), std::ios::in | std::ios::out | std::ios::binary);
    if (!f) return false;
    if (!detail::high_byte_first(f, 44, 44 + static_cast<int64_t>(t.bytes), t.order == 1)) return true;
    std::vector<char> buf(1 << 20);
    for (int64_t p = 44;; p += static_cast<int64_t>(buf.size())) {
      f.clear(), f.seekg(p), f.read(buf.data(), static_cast<std::streamsize>(buf.size()));
      const std::streamsize got = f.gcount();
      if (got <= 0) break;
      for (std::streamsize k = 0; k + 1 < got; k += 2) std::swap(buf[static_cast<size_t>(k)], buf[static_cast<size_t>(k) + 1]);
      f.clear(), f.seekp(p);
      if (!f.write(buf.data(), got)) return false;
    }
    f.clear(), f.close();  // the last read ended the file
    return static_cast<bool>(f);
  }
};

CueStream::CueStream(const Found& f, const std::string& out_dir, const std::vector<std::string>& plays) : impl_(new Impl) {
  impl_->dir = out_dir;
  for (size_t i = 0; i < f.audio.size(); ++i) {
    Impl::Track t;
    t.entry = lower(f.audio[i]), t.number = f.audio_track[i], t.start = f.audio_start[i], t.end = f.audio_end[i], t.order = f.audio_order[i];
    if (t.end < 0 || t.end > t.start) impl_->tracks.push_back(std::move(t));
  }
  for (const CueOther& o : f.audio_other) {
    if (!cue_copied(o, plays)) continue;
    Impl::Track t;
    t.entry = lower(o.file), t.number = o.track, t.kind = o.kind;
    impl_->tracks.push_back(std::move(t));
  }
  impl_->left = cue_left_words(f.audio_other, plays);
}
CueStream::~CueStream() = default;

uint64_t CueStream::bytes(const std::string& entry, int64_t size) const {
  uint64_t n = 0;
  for (const Impl::Track& t : impl_->tracks)
    if (t.entry == lower(entry)) n += static_cast<uint64_t>(std::max<int64_t>(1, (t.end < 0 ? size : t.end) - t.start)) + 44;
  return n;
}

ArchiveReader::ReadFn CueStream::watch(const std::string& entry, ArchiveReader::ReadFn read) {
  Impl* m = impl_.get();
  m->open.clear(), m->at = 0, m->ended = false, m->read = std::move(read);
  for (Impl::Track& t : m->tracks)
    if (t.entry == lower(entry) && !t.done) m->open.push_back(&t);
  return [m](uint8_t* b, size_t n) -> int64_t {
    if (m->ended) return 0;
    const int64_t got = m->read(b, n);
    if (got > 0) m->take(b, got);
    else m->ended = true;
    if (got < 0 && m->error.empty()) m->error = "the archive could not be read to its end";
    return got;
  };
}

bool CueStream::finish(const std::function<bool()>& tick) {
  Impl& m = *impl_;
  std::vector<uint8_t> buf(1 << 20);
  bool stopped = false;
  // No further than the last of its tracks.
  const auto more = [&] { return std::any_of(m.open.begin(), m.open.end(), [&](const Impl::Track* t) { return t->end < 0 || t->end > m.at; }); };
  while (!stopped && !m.ended && !m.cannot_write && more()) {
    const int64_t n = m.read(buf.data(), buf.size());
    if (n < 0) m.error = "the archive could not be read to its end";
    if (n <= 0) break;
    m.take(buf.data(), n);
    stopped = tick && !tick();
  }
  for (Impl::Track* t : m.open)
    if (!m.close(*t) || stopped || !m.error.empty()) t->done = false;
  m.open.clear(), m.ended = true, m.read = nullptr;
  return !stopped && m.error.empty();
}

int CueStream::written() const {
  return static_cast<int>(std::count_if(impl_->tracks.begin(), impl_->tracks.end(), [](const Impl::Track& t) { return t.done; }));
}
uint64_t CueStream::written_bytes() const {
  uint64_t n = 0;
  for (const Impl::Track& t : impl_->tracks) n += t.bytes;
  return n;
}
std::string CueStream::left() const {
  std::vector<int32_t> none;
  for (const Impl::Track& t : impl_->tracks)
    if (!t.done) none.push_back(t.number);
  if (none.empty()) return impl_->left;
  return impl_->left + (impl_->left.empty() ? "" : " ") + detail::cue_track_words(none) + (none.size() == 1 ? " was" : " were") +
         " not found in the file, so " + (none.size() == 1 ? "it was" : "they were") + " left out.";
}
const std::string& CueStream::error() const { return impl_->error; }
bool CueStream::cannot_write() const { return impl_->cannot_write; }

}  // namespace rekit
