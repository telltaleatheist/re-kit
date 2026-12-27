#!/usr/bin/env python3
"""parts.py on a made-up launcher from the starter's own packaging folder: each part carries that family's names and nobody else's.
Run: python3 -I -m unittest discover -s tools/package -p 'test_parts.py'"""
import json
import plistlib
import re
import shlex
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import made_up  # noqa: E402

class Parts(unittest.TestCase):
    def setUp(self):
        t = tempfile.TemporaryDirectory()
        self.addCleanup(t.cleanup)
        self.d = Path(t.name)
        self.repo, self.b = self.d / 'repo', self.d / 'repo/build'
        self.b.mkdir(parents=True)
        self.set()

    def set(self, family={}, **packaging):
        made_up.repo(self.repo, family, {'menu_keywords': ['Kite', 'Harbor'], 'never_in_package': ['kite', '*.wav'], **packaging}, copy=('assets', 'packaging'))
        (self.b / 'launcher-package.json').write_text(json.dumps({'version': 'v1.2.3', 'target': 'it', 'window': 'files', 'family': 'family.json'}))

    def run_it(self, *a, refused=None):
        r = subprocess.run([sys.executable, '-I', str(HERE / 'parts.py'), *map(str, a)], cwd=self.repo, capture_output=True, text=True)
        self.assertNotIn('Traceback', r.stderr)
        self.assertEqual(r.returncode != 0, refused is not None, r.stderr)
        self.assertIn(refused or '', r.stderr)

    def test_notices(self):
        (self.repo / 'packaging/THIRD-PARTY.txt').write_text('A font ({assets})\n=\nWords (licenses/font/OFL.txt).\n[windows]\nWindows alone.\n[]\n\n\n[games]\nThe games\n=\nNone in this {package}.\n')
        got = {}
        for s in ('windows', 'mac', 'linux'):
            self.run_it('notices', s, self.b, self.d / s)
            raw = (self.d / s).read_bytes()
            self.assertEqual(b'\r\n' in raw, s == 'windows')
            got[s] = t = raw.decode().replace('\r\n', '\n')
            self.assertNotRegex(t, r'(?m)[{}]|^\[|^=$')
            lines = t.split('\n')
            for i, l in enumerate(lines):  # every heading's line is as long as the heading (one of Microsoft's is a dash longer)
                if re.fullmatch(r'-{4,}|={4,}', l):
                    self.assertIn(len(l) - len(lines[i - 1]), (0, 1), lines[i - 1])
            order = [t.index(w) for w in ('SDL 3 (', 'FreeType 2', 'A font', "miniz's", 'libarchive 3', 'RmlUi 6', '\nThe games', 'Chromium and the')]
            self.assertEqual(order, sorted(order))
        self.assertIn('built into example-launcher.exe', got['windows'])
        self.assertIn('(licenses\\font\\OFL.txt).\nWindows alone.', got['windows'])
        self.assertIn('A font (usr/bin/assets/launcher)\n--------------------------------\nWords (licenses/font/OFL.txt).\n\n\n', got['linux'])
        self.assertIn('None in this app.', got['mac'])
        (self.repo / 'packaging/THIRD-PARTY.txt').write_text('no line for the games\n')
        self.run_it('notices', 'mac', self.b, self.d / 'x', refused='THIRD-PARTY.txt')

    def test_art_and_licenses(self):
        (self.repo / 'mine.txt').write_text('mine')
        self.set(licenses={'font/OFL.txt': 'mine.txt'}, art=['*.png', 'pages/'])
        self.run_it('art', self.b, self.d / 'to')
        self.assertEqual({p.relative_to(self.d / 'to/assets/launcher') for p in (self.d / 'to').rglob('*') if p.is_file()},
                         {p.relative_to(self.repo / 'assets/launcher') for p in (self.repo / 'assets/launcher').rglob('*') if p.is_file()})
        self.run_it('licenses', self.d / 'lic')
        self.assertEqual(sorted(p.relative_to(self.d / 'lic').as_posix() for p in (self.d / 'lic').rglob('*') if p.is_file()),
                         ['font/OFL.txt', 'miniz/LICENSE', 'monocypher/LICENCE.md', 'rmlui/LICENSE-containers.txt', 'rmlui/LICENSE.txt'])
        self.set(art=['*.png', 'ui/'])
        self.run_it('art', self.b, self.d / 'to2', refused='"art" names ui/')

    def test_pages_the_build_makes(self):
        made = self.d / 'made'
        (made / 'fonts').mkdir(parents=True)
        self.set(art=['*.png', 'pages/'])
        said = json.loads((self.b / 'launcher-package.json').read_text())
        (self.b / 'launcher-package.json').write_text(json.dumps({**said, 'pages': str(made)}))
        self.run_it('art', self.b, self.d / 'to', refused='no index.html is there')
        (made / 'index.html').write_text('made')
        (made / 'fonts/page.ttf').write_text('')
        self.run_it('art', self.b, self.d / 'to', refused='the build makes the pages')
        shutil.rmtree(self.repo / 'assets/launcher/pages')
        self.run_it('art', self.b, self.d / 'to')
        to = self.d / 'to/assets/launcher'
        self.assertEqual(sorted(p.relative_to(to / 'pages').as_posix() for p in (to / 'pages').rglob('*') if p.is_file()), ['fonts/page.ttf', 'index.html'])
        self.assertTrue((to / 'icon.png').is_file())
        self.run_it('nothing-else', 'mac', self.b, self.d / 'to')  # the pages' own font may be there
        r = subprocess.run([sys.executable, '-I', str(HERE / 'settings.py'), 'sh', str(self.b)], cwd=self.repo, capture_output=True, text=True)
        self.assertIn(f'P_PAGES_DIR={shlex.quote(str(made))}\n', r.stdout, r.stderr)

    def test_readme(self):
        for how, there in (('notarized', False), ('unsigned', True)):
            self.run_it('readme', 'mac', self.d / 'r', how)
            t = (self.d / 'r').read_text()
            self.assertEqual(('Open Anyway' in t, '[' in t), (there, False))
        self.run_it('readme', 'windows', self.d / 'r')
        self.assertEqual((self.d / 'r').read_bytes(), (self.repo / 'packaging/README-windows.txt').read_bytes())

    def test_icons(self):
        self.run_it('ico', self.d / 'a.ico')
        data = (self.d / 'a.ico').read_bytes()
        n = struct.unpack('<HHH', data[:6])[2]
        size, at = struct.unpack('<II', data[14:22])
        self.assertEqual((n, data[at:at + size]), (1, (self.repo / 'packaging/icons/256.png').read_bytes()))
        self.run_it('icon', self.d / 'm.png')
        (self.repo / 'packaging/icons/linux.png').write_bytes(b'its own')
        self.run_it('icon', self.d / 'm.png')
        self.assertEqual((self.d / 'm.png').read_bytes(), b'its own')
        if sys.platform == 'darwin':
            self.run_it('iconset', self.d / 'i.iconset')
            self.assertEqual(len(list((self.d / 'i.iconset').iterdir())), 7)  # 16 to 256: none made bigger than what was drawn
            subprocess.run(['iconutil', '-c', 'icns', self.d / 'i.iconset', '-o', self.d / 'i.icns'], check=True)
        (self.repo / 'packaging/icons/256.png').write_bytes(b'\x89PNG\r\n\x1a\n' + b'\0' * 30)
        self.run_it('ico', self.d / 'a.ico', refused='256.png')

    def test_menus(self):
        self.set({'window_title': "Pirate's Launcher"}, copyright='Made by A & B <us>.')
        self.run_it('desktop', self.b, self.d / 'd')
        self.assertEqual((self.d / 'd').read_text(), "[Desktop Entry]\nType=Application\nName=Pirate's Launcher\nComment=Kite, Harbor and Lantern\nExec=example-launcher\nIcon=example-launcher\n"
                         'Categories=Game;ActionGame;\nKeywords=Kite;Harbor;\nTerminal=false\nStartupWMClass=example-launcher\n')
        (self.d / 'A.app/Contents/Resources').mkdir(parents=True)
        self.run_it('plist', self.b, '13.0', self.d / 'A.app')
        p = plistlib.loads((self.d / 'A.app/Contents/Info.plist').read_bytes())
        self.assertEqual({k: p[k] for k in ('CFBundleName', 'CFBundleIdentifier', 'CFBundleExecutable', 'CFBundleShortVersionString', 'LSMinimumSystemVersion', 'NSHumanReadableCopyright')},
                         {'CFBundleName': 'Example Launcher', 'CFBundleIdentifier': 'games.example.launcher', 'CFBundleExecutable': 'example-launcher',
                          'CFBundleShortVersionString': 'v1.2.3', 'LSMinimumSystemVersion': '13.0', 'NSHumanReadableCopyright': 'Made by A & B <us>.'})
        self.assertIn('CFBundleDisplayName = "Pirate\'s Launcher";', (self.d / 'A.app/Contents/Resources/en.lproj/InfoPlist.strings').read_text())
        self.run_it('plist', self.b, '', self.d / 'A.app', refused='oldest macOS')

    def test_nothing_else(self):
        p = self.d / 'package/deep'
        p.mkdir(parents=True)
        (p / 'kite.txt').write_text('')
        for s in ('windows', 'linux', 'mac'):
            self.run_it('nothing-else', s, self.b, self.d / 'package')
        for system, name in (('windows', 'Kite.exe'), ('linux', 'kite'), ('mac', 'a.WAV'), ('windows', 'stray.ttf')):
            (p / name).write_text('')
            self.run_it('nothing-else', system, self.b, self.d / 'package', refused=f'{name} should not be in the package')
            (p / name).unlink()


if __name__ == '__main__':
    unittest.main()
