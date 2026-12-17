#!/usr/bin/env python3
"""Reapply Fork release links and Android package identity to an upstream README."""
import argparse
from pathlib import Path

FORK_RELEASES = "https://github.com/akinachann/wanxiang-ime/releases"
FORK_ACTIONS = "https://github.com/akinachann/wanxiang-ime/actions"
PACKAGE_NOTE = "本 Fork 的 Android Release 包名为 `wanxiang.pinyin.ime.aidl`，可与上游正式版并行安装。"
LEGACY_PACKAGE_NOTE = "本 Fork 的 Android Release 包名为 `wanxiang.pinyin.ime.fork`，可与上游正式版并行安装。"
ANDROID_ONLY_NOTE = "本 Fork 当前正式发行仅提供 Android APK，不构建或发布 Windows 安装包。"
DOC_LINK = "- [万象拼音使用文档](https://amzxyz.github.io/)"
UPSTREAM_PLATFORM_HEADER = "| 平台 | 系统要求 | 正式发行架构 | 源码 |"
FORK_PLATFORM_HEADER = "| 平台 | 系统要求 | 支持架构 | 源码 |"
UPSTREAM_RELEASE_NOTE = "两个平台统一使用 [version.txt](version.txt) 中的发行版本号，独立开发和测试，统一发布正式版。相同的发行版本号不代表两个平台均有功能更新，具体变更以发布说明为准。"
FORK_RELEASE_NOTE = "两个平台统一使用 [version.txt](version.txt) 中的发行版本号，独立开发和测试。相同的发行版本号不代表两个平台均有功能更新，具体变更以发布说明为准。"


def prepare(text):
    text = text.replace(LEGACY_PACKAGE_NOTE, PACKAGE_NOTE)
    for upstream, fork, description in (
        (UPSTREAM_PLATFORM_HEADER, FORK_PLATFORM_HEADER, "platform header"),
        (UPSTREAM_RELEASE_NOTE, FORK_RELEASE_NOTE, "unified release note"),
    ):
        if upstream in text:
            text = text.replace(upstream, fork, 1)
        elif fork not in text:
            raise ValueError(f"README is missing the upstream or Fork {description}")

    for kind, destination in (("releases", FORK_RELEASES), ("actions", FORK_ACTIONS)):
        upstream = f"https://github.com/amzxyz/wanxiang-ime/{kind}"
        if upstream in text:
            text = text.replace(upstream, destination)
        elif destination not in text:
            raise ValueError(f"README is missing the upstream or Fork {kind} link")

    for note in (ANDROID_ONLY_NOTE, PACKAGE_NOTE):
        if note in text:
            continue
        if DOC_LINK not in text:
            raise ValueError("README is missing the usage documentation link anchor")
        text = text.replace(DOC_LINK, DOC_LINK + "\n\n" + note, 1)
    return text


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("readme", nargs="?", type=Path, default=Path("README.md"))
    args = parser.parse_args()
    original = args.readme.read_text(encoding="utf-8")
    updated = prepare(original)
    if updated != original:
        args.readme.write_text(updated, encoding="utf-8")


if __name__ == "__main__":
    main()
