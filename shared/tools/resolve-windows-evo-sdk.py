#!/usr/bin/env python3
"""Resolve and download one complete main-branch EVO nightly SDK snapshot."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import time
from urllib.error import HTTPError, URLError
from urllib.parse import quote
from urllib.request import Request, urlopen

CORE = "amzxyz/librime-evo"
PLUGINS = {"lua": "amzxyz/librime-evo-lua", "octagram": "amzxyz/librime-evo-octagram"}
SHA = re.compile(r"[0-9a-f]{40}")
HASH = re.compile(r"[0-9a-f]{64}")
TAG = "latest"


def api(path):
    headers = {"Accept": "application/vnd.github+json", "User-Agent": "wanxiang-ime-ci",
               "X-GitHub-Api-Version": "2022-11-28"}
    if token := os.environ.get("GH_TOKEN"):
        headers["Authorization"] = "Bearer " + token
    url = "https://api.github.com/repos/" + path
    try:
        with urlopen(Request(url, headers=headers), timeout=30) as response:
            return json.load(response)
    except HTTPError as exc:
        # A repository-scoped Actions token can be denied access to other
        # repositories even though their release metadata is public.
        if "Authorization" not in headers or exc.code not in (401, 403, 404):
            raise
        headers.pop("Authorization")
        with urlopen(Request(url, headers=headers), timeout=30) as response:
            return json.load(response)


def assets_for_release(release, commit):
    if (release["tag_name"] != TAG or release["draft"] or
            release["target_commitish"] != "main" or not SHA.fullmatch(commit)):
        raise ValueError("Expected published EVO main nightly")
    assets = []
    for arch in ("x64", "x86"):
        name = f"rime-{commit[:7]}-Windows-msvc-{arch}.7z"
        matches = [a for a in release["assets"] if a["name"] == name and a["state"] == "uploaded"]
        if len(matches) != 1:
            raise ValueError(f"Nightly not complete for {commit[:7]}: missing {name}")
        asset = matches[0]
        digest = asset.get("digest") or ""
        if not digest.startswith("sha256:") or not HASH.fullmatch(digest[7:]) or asset["size"] <= 0:
            raise ValueError(f"Missing SDK SHA256 or size: {name}")
        assets.append({"arch": arch, "name": name, "id": asset["id"], "sha256": digest[7:]})
    return assets


def check_main(commit):
    head = api(f"{CORE}/git/ref/heads/main")["object"]["sha"]
    if not SHA.fullmatch(head):
        raise ValueError("Invalid EVO main head")
    if head != commit:
        comparison = api(f"{CORE}/compare/{commit}...{head}?per_page=1")
        if comparison["status"] != "ahead":
            raise ValueError("Published EVO nightly is not on main")
        print(f"Main {head[:7]} is newer than its published SDK {commit[:7]}; using the latest available main build.")


def download(asset, dest):
    url = f"https://github.com/{CORE}/releases/download/{TAG}/{asset['name']}"
    with urlopen(Request(url, headers={"User-Agent": "wanxiang-ime-ci"}), timeout=60) as response:
        with dest.open("wb") as output:
            shutil.copyfileobj(response, output)
    with dest.open("rb") as stream:
        if hashlib.file_digest(stream, "sha256").hexdigest() != asset["sha256"]:
            raise ValueError(f"SDK checksum mismatch: {asset['name']}")


def revision(info, name):
    lines = [line.strip() for line in info.splitlines() if line.strip()]
    if lines.count(name) != 1 or lines.index(name) + 1 >= len(lines):
        raise ValueError(f"Missing or ambiguous SDK source: {name}")
    return lines[lines.index(name) + 1]


def full_revision(repository, described):
    # git describe --always emits an abbreviated SHA, exact tag, or tag-N-gSHA.
    suffix = re.search(r"(?:^|-g)([0-9a-f]{7,40})$", described)
    ref = suffix[1] if suffix else described
    if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._/-]*", ref):
        raise ValueError(f"Unexpected SDK source revision: {described}")
    commit = api(f"{repository}/commits/{quote(ref, safe='')}")["sha"]
    if not SHA.fullmatch(commit) or (suffix and not commit.startswith(ref)):
        raise ValueError(f"Invalid SDK source commit for {repository}")
    return commit


def resolve_snapshot(directory):
    # The nightly tag, not the moving HEAD, identifies the binary actually published.
    # Resolve fresh on each invocation; never choose a deleted asset from a git lock.
    tag = api(f"{CORE}/git/ref/tags/{TAG}")["object"]
    while tag["type"] == "tag":
        tag = api(f"{CORE}/git/tags/{tag['sha']}")["object"]
    if tag["type"] != "commit":
        raise ValueError("Nightly tag does not identify a commit")
    commit = tag["sha"]
    release = api(f"{CORE}/releases/tags/{TAG}")
    assets = assets_for_release(release, commit)
    check_main(commit)
    info = None
    for asset in assets:
        archive = directory / asset["name"]
        download(asset, archive)
        text = subprocess.check_output(
            ["7z", "e", "-so", str(archive), "version-info.txt"], timeout=30
        ).decode("utf-8-sig")
        if info is not None and text != info:
            raise ValueError("SDK source snapshots differ between architectures")
        info = text
    if full_revision(CORE, revision(info, "librime")) != commit:
        raise ValueError("Nightly SDK core revision does not match its tag")
    manifest = {"repository": CORE, "tag": TAG, "commit": commit,
                "release_id": release["id"], "assets": assets}
    for key, repo in PLUGINS.items():
        manifest[key + "_repository"] = repo
        manifest[key + "_commit"] = full_revision(repo, revision(info, repo))
    scheme = subprocess.check_output(
        [sys.executable, str(Path(__file__).with_name("bundle-wanxiang-scheme.py")), "--resolve"],
        text=True, timeout=60
    ).strip()
    if not SHA.fullmatch(scheme):
        raise ValueError("Invalid Wanxiang scheme commit")
    manifest["scheme"] = {"repository": "amzxyz/rime-wanxiang",
                          "ref": "rime-wanxiang-for-librime-evo", "commit": scheme}
    return manifest


def prepare(output):
    output.mkdir(parents=True, exist_ok=True)
    # Invalidate the previous snapshot before resolving a new one. Commit manifest
    # last, after both archives have passed their checksum and provenance checks.
    (output / "manifest.json").unlink(missing_ok=True)
    for attempt in range(4):
        try:
            with tempfile.TemporaryDirectory(dir=output) as stage:
                directory = Path(stage)
                manifest = resolve_snapshot(directory)
                for asset in manifest["assets"]:
                    (directory / asset["name"]).replace(output / asset["name"])
                pending = directory / "manifest.json"
                pending.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
                pending.replace(output / "manifest.json")
            print(f"Resolved published main EVO SDK: {manifest['commit']}")
            return manifest
        except (URLError, OSError, ValueError, subprocess.SubprocessError) as exc:
            if attempt == 3:
                raise SystemExit(f"Could not resolve complete EVO nightly: {exc}") from exc
            print(f"EVO nightly resolution failed; retrying entire snapshot: {exc}", file=sys.stderr)
            time.sleep(5 * (2 ** attempt))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", required=True, type=Path)
    prepare(parser.parse_args().output)
