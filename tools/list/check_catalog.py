"""The release gate for the built-in games list: the launcher's built-in
copy (packaging.json's "built_in_list") must be the live one ("list", catalog/games.json, as published and signed), and every
cover and banner it names must ship with the launcher (assets/launcher/<name>, at its sha256). The launcher
draws only those; the badges stay in the list and on the site for older launchers, not in its package. A launcher built with an older
built-in shows an older list of games on any start that has no signed cache yet. A family whose "built_in_list" and
"list" are one file has only the rest checked.

The newest releases (BT-97, catalog_latest.py) are the exception: a launcher's own release can't be listed in the
catalog built into it, and every release raises the live revision. So the built-in copy is the live one less its
"latest" entries and its "launcher" line, at the live revision or one before it that differs only in those
(publish_catalog.py ran since). The launcher takes the newest releases from a fetched catalog only, one whose
revision is at least its built-in one's. The live list's banner items (BT-247) are held to what the launcher takes, each
picture in "list_art" at its sum. `--write` writes the built-in copy so from the live one.

    python3 -I extern/re-kit/tools/list/check_catalog.py [<checkout>]           exit 0 when it holds; else 1, saying what to do
    python3 -I extern/re-kit/tools/list/check_catalog.py --write [<checkout>]   the built-in copy written from the live one first
"""
import datetime
import hashlib
import json
import pathlib
import re
import sys

HERE = pathlib.Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent / 'package')]
import catalog_latest  # noqa: E402
import settings  # noqa: E402

ART = ('cover', 'banner')  # what 2.5.0 draws


def banner_faults(items, games, art):
    """What the launcher would leave out of "launcher.banner" (the kit's src/catalog.cpp, read_banner), or never show."""
    if not isinstance(items, list) or len(items) > 8:
        return ['launcher banner: not a list of at most 8']
    bad, keys = [], set()
    text = lambda v, most: isinstance(v, str) and len(v.encode()) <= most and not any(ord(c) < 32 for c in v)
    plain = lambda v: isinstance(v, str) and re.fullmatch('[a-z0-9_-]{1,40}', v) is not None
    of_games = {g.get(f): g.get(f + '_sha256') for g in games for f in ('badge', 'heading_badge', 'card', 'cover', 'banner') if g.get(f)}
    for n, b in enumerate(items):
        where = f'launcher banner[{n}]'
        if not isinstance(b, dict) or not plain(b.get('key')) or b['key'] in keys:
            bad.append(f'{where}: no key of a-z, 0-9, - and _, or one that is there twice')
            continue
        keys.add(b['key'])
        where += f' ({b["key"]})'
        for unknown in sorted(set(b) - {'key', 'title', 'words', 'link', 'until', 'pictures'}):
            bad.append(f'{where}: no launcher knows {unknown!r}')
        if not b.get('title') or not text(b['title'], 100) or not text(b.get('words', ''), 300):
            bad.append(f'{where}: no title, or its title is longer than 100 bytes, or its words than 300')
        link = b.get('link', 'https://a.b/')
        host = re.fullmatch(r'https://([A-Za-z0-9.-]+)(/[!-\[\]-~]*)?', link) if isinstance(link, str) else None
        if not host or '.' not in host[1] or '..' in link:
            bad.append(f'{where}: its link {link!r} is not https:// and a plain host')
        try:
            if 'until' in b and datetime.date.fromisoformat(b['until']).isoformat() != b['until']:
                raise ValueError
        except (TypeError, ValueError):
            bad.append(f'{where}: its until {b["until"]!r} is not a date (YYYY-MM-DD)')
        pictures = b.get('pictures', [])
        if not isinstance(pictures, list) or len(pictures) > 4 or any(not isinstance(p, dict) for p in pictures) or len({str(p.get('name')) for p in pictures}) != len(pictures):
            bad.append(f'{where}: its pictures are not a list of at most 4, each with a name of its own')
            continue
        for p in pictures:
            file, want = p.get('file'), p.get('sha256')
            if not plain(p.get('name')) or not isinstance(file, str) or not re.fullmatch(r'[A-Za-z0-9_-][A-Za-z0-9_.-]{0,59}\.png', file) or '..' in file:
                bad.append(f'{where}: a picture without a plain name and a plain .png file')
            elif not (art / file).is_file():
                bad.append(f'{where}: its picture {file} is not in {art}')
            elif hashlib.sha256((art / file).read_bytes()).hexdigest() != want:
                bad.append(f'{where}: {art / file} is not its sha256')
            elif of_games.get(file, want) != want:
                bad.append(f'{where}: its picture {file} is named as a game\'s')
    return bad


def main():
    args = sys.argv[1:]
    write = bool(args) and args[0] == '--write'
    root = pathlib.Path(((args[1:] if write else args) or ['.'])[0])
    try:
        s = settings.Settings(root)
    except settings.Refused as e:
        sys.exit(f'check_catalog: {e}')
    built_in_path, live_path = s.built_in, s.list
    one = built_in_path.resolve() == live_path.resolve()
    if write and one:
        sys.exit(f'check_catalog: {built_in_path} is the live list itself: nothing to write')
    if write:
        built_in_path.write_text(catalog_latest.strip(live_path.read_text()), newline='\n')
        print(f'check_catalog: {built_in_path} written from {live_path}, less its latest entries')
    built_in = json.loads(built_in_path.read_text() if not one else catalog_latest.strip(live_path.read_text()))
    live_full = json.loads(live_path.read_text())
    live = json.loads(catalog_latest.strip(live_path.read_text()))
    bad = []
    if any('latest' in g for g in live.get('games', [])) or 'launcher' in live:
        bad.append(f'{live_path}: a latest entry is not on a line of its own as catalog_latest.py writes it')
    if any('latest' in g for g in built_in.get('games', [])) or 'launcher' in built_in:
        bad.append(f'{built_in_path}: it carries latest entries: run check_catalog.py --write')
    rev_b, rev_l = built_in.get('revision', 0), live_full.get('revision', 0)
    same = {k: v for k, v in built_in.items() if k != 'revision'} == {k: v for k, v in live.items() if k != 'revision'}
    if not same or rev_b > rev_l or rev_b < rev_l - 1:
        bad.append(f'the built-in catalog (revision {rev_b}) is not the live one (revision {rev_l}) less its latest '
                   f'entries: run check_catalog.py --write (after publish_catalog.py has written its art sums) and '
                   f'commit it')
    # A launcher leaves out a game whose assets lack {tag} on any system; other names go in "files", each a plain name with {version} or {tag}.
    for name, cat in (('live', live), ('built-in', built_in)):
        for g in cat.get('games', []):
            assets = g.get('assets') or {}
            for p in ('windows', 'mac', 'linux'):
                if '{tag}' not in str(assets.get(p, '')):
                    bad.append(f'{name}: {g.get("key")}: assets {p} has no {{tag}}: a launcher would drop '
                               f'the game; put new names in "files"')
            files = g.get('files')
            if files is None:
                continue
            for p in ('windows', 'mac', 'linux', 'windows_setup'):
                n = files.get(p) if isinstance(files, dict) else None
                if n is None and p == 'windows_setup':
                    continue
                if (not isinstance(n, str) or not n or len(n) > 128 or '..' in n or any(c in n for c in '/\\:')
                        or any(ord(c) < 32 for c in n) or ('{version}' not in n and '{tag}' not in n)):
                    bad.append(f'{name}: {g.get("key")}: files {p} is not a plain file name with {{version}} or {{tag}}')
    for name, cat in (('live', live), ('built-in', built_in)):  # the switch (catalog_switch.py): off means no sources at all
        for g in cat.get('games', []):
            sw = g.get('downloads')
            if sw is not None and not isinstance(sw, bool):
                bad.append(f'{name}: {g.get("key")}: "downloads" is not true or false')
            elif sw is False and ('original' in g or 'compact' in g):
                bad.append(f'{name}: {g.get("key")}: "downloads" is off but the entry lists sources: run catalog_switch.py')
            elif sw is True and not (g.get('original') or g.get('compact')):
                bad.append(f'{name}: {g.get("key")}: "downloads" is on but the entry lists no sources: run catalog_switch.py')
    for name, cat in (('live', live), ('built-in', built_in)):  # BT-138: a home's downloads, {repo}, {tag} and {name} once each
        for h in cat.get('homes', []):
            d = h.get('downloads')
            if d is None:
                continue
            host = d[len('https://'):].split('/', 1)[0] if isinstance(d, str) and d.startswith('https://') else ''
            if (not host or any(not (c.isalnum() or c in '-.') for c in host) or '.' not in host or '..' in d or ' ' in d
                    or '\\' in d or any(d.count(m) != 1 for m in ('{repo}', '{tag}', '{name}'))):
                bad.append(f'{name}: homes {h.get("key")}: downloads {d!r} is not https:// and a plain host with {{repo}}, '
                           f'{{tag}} and {{name}} once each')
    if 'banner' in (live_full.get('launcher') or {}):
        bad += banner_faults(live_full['launcher']['banner'], live_full.get('games', []), s.list_art)
    carried = s.art
    for g in built_in.get('games', []):
        for field in ART:
            name = g.get(field)
            if not name:
                continue
            f = carried / name
            if not f.is_file():
                bad.append(f'{g.get("key")}: its {field} {name} is not in {carried}: copy it from {s.list_art}')
                continue
            want = g.get(field + '_sha256')
            if want and hashlib.sha256(f.read_bytes()).hexdigest() != want:
                bad.append(f'{g.get("key")}: {carried / name} is not the catalog\'s {field}_sha256: copy it from {s.list_art}')
    if bad:
        for b in bad:
            print(f'check_catalog: {b}', file=sys.stderr)
        sys.exit(1)
    print(f'check_catalog: the built-in catalog is the live one less its latest entries (revision {rev_b}, live '
          f'{rev_l}), its covers and banners shipped')


if __name__ == '__main__':
    main()
