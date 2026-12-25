#!/usr/bin/env python3
"""The small package beside a launcher's whole one: all of it but Chromium's own files, which a launcher that has the same
Chromium joins to it (docs/launcher-window.md, A small update; launcher/src/frontend/sdl/small_update.h reads it).

    small_update.py list <windows|mac-arm64|mac-intel> <chromium.py's list> <the folder's path in the package> <to>
        chromium-files.txt, which goes into the whole package: Chromium's files with their sums. Its own sum is what a
        launcher must have for the small one ("keeps").
    small_update.py run <chromium.py's list> <AppDir> <the folder's path in it> <mksquashfs> <sort file> [<option>...]
        the same for an AppImage, written into its folder in the AppDir: Chromium's files are one run of bytes at the
        start of its squashfs when they are sorted first (<sort file>, for mksquashfs' -sort). Its sum and length are
        taken from a squashfs of them alone, made with the same options.
    small_update.py make <system> <the whole package> <to> [<said.json>]
        windows: the package's folder, and a folder without Chromium's files for the zip and the Setup; mac: the finished
        app, and a zip; linux: the finished AppImage, and its two ends. The sums for the catalog go into said.json.
    small_update.py check <system> <small> <whole> <said.json> [<an earlier whole>]
        the join done here from the finished files (zip, .dmg, AppImage), with the Chromium of the earlier release's
        whole package (its own without one), and compared with the whole one: refused unless they are the same.
"""
import argparse
import contextlib
import hashlib
import json
import os
import pathlib
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile

LIST = 'chromium-files.txt'
LICENSES = {'LICENSE.txt', 'CREDITS.html'}
WHOLE = {'windows': 'windows.zip', 'mac-arm64': 'mac-arm64.dmg', 'mac-intel': 'mac-intel.dmg', 'linux': 'linux.AppImage'}
CHUNK = 1 << 20


class Refused(Exception):
    pass


def sum_of(f):
    h = hashlib.sha256()
    with open(f, 'rb') as r:
        for part in iter(lambda: r.read(CHUNK), b''):
            h.update(part)
    return h.hexdigest()


def text_sum(t):
    return hashlib.sha256(t.encode()).hexdigest()


def named(known):
    """{name in Chromium's folder: sum} from chromium.py's list."""
    out = dict(reversed(l.split('  ', 1)) for l in pathlib.Path(known).read_text(encoding='utf-8').splitlines())
    return {n: s for n, s in out.items() if n not in LICENSES}


def write(to, text):
    pathlib.Path(to).write_text(text, encoding='utf-8', newline='\n')


def write_list(known, folder, to):
    write(to, ''.join(f'{s}  {folder}/{n}\n' for n, s in sorted(named(known).items())))


def tree_list(folder, also=(), modes=False):
    """small_update.cpp's tree_list, byte for byte."""
    folder, lines = pathlib.Path(folder), [(p.encode(), f'{s}  {p}\n') for p, s in also]
    for f in folder.rglob('*'):
        if f.is_symlink():
            raise Refused(f'{f}: a link')
        if f.is_file():
            rel = f.relative_to(folder).as_posix()
            lines.append((rel.encode(), f"{sum_of(f)} {'*' if modes and f.stat().st_mode & 0o100 else ' '}{rel}\n"))
    return ''.join(l for _, l in sorted(lines))


def kept_of(text):
    return [(l[66:], l[:64]) for l in text.splitlines()]


def folder_list(package):
    found = list(pathlib.Path(package).glob(f'chromium-*/{LIST}'))
    if len(found) != 1:
        raise Refused(f'{package}: {len(found)} of chromium-<version>/{LIST}')
    return found[0].read_text(encoding='utf-8')


def app_list(app):
    return (pathlib.Path(app) / 'Contents/Resources' / LIST).read_text(encoding='utf-8')


def files_at(f):
    """Where an AppImage's files begin, past the squashfs' superblock; and where they end."""
    with open(f, 'rb') as r:
        h = r.read(64)
        at = struct.unpack_from('<Q', h, 0x28)[0] + struct.unpack_from('<H', h, 0x3a)[0] * struct.unpack_from('<H', h, 0x3c)[0] if h[:4] == b'\x7fELF' else 0
        r.seek(at)
        s = r.read(96)
    if s[:4] != b'hsqs':
        raise Refused(f'{f}: no AppImage')
    return at + 96, at + struct.unpack_from('<Q', s, 64)[0]


def part_of(f, at, n):
    with open(f, 'rb') as r:
        r.seek(at)
        while n:
            b = r.read(min(n, CHUNK))
            if not b:
                raise Refused(f'{f}: too short')
            n -= len(b)
            yield b


def part_sum(f, at, n):
    h = hashlib.sha256()
    for b in part_of(f, at, n):
        h.update(b)
    return h.hexdigest()


def run(known, appdir, folder, mksquashfs, order, options):
    at, names = pathlib.Path(appdir) / folder, sorted(named(known))
    for name, s in named(known).items():
        if sum_of(at / name) != s:
            raise Refused(f"{name}: not Chromium's file")
    ranked = lambda prefix: ''.join(f'{prefix}{n} {32000 - i}\n' for i, n in enumerate(names))
    write(order, ranked(f'{folder}/'))
    with tempfile.TemporaryDirectory(dir=pathlib.Path(order).parent) as d:
        d = pathlib.Path(d)
        for n in names:
            (d / 'files' / n).parent.mkdir(parents=True, exist_ok=True)
            os.link(at / n, d / 'files' / n)
        write(d / 'order', ranked(''))
        subprocess.run([mksquashfs, str(d / 'files'), str(d / 'alone'), *options, '-sort', str(d / 'order')], check=True, stdout=subprocess.DEVNULL)
        with (d / 'alone').open('rb') as r:
            n = struct.unpack_from('<Q', r.read(96), 64)[0] - 96
        write(at / LIST, f"{part_sum(d / 'alone', 96, n)}  {n}\n")
    print(f'small_update.py: Chromium is {n} bytes of the AppImage')


def appimage_run(whole):
    """(bytes, sum) of Chromium's run, by the list inside it."""
    with tempfile.TemporaryDirectory() as d:
        subprocess.run([str(pathlib.Path(whole).resolve()), '--appimage-extract', f'usr/bin/chromium-*/{LIST}'], cwd=d, check=True, stdout=subprocess.DEVNULL)
        text = folder_list(pathlib.Path(d) / 'squashfs-root/usr/bin')
    return text, int(text[66:]), text[:64]


def make(system, whole, to, said):
    whole, to = pathlib.Path(whole), pathlib.Path(to)
    if system == 'windows':
        text = folder_list(whole)
        shutil.copytree(whole, to)
        for p, _ in kept_of(text):
            (to / p).unlink()
        for d in sorted((p for p in to.rglob('*') if p.is_dir()), reverse=True):
            if not any(d.iterdir()):
                d.rmdir()
        out = {'windows.zip': {'keeps': text_sum(text), 'whole': text_sum(tree_list(whole))}, 'windows-setup.exe': {'keeps': text_sum(text)}}
    elif system == 'linux':
        text, n, s = appimage_run(whole)
        at, _ = files_at(whole)
        if part_sum(whole, at, n) != s:
            raise Refused(f"{whole}: doesn't begin with Chromium's files as they were packed alone")
        with to.open('wb') as f:
            for a, b in ((0, at), (at + n, whole.stat().st_size - at - n)):
                for part in part_of(whole, a, b):
                    f.write(part)
        out = {'linux.AppImage': {'keeps': text_sum(text)}}
    else:
        text = app_list(whole)
        with tempfile.TemporaryDirectory(dir=to.parent) as d:
            app = pathlib.Path(d) / whole.name
            subprocess.run(['ditto', str(whole), str(app)], check=True)
            shutil.rmtree(app / framework_of(text))
            subprocess.run(['ditto', '-c', '-k', '--keepParent', str(app), str(to)], check=True)
        out = {WHOLE[system]: {'keeps': text_sum(text), 'whole': text_sum(tree_list(whole, modes=True))}}
    if said:
        write(said, json.dumps(out, indent=2) + '\n')
    print(f'small_update.py: {to.name}: {json.dumps(out)}')


def framework_of(text):
    first = kept_of(text)[0][0]
    return first[:first.index('.framework/') + len('.framework')]


@contextlib.contextmanager
def opened(system, f, d):
    """The folder a whole package is installed as."""
    if system == 'windows':
        with zipfile.ZipFile(f) as z:
            z.extractall(d)
        yield next(pathlib.Path(d).iterdir())
        return
    with tempfile.TemporaryDirectory() as at:  # the system's: macOS mounts nothing on a folder of another disk
        subprocess.run(['hdiutil', 'attach', '-nobrowse', '-readonly', '-noautoopen', '-mountpoint', at, str(f)], check=True, stdout=subprocess.DEVNULL)
        try:
            yield next(pathlib.Path(at).glob('*.app'))
        finally:
            subprocess.run(['hdiutil', 'detach', at, '-quiet'], check=False)


def check(system, small, whole, said, old):
    want = json.loads(pathlib.Path(said).read_text())[WHOLE[system]]
    with tempfile.TemporaryDirectory(dir=pathlib.Path(small).resolve().parent) as d:
        d = pathlib.Path(d)
        if system == 'linux':
            text, n, s = appimage_run(old)
            if text_sum(text) != want['keeps']:
                raise Refused(f'{old} has another Chromium: a whole download from there')
            head, was = files_at(small)[0], files_at(old)[0]
            h = hashlib.sha256()
            for f, a, b in ((small, 0, head), (old, was, n), (small, head, pathlib.Path(small).stat().st_size - head)):
                for part in part_of(f, a, b):
                    h.update(part)
            same = h.hexdigest() == sum_of(whole)
        else:
            modes = system != 'windows'
            with opened(system, whole, d / 'whole') as w:
                listed = tree_list(w, modes=modes)
            with opened(system, old, d / 'old') as o:
                text = app_list(o) if modes else folder_list(o)
                if text_sum(text) != want['keeps']:
                    raise Refused(f'{old} has another Chromium: a whole download from there')
                if modes:
                    subprocess.run(['ditto', '-x', '-k', str(small), str(d / 'joined')], check=True)
                    app = next((d / 'joined').iterdir())
                    subprocess.run(['ditto', str(o / framework_of(text)), str(app / framework_of(text))], check=True)
                    subprocess.run(['codesign', '--verify', '--deep', '--strict', str(app)], check=True)
                    got = tree_list(app, modes=True)
                else:
                    if any(sum_of(o / p) != s for p, s in kept_of(text)):
                        raise Refused(f"{old}: its files aren't its list's")
                    with zipfile.ZipFile(small) as z:
                        z.extractall(d / 'joined')
                    got = tree_list(next((d / 'joined').iterdir()), kept_of(text))
            same = got == listed and text_sum(got) == want['whole']
    if not same:
        raise Refused(f'{small}: joined with {old} it is not {whole}')
    a, b = pathlib.Path(small).stat().st_size, pathlib.Path(whole).stat().st_size
    print(f'small_update.py: {pathlib.Path(small).name}: {a} bytes for {b}, joined with {pathlib.Path(old).name} it is the whole one')


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    c = p.add_subparsers(dest='do', required=True)
    for name, args in (('list', ['known', 'folder', 'to']), ('run', ['known', 'appdir', 'folder', 'mksquashfs', 'order']), ('make', ['whole', 'to']), ('check', ['small', 'whole', 'said'])):
        q = c.add_parser(name)
        if name != 'run':
            q.add_argument('system', choices=list(WHOLE))
        for a in args:
            q.add_argument(a)
        if name == 'make':
            q.add_argument('said', nargs='?')
        if name == 'check':
            q.add_argument('old', nargs='?')
    a, options = p.parse_known_args()
    if options and a.do != 'run':
        p.error(f'not known: {options}')
    if a.do == 'list':
        write_list(a.known, a.folder, a.to)
    elif a.do == 'run':
        run(a.known, a.appdir, a.folder, a.mksquashfs, a.order, options)
    elif a.do == 'make':
        make(a.system, a.whole, a.to, a.said)
    else:
        check(a.system, a.small, a.whole, a.said, a.old or a.whole)


if __name__ == '__main__':
    try:
        main()
    except Refused as e:
        sys.exit(f'small_update.py: refused: {e}')
