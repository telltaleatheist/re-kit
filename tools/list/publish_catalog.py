"""The games catalog signed and staged for the web (docs/make-a-launcher.md, 13). The list is packaging.json's "list"
(catalog/games.json), its art "list_art" (catalog/art):
every art a game names (badge, heading_badge, card) looked up in catalog/art, its SHA-256 written beside it in
catalog/games.json (badge_sha256 and so on; a stale one corrected, said) so the signature vouches for the art too,
a named art missing from catalog/art refused; then catalog/games.json signed (catalog/games.json.sig, committed beside it, so GitHub's raw copy and
a mirror's carry it), and <folder>/catalog.json, catalog.json.sig and art/ written for the site,
where the web server serves them as plain files. With <PREFIX>CATALOG_DEST set (an rsync destination), the folder is
copied there too; no address is kept in the repo.

Run in the family's repo:

    EXAMPLE_SIGNING_KEY=<key file> [EXAMPLE_ORIGINAL_SOURCES=<private sources file>] python3 -I extern/re-kit/tools/list/publish_catalog.py <folder>

A game's "downloads" switch is applied first (catalog_switch.py): <PREFIX>ORIGINAL_SOURCES is needed only when one was flipped.
Then each game's newest release and the launcher's are written in (catalog_latest.py, BT-97: gh signed in, each
release's SHA256SUMS checked against its .sig), the revision raised once when anything changed.
"""
import hashlib
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent / 'package')]
import settings  # noqa: E402
import catalog_switch  # noqa: E402
import catalog_latest  # noqa: E402
import sign  # noqa: E402


ART = ('badge', 'heading_badge', 'card', 'cover', 'banner')


def art_names(doc):
    """Every picture the list names."""
    return ({g[f] for g in doc['games'] for f in ART if g.get(f)} | {x['file'] for g in doc['games'] for x in g.get('screenshots', [])} |
            {p['file'] for b in (doc.get('launcher') or {}).get('banner', []) for p in b.get('pictures', [])})


def art_sums(cat, art_dir):
    """catalog/games.json's text with each art's sum filled in or corrected (in place, its layout kept)."""
    text = cat.read_text()
    games = json.loads(text).get('games', [])
    sums, changed = {}, []
    for g in games:
        for field in ART:
            name = g.get(field)
            if not name:
                continue
            f = art_dir / name
            if not f.is_file():
                sys.exit(f'{cat}: games ({g.get("key")}): its {field} {name} is not in {art_dir}: add it, or the launcher never fetches it')
            sums[(field, name)] = hashlib.sha256(f.read_bytes()).hexdigest()
    for (field, name), s in sums.items():
        pat = re.compile(r'(?<![A-Za-z_])("%s"\s*:\s*"%s")(\s*,\s*"%s_sha256"\s*:\s*"([^"]*)")?' % (field, re.escape(name), field))
        def put(m):
            if m.group(2) is None or m.group(3).lower() != s:
                changed.append(f'{field} {name}: ' + ('added' if m.group(2) is None else f'was {m.group(3)}'))
            return f'{m.group(1)}, "{field}_sha256": "{s}"'
        text = pat.sub(put, text)
    for g in games:  # the screenshots (2.5.0): each in catalog/art at its listed sum (whatever cut them)
        for s in g.get('screenshots', []):
            f = art_dir / str(s.get('file'))
            if not f.is_file() or hashlib.sha256(f.read_bytes()).hexdigest() != s.get('sha256'):
                sys.exit(f'{cat}: games ({g.get("key")}): screenshot {s.get("file")} is not in {art_dir} at its sha256')
    for g in json.loads(text).get('games', []):  # what will be signed says exactly that
        for field in ART:
            if g.get(field) and g.get(field + '_sha256') != sums[(field, g[field])]:
                sys.exit(f'{cat}: games ({g.get("key")}): {field}_sha256 could not be written')
    if changed:
        cat.write_text(text, newline='\n')
        for c in changed:
            print(f'{cat}: {c}')
    return text.encode()


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    try:
        s = settings.Settings()
    except settings.Refused as e:
        sys.exit(f'publish_catalog: {e}')
    catalog_latest.use(s)
    cat = s.list
    doc = json.loads(cat.read_bytes())  # a broken catalog is never signed
    if doc.get('catalog') != 1 or not isinstance(doc.get('games'), list):
        sys.exit(f'{cat}: not a catalog')
    before = cat.read_text()  # each game's switch applied first (catalog_switch.py): sources in or out, the revision raised
    switched, notes = catalog_switch.apply(before, os.environ.get(s.var('ORIGINAL_SOURCES')), s.var('ORIGINAL_SOURCES'))
    if switched != before:
        cat.write_text(switched, newline='\n')
        doc = json.loads(switched)
    for n in notes:
        print(f'catalog_switch: {n}')
    now = cat.read_text()  # each game's newest release, and the launcher's (catalog_latest.py, BT-97)
    try:
        latest, said = catalog_latest.apply(now, s.keys, catalog_latest.read_offer())
    except catalog_latest.Refused as e:
        sys.exit(f'catalog_latest: {e}: nothing signed')
    for n in said:
        print(f'catalog_latest: {n}')
    if said:
        cat.write_text(latest if switched != before else catalog_latest.raise_revision(latest), newline='\n')  # one raise a publish
    text = art_sums(cat, s.list_art)
    ks = sign.keys()
    sign.sign_file(cat, ks)
    out = pathlib.Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    (out / 'catalog.json').write_bytes(text)
    shutil.copyfile(str(cat) + '.sig', out / 'catalog.json.sig')
    if s.list_art == s.art:  # the launcher's own folder has more in it than the list names
        (out / 'art').mkdir(exist_ok=True)
        for name in sorted(art_names(json.loads(text))):
            shutil.copyfile(s.list_art / name, out / 'art' / name)
    elif s.list_art.is_dir():
        shutil.copytree(s.list_art, out / 'art', dirs_exist_ok=True)
    for k in ks:
        if not sign.check(out / 'catalog.json', [sign.public_hex(k)]):
            sys.exit('the signature just written does not check')
    print(f'{cat}.sig written (commit it with games.json and its art sums); {out}: catalog.json, catalog.json.sig, art/ (revision {json.loads(text).get("revision")})')
    dest = os.environ.get(s.var('CATALOG_DEST'))
    if dest:
        subprocess.run(['rsync', '-a', str(out) + '/', dest], check=True)
        print(f'copied to {s.var("CATALOG_DEST")}')


if __name__ == '__main__':
    main()
