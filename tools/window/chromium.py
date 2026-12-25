#!/usr/bin/env python3
"""Chromium's own files in a launcher's package: only the ones this kit names, byte for byte (docs/launcher-window.md, A
package's Chromium). chromium-files.txt beside this has the sum of each file that ships, as CEF's own build has it, for
each system: windows, linux, mac-arm64, mac-intel.

    chromium.py cef <system> <CEF_ROOT>
        before anything is built: each named file is there with its sum.
    chromium.py packed <system> <folder> <CEF_ROOT> <list> [--strip <strip>]
        the package's Chromium folder (on the Mac the framework, before it is signed): each file is a named one, or the
        window's own (WINDOW). Linux's libcef.so is stripped: the named one, stripped again here, must be the same. The
        sums of Chromium's own go into <list>: the only files a package's check for local paths lets through.
    chromium.py sign <system> <framework> <list> [--kept <folder>]
        Mac: the framework signed with RE_SIGN_IDENTITY (ad hoc without). With --kept, one signed copy for each Chromium
        and kind of Mac is made once and taken again ever after, as each signing gives other bytes and a small update
        only fits the same ones. <list> is written anew, with the signed files' sums. Without --kept it still works:
        the next update is then a whole package.
    chromium.py name <system> <CEF_ROOT>     prints chromium-files.txt's lines for a new CEF
"""
import argparse
import hashlib
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
NAMED = HERE / 'chromium-files.txt'
SIGNER = HERE.parent / 'macos' / 'sign_notarize.sh'
WINDOW = {'windows': {'launcher-window.dll'}, 'linux': {'launcher-window'}, 'mac-arm64': set(), 'mac-intel': set()}
LICENSES = ['LICENSE.txt', 'CREDITS.html']
PAKS = [f'Resources/{f}' for f in ('chrome_100_percent.pak', 'chrome_200_percent.pak', 'icudtl.dat', 'resources.pak', 'locales/en-US.pak')]
CEF = {'windows': [f'Release/{f}' for f in ('bootstrap.exe', 'libcef.dll', 'chrome_elf.dll', 'd3dcompiler_47.dll', 'v8_context_snapshot.bin')] + PAKS,
       'linux': ['Release/libcef.so', 'Release/v8_context_snapshot.bin'] + PAKS}
FRAMEWORK = 'Chromium Embedded Framework.framework'
LEFT_OUT = ('Libraries/libvk_swiftshader.dylib', 'Libraries/vk_swiftshader_icd.json', 'Libraries/libvulkan.dylib')  # mac/frameworks.sh


class Refused(Exception):
    pass


def sum_of(f):
    h = hashlib.sha256()
    with open(f, 'rb') as r:
        for part in iter(lambda: r.read(1 << 20), b''):
            h.update(part)
    return h.hexdigest()


def files_in(folder):
    """{path: file}; a link has no bytes of its own: refused, as none of CEF's folders has one."""
    out = {}
    for f in sorted(pathlib.Path(folder).rglob('*')):
        if f.is_symlink():
            raise Refused(f'{f}: a link')
        if f.is_file():
            out[f.relative_to(folder).as_posix()] = f
    return out


def shipped(system, root):
    """{path in the CEF build: file} of what a package has of it."""
    root = pathlib.Path(root)
    if system in CEF:
        return {n: root / n for n in CEF[system] + LICENSES}
    out = {n: root / n for n in LICENSES}
    for n, f in files_in(root / 'Release' / FRAMEWORK).items():
        if n in LEFT_OUT or ('.lproj/' in n and '/en.lproj/' not in f'/{n}'):
            continue
        out[f'Release/{FRAMEWORK}/{n}'] = f
    return out


def named(system):
    out = {}
    for l in NAMED.read_text(encoding='utf-8').splitlines():
        if l and not l.startswith('#'):
            s, name = l.split('  ', 1)
            if name.startswith(system + '/'):
                out[name[len(system) + 1:]] = s
    if not out:
        raise Refused(f'{NAMED.name} names nothing for {system}')
    return out


def check_cef(system, root):
    want, have = named(system), shipped(system, root)
    for n in sorted(set(want) | set(have)):
        if n not in have or not have[n].is_file():
            raise Refused(f"{n}: not in this CEF")
        if n not in want:
            raise Refused(f"{n}: {NAMED.name} doesn't name it")
        if sum_of(have[n]) != want[n]:
            raise Refused(f"{n}: not the file {NAMED.name} names")
    return want, have


def write_list(to, sums):
    pathlib.Path(to).write_text(''.join(f'{s}  {n}\n' for n, s in sorted(sums.items())), encoding='utf-8', newline='\n')


def packed(system, folder, root, to, strip=None):
    want, have = check_cef(system, root)
    if system in CEF:
        may = {n.split('/', 1)[1]: s for n, s in want.items() if '/' in n}
        if system == 'windows':
            may['launcher-window.exe'] = may.pop('bootstrap.exe')
        else:
            with tempfile.TemporaryDirectory() as d:
                again = pathlib.Path(d) / 'libcef.so'
                subprocess.run([strip or 'strip', '-o', str(again), str(have['Release/libcef.so'])], check=True)
                may['libcef.so'] = sum_of(again)
    else:
        may = {n[len(f'Release/{FRAMEWORK}/'):]: s for n, s in want.items() if n.startswith('Release/')}
    got = {n: f for n, f in files_in(folder).items() if n not in WINDOW[system] and not (system == 'linux' and n.startswith('libraries/'))}
    for n in sorted(set(may) | set(got)):
        if n not in got:
            raise Refused(f"{n}: not in the package")
        if n not in may:
            raise Refused(f"{n}: neither Chromium's nor the window's")
        if sum_of(got[n]) != may[n]:
            raise Refused(f"{n}: not Chromium's file")
    write_list(to, {**may, **{n: want[n] for n in LICENSES}})
    print(f"chromium.py: {len(got)} files, Chromium's own as {NAMED.name} names them")


def verified(copy, came_from):
    """Whether the kept copy is whole, and made from the files named today."""
    try:
        said = (copy / 'FROM').read_text(encoding='utf-8')
        sums = dict(reversed(l.split('  ', 1)) for l in (copy / 'SHA256SUMS').read_text(encoding='utf-8').splitlines())
        have = {n: sum_of(f) for n, f in files_in(copy / FRAMEWORK).items()}
    except (OSError, ValueError) as e:
        raise Refused(f"{copy}: can't be read: {e}")
    if said != came_from:
        raise Refused(f'{copy}: made from other files than {NAMED.name} names. Another Chromium has another folder: this one is wrong')
    if sums != have:
        raise Refused(f"{copy}: its files aren't what was signed. Put it back from a backup; a new one costs every player a whole download")
    subprocess.run(['codesign', '--verify', '--strict', str(copy / FRAMEWORK)], check=True)
    return have


def sign(system, framework, to, kept):
    framework = pathlib.Path(framework)
    if not system.startswith('mac-'):
        raise Refused(f"{system}: only the Mac's is signed")
    before = pathlib.Path(to).read_text(encoding='utf-8')  # packed()'s: what it was made from
    want = named(system)
    if any(sum_of(f) != want.get(f'Release/{FRAMEWORK}/{n}') for n, f in files_in(framework).items()):
        raise Refused(f"{framework}: not as {NAMED.name} names it: it is signed already, or changed")
    if not (os.environ.get('RE_SIGN_IDENTITY') or os.environ.get('MW3_SIGN_IDENTITY')):
        kept = None  # ad hoc: never kept
    elif not kept:
        print("chromium.py: signed anew: the next version's small update will not fit, and is a whole package", file=sys.stderr)
    copy = pathlib.Path(kept) / f'{version()}-{system}' if kept else None
    if copy and copy.exists():
        sums = verified(copy, before)
        shutil.rmtree(framework)
        subprocess.run(['ditto', str(copy / FRAMEWORK), str(framework)], check=True)
        print(f'chromium.py: the signed copy kept as {copy.name}')
    else:
        subprocess.run([str(SIGNER), 'framework', str(framework)], check=True)
        sums = {n: sum_of(f) for n, f in files_in(framework).items()}
        if copy:
            part = copy.with_name(copy.name + '.part')
            shutil.rmtree(part, ignore_errors=True)
            part.mkdir(parents=True)
            subprocess.run(['ditto', str(framework), str(part / FRAMEWORK)], check=True)
            (part / 'FROM').write_text(before, encoding='utf-8')
            write_list(part / 'SHA256SUMS', sums)
            verified(part, before)
            part.rename(copy)
            print(f'chromium.py: signed, and kept as {copy.name}')
    write_list(to, {**sums, **{n: want[n] for n in LICENSES}})


def version():
    for l in NAMED.read_text(encoding='utf-8').splitlines():
        if l.startswith('# chromium-'):
            return l[2:].split()[0]
    raise Refused(f'{NAMED.name}: no "# chromium-<version>" line')


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    c = p.add_subparsers(dest='do', required=True)
    for name, more in (('cef', ['root']), ('packed', ['folder', 'root', 'list']), ('sign', ['framework', 'list']), ('name', ['root'])):
        q = c.add_parser(name)
        q.add_argument('system', choices=list(WINDOW))
        for m in more:
            q.add_argument(m)
        if name == 'packed':
            q.add_argument('--strip')
        if name == 'sign':
            q.add_argument('--kept')
    a = p.parse_args()
    if a.do == 'cef':
        print(f'chromium.py: {len(check_cef(a.system, a.root)[0])} files of {version()}, as named')
    elif a.do == 'packed':
        packed(a.system, a.folder, a.root, a.list, a.strip)
    elif a.do == 'sign':
        sign(a.system, a.framework, a.list, a.kept)
    else:
        for n, f in sorted(shipped(a.system, a.root).items()):
            print(f'{sum_of(f)}  {a.system}/{n}')


if __name__ == '__main__':
    try:
        main()
    except Refused as e:
        sys.exit(f'chromium.py: refused: {e}')
