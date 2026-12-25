#pragma once
// What Windows' taskbar does with the window (docs/launcher-window.md).
#include <windows.h>

#include "window/cef/host.h"

namespace rekit::window {
// "Pin to taskbar" pins the launcher, not this program, which can't start alone. False: Windows didn't take it.
bool pins_the_launcher(HWND window, const Hello& o);
void pins_nothing(HWND window);  // before it closes: Windows frees what it keeps only then
}  // namespace rekit::window
