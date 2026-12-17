import unittest

from prepare_fork_release_readme import (
    ANDROID_ONLY_NOTE,
    FORK_ACTIONS,
    FORK_PLATFORM_HEADER,
    FORK_RELEASE_NOTE,
    FORK_RELEASES,
    LEGACY_PACKAGE_NOTE,
    PACKAGE_NOTE,
    UPSTREAM_PLATFORM_HEADER,
    UPSTREAM_RELEASE_NOTE,
    prepare,
)


UPSTREAM_README = f"""\
{UPSTREAM_PLATFORM_HEADER}
{UPSTREAM_RELEASE_NOTE}
- [正式版下载](https://github.com/amzxyz/wanxiang-ime/releases)
- [开发测试版](https://github.com/amzxyz/wanxiang-ime/actions)
- [万象拼音使用文档](https://amzxyz.github.io/)
"""


class PrepareForkReadmeTest(unittest.TestCase):
    def test_rewrites_fork_links_and_documents_package_identity(self):
        result = prepare(UPSTREAM_README)
        self.assertIn(FORK_RELEASES, result)
        self.assertIn(FORK_ACTIONS, result)
        self.assertIn(PACKAGE_NOTE, result)
        self.assertIn(ANDROID_ONLY_NOTE, result)
        self.assertIn(FORK_PLATFORM_HEADER, result)
        self.assertIn(FORK_RELEASE_NOTE, result)
        self.assertNotIn(UPSTREAM_PLATFORM_HEADER, result)
        self.assertNotIn(UPSTREAM_RELEASE_NOTE, result)
        self.assertNotIn("https://github.com/amzxyz/wanxiang-ime/releases", result)

    def test_is_idempotent(self):
        result = prepare(UPSTREAM_README)
        self.assertEqual(prepare(result), result)
        self.assertIn("wanxiang.pinyin.ime.aidl", result)

    def test_migrates_legacy_package_note(self):
        result = prepare(UPSTREAM_README + LEGACY_PACKAGE_NOTE + "\n")
        self.assertIn(PACKAGE_NOTE, result)
        self.assertNotIn(LEGACY_PACKAGE_NOTE, result)

    def test_rejects_unrecognized_upstream_readme(self):
        with self.assertRaises(ValueError):
            prepare("Unexpected upstream README")


if __name__ == "__main__":
    unittest.main()
