# 万象拼音 Fcitx5 插件

安装包名为 `fcitx5-wanxiang`，Fcitx5 里的输入法名称为「万象拼音」，ID 为 `wanxiang-ime`。包内自带 EVO 内核、LuaJIT、Octagram 和万象 EVO 专用方案。它可以与 `fcitx5-rime` 共存，使用独立的配置和用户词库。

## 下载和安装

正式版在 [GitHub Release](https://github.com/amzxyz/wanxiang-ime/releases) 按发行版下载，开发版可从 [Linux 安装包任务](https://github.com/amzxyz/wanxiang-ime/actions/workflows/linux-build.yml) 获取。当前提供 x86_64 安装包，请选择与系统对应的构建产物。

| 构建环境 | Fcitx5 下限 | 安装命令 |
| --- | --- | --- |
| Arch Linux | 5.1.22 | `sudo pacman -U ./fcitx5-wanxiang-*.pkg.tar.zst` |
| Debian 13（trixie） | 5.1.12 | `sudo apt install ./fcitx5-wanxiang_*.deb` |
| Ubuntu 26.04（resolute） | 5.1.19 | `sudo apt install ./fcitx5-wanxiang_*.deb` |
| Debian 14（forky） | 5.1.22 | `sudo apt install ./fcitx5-wanxiang_*.deb` |
| Fedora 44 | 5.1.22 | `sudo dnf install ./fcitx5-wanxiang-*.rpm` |

Fcitx5 5.1.22 起支持跟随 Caps Lock 更新托盘的英文大小写图标。针对更早版本构建的安装包使用普通英文图标。

安装后在 Fcitx5 配置器里添加「万象拼音」。首次启用会部署随包方案，运行时设置在托盘的「万象设置」里打开。个人数据默认位于 `~/.local/share/fcitx5/wanxiang`，配置默认在 `~/.config/fcitx5/conf/wanxiang-ime.conf`。

「通用设置」管理预编辑、中英文状态和切换输入法时的行为。调整后点「应用」批量保存。「恢复默认」把本页选项恢复到插件默认值，等待应用。

## 构建与验证

Arch 在本目录执行 `makepkg -s`。Debian、Ubuntu 和 Fedora 在各自环境中安装 CI 列出的构建依赖，再执行 `bash build-package.sh DEB 输出目录` 或 `bash build-package.sh RPM 输出目录`。三种包使用仓库根目录的 `version.txt` 和同一组源码提交及归档校验值。

安装测试包后，运行 `dbus-run-session -- python3 tests/coexist.py /`。测试要求同时安装 `fcitx5-rime`、朙月拼音、Python D-Bus 和 PyGObject，在临时配置里检查双输入法切换、候选上屏及运行时设置。

Linux 前端基于 [fcitx5-rime](https://github.com/fcitx/fcitx5-rime)，随包的源项目许可及方案署名位于 `/usr/share/licenses/fcitx5-wanxiang`。
