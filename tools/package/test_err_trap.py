"""BT-109, BT-168: the package scripts never stop unsaid (err_trap.sh). combined.sh, make_app.sh and make-appimage.sh run in a made-up
launcher's folder with a stand-in git, cmake and signer on PATH, so nothing is built, signed or notarized; each is made to fail
inside a step, and its log has to say the step and "<script>:<line>: stopped, exit <n>":

- combined.sh: `git worktree add` fails (exit 3).
- make_app.sh: the signer's check refuses (exit 1); the launcher's build fails with Ninja's words on stdout only.
- make-appimage.sh: the launcher's build fails (exit 1).
And each stops before anything outside a launcher's folder, and with an AppId that is still the starter's.

    python3 -I tools/package/test_err_trap.py
"""
import os
import re
import shutil
import stat
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/package'))
import made_up  # noqa: E402

KIT = 'extern/re-kit/'
FAILS = []


def check(ok, what):
    print(('ok    ' if ok else 'FAIL  ') + what)
    if not ok:
        FAILS.append(what)


def tool(path, body):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text('#!/bin/bash\n' + body)
    path.chmod(path.stat().st_mode | stat.S_IXUSR)


def tree(t, **family):
    made_up.repo(t, family)
    for d in ('tools/package', 'third_party'):
        shutil.copytree(ROOT / d, t / KIT / d, dirs_exist_ok=True)
    bin_ = t / 'bin'
    tool(bin_ / 'git', 'case "$1 $2" in "worktree add") echo "fatal: forced" >&2; exit 3 ;; esac\nexit 0\n')
    tool(bin_ / 'cmake', 'b=""; build=0\nwhile [ $# -gt 0 ]; do case "$1" in -B) b="$2"; shift ;; --build) build=1 ;; esac; shift; done\n'
                         'if [ "$build" = 1 ]; then echo "FAILED: src/frontend/forced.cpp.o"; echo "forced.cpp:1: error: forced"; '
                         'echo "ninja: build stopped: subcommand failed."; exit 1; fi\nmkdir -p "$b"\n'
                         'echo "{\\"version\\":\\"v9.9.9\\",\\"target\\":\\"it\\",\\"window\\":\\"$b/files\\",\\"family\\":\\"family.json\\"}" > "$b/launcher-package.json"\n')
    tool(t / KIT / 'tools/macos/sign_notarize.sh',
         '[ -n "${REFUSE:-}" ] && { echo "refused: forced" >&2; exit 1; }\n[ "$1" = check ] && { echo unsigned; exit 0; }\nexit 9\n')
    tool(t / KIT / 'tools/package/get_appimage_tools.sh', 'exit 0\n')
    (t / KIT / 'tools/window').mkdir(parents=True, exist_ok=True)
    (t / KIT / 'tools/window/chromium.py').write_text('')  # its own tests are beside it
    for d in ('prefix', 'cef'):
        (t / d).mkdir(exist_ok=True)
    return bin_


def run(t, bin_, args, **more):
    env = dict(os.environ, PATH=f'{bin_}:{Path(sys.executable).parent}:/usr/bin:/bin', RE_ALLOW_UNSIGNED='1', **more)
    for k in ('RE_SIGN_IDENTITY', 'RE_NOTARY_PROFILE', 'MW3_SIGN_IDENTITY', 'MW3_NOTARY_PROFILE'):
        env.pop(k, None)
    return subprocess.run(['/bin/bash'] + args, cwd=t, env=env, capture_output=True, text=True, timeout=60)


def line_of(rel, text):
    for n, l in enumerate((ROOT / 'tools/package' / rel).read_text().splitlines(), 1):
        if text in l:
            return n
    raise SystemExit(f'{text!r} not in {rel}')


with tempfile.TemporaryDirectory() as d:
    t = Path(d)
    bin_ = tree(t)

    r = run(t, bin_, [KIT + 'tools/package/combined.sh', 'mac', 'v9.9.9', '--cef', 'cef', 'cef'])
    n = line_of('combined.sh', 'git worktree add --detach')
    print(r.stderr, end='')
    check(r.returncode == 3, f'combined.sh exits with the failed command\'s 3 (got {r.returncode})')
    check('combined.sh: a clean worktree at v9.9.9\n' in r.stderr, 'combined.sh logs the step it was in')
    said = re.search(r'combined\.sh:(\d+): stopped, exit 3: git worktree add --detach', r.stderr)
    check(said and n <= int(said[1]) <= n + 8, f'combined.sh says its line {n}, or that of its block\'s end (Bash 3.2), and the command that stopped it')

    r = run(t, bin_, [KIT + 'tools/package/make_app.sh', '--cef', 'cef', '--cpu', 'arm64'])
    print(r.stderr, end='')
    check(r.returncode != 0, f'make_app.sh fails (got {r.returncode})')
    check("make_app.sh: the launcher's build\n" in r.stderr, 'make_app.sh logs the step it was in')
    check('forced.cpp:1: error: forced' in r.stderr, "make_app.sh prints the build's own error")
    check("make_app.sh: the launcher's build failed (build-mac-pkg/build.log)" in r.stderr, 'make_app.sh says the build failed')
    check('make_app.sh: the app\n' not in r.stderr, 'make_app.sh stops at the build')

    r = run(t, bin_, [KIT + 'tools/package/make_app.sh', '--cef', 'cef', '--cpu', 'arm64'], REFUSE='1')
    n = line_of('make_app.sh', 'MODE=$("$SIGNER" check)')
    print(r.stderr, end='')
    check(r.returncode == 1, f'make_app.sh exits 1 when the signer refuses (got {r.returncode})')
    check(f'make_app.sh:{n}: stopped, exit 1: MODE=' in r.stderr, f'make_app.sh says its line {n} and the command that stopped it')

    r = run(t, bin_, [KIT + 'tools/package/make-appimage.sh', 'prefix', 'deps', 'cef'])
    n = line_of('make-appimage.sh', 'cmake --build $B --target')
    print(r.stderr, end='')
    check(r.returncode == 1, f'make-appimage.sh exits with the build\'s 1 (got {r.returncode})')
    check("make-appimage.sh: the launcher's build\n" in r.stderr, 'make-appimage.sh logs the step it was in')
    check(f'make-appimage.sh:{n}: stopped, exit 1: cmake --build $B --target' in r.stderr,
          f'make-appimage.sh says its line {n} and the command that stopped it')
    check('make-appimage.sh: the AppDir\n' not in r.stderr, 'make-appimage.sh stops at the build')

    scripts = (['combined.sh', 'mac', 'v9.9.9', '--cef', 'cef', 'cef'], ['make_app.sh', '--cef', 'cef', '--cpu', 'arm64'], ['make-appimage.sh', 'prefix', 'deps', 'cef'])
    tree(t, setup_app_id='00000000-0000-4000-8000-000000000000')
    for script, *args in scripts[1:]:
        r = run(t, bin_, [KIT + 'tools/package/' + script, *args])
        check(r.returncode != 0 and "still the starter's" in r.stderr and 'forced.cpp' not in r.stderr, f"{script} refuses the starter's AppId before it builds")
    (t / 'packaging/packaging.json').unlink()
    for script, *args in scripts:
        r = run(t, bin_, [KIT + 'tools/package/' + script, *args])
        check(r.returncode != 0 and 'packaging/packaging.json' in r.stderr, f"{script} stops outside a launcher's own folder")

print(f'{len(FAILS)} failed')
sys.exit(1 if FAILS else 0)
