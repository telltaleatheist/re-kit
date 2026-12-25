#pragma once
// <launcher> --check-pages PACKAGE.zip (docs/plan-launcher-pages.md, 3.7): a package of pages opened in this launcher's own
// window, hidden and silent, with a made-up state and no launcher behind it, before it is published. It needs no
// signature: nothing is done and nothing is shown.
#include <functional>
#include <string>
#include <vector>

#include "window/window.h"

namespace rekit::window {

// `args`: what came after --check-pages: the package, or --names for the actions this launcher has, a line each.
// `o`: how this launcher opens its window; its own pages are the last of o.pages. o.data is another folder here.
// Says what it found, a line each, on stdout when `say` is null; last "good" or "not good". 0: good; 1: not; 2: it couldn't be checked, or no such package.
int check_pages(const std::vector<std::string>& args, Options o, std::function<void(const std::string& line)> say = {});

}  // namespace rekit::window
