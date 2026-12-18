// Ours, not original code: a helper program (mw3import, the Video for Windows
// helper) started with its stdin and stdout piped to us. On Windows, when mw3
// has no console of its own (the package build is a GUI program, docs/
// windows.md), a console child would open a console window beside the game;
// SDL starts it without one only as a "background" process (CREATE_NO_WINDOW),
// whose exit code then always reads 0 (callers judge the result otherwise).
#pragma once

#include <string>

#include <SDL3/SDL.h>

namespace sdlfe {

SDL_Process* start_child(const char* const* args);

// With no console (Windows: the package build, or a double-click start),
// stdout and stderr into `write_dir`/<name>.log, the start before's kept as
// <name>.old.log. False (nothing changed) with a console or elsewhere.
// Here, not in mw3_main.cpp: <windows.h>'s near/far macros break game headers.
bool log_to_file(const std::string& write_dir, const std::string& name = "mw3");

// The launcher's signal that the game is on screen (docs/launcher.md, The
// two programs): mw3 --ready-file PATH writes PATH once its first frame is
// shown, and the launcher hides then, so there is no moment with neither.
void set_ready_file(const std::string& path);
void mark_ready();  // the first call writes it; later ones do nothing
// What the game is doing before its first frame, for the launcher's status
// line (PATH.status beside the ready file); "" removes it. Nothing without
// --ready-file.
void set_ready_status(const std::string& text);

// The process's resident memory in KB (the soak test's lines); 0 where unknown.
size_t resident_kb();

// The limit on open files raised as far as the system lets a program (Linux's usual 1,024, the Mac's 256 for an app:
// issue #7, a graphics driver that opens one per allocation). Nothing on Windows.
void raise_open_file_limit();
// The launcher's (BT-96): a limit above 10,240 lowered to it. SDL's process start visits every descriptor up to the
// limit, about 0.17 s at a shell's 1,048,576, and the launcher's starts run one at a time. Nothing on Windows.
void lower_open_file_limit();
std::string open_files();  // "83 of 10240", for the log; "unknown" on Windows

}  // namespace sdlfe
