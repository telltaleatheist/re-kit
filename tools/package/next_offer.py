"""What catalog/launcher-next.json says of the next launcher's files, taken from the files themselves
(docs/make-a-launcher.md, 13): the oldest system each needs, its installed size, and its small package's sums (tools/window/small_update.py). In the family's repo.

    next_offer.py measured <windows|linux|mac-arm64|mac-intel> <its folder, unpacked> <to.json> [<small.json> <the finished files>]    by combined.sh and .cmd
    next_offer.py offer <catalog/launcher-next.json> <measured.json>...                            written, "offer" as it was, or false
"""
import json
import pathlib
import plistlib
import re
import subprocess
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import settings  # noqa: E402

# Chromium's own, from the Setup, which refuses an older one. Its programs don't say so themselves (their headers say 10.0).
SETUP = pathlib.Path(__file__).resolve().with_name('installer.iss')
FILES = {'windows': ('windows-setup.exe', 'windows.zip'), 'linux': ('linux.AppImage',), 'mac-arm64': ('mac-arm64.dmg',), 'mac-intel': ('mac-intel.dmg',)}


def newest(versions):
    return max(versions, key=lambda v: [int(p) for p in v.split('.')], default=None)


def windows(setup=SETUP):
    said = re.findall(r'^ *#define MinWindows "(\d+\.\d+\.\d+)"\r?$', pathlib.Path(setup).read_text(encoding='utf-8'), re.M)
    if len(said) != 1:
        sys.exit(f'next_offer.py: {setup}: {len(said)} MinWindows')
    return said[0]


def glibc(folder):
    """The newest glibc any program or library in it asks for."""
    found = {}
    for f in sorted(pathlib.Path(folder).rglob('*')):
        if f.is_symlink() or not f.is_file():
            continue
        with f.open('rb') as r:
            if r.read(4) != b'\x7fELF':
                continue
        said = subprocess.run(['objdump', '-T', str(f)], capture_output=True, text=True, check=True).stdout
        for v in re.findall(r'\(?GLIBC_(\d+(?:\.\d+)+)\)?', said):
            found.setdefault(v, f.relative_to(folder).as_posix())
    v = newest(found)
    if v is None:
        sys.exit(f'next_offer.py: {folder}: no program in it')
    print(f'next_offer.py: glibc {v}, for {found[v]}')
    return v


def macos(folder):
    """The app's own word, and never older than what one of its programs needs."""
    apps = list(pathlib.Path(folder).glob('*.app'))
    if len(apps) != 1:
        sys.exit(f'next_offer.py: {folder}: {len(apps)} apps')
    with (apps[0] / 'Contents/Info.plist').open('rb') as f:
        says = plistlib.load(f)['LSMinimumSystemVersion']
    needs = [says]
    for f in apps[0].rglob('*'):
        if f.is_file() and not f.is_symlink():
            with f.open('rb') as r:
                if r.read(4) not in (b'\xcf\xfa\xed\xfe', b'\xca\xfe\xba\xbe'):
                    continue
            # not otool, which takes the "(Renderer)" at a name's end for a file in an archive
            said = subprocess.run(['vtool', '-show-build', str(f)], capture_output=True, text=True, check=True).stdout
            needs += re.findall(r'\n +minos (\d+(?:\.\d+)*)', said)
    if newest(needs) != says:
        sys.exit(f'next_offer.py: {apps[0].name} says macOS {says}, and something in it needs {newest(needs)}')
    return says, apps[0]


def size(folder):
    return sum(f.stat().st_size for f in pathlib.Path(folder).rglob('*') if f.is_file() and not f.is_symlink())


def small_of(system, said, finished):
    """{"tag", "files": {whole file: {"keeps", "whole"}}}, its small file there beside it."""
    try:
        stem = settings.Settings().stem
    except settings.Refused as e:
        sys.exit(f'next_offer.py: {e}')
    files, tags = json.loads(pathlib.Path(said).read_text()), set()
    for n in FILES[system]:
        got = [f.name for f in pathlib.Path(finished).iterdir() if f.name.startswith(stem) and f.name.endswith(f'-{n}')]
        if n not in files or len(got) != 1 or not (pathlib.Path(finished) / got[0]).with_suffix('.update').is_file():
            sys.exit(f'next_offer.py: {finished}: no small package for {n}')
        tags.add(got[0][len(stem):-len(n) - 1])
    if len(tags) != 1:
        sys.exit(f'next_offer.py: {finished}: files of {sorted(tags)}')
    return {'tag': tags.pop(), 'files': files}


def measured(system, folder, to, small=None, finished=None):
    at = folder
    if system == 'windows':
        needs = {'windows': windows()}
    elif system == 'linux':
        needs = {'linux': glibc(folder)}
    else:
        v, at = macos(folder)
        needs = {'mac': v}
    # An AppImage stays as it is downloaded: the launcher goes by the file.
    said = {'needs': needs, 'unpacked': {} if system == 'linux' else {n: size(at) for n in FILES[system]}}
    if small:
        said['small'] = small_of(system, small, finished)
    pathlib.Path(to).write_text(json.dumps(said, indent=2) + '\n')
    print(f'next_offer.py: {system}: {json.dumps(said)}')


def offer(to, parts):
    to = pathlib.Path(to)
    was = json.loads(to.read_text()) if to.is_file() else {}
    needs, unpacked, small, tags = {}, {}, {}, set()
    for p in parts:
        said = json.loads(pathlib.Path(p).read_text())
        unpacked.update(said['unpacked'])
        if 'small' in said:
            small.update(said['small']['files'])
            tags.add(said['small']['tag'])
        for k, v in said['needs'].items():
            needs[k] = newest([v, needs.get(k, v)])
    if sorted(needs) != ['linux', 'mac', 'windows'] or len(unpacked) != 4:
        sys.exit(f'next_offer.py: measured files for windows, linux, mac-arm64 and mac-intel are needed; these give {sorted(needs)} and {sorted(unpacked)}')
    if len(tags) > 1 or len(small) not in (0, 5):
        sys.exit(f'next_offer.py: small packages of {sorted(tags)}, for {sorted(small)}: one release, and every file or none')
    now = {**{k: v for k, v in was.items() if k != 'small'}, 'offer': was.get('offer', False), 'needs': needs, 'unpacked': unpacked}
    if small:
        now['small'] = {'tag': tags.pop(), 'files': small}
    to.write_text(json.dumps(now, indent=2) + '\n')
    print(to.read_text(), end='')


if __name__ == '__main__':
    if len(sys.argv) in (5, 7) and sys.argv[1] == 'measured' and sys.argv[2] in FILES:
        measured(*sys.argv[2:])
    elif len(sys.argv) > 3 and sys.argv[1] == 'offer':
        offer(sys.argv[2], sys.argv[3:])
    else:
        sys.exit(__doc__)
