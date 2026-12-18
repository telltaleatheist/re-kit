#pragma once
// The catalog's field readers (internal): rekit::read_catalog's and read_update_catalog's one copy (BT-95).
#include <cstdlib>
#include <string>

#include "json.h"
#include "rekit/update.h"

namespace rekit::detail {

// One entry's fields read against what the launcher needs; the first failure kept in `why`.
struct Fields {
  const Json& j;
  std::string where;
  std::string* why;
  bool fail(const std::string& what) {
    if (why->empty()) *why = where + ": " + what;
    return false;
  }
  bool text(const char* key, std::string* out, bool needed = true) {
    const Json* v = j.at(key);
    if (!v) return !needed || fail(std::string("no ") + key);
    if (v->type != Json::kString || (needed && v->s.empty())) return fail(std::string(key) + " is not a text");
    return *out = v->s, true;
  }
  bool number(const char* key, int* out) {
    const Json* v = j.at(key);
    if (!v || v->type != Json::kNumber) return fail(std::string("no ") + key + " number");
    return *out = std::atoi(v->s.c_str()), true;
  }
};

// A home of the catalog's "homes" (`where` for the words): a key, its releases address with {repo} once (https://
// and a plain host, or file:/// with `allow_file`) and an order. False with `why` (the first thing wrong).
// A bad "downloads" (BT-138) leaves only that field out, the home kept, said in `dropped` when given.
bool read_release_home(const Json& j, const std::string& where, bool allow_file, ReleaseHome* out, std::string* why, std::string* dropped = nullptr);

}  // namespace rekit::detail
