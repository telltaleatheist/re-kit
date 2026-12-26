#!/usr/bin/env python3
"""pages.py's tests: a made-up launcher's repo, its releases, site and mirror stand in; nothing leaves this computer.
Run: python3 -I tools/pages/test_pages.py [<test> ...]"""
import contextlib
import hashlib
import io
import json
import os
import pathlib
import sys
import tempfile
import unittest
import zipfile
from unittest import mock

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1] / 'package'))
import made_up  # noqa: E402
import pages  # noqa: E402

SIGN = '''import hashlib, pathlib
def keys(repo): return ["good"]
def one(data, k): return hashlib.sha512(k.encode() + data).hexdigest()
def sign_file(path, ks):
    pathlib.Path(str(path) + ".sig").write_text("".join(one(pathlib.Path(path).read_bytes(), k) + "\\n" for k in ks))
    return str(path) + ".sig"
def check(path, publics):
    lines = pathlib.Path(str(path) + ".sig").read_text().split()
    return next((k for k in publics if one(pathlib.Path(path).read_bytes(), k) in lines), None)
'''
LIST = '''{
  "catalog": 1,
  "revision": 7,
  "launcher": {"latest": {"tag": "v3.0.0"}, "next": {"tag": "v4.0.0"}},
  "families": [
    {"key": "one"}
  ]
}
'''
NAMES = 'play\nquit\nstore_set\n'


class World(unittest.TestCase):
    def setUp(self):
        t = tempfile.TemporaryDirectory()
        self.addCleanup(t.cleanup)
        self.root = pathlib.Path(t.name)
        for d in ('repo/catalog', 'site', 'launchers', 'out'):
            (self.root / d).mkdir(parents=True)
        self.repo = self.root / 'repo'
        (self.root / 'sign.py').write_text(SIGN)
        sources = made_up.settings.read(made_up.STARTER / 'family.json')['sources']
        made_up.repo(self.repo, {'sources': {**sources, 'keys': ['good']}})
        (self.repo / 'catalog/games.json').write_text(LIST)
        self.write_store({'pages': 'zephyr', 'repo': 'someone/zephyr', 'tag': 'launcher-pages',
                          'addresses': ['https://site.invalid/pages/{file}', 'https://hub.invalid/{file}', 'https://mirror.invalid/{file}'],
                          'programs': {'windows': 'zephyr.exe', 'mac-arm64': 'Zephyr.app/Contents/MacOS/zephyr', 'linux': 'zephyr*'}, 'downloads': {'linux': 'Zephyr-{tag}.zip'},
                          'launchers': [{'version': '3.0.0', 'number': 13, 'launcher': '3.0.0', 'interface': 1}], 'packages': []})
        self.release = {'prerelease': True, 'draft': False, 'immutable': False, 'assets': []}
        self.parents, self.hub, self.synced, self.calls = [], {}, False, []
        self.wrong = {}  # by address: what it gives instead
        for name, to in (('sign_tool', lambda: pages.tool(self.root / 'sign.py')), ('gh', self.gh), ('fetch', self.fetch), ('WAIT_FOR_MIRROR', 0)):
            p = mock.patch.object(pages, name, to)
            p.start(), self.addCleanup(p.stop)
        sync = f'"{pathlib.Path(sys.executable).as_posix()}" -c "open({str(self.root / "synced")!r}, chr(119)).close()"' if os.name != 'nt' else f'"{pathlib.Path(sys.executable).as_posix()}" -c pass'
        p = mock.patch.dict(os.environ, {'PAGES_SITE_DEST': str(self.root / 'site'), 'PAGES_MIRROR_SYNC': sync})
        p.start(), self.addCleanup(p.stop)

    # ---- what stands in ----
    def gh(self, *a):
        self.calls.append(a)
        if a[0] == 'release':
            for f in a[3:a.index('--repo')]:
                self.hub[pathlib.Path(f).name] = pathlib.Path(f).read_bytes()
            return ''
        if '/releases/tags/' in a[1]:
            return json.dumps(self.release)
        if '/git/ref/tags/' in a[1]:
            return json.dumps({'object': {'type': 'tag', 'sha': 'aaa'}})
        if '/git/tags/aaa' in a[1]:
            return json.dumps({'object': {'type': 'commit', 'sha': 'bbb'}})
        return json.dumps({'parents': self.parents})

    def fetch(self, url):
        if url in self.wrong:
            return self.wrong[url]
        host, name = url.split('/')[2], url.split('/')[-1]
        at = self.root / 'site' / name
        if host == 'site.invalid' and at.is_file():
            return at.read_bytes()
        if host != 'site.invalid' and name in self.hub:
            return self.hub[name]
        raise OSError('404')

    # ---- a hand at the tool ----
    def write_store(self, d):
        (self.repo / 'catalog/pages.json').write_text(json.dumps(d))

    def store(self):
        return json.loads((self.repo / 'catalog/pages.json').read_text())

    def list(self):
        return json.loads((self.repo / 'catalog/games.json').read_text())

    def run_it(self, *a):
        out = io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
            code = pages.main(['--repo', str(self.repo), *map(str, a)])
        self.said = out.getvalue()
        return code

    def folder(self, number=14, launcher='3.0.0', more=None):
        at = pathlib.Path(tempfile.mkdtemp(dir=self.root))
        files = {'page.json': json.dumps({'interface': 1, 'start': 'index.html', 'questions': 'questions.css', 'pages': 'zephyr', 'number': number, 'launcher': launcher}),
                 'index.html': '<!doctype html><!-- <script>old()</script> --><script src="js/a.js"></script><button>PLAY</button>',
                 'js/a.js': f'/* {number} */ launcher.ask("play", {{game: "one"}});', 'questions.css': 'p { color: #fff }', **(more or {})}
        for n, t in files.items():
            if t is not None:
                (at / n).parent.mkdir(parents=True, exist_ok=True)
                (at / n).write_bytes(t if isinstance(t, bytes) else t.encode())
        return at

    def pack(self, number=14, launcher='3.0.0', more=None):
        self.assertEqual(self.run_it('pack', self.folder(number, launcher, more), '--out', self.root / 'out'), 0, self.said)
        return self.root / 'out' / f'zephyr-pages-{number}.zip'

    def checked(self, z, *versions, systems=('windows', 'mac-arm64', 'linux')):
        note = pages.read_beside(z, z.read_bytes())
        note['checks'] = {s: {v: 'today' for v in versions} for s in systems}
        pages.beside(z).write_text(json.dumps(note))
        self.assertEqual(self.run_it('sign', z), 0, self.said)

    def put_out(self, number, launcher='3.0.0', versions=('3.0.0',)):
        z = self.pack(number, launcher)
        self.checked(z, *versions)
        self.assertEqual(self.run_it('publish', z), 0, self.said)
        return z

    def refused(self, words, *a):
        before = (self.repo / 'catalog/pages.json').read_bytes(), (self.repo / 'catalog/games.json').read_bytes(), sorted(self.hub), sorted(os.listdir(self.root / 'site'))
        self.assertEqual(self.run_it(*a), 1, self.said)
        self.assertIn(words, self.said)
        after = (self.repo / 'catalog/pages.json').read_bytes(), (self.repo / 'catalog/games.json').read_bytes(), sorted(self.hub), sorted(os.listdir(self.root / 'site'))
        self.assertEqual(before, after)

    # ---- pack ----
    def test_pack_gives_the_same_bytes(self):
        one = self.pack().read_bytes()
        self.assertEqual(hashlib.sha256(one).hexdigest(), hashlib.sha256(pages.make_zip(dict(reversed(pages.read_zip(self.root / 'out/zephyr-pages-14.zip')[1].items())))).hexdigest())
        self.assertEqual(self.run_it('pack', self.folder(), '--out', self.root / 'again'), 0)
        self.assertEqual(one, (self.root / 'again/zephyr-pages-14.zip').read_bytes())
        self.refused('there already, with other pages', 'pack', self.folder(more={'b.txt': 'x'}), '--out', self.root / 'out')
        self.refused('the newest that is out is 13', 'pack', self.folder(13))

    def test_pack_makes_what_the_launcher_reads(self):
        """The very bytes of launcher/tests/pages/from-pages-py.zip, which the launcher's own reader is tested with."""
        made = self.pack(more={'fonts/a.txt': 'a license'}).read_bytes()
        kept = pathlib.Path(__file__).resolve().parents[2] / 'launcher/tests/pages/from-pages-py.zip'
        if os.environ.get('PAGES_WRITE_KEPT'):
            kept.write_bytes(made)
        self.assertEqual(made, kept.read_bytes())

    def test_pack_refuses(self):
        for words, more in (
                ("b.exe: a type", {'b.exe': 'x'}), ('.b.js: a name', {'.b.js': 'x'}), ('a b.txt: a name', {'a b.txt': 'x'}), ('names index.html', {'index.html': None}), ('names questions.css', {'questions.css': None}),
                ('index.html:2: a script written in the page', {'index.html': '<p>\n<script>go()</script>'}), ('a script written in the page', {'index.html': '<button onclick="go()">x</button>'}),
                ('index.html:1: nothing is loaded from the web', {'index.html': '<img src=//a.invalid/x.png>'}), ('questions.css:1: nothing', {'questions.css': 'p { background: url("https://a.invalid/x.png") }'}),
                ('js/a.js:2: nothing', {'js/a.js': '\nfetch("https://a.invalid")'}), ("page.json can't be read", {'page.json': '{'}), ('"pages" is', {'page.json': '{"interface": 1, "number": 14, "launcher": "3.0.0", "pages": "other"}'}),
                ('is not a version', {'page.json': '{"interface": 1, "number": 14, "launcher": "3.0.0-dev", "pages": "zephyr"}'}), ('"number"', {'page.json': '{"interface": 1, "number": true, "launcher": "3.0.0", "pages": "zephyr"}'}),
                ('301 files', {f'f{i}.txt': 'x' for i in range(297)}), ('more than 10 MB', {'big.wav': b'x' * (10 << 20)}), ("isn't UTF-8", {'js/a.js': b'\xff'})):
            with self.subTest(words):
                self.refused(words, 'pack', self.folder(more=more), '--out', self.root / 'no')
        self.assertFalse((self.root / 'no').exists())
        self.pack(more={'a.svg': '<svg xmlns="http://www.w3.org/2000/svg"/>', 'js/b.js': 'document.createElementNS("http://www.w3.org/2000/svg", "g");'})  # a name, not an address

    # ---- check ----
    def launcher_says(self, answers):
        """answers: by version: (exit code, its last line)."""
        def run(program, args, home):
            v = pathlib.Path(program).relative_to(self.root / 'launchers').parts[0]
            self.calls.append((v, args[0]))
            if args == ['--names']:
                return 0, NAMES
            code, last = answers[v]
            return code, f'pages\nsha256 {hashlib.sha256(pathlib.Path(args[0]).read_bytes()).hexdigest()}\n{last}\n'
        return mock.patch.object(pages, 'run_launcher', run)

    def have_launcher(self, *versions):
        for v in versions:
            (self.root / 'launchers' / v / 'linux/in').mkdir(parents=True)
            (self.root / 'launchers' / v / 'linux/in/zephyr').write_text('x')

    def test_check_runs_the_oldest_and_the_newest_that_show_it(self):
        d = self.store()
        d['launchers'] += [{'version': v, 'number': n, 'launcher': '3.0.0', 'interface': 1} for v, n in (('3.0.1', 13), ('3.0.2', 13), ('3.1.0', 20))]
        self.write_store(d), self.have_launcher('3.0.0', '3.0.2')
        z = self.pack(21)
        d['launchers'][-1]['launcher'] = '3.1.0'  # its own pages name it, so it shows no package for 3.0.0
        self.write_store(d)
        with self.launcher_says({'3.0.0': (0, 'good'), '3.0.2': (1, 'not good')}):
            self.refused('not good in 3.0.2 on linux', 'check', z, '--launchers', self.root / 'launchers', '--system', 'linux')
        self.assertEqual(sorted({v for v, _ in self.calls}), ['3.0.0', '3.0.2'])
        self.assertEqual(list(json.loads(pages.beside(z).read_text())['checks']['linux']), ['3.0.0'])
        with self.launcher_says({'3.0.0': (0, 'good'), '3.0.2': (0, 'good')}):
            self.assertEqual(self.run_it('check', z, '--launchers', self.root / 'launchers', '--system', 'linux'), 0, self.said)
        self.assertEqual(sorted(json.loads(pages.beside(z).read_text())['checks']['linux']), ['3.0.0', '3.0.2'])
        # An action this launcher hasn't got, though the page asks for it only later.
        z = self.pack(22, more={'js/later.js': "x.onclick = () => launcher.ask('fly', {});"})
        with self.launcher_says({'3.0.0': (0, 'good'), '3.0.2': (0, 'good')}):
            self.refused('has no action fly', 'check', z, '--launchers', self.root / 'launchers', '--system', 'linux')

    @unittest.skipIf(os.name == 'nt', 'a stand-in program is a script here')
    def test_check_with_a_launcher_fetched_from_its_release(self):
        program = f'#!{sys.executable}\nimport os, sys, hashlib\nif sys.argv[2] == "--names": print({NAMES!r})\nelse: print("home", os.environ["HOME"]), print("sha256", hashlib.sha256(open(sys.argv[2], "rb").read()).hexdigest()), print("good")\n'
        b = io.BytesIO()
        with zipfile.ZipFile(b, 'w') as z:
            z.writestr('Zephyr/zephyr', program)
        sums = self.root / 'SHA256SUMS'
        sums.write_text(f'{hashlib.sha256(b.getvalue()).hexdigest()}  Zephyr-v3.0.0.zip\n')
        self.hub.update({'Zephyr-v3.0.0.zip': b.getvalue(), 'SHA256SUMS': sums.read_bytes(), 'SHA256SUMS.sig': b'0' * 128})
        z, run = self.pack(), pages.run_launcher
        def executable(program, *a):
            os.chmod(program, 0o755)  # a zip has lost it
            return run(program, *a)
        with mock.patch.object(pages, 'run_launcher', executable):
            self.refused('SHA256SUMS.sig is not good', 'check', z, '--launchers', self.root / 'launchers', '--system', 'linux')
            (self.root / 'sign').mkdir()
            pages.sign_tool().sign_file(sums, ['good'])
            self.hub['SHA256SUMS.sig'] = pathlib.Path(str(sums) + '.sig').read_bytes()
            self.assertEqual(self.run_it('check', z, '--launchers', self.root / 'launchers', '--system', 'linux'), 0, self.said)
        self.assertNotIn(f'home {os.environ.get("HOME")}\n', self.said)
        self.assertTrue((self.root / 'launchers/3.0.0/linux/Zephyr/zephyr').is_file())

    # ---- publish ----
    def test_publish_puts_it_out_and_then_in_the_list(self):
        z = self.pack()
        self.checked(z, '3.0.0')
        self.assertEqual(self.run_it('publish', z, '--dry-run'), 0, self.said)
        self.assertIn('3.0.0   pages 14 (this package)', self.said)
        self.assertEqual((os.listdir(self.root / 'site'), self.hub, self.list()['revision']), ([], {}, 7))
        self.assertEqual(self.run_it('publish', z), 0, self.said)
        doc = self.list()
        self.assertEqual((doc['revision'], doc['launcher']['latest'], doc['launcher']['next']), (8, {'tag': 'v3.0.0'}, {'tag': 'v4.0.0'}))
        e, = doc['launcher']['pages']
        self.assertEqual(sorted(e), ['file', 'launcher', 'number', 'sha256', 'sig', 'size', 'urls'])
        self.assertEqual((e['number'], e['launcher'], e['file'], e['size'], e['sha256']), (14, '3.0.0', 'zephyr-pages-14.zip', z.stat().st_size, hashlib.sha256(z.read_bytes()).hexdigest()))
        self.assertEqual(e['urls'][0], 'https://site.invalid/pages/zephyr-pages-14.zip')
        self.assertTrue(len(e['sig']) == 1 and len(e['sig'][0]) == 128)
        self.assertEqual(sorted(self.hub), ['zephyr-pages-14.zip', 'zephyr-pages-14.zip.sig'])
        self.refused('needs a higher number', 'publish', z)
        self.put_out(15)
        self.assertEqual([p['number'] for p in self.list()['launcher']['pages']], [15])

    def test_publish_refuses(self):
        z = self.pack()
        self.refused('no good check on windows with launcher 3.0.0', 'publish', z)
        self.checked(z, '3.0.0', systems=('windows', 'mac-intel'))
        self.refused('no good check on linux', 'publish', z)
        self.checked(z, '3.0.0')
        pathlib.Path(str(z) + '.sig').write_text('0' * 128)
        self.refused('not signed with a key', 'publish', z)
        self.checked(z, '3.0.0')
        for change, words in (({'prerelease': False}, "isn't a prerelease"), ({'draft': True}, "isn't a prerelease"), ({'immutable': True}, 'is immutable')):
            self.release.update(change)
            self.refused(words, 'publish', z)
            self.release.update(prerelease=True, draft=False, immutable=False)
        self.parents = [{'sha': 'ccc'}]
        self.refused("isn't on the first commit", 'publish', z)
        self.parents = []
        with mock.patch.dict(os.environ, {'PAGES_MIRROR_SYNC': ''}):
            self.refused('PAGES_MIRROR_SYNC', 'publish', z)
        # Put out, but one address gives something else: the list stays as it was, and it can be run again.
        self.wrong['https://mirror.invalid/zephyr-pages-14.zip'] = b'x'
        self.assertEqual(self.run_it('publish', z), 1)
        self.assertIn('https://mirror.invalid/zephyr-pages-14.zip: other bytes', self.said)
        self.assertEqual((self.list()['revision'], self.store()['packages']), (7, []))
        self.wrong.clear()
        self.release['assets'] = [{'name': n} for n in self.hub]
        uploads = len([c for c in self.calls if c[0] == 'release'])
        self.assertEqual(self.run_it('publish', z), 0, self.said)
        self.assertEqual(len([c for c in self.calls if c[0] == 'release']), uploads)
        # Changed after its check: neither the check nor the signature is about it.
        z = self.pack(15)
        self.checked(z, '3.0.0')
        z.write_bytes(self.pack(16).read_bytes())
        self.refused('its name is not zephyr-pages-16.zip', 'publish', z)
        z.unlink()
        self.pack(15, more={'b.txt': 'one more'})
        self.refused('no good check', 'publish', z)

    def test_a_package_the_newest_launcher_would_not_show(self):
        self.put_out(14)
        self.assertEqual(self.run_it('released', 'v3.1.0', self.folder(20, '3.1.0') / 'page.json'), 0, self.said)
        self.refused('noted already', 'released', '3.1', self.folder(20, '3.1.0') / 'page.json')
        self.refused('newer than 3.0.5', 'released', '3.0.5', self.folder(20, '3.1.0') / 'page.json')
        z = self.pack(21, '3.0.0')
        self.checked(z, '3.0.0')
        self.refused('refused: 3.1.0, the newest launcher, would not show this package. Name launcher 3.1.0 in page.json, or give --not-for-newest', 'publish', z)
        self.assertIn('3.0.0   pages 21 (this package)\n3.1.0   pages 20 (its own: they name launcher 3.1.0, this package 3.0.0)\n', self.said)
        self.assertEqual(self.run_it('publish', z, '--not-for-newest'), 0, self.said)
        self.put_out(22, '3.1.0', ['3.1.0'])  # and one for it: each launcher has its own in the list
        self.assertEqual([(p['number'], p['launcher']) for p in self.list()['launcher']['pages']], [(22, '3.1.0'), (21, '3.0.0')])
        z = self.pack(23, '3.2.0')
        self.refused('no released launcher would show it', 'publish', z)

    # ---- take-back ----
    def test_take_back(self):
        self.put_out(14)
        self.put_out(15)
        self.refused('were never put out', 'take-back', 13)
        self.assertEqual(self.run_it('take-back', 15, '--packages', self.root / 'out', '--out', self.root / 'out'), 0, self.said)
        z = self.root / 'out/zephyr-pages-16.zip'
        _, files, about = pages.read_package(z, 'zephyr')
        self.assertEqual((about['number'], about['launcher'], files['js/a.js'][:8]), (16, '3.0.0', b'/* 14 */'))
        self.refused('no good check', 'publish', z)  # as any other
        self.checked(z, '3.0.0')
        self.assertEqual(self.run_it('publish', z), 0, self.said)
        self.assertEqual([p['number'] for p in self.list()['launcher']['pages']], [16])
        # 16 taken back as well: 14 again, never 15.
        self.assertEqual(self.run_it('take-back', 16, '--out', self.root / 'out'), 0, self.said)  # from its address
        self.assertEqual(pages.read_package(self.root / 'out/zephyr-pages-17.zip', 'zephyr')[1]['js/a.js'][:8], b'/* 14 */')
        # Before 14 were the launcher's own: only their folder has them.
        self.refused('the ones in launcher 3.0.0', 'take-back', 14)
        self.assertEqual(self.run_it('take-back', 14, '--from', self.folder(13), '--out', self.root / 'own'), 0, self.said)
        self.assertEqual(pages.read_package(self.root / 'own/zephyr-pages-17.zip', 'zephyr')[1]['js/a.js'][:8], b'/* 13 */')
        # As it was published, or not at all.
        self.wrong = {u: b'x' for u in self.store()['packages'][0]['urls']}
        self.refused('not there as it was published', 'take-back', 15, '--out', self.root / 'other')

    def test_a_package_taken_back_leaves_the_list(self):
        def store(*launchers):
            self.write_store(dict(self.store(), launchers=[{'version': v, 'number': 13, 'launcher': '3.0.0', 'interface': i} for v, i in launchers]))
        store(('3.0.0', 1), ('3.0.1', 2))
        self.put_out(14, versions=('3.0.0', '3.0.1'))
        later = self.folder(13)
        about = json.loads((later / 'page.json').read_text())
        (later / 'page.json').write_text(json.dumps(dict(about, interface=2)))
        # 3.0.0 may have 14 already, and couldn't show what takes its place.
        self.refused('launcher 3.0.0 would stay on pages 14', 'take-back', 14, '--from', later, '--out', self.root / 'no')
        self.assertFalse((self.root / 'no').exists())
        # Made while no launcher was in the way, and one came before it was published: the same.
        whole = self.store()
        store(('3.0.1', 2))
        self.assertEqual(self.run_it('take-back', 14, '--from', later, '--out', self.root / 'out'), 0, self.said)
        z = self.root / 'out/zephyr-pages-15.zip'
        self.checked(z, '3.0.0', '3.0.1')
        self.write_store(whole)
        self.refused('launcher 3.0.0 would stay on pages 14', 'publish', z)
        # Published, 14 is nobody's any more, not even that of a launcher noted later that can't show 15.
        store(('3.0.1', 2))
        self.assertEqual(self.run_it('publish', z), 0, self.said)
        self.assertEqual([p['number'] for p in self.list()['launcher']['pages']], [15])
        self.assertEqual([(p['number'], p.get('taken_back', False)) for p in self.store()['packages']], [(14, True), (15, False)])
        s = pages.Store(self.repo)
        s.launchers.append({'version': '3.0.0', 'number': 13, 'launcher': '3.0.0', 'interface': 1})
        self.assertIsNone(s.shown(s.launchers[-1], s.packages))
        self.assertEqual([p['number'] for p in s.listed(s.packages)], [15])
        self.assertIn('3.0.0   pages 13 (its own)', s.who_sees({'interface': 2, 'number': 16, 'launcher': '3.0.0'})[1])


if __name__ == '__main__':
    unittest.main()
