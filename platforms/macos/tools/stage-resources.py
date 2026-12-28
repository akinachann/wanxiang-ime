#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
import hashlib
import json
from pathlib import Path
import plistlib
import re
import shutil
import sys
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "shared/tools"))
from desktop_scheme import desktop_english


def stage(project, sdk, scheme, app, version):
    if not re.fullmatch(r"(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)", version):
        raise ValueError(f"Invalid product version {version!r}")
    contents = app / "Contents"
    resources = contents / "Resources"
    shared = contents / "SharedSupport"
    shared.mkdir(parents=True)
    notices = resources / "Notices"
    shutil.copytree(sdk / "notices", notices)
    shutil.copy2(project / "LICENSE.txt", notices / "Squirrel-GPL.txt")
    shutil.copy2(sdk / "evo-receipt.json", resources)
    shutil.copy2(project / "../../shared/manifests/macos-upstream.json", resources)

    info = plistlib.loads((project / "resources/Info.plist").read_bytes())
    info["CFBundleVersion"] = version
    info["CFBundleShortVersionString"] = version
    (contents / "Info.plist").write_bytes(plistlib.dumps(info))

    for catalog in (project / "resources").glob("*.xcstrings"):
        languages = {}
        for key, item in json.loads(catalog.read_text())["strings"].items():
            for locale, value in item.get("localizations", {}).items():
                if unit := value.get("stringUnit"):
                    languages.setdefault(locale, {})[key] = unit["value"]
        for locale, strings in languages.items():
            folder = resources / f"{locale}.lproj"
            folder.mkdir(exist_ok=True)
            (folder / (catalog.stem + ".strings")).write_bytes(plistlib.dumps(strings, fmt=plistlib.FMT_BINARY))

    manifest = json.loads((scheme / "manifest.json").read_text())
    with (scheme / "wanxiang.zip").open("rb") as stream:
        if hashlib.file_digest(stream, "sha256").hexdigest() != manifest["sha256"]:
            raise ValueError("Bundled scheme checksum mismatch")
    with zipfile.ZipFile(scheme / "wanxiang.zip") as archive:
        # Use the same shared scheme as Windows, with the mobile keyboards excluded.
        mobile = {f"wanxiang_{n}key.schema.yaml" for n in (9, 14, 17, 18)}
        desktop = {"wanxiang.schema.yaml", "wanxiang_english.schema.yaml"}
        if not desktop.issubset(archive.namelist()) or not desktop.issubset(manifest["file_hashes"]):
            raise ValueError("Desktop input requires both Wanxiang and standalone English")
        archive.extractall(shared, [n for n in archive.namelist() if n not in mobile])
    packaged = {key: value for key, value in manifest["file_hashes"].items() if key not in mobile}
    english = "wanxiang_english.schema.yaml"
    data = desktop_english((shared / english).read_text(encoding="utf-8")).encode("utf-8")
    (shared / english).write_bytes(data)
    packaged[english] = {"size": len(data), "sha256": hashlib.sha256(data).hexdigest()}
    manifest["file_hashes"] = packaged
    manifest["files"] = len(packaged)
    manifest["source_zip_sha256"] = manifest.pop("sha256")
    (resources / "wanxiang-scheme-manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    shutil.copy2(project / "data/squirrel.yaml", shared)


if __name__ == "__main__":
    stage(*(Path(item) for item in sys.argv[1:5]), sys.argv[5])
