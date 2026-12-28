/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 * SPDX-FileCopyrightText: Copyright 2026 Fcitx5 for Android Contributors
 */
package org.fcitx.fcitx5.android.input.voice

import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.content.ServiceConnection
import android.os.Build
import android.os.Bundle
import android.os.IBinder
import android.os.RemoteException
import android.os.SystemClock
import android.util.Log
import androidx.core.content.ContextCompat
import androidx.lifecycle.lifecycleScope
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull
import org.fcitx.fcitx5.android.BuildConfig
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.common.ipc.IVoiceInputProvider
import org.fcitx.fcitx5.android.common.ipc.VoiceInputIpc
import org.fcitx.fcitx5.android.core.CapabilityFlag
import org.fcitx.fcitx5.android.core.CapabilityFlags
import org.fcitx.fcitx5.android.data.prefs.AppPrefs
import org.fcitx.fcitx5.android.input.FcitxInputMethodService
import org.fcitx.fcitx5.android.input.EditorSessionTracker
import org.fcitx.fcitx5.android.input.voice.js.JsVoiceInputProvider
import org.fcitx.fcitx5.android.input.voice.js.JsVoiceProviders
import org.fcitx.fcitx5.android.input.voice.js.JsVoiceSelection
import org.fcitx.fcitx5.android.ui.main.settings.voice.VoiceInputPermissionActivity
import org.fcitx.fcitx5.android.utils.appContext
import org.fcitx.fcitx5.android.utils.LogTag
import org.fcitx.fcitx5.android.utils.Logx
import timber.log.Timber
import java.util.concurrent.atomic.AtomicInteger

data class VoiceInputProviderInfo(
    val id: String,
    val label: CharSequence,
    val packageName: String,
    val serviceName: String,
    val action: String,
)

object VoiceInputProviderManager {
    const val ID_PREFIX = "plugin:"

    // 3-second post-speech silence ⇒ provider emits a final segment.
    private const val DEFAULT_SILENCE_MS = 3000L
    /** Hard deadline for `onServiceConnected` to fire after `bindService` returns
     *  true for an active voice session. If the plugin process hangs during startup
     *  (e.g. model init deadlocks), the IME must not stay stuck in "connecting". */
    private const val ACTIVE_BIND_TIMEOUT_MS = 8_000L
    private const val PROVIDER_READY_TIMEOUT_MS = 12_000L
    /** Total bind attempts for one voice session (initial + auto-retries). On a ready
     *  timeout the IME rebinds once, which makes the provider bump its session
     *  generation and reload — often recovering a one-off stuck cold start. */
    private const val MAX_BIND_ATTEMPTS = 2
    private const val WARM_CONNECTION_HOLD_MS = 5 * 60 * 1000L
    private const val KEEPALIVE_MIN_INTERVAL_MS = 10_000L
    private const val KEEPALIVE_BIND_TIMEOUT_MS = 2_000L
    // Keep the recording open briefly after release to capture the end of speech.
    private const val OFFLINE_HOLD_TAIL_MS = 260L

    // Upper bound for draining the in-flight PCM queue before sending endStream.
    // Why: avoid tail-end word loss if the provider hangs in feedAudio.
    private const val FEED_DRAIN_TIMEOUT_MS = 1_000L

    /**
     * How long to wait for the provider to acknowledge endStream before forcing teardown.
     *
     * After endStream the session only ends when the provider calls back onSessionEnded or
     * onError. A provider that dies or simply never answers left `finishing = true` forever,
     * which prevented later holds from starting a new session.
     */
    private const val FINISH_WATCHDOG_MS = 3_000L

    private const val LOCAL_FEED_DRAIN_TIMEOUT_MS = 3_000L

    /** 单次 Binder feedAudio 超过该耗时即视为 provider 偏慢（记入统计并限频告警）。 */
    private const val FEED_SLOW_WARN_MS = 200L

    /** 慢调用告警的限频间隔，避免"provider 慢"自己制造日志风暴。 */
    private const val SLOW_FEED_WARN_INTERVAL_MS = 1_000L

    private const val PROVIDER_TOO_SLOW_MESSAGE = "Provider too slow: voice PCM queue full"

    /**
     * 已经因过载中止过的 [sessionGeneration]，保证同一会话只中止一次
     * （队列满之后采集线程还可能投递一两个包）。
     */
    private val overflowAbortGeneration = AtomicInteger(-1)

    /** 慢调用告警限频时间戳；只在 feed 协程（单消费者）里读写。 */
    private var lastSlowFeedWarnElapsed = 0L

    private val actions = buildSet {
        val appId = BuildConfig.APPLICATION_ID
        add(appId)
        val releaseLikeId = appId.removeSuffix(".debug")
        add(releaseLikeId)
        add("$releaseLikeId.debug")
        // 说点啥等外部 AIDL 服务按「调用方包名」派生 action 声明白名单，且只认上游那个 id。
        // Fork 的 Release 带 `.aidl` 后缀，因此两种包名的 action 都要查询（<queries> 已声明）。
        val withoutAidlSuffix = releaseLikeId.removeSuffix(".aidl")
        add(withoutAidlSuffix)
        add("$withoutAidlSuffix.debug")
    }.map { it + VoiceInputIpc.SERVICE_ACTION_SUFFIX }

    private var activeConnection: ServiceConnection? = null
    @Volatile private var activeProvider: VoiceInputBackend? = null
    private val providerDeathLink = VoiceProviderDeathLink()
    private var activeCallback: VoiceInputEvents? = null
    private var activeEditorSession: EditorSessionTracker.Token? = null
    private val floatingResultGate = FloatingVoiceResultGate()

    internal fun deliverFloatingResult(token: String?, final: Boolean, deliver: () -> Unit): Boolean =
        floatingFallbackActive && floatingResultGate.deliver(token, final) {
            if (final) stopFloatingFallback(appContext, token)
            deliver()
        }
    private var activeCapture: VoiceInputAudioCapture? = null
    private var activeAudioFeedJob: Job? = null
    private var activeAudioFeedQueue: VoicePcmQueue? = null
    private var activeSessionConfig = SessionConfig()
    private var activeProviderId: String? = null
    /**
     * Volatile like the other session flags: [armFinishWatchdog] reads it from a coroutine and
     * the binder callbacks clear it, so it must not be cached per thread.
     */
    @Volatile
    private var finishing = false
    private var sessionActive = false
    @Volatile private var sessionReady = false
    private var floatingFallbackActive = false
    private var floatingFallbackComponent: ComponentName? = null
    private var warmConnectionReleaseGeneration = 0
    private var keepAliveConnection: ServiceConnection? = null
    private var keepAliveLastAttemptElapsed = -KEEPALIVE_MIN_INTERVAL_MS
    private var voiceHoldPress: Any? = null
    private var offlineHoldTailJob: Job? = null
    private var startedFromToolbar = false

    internal val toolbarVoiceStatusRes: Int?
        get() = when {
            !sessionActive || !startedFromToolbar -> null
            finishing -> R.string.voice_status_recognizing
            sessionReady -> R.string.voice_status_listening
            activeProvider === OfflineVoiceInputBackend -> R.string.voice_status_loading
            else -> R.string.voice_status_connecting
        }

    internal val canFinishToolbarVoice: Boolean
        get() = sessionActive && startedFromToolbar && !finishing

    @Volatile private var voiceSessionTerminalized = false

    /**
     * Monotonic id of the current session, bumped on every start.
     *
     * The finish watchdog captures it so a late fire cannot tear down a session the user
     * started in the meantime. Volatile for the same reason as [finishing].
     */
    @Volatile
    private var sessionGeneration = 0

    private fun isCurrentVoiceSession(generation: Int, callback: VoiceInputEvents?): Boolean =
        generation == sessionGeneration && callback != null && activeCallback === callback &&
            sessionActive && !voiceSessionTerminalized && activeEditorSession?.isCurrent() == true

    /** Watchdog for the endStream -> onSessionEnded handshake; see [FINISH_WATCHDOG_MS]. */
    private var finishWatchdogJob: Job? = null

    var floatingCommitListener: ((String) -> Unit)? = null
    // UI callbacks for voice status on the active input view.
    private var voiceStatusCallback: ((String) -> Unit)? = null    // show/hide/update bar text
    private var voiceLevelCallback: ((Int) -> Unit)? = null        // volume level
    private var voiceReadyCallback: (() -> Unit)? = null           // set "listening" status
    private var voiceFinishedCallback: (() -> Unit)? = null        // hide status on finish
    private var voiceErrorCallback: ((String) -> Unit)? = null     // show error toast
    // Layout preservation around a voice session (see KeyboardWindow.onVoiceInputStarted/Finished).
    var sessionStartedCallback: (() -> Unit)? = null
    var sessionEndedCallback: (() -> Unit)? = null

    /**
     * Identifies the owner of the UI callbacks above, so a stale owner cannot clear the
     * callbacks of a newer one.
     *
     * These fields live on a process-scoped object but the lambdas capture an InputView's
     * views. Every InputView recreation (theme change, rotation, a `recreateInputView` pref)
     * used to overwrite them and leak the previous view tree, and — worse — a torn-down
     * component clearing them unconditionally would silence the *current* keyboard: voice
     * status and level feedback simply stopped appearing.
     */
    @Volatile
    private var uiCallbackOwner: Any? = null

    /**
     * Install the shared voice UI callbacks on behalf of [owner].
     *
     * Pass the same [owner] to [releaseUiCallbacks] on teardown. A null argument leaves that
     * particular callback untouched.
     */
    fun setUiCallbacks(
        owner: Any,
        status: ((String) -> Unit)? = null,
        level: ((Int) -> Unit)? = null,
        ready: (() -> Unit)? = null,
        finished: (() -> Unit)? = null,
        error: ((String) -> Unit)? = null,
        sessionStarted: (() -> Unit)? = null,
        sessionEnded: (() -> Unit)? = null,
        floatingCommit: ((String) -> Unit)? = null
    ) {
        uiCallbackOwner = owner
        status?.let { voiceStatusCallback = it }
        level?.let { voiceLevelCallback = it }
        ready?.let { voiceReadyCallback = it }
        finished?.let { voiceFinishedCallback = it }
        error?.let { voiceErrorCallback = it }
        sessionStarted?.let { sessionStartedCallback = it }
        sessionEnded?.let { sessionEndedCallback = it }
        floatingCommit?.let { floatingCommitListener = it }
    }

    /**
     * Drop the shared voice UI callbacks, but only if [owner] still owns them.
     *
     * The identity check matters during an InputView swap: the new component installs its
     * callbacks before the old one is detached, so an unconditional clear would wipe the live
     * ones and leave the new keyboard with no voice feedback at all.
     */
    fun releaseUiCallbacks(owner: Any) {
        if (uiCallbackOwner !== owner) return
        uiCallbackOwner = null
        voiceStatusCallback = null
        voiceLevelCallback = null
        voiceReadyCallback = null
        voiceFinishedCallback = null
        voiceErrorCallback = null
        sessionStartedCallback = null
        sessionEndedCallback = null
        floatingCommitListener = null
    }

    // Verbose tracing is debug-only. Timber still records important warnings
    // in release, so user-reported issues remain debuggable via the file log.
    // R8 folds away the call in release builds where BuildConfig.DEBUG is false.
    private fun logI(msg: String) {
        if (BuildConfig.DEBUG) Logx.i(LogTag.Voice, msg)
    }

    private fun logW(msg: String) {
        if (BuildConfig.DEBUG) Logx.w(LogTag.Voice, msg)
    }

    private fun logW(msg: String, e: Throwable) {
        if (BuildConfig.DEBUG) Logx.w(LogTag.Voice, msg, e)
    }

    // Timber.i is verbose tracing of normal flow; gate it like logI so release
    // builds don't pay the string-template + tree-iteration cost. Timber.w
    // stays unconditional — release file logs need warnings for bug reports.
    private fun tlogI(msg: String) {
        if (BuildConfig.DEBUG) Timber.i(msg)
    }

    fun isActive(): Boolean =
        floatingFallbackActive || sessionActive || activeCallback != null || activeCapture != null

    fun isProviderId(id: String): Boolean = id.startsWith(ID_PREFIX)

    internal fun invalidateProvider(id: String) {
        val backend = activeProvider as? JsVoiceInputProvider ?: return
        if (backend.pluginId != id) return
        backend.stopSession()
        ContextCompat.getMainExecutor(appContext).execute {
            if (activeProvider !== backend) return@execute
            activeCallback?.onError(VoiceInputIpc.ErrorCodes.NOT_AVAILABLE,
                appContext.getString(R.string.voice_error_disconnected))
        }
    }

    private fun isInProcessBackend() =
        activeProvider === OfflineVoiceInputBackend || activeProvider is JsVoiceInputProvider

    private fun canUseVoice(service: FcitxInputMethodService): Boolean {
        if (isActive() || !service.isInputViewShown || service.jsAppInputConnection != null) return false
        val info = service.currentInputEditorInfo ?: return false
        return !CapabilityFlags.fromEditorInfo(info).has(CapabilityFlag.Password)
    }

    internal suspend fun prewarm(service: FcitxInputMethodService) {
        if (!canUseVoice(service)) return
        try {
            withContext(Dispatchers.IO) {
                if (!OfflineVoiceModel.isUnlocked(service) || !VoiceInputAudioCapture.hasPermission(service)) {
                    return@withContext
                }
                if (JsVoiceSelection.selected() == null) OfflineVoiceInputBackend.prewarm()
                else JsVoiceProviders.prewarm()
            }
        } catch (cancelled: CancellationException) {
            throw cancelled
        } catch (error: Exception) {
            Timber.w(error, "Voice warmup failed, will retry on hold")
        } catch (error: LinkageError) {
            Timber.w(error, "Voice runtime unavailable during warmup")
        }
    }

    internal fun startVoiceHold(service: FcitxInputMethodService, press: Any) =
        startSelectedVoiceInput(service, holdPress = press)

    internal fun startToolbarVoiceInput(service: FcitxInputMethodService) =
        startSelectedVoiceInput(service, holdPress = null, forceOffline = true)

    internal fun finishToolbarVoiceInput(service: FcitxInputMethodService) {
        if (canFinishToolbarVoice) endSelectedVoiceInput(service, cancelled = false)
    }

    /**
     * The toolbar button always drives the offline engine ([forceOffline]), while long-pressing
     * space follows the "preferred voice input" preference: empty (legacy/default) and
     * [VoiceInputChoices.OFFLINE_ID] both use the offline engine, and `plugin:<component>` starts
     * that external AIDL provider.
     */
    private fun startSelectedVoiceInput(
        service: FcitxInputMethodService,
        holdPress: Any?,
        forceOffline: Boolean = false,
    ) {
        if (!canUseVoice(service)) return
        if (!OfflineVoiceModel.isUnlocked(service)) {
            voiceErrorCallback?.invoke(service.getString(R.string.offline_voice_unlock_required))
            return
        }
        val preferred = AppPrefs.getInstance().keyboard.preferredVoiceInput.getValue()
        val pluginId = preferred.takeIf { it.startsWith(ID_PREFIX) }
        // 空值（含老版本遗留）视为离线语音：设置页已不再提供「系统默认」项。
        val useOffline = forceOffline || preferred.isEmpty() || preferred == VoiceInputChoices.OFFLINE_ID
        val cloud = if (useOffline || pluginId != null) null else JsVoiceSelection.selected()
        val offlineMode = when {
            useOffline -> OfflineVoiceModel.selected()
            pluginId == null && cloud == null -> OfflineVoiceModel.selected()
            else -> null
        }
        if (offlineMode != null && OfflineVoiceModel.installed(service, offlineMode) == null) {
            OfflineVoiceModelDialog.show(service, offlineMode)
            return
        }
        if (VoiceInputPermissionActivity.requestIfNeeded(service)) return
        start(
            service = service,
            id = pluginId ?: cloud?.id ?: OfflineVoiceInputBackend.ID,
            cloud = cloud,
            holdPress = holdPress,
            offlineMode = offlineMode,
            onReady = { voiceReadyCallback?.invoke() },
            onPartialResult = {},
            onError = { message ->
                voiceErrorCallback?.invoke(message)
                    ?: android.widget.Toast.makeText(service, message, android.widget.Toast.LENGTH_LONG).show()
            },
            onLevel = { voiceLevelCallback?.invoke(it) },
            onFinished = { voiceFinishedCallback?.invoke() },
            onStatus = { voiceStatusCallback?.invoke(it) },
        )
    }

    internal fun cancelVoiceHold(service: FcitxInputMethodService) {
        if (voiceHoldPress != null || offlineHoldTailJob != null) stop(service)
    }

    internal fun endVoiceHold(service: FcitxInputMethodService, press: Any, cancelled: Boolean) {
        if (voiceHoldPress !== press) return
        voiceHoldPress = null
        endSelectedVoiceInput(service, cancelled, fromHold = true)
    }

    private fun endSelectedVoiceInput(
        service: FcitxInputMethodService,
        cancelled: Boolean,
        fromHold: Boolean = false,
    ) {
        if (cancelled || activeEditorSession?.isCurrent() != true) {
            stop(service)
            return
        }
        if (!fromHold || activeProvider !== OfflineVoiceInputBackend || activeCapture == null) {
            finish(service)
            return
        }

        val generation = sessionGeneration
        val callback = activeCallback
        offlineHoldTailJob = service.lifecycleScope.launch {
            delay(OFFLINE_HOLD_TAIL_MS)
            if (generation != sessionGeneration || activeCallback !== callback) return@launch
            offlineHoldTailJob = null
            if (isCurrentVoiceSession(generation, callback)) {
                finish(service)
            } else {
                stop(service)
            }
        }
    }

    internal fun listProviders(context: Context = appContext): List<VoiceInputProviderInfo> {
        val services = actions.flatMap { action ->
            val intent = Intent(action)
            val results = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                context.packageManager.queryIntentServices(
                    intent,
                    android.content.pm.PackageManager.ResolveInfoFlags.of(0),
                )
            } else {
                @Suppress("DEPRECATION")
                context.packageManager.queryIntentServices(intent, 0)
            }
            results.map { action to it }
        }
        val queried = services.mapNotNull { (action, info) ->
            val serviceInfo = info.serviceInfo ?: return@mapNotNull null
            val component = ComponentName(serviceInfo.packageName, serviceInfo.name)
            VoiceInputProviderInfo(
                id = ID_PREFIX + component.flattenToShortString(),
                label = serviceInfo.loadLabel(context.packageManager),
                packageName = serviceInfo.packageName,
                serviceName = serviceInfo.name,
                action = action,
            )
        }
        return queried.distinctBy { it.id }.sortedBy { it.label.toString() }
            .also {
                logI(
                    "Detected voice input providers: " +
                        it.joinToString { p ->
                            "${p.id}@${p.action}[${p.packageName}/${p.serviceName}]"
                        }
                )
                tlogI(
                    "Detected voice input providers: " +
                        it.joinToString { p -> "${p.id}@${p.action}" }
                )
            }
    }

    /**
     * Best-effort prewarm for the preferred external AIDL plugin when the keyboard opens.
     * Offline and registered providers load in their own session and do not need this bind.
     */
    fun ensureProviderAvailable(service: FcitxInputMethodService, id: String) {
        if (!id.startsWith(ID_PREFIX) || !isProviderId(id) || isActive()) return
        val now = SystemClock.elapsedRealtime()
        if (now - keepAliveLastAttemptElapsed < KEEPALIVE_MIN_INTERVAL_MS) return
        keepAliveLastAttemptElapsed = now

        val providerComponent = ComponentName.unflattenFromString(id.removePrefix(ID_PREFIX))
        if (providerComponent == null) {
            logW("keepalive invalid provider id=$id")
            return
        }
        val action = listProviders(service).firstOrNull { it.id == id }?.action
        if (action == null) {
            logI("keepalive skipped: provider unavailable id=$id")
            return
        }

        keepAliveConnection?.let {
            runCatching { service.unbindService(it) }
                .onFailure { Timber.w(it, "keepalive unbind previous") }
        }
        keepAliveConnection = null

        val connection = object : ServiceConnection {
            override fun onServiceConnected(name: ComponentName, binder: IBinder) {
                logI("keepalive provider connected: $name")
                val provider = IVoiceInputProvider.Stub.asInterface(binder)
                val connection = this
                service.lifecycleScope.launch(Dispatchers.IO) {
                    val available = runCatching { provider.isAvailable() }
                        .onFailure { Timber.w(it, "keepalive isAvailable failed") }
                        .getOrDefault(false)
                    logI("keepalive provider available=$available name=$name")
                    delay(KEEPALIVE_BIND_TIMEOUT_MS)
                    withContext(Dispatchers.Main.immediate) {
                        releaseKeepAlive(service, connection)
                    }
                }
            }

            override fun onServiceDisconnected(name: ComponentName) {
                logI("keepalive provider disconnected: $name")
                releaseKeepAlive(service, this)
            }

            override fun onBindingDied(name: ComponentName) {
                logW("keepalive binding died: $name")
                releaseKeepAlive(service, this)
            }

            override fun onNullBinding(name: ComponentName) {
                logW("keepalive null binding: $name")
                releaseKeepAlive(service, this)
            }
        }

        keepAliveConnection = connection
        logI("keepalive binding provider component=$providerComponent action=$action")
        val bound = try {
            service.bindService(
                Intent(action).apply {
                    component = providerComponent
                    addFlags(Intent.FLAG_INCLUDE_STOPPED_PACKAGES)
                },
                connection,
                Context.BIND_AUTO_CREATE,
            )
        } catch (e: SecurityException) {
            Timber.w(e, "keepalive bind denied"); false
        } catch (e: RuntimeException) {
            Timber.w(e, "keepalive bind failed"); false
        }
        if (!bound) {
            logW("keepalive bindService returned false")
            runCatching { service.unbindService(connection) }
                .onFailure { Timber.w(it, "keepalive unbind after failed bind") }
            keepAliveConnection = null
            return
        }
        service.lifecycleScope.launch {
            delay(KEEPALIVE_BIND_TIMEOUT_MS)
            if (keepAliveConnection === connection) {
                logW("keepalive bind timed out without onServiceConnected")
                releaseKeepAlive(service, connection)
            }
        }
    }

    private fun releaseKeepAlive(context: Context, connection: ServiceConnection) {
        if (keepAliveConnection !== connection) return
        runCatching { context.unbindService(connection) }
            .onFailure { Timber.w(it, "keepalive unbind") }
        keepAliveConnection = null
    }

    private fun start(
        service: FcitxInputMethodService,
        id: String,
        cloud: JsVoiceProviders.Spec?,
        holdPress: Any?,
        onReady: () -> Unit,
        onPartialResult: (String) -> Unit,
        onError: (String) -> Unit,
        onLevel: (Int) -> Unit = {},
        onFinished: () -> Unit = {},
        onStatus: (String) -> Unit = {},
        offlineMode: OfflineVoiceMode? = null,
    ) {
        logI("start requested id=$id")
        tlogI("Starting voice input provider: $id")

        if (!VoiceInputAudioCapture.hasPermission(service)) {
            logW("RECORD_AUDIO permission not granted")
            onError(appContext.getString(org.fcitx.fcitx5.android.R.string.voice_error_no_permission))
            return
        }

        val editor = service.editorSession.capture() ?: run {
            onError(appContext.getString(org.fcitx.fcitx5.android.R.string.voice_error_not_available))
            return
        }
        if (floatingFallbackActive) stopFloatingFallback(service)
        else if (sessionActive || activeCallback != null || activeCapture != null) {
            stopSession(service, keepConnectionWarm = true)
        }
        cancelWarmConnectionRelease()
        floatingFallbackActive = false
        floatingResultGate.clear()
        floatingFallbackComponent = null
        if (activeProvider != null && activeProviderId != id) {
            releaseProviderConnection(service, callStopSession = true)
        }

        // Callback state is owned on Main, including the final partial on user finish.
        val generation = ++sessionGeneration
        val startedAt = SystemClock.elapsedRealtime()
        var pendingPartialResult: String? = null
        lateinit var callback: SessionBoundVoiceCallback
        callback = SessionBoundVoiceCallback(
            dispatch = { work -> service.lifecycleScope.launch { work() } },
            isCurrent = { isCurrentVoiceSession(generation, callback) },
            delegate = object : VoiceInputEvents {
                override fun onReady() {
                    if (sessionReady) return
                    sessionReady = true
                    logI("provider ready after ${SystemClock.elapsedRealtime() - startedAt}ms")
                    if (finishing && !isInProcessBackend()) {
                        finishRequest(service, generation, callback).complete()
                        return
                    }
                    // Only a newly bound external provider can request a different capture format.
                    if (!isInProcessBackend() && activeSessionConfig.audio != VoiceInputAudioCapture.Config()) {
                        stopCapture()
                        discardAudioFeed()
                        if (!startCapture(service, activeSessionConfig.audio, callback)) return
                    }
                    val queue = activeAudioFeedQueue ?: return
                    activeAudioFeedJob = launchAudioFeedJob(service, queue)
                    if (finishing) {
                        // The user released while loading. Consume the closed queue without reopening the mic.
                        finishAfterDraining(service)
                    } else if (isCurrentVoiceSession(generation, callback)) {
                        onReady()
                    }
                }

                override fun onVolumeLevel(rms: Int) {
                    onLevel(rms)
                }

                override fun onRecordingLimit() {
                    // The recording already contains a full utterance at the model's limit.
                    endSelectedVoiceInput(service, cancelled = false)
                }

                override fun onPartialResult(text: String?) {
                    val t = text.orEmpty()
                    if (t.isNotBlank()) {
                        // 只记长度：识别文本属 AGENTS.md §8.5 禁止进入日志的输入内容
                        // （logI/tlogI 虽只在 debug 输出，但内容一旦落日志文件就留在设备上）。
                        logI("partial result len=${t.length}")
                        pendingPartialResult = t
                        service.setVoiceComposingText(t)
                        onPartialResult(t)
                    }
                }

                override fun onSegmentFinal(text: String?) {
                    logI("voice final after ${SystemClock.elapsedRealtime() - startedAt}ms")
                    val t = text.orEmpty()
                    // A final (including an explicit empty final) closes the current hypothesis.
                    pendingPartialResult = null
                    if (t.isNotBlank()) {
                        // 同上：只记长度，不记识别文本。
                        logI("segment final len=${t.length}")
                        tlogI("Voice segment final len=${t.length}")
                        service.commitText(t)
                    } else {
                        logI("segment final blank")
                        service.clearVoiceComposingText()
                    }
                }

                override fun onSessionEnded() {
                    logI("provider session ended")
                    tlogI("Voice provider session ended")
                    // endStream is the normal user-finish path after Space is released.
                    // Some providers end the session without sending their final hypothesis; in
                    // that case, commit the latest partial so the text does not vanish on release.
                    // A spontaneous end/cancel still clears it, as does an explicit empty final.
                    val wasUserFinished = finishing
                    val partialToCommit = pendingPartialResult.also { pendingPartialResult = null }
                    if (wasUserFinished && !partialToCommit.isNullOrBlank()) {
                        logI("committing last partial on user finish len=${partialToCommit.length}")
                        service.commitText(partialToCommit)
                    } else {
                        service.clearVoiceComposingText()
                    }
                    if (isCurrentVoiceSession(generation, callback)) {
                        stopSession(service, keepConnectionWarm = true)
                        if (sessionGeneration == generation && editor.isCurrent()) onFinished()
                    }
                }

                override fun onError(code: Int, message: String?) {
                    logW("provider error $code")
                    Timber.w("Voice provider error code=%d", code)
                    pendingPartialResult = null
                    service.clearVoiceComposingText()
                    stopSession(service, keepConnectionWarm = false)
                    if (sessionGeneration != generation || !editor.isCurrent()) return
                    onFinished()
                    if (sessionGeneration == generation && editor.isCurrent()) {
                        onError(message ?: appContext.getString(org.fcitx.fcitx5.android.R.string.voice_error_failed))
                    }
                }
            }
        )

        activeCallback = callback
        activeEditorSession = editor
        voiceHoldPress = holdPress
        startedFromToolbar = holdPress == null
        finishing = false
        voiceSessionTerminalized = false
        sessionReady = false
        sessionActive = true
        lastSlowFeedWarnElapsed = 0L
        // A new session supersedes any pending finish watchdog from the previous one.
        finishWatchdogJob?.cancel()
        finishWatchdogJob = null
        onStatus(service.getString(R.string.voice_status_connecting))
        ContextCompat.getMainExecutor(appContext).execute {
            if (isCurrentVoiceSession(generation, callback)) sessionStartedCallback?.invoke()
        }

        // Configure before capture so even a short press uses the script's declared rate.
        val backend = when {
            cloud != null -> JsVoiceProviders.backend(cloud)
            id == OfflineVoiceInputBackend.ID -> OfflineVoiceInputBackend
            else -> null
        }
        if (backend != null) {
            activeProviderId = id
            activeProvider = backend
            activeSessionConfig = getPreferredSessionConfig(backend)
        }
        val audio = if (isInProcessBackend()) activeSessionConfig.audio else VoiceInputAudioCapture.Config()
        if (!startCapture(service, audio, callback)) return
        if (!isCurrentVoiceSession(generation, callback)) return

        if (backend != null) {
            if (cloud == null) onStatus(service.getString(R.string.voice_status_loading))
            if (!callProviderSafely({ callback.onError(VoiceInputIpc.ErrorCodes.UNKNOWN, it) }) {
                    configureProvider(backend, activeSessionConfig)
                    if (backend === OfflineVoiceInputBackend && offlineMode != null) {
                        OfflineVoiceInputBackend.startSession(offlineMode, callback)
                    } else {
                        backend.startSession(callback)
                    }
                }) return
            service.lifecycleScope.launch {
                val timeout = if (backend === OfflineVoiceInputBackend) {
                    OfflineVoiceInputBackend.READY_TIMEOUT_MS
                } else {
                    PROVIDER_READY_TIMEOUT_MS
                }
                delay(timeout)
                if (isCurrentVoiceSession(generation, callback) && !sessionReady) {
                    Timber.w("Voice ready timeout after %dms", SystemClock.elapsedRealtime() - startedAt)
                    callback.onError(VoiceInputIpc.ErrorCodes.NOT_AVAILABLE,
                        service.getString(if (cloud == null) R.string.offline_voice_recognition_failed else R.string.voice_error_disconnected))
                }
            }
            return
        }

        activeProvider?.let { provider ->
            logI("reusing warm provider connection id=$id")
            activeSessionConfig = getPreferredSessionConfig(provider)
            if (!callProviderSafely({ callback.onError(VoiceInputIpc.ErrorCodes.UNKNOWN, it) }) {
                    configureProvider(provider, activeSessionConfig)
                    provider.startSession(callback)
                }) {
                return
            }
            // A warm connection can still stall on onReady if the provider had
            // idle-released its model and the reload hangs. Fall back to a clean fresh
            // bind (which starts a new provider session generation) instead of leaving
            // the IME stuck in "connecting".
            service.lifecycleScope.launch {
                delay(PROVIDER_READY_TIMEOUT_MS)
                if (isCurrentVoiceSession(generation, callback) && activeProvider === provider && !sessionReady) {
                    logW("warm provider ready timed out; falling back to fresh bind")
                    releaseProviderConnection(service, callStopSession = true)
                    // activeProvider is now null, so this re-entry takes the cold-bind
                    // path (with its own bounded retry), not the warm-reuse path.
                    start(service, id, cloud, holdPress, onReady, onPartialResult, onError, onLevel, onFinished, onStatus)
                }
            }
            return
        }

        val providerComponent = ComponentName.unflattenFromString(id.removePrefix(ID_PREFIX))
        if (providerComponent == null) {
            logW("invalid provider id=$id")
            callback.onError(VoiceInputIpc.ErrorCodes.NOT_AVAILABLE,
                appContext.getString(org.fcitx.fcitx5.android.R.string.voice_error_invalid_provider))
            return
        }
        val action = listProviders(service).firstOrNull { it.id == id }?.action
        if (action == null) {
            logW("provider unavailable id=$id")
            callback.onError(VoiceInputIpc.ErrorCodes.NOT_AVAILABLE,
                appContext.getString(org.fcitx.fcitx5.android.R.string.voice_error_not_available))
            return
        }

        var bindAttempt = 0

        fun abortActiveVoiceSession(expectedConnection: ServiceConnection, message: String) {
            if (voiceSessionTerminalized || activeConnection !== expectedConnection) return
            val currentCallback = activeCallback
            if (currentCallback != null && sessionActive) {
                currentCallback.onError(VoiceInputIpc.ErrorCodes.NOT_AVAILABLE, message)
            } else releaseProviderConnection(service, callStopSession = false)
        }

        // Keep capture and its queue on a ready timeout. Only the AIDL connection is
        // recreated so the provider starts a fresh session generation.
        fun rebindForRetry(previous: ServiceConnection) {
            providerDeathLink.clear()
            runCatching { service.unbindService(previous) }
                .onFailure { Timber.w(it, "unbind before rebind") }
            activeConnection = null
            activeProvider = null
        }

        lateinit var attemptBind: () -> Unit
        attemptBind = fun() {
            val connection = object : ServiceConnection {
                override fun onServiceConnected(name: ComponentName, binder: IBinder) {
                    // A late callback from a replaced/unbound attempt must never publish
                    // its binder/provider over the current connection.
                    if (activeConnection !== this) {
                        runCatching { service.unbindService(this) }
                        return
                    }
                    logI("provider connected: $name")
                    tlogI("Voice input provider connected: $name")
                    val expectedConnection = this
                    try {
                        providerDeathLink.attach(
                            binder,
                            dispatch = { work -> service.lifecycleScope.launch { work() } },
                            onDeath = {
                                logW("provider binder died: $name")
                                abortActiveVoiceSession(expectedConnection, appContext.getString(org.fcitx.fcitx5.android.R.string.voice_error_disconnected))
                            }
                        )
                    } catch (e: RemoteException) {
                        Timber.w(e, "provider binder already dead")
                        abortActiveVoiceSession(this, appContext.getString(org.fcitx.fcitx5.android.R.string.voice_error_disconnected))
                        return
                    }
                    val provider = AidlVoiceInputBackend(IVoiceInputProvider.Stub.asInterface(binder))
                    activeProvider = provider
                    activeProviderId = id
                    activeSessionConfig = getPreferredSessionConfig(provider)
                    val stillActiveSession = activeConnection === this && isCurrentVoiceSession(generation, callback)
                    if (!stillActiveSession) {
                        logI("provider connected while no active voice session; keeping warm only")
                        return
                    }
                    // The provider is connected, but the session is not usable until it
                    // reports onReady (model loads asynchronously). Reflect that in the UI
                    // so the user isn't left staring at "connecting".
                    if (!sessionReady) {
                        onStatus(appContext.getString(org.fcitx.fcitx5.android.R.string.voice_status_loading))
                    }
                    val attemptCallback = callback.guardedBy {
                        activeConnection === expectedConnection && activeProvider === provider
                    }
                    if (!callProviderSafely({ callback.onError(VoiceInputIpc.ErrorCodes.UNKNOWN, it) }) {
                            configureProvider(provider, activeSessionConfig)
                            provider.startSession(attemptCallback)
                        }) {
                        return
                    }
                }

                override fun onServiceDisconnected(name: ComponentName) {
                    logI("provider disconnected: $name")
                    abortActiveVoiceSession(this, appContext.getString(org.fcitx.fcitx5.android.R.string.voice_error_disconnected))
                }

                override fun onBindingDied(name: ComponentName) {
                    logW("provider binding died: $name")
                    abortActiveVoiceSession(this, appContext.getString(org.fcitx.fcitx5.android.R.string.voice_error_disconnected))
                }

                override fun onNullBinding(name: ComponentName) {
                    logW("provider null binding: $name")
                    abortActiveVoiceSession(this, appContext.getString(org.fcitx.fcitx5.android.R.string.voice_error_null_binding))
                }
            }
            activeConnection = connection
            bindAttempt++
            logI("binding provider component=$providerComponent action=$action attempt=$bindAttempt")
            onStatus(appContext.getString(org.fcitx.fcitx5.android.R.string.voice_status_connecting))
            tlogI("Binding voice input provider: component=$providerComponent action=$action")
            val bound = try {
                service.bindService(
                    Intent(action).apply {
                        component = providerComponent
                        // Wake the provider even from a stopped state (user swiped it
                        // away or force-stopped it), otherwise the bind is rejected.
                        addFlags(Intent.FLAG_INCLUDE_STOPPED_PACKAGES)
                    },
                    connection,
                    Context.BIND_AUTO_CREATE,
                )
            } catch (e: SecurityException) {
                Timber.w(e, "bind denied"); false
            } catch (e: RuntimeException) {
                Timber.w(e, "bind failed"); false
            }
            logI("bindService returned $bound")
            if (!bound) {
                // Even when bindService returns false the ServiceConnection is
                // registered and must be unbound, or it leaks (ServiceConnectionLeaked
                // at IMS destroy). This is the common OEM case where the plugin process
                // was force-stopped: the bind is rejected but the connection lingers.
                runCatching { service.unbindService(connection) }
                    .onFailure { Timber.w(it, "unbind after failed bind") }
                activeConnection = null
                activeCallback = null
                providerDeathLink.clear()
                logW("bindService returned false")
                onStatus(appContext.getString(org.fcitx.fcitx5.android.R.string.voice_status_opening))
                stopCapture()
                discardAudioFeed()
                val floatingComponent = startFloatingFallback(service, providerComponent)
                if (floatingComponent != null) {
                    sessionActive = false
                    finishing = false
                    floatingFallbackActive = true
                    floatingFallbackComponent = floatingComponent
                    onStatus(appContext.getString(org.fcitx.fcitx5.android.R.string.voice_status_loading))
                    service.lifecycleScope.launch {
                        delay(1200)
                        if (sessionGeneration != generation || !editor.isCurrent() || !floatingFallbackActive) return@launch
                        onStatus(appContext.getString(org.fcitx.fcitx5.android.R.string.voice_status_floating_ready))
                    }
                } else {
                    onStatus("")
                    onError(appContext.getString(org.fcitx.fcitx5.android.R.string.voice_error_cannot_bind))
                    stopSession(service, keepConnectionWarm = false)
                }
            } else {
                service.lifecycleScope.launch {
                    delay(ACTIVE_BIND_TIMEOUT_MS)
                    if (isCurrentVoiceSession(generation, callback) && activeConnection === connection && activeProvider == null) {
                        logW("provider bind timed out without onServiceConnected")
                        abortActiveVoiceSession(connection, appContext.getString(org.fcitx.fcitx5.android.R.string.voice_error_bind_timeout))
                    }
                }
                // Second guard: the provider may connect quickly but never emit onReady
                // (e.g. a cold-start model load hangs). Retry the bind once before giving
                // up so the IME never stays stuck in "connecting"/"loading" indefinitely.
                service.lifecycleScope.launch {
                    delay(PROVIDER_READY_TIMEOUT_MS)
                    if (isCurrentVoiceSession(generation, callback) && activeConnection === connection && !sessionReady) {
                        if (bindAttempt < MAX_BIND_ATTEMPTS) {
                            logW("provider ready timed out; rebinding (attempt $bindAttempt)")
                            onStatus(appContext.getString(org.fcitx.fcitx5.android.R.string.voice_status_connecting))
                            rebindForRetry(connection)
                            attemptBind()
                        } else {
                            logW("provider ready timed out without onReady after retry")
                            abortActiveVoiceSession(connection, appContext.getString(org.fcitx.fcitx5.android.R.string.voice_error_bind_timeout))
                        }
                    }
                }
            }
        }
        attemptBind()
    }

    private fun startFloatingFallback(
        service: FcitxInputMethodService,
        providerComponent: ComponentName,
    ): ComponentName? {
        val action = BuildConfig.APPLICATION_ID + VoiceInputIpc.START_FLOATING_ACTION_SUFFIX
        val serviceClass = providerComponent.className.substringBeforeLast('.') + ".FloatingService"
        val component = ComponentName(providerComponent.packageName, serviceClass)
        val editor = activeEditorSession?.takeIf { it.isCurrent() } ?: return null
        // A no-token legacy broadcast cannot be attributed to a particular editor. Only
        // use the optional fallback when the plugin explicitly advertises this protocol.
        val supportsToken = runCatching {
            service.packageManager.getServiceInfo(component, android.content.pm.PackageManager.GET_META_DATA)
                .metaData?.getBoolean(VoiceInputIpc.META_FLOATING_SESSION_TOKEN, false) == true
        }.getOrDefault(false)
        if (!supportsToken) {
            logW("Floating fallback requires session-token support; use the AIDL provider")
            return null
        }
        val token = floatingResultGate.begin(editor)
        val intent = Intent(action).apply {
            this.component = component
            putExtra(VoiceInputIpc.EXTRA_FLOATING_SESSION_TOKEN, token)
            putExtra(VoiceInputIpc.EXTRA_HOST_PACKAGE, service.packageName)
            addFlags(Intent.FLAG_INCLUDE_STOPPED_PACKAGES)
        }
        return try {
            ContextCompat.startForegroundService(service, intent)
            logI("started floating fallback component=${intent.component} action=$action")
            component
        } catch (e: Throwable) {
            floatingResultGate.clear()
            logW("floating fallback failed", e)
            null
        }
    }

    private data class SessionConfig(
        val audio: VoiceInputAudioCapture.Config = VoiceInputAudioCapture.Config(),
        val silenceMs: Long = DEFAULT_SILENCE_MS,
    )

    private fun getPreferredSessionConfig(provider: VoiceInputBackend): SessionConfig {
        val params = runCatching { provider.preferredConfig }
            .onFailure { Timber.w(it, "getPreferredConfig failed; using default voice input config") }
            .getOrNull()
        params?.classLoader = VoiceInputProviderManager::class.java.classLoader
        val defaults = VoiceInputAudioCapture.Config()
        val audio = VoiceInputAudioCapture.Config(
            sampleRate = params?.getInt(VoiceInputIpc.ConfigKeys.SAMPLE_RATE, defaults.sampleRate)
                ?.takeIf { it > 0 } ?: defaults.sampleRate,
            bitsPerSample = params?.getInt(VoiceInputIpc.ConfigKeys.BITS_PER_SAMPLE, defaults.bitsPerSample)
                ?.takeIf { it == 16 } ?: defaults.bitsPerSample,
            channels = params?.getInt(VoiceInputIpc.ConfigKeys.CHANNELS, defaults.channels)
                ?.takeIf { it == 1 } ?: defaults.channels,
        )
        return SessionConfig(
            audio = audio,
            silenceMs = params?.getLong(VoiceInputIpc.ConfigKeys.SILENCE_MS, DEFAULT_SILENCE_MS)
                ?.takeIf { it > 0 } ?: DEFAULT_SILENCE_MS,
        ).also {
            logI("provider preferred session config: $it")
        }
    }

    private fun configureProvider(provider: VoiceInputBackend, sessionConfig: SessionConfig) {
        val params = Bundle().apply {
            putInt(VoiceInputIpc.ConfigKeys.SAMPLE_RATE, sessionConfig.audio.sampleRate)
            putInt(VoiceInputIpc.ConfigKeys.BITS_PER_SAMPLE, sessionConfig.audio.bitsPerSample)
            putInt(VoiceInputIpc.ConfigKeys.CHANNELS, sessionConfig.audio.channels)
            putLong(VoiceInputIpc.ConfigKeys.SILENCE_MS, sessionConfig.silenceMs)
        }
        provider.configure(params)
    }

    private inline fun callProviderSafely(
        onError: (String) -> Unit,
        block: () -> Unit,
    ): Boolean = try {
        block(); true
    } catch (e: Throwable) {
        Timber.w(e, "provider call failed")
        onError(e.message ?: appContext.getString(org.fcitx.fcitx5.android.R.string.voice_error_call_failed))
        false
    }

    private fun startCapture(
        service: FcitxInputMethodService,
        config: VoiceInputAudioCapture.Config,
        callback: VoiceInputEvents,
    ): Boolean {
        val generation = sessionGeneration
        val queue = VoicePcmQueue(offline = activeProvider === OfflineVoiceInputBackend)
        val capture = VoiceInputAudioCapture(
            context = service,
            config = config,
            onPcm = { buf, off, len, pts ->
                if (generation == sessionGeneration && !voiceSessionTerminalized && !queue.offer(buf, off, len, pts)) {
                    onAudioQueueOverflow(service, queue, pts, generation)
                }
            },
            onLevel = callback::onVolumeLevel,
            onError = { callback.onError(VoiceInputIpc.ErrorCodes.UNKNOWN, it) },
        )
        activeAudioFeedQueue = queue
        activeCapture = capture
        return capture.start()
    }

    private fun stopCapture() {
        val capture = activeCapture ?: return
        activeCapture = null
        runCatching { capture.stop() }.onFailure { Timber.w(it, "capture stop") }
    }

    private fun discardAudioFeed() {
        activeAudioFeedQueue?.discard()
        activeAudioFeedQueue = null
        activeAudioFeedJob?.cancel()
        activeAudioFeedJob = null
    }

    private fun launchAudioFeedJob(
        service: FcitxInputMethodService,
        queue: VoicePcmQueue,
    ): Job {
        val provider = activeProvider
        val generation = sessionGeneration
        val callback = activeCallback
        val packets = queue.startFeed()
        val metrics = queue.metrics
        return service.lifecycleScope.launch(Dispatchers.IO) {
            for (packet in packets) {
                if (generation != sessionGeneration || voiceSessionTerminalized) break
                if (provider == null) {
                    metrics.onFedSkipped()
                    continue
                }
                // Observe how long the backend occupies the single PCM consumer.
                val startedNanos = System.nanoTime()
                try {
                    provider.feedAudio(
                        packet.pcm, 0, packet.pcm.size, packet.ptsMs,
                    )
                } catch (e: RemoteException) {
                    // Binder is dead — provider crashed or was killed. Don't keep
                    // looping silently; surface via the callback so the UI clears
                    // its "listening" state and stopSession unwinds.
                    Timber.w(e, "feedAudio failed — provider gone, aborting session")
                    withContext(Dispatchers.Main) {
                        if (isCurrentVoiceSession(generation, callback)) {
                            runCatching {
                                callback?.onError(
                                    VoiceInputIpc.ErrorCodes.UNKNOWN,
                                    "Provider disconnected",
                                )
                            }
                        }
                    }
                    return@launch
                }
                if (generation != sessionGeneration || voiceSessionTerminalized) break
                val elapsedMs = (System.nanoTime() - startedNanos) / 1_000_000L
                metrics.onFed(elapsedMs)
                if (elapsedMs >= FEED_SLOW_WARN_MS) {
                    metrics.onSlowFeed()
                    // logW 与慢调用告警一致：只记日志、不抛异常，provider 变慢时 feedAudio 仍然正常返回。
                    logW("feedAudio slow: ${elapsedMs}ms (threshold ${FEED_SLOW_WARN_MS}ms)")
                    warnSlowFeed(elapsedMs, metrics)
                }
            }
        }
    }

    /**
     * 队列满（provider 处理不过来）时的中止路径。
     *
     * 复用既有的会话失败/停止路径：provider 还活着就走 [VoiceInputEvents.onError]
     * →[start] 里注册的 callback→stopSession（与 Binder 死亡、provider 报错完全同一条链，
     * 会清 composing、回调 onFinished/onError、释放 AudioRecord、解绑 provider）；
     * 没有回调时直接走 stopSession 的兜底分支。
     *
     * 调用点在采集线程上，所以真正的清理放到主线程协程里做：这里只记一次统计和日志。
     */
    private fun onAudioQueueOverflow(service: FcitxInputMethodService, queue: VoicePcmQueue, ptsMs: Long, generation: Int) {
        if (generation != sessionGeneration || voiceSessionTerminalized) return
        // 同一会话只中止一次：队列满之后采集线程可能还投递一两个包。
        if (overflowAbortGeneration.getAndSet(generation) == generation) return
        queue.metrics.onOverflow()
        Timber.w(
            "Voice PCM queue full (provider too slow): generation=$generation " +
                "capacity=${queue.capacity} ptsMs=$ptsMs " + queue.metrics.summary()
        )
        service.lifecycleScope.launch { abortForOverload(service, generation) }
    }

    /** 主线程上的过载清理；[stopSession] 与 callback 都要求在主线程执行。 */
    private fun abortForOverload(service: FcitxInputMethodService, generation: Int) {
        if (generation != sessionGeneration) return
        val cb = activeCallback
        if (cb == null) {
            // 兜底：没有活跃回调时直接收尾（voiceFinished/voiceError 只做 UI 清理，不触碰会话状态）。
            service.clearVoiceComposingText()
            voiceFinishedCallback?.invoke()
            voiceErrorCallback?.invoke(PROVIDER_TOO_SLOW_MESSAGE)
        }
        if (generation != sessionGeneration) return
        stopCapture()
        discardAudioFeed()
        if (cb != null) {
            runCatching {
                cb.onError(VoiceInputIpc.ErrorCodes.UNKNOWN, PROVIDER_TOO_SLOW_MESSAGE)
            }.onFailure { e -> Timber.w(e, "onError(provider too slow) failed") }
        } else {
            stopSession(service, keepConnectionWarm = false)
        }
    }

    /** 慢调用告警（限频）：provider 慢是过载的前兆，重新走一遍基线时靠它定位。 */
    private fun warnSlowFeed(elapsedMs: Long, metrics: VoicePcmQueueMetrics) {
        val now = SystemClock.elapsedRealtime()
        if (now - lastSlowFeedWarnElapsed < SLOW_FEED_WARN_INTERVAL_MS) return
        lastSlowFeedWarnElapsed = now
        Timber.w(
            "feedAudio slow: ${elapsedMs}ms (threshold ${FEED_SLOW_WARN_MS}ms) " +
                metrics.summary()
        )
    }

    /** Finish the active recording and wait for its final result; never starts a new session. */
    internal fun finish(context: Context) {
        if (!isActive()) return
        if (floatingFallbackActive) {
            stopFloatingFallback(context)
            return
        }
        if (finishing) {
            logI("finish ignored: already finishing")
            return
        }
        finishing = true
        voiceStatusCallback?.invoke(context.getString(R.string.voice_status_recognizing))
        logI(
            "finish provider=${activeProvider != null} " +
                "connection=${activeConnection != null} capture=${activeCapture != null}"
        )
        tlogI(
            "Finishing voice input provider: provider=${activeProvider != null} " +
                "connection=${activeConnection != null} capture=${activeCapture != null}"
        )
        stopCapture()
        activeAudioFeedQueue?.finish()
        // onReady will start the consumer even if recording has already stopped.
        if (isInProcessBackend() && !sessionReady) return
        finishAfterDraining(context)
    }

    private fun finishAfterDraining(context: Context) {
        val generation = sessionGeneration
        val callback = activeCallback
        val request = finishRequest(context, generation, callback)
        val queue = activeAudioFeedQueue
        val feedJob = activeAudioFeedJob
        val scope = (context as? FcitxInputMethodService)?.lifecycleScope
        if (queue != null && feedJob != null && scope != null) {
            val inProcess = isInProcessBackend()
            val timeout = if (inProcess) LOCAL_FEED_DRAIN_TIMEOUT_MS + queue.pendingAudioMs else FEED_DRAIN_TIMEOUT_MS
            scope.launch {
                val startedAt = SystemClock.elapsedRealtime()
                val drained = withTimeoutOrNull(timeout) { feedJob.join() } != null
                if (drained) {
                    logI("Voice PCM drained in ${SystemClock.elapsedRealtime() - startedAt}ms")
                } else {
                    Timber.w("Voice PCM drain timed out after ${timeout}ms ${queue.metrics.summary()}")
                }
                if (!drained && inProcess) {
                    if (isCurrentVoiceSession(generation, callback)) {
                        callback?.onError(VoiceInputIpc.ErrorCodes.UNKNOWN,
                            context.getString(R.string.voice_error_failed))
                    }
                    return@launch
                }
                request.complete()
            }
        } else {
            request.complete()
        }
    }

    /**
     * Force the session closed if the provider never answers endStream.
     *
     * Without this, a provider that dies (or hangs) after endStream leaves `finishing = true`
     * permanently and prevents subsequent recordings. The generation check protects a newer
     * session from the previous session's watchdog.
     */
    private fun armFinishWatchdog(context: Context, generation: Int, callback: VoiceInputEvents?) {
        val service = context as? FcitxInputMethodService
        if (service == null) {
            logW("no IME service context: finish watchdog not armed")
            return
        }
        val budget = finishWatchdogBudget(activeProvider, activeProviderId)
        finishWatchdogJob?.cancel()
        finishWatchdogJob = service.lifecycleScope.launch {
            delay(budget)
            // A newer session already started, or the provider answered and cleared
            // `finishing` — either way there is nothing to force.
            if (!isCurrentVoiceSession(generation, callback) || !finishing) return@launch
            logW("provider did not acknowledge endStream in ${budget}ms; forcing teardown")
            Timber.w("Voice provider did not acknowledge endStream; forcing teardown")
            runCatching { service.clearVoiceComposingText() }
            val editor = activeEditorSession
            stopSession(service, keepConnectionWarm = false)
            if (sessionGeneration == generation && editor?.isCurrent() == true) voiceFinishedCallback?.invoke()
        }
    }

    internal fun finishWatchdogBudget(provider: VoiceInputBackend?, providerId: String?): Long =
        when {
            provider is JsVoiceInputProvider -> JsVoiceInputProvider.FINISH_WATCHDOG_MS
            provider === OfflineVoiceInputBackend && OfflineVoiceInputBackend.isUtteranceActive ->
                OfflineVoiceInputBackend.UTTERANCE_LIMIT_MS
            else -> FINISH_WATCHDOG_MS
        }

    private fun finishRequest(context: Context, generation: Int, callback: VoiceInputEvents?): SessionBoundVoiceFinish {
        val provider = activeProvider
        return SessionBoundVoiceFinish(
            isCurrent = { isCurrentVoiceSession(generation, callback) && activeProvider === provider },
            endStream = { provider?.endStream(); logI("endStream sent") },
            armWatchdog = { armFinishWatchdog(context, generation, callback) },
            onFailure = { Timber.w(it, "endStream"); stopSession(context, keepConnectionWarm = false) }
        )
    }

    fun stop(context: Context = appContext) {
        if (floatingFallbackActive) {
            stopFloatingFallback(context)
            return
        }
        if (!isActive()) return
        if (activeEditorSession?.isCurrent() == true) {
            (context as? FcitxInputMethodService)?.clearVoiceComposingText()
        }
        stopSession(context, keepConnectionWarm = false)
        voiceFinishedCallback?.invoke()
    }

    private fun stopSession(context: Context = appContext, keepConnectionWarm: Boolean) {
        val generation = sessionGeneration
        voiceSessionTerminalized = true
        offlineHoldTailJob?.cancel()
        offlineHoldTailJob = null
        // 会话收尾：把本会话的队列高水位/最旧包年龄/feedAudio 耗时/过载次数落到日志。
        activeAudioFeedQueue?.let { logI("PCM queue stats: ${it.metrics.summary()}") }
        // The handshake completed (or is being forced): the watchdog has nothing left to do.
        finishWatchdogJob?.cancel()
        finishWatchdogJob = null
        logI(
            "stop provider=${activeProvider != null} " +
                "connection=${activeConnection != null} capture=${activeCapture != null} " +
                "keepWarm=$keepConnectionWarm"
        )
        tlogI(
            "Stopping voice input provider: provider=${activeProvider != null} " +
                "connection=${activeConnection != null} capture=${activeCapture != null} " +
                "keepWarm=$keepConnectionWarm"
        )
        stopCapture()
        discardAudioFeed()
        try {
            activeProvider?.stopSession()
        } catch (e: Throwable) {
            Timber.w(e, "stopSession")
        }
        activeCallback = null
        activeEditorSession = null
        voiceHoldPress = null
        startedFromToolbar = false
        finishing = false
        sessionActive = false
        floatingFallbackActive = false
        floatingResultGate.clear()
        floatingFallbackComponent = null
        if (keepConnectionWarm && activeProvider != null && activeConnection != null) {
            scheduleWarmConnectionRelease(context)
        } else {
            releaseProviderConnection(context, callStopSession = false)
        }
        keepAliveConnection?.let {
            runCatching { context.unbindService(it) }
                .onFailure { Timber.w(it, "keepalive unbind on stop") }
        }
        keepAliveConnection = null
        ContextCompat.getMainExecutor(appContext).execute {
            if (sessionGeneration == generation) sessionEndedCallback?.invoke()
        }
    }

    private fun scheduleWarmConnectionRelease(context: Context) {
        val generation = ++warmConnectionReleaseGeneration
        logI("schedule warm provider release in ${WARM_CONNECTION_HOLD_MS}ms")
        if (context is FcitxInputMethodService) {
            context.lifecycleScope.launch {
                delay(WARM_CONNECTION_HOLD_MS)
                if (warmConnectionReleaseGeneration == generation && !isActive()) {
                    releaseProviderConnection(context, callStopSession = true)
                }
            }
        }
    }

    private fun cancelWarmConnectionRelease() {
        warmConnectionReleaseGeneration++
    }

    private fun releaseProviderConnection(context: Context, callStopSession: Boolean) {
        voiceSessionTerminalized = true
        cancelWarmConnectionRelease()
        discardAudioFeed()
        if (callStopSession) {
            try {
                activeProvider?.stopSession()
            } catch (e: Throwable) {
                Timber.w(e, "stopSession")
            }
        }
        providerDeathLink.clear()
        activeProvider = null
        activeProviderId = null
        activeConnection?.let {
            runCatching { context.unbindService(it) }
                .onFailure { Timber.w(it, "unbind") }
        }
        activeConnection = null
    }

    private fun stopFloatingFallback(context: Context, token: String? = floatingResultGate.currentToken) {
        val generation = sessionGeneration
        voiceSessionTerminalized = true
        activeEditorSession = null
        val component = floatingFallbackComponent
        floatingFallbackActive = false
        floatingResultGate.clear()
        floatingFallbackComponent = null
        finishing = false
        sessionActive = false
        if (component != null) {
            val intent = Intent("stop_service").apply {
                this.component = component
                putExtra(VoiceInputIpc.EXTRA_FLOATING_SESSION_TOKEN, token)
            }
            runCatching { ContextCompat.startForegroundService(context, intent) }
                .onFailure { Timber.w(it, "stop floating fallback failed") }
        }
        // Both callbacks touch views, and this function can be reached from a binder thread
        // (provider death / onError). Post them together instead of invoking voiceFinished
        // inline on whatever thread we happen to be on.
        ContextCompat.getMainExecutor(appContext).execute {
            if (sessionGeneration != generation) return@execute
            sessionEndedCallback?.invoke()
            voiceFinishedCallback?.invoke()
        }
    }
}
