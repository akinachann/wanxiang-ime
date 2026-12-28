#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Resolve and verify the published universal EVO SDK and its matching source files."""
import base64
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
import tarfile


REPOSITORY = "amzxyz/librime-evo"
PLUGINS = {
    "amzxyz/librime-evo-lua": "librime-lua.dylib",
    "amzxyz/librime-evo-octagram": "librime-octagram.dylib",
    "rime/librime-predict": "librime-predict.dylib",
}


def api(resource):
    return json.loads(subprocess.check_output(["gh", "api", resource]))


def source_file(repo, commit, path):
    info = api(f"repos/{repo}/contents/{path}?ref={commit}")
    if info.get("encoding") != "base64":
        raise ValueError(f"Missing source {repo}@{commit}/{path}")
    return base64.b64decode(info["content"])


def unpack(asset, output):
    name = asset["name"]
    archive = output / name
    subprocess.run(["gh", "release", "download", "latest", "--repo", REPOSITORY,
                    "--pattern", name, "--dir", output], check=True)
    with archive.open("rb") as stream:
        actual = "sha256:" + hashlib.file_digest(stream, "sha256").hexdigest()
    if asset.get("digest") != actual:
        raise ValueError(f"Checksum mismatch from EVO: {name}")
    with tarfile.open(archive, "r:bz2") as stream:
        stream.extractall(output, filter="data")


def main(output):
    output.mkdir(parents=True, exist_ok=False)
    release = api(f"repos/{REPOSITORY}/releases/tags/latest")
    assets = {asset["name"]: asset for asset in release["assets"]}
    names = [name for name in assets if re.fullmatch(r"rime-[0-9a-f]{7,40}-macOS-universal\.tar\.bz2", name)]
    if len(names) != 1:
        raise ValueError("Expected one universal macOS EVO release archive")
    name = names[0]
    deps = name.replace("rime-", "rime-deps-", 1)
    unpack(assets[name], output)
    unpack(assets[deps], output)

    info = dict(line.split(" ", 1) for line in (output / "version-info.txt").read_text().splitlines()
                if line and not line.startswith("RIME_PLUGINS="))
    abbreviation = name.split("-")[1]
    if info["librime"] != abbreviation:
        raise ValueError("EVO archive and version-info disagree")
    sources = {REPOSITORY: abbreviation, **{repo: info[repo] for repo in PLUGINS}}
    for repo, sha in sources.items():
        if not re.fullmatch(r"[0-9a-f]{7,40}", sha):
            raise ValueError(f"Invalid source SHA for {repo}")
    source_commits = {repo: api(f"repos/{repo}/commits/{sha}")["sha"] for repo, sha in sources.items()}
    if any(not re.fullmatch(r"[0-9a-f]{40}", sha) or not sha.startswith(sources[repo])
           for repo, sha in source_commits.items()):
        raise ValueError("Cannot resolve published source revisions")

    for library in PLUGINS.values():
        if not (output / "dist/lib/rime-plugins" / library).is_file():
            raise ValueError(f"Missing EVO plugin {library}")
    include = output / "include/rime"
    include.mkdir(parents=True, exist_ok=True)
    (include / "key_table.h").write_bytes(source_file(REPOSITORY, source_commits[REPOSITORY], "src/rime/key_table.h"))

    notices = output / "notices"
    notices.mkdir()
    for repo, sha in source_commits.items():
        license_info = api(f"repos/{repo}/license?ref={sha}")
        (notices / (repo.split("/")[-1] + ".txt")).write_bytes(base64.b64decode(license_info["content"]))
    receipt = {"sources": source_commits, "archives": {n: assets[n]["digest"] for n in (name, deps)}}
    (output / "evo-receipt.json").write_text(json.dumps(receipt, indent=2) + "\n")
    print(json.dumps(receipt, indent=2))


if __name__ == "__main__":
    main(Path(sys.argv[1]))
