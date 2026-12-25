#pragma once
// What lies over the page on the Mac: a window of its own, a child of the launcher's.
namespace rekit::window {
// It gets the page's place (Chromium measures it from the title bar's top and cuts that off below), and is seen or not. A line
// of one point is left free at the bottom, as View::sized() has it; not grown, it has that line alone, since a window that has
// just come is seen for some frames whatever it is told.
void lay_over(void* window, bool grown, bool seen);
}  // namespace rekit::window
