#!/usr/bin/env python3
"""A family's installer script, one .iss: its names, then installer.iss with the family's own steps in their places.

    installer.py <to.iss> [<build folder>]

Run in the family's repo. The names come from its settings (settings.py), the icon goes beside <to.iss>. The steps are
packaging/installer-extra.iss, if there is one: each part after a line ";@ <where>", put at that line of installer.iss.
"""
import pathlib
import re
import subprocess
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import settings  # noqa: E402

HERE = pathlib.Path(__file__).resolve().parent
EXTRA = 'packaging/installer-extra.iss'
MARK = re.compile(r'(?m)^;@ (.*?)[ \t]*$\n?')


def defines(s, icon):
    f, p = s.f, s.p
    record = pathlib.PurePosixPath(f['root_record'])
    return {'RealAppId': f['setup_app_id'].upper(), 'FamilyName': f['name'], 'LauncherName': f['launcher'], 'Program': f['program'], 'Stem': s.stem,
            'ShortcutName': f['window_title'], 'ShortcutComment': p['comment'], 'RootRecordStem': record.stem, 'RootRecordEnd': record.suffix,
            'UpdateFolderName': f['temp_stem'] + 'update', 'Publisher': p['publisher'], 'About': p['about'], 'Kept': p['kept'], 'IconFile': str(icon)}


def extra(repo):
    at = pathlib.Path(repo) / EXTRA
    if not at.is_file():
        return {}
    parts = MARK.split(at.read_text(encoding='utf-8'))
    if any(l.strip() and not l.startswith(';') for l in parts[0].splitlines()):
        raise settings.Refused(f'{at}: a line before the first ";@ <where>"')
    out = {}
    for where, text in zip(parts[1::2], parts[2::2]):
        if where in out:
            raise settings.Refused(f'{at}: ";@ {where}" twice')
        out[where] = text.rstrip() + '\n'
    return out


def joined(s, icon):
    ours, base = extra(s.repo), (HERE / 'installer.iss').read_text(encoding='utf-8')
    places = MARK.findall(base)
    for where in ours:
        if where not in places:
            raise settings.Refused(f'{s.repo / EXTRA}: ";@ {where}" is no place in the installer: {", ".join(places)}')
    names = defines(s, icon)
    for k, v in names.items():
        if '"' in v:
            raise settings.Refused(f'{k} ({v}): an installer can\'t take a "')
    return '; Made by installer.py: not to be edited.\n' + ''.join(f'#define {k} "{v}"\n' for k, v in names.items()) + MARK.sub(lambda m: ours.get(m[1], ''), base)


def main():
    a = sys.argv[1:]
    if len(a) not in (1, 2):
        sys.exit(__doc__)
    try:
        s = settings.built(a[1])[0] if len(a) == 2 else settings.Settings().for_package()
        to = pathlib.Path(a[0]).resolve()
        icon = to.with_suffix('.ico')
        subprocess.run([sys.executable, '-I', str(HERE / 'parts.py'), 'ico', str(icon)], check=True)
        to.write_bytes(('\ufeff' + joined(s, icon)).replace('\n', '\r\n').encode('utf-8'))  # Inno reads a file with a BOM as UTF-8
    except settings.Refused as e:
        sys.exit(f'installer.py: {e}')
    except subprocess.CalledProcessError as e:
        sys.exit(e.returncode)


if __name__ == '__main__':
    main()
