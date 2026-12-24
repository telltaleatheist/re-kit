#include "rekit/cue_audio.h"

#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "source_modules.h"

// The cue sheet reader (rekit_disc: a .cue opens its data track); writing the audio tracks is rekit_cdaudio's (cue_audio.cpp).
namespace rekit {
namespace {

// mm:ss:ff (75 frames a second) as frames; -1 when malformed.
int64_t msf(const std::string& s) {
  int m = 0, sec = 0, f = 0;
  char a = 0, b = 0;
  std::istringstream in(s);
  if (!(in >> m >> a >> sec >> b >> f) || a != ':' || b != ':' || sec > 59 || f > 74) return -1;
  return (static_cast<int64_t>(m) * 60 + sec) * 75 + f;
}

}  // namespace

bool read_cue(const std::string& cue_path, std::vector<CueTrack>* tracks, std::string* err) {
  tracks->clear();
  std::ifstream in(cue_path);
  if (!in) return *err = "cannot open " + cue_path, false;
  return detail::parse_cue(in, cue_path, tracks, err);
}

bool detail::parse_cue(std::istream& in, const std::string& name, std::vector<CueTrack>* tracks, std::string* err) {
  tracks->clear();
  std::string line, file;
  std::string type;
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    std::istringstream ls(line);
    std::string word;
    if (!(ls >> word)) continue;
    for (char& c : word) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    if (word == "FILE") {
      std::string rest;
      std::getline(ls, rest);
      const size_t q = rest.find('"');
      type.clear();
      if (q != std::string::npos) {
        const size_t e = rest.find('"', q + 1);
        file = rest.substr(q + 1, e == std::string::npos ? std::string::npos : e - q - 1);
        if (e != std::string::npos) std::istringstream(rest.substr(e + 1)) >> type;
      } else {
        std::istringstream rs(rest);
        rs >> file >> type;
      }
      for (char& c : type) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    } else if (word == "TRACK") {
      CueTrack t;
      ls >> t.number >> t.mode;
      for (char& c : t.mode) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
      t.audio = t.mode == "AUDIO";
      t.file = file;
      t.motorola = type == "MOTOROLA", t.type = type;
      tracks->push_back(t);
    } else if (word == "INDEX" && !tracks->empty()) {
      int n = -1;
      std::string at;
      ls >> n >> at;
      const int64_t f = msf(at);
      if (f < 0) return *err = "bad INDEX in " + line, false;
      if (n == 0) tracks->back().index0 = f;
      if (n == 1) tracks->back().index1 = f;
    }
  }
  if (tracks->empty()) return *err = "no tracks in " + name, false;
  for (const CueTrack& t : *tracks)
    if (t.index1 < 0 || t.file.empty()) return *err = "track " + std::to_string(t.number) + " has no INDEX 01 or FILE", false;
  return true;
}

}  // namespace rekit
