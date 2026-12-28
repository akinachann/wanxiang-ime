# 万象拼音 macOS

基于鼠须管的 Swift / InputMethodKit 前端，内置 EVO、Lua、Octagram、Predict 和万象桌面方案。源码基线见 [macOS 上游记录](../../shared/manifests/macos-upstream.json)。

## 安装测试版

从 [macOS 构建](https://github.com/amzxyz/wanxiang-ime/actions/workflows/macos-build.yml) 下载通过双架构验证的 `wanxiang-ime-macos-universal` 构建产物。解压后双击 `wanxiang-ime-macos-*-universal.pkg`。测试包内的应用使用临时签名，安装器未做 Apple 公证。macOS 拦截可信测试包时，可在「系统设置 → 隐私与安全性」查看系统提供的允许安装入口。[Apple 安装说明](https://support.apple.com/zh-cn/102445)

安装完成后，在「系统设置 → 键盘 → 输入法」添加「万象拼音」，再从输入法菜单选择。首次安装后系统未刷新输入源时，注销并重新登录。安装与升级使用 `/Library/Input Methods/Wanxiang.app`，用户数据在 `~/Library/Wanxiang/`。应用、输入源和安装收据均使用独立标识，可与鼠须管并存。

## 设置

从 macOS 输入法菜单点「设置」。选中要启用的方案，设置首选后点「部署」。展开已启用、已部署方案的「更多设置」即可配置该方案提供的输入方式、辅助码、纠错、模糊音等运行时选项。设置通过 EVO API 保存，在运行中的同方案会话生效。

「主题」可分别选择浅色和深色配色，基于预设创建或编辑个人配色。「候选样式」配置排列、字体字号和窗口参数。「通用设置」管理行内预编辑、跨窗口中英状态、键盘布局、候选交互和状态提示。「应用偏好」可针对指定 macOS 应用设置初始中英状态、行内预编辑和专属兼容选项。点击「应用」后写入万象用户目录中的 `squirrel.custom.yaml`，输入方案的运行时选项由 EVO 独立保存。「数据管理」提供用户数据同步、部署和目录入口。

## 构建验证

GitHub Actions 从 EVO 的公开发布解析并校验同批内核与依赖，使用仓库通用的方案打包脚本。Apple Silicon 和 Intel runner 分别用 Installer 安装同一份通用包。检查应用签名、架构、输入源标识、动态库和方案，再在临时数据目录验证全拼、自然码、运行时设置、方案顺序和界面配置。也验证两个会话的运行时设置、布尔与多选项、候选渲染参数、个人配色的新增编辑与删除，以及打包后的品牌资源。CI 产物附带 SHA-256 与内核、方案来源记录。

使用真机检查 Safari、微信和 WPS 的输入、候选定位、前后台切换与重复安装。系统提供的输入源列表、第三方应用的预编辑和首次下载的 Gatekeeper 行为需要实际桌面会话。
