#!/usr/bin/env python3
# Fails when any file under a package folder carries a local path or the
# building user's name: every byte of every file, as
# ASCII and as UTF-16, so a library's built-in strings count too (FFmpeg's
# configure line once carried the build folder). The public GitHub address
# (github.com/<user>, and the updater's api.github.com/repos/<user>) is the one
# allowed use of the name, with the same on the family's own mirrors (packaging.json's "public_hosts"). A compiler may store that address in overlapping
# pieces (GCC's immediate stores of a short string: "...repos/tel" then
# "telltale..."), so the name may follow the address and a first part of
# itself.
# --known <list> ("<sum>  <name>" lines, written by the kit's tools/window/chromium.py and nothing else): a file with one
# of those sums is Chromium's own, whose web addresses hold "/home/". It is searched for the names alone. Nothing is let
# through by its name or its folder (docs/launcher-window.md, A package's Chromium).
# Usage: check_paths.py <folder> [--known <list>] [extra name ...]   (make_app.sh, make-appimage.sh), in the family's repo
import getpass, hashlib, os, re, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import settings

try:
    HOSTS = [h.encode() for h in settings.Settings().p['public_hosts']]
except settings.Refused as e:
    sys.exit(f'check_paths.py: {e}')

root = sys.argv.pop(1)
known = set()
if sys.argv[1:2] == ['--known']:
    known = {l.split('  ', 1)[0] for l in open(sys.argv[2], encoding='utf-8') if l.strip()}
    del sys.argv[1:3]
names = {n for n in [getpass.getuser(), os.environ.get('SUDO_USER', ''),
                     os.path.basename(os.path.expanduser('~'))] + sys.argv[1:] if len(n) >= 4}
words = [b'/Volumes/', b'/Users/', b'/home/', b'C:\\Users\\', b'C:/Users/'] + [n.encode() for n in sorted(names)]
pat = re.compile(b'|'.join(re.escape(w) for w in words))
own = re.compile(b'|'.join(re.escape(n.encode()) + b'|' + re.escape(n.encode('utf-16-le')) for n in sorted(names)) or rb'(?!)')
pat16 = re.compile(b'|'.join(re.escape(w.decode().encode('utf-16-le')) for w in words))
# A mirror's addresses: <host>/<user> and its .../api/v1/repos/<user>, and the name inside that host name itself.
allowed = re.compile(rb'(?:github\.com/(?:repos/)?|raw\.githubusercontent\.com/' + b''.join(b'|' + re.escape(h) + rb'/(?:api/v1/repos/)?' for h in HOSTS) +
                     rb')([A-Za-z0-9-]{0,16})$', re.I)


def in_public_host(data, m):
    for h in HOSTS:
        lo = max(0, m.start() - len(h))
        at = data[lo:m.end() + len(h)].lower().find(h)
        if at != -1 and lo + at <= m.start() and m.end() <= lo + at + len(h):
            return True
    return False

bad = []
for d, _, files in os.walk(root):
    for f in files:
        p = os.path.join(d, f)
        if os.path.islink(p):
            continue
        data = open(p, 'rb').read()
        if known and hashlib.sha256(data).hexdigest() in known:
            m = own.search(data)
            if m:
                bad.append(f"{os.path.relpath(p, root)}: Chromium's own, and it has {m.group()!r}")
            continue
        for m in pat.finditer(data):
            a = allowed.search(data[max(0, m.start() - 48):m.start()])
            if a and m.group().lower().startswith(a.group(1).lower()):
                continue
            if in_public_host(data, m):
                continue
            ctx = data[max(0, m.start() - 30):m.end() + 50]
            bad.append(f"{os.path.relpath(p, root)}: {ctx.decode('latin-1')!r}")
            break
        else:
            if pat16.search(data):
                bad.append(f"{os.path.relpath(p, root)}: (UTF-16)")
for b in bad:
    print('local path or user name in the package:', b)
if bad:
    sys.exit(1)
print(f"check_paths: no local path or user name in {root}")
