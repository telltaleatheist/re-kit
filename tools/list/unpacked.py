"""How many bytes a published package takes once a launcher has put it in place: the list's "unpacked", which a
launcher asks free space by. A game's Windows zip, Mac .dmg (its app, or the one folder with it) and AppImage (which the launcher
unpacks). catalog_latest.py asks it for each file a launcher takes, and only when the list doesn't know the file yet.

A package is read from <PREFIX>RELEASE_FILES (folders, separated by the system's ':' or ';', looked through with those under
them) when one there has its very size and sha256, so publishing counts as no download; else from its release. The .dmg and
the AppImage need 7-Zip's 7zz (or 7z).

    python3 -I extern/re-kit/tools/list/unpacked.py <package>...    says it for each
"""
import hashlib
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile


class Unreadable(Exception):
    pass


def sha256(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        while block := f.read(1 << 20):
            h.update(block)
    return h.hexdigest()


def listed(path):
    """[(name, bytes)] of the files in a .dmg or an AppImage."""
    tool = shutil.which('7zz') or shutil.which('7z')
    if tool is None:
        raise Unreadable(f'{path.name}: 7zz (7-Zip) is needed to look into it')
    r = subprocess.run([tool, 'l', '-slt', '-p', str(path)], capture_output=True, text=True, errors='replace')
    if r.returncode != 0 or '\n----------\n' not in r.stdout:
        raise Unreadable(f'{path.name}: 7zz can\'t read it: {(r.stderr or r.stdout).strip()[-200:]}')
    out = []
    for entry in r.stdout.split('\n----------\n', 1)[1].split('\n\n'):
        said = dict(re.findall(r'^([A-Za-z ]+) = (.*)$', entry, re.M))
        if said.get('Path') and said.get('Folder', '-') != '+' and said.get('Size', '').isdigit():
            out.append((said['Path'].replace('\\', '/'), int(said['Size'])))
    return out


def off_the_image(files):
    """What the launcher copies from a .dmg (the kit's dmg_takes): the apps in it, or all of the one folder with an app."""
    apps = [(n, s) for n, s in files if re.match(r'[^/]+\.app/', n)]
    if apps:
        return apps
    folders = {n.split('/')[0] for n, _ in files if re.match(r'[^/]+/[^/]+\.app/', n)}
    if len(folders) != 1:
        raise Unreadable(f'{len(folders)} folders with an app in the image')
    return [(n, s) for n, s in files if n.split('/')[0] in folders]


def unpacked(path, name=None):
    """The bytes of `path`, a package named `name`; None for a file no launcher unpacks (a Setup)."""
    path, kind = pathlib.Path(path), (name or str(path)).lower()
    if kind.endswith('.zip'):
        try:
            with zipfile.ZipFile(path) as z:
                total = sum(i.file_size for i in z.infolist() if not i.is_dir())
        except zipfile.BadZipFile as e:
            raise Unreadable(f'{path.name}: {e}')
    elif kind.endswith('.dmg'):
        total = sum(s for _, s in off_the_image(listed(path)))
    elif kind.endswith('.appimage'):
        total = sum(s for _, s in listed(path))
    else:
        return None
    if total <= 0:
        raise Unreadable(f'{path.name}: nothing in it')
    return total


def at_hand(size, digest, folders):
    """The file with this size and sum under `folders`, or None."""
    for root in filter(None, folders.split(os.pathsep)):
        for folder, _, names in os.walk(root):
            for n in names:
                p = pathlib.Path(folder) / n
                if p.is_file() and p.stat().st_size == size and sha256(p) == digest:
                    return p
    return None


def measure(file, get, folders=''):
    """The bytes of a "latest" file {"name", "size", "sha256"}; `get()` gives the published file's own when none is at hand."""
    here = at_hand(file['size'], file['sha256'], folders)
    if here is not None:
        return unpacked(here, file['name'])
    with tempfile.TemporaryDirectory() as d:
        p = pathlib.Path(d) / file['name']
        p.write_bytes(get())
        if sha256(p) != file['sha256']:
            raise Unreadable(f'{file["name"]}: what was fetched has another sha256 than its release says')
        return unpacked(p)


if __name__ == '__main__':
    if not sys.argv[1:]:
        sys.exit(__doc__)
    for a in sys.argv[1:]:
        try:
            print(f'{unpacked(a)}  {a}')
        except (Unreadable, OSError) as e:
            sys.exit(f'unpacked: {e}')
