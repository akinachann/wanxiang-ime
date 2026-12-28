# 万象拼音 · Wanxiang IME

万象拼音是一款基于 [Rime 中州韵输入法引擎](https://github.com/rime/librime) 的开源跨平台输入法。本仓库维护 Android、Windows 和 Linux 前端，旨在让万象拼音更易安装、更易配置、更易使用，让用户无需自行搭建复杂的输入法环境，也能获得完整的输入体验。

**内置万象拼音，但不局限于万象拼音。** 前端默认集成适配 EVO 内核的万象方案，用户也可以导入、修改或自行设计兼容的 Rime 输入方案，使用自己的词库、编码规则和功能配置。

## 平台与版本

| 平台 | 系统要求 | 正式发行架构 | 源码 |
| --- | --- | --- | --- |
| Android | Android 11 及以上 | arm64-v8a、x86_64 | [Android](platforms/android/) |
| Windows | Windows 10 / 11 | x86、x64 | [Windows](platforms/windows/) |
| macOS | macOS 13 及以上 | Apple Silicon、Intel | [macOS 测试版](platforms/macos/) |
| Linux | Fcitx5 5.1.22 及以上 | x86_64（CI 测试包） | [Linux](platforms/linux/) |

各平台使用 [version.txt](version.txt) 管理版本号。Android 和 Windows 统一发布正式版，Linux 与 macOS 测试安装包由 CI 生成。

方案可以用 `rime_api.get_distribution_code_name()` 区分前端。Android 上报 `wanxiang-ime-android`，Windows 上报 `wanxiang-ime-windows`，Linux 上报 `wanxiang-ime-linux`，macOS 上报 `wanxiang-ime-macos`。旧版分别上报 `wanxiang.pinyin.ime` 和 `wanxiang-ime`。新平台统一使用 `wanxiang-ime-<平台小写名>`，应用包名和用户目录保持独立。

- [正式版下载](https://github.com/amzxyz/wanxiang-ime/releases)
- [开发测试版](https://github.com/amzxyz/wanxiang-ime/actions)
- [万象拼音使用文档](https://amzxyz.github.io/)

## 万象更新

- Windows：语言模型支持断点续传，首次下载优先 CNB。下载时可以正常输入、切换设置页面或最小化窗口，关闭下载中的设置窗口也会最小化并继续；停止下载保留有效断点。模型长度与 DLM 文件头检查通过后才进入维护并替换原模型。
- Android：方案、词库、附加词库与模型更新由后台 WorkManager 任务统一管理。离开设置页面不会取消下载；网络中断或系统暂停后自动恢复，重试耗尽后再次提交相同目标与更新项目可继续使用失败任务中的有效断点。显式取消则终止任务并清理暂存数据。
- 两端只在服务器提供强 ETag 且返回匹配的 Range 时续传；版本变化、服务器不支持 Range 等情况安全地重新下载，不混合不同来源的文件。

## 词库导入

Android 与 Windows 均支持在同一个构建资源下批量导入原生词库（`.dict.yaml`）及滤镜文件（`.txt`）。一次最多选择 128 个文件；相同文件名更新资源库中的已有文件。整批暂存、挂载并部署，失败时恢复原有资源及配置。辅助码覆盖和已有文件的重新导入仍为单选。

## 相关项目

| 项目 | 职责 |
| --- | --- |
| [librime-evo](https://github.com/amzxyz/librime-evo) | 基于 librime 独立演进的 Rime 输入法内核 |
| [librime-evo-lua](https://github.com/amzxyz/librime-evo-lua) | EVO 内核的 Lua 扩展，提供方案脚本与引擎接口 |
| [librime-evo-octagram](https://github.com/amzxyz/librime-evo-octagram) | 语言模型的构建与加载，为组句、搭配及前文调频提供支持 |
| [rime-wanxiang](https://github.com/amzxyz/rime-wanxiang) | 万象拼音输入方案，提供编码规则与输入功能；前端内置其 [EVO 专用分支](https://github.com/amzxyz/rime-wanxiang/tree/rime-wanxiang-for-librime-evo) |
| [rime-wanxiang-data](https://github.com/amzxyz/rime-wanxiang-data) | 万象词库、语言模型、拼音标注与数据处理工具 |

EVO 内核、Lua 扩展和 Octagram 插件均是面向 Rime 生态的公共开源项目，独立开发和维护，不是为万象拼音专设的私有组件。其他输入方案及前端也可使用这些基础能力，欢迎社区共同参与开发。

## 开源许可

本仓库汇集不同许可的前端项目，各自沿用上游开源许可。Android 前端采用 LGPL-2.1（具体文件遵循其 SPDX 标识），Windows 前端采用 GPL-3.0；独立子项目遵循各自的许可证。

详见 [Android 许可](platforms/android/README.md)、[Windows 许可](platforms/windows/README.md) 及[仓库许可说明](LICENSE.md)。

感谢 Rime、Fcitx5 for Android、小狼毫及各上游项目的开发者，也感谢所有参与万象生态建设的贡献者。
