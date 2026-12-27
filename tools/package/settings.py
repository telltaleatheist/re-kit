#!/usr/bin/env python3
"""A family's packaging settings: packaging/packaging.json in its repo, and its family.json (docs/make-a-launcher.md, 13).
Every setting has to be there; one that is missing, empty, unknown or no good stops the build by its name.

    settings.py check                 the repo's, as far as they can be told before a build
    settings.py sh [<build folder>]   the names for the package scripts, from the family.json that was built in; with no build, before one
    settings.py cmd <build folder> <to.cmd>
    settings.py get <setting>         one of packaging.json's
Run in the family's repo.
"""
import json
import pathlib
import re
import shlex
import sys

FILE = 'packaging/packaging.json'
ART = 'assets/launcher'  # where the launcher looks for its pictures and pages (rekit_add_launcher's ASSETS_DIR)
WORDS = ('family', 'built_in_list', 'list', 'list_art', 'publisher', 'about', 'comment', 'program_comment', 'kept', 'copyright', 'mac_app', 'mac_bundle_id',
         'menu_comment', 'files_named')
LISTS = ('menu_keywords', 'art', 'public_hosts', 'never_in_package')  # an empty one is written []
# family.json's, as launcher/src/frontend/sdl/family.cpp asks for them
FAMILY = ('name', 'title', 'window_title', 'launcher', 'program', 'program_words', 'temp_stem', 'user_agent', 'env_prefix', 'owner_address', 'product', 'app', 'box_title',
          'own_folder', 'root_record', 'settings_file', 'counts_host', 'report_name', 'log_word', 'saves_words', 'setup_app_id')
BUILT = 'launcher-package.json'  # written into the build folder by rekit_add_launcher: {"version", "target", "family", "window"}, and "pages" when the build makes them


class Refused(Exception):
    pass


def text(at, doc, key):
    v = doc.get(key)
    if not isinstance(v, str) or not v.strip():
        raise Refused(f'{at}: "{key}" is ' + ('missing' if v is None else 'empty' if v == '' or isinstance(v, str) else 'not a text'))
    if any(ord(c) < 32 for c in v):
        raise Refused(f'{at}: "{key}" has a line break or another control character in it')
    return v


def texts(at, doc, key, empty=False):
    v = doc.get(key)
    if v is None:
        raise Refused(f'{at}: "{key}" is missing')
    if not isinstance(v, list) or not (v or empty) or any(not isinstance(i, str) or not i.strip() for i in v):
        raise Refused(f'{at}: "{key}" is ' + ('empty' if v in ([], '') else 'not a list of texts, or one of them is empty'))
    return v


def read(at):
    try:
        doc = json.loads(pathlib.Path(at).read_text(encoding='utf-8'))
    except FileNotFoundError:
        raise Refused(f'{at}: not there')
    except ValueError as e:
        raise Refused(f'{at}: not JSON: {e}')
    if not isinstance(doc, dict):
        raise Refused(f'{at}: not a JSON object')
    return doc


class Settings:
    """`p`: packaging.json; `f`: family.json."""

    def __init__(self, repo='.', family=None):
        self.repo = pathlib.Path(repo)
        at = self.repo / FILE
        if not at.is_file():
            raise Refused(f'no {FILE} in {self.repo.resolve().name}: run this in the launcher\'s own folder')
        p = self.p = read(at)
        if p.get('packaging') != 1:
            raise Refused(f'{at}: "packaging" is not 1')
        for k in WORDS:
            text(at, p, k)
        for k in LISTS:
            texts(at, p, k, empty=k != 'art')
        lic = p.get('licenses')
        if not isinstance(lic, dict) or any(not isinstance(v, str) or not v or '..' in k or k.startswith('/') for k, v in lic.items()):
            raise Refused(f'{at}: "licenses" is ' + ('missing' if lic is None else 'not {"<its folder in the package>/<file>": "<file in the repo>"}'))
        for k in sorted(set(p) - set(WORDS) - set(LISTS) - {'packaging', 'licenses'}):
            raise Refused(f'{at}: "{k}" is no setting')
        self.family_at = pathlib.Path(family) if family else self.repo / p['family']
        f = self.f = read(self.family_at)
        for k in FAMILY:
            text(self.family_at, f, k)
        for k in ('self_repos', 'self_stems'):
            texts(self.family_at, f, k)
        if not re.fullmatch(r'github\.com/[A-Za-z0-9_-]+', f['owner_address']):
            raise Refused(f'{self.family_at}: "owner_address" is not github.com/ and a user name')
        s = f.get('sources')
        if not isinstance(s, dict):
            raise Refused(f'{self.family_at}: "sources" is missing')
        for k in ('catalog', 'keys', 'unsigned_sums'):
            texts(self.family_at, s, k, empty=k != 'catalog')

    # ---- the list's (tools/list) ----
    owner = property(lambda self: self.f['owner_address'][len('github.com/'):])
    launcher_repo = property(lambda self: self.f['self_repos'][0])
    stem = property(lambda self: self.f['self_stems'][0])
    keys = property(lambda self: self.f['sources']['keys'])
    list = property(lambda self: self.repo / self.p['list'])
    built_in = property(lambda self: self.repo / self.p['built_in_list'])
    list_art = property(lambda self: self.repo / self.p['list_art'])
    next_file = property(lambda self: self.list.parent / 'launcher-next.json')
    art = property(lambda self: self.repo / ART)

    def var(self, name):
        """The full name of the family's own variable."""
        return self.f['env_prefix'] + name

    def for_package(self):
        """What a package needs on top: names that are good for a folder, a Setup and a menu, and nobody else's."""
        p, f, at, of = self.p, self.f, self.repo / FILE, self.family_at
        for k in ('name', 'launcher', 'window_title', 'root_record', 'temp_stem'):
            if re.search(r'["\\/:*?<>|{}%@]', f[k]) or f[k] != f[k].strip() or f[k].endswith('.'):
                raise Refused(f'{of}: "{k}" ({f[k]}): a folder or a menu can\'t have that name')
        for k, v in f.items():
            if isinstance(v, str) and re.search(r'@\w+@', v):
                raise Refused(f'{of}: "{k}" ({v}) was not filled in')
        if not re.fullmatch(r'[a-z0-9][a-z0-9-]*', f['program']):
            raise Refused(f'{of}: "program" ({f["program"]}): lowercase letters, digits and - only')
        if not re.fullmatch(r'[0-9A-Fa-f]{8}(-[0-9A-Fa-f]{4}){3}-[0-9A-Fa-f]{12}', f['setup_app_id']):
            raise Refused(f'{of}: "setup_app_id" ({f["setup_app_id"]}) is not one: python3 -c "import uuid; print(uuid.uuid4())" makes one')
        if not re.search(r'[1-9a-fA-F]', f['setup_app_id'].replace('4000-8000', '')):
            raise Refused(f'{of}: "setup_app_id" is still the starter\'s, with the zeros: make your own, once: python3 -c "import uuid; print(uuid.uuid4())"')
        for k in ('self_stems', 'self_repos'):
            for v in f[k]:
                if not re.fullmatch(r'[A-Za-z0-9][A-Za-z0-9._-]*', v):
                    raise Refused(f'{of}: "{k}" ({v}): letters, digits, ., _ and - only')
        if not re.fullmatch(r'[A-Za-z0-9-]+(\.[A-Za-z0-9-]+)+', p['mac_bundle_id']) or p['mac_bundle_id'].startswith('com.example.'):
            raise Refused(f'{at}: "mac_bundle_id" ({p["mac_bundle_id"]}) is not one of your own, as com.your-site.your-launcher')
        if re.search(r'["\\/:<>&]', p['mac_app']) or p['mac_app'].endswith('.app'):
            raise Refused(f'{at}: "mac_app" ({p["mac_app"]}): the app\'s name without .app, and without " \\ / : < > &')
        if not re.fullmatch(r'[a-z0-9][a-z0-9-]*', p['files_named']):
            raise Refused(f'{at}: "files_named" ({p["files_named"]}): lowercase letters, digits and - only')
        for k in ('publisher', 'about', 'comment', 'program_comment', 'kept'):
            if re.search(r'["{}%]', p[k]):
                raise Refused(f'{at}: "{k}": without " {{ }} %')
        for k in ('comment', 'about', 'publisher'):
            if len(p[k]) > 250:
                raise Refused(f'{at}: "{k}" is longer than 250 letters')
        for h in p['public_hosts']:
            if not re.fullmatch(r'[a-z0-9-]+(\.[a-z0-9-]+)+', h):
                raise Refused(f'{at}: "public_hosts" ({h}) is not a plain host')
        return self


def built(folder, repo='.'):
    """(Settings, version) of what was built there."""
    at = pathlib.Path(folder) / BUILT
    said = read(at)
    return Settings(repo, text(at, said, 'family')).for_package(), text(at, said, 'version')


def pages(build):
    """The folder of the finished pages, when the build made them (rekit_add_launcher's PAGES_DIR), or None."""
    at = pathlib.Path(build) / BUILT
    said = read(at)
    if 'pages' not in said:
        return None
    folder = pathlib.Path(text(at, said, 'pages'))
    if not (folder / 'index.html').is_file():
        raise Refused(f'{at}: "pages" is {folder}, and no index.html is there: did the build make them?')
    return folder


def names(s, version='', build=None):
    f, said = s.f, read(pathlib.Path(build) / BUILT) if build else {}
    return {**{f'P_{k.upper()}': text(BUILT, said, k) for k in ('target', 'window') if build}, 'P_PAGES': f.get('pages', ''), 'P_PAGES_DIR': str(build and 'pages' in said and said['pages'] or s.art / 'pages'), 'P_NAME': f['name'], 'P_PROGRAM': f['program'], 'P_STEM': s.stem + version, 'P_VERSION': version, 'P_FILES': s.p['files_named'], 'P_SHOWN': f['window_title'],
            'P_MAC_APP': s.p['mac_app'], 'P_BUNDLE_ID': s.p['mac_bundle_id'], 'P_ENV': f['env_prefix'], 'P_FAMILY': str(s.family_at)}


def main():
    a = sys.argv[1:]
    try:
        if a == ['check']:
            Settings()
        elif len(a) in (1, 2) and a[0] == 'sh':
            for k, v in (names(*built(a[1]), a[1]) if len(a) == 2 else names(Settings())).items():
                print(f'{k}={shlex.quote(v)}')
        elif len(a) == 3 and a[0] == 'cmd':
            said = names(*built(a[1]), a[1])
            said['P_WINDOW'] = said['P_WINDOW'].replace('/', '\\')
            for k in ('P_NAME', 'P_PROGRAM', 'P_STEM', 'P_VERSION', 'P_TARGET', 'P_WINDOW'):
                if re.search(r'[&^!]', said[k]):
                    raise Refused(f'{said["P_FAMILY"]}: {said[k]}: Windows\' scripts can\'t take & ^ !')
            pathlib.Path(a[2]).write_text(''.join(f'set "{k}={v}"\n' for k, v in said.items() if k in ('P_NAME', 'P_PROGRAM', 'P_STEM', 'P_VERSION', 'P_TARGET', 'P_WINDOW')), encoding='utf-8')
        elif len(a) == 2 and a[0] == 'get':
            v = Settings().p.get(a[1])
            if v is None:
                raise Refused(f'{FILE}: "{a[1]}" is no setting')
            print(v if isinstance(v, str) else '\n'.join(v))
        else:
            sys.exit(__doc__)
    except Refused as e:
        sys.exit(f'settings.py: {e}')


if __name__ == '__main__':
    main()
