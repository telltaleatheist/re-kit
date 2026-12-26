"""The catalog's per-game switch for its sources (BT-63).

A game's entry in the list may carry "downloads": true or false. Switched off, the public file holds no
"original" and no "compact" for it at all; its source lists are kept in a private file outside the repo
(<PREFIX>ORIGINAL_SOURCES names it, a JSON object {"<game key>": {"original": [...], "compact": [...]}}). Switched on, the lists
come back from that file. A game with no "downloads" is left as it is. When the file changes, "revision" goes up by one.

    EXAMPLE_ORIGINAL_SOURCES=<private file> python3 -I extern/re-kit/tools/list/catalog_switch.py [<the list>]

publish_catalog.py does this first, so a flipped switch cannot be published half done. The edit is made on the file's
text, its layout kept.
"""
import json
import os
import pathlib
import re
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1] / 'package'))
import settings  # noqa: E402

FIELDS = ('original', 'compact')


def _skip_string(t, i):
    i += 1
    while t[i] != '"':
        i += 2 if t[i] == '\\' else 1
    return i + 1


def _match(t, i):
    """The index after the bracket or brace opening at t[i]."""
    depth = 0
    while True:
        c = t[i]
        if c == '"':
            i = _skip_string(t, i)
            continue
        if c in '[{':
            depth += 1
        elif c in ']}':
            depth -= 1
            if depth == 0:
                return i + 1
        i += 1


def game_spans(t):
    """(start, end) of each object in the top-level "games" array."""
    m = re.search(r'\n  "games"\s*:\s*\[', t)
    if not m:
        sys.exit('catalog_switch: no "games" array')
    end = _match(t, m.end() - 1)
    spans, i = [], m.end()
    while i < end - 1:
        c = t[i]
        if c == '{':
            j = _match(t, i)
            spans.append((i, j))
            i = j
        else:
            i += 1
    return spans


def _strip(obj, field):
    m = re.search(r',\s*"%s"\s*:\s*\[' % field, obj)
    if not m:
        return obj
    return obj[:m.start()] + obj[_match(obj, m.end() - 1):]


def _put(obj, field, value, indent):
    body = json.dumps(value, indent=2, ensure_ascii=False).replace('\n', '\n' + indent)
    close = obj.rindex('}')
    head = obj[:close].rstrip()
    return head + ',\n%s"%s": %s' % (indent, field, body) + '\n' + indent[:-2] + '}'


def apply(text, sources_path, variable='<PREFIX>ORIGINAL_SOURCES'):
    """(new text, [what was done]). Refuses a switch it cannot honor."""
    doc = json.loads(text)
    private = None
    notes = []

    def load():
        nonlocal private
        if private is None:
            if not sources_path:
                sys.exit(f'catalog_switch: {variable} names no private sources file')
            p = pathlib.Path(sources_path)
            private = json.loads(p.read_text()) if p.is_file() else {}
        return private

    spans = game_spans(text)
    games = doc['games']
    assert len(spans) == len(games)
    out, last, changed_private = [], 0, False
    for (a, b), g in zip(spans, games):
        out.append(text[last:a])
        last = b
        obj = text[a:b]
        sw = g.get('downloads')
        key = g.get('key')
        if sw is None:
            out.append(obj)
            continue
        if not isinstance(sw, bool):
            sys.exit(f'catalog_switch: {key}: "downloads" is not true or false')
        has = [f for f in FIELDS if f in g]
        if not sw and has:
            keep = load().setdefault(key, {})
            for f in has:
                if keep.get(f) != g[f]:
                    keep[f] = g[f]
                    changed_private = True
                obj = _strip(obj, f)
            notes.append(f'{key}: switched off, its sources moved to the private file')
        elif sw and not has:
            keep = load().get(key) or {}
            fields = [f for f in FIELDS if keep.get(f)]
            if not fields:
                sys.exit(f'catalog_switch: {key}: "downloads" is on but the private sources file has none for it: not published')
            for f in fields:
                obj = _put(obj, f, keep[f], '      ')
            notes.append(f'{key}: switched on, its sources brought back from the private file')
        out.append(obj)
    out.append(text[last:])
    new = ''.join(out)
    if changed_private:
        p = pathlib.Path(sources_path)
        p.write_text(json.dumps(private, indent=2, ensure_ascii=False) + '\n')
        notes.append(f'the private sources file written ({p.name})')
    if new != text:
        rev = doc.get('revision')
        if not isinstance(rev, int):
            sys.exit('catalog_switch: no integer "revision"')
        new, n = re.subn(r'("revision"\s*:\s*)%d\b' % rev, lambda m: m.group(1) + str(rev + 1), new, count=1)
        assert n == 1
        notes.append(f'revision {rev} -> {rev + 1}')
    return new, notes


def main():
    try:
        s = settings.Settings()
    except settings.Refused as e:
        sys.exit(f'catalog_switch: {e}')
    cat = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else s.list
    text = cat.read_text()
    new, notes = apply(text, os.environ.get(s.var('ORIGINAL_SOURCES')), s.var('ORIGINAL_SOURCES'))
    if new != text:
        cat.write_text(new, newline='\n')
    for n in notes:
        print(f'catalog_switch: {n}')
    if not notes:
        print('catalog_switch: nothing to change')


if __name__ == '__main__':
    main()
