"""Exercise Windows WebDAV against a loopback collection shared with a fixture."""
from base64 import b64encode
from email.utils import formatdate
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from subprocess import run
from sys import argv
from tempfile import TemporaryDirectory
from threading import Thread
from urllib.parse import quote, unquote, urlsplit
from xml.etree.ElementTree import Element, SubElement, tostring


ROOT = "/dav/home/rime-sync/"
ANDROID = ROOT + "Android/wanxiang.userdb.tsv"
WINDOWS = ROOT + "Windows+1/wanxiang.userdb.tsv"
HEADER = b"#@/db_type\tuserdb\n#@/record_count\t0\n#\n"
DATE = formatdate(1760000000, usegmt=True)


class Fixture(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    collections = {"/dav/", "/dav/home/", ROOT, ROOT + "Android/"}
    files = {ANDROID: (HEADER + b"# android\n", '"a"')}
    preconditions: list[str] = []

    def request_path(self) -> str:
        return unquote(urlsplit(self.path).path)

    def reply(self, status: int, body: bytes = b"", **headers: str) -> None:
        self.send_response(status)
        self.send_header("Content-Length", str(len(body)))
        for name, value in headers.items():
            self.send_header(name.replace("_", "-"), value)
        self.end_headers()
        if body:
            self.wfile.write(body)

    def authorized(self) -> bool:
        expected = "Basic " + b64encode(b"tester:fixture").decode("ascii")
        if self.headers.get("Authorization") == expected:
            return True
        self.reply(401, WWW_Authenticate='Basic realm="fixture"')
        return False

    def do_PROPFIND(self) -> None:
        self.rfile.read(int(self.headers["Content-Length"]))
        if not self.authorized():
            return
        requested = self.request_path()
        if requested == "/dav/":
            self.reply(405)
            return
        if requested not in self.collections and requested not in self.files:
            self.reply(404)
            return
        listing = Element("{DAV:}multistatus")
        for name in sorted(self.collections | self.files.keys()):
            if name == requested:
                pass
            elif self.headers["Depth"] != "1" or not name.startswith(requested):
                continue
            elif "/" in name[len(requested):].rstrip("/"):
                continue
            item = SubElement(listing, "{DAV:}response")
            SubElement(item, "{DAV:}href").text = quote(name, safe="/")
            if name in self.files:
                # A WebDAV server may separate supported and missing properties.
                missing = SubElement(item, "{DAV:}propstat")
                SubElement(SubElement(missing, "{DAV:}prop"), "{DAV:}other")
                SubElement(missing, "{DAV:}status").text = "HTTP/1.1 404 Not Found"
            stat = SubElement(item, "{DAV:}propstat")
            props = SubElement(stat, "{DAV:}prop")
            resource = SubElement(props, "{DAV:}resourcetype")
            if name in self.collections:
                SubElement(resource, "{DAV:}collection")
            else:
                data, etag = self.files[name]
                SubElement(props, "{DAV:}getetag").text = etag
                SubElement(props, "{DAV:}getcontentlength").text = str(len(data))
                SubElement(props, "{DAV:}getlastmodified").text = DATE
            SubElement(stat, "{DAV:}status").text = "HTTP/1.1 200 OK"
        self.reply(207, tostring(listing, encoding="utf-8"), Content_Type="application/xml")

    def do_MKCOL(self) -> None:
        if not self.authorized():
            return
        name = self.request_path()
        if name in self.collections:
            self.reply(405)
        else:
            self.collections.add(name)
            self.reply(201)

    def do_GET(self) -> None:
        if not self.authorized():
            return
        data, etag = self.files[self.request_path()]
        if self.headers.get("If-Match") != etag:
            self.reply(412)
            return
        self.reply(200, data, ETag=etag, Last_Modified=DATE)

    def do_PUT(self) -> None:
        data = self.rfile.read(int(self.headers["Content-Length"]))
        if not self.authorized():
            return
        name = self.request_path()
        if name != WINDOWS:
            self.reply(403)
            return
        previous = self.files.get(name)
        condition = self.headers.get("If-Match" if previous else "If-None-Match")
        if condition != (previous[1] if previous else "*"):
            self.reply(412)
            return
        self.preconditions.append(condition)
        etag = f'"w{len(self.preconditions)}"'
        self.files[name] = data, etag
        self.reply(204 if previous else 201, ETag=etag)


def main() -> None:
    with TemporaryDirectory(prefix="wanxiang-webdav-") as root:
        with ThreadingHTTPServer(("127.0.0.1", 0), Fixture) as server:
            thread = Thread(target=server.serve_forever, daemon=True)
            thread.start()
            try:
                run([Path(argv[1]).resolve(), f"http://127.0.0.1:{server.server_port}/dav/",
                     root], check=True, timeout=60)
            finally:
                server.shutdown()
                thread.join()
        assert Fixture.preconditions == ["*", '"w1"'], Fixture.preconditions
        assert Fixture.files[ANDROID][0] == HEADER + b"# android\n"
        assert Fixture.files[WINDOWS][0] == HEADER + b"# windows\n# changed\n"


if __name__ == "__main__":
    main()
