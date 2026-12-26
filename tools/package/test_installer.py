#!/usr/bin/env python3
"""installer.py on made-up families: their names in front, their own steps in their places, and nobody else's anything.
Run: python3 -I -m unittest discover -s tools/package -p 'test_installer.py'"""
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import made_up  # noqa: E402
import settings  # noqa: E402

BASE = (HERE / 'installer.iss').read_text(encoding='utf-8')
PLACES = re.findall(r'(?m)^;@ (.*)$', BASE)


class Installer(unittest.TestCase):
    def setUp(self):
        t = tempfile.TemporaryDirectory()
        self.addCleanup(t.cleanup)
        self.d = Path(t.name)
        self.repo = made_up.repo(self.d / 'repo', copy=('packaging',))

    def made(self, refused=None):
        r = subprocess.run([sys.executable, '-I', str(HERE / 'installer.py'), str(self.d / 'to.iss')], cwd=self.repo, capture_output=True, text=True)
        self.assertNotIn('Traceback', r.stderr)
        self.assertEqual(r.returncode != 0, refused is not None, r.stderr)
        self.assertIn(refused or '', r.stderr)
        return (self.d / 'to.iss').read_bytes().decode('utf-8-sig').replace('\r\n', '\n') if refused is None else None

    def test_names(self):
        made_up.repo(self.repo, {'name': "Miller's Meadow", 'window_title': "Miller's, Meadow", 'root_record': 'meadow.root.txt'}, {'about': "The launcher, Miller's."})
        t = self.made()
        given = dict(re.findall(r'(?m)^#define (\w+) "(.*)"$', t.split('; A launcher')[0]))
        self.assertEqual({k: given[k] for k in ('RealAppId', 'FamilyName', 'ShortcutName', 'Program', 'Stem', 'RootRecordStem', 'RootRecordEnd', 'UpdateFolderName', 'About')},
                         {'RealAppId': '1D0C0F7E-5B1A-4B0C-9E55-8A3C5D2F1B01', 'FamilyName': "Miller's Meadow", 'ShortcutName': "Miller's, Meadow", 'Program': 'example-launcher',
                          'Stem': 'Example-Launcher-', 'RootRecordStem': 'meadow.root', 'RootRecordEnd': '.txt', 'UpdateFolderName': 'Example-Launcher-update',
                          'About': "The launcher, Miller's."})
        self.assertEqual(Path(given['IconFile']).read_bytes()[:4], b'\0\0\1\0')
        self.assertNotRegex(t, '(?m)^;@')
        # In [Code] a name with an apostrophe ends the text it is in unless it goes through Pas.
        code = re.sub(r'(?m)^ *//.*$', '', t.split('\n[Code]\n')[1])
        for k in ('FamilyName', 'LauncherName', 'Shortcut', 'ShortcutComment', 'RootRecordName', 'UpdateFolder'):
            self.assertNotIn('{#' + k + '}', code)

    def test_places(self):
        (self.repo / 'packaging/installer-extra.iss').write_text('; what it is for\n\n' + ''.join(f';@ {p}\nfrom {p}\n\n' for p in PLACES), encoding='utf-8')
        want = '\n'.join('from ' + l[3:] if l.startswith(';@ ') else l for l in BASE.split('\n'))
        self.assertTrue(self.made().endswith(want))
        for text, said in ((';@ elsewhere\nx\n', 'is no place in the installer'), (';@ vars\n;@ vars\n', 'twice'), ('x := 1;\n;@ vars\n', 'before the first')):
            (self.repo / 'packaging/installer-extra.iss').write_text(text, encoding='utf-8')
            self.made(refused=said)

    def test_only_its_own(self):
        """Nothing of a real family is in the kit's part."""
        self.assertNotRegex(BASE.lower(), r'battletech|mechwarrior|microprose|mw\d|[0-9a-f]{8}-[0-9a-f]{4}-')
        made_up.repo(self.repo, {'setup_app_id': settings.read(made_up.STARTER / 'family.json')['setup_app_id']})
        self.made(refused='setup_app_id')


if __name__ == '__main__':
    unittest.main()
