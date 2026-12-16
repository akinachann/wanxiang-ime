import hashlib
import io
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

spec = importlib.util.spec_from_file_location(
    "sdk", Path(__file__).with_name("resolve-windows-evo-sdk.py"))
sdk = importlib.util.module_from_spec(spec)
spec.loader.exec_module(sdk)


class WindowsSdkTest(unittest.TestCase):
    def release(self, sha):
        return {"id": 1, "tag_name": "latest", "draft": False, "target_commitish": "main",
                "assets": [
                    {"name": f"rime-{sha[:7]}-Windows-msvc-{arch}.7z",
                     "id": i, "state": "uploaded", "size": 10, "digest": "sha256:" + "a" * 64}
                    for i, arch in enumerate(("x64", "x86"), 1)]}

    def test_follows_new_nightly_and_rejects_obsolete_or_partial_assets(self):
        for sha in ("1" * 40, "2" * 40):
            release = self.release(sha)
            assets = sdk.assets_for_release(release, sha)
            self.assertEqual([a["arch"] for a in assets], ["x64", "x86"])
            self.assertTrue(all(sha[:7] in a["name"] for a in assets))
            with self.assertRaisesRegex(ValueError, "missing"):
                sdk.assets_for_release(release, "3" * 40)
            release["assets"].pop()
            with self.assertRaisesRegex(ValueError, "missing"):
                sdk.assets_for_release(release, sha)

    def test_rejects_untrusted_or_unhashed_release(self):
        sha = "1" * 40
        release = self.release(sha)
        release["target_commitish"] = "dev"
        with self.assertRaises(ValueError):
            sdk.assets_for_release(release, sha)
        release["target_commitish"] = "main"
        release["assets"][0]["digest"] = None
        with self.assertRaisesRegex(ValueError, "SHA256"):
            sdk.assets_for_release(release, sha)

    def test_accepts_only_published_main_ancestry(self):
        core, head = "1" * 40, "2" * 40
        with patch.object(sdk, "api", side_effect=[{"object": {"sha": head}}, {"status": "ahead"}]):
            sdk.check_main(core)
        with patch.object(sdk, "api", side_effect=[{"object": {"sha": head}}, {"status": "diverged"}]):
            with self.assertRaisesRegex(ValueError, "not on main"):
                sdk.check_main(core)

    def test_download_checks_actual_bytes(self):
        body = b"archive"
        with tempfile.TemporaryDirectory() as tmp:
            dest = Path(tmp) / "sdk.7z"
            asset = {"name": "sdk.7z", "sha256": hashlib.sha256(body).hexdigest()}
            with patch.object(sdk, "urlopen", return_value=io.BytesIO(body)):
                sdk.download(asset, dest)
            self.assertEqual(dest.read_bytes(), body)
            with patch.object(sdk, "urlopen", return_value=io.BytesIO(b"corrupted")):
                with self.assertRaisesRegex(ValueError, "checksum mismatch"):
                    sdk.download(asset, dest)

    def test_resolves_actual_plugin_revisions_and_scheme(self):
        core, lua, octagram, scheme = ("1" * 40, "2" * 40, "3" * 40, "4" * 40)
        info = f"librime\n{core[:7]}\n{sdk.PLUGINS['lua']}\n{lua[:7]}\n{sdk.PLUGINS['octagram']}\nv1-2-g{octagram[:7]}\n"
        with tempfile.TemporaryDirectory() as tmp, \
                patch.object(sdk, "api", side_effect=[
                    {"object": {"type": "commit", "sha": core}}, self.release(core),
                    {"object": {"sha": core}}, {"sha": core}, {"sha": lua}, {"sha": octagram}]), \
                patch.object(sdk, "download"), \
                patch.object(sdk.subprocess, "check_output", side_effect=[info.encode(), info.encode(), scheme]):
            snapshot = sdk.resolve_snapshot(Path(tmp))
        self.assertEqual(snapshot["commit"], core)
        self.assertEqual(snapshot["lua_commit"], lua)
        self.assertEqual(snapshot["octagram_commit"], octagram)
        self.assertEqual(snapshot["scheme"]["commit"], scheme)

    def test_rejects_cross_architecture_mismatch(self):
        core = "1" * 40
        with tempfile.TemporaryDirectory() as tmp, \
                patch.object(sdk, "api", side_effect=[
                    {"object": {"type": "commit", "sha": core}}, self.release(core),
                    {"object": {"sha": core}}]), \
                patch.object(sdk, "download"), \
                patch.object(sdk.subprocess, "check_output", side_effect=[b"one", b"two"]):
            with self.assertRaisesRegex(ValueError, "differ"):
                sdk.resolve_snapshot(Path(tmp))

    def test_retries_whole_snapshot_then_publishes_manifest(self):
        core = "1" * 40
        manifest = {"commit": core, "assets": sdk.assets_for_release(self.release(core), core)}
        calls = []
        def rotating(directory):
            calls.append(directory)
            if len(calls) == 1:
                # A partially downloaded old release must never become the snapshot.
                (directory / "old.7z").write_bytes(b"partial")
                raise ValueError("rotated")
            for asset in manifest["assets"]:
                (directory / asset["name"]).write_bytes(b"archive")
            return manifest

        with tempfile.TemporaryDirectory() as tmp, patch.object(sdk.time, "sleep"), \
                patch.object(sdk, "resolve_snapshot", side_effect=rotating):
            output = Path(tmp)
            sdk.prepare(output)
            self.assertEqual(len(calls), 2)
            self.assertEqual(json.loads((output / "manifest.json").read_text()), manifest)
            self.assertEqual({p.name for p in output.iterdir()},
                             {"manifest.json", *(a["name"] for a in manifest["assets"])})



if __name__ == "__main__":
    unittest.main()
