#pragma once
// One launcher's window for each data folder (docs/launcher-window.md, One launcher). A second start asks the first one to
// come to the front, by a file in <data folder>/locks, and hands over what it was started with. It never ends unsaid.
#include <string>
#include <vector>

#include "core/locks.h"

namespace sdlfe {

struct Came {               // what a start asks for
  std::vector<std::string> games;  // to be played, by their keys
};

enum class Only { kFirst, kHanded, kNoAnswer };
// The start's side, the folder's locks open. kFirst: this launcher's window now, after an old one that was still ending
// too. kHanded: the first took what was asked. kNoAnswer: it is there and says nothing.
Only only_launcher(core::Locks* locks, const Came& what);

// The first's side, in its loop: what others that were started asked for since. It has answered them by that.
std::vector<Came> others_came(const std::string& folder);
long process();  // this one's id
void say_ending(const std::string& folder);  // it answers no more: who comes waits until it has ended

}  // namespace sdlfe
