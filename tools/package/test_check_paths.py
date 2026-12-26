#!/usr/bin/env python3
"""check_paths.py: a local path or the user's name in a package is found, but not in the family's public addresses or, as a path, in
Chromium's own files. Run: python3 -I -m unittest discover -s tools/package -p 'test_check_paths.py'"""
import getpass
import hashlib
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import made_up  # noqa: E402

LONG = len(getpass.getuser()) >= 4  # a shorter name isn't looked for


class Paths(unittest.TestCase):
    def setUp(self):
        t = tempfile.TemporaryDirectory()
        self.addCleanup(t.cleanup)
        self.d = pathlib.Path(t.name)
        made_up.repo(self.d, packaging={'public_hosts': ['git.example.com']})
        self.folder, self.known = self.d / 'package', self.d / 'known'
        self.folder.mkdir()

    def check(self, data, *a):
        (self.folder / 'libcef.so').write_bytes(data)
        r = subprocess.run([sys.executable, '-I', str(HERE / 'check_paths.py'), str(self.folder), *map(str, a)], cwd=self.d, capture_output=True, text=True)
        self.assertNotIn('Traceback', r.stderr)
        return r.returncode

    def test_chromium(self):
        web = b'https://example.com/' + b'home/wallpaper\0'
        self.known.write_text(f'{hashlib.sha256(web).hexdigest()}  libcef.so\n')
        self.assertEqual((self.check(web), self.check(web, '--known', self.known)), (1, 0))
        self.assertEqual(self.check(web + b'x', '--known', self.known), 1)  # its name is worth nothing
        name = web + getpass.getuser().encode()
        self.known.write_text(f'{hashlib.sha256(name).hexdigest()}  libcef.so\n')
        self.assertEqual(self.check(name, '--known', self.known), 1 if LONG else 0)

    def test_addresses(self):
        me = getpass.getuser().encode()
        for address in (b'https://github.com/', b'https://api.github.com/repos/', b'https://raw.githubusercontent.com/', b'https://git.example.com/', b'https://git.example.com/api/v1/repos/'):
            self.assertEqual(self.check(address + me + b'/x\0'), 0, address)
        for address in (b'https://git.example.org/', b'https://other.example.com/', b''):  # nobody's named: refused
            self.assertEqual(self.check(address + me + b'/x\0'), 1 if LONG else 0, address)

    def test_the_starter(self):
        """What a launcher made from it puts in its package."""
        shutil.copytree(made_up.STARTER / 'assets', self.folder / 'assets')
        self.assertEqual(self.check(b''), 0)


if __name__ == '__main__':
    unittest.main()
