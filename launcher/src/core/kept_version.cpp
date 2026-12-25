#include "core/kept_version.h"

#include "upgrades/update/games.h"

namespace sdlfe::core {
namespace u = upgrades::update;

namespace {
bool a_version(const std::string& s) {
  return !s.empty() && s.size() <= 40 && s[0] >= '0' && s[0] <= '9' && s.find('.') != std::string::npos &&
         s.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ.-+_") == std::string::npos;
}
}  // namespace

std::string kept_version(const std::string& installed, const std::string& newest) {
  const std::string at = u::game_version(installed), until = u::game_version(newest);
  return (a_version(at) || at == "unknown") && a_version(until) && u::compare_versions(at, until) < 0 ? at + " " + until : std::string();
}

std::string kept_until(const std::string& kept, const std::string& installed) {
  const size_t space = kept.find(' ');
  if (space == std::string::npos) return {};
  const std::string until = kept.substr(space + 1);
  return kept_version(installed, until) == kept ? until : std::string();
}

}  // namespace sdlfe::core
