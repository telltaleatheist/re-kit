#!/usr/bin/env python3
"""The parts of a launcher's package that are made from the family's settings and its packaging folder (docs/make-a-launcher.md, 13).
Run in the family's repo; <build>: the build folder, <system>: windows, mac or linux.

    parts.py art <build> <to>                    assets/launcher as packaging.json's "art" names it, into <to>/assets/launcher; its pages/
                                                 from the build, when that makes them (rekit_add_launcher's PAGES_DIR)
    parts.py licenses <to>                       the licenses of what every launcher has built in, and packaging.json's
    parts.py notices <system> <build> <to>       THIRD-PARTY.txt
    parts.py readme <system> <to> [notarized]    packaging/README-<system>.txt; its lines after [notarized] or [unsigned] only in that build
    parts.py ico <to>                            packaging/icons as a Windows icon
    parts.py iconset <to>                        ... and as the folder that iconutil takes
    parts.py icon <to>                           ... and as the picture of a Linux menu
    parts.py desktop <build> <to>                the Linux menu's entry
    parts.py plist <build> <oldest macOS> <app>  the app's Info.plist and the name it is shown by
    parts.py nothing-else <system> <build> <package>  no file that packaging.json's "never_in_package" names, and no font but its own
"""
import fnmatch
import pathlib
import re
import shutil
import struct
import subprocess
import sys
from xml.sax.saxutils import escape

HERE = pathlib.Path(__file__).resolve().parent
KIT = HERE.parents[1]
sys.path.insert(0, str(HERE))
import settings  # noqa: E402
from settings import Refused  # noqa: E402

OWN = pathlib.Path('packaging')
SYSTEMS = {'windows': ('package', 'assets\\launcher'), 'mac': ('app', 'Resources/assets/launcher'), 'linux': ('AppImage', 'usr/bin/assets/launcher')}
LICENSES = {'rmlui/LICENSE.txt': 'rmlui/LICENSE.txt', 'rmlui/LICENSE-containers.txt': 'rmlui/Include/RmlUi/Core/Containers/LICENSE.txt',
            'miniz/LICENSE': 'miniz/LICENSE', 'monocypher/LICENCE.md': 'monocypher/LICENCE.md'}


def put(source, to):
    to.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(source, to)
    shutil.copymode(source, to)


def need(at):
    if not at.is_file():
        raise Refused(f'{at}: not there')
    return at


def art_files(s, build):
    """The launcher's own files that go in a package: {their path in assets/launcher: where each is}."""
    found = {}
    made = settings.pages(build)
    if made:
        if (s.art / 'pages').exists():
            raise Refused(f'{s.art / "pages"}: the build makes the pages, so none may be here too')
        found = {pathlib.Path('pages') / f.relative_to(made): f for f in sorted(made.rglob('*')) if f.is_file()}
    for name in s.p['art']:
        if made and name == 'pages/':
            continue
        if name.endswith('/'):
            here = [f for f in sorted((s.art / name).rglob('*')) if f.is_file()]
        else:
            here = [f for f in sorted(s.art.glob(name)) if f.is_file()]
        if not here:
            raise Refused(f'{s.repo / settings.FILE}: "art" names {name}, and {s.art} has nothing by that name')
        found.update({f.relative_to(s.art): f for f in here})
    return found


def art(build, to):
    for f, source in art_files(settings.Settings(), build).items():
        put(source, pathlib.Path(to) / 'assets/launcher' / f)


def licenses(to):
    s = settings.Settings()
    for name, source in LICENSES.items():
        put(KIT / 'third_party' / source, pathlib.Path(to) / name)
    for name, source in s.p['licenses'].items():
        put(need(s.repo / source), pathlib.Path(to) / name)


def for_system(text, system):
    """The lines of `text` after a [system,...] line only for those; [] ends it."""
    out, keep = [], True
    for line in text.splitlines(keepends=True):
        tag = re.fullmatch(r'\[([a-z,]*)\]', line.strip())
        if tag and set(tag[1].split(',')) <= {*SYSTEMS, ''}:
            keep = not tag[1] or system in tag[1].split(',')
        elif keep:
            out.append(line)
    return ''.join(out)


def notices(system, build, to):
    s, _ = settings.built(build)
    kit = for_system((HERE / 'third-party.txt').read_text(encoding='utf-8'), system)
    own = for_system(need(OWN / 'THIRD-PARTY.txt').read_text(encoding='utf-8'), system)
    if own.count('[games]\n') != 1:
        raise Refused(f'{OWN / "THIRD-PARTY.txt"}: one line [games] is needed: before it what the launcher carries, after it what is said of the games')
    carried, games = own.split('[games]\n')
    text, chromium = kit.replace('[carried]\n', carried).split('[games]\n')
    text += games
    program = s.f['program'] + ('.exe' if system == 'windows' else '')
    for k, v in (('package', SYSTEMS[system][0]), ('assets', SYSTEMS[system][1]), ('program', program), ('launcher', program if system == 'windows' else 'the launcher')):
        text = text.replace('{' + k + '}', v)
    if system == 'windows':
        text = re.sub(r'\blicenses/[\w.*/-]+\w', lambda m: m[0].replace('/', '\\'), text)
    lines = (text + chromium).split('\n')
    for i, line in enumerate(lines):
        if line == '=':
            lines[i] = ('=' if i == 1 else '-') * len(lines[i - 1])
    pathlib.Path(to).write_text('\n'.join(lines), encoding='utf-8', newline='\r\n' if system == 'windows' else '\n')


def readme(system, to, how='unsigned'):
    source = need(OWN / f'README-{system}.txt')
    if system != 'mac':
        return put(source, pathlib.Path(to))
    out, keep = [], True
    for line in source.read_text(encoding='utf-8').splitlines(keepends=True):
        tag = line.strip()
        if tag in ('[notarized]', '[unsigned]', '[end]'):
            keep = tag in (f'[{how}]', '[end]')
        elif keep:
            out.append(line)
    pathlib.Path(to).write_text(''.join(out), encoding='utf-8')


def png(size):
    """packaging/icons/<size>.png, or None."""
    f = OWN / 'icons' / f'{size}.png'
    if not f.is_file():
        return None
    data = f.read_bytes()
    if data[:8] != b'\x89PNG\r\n\x1a\n' or struct.unpack('>II', data[16:24]) != (size, size):
        raise Refused(f'{f}: not a PNG picture of {size} by {size}')
    return data


def biggest():
    if png(256) is None:
        raise Refused(f'{OWN / "icons/256.png"}: not there: the launcher\'s icon, 256 by 256')
    return max(n for n in (256, 512, 1024) if png(n))


def ico(to):
    biggest()
    images = [(n, png(n)) for n in (16, 32, 48, 256) if png(n)]
    head, at = struct.pack('<HHH', 0, 1, len(images)), 6 + 16 * len(images)
    for n, data in images:
        head += struct.pack('<BBBBHHII', n % 256, n % 256, 0, 0, 1, 32, len(data), at)
        at += len(data)
    to = pathlib.Path(to)
    to.parent.mkdir(parents=True, exist_ok=True)
    to.write_bytes(head + b''.join(d for _, d in images))


def iconset(to):
    """A size that isn't drawn is made from the next bigger one, never from a smaller one."""
    to, most = pathlib.Path(to), biggest()
    to.mkdir(parents=True)
    for n in (16, 32, 128, 256, 512):
        for size, name in ((n, f'icon_{n}x{n}.png'), (2 * n, f'icon_{n}x{n}@2x.png')):
            if png(size):
                (to / name).write_bytes(png(size))
            elif size < most:
                source = next(m for m in (32, 48, 64, 128, 256, 512, 1024) if m > size and png(m))
                subprocess.run(['sips', '-z', str(size), str(size), str(OWN / f'icons/{source}.png'), '--out', str(to / name)], check=True, stdout=subprocess.DEVNULL)


def icon(to):
    biggest()
    own = OWN / 'icons/linux.png'
    put(own if own.is_file() else OWN / 'icons/256.png', pathlib.Path(to))


def desktop(build, to):
    s, _ = settings.built(build)
    for k, v in (('menu_comment', s.p['menu_comment']), *(('menu_keywords', w) for w in s.p['menu_keywords'])):
        if '\\' in v or (k == 'menu_keywords' and ';' in v):
            raise Refused(f'{settings.FILE}: "{k}" ({v}): without \\ and, in a keyword, ;')
    lines = ['[Desktop Entry]', 'Type=Application', f'Name={s.f["window_title"]}', f'Comment={s.p["menu_comment"]}', f'Exec={s.f["program"]}', f'Icon={s.p["files_named"]}',
             'Categories=Game;ActionGame;', 'Terminal=false', f'StartupWMClass={s.f["program"]}']  # its window's id (page_launcher.cpp, app_id)
    if s.p['menu_keywords']:
        lines.insert(7, 'Keywords=' + ''.join(f'{w};' for w in s.p['menu_keywords']))
    pathlib.Path(to).write_text('\n'.join(lines) + '\n', encoding='utf-8')


PLIST = '''<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleName</key><string>{app}</string>
  <key>CFBundleDisplayName</key><string>{app}</string>
  <key>CFBundleDevelopmentRegion</key><string>en</string>
  <key>LSHasLocalizedDisplayName</key><true/>
  <key>CFBundleIdentifier</key><string>{id}</string>
  <key>CFBundleExecutable</key><string>{program}</string>
  <key>CFBundleIconFile</key><string>{files}</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>{version}</string>
  <key>CFBundleVersion</key><string>{version}</string>
  <key>CFBundleInfoDictionaryVersion</key><string>6.0</string>
  <key>LSMinimumSystemVersion</key><string>{oldest}</string>
  <key>LSApplicationCategoryType</key><string>public.app-category.games</string>
  <key>NSHighResolutionCapable</key><true/>
  <key>LSArchitecturePriority</key><array><string>arm64</string></array>
  <key>NSHumanReadableCopyright</key><string>{copyright}</string>
</dict>
</plist>
'''


def plist(build, oldest, app):
    """The folder's name and the plist's are one ("mac_app"); the name shown (Finder, the Dock, the menu bar) is
    "window_title", through en.lproj, which counts only while the first two agree."""
    s, version = settings.built(build)
    if not re.fullmatch(r'\d+(\.\d+)+', oldest):
        raise Refused(f'the oldest macOS it needs: {oldest!r}')
    at = pathlib.Path(app) / 'Contents'
    said = {'app': s.p['mac_app'], 'id': s.p['mac_bundle_id'], 'program': s.f['program'], 'files': s.p['files_named'], 'version': version, 'oldest': oldest, 'copyright': s.p['copyright']}
    (at / 'Info.plist').write_text(PLIST.format(**{k: escape(v) for k, v in said.items()}), encoding='utf-8')
    shown = s.f['window_title']
    (at / 'Resources/en.lproj').mkdir(parents=True, exist_ok=True)
    (at / 'Resources/en.lproj/InfoPlist.strings').write_text(f'CFBundleName = "{shown}";\nCFBundleDisplayName = "{shown}";\n', encoding='utf-8')


def nothing_else(system, build, package):
    s = settings.Settings()
    never = [n.lower() for n in s.p['never_in_package']]
    if system == 'windows':
        never += [f'{n}.exe' for n in never if '.' not in n]
    own = {f.name for f in art_files(s, build)}
    bad = [f for f in sorted(pathlib.Path(package).rglob('*')) if not f.is_dir() and
           (any(fnmatch.fnmatchcase(f.name.lower(), n) for n in never) or (f.suffix.lower() in ('.ttf', '.otf') and f.name not in own))]
    if bad:
        raise Refused('\n'.join(f'{f.relative_to(package)} should not be in the package' for f in bad))


DO = {'art': (art, 2), 'licenses': (licenses, 1), 'notices': (notices, 3), 'readme': (readme, 2, 3), 'ico': (ico, 1), 'iconset': (iconset, 1), 'icon': (icon, 1),
      'desktop': (desktop, 2), 'plist': (plist, 3), 'nothing-else': (nothing_else, 3)}

if __name__ == '__main__':
    what, *args = sys.argv[1:] or ['']
    if what not in DO or len(args) not in DO[what][1:] or (what in ('notices', 'readme', 'nothing-else') and args[0] not in SYSTEMS):
        sys.exit(__doc__)
    try:
        DO[what][0](*args)
    except Refused as e:
        sys.exit(f'parts.py: {e}')
