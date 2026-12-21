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
c.hotkey_default = {"guide", "back"}; // the first one the pad has
c.reload = [] { /* read the bindings again */ };
hooks.controls = c;
```

- **The entries** are asked in order.
- **A stick:**
  - On a pad, the page asks for it whole ("move the stick for CIRCLE PAD") and saves `"left"` or `"right"` under
    its id.
  - On the keyboard, it asks for the four keys, saved under the four action ids.
  - `on_pad = false` means it is asked on the keyboard only.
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
  - A capture replaces an action's list with the one input pressed.
- **A save** writes both `[gamepad]` and that pad's device table.
- **Reading:** a game reading the layers looks in the device table first, then `[gamepad]`
  (`rekit::controls_strings`).

## The page

CONTROLLERS sits in the kit's menu after GAME FILES (and DISPLAY).

- **What it lists:** the keyboard and each connected pad, with SET UP.
- **The setup:** it names each button in turn. A press is taken when it is let go. Holding for 1 s skips a step
  that may be skipped.
- **Refused inputs:** an input already taken by an earlier step is refused ("ALREADY TAKEN BY A"), except for the
  hotkey.
- **Stopping:**
  - Keyboard setup takes every key, so it stops with CANCEL (the mouse).
  - Pad setup stops with Esc.
- **An unknown joystick** (one not in SDL's database) is set up in two passes:
  1. EmulationStation's generic layout list, saved as an SDL mapping in `[gamepad_mapping]`. That makes it a pad.
  2. The game's buttons.

## When it opens by itself

This applies only to a game with `keyboard_first = false`. The page opens after the splash when:

- an unknown pad is connected, or
- no pad is connected and `[keyboard]` is missing from the file.

It also opens when an unknown joystick is plugged in during play. Keyboard-first games never open it by themselves.
`RE_KIT_TEST=1` turns the start hook off.

## The hotkey (as RetroPie's)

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

## The launcher's page (BT-164)

A launcher asks a game for its controls with `game --controls` (DESIGN.md, The launcher contract), only when the
game's `--status` says `"controls": 1`. The game answers from the same `Controls` its menu gets:

```cpp
if (rekit::serves_controls(args)) return rekit::serve_controls(hooks.controls, hooks.user_folder);
status.controls = rekit::served_controls(hooks.controls);
```

The launcher's page runs the same capture (`capture_steps`, `Capture`, `save_capture`, the generic pass) and writes the
same file, `controls_file(c, user_folder)`. `reload` doesn't cross: SET UP is greyed out while the game is running.
