#!/usr/bin/env python3
"""Resolve one reviewed upstream-release merge conflict without hiding deletions."""

from pathlib import PurePosixPath
import subprocess
import sys


FORK_OWNED = {
    '.github/workflows/release.yml',
    # GITHUB_TOKEN cannot push upstream workflow edits without workflow scope.
    '.github/workflows/windows-build.yml',
}
UPSTREAM_OWNED = {
    'README.md',
    'docs/windows/migration.md',
    '.release-please-manifest.json',
    'version.txt',
}
WINDOWS_PREFIX = 'platforms/windows/'


def resolve(base_sha: str, upstream_sha: str, path: str) -> None:
    parts = PurePosixPath(path).parts
    if not path or path.startswith('/') or '..' in parts:
        raise ValueError(f'Unsafe conflict path: {path!r}')

    if path in FORK_OWNED:
        owner = base_sha
    elif path in UPSTREAM_OWNED or path.startswith(WINDOWS_PREFIX):
        owner = upstream_sha
    else:
        raise ValueError(
            f'Unexpected upstream conflict in {path}. No remote changes were made.'
        )

    exists = subprocess.run(
        ['git', 'cat-file', '-e', f'{owner}:{path}'],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    ).returncode == 0
    if exists:
        subprocess.run(['git', 'checkout', owner, '--', path], check=True)
    elif owner == upstream_sha:
        # A checkout from upstream cannot resolve a modify/delete conflict when
        # the path no longer exists there. Explicitly stage the deletion instead.
        subprocess.run(['git', 'rm', '-q', '--ignore-unmatch', '--', path], check=True)
    else:
        raise ValueError(f'Fork-owned conflict path is missing from base: {path}')


def main() -> int:
    if len(sys.argv) != 4:
        print('Usage: resolve_upstream_release_conflict.py BASE_SHA UPSTREAM_SHA PATH', file=sys.stderr)
        return 2
    try:
        resolve(*sys.argv[1:])
    except (ValueError, subprocess.CalledProcessError) as error:
        print(f'::error::{error}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
