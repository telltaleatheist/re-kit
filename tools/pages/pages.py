#!/usr/bin/env python3
"""Packages of a launcher's pages (docs/plan-launcher-pages.md, 3): packed, checked in the released launchers, signed,
published, taken back. Run in the launcher's own repo, whose catalog/pages.json says whose pages they are and keeps what
is out:

    {"pages": "example", "repo": "owner/repo", "tag": "launcher-pages",
     "addresses": ["https://example.com/launcher/pages/{file}", ...],          asked in this order
     "programs": {"windows": "launcher.exe", "mac-arm64": "Example.app/Contents/MacOS/launcher", "linux": "*.AppImage"},
     "downloads": {"windows": "Example-Launcher-{tag}-windows.zip", ...},      a release's files, tag v<version>
     "launchers": [], "packages": []}

    pages.py pack <folder> [--out <folder>]     the package: <name>-pages-<number>.zip. The same files give the same bytes
    pages.py check <zip> --launchers <folder>   tried in the oldest and the newest launcher that would show it, on this
                                                system; <folder>/<version>/<system> has them, a missing one is fetched
    pages.py sign <zip>                         with the repo's tools/package/sign.py and its key
    pages.py publish <zip> [--not-for-newest] [--dry-run]
                                                put out, fetched back from every address, then written into catalog/games.json
    pages.py released <version> <page.json>     a launcher is out, with these pages in it
    pages.py take-back <number> [--packages <folder>] [--from <folder>] [--out <folder>]
                                                the pages before it as a new package, for check, sign and publish

--repo <folder>: the launcher's repo, when it isn't this folder. <zip>.json beside a package keeps its checks: copy both
from system to system. PAGES_SITE_DEST: where the site's files go (a folder, or rsync's destination). PAGES_MIRROR_SYNC: the
command that starts the mirror's sync. No address of ours is kept here. Exit 0: done; 1: refused, and nothing has changed
but what is said.
"""
import argparse
import datetime
import fnmatch
import hashlib
import importlib.util
import io
import json
import os
import pathlib
import platform
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
import time
import urllib.request
import zipfile

# launcher/src/pages/package.h, and the list's kMaxLauncherPages and kMaxPagesAddresses (include/rekit/catalog.h).
MOST_ZIP, MOST_UNPACKED, MOST_FILES, LONGEST_NAME, MOST_ENTRIES, MOST_ADDRESSES = 10 << 20, 20 << 20, 300, 120, 4, 4
TYPES = ('.html', '.js', '.css', '.json', '.png', '.jpg', '.webp', '.svg', '.ttf', '.otf', '.woff2', '.ogg', '.wav', '.txt')
SYSTEMS = {'windows': ('windows',), 'mac': ('mac-arm64', 'mac-intel'), 'linux': ('linux',)}  # a check on each is needed
WAIT_FOR_MIRROR = 600  # seconds


class Refused(Exception):
    pass


def version(v):
    """(3, 0) for "3.0.0" and "3.0", so that they are the same."""
    if not re.fullmatch(r'\d+(\.\d+)*', v or '') or len(v) > 24:
        raise Refused(f'{v!r} is not a version ("3.0.0")')
    parts = [int(p) for p in v.split('.')]
    while parts and parts[-1] == 0:
        parts.pop()
    return tuple(parts)


def rank(about):
    """What decides between two packages: the oldest launcher they name, then the number."""
    return version(about['launcher']), about['number']


# ---- a package ----
def read_about(text, where, name=None):
    try:
        a = json.loads(text)
    except ValueError as e:
        raise Refused(f"{where}: page.json can't be read: {e}")
    if not isinstance(a, dict):
        raise Refused(f"{where}: page.json isn't an object")
    for key in ('interface', 'number'):
        if type(a.get(key)) is not int or not 1 <= a[key] <= 999999999:
            raise Refused(f'{where}: page.json: "{key}" is not a whole number from 1 on')
    version(a.get('launcher'))
    if not a.get('pages') or (name and a['pages'] != name):
        raise Refused(f'{where}: page.json: "pages" is {a.get("pages")!r}, not {name!r}')
    return a


def problems(files):
    """What may not be in a package ({name: bytes}), and what its pages would be refused in the window."""
    bad = []
    if len(files) > MOST_FILES:
        bad.append(f'{len(files)} files, {MOST_FILES} at most')
    if sum(map(len, files.values())) > MOST_UNPACKED:
        bad.append(f'more than {MOST_UNPACKED >> 20} MB')
    if len({n.lower() for n in files}) != len(files):
        bad.append('two names that differ only in capitals')
    for n in files:
        if len(n) > LONGEST_NAME or not re.fullmatch(r'(?:[A-Za-z0-9_-][A-Za-z0-9._-]*/)*[A-Za-z0-9_-][A-Za-z0-9._-]*', n):
            bad.append(f"{n}: a name that may not be in it (letters, digits, - _ . and /)")
        elif not n.endswith(TYPES):
            bad.append(f'{n}: a type that may not be in it')
    web = r'(?:(?:https?|wss?|ftp):)?//'
    for n, data in files.items():
        if not n.endswith(('.html', '.js', '.css', '.svg')):
            continue
        try:
            t = data.decode('utf-8')
        except UnicodeDecodeError:
            bad.append(f"{n}: it isn't UTF-8")
            continue

        def found(what, pattern, text=t):
            for m in re.finditer(pattern, text, re.I | re.S):
                bad.append(f'{n}:{text.count(chr(10), 0, m.start()) + 1}: {what}: {" ".join(m.group(0).split())[:60]}')
        if n.endswith(('.html', '.svg')):
            plain = re.sub(r'<!--.*?-->', lambda m: '\n' * m.group(0).count('\n'), t, flags=re.S)
            found('a script written in the page itself never runs', r'<script\b(?![^>]*\ssrc\s*=)[^>]*>', plain)
            found('a script written in the page itself never runs', r'<[a-z][^<>]*?\son[a-z]+\s*=\s*["\'][^"\']*["\']', plain)
            found('nothing is loaded from the web', r'\s(?:src|srcset|href|data|poster|action)\s*=\s*["\']?\s*' + web + r'[^\s"\'>]*', plain)
        if n.endswith(('.html', '.css', '.svg')):
            found('nothing is loaded from the web', r'(?:url\(\s*["\']?|@import\s+["\'])\s*' + web + r'[^\s"\')]*')
        if n.endswith('.js'):
            found('nothing is loaded from the web', r'["\'`](?:https?|wss?)://(?!www\.w3\.org/)[^\s"\'`]*')
    return bad


def make_zip(files):
    """Stored, sorted, one date: the same files are the same bytes, whatever made them. Pictures and fonts are most of it."""
    out = io.BytesIO()
    with zipfile.ZipFile(out, 'w', zipfile.ZIP_STORED) as z:
        for n in sorted(files):
            i = zipfile.ZipInfo(n, (1980, 1, 1, 0, 0, 0))
            i.create_system, i.external_attr = 3, 0o644 << 16
            z.writestr(i, files[n])
    return out.getvalue()


def read_zip(path):
    data = pathlib.Path(path).read_bytes()
    if len(data) > MOST_ZIP:
        raise Refused(f'{path}: more than {MOST_ZIP >> 20} MB')
    try:
        with zipfile.ZipFile(io.BytesIO(data)) as z:
            if sum(i.file_size for i in z.infolist()) > MOST_UNPACKED:
                raise Refused(f'{path}: more than {MOST_UNPACKED >> 20} MB unpacked')
            files = {i.filename: z.read(i) for i in z.infolist()}
    except zipfile.BadZipFile as e:
        raise Refused(f'{path}: {e}')
    return data, files


def read_package(path, name):
    data, files = read_zip(path)
    if 'page.json' not in files:
        raise Refused(f'{path}: it has no page.json')
    about = read_about(files['page.json'], path, name)
    if pathlib.Path(path).name != file_name(about):
        raise Refused(f'{path}: its name is not {file_name(about)}')
    bad = problems(files)
    if bad:
        raise Refused(f'{path}: ' + '\n  '.join(['not a good package:'] + bad))
    return data, files, about


def file_name(about):
    return f'{about["pages"]}-pages-{about["number"]}.zip'


def write_package(files, about, out):
    start, questions = about.get('start', 'index.html'), about.get('questions')
    bad = problems(files)
    if start not in files or not start.endswith('.html'):
        bad.append(f'page.json names {start}, which isn\'t there or isn\'t a .html')
    if questions and (questions not in files or not questions.endswith('.css')):
        bad.append(f'page.json names {questions}, which isn\'t there or isn\'t a .css')
    data = make_zip(files)
    if len(data) > MOST_ZIP:
        bad.append(f'the package has more than {MOST_ZIP >> 20} MB')
    if bad:
        raise Refused('\n  '.join(['not a good package:'] + bad))
    out = pathlib.Path(out)
    out.mkdir(parents=True, exist_ok=True)
    at = out / file_name(about)
    if at.exists() and at.read_bytes() != data:
        raise Refused(f'{at}: there already, with other pages in it')
    at.write_bytes(data)
    print(f'{at}: pages {about["number"]}, for launcher {about["launcher"]}, {len(files)} files, {len(data)} bytes, sha256 {hashlib.sha256(data).hexdigest()}')
    return at


# ---- what is out ----
class Store:
    """catalog/pages.json."""

    def __init__(self, repo):
        self.repo = pathlib.Path(repo)
        self.path = self.repo / 'catalog' / 'pages.json'
        try:
            self.doc = json.loads(self.path.read_text(encoding='utf-8'))
        except (OSError, ValueError) as e:
            raise Refused(f"{self.path}: can't be read: {e}")
        self.name, self.launchers, self.packages = self.doc['pages'], self.doc['launchers'], self.doc['packages']
        if not 1 <= len(self.doc['addresses']) <= MOST_ADDRESSES or any(not a.startswith('https://') or '{file}' not in a for a in self.doc['addresses']):
            raise Refused(f'{self.path}: "addresses" are 1 to {MOST_ADDRESSES} https:// ones with {{file}} in them')

    def save(self):
        self.path.write_text(json.dumps(self.doc, indent=2, ensure_ascii=False) + '\n', encoding='utf-8', newline='\n')

    def highest(self):
        return max([p['number'] for p in self.packages] + [l['number'] for l in self.launchers], default=0)

    def shown(self, launcher, packages):
        """What this released launcher shows, by its own rule (Keeper::usable): a package, or None for its own pages."""
        best = None
        for p in packages:
            if p.get('taken_back') or version(p['launcher']) > version(launcher['version']) or p['interface'] > launcher['interface'] or rank(p) <= rank(launcher):
                continue
            if best is None or rank(p) > rank(best):
                best = p
        return best

    def listed(self, packages):
        """The list's entries: what some released launcher shows, the best first."""
        out = []
        for l in self.launchers:
            p = self.shown(l, packages)
            if p is not None and p not in out:
                out.append(p)
        out.sort(key=rank, reverse=True)
        if len(out) > MOST_ENTRIES:
            raise Refused(f'{len(out)} packages would be in the list, {MOST_ENTRIES} at most: launchers before some version have to go without')
        return out

    def without(self, number):
        """The packages, with this one marked as taken back (None: none)."""
        return [dict(p, taken_back=True) if p['number'] == number else p for p in self.packages]

    def stay_on(self, bad, about):
        """The launchers that may have taken `bad` and can't show `about` in its place: no list takes it away from them."""
        packages, out = self.without(bad['number']), []
        for l in self.launchers:
            if self.shown(l, [dict(bad, taken_back=False)]) is None or about['interface'] <= l['interface']:
                continue
            p = self.shown(l, packages)
            if p is None or rank(p) < rank(bad):
                out.append(l['version'])
        return out

    def who_sees(self, about, takes_back=None):
        """(the released launchers that would show it, a line for each launcher)."""
        packages = self.without(takes_back)
        sees, lines = [], []
        for l in sorted(self.launchers, key=lambda l: version(l['version'])):
            p = self.shown(l, packages + [about])
            if p is about:
                sees.append(l)
                lines.append(f'{l["version"]:8}pages {about["number"]} (this package)')
            elif p is not None:
                lines.append(f'{l["version"]:8}pages {p["number"]}')
            else:
                why = f': they name launcher {l["launcher"]}, this package {about["launcher"]}' if rank(about)[0] < rank(l)[0] else ''
                lines.append(f'{l["version"]:8}pages {l["number"]} (its own{why})')
        return sees, lines


def beside(path):
    return pathlib.Path(str(path) + '.json')


def read_beside(path, data):
    """<zip>.json: {"sha256", "takes_back", "checks": {system: {version: when}}}; of another package: none of it."""
    at, sha = beside(path), hashlib.sha256(data).hexdigest()
    try:
        d = json.loads(at.read_text())
    except (OSError, ValueError):
        d = {}
    return d if d.get('sha256') == sha else {'sha256': sha, 'checks': {}}


# ---- the released launchers ----
def this_system():
    s = platform.system()
    if s == 'Darwin':
        return 'mac-arm64' if subprocess.run(['sysctl', '-n', 'hw.optional.arm64'], capture_output=True, text=True).stdout.strip() == '1' else 'mac-intel'
    return {'Windows': 'windows', 'Linux': 'linux'}[s]


def fetch(url):
    if not url.startswith('https://'):
        raise Refused(f'{url}: not https://')
    with urllib.request.urlopen(urllib.request.Request(url, headers={'User-Agent': 'pages.py', 'Cache-Control': 'no-cache'}), timeout=120) as r:
        return r.read()


def sign_tool(repo):
    at = pathlib.Path(repo) / 'tools' / 'package' / 'sign.py'
    spec = importlib.util.spec_from_file_location('launcher_sign', at)
    if spec is None or not at.is_file():
        raise Refused(f'{at}: not there')
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


def public_keys(repo):
    keys = json.loads((pathlib.Path(repo) / 'assets' / 'launcher' / 'family.json').read_text(encoding='utf-8'))['sources'].get('keys', [])
    if not keys:
        raise Refused('assets/launcher/family.json has no key: this launcher takes no fetched list, so no packages either')
    return keys


def get_launcher(store, v, system, to):
    """The release's file for this system, checked by its signed SHA256SUMS and unpacked into `to`."""
    tag = f'v{v}'
    name = store.doc['downloads'][system].format(tag=tag)
    base = f'https://github.com/{store.doc["repo"]}/releases/download/{tag}/'
    with tempfile.TemporaryDirectory() as d:
        d = pathlib.Path(d)
        for f in ('SHA256SUMS', 'SHA256SUMS.sig', name):
            (d / f).write_bytes(fetch(base + f))
        if not sign_tool(store.repo).check(d / 'SHA256SUMS', public_keys(store.repo)):
            raise Refused(f'{tag}: its SHA256SUMS.sig is not good')
        sha = hashlib.sha256((d / name).read_bytes()).hexdigest()
        if not any(l.split() == [sha, name] or l.split() == [sha, '*' + name] for l in (d / 'SHA256SUMS').read_text().splitlines()):
            raise Refused(f"{tag}: {name} isn't the file SHA256SUMS names")
        part = to.with_name(to.name + '.part')
        shutil.rmtree(part, ignore_errors=True)
        part.mkdir(parents=True)
        if name.endswith('.zip'):
            with zipfile.ZipFile(d / name) as z:
                z.extractall(part)
        elif name.endswith('.dmg'):
            at = d / 'image'
            subprocess.run(['hdiutil', 'attach', '-nobrowse', '-readonly', '-quiet', '-mountpoint', str(at), str(d / name)], check=True)
            try:
                for app in at.glob('*.app'):
                    subprocess.run(['ditto', str(app), str(part / app.name)], check=True)
            finally:
                subprocess.run(['hdiutil', 'detach', '-quiet', str(at)], check=False)
        else:
            shutil.copyfile(d / name, part / name)
            os.chmod(part / name, 0o755)
        part.rename(to)
    print(f'{to}: {name}, fetched')


def program_of(store, v, system, launchers):
    to = pathlib.Path(launchers) / v / system
    if not to.is_dir():
        get_launcher(store, v, system, to)
    pattern = store.doc['programs'][system]
    # Its folder may be one down: a zip often has a folder of its own.
    found = [p for p in sorted(to.rglob('*')) if p.is_file() and (fnmatch.fnmatch(p.relative_to(to).as_posix(), pattern) or fnmatch.fnmatch(p.relative_to(to).as_posix(), '*/' + pattern))]
    if len(found) != 1:
        raise Refused(f'{to}: {len(found)} files are {pattern}, one is needed')
    return found[0]


def run_launcher(program, args, home):
    """In a home of its own, with no window and no sound."""
    env = dict(os.environ, SDL_VIDEO_DRIVER='dummy', SDL_AUDIO_DRIVER='dummy', APPIMAGE_EXTRACT_AND_RUN='1')  # an AppImage without FUSE
    for v in ('HOME', 'USERPROFILE', 'APPDATA', 'LOCALAPPDATA', 'XDG_CONFIG_HOME', 'XDG_CACHE_HOME', 'XDG_DATA_HOME', 'CFFIXED_USER_HOME', 'TMPDIR', 'TEMP', 'TMP'):
        env[v] = str(home)
    try:
        r = subprocess.run([str(program), '--check-pages', *args], capture_output=True, text=True, encoding='utf-8', errors='replace', env=env, timeout=600)
    except subprocess.TimeoutExpired:
        return 2, 'it had not ended after 10 minutes'
    return r.returncode, r.stdout


def actions_in(files):
    return sorted({m for n, d in files.items() if n.endswith('.js') for m in re.findall(r'\blauncher\s*\.\s*ask\s*\(\s*["\'`]([^"\'`]*)["\'`]', d.decode('utf-8', 'replace'))})


# ---- the commands ----
def pack(store, a):
    folder = pathlib.Path(a.folder)
    files = {p.relative_to(folder).as_posix(): p.read_bytes() for p in sorted(folder.rglob('*')) if p.is_file() and p.name not in ('.DS_Store', 'Thumbs.db')}
    if 'page.json' not in files:
        raise Refused(f'{folder}: no page.json in it')
    about = read_about(files['page.json'], folder, store.name)
    if about['number'] <= store.highest():
        raise Refused(f'pages {about["number"]}: the newest that is out is {store.highest()}, so this one needs a higher number')
    write_package(files, about, a.out)


def check(store, a):
    data, files, about = read_package(a.zip, store.name)
    system, note = a.system or this_system(), read_beside(a.zip, data)
    sees, lines = store.who_sees(about, note.get('takes_back'))
    print('\n'.join(lines))
    if not sees:
        raise Refused('no released launcher would show it')
    bad = []
    for v in dict.fromkeys((sees[0]['version'], sees[-1]['version'])):  # one, when they are the same
        program = program_of(store, v, system, a.launchers)
        with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as home:
            code, names = run_launcher(program, ['--names'], home)
            if code != 0 or not names.split():
                raise Refused(f"{program}: it doesn't say which actions it has")
            lacks = [n for n in actions_in(files) if n not in names.split()]
            code, said = run_launcher(program, [str(pathlib.Path(a.zip).resolve())], home)
        print(f'---- {v}, {system}\n{said.rstrip()}')
        good = code == 0 and said.rstrip().endswith('\ngood') and f'sha256 {note["sha256"]}' in said
        if lacks:
            print(f'wrong: launcher {v} has no action {", ".join(lacks)}')
        note['checks'].setdefault(system, {}).pop(v, None)
        if good and not lacks:
            note['checks'][system][v] = datetime.date.today().isoformat()
        else:
            bad.append(v)
        beside(a.zip).write_text(json.dumps(note, indent=2) + '\n', newline='\n')
    if bad:
        raise Refused(f'not good in {", ".join(bad)} on {system}')
    print(f'good on {system}: {beside(a.zip)}')


def sign(store, a):
    read_package(a.zip, store.name)
    tool = sign_tool(store.repo)
    print(tool.sign_file(a.zip, tool.keys()))


def gh(*args):
    r = subprocess.run(['gh', *args], capture_output=True, text=True)
    if r.returncode != 0:
        raise Refused(f'gh {" ".join(args[:3])}: {r.stderr.strip()}')
    return r.stdout


def standing_release(store):
    """The one release that holds every package; refused when a launcher or its list could take it for something else."""
    repo, tag = store.doc['repo'], store.doc['tag']
    r = json.loads(gh('api', f'repos/{repo}/releases/tags/{tag}'))
    if r.get('prerelease') is not True or r.get('draft'):
        raise Refused(f"{repo}: the release {tag} isn't a prerelease: launchers would offer it as a newer launcher")
    if r.get('immutable'):
        raise Refused(f'{repo}: the release {tag} is immutable: no file can be added')
    ref = json.loads(gh('api', f'repos/{repo}/git/ref/tags/{tag}'))['object']
    if ref['type'] == 'tag':
        ref = json.loads(gh('api', f'repos/{repo}/git/tags/{ref["sha"]}'))['object']
    if json.loads(gh('api', f'repos/{repo}/commits/{ref["sha"]}')).get('parents') != []:
        raise Refused(f"{repo}: the tag {tag} isn't on the first commit: the release would take a place among the newest 40, which older launchers need")
    return {x['name'] for x in r.get('assets', [])}


def set_list(text, entries):
    """catalog/games.json with these under "launcher", on its one line, and its revision raised."""
    m = re.search(r'\n  "launcher": ([^\n]*),(?=\n)', text)
    line = json.loads(m.group(1)) if m else {}
    line.pop('pages', None)
    if entries:
        line['pages'] = entries
    new = f'\n  "launcher": {json.dumps(line, ensure_ascii=False)},'
    if m:
        text = text[:m.start()] + new + text[m.end():]
    else:
        at = re.search(r'\n  "(?:catalog_sources|families)": ', text)
        if not at:
            raise Refused('catalog/games.json has no "catalog_sources" or "families" line to put "launcher" before')
        text = text[:at.start()] + new + text[at.start():]
    text, n = re.subn(r'(\n  "revision": )(\d+)', lambda r: r.group(1) + str(int(r.group(2)) + 1), text, count=1)
    if n != 1 or (json.loads(text).get('launcher') or {}).get('pages', []) != entries:
        raise Refused('catalog/games.json could not be written')
    return text


def to_site(files, dest):
    if os.path.isdir(dest):
        for f in files:
            shutil.copyfile(f, pathlib.Path(dest) / pathlib.Path(f).name)
    else:
        subprocess.run(['rsync', '-a', '--ignore-existing', *map(str, files), dest], check=True)


def fetched_back(url, data, wait):
    """Whether this address gives these very bytes; the mirror gets them a while later."""
    by, why = time.monotonic() + wait, ''
    while True:
        try:
            if fetch(url) == data:
                return
            why = 'other bytes'
        except OSError as e:
            why = str(e)
        if time.monotonic() >= by:
            raise Refused(f'{url}: {why}. The list is as it was; run publish again')
        time.sleep(15)


def refuse_stuck(store, number, about):
    for bad in store.packages:
        stay = store.stay_on(bad, about) if bad['number'] == number else []
        if stay:
            raise Refused(f'launcher {", ".join(stay)} would stay on pages {number}: these need interface {about["interface"]}, and it has a lower one. Give pages for interface {bad["interface"]}')


def publish(store, a):
    data, _, about = read_package(a.zip, store.name)
    note, sig_path = read_beside(a.zip, data), pathlib.Path(str(a.zip) + '.sig')
    if about['number'] <= store.highest():
        raise Refused(f'pages {about["number"]}: the newest that is out is {store.highest()}, so this one needs a higher number')
    sees, lines = store.who_sees(about, note.get('takes_back'))
    print('\n'.join(lines))
    if not sees:
        raise Refused('no released launcher would show it')
    newest = max(store.launchers, key=lambda l: version(l['version']))
    if newest not in sees and not a.not_for_newest:
        raise Refused(f'{newest["version"]}, the newest launcher, would not show this package. Name launcher {newest["launcher"]} in page.json, or give --not-for-newest')
    for system, kinds in SYSTEMS.items():
        have = {v for k in kinds for v in note['checks'].get(k, {})}
        lack = [l['version'] for l in (sees[0], sees[-1]) if l['version'] not in have]
        if lack:
            raise Refused(f'no good check on {system} with launcher {", ".join(dict.fromkeys(lack))}: pages.py check')
    if not sig_path.is_file() or not sign_tool(store.repo).check(a.zip, public_keys(store.repo)):
        raise Refused(f'{sig_path}: not signed with a key the launcher knows: pages.py sign')
    entry = {'number': about['number'], 'launcher': about['launcher'], 'file': file_name(about), 'size': len(data), 'sha256': note['sha256'],
             'sig': [l.strip() for l in sig_path.read_text().splitlines() if l.strip()], 'urls': [u.format(file=file_name(about)) for u in store.doc['addresses']]}
    refuse_stuck(store, note.get('takes_back'), about)
    packages = store.without(note.get('takes_back')) + [dict(entry, interface=about['interface'], published=datetime.date.today().isoformat())]
    listed = [{k: p[k] for k in entry} for p in store.listed(packages)]
    cat = store.repo / 'catalog' / 'games.json'
    text = set_list(cat.read_text(encoding='utf-8'), listed)
    there = standing_release(store)
    site, sync = os.environ.get('PAGES_SITE_DEST'), os.environ.get('PAGES_MIRROR_SYNC')
    if not site or not sync:
        raise Refused('PAGES_SITE_DEST and PAGES_MIRROR_SYNC say where the site\'s files go and how the mirror\'s sync is started')
    print('in the list: ' + ', '.join(f'pages {p["number"]} for launcher {p["launcher"]}' for p in listed))
    if a.dry_run:
        return print('nothing was put out (--dry-run)')
    out = [a.zip, str(sig_path)]
    to_site(out, site)
    lacking = [f for f in out if pathlib.Path(f).name not in there]  # one that broke off goes on; what differs is seen below
    if lacking:
        gh('release', 'upload', store.doc['tag'], *lacking, '--repo', store.doc['repo'])
    subprocess.run(shlex.split(sync), check=True)
    for url in entry['urls']:
        fetched_back(url, data, WAIT_FOR_MIRROR)
        fetched_back(url + '.sig', sig_path.read_bytes(), WAIT_FOR_MIRROR)
        print(f'{url}: there')
    store.packages[:] = packages
    store.save()
    cat.write_text(text, encoding='utf-8', newline='\n')
    print(f'{cat} and {store.path} written: now the list is signed and published as always')


def released(store, a):
    v = a.version[1:] if a.version.startswith('v') else a.version
    if any(version(l['version']) == version(v) for l in store.launchers):
        raise Refused(f'{v} is noted already')
    about = read_about(pathlib.Path(a.page_json).read_text(encoding='utf-8'), a.page_json, store.name)
    if version(about['launcher']) > version(v):
        raise Refused(f'its pages name launcher {about["launcher"]}, newer than {v}')
    store.launchers.append({'version': v, 'number': about['number'], 'launcher': about['launcher'], 'interface': about['interface']})
    store.launchers.sort(key=lambda l: version(l['version']))
    store.save()
    shown = store.shown(store.launchers[[l['version'] for l in store.launchers].index(v)], store.packages)
    print(f'{v}: pages {about["number"]} in it' + (f'; it shows package {shown["number"]}' if shown else ''))


def take_back(store, a):
    bad = next((p for p in store.packages if p['number'] == a.number), None)
    if bad is None:
        raise Refused(f'pages {a.number} were never put out as a package')
    before = max((p for p in store.packages if rank(p) < rank(bad) and not p.get('taken_back') and p.get('interface') <= bad['interface']), key=rank, default=None)
    own = [l for l in store.launchers if version(l['version']) >= version(bad['launcher']) and rank(l) < rank(bad)]
    if a.source:
        folder = pathlib.Path(a.source)
        files = {p.relative_to(folder).as_posix(): p.read_bytes() for p in sorted(folder.rglob('*')) if p.is_file() and p.name not in ('.DS_Store', 'Thumbs.db')}
        what = str(folder)
    elif before is None or any(rank(l) > rank(before) for l in own):
        l = max(own, key=rank)
        raise Refused(f'the pages before {a.number} are the ones in launcher {l["version"]}: give their folder, as they were then, with --from')
    else:
        kept = pathlib.Path(a.packages or '.') / before['file']
        data = kept.read_bytes() if kept.is_file() else None
        for url in before['urls'] if data is None else []:
            try:
                data = fetch(url)
                break
            except OSError as e:
                print(f'{url}: {e}')
        if data is None or hashlib.sha256(data).hexdigest() != before['sha256']:
            raise Refused(f'{before["file"]}: not there as it was published: --packages <folder>')
        with zipfile.ZipFile(io.BytesIO(data)) as z:
            files = {i.filename: z.read(i) for i in z.infolist()}
        what = f'pages {before["number"]}'
    if 'page.json' not in files:
        raise Refused(f'{what}: no page.json')
    about = dict(json.loads(files['page.json']), pages=store.name, number=store.highest() + 1, launcher=bad['launcher'])
    files['page.json'] = (json.dumps(about, indent=2) + '\n').encode()
    refuse_stuck(store, a.number, read_about(files['page.json'], what, store.name))
    at = write_package(files, about, a.out)
    note = read_beside(at, at.read_bytes())
    note['takes_back'] = a.number
    beside(at).write_text(json.dumps(note, indent=2) + '\n', newline='\n')
    print(f'{what} again, as {about["number"]}, in place of {a.number}: now check, sign and publish')


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--repo', default='.')
    c = p.add_subparsers(dest='command', required=True)
    q = c.add_parser('pack'); q.add_argument('folder'); q.add_argument('--out', default='.'); q.set_defaults(do=pack)
    q = c.add_parser('check'); q.add_argument('zip'); q.add_argument('--launchers', required=True); q.add_argument('--system', choices=[k for v in SYSTEMS.values() for k in v]); q.set_defaults(do=check)
    q = c.add_parser('sign'); q.add_argument('zip'); q.set_defaults(do=sign)
    q = c.add_parser('publish'); q.add_argument('zip'); q.add_argument('--not-for-newest', action='store_true'); q.add_argument('--dry-run', action='store_true'); q.set_defaults(do=publish)
    q = c.add_parser('released'); q.add_argument('version'); q.add_argument('page_json'); q.set_defaults(do=released)
    q = c.add_parser('take-back'); q.add_argument('number', type=int); q.add_argument('--packages'); q.add_argument('--from', dest='source'); q.add_argument('--out', default='.'); q.set_defaults(do=take_back)
    a = p.parse_args(argv)
    try:
        a.do(Store(a.repo), a)
    except Refused as e:
        print(f'refused: {e}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
