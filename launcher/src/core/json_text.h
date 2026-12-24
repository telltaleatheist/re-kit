// JSON written again from what the kit's reader read: strings escaped, numbers as they were written.
#pragma once
#include <cstdio>
#include <string>

#include "upgrades/update/json_reader.h"

namespace sdlfe::core {

using upgrades::update::detail::Json;

inline std::string json_quote(const std::string& s) {
  std::string o = "\"";
  for (const unsigned char c : s) {
    if (c == '"' || c == '\\') o += '\\', o += static_cast<char>(c);
    else if (c == '\n') o += "\\n";
    else if (c == '\r') o += "\\r";
    else if (c == '\t') o += "\\t";
    else if (c < 0x20) {
      char b[8];
      std::snprintf(b, sizeof b, "\\u%04x", c);
      o += b;
    } else o += static_cast<char>(c);
  }
  return o + "\"";
}

inline std::string text_of(const Json& v) {
  switch (v.type) {
    case Json::kNull: return "null";
    case Json::kBool: return v.b ? "true" : "false";
    case Json::kNumber: return v.s;
    case Json::kString: return json_quote(v.s);
    case Json::kArray: {
      std::string o = "[";
      for (size_t i = 0; i < v.items.size(); ++i) o += (i ? ", " : "") + text_of(v.items[i]);
      return o + "]";
    }
    case Json::kObject: {
      std::string o = "{";
      for (size_t i = 0; i < v.fields.size(); ++i) o += (i ? ", " : "") + json_quote(v.fields[i].first) + ": " + text_of(v.fields[i].second);
      return o + "}";
    }
  }
  return "null";
}

}  // namespace sdlfe::core
