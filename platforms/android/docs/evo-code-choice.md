# EVO 编码选择对接

内核契约见 [Prism 公共编码选择](https://github.com/amzxyz/librime-evo/blob/main/docs/code_choice.zh-CN.md)。

Debug 与 Release CI 在运行开始时分别解析 EVO、EVO Lua 与 EVO Octagram 的 `main` 最新提交，并固定 SHA 快照；Release 的所有 ABI 和单元测试共用同一快照。使用已校验 SDK
的 LevelDB、Marisa、yaml-cpp 依赖库（检查与 EVO gitlink 一致），从源码编译
当前核心、内嵌 LuaJIT 与 Octagram。旧 SDK 的 librime、Lua、OpenCC 静态库不参与 EVO 链接。
OpenCC 数据仍作为原有资源保留。SDK manifest 记录核心 commit/tree、插件 commit、
Android 构建适配及依赖来源。通过真实最终链接探针后，交给 Gradle localRimeSdkDir。
正式 Release 在 prepare job 动态解析三个仓库的最新提交，并在每个隔离 job 中生成本次运行的 `native/evo-release.lock.json`；各发布架构从同一组 SHA 源码编译并通过 `-PreleaseEvoSdkDir` 接入。CI 核对 SDK 来源、哈希、最终 APK 内的 EVO manifest 与实际链接输入，不允许旧内核回退。

JNI 通过 `get_code_choice_graph` 获取指定原码位置的最终选项，以及对应的原始字节区间、替换文本和显示名。
空闲资源预热时，Android 显式请求 `prewarm_schema_interruptible`，以内核保存的方案和设置准备编码筛选缓存。输入开始时取消进行中的可选预热。
建立会话时仍调用 `prepare_code_choice_layers`，接手尚在预热中的资源，或在预热跳过时准备当前方案。
方案或运行时设置切换时同步更新。普通按键只按当前输入范围读缓存。
返回的数据在复制后通过对应的 free 接口释放。
点选时 JNI 核对会话快照、当前原码和光标，按字节替换目标区间，用 `set_input_with_caret` 一次提交最终原码与新光标。配有旧版 SDK 的前端仍可通过 `get_code_choice_details` 和 `select_code_choice` 执行旧版协议。
EVO Debug 和 Release 源码构建均要求头文件提供 `RIME_EVO_CODE_CHOICE_DETAILS` 和 `RIME_EVO_INTERRUPTIBLE_PREWARM`。

OrderedSpellingTabSdkTest 使用 build/dictionaries 下的 algebra，
覆盖严格子集收窄、非数字异长编码、相等集合不产生选项。
不再以空 tabs 为由跳过失败用例。CI 编译 instrumentation APK，
真机或模拟器运行需另行执行 `:direct-rime:connectedDebugAndroidTest`（现有内部 Gradle 模块名）。

Android LuaJIT 交叉编译只构建 `libluajit.a` 及 VM 对象，不构建独立 `luajit` 命令行程序；避免宿主机 strip 处理目标架构 ELF。CMake 脚本显式启用现代条件判断策略。

## 选择动作与界面边界

JNI action 4 的 `Snapshot.handled` 表示本次点选确实写入。过期原码、光标移动、索引越界或内核拒绝写入时返回失败。Kotlin 的受保护选择入口仅在 ready && handled 时返回成功。负数标签 ID 不进入 JNI。

## 左侧拼音选择器

布局编辑器的「辅助选择栏」可选「左侧拼音选择器」，按当前布局的宽度百分比占用左侧空间。普通与分体排列共用该组件设置。内置九键和 14 键默认启用侧栏，底行保留全宽，符号键位于侧栏下方。只要当前有可选编码，即使候选词都能在横栏显示，仍可打开候选下拉进行筛选。

无输入时显示可滚动的符号列表，前四项默认为 `，`、`。`、`？`、`！`。符号列表可按布局编辑。编码或符号超出侧栏可见范围时，侧栏内沿显示 2 dp 的滚动提示，静止时仅保留淡痕，拖动和惯性滚动时加深并随列表移动。组字时以引擎快照为准，显示返回的标签和顺序。没有返回选项时该列留空。点选共用下拉的 `postCandidateTabAction`，按原快照的会话、选项版本和编号校验。

以九键 `2264626433` 为例，选择 `cang` 后原码为 `cang'626433`。前端从字节 5 查询下一音节，显示 `6264` 的可选拼写。当前文字候选为「苍茫的」时，`mang` 优先显示。左侧选择器和候选下拉共用同一份快照。

每个音节一次点选。点选后按替换文本的实际长度更新区间和光标，接着查询后续编码。方案可配置 `speller/code_choice_format`。如果同名选项的读音能由一个实际编码完整覆盖，内核会将它们合并。

「输入与候选 → 编码筛选器 → 筛选项显示」可选「可读标签」（默认）或「输入编码」。可读标签使用内核返回的 `display_code`，例如词库码 `nǐ`。引擎未提供标签时显示输入编码，例如 `vf`。左侧、候选下拉和其他布局的辅助栏共用该设置，两种显示方式提交相同的 `replacement`。

布局 JSON 在 `__meta__.aux_bar` 中保存 `position: "left"`、`size_percent` 以及 `code_choices: { "symbols": [...], "full_width_bottom_row": true }`。启用 `full_width_bottom_row` 时，选择器只占用底行上方的空间。外框使用按键主题的圆角、描边或阴影。颜色默认跟随符号功能键，可在主题的 `keyRoleColors` 中用 `role.code_choices.altKeyBackgroundColor`、`role.code_choices.altKeyTextColor` 和 `role.code_choices.keyShadowColor` 单独覆盖。
