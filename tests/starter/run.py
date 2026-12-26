"""The starter (starter/, docs/make-a-launcher.md) built as anyone would and started, hidden, with no network and nobody's
folders: its games are on the screen, a press goes through to the launcher, and it quits.
  cmake -S starter -B <build> -G Ninja -DCEF_ROOT=<CEF> -DREKIT_WINDOW_TEST=ON && cmake --build <build>
  run.py <the launcher's program>    (the Mac: <build>/example-launcher.app/Contents/MacOS/example-launcher)"""
import json, os, pathlib, subprocess, sys, tempfile, time

program = pathlib.Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as folder:
    at = pathlib.Path(folder).resolve()
    for d in ("home", "pref", "usual", "games", "wd", "tmp", "talk"):
        (at / d).mkdir()
    home, nowhere = str(at / "home"), "http://127.0.0.1:9/"
    keep = {k: os.environ[k] for k in ("PATH", "SystemRoot", "SYSTEMROOT", "WINDIR", "COMSPEC", "LANG", "ProgramData", "ProgramFiles", "NUMBER_OF_PROCESSORS", "LD_LIBRARY_PATH") if k in os.environ}
    env = {**keep, **{k: home for k in ("HOME", "USERPROFILE", "APPDATA", "LOCALAPPDATA", "CFFIXED_USER_HOME", "XDG_CACHE_HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME")},
           **{k: str(at / "tmp") for k in ("TMPDIR", "TMP", "TEMP")}, "SDL_VIDEO_DRIVER": "dummy", "SDL_AUDIO_DRIVER": "dummy",
           "EXAMPLE_PREF_ROOT": str(at / "pref"), "EXAMPLE_USUAL_FOLDER": str(at / "usual"), "EXAMPLE_GAMES_DIR": str(at / "games"), "EXAMPLE_COUNTS_TO": nowhere, "EXAMPLE_REPORT_TO": nowhere,
           "EXAMPLE_LAUNCHER_PAGE_TEST": str(at / "talk")}
    out = open(at / "out.txt", "wb")
    launcher = subprocess.Popen([program, "--write-dir", at / "wd", "--window", "1280x720", "--nosound", "--hidden"], env=env, stdin=subprocess.DEVNULL, stdout=out, stderr=out)
    log = lambda: "\n".join(f.read_text("utf-8", "replace") for f in (at / "out.txt", *(at / "wd").glob("*.log")))   # on Windows only in its file
    count = 0

    def test(what, rest=""):
        global count
        count += 1
        with open(at / "talk/do", "ab") as f:
            f.write(f"{what} {count} {rest}".rstrip().encode() + b"\n")
        end = time.time() + 40
        while time.time() < end and launcher.poll() is None:
            said = at / "talk/said"
            for line in said.read_text("utf-8").splitlines() if said.exists() else ():
                if line.startswith(f"{count} "):
                    return line.split(" ", 1)[1]
            time.sleep(.02)
        raise RuntimeError(f"no answer to {what} {rest}; the launcher: {launcher.poll()}")

    def until(js):
        end = time.time() + 30
        while (is_ := test("eval", js)) != "true":
            if time.time() > end:
                raise RuntimeError(f"never true: {js}: {is_}")
            time.sleep(.05)

    try:
        test("ready")
        until("launcher.state.games.map(g => g.key).join() === 'kite,harbor,lantern'")   # catalog/games.json
        until("document.querySelectorAll('.games img').length === 3 && [...document.images].every(i => i.complete && i.naturalWidth > 0)")
        until("launcher.state.games[0].look.color === '#4f8fc0' && launcher.state.games[2].status === 'coming'")
        until("launcher.state.launcher.name === 'Example Launcher' && document.querySelector('h1').textContent === 'EXAMPLE GAMES'")
        test("eval", "go('settings')")
        until("document.querySelectorAll('.setting button[aria-pressed]').length >= 2")
        was = json.loads(test("eval", "launcher.state.settings[0].value"))
        test("click", ".setting button[aria-pressed]")
        until(f"launcher.state.settings[0].value === {json.dumps(not was)}")
        test("eval", "go('library')")
        test("eval", "launcher.ask('quit')") if launcher.poll() is None else None
    except RuntimeError as e:
        if launcher.poll() is None or launcher.returncode:   # quitting may end it before it answers
            launcher.poll() is None and launcher.kill()
            launcher.wait()
            print(e), print(log()[-4000:])
            sys.exit(1)
    code = launcher.wait(30)
    said = log()
    others = [w for w in ("battletech", "mechwarrior", "mw3:", "MW3_") if w in said]
    if "is not using UTF-8" in said:
        others.append("on Windows, tools/package/utf8.manifest isn't in it")
    print(f"the starter: exit {code}, {'its pages came up' if 'its pages have come up' in said else 'NO PAGES'}, another family's words: {others or 'none'}")
    sys.exit(code or "its pages have come up" not in said or bool(others))
