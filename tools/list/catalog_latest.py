"""Each game's newest release, and the launcher's, written into the list (catalog/games.json; BT-97), so a launcher start asks no releases list and a download checks against the signed
catalog. publish_catalog.py runs it before signing.

For each released game (and the launcher: family.json's first self_repos, tags vX.Y.Z) the newest release whose tag is the prefix and a
dotted version, no draft or prerelease, is read from its releases list; its SHA256SUMS must check against its
SHA256SUMS.sig with a key the launcher knows (family.json's "sources"), and every other file of the release
must have a line in it, or nothing is written (a file's own <name>.sha256 beside it is passed over). Each game's entry gets one line, "latest": {"tag", "notes", "files":
[{"name", "size", "sha256", "unpacked"}]}, after its last field; the launcher's is a top line, "launcher": {"latest": ...}. The
rest of the text is kept as it is. A game with no release yet has none.

"unpacked" (BT-269) is what a file takes once a launcher has put it in place: written for each file a launcher takes, and
its twins of the same sum. What the list says of a sum already is kept; a new file is looked into (unpacked.py, which
says where it finds one).

The launcher's latest is for launchers from before the ones whose screens are web pages: the newest release with the file
names those look for; one that has only the new names (BT-206) is passed over, for good. A family that never had such
launchers has none. One that has it keeps it: a list that would lose it is refused. A release with the new names goes under "next",
{"latest": ..., "next": {"tag", "notes", "repo", "needs", "files"}}, and only when catalog/launcher-next.json says so:
{"offer": true, "needs": {"windows": "10.0.17763", "mac": "13.0", "linux": "2.35"}}, with "repo" when it isn't the
launcher's own and "tag" to name one release instead of the newest. "offer" false, or no such file, and nothing is
offered: publishing that takes a next one back.

"pages" beside them are the packages of the launcher's pages, written by the kit's tools/pages/pages.py: kept as they are.
So is "banner", the items of its banner, written by hand.

The releases lists come from `gh api` (signed in: GitHub's hourly limit does not apply); <PREFIX>RELEASES_STANDIN=<dir>
(checks) reads <dir>/<repo>.json instead, and its assets' addresses may be file://.

Run in the family's repo:

    python3 -I extern/re-kit/tools/list/catalog_latest.py [--check]   write them (or only say what would change)
    python3 -I extern/re-kit/tools/list/catalog_latest.py --live [<address or file>...]
        the live check, the last step of every release: each catalog address the launcher asks (family.json's "sources"
        "catalog", or those named) fetched with its .sig, the signature checked, and every latest entry compared
        with the repo's newest release; fails naming each game (or the launcher) it lags or lists other files for.
        Notes that differ (a release page edited later) are said, not failed.
"""
import json
import os
import pathlib
import re
import subprocess
import sys
import tempfile
import urllib.request

HERE = pathlib.Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent / 'package')]
import settings  # noqa: E402
import sign  # noqa: E402
import unpacked  # noqa: E402

LAUNCHER_PREFIX = 'v'
# The next launcher's files, after "<self_stems' first><tag>-": each must be there (update.cpp platform_asset, portable_zip).
NEXT_FILES = ('windows-setup.exe', 'windows.zip', 'mac-arm64.dmg', 'mac-intel.dmg', 'linux.AppImage')
MAX_FILES, MAX_NOTES = 24, 16000  # the launcher's limits (games.h kMaxLatestFiles, kMaxLatestNotes)


class Refused(Exception):
    pass


FAMILY = None  # settings.Settings: use()


def use(s):
    global FAMILY
    FAMILY = s


def version_of(tag, prefix):
    """(1, 2, 3) for prefix + "1.2.3"; None for anything else."""
    if not tag.startswith(prefix):
        return None
    v = tag[len(prefix):]
    if not re.fullmatch(r'\d+(\.\d+)*', v) or len(v) > 24:
        return None
    return tuple(int(p) for p in v.split('.'))


def releases(repo):
    standin = os.environ.get(FAMILY.var('RELEASES_STANDIN'))
    if standin:
        f = pathlib.Path(standin) / f'{repo}.json'
        return json.loads(f.read_text()) if f.is_file() else []
    out = subprocess.run(['gh', 'api', f'repos/{FAMILY.owner}/{repo}/releases?per_page=40'], capture_output=True, text=True)
    if out.returncode != 0:
        raise Refused(f'{repo}: its releases list was not read: {out.stderr.strip()}')
    return json.loads(out.stdout)


def fetch(url):
    if url.startswith('file://'):
        if not os.environ.get(FAMILY.var('RELEASES_STANDIN')):
            raise Refused(f'{url}: file:// only with {FAMILY.var("RELEASES_STANDIN")}')
        return pathlib.Path(url[len('file://'):]).read_bytes()
    if not url.startswith('https://'):
        raise Refused(f'{url}: not https://')
    with urllib.request.urlopen(url, timeout=60) as r:  # a public release file (github.com, not the API)
        return r.read()


def sums_of(text):
    """{name: sha256} from SHA256SUMS's lines ("<64 hex>  <name>" or " *<name>")."""
    out = {}
    for line in text.decode('utf-8', 'replace').splitlines():
        m = re.fullmatch(r'([0-9a-fA-F]{64}) [ *]?(.+)', line.rstrip('\r'))
        if m:
            out[m.group(2)] = m.group(1).lower()
    return out


def next_names(r):
    """Which of the next launcher's files the release has."""
    names = {a.get('name') for a in r.get('assets', [])}
    return [n for n in NEXT_FILES if f'{FAMILY.stem}{r.get("tag_name")}-{n}' in names]


def released_names(r):
    """Whether a launcher released before the next one's names finds a file in it."""
    stems = '|'.join(re.escape(x) for x in FAMILY.f['self_stems'])
    return any(re.fullmatch(r'.*(-mac\.dmg|-win64\.zip|-x86_64\.AppImage)|(%s)Setup-.*\.exe' % stems, str(a.get('name')))
               for a in r.get('assets', []))


def newest(repo, prefix, publics, usable=lambda r: True, where=None):
    """The newest usable release's latest entry, or None when the repo has no release with the prefix yet. `where`, a dict,
    gets each file's address."""
    best = None
    for r in releases(repo):
        v = version_of(str(r.get('tag_name', '')), prefix)
        if v is None or r.get('draft') or r.get('prerelease') or not usable(r):
            continue
        if best is None or v > best[0]:
            best = (v, r)
    if best is None:
        return None
    r = best[1]
    tag = r['tag_name']
    assets = {a['name']: a for a in r.get('assets', [])}
    if 'SHA256SUMS' not in assets or 'SHA256SUMS.sig' not in assets:
        raise Refused(f'{repo} {tag}: no SHA256SUMS and SHA256SUMS.sig')
    sums_bytes = fetch(assets['SHA256SUMS']['browser_download_url'])
    sig_bytes = fetch(assets['SHA256SUMS.sig']['browser_download_url'])
    with tempfile.TemporaryDirectory() as d:
        p = pathlib.Path(d) / 'SHA256SUMS'
        p.write_bytes(sums_bytes)
        pathlib.Path(str(p) + '.sig').write_bytes(sig_bytes)
        if not sign.check(p, publics):
            raise Refused(f'{repo} {tag}: its SHA256SUMS.sig does not check against the launcher\'s keys')
    sums = sums_of(sums_bytes)
    files = []
    for name in sorted(assets):
        if name in ('SHA256SUMS', 'SHA256SUMS.sig') or (name.endswith('.sha256') and name[:-len('.sha256')] in assets):
            continue  # the sums, and a file's own sum beside it (MechCommander's releases), are not downloads
        if name not in sums:
            raise Refused(f'{repo} {tag}: {name} has no line in its SHA256SUMS')
        size = int(assets[name].get('size') or 0)
        if size <= 0:
            raise Refused(f'{repo} {tag}: {name} has no size')
        files.append({'name': name, 'size': size, 'sha256': sums[name]})
    if not files or len(files) > MAX_FILES:
        raise Refused(f'{repo} {tag}: {len(files)} files (1 to {MAX_FILES} are listed)')
    if where is not None:
        where.update({n: a['browser_download_url'] for n, a in assets.items()})
    notes = str(r.get('body') or '')
    if len(notes) > MAX_NOTES:
        raise Refused(f'{repo} {tag}: its notes are longer than {MAX_NOTES} characters')
    return {'tag': tag, 'notes': notes, 'files': files}


def newest_launcher(publics):
    return newest(FAMILY.launcher_repo, LAUNCHER_PREFIX, publics, lambda r: released_names(r) or not next_names(r))


def read_offer(f=None):
    """launcher-next.json (beside the list), checked; None when nothing is offered."""
    f = pathlib.Path(f or FAMILY.next_file)
    if not f.is_file():
        return None
    offer = json.loads(f.read_text())
    if not isinstance(offer, dict) or not isinstance(offer.get('offer'), bool):
        raise Refused(f'{f.name}: "offer" is not true or false')
    needs = offer.get('needs')
    if not isinstance(needs, dict) or sorted(needs) != ['linux', 'mac', 'windows'] or \
            any(not isinstance(v, str) or not re.fullmatch(r'\d+(\.\d+)*', v) for v in needs.values()):
        raise Refused(f'{f.name}: "needs" does not name the oldest windows, mac and linux, each numbers and dots')
    if not re.fullmatch(r'[A-Za-z0-9_-][A-Za-z0-9._-]*', offer.get('repo', FAMILY.launcher_repo)) or '..' in offer.get('repo', ''):
        raise Refused(f'{f.name}: "repo" is not a repo\'s name')
    if 'tag' in offer and version_of(str(offer['tag']), LAUNCHER_PREFIX) is None:
        raise Refused(f'{f.name}: "tag" is not a launcher\'s')
    unpacked = offer.get('unpacked', {})
    if not isinstance(unpacked, dict) or any(k not in NEXT_FILES or type(v) is not int or v <= 0 for k, v in unpacked.items()):
        raise Refused(f'{f.name}: "unpacked" does not give bytes for some of {", ".join(NEXT_FILES)}')
    small = offer.get('small')
    if small is not None and (not isinstance(small, dict) or version_of(str(small.get('tag')), LAUNCHER_PREFIX) is None or not isinstance(small.get('files'), dict) or
                              any(k not in NEXT_FILES or not isinstance(v, dict) or 'keeps' not in v or not set(v) <= {'keeps', 'whole'} or
                                  any(not re.fullmatch('[0-9a-f]{64}', str(s)) for s in v.values()) for k, v in small['files'].items())):
        raise Refused(f'{f.name}: "small" does not give a tag, and the sums of small packages for some of {", ".join(NEXT_FILES)}')
    return offer if offer['offer'] else None


def next_entry(offer, doc, latest, publics):
    """The "next" entry of what is offered, or None."""
    if offer is None:
        return None
    repo = offer.get('repo', FAMILY.launcher_repo)
    entry = newest(repo, LAUNCHER_PREFIX, publics, lambda r: next_names(r) and offer.get('tag') in (None, r.get('tag_name')))
    if entry is None:
        raise Refused(f'launcher-next.json offers {offer.get("tag", "the newest")}, but {repo} has no such release')
    names = {f['name'] for f in entry['files']}
    missing = [n for n in NEXT_FILES if f'{FAMILY.stem}{entry["tag"]}-{n}' not in names]
    if missing:
        raise Refused(f'{repo} {entry["tag"]}: no {", ".join(missing)}: not offered')
    if latest is not None and version_of(entry['tag'], LAUNCHER_PREFIX) <= version_of(latest['tag'], LAUNCHER_PREFIX):
        raise Refused(f'{repo} {entry["tag"]} is not newer than {latest["tag"]}: no launcher would take it')
    if not any(h.get('downloads') for h in doc.get('homes', [])):
        raise Refused('no home names a "downloads" address: no launcher could take the next one')
    out = {'tag': entry['tag'], 'notes': entry['notes']}
    if 'repo' in offer:
        out['repo'] = repo
    sizes = {f'{FAMILY.stem}{entry["tag"]}-{n}': v for n, v in offer.get('unpacked', {}).items()}
    files = [{**f, 'unpacked': sizes[f['name']]} if f['name'] in sizes else f for f in entry['files']]
    small = offer.get('small')
    if small is not None:  # of this very release: another one's sums would send every launcher to the whole package
        if small['tag'] != entry['tag']:
            raise Refused(f'launcher-next.json has the small packages of {small["tag"]}, not {entry["tag"]}: next_offer.py writes them')
        for n, said in small['files'].items():
            whole = f'{FAMILY.stem}{entry["tag"]}-{n}'
            name = whole[:whole.rindex('.')] + '.update'
            if name not in names:
                raise Refused(f'{repo} {entry["tag"]}: no {name}: not offered')
            files = [{**f, 'small': {'name': name, **said}} if f['name'] == whole else f for f in files]
    return {**out, 'needs': offer['needs'], 'files': files}


def line(entry):
    return json.dumps(entry, ensure_ascii=False, separators=(', ', ': '))


def game_block(text, key):
    """(start, end) of the game entry with this key: from its line's "{" to the "    }" that closes it."""
    m = re.search(r'\n    \{\n      "key": "%s",' % re.escape(key), text)
    if not m:
        raise Refused(f'games ({key}): its entry is not laid out as "    {{" then "      \\"key\\": ..." lines')
    end = text.find('\n    }', m.end())
    return m.start() + 1, end


def taken(game, tag):
    """The names of the files a launcher takes of a release ("files" and "assets", {tag} and {version} filled in)."""
    version = tag[len(game['tag_prefix']):]
    return {p.replace('{tag}', tag).replace('{version}', version)
            for k in ('files', 'assets') for p in (game.get(k) or {}).values() if isinstance(p, str)}


def with_sizes(game, entry, urls):
    """The entry with "unpacked" for each file a launcher takes. `urls(name)`: where the release has it."""
    said = {f['sha256']: f['unpacked'] for f in (game.get('latest') or {}).get('files', []) if f.get('unpacked')}
    for f in entry['files']:
        if f['name'] in taken(game, entry['tag']) and f['sha256'] not in said:
            try:
                size = unpacked.measure(f, lambda: fetch(urls(f['name'])), os.environ.get(FAMILY.var('RELEASE_FILES'), ''))
            except (unpacked.Unreadable, OSError) as e:
                raise Refused(f'{game["key"]} {entry["tag"]}: {e}')
            if size:
                said[f['sha256']] = size
                print(f'catalog_latest: {f["name"]}: {size} bytes unpacked')
    return {**entry, 'files': [{**f, 'unpacked': said[f['sha256']]} if f['sha256'] in said else f for f in entry['files']]}


def set_game(text, key, entry):
    start, end = game_block(text, key)
    block = text[start:end]
    block = re.sub(r',\n      "latest": [^\n]*$', '', block)  # an old one out
    if entry is not None:
        block += ',\n      "latest": ' + line(entry)
    return text[:start] + block + text[end:]


def set_launcher(text, entry, following=None):
    had = json.loads(text).get('launcher') or {}
    kept = {k: had[k] for k in ('pages', 'banner') if had.get(k)}
    text = re.sub(r'\n  "launcher": [^\n]*,(?=\n)', '', text)
    entry = {**({'latest': entry} if entry else {}), **({'next': following} if following else {}), **kept}
    if not entry:
        return text
    m = re.search(r'\n  "catalog_sources": ', text) or re.search(r'\n  "families": ', text)
    if not m:
        raise Refused('the catalog has no "catalog_sources" or "families" line to put "launcher" before')
    return text[:m.start()] + '\n  "launcher": ' + line(entry) + ',' + text[m.start():]


def strip(text):
    """The text less every latest entry (check_catalog.py: the built-in catalog is the live one less these)."""
    text = re.sub(r',\n      "latest": [^\n]*(?=\n    \})', '', text)
    return re.sub(r'\n  "launcher": [^\n]*,(?=\n)', '', text)


def apply(text, publics, offer=None):
    """`text` with every latest entry written; (text, what changed, in words)."""
    doc = json.loads(text)
    said = []
    for g in doc.get('games', []):
        if g.get('state') != 'released' or not g.get('repo') or not g.get('tag_prefix'):
            continue
        where = {}
        entry = newest(g['repo'].split('/')[-1], g['tag_prefix'], publics, where=where)
        if entry is not None:
            entry = with_sizes(g, entry, where.__getitem__)
        if entry != g.get('latest'):
            said.append(f'{g["key"]}: latest ' + (entry['tag'] if entry else 'none'))
        text = set_game(text, g['key'], entry)
    entry = newest_launcher(publics)
    had = (doc.get('launcher') or {}).get('latest')
    if had and entry is None:
        raise Refused(f'launcher: its latest, {had.get("tag")}, is what the launchers from before the web pages go by, and {FAMILY.launcher_repo} has no '
                      f'release with the file names they know among its newest 40: the list would lose it')
    if entry != (doc.get('launcher') or {}).get('latest'):
        said.append('launcher: latest ' + (entry['tag'] if entry else 'none'))
    following = next_entry(offer, doc, entry, publics)
    if following != (doc.get('launcher') or {}).get('next'):
        said.append('launcher: next ' + (following['tag'] if following else 'none: nothing offered'))
    text = set_launcher(text, entry, following)
    back = json.loads(text)  # what will be signed says exactly that
    for g in back.get('games', []):
        if g.get('state') == 'released' and g.get('latest') is not None and version_of(g['latest']['tag'], g['tag_prefix']) is None:
            raise Refused(f'games ({g["key"]}): its latest could not be written')
    return text, said


def raise_revision(text):
    m = re.search(r'"revision": (\d+)', text)
    if not m:
        raise Refused('the catalog has no "revision"')
    return text[:m.start(1)] + str(int(m.group(1)) + 1) + text[m.end(1):]


def fetch_catalog(where, publics):
    """The catalog at an https address or a local file, its .sig checked; refused when it does not check."""
    if where.startswith('https://'):
        data, sig = fetch(where), fetch(where + '.sig')
    else:
        data, sig = pathlib.Path(where).read_bytes(), pathlib.Path(where + '.sig').read_bytes()
    with tempfile.TemporaryDirectory() as d:
        p = pathlib.Path(d) / 'catalog.json'
        p.write_bytes(data)
        pathlib.Path(str(p) + '.sig').write_bytes(sig)
        if not sign.check(p, publics):
            raise Refused(f'{where}: its .sig does not check against the launcher\'s keys')
    return json.loads(data)


def lags(doc, publics, known=None, offer=None):
    """(failures, remarks): each latest entry of a catalog against its repo's newest release. `known` caches newest()
    by (repo, prefix) across addresses."""
    known = {} if known is None else known
    fails, remarks = [], []

    def want(repo, prefix):
        if (repo, prefix) not in known:
            try:
                known[(repo, prefix)] = newest_launcher(publics) if repo == FAMILY.launcher_repo else newest(repo, prefix, publics)
            except Refused as e:
                known[(repo, prefix)] = e
        return known[(repo, prefix)]

    entries = [(g['key'], g['repo'].split('/')[-1], g['tag_prefix'], g.get('latest')) for g in doc.get('games', [])
               if g.get('state') == 'released' and g.get('repo') and g.get('tag_prefix')]
    entries.append(('launcher', FAMILY.launcher_repo, LAUNCHER_PREFIX, (doc.get('launcher') or {}).get('latest')))
    for key, repo, prefix, have in entries:
        w = want(repo, prefix)
        if isinstance(w, Refused):
            fails.append(f'{key}: {w}')
        elif w is None:
            if have is not None:
                fails.append(f'{key}: lists {have.get("tag")}, but {repo} has no release')
        elif have is None:
            fails.append(f'{key}: no latest entry; the newest release is {w["tag"]}')
        elif have.get('tag') != w['tag']:
            fails.append(f'{key}: lists {have.get("tag")}; the newest release is {w["tag"]}')
        elif [{k: v for k, v in f.items() if k != 'unpacked'} for f in have.get('files') or []] != w['files']:
            fails.append(f'{key}: {w["tag"]} listed with other files, sizes or sums than the release has')
        elif have.get('notes') != w['notes']:
            remarks.append(f'{key}: {w["tag"]}: its notes differ from the release page (edited since)')
    for g in doc.get('games', []):
        lack = [f['name'] for f in (g.get('latest') or {}).get('files', []) if not f.get('unpacked') and f['name'] in taken(g, g['latest']['tag'])]
        if lack:
            remarks.append(f'{g["key"]}: no unpacked size for {", ".join(lack)}')
    have = (doc.get('launcher') or {}).get('next')
    latest = known[(FAMILY.launcher_repo, LAUNCHER_PREFIX)]
    try:
        w = next_entry(offer, doc, None if isinstance(latest, Refused) else latest, publics)
    except Refused as e:
        fails.append(f'launcher next: {e}')
    else:
        if (have or {}).get('tag') != (w or {}).get('tag'):
            fails.append(f'launcher next: lists {have["tag"] if have else "none"}; catalog/launcher-next.json offers {w["tag"] if w else "none"}')
        elif have and any(have.get(k) != w.get(k) for k in ('repo', 'needs', 'files')):
            fails.append(f'launcher next: {w["tag"]} listed with another repo, needs, files, sizes or sums')
    return fails, remarks


def live(addresses, publics, offer=None):
    """The live check; the exit status: 0 when every address's every latest is current."""
    known, bad = {}, False
    for where in addresses:
        try:
            doc = fetch_catalog(where, publics)
        except (Refused, OSError, ValueError) as e:
            print(f'catalog_latest: {where}: not read: {e}')
            bad = True
            continue
        fails, remarks = lags(doc, publics, known, offer)
        for r in remarks:
            print(f'catalog_latest: {where}: {r}')
        for f in fails:
            print(f'catalog_latest: {where}: LAGS: {f}')
        if not fails:
            print(f'catalog_latest: {where}: revision {doc.get("revision")}, every latest entry current')
        bad = bad or bool(fails)
    return 1 if bad else 0


def main():
    try:
        s = settings.Settings()
    except settings.Refused as e:
        sys.exit(f'catalog_latest: {e}')
    use(s)
    if sys.argv[1:2] == ['--live']:
        addresses = sys.argv[2:] or s.f['sources']['catalog']
        try:
            offer = read_offer()
        except Refused as e:
            sys.exit(f'catalog_latest: {e}')
        sys.exit(live(addresses, s.keys, offer))
    check_only = sys.argv[1:] == ['--check']
    if sys.argv[1:] and not check_only:
        sys.exit(__doc__)
    cat = s.list
    before = cat.read_text()
    try:
        text, said = apply(before, s.keys, read_offer())
    except Refused as e:
        sys.exit(f'catalog_latest: {e}: nothing written')
    for s in said:
        print(f'catalog_latest: {s}')
    if not said:
        print('catalog_latest: every latest entry is current')
        return
    if not check_only:
        cat.write_text(raise_revision(text), newline='\n')


if __name__ == '__main__':
    main()
