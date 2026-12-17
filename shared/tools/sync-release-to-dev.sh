#!/usr/bin/env bash
# Sync the actual merged release commit, never a cherry-pick or forced update.
set -euo pipefail
before=${1:?Missing previous wanxiang SHA}
release=${2:?Missing new wanxiang SHA}
[[ "$before" =~ ^[0-9a-f]{40}$ && "$release" =~ ^[0-9a-f]{40}$ ]]

report() {
  echo "$*"
  if [[ -n "${GITHUB_STEP_SUMMARY:-}" ]]; then
    printf '%s\n' "$*" >> "$GITHUB_STEP_SUMMARY"
  fi
}

if [[ "$before" == 0000000000000000000000000000000000000000 ]]; then
  report 'New branch; no release to synchronize.'
  exit 0
fi
git fetch --no-tags origin \
  +refs/heads/wanxiang:refs/remotes/origin/wanxiang \
  +refs/heads/dev:refs/remotes/origin/dev
git merge-base --is-ancestor "$before" "$release"
git merge-base --is-ancestor "$release" origin/wanxiang

# Official release synchronization updates both version metadata files.
if git diff --quiet "$before" "$release" -- version.txt ||
   git diff --quiet "$before" "$release" -- .release-please-manifest.json; then
  report 'No release version change; dev synchronization skipped.'
  exit 0
fi
old_version=$(git show "$before:version.txt" | tr -d '\r\n')
version=$(git show "$release:version.txt" | tr -d '\r\n')
manifest=$(git show "$release:.release-please-manifest.json" |
  python3 -c 'import json, sys; print(json.load(sys.stdin)["."])')
[[ "$version" =~ ^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$ && "$manifest" == "$version" && "$old_version" != "$version" ]]

if git merge-base --is-ancestor "$release" origin/dev; then
  report "dev already contains release $version."
  exit 0
fi
git config user.name 'github-actions[bot]'
git config user.email '41898282+github-actions[bot]@users.noreply.github.com'
git switch --detach origin/dev
if git merge-base --is-ancestor HEAD "$release"; then
  git merge --ff-only "$release"
else
  if ! git merge --no-ff -m "chore: 同步正式发行 v$version 到 dev" "$release"; then
    git merge --abort || true
    report "Release $version conflicts with dev; no remote changes were made. Resolve manually."
    exit 1
  fi
fi
# Do not silently keep a divergent product version from dev.
if ! git diff --quiet "$release" HEAD -- version.txt .release-please-manifest.json; then
  report 'Version metadata differs after merge; dev was not pushed.'
  exit 1
fi
# Ordinary push rejects a concurrently advanced remote; never force-push.
git push origin HEAD:refs/heads/dev
report "Release $version synchronized to dev."
