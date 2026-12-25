// The checks' presses (docs/launcher.md): every button, key, mouse or pad press a check has the launcher make, and the
// end of its run. Each is asked for by a variable (the family's prefix, MW3_ here) or a --launcher- option, so a player's
// start does nothing here. Launcher's own members, included at the end of launcher.cpp, as the class is that file's.

// Once the window is up, before the loop.
void Launcher::check_start() {
  if (o_.play) auto_ok_ = true, activate(kMw3);  // its notes' OK pressed too
  // Checks: keys or a pad as a list ("next,next,press"), each step logged; with MW3_LAUNCHER_NAV_LATE, once the
  // start's own update check has answered (its footer button is there to reach).
  if (!sdlfe::family::sdl_env("LAUNCHER_NAV_LATE")) nav_steps(sdlfe::family::sdl_env("LAUNCHER_NAV"));
  // Checks: GAME FILES opened on Pirate's Moon, or MechWarrior 1's, as from its page.
  if (const char* g = sdlfe::family::sdl_env("LAUNCHER_FILES"); g && kPmAt >= 0 && std::strcmp(g, "pm") == 0) open_files(kPmAt);
  else if (g && kMw1At >= 0 && std::strcmp(g, "mw1") == 0) open_files(kMw1At);
  // Checks: a pick as if made in the find screen's dialog (after any NAV
  // steps: GAME FILES), INSTALL and the notes' OK pressed.
  if (const char* to = sdlfe::family::sdl_env("LAUNCHER_MOVE_TO")) {  // checks: the data folder's move, its MOVE pressed
    from_files_ = true;
    picked(kDataPick, to);
    if (asked<core::MoveData>()) activate(kMoveGo);
  }
  if (const char* add = sdlfe::family::sdl_env("LAUNCHER_ADD")) add_disc(add);  // checks: ADD FROM MY DISC's pick
  const char* pick = sdlfe::family::sdl_env("LAUNCHER_PICK");
  // --launcher-pm with none yet and a pick: its find screen, the pick installed, then started.
  const bool pm_pick = o_.play_pm && has(kPmAt) && pm_dir_.empty() && pick;
  if (pm_pick) auto_play_ = true, activate(kPm), o_.quit_after_game = true;
  if (pick && (screen_ == kSetupScreen || !install_.ok))  // MW3_LAUNCHER_NO_PLAY (checks): the game's button left to the player
    auto_go_ = auto_ok_ = true, auto_play_ = !sdlfe::family::sdl_env("LAUNCHER_NO_PLAY"), look_at(pick);
  if (o_.play_mw1) {
    // checks: MECHWARRIOR 1 pressed; its own setup's screens (b5), with MW3_LAUNCHER_PICK as the pick, then the game
    if (pick && mw1_served() && !kit_set_up(kMw1At)) auto_go_ = true;
    activate(kMw1);
    if (pick && kit_files() == kMw1At && screen_ == kSetupScreen) told(finder_.pick(pick));
    done_ = !asking_ && !work() && !games_.any_asking();
    quit_after_mw1_ = !done_;  // a pick, an install or its status still to come: ended once done (the loop below)
  }
  if (o_.play_pm && !pm_pick) {  // never the picker: a check has nobody to answer it
    if (pm_dir_.empty() && !pm_found_.empty() && sdlfe::family::sdl_env("LAUNCHER_GO"))  // checks: the find offered, INSTALL
      auto_play_ = true, o_.quit_after_game = true, activate(kPm);           // pressed, copied in, then started
    else if (pm_dir_.empty()) done_ = true;
    else auto_ok_ = true, activate(kPm), o_.quit_after_game = true, quit_after_mw1_ = true;  // its notes' OK; refused: quit
  }
}

// Each frame, after what the launcher does by itself.
void Launcher::check_presses() {
  update_hooks();
  if (const char* name = sdlfe::family::sdl_env("LAUNCHER_PRESS"); name && !press_done_ && screen_ == kMain) {  // work too: a card's CANCEL  // checks: a button by its log name, once it can be
    const char* when = sdlfe::family::sdl_env("LAUNCHER_PRESS_WHEN");  // checks: and once that file is there
    std::error_code ec;
    int id = -1;
    for (const Button& b : buttons_)
      if (b.enabled && b.log_name() == name) id = b.id;
    if (id < 0)  // a game not in the banner (2.5.0): its cover picked first, so its buttons are there next time
      for (const auto& [n, key] : cover_names_)
        if (picked_ != key && (name == n || name == n + " UPDATE" || name == n + " SETTINGS" || name == n + " CANCEL"))
          picked_ = key, std::printf(REKIT_LOG "launcher: picked %s for %s\n", key.c_str(), name), layout();
    if (id >= 0 && (!when || fs::exists(when, ec))) {
      press_done_ = true;
      if (original_auto_ && work()) std::printf(REKIT_LOG "launcher: pressed %s (its card: %s)\n", name, original_line().c_str());
      else std::printf(REKIT_LOG "launcher: pressed %s\n", name);
      activate(id);
    }
  }
  // checks (BT-112): after MW3_LAUNCHER_PRESS, these names ("|" between) pressed in turn on any screen, once each can be
  if (const char* then = sdlfe::family::sdl_env("LAUNCHER_PRESS_THEN"); then && press_done_ && !work()) {
    std::vector<std::string> names;
    for (std::string s = then; !s.empty();) {
      const size_t bar = s.find('|');
      names.push_back(s.substr(0, bar)), s = bar == std::string::npos ? std::string() : s.substr(bar + 1);
    }
    if (press_then_ < names.size() && names[press_then_].rfind("DROP ", 0) == 0) {  // a file dropped on the window
      static std::string file;  // the event's until it is read
      file = names[press_then_++].substr(5);
      SDL_Event e{};
      e.type = SDL_EVENT_DROP_FILE, e.drop.data = file.c_str();
      SDL_PushEvent(&e);
    } else if (press_then_ < names.size())
      for (const Button& b : buttons_)
        if (b.enabled && b.log_name() == names[press_then_]) {
          std::printf(REKIT_LOG "launcher: pressed %s\n", names[press_then_++].c_str());
          activate(b.id);
          break;
        }
  }
  if (const char* late = sdlfe::family::sdl_env("LAUNCHER_NAV_LATE"); late && !checks_.asking() && !own_update_.checking() && !nav_late_) {  // checks: the steps once the start's checks have answered (a path: and that file is there)
    std::error_code ec;
    std::fflush(stdout);  // the check reads it as it goes
    if (late[0] != '/' || fs::exists(late, ec)) nav_late_ = true, nav_steps(sdlfe::family::sdl_env("LAUNCHER_NAV"));
  }
  if (!install_file_asked_ && sdlfe::family::sdl_env("LAUNCHER_INSTALL_FILE") && screen_ == kMain && !work())
    install_file_asked_ = true, activate(kInstallFile);  // checks: INSTALL FROM A DOWNLOADED FILE pressed (the picker's MW3_LAUNCHER_PICKER)
  if (quit_after_mw1_ && !asking_ && !ask_pending_ && !work() && !runs_.any() && !games_.any_asking()) done_ = true;
}

// Whether a run of so many frames is over.
bool Launcher::check_frames_over() {
  // MW3_LAUNCHER_FRAMES (checks): not while MW3_LAUNCHER_GAME_INSTALL's press waits on the games check or its work runs
  // (2026-11-28: under load a mirror download outlasted 300 frames and the run ended mid-update, nothing installed).
  // MW3_LAUNCHER_FRAMES_HOLD=checks (checks that read a check's answer; mech3-re's launcher reads it alike): also not
  // while the start checks run (the launcher's own, the games') or work they started. Off, a stalled check is quit on.
  const bool pressing = (sdlfe::family::sdl_env("LAUNCHER_GAME_INSTALL") && ((!game_install_pressed_ && checks_.asking()) || work() || job_)) ||
                        (sdlfe::family::sdl_env("LAUNCHER_UPDATE_ALL") && (work() || upd_box_ == kRunBox || (!upd_hooked_ && update_count() > 0)));  // UPDATE ALL's run, to its end
  // MW3_LAUNCHER_FRAMES_HOLD=running (checks that read a started game's end, 2026-11-30): also not while a game it
  // started runs; under load one outlived the frames and its end went unlogged. A comma joins the two ("checks,running").
  const char* hold = sdlfe::family::sdl_env("LAUNCHER_FRAMES_HOLD");
  const auto holds = [hold](const char* what) {
    if (!hold) return false;
    const std::string h = std::string(",") + hold + ",";
    return h.find(std::string(",") + what + ",") != std::string::npos;
  };
  const bool holding = (holds("checks") && (own_update_.checking() || checks_.asking() || work() || job_)) || (holds("running") && runs_.any()) ||
                       (holds("background") && (jobs_.now(core::Job::kBackground) || own_update_.staging()));  // BT-136
  return quit_after_ > 0 && frames_ >= quit_after_ && !games_.any_asking() && !notes_ask_ && !pressing && !holding;
}

// MW3_LAUNCHER_NAV's steps (checks): keys or a pad as a list ("next,next,press"), each focus logged.
void Launcher::nav_steps(const char* steps) {
  if (!steps) return;
  const std::string all = steps;
  for (size_t at = 0; at <= all.size();) {
    const size_t comma = std::min(all.find(',', at), all.size());
    const std::string s = all.substr(at, comma - at);
    if (s == "up" || s == "down" || s == "left" || s == "right")
      nav_dir(s == "up" ? 0 : s == "down" ? 1 : s == "left" ? 2 : 3);
    else
      nav(s == "next" ? 1 : s == "prev" ? -1 : s == "press" ? 2 : s == "back" ? 3 : 0);
    const int f = focus_;
    if (f >= 0 && f < static_cast<int>(buttons_.size()) && s != "press" && s != "back")
      std::printf(REKIT_LOG "launcher: focus %s\n", buttons_[f].log_name().c_str());
    at = comma + 1;
  }
}

// Checks, from the run loop once the checks have answered: MW3_LAUNCHER_UPDATE_ALL presses UPDATE ALL (N), then the
// box's UPDATE ALL (MW3_LAUNCHER_UPDATE_UNTICK=key unticks that game first; MW3_LAUNCHER_UPDATE_WHEN=file waits for
// it); MW3_LAUNCHER_UPDATE_GO the same with only the launcher ticked (its own update, as before 2026-11-30).
// MW3_LAUNCHER_UPDATE_LAUNCHER presses the end's UPDATE LAUNCHER (after a failure).
void Launcher::update_hooks() {
  if (screen_ != kMain || work() || checks_.asking() || own_update_.checking() || rechecking_) return;
  const bool all = sdlfe::family::sdl_env("LAUNCHER_UPDATE_ALL"), go = sdlfe::family::sdl_env("LAUNCHER_UPDATE_GO") && own_update_.newer();
  const char* when = sdlfe::family::sdl_env("LAUNCHER_UPDATE_WHEN");
  std::error_code ec;
  if ((all || go) && upd_box_ == kNoBox && update_count() > 0 && (!when || fs::exists(when, ec)) && !std::exchange(upd_hooked_, true)) {
    std::printf(REKIT_LOG "launcher: pressed UPDATE ALL (%d)\n", update_count());
    open_update_box();
    const char* off = sdlfe::family::sdl_env("LAUNCHER_UPDATE_UNTICK");
    for (UpdateRow& r : upd_rows_)
      if ((!all && r.game >= 0) || (off && r.game >= 0 && std::strcmp(off, upgrades::update::game_info(upgrades::update::game_at(r.game)).key) == 0))
        r.ticked = false;
    layout();
    std::printf(REKIT_LOG "launcher: pressed UPDATE ALL (the box's)\n");
    activate(kUpdateAll);
  }
  if (sdlfe::family::sdl_env("LAUNCHER_UPDATE_ALONE") && own_update_.newer() && !std::exchange(upd_hooked_, true)) return told(own_update_.install());  // as a page asks
  if (sdlfe::family::sdl_env("LAUNCHER_UPDATE_LAUNCHER") && upd_box_ == kEndBox && !upd_launcher_go_)
    for (const Button& b : buttons_)
      if (b.id == kUpdateLauncher && b.enabled) return std::printf(REKIT_LOG "launcher: pressed UPDATE LAUNCHER\n"), activate(kUpdateLauncher);
}

// MW3_LAUNCHER_MOUSE (checks): "move 712,130;click 712,130;wheel -2;down 800,120;up 800,300;still 712,130" (a click with
// no move before it), "key Escape;wait /file" (a key; held until that file is there) and "close;quit" (BT-196), a step a few frames, at
// the layout's 854x480, as the window's own events.
void Launcher::mouse_steps() {
  static const char* const at = sdlfe::family::sdl_env("LAUNCHER_MOUSE");
  static std::string left = at ? at : "";
  if (left.empty() || frames_ % 6 != 5) return;
  const size_t end = left.find(';');
  const std::string step = left.substr(0, end);
  std::error_code ec;
  if (step.rfind("wait ", 0) == 0 && !fs::exists(step.substr(5), ec)) return;  // held until that file is there
  left = end == std::string::npos ? std::string() : left.substr(end + 1);
  if (step == "close" || step == "quit") {  // the window's X; the Mac's Cmd+Q or its Dock's Quit
    std::printf(REKIT_LOG "launcher: step %s\n", step.c_str());
    SDL_Event e{};
    e.type = step == "close" ? SDL_EVENT_WINDOW_CLOSE_REQUESTED : SDL_EVENT_QUIT;
    if (step == "close") e.window.windowID = SDL_GetWindowID(win_);
    SDL_PushEvent(&e);
    return;
  }
  if (step.rfind("key ", 0) == 0) {  // a key pressed, by SDL's name for it ("key Escape")
    const int at = focus_ >= 0 ? focus_ : hot_;
    std::printf(REKIT_LOG "launcher: %s, at %s\n", step.c_str(), at >= 0 && at < static_cast<int>(buttons_.size()) ? buttons_[at].log_name().c_str() : "(none)");
    SDL_Event e{};
    e.type = SDL_EVENT_KEY_DOWN, e.key.windowID = SDL_GetWindowID(win_), e.key.key = SDL_GetKeyFromName(step.c_str() + 4), e.key.down = true;
    SDL_PushEvent(&e);
    e.type = SDL_EVENT_KEY_UP, e.key.down = false;
    SDL_PushEvent(&e);
    return;
  }
  char what[16] = {};
  float x = 0, y = 0;
  if (std::sscanf(step.c_str(), "%15s %f,%f", what, &x, &y) < 2) return;
  int w = W, h = H;
  SDL_GetWindowSize(win_, &w, &h);
  const float k = std::min(static_cast<float>(w) / W, static_cast<float>(h) / H);
  const std::string_view v = what;
  const Uint8 v_clicks = v == "dclick" ? 2 : 1;  // dclick: a double-click's second (2.5.0, a cover)
  auto push = [&](Uint32 type) {
    SDL_Event e{};
    e.type = type;
    if (type == SDL_EVENT_MOUSE_WHEEL) e.wheel.windowID = SDL_GetWindowID(win_), e.wheel.y = x;
    else if (type == SDL_EVENT_MOUSE_MOTION) e.motion.windowID = SDL_GetWindowID(win_), e.motion.x = x * k, e.motion.y = y * k;
    else
      e.button.windowID = SDL_GetWindowID(win_), e.button.button = SDL_BUTTON_LEFT, e.button.x = x * k, e.button.y = y * k,
      e.button.clicks = v_clicks;
    SDL_PushEvent(&e);
  };
  std::printf(REKIT_LOG "launcher: mouse: %s, over %s\n", step.c_str(), hot_ >= 0 ? buttons_[hot_].log_name().c_str() : "nothing");
  if (v == "wheel") return push(SDL_EVENT_MOUSE_WHEEL);
  if (v != "still") push(SDL_EVENT_MOUSE_MOTION);  // still: a click with no move before it
  if (v == "down" || v == "click" || v == "dclick" || v == "still") push(SDL_EVENT_MOUSE_BUTTON_DOWN);
  if (v == "up" || v == "click" || v == "dclick" || v == "still") push(SDL_EVENT_MOUSE_BUTTON_UP);
}

// LAUNCHER_VPAD (checks, BT-164): a virtual pad, then its buttons pressed in turn ("down,south,hold:down:700,
// stick:right,lb"; "unplug": out and in again; "wait:/file": held until it is there), a few frames apart, each step's
// focus logged; through SDL's own pad events, so the window's focus rule (LAUNCHER_PAD_BACKGROUND) applies as to a real pad.
void Launcher::vpad_steps() {
  static const char* const steps = sdlfe::family::sdl_env("LAUNCHER_VPAD");
  if (!steps) return;
  if (!vpad_) {
    SDL_VirtualJoystickDesc d;
    SDL_INIT_INTERFACE(&d);
    d.type = SDL_JOYSTICK_TYPE_GAMEPAD, d.naxes = SDL_GAMEPAD_AXIS_COUNT, d.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    d.name = "Launcher check pad";
    if (const char* ids = sdlfe::family::sdl_env("LAUNCHER_VPAD_IDS")) {  // "057e:2009": SDL knows its print by these
      unsigned v = 0, p = 0;
      if (std::sscanf(ids, "%x:%x", &v, &p) == 2) d.vendor_id = static_cast<Uint16>(v), d.product_id = static_cast<Uint16>(p);
    }
    vpad_ = SDL_AttachVirtualJoystick(&d);
    std::printf(REKIT_LOG "launcher: virtual pad %s\n", vpad_ ? "attached" : SDL_GetError());
    if (sdlfe::family::sdl_env("LAUNCHER_VJOY")) {  // and a joystick SDL has no layout for (CONTROLLERS' generic pass)
      SDL_VirtualJoystickDesc r;
      SDL_INIT_INTERFACE(&r);
      r.type = SDL_JOYSTICK_TYPE_UNKNOWN, r.naxes = 4, r.nbuttons = 12, r.nhats = 1, r.name = "Launcher check joystick";
      vjoy_ = SDL_AttachVirtualJoystick(&r);
      std::printf(REKIT_LOG "launcher: virtual joystick %s\n", vjoy_ ? "attached" : SDL_GetError());
    }
    vpad_wait_ = 10;
    return;
  }
  SDL_Joystick* j = SDL_GetJoystickFromID(vpad_);
  if (!j || vpad_wait_-- > 0) return;
  if (!vpad_held_.empty()) {
    if (SDL_GetTicks() < vpad_until_) return;
    const std::string h = vpad_held_;
    vpad_held_.clear();
    SDL_Joystick* r = vjoy_ ? SDL_GetJoystickFromID(vjoy_) : nullptr;
    if (h.rfind("stick", 0) == 0) SDL_SetJoystickVirtualAxis(j, SDL_GAMEPAD_AXIS_LEFTX, 0), SDL_SetJoystickVirtualAxis(j, SDL_GAMEPAD_AXIS_LEFTY, 0);
    else if (h.rfind("jb", 0) == 0 && r) SDL_SetJoystickVirtualButton(r, std::atoi(h.c_str() + 2), false);
    else if (h == "jh" && r) SDL_SetJoystickVirtualHat(r, 0, SDL_HAT_CENTERED);
    else SDL_SetJoystickVirtualButton(j, std::atoi(h.c_str()), false);
    vpad_wait_ = 4;
    return;
  }
  const std::string all = steps;
  if (vpad_logged_ != vpad_at_ && vpad_at_ > 0) {  // the last step's focus, once
    vpad_logged_ = vpad_at_;
    const int f = focus_ >= 0 ? focus_ : hot_;
    std::printf(REKIT_LOG "launcher: pad focus %s%s\n", f >= 0 && f < static_cast<int>(buttons_.size()) ? buttons_[f].log_name().c_str() : "(none)",
                notes_shown() ? (" (notes at line " + std::to_string(ui_.notes_top()) + ")").c_str() : "");
  }
  if (vpad_at_ > all.size()) return;
  const size_t comma = std::min(all.find(',', vpad_at_), all.size());
  std::string s = all.substr(vpad_at_, comma - vpad_at_);
  std::error_code ec;
  if (s.rfind("wait:", 0) == 0 && !fs::exists(s.substr(5), ec)) return;  // held until that file is there
  vpad_at_ = comma + 1;
  Uint64 hold = 80;
  if (s.rfind("hold:", 0) == 0) {
    const size_t c = s.find(':', 5);
    hold = c == std::string::npos ? 700 : std::strtoull(s.c_str() + c + 1, nullptr, 10);
    s = s.substr(5, c == std::string::npos ? std::string::npos : c - 5);
  }
  std::printf(REKIT_LOG "launcher: pad step %s\n", s.c_str());
  if (s == "unplug") {  // the next frame plugs one in again
    SDL_DetachVirtualJoystick(vpad_), vpad_ = 0;
    return;
  }
  if (s.rfind("stick:", 0) == 0) {
    const std::string w = s.substr(6);
    const bool x = w == "left" || w == "right";
    SDL_SetJoystickVirtualAxis(j, x ? SDL_GAMEPAD_AXIS_LEFTX : SDL_GAMEPAD_AXIS_LEFTY, w == "left" || w == "up" ? -32768 : 32767);
    vpad_held_ = "stick";
  } else if ((s.rfind("jb", 0) == 0 || s.rfind("jh", 0) == 0) && vjoy_) {  // the joystick's button n, its hat at a mask
    SDL_Joystick* r = SDL_GetJoystickFromID(vjoy_);
    if (!r) r = SDL_OpenJoystick(vjoy_);
    if (s[1] == 'b') SDL_SetJoystickVirtualButton(r, std::atoi(s.c_str() + 2), true), vpad_held_ = s;
    else SDL_SetJoystickVirtualHat(r, 0, static_cast<Uint8>(std::atoi(s.c_str() + 2))), vpad_held_ = "jh";
  } else {
    static const std::pair<const char*, int> names[] = {
        {"up", SDL_GAMEPAD_BUTTON_DPAD_UP},     {"down", SDL_GAMEPAD_BUTTON_DPAD_DOWN}, {"left", SDL_GAMEPAD_BUTTON_DPAD_LEFT},
        {"right", SDL_GAMEPAD_BUTTON_DPAD_RIGHT}, {"south", SDL_GAMEPAD_BUTTON_SOUTH},  {"east", SDL_GAMEPAD_BUTTON_EAST},   {"west", SDL_GAMEPAD_BUTTON_WEST},
        {"start", SDL_GAMEPAD_BUTTON_START},    {"back", SDL_GAMEPAD_BUTTON_BACK},      {"lb", SDL_GAMEPAD_BUTTON_LEFT_SHOULDER},
        {"rb", SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER}};
    int b = -1;
    for (const auto& [n, v] : names)
      if (s == n) b = v;
    if (b < 0) return;
    SDL_SetJoystickVirtualButton(j, b, true);
    vpad_held_ = std::to_string(b);
  }
  vpad_until_ = SDL_GetTicks() + hold;
}

// ---- a press right after what it answers ----

// A card's INSTALL or UPDATE pressed once it can be.
void Launcher::check_game_install() {
  if (const char* k = sdlfe::family::sdl_env("LAUNCHER_GAME_INSTALL"); k && !std::exchange(game_install_pressed_, true))
    for (int i = 0; i < upgrades::update::game_count(); ++i)
      if (std::strcmp(k, upgrades::update::game_info(upgrades::update::game_at(i)).key) == 0) install_game(i);
}

// CANCEL pressed once that part's bytes come.
void Launcher::check_cancel_at(int phase) {
  if (const char* at = sdlfe::family::sdl_env("LAUNCHER_CANCEL_AT"); at && phase == 1 && work()->got > 0 && work()->job_key == at &&
      !std::exchange(job_cancel_pressed_, true)) {
    std::printf(REKIT_LOG "launcher: CANCEL pressed during %s\n", at);
    activate(kCancel);
  }
}

void Launcher::check_needs() {
  if (sdlfe::family::sdl_env("LAUNCHER_NEEDS_GO")) activate(kNeedsGo);
}

// CHANGE FOLDER's pick where a game goes.
void Launcher::check_install_to() {
  if (const char* to = sdlfe::family::sdl_env("LAUNCHER_INSTALL_TO"); to && *to) picked(kInstallTo, to);
}

// A card's INSTALL: that folder picked, then INSTALL.
void Launcher::check_place() {
  if (!sdlfe::family::sdl_env("LAUNCHER_GAME_INSTALL")) return;
  check_install_to();
  activate(kPlaceGo);
}

// LOCATE's file, its folder asked: that one picked, then INSTALL.
void Launcher::check_file_place() {
  if (const char* to = sdlfe::family::sdl_env("LAUNCHER_INSTALL_TO"); to && *to) picked(kInstallTo, to), activate(kPlaceGo);
}

// A page's DOWNLOAD of the game files: that folder picked ("" kept), then DOWNLOAD.
void Launcher::check_files_place() {
  if (const char* to = sdlfe::family::sdl_env("LAUNCHER_FILES_PLACE"); to) {
    if (*to) picked(kInstallTo, to);
    activate(kPlaceGo);
  }
}

// CHANGE FOLDER's pick under a find.
void Launcher::check_files_to() {
  if (const char* to = sdlfe::family::sdl_env("LAUNCHER_FILES_TO"); to && *to) picked(kInstallTo, to);
}

// The next find's INSTALL to be pressed, and the notes' OK.
void Launcher::check_go_ahead(bool notes_too) {
  if (!sdlfe::family::sdl_env("LAUNCHER_GO")) return;
  auto_go_ = true;
  if (notes_too) auto_ok_ = true;
}

bool Launcher::check_go() {
  if (!std::exchange(auto_go_, false)) return false;
  activate(kGo);
  return true;
}

// MW3_LAUNCHER_PICK_OTHER, with MW3_LAUNCHER_PICKER=path:, passes the find over for the pick.
bool Launcher::check_pick_other() {
  if (!std::exchange(pick_other_, false)) return false;
  layout();
  activate(kPickOther);
  return true;
}

void Launcher::check_notes_ok() {
  if (std::exchange(auto_ok_, false)) activate(kNotesOk);
}

// The game's button on the games screen, as a player would.
void Launcher::check_play(int id) {
  if (std::exchange(auto_play_, false)) activate(id);
}

void Launcher::check_move_old() {
  if (const char* a = sdlfe::family::sdl_env("LAUNCHER_MOVE_OLD")) activate(std::strcmp(a, "remove") == 0 ? kRemoveOld : kKeepOld);
}

void Launcher::check_install_anyway() {
  if (sdlfe::family::sdl_env("LAUNCHER_INSTALL_ANYWAY")) activate(kInstallFileGo);
}

void Launcher::check_dialog_keys() { nav_steps(sdlfe::family::sdl_env("LAUNCHER_NAV_DIALOG")); }

// MW3_LAUNCHER_PICKER=cancel: no window, the ask answered as cancelled; =path:<file>, answered with that file.
bool Launcher::check_picker() {
  const char* check = sdlfe::family::sdl_env("LAUNCHER_PICKER");
  if (check && std::strcmp(check, "cancel") == 0) return Pick::done(&pick_, nullptr, 0), true;
  if (!check || std::strncmp(check, "path:", 5) != 0) return false;
  const char* list[] = {check + 5, nullptr};
  Pick::done(&pick_, list, 0);
  return true;
}

// The frame on screen saved: MW3_LAUNCHER_PICKER_SHOT at a picker's ask, MW3_LAUNCHER_FRAME_SHOT the run's last.
void Launcher::check_shot(const char* variable) {
  if (const char* path = sdlfe::family::sdl_env(variable)) save_frame(path);
}

// Checks (MW3_LAUNCHER_STATE, a file or a folder for one a run): a line of JSON each time something changed, the state
// with, beside it, the question, the notes and every word and button of the screen at that moment (a tool of the family's
// repo compares them). A player's start never fills the state.
void Launcher::save_state() {
  const char* to = sdlfe::family::sdl_env("LAUNCHER_STATE");
  if (!to || !*to) return;
  using state::json_text;
  const auto flag = [](bool v) { return std::string(v ? "true" : "false"); };
  const auto lines = [&](const std::vector<UiLine>& v) {
    std::vector<std::string> out;
    for (const UiLine& l : v) out.push_back(state::json_object({{"kind", json_text(l.kind)}, {"text", json_text(l.text)}}));
    return state::json_array(out);
  };
  const auto panels = [&](const std::vector<UiPanel>& v) {
    std::vector<std::string> out;
    for (const UiPanel& p : v)
      out.push_back(state::json_object({{"title", json_text(p.title)}, {"tag", json_text(p.tag)}, {"eyebrow", json_text(p.eyebrow)}, {"desc", json_text(p.desc)},
                                        {"buttons", json_text(p.buttons)}, {"on", flag(p.on)}, {"lines", lines(p.lines)}}));
    return state::json_array(out);
  };
  UiModel m = model();
  state::State now = fill();
  for (int n = 0; n < 3; ++n) {  // the work's thread moved on in between: both again, so they are of one moment
    UiModel after = model();
    if (after == m) break;
    m = std::move(after), now = fill();
  }
  // The keys of the game the screen is about and of the banner's: a page keeps those itself.
  const std::string about = header_game() >= 0 ? entry(header_game()).key : std::string();
  const std::string picked = screen_ == kMain && sel_panel_ >= 0 ? cover_names_[static_cast<size_t>(sel_panel_)].second : std::string();
  std::vector<std::pair<std::string, std::string>> shown, groups;
  const std::pair<const char*, const std::string*> words[] = {
      {"screen", &m.screen}, {"heading", &m.heading}, {"game", &m.game}, {"title", &m.title}, {"words", &m.words}, {"text", &m.text}, {"path", &m.path},
      {"status", &m.status}, {"status_kind", &m.status_kind}, {"package", &m.package}, {"stage", &m.stage}, {"message", &m.message}, {"percent", &m.percent},
      {"picker", &m.picker}, {"variant", &m.variant}, {"about", &about}, {"picked", &picked}, {"empty", &m.empty}, {"quit", &m.quit}, {"quit_text", &m.quit_text}, {"drop", &m.drop}};
  for (const auto& [k, v] : words) shown.push_back({k, json_text(*v)});
  std::vector<std::string> notes, items;
  for (const std::string& n : m.notes) notes.push_back(json_text(n));
  for (const UiItem& i : m.items)
    items.push_back(state::json_object({{"name", json_text(i.name)}, {"version", json_text(i.version)}, {"state", json_text(i.state)}, {"kind", json_text(i.kind)}}));
  for (const auto& [group, buttons] : m.buttons) {
    std::vector<std::string> out;
    for (const UiButton& b : buttons)
      out.push_back(state::json_object({{"label", json_text(b.label)}, {"sub", json_text(b.sub)}, {"right", json_text(b.right)}, {"tag", json_text(b.tag)},
                                        {"kind", json_text(b.kind)}, {"on", flag(b.on)}}));
    groups.push_back({group, state::json_array(out)});
  }
  shown.push_back({"fraction", std::to_string(m.fraction)});
  shown.push_back({"lines", lines(m.lines)}), shown.push_back({"notes", state::json_array(notes)}), shown.push_back({"items", state::json_array(items)});
  shown.push_back({"banner", panels({m.banner})}), shown.push_back({"rows", panels(m.rows)}), shown.push_back({"files", panels(m.files)});
  shown.push_back({"page_notes", lines(m.page_notes)}), shown.push_back({"buttons", state::json_object(groups)});

  const std::optional<state::Question> asked = question();
  const std::optional<state::Notes> read = notes_answer();
  std::string line = state::json_object({{"interface", std::to_string(state::kInterface)}, {"state", state::to_json(now)}, {"question", asked ? state::to_json(*asked) : "null"},
                                         {"notes", read ? state::to_json(*read) : "null"}, {"shown", state::json_object(shown)}});
  if (line == state_saved_) return;
  static const std::string file = [&] {
    std::error_code ec;
    SDL_Time now = 0;
    SDL_GetCurrentTime(&now);
    return fs::is_directory(to, ec) ? (fs::path(to) / (std::to_string(now) + ".jsonl")).string() : std::string(to);
  }();
  std::ofstream(file, std::ios::app | std::ios::binary) << line << '\n';
  state_saved_ = std::move(line);
}
