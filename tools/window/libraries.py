#!/usr/bin/env python3
"""Linux: the libraries Chromium needs of the system, for the systems that lack one (docs/launcher-window.md, A package's
libraries). Each goes from the building system (Ubuntu or Debian) into <folder>/libraries/<name>/<name>, where the window
looks only for what a system doesn't have (window/libraries_linux.h). LEFT ones are never brought: they belong to the
system, and the launcher names one that is missing.

    libraries.py <the package's chromium folder> <licenses folder>
"""
import pathlib
import re
import shutil
import subprocess
import sys

# glibc and the compiler's (the launcher itself needs them), X11's own, the graphics, sound and system services' clients.
LEFT = re.compile(r'(ld-linux-x86-64|lib(c|m|dl|rt|pthread|resolv|util|gcc_s|X11|xcb|Xext|Xau|Xdmcp|bsd|md|gbm|drm|asound|udev|systemd|cap|dbus-1|fontconfig|freetype|expat|z|selinux))\.so')
# What a library opens by itself, beside it.
WITH = {'libnss3.so': ('libsoftokn3.so', 'libsoftokn3.chk', 'libfreebl3.so', 'libfreebl3.chk', 'libfreeblpriv3.so', 'libfreeblpriv3.chk', 'libnssckbi.so')}


def needs(program):
    """{name: file} of all it loads, as the system's loader finds them."""
    out = subprocess.run(['ldd', str(program)], capture_output=True, text=True, check=True).stdout
    found = {}
    for l in out.splitlines():
        m = re.fullmatch(r'\s*(\S+) => (\S.*?)( \(0x[0-9a-f]+\))?', l)
        if m:
            if not m.group(2).startswith('/'):
                sys.exit(f'libraries.py: {m.group(1)}: this system lacks it itself')
            found[m.group(1)] = pathlib.Path(m.group(2))
    return found


def package_of(file):
    for f in (file, file.resolve(), pathlib.Path('/usr') / str(file).lstrip('/')):
        r = subprocess.run(['dpkg', '-S', str(f)], capture_output=True, text=True)
        if r.returncode == 0:
            return r.stdout.split(':', 1)[0]
    sys.exit(f"libraries.py: {file}: no package's, so its license isn't known")


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    folder, licenses = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
    to = folder / 'libraries'
    shutil.rmtree(to, ignore_errors=True)
    packages, taken = {}, 0
    for name, file in sorted(needs(folder / 'libcef.so').items()):
        if LEFT.match(name):
            continue
        (to / name).mkdir(parents=True)
        for f, at in [(file, name)] + [(file.parent / n if (file.parent / n).exists() else file.parent / 'nss' / n, n) for n in WITH.get(name, ())]:
            shutil.copyfile(f.resolve(), to / name / at)
            (to / name / at).chmod(0o755 if '.so' in at else 0o644)
            packages.setdefault(package_of(f), []).append(at)
            taken += 1
    lines = []
    for p in sorted(packages):
        said = subprocess.run(['dpkg-query', '-W', '-f', '${Version}\t${source:Package}\t${source:Version}', p], capture_output=True, text=True, check=True).stdout.split('\t')
        (licenses / p).mkdir(parents=True, exist_ok=True)
        shutil.copyfile(pathlib.Path('/usr/share/doc') / p / 'copyright', licenses / p / 'copyright')
        lines.append(f'{p} {said[0]} (source {said[1]} {said[2]}): {", ".join(sorted(packages[p]))}\n')
    system = re.search(r'PRETTY_NAME="(.*)"', pathlib.Path('/etc/os-release').read_text()).group(1)
    (licenses / 'README.txt').write_text(f"""Libraries from {system}, unchanged, in the package's Chromium folder. One is used only on a system that
lacks its own. Each package's license is in the folder of its name; its source is at https://launchpad.net/ubuntu/+source/
followed by the source's name and version:

""" + ''.join(lines), encoding='utf-8')
    print(f'libraries.py: {taken} files of {len(packages)} packages')


if __name__ == '__main__':
    main()
