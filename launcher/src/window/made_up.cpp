#include "window/made_up.h"

#include <algorithm>

#include "examples.h"  // docs/examples: kMadeUpState, kMadeUpQuestions
#include "window/lines.h"

namespace rekit::window {
using detail::Json;

std::string json(const Json& v) {
  std::string s;
  switch (v.type) {
    case Json::kNull: return "null";
    case Json::kBool: return v.b ? "true" : "false";
    case Json::kNumber: return v.s;
    case Json::kString: return text_of(v.s);
    case Json::kArray:
      for (const Json& i : v.items) s += (s.empty() ? "" : ",") + json(i);
      return "[" + s + "]";
    case Json::kObject:
      for (const auto& [k, i] : v.fields) s += (s.empty() ? "" : ",") + text_of(k) + ":" + json(i);
      return "{" + s + "}";
  }
  return s;
}

Json* field(Json* in, const std::string& key) {
  for (auto& [k, v] : in->fields)
    if (k == key) return &v;
  return nullptr;
}

MadeUp::MadeUp() { detail::Reader(text()).value(&state); }
const char* MadeUp::text() { return kMadeUpState; }
const char* MadeUp::questions() { return kMadeUpQuestions; }

void MadeUp::give(Window* w) const {
  for (const auto& [part, v] : state.fields) w->state(part, json(v));
}

std::string MadeUp::answer(Window* w, const Action& a) {
  Json in;
  if (a.name == "notes_get")
    return R"({"ok":true,"notes":[{"version":"1.2.0","installed":true,"lines":[{"kind":"heading","text":"What is new"},{"kind":"item","text":"The harbor is lit at night."},{"kind":"blank","text":""},{"kind":"text","text":"Thanks to all who wrote."}]}],"credit":"","words":""})";
  if (a.name == "store_set" && detail::Reader(a.input).value(&in)) {
    Json& store = *field(&state, "store");
    const std::string key = field(&in, "key")->s;
    if (Json* have = field(&store, key)) *have = *field(&in, "value");
    else store.fields.push_back({key, *field(&in, "value")});
    store.fields.erase(std::remove_if(store.fields.begin(), store.fields.end(), [](const auto& f) { return f.second.type == Json::kNull; }), store.fields.end());
    w->state("store", json(store));
  }
  return ok();
}

}  // namespace rekit::window
