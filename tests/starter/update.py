"""A launcher of a family that never had another one takes its next version by its own signed list, whose "launcher" has "next"
alone (tools/list/catalog_latest.py). All as docs/make-a-launcher.md, 13, has it: the sums signed (sums.py), the offer
(next_offer.py), the list written and signed (publish_catalog.py), with a key made here and a server on this computer for
every address. Hidden, silent, in a folder of its own.
  update.py <the family's repo> <the older launcher: its .app, .AppImage or unpacked folder> <folder>
<folder>: the newer release's packages of all three systems and the four next-<system>.json of its builds.
The older one ends as the newer. Its variables begin with family.json's "env_prefix"."""
import http.server, json, os, pathlib, re, shutil, ssl, subprocess, sys, tempfile, threading, time

KIT = pathlib.Path(__file__).resolve().parents[2]
repo, older, files = (pathlib.Path(a).resolve() for a in sys.argv[1:4])
WINDOWS, MAC = os.name == "nt", sys.platform == "darwin"
SITE = "https://meadow.example/launcher/catalog.json"


def run(*a, cwd, **env):
    r = subprocess.run([sys.executable, "-I", *map(str, a)], cwd=cwd, env={**os.environ, "PYTHONDONTWRITEBYTECODE": "1", **env}, capture_output=True, text=True)
    if r.returncode:
        sys.exit(f"{pathlib.Path(a[0]).name}: {r.returncode}\n{r.stdout[-1500:]}{r.stderr[-1500:]}")
    return r.stdout


with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as folder:
    at = pathlib.Path(folder).resolve()
    family = at / "family"
    for d in ("home", "pref", "usual", "games", "wd", "tmp", "talk", "app", "releases", "lists"):
        (at / d).mkdir()
    for d in ("packaging", "assets", "catalog"):
        shutil.copytree(repo / d, family / d)
    f = json.loads((repo / "family.json").read_text("utf-8"))
    prefix, name, stem = f["env_prefix"], f["self_repos"][0], f["self_stems"][0]
    key = {prefix + "SIGNING_KEY": str(at / "key.pem")}
    run(KIT / "tools/list/sign.py", "--new-key", at / "key.pem", cwd=repo)
    public = re.search(r"\b[0-9a-f]{64}\b", run(KIT / "tools/list/sign.py", "--public", cwd=repo, **key))[0]
    f["sources"] = {**f["sources"], "catalog": [SITE], "keys": [public]}
    (family / "family.json").write_text(json.dumps(f, indent=1), "utf-8")
    (at / "sources.json").write_text(json.dumps(f["sources"]), "utf-8")

    # the release: signed
    tag = next(m[1] for p in files.iterdir() if (m := re.match(re.escape(stem) + r"(v\d+\.\d+\.\d+)-", p.name)))
    for p in files.iterdir():
        if p.name.startswith(stem):
            shutil.copyfile(p, at / "releases" / p.name)
    run(KIT / "tools/list/sums.py", at / "releases", cwd=family, **key)
    owner = f["owner_address"].split("/")[1]
    release = {"tag_name": tag, "name": tag, "body": "What is new.", "draft": False, "prerelease": False, "html_url": f"https://github.com/{owner}/{name}/releases/tag/{tag}",
               "assets": [{"name": p.name, "size": p.stat().st_size, "browser_download_url": f"file://{p.as_posix()}"} for p in sorted((at / "releases").iterdir())]}
    games = family / json.loads((family / "packaging/packaging.json").read_text("utf-8"))["list"]
    listed = json.loads(games.read_text("utf-8"))
    repos, listed_home = {g["repo"] for g in listed["games"]}, listed["homes"][0]
    for r in repos:
        (at / "lists" / f"{r}.json").write_text("[]")
    (at / "lists" / f"{name}.json").write_text(json.dumps([release]))

    # the offer and the list
    text, n = re.subn(r'("releases": "[^"]*",)', rf'\1 "downloads": "https://github.com/{owner}/{{repo}}/releases/download/{{tag}}/{{name}}",', games.read_text("utf-8"), count=1)
    assert n == 1
    games.write_text(text, "utf-8")
    offer = family / "catalog/launcher-next.json"
    run(KIT / "tools/package/next_offer.py", "offer", offer, *sorted(files.glob("next-*.json")), cwd=family)
    offer.write_text(json.dumps({**json.loads(offer.read_text("utf-8")), "offer": True}), "utf-8")
    run(KIT / "tools/list/publish_catalog.py", at / "site", cwd=family, **key, **{prefix + "RELEASES_STANDIN": str(at / "lists")})
    listed = json.loads((at / "site/catalog.json").read_text("utf-8"))["launcher"]
    assert set(listed) == {"next"} and listed["next"]["tag"] == tag, listed

    asked, outside = [], []
    where = listed_home["releases"].split("?")[0]
    no_games = {where.replace("{repo}", r) for r in repos}

    class One(http.server.BaseHTTPRequestHandler):
        def log_message(self, *a):
            pass

        def do_GET(self):
            url = f"https://{self.headers.get('Host', '').split(':')[0]}{self.path}"
            asked.append(url)
            there = {SITE: at / "site/catalog.json", SITE + ".sig": at / "site/catalog.json.sig"}.get(url)
            if url.startswith(began := f"https://github.com/{owner}/{name}/releases/download/{tag}/"):
                there = at / "releases" / url[len(began):]
            if url.split("?")[0] in no_games:
                self.send_response(200), self.send_header("Content-Length", "2"), self.end_headers(), self.wfile.write(b"[]")
                return
            if there is None or not there.is_file():
                outside.append(url)
                self.send_response(404), self.send_header("Content-Length", "0"), self.end_headers()
                return
            self.send_response(200), self.send_header("Content-Length", str(there.stat().st_size)), self.end_headers()
            with open(there, "rb") as f:
                try:
                    shutil.copyfileobj(f, self.wfile, 1 << 20)
                except OSError:
                    pass

    openssl = shutil.which("openssl") or r"C:\Program Files\Git\usr\bin\openssl.exe"
    subprocess.run([openssl, "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "2", "-subj", "/CN=here", "-keyout", str(at / "server.key"), "-out", str(at / "server.pem")], check=True, capture_output=True)
    web = http.server.ThreadingHTTPServer(("127.0.0.1", 0), One)
    tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    tls.load_cert_chain(at / "server.pem", at / "server.key")
    web.socket = tls.wrap_socket(web.socket, server_side=True, do_handshake_on_connect=False)
    threading.Thread(target=web.serve_forever, daemon=True).start()
    for rc in (".curlrc", "_curlrc"):
        (at / "home" / rc).write_text(f'insecure\nconnect-to = "::127.0.0.1:{web.server_port}"\n' + ("ssl-no-revoke\n" if WINDOWS else ""))

    # the older launcher, a player's copy of it
    if MAC:
        subprocess.run(["ditto", str(older), str(at / "app" / older.name)], check=True)
        program = at / "app" / older.name / "Contents/MacOS" / f["program"]
    elif WINDOWS:
        shutil.copytree(older, at / "app" / older.name)
        program = at / "app" / older.name / (f["program"] + ".exe")
    else:
        program = at / "app" / (f["name"] + ".AppImage")
        shutil.copyfile(older, program), program.chmod(0o755)
    home = str(at / "home")
    keep = {k: os.environ[k] for k in ("PATH", "SystemRoot", "SYSTEMROOT", "WINDIR", "COMSPEC", "PATHEXT", "LANG", "ProgramData", "ProgramFiles", "NUMBER_OF_PROCESSORS") if k in os.environ}
    env = {**keep, **{k: home for k in ("HOME", "USERPROFILE", "APPDATA", "LOCALAPPDATA", "CFFIXED_USER_HOME", "CURL_HOME", "XDG_CACHE_HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME")},
           **{k: str(at / "tmp") for k in ("TMPDIR", "TMP", "TEMP")}, "SDL_VIDEO_DRIVER": "dummy", "SDL_AUDIO_DRIVER": "dummy", "SDL_MAC_BACKGROUND_APP": "1",
           **{prefix + k: v for k, v in {"PREF_ROOT": str(at / "pref"), "USUAL_FOLDER": str(at / "usual"), "GAMES_DIR": str(at / "games"), "COUNTS_TO": "http://127.0.0.1:9/", "REPORT_TO": "http://127.0.0.1:9/",
                                         "SOURCES_FILE": str(at / "sources.json"), "LIVE_CHECK": "1", "UPDATE_STAGE": "1", "LAUNCHER_PAGE_TEST": str(at / "talk"),
                                         "LAUNCHER_APP_ID": "5EC0FFEE-B278-4000-8000-0000000000A1"}.items()}}

    def version():
        said = subprocess.run([str(program), "--version"], env=env, stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=120).stdout
        return re.search(r"v?(\d+\.\d+\.\d+\S*)\s*$", said.splitlines()[0])[1]

    def start(wait, secs=120):
        shutil.rmtree(at / "talk"), (at / "talk").mkdir()
        for old in (at / "wd").glob("*.log"):
            old.unlink()
        with open(at / "out.txt", "wb") as out:
            p = subprocess.Popen([str(program), "--write-dir", str(at / "wd"), "--window", "1280x720", "--nosound", "--hidden"], env=env, stdin=subprocess.DEVNULL, stdout=out, stderr=out)
        log = lambda: "\n".join(x.read_text("utf-8", "replace") for x in (at / "out.txt", *(at / "wd").glob("*.log")))
        end = time.time() + secs
        while p.poll() is None and time.time() < end and not ("its pages have come up" in log() and re.search(wait, log())):
            time.sleep(.2)
        if p.poll() is None:
            with open(at / "talk/do", "ab") as f:
                f.write(b"eval 1 launcher.ask('quit')\n")
        try:
            p.wait(40)
        except subprocess.TimeoutExpired:
            p.kill(), p.wait()
        time.sleep(2)
        return log()

    was, text = version(), start(rf"update: (not staged|{re.escape(tag)} staged)")
    lines = "\n".join(re.findall(r".*(?:update|catalog).*", text)[-14:])
    got = [u.rsplit("/", 1)[1] for u in asked if f"/{tag}/" in u and not u.endswith((".sig", "SHA256SUMS"))]
    if f"update: {tag} staged" not in text or not got:
        sys.exit(f"{was} doesn't take {tag} from a list with \"next\" alone; asked for {got}\n{lines}")
    start("its pages have come up")
    now = version()
    if now != tag[1:] or now == was or outside:
        sys.exit(f"{was}, then {now}, not {tag}; asked for outside: {outside}\n{lines}")
    print(f'{was} took {tag} from a list with "next" alone, by {", ".join(sorted(set(got)))}, and is {now}')
