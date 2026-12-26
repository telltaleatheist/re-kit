#!/usr/bin/env python3
"""publish_catalog.py and check_catalog.py on a made-up family whose built-in list and live list are one file, with its art among the
launcher's own pictures: signed with the family's own variable, only the pictures the list names staged, and nothing without a key.
Run: python3 -I -m unittest discover -s tools/list -p 'test_publish_catalog.py'"""
import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent / 'package')]
import made_up  # noqa: E402


class Publish(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.dir = Path(self.tmp.name)
        self.repo = made_up.repo(self.dir / 'repo', copy=('catalog', 'assets'))
        self.key = self.dir / 'key.pem'
        self.env = {k: v for k, v in os.environ.items() if not k.endswith('SIGNING_KEY')}
        self.env['EXAMPLE_RELEASES_STANDIN'] = str(self.dir)
        for g in json.loads((self.repo / 'catalog/games.json').read_text())['games']:
            (self.dir / f'{g["repo"]}.json').write_text('[]')
        (self.dir / 'example-launcher.json').write_text('[]')

    def run_it(self, tool, *a, **env):
        return subprocess.run([sys.executable, '-I', str(HERE / tool), *map(str, a)], cwd=self.repo, env={**self.env, **env}, capture_output=True, text=True)

    def test_publish(self):
        made = self.run_it('sign.py', '--new-key', self.key)
        self.assertEqual(made.returncode, 0, made.stderr)
        public = self.run_it('sign.py', '--public', EXAMPLE_SIGNING_KEY=str(self.key)).stdout.split()[-1]
        out = self.dir / 'out'
        r = self.run_it('publish_catalog.py', out)
        self.assertIn('EXAMPLE_SIGNING_KEY', r.stderr)
        self.assertNotEqual(r.returncode, 0)
        r = self.run_it('publish_catalog.py', out, OTHER_SIGNING_KEY=str(self.key))  # another family's variable is not this one's
        self.assertNotEqual(r.returncode, 0)
        r = self.run_it('publish_catalog.py', out, EXAMPLE_SIGNING_KEY=str(self.key))
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(self.run_it('sign.py', '--check', out / 'catalog.json', public).returncode, 0)
        self.assertEqual((out / 'catalog.json').read_bytes(), (self.repo / 'catalog/games.json').read_bytes())
        self.assertEqual(sorted(p.name for p in (out / 'art').iterdir()),
                         [f'{a}_{g}.png' for a in ('cover', 'scene') for g in ('harbor', 'kite', 'lantern')])  # not icon.png or pages/
        r = self.run_it('check_catalog.py')
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn('is the live list itself', self.run_it('check_catalog.py', '--write').stderr)
        (self.repo / 'assets/launcher/cover_kite.png').write_bytes(b'other')
        self.assertIn('cover_kite.png', self.run_it('check_catalog.py').stderr)

    def test_not_a_launchers_folder(self):
        for tool, args in (('publish_catalog.py', ['x']), ('catalog_latest.py', []), ('catalog_switch.py', []), ('check_catalog.py', []), ('sign.py', ['x'])):
            r = subprocess.run([sys.executable, '-I', str(HERE / tool), *args], cwd=self.dir, env=self.env, capture_output=True, text=True)
            self.assertNotEqual(r.returncode, 0, tool)
            self.assertIn('packaging/packaging.json', r.stderr, tool)


if __name__ == '__main__':
    unittest.main()
