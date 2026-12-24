// A package of the launcher's pages (docs/plan-launcher-pages.md, 3.1): one zip, read whole into memory and never
// unpacked to the disk, so the names in it are keys and no more. Who may be trusted is the keeper's business. The window
// reads packages with this too: nothing but the kit's zip reader here.
#pragma once
#include <cstdint>
#include <map>
#include <string>

namespace rekit::pages {

constexpr size_t kMostZip = 10u << 20, kMostUnpacked = 20u << 20, kMostFiles = 300, kLongestName = 120;

// page.json. The app's own pages may lack `name`, `number` and `launcher`; a package may not.
struct About {
  int interface_no = 0;                                   // the pages' (2.11)
  std::string start = "index.html", questions;         // `questions`: its style for the base's questions, "" none
  std::string name, launcher;                          // whose; the oldest launcher they work with, "3.0.0"
  int number = 0;
};
bool read_about(const std::string& page_json, About* out, std::string* why);

// What a page's file is served as, by its name's ending; null: not served.
const char* mime_type(const std::string& file);

struct Package {
  About about;
  std::map<std::string, std::string> files;  // by its path
};
// False with `why`: not a whole zip, a name or a type that may not be in one, too much, a file that doesn't unpack, or a
// page.json that lacks something or names a page that isn't there.
bool read_package(std::string zip, Package* out, std::string* why);

}  // namespace rekit::pages
