# Controllers and keyboard setup (BT-163, 2026-12-21)

For a game that has no button setup of its own (retro-re, ALBW). It is off unless the game's recipe lists its
controls in `MenuHooks::controls` (`rekit/controls.h`). The BattleTech games don't use it: they set up their own
buttons. It works the way EmulationStation's controller setup does (RetroPie's fork, MIT). Its rules are kept and
its UI is redrawn in the kit's menu (THIRD-PARTY.md).

## The recipe

```cpp
rekit::Controls c;
c.entries = {
  {"a", "A"},                                  // a button, required
  {"zl", "ZL", rekit::ControlEntry::kButton, true},  // may be skipped
  {"circle_pad", "CIRCLE PAD", rekit::ControlEntry::kStick, false,
   {"cpad_up", "cpad_down", "cpad_left", "cpad_right"}},  // a stick
  {"rstick", "RIGHT STICK", rekit::ControlEntry::kStick, true,
   {"rstick_up", "rstick_down", "rstick_left", "rstick_right"}, /*on_pad*/ false},
};
c.keyboard_first = false;            // never assumed a keyboard: the start hook may open the page
c.file = "settings.toml";            // under the menu's user_folder
c.hotkey_default = {"guide", "back"}; // the first one the pad has (on a Mac both: The hotkey)
c.reload = [] { /* read the bindings again */ };
hooks.controls = c;
```

- **The entries** are asked in order.
- **A stick:**
  - On a pad, the page asks for it whole ("move the stick for CIRCLE PAD") and saves `"left"` or `"right"` under
    its id.
  - On the keyboard, it asks for the four keys, saved under the four action ids.
  - `on_pad = false` means it is asked on the keyboard only.
- **A combination** (BT-303): a button entry with `combo = true` takes one button, or one held and another pressed.
  Controllers only: on the keyboard it is asked as one key.
- **The hotkey** is the kit's own last entry, asked on pads only. It can always be skipped, and skipping it saves
  `hotkey = []` (no hotkey).

## The file

The kit only touches what the page saved; every other key, comment and line stays as it was.

```toml
[keyboard]
a = ["X"]                 # SDL key names

[gamepad]                 # every pad; a game that reads only this table keeps working
a = ["east"]
circle_pad = "left"
hotkey = ["back"]
deadzone = 0.25           # the game's own keys, left alone

[gamepad_device.0300...]  # one pad (SDL GUID), on top of [gamepad]
name = "Pro Controller"
a = ["east"]

[gamepad_mapping]         # an unknown joystick's layout, added with SDL_AddGamepadMapping at every start
0300... = "0300...,Odd Stick,a:b0,b:b1,dpup:h0.1,..."
```

- **Names:**
  - Pad buttons are positional (`south east west north`) or SDL's names (`back guide start leftstick rightstick
    leftshoulder rightshoulder dpup dpdown dpleft dpright misc1 paddle1-4 touchpad`), plus `lefttrigger` and
    `righttrigger`.
  - A combination is one string, the held button first: `grapple = ["rightstick+dpup"]`. A list may hold both kinds.
    Any two buttons or triggers will do, never a stick's movement.
  - A game reads each string with `rekit::read_pad_input`, which knows the names: `held` (empty for one button) and
    `pressed`. What the two buttons' own controls do meanwhile is the game's. The advice: the combination wins, and the
    second button's own control doesn't fire.
  - A capture replaces an action's list with the one input pressed.
- **A save** writes both `[gamepad]` and that pad's device table.
- **The file is read again just before a save,** so settings the game wrote there since its start stay. One that is there
  and can't be read is left alone, and the page says it could not save.
- **Reading:** a game reading the layers looks in the device table first, then `[gamepad]`
  (`rekit::controls_strings`).

## The page

CONTROLLERS sits in the kit's menu after GAME FILES (and DISPLAY).

- **What it lists:** the keyboard and each connected pad, with SET UP.
- **The setup:** it names each button in turn. A press is taken when it is let go. Holding for 1 s skips a step
  that may be skipped.
- **Refused inputs:** an input already taken by an earlier step is refused ("ALREADY TAKEN BY A"), except for the
  hotkey.
- **A combination** is taken once both buttons are let go, and a second press ends the hold that would skip. Several
  may share the held button, which may also be a control of its own. Refused: the same two buttons again, either way
  round, and a hotkey whose North or Start is already a control's combination.
- **Stopping:**
  - Keyboard setup takes every key, so it stops with CANCEL (the mouse) or any button on a connected controller
    (BT-301). Nothing is saved, and the page says the controller is ready. While a controller is connected, the setup
    names it and says so.
  - Pad setup stops with Esc.
- **An unknown joystick** (one not in SDL's database) is set up in two passes:
  1. EmulationStation's generic layout list, saved as an SDL mapping in `[gamepad_mapping]`. That makes it a pad.
  2. The game's buttons.

## When it opens by itself

This applies only to a game with `keyboard_first = false`. The page opens after the splash when:

- an unknown pad is connected, or
- no pad is connected and `[keyboard]` is missing from the file.

Opened because there was no controller, the page closes by itself once one SDL knows is connected. If something is
being set up then, it goes on, and a button on the controller stops a keyboard's setup and closes the page. A game
with its own rule for opening the page (`keyboard_first = true`) gets the same with `GameMenu::show_until_controller()`.
A game's own menu entry uses `GameMenu::show_controllers()`, which stays open when a controller is connected.

It also opens when an unknown joystick is plugged in during play. Keyboard-first games never open it by themselves.
`RE_KIT_TEST=1` turns the start hook off.

## The hotkey (as RetroPie's)

On macOS 26 the Home button (`guide`) opens the system's games app. So on a Mac, where a game's default begins with
`guide`, the next button of the list that the pad has is a hotkey as well (BT-302); either one works. A hotkey the
player has set up is used alone. That next button, pressed on its own, reaches the game when it is let go, as any
hotkey's press does.

The hotkey works on every pad the kit opened, while the menu is closed:

- **Hotkey + North** (the top face button: X on a Nintendo pad, Y on an Xbox one) opens the kit's menu.
- **Hotkey + Start, held 1 s** (`rekit::Hotkey::kQuitHoldMs`), quits through `MenuHooks::quit`. A game with no
  `quit` has no Hotkey + Start.
- **What the game sees:**
  - The hotkey's own press is held until it is let go. With no combination, its press and release are both
    delivered then.
  - A combination is swallowed whole, so the game never sees half of one.
  - Start let go before the second is up is the game's: the hotkey's press, then Start's press and release, in
    order.
  - Any other button with the hotkey down lets the held press go first.

## A and B in our own screens (BT-198)

The launcher, the setup screen, its file list and the open in-game menu ask one rule which button accepts and which goes back:
`pad_press` in `rekit/sdl/controls_input.h`. It goes by the letter printed on the controller that was pressed
(`SDL_GetGamepadButtonLabel`), so two controllers with different layouts each work as printed.

| Controller | Accepts | Goes back |
|---|---|---|
| Xbox, and any that says it is one (an 8BitDo in its Xbox mode) | A, bottom | B, right |
| PlayStation | Cross, bottom | Circle, right |
| Switch Pro, a pair of Joy-Cons, SNES | A, right | B, bottom |
| GameCube | A, bottom | B, left (X, at the right, does nothing) |
| One Joy-Con sideways: right | A, bottom | B, left |
| One Joy-Con sideways: left (arrows, no letters) | bottom | right |
| No print known | bottom | right |

- SDL labels a sideways Joy-Con as if it were upright, so the rule has those two itself.
- SDL knows Nintendo's GameCube adapter and the Mayflash kind as GameCube controllers. A USB pad in a GameCube's shape
  that says nothing of the kind goes by place.
- Start still accepts and Back still goes back, in the screens that had them.
- **Never by letter:** a game's own buttons, what a capture records (`south`, `east`: places), and Hotkey + the top
  button, which opens the menu.
- Hints name what is printed (`pad_print`): the file list's, for the controller in use (A and B, CROSS and CIRCLE, THE
  BOTTOM BUTTON and THE RIGHT BUTTON with no letters), and the launcher's while the keyboard is set up, for all that are
  connected: B, Circle, or both (`pad_back_words`).

Tests: `pad_letters_accept_and_go_back_as_printed`, `game_menu_pads_accept_and_go_back_as_printed`,
`setup_screen_pads_accept_and_go_back_as_printed`, `file_list_goes_by_the_letters_printed`,
`game_menu_controls_capture_stays_by_place`, and the launcher's (the hub's docs/launcher.md).

## The launcher's page (BT-164)

A launcher asks a game for its controls with `game --controls` (DESIGN.md, The launcher contract), only when the
game's `--status` says `"controls": 1`. The game answers from the same `Controls` its menu gets:

```cpp
if (rekit::serves_controls(args)) return rekit::serve_controls(hooks.controls, hooks.user_folder);
status.controls = rekit::served_controls(hooks.controls);
```

The launcher's page runs the same capture (`capture_steps`, `Capture`, `save_capture`, the generic pass) and writes the
same file, `controls_file(c, user_folder)`. `reload` doesn't cross: SET UP is greyed out while the game is running
("Close the game first"), so a game that writes its settings at exit can't overwrite what the launcher just saved.

Both pages read SDL's events through `rekit/sdl/controls_input.h`: the names the file holds (`pad_button_name`), how a
stick, a trigger, a raw axis or a hat counts as pressed (`InputReader`, pressed past 16000, let go under 8000), the
file read and written through a `.new` file, and every `[gamepad_mapping]` given to SDL before the pads are listed.

On the launcher (kit `launcher/`): a kit game's page shows CONTROLLERS beside BACK when its status says
`"controls": 1`. The screen lists the keyboard and every connected controller, each a SET UP plate saying what it
has (set up, the game's buttons, or an unknown controller). A controller SDL has no layout for goes through the
generic pass first; its layout is saved under `[gamepad_mapping]` and it is a gamepad from then on, then the game's
own buttons are asked. While a device is set up it takes all its inputs: CANCEL by mouse, Esc for a controller, a
controller's B for the keyboard. Keys and a pad keep their focus through it (CANCEL, then the device's SET UP).
Stopped, the game's file is as it was. One thing stays: an unknown controller's own layout, once it is complete. It
describes the device, not the game, and saves asking again.
The hold's bar fills as a button is held and the step is skipped when its second is up. When that was the last step, the
setup is saved once the button is let go: held on, its repeats would press what the next screen has.
The setup itself is the core's (`launcher/src/core/controllers.h`, `core::Controllers`): inputs come in by name, and SDL's
side (the controllers it has open, their events, a new layout given to it) stays in `launcher.cpp`.
