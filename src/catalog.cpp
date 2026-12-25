// The games catalog read whole (rekit/catalog.h): the launcher's reader, moved here in BT-95.
#include "rekit/catalog.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <tuple>

#include "catalog_fields.h"

namespace rekit {

namespace {

using detail::Fields;
using detail::Json;


// file:/// only in checks (CatalogChecks::file_addresses).
bool check_address(std::string* url, const CatalogChecks& checks) {
  if (checks.file_addresses && url->rfind("file:///", 0) == 0) return url->find("..") == std::string::npos;
  return https_address(url, true);
}

// The catalog's "homes" into `out`; the first thing wrong in `why` (and `out` left as it was).
void read_homes(const Json& homes, Catalog* out, std::string* why, std::vector<std::string>* dropped, const CatalogChecks& checks) {
  if (homes.type != Json::kArray) return void(*why = "homes is not a list");
  if (homes.items.size() > static_cast<size_t>(kMaxHomes)) return void(*why = "homes lists more than " + std::to_string(kMaxHomes));
  if (homes.items.empty()) return void(*why = "homes lists none (nothing could be asked)");
  std::vector<CatalogHome> list;
  for (size_t i = 0; i < homes.items.size(); ++i) {
    CatalogHome h;
    std::string bad_downloads;
    if (!detail::read_release_home(homes.items[i], "homes[" + std::to_string(i) + "]", checks.file_addresses, &h, why, &bad_downloads)) return;
    if (!bad_downloads.empty()) dropped->push_back(bad_downloads);
    for (const CatalogHome& o : list)
      if (o.key == h.key || o.releases == h.releases) return void(*why = "homes[" + std::to_string(i) + "]: the home " + h.releases + " twice");
    list.push_back(std::move(h));
  }
  std::stable_sort(list.begin(), list.end(), [](const CatalogHome& a, const CatalogHome& b) { return a.order < b.order; });
  out->has_homes = true, out->homes = std::move(list);
}

// A file name a download is saved as: letters, digits, spaces and "-_.()',", not starting with a dot or a space.
bool plain_file_name(const std::string& n) {
  if (n.empty() || n.size() > 120 || n.front() == '.' || n.front() == ' ' || n.find("..") != std::string::npos) return false;
  for (char c : n)
    if (!std::isalnum(static_cast<unsigned char>(c)) && !std::strchr(" -_.()',", c)) return false;
  return true;
}

// A folder's name on every system: as a file's, not ending with a dot or a space (Windows drops them).
bool plain_folder_name(const std::string& n) { return plain_file_name(n) && n.back() != '.' && n.back() != ' '; }

// A game's "original" or "compact" (`key`, a list of sources) into `out`; the first thing wrong in `why` (and `out`
// left empty).
void read_original(const Json& o, const std::string& key, std::vector<CatalogGame::Original>* out, std::string* why, const CatalogChecks& checks) {
  if (o.type != Json::kArray || o.items.empty()) return void(*why = "its " + key + " is not a list of sources");
  if (o.items.size() > static_cast<size_t>(kMaxOriginals)) return void(*why = "its " + key + " lists more than " + std::to_string(kMaxOriginals));
  std::vector<CatalogGame::Original> list;
  for (size_t i = 0; i < o.items.size(); ++i) {
    const Json& j = o.items[i];
    Fields f{j, "its " + key + "[" + std::to_string(i) + "]", why};
    CatalogGame::Original s;
    if (j.type != Json::kObject) return void(f.fail("not an entry"));
    if (!f.text("url", &s.url) || !f.text("sha256", &s.sha256) || !f.text("name", &s.name) || !f.text("note", &s.note, false)) return;
    if (key == "compact") {
      if (!f.text("game_min", &s.game_min, false)) return;
      bool dotted = !s.game_min.empty() && s.game_min.size() <= 24 && s.game_min.front() != '.' && s.game_min.back() != '.' &&
                    s.game_min.find("..") == std::string::npos && s.game_min.find_first_not_of("0123456789.") == std::string::npos;
      if (j.at("game_min") && !dotted) return void(f.fail("its game_min " + s.game_min + " is not a dotted version (\"1.7.0\")"));
    }
    const Json* size = j.at("size");
    if (!size || size->type != Json::kNumber || size->s.empty() || size->s.find_first_not_of("0123456789") != std::string::npos || size->s.size() > 12)
      return void(f.fail("no size in bytes"));
    s.size = std::strtoull(size->s.c_str(), nullptr, 10);
    if (s.size == 0) return void(f.fail("no size in bytes"));
    // file:// only in checks (CatalogChecks::file_downloads), as the games' downloads take it.
    const bool check_file = checks.file_downloads && s.url.rfind("file:///", 0) == 0 && s.url.find("..") == std::string::npos;
    if (!check_file && !https_address(&s.url, true)) return void(f.fail(s.url + " is not an https:// address"));
    bool hex = s.sha256.size() == 64;
    for (char& c : s.sha256) hex = hex && std::isxdigit(static_cast<unsigned char>(c)), c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (!hex) return void(f.fail("its sha256 is not 64 hex digits"));
    if (!plain_file_name(s.name)) return void(f.fail("its name " + s.name + " is not a plain file name"));
    list.push_back(std::move(s));
  }
  *out = std::move(list);
}

}  // namespace

bool catalog_date(const std::string& d) {
  if (d.size() != 10 || d[4] != '-' || d[7] != '-') return false;
  for (size_t i : {0, 1, 2, 3, 5, 6, 8, 9})
    if (!std::isdigit(static_cast<unsigned char>(d[i]))) return false;
  const int m = std::atoi(d.c_str() + 5), day = std::atoi(d.c_str() + 8);
  return m >= 1 && m <= 12 && day >= 1 && day <= 31;
}

namespace {

// "3.0.0": digits and dots, a digit at each end, no two dots together.
bool dotted_version(const std::string& v) {
  return !v.empty() && v.size() <= 24 && v.front() != '.' && v.back() != '.' && v.find("..") == std::string::npos && v.find_first_not_of("0123456789.") == std::string::npos;
}

// The catalog's "featured" into `out`; the first thing wrong in `why` (and `out` left empty).
void read_featured(const Json& v, std::vector<Catalog::Featured>* out, std::string* why) {
  constexpr size_t kMost = 8;
  if (v.type != Json::kArray || v.items.size() > kMost) return void(*why = "featured is not a list of at most " + std::to_string(kMost));
  std::vector<Catalog::Featured> list;
  for (size_t i = 0; i < v.items.size(); ++i) {
    Fields f{v.items[i], "featured[" + std::to_string(i) + "]", why};
    Catalog::Featured e;
    if (v.items[i].type != Json::kObject) return void(f.fail("not an entry"));
    if (!f.text("key", &e.key) || !f.text("until", &e.until, false)) return;
    if (v.items[i].at("until") && !catalog_date(e.until)) return void(f.fail("its until " + e.until + " is not a YYYY-MM-DD date"));
    list.push_back(std::move(e));
  }
  *out = std::move(list);
}

// A game's "screenshots" into `out`: each a plain .png or .jpg name and its sha256; the first thing wrong in `why`.
void read_screenshots(const Json& v, std::vector<CatalogGame::Shot>* out, std::string* why) {
  constexpr size_t kMost = 16;
  if (v.type != Json::kArray || v.items.size() > kMost) return void(*why = "screenshots is not a list of at most " + std::to_string(kMost));
  std::vector<CatalogGame::Shot> list;
  for (size_t i = 0; i < v.items.size(); ++i) {
    Fields f{v.items[i], "screenshots[" + std::to_string(i) + "]", why};
    CatalogGame::Shot s;
    if (v.items[i].type != Json::kObject) return void(f.fail("not an entry"));
    if (!f.text("file", &s.file) || !f.text("sha256", &s.sha256)) return;
    const bool ext = s.file.size() > 4 && (s.file.compare(s.file.size() - 4, 4, ".png") == 0 || s.file.compare(s.file.size() - 4, 4, ".jpg") == 0);
    bool plain = ext && s.file.size() <= 64 && s.file.find("..") == std::string::npos;
    for (char c : s.file) plain = plain && (std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == '.');
    if (!plain) return void(f.fail("its file " + s.file + " is not a plain .png or .jpg name"));
    if (!is_key_hex(&s.sha256)) return void(f.fail("its sha256 is not 64 hex digits"));
    list.push_back(std::move(s));
  }
  *out = std::move(list);
}


// One of "launcher.banner" (BT-247); the first thing wrong in `why`, and `out` then untouched.
void read_banner(const Json& v, const std::string& where, LauncherBanner* out, std::string* why) {
  Fields f{v, where, why};
  LauncherBanner b;
  if (v.type != Json::kObject) return void(f.fail("not an entry"));
  if (!f.text("key", &b.key) || !f.text("title", &b.title) || !f.text("words", &b.words, false) || !f.text("link", &b.link, false) || !f.text("until", &b.until, false)) return;
  const auto plain = [](const std::string& n) {
    return !n.empty() && n.size() <= 40 && n.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-_") == std::string::npos;
  };
  if (!plain(b.key)) return void(f.fail("its key " + b.key + " is not a plain name"));
  if (b.title.size() > 100 || b.words.size() > 300) return void(f.fail("its title is longer than 100, or its words than 300"));
  for (const std::string* s : {&b.title, &b.words})
    if (std::any_of(s->begin(), s->end(), [](unsigned char c) { return c < ' '; })) return void(f.fail("its title or words hold a control character"));
  if (v.at("link") && !https_address(&b.link, true)) return void(f.fail("its link " + b.link + " is not an https:// address"));
  if (v.at("until") && !catalog_date(b.until)) return void(f.fail("its until " + b.until + " is not a date (YYYY-MM-DD)"));
  if (const Json* all = v.at("pictures")) {
    if (all->type != Json::kArray || all->items.size() > static_cast<size_t>(kMaxBannerPictures)) return void(f.fail("its pictures are not a list of at most " + std::to_string(kMaxBannerPictures)));
    for (const Json& j : all->items) {
      Fields e{j, where + " a picture", why};
      LauncherBanner::Picture p;
      if (j.type != Json::kObject) return void(e.fail("not an entry"));
      if (!e.text("name", &p.name) || !e.text("file", &p.file) || !e.text("sha256", &p.sha256)) return;
      if (!plain(p.name)) return void(e.fail("its name " + p.name + " is not a plain name"));
      if (p.file.size() < 5 || p.file.size() > 64 || p.file.compare(p.file.size() - 4, 4, ".png") != 0 || p.file.front() == '.' || p.file.find("..") != std::string::npos ||
          std::any_of(p.file.begin(), p.file.end(), [](unsigned char c) { return !std::isalnum(c) && !std::strchr("_-.", c); }))
        return void(e.fail("its file " + p.file + " is not a plain .png name"));
      if (!is_key_hex(&p.sha256)) return void(e.fail("its sha256 is not 64 hex digits"));
      for (const LauncherBanner::Picture& o : b.pictures)
        if (o.name == p.name) return void(e.fail("the name " + p.name + " twice"));
      b.pictures.push_back(std::move(p));
    }
  }
  *out = std::move(b);
}

// A number as JSON has it: the reader takes more ("1-2", "01"), and `look` goes on to a page as it is.
bool json_number(const std::string& s) {
  size_t i = 0;
  const auto digits = [&] {
    const size_t from = i;
    while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) ++i;
    return i - from;
  };
  if (i < s.size() && s[i] == '-') ++i;
  const size_t first = i, whole = digits();
  if (!whole || (whole > 1 && s[first] == '0')) return false;
  if (i < s.size() && s[i] == '.' && (++i, !digits())) return false;
  if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
    if (++i < s.size() && (s[i] == '+' || s[i] == '-')) ++i;
    if (!digits()) return false;
  }
  return i == s.size();
}
bool json_numbers(const Json& v) {
  return (v.type != Json::kNumber || json_number(v.s)) && std::all_of(v.items.begin(), v.items.end(), json_numbers) &&
         std::all_of(v.fields.begin(), v.fields.end(), [](const auto& f) { return json_numbers(f.second); });
}

// What a game's own pages are given of it (BT-277): "system", "year" and "look". Each wrong one alone is left out, `bad`
// saying why.
void read_for_pages(const Json& j, CatalogGame* g, std::vector<std::string>* bad) {
  if (const Json* v = j.at("system")) {
    const Json *key = v->at("key"), *name = v->at("name");
    const auto text = [](const Json* t) {
      return t && t->type == Json::kString && !t->s.empty() && t->s.size() <= 60 && std::none_of(t->s.begin(), t->s.end(), [](unsigned char c) { return c < ' '; });
    };
    if (v->type != Json::kObject || !text(key) || !text(name)) bad->push_back("its system is not a key and a name");
    else g->system_key = key->s, g->system_name = name->s;
  }
  if (const Json* v = j.at("year")) {
    if (v->type != Json::kNumber || v->s.size() != 4 || v->s[0] == '0' || v->s.find_first_not_of("0123456789") != std::string::npos) bad->push_back("its year is not one");
    else g->year = std::atoi(v->s.c_str());
  }
  if (const Json* v = j.at("look")) {
    const std::string text = detail::text_of(*v);
    if (v->type != Json::kObject) bad->push_back("its look is not an object");
    else if (text.size() > static_cast<size_t>(kMaxLookBytes)) bad->push_back("its look is longer than " + std::to_string(kMaxLookBytes));
    else if (!json_numbers(*v)) bad->push_back("its look holds something that is no number");
    else g->look = text;
  }
}

// A game's "files": windows, mac and linux, windows_setup if there, each a plain file name holding {version} or
// {tag}. Any wrong: none taken, `bad` says why.
void read_files(const Json& files, CatalogGame* g, std::string* bad) {
  const auto plain = [](const std::string& n) {
    if (n.empty() || n.size() > 128 || n.find("..") != std::string::npos) return false;
    if (n.find("{version}") == std::string::npos && n.find("{tag}") == std::string::npos) return false;
    for (char c : n)
      if (c == '/' || c == '\\' || c == ':' || static_cast<unsigned char>(c) < ' ') return false;
    return true;
  };
  if (files.type != Json::kObject) return void(*bad = "files is not an object");
  std::string got[4];
  const char* const kKeys[] = {"windows", "mac", "linux", "windows_setup"};  // Platform's order, then the Setup
  for (int k = 0; k < 4; ++k) {
    const Json* v = files.at(kKeys[k]);
    if (!v) {
      if (k < 3) return void(*bad = std::string("files has no ") + kKeys[k]);
      continue;
    }
    if (v->type != Json::kString || !plain(v->s)) return void(*bad = std::string("files ") + kKeys[k] + " is not a file name with {version} or {tag}");
    got[k] = v->s;
  }
  for (int k = 0; k < 3; ++k) g->file[k] = got[k];
  g->windows_setup = got[3];
}

}  // namespace

// The catalog read; `ignored` null: the built-in's strict reading (any bad entry fails it all), else a fetched one's
// (a bad entry left out, said there).
// A "latest" (BT-97) into `out`: its tag `prefix` and a dotted version, its notes (at most kMaxLatestNotes), and its
// files, each a plain name with a size and a sha256, none twice; the first thing wrong in `why` (and `out` left empty).
void read_latest(const Json& v, const std::string& prefix, Latest* out, std::string* why) {
  Fields f{v, "its latest", why};
  if (v.type != Json::kObject) return void(f.fail("not an entry"));
  Latest l;
  if (!f.text("tag", &l.tag) || !f.text("notes", &l.notes, false)) return;
  const std::string version = l.tag.rfind(prefix, 0) == 0 ? l.tag.substr(prefix.size()) : std::string();
  const bool dotted = !version.empty() && version.size() <= 24 && std::isdigit(static_cast<unsigned char>(version.front())) &&
                      std::isdigit(static_cast<unsigned char>(version.back())) && version.find("..") == std::string::npos &&
                      version.find_first_not_of("0123456789.") == std::string::npos;
  if (!dotted) return void(f.fail("its tag " + l.tag + " is not " + prefix + " and a dotted version"));
  if (l.notes.size() > static_cast<size_t>(kMaxLatestNotes)) return void(f.fail("its notes are longer than " + std::to_string(kMaxLatestNotes)));
  const Json* files = v.at("files");
  if (!files || files->type != Json::kArray || files->items.empty() || files->items.size() > static_cast<size_t>(kMaxLatestFiles))
    return void(f.fail("its files are not a list of 1 to " + std::to_string(kMaxLatestFiles)));
  for (size_t i = 0; i < files->items.size(); ++i) {
    const Json& j = files->items[i];
    Fields e{j, "its latest files[" + std::to_string(i) + "]", why};
    Latest::File file;
    if (j.type != Json::kObject) return void(e.fail("not an entry"));
    if (!e.text("name", &file.name) || !e.text("sha256", &file.sha256)) return;
    if (!plain_file_name(file.name)) return void(e.fail("its name " + file.name + " is not a plain file name"));
    if (!is_key_hex(&file.sha256)) return void(e.fail("its sha256 is not 64 hex digits"));
    const Json* size = j.at("size");
    if (!size || size->type != Json::kNumber || size->s.empty() || size->s.find_first_not_of("0123456789") != std::string::npos || size->s.size() > 12)
      return void(e.fail("no size in bytes"));
    file.size = std::strtoull(size->s.c_str(), nullptr, 10);
    if (file.size == 0) return void(e.fail("no size in bytes"));
    if (const Json* u = j.at("unpacked"); u && u->type == Json::kNumber && u->s.size() <= 12 && u->s.find_first_not_of("0123456789") == std::string::npos)
      file.unpacked = std::strtoull(u->s.c_str(), nullptr, 10);
    if (const Json* s = j.at("small"); s && s->type == Json::kObject) {  // one that isn't right: none, the whole file as it is
      const auto said = [&](const char* key) { const Json* x = s->at(key); return x && x->type == Json::kString ? x->s : std::string(); };
      SmallFile w{said("name"), said("keeps"), said("whole")};
      if (plain_file_name(w.name) && is_key_hex(&w.keeps) && (w.whole.empty() || is_key_hex(&w.whole))) file.small_file = std::move(w);
    }
    for (const Latest::File& o : l.files)
      if (o.name == file.name) return void(e.fail("the file " + file.name + " twice"));
    l.files.push_back(std::move(file));
  }
  *out = std::move(l);
}

// "launcher.next" (BT-206): a latest with "repo" and "needs"; bad, `out` untouched and `why` set.
void read_next(const Json& v, LauncherNext* out, std::string* why) {
  LauncherNext n;
  read_latest(v, "v", &n.release, why);
  if (!why->empty()) return;
  if (const Json* r = v.at("repo")) {
    if (r->type != Json::kString || r->s.empty()) return void(*why = "its repo is not a repo's name");
    n.repo = r->s;
  }
  if (const Json* needs = v.at("needs"); needs && needs->type == Json::kObject)
    for (const auto& [key, to] : {std::pair<const char*, std::string*>{"windows", &n.needs_windows}, {"mac", &n.needs_mac}, {"linux", &n.needs_linux}})
      if (const Json* s = needs->at(key); s && s->type == Json::kString) *to = s->s;
  *out = std::move(n);
}

// One of "launcher.pages" (BT-258); the first thing wrong in `why`, and `out` then untouched.
void read_pages(const Json& v, const std::string& where, LauncherPages* out, std::string* why, const CatalogChecks& checks) {
  Fields f{v, where, why};
  LauncherPages p;
  if (v.type != Json::kObject) return void(f.fail("not an entry"));
  const auto whole = [&](const char* key, uint64_t most) -> uint64_t {  // 0: not one from 1 to `most`
    const Json* n = v.at(key);
    if (!n || n->type != Json::kNumber || n->s.empty() || n->s.size() > 9 || n->s.find_first_not_of("0123456789") != std::string::npos) return 0;
    const uint64_t got = std::strtoull(n->s.c_str(), nullptr, 10);
    return got <= most ? got : 0;
  };
  if ((p.number = static_cast<int>(whole("number", 999999999))) == 0) return void(f.fail("its number is not a whole one from 1 on"));
  if ((p.size = whole("size", kMaxPagesBytes)) == 0) return void(f.fail("its size is not from 1 to " + std::to_string(kMaxPagesBytes)));
  if (!f.text("launcher", &p.launcher) || !f.text("file", &p.file) || !f.text("sha256", &p.sha256)) return;
  if (!dotted_version(p.launcher)) return void(f.fail("its launcher " + p.launcher + " is not a dotted version (\"3.0.0\")"));
  if (!plain_file_name(p.file) || p.file.size() < 5 || p.file.compare(p.file.size() - 4, 4, ".zip") != 0) return void(f.fail("its file " + p.file + " is not a plain .zip name"));
  if (!is_key_hex(&p.sha256)) return void(f.fail("its sha256 is not 64 hex digits"));
  const auto list = [&](const char* key, int most, std::vector<std::string>* to) {
    const Json* l = v.at(key);
    if (!l || l->type != Json::kArray || l->items.empty() || l->items.size() > static_cast<size_t>(most)) return f.fail(std::string("its ") + key + " is not a list of 1 to " + std::to_string(most));
    for (const Json& i : l->items) {
      if (i.type != Json::kString) return f.fail(std::string("its ") + key + " holds something that is no text");
      to->push_back(i.s);
    }
    return true;
  };
  if (!list("sig", kMaxNextKeys, &p.sig) || !list("urls", kMaxPagesAddresses, &p.urls)) return;
  for (const std::string& s : p.sig)
    if (s.size() != 128 || s.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) return void(f.fail("its sig is not lines of 128 hex digits"));
  for (std::string& u : p.urls) {
    const bool check_file = checks.file_downloads && (u.rfind("file:///", 0) == 0 || u.rfind("http://127.0.0.1:", 0) == 0) && u.find("..") == std::string::npos;
    if (!check_file && !https_address(&u, true)) return void(f.fail(u + " is not an https:// address"));
  }
  *out = std::move(p);
}

bool read_catalog(const std::string& json, Catalog* out, std::string* why, std::vector<std::string>* ignored, CatalogChecks checks) {
  *out = {}, why->clear();
  detail::Reader r(json);
  Json root;
  if (!r.value(&root) || !r.end()) return *why = r.error, false;
  if (root.type != Json::kObject) return *why = "not a catalog (an object)", false;
  Fields top{root, "the catalog", why};
  if (!top.number("catalog", &out->version)) return false;
  if (out->version < 1) return top.fail("catalog is not a version");
  if (out->version > 1) return top.fail("a newer catalog format (" + std::to_string(out->version) + ") than this launcher reads (1)");
  if (const Json* rev = root.at("revision")) {
    if (rev->type != Json::kNumber) return top.fail("revision is not a number");
    out->revision = std::atoi(rev->s.c_str());
  }
  const Json* families = root.at("families");
  const Json* games = root.at("games");
  if (!families || families->type != Json::kArray) return top.fail("no families list");
  if (!games || games->type != Json::kArray) return top.fail("no games list");
  if (const Json* homes = root.at("homes")) {  // bad: the whole refused (strict) or the built-in's homes kept
    std::string bad_homes;
    std::vector<std::string> bad_downloads;
    read_homes(*homes, out, &bad_homes, &bad_downloads, checks);
    if (!bad_homes.empty()) {
      if (!ignored) return *why = bad_homes, false;
      ignored->push_back(bad_homes + " (the built-in homes kept)");
    } else if (!bad_downloads.empty()) {  // BT-138: the field left out, the home kept
      if (!ignored) return *why = bad_downloads.front(), false;
      for (const std::string& b : bad_downloads) ignored->push_back(b + " (left out, the home kept)");
    }
  }
  // The catalog's own addresses and the keys it vouches for: a bad list refused whole (strict) or left out.
  for (const auto& [key, list, most, address] : {std::tuple<const char*, std::vector<std::string>*, int, bool>{"catalog_sources", &out->catalog_sources, kMaxCatalogSources, true},
                                                 {"next_keys", &out->next_keys, kMaxNextKeys, false},
                                                 {"revoked_keys", &out->revoked_keys, kMaxRevokedKeys, false}}) {
    const Json* v = root.at(key);
    if (!v) continue;
    std::string bad;
    std::vector<std::string> got;
    if (v->type != Json::kArray || v->items.size() > static_cast<size_t>(most)) bad = std::string(key) + " is not a list of at most " + std::to_string(most);
    for (size_t i = 0; bad.empty() && i < v->items.size(); ++i) {
      std::string s = v->items[i].s;
      if (v->items[i].type != Json::kString || !(address ? check_address(&s, checks) : is_key_hex(&s)) || std::find(got.begin(), got.end(), s) != got.end())
        bad = std::string(key) + "[" + std::to_string(i) + "]: " + v->items[i].s + (address ? " is not an https:// address" : " is not a key (64 hex digits)") + " or is there twice";
      got.push_back(s);
    }
    if (bad.empty()) *list = std::move(got);
    else if (!ignored) return *why = bad, false;
    else ignored->push_back(bad + " (left out)");
  }
  if (const Json* v = root.at("counts")) {  // where finished updates are counted (2.1.0): bad, refused (strict) or left out
    std::string s = v->s;
    if (v->type == Json::kString && check_address(&s, checks)) out->counts = s;
    else if (!ignored) return *why = "counts: " + v->s + " is not an https:// address", false;
    else ignored->push_back("counts: " + v->s + " is not an https:// address (left out)");
  }
  if (const Json* v = root.at("report")) {  // BT-100: where the launcher's report goes (docs/launcher.md, The report)
    std::string s = v->s;
    if (v->type == Json::kString && check_address(&s, checks)) out->report = s;
    else if (!ignored) return *why = "report: " + v->s + " is not an https:// address", false;
    else ignored->push_back("report: " + v->s + " is not an https:// address (left out)");
  }
  if (const Json* v = ignored ? root.at("launcher") : nullptr) {  // BT-97, a fetched one's only: bad, left out
    std::string bad_latest;
    const Json* l = v->type == Json::kObject ? v->at("latest") : nullptr;
    if (!l) bad_latest = "launcher has no latest";
    else read_latest(*l, "v", &out->launcher_latest, &bad_latest);
    if (!bad_latest.empty()) ignored->push_back("launcher: " + bad_latest + " (left out)");
    if (const Json* n = v->type == Json::kObject ? v->at("next") : nullptr) {
      std::string bad_next;
      read_next(*n, &out->launcher_next, &bad_next);
      if (!bad_next.empty()) ignored->push_back("launcher next: " + bad_next + " (left out)");
    }
    if (const Json* n = v->at("pages")) {
      if (n->type != Json::kArray || n->items.size() > static_cast<size_t>(kMaxLauncherPages)) ignored->push_back("launcher pages: not a list of at most " + std::to_string(kMaxLauncherPages) + " (left out)");
      else
        for (size_t i = 0; i < n->items.size(); ++i) {
          LauncherPages p;
          std::string bad_pages;
          read_pages(n->items[i], "launcher pages[" + std::to_string(i) + "]", &p, &bad_pages, checks);
          if (bad_pages.empty()) out->launcher_pages.push_back(std::move(p));
          else ignored->push_back(bad_pages + " (left out)");
        }
    }
    if (const Json* n = v->at("banner")) {
      if (n->type != Json::kArray || n->items.size() > static_cast<size_t>(kMaxLauncherBanner)) ignored->push_back("launcher banner: not a list of at most " + std::to_string(kMaxLauncherBanner) + " (left out)");
      else
        for (size_t i = 0; i < n->items.size(); ++i) {
          LauncherBanner b;
          std::string bad_item;
          read_banner(n->items[i], "launcher banner[" + std::to_string(i) + "]", &b, &bad_item);
          for (const LauncherBanner& o : out->launcher_banner)
            if (bad_item.empty() && o.key == b.key) bad_item = "launcher banner[" + std::to_string(i) + "]: the key " + b.key + " twice";
          if (bad_item.empty()) out->launcher_banner.push_back(std::move(b));
          else ignored->push_back(bad_item + " (left out)");
        }
    }
  }
  if (const Json* v = root.at("featured")) {  // 2.5.0: bad, refused (strict) or left out
    std::string bad_featured;
    read_featured(*v, &out->featured, &bad_featured);
    if (!bad_featured.empty()) {
      if (!ignored) return *why = bad_featured, false;
      ignored->push_back(bad_featured + " (left out)");
    }
  }
  // A bad entry: the whole refused (strict) or the entry left out.
  auto bad = [&]() {
    if (!ignored) return false;
    ignored->push_back(*why), why->clear();
    return true;
  };
  for (size_t i = 0; i < families->items.size(); ++i) {
    const Json& j = families->items[i];
    Fields f{j, "families[" + std::to_string(i) + "]", why};
    CatalogFamily fam;
    bool ok = j.type == Json::kObject ? f.text("key", &fam.key) && f.text("name", &fam.name) && f.number("order", &fam.order) : f.fail("not an entry");
    for (const CatalogFamily& o : out->families)
      if (ok && o.key == fam.key) ok = f.fail("the family " + fam.key + " twice");
    if (ok) out->families.push_back(std::move(fam));
    else if (!bad()) return false;
  }
  for (size_t i = 0; i < games->items.size(); ++i) {
    const Json& j = games->items[i];
    Fields f{j, "games[" + std::to_string(i) + "]", why};
    CatalogGame g;
    const bool ok = [&] {
      if (j.type != Json::kObject) return f.fail("not an entry");
      if (!f.text("key", &g.key)) return false;
      f.where += " (" + g.key + ")";
      std::string state;
      if (!f.text("family", &g.family) || !f.number("order", &g.order) || !f.text("state", &state) || !f.text("name", &g.name) ||
          !f.text("title", &g.title) || !f.text("heading", &g.heading) || !f.text("button", &g.button) ||
          !f.text("description", &g.description) || !f.text("repo", &g.repo) || !f.text("tag_prefix", &g.tag_prefix) ||
          !f.text("program", &g.program) || !f.text("badge", &g.badge) || !f.text("heading_badge", &g.heading_badge, false) ||
          !f.text("card", &g.card, false) || !f.text("min_launcher", &g.min_launcher) || !f.text("badge_sha256", &g.badge_sha256, false) ||
          !f.text("heading_badge_sha256", &g.heading_badge_sha256, false) || !f.text("card_sha256", &g.card_sha256, false) || !f.text("section", &g.section, false) || !f.text("series", &g.series, false) ||
          !f.text("cover", &g.cover, false) || !f.text("cover_sha256", &g.cover_sha256, false) || !f.text("banner", &g.banner, false) ||
          !f.text("banner_sha256", &g.banner_sha256, false) || !f.text("files_title", &g.files_title, false) ||
          !f.text("credit", &g.credit, false) || !f.text("credit_url", &g.credit_url, false) || !f.text("folder", &g.folder, false))
        return false;
      if (!g.folder.empty() && !plain_folder_name(g.folder)) {  // BT-204; bad: refused (strict) or left out, the game kept
        if (!ignored) return f.fail("folder " + g.folder + " is not a plain folder name");
        ignored->push_back(f.where + ": folder " + g.folder + " is not a plain folder name (left out, the game kept)");
        g.folder.clear();
      }
      if (!g.credit_url.empty() && !https_address(&g.credit_url, true)) return f.fail("credit_url " + g.credit_url + " is not an https:// address");
      if (state == "coming_soon") g.state = CatalogGame::kComingSoon;
      else if (state == "released") g.state = CatalogGame::kReleased;
      else if (state == "removed") g.state = CatalogGame::kRemoved;
      else return f.fail("state " + state + " is none of coming_soon, released, removed");
      bool known = false;
      for (const CatalogFamily& fam : out->families) known = known || fam.key == g.family;
      if (!known && !ignored) return f.fail("its family " + g.family + " is not listed");  // a fetched one's: at the merge (the built-in's families count)
      for (const CatalogGame& o : out->games)
        if (o.key == g.key) return f.fail("the key twice");
      const Json* assets = j.at("assets");
      if (!assets || assets->type != Json::kObject) return f.fail("no assets");
      Fields a{*assets, f.where + " assets", why};
      const char* const kPlatforms[] = {"windows", "mac", "linux"};  // Platform's order
      for (int p = 0; p < 3; ++p) {
        if (!a.text(kPlatforms[p], &g.asset[p])) return false;
        if (g.asset[p].find("{tag}") == std::string::npos) return a.fail(std::string(kPlatforms[p]) + " has no {tag}");
      }
      if (const Json* files = j.at("files")) {  // bad: the whole refused (strict) or the names left out, the game kept
        std::string bad_files;
        read_files(*files, &g, &bad_files);
        if (!bad_files.empty()) {
          if (!ignored) return f.fail(bad_files);
          ignored->push_back(f.where + ": " + bad_files + " (left out, the game kept)");
        }
      }
      std::vector<std::string> bad_for_pages;  // refused (strict) or left out, the game kept
      read_for_pages(j, &g, &bad_for_pages);
      if (!bad_for_pages.empty() && !ignored) return f.fail(bad_for_pages.front());
      for (const std::string& b : bad_for_pages) ignored->push_back(f.where + ": " + b + " (left out, the game kept)");
      if (const Json* needs = j.at("needs")) {
        if (needs->type != Json::kArray) return f.fail("needs is not a list");
        for (const Json& n : needs->items) {
          if (n.type != Json::kString || n.s.empty()) return f.fail("needs holds a non-key");
          g.needs.push_back(n.s);
        }
      }
      if (const Json* s = j.at("screenshots")) {  // 2.5.0: bad, refused (strict) or the list left out, the game kept
        std::string bad_shots;
        read_screenshots(*s, &g.screenshots, &bad_shots);
        if (!bad_shots.empty()) {
          if (!ignored) return f.fail(bad_shots);
          ignored->push_back(f.where + ": " + bad_shots + " (left out, the game kept)");
        }
      }
      if (const Json* b = j.at("panel_before_release")) {
        if (b->type != Json::kBool) return f.fail("panel_before_release is not true or false");
        g.panel_before_release = b->b;
      }
      if (const Json* l = ignored ? j.at("latest") : nullptr) {  // BT-97, a fetched one's only: bad, left out, the game kept
        std::string bad_latest;
        read_latest(*l, g.tag_prefix, &g.latest, &bad_latest);
        if (!bad_latest.empty()) ignored->push_back(f.where + ": " + bad_latest + " (left out, the game kept)");
      }
      for (const char* key : {"original", "compact"})
        if (const Json* o = j.at(key)) {  // bad: the whole refused (strict) or the slot left out, the game kept
          std::string bad_original;
          read_original(*o, key, std::string(key) == "original" ? &g.original : &g.compact, &bad_original, checks);
          if (!bad_original.empty()) {
            if (!ignored) return f.fail(bad_original);
            ignored->push_back(f.where + ": " + bad_original + " (left out, the game kept)");
          }
        }
      return true;
    }();
    if (ok) out->games.push_back(std::move(g));
    else if (!bad()) return false;
  }
  if (!ignored)  // a fetched one's needs may name the built-in's games: checked on the merged catalog's use
    for (const CatalogGame& g : out->games)
      for (const std::string& n : g.needs) {
        bool listed = false;
        for (const CatalogGame& o : out->games) listed = listed || o.key == n;
        if (!listed) return *why = "games (" + g.key + "): it needs " + n + ", which is not listed", false;
      }
  std::stable_sort(out->games.begin(), out->games.end(), [](const CatalogGame& a, const CatalogGame& b) { return a.order < b.order; });
  std::stable_sort(out->families.begin(), out->families.end(), [](const CatalogFamily& a, const CatalogFamily& b) { return a.order < b.order; });
  return true;
}

}  // namespace rekit
