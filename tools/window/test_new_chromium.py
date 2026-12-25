#!/usr/bin/env python3
"""new_chromium.py on made-up builds, with no network.

    python3 -I tools/window/test_new_chromium.py        (Python 3.12, or one with tarfile's filters)
"""
import contextlib
import datetime
import hashlib
import importlib.util
import io
import pathlib
import shutil
import tarfile
import tempfile
import unittest

HERE = pathlib.Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location('new_chromium', HERE / 'new_chromium.py')
new = importlib.util.module_from_spec(spec)
spec.loader.exec_module(new)
chromium = new.chromium


def version(cef, full):
    return f'{cef}+gabc1234+chromium-{full}'


OLD, NEW = version('156.0.1', '156.0.10.9'), version('156.0.2', '156.0.10.10')  # 10 is after 9


class NewChromium(unittest.TestCase):
    def setUp(self):
        self.d = pathlib.Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.d)
        for module, name, value in ((chromium, 'NAMED', self.d / 'chromium-files.txt'), (new, 'CMAKE', self.d / 'CMakeLists.txt'), (new, 'APP', self.d / 'app.cc')):
            self.addCleanup(setattr, module, name, getattr(module, name))
            setattr(module, name, value)
        new.CMAKE.write_text(f'# above\nset(CEF_WANTED "{OLD}")\nset(REKIT_WINDOW_CHROMIUM "chromium-156.0.1" CACHE INTERNAL "x")\n# below\n')
        new.APP.write_text('kOff[] = {"disable-this",  // "not-a-name"\n "use-mock-keychain"};\nx("FeatureOne,FeatureTwo,");\ny("http://127.0.0.1:1/");\nvoid App::OnContextCreated("not-ours")')
        self.packages, self.asked = {}, []

    def build(self, v, change='', lack=()):
        """The four packages of a version; {platform: its entry in CEF's index}."""
        out = {}
        for system, platform in new.PLATFORMS.items():
            fw = f'Release/{chromium.FRAMEWORK}/'
            files = [*chromium.CEF[system], *chromium.LICENSES] if system in chromium.CEF else [
                *chromium.LICENSES, fw + 'Chromium Embedded Framework', fw + 'Resources/en.lproj/locale.pak', fw + 'Resources/fr.lproj/locale.pak']
            text = dict.fromkeys(files, 'the same')
            text[new.LIBRARY[system]] = 'disable-this FeatureOne FeatureTwo use-mock-keychain ' + v + change
            if system in chromium.CEF:
                text |= {'Release/vk_swiftshader_icd.json': '', 'Resources/locales/fr.pak': '', 'Resources/needed.dat': ''}
            text['include/cef_version.h'] = f'#define CEF_VERSION "{v}"\n'
            name, at = f'cef_binary_{v}_{platform}_minimal.tar.xz', io.BytesIO()
            with tarfile.open(fileobj=at, mode='w:xz') as t:
                for n in sorted(set(text) - set(lack)):
                    info = tarfile.TarInfo(f'{name[:-7]}/{n}')
                    info.size = len(text[n])
                    t.addfile(info, io.BytesIO(text[n].encode()))
            self.packages[name] = at.getvalue()
            out[platform] = {'cef_version': v, 'channel': 'stable', 'files': [
                {'type': 'standard', 'name': 'other', 'sha1': 'x', 'size': 1, 'last_modified': '2026-12-14T00:00:00Z'},
                {'type': 'minimal', 'name': name, 'sha1': hashlib.sha1(at.getvalue()).hexdigest(), 'size': len(at.getvalue()), 'last_modified': '2026-12-14T00:00:00Z'}]}
        return out

    def index(self, *builds):
        return {p: {'versions': [b[p] for b in builds if p in b]} for p in new.PLATFORMS.values()}

    def fetch(self, url, to):
        name = new.urllib.parse.unquote(url.removeprefix(new.SITE))
        self.asked.append(name)
        to.write_bytes(self.packages[name])

    def said(self, does, *a, **k):
        with contextlib.redirect_stdout(io.StringIO()) as out:
            code = does(*a, **k)
        return code, out.getvalue()

    def look(self, *builds):
        return self.said(new.look, self.index(*builds), today=datetime.date(2026, 12, 24))

    def take(self, index, v=NEW):
        return self.said(new.take, index, v, self.d / 'cef', self.fetch)

    def pins(self):
        chromium.NAMED.write_text(f'# chromium-156.0.1 (launcher, CEF_WANTED: {OLD})\n#   windows64   {"0" * 40}      macosarm64  {"1" * 40}\n'
                                  f'#   linux64     {"2" * 40}      macosx64    {"3" * 40}\n# the rest\n'
                                  + ''.join(f'{"a" * 64}  {s}/{n}\n' for s in new.PLATFORMS for n in ('LICENSE.txt', 'gone.dat')))
        return chromium.NAMED.read_text(), new.CMAKE.read_text()

    def test_look(self):
        have = self.build(OLD)
        code, said = self.look(have)
        self.assertEqual((code, 'nothing newer' in said, '10 days ago' in said), (0, True, True))
        code, said = self.look(have, self.build(NEW))
        self.assertEqual((code, f'NEWER on its line: {NEW}' in said), (3, True))
        code, said = self.look(have, self.build(version('158.0.1', '158.0.1.1')))
        self.assertEqual((code, 'a short line, not for us: 158' in said), (0, True))
        code, said = self.look(have, self.build(version('160.0.1', '160.0.1.1')))
        self.assertEqual((code, 'MOVE to line 160' in said), (3, True))

    def test_look_passes_over_what_not_every_system_has(self):
        some, beta = self.build(NEW), self.build(version('160.0.1', '160.0.1.1'))
        del some['macosx64']
        for b in beta.values():
            b['channel'] = 'beta'
        self.assertEqual(self.look(self.build(OLD), some, beta)[0], 0)

    def test_take(self):
        self.pins()
        index = self.index(self.build(OLD), self.build(NEW))
        said = self.take(index)[1]
        files, cmake = chromium.NAMED.read_text(), new.CMAKE.read_text()
        self.assertEqual(cmake, f'# above\nset(CEF_WANTED "{NEW}")\nset(REKIT_WINDOW_CHROMIUM "chromium-156.0.2" CACHE INTERNAL "x")\n# below\n')
        self.assertTrue(files.startswith(f'# chromium-156.0.2 (launcher/src/window/CMakeLists.txt, CEF_WANTED: {NEW})\n#   windows64   '))
        self.assertIn('\n# the rest\n', files)
        for platform in new.PLATFORMS.values():
            self.assertIn(next(f['sha1'] for f in index[platform]['versions'][1]['files'] if f['type'] == 'minimal'), files)
        for system in new.PLATFORMS:
            self.assertEqual(chromium.named(system), {n: chromium.sum_of(f) for n, f in chromium.shipped(system, self.d / 'cef' / system).items()})
        self.assertIn('GONE: gone.dat', said)
        self.assertIn('NEW: Release/libcef.dll', said)
        self.assertNotIn('NAME GONE', said)
        self.assertEqual([l for l in said.splitlines() if 'NOT SHIPPED' in l], ['  NOT SHIPPED, and new to us: Resources/needed.dat'] * 2)
        self.assertEqual(len(self.asked), 4)
        self.take(index)  # again: nothing fetched, nothing changed
        self.assertEqual((len(self.asked), chromium.NAMED.read_text(), new.CMAKE.read_text()), (4, files, cmake))

    def test_names_gone(self):
        self.pins()
        new.APP.write_text(new.APP.read_text().replace('FeatureTwo', 'FeatureRenamed'))
        self.assertEqual(new.names_used(), ['disable-this', 'use-mock-keychain', 'FeatureOne', 'FeatureRenamed'])
        said = self.take(self.index(self.build(NEW)))[1]
        self.assertEqual([l.split(' (')[0] for l in said.splitlines() if l.startswith('NAME')], [f'NAME GONE on {s}: FeatureRenamed' for s in new.PLATFORMS])

    def refused(self, why, index, v=NEW):
        was = self.pins()
        with self.assertRaisesRegex(chromium.Refused, why):
            self.take(index, v)
        self.assertEqual((chromium.NAMED.read_text(), new.CMAKE.read_text()), was)
        shutil.rmtree(self.d / 'cef', ignore_errors=True)

    def test_refused_and_nothing_written(self):
        build = self.build(NEW)
        name = f'cef_binary_{NEW}_macosx64_minimal.tar.xz'
        good, self.packages[name] = self.packages[name], b'other'
        self.refused('not the file CEF publishes', self.index(build))
        self.packages[name] = good
        self.refused('no stable "minimal" build', self.index(build), version('156.0.3', '156.0.10.11'))
        older = version('156.0.0', '156.0.10.8')
        self.refused('older than', self.index(self.build(older)), older)
        self.refused('windows: this CEF has no Release/v8_context_snapshot.bin', self.index(self.build(NEW, lack=['Release/v8_context_snapshot.bin'])))

    def test_another_unpacked_there(self):
        self.pins()
        self.take(self.index(self.build(NEW)))
        (self.d / 'cef/linux/include/cef_version.h').write_text(f'#define CEF_VERSION "{OLD}"\n')
        with self.assertRaisesRegex(chromium.Refused, 'another CEF'):
            self.take(self.index(self.build(NEW)))

    def test_get(self):
        """What the kit names, by the kit's own sum, for one system."""
        self.pins()
        old, newer = self.build(OLD), self.build(NEW)
        index, to = self.index(newer, old), self.d / 'mine/cef'
        text = chromium.NAMED.read_text()
        for system, platform in new.PLATFORMS.items():
            text = new.re.sub(rf'\b({platform}\s+)[0-9a-f]{{40}}', lambda m: m[1] + old[platform]['files'][1]['sha1'], text)
        chromium.NAMED.write_text(text)
        get = lambda: self.said(new.get_ours, lambda: index, to, 'linux', fetch=self.fetch)
        self.assertEqual(get()[0], 0)
        self.assertEqual(self.asked, [f'cef_binary_{OLD}_linux64_minimal.tar.xz'])
        self.assertIn(OLD, (to / 'include/cef_version.h').read_text())
        self.assertEqual([f.name for f in to.parent.iterdir()], ['cef'])   # nothing left beside it
        self.assertIn('already', get()[1])
        self.assertEqual(len(self.asked), 1)
        (to / 'include/cef_version.h').write_text('another')
        with self.assertRaisesRegex(chromium.Refused, 'something else'):
            get()
        shutil.rmtree(to)
        self.packages[self.asked[0]] = b'other'
        with self.assertRaisesRegex(chromium.Refused, 'not the file the kit was tried with'):
            get()
        self.assertEqual(list(to.parent.iterdir()), [])
        with self.assertRaisesRegex(chromium.Refused, 'no longer offers'):
            index = self.index(newer)
            get()


if __name__ == '__main__':
    unittest.main()
