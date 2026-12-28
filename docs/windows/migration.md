# Windows 开发与接入

来源：小狼毫 Nightly `0.17.4.101.78ca35b` 的完整原始树保存在 [f2413e2](https://github.com/amzxyz/wanxiang-ime/commit/f2413e2bbb8e5a9a8b33716a43baa5ec19a55a98)。许可证及作者声明保留。

## 产品边界

- CLSID：CB0B825B-73F3-5BA8-8BDD-16542F398D0D
- Profile GUID：CDBC08D6-F015-5BD5-8D83-641E58F01D3D
- 注册表：HKLM/HKCU Software\\Wanxiang\\IME（机器配置使用 Win32 注册表视图）
- IPC：WanxiangNamedPipe、WanxiangIPCWindow_1.0；独立服务与部署 Mutex
- 进程：WanxiangServer.exe、WanxiangDeployer.exe、WanxiangSetup.exe；TSF：wanxiang.dll / wanxiangx64.dll
- 用户数据：%APPDATA%\\wanxiang-ime；不读取小狼毫的用户目录和注册表。
- 安装目录固定为 Program Files\\wanxiang-ime，升级仅替换本产品共享方案资源；卸载保留用户数据。
- 公共方案 `data/` 随安装包完整分发。升级先结束设置及输入服务并检查整个目录树的占用，再完整删除旧 `data/` 并直接释放新方案；不合并、备份或还原公共方案。仅清理旧版安装遗留的 `data.next/`、`data.previous/`，删除失败则终止，重试仍从清空开始。用户数据目录（含自选位置）不在此操作范围内。
- 当前保留 `weasel.yaml` 和内部 C++ 工程名称，避免影响已有的方案前端配置以及上游源码同步。

## 词库挂载

Android、Windows、Linux 和 macOS 都按用户目录中的 `resource_imports/manifest.json` 显示已有挂载。手动导入只把所选文件挂到目标构建资源。声明同名构建资源的方案共享该挂载，其他资源的挂载独立管理。

固定词库通过 `packs` 追加，复写通过 `files` 追加。每份辅助码资源同时使用一张字表。导入后，前端在方案的 `custom.yaml` 中设置 `build/$aux_code/source`（以 `$aux_code` 为例），保留原有的分组与转写规则。停用或移除时只撤销该项补丁，重新部署后恢复方案默认字表，原文件保持不变。

停用会保留挂载记录。移除挂载会清掉该记录，文件保留在资源库。需要删除文件时，先移除它在各资源中的挂载，再从资源库删除。只改挂载清单且已部署状态符合预期时，设置页直接保存清单。改动编译输入或发现已部署的挂载失步时，通过现有部署流程校验并应用。

## 构建

Windows CI 在每次运行时从 [EVO 主分支最新已发布的夜版](https://github.com/amzxyz/librime-evo/releases/tag/latest) 解析并下载 x86/x64 SDK，验证归档 SHA-256、内核与实际插件来源，不再提交固定 SDK 版本。正式发行两端共用同一次解析的构建快照。方案和 Android 一样解析 EVO 专用分支，并复用白名单与文件哈希校验。旧 librime 和 plum 子模块已移除；不再支持传统 OpenCC / 旧预设安装路径。上游原始 `output/data/weasel.yaml` 不再随源码维护，构建时导入万象专用方案中的 `weasel.yaml` 与其他资源。

TSF 在编辑焦点、光标或正文改变后刷新插入位置的文本片段。新快照随下一次按键发送，服务端在处理该按键前交给支持 `RIME_EVO_EDITOR_CONTEXT` 的内核。发布时使用提供该接口的 SDK 锁定版本，旧 SDK 仍可正常输入。

MSBuild + NSIS 是当前构建方式。CI 与本地构建从根目录 version.txt 读取产品版本；生成双架构安装器和 SHA-256 清单，上传 Actions artifacts。先验证 GUI 产品标识、安装、部署、重复安装和卸载；不要在未验证的机器上覆盖正式输入法。实际输入、候选、学习、同步及 ARM64 仍需独立验收。统一正式 Release 复用相同构建流程，须等待 Android 与 Windows 全部通过。DLM 模型不随首次安装器分发。首次安装后从开始菜单启动万象服务，或重新登录；避免安装器以管理员权限启动常驻输入服务。

开发机使用 Visual Studio 2022 C++、Boost 1.84.0、Python 3.12、7-Zip、NSIS。参考根目录 .github/workflows/windows-build.yml 的资源准备步骤；在 `platforms/windows` 下运行 `build.bat installer`。需先准备锁定 SDK、方案和许可文件，并设置 WANXIANG_EVO_SDK=1。旧 Xmake 与传统安装脚本不再是产品构建入口。

新安装统一使用 `wanxiang-ime` 目录及发行标识。若已安装此前的测试版，保留经注册表和安装标记确认的原程序目录；已有用户目录及自定义位置不移动、不删除。内部可执行文件名称、系统 DLL、GUID、注册表结构及 `weasel.yaml` 保持不变。
