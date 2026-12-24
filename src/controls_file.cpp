#include "rekit/controls_file.h"

#include <filesystem>
#include <fstream>
#include <iterator>

namespace fs = std::filesystem;

namespace rekit {

std::string read_controls_text(const std::string& path) {
  std::string text;
  if (path.empty()) return text;
  std::ifstream in(fs::path(path), std::ios::binary);
  if (in) text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  return text;
}

bool write_controls_text(const std::string& path, const std::string& text) {
  if (path.empty()) return false;
  std::error_code ec;
  fs::create_directories(fs::path(path).parent_path(), ec);
  const fs::path tmp = fs::path(path + ".new");
  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    out << text;
    if (!out.good()) return false;
  }
  fs::rename(tmp, fs::path(path), ec);
  if (ec) fs::remove(tmp, ec);
  return !ec;
}

}  // namespace rekit
