"""Run in temporary profiles. No desktop credentials or live input methods are accessed."""

import ctypes as c
import hashlib
import json
from http.server import HTTPServer, BaseHTTPRequestHandler
from pathlib import Path
import sys
import tempfile
from threading import Thread

import yaml

lib = c.CDLL(str(Path(sys.argv[1]).resolve()))
free = c.CDLL(None).free
free.argtypes = [c.c_void_p]
callback = c.CFUNCTYPE(c.c_bool, c.c_char_p, c.c_void_p)
lib.WXResources.argtypes = lib.WXChangeLocation.argtypes = [c.c_char_p] * 3 + [callback, c.c_void_p]
lib.WXWebDAV.argtypes = [c.c_char_p] * 3
lib.WXResources.restype = lib.WXChangeLocation.restype = lib.WXWebDAV.restype = c.c_void_p
lib.WXNextSync.argtypes = [c.c_char_p, c.c_int64]
lib.WXNextSync.restype = c.c_int64


def parse(ptr, fail=False):
    assert ptr
    try:
        value = json.loads(c.string_at(ptr))
        assert ("error" in value) == fail, value
        return value
    finally:
        free(ptr)


def resources(root):
    build = root / "build"
    build.mkdir()
    shared = root / "shared"
    shared.mkdir()
    (build / "default.yaml").write_text("schema_list: [{schema: demo}]")
    base = {"schema": {"schema_id": "demo", "name": "Demo"}, "build": {
        "$aux_code": {"type": "auxiliary", "aux": {"$test": []}},
        "$words": {"type": "dictionary", "packs": ["original"]},
        "$extra": {"type": "rewrite", "files": ["base.txt"]}}}
    path = "demo.schema.yaml"
    (shared / path).write_text(yaml.safe_dump(base))
    custom = root / "demo.custom.yaml"
    custom.write_text("patch:\n  menu/page_size: 9  # keep me\n")
    system = shared / "aux_code.yaml"
    system.write_text("default")
    local = root / "aux_code.yaml"
    local.write_text("private")
    reject = False

    @callback
    def rebuild(name, ctx):
        nonlocal reject
        if reject:
            reject = False
            return False
        doc = yaml.safe_load((shared / path).read_text())
        for key, value in yaml.safe_load(custom.read_text()).get("patch", {}).items():
            parts = key.split("/")
            if parts[0] != "build":
                continue
            obj = doc["build"][parts[1]]
            if key.endswith("/+"):
                obj[parts[2]].extend(value)
            else:
                obj[parts[2]] = value
        (build / path).write_text(yaml.safe_dump(doc))
        return True

    assert rebuild(None, None)
    (root / "resource_imports").mkdir()
    (root / "resource_imports/manifest.json").write_text("{}")
    for kind, symbol, field, file in [
        ("AUXILIARY", "$aux_code", "source", "own.yaml"),
        ("DICTIONARY", "$words", "packs", "new.dict.yaml"),
        ("REWRITE", "$extra", "files", "new.txt"),
    ]:
        incoming = root / file
        incoming.write_text("---\nname: new\nversion: '1'\n...\n词\tci\n")
        target = root / "resource_imports" / kind.lower() / file

        def run(action, fail=False):
            job = dict(scheme="demo", symbol=symbol, kind=kind, file=file,
                       action=action, paths=[str(incoming)])
            return parse(lib.WXResources(bytes(root), bytes(shared), json.dumps(job).encode(),
                                         rebuild, None), fail)

        assert len(run("list")["targets"]) == 3
        if field == "source":
            before = custom.read_text()
            custom.write_text(before + '  "build/$aux_code/source": manual.yaml\n')
            run("import", True)
            assert "manual.yaml" in custom.read_text() and not target.exists()
            custom.write_text(before)
        run("import")
        expected = str(target.relative_to(root)).removesuffix(".dict.yaml")
        assert expected in custom.read_text() and "# keep me" in custom.read_text()
        assert (field == "source") == ("/+" not in custom.read_text())
        assert system.read_text() == "default" and local.read_text() == "private"
        run("disable")
        assert expected not in custom.read_text() and target.exists()
        run("delete", True)
        assert not run("list")["bindings"][0]["enabled"]
        run("enable")
        before = custom.read_bytes(), target.read_bytes()
        incoming.write_text(incoming.read_text() + "新\txin\n")
        reject = True
        run("replace", True)
        assert before == (custom.read_bytes(), target.read_bytes())
        run("replace")
        assert target.read_bytes() == incoming.read_bytes()
        run("remove")
        assert target.is_file() and expected not in custom.read_text()
        assert yaml.safe_load(custom.read_text()) == {"patch": {"menu/page_size": 9}}
        assert system.read_text() == "default" and local.read_text() == "private"
        run("attach")
        run("remove")
        run("delete")
        assert incoming.is_file() and not target.exists() and run("list")["assets"] == []
    print("PASS 3 resource kinds, manual patches, reimport rollback, detach and explicit deletion")


class Dav(BaseHTTPRequestHandler):
    folders = {"/", "/home/", "/home/rime-sync/", "/home/rime-sync/phone/"}
    files = {}
    requests = []

    def log_message(self, *args):
        pass

    def etag(self, path):
        return '"' + hashlib.sha256(self.files[path]).hexdigest() + '"' if path in self.files else ""

    def reply(self, code, data=b""):
        self.requests.append((self.command, self.path))
        self.send_response(code)
        self.send_header("Content-Length", str(len(data)))
        if self.path in self.files:
            self.send_header("ETag", self.etag(self.path))
        self.end_headers()
        self.wfile.write(data)

    def do_PROPFIND(self):
        self.rfile.read(int(self.headers.get("Content-Length", 0)))
        if self.path not in self.folders:
            return self.reply(404)
        body = '<d:multistatus xmlns:d="DAV:">'
        for p in sorted(self.folders | self.files.keys()):
            if not p.startswith(self.path) or "/" in p[len(self.path):].rstrip("/"):
                continue
            kind = "<d:collection/>" if p in self.folders else ""
            body += (f"<d:response><d:href>{p}</d:href><d:propstat><d:prop><d:resourcetype>{kind}"
                     f"</d:resourcetype><d:getetag>{self.etag(p)}</d:getetag></d:prop>"
                     "<d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>")
        self.reply(207, (body + "</d:multistatus>").encode())

    def do_MKCOL(self):
        self.folders.add(self.path)
        self.reply(201)

    def do_GET(self):
        self.reply(200, self.files[self.path])

    def do_PUT(self):
        if self.path in self.files:
            assert self.headers["If-Match"] == self.etag(self.path)
        else:
            assert self.headers["If-None-Match"] == "*"
        self.files[self.path] = self.rfile.read(int(self.headers["Content-Length"]))
        self.reply(201)


def sync(root):
    profile = bytes(root)
    install = root / "installation.yaml"
    install.write_text("installation_id: desktop\nother: 12\n")
    local = root / "sync"
    (local / "desktop").mkdir(parents=True)
    backup = b"#@/db_name\tzc\n#@/db_type\tuserdb\n#@/record_count\t0\n#-------------------\n"
    (local / "desktop/zc.userdb.tsv").write_bytes(backup)
    (local / "desktop/private.txt").write_text("ignored")
    peer = "/home/rime-sync/phone/zc.userdb.tsv"
    Dav.files[peer] = backup.replace(b"\n", b"\r\n")
    Dav.files["/home/rime-sync/phone/private.txt"] = b"ignored"
    with HTTPServer(("127.0.0.1", 0), Dav) as server:
        Thread(target=server.serve_forever, daemon=True).start()

        def run(op, data=None, fail=False):
            return parse(lib.WXWebDAV(profile, op.encode(), json.dumps(data or {}).encode()), fail)

        config = dict(host="127.0.0.1", port=server.server_port, scheme="http", folder="home/rime-sync",
                      account="demo", password="local-fixture", enabled=True, mode=1, minutes=15)
        run("test", dict(config, folder="/home"), True)
        run("test", config)
        assert run("load") == {}
        run("save", config)
        assert "password" not in run("load")
        assert "local-fixture" not in (root / ".webdav/settings.json").read_text()
        assert lib.WXNextSync(profile, 100) == 1000
        assert run("sync") == {"downloaded": 1, "uploaded": 1}
        assert (local / "phone/zc.userdb.tsv").read_bytes() == Dav.files[peer]
        assert not (local / "phone/private.txt").exists()
        assert run("sync") == {"downloaded": 0, "uploaded": 0}
        assert all("private" not in p for _, p in Dav.requests)
        (local / "desktop/zc.userdb.tsv").write_bytes(backup + b"\n")
        assert run("sync")["uploaded"] == 1
        Dav.files["/home/rime-sync/desktop/zc.userdb.tsv"] = b"collision"
        run("sync", fail=True)
        run("disable")
        assert not lib.WXNextSync(profile, 100)
        server.shutdown()
    reload = callback(lambda *_: True)
    parse(lib.WXChangeLocation(profile, bytes(local), b"bad/name", reload, None), True)
    parse(lib.WXChangeLocation(profile, bytes(local), b"phone", reload, None), True)
    parse(lib.WXChangeLocation(profile, bytes(local), b"new", callback(lambda *_: False), None), True)
    assert (local / "desktop").exists() and not (local / "new").exists()
    parse(lib.WXChangeLocation(profile, bytes(local), b"new", reload, None))
    assert (local / "new/zc.userdb.tsv").is_file() and not (local / "desktop").exists()
    assert yaml.safe_load(install.read_text())["other"] == 12
    print("PASS WebDAV two profiles, CRLF, TSV only, incremental and conditional writes, ID rollback")


with tempfile.TemporaryDirectory() as path:
    resources(Path(path))
    sync(Path(path))
