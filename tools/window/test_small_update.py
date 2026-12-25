#!/usr/bin/env python3
"""small_update.py on made-up packages (its Mac part runs on the real ones, as they are packed).

    python3 -I tools/window/test_small_update.py
"""
import contextlib
import hashlib
import importlib.util
import io
import json
import os
import pathlib
import struct
import sys
import tempfile
import unittest
import zipfile

HERE = pathlib.Path(__file__).resolve().parent


def load():
    spec = importlib.util.spec_from_file_location('small_update', HERE / 'small_update.py')
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


def sum_of(b):
    return hashlib.sha256(b).hexdigest()


class SmallUpdate(unittest.TestCase):
    def setUp(self):
        t = tempfile.TemporaryDirectory()
        self.addCleanup(t.cleanup)
        self.d, self.s = pathlib.Path(t.name), load()
        out = contextlib.redirect_stdout(io.StringIO())
        out.__enter__()
        self.addCleanup(out.__exit__, None, None, None)

    def package(self, name, chromium=b'chromium', program=b'program'):
        """A folder as package.cmd has it, and its zip."""
        p = self.d / name / 'BattleTech'
        files = {'libcef.dll': chromium, 'locales/en-US.pak': b'words'}
        for n, b in {'mw3launcher.exe': program, 'chromium-1.2.3/launcher-window.dll': b'window', 'chromium-1.2.3/LICENSE.txt': b'license',
                     **{f'chromium-1.2.3/{n}': b for n, b in files.items()}}.items():
            (p / n).parent.mkdir(parents=True, exist_ok=True)
            (p / n).write_bytes(b)
        known = self.d / f'{name}.known'
        known.write_text(''.join(f'{sum_of(b)}  {n}\n' for n, b in {**files, 'LICENSE.txt': b'license'}.items()))
        self.s.write_list(known, 'chromium-1.2.3', p / 'chromium-1.2.3/chromium-files.txt')
        return p, self.zip(p, name)

    def zip(self, folder, name):
        to = self.d / f'{name}.zip'
        with zipfile.ZipFile(to, 'w') as z:
            for f in folder.rglob('*'):
                if f.is_file():
                    z.write(f, pathlib.Path('BattleTech') / f.relative_to(folder))
        return to

    def test_windows(self):
        folder, whole = self.package('new', program=b'new program')
        few, said = self.d / 'small', self.d / 'said'
        text = (folder / 'chromium-1.2.3/chromium-files.txt').read_text()
        self.assertEqual(text, f"{sum_of(b'chromium')}  chromium-1.2.3/libcef.dll\n{sum_of(b'words')}  chromium-1.2.3/locales/en-US.pak\n")
        self.s.make('windows', folder, few, said)
        self.assertEqual(sorted(p.relative_to(few).as_posix() for p in few.rglob('*')),
                         ['chromium-1.2.3', 'chromium-1.2.3/LICENSE.txt', 'chromium-1.2.3/chromium-files.txt', 'chromium-1.2.3/launcher-window.dll', 'mw3launcher.exe'])
        got = json.loads(said.read_text())
        self.assertEqual((got['windows.zip']['keeps'], got['windows-setup.exe']), (sum_of(text.encode()), {'keeps': sum_of(text.encode())}))
        small, refused = self.zip(few, 'few'), lambda why: self.assertRaisesRegex(self.s.Refused, why)
        self.s.check('windows', small, whole, said, self.package('old', program=b'old program')[1])
        with refused('another Chromium'):
            self.s.check('windows', small, whole, said, self.package('other', chromium=b'another')[1])
        changed = self.package('changed')[0]
        (changed / 'chromium-1.2.3/libcef.dll').write_bytes(b'chromiun')
        with refused("aren't its list's"):
            self.s.check('windows', small, whole, said, self.zip(changed, 'changed'))
        (few / 'mw3launcher.exe').write_bytes(b'new programs')
        with refused('it is not'):
            self.s.check('windows', self.zip(few, 'few'), whole, said, whole)

    def test_appimage(self):
        chromium = b'c' * 5000
        text = f'{sum_of(chromium)}  {len(chromium)}\n'
        self.s.appimage_run = lambda f: (text, len(chromium), sum_of(chromium))  # what the real one is asked for

        def image(name, rest, run=chromium):
            head = bytearray(200)  # its section table ends at 200
            head[:4], head[0x28], head[0x3a], head[0x3c] = b'\x7fELF', 72, 64, 2
            f = self.d / name
            f.write_bytes(bytes(head) + b'hsqs' + b'.' * 60 + struct.pack('<Q', 96 + len(run)) + b'.' * 24 + run + rest)
            return f
        whole, few, said = image('whole', b'the new files'), self.d / 'few', self.d / 'said'
        self.s.make('linux', whole, few, said)
        self.assertEqual(few.stat().st_size, whole.stat().st_size - len(chromium))
        self.s.check('linux', few, whole, said, image('old', b'the old ones'))
        with self.assertRaisesRegex(self.s.Refused, 'it is not'):
            self.s.check('linux', few, whole, said, image('odd', b'', b'd' * 5000))
        with self.assertRaisesRegex(self.s.Refused, 'packed alone'):
            self.s.make('linux', image('odd', b'', b'd' * 5000), self.d / 'x', None)

    @unittest.skipIf(sys.platform == 'win32', 'links')
    def test_link(self):
        folder = self.package('new')[0]
        os.symlink('mw3launcher.exe', folder / 'link')
        with self.assertRaisesRegex(self.s.Refused, 'a link'):
            self.s.tree_list(folder)


if __name__ == '__main__':
    unittest.main()
