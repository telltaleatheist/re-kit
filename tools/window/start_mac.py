#!/usr/bin/env python3
"""A finished Mac launcher started before it is notarized: its pages have to come up as it is signed.

    start_mac.py APP PAGES NAME      PAGES: the pages' folder, NAME: whose they are (catalog/pages.json's "pages")

A copy is started (an app that has run can't have a ticket stapled), hidden, with --check-pages, in a home of its own. Each
process of Chromium has to run from a helper of its kind (launcher/src/window/mac/in_app.sh). Exit 0: good."""
import json
import os
import pathlib
import plistlib
import re
import subprocess
import sys
import tempfile
import time
import zipfile

# The rest: " Helper". The graphics process has its own only where Chromium may draw 3D by the processor.
KINDS = {'renderer': (' Helper (Renderer)',), 'gpu-process': (' Helper', ' Helper (GPU)')}
CONTROLLERS = ('SDL_JOYSTICK_HIDAPI', 'SDL_JOYSTICK_MFI', 'SDL_JOYSTICK_IOKIT')


def helpers(copy, program):
    """{(kind, the helper it runs from)} of the copy's processes now."""
    lines = subprocess.run(['ps', '-axww', '-o', 'command='], capture_output=True, text=True, errors='replace').stdout.splitlines()
    found = (re.search(r'/Contents/MacOS/(.+?) --type=([a-z-]+)', line) for line in lines if f'{copy}/' in line)
    return {(m[2], m[1]) for m in found if m}


def pack(pages, name, to):
    with zipfile.ZipFile(to, 'w', zipfile.ZIP_DEFLATED) as z:
        for p in sorted(pages.rglob('*')):
            if p.is_file() and not p.name.startswith('.'):
                data = p.read_bytes()
                if p == pages / 'page.json':  # what a package has more than a launcher's own pages
                    data = json.dumps({**json.loads(data), 'pages': name, 'number': 1, 'launcher': '1.0.0'}).encode()
                z.writestr(p.relative_to(pages).as_posix(), data)


def main(app, pages, name):
    app = pathlib.Path(app).resolve()
    program = plistlib.loads((app / 'Contents/Info.plist').read_bytes())['CFBundleExecutable']
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as t:
        t = pathlib.Path(t).resolve()
        home, copy, package = t / 'home', t / 'copy.app', t / 'pages.zip'
        home.mkdir()
        subprocess.run(['ditto', app, copy], check=True)
        pack(pathlib.Path(pages), name, package)
        env = dict(os.environ, HOME=str(home), CFFIXED_USER_HOME=str(home), TMPDIR=str(home), SDL_VIDEO_DRIVER='dummy', SDL_AUDIO_DRIVER='dummy', **dict.fromkeys(CONTROLLERS, '0'))
        with open(t / 'said', 'w+', errors='replace') as said:
            p = subprocess.Popen([copy / 'Contents/MacOS' / program, '--check-pages', package], env=env, stdout=said, stderr=subprocess.STDOUT)
            seen, until = set(), time.monotonic() + 600  # an Intel one on Apple silicon: minutes
            while p.poll() is None and time.monotonic() < until:
                seen |= helpers(copy, program)
                time.sleep(0.3)
            if p.poll() is None:
                p.terminate()
            said.seek(0)
            lines = said.read().splitlines()
    bad = [f'{kind} runs from {helper}' for kind, helper in sorted(seen) if helper not in [program + end for end in KINDS.get(kind, (' Helper',))]]
    if not {'renderer', 'gpu-process'} <= {kind for kind, _ in seen}:
        bad.append(f'only these processes were seen: {sorted(seen)}')
    # Whether they come up is what signing can break. What the questions look like is for the pages' own checks: an Intel
    # one on a busy Mac with Apple silicon may draw one too late, and that is only said.
    lines = [line for line in lines if ':ERROR:' not in line]
    if p.returncode not in (0, 1) or not all(f'came up, every action {way}' in lines for way in ('done', 'refused')):
        bad += [f'its pages did not come up (exit {p.returncode})', *lines[-20:]]
    for line in lines:
        if line.startswith('wrong: ') and not bad:
            print(f'note: {line}')
    print('\n'.join(['not good:', *bad]) if bad else f'{app.name}, started: its pages come up, each process from its own helper')
    return 1 if bad else 0


if __name__ == '__main__':
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    sys.exit(main(*sys.argv[1:]))
