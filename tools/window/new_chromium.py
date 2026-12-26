#!/usr/bin/env python3
"""The Chromium of the launcher's window (docs/new-chromium.md).

    new_chromium.py get <folder> [<system>]   the one the kit has, for this computer's system, unpacked as <folder>: CEF_ROOT.
                                              <system> for another's: windows, linux, mac-arm64 or mac-intel
    new_chromium.py look                      what the kit has, and what CEF offers for all systems. Exit 3: something newer
                                              on the kit's line, or a line to move to
    new_chromium.py take <CEF version> <folder>
        CEF's four "minimal" builds into <folder> (keep it: the packages are built from them), each against the SHA-1 CEF
        publishes, unpacked in <folder>/<system>; then the kit's pins written: chromium-files.txt and CMakeLists.txt. It
        says which files came, went and changed, and which names app.cc uses are gone from it. The version as `look` prints it: 1.2.3+g0123abc+chromium-1.2.3.4
"""
import datetime
import hashlib
import json
import mmap
import pathlib
import platform as computer
import re
import sys
import tarfile
import urllib.parse
import urllib.request

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import chromium  # noqa: E402

CMAKE = chromium.HERE.parent.parent / 'launcher/src/window/CMakeLists.txt'
APP = CMAKE.parent / 'cef/app.cc'
SITE = 'https://cef-builds.spotifycdn.com/'
PLATFORMS = {'windows': 'windows64', 'linux': 'linux64', 'mac-arm64': 'macosarm64', 'mac-intel': 'macosx64'}
VERSION = re.compile(r'(\d+(?:\.\d+)+)\+g[0-9a-f]+\+chromium-(\d+(?:\.\d+){3})')
LIBRARY = {'windows': 'Release/libcef.dll', 'linux': 'Release/libcef.so',
           **dict.fromkeys(('mac-arm64', 'mac-intel'), f'Release/{chromium.FRAMEWORK}/Chromium Embedded Framework')}
MAC, LINUX = {'mac-arm64', 'mac-intel'}, {'linux'}
ONLY = {'use-mock-keychain': MAC, 'MacAppCodeSignClone': MAC, 'password-store': LINUX, 'ozone-platform': LINUX}  # names other systems never had
LEFT = {  # in CEF's builds and left out: other starters, drawing 3D by the processor, the old sandbox program. On the Mac all else ships
    'windows': {'bootstrapc.exe', 'dxcompiler.dll', 'dxil.dll', 'libcef.lib', 'vk_swiftshader.dll', 'vk_swiftshader_icd.json', 'vulkan-1.dll', 'libEGL.dll', 'libGLESv2.dll'},
    'linux': {'chrome-sandbox', 'libvk_swiftshader.so', 'libvulkan.so.1', 'vk_swiftshader_icd.json', 'libEGL.so', 'libGLESv2.so'}}
KEPT = 4  # every fourth milestone is an extended stable one, with fixes for about eight weeks


def get(url, to=None):
    with urllib.request.urlopen(urllib.request.Request(url, headers={'User-Agent': 'new_chromium.py'}), timeout=120) as r:
        if to is None:
            return r.read()
        with open(to, 'wb') as f:
            for part in iter(lambda: r.read(1 << 20), b''):
                f.write(part)


def numbers(version):
    """CEF's number and Chromium's, to compare by: CEF also builds the same Chromium twice."""
    m = VERSION.fullmatch(version)
    return tuple(tuple(int(n) for n in m[i].split('.')) for i in (2, 1))


def line_of(version):
    return numbers(version)[0][0]


def offered(index):
    """{version: (day, {system: file})} of the stable builds that every system has."""
    out = {}
    for system, platform in PLATFORMS.items():
        for v in index[platform]['versions']:
            f = next((f for f in v['files'] if f['type'] == 'minimal'), None)
            if f and v['channel'] == 'stable' and VERSION.fullmatch(v['cef_version']):
                out.setdefault(v['cef_version'], {})[system] = f
    return {v: (max(f['last_modified'][:10] for f in have.values()), have) for v, have in out.items() if len(have) == len(PLATFORMS)}


def pinned():
    m = re.search(r'set\(CEF_WANTED "([^"]+)"\)', CMAKE.read_text(encoding='utf-8'))
    if not m or not VERSION.fullmatch(m[1]):
        raise chromium.Refused(f'{CMAKE.name}: no CEF_WANTED')
    return m[1]


def look(index, today=None):
    have, builds, code = pinned(), offered(index), 0
    today = today or datetime.date.today()
    days = lambda v: f'{builds[v][0]}, {(today - datetime.date.fromisoformat(builds[v][0])).days} days ago'
    print(f'the kit has {have}' + (f' ({days(have)})' if have in builds else ''))
    newer = sorted((v for v in builds if line_of(v) == line_of(have) and numbers(v) > numbers(have)), key=numbers)
    if newer:
        code = 3
        print(f'NEWER on its line: {newer[-1]} ({days(newer[-1])}), {len(newer)} build{"s" if len(newer) > 1 else ""} on')
    else:
        print('nothing newer on its line')
    for line in sorted({line_of(v) for v in builds if line_of(v) > line_of(have)}):
        best = max((v for v in builds if line_of(v) == line), key=numbers)
        if line % KEPT == 0:
            code = 3
        print(f'{"MOVE to line" if line % KEPT == 0 else "a short line, not for us:"} {line}: {best} ({days(best)})')
    return code


def unpack(package, to):
    """The build's one folder, as `to`."""
    part = to.with_name(to.name + '.part')
    if part.exists():
        raise chromium.Refused(f'{part}: left by a run that broke off; remove it')
    part.mkdir(parents=True)
    with tarfile.open(package) as t:
        t.extractall(part, filter='tar')
    folders = list(part.iterdir())
    if len(folders) != 1:
        raise chromium.Refused(f'{package.name}: not one folder in it')
    folders[0].rename(to)
    part.rmdir()


def written(text, version, sums, builds):
    """chromium-files.txt for this version: its head as it was, but for the numbers."""
    head = [l for l in text.splitlines() if l.startswith('#')]
    head[0] = f'# chromium-{VERSION.fullmatch(version)[1]} (launcher/src/window/CMakeLists.txt, CEF_WANTED: {version})'
    for system, platform in PLATFORMS.items():
        mark = re.compile(rf'\b({platform}\s+)[0-9a-f]{{40}}')
        if sum(len(mark.findall(l)) for l in head) != 1:
            raise chromium.Refused(f'{chromium.NAMED.name}: its head has no one SHA-1 for {platform}')
        head = [mark.sub(lambda m: m[1] + builds[system]['sha1'], l) for l in head]
    return '\n'.join(head + [f'{s}  {system}/{n}' for system in PLATFORMS for n, s in sorted(sums[system].items())]) + '\n'


def sha1_of(f):
    h = hashlib.sha1()
    with f.open('rb') as r:
        for part in iter(lambda: r.read(1 << 20), b''):
            h.update(part)
    return h.hexdigest()


def names_used():
    """The switches, features and settings app.cc gives Chromium: a name it no longer knows is passed over in silence."""
    code = re.sub(r'(?m)(?<!:)//.*$', '', APP.read_text(encoding='utf-8'))
    begin, end = code.find('kOff[]'), code.find('void App::OnContextCreated')
    if not 0 <= begin < end:
        raise chromium.Refused(f'{APP.name}: its switches are not where they were')
    words = (w for text in re.findall(r'"([^"\\\n]*)"', code[begin:end]) for w in text.split(','))
    return list(dict.fromkeys(w for w in words if re.fullmatch(r'[A-Za-z][\w.-]{3,}', w)))


def names_gone(folder):
    """[(name, system)] of those that the system's Chromium has nowhere in it."""
    out = []
    for system, library in LIBRARY.items():
        with open(folder / system / library, 'rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as m:
            out += [(n, system) for n in names_used() if system in ONLY.get(n, LIBRARY) and m.find(n.encode()) < 0 and m.find(n.encode('utf-16-le')) < 0]
    return out


def not_shipped(folder, system):
    """The files of a build that neither ship nor are known to be left out."""
    root, ship = folder / system, set(chromium.CEF.get(system, ()))
    found = [f.relative_to(root).as_posix() for d in ('Release', 'Resources') if system in LEFT for f in sorted((root / d).rglob('*')) if f.is_file()]
    return [n for n in found if n not in ship and '/locales/' not in n and n.rsplit('/', 1)[-1] not in LEFT[system]]


def take(index, version, folder, fetch=get):
    offers = offered(index)
    if version not in offers:
        raise chromium.Refused(f'{version}: CEF has no stable "minimal" build of it for all of {", ".join(PLATFORMS)}')
    if numbers(version) < numbers(pinned()):
        raise chromium.Refused(f'{version}: older than {pinned()}, which the kit has')
    builds, folder, sums = offers[version][1], pathlib.Path(folder), {}
    folder.mkdir(parents=True, exist_ok=True)
    for system, b in builds.items():
        package, root = folder / b['name'], folder / system
        if not package.is_file():
            part = package.with_name(package.name + '.part')
            print(f'{b["name"]}: {b["size"] / 1e6:.0f} MB', flush=True)
            fetch(SITE + urllib.parse.quote(b['name']), part)
            part.rename(package)
        if sha1_of(package) != b['sha1']:
            raise chromium.Refused(f'{package}: not the file CEF publishes. Remove it and try again')
        if not root.exists():
            unpack(package, root)
        if f'#define CEF_VERSION "{version}"' not in (root / 'include/cef_version.h').read_text(encoding='utf-8'):
            raise chromium.Refused(f'{root}: another CEF is unpacked there')
        have = chromium.shipped(system, root)
        lack = [n for n, f in have.items() if not f.is_file()]
        if lack:
            raise chromium.Refused(f'{system}: this CEF has no {", ".join(lack)}. chromium.py (CEF) and CMakeLists.txt (FILES) say which files ship')
        sums[system] = {n: chromium.sum_of(f) for n, f in have.items()}
    for system in PLATFORMS:
        was, now = chromium.named(system), sums[system]
        print(f'{system}: {sum(now[n] != s for n, s in was.items() if n in now)} of {len(was)} files changed'
              + ''.join(f'\n  NEW: {n}' for n in sorted(set(now) - set(was))) + ''.join(f'\n  GONE: {n}' for n in sorted(set(was) - set(now)))
              + ''.join(f'\n  NOT SHIPPED, and new to us: {n}' for n in not_shipped(folder, system)))
    for name, system in names_gone(folder):
        print(f'NAME GONE on {system}: {name} (app.cc): find what Chromium calls it now')
    files = written(chromium.NAMED.read_text(encoding='utf-8'), version, sums, builds)
    cmake, n = re.subn(r'(set\(CEF_WANTED ")[^"]+', lambda m: m[1] + version, CMAKE.read_text(encoding='utf-8'))
    cmake, k = re.subn(r'(set\(REKIT_WINDOW_CHROMIUM ")[^"]+', lambda m: f'{m[1]}chromium-{VERSION.fullmatch(version)[1]}', cmake)
    if (n, k) != (1, 1):
        raise chromium.Refused(f'{CMAKE}: CEF_WANTED and REKIT_WINDOW_CHROMIUM are not there once each')
    chromium.NAMED.write_text(files, encoding='utf-8', newline='\n')
    CMAKE.write_text(cmake, encoding='utf-8', newline='\n')
    print(f'{chromium.NAMED.name} and {CMAKE.name} name {version} now. CEF_ROOT: {folder}/<system>. Next: docs/new-chromium.md, step 2')
    return 0


def here():
    """This computer's system, as PLATFORMS has it."""
    if sys.platform == 'darwin':
        return 'mac-arm64' if computer.machine() == 'arm64' else 'mac-intel'
    return 'windows' if sys.platform == 'win32' else 'linux'


def get_ours(index, folder, system, fetch=get):
    """For who builds a launcher: the sum is the kit's own, so it is the file the kit was tried with."""
    folder, version, platform = pathlib.Path(folder), pinned(), PLATFORMS[system]
    if folder.exists():
        about = folder / 'include/cef_version.h'
        if not about.is_file() or f'#define CEF_VERSION "{version}"' not in about.read_text(encoding='utf-8'):
            raise chromium.Refused(f'{folder} is there and holds something else than {version}: remove it, or name another folder')
        print(f'{folder} has {version} already')
        return 0
    wanted = re.search(rf'\b{platform}\s+([0-9a-f]{{40}})', chromium.NAMED.read_text(encoding='utf-8'))[1]
    b = next((f for v in index()[platform]['versions'] if v['cef_version'] == version for f in v['files'] if f['type'] == 'minimal'), None)
    if not b:
        raise chromium.Refused(f'CEF no longer offers {version} for {platform}: take a newer kit')
    package = folder.with_name(folder.name + '.download')
    folder.absolute().parent.mkdir(parents=True, exist_ok=True)
    print(f'{b["name"]}: {b["size"] / 1e6:.0f} MB', flush=True)
    try:
        fetch(SITE + urllib.parse.quote(b['name']), package)
        if sha1_of(package) != wanted:
            raise chromium.Refused(f'{b["name"]}: not the file the kit was tried with')
        unpack(package, folder)
    finally:
        package.unlink(missing_ok=True)
    print(f'{version} is in {folder}')
    return 0


def main(argv):
    index = lambda: json.loads(get(SITE + 'index.json'))
    if len(argv) in (2, 3) and argv[0] == 'get' and (len(argv) == 2 or argv[2] in PLATFORMS):
        return get_ours(index, argv[1], argv[2] if len(argv) == 3 else here())
    if argv == ['look']:
        return look(index())
    if len(argv) == 3 and argv[0] == 'take':
        return take(index(), argv[1], argv[2])
    print(__doc__)
    return 1


if __name__ == '__main__':
    try:
        sys.exit(main(sys.argv[1:]))
    except chromium.Refused as e:
        sys.exit(f'new_chromium.py: refused: {e}')
