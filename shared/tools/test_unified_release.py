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
        with patch.object(release, "run", side_effect=git):
            body = release.notes("amzxyz/wanxiang-ime", "v0.1.24", "f"*40,
                                 "v0.1.23", manifest, previous)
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
