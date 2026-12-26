"""portable.txt (rekit/portable.h) in a launcher's Windows packages: the usual zip, the one an update fetches, stays unmarked; the
portable one is made from the same folder with it; the Setup and the small packages, made from the folder after, never have it, and
the Setup installs no copy's own data. Read from the scripts as written.

    python3 -I tools/package/test_zip_portable.py
"""
import fnmatch
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
PACKAGE, INSTALLER, MARK = HERE / 'package.cmd', HERE / 'installer.iss', HERE / 'portable.txt'
MARK_SOURCE = r'%PACK%\portable.txt'
OUT = '%OUT%'


def commands(path):
    """A .cmd file's lines that run, without rem lines and blank ones."""
    out = []
    for line in path.read_text(encoding='utf-8').splitlines():
        s = line.strip()
        if s and not re.match(r'(?i)rem(\s|$)', s) and not s.startswith('::'):
            out.append(s)
    return out


def inno_excluded(rel, patterns):
    """Inno Setup's Excludes on a path relative to the source folder: a pattern starting with a backslash matches the
    path's start, any other its end (whole parts, wildcards allowed); a matched folder takes all below it."""
    parts = rel.split('\\')
    for p in patterns:
        p = p.strip()
        if not p:
            continue
        anchored = p.startswith('\\')
        want = p.lstrip('\\').split('\\')
        spans = [0] if anchored else range(len(parts) - len(want) + 1)
        for at in spans:
            got = parts[at:at + len(want)]
            if len(got) == len(want) and all(fnmatch.fnmatch(g.lower(), w.lower()) for g, w in zip(got, want)):
                if anchored or at + len(want) == len(parts):
                    return True
    return False


def setup_files(iss, dist):
    """The package folder's files (relative, backslashed) the Setup installs from Source "{#Dist}\\*" lines."""
    took = set()
    for line in iss.read_text(encoding='utf-8').splitlines():
        m = re.match(r'\s*Source:\s*"\{#Dist\}\\\*"(.*)', line)
        if not m:
            continue
        ex = re.search(r'Excludes:\s*"([^"]*)"', m.group(1))
        patterns = ex.group(1).split(',') if ex else []
        took |= {f for f in dist if not inno_excluded(f, patterns)}
    return took


def walk_package(cmd):
    """package.cmd in order: each zip made and whether the mark was in the folder then, and whether it was at ISCC."""
    marked, zips, at_setup = False, [], None
    copy_mark = re.compile(r'(?i)copy /y "' + re.escape(MARK_SOURCE) + r'" "%DIST%\\portable\.txt" >nul \|\| exit /b 1')
    del_mark = re.compile(r'(?i)del "%DIST%\\portable\.txt" \|\| exit /b 1')
    make_zip = re.compile(r'(?i)tar -a -c -f "' + re.escape(OUT) + r'\\([^"]+)"')
    for c in cmd:
        if copy_mark.fullmatch(c):
            marked = True
        elif del_mark.fullmatch(c):
            marked = False
        elif (m := make_zip.match(c)):
            zips.append((m.group(1), marked))
        elif '"%ISCC%"' in c and at_setup is None:
            at_setup = marked
    return zips, at_setup


def main():
    bad = []
    text = MARK.read_bytes() if MARK.exists() else b''
    if not text:
        bad.append(f'{MARK.name} is missing or empty')
    elif not text.isascii() or text.rstrip(b'\n').count(b'\n') or b'Delete this file' not in text:
        bad.append('portable.txt should be one ASCII line saying how to turn it off')

    zips, at_setup = walk_package(commands(PACKAGE))
    usual = [m for z, m in zips if z == '%NAME%.zip']
    portable = [m for z, m in zips if z == '%NAME%-portable.zip']
    if usual != [False]:
        bad.append(f'package.cmd: the usual zip is made {len(usual)} times, marked {usual} (want once, unmarked)')
    if portable != [True]:
        bad.append(f'package.cmd: the portable zip is made {len(portable)} times, marked {portable} (want once, marked)')
    if [z for z, m in zips if m] != ['%NAME%-portable.zip'] or len(zips) != 3:
        bad.append(f'package.cmd: zips made: {zips} (want the usual, the portable and the small one)')
    if at_setup is not False:
        bad.append('package.cmd: portable.txt is in the folder when the Setup is made' if at_setup else
                   'package.cmd: no Setup step found')
    dist = ['meadow-launcher.exe', 'portable.txt', 'README.txt', 'rebuild-files.sha256', 'user-data\\catalog.json',
            'assets\\launcher\\font.ttf', 'mods\\a mod\\portable.txt']
    took = setup_files(INSTALLER, dist)
    if re.search(r'(?m)^Source: "\{#Dist\}\\\{#Program\}\.exe"', INSTALLER.read_text(encoding='utf-8')) and '{#Program}.exe' not in took:
        took.add('meadow-launcher.exe')  # its own line, the last
    if not took:
        bad.append('installer.iss: no Source "{#Dist}\\*" line found')
    if 'portable.txt' in took:
        bad.append('installer.iss: the Setup installs portable.txt')
    if 'user-data\\catalog.json' in took:
        bad.append('installer.iss: the Setup installs a user-data folder')
    for keep in ('meadow-launcher.exe', 'README.txt', 'assets\\launcher\\font.ttf', 'mods\\a mod\\portable.txt'):
        if keep not in took:
            bad.append(f'installer.iss: the Setup leaves out {keep}')

    for b in bad:
        print('FAIL', b)
    print(f'zip portable: {"ok" if not bad else str(len(bad)) + " failed"}')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
