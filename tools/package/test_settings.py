#!/usr/bin/env python3
"""settings.py: every setting that is missing, empty or no good is refused by its name; the starter's own AppId and bundle ID
are refused for a package. Run: python3 -I -m unittest discover -s tools/package -p 'test_settings.py'"""
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import made_up  # noqa: E402
import settings  # noqa: E402


class All(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.at = Path(self.tmp.name)

    def refused(self, said, family={}, packaging={}):
        with self.assertRaises(settings.Refused, msg=(family, packaging)) as r:
            settings.Settings(made_up.repo(self.at, family, packaging)).for_package()
        self.assertIn(said, str(r.exception))

    def test_good(self):
        s = settings.Settings(made_up.repo(self.at)).for_package()
        self.assertEqual((s.owner, s.launcher_repo, s.stem, s.var('X')), ('your_name', 'example-launcher', 'Example-Launcher-', 'EXAMPLE_X'))

    def test_each_missing_or_empty(self):
        for k in settings.WORDS:
            self.refused(f'"{k}" is missing', packaging={k: None})
            self.refused(f'"{k}" is empty', packaging={k: ' '})
        for k in settings.LISTS + ('licenses',):
            self.refused(f'"{k}" is missing', packaging={k: None})
        self.refused('"art" is empty', packaging={'art': []})
        self.refused('"menu_keywords" is not a list', packaging={'menu_keywords': ['a', '']})
        for k in settings.FAMILY:
            self.refused(f'"{k}" is missing', {k: None})
            self.refused(f'"{k}" is empty', {k: ''})
        for k in ('self_repos', 'self_stems'):
            self.refused(f'"{k}" is missing', {k: None})
            self.refused(f'"{k}" is empty', {k: []})
        self.refused('"sources" is missing', {'sources': None})
        self.refused('"no_such" is no setting', packaging={'no_such': 'x'})

    def test_not_good_for_a_package(self):
        self.refused("still the starter's", settings.read(made_up.STARTER / 'family.json'))
        self.refused('"mac_bundle_id"', packaging=settings.read(made_up.STARTER / settings.FILE))
        self.refused('"setup_app_id"', {'setup_app_id': '1234'})
        self.refused('was not filled in', {'product': '@SHOWN_NAME@'})
        self.refused('"name"', {'name': 'A/B'})
        self.refused('"window_title"', {'window_title': 'A {app}'})
        self.refused('"program"', {'program': 'My Launcher'})
        self.refused('"self_stems"', {'self_stems': ['A B-']})
        self.refused('"files_named"', packaging={'files_named': '../x'})
        self.refused('"comment"', packaging={'comment': 'Say "hi"'})

    def test_the_built_ones(self):
        """The names come from the family.json that was built in, and a script stops where there are none."""
        made_up.repo(self.at, {'window_title': '@SHOWN@'})
        family = {**json.loads((self.at / 'family.json').read_text()), 'window_title': "Pirate's Launcher"}
        (self.at / 'build').mkdir()
        (self.at / 'build/family.json').write_text(json.dumps(family))
        run = lambda *a: subprocess.run([sys.executable, '-I', settings.__file__, *a], cwd=self.at, capture_output=True, text=True)
        self.assertIn('launcher-package.json: not there', run('sh', 'build').stderr)
        (self.at / 'build' / settings.BUILT).write_text(json.dumps({'version': 'v1.2.3', 'target': 'it', 'window': 'C:/b/files', 'family': str(self.at / 'build/family.json')}))
        got = subprocess.run(['bash', '-c', run('sh', 'build').stdout + '\nprintf "%s|%s|%s" "$P_SHOWN" "$P_STEM" "$P_PROGRAM"'], capture_output=True, text=True).stdout
        self.assertEqual(got, "Pirate's Launcher|Example-Launcher-v1.2.3|example-launcher")
        self.assertEqual(run('cmd', 'build', 'names.cmd').returncode, 0)
        self.assertEqual((self.at / 'names.cmd').read_text(), 'set "P_TARGET=it"\nset "P_WINDOW=C:\\b\\files"\nset "P_NAME=Example Games"\nset "P_PROGRAM=example-launcher"\n'
                         'set "P_STEM=Example-Launcher-v1.2.3"\nset "P_VERSION=v1.2.3"\n')
        self.assertEqual(run('get', 'mac_app').stdout, 'Example Launcher\n')


if __name__ == '__main__':
    unittest.main()
