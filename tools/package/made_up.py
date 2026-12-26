"""For the tests: a made-up family's repo, from the starter's own settings with an AppId and a bundle ID of its own."""
import json
import pathlib
import shutil
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import settings  # noqa: E402

STARTER = pathlib.Path(__file__).resolve().parents[2] / 'starter'


def repo(at, family={}, packaging={}, copy=()):
    """`family` and `packaging`: settings changed (None: taken out); `copy`: the starter's folders that come along."""
    at = pathlib.Path(at)
    for d in copy:
        shutil.copytree(STARTER / d, at / d, dirs_exist_ok=True)
    (at / 'packaging').mkdir(parents=True, exist_ok=True)
    f = {**settings.read(STARTER / 'family.json'), 'setup_app_id': '1D0C0F7E-5B1A-4B0C-9E55-8A3C5D2F1B01', **family}
    p = {**settings.read(STARTER / settings.FILE), 'mac_bundle_id': 'games.example.launcher', **packaging}
    for doc, to in ((f, at / 'family.json'), (p, at / settings.FILE)):
        to.write_text(json.dumps({k: v for k, v in doc.items() if v is not None}, indent=2, ensure_ascii=False) + '\n', encoding='utf-8')
    return at
