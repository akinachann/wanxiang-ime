import os
from pathlib import Path
import re
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[2]
SYNC_WORKFLOW = ROOT / '.github/workflows/upstream-release-sync.yml'
RELEASE_WORKFLOW = ROOT / '.github/workflows/release.yml'
ANDROID_RELEASE_WORKFLOW = ROOT / '.github/workflows/android-release.yml'
ANDROID_MANIFEST = ROOT / 'platforms/android/app/src/main/AndroidManifest.xml'


class UpstreamReleaseSyncTest(unittest.TestCase):
    def setUp(self):
        self.workflow = SYNC_WORKFLOW.read_text(encoding='utf-8')

    def test_workflow_uses_real_merge_instead_of_squash(self):
        self.assertIn('git merge --no-ff --no-commit "$upstream_sha"', self.workflow)
        self.assertNotIn('git merge --squash', self.workflow)
        self.assertIn(
            'if git rev-parse -q --verify MERGE_HEAD >/dev/null || '
            '! git diff --cached --quiet; then',
            self.workflow,
        )

    def test_real_merge_records_upstream_without_tree_changes(self):
        with tempfile.TemporaryDirectory() as directory:
            repo = Path(directory)
            self.git(repo, 'init', '--initial-branch=wanxiang')
            self.git(repo, 'config', 'user.name', 'Test')
            self.git(repo, 'config', 'user.email', 'test@example.com')
            (repo / 'code.txt').write_text('base\n', encoding='utf-8')
            self.git(repo, 'add', '.')
            self.git(repo, 'commit', '-m', 'base')

            self.git(repo, 'switch', '-c', 'upstream')
            (repo / 'upstream.txt').write_text('upstream release\n', encoding='utf-8')
            self.git(repo, 'add', '.')
            self.git(repo, 'commit', '-m', 'upstream release')
            upstream = self.git(repo, 'rev-parse', 'HEAD')

            self.git(repo, 'switch', 'wanxiang')
            self.git(repo, 'cherry-pick', '--no-commit', 'upstream')
            self.git(repo, 'commit', '-m', 'fork snapshot')
            fork = self.git(repo, 'rev-parse', 'HEAD')
            self.assertNotEqual(fork, upstream)
            self.assertNotEqual(subprocess.run(
                ['git', 'merge-base', '--is-ancestor', 'upstream', 'HEAD'], cwd=repo,
            ).returncode, 0)

            self.git(repo, 'merge', '--no-ff', '--no-commit', 'upstream')
            merge_pending = subprocess.run(
                ['git', 'rev-parse', '-q', '--verify', 'MERGE_HEAD'],
                cwd=repo, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
            ).returncode == 0
            cached_diff = subprocess.run(
                ['git', 'diff', '--cached', '--quiet'], cwd=repo,
            ).returncode
            self.assertTrue(merge_pending)
            self.assertEqual(cached_diff, 0)
            if merge_pending or cached_diff != 0:
                self.git(repo, 'commit', '-m', 'sync upstream release')
            parents = self.git(repo, 'rev-list', '--parents', '-1', 'HEAD').split()
            self.assertEqual(parents[1:], [fork, upstream])
            self.assertEqual(self.git(repo, 'merge-base', 'HEAD', 'upstream'), upstream)

    def test_known_conflicts_have_deterministic_owners(self):
        self.assertIn(
            'git checkout "$upstream_sha" -- README.md docs/windows/migration.md '
            '.release-please-manifest.json version.txt',
            self.workflow,
        )
        self.assertIn(
            'git checkout "$base_sha" -- .github/workflows/release.yml',
            self.workflow,
        )
        self.assertIn('Unexpected upstream conflict in $path', self.workflow)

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


if __name__ == '__main__':
    unittest.main()
