import importlib.util
import json
import tempfile
from pathlib import Path
import unittest
from unittest.mock import patch

spec = importlib.util.spec_from_file_location("unified_release", Path(__file__).with_name("prepare-unified-release.py"))
release = importlib.util.module_from_spec(spec)
spec.loader.exec_module(release)


class UnifiedReleaseTest(unittest.TestCase):
    def test_windows_only_change_keeps_android_revision(self):
        before = {"version": "0.1.23", **release.change_status("0.1.23", {"android": "a"*64, "windows": "b"*64})}
        result = release.change_status("0.1.24", {"android": "a"*64, "windows": "c"*64}, before)
        self.assertFalse(result["android"]["changed"])
        self.assertEqual(result["android"]["last_changed_version"], "0.1.23")
        self.assertTrue(result["windows"]["changed"])
        self.assertEqual(result["windows"]["last_changed_version"], "0.1.24")

    def test_android_only_change_keeps_windows_revision(self):
        before = {"version": "0.1.24", **release.change_status("0.1.24", {"android": "a"*64, "windows": "b"*64})}
        result = release.change_status("0.2.0", {"android": "c"*64, "windows": "b"*64}, before)
        self.assertTrue(result["android"]["changed"])
        self.assertFalse(result["windows"]["changed"])
        self.assertEqual(result["windows"]["last_changed_version"], "0.1.24")

    def test_release_metadata_does_not_count_as_product_change(self):
        self.assertEqual(release.affected("version.txt"), set())
        self.assertEqual(release.affected("CHANGELOG.md"), set())
        self.assertEqual(release.affected("platforms/windows/WeaselTSF/Composition.cpp"), {"windows"})
        for path in ("shared/tools/bundle-wanxiang-scheme.py",
                     "shared/tools/test_bundle_wanxiang_scheme.py",
                     "shared/manifests/wanxiang-scheme.json"):
            self.assertEqual(release.affected(path), {"android", "windows"})
        self.assertEqual(release.affected("platforms/android/build-logic/convention/src/main/kotlin/Versions.kt"), {"android"})

    def test_first_unified_release_marks_both_platforms(self):
        result = release.change_status("0.1.23", {"android": "a"*64, "windows": "b"*64})
        self.assertTrue(all(result[p]["changed"] for p in release.PLATFORMS))

    def test_shared_source_changes_invalidate_both_platforms(self):
        lock = {
            "repository": "amzxyz/librime-evo", "commit": "1"*40,
            "lua_repository": "amzxyz/librime-evo-lua", "lua_commit": "2"*40,
            "octagram_repository": "amzxyz/librime-evo-octagram", "octagram_commit": "3"*40,
            "assets": [{"arch": "x64", "sha256": "a"*64}, {"arch": "x86", "sha256": "b"*64}],
            "scheme": {"repository": "amzxyz/rime-wanxiang",
                       "ref": "rime-wanxiang-for-librime-evo", "commit": "4"*40},
        }
        with patch.object(release, "run", return_value=""):
            before = release.fingerprints("HEAD", lock)
            lock["lua_commit"] = "5"*40
            after = release.fingerprints("HEAD", lock)
        self.assertTrue(all(before[p] != after[p] for p in release.PLATFORMS))

    def test_version_only_tree_change_keeps_platform_fingerprints(self):
        lock = {
            "repository": "amzxyz/librime-evo", "commit": "1"*40,
            "lua_repository": "amzxyz/librime-evo-lua", "lua_commit": "2"*40,
            "octagram_repository": "amzxyz/librime-evo-octagram", "octagram_commit": "3"*40,
            "assets": [{"arch": "x64", "sha256": "a"*64}, {"arch": "x86", "sha256": "b"*64}],
            "scheme": {"repository": "amzxyz/rime-wanxiang",
                       "ref": "rime-wanxiang-for-librime-evo", "commit": "4"*40},
        }
        common = "100644 blob " + "5"*40 + "\tplatforms/android/app/build.gradle.kts\0"
        with patch.object(release, "run", return_value=common + "100644 blob " + "6"*40 + "\tversion.txt\0"):
            before = release.fingerprints("HEAD", lock)
        with patch.object(release, "run", return_value=common + "100644 blob " + "7"*40 + "\tversion.txt\0"):
            self.assertEqual(before, release.fingerprints("HEAD", lock))

    def test_note_groups_cover_pre_migration_android_and_shared_changes(self):
        examples = [
            ("fix: 修复旧目录的键盘图标", ["app/src/main/java/Keyboard.kt"], ("android", "修复旧目录的键盘图标")),
            ("新增文楷图标主题", ["app/src/main/assets/bundled/icons.json"], ("android", "新增文楷图标主题")),
            ("fix(windows): 修复托盘图标", ["platforms/windows/WeaselTSF/LanguageBar.cpp"], ("windows", "修复托盘图标")),
            ("fix(ci): 修复打包脚本", ["platforms/windows/test/Test.py", "shared/tools/build.py"], ("maintenance", "修复打包脚本")),
            ("ci: 更新发行工作流", [".github/workflows/release.yml"], ("maintenance", "更新发行工作流")),
            ("test: 测试输入接口", ["platforms/android/app/src/test/Test.kt"], ("maintenance", "测试输入接口")),
            ("fix: 更新两端公共资源", ["platforms/android/app/src/main/A.kt", "platforms/windows/resource/A.ico"], ("common", "更新两端公共资源")),
            ("chore(wanxiang): release 0.1.24", ["version.txt", ".release-please-manifest.json"], None),
        ]
        for subject, files, expected in examples:
            with self.subTest(subject=subject):
                self.assertEqual(release.note_entry(subject, files), expected)

    def test_notes_deduplicate_shared_and_preserve_update_markers(self):
        commits = [
            ("a"*40, "fix: 安卓改动", ["app/src/main/A.kt"]),
            ("b"*40, "feat(windows): 设置中心", ["platforms/windows/WeaselDeployer/SettingsCenter.cpp"]),
            ("c"*40, "fix: 公共改动", ["shared/common/data.txt"]),
            ("d"*40, "ci: 发行维护", [".github/workflows/release.yml"]),
            ("e"*40, "chore: release", ["version.txt"]),
        ]
        files = {sha: paths for sha, _, paths in commits}

        def git(*args):
            if args[1] == "log":
                return "\n".join(sha + "\t" + title for sha, title, _ in commits)
            return "\0".join(files[args[-1]]) + "\0"

        manifest = {"version": "0.1.24", "sources": {
            "core": "1"*40, "lua": "2"*40, "octagram": "3"*40, "scheme": "4"*40,
        }, **release.change_status("0.1.24", {"android": "a"*64, "windows": "b"*64})}
        previous = {"sources": {**manifest["sources"], "core": "5"*40}}
        upstream_commits = [{"sha": "6"*40, "subject": "fix: 内核输入修复", "parents": 1}]
        with patch.object(release, "run", side_effect=git), \
                patch.object(release, "compare_source_commits", return_value=("ahead", upstream_commits)) as compare:
            body = release.notes("amzxyz/wanxiang-ime", "v0.1.24", "f"*40,
                                 "v0.1.23", manifest, previous)
        compare.assert_called_once_with("librime-evo", "5"*40, "1"*40)
        android, windows = body.split("### Windows")
        self.assertIn("安卓改动", android)
        self.assertNotIn("设置中心", android)
        self.assertIn("设置中心", windows)
        self.assertEqual(body.count("公共改动"), 1)
        self.assertIn("<summary>构建与维护（1 项）</summary>", body)
        self.assertIn("发行维护", body)
        self.assertNotIn("ci:", body)
        self.assertNotIn("chore:", body)
        self.assertNotIn("### 持续集成", body)
        self.assertIn("<!-- wanxiang-ime-android-last-changed: v0.1.24 -->", body)
        self.assertIn("<!-- wanxiang-ime-windows-last-changed: v0.1.24 -->", body)
        self.assertIn("55555555 → 11111111", body)
        self.assertIn("**内核更新**", body)
        self.assertIn("内核输入修复", body)
        self.assertNotIn("**插件更新**", body)
        self.assertNotIn("**方案更新**", body)

    def test_compare_source_reads_all_pages_and_orders_newest_first(self):
        commits = [{"sha": f"{n:040x}", "subject": f"fix: {n}", "parents": 1} for n in range(1, 102)]
        responses = [json.dumps({"status": "ahead", "total_commits": 101, "ahead_by": 101,
                                 "commits": batch}) for batch in (commits[:100], commits[100:])]
        with patch.object(release, "run", side_effect=responses) as api:
            status, result = release.compare_source_commits("librime-evo", "a"*40, "b"*40)
        self.assertEqual(status, "ahead")
        self.assertEqual(result, list(reversed(commits)))
        self.assertEqual(api.call_count, 2)
        self.assertIn(f"repos/amzxyz/librime-evo/compare/{'a'*40}...{'b'*40}?per_page=100&page=1", api.call_args_list[0].args)
        self.assertIn("page=2", api.call_args_list[1].args[2])

    def test_compare_rejects_truncated_or_duplicate_pages(self):
        commit = {"sha": "1"*40, "subject": "fix: 示例", "parents": 1}
        def page(commits):
            return json.dumps({"status": "ahead", "total_commits": 2, "ahead_by": 2, "commits": commits})
        for second in ([], [commit]):
            with self.subTest(second=second), patch.object(release, "run", side_effect=[page([commit]), page(second)]):
                with self.assertRaises(ValueError):
                    release.compare_source_commits("librime-evo", "a"*40, "b"*40)

    def test_upstream_groups_use_exact_shas_and_keep_maintenance_separate(self):
        current = {"core": "1"*40, "lua": "2"*40, "octagram": "3"*40, "scheme": "4"*40}
        previous = {k: "a"*40 for k in current}
        def compare(repo, old, new):
            self.assertEqual(old, "a"*40)
            key = next(k for k, (name, _) in release.UPSTREAM_REPOS.items() if name == repo)
            self.assertEqual(new, current[key])
            return "ahead", [
                {"sha": "b"*40, "subject": f"fix: {key} 更新 [详情] <tag> @user", "parents": 1},
                {"sha": "c"*40, "subject": f"ci: {key} 构建", "parents": 1},
                {"sha": "d"*40, "subject": "Merge branch", "parents": 2},
            ]
        with patch.object(release, "compare_source_commits", side_effect=compare) as query:
            groups, maintenance, links, missing = release.upstream_notes(current, previous)
        self.assertEqual(query.call_count, 4)
        self.assertIn("core 更新", "\n".join(groups["内核更新"]))
        self.assertIn("lua 更新", "\n".join(groups["插件更新"]))
        self.assertIn("octagram 更新", "\n".join(groups["插件更新"]))
        self.assertIn("scheme 更新", "\n".join(groups["方案更新"]))
        self.assertIn(r"\[详情\] &lt;tag&gt; &#64;user", "\n".join(groups["方案更新"]))
        self.assertNotIn("Merge branch", str(groups))
        self.assertNotIn("构建", str(groups))
        self.assertEqual(len(maintenance), 4)
        self.assertEqual(len(links), 4)
        self.assertEqual(missing, [])

    def test_unchanged_and_first_release_do_not_fetch_arbitrary_history(self):
        current = {k: "1"*40 for k in release.UPSTREAM_REPOS}
        with patch.object(release, "compare_source_commits") as compare:
            groups, maintenance, links, missing = release.upstream_notes(current, current)
            self.assertFalse(any(groups.values()))
            self.assertFalse(maintenance)
            self.assertFalse(missing)
            groups, maintenance, links, missing = release.upstream_notes(current, {})
            self.assertFalse(any(groups.values()))
            self.assertEqual(len(links), 4)
            self.assertEqual(len(missing), 4)
            compare.assert_not_called()

    def test_upstream_rollback_and_large_range_are_explicit(self):
        current = {k: "1"*40 for k in release.UPSTREAM_REPOS}
        previous = {**current, "core": "2"*40}
        with patch.object(release, "compare_source_commits", return_value=("behind", [])):
            groups, _, _, _ = release.upstream_notes(current, previous)
        self.assertIn("非快进变更", "\n".join(groups["内核更新"]))
        self.assertIn("无新增提交", "\n".join(groups["内核更新"]))
        commits = [{"sha": f"{n:040x}", "subject": f"fix: 改动 {n}", "parents": 1} for n in range(32)]
        with patch.object(release, "compare_source_commits", return_value=("ahead", commits)):
            groups, _, _, _ = release.upstream_notes(current, previous)
        self.assertIn("其余 7 项改动见完整对比", "\n".join(groups["内核更新"]))

    def test_upstream_comparison_failure_blocks_incomplete_release_notes(self):
        current = {k: "1"*40 for k in release.UPSTREAM_REPOS}
        previous = {**current, "scheme": "2"*40}
        with patch.object(release, "compare_source_commits", side_effect=ValueError("incomplete")):
            with self.assertRaisesRegex(ValueError, "incomplete"):
                release.upstream_notes(current, previous)

    def test_public_assets_exclude_internal_receipts(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            mobile = root / "android"
            desktop = root / "windows"
            mobile.mkdir()
            desktop.mkdir()
            apks = [mobile / ("wanxiang-0.1.24-" + abi + ".apk")
                    for abi in ("arm64-v8a", "x86_64")]
            installer = desktop / "wanxiang-ime-windows-0.1.24-installer.exe"
            for path in (*apks, installer, mobile / "evo-release.lock.json",
                         mobile / "wanxiang-scheme-manifest.json", desktop / "evo-sdk-receipt.json",
                         desktop / "evo-version-info.txt", desktop / "wanxiang-scheme-manifest.json"):
                path.write_bytes(path.name.encode())
            manifest = {"schema_version": 1, "version": "0.1.24"}
            output = root / "dist"
            release.stage_public_assets(output, apks, installer, manifest)
            names = {p.name for p in (*apks, installer)}
            self.assertEqual({p.name for p in output.iterdir()},
                             names | {"SHA256SUMS.txt", "release-manifest.json"})
            self.assertEqual(json.loads((output / "release-manifest.json").read_text()), manifest)
            self.assertEqual(set(manifest["packages"]), names)
            release.verify_checksums(output, [output / name for name in names])

    def test_linux_assets_keep_identical_deb_names_separate(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for distro, (separator, arch, extension) in release.LINUX_PACKAGE_FORMATS.items():
                artifact = root / f"fcitx5-wanxiang-{distro}-x86_64"
                artifact.mkdir()
                package = artifact / f"fcitx5-wanxiang{separator}0.1.24-11{arch}{extension}"
                package.write_text(distro)
            linux = release.linux_packages(root, "0.1.24")
            self.assertEqual(len({name for _, name in linux.values()}), 5)
            installer = root / "wanxiang-ime-windows-0.1.24-installer.exe"
            installer.write_bytes(b"installer")
            output = root / "dist"
            manifest = {"schema_version": 1, "version": "0.1.24"}
            release.stage_public_assets(output, [], installer, manifest, linux)
            self.assertEqual(set(manifest["linux"]["packages"]), set(release.LINUX_PACKAGE_FORMATS))
            for distro, (_, name) in linux.items():
                self.assertEqual((output / name).read_text(), distro)
            release.verify_checksums(output, [output / name for name in manifest["packages"]])

            with self.assertRaisesRegex(ValueError, "Invalid .* Linux package"):
                release.linux_packages(root, "0.1.25")
            linux["Ubuntu-26.04"][0].unlink()
            with self.assertRaisesRegex(ValueError, "Expected one Linux package for Ubuntu"):
                release.linux_packages(root, "0.1.24")
