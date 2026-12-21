#!/usr/bin/env python3
"""Merge an upstream release from its recorded base without adding a parent."""

import argparse
import json
from pathlib import Path
import re
import subprocess
import sys


REPOSITORY = "amzxyz/wanxiang-ime"
SHA_PATTERN = re.compile(r"[0-9a-f]{40}")
TAG_PATTERN = re.compile(r"v(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)")


class SyncError(RuntimeError):
    pass


def git(
    *args: str, check: bool = True, input_text: str | None = None,
) -> subprocess.CompletedProcess:
    result = subprocess.run(
        ["git", *args], input=input_text, text=True,
        stdout=subprocess.PIPE, stderr=subprocess.PIPE,
    )
    if check and result.returncode != 0:
        raise SyncError(result.stderr.strip() or f"git {args[0]} failed")
    return result


def load_metadata(path: Path) -> dict:
    data = json.loads(path.read_text(encoding="utf-8"))
    if data.get("schema_version") != 1 or data.get("repository") != REPOSITORY:
        raise SyncError("Invalid upstream repository or metadata schema")
    if not TAG_PATTERN.fullmatch(data.get("tag", "")):
        raise SyncError("Invalid recorded upstream tag")
    if not SHA_PATTERN.fullmatch(data.get("commit", "")):
        raise SyncError("Invalid recorded upstream commit")
    return data


def validate_target(metadata: dict, tag: str, commit: str) -> None:
    match = TAG_PATTERN.fullmatch(tag)
    if not match or not SHA_PATTERN.fullmatch(commit):
        raise SyncError("Invalid target upstream tag or commit")
    previous = TAG_PATTERN.fullmatch(metadata["tag"])
    current_version = tuple(map(int, match.groups()))
    previous_version = tuple(map(int, previous.groups()))
    if current_version < previous_version:
        raise SyncError("Upstream sync cannot move backwards")
    for sha in (metadata["commit"], commit):
        git("cat-file", "-e", f"{sha}^{{commit}}")
    if git(
        "merge-base", "--is-ancestor", metadata["commit"], commit, check=False,
    ).returncode != 0:
        raise SyncError("Recorded upstream base is not an ancestor of the target")


def ensure_clean_tracked_tree() -> None:
    if git("diff", "--quiet", check=False).returncode != 0:
        raise SyncError("Tracked working-tree changes must be committed before syncing")
    if git("diff", "--cached", "--quiet", check=False).returncode != 0:
        raise SyncError("Staged changes must be committed before syncing")


def conflict_stage(revision: str, path: str, stage: int) -> str | None:
    entry = git("ls-tree", revision, "--", path).stdout.strip()
    if not entry:
        return None
    description, listed_path = entry.split("\t", 1)
    mode, _, sha = description.split()
    if listed_path != path or not SHA_PATTERN.fullmatch(sha):
        raise SyncError(f"Invalid index entry for conflict path: {path}")
    return f"{mode} {sha} {stage}\t{path}"


def materialize_merge(tree: str, base: str, target: str, conflicts: list[str]) -> None:
    git("read-tree", "-m", "-u", "HEAD", tree)
    for path in conflicts:
        entries = [f"0 {'0' * 40}\t{path}"]
        for stage, revision in ((1, base), (2, "HEAD"), (3, target)):
            entry = conflict_stage(revision, path, stage)
            if entry:
                entries.append(entry)
        # Avoid Windows text-stdin CRLF conversion becoming part of each path.
        git("update-index", "-z", "--index-info", input_text="\0".join(entries) + "\0")
    unresolved = set(git("diff", "--name-only", "--diff-filter=U").stdout.splitlines())
    if unresolved != set(conflicts):
        raise SyncError("Could not preserve the explicit merge conflict state")


def merge(path: Path, tag: str, commit: str) -> None:
    metadata = load_metadata(path)
    validate_target(metadata, tag, commit)
    ensure_clean_tracked_tree()
    if metadata["commit"] == commit:
        return
    result = git(
        "merge-tree", "--write-tree", "--name-only",
        f"--merge-base={metadata['commit']}", "HEAD", commit, check=False,
    )
    lines = result.stdout.partition("\n\n")[0].splitlines()
    if not lines or not SHA_PATTERN.fullmatch(lines[0]):
        raise SyncError(result.stderr.strip() or "Explicit three-way merge failed")
    if result.returncode not in (0, 1):
        raise SyncError(result.stderr.strip() or "Explicit three-way merge failed")
    conflicts = [line for line in lines[1:] if line]
    if bool(conflicts) != bool(result.returncode):
        raise SyncError(result.stderr.strip() or "Inconsistent merge-tree conflict result")
    materialize_merge(lines[0], metadata["commit"], commit, conflicts)


def record(path: Path, tag: str, commit: str) -> None:
    metadata = load_metadata(path)
    validate_target(metadata, tag, commit)
    if git("diff", "--name-only", "--diff-filter=U").stdout.strip():
        raise SyncError("Cannot record an upstream base with unresolved conflicts")
    updated = {
        "schema_version": 1,
        "repository": REPOSITORY,
        "tag": tag,
        "commit": commit,
    }
    temporary = path.with_suffix(path.suffix + ".tmp")
    temporary.write_text(json.dumps(updated, indent=2) + "\n", encoding="utf-8")
    temporary.replace(path)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=("merge", "record"))
    parser.add_argument("metadata", type=Path)
    parser.add_argument("tag")
    parser.add_argument("commit")
    args = parser.parse_args()
    try:
        if args.command == "merge":
            merge(args.metadata, args.tag, args.commit)
        else:
            record(args.metadata, args.tag, args.commit)
    except (OSError, ValueError, KeyError, json.JSONDecodeError, SyncError) as error:
        print(f"::error::{error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
