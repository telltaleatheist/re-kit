#pragma once
// The Mac's window library, as link_library_mac.mm loads it. All on the main thread, but for rekit_window_wake.
#include <cstddef>

extern "C" {
// Starts Chromium in this process. `line` gets what the window says. False: *why is a sentence that stays.
// Once only in a program's life: Chromium can't be started again.
bool rekit_window_start(void (*line)(void* me, const char* text, size_t n), void* me, const char** why);
void rekit_window_send(const char* text, size_t n);
void rekit_window_wait(int ms);  // the program's events and Chromium's work, until a line was said, a wake or the time is over
void rekit_window_wake();
void rekit_window_stop();
}
