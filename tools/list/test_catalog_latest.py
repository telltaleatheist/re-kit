#!/usr/bin/env python3
"""catalog_latest.py's tests (BT-97): the newest release written in for a game and the launcher, on one line each,
the rest of the text kept; drafts, prereleases and other tags passed over; a SHA256SUMS signed by another key, or a
file with no line in it, refused; strip() giving back the text; the live check (--live) naming a lagging game, a hand-edited sum, a missing entry and
a catalog signed by another key, notes edited later said only; check_catalog's rule for the built-in copy.
Run: python3 -I -m unittest discover -s tools/list -p 'test_catalog_latest.py'"""
import hashlib
import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'package'))
import catalog_latest  # noqa: E402
import made_up  # noqa: E402
import settings  # noqa: E402
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey  # noqa: E402
from cryptography.hazmat.primitives import serialization  # noqa: E402

CATALOG = '''{
  "catalog": 1,
  "revision": 7,
  "homes": [
    {"key": "gh", "releases": "https://api.github.com/repos/your_name/{repo}/releases?per_page={count}", "order": 1}
  ],
  "catalog_sources": [
    "https://example.invalid/catalog.json"
  ],
  "families": [
    {"key": "ex", "name": "Example", "order": 1}
  ],
  "games": [
    {
      "key": "chr", "family": "ex", "order": 1, "state": "released",
      "repo": "kite-re", "tag_prefix": "chr-v",
      "assets": {"windows": "X-{tag}.zip", "mac": "X-{tag}.dmg", "linux": "X-{tag}.AppImage"},
      "needs": [], "min_launcher": "1.5.2"
    },
    {
      "key": "soon", "family": "ex", "order": 2, "state": "coming_soon",
      "repo": "soon-re", "tag_prefix": "soon-v",
      "assets": {"windows": "X-{tag}.zip", "mac": "X-{tag}.dmg", "linux": "X-{tag}.AppImage"},
      "needs": [], "min_launcher": "1.5.2"
    }
  ]
}
'''


def public(key):
    return key.public_key().public_bytes(serialization.Encoding.Raw, serialization.PublicFormat.Raw).hex()


class Latest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self.tmp.name)
        self.key, self.other = Ed25519PrivateKey.generate(), Ed25519PrivateKey.generate()
        os.environ['EXAMPLE_RELEASES_STANDIN'] = str(self.dir)
        self.lists = {}
        self.family = made_up.repo(self.dir / 'family', {'self_stems': ['Example-Launcher-', 'Old-Example-']}, {'built_in_list': 'src/games.json'})
        catalog_latest.use(settings.Settings(self.family))

    def tearDown(self):
        os.environ.pop('EXAMPLE_RELEASES_STANDIN', None)
        self.tmp.cleanup()

    def release(self, repo, tag, files, signer=None, unlisted=(), draft=False, prerelease=False, body='Notes "quoted".\n- a'):
        """A release in the stand-in: its files, SHA256SUMS over all but `unlisted`, signed by `signer`."""
        d = self.dir / repo / tag
        d.mkdir(parents=True, exist_ok=True)
        assets, sums = [], ''
        for name, data in files.items():
            (d / name).write_bytes(data)
            assets.append({'name': name, 'size': len(data), 'browser_download_url': (d / name).as_uri()})
            if name not in unlisted:
                sums += f'{hashlib.sha256(data).hexdigest()}  {name}\n'
        (d / 'SHA256SUMS').write_text(sums)
        (d / 'SHA256SUMS.sig').write_text((signer or self.key).sign(sums.encode()).hex() + '\n')
        for n in ('SHA256SUMS', 'SHA256SUMS.sig'):
            assets.append({'name': n, 'size': (d / n).stat().st_size, 'browser_download_url': (d / n).as_uri()})
        self.lists.setdefault(repo, []).append({'tag_name': tag, 'body': body, 'draft': draft, 'prerelease': prerelease, 'assets': assets})
        (self.dir / f'{repo}.json').write_text(json.dumps(self.lists[repo]))

    def apply(self, text=CATALOG):
        return catalog_latest.apply(text, [public(self.key)])

    def test_written_newest_one_line_each(self):
        self.release('kite-re', 'chr-v1.9.0', {'R-1.9.0-win64.zip': b'old'})
        self.release('kite-re', 'chr-v1.10.0', {'R-1.10.0-win64.zip': b'new win', 'R-1.10.0-mac.dmg': b'new mac',
                                                   'R-1.10.0-mac.dmg.sha256': b'sum'}, unlisted=('R-1.10.0-mac.dmg.sha256',))
        self.release('kite-re', 'chr-v1.11.0', {'R-1.11.0-win64.zip': b'draft'}, draft=True)
        self.release('kite-re', 'chr-v1.12.0', {'R-1.12.0-win64.zip': b'pre'}, prerelease=True)
        self.release('kite-re', 'other-v9.0.0', {'X.zip': b'x'})
        self.release('example-launcher', 'v2.6.0', {'Example-Launcher-v2.6.0-win64.zip': b'launcher'})
        text, said = self.apply()
        doc = json.loads(text)
        chr_ = doc['games'][0]['latest']
        self.assertEqual(chr_['tag'], 'chr-v1.10.0')
        self.assertEqual(chr_['notes'], 'Notes "quoted".\n- a')
        self.assertEqual([f['name'] for f in chr_['files']], ['R-1.10.0-mac.dmg', 'R-1.10.0-win64.zip'])
        self.assertEqual(chr_['files'][1], {'name': 'R-1.10.0-win64.zip', 'size': 7, 'sha256': hashlib.sha256(b'new win').hexdigest()})
        self.assertNotIn('latest', doc['games'][1])  # coming soon: none
        self.assertEqual(doc['launcher']['latest']['tag'], 'v2.6.0')
        self.assertEqual(said, ['chr: latest chr-v1.10.0', 'launcher: latest v2.6.0'])
        self.assertEqual(catalog_latest.strip(text), CATALOG)  # only the two lines added
        self.assertEqual(len(text.splitlines()), len(CATALOG.splitlines()) + 2)
        again, said2 = self.apply(text)
        self.assertEqual((again, said2), (text, []))  # nothing new: the same text, nothing said
        self.assertIn('"revision": 8', catalog_latest.raise_revision(text))

    def test_unpacked_sizes(self):
        """BT-269: each file a launcher takes says its unpacked size, its twin by sum too; known once, not looked into again."""
        import io
        import zipfile
        buf = io.BytesIO()
        with zipfile.ZipFile(buf, 'w', zipfile.ZIP_DEFLATED) as z:
            z.writestr('R/', b'')
            z.writestr('R/game.bin', b'0' * 50000)
            z.writestr('R/read me.txt', b'hello')
        data = buf.getvalue()
        names = ('X-chr-v1.0.0.zip', 'Twin.zip', 'Portable.zip')
        self.release('kite-re', 'chr-v1.0.0', {names[0]: data, names[1]: data, names[2]: b'not a zip', 'S-Setup.exe': b's'})
        text, said = self.apply()
        sizes = {f['name']: f.get('unpacked') for f in json.loads(text)['games'][0]['latest']['files']}
        self.assertEqual(sizes, {names[0]: 50005, names[1]: 50005, names[2]: None, 'S-Setup.exe': None})
        self.assertEqual(said, ['chr: latest chr-v1.0.0'])
        self.assertEqual(catalog_latest.lags(json.loads(text), [public(self.key)]), ([], []))
        (self.dir / 'kite-re' / 'chr-v1.0.0' / names[0]).unlink()  # the list knows it: not fetched again
        self.assertEqual(self.apply(text), (text, []))
        with self.assertRaisesRegex(catalog_latest.Refused, 'chr chr-v1.0.0: '):  # a list without it: it is asked for
            self.apply()
        hand = self.dir / 'at hand' / 'below'
        hand.mkdir(parents=True)
        (hand / 'another name').write_bytes(data)
        (hand / 'same size').write_bytes(b'x' * len(data))
        os.environ['EXAMPLE_RELEASE_FILES'] = str(self.dir / 'at hand')
        self.addCleanup(os.environ.pop, 'EXAMPLE_RELEASE_FILES', None)
        self.assertEqual(self.apply()[0], text)
        old = text.replace(', "unpacked": 50005', '')
        self.assertNotEqual(old, text)
        self.assertEqual(catalog_latest.lags(json.loads(old), [public(self.key)]), ([], [f'chr: no unpacked size for {names[0]}']))
        self.assertEqual(self.apply(old), (text, ['chr: latest chr-v1.0.0']))
        self.release('kite-re', 'chr-v1.0.1', {'X-chr-v1.0.1.zip': b'no zip'})  # one that can't be read: nothing written
        with self.assertRaisesRegex(catalog_latest.Refused, 'X-chr-v1.0.1.zip'):
            self.apply(text)

    def test_unpacked_from_a_mac_image(self):
        """What the launcher copies off a .dmg: the app, or the one folder with it; never what lies beside."""
        import unpacked
        app = [('B.app/Contents/MacOS/b', 5), ('B.app/Contents/Info.plist', 2)]
        self.assertEqual(sum(s for _, s in unpacked.off_the_image(app + [('Read me.txt', 90), ('Applications', 13)])), 7)
        folder = [(f'Game/{n}', s) for n, s in app + [('Read me.txt', 90)]]
        self.assertEqual(sum(s for _, s in unpacked.off_the_image(folder + [('Read me.txt', 400)])), 97)
        for bad in ([('Read me.txt', 1)], folder + [('Other/C.app/c', 1)]):
            with self.assertRaises(unpacked.Unreadable):
                unpacked.off_the_image(bad)

    def test_the_pages_are_kept(self):
        """launcher.pages (the kit's tools/pages/pages.py writes them) stay, whatever is written beside them."""
        pages = [{'number': 14, 'launcher': '3.0.0', 'file': 'a-pages-14.zip', 'urls': ['https://example.invalid/a, b.zip']}]
        listed = CATALOG.replace('\n  "catalog_sources"', '\n  "launcher": ' + json.dumps({'pages': pages}) + ',\n  "catalog_sources"')
        text, said = self.apply(listed)  # no launcher released: nothing but them
        self.assertEqual((json.loads(text)['launcher'], said), ({'pages': pages}, []))
        self.release('example-launcher', 'v2.6.0', {'L.zip': b'l'})
        text, said = self.apply(text)
        self.assertEqual(said, ['launcher: latest v2.6.0'])
        self.assertEqual((json.loads(text)['launcher']['latest']['tag'], json.loads(text)['launcher']['pages']), ('v2.6.0', pages))
        self.assertEqual(self.apply(text), (text, []))
        self.assertEqual(catalog_latest.strip(text), CATALOG)  # never in the built-in copy

    def test_the_banner_is_kept(self):
        """launcher.banner, written by hand, stays too, with and without pages beside it."""
        banner = [{'key': 'kites', 'title': 'Kites, "and" more', 'link': 'https://example.invalid/a,b'}]
        for had in ({'banner': banner}, {'pages': [{'number': 14}], 'banner': banner}):
            text = CATALOG.replace('\n  "catalog_sources"', '\n  "launcher": ' + json.dumps(had) + ',\n  "catalog_sources"')
            self.release('example-launcher', 'v2.6.0', {'L.zip': b'l'})
            text, _ = self.apply(text)
            now = json.loads(text)['launcher']
            self.assertEqual((now.pop('latest')['tag'], now), ('v2.6.0', had))
            self.assertEqual(self.apply(text), (text, []))
            self.assertEqual(catalog_latest.strip(text), CATALOG)

    def test_refusals(self):
        self.release('example-launcher', 'v2.6.0', {'L.zip': b'l'})
        self.release('kite-re', 'chr-v1.0.0', {'R.zip': b'r'}, signer=self.other)
        with self.assertRaisesRegex(catalog_latest.Refused, 'does not check'):
            self.apply()
        self.lists.clear()
        self.release('example-launcher', 'v2.6.0', {'L.zip': b'l'})
        self.release('kite-re', 'chr-v1.0.1', {'R.zip': b'r', 'Extra.zip': b'e'}, unlisted=('Extra.zip',))
        with self.assertRaisesRegex(catalog_latest.Refused, 'Extra.zip has no line'):
            self.apply()
        self.lists.clear()
        self.release('example-launcher', 'v2.6.0', {'L.zip': b'l'})
        self.release('kite-re', 'chr-v1.0.2', {'R.zip': b'r', 'Gone.zip.sha256': b's'}, unlisted=('Gone.zip.sha256',))
        with self.assertRaisesRegex(catalog_latest.Refused, 'Gone.zip.sha256 has no line'):  # no Gone.zip beside it
            self.apply()

    def test_live_check(self):
        self.release('kite-re', 'chr-v1.0.0', {'R.zip': b'r'})
        self.release('example-launcher', 'v2.6.0', {'L.zip': b'l'})
        text, _ = self.apply()
        cat = self.dir / 'live.json'

        def publish(t, signer=None):
            cat.write_text(t)
            Path(str(cat) + '.sig').write_text((signer or self.key).sign(t.encode()).hex() + '\n')
            return catalog_latest.lags(catalog_latest.fetch_catalog(str(cat), [public(self.key)]), [public(self.key)])

        self.assertEqual(publish(text), ([], []))
        self.assertEqual(catalog_latest.live([str(cat)], [public(self.key)]), 0)
        self.release('kite-re', 'chr-v1.0.1', {'R.zip': b'r2'})  # a hotfix out, the catalog not run
        fails, _ = publish(text)
        self.assertEqual(fails, ['chr: lists chr-v1.0.0; the newest release is chr-v1.0.1'])
        self.assertEqual(catalog_latest.live([str(cat)], [public(self.key)]), 1)
        text2, _ = self.apply(text)
        self.assertEqual(publish(text2), ([], []))
        hand = text2.replace(hashlib.sha256(b'r2').hexdigest(), 'e' * 64)  # a hand-edited sum
        self.assertEqual(publish(hand)[0], ['chr: chr-v1.0.1 listed with other files, sizes or sums than the release has'])
        self.lists['kite-re'][-1]['body'] = 'Edited later.'
        (self.dir / 'kite-re.json').write_text(json.dumps(self.lists['kite-re']))
        self.assertEqual(publish(text2), ([], ['chr: chr-v1.0.1: its notes differ from the release page (edited since)']))
        self.assertEqual(publish(catalog_latest.strip(text2))[0], ['chr: no latest entry; the newest release is chr-v1.0.1',
                                                                  'launcher: no latest entry; the newest release is v2.6.0'])
        cat.write_text(text2)
        Path(str(cat) + '.sig').write_text(self.other.sign(text2.encode()).hex() + '\n')  # another key
        with self.assertRaisesRegex(catalog_latest.Refused, 'does not check'):
            catalog_latest.fetch_catalog(str(cat), [public(self.key)])
        self.assertEqual(catalog_latest.live([str(cat)], [public(self.key)]), 1)

    def test_next_launcher(self):
        """BT-206: the big release never becomes latest, goes under next only when offered, and is taken back by a publish."""
        needs = {'windows': '10.0.17763', 'mac': '13.0', 'linux': '2.35'}
        offer = {'offer': True, 'needs': needs}
        names = [f'Example-Launcher-v3.0.0-{n}' for n in catalog_latest.NEXT_FILES]
        extra = ['Example-Launcher-v3.0.0-windows-portable.zip', 'Example-Launcher-v3.0.0-linux.update', 'Example-Launcher-v3.0.0-files.txt']
        served = CATALOG.replace('"order": 1}\n  ],\n  "catalog_sources"', '"order": 1, "downloads": "https://github.com/o/{repo}/releases/download/{tag}/{name}"}\n  ],\n  "catalog_sources"')
        self.assertNotEqual(served, CATALOG)
        self.release('kite-re', 'chr-v1.0.0', {'R.zip': b'r'})
        for n in ('Example-Launcher-Setup-v2.7.0.exe', 'Old-Example-Setup-v2.7.0.exe', 'Example-Launcher-v2.7.0-mac.dmg', 'Example-Launcher-v2.7.0-win64.zip', 'Example-Launcher-v2.7.0-x86_64.AppImage'):
            self.assertTrue(catalog_latest.released_names({'assets': [{'name': n}]}), n)
        for n in names + extra:  # no launcher released before takes one of the new names
            self.assertFalse(catalog_latest.released_names({'assets': [{'name': n}]}), n)
        self.release('example-launcher', 'v2.7.0', {'Example-Launcher-v2.7.0-mac.dmg': b'step'})
        self.release('example-launcher', 'v3.0.0', {n: n.encode() for n in names + extra})
        apply = lambda text, o: catalog_latest.apply(text, [public(self.key)], o)
        text, said = apply(served, None)  # out, and not offered
        self.assertEqual((json.loads(text)['launcher']['latest']['tag'], 'next' in json.loads(text)['launcher']), ('v2.7.0', False))
        text, said = apply(text, offer)
        self.assertEqual(said, ['launcher: next v3.0.0'])
        got = json.loads(text)['launcher']
        self.assertEqual((got['latest']['tag'], got['next']['tag'], got['next']['needs'], 'repo' in got['next']), ('v2.7.0', 'v3.0.0', needs, False))
        self.assertEqual(sorted(f['name'] for f in got['next']['files']), sorted(names + extra))
        self.assertEqual(catalog_latest.strip(text), served)
        self.assertEqual(apply(text, offer), (text, []))
        doc = json.loads(text)
        self.assertEqual(catalog_latest.lags(doc, [public(self.key)], offer=offer), ([], []))
        self.assertEqual(catalog_latest.lags(doc, [public(self.key)])[0], ['launcher next: lists v3.0.0; catalog/launcher-next.json offers none'])  # taken back, not published
        doc['launcher']['next']['needs']['mac'] = '12.0'
        self.assertEqual(catalog_latest.lags(doc, [public(self.key)], offer=offer)[0], ['launcher next: v3.0.0 listed with another repo, needs, files, sizes or sums'])
        back, said = apply(text, None)  # taken back
        self.assertEqual((said, 'next' in json.loads(back)['launcher'], json.loads(back)['launcher']['latest']['tag']), (['launcher: next none: nothing offered'], False, 'v2.7.0'))
        self.release('other-launcher', 'v3.1.0', {n.replace('3.0.0', '3.1.0'): b'x' for n in names})  # its own repo, one release named
        got = json.loads(apply(served, {**offer, 'repo': 'other-launcher', 'tag': 'v3.1.0'})[0])['launcher']['next']
        self.assertEqual((got['tag'], got['repo']), ('v3.1.0', 'other-launcher'))
        files = json.loads(apply(served, {**offer, 'tag': 'v3.0.0', 'unpacked': {'mac-arm64.dmg': 300, 'windows.zip': 200}})[0])['launcher']['next']['files']  # installed sizes
        self.assertEqual({f['name']: f['unpacked'] for f in files if 'unpacked' in f}, {names[0].replace(catalog_latest.NEXT_FILES[0], 'mac-arm64.dmg'): 300, names[0].replace(catalog_latest.NEXT_FILES[0], 'windows.zip'): 200})
        one = {'keeps': 'a' * 64, 'whole': 'b' * 64}  # a small package, in its whole one's entry
        small = lambda tag, n: {**offer, 'tag': 'v3.0.0', 'small': {'tag': tag, 'files': {n: one}}}
        text, _ = apply(served, small('v3.0.0', 'linux.AppImage'))
        files = json.loads(text)['launcher']['next']['files']
        self.assertEqual({f['name']: f['small'] for f in files if 'small' in f}, {'Example-Launcher-v3.0.0-linux.AppImage': {'name': 'Example-Launcher-v3.0.0-linux.update', **one}})
        self.assertEqual(catalog_latest.lags(json.loads(text), [public(self.key)], offer=small('v3.0.0', 'linux.AppImage')), ([], []))
        with self.assertRaisesRegex(catalog_latest.Refused, 'small packages of v2.9.0, not v3.0.0'):
            apply(served, small('v2.9.0', 'linux.AppImage'))
        with self.assertRaisesRegex(catalog_latest.Refused, 'no Example-Launcher-v3.0.0-windows.update'):
            apply(served, small('v3.0.0', 'windows.zip'))
        with self.assertRaisesRegex(catalog_latest.Refused, 'no home names'):
            apply(CATALOG, offer)
        with self.assertRaisesRegex(catalog_latest.Refused, 'has no such release'):
            apply(served, {**offer, 'tag': 'v3.0.1'})
        self.release('example-launcher', 'v3.0.2', {n.replace('3.0.0', '3.0.2'): b'x' for n in names if 'mac-intel' not in n})
        with self.assertRaisesRegex(catalog_latest.Refused, 'v3.0.2: no mac-intel.dmg'):
            apply(served, offer)
        self.release('example-launcher', 'v3.0.3', {'Example-Launcher-v3.0.3-mac.dmg': b'step'})
        with self.assertRaisesRegex(catalog_latest.Refused, 'not newer than v3.0.3'):
            apply(served, {**offer, 'tag': 'v3.0.0'})

    def test_next_alone_and_a_latest_that_stays(self):
        """A family that never had a launcher with the old file names is offered its next one alone; one that has a latest can't lose it."""
        offer = {'offer': True, 'needs': {'windows': '10.0.17763', 'mac': '13.0', 'linux': '2.35'}}
        served = CATALOG.replace('"order": 1}\n  ],\n  "catalog_sources"', '"order": 1, "downloads": "https://github.com/o/{repo}/releases/download/{tag}/{name}"}\n  ],\n  "catalog_sources"')
        self.release('example-launcher', 'v1.0.0', {f'Example-Launcher-v1.0.0-{n}': b'n' for n in catalog_latest.NEXT_FILES})
        text, said = catalog_latest.apply(served, [public(self.key)], offer)
        self.assertEqual((said, sorted(json.loads(text)['launcher']), json.loads(text)['launcher']['next']['tag']), (['launcher: next v1.0.0'], ['next'], 'v1.0.0'))
        self.assertEqual(catalog_latest.apply(text, [public(self.key)], offer), (text, []))
        self.assertEqual(catalog_latest.lags(json.loads(text), [public(self.key)], offer=offer), ([], []))
        self.assertEqual(catalog_latest.strip(text), served)
        self.release('example-launcher', 'v0.9.0', {'Example-Launcher-v0.9.0-mac.dmg': b'old'})
        text, _ = catalog_latest.apply(served, [public(self.key)], offer)
        self.assertEqual({k: v['tag'] for k, v in json.loads(text)['launcher'].items()}, {'latest': 'v0.9.0', 'next': 'v1.0.0'})
        self.lists['example-launcher'].pop()  # out of the newest 40, or taken down
        (self.dir / 'example-launcher.json').write_text(json.dumps(self.lists['example-launcher']))
        for o in (offer, None):
            with self.assertRaisesRegex(catalog_latest.Refused, 'its latest, v0.9.0.* would lose it'):
                catalog_latest.apply(text, [public(self.key)], o)

    def test_next_offer_file(self):
        f = self.family / 'catalog' / 'launcher-next.json'
        self.assertIsNone(catalog_latest.read_offer())
        f.parent.mkdir()
        needs = {'windows': '10.0', 'mac': '13.0', 'linux': '2.35'}
        for text, want in (({'offer': True, 'needs': needs}, True), ({'offer': False, 'needs': needs}, False), ({'offer': True, 'needs': needs, 'unpacked': {'linux.AppImage': 5}}, True)):
            f.write_text(json.dumps(text))
            self.assertEqual(catalog_latest.read_offer() is not None, want)
        small = lambda **v: {'offer': True, 'needs': needs, 'small': {'tag': 'v3.0.0', 'files': {'linux.AppImage': {'keeps': 'a' * 64}}, **v}}
        f.write_text(json.dumps(small()))
        self.assertIsNotNone(catalog_latest.read_offer())
        for bad in (small(tag='3'), small(files={'linux': {'keeps': 'a' * 64}}), small(files={'linux.AppImage': {}}), small(files={'linux.AppImage': {'keeps': 'a'}}),
                    small(files={'linux.AppImage': {'keeps': 'a' * 64, 'name': 'x'}}), [], {}, {'offer': 'yes', 'needs': needs}, {'offer': True}, {'offer': True, 'needs': {'mac': '13.0'}}, {'offer': True, 'needs': {**needs, 'mac': 'Ventura'}},
                    {'offer': True, 'needs': needs, 'repo': 'other/x'}, {'offer': True, 'needs': needs, 'repo': 'a..b'}, {'offer': True, 'needs': needs, 'tag': 'latest'},
                    {'offer': True, 'needs': needs, 'unpacked': {'linux': 5}}, {'offer': True, 'needs': needs, 'unpacked': {'linux.AppImage': '5'}}):
            f.write_text(json.dumps(bad))
            with self.assertRaises(catalog_latest.Refused, msg=bad):
                catalog_latest.read_offer()

    def test_check_catalog_banner(self):
        """The banner's items: a good list passes, and each thing the launcher would leave out is named."""
        import hashlib
        import check_catalog
        (self.dir / 'a.png').write_bytes(b'a')
        sum_ = hashlib.sha256(b'a').hexdigest()
        pic = {'name': 'wide', 'file': 'a.png', 'sha256': sum_}
        good = {'key': 'kites', 'title': 'Kites', 'words': 'One line.', 'link': 'https://example.invalid/a?b=c', 'until': '2027-01-31', 'pictures': [pic]}
        faults = lambda items, games=(): check_catalog.banner_faults(items, games, self.dir)
        self.assertEqual(faults([good, {'key': 'calm', 'title': 'Words alone'}], [{'cover': 'a.png', 'cover_sha256': sum_}]), [])
        for change, said in (({'key': 'A b'}, 'no key'), ({'title': ''}, 'no title'), ({'title': 'x' * 101}, 'no title'), ({'words': 'a\nb'}, 'no title'), ({'links': []}, 'no launcher knows'),
                             ({'link': 'http://example.invalid/'}, 'its link'), ({'link': ''}, 'its link'), ({'link': 'https://a.invalid/a b'}, 'its link'), ({'link': 'https://me@a.invalid/'}, 'its link'),
                             ({'until': '31.1.2027'}, 'its until'), ({'until': None}, 'its until'), ({'pictures': pic}, 'its pictures'), ({'pictures': [pic, pic]}, 'its pictures'),
                             ({'pictures': [{**pic, 'file': '../a.png'}]}, 'plain .png'), ({'pictures': [{**pic, 'file': 'b.png'}]}, 'is not in'), ({'pictures': [{**pic, 'sha256': 'ab' * 32}]}, 'is not its sha256')):
            with self.subTest(change):
                bad = faults([{**good, **change}])
                self.assertEqual(len(bad), 1)
                self.assertIn(said, bad[0])
        self.assertIn('there twice', faults([good, good])[0])
        self.assertIn('at most 8', faults([{'key': f'n{i}', 'title': 'x'} for i in range(9)])[0])
        self.assertIn("a game's", faults([good], [{'cover': 'a.png', 'cover_sha256': 'cd' * 32}])[0])

    def test_check_catalog_rule(self):
        self.release('kite-re', 'chr-v1.0.0', {'R.zip': b'r'})
        self.release('example-launcher', 'v2.6.0', {'L.zip': b'l'})
        live, _ = self.apply()
        root = self.family
        (root / 'catalog').mkdir()
        (root / 'src').mkdir()
        (root / 'catalog' / 'games.json').write_text(catalog_latest.raise_revision(live))
        built_in = root / 'src' / 'games.json'
        tool = [sys.executable, '-I', str(Path(__file__).resolve().parent / 'check_catalog.py')]
        run = lambda *a: subprocess.run(tool + list(a), capture_output=True, text=True)
        built_in.write_text(live)  # carrying latest entries: refused
        self.assertIn('carries latest entries', run(str(root)).stderr)
        built_in.write_text(catalog_latest.strip(live))  # one revision behind, only latest changed: taken
        self.assertEqual(run(str(root)).returncode, 0)
        built_in.write_text(catalog_latest.strip(live).replace('"revision": 7', '"revision": 6'))  # two behind
        self.assertNotEqual(run(str(root)).returncode, 0)
        built_in.write_text(catalog_latest.strip(live).replace('"order": 2', '"order": 3'))  # another change
        self.assertNotEqual(run(str(root)).returncode, 0)
        good = '"order": 1}'
        for downloads, taken in (('https://github.com/o/{repo}/releases/download/{tag}/{name}', True),
                                 ('https://github.com/o/{repo}/releases/download/{tag}', False),
                                 ('http://github.com/o/{repo}/{tag}/{name}', False),
                                 ('https://github.com/o/{repo}/{tag}/{name}/{name}', False)):  # BT-138
            for f in (root / 'catalog' / 'games.json', built_in):
                f.write_text(catalog_latest.strip(live).replace(good, good[:-1] + f', "downloads": "{downloads}"}}'))
            r = run(str(root))
            self.assertEqual(r.returncode == 0, taken, downloads + ': ' + r.stderr)
            if not taken:
                self.assertIn('is not https:// and a plain host', r.stderr)
        (root / 'catalog' / 'games.json').write_text(catalog_latest.raise_revision(live))
        self.assertEqual(run('--write', str(root)).returncode, 0)
        self.assertEqual(built_in.read_text(), catalog_latest.strip(catalog_latest.raise_revision(live)))


if __name__ == '__main__':
    unittest.main()
