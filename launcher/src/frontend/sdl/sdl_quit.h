// Who sent SDL's quit (BT-196; docs/launcher.md, Quitting while something installs): the player, who is asked while an
// install runs, or the computer, which is never held up.
#pragma once

namespace sdlfe {

// Asked while SDL_EVENT_QUIT is being sent (an event watch, on the thread that sends it): true when the computer is
// shutting down, restarting or logging out, or a signal told this program to end. The Mac's Cmd+Q and the Dock's Quit:
// false. Elsewhere SDL sends a quit of its own only for a signal or a lost display (the window's X is
// SDL_EVENT_WINDOW_CLOSE_REQUESTED, Windows' shutdown reaches no event): always true.
bool system_quits();

// The Mac, after SDL_Init: the quit Apple event taken from AppKit, which hands SDL the quit once the event and its
// reason are gone; SIGINT and SIGTERM noted, then on to SDL's own handler.
void listen_for_quits();

}  // namespace sdlfe
