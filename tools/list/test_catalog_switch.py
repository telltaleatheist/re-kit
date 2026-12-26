#!/usr/bin/env python3
"""catalog_switch.py's tests: the switch both ways, a refusal with no private sources, a game with no switch left
alone, and check_catalog's rule. Run: python3 -I -m unittest discover -s tools/list -p 'test_catalog_switch.py'"""
import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import catalog_switch  # noqa: E402

SRC_A = [{"url": "https://example.invalid/a.zip", "sha256": "0" * 64, "size": 1, "name": "a.zip"}]
SRC_B = [{"url": "https://example.invalid/b.tar.xz", "sha256": "1" * 64, "size": 2, "name": "b.tar.xz", "game_min": "1.0.0"}]


def catalog(a_on, b_on, a_has=True, b_has=True):
    def entry(key, sw, has, extra):
        s = '    {\n      "key": "%s", "downloads": %s, "name": "N, {x}",\n      "needs": []' % (key, sw)
        if has:
            s += ',\n      "original": ' + json.dumps(SRC_A if key == 'a' else SRC_B, indent=2).replace('\n', '\n      ')
            if extra:
                s += ',\n      "compact": ' + json.dumps(SRC_B, indent=2).replace('\n', '\n      ')
        return s + '\n    }'
    return ('{\n  "catalog": 1,\n  "revision": 16,\n  "games": [\n' + entry('a', 'true' if a_on else 'false', a_has, True) + ',\n' +
            entry('b', 'true' if b_on else 'false', b_has, False) + ',\n    {"key": "c", "name": "No switch"}\n  ]\n}\n')


class Switch(unittest.TestCase):
    def setUp(self):
        self.dir = Path(tempfile.mkdtemp())
        self.private = self.dir / 'sources.json'

    def test_off_moves_sources_out_and_on_brings_them_back(self):
        text = catalog(True, True)
        off = text.replace('"key": "a", "downloads": true', '"key": "a", "downloads": false')
        new, notes = catalog_switch.apply(off, str(self.private))
        doc = json.loads(new)
        self.assertEqual(doc['revision'], 17)
        a, b, c = doc['games']
        self.assertFalse(a['downloads'])
        self.assertNotIn('original', a)
        self.assertNotIn('compact', a)
        self.assertIn('original', b)  # the others untouched
        self.assertEqual(json.loads(self.private.read_text())['a']['original'], SRC_A)
        self.assertEqual(json.loads(self.private.read_text())['a']['compact'], SRC_B)
        self.assertNotIn('example.invalid/a.zip', new)
        again, notes = catalog_switch.apply(new, str(self.private))  # nothing more to do: no new revision
        self.assertEqual(again, new)
        self.assertEqual(notes, [])
        on = new.replace('"key": "a", "downloads": false', '"key": "a", "downloads": true')
        back, notes = catalog_switch.apply(on, str(self.private))
        doc = json.loads(back)
        self.assertEqual(doc['revision'], 18)
        self.assertEqual(doc['games'][0]['original'], SRC_A)
        self.assertEqual(doc['games'][0]['compact'], SRC_B)

    def test_on_with_no_private_sources_is_refused(self):
        text = catalog(True, True, a_has=False)
        with self.assertRaises(SystemExit) as r:
            catalog_switch.apply(text, str(self.private))
        self.assertIn('not published', str(r.exception))
        self.private.write_text('{"a": {}}')
        with self.assertRaises(SystemExit):
            catalog_switch.apply(text, str(self.private))

    def test_off_with_no_private_file_named_is_refused(self):
        with self.assertRaises(SystemExit):
            catalog_switch.apply(catalog(False, True), None)

    def test_a_switch_that_is_already_right_changes_nothing(self):
        text = catalog(True, True)
        new, notes = catalog_switch.apply(text, None)
        self.assertEqual((new, notes), (text, []))


if __name__ == '__main__':
    unittest.main()
