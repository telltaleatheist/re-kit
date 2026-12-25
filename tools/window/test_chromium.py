#!/usr/bin/env python3
"""chromium.py on made-up CEF builds. Its codesign, ditto, strip and signer are stand-ins, so it runs on Linux too.

    python3 -I tools/window/test_chromium.py
"""
import importlib.util
import os
import pathlib
import shutil
import tempfile
import unittest

HERE = pathlib.Path(__file__).resolve().parent


def load():
    spec = importlib.util.spec_from_file_location('chromium', HERE / 'chromium.py')
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


class Chromium(unittest.TestCase):
    def setUp(self):
        self.d = pathlib.Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.d)
        self.c = load()
        self.c.NAMED = self.d / 'chromium-files.txt'
        self.c.SIGNER = self.d / 'signer'
        self.stand('signer', 'n=$(cat %s/n 2>/dev/null || echo 0); echo $((n+1)) > %s/n; echo "signed $n" >> "$2/Chromium Embedded Framework"' % (self.d, self.d))
        self.stand('codesign', 'exit 0')
        self.stand('ditto', 'mkdir -p "$(dirname "$2")" && cp -R "$1" "$2"')
        self.stand('strip', 'sed s/debug// "$3" > "$2"')
        was = dict(os.environ)
        self.addCleanup(lambda: (os.environ.clear(), os.environ.update(was)))
        os.environ['PATH'] = f'{self.d}:{was["PATH"]}'
        os.environ['RE_SIGN_IDENTITY'] = 'A stand-in'
        self.root = self.d / 'cef'
        fw = f'Release/{self.c.FRAMEWORK}/'
        for n in [*self.c.CEF['windows'], *self.c.CEF['linux'], *self.c.LICENSES, fw + 'Chromium Embedded Framework', fw + 'Resources/en.lproj/locale.pak', fw + 'Resources/fr.lproj/locale.pak', fw + self.c.LEFT_OUT[0]]:
            (self.root / n).parent.mkdir(parents=True, exist_ok=True)
            (self.root / n).write_text(f'{n} debug\n')
        lines = ['# chromium-1.2.3 (made up)\n']
        for s in self.c.WINDOW:
            lines += [f'{self.c.sum_of(f)}  {s}/{n}\n' for n, f in self.c.shipped(s, self.root).items()]
        self.c.NAMED.write_text(''.join(lines))
        self.list = self.d / 'list'

    def stand(self, name, does):
        (self.d / name).write_text('#!/bin/sh\n' + does + '\n')
        (self.d / name).chmod(0o755)

    def folder(self, system):
        to = self.d / f'{system}-package'
        for n, f in self.c.shipped(system, self.root).items():
            if system in self.c.CEF:
                n = {'Release/bootstrap.exe': 'Release/launcher-window.exe'}.get(n, n)
            elif n.startswith('Release/'):
                n = n[len(f'Release/{self.c.FRAMEWORK}'):]
            if '/' in n:
                at = to / n.split('/', 1)[1]
                at.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(f, at)
        if system == 'linux':
            (to / 'libcef.so').write_text('Release/libcef.so \n')
        for n in self.c.WINDOW[system]:
            (to / n).write_text('the window\n')
        return to

    def refused(self, words, f, *a):
        with self.assertRaises(self.c.Refused) as e:
            f(*a)
        self.assertIn(words, str(e.exception))

    def test_packages(self):
        for s in self.c.WINDOW:
            self.c.packed(s, self.folder(s), self.root, self.list)
            text = self.list.read_text()
            self.assertIn('CREDITS.html', text)
            self.assertNotIn(self.c.sum_of(self.root / 'Release/libcef.so'), text)  # Linux's has the stripped one's
            self.assertFalse([n for n in self.c.WINDOW[s] if n in text])            # the window's own is never let through

    def test_refused(self):
        for s, name in (('windows', 'libcef.dll'), ('windows', 'launcher-window.exe'), ('linux', 'libcef.so'), ('mac-arm64', 'Chromium Embedded Framework')):
            at = self.folder(s)
            (at / name).write_text('another\n')
            self.refused("not Chromium's file", self.c.packed, s, at, self.root, self.list)
        at = self.folder('windows')
        (at / 'extra.dll').write_text('x')
        self.refused("neither Chromium's nor the window's", self.c.packed, 'windows', at, self.root, self.list)
        (at / 'extra.dll').unlink(), (at / 'icudtl.dat').unlink()
        self.refused('not in the package', self.c.packed, 'windows', at, self.root, self.list)
        (self.root / 'Resources/icudtl.dat').write_text('another')
        self.refused('not the file', self.c.check_cef, 'windows', self.root)

    def test_one_signed_copy(self):
        kept, first = self.d / 'kept', None
        for _ in range(2):  # the second build takes the first one's
            at = self.folder('mac-arm64')
            self.c.packed('mac-arm64', at, self.root, self.list)
            self.c.sign('mac-arm64', at, self.list, kept)
            sums = {n: self.c.sum_of(f) for n, f in self.c.files_in(at).items()}
            first = first or sums
            self.assertEqual(sums, first)
            self.assertIn(sums['Chromium Embedded Framework'], self.list.read_text())
            shutil.rmtree(at)
        at = self.folder('mac-arm64')  # none kept: signed anew, other bytes, and still a package
        self.c.packed('mac-arm64', at, self.root, self.list)
        self.c.sign('mac-arm64', at, self.list, None)
        self.assertNotEqual(self.c.sum_of(at / 'Chromium Embedded Framework'), first['Chromium Embedded Framework'])
        self.refused('signed already', self.c.sign, 'mac-arm64', at, self.list, kept)
        shutil.rmtree(at)
        copy = kept / 'chromium-1.2.3-mac-arm64'
        at = self.folder('mac-arm64')
        self.c.packed('mac-arm64', at, self.root, self.list)
        with (copy / self.c.FRAMEWORK / 'Chromium Embedded Framework').open('a') as f:
            f.write('changed')
        self.refused("aren't what was signed", self.c.sign, 'mac-arm64', at, self.list, kept)
        (copy / 'FROM').write_text('others')
        self.refused('made from other files', self.c.sign, 'mac-arm64', at, self.list, kept)

    def test_ad_hoc_is_never_kept(self):
        os.environ.pop('RE_SIGN_IDENTITY'), os.environ.pop('MW3_SIGN_IDENTITY', None)
        at = self.folder('mac-intel')
        self.c.packed('mac-intel', at, self.root, self.list)
        self.c.sign('mac-intel', at, self.list, self.d / 'kept')
        self.assertFalse((self.d / 'kept').exists())


if __name__ == '__main__':
    unittest.main()
