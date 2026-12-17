# 键盘布局与键盘组重构：设计与实施台账

状态：A1、A2/B1 的独立库、使用和单键盘生产入口已实现，待构建/真机验收；存量迁移收尾及 C 阶段仍待实施。基线：`9bb45574f4f6a85e89d417d1cd8f1124df3c4685`（dev）。此文档作为后续实施清单；每阶段更新完成状态、提交及测试结果，不以行数或文件名变更代替功能验收。

## 当前设计：方案单向选用键盘组

- 输入方案绑定稳定的键盘组 ID。组可分别更换中文主键盘、英文、数字和符号成员。中文主键盘被更换后，组 ID 和输入方案的绑定保持有效。普通和分体是主布局的两种排列。
- 英文、数字和符号布局在键盘库独立编辑和保存，可由多组引用。输入方案只显示可应用的主键盘组。默认成员为内置英文 26 键、内置数字布局和内置符号面板。成员被删除或用途改变后，引用回到该用途的内置默认。数字输入框和 `123` 入口都使用当前组的数字成员。
- 内置数字布局和回退数字键盘使用同一套四行布局。两侧各占 17%，中间三列各占 22%。左侧滚动栏依次显示 %、+、-、/、*、=，随后是 ×、÷ 和更多运算符。右侧依次为退格、@、句点和回车。底排为符号、返回、0、空格和回车，返回与空格使用图标。可在「新建键盘」中复制这套预设。
- 数字盘左侧单个运算符与右侧 @、小数点都作为按键发送，由当前输入方案处理。符号按键保留原字形，计算器的乘除使用 `*` 和 `/`。
- 内置输入键盘的「符号」入口在左下角。符号盘返回打开它的键盘，数字盘自身的返回箭头回到当前方案的主键盘。在同一编辑框的输入重启期间，保留符号盘及其来源。
- 数字和电话输入框中的普通小键盘数字点按宏通过虚拟键提交字符。带修饰键的操作、快捷键和显式按下／松开保留键盘事件。
- 键盘编辑器顶栏显示当前布局名称和排列方式。「取消」直接丢弃本次草稿，「保存」保存布局，键盘测试入口位于顶栏。
- 「展开键盘信息」打开名称和用途、布局高度、辅助选择栏、默认字母大写和分体排列设置。「普通预览」与「输入中预览」并排切换。编辑分体时同时显示普通排列供对照。大写选项控制未自定义显示文本的单字母与共键键帽。
- 键盘信息里的「恢复默认布局」将内置预设载入草稿。独立键盘可以按用途选择内置预设，没有内置预设的键盘可恢复上次保存的布局。恢复后可预览、撤销或取消，点「保存」后生效。
- 主字符输入的是默认点按发送值。旧布局的大写主字符按原本发送的小写值编辑；有意输入大写字符时通过 `literalMain` 保留发送大小写。清空显示文本后，字母键帽按布局设置显示。编辑器保存和主题刷新时继续预览当前编辑稿。
- 内置 26、14、17、18 键使用发送小写字符的字母键。内置中文布局默认开启自动键帽大写，英文布局与从零新建的布局默认关闭。复制布局时沿用原布局的设置。
- 真正切换 Rime 中文与 ASCII 英文模式时重置软键盘的单次 Shift 与大写锁定（包括宏键触发的虚拟大写锁定），新模式按自身默认键帽呈现。同一语言的方案、横竖屏、数字/符号临时页面切换不重置；已锁定的大写持续到用户主动解除或语言切换。物理 Caps Lock 不受此规则影响。
- 各键型在「动作」区统一配置点按、上滑、下滑和长按宏，输入中覆盖也可配置同样的动作。未设置的手势沿用该键原有动作；空格和退格的横向滑动保留光标和选区操作。
- 键盘库依次显示「键盘组」和「独立键盘」。展开任一组可对每个成员使用「更换」，旁边的编辑图标打开当前键盘。更换列表包含同用途的键盘，也可复制或新建并在保存时绑定。独立键盘点按进入编辑，长按提供复制和删除。
- 「新建键盘组」和「新建键盘」在页面底部并排显示。应用配置目录中有旧布局文件时，同排显示「导入旧布局」。「新建键盘组」可选库里的独立中文键盘作为主键盘，也可从零搭建或复制已有组。单独新建的中文键盘加入组后才出现在输入方案的键盘组选项中。
- Rime 启动和部署期间，文本框临时显示内置英文 26 键。字母、符号、退格和回车由 Android 编辑器直接处理。数字框与密码框沿用各自的布局规则。当前编辑器的 Rime 会话可用后恢复方案布局。部署失败时保留直输及错误提示。
- 左侧菜单点选方案时先收起选项弹层。Rime 确认方案后，键盘按更新后的布局淡入一次。
- 同一键盘窗口重复显示时复用原视图。回到键盘用淡入，布局高度变化只按目标尺寸调整。预热避开窗口出现的前几帧和方案切换淡入。
- 内置预设与 26 键共用横竖屏的全局高度。单独保存的布局高度优先。
- 布局编辑预览与实际键盘使用同一套「按键主字体」和布局字号规则。主键帽默认基准字号为 22 sp，可在「键盘字体」中调整。
- 内置 9、14、17、18 键的主键面按当前字号缩放，单个大写字母使用 80%，两至四字母的共键标签和九键「分词」「重输」使用 74%。
- 添加「共键按键」时分别设置「点按发送」和「共键字母」。例如点按发送 `2`，共键字母依次填 A、B、C，键面就按此顺序使用主题图标。主题图标不全时使用自定义键帽文字，留空则按成员顺序和布局的大写设置显示，例如 `a b c` 或 `A B C`。上滑、下滑、长按和输入中覆盖沿用按键动作设置。已有字母键也能填写共键字母。
- 中文九键左上键显示「分词」，下滑角标显示 `1`。点按始终发送普通 `1`。九键方案在拼音段插入分隔符，空闲时按方案的符号表给出候选。下滑直接插入数字 `1`。
- 布局通过 `sharedLetters` 保存共键顺序，例如 `["w", "e"]` 对应主题的 `keys.letter.w` 和 `keys.letter.e`。内置九键的 `2` 至 `9` 与 14、17、18 键都已填写成员。九键长按时先显示各键对应的字母，再显示数字预设中的上标和分数。升级时仅给与旧预设吻合的已保存按键补上共键字母。
- 双字母共键左滑输入第一个字母，右滑输入第二个字母，点按沿用「点按发送」。长按默认列出 2 至 4 个成员。弹出字符编辑器按共键顺序填写键名（如 `q w`）即可为这一组补充候选，未设置时沿用原键的弹出配置。已配置的长按动作仍可用。
- 长按触发时，按下预览收起，候选或操作菜单整块淡入。淡入期间就可以滑动选择，关闭动画时直接显示完整面板。
- 内置 14、17、18 键的底排沿用 26 键的标点和空格动作。符号和 `123` 各占 12%，逗号、句号和斜杠各占 10%，空格填满余量。逗号上滑输入顿号，句号上滑输入问号，空格划动切换中英。右侧的独立斜杠键上滑输入反引号。已保存的旧预设仅在底行与旧版内置预设一致时更新这一行。
- 内置 17 键顶部提供 `1–0` 数字行。内置 18 键的全选、复制、粘贴、剪切和行首下滑动作使用单字副标，`M` 下滑移动到行首。已保存的未编辑预设会随新版升级。
- 布局可以在辅助选择栏选用左侧拼音选择器，预览并保存宽度和无输入时的符号。输入时，左栏和下拉使用同一份 EVO 编码选择。
- 输入方案在运行时设置中选择键盘组。前端把方案 ID 和主布局 ID 存入 `schema_keyboard_bindings`，可恢复内置默认。选择优先级依次为该方案手动选择的有效主布局、万象内置方案映射、中文 26 键。真实 ASCII 模式使用组内英文成员。直录密码仍使用独立的安全回退。
- 库文件版本 2 保持可读。`companions.mainId` 可指向替换后的中文主键盘，缺省或引用失效时使用组原有的中文布局。旧版全局数字设置停用，之前单独绑定英文布局的方案使用默认键盘组。旧版布局与 ID 保留，原始 legacy profile 仍可显式导入。
- 工具栏和自定义布局的地球键与内置空格键下滑共用 Shift 短按，在当前 Rime 方案的中文与英文模式之间切换。长按工具栏地球可打开 Android 输入法选择器。左侧菜单的「方案」用于选择任意方案。点选按方案 ID 提交给串行队列，引擎检查会话后返回键盘。内置布局提供独立的 `123` 和「符号」键，地球键由用户在布局编辑器中添加。
- 文字键盘按空闲帧预热内置及用户绑定的布局。键盘一旦就绪即可开始预热，Rime 方案准备在引擎端独立运行。已发布的 Rime 方案更新才驱动键盘布局，并触发轻量淡入。缓存未命中时由正常渲染路径补建。
- 仍需验证：真机不同方案、ASCII、数字/密码、删除或缺失的布局、无运行时变量的方案、输入方案页面按需读取、旧布局导入以及构建/单测。配色与字体属性契约暂不展开。

下方保留此前的设计和实施记录供追溯。现行选用规则以上文为准。

## 1. 已确定的方向

- 独立键盘布局是主要资源。每张键盘有稳定 layout ID、可修改显示名称、独立按键定义；名称、键数、文件名与 Rime schema_id 均不是布局 ID。九键、十四键、十七键、十八键、中文二十六键、英文二十六键、数字键盘平级，不再是全键盘的子模式。
- 键盘组（UI 用词暂定为“键盘组”）是独立布局 ID 的集合，不拥有或复制按键内容。一个布局可以不属于任何组，也可被不同组引用；完整预设组至少覆盖中文多种键数、英文、数字，允许用户建立不完整的自定义组。普通/分体排列是同一布局的内部变体，而非不同键盘或输入方案。
- 新建通用布局不自动关联任何方案。万象内置预设可显式提供当前自带方案的关联，且用户可修改、解除关联；不硬编码根据键数或布局名称推测方案。第三方方案同样可被选择。
- 布局支持可选关联输入方案、主题配色、字体（及未来其他独立视觉资源）；组可提供共同视觉默认值，单个布局可覆盖或不应用。关联属于可修改的使用设置，并非布局按键数据的必要依赖。无关联不意味着不可用。
- 生产与使用入口独立：编辑器负责新建、编辑、保存和另存为；键盘库负责管理、选择、复制、分组、使用，也可以从指定成熟布局跳转编辑器。进入编辑器、预览和保存未使用布局不得暗中切换真实键盘、主题、字体或输入方案。
- 移除 Fcitx 多输入法时代的布局选择语义（输入法名 -> 子模式名 -> 显示标签回退）；真正使用 schema ID。不要为了改名全仓删除仍有业务用途的前端兼容结构。
- 主题根据语义属性适配不同键数，允许精确单键覆盖，但不存在对应按键时必须正常降级；候选栏、按键属性、配色字段与字体作用范围的完整契约留到下一阶段单独设计。

## 2. 对象关系（概念模型，非已实现 JSON）

| 对象 | 必需 | 可选/职责 |
| --- | --- | --- |
| Layout | id, name, rows / variants | 用途标记（中文、英文、数字、功能等），支持的 schema IDs，视觉资源引用 |
| LayoutGroup | id, name, member layout IDs | 各用途默认布局，方案到成员的显式选择，公共配色/字体等 |
| Selection | activeGroupId（可无）, activeLayoutId | 自动跟随或手动选择状态；与临时层状态分开 |
| Rime schema | schema_id | 真实输入方案；不拥有布局 |
| Theme / Font | 独立资源 ID | 可被布局或组引用；缺失时使用当前全局/默认视觉资源 |

稳定 ID 在改名后不变；创建副本或另存为生成新 ID。复制单张键盘不是复制整个组。组成员引用与活动选择应在删除、导入时校验，避免悬空引用；禁止隐式覆盖同 ID 的现有资源。序列化位置、ID 生成方式、组和布局文件粒度在实施第一阶段定稿，不将此概念表当成正式配置格式。

“支持的方案 ID”与“切换时要应用的方案 ID”不是同一件事：一个布局可支持多个方案；若当前方案在支持列表中则不需要切换，若有显式目标则可按用户启用的关联操作切换，若多个候选且未设置目标则让用户选择，不随意取第一项。未绑定布局允许直接手动使用而不改变 Rime。组内同一方案可有多张候选键盘，由明确的组内偏好/映射决定实际选择，不以遍历顺序决定。

## 3. 使用和切换的流程

- 键盘库：显示独立布局、已使用布局、所属组及可选关联；组管理负责成员和默认选择；提供“使用”“编辑”“复制”“新建”“删除”等明确动作。可以直接使用不在组内的布局。
- 编辑器：入口接受明确 layout ID 或新建草稿；只编辑一张键盘的普通/分体排列、结构与行为，以及关联配置。保存保持 ID，另存为保留当前未保存编辑结果并生成新 ID。保存与应用是两个动作。
- 自动：真实 Rime 方案变更时，只在活动组内（或明确配置的范围）查询方案 ID 到布局的映射；无匹配时使用用户选定的组内中文默认/安全布局，不隐式切换到其他组。无组手动选择的布局也可以直接用。
- 手动：用户选择布局时可独立使用，也可明确启用关联应用方案、配色和字体。若目标方案不存在、未启用、部署失败，则保留可用布局/当前方案并说明原因；不自动部署、启用方案或切换工作目录。关联方案切换成功后再协调布局生效；失败不显示成已经切换成功。
- 避免反馈循环：手动布局选择触发方案切换后，收到引擎方案变化确认时只解析一次最终目标，不能又被自动匹配覆盖。普通配色选择不得倒过来切换键盘。
- 中文/英文模式、数字/密码输入框、临时数字层、符号窗口、一次性层、分体与横竖屏是使用场景或排列状态，不是方案 ID。ASCII 英文不需要切换另一 Rime schema；数字/密码按编辑框类型临时选择安全键盘，离开后恢复用户选择。保持既有安全优先级和临时层历史，不复用 forcedLayoutKey 作为持久主布局选择。
- 运行时以已加载资源索引、方案切换事件、显式配置变更驱动。无每键扫描、轮询目录或定时检查；保存非使用布局不触发真实键盘重建。预览不得污染真实键盘状态或全局资源选择。

## 4. 基线源码调查

源码根目录简称 A = app/src/main/java/org/fcitx/fcitx5/android/。

- `input/config/UserConfigFiles.kt`、`ConfigProvider.kt`：当前全局偏好 textKeyboardLayoutProfile 选择一份 TextKeyboardLayout[.name].json；单文件里嵌套多个基础布局/子布局。已有目录事件与布局缓存。
- `input/keyboard/TextKeyboard.kt`（约 2248 行）：getLayout、selectedLayoutArray、layoutSignature、高度、辅助栏、数字、层切换等存在多个解析入口。方案 ID 从 subMode.icon 的 fcitx-rime: 前缀提取，匹配 ID、标签、名称；需要统一真实布局解析结果，而不只是替换 getLayout。
- `input/keyboard/LayoutVariantResolver.kt`：旧布局层内查子布局和分体的回退；保留排列选择能力，去除输入法/方案嵌套语义。现有“基础分体覆盖方案普通”的回退不适用于平级键盘。
- `input/keyboard/KeyboardWindow.kt`：onImeUpdate、switchLayout、临时层 TO/OSL/BACK、数字覆盖和高度/辅助栏刷新。必须分离持久布局选择与临时状态。
- `core/DirectRimeInputMethodEntryCache.kt`：当前把 schema ID 编码进 icon，ASCII 子模式丢失该 ID 的展示信息；后续提供明确字段或直接方案上下文，不能依赖字符串图标。
- `core/DirectRimeBackend.kt`：schemaEntries、current-schema、schema-selector、act(3) 已具备方案读取和选择的底层路径；schema-selector 写入是启用列表+部署，绝不能用于日常键盘关联切换。
- `ui/main/settings/behavior/TextKeyboardLayoutEditorActivity.kt`（约 4520 行）：两个选择器、布局名/子模式映射、文件管理、预览、编辑、草稿和保存混合；现有 createLayoutProfileFromInput 会复制文件并调用 switchToLayoutProfile，可能直接应用新文件，和“仅保存”目标不同。
- `ui/main/settings/behavior/data/LayoutDataManager.kt`（约 1422 行）、`utils/LayoutJsonUtils.kt`：现有按键校验、序列化、行列编辑、元数据、辅助栏和排列功能可复用，去除 base:subMode 的持久语义；不把所有键解析重写一遍。
- `data/theme/ThemeKits.kt`、`ui/main/settings/theme/ThemeListFragment.kt`：普兰、水彩内置 kit 都指向 default profile，选择配色会询问是否换布局；改为布局/组主动应用可选配色，不反向选布局。
- APK `app/src/main/assets/bundled/default_keyboard_layout.json` 当前 default 下包含 default、wanxiang_t9、wanxiang_zrm_18keys、__layer__:数字，另有 text_editor。方案分支当前 ID 为 wanxiang、wanxiang_9key、wanxiang_14key、wanxiang_17key、wanxiang_18key。旧 ID 不匹配，十四/十七键没有对应独立内置项；迁移时核对真实按键定义，不凭名称生成虚假预设。
- `input/keyboard/LayoutKeyColorResolver.kt` 已支持 theme:role.<语义>.<通用颜色字段> 回退；`ui/main/settings/behavior/adapter/LayoutKeyColors.kt` 仍有独立按 type 分类的编辑器默认色逻辑。现有能力是下一阶段统一语义属性的起点。

## 5. 实施文件与行程清单

### A. 资源身份、键盘组与运行时解析（第一批）

- [ ] 新建独立布局/组数据模型、仓储、选用状态、解析器（建议放 input/config 或独立 data/layout；名称以实际代码为准）。
- [ ] A/input/config/UserConfigFiles.kt、ConfigProvider.kt：布局库/组索引、资源读取、缓存失效与现有目录观察机制；避免为每个资源建重复监听。
- [ ] A/data/prefs/AppPrefs.kt、AppPrefsMigration.kt：活动组、布局、自动/手动选择；迁移旧选择。保留原文件备份，迁移一次，重复运行幂等，不建立永久两套运行时解析链。
- [ ] A/input/config/BuiltinKeyboardLayout.kt、app/src/main/assets/bundled/default_keyboard_layout.json、根 TextKeyboardLayout.json（核对是否仍被引用）：独立预设，正确 schema ID，组清单；缺少 14/17 等真实定义需补齐或明确标记不可用。
- [ ] A/core/DirectRimeInputMethodEntryCache.kt、FcitxAPI.kt、DirectRimeBackend.kt：显式方案 ID，枚举可用方案，使用现有 schema 切换链路；无需为布局重构修改 librime C ABI 或方案 YAML。
- [ ] A/input/keyboard/TextKeyboard.kt、TextKeyboardLayoutState.kt、LayoutVariantResolver.kt：同一解析结果驱动行、签名、辅助栏、尺寸、按键标签；普通/分体只在本布局内回退，预览状态隔离。
- [ ] A/input/keyboard/KeyboardWindow.kt、NumericLayoutResolver.kt、NumericLayoutOverrideController.kt、KeyAction.kt、CommonKeyActionListener.kt：主键盘选用与临时功能层分离；层目标改用稳定布局/层 ID，保留必要手势与返回行为。
- [ ] A/input/config/DirectBootLayoutStore.kt、DirectBootLayoutSync.kt：锁屏前只依赖安全快照/内置键盘；新组选择不能使密码或数字键盘不可用。
- [ ] A/data/theme/ThemeKits.kt、ui/main/settings/theme/ThemeListFragment.kt、ThemeThumbnailUi.kt：删除反向选布局的旧 kit 逻辑及文案；独立配色选择不改变布局。布局/组应用关联资源入口待实现。

### B. 键盘库和独立生产编辑器（第二批）

- [ ] A/ui/main/settings/behavior/KeyboardGroupFragment.kt、KeyboardSettingsFragment.kt：键盘使用/键盘库、独立编辑入口，删除原有重复和含混的文件切换入口。
- [ ] A/ui/main/settings/behavior/TextKeyboardLayoutProfileManagerActivity.kt：转为键盘库与组管理，明确使用、成员、关联和编辑动作。
- [ ] A/ui/main/settings/behavior/TextKeyboardLayoutEditorActivity.kt：以单 layout ID 进入，移除双下拉的旧多输入法/子模式管理；保留按键编辑、结构、普通/分体、合成状态预览；保存与另存为独立于使用。
- [ ] A/ui/main/settings/behavior/manager/SubModeManager.kt：去掉方案名驱动布局文件结构和编辑时 activateIme；保留必要的方案列表读取或迁入关联选择器。
- [ ] A/ui/main/settings/behavior/data/LayoutDataManager.kt、utils/LayoutJsonUtils.kt：按键/元数据读写、验证、草稿与单布局保存；一次性导入旧文件的解析器与运行时分离。
- [ ] A/ui/main/settings/behavior/data/LayoutDraftStore.kt、LayoutDraftJsonCache.kt、LayoutEditHistory.kt、LayoutEditorResultStore.kt：草稿与撤销、恢复按独立 ID 定位；另存为保存当前内存草稿。
- [ ] A/ui/main/settings/behavior/dialog/KeyboardEditorUiBuilder.kt、LayoutFileProfileInputActivity.kt、LayoutNameInputActivity.kt、TextKeyboardLayoutProfilePickerActivity.kt：去除 Profile/子模式概念，整理新建/命名/组选择/关联操作。
- [ ] A/ui/main/settings/behavior/preview/KeyboardPreviewManager.kt、ui/main/settings/preview/PreviewInputMethodEntry.kt、behavior/editor/KeyboardEditorWorkspace.kt、KeyboardKeyInspector.kt、LayoutKeyOperations.kt：保留编辑和真实渲染预览；不切换真实引擎或布局。
- [ ] A/ui/main/settings/behavior/share/LayoutQrTransferCodec.kt、LayoutQrBitmapUtil.kt；复核备份恢复、导入导出、Web 编辑器及其桥接：区分单布局与组导出，校验引用，不隐式应用导入资源。
- [ ] AndroidManifest.xml、导航/搜索索引、res/values*/layout_editor_strings.xml 与相关字符串：核查所有旧入口、Activity、提示、无障碍描述及本地化；不保留同义重复页面。

### C. 下一阶段：视觉属性契约（现在只记录，不实施）

- [ ] 定义布局管什么：键 ID、键位/比例、标签、功能、按下/长按/滑动等行为、语义角色、可选特殊覆盖；形状/间距/字体尺寸等边界待专项定稿。
- [ ] 定义主题管什么：通用文字/背景/功能键/强调键/阴影、候选栏、弹出层等视觉属性；字体作为独立资源，角色细粒度及候选主题拆分另议。
- [ ] A/input/keyboard/KeyDef.kt、KeyDefPreset.kt、KeyView.kt、KeyDrawable.kt、LayoutKeyColorResolver.kt；A/ui/main/settings/behavior/adapter/LayoutKeyColors.kt、KeyboardLayoutAdapter.kt、LayoutKeyUi.kt；A/data/theme/Theme.kt、ThemeManager.kt、ThemePrefs.kt、IconThemeManager.kt；候选栏和主题预览/字体入口：盘点当前重叠字段，统一真实键盘与预览解析。
- [ ] 原则：可选单键精确匹配 > 语义角色适配 > 通用视觉默认（具体优先级及覆盖范围尚待确认）；缺失配色/字体/键 ID 不得导致无法渲染；26→14/18 自适应，不为每套主题建立所有键盘的逐键对应表。
- [ ] 候选栏、配色、字体的详细属性表与冲突优先级另开专项，不能在本阶段随意定死。

## 6. 验收与回归（按阶段补测试）

- [ ] 单布局保存、重命名、另存为、复制、跨组共享、删除引用、导入、旧文件幂等迁移。
- [ ] 预设组各键盘平级，普通新布局无关联，用户可解除预设关联；第三方方案关联正常。
- [ ] 方案 -> 布局自动切换、布局 -> 方案可选应用、手动不跟随、多个候选、目标缺失/未部署、无循环切换。
- [ ] 主题单独切换不改变键位，布局选择可应用关联视觉资源；缺失资源仍能正常使用。
- [ ] 数字输入、密码、ASCII、临时层 TO/OSL/BACK、普通/分体、横竖屏、辅助栏、高度、真实键盘和预览隔离、Direct Boot。
- [ ] 不在按键、普通编辑器重启、预览期间反复读取文件/重建布局；仅资源或有效布局变化时刷新。
- [ ] 已有相关测试：LayoutVariantResolverTest、NumericLayoutResolverTest、NumericLayoutOverrideControllerTest、DirectBootLayoutStoreTest、DirectBootLayoutSyncTest、LayoutProfilePresentationTest、LayoutSaveSnapshotTest、LayoutDraftStoreTest、KeyboardEditorWorkspaceTest、LayoutJsonUtilsTest、SplitLayoutSaveJsonTest、SubLayoutStorageLabelTest、LayoutEditorResultTest、KeyboardLayoutAdapterViewTest、TextKeyboardLabelsTest、DirectRimeInputMethodEntryCacheTest、BundledPresetsUpgradeTest。调整旧语义断言但保留功能覆盖，新增资源模型、切换解析与迁移回归。
- [ ] CI debug 构建、单元测试；真机实际切换预设全组及第三方方案、编辑保存不应用、删除/缺失资源恢复。未运行的测试不得标成通过。

## 7. 第一批 A1 实施记录

- [x] 新增独立 `KeyboardLayoutDefinition`、`KeyboardLayoutGroup`、`KeyboardLayoutLibrary`、`KeyboardLayoutSelection` 和纯解析器 `KeyboardLayoutCatalog`。新布局的支持/目标方案默认为空；组内 ID 引用校验，自动匹配仅认显式方案 ID，多义匹配不按遍历顺序选择。已补纯逻辑单测（尚未运行）。
- [x] 内置预设运行时通过 `BuiltinLayoutCatalog` 构造平级资源索引，使用当前 9/14/17/18/26 键方案 ID；独立英文、数字、文本编辑用途。14/17 键按当前方案转写码生成初版键位，17 的具体排布与副标仍需真机及产品确认，不宣称已完成键位打磨。
- [x] `InputMethodEntry.schemaId` 明确携带真实方案 ID；英文直输仍选英文布局，旧文件的标签解析不以隐藏中文方案覆盖英文。
- [x] 内置预设的正常主键盘行、尺寸、辅助栏、缓存签名使用同一布局 ID；已有数字/密码/功能层优先路径保留。主键盘手动选择与临时层状态分离，使用独立偏好，不修改方案。
- [x] 现有布局管理页增加内置组的“中文键盘/跟随输入方案”选择入口，供本批运行验证；仅对内置资源生效。旧文件编辑/管理入口没有提前废除。
- [x] 移除 ThemeKits 的运行时反向布局选择及星标；选择配色不改变布局。
- [x] 后端增加按明确 schema ID 选择的受控入口 `selectSchemaForLayout`，只对可用会话和已启用方案尝试切换，确认返回实际 schema ID；不会执行部署或更改启用列表。纯解析器也已定义反向目标决策。尚未接通“使用并应用关联”的 UI/无会话时的安全策略。
- [ ] A2：独立布局/组的正式磁盘库、稳定用户布局 ID 迁移、可编辑关联及活动组选择；将旧文件和旧编辑器的过渡入口收敛。现在旧用户自定义 Profile 按原路径保留，不能宣称已经完成存量迁移。内置 JSON 仍是旧编辑器可读的临时物理容器，平级化已经发生在新运行时索引层；后续移除该桥接，不能再新增长期双轨。
- [ ] A2：接通反向关联应用（有/无可用 Rime 会话、失败回退、避免反馈循环）、组内数字及密码场景、Direct Boot 独立快照。主题/字体引用字段已预留但不应用，等待视觉属性契约。
- [ ] 执行 Android 单元测试、CI 及真机回归。此批仅静态审查，未执行 Gradle 构建。完成状态只表示代码已落地，不表示验收通过。

## 8. 第二批 B1 / A2 实施记录

- [x] `KeyboardLibraryStore` 建立 `config/KeyboardLibrary.json`（version 1）。布局与组分别按稳定 ID 储存，组只引用成员。使用 AtomicFile 写入；先验证引用及行结构，损坏文件不当作空库覆盖。活动组和手动主键盘为独立偏好。
- [x] 原布局管理入口改成键盘库。组支持新建、编辑成员、明确各角色默认项、设置同方案多键盘时的优先选择及删除自定义组。独立键盘支持使用、编辑、复制及删除自定义键盘，清理悬空组引用。普通使用与应用目标方案分开。设置页、工具栏快捷入口及搜索标题同步调整。
- [x] 编辑器通过明确布局 ID 进入；单键盘模式隐藏旧双下拉及新增子布局入口，保留按键、行、合成预览、分体排列、尺寸和辅助栏。名称、用途、支持方案 ID 和目标方案 ID 在键盘信息中编辑（目前为直接 ID 输入，后续补方案选择列表）。新建/复制不自动绑定方案；保存保持 ID，另存为创建新 ID，不应用、不覆盖原键盘。编辑器复用既有行数据处理和草稿机制，独立库是持久化来源。
- [x] 运行时读取活动组、手动布局与方案 ID；采用内存投影接入既有行渲染和临时层机制。数值/英文/功能角色单独解析；安全回退优先，不因选择关联方案而部署。库编辑通知通过现有布局监听，未选用组之外的变更不触发刷新。活动组任一成员变化暂按组失效，尚未进一步细化到当前布局。
- [x] 使用并切换目标方案：有效会话复用原方案切换操作并核实结果；无活动编辑器时使用短生命周期管理会话，确认下次初始方案，未启用/固定顺序/失败时拒绝，不伪造活动编辑器或改启用方案列表。JNI 入口在前端，未修改内核 C ABI。
- [x] 提供显式旧布局导入：按旧 profile + 条目生成确定 ID，拆出平级键盘，保留各自普通/分体数据及元数据，不猜测方案关联、不覆盖原文件、不自动应用；重复导入同组幂等。旧文件保留，供用户核对及恢复。
- [x] 增加库序列化、组引用和方案匹配、管理界面选择/编辑入口、无活动会话方案切换的回归测试。未执行本批 Gradle / NDK 构建。
- [ ] 收尾：所有存量 profile 的一次性自动迁移（现在为显式导入），旧版内部层目标的完整 ID 重写，旧版二维码/导入导出、网页编辑器、备份恢复、Direct Boot 独立库快照及直接文件编辑感知；旧数据与内部预览适配路径暂保留，不能称为已经全部移除旧体系。
- [ ] 收尾：独立布局完整键面属性校验、活动组内更细的缓存失效、组/布局关联 UI 的实际方案列表与主题/字体选择。视觉属性契约仍留给 C 阶段，不在 B1 硬编码颜色字体的应用。
- [ ] 真机与 CI 验收；尤其测试自定义组、未绑定布局、第三方方案、手动切换、密码/数字及分体、保存和另存为，以及旧布局导入结果。

## 9. 实施边界

第一批先确定模型、统一选择和安全回退，第二批接通键盘库/生产编辑器，之后另做视觉属性契约。各批独立审计，避免一边改 UI 一边重写全部按键底层。本轮已提交前端运行代码；无正式版锁或内核变更。所有新字段、类名、文件划分为设计候选，实施前根据实际调用点复核。
