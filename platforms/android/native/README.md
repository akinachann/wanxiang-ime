# Android Rime SDK

Debug CI 在每次运行开始时解析 librime-evo、librime-evo-lua、librime-evo-octagram 的 `main` 最新提交，并将三个 SHA 固定为本次运行的不可变快照。Release 入口从 EVO 主分支最新已发布的夜版解析一次实际内核和插件提交及最新专用方案，生成共享构建快照；Android 的 prepare job 读取这份快照中与 Windows 一致的提交，各发布架构与单元测试共用同一快照；各 job 生成本次运行的 `native/evo-release.lock.json`，逐 ABI 从源码编译并验证来源、链接和文件哈希。Release 必须传入 `-PreleaseEvoSdkDir=/absolute/path/to/evo-sdk`，拒绝未匹配本次快照的 SDK。

开发者可通过 `-PlocalRimeSdkDir=/absolute/path/to/development-sdk` 验证本地 SDK。正式版使用 `-PreleaseEvoSdkDir`。本地 Release 验证使用共享锁内的三个 EVO 提交生成 `native/evo-release.lock.json`，不自行追踪最新 main。

目前 `rime-sdk.lock.json` 仅作为过渡期依赖种子：`prepareRimeSdk` 下载并校验归档。EVO 构建仅复用与其 gitlink 一致且通过 SHA-256 校验的 LevelDB、Marisa、yaml-cpp及对应许可证，不链接归档中的旧 librime、Lua 或 OpenCC 静态库。正式 APK 内置引擎必须是 EVO。后续可迁移到独立的万象 Android 依赖 SDK。

应用和诊断包要求 Android 11（API 30）及以上。EVO 源码编译、LuaJIT 目标编译器和链接探针共用 `Versions.minSdk`。

构建步骤见 `.github/workflows/release.yml`，源码构建脚本为 `tools/build-evo-sdk.py`。审计工具 `tools/verify-direct-rime-apk.py` 与 `tools/audit-direct-rime-link.py` 校验 APK 与真实静态链接输入。APK 内的 `assets/bundled/rime-sdk-manifest.json` 记录内核来源。

使用内置日志的 EVO SDK 在清单中标记 `logging_backend: builtin`，构建、校验和链接均按这一配置处理。旧 SDK 沿用 `libspdlog.a`。

提供 `RIME_EVO_EDITOR_CONTEXT` 的 SDK 可接收编辑位置两侧的短文本和选区状态。输入服务在光标移动或重新显示键盘时预读插入位置，同一帧内连续移动只取最后的位置。按键先到时直接沿用按键采集流程，不等待预读。引擎 owner 在处理按键前应用最新快照。读取慢的编辑器先使用已知位置或未知状态，常规组字复用已取得的快照。密码及禁止个性化学习的输入框只传未知状态。旧 SDK 使用内核原有的上屏历史判断英文空格。

内置正式方案仅来自 `amzxyz/rime-wanxiang` 的 `rime-wanxiang-for-librime-evo` 分支。无共享预设子模块，不分发旧 OpenCC 数据。`native/empty-workspace/default.yaml` 仅提供空 `schema_list`，用于 Direct Boot 和主动创建的空工作目录，不是另一套方案。用户仍可导入自己的方案或授权兼容的引擎 APK。
