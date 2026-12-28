#!/usr/bin/env python3
"""Assemble one release from tested platform packages and identify meaningful changes."""
import argparse
import hashlib
import html
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

VERSION = re.compile(r"(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)")
SHA = re.compile(r"[0-9a-f]{40}")
HASH = re.compile(r"[0-9a-f]{64}")
PLATFORMS = ("android", "windows")
LINUX_PACKAGE_FORMATS = {
    "Arch-Linux": ("-", "-x86_64", ".pkg.tar.zst"),
    "Debian-trixie": ("_", "_amd64", ".deb"),
    "Ubuntu-26.04": ("_", "_amd64", ".deb"),
    "Debian-forky": ("_", "_amd64", ".deb"),
    "Fedora-44": ("-", ".x86_64", ".rpm"),
}
# Only used to classify historical changes in release notes.
LEGACY_LOCK_PATH = "shared/manifests/windows-evo-sdk.json"
COMMON = {"shared/tools/bundle-wanxiang-scheme.py",
          "shared/manifests/wanxiang-scheme.json"}
MOBILE_ONLY = {f"wanxiang_{n}key.schema.yaml" for n in (9, 14, 17, 18)}


def run(*args):
    return subprocess.check_output(args, encoding="utf-8").strip()


def read(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def version_tuple(version):
    if not VERSION.fullmatch(version):
        raise ValueError(f"Invalid release version: {version}")
    return tuple(map(int, version.split(".")))


def sources(lock):
    result = {}
    for key, repo in (("core", "amzxyz/librime-evo"),
                      ("lua", "amzxyz/librime-evo-lua"),
                      ("octagram", "amzxyz/librime-evo-octagram")):
        prefix = "" if key == "core" else key + "_"
        if lock[prefix + "repository"] != repo or not SHA.fullmatch(lock[prefix + "commit"]):
            raise ValueError("Invalid locked " + key + " source")
        result[key] = lock[prefix + "commit"]
    scheme = lock["scheme"]
    if (scheme["repository"] != "amzxyz/rime-wanxiang"
            or scheme["ref"] != "rime-wanxiang-for-librime-evo"
            or not SHA.fullmatch(scheme["commit"])):
        raise ValueError("Invalid locked scheme source")
    result["scheme"] = scheme["commit"]
    return result


def affected(path):
    if path in COMMON:
        return set(PLATFORMS)
    if path == LEGACY_LOCK_PATH:
        return {"windows"}  # Common source SHAs are tracked separately below.
    if path.endswith((".md", ".mdx")) or "/docs/" in path:
        return set()
    if path == "platforms/android/native/evo-release.lock.json":
        return set()  # Generated during the formal build, not a source input.
    if path.startswith("platforms/android/"):
        return {"android"}
    if path.startswith("platforms/windows/"):
        return {"windows"}
    if path.startswith("shared/common/"):
        return set(PLATFORMS)
    if path.startswith("shared/android/") or path == ".github/workflows/android-release.yml":
        return {"android"}
    if path.startswith("shared/windows/") or path == ".github/workflows/windows-build.yml":
        return {"windows"}
    if path.startswith("shared/tools/") and not path.endswith(("prepare-unified-release.py", "test_unified_release.py", "import-weasel.sh")):
        return set(PLATFORMS)
    return set()


def fingerprints(target, lock):
    common = sources(lock)
    items = {p: [json.dumps(common, sort_keys=True)] for p in PLATFORMS}
    items["windows"].append(json.dumps({a["arch"]: a["sha256"] for a in lock["assets"]}, sort_keys=True))
    for line in run("git", "ls-tree", "-r", "-z", target).split("\0"):
        if not line:
            continue
        meta, path = line.split("\t", 1)
        platforms = affected(path)
        if not platforms:
            continue
        for platform in platforms:
            items[platform].append(path + "\0" + meta)
    return {p: hashlib.sha256("\n".join(sorted(entries)).encode()).hexdigest()
            for p, entries in items.items()}


def change_status(version, current, previous=None):
    result = {}
    for platform in PLATFORMS:
        old = previous.get(platform) if previous else None
        if old is not None:
            if not HASH.fullmatch(old["source_fingerprint"]):
                raise ValueError("Invalid previous fingerprint")
            if version_tuple(old["last_changed_version"]) > version_tuple(previous["version"]):
                raise ValueError("Invalid previous last_changed_version")
        changed = old is None or old["source_fingerprint"] != current[platform]
        result[platform] = {
            "changed": changed,
            "last_changed_version": version if changed else old["last_changed_version"],
            "source_fingerprint": current[platform],
        }
    return result


def previous_release(repository, tag, target):
    published = set(run("gh", "api", "--paginate", f"repos/{repository}/releases?per_page=100",
                        "--jq", '.[] | select(.draft == false and .prerelease == false) | .tag_name').splitlines())
    reachable = set(run("git", "tag", "--merged", target).splitlines())
    comparable = {t for t in published if t.startswith("v") and VERSION.fullmatch(t[1:])}
    if any(version_tuple(t[1:]) >= version_tuple(tag[1:]) for t in comparable):
        raise ValueError("Refusing to publish a non-increasing release version")
    candidates = [t for t in comparable & reachable
                  if version_tuple(t[1:]) < version_tuple(tag[1:])]
    prior = max(candidates, key=lambda t: version_tuple(t[1:]), default=None)
    if prior is None:
        return None, None
    names = run("gh", "release", "view", prior, "--repo", repository,
                "--json", "assets", "--jq", ".assets[].name").splitlines()
    if "release-manifest.json" not in names:
        return prior, None  # First unified release: both platforms have changes.
    with tempfile.TemporaryDirectory() as tmp:
        run("gh", "release", "download", prior, "--repo", repository,
            "--pattern", "release-manifest.json", "--dir", tmp)
        manifest = read(Path(tmp) / "release-manifest.json")
    if manifest["version"] != prior[1:] or manifest.get("schema_version") != 1:
        raise ValueError("Previous release manifest does not match its tag")
    if any(p not in manifest for p in PLATFORMS):
        raise ValueError("Previous release manifest is incomplete")
    return prior, manifest


# Note classification is deliberately separate from package fingerprints:
# build/test changes may affect reproducibility without being user-facing features.
LEGACY_ANDROID_DIRS = (
    "app/", "artwork/", "build-logic/", "codegen/", "direct-rime/",
    "gradle/", "lib/", "native/", "tools/",
)
LEGACY_ANDROID_FILES = {
    "build.gradle.kts", "settings.gradle.kts", "gradle.properties",
    "gradlew", "gradlew.bat", "PopupPreset.json", "TextKeyboardLayout.json",
    "fontset.json",
}
CONVENTIONAL = re.compile(r"^([a-z]+)(?:\(([^)]+)\))?!?:\s+(.+)$")
MAINTENANCE_TYPES = {"ci", "build", "docs", "test", "chore", "style"}
MAINTENANCE_SCOPES = {"ci", "build", "docs", "test", "release", "deps"}
NOTE_METADATA = {"version.txt", "CHANGELOG.md", ".release-please-manifest.json"}
UPSTREAM_REPOS = {
    "core": ("librime-evo", "内核更新"),
    "lua": ("librime-evo-lua", "插件更新"),
    "octagram": ("librime-evo-octagram", "插件更新"),
    "scheme": ("rime-wanxiang", "方案更新"),
}
COMPARE_PAGE_SIZE = 100


def note_path(path):
    if path in LEGACY_ANDROID_FILES or path.startswith(LEGACY_ANDROID_DIRS):
        path = "platforms/android/" + path
    return path


def product_path(path):
    path = note_path(path)
    if (path.endswith((".md", ".mdx")) or path.startswith(".github/")
            or path.startswith("shared/tools/")
            or re.search(r"/(?:tests?|androidTest|tools|docs|build-logic)/", path)):
        return set()
    if path == LEGACY_LOCK_PATH:
        return set(PLATFORMS)
    if path.startswith("platforms/linux/"):
        return {"linux"}
    return affected(path)


def markdown_text(text):
    return re.sub(r"([\\\x60*_\[\]~])", r"\\\1",
                  html.escape(text, quote=False)).replace("@", "&#64;")


def note_entry(subject, files):
    """Return a single presentation group; never duplicate a shared commit."""
    if not files or all(path in NOTE_METADATA for path in files):
        return None
    match = CONVENTIONAL.fullmatch(subject)
    kind, scope, title = match.groups() if match else ("", "", subject)
    if kind in MAINTENANCE_TYPES or scope in MAINTENANCE_SCOPES:
        return "maintenance", title
    platforms = set().union(*(product_path(path) for path in files))
    if len(platforms) > 1:
        return "common", title
    if platforms:
        return next(iter(platforms)), title
    return "maintenance", title


def compare_source_commits(repo, old, new):
    """Read the exact, paginated range between two packaged upstream SHAs."""
    if not SHA.fullmatch(old) or not SHA.fullmatch(new) or old == new:
        raise ValueError("Invalid upstream comparison range")
    fields = r'{status, total_commits, ahead_by, commits: [.commits[] | {sha, subject: (.commit.message | split("\n")[0]), parents: (.parents | length)}]}'
    commits, seen = [], set()
    expected = None
    for page in range(1, 10001):
        endpoint = f"repos/amzxyz/{repo}/compare/{old}...{new}?per_page={COMPARE_PAGE_SIZE}&page={page}"
        data = json.loads(run("gh", "api", endpoint, "--jq", fields))
        status, total = data["status"], data["total_commits"]
        if (status not in {"ahead", "behind", "diverged", "identical"}
                or not isinstance(total, int) or total < 0 or total != data["ahead_by"]):
            raise ValueError(f"Invalid upstream comparison response: {repo}")
        if expected is None:
            expected = (status, total)
        elif expected != (status, total):
            raise ValueError(f"Upstream comparison changed while paging: {repo}")
        for commit in data["commits"]:
            sha = commit["sha"]
            if not SHA.fullmatch(sha) or sha in seen:
                raise ValueError(f"Invalid or duplicate upstream commit: {repo}")
            seen.add(sha)
            commits.append(commit)
        if len(commits) == total:
            return status, list(reversed(commits))
        if len(commits) > total or not data["commits"]:
            raise ValueError(f"Incomplete upstream comparison: {repo}")
    raise ValueError(f"Too many upstream comparison pages: {repo}")


def upstream_notes(current, previous):
    """Show changed upstreams only; keep provenance for every packaged source."""
    groups = {"内核更新": [], "插件更新": [], "方案更新": []}
    maintenance, links, missing = [], [], []
    for key, (repo, group) in UPSTREAM_REPOS.items():
        sha = current[key]
        url = f"https://github.com/amzxyz/{repo}"
        old = previous.get(key)
        if old is not None and not SHA.fullmatch(old):
            raise ValueError(f"Invalid previous upstream SHA: {repo}")
        if not old or old == sha:
            links.append(f"[{repo} {sha[:8]}]({url}/commit/{sha})")
            if not old:
                missing.append(repo)
            continue

        comparison = f"{url}/compare/{old}...{sha}"
        links.append(f"[{repo} {old[:8]} → {sha[:8]}]({comparison})")
        status, commits = compare_source_commits(repo, old, sha)
        entries = []
        maintenance_count = 0
        for commit in commits:
            if commit["parents"] > 1:
                continue
            subject = commit["subject"].strip() or "（无提交标题）"
            match = CONVENTIONAL.fullmatch(subject)
            kind, scope, title = match.groups() if match else ("", "", subject)
            entry = f"{markdown_text(title)} ([{commit['sha'][:8]}]({url}/commit/{commit['sha']}))"
            if kind in MAINTENANCE_TYPES or scope in MAINTENANCE_SCOPES:
                maintenance.append(f"- {repo}: {entry}")
                maintenance_count += 1
            else:
                entries.append(f"  - {entry}")
        # A changed SHA can be a rollback or a rewritten branch, not a forward update.
        # Never present removed commits as new features.
        block = [f"- [{repo} {old[:8]} → {sha[:8]}]({comparison})"]
        if status in {"behind", "diverged"}:
            block.append("  - 上游历史非快进变更，完整差异见对比链接。")
        if entries:
            block.extend(entries[:25])
            if len(entries) > 25:
                block.append(f"  - 其余 {len(entries) - 25} 项改动见完整对比。")
        elif maintenance_count:
            block.append("  - 无独立功能改动，构建与维护项见下方折叠记录。")
        elif commits:
            block.append("  - 此区间仅包含合并提交，完整差异见对比链接。")
        else:
            block.append("  - 无新增提交，完整差异见对比链接。")
        groups[group].extend(block)
    return groups, maintenance, links, missing


def notes(repository, tag, target, previous_tag, manifest, previous=None):
    base = f"https://github.com/{repository}"
    grouped = {p: [] for p in (*PLATFORMS, "linux", "common", "maintenance")}
    revision = f"refs/tags/{previous_tag}..{target}" if previous_tag else target
    log_args = ["git", "log", "--no-merges", "--format=%H%x09%s"]
    if not previous_tag:
        log_args.append("--max-count=120")
    for row in run(*log_args, revision).splitlines():
        commit, _, subject = row.partition("\t")
        files = [p for p in run("git", "diff-tree", "--root", "--no-commit-id",
                               "--name-only", "-r", "-z", commit).split("\0") if p]
        entry = note_entry(subject, files)
        if entry is None:
            continue
        group, title = entry
        grouped[group].append(
            f"- {markdown_text(title)} ([{commit[:8]}]({base}/commit/{commit}))")

    def limited(entries):
        return entries[:25] + (["- 其余改动见完整提交记录。"] if len(entries) > 25 else [])

    # The release title already contains the product/version; avoid a second
    # large heading and conventional-commit category headings.
    rows = []
    for platform in PLATFORMS:
        state = manifest[platform]
        rows += [f"### {'Android' if platform == 'android' else 'Windows'}", ""]
        if not state["changed"]:
            rows += ["本平台无实际变更，仅同步发行版本号。"]
        elif grouped[platform]:
            rows += limited(grouped[platform])
        else:
            rows += ["本平台无独立的前端功能改动。"]
        rows += [""]

    if linux := manifest.get("linux"):
        rows += ["### Linux", "", *limited(grouped["linux"])]
        if grouped["linux"]:
            rows += [""]
        rows += [
            f"- [{distro}]({base}/releases/download/{tag}/{filename})"
            for distro, filename in linux["packages"].items()
        ]
        rows += ["", f"[Linux 源码版本]({base}/blob/{target}/platforms/linux/build-common.sh)", ""]

    if grouped["common"]:
        rows += ["**公共变更**", "", *limited(grouped["common"]), ""]

    upstream, maintenance, links, missing = upstream_notes(
        manifest["sources"], (previous or {}).get("sources", {}))
    for group, entries in upstream.items():
        if entries:
            rows += [f"**{group}**", "", *entries, ""]
    grouped["maintenance"].extend(maintenance)
    if grouped["maintenance"]:
        rows += ["<details>", f"<summary>构建与维护（{len(grouped['maintenance'])} 项）</summary>",
                 "", *limited(grouped["maintenance"]), "", "</details>", ""]

    rows += ["**内核与方案来源**", ""]
    rows += [" · ".join(links), ""]
    if missing:
        rows += ["缺少上次发行的来源记录，无法列出以下仓库的增量日志：" + "、".join(missing) + "。", ""]
    if previous_tag:
        rows += [f"[完整提交记录]({base}/compare/{previous_tag}...{tag})", ""]
    for platform in PLATFORMS:
        rows += [f"<!-- wanxiang-ime-{platform}-last-changed: v{manifest[platform]['last_changed_version']} -->"]
    return "\n".join(rows) + "\n"


def linux_packages(directory, version):
    packages = {}
    for distro, (separator, arch, extension) in LINUX_PACKAGE_FORMATS.items():
        artifact = directory / f"fcitx5-wanxiang-{distro}-x86_64"
        candidates = list(artifact.glob(f"*{extension}"))
        prefix = f"fcitx5-wanxiang{separator}{version}-"
        suffix = arch + extension
        if len(candidates) != 1 or not candidates[0].is_file():
            raise ValueError(f"Expected one Linux package for {distro}")
        package = candidates[0]
        revision = package.name.removeprefix(prefix).removesuffix(suffix)
        if (not package.name.startswith(prefix) or not package.name.endswith(suffix)
                or not re.fullmatch(r"[0-9][a-zA-Z0-9.+~]*", revision)
                or package.stat().st_size == 0):
            raise ValueError(f"Invalid {distro} Linux package: {package.name}")
        packages[distro] = (package, f"{package.name.removesuffix(extension)}-{distro.lower()}{extension}")
    return packages


def stage_public_assets(output, apks, installer, manifest, linux=None):
    """Keep build receipts internal; publish only installables and the unified manifest."""
    output.mkdir(parents=True, exist_ok=True)
    assets = [(source, source.name) for source in (*apks, installer)]
    if linux:
        assets.extend(linux.values())
        manifest["linux"] = {"packages": {distro: name for distro, (_, name) in linux.items()}}
    packages = []
    for source, name in assets:
        dest = output / name
        shutil.copyfile(source, dest)
        packages.append(dest)
    manifest["packages"] = {p.name: {"sha256": digest(p), "size": p.stat().st_size}
                            for p in packages}
    (output / "SHA256SUMS.txt").write_text(
        "".join(f"{manifest['packages'][p.name]['sha256']}  {p.name}\n" for p in packages),
        encoding="utf-8")
    (output / "release-manifest.json").write_text(
        json.dumps(manifest, indent=2) + "\n", encoding="utf-8")


def verify_checksums(directory, packages):
    lines = (directory / "SHA256SUMS.txt").read_text(encoding="utf-8-sig").splitlines()
    expected = {}
    for line in lines:
        value, name = line.strip().split(maxsplit=1)
        if not HASH.fullmatch(value) or name in expected:
            raise ValueError("Invalid package checksum file")
        expected[name] = value
    actual = {p.name: digest(p) for p in packages}
    if expected != actual:
        raise ValueError(f"Package checksum mismatch: {directory}")


def assemble(args):
    version = args.tag.removeprefix("v")
    version_tuple(version)
    if args.tag != "v" + version or not SHA.fullmatch(args.source):
        raise ValueError("Invalid release target")
    if run("git", "rev-parse", "HEAD") != args.source or run("git", "rev-parse", f"refs/tags/{args.tag}^{{commit}}") != args.source:
        raise ValueError("Release checkout differs from tag")
    if Path("version.txt").read_text().strip() != version:
        raise ValueError("Release version differs from root version.txt")
    lock = read(args.snapshot)
    common = sources(lock)
    if (args.android / "version.txt").read_text().strip() != version:
        raise ValueError("Android build version mismatch")
    android_lock = read(args.android / "evo-release.lock.json")
    for key, prefix in (("core", ""), ("lua", "lua_"), ("octagram", "octagram_")):
        if android_lock[prefix + "commit"] != common[key] or android_lock[prefix + "repository"] != lock[prefix + "repository"]:
            raise ValueError("Android EVO snapshot mismatch: " + key)
    receipt = read(args.windows / "evo-sdk-receipt.json")
    if (receipt["repository"] != lock["repository"] or receipt["engine_commit"] != common["core"]
            or receipt["lua_commit"] != common["lua"] or receipt["octagram_commit"] != common["octagram"]
            or receipt["archives"] != {a["arch"]: a["sha256"] for a in lock["assets"]}):
        raise ValueError("Windows EVO snapshot mismatch")
    mobile = read(args.android / "wanxiang-scheme-manifest.json")
    desktop = read(args.windows / "wanxiang-scheme-manifest.json")
    for scheme in (mobile, desktop):
        if (scheme["commit"] != common["scheme"] or scheme["repository"] != lock["scheme"]["repository"]
                or scheme["branch"] != lock["scheme"]["ref"]):
            raise ValueError("Packaged scheme source mismatch")
    if desktop["file_hashes"] != {p: h for p, h in mobile["file_hashes"].items() if p not in MOBILE_ONLY}:
        raise ValueError("Windows and Android have inconsistent shared scheme bytes")
    apks = sorted(args.android.glob("*.apk"))
    expected_apks = {f"wanxiang-{version}-{abi}.apk" for abi in ("arm64-v8a", "x86_64")}
    if {p.name for p in apks} != expected_apks:
        raise ValueError("Incomplete Android package set or version mismatch")
    installers = list(args.windows.glob("*.exe"))
    expected = f"wanxiang-ime-windows-{version}-installer.exe"
    if len(installers) != 1 or installers[0].name != expected:
        raise ValueError(f"Expected one Windows installer named {expected}")
    verify_checksums(args.android, apks)
    verify_checksums(args.windows, installers)
    prior_tag, previous = previous_release(args.repository, args.tag, args.source)
    manifest = {"schema_version": 1, "version": version, "source_commit": args.source,
                "sources": common, **change_status(version, fingerprints(args.source, lock), previous)}
    linux = linux_packages(args.linux, version) if args.linux else None
    stage_public_assets(args.output, apks, installers[0], manifest, linux)
    args.notes.write_text(notes(args.repository, args.tag, args.source, prior_tag, manifest, previous),
                          encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tag", required=True)
    parser.add_argument("--source", required=True)
    parser.add_argument("--repository", required=True)
    for name in ("snapshot", "android", "windows", "output", "notes"):
        parser.add_argument("--" + name, required=True, type=Path)
    parser.add_argument("--linux", type=Path)
    assemble(parser.parse_args())
