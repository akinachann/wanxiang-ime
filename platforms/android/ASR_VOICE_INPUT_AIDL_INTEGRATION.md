# 万象拼音 ASR 语音输入 AIDL 接入说明

本文说明万象拼音的语音输入桥接协议（IME 录音、插件识别）。Fork Release 宿主应用 ID 为 `wanxiang.pinyin.ime.aidl`，Debug 为 `wanxiang.pinyin.ime.debug`。Release 与 Debug 使用各自的 Provider Action；AIDL 接口包名保持不变。

日常语音输入支持[长按空格使用离线模型或 JS 语音服务](docs/offline-voice.md)；工具栏语音按钮和“首选语音输入”继续使用本文的 AIDL 兼容协议。

## 1. 协议文件（必须保持包名）

位于 `lib/common`：

- `org.fcitx.fcitx5.android.common.ipc.IVoiceInputProvider`
- `org.fcitx.fcitx5.android.common.ipc.IVoiceInputCallback`
- `org.fcitx.fcitx5.android.common.ipc.VoiceInputIpc`

> `package` 与接口名决定 Binder descriptor。  
> 若只改插件端包名，主程序将无法调用。

## 2. 主程序如何发现 Provider

主程序会按以下 Action 查询可绑定 Service（见 `VoiceInputProviderManager`）：

- `wanxiang.pinyin.ime.aidl.plugin.VOICE_INPUT`
- `wanxiang.pinyin.ime.aidl.debug.plugin.VOICE_INPUT`
- `wanxiang.pinyin.ime.debug.plugin.VOICE_INPUT`
- `wanxiang.pinyin.ime.plugin.VOICE_INPUT`（Debug 兼容 Action）

其中后缀来自 `VoiceInputIpc.SERVICE_ACTION_SUFFIX`。

## 3. 插件端 Manifest 最小配置

```xml
<service
    android:name=".YourVoiceInputService"
    android:exported="true">
    <intent-filter>
        <action android:name="wanxiang.pinyin.ime.aidl.plugin.VOICE_INPUT" />
        <action android:name="wanxiang.pinyin.ime.aidl.debug.plugin.VOICE_INPUT" />
        <action android:name="wanxiang.pinyin.ime.debug.plugin.VOICE_INPUT" />
        <action android:name="wanxiang.pinyin.ime.plugin.VOICE_INPUT" />
    </intent-filter>
</service>
```

如果你本身就是 fcitx 插件，仍建议保留现有 plugin metadata（`@xml/plugin`）；  
但 AIDL 语音桥接本身的关键是上面的可绑定 Service Action。

## 4. `IVoiceInputProvider` 接口语义

1. `isAvailable()`：当前能否服务（模型、资源、许可证等）。
2. `getPreferredConfig()`：返回推荐参数（采样率/位深/声道/silenceMs）。
3. `configure(Bundle)`：接收会话参数，未知键应忽略。
4. `startSession(cb)`：开始会话，准备好后回调 `cb.onReady()`。
5. `feedAudio(pcm, offset, len, ptsMs)`：接收 PCM 16-bit little-endian。
6. `endStream()`：输入结束，输出最后结果并结束。
7. `cancelSession()` / `stopSession()`：中断或停止并清理资源。

## 5. `IVoiceInputCallback` 回调约定

常见顺序：

1. `onReady()`
2. `onPartialResult(text)`（可多次）
3. `onSegmentFinal(text)`（可多次）
4. `onSessionEnded()`

异常：

1. `onError(code, message)`
2. `onSessionEnded()`

`onVolumeLevel(rms)` 为可选 UI 级别提示（0..32767）。
`message` 应为便于用户理解的英文文本。

## 6. 参数键（`VoiceInputIpc.ConfigKeys`）

- `sampleRate`（Int）
- `bitsPerSample`（Int，当前主程序按 16bit 处理）
- `channels`（Int，当前主程序按单声道处理）
- `silenceMs`（Long）
- `language`（String，可选提示）

## 7. 关键行为边界

1. **录音在 IME 侧进行**：插件仅消费 `feedAudio` 数据，不必自行申请麦克风前台录音链路。
2. **Provider 调用需容错**：主程序已做超时/异常处理，但插件仍应避免阻塞 Binder 线程。
3. **会话结束要明确**：无论成功/失败，都应保证最终进入 `onSessionEnded()`。

## 8. 可选：浮窗回退通道

当 AIDL `bindService` 失败时，主程序会尝试：

- Action：`<hostAppId>.plugin.VOICE_INPUT_FLOATING`
- 组件名推导：`<ProviderService同包>.FloatingService`

这一路径是可选兼容能力，不是 AIDL 最小接入必需项。

### 浮窗结果的会话归属（2026-10-26）

AIDL 接口保持原样。只有实现以下协议的 `FloatingService` 才会启用可选回退：

```xml
<meta-data android:name="org.fcitx.fcitx5.android.voice.FLOATING_SESSION_TOKEN"
    android:value="true" />
```

该 metadata 放在 `FloatingService` 的声明内。启动 Intent 带 `voiceSessionToken` 和
`voiceHostPackage`；每个新语音请求都会生成新的随机令牌。插件在 partial/final 广播中
原样回传 `voiceSessionToken`，并调用 `setPackage(voiceHostPackage)` 将结果仅发送给宿主。
令牌不是用户密码，不要写入日志或向其他应用广播。

宿主在主线程同步核对令牌、语音请求和输入框生命周期，停止/切换输入框会拒绝旧结果；
同一输入框的 restartInput 保留有效会话。最终结果只接受一次。

无上述声明或无令牌的旧浮窗通道不再用于直接上屏；AIDL 连接失败时报告连接失败，
用户可以重新开启或更新语音插件。正常的 AIDL 语音插件不需要添加该 metadata。

## 9. 内置兼容“说点啥”

万象还内置“说点啥”Provider，将 IME 已采集的 PCM 音频转发到对应版本的公开 Binder 服务；录音、编辑器会话绑定、partial composing text 和最终提交仍由万象现有语音管理器处理。两个版本使用独立且稳定的 ID，同时安装时会分别出现在语音输入选项中：

- Pro：`builtin:asrkb-speech` → `com.brycewg.asrkb.pro/com.brycewg.asrkb.api.ExternalSpeechService`，显示为“说点啥 Pro”。
- 普通版：`builtin:asrkb-speech-free` → `com.brycewg.asrkb/com.brycewg.asrkb.api.ExternalSpeechService`，显示为“说点啥”。

适配器按公开协议 descriptor `com.brycewg.asrkb.aidl.IExternalSpeechService` 和 `ISpeechCallback` 调用 PCM 事务；PCM 格式固定为 16 kHz、16-bit little-endian、单声道。客户端传空 `SpeechConfig`，因此识别供应商及服务端选项沿用“说点啥”应用自身配置。使用前需在对应版本开启外部 AIDL 联动并安装提供上述服务组件的版本；刷新 Provider 列表时，已卸载或不可用的版本会移除对应注册项。

两个内置 Provider 由 `AsrkbVoiceInputProvider` 的私有注册表分别持有，再通过 `AidlVoiceInputBackend` 接入上游 `VoiceInputBackend` 会话管理；它们不经过通用插件组件名绑定。首选列表同时合并这两个内置项和通用 AIDL 插件服务，上游离线模型仍由独立后端处理。

若原有“首选语音输入”指向“说点啥”自身的键盘服务，万象按原包名迁移到对应版本的内置 PCM AIDL Provider，避免继续启动外部键盘流程。旧版本普通版和 Pro 曾共用 `builtin:asrkb-speech`；为保留既有选择，该 ID 仍归属 Pro，只有 Pro 不可用且普通版可用时才迁移到普通版 ID。

云端识别收尾可能超过普通插件的 3 秒等待时间，因此两个内置 ID 都使用 60 秒结束 watchdog；超时仍会销毁本次 Provider 会话，旧会话回调不能写入新编辑器。已接收的 PCM 帧与 `finishPcm` 在同一串行 Binder 队列中按入队顺序执行，结束请求之后不再接受新帧。万象侧不复制“说点啥”实现代码；协议字段与事务顺序以其公开 AIDL 为准：<https://github.com/BryceWG/BiBi-Keyboard/tree/main/app/src/main/aidl/com/brycewg/asrkb/aidl>。

## 10. Fork 上游 Release 同步与发行

Fork 的 `.github/workflows/upstream-release-sync.yml` 每 15 分钟检查上游最新正式 Release，也可从 Actions 手动运行；GitHub 定时任务可能延迟。发现新版本时，工作流将上游 Release 内容以单父提交同步到 `wanxiang`，保留 Fork 的 AIDL 和包名改动；若同步冲突或分支并发更新则停止，不会强推。随后创建同版本 Fork tag 与草稿 Release，并调用 `.github/workflows/release.yml` 构建和验证 Android 正式 APK；校验通过后只发布 Android APK、校验和及发行清单，不构建或发布 Windows 安装包。已有草稿不会被定时任务重复构建，可在 `release.yml` 手动填入 `retry_tag` 重试。

自动发行需要在 Fork 仓库 Actions secrets 配置 `RELEASE_KEYSTORE_BASE64`、`RELEASE_STORE_PASSWORD`、`RELEASE_KEY_ALIAS` 和 `RELEASE_KEY_PASSWORD`。工作流仅在同步、发布任务中申请 `contents: write`；无需开放 Actions 创建 PR 的权限，也无需启用全仓库的 PR 创建权限。

若当前设备上的 Debug 包由另一把测试密钥签名，可手动运行 Debug 工作流并将 `debug_application_id_suffix` 设为 `parallel`，生成包名为 `wanxiang.pinyin.ime.debug.parallel` 的并行安装包，不会替换原包或其数据。并行包使用独立偏好设置，因此可验证 AIDL 会话，但不能验证旧安装偏好迁移。
