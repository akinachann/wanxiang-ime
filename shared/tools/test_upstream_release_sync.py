import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[2]
SYNC_WORKFLOW = ROOT / '.github/workflows/upstream-release-sync.yml'
RELEASE_WORKFLOW = ROOT / '.github/workflows/release.yml'
ANDROID_RELEASE_WORKFLOW = ROOT / '.github/workflows/android-release.yml'
ANDROID_MANIFEST = ROOT / 'platforms/android/app/src/main/AndroidManifest.xml'
CONFLICT_RESOLVER = ROOT / 'shared/tools/resolve_upstream_release_conflict.py'
SYNC_HELPER = ROOT / 'shared/tools/upstream_release_sync.py'


class UpstreamReleaseSyncTest(unittest.TestCase):
    def setUp(self):
        self.workflow = SYNC_WORKFLOW.read_text(encoding='utf-8')

    def test_workflow_uses_recorded_base_and_single_parent_merge(self):
        self.assertIn('shared/tools/upstream_release_sync.py merge', self.workflow)
        self.assertIn('shared/tools/upstream_release_sync.py record', self.workflow)
        self.assertIn('shared/manifests/upstream-release.json', self.workflow)
        self.assertNotIn('git merge --squash', self.workflow)
        self.assertNotIn('git merge --no-ff --no-commit', self.workflow)
        self.assertIn('if ! git diff --cached --quiet; then', self.workflow)
        self.assertNotIn('git rev-parse -q --verify MERGE_HEAD', self.workflow)
        helper = SYNC_HELPER.read_text(encoding='utf-8')
        self.assertIn('f"--merge-base={metadata[\'commit\']}", "HEAD", commit', helper)

    def test_explicit_base_sync_preserves_fork_changes_across_releases(self):
        with tempfile.TemporaryDirectory() as directory:
            repo = Path(directory)
            self.git(repo, 'init', '--initial-branch=upstream')
            self.git(repo, 'config', 'user.name', 'Test')
            self.git(repo, 'config', 'user.email', 'test@example.com')
            base_lines = ['base'] + [f'stable {line}' for line in range(2, 9)] + ['end']
            (repo / 'code.txt').write_text('\n'.join(base_lines) + '\n', encoding='utf-8')
            self.git(repo, 'add', '.')
            self.git(repo, 'commit', '-m', 'base')
            upstream_base = self.git(repo, 'rev-parse', 'HEAD')

            self.git(repo, 'switch', '-c', 'wanxiang')
            metadata = repo / 'shared/manifests/upstream-release.json'
            metadata.parent.mkdir(parents=True)
            metadata.write_text(
                '{\n  "schema_version": 1,\n'
                '  "repository": "amzxyz/wanxiang-ime",\n'
                '  "tag": "v0.1.0",\n'
                f'  "commit": "{upstream_base}"\n' + '}\n', encoding='utf-8',
            )
            (repo / 'fork.txt').write_text('Fork identity\n', encoding='utf-8')
            self.git(repo, 'add', '.')
            self.git(repo, 'commit', '-m', 'Fork identity')
            fork_base = self.git(repo, 'rev-parse', 'HEAD')

            self.git(repo, 'switch', 'upstream')
            upstream_one_lines = base_lines.copy()
            upstream_one_lines[1] = 'upstream one'
            (repo / 'code.txt').write_text('\n'.join(upstream_one_lines) + '\n', encoding='utf-8')
            self.git(repo, 'add', '.')
            self.git(repo, 'commit', '-m', 'upstream one')
            upstream_one = self.git(repo, 'rev-parse', 'HEAD')

            self.git(repo, 'switch', 'wanxiang')
            self.sync(repo, metadata, 'merge', 'v0.1.1', upstream_one)
            self.sync(repo, metadata, 'record', 'v0.1.1', upstream_one)
            self.git(repo, 'add', '.')
            self.git(repo, 'commit', '-m', 'sync upstream one')
            first_sync = self.git(repo, 'rev-parse', 'HEAD')
            self.assertEqual(
                self.git(repo, 'rev-list', '--parents', '-1', 'HEAD').split()[1:], [fork_base],
            )
            self.assertNotEqual(subprocess.run(
                ['git', 'merge-base', '--is-ancestor', upstream_one, 'HEAD'], cwd=repo,
            ).returncode, 0)

            fork_lines = upstream_one_lines.copy()
            fork_lines[1] = 'Fork kept'
            (repo / 'code.txt').write_text('\n'.join(fork_lines) + '\n', encoding='utf-8')
            self.git(repo, 'add', '.')
            self.git(repo, 'commit', '-m', 'Fork behavior')
            fork_behavior = self.git(repo, 'rev-parse', 'HEAD')

            self.git(repo, 'switch', 'upstream')
            upstream_two_lines = upstream_one_lines.copy()
            upstream_two_lines[-1] = 'upstream two'
            (repo / 'code.txt').write_text('\n'.join(upstream_two_lines) + '\n', encoding='utf-8')
            self.git(repo, 'add', '.')
            self.git(repo, 'commit', '-m', 'upstream two')
            upstream_two = self.git(repo, 'rev-parse', 'HEAD')

            self.git(repo, 'switch', 'wanxiang')
            self.sync(repo, metadata, 'merge', 'v0.1.2', upstream_two)
            self.sync(repo, metadata, 'record', 'v0.1.2', upstream_two)
            self.assertEqual(
                (repo / 'code.txt').read_text(encoding='utf-8'),
                '\n'.join(fork_lines[:-1] + ['upstream two']) + '\n',
            )
            self.git(repo, 'add', '.')
            self.git(repo, 'commit', '-m', 'sync upstream two')
            merge_pending = subprocess.run(
                ['git', 'rev-parse', '-q', '--verify', 'MERGE_HEAD'],
                cwd=repo, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
            ).returncode == 0
            cached_diff = subprocess.run(
                ['git', 'diff', '--cached', '--quiet'], cwd=repo,
            ).returncode
            self.assertFalse(merge_pending)
            self.assertEqual(cached_diff, 0)
            parents = self.git(repo, 'rev-list', '--parents', '-1', 'HEAD').split()
            self.assertEqual(parents[1:], [fork_behavior])
            self.assertNotEqual(subprocess.run(
                ['git', 'merge-base', '--is-ancestor', upstream_two, 'HEAD'], cwd=repo,
            ).returncode, 0)
            self.assertEqual(self.git(repo, 'merge-base', first_sync, upstream_two), upstream_base)

            self.sync(repo, metadata, 'merge', 'v0.1.2', upstream_two)
            self.assertEqual(self.git(repo, 'status', '--short'), '')

    def test_known_conflicts_have_deterministic_owners(self):
        resolver = CONFLICT_RESOLVER.read_text(encoding='utf-8')
        self.assertIn(
            "FORK_OWNED = {\n    '.github/workflows/release.yml',\n"
            "    # GITHUB_TOKEN cannot push upstream workflow edits without workflow scope.\n"
            "    '.github/workflows/windows-build.yml',\n}",
            resolver,
        )
        self.assertIn("'platforms/windows/'", resolver)
        self.assertIn(
            'python3 shared/tools/resolve_upstream_release_conflict.py',
            self.workflow,
        )
        self.assertIn(
            '.github/workflows/release.yml .github/workflows/windows-build.yml', self.workflow,
        )
        self.assertIn(
            '! git diff --cached --quiet "$upstream_sha" --', self.workflow,
        )
        self.assertIn('git diff --cached --quiet "$upstream_sha" --', self.workflow)
        self.assertIn('git diff --cached --quiet "$base_sha" --', self.workflow)
        self.assertNotIn('git checkout "$upstream_sha" --', self.workflow)
        self.assertIn(
            'git add .github/workflows/release.yml .github/workflows/windows-build.yml README.md "$sync_metadata"',
            self.workflow,
        )

    def test_windows_modify_delete_and_nested_add_add_follow_upstream(self):
        with tempfile.TemporaryDirectory() as directory:
            repo = Path(directory)
            self.git(repo, 'init', '--initial-branch=wanxiang')
            self.git(repo, 'config', 'user.name', 'Test')
            self.git(repo, 'config', 'user.email', 'test@example.com')
            deleted = repo / 'platforms/windows/Deleted.txt'
            deleted.parent.mkdir(parents=True)
            deleted.write_text('base\n', encoding='utf-8')
            windows_ci = repo / '.github/workflows/windows-build.yml'
            windows_ci.parent.mkdir(parents=True)
            windows_ci.write_text('base CI\n', encoding='utf-8')
            self.git(repo, 'add', '.')
            self.git(repo, 'commit', '-m', 'base')
            upstream_base = self.git(repo, 'rev-parse', 'HEAD')

            self.git(repo, 'switch', '-c', 'upstream')
            deleted.unlink()
            windows_ci.unlink()
            nested = repo / 'platforms/windows/nested/Added.txt'
            nested.parent.mkdir(parents=True)
            nested.write_text('upstream\n', encoding='utf-8')
            self.git(repo, 'add', '.')
            self.git(repo, 'commit', '-m', 'upstream Windows changes')
            upstream = self.git(repo, 'rev-parse', 'HEAD')

            self.git(repo, 'switch', 'wanxiang')
            deleted.write_text('Fork modification\n', encoding='utf-8')
            windows_ci.write_text('Fork CI modification\n', encoding='utf-8')
            nested.parent.mkdir(parents=True)
            nested.write_text('Fork addition\n', encoding='utf-8')
            metadata = repo / 'shared/manifests/upstream-release.json'
            metadata.parent.mkdir(parents=True)
            metadata.write_text(
                '{\n  "schema_version": 1,\n'
                '  "repository": "amzxyz/wanxiang-ime",\n'
                '  "tag": "v0.1.0",\n'
                f'  "commit": "{upstream_base}"\n' + '}\n', encoding='utf-8',
            )
            self.git(repo, 'add', '.')
            self.git(repo, 'commit', '-m', 'Fork Windows changes')
            fork = self.git(repo, 'rev-parse', 'HEAD')
            self.sync(repo, metadata, 'merge', 'v0.1.1', upstream)
            self.assertEqual(
                set(self.git(repo, 'diff', '--name-only', '--diff-filter=U').splitlines()),
                {
                    'platforms/windows/Deleted.txt',
                    'platforms/windows/nested/Added.txt',
                    '.github/workflows/windows-build.yml',
                },
                self.git(repo, 'ls-files', '--stage'),
            )

            for path in (
                'platforms/windows/Deleted.txt',
                'platforms/windows/nested/Added.txt',
                '.github/workflows/windows-build.yml',
            ):
                result = subprocess.run(
                    [sys.executable, str(CONFLICT_RESOLVER), fork, upstream, path], cwd=repo,
                )
                self.assertEqual(result.returncode, 0)
            self.assertFalse(deleted.exists())
            self.assertEqual(windows_ci.read_text(encoding='utf-8'), 'Fork CI modification\n')
            self.assertEqual(nested.read_text(encoding='utf-8'), 'upstream\n')
            self.assertEqual(self.git(repo, 'diff', '--name-only', '--diff-filter=U'), '')
            self.assertEqual(
                self.git(repo, 'show', ':platforms/windows/nested/Added.txt'), 'upstream',
            )

    def test_unknown_conflict_is_rejected(self):
        result = subprocess.run(
            [sys.executable, str(CONFLICT_RESOLVER), '0' * 40, '1' * 40,
             'platforms/android/app/src/main/AndroidManifest.xml'],
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
        )
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('Unexpected upstream conflict', result.stderr)

    def test_schedule_polls_four_times_per_hour_off_the_hour(self):
        self.assertIn("- cron: '7,22,37,52 * * * *'", self.workflow)
        self.assertNotIn("- cron: '17 * * * *'", self.workflow)

    def test_all_release_guards_use_aidl_package(self):
        release = RELEASE_WORKFLOW.read_text(encoding='utf-8')
        android_release = ANDROID_RELEASE_WORKFLOW.read_text(encoding='utf-8')
        manifest = ANDROID_MANIFEST.read_text(encoding='utf-8')
        for expected in (
            'applicationIdSuffix = ".aidl"',
            "grep -Fq 'wanxiang.pinyin.ime.aidl' .github/workflows/android-release.yml",
            "grep -Fq 'wanxiang.pinyin.ime.aidl.plugin' platforms/android/app/src/main/AndroidManifest.xml",
        ):
            self.assertIn(expected, self.workflow)
        self.assertIn(
            'manifest application-id "$apk")" = wanxiang.pinyin.ime.aidl',
            android_release,
        )
        self.assertIn(
            'android:name="wanxiang.pinyin.ime.aidl.plugin.VOICE_INPUT"',
            manifest,
        )
        self.assertIn('"application_id": "wanxiang.pinyin.ime.aidl"', release)
        self.assertNotIn('windows-build.yml', release)
        for content in (self.workflow, release, android_release, manifest):
            self.assertNotIn('wanxiang.pinyin.ime.fork', content)

    def test_upstream_is_never_a_push_or_release_target(self):
        push_lines = [
            line.strip() for line in self.workflow.splitlines()
            if re.search(r'\bgit push\b', line)
        ]
        self.assertTrue(push_lines)
        for line in push_lines:
            self.assertRegex(line, r'\bgit push origin\b')
        self.assertNotIn('git push upstream', self.workflow)
        self.assertNotIn('gh pr create', self.workflow)
        self.assertIn('gh release create "$tag" --repo "$GITHUB_REPOSITORY"', self.workflow)

    @staticmethod
    def git(repo, *args):
        env = os.environ.copy()
        env.setdefault('GIT_CONFIG_NOSYSTEM', '1')
        return subprocess.check_output(
            ['git', *args], cwd=repo, env=env, text=True, stderr=subprocess.PIPE,
        ).strip()

    @staticmethod
    def sync(repo, metadata, command, tag, commit):
        subprocess.run(
            [sys.executable, str(SYNC_HELPER), command, str(metadata), tag, commit],
            cwd=repo, check=True,
        )


if __name__ == '__main__':
    unittest.main()
