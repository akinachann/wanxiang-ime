/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.core

import android.content.ComponentCallbacks2
import android.content.Context
import android.content.res.Configuration
import android.os.Build
import android.os.SystemClock
import android.widget.Toast
import androidx.annotation.Keep
import androidx.annotation.StringRes
import androidx.tracing.trace
import kotlinx.coroutines.*
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.asSharedFlow
import org.fcitx.directrime.Native
import org.fcitx.directrime.Snapshot
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.BuildConfig
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.core.data.DataManager
import org.fcitx.fcitx5.android.core.engine.RimeEngineStore
import org.fcitx.fcitx5.android.data.WanxiangAdvancedFiles
import org.fcitx.fcitx5.android.data.BundledWanxiang
import org.fcitx.fcitx5.android.data.RimeProfileImportTransaction
import org.fcitx.fcitx5.android.data.RimeProfileUpdateInstaller
import org.fcitx.fcitx5.android.data.RimeResourceImports
import org.fcitx.fcitx5.android.data.RimeResourceCatalogCache
import org.fcitx.fcitx5.android.data.RimeUserDictionaryFiles
import org.fcitx.fcitx5.android.data.RimeUserDictionaryOperation
import org.fcitx.fcitx5.android.data.RimeUserDictionaryState
import org.fcitx.fcitx5.android.data.prefs.AppPrefs
import org.fcitx.fcitx5.android.data.prefs.ManagedPreference
import org.fcitx.fcitx5.android.utils.LogTag
import org.fcitx.fcitx5.android.utils.Logx
import timber.log.Timber
import java.io.File
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicLong

/** Original frontend contract implemented directly on librime's single owner thread. */
class DirectRimeBackend(context: Context) : InputEngine {
    private val context = FcitxApplication.getInstance().directBootAwareContext
    private val directBootMode = FcitxApplication.getInstance().isDirectBootMode
    private val owner = Executors.newSingleThreadExecutor { Thread(it, "rime-main") }.asCoroutineDispatcher()
    // Ready is published while the lifecycle lock is held. Resume waiting keys
    // through the owner queue, after the current callback publishes ReadyEvent.
    override val interactiveDispatcher: CoroutineDispatcher get() = owner
    private val interactivePriority = InteractiveThreadPriority()
    private val engineScope = CoroutineScope(SupervisorJob() + owner)
    private val codeChoiceSecondLayer = AppPrefs.getInstance().codeChoices.secondLayer
    @Keep
    private val codeChoiceSecondLayerListener = ManagedPreference.OnChangeListener<Boolean> { _, _ ->
        engineScope.launch {
            if (started && !maintenance &&
                Native.setCodeChoiceSecondLayer(codeChoiceSecondLayer.getValue())
            ) refreshPresentation()
        }
    }

    init {
        if (!directBootMode) codeChoiceSecondLayer.registerOnChangeListener(codeChoiceSecondLayerListener)
    }

    private val assetPrewarmer = DirectRimeAssetPrewarmer(this.context, engineScope)
    private var memoryCallbacksRegistered = false
    private val memoryCallbacks = object : ComponentCallbacks2 {
        override fun onConfigurationChanged(newConfig: Configuration) = Unit
        override fun onLowMemory() = dropOptionalPrewarm()
        override fun onTrimMemory(level: Int) {
            // Hiding the keyboard is not memory pressure. Preserve idle warmup.
            if (level == ComponentCallbacks2.TRIM_MEMORY_RUNNING_LOW ||
                level == ComponentCallbacks2.TRIM_MEMORY_RUNNING_CRITICAL ||
                level >= ComponentCallbacks2.TRIM_MEMORY_MODERATE) dropOptionalPrewarm()
        }
    }
    private fun dropOptionalPrewarm() {
        assetPrewarmer.inputStarted()
        engineScope.launch {
            if (started && !maintenance) Native.releasePrewarm()
        }
    }
    private fun registerMemoryCallbacks() {
        if (!memoryCallbacksRegistered && !directBootMode) {
            runCatching { context.registerComponentCallbacks(memoryCallbacks) }
                .onSuccess { memoryCallbacksRegistered = true }
                .onFailure { Timber.w(it, "Optional prewarm memory callback unavailable") }
        }
    }
    private fun unregisterMemoryCallbacks() {
        if (memoryCallbacksRegistered) {
            runCatching { context.unregisterComponentCallbacks(memoryCallbacks) }
            memoryCallbacksRegistered = false
        }
    }
    private val registry = FcitxLifecycleRegistry()
    override val lifecycle: FcitxLifecycle get() = registry
    override val isReady get() = registry.currentState == FcitxLifecycle.State.READY && started
    private val epoch = AtomicLong()
    private val resourceRevision = AtomicLong()
    private val resourceCatalog = RimeResourceCatalogCache()
    // Owned by rime-main. One immutable generation with two independently prepared
    // caches. Only the runtime values in a completed Settings snapshot can be edited.
    private data class DeployedSettings(
        val selection: String,
        val runtime: MutableMap<String, Result<List<RimeRuntimeSetting>>>,
    )
    private data class DeploymentCache(
        val key: RimeResourceCatalogCache.Key,
        val settings: Deferred<DeployedSettings>,
        val catalog: Deferred<String>,
    )
    private var deployedCache: DeploymentCache? = null
    private var configurationChanged = false
    private val schemeRevision = MutableStateFlow(0L)
    override val schemeConfigurationRevision = schemeRevision.asStateFlow()
    private val deploymentFallback = MutableStateFlow(false)
    override val deploymentInputFallback = deploymentFallback.asStateFlow()
    private val bindingLock = Any()
    private val keyGate = InputKeyGate()
    private data class Binding(val generation: Long, val program: String, val flags: CapabilityFlags, val needsRime: Boolean)
    @Volatile private var binding: Binding? = null
    override val inputSession get() = epoch.get()
    override fun invalidateInputSession(): Long {
        val generation = synchronized(bindingLock) {
            epoch.incrementAndGet().also { binding = null; keyGate.invalidate(it) }
        }
        return generation
    }
    override fun prepareInputSession(generation: Long, program: String, flags: CapabilityFlags, needsRime: Boolean) {
        synchronized(bindingLock) {
            if (generation != inputSession) return
            // A ReadyEvent can re-apply TYPE_NULL metadata after the first real
            // key promoted this binding. Demand is monotonic within an editor
            // generation; only invalidating that generation may revoke it.
            val requested = needsRime || binding?.let { it.generation == generation && it.needsRime } == true
            val next = Binding(generation, program, flags, requested)
            if (next != binding) { binding = next; keyGate.prepare(generation, requested) }
        }
    }
    override fun requireInputSession(generation: Long): Boolean = synchronized(bindingLock) {
        val previous = binding ?: return false
        if (generation != inputSession || previous.generation != generation || previous.needsRime) return false
        binding = previous.copy(needsRime = true)
        keyGate.prepare(generation, true)
        true
    }
    override fun onKeyboardTouchStarted() {
        if (!directBootMode) assetPrewarmer.inputStarted()
    }
    override fun captureInputKey(): InputKeyGate.Ticket? {
        assetPrewarmer.inputStarted()
        return keyGate.capture { reason ->
            Logx.w(LogTag.RimeInputQueue, "key_rejected generation=$inputSession reason=$reason")
        }
    }
    override fun canDeliverInputKey(ticket: InputKeyGate.Ticket): Boolean {
        val deliver = keyGate.canDeliver(ticket)
        if (ticket.waitedForBinding) Logx.i(LogTag.RimeInputQueue,
            "binding_key generation=${ticket.generation} wait_ms=${(System.nanoTime() - ticket.capturedNanos) / 1_000_000} delivered=$deliver")
        return deliver
    }
    override fun releaseInputKey(ticket: InputKeyGate.Ticket) = keyGate.release(ticket)
    private val events = InputEventQueue()
    private val flow = MutableSharedFlow<FcitxEvent<*>>(extraBufferCapacity = 64)
    override val eventFlow = flow.asSharedFlow()
    private val config = DirectRimeConfig(this.context)
    private val engineRepository by lazy { RimeEngineStore.repository(this.context) }
    private val profileOperations by lazy {
        DirectRimeProfileOperations(config, { engineRepository }, ::stopNativeForRestart, ::restartNative)
    }
    private val engineOperations = DirectRimeEngineOperations(
        this.context, directBootMode, config, { engineRepository }, { shared }, BuildConfig.VERSION_NAME,
        object : DirectRimeEngineOperations.Owner {
            override var started: Boolean
                get() = this@DirectRimeBackend.started
                set(value) { this@DirectRimeBackend.started = value }
            override fun clearSnapshot() { snapshot = null }
            override fun clearStartupError() { startupError = "" }
            override fun refreshSchemas() = this@DirectRimeBackend.refreshSchemas()
            override fun resetSlotPresentationCaches() = this@DirectRimeBackend.resetEngineSlotPresentationCaches()
            override fun onWorkspaceChanging() = markConfigurationChanged()
        },
    )
    @Volatile private var started = false
    @Volatile private var snapshot: Snapshot? = null
    private var program = ""
    private var activeUid = -1
    private var flags = CapabilityFlags.DefaultFlags
    private var appliedNoLearning: Boolean? = null
    private var appliedEditorContext: InputEditorContext? = null
    private var bindingKeys = 0
    private var bindingSelections = 0
    private var pagingMode = 1
    @Volatile private var schemas = emptyList<RimeSchema>()
    override val rimeSchemasCached get() = if (started && !maintenance) schemas else emptyList()
    private var optionRows = emptyList<List<String>>()
    private var optionsRevision = Long.MIN_VALUE
    override val candidateActionContext get() = CandidateActionContext(inputSession, publicationState.candidateVersion)
    override val candidateTabActionContext get() = snapshot?.let {
        CandidateTabActionContext(it.generation, it.tabsRevision)
    } ?: CandidateTabActionContext(inputSession, 0)
    private val forwardedKeys = mutableSetOf<Pair<Int, Int>>()
    private var startupError = ""
    private val inputMethodEntryCache = DirectRimeInputMethodEntryCache()
    private val publicationState = DirectRimePublicationState(
        entry(null), ::buildStatusActions, SystemClock::elapsedRealtimeNanos,
    )
    private val statusHints = DirectRimeStatusHintScheduler(
        engineScope, SystemClock::uptimeMillis, { started && it == inputSession },
        { generation ->
            val batch = publicationState.expireStatusHint(generation)
            if (batch.isNotEmpty()) events.offer(batch)
        },
    )
    @Volatile private var maintenance = false
    private val maintenanceCoordinator = DirectRimeMaintenanceCoordinator(
        object : DirectRimeMaintenanceCoordinator.Owner<Binding> {
            override val started get() = this@DirectRimeBackend.started
            override val inputSession get() = this@DirectRimeBackend.inputSession
            override fun enterMaintenance(): Pair<Long, Binding?> {
                maintenance = true
                assetPrewarmer.invalidate()
                keyGate.block()
                return synchronized(bindingLock) {
                    val previous = binding
                    val next = epoch.incrementAndGet()
                    binding = null
                    keyGate.invalidate(next)
                    deploymentFallback.value = true
                    next to previous
                }
            }
            override fun leaveMaintenance() {
                try {
                    if (configurationChanged) refreshDeploymentSettings()
                } finally {
                    configurationChanged = false
                    maintenance = false
                    keyGate.running(started)
                    finishDeploymentFallback()
                    schemeRevision.value = resourceRevision.get()
                    engineScope.launch { requestAssetPrewarm() }
                }
            }
            override suspend fun <T> onOwner(operation: () -> T) = this@DirectRimeBackend.onOwner(operation)
            override fun clearBinding(generation: Long) = this@DirectRimeBackend.clearBinding(generation)
            override fun publishMaintenanceStatus(generation: Long) {
                publicationState.clearStatusActions()
                events.offer(listOf(FcitxEvent.StatusAreaEvent(
                    FcitxEvent.StatusAreaEvent.Data(statusAreaActionsCached, inputMethodEntryCached)
                ).apply { inputSession = generation }))
            }
            override fun showUnavailable(message: String) = this@DirectRimeBackend.showUnavailable(message)
            override fun refreshSchemas() = this@DirectRimeBackend.refreshSchemas()
            override fun completeActivation() = engineOperations.completeMaintenanceActivation()
            override fun failActivation(error: Exception) = engineOperations.failMaintenanceActivation(error)
            override fun hasUsableBinding(generation: Long) = this@DirectRimeBackend.hasUsableBinding(generation)
            override fun currentBinding(generation: Long) = synchronized(bindingLock) {
                binding?.takeIf { it.generation == generation }
            }
            override fun prepareBinding(generation: Long, previous: Binding) = prepareInputSession(
                generation, previous.program, previous.flags, previous.needsRime,
            )
            override fun beginBinding(generation: Long) = begin(generation)
        },
    )
    private val interactionTargets = DirectRimeInteractionTargets(
        object : DirectRimeInteractionTargets.Owner {
            override val acceptsInput get() = this@DirectRimeBackend.acceptsInput
            override val inputSession get() = this@DirectRimeBackend.inputSession
            override val snapshot get() = this@DirectRimeBackend.snapshot
            override val candidateActionContext get() = this@DirectRimeBackend.candidateActionContext
            override val candidateTabActionContext get() = this@DirectRimeBackend.candidateTabActionContext
            override val started get() = this@DirectRimeBackend.started
            override val maintenance get() = this@DirectRimeBackend.maintenance
            override val candidateVersion get() = publicationState.candidateVersion
            override val preeditMode get() = config.preeditMode
            override val clientPreeditText get() = clientPreeditCached.toString()
            override fun rawInput(value: Snapshot) = Native.rawInput(value.generation, value.revision)
            override fun restoreClientCursor(generation: Long) {
                events.offer(listOf(FcitxEvent.ClientPreeditEvent(clientPreeditCached).apply { inputSession = generation }))
            }
            override fun moveRawCursor(target: Int) = act(9, target)?.ready == true
        },
    )
    override val acceptsInput get() = keyGate.canProcess()
    override val inputMethodEntryCached get() = publicationState.inputMethodEntryCached
    override val statusAreaActionsCached get() = publicationState.statusAreaActionsCached
    override val clientPreeditCached get() = publicationState.clientPreeditCached
    override val inputPanelCached get() = publicationState.inputPanelCached

    init {
        // Emission is independent of the native owner. A slow UI never drops commits
        // and cannot deadlock the owner by requesting a candidate page while collecting.
        CoroutineScope(SupervisorJob() + Dispatchers.Default).launch {
            while (true) for (event in events.receive()) {
                InputDiagnostics.emitting(event)
                flow.emit(event)
            }
        }
    }

    private val runtime = EngineLifecycleController(
        scope = engineScope,
        registry = registry,
        onStarting = {
            keyGate.starting()
            deploymentFallback.value = true
            showUnavailable("正在准备中州韵…")
        },
        initialize = {
            // EngineLifecycleController may start this Backend more than once. Never attribute an
            // assets/config failure in this run to the prior run's external selection or guard.
            engineOperations.resetStartupState()
            assetPrewarmer.invalidate()
            try {
                startupStage("assets") { DataManager.sync() }
                showUnavailable("正在准备方案文件…")
                val bundledInstalled = startupStage("config") { config.load(installBundled = !directBootMode) }
                startupStage("engine-selection") { engineOperations.configureSelectedEngine() }
                showUnavailable(if (bundledInstalled) "正在首次部署…" else "正在启动中州韵…")
                val usable = startupStage("native") {
                    Native.start(shared.absolutePath, config.user.absolutePath, BuildConfig.VERSION_NAME,
                        fullCheck = bundledInstalled || engineOperations.newActivation || WanxiangAdvancedFiles.needsDeploymentRepair(config.user),
                        minLogLevel = DirectRimeEngineLog.minLevel(),
                        keepFailedWorkspace = !directBootMode && engineOperations.activeSelection.kind ==
                            org.fcitx.fcitx5.android.core.engine.RimeEngineKind.BUILTIN)
                }
                started = true
                registerMemoryCallbacks()
                startupError = if (usable) "" else "方案部署失败，请查看实时日志，修正配置后重新部署"
                refreshSchemas()
                engineOperations.startupSucceeded()
                if (!usable) showUnavailable(startupError)
            } catch (e: Exception) {
                engineOperations.startupFailed(e)
                startupError = e.message ?: "引擎启动失败"
                Timber.e(e, "Direct Rime startup failed")
                showUnavailable(startupError)
            }
        },
        onReady = {
            keyGate.running(started)
        },
        afterReady = {
            refreshDeploymentSettings()
            configurationChanged = false
            schemeRevision.value = resourceRevision.get()
            // A successful native start must retire the preparation panel even without an editor.
            if (started && startupError.isEmpty()) showUnavailable("")
            events.offer(listOf(FcitxEvent.ReadyEvent()))
            engineScope.launch {
                if (started && startupError.isEmpty() && registry.currentState == FcitxLifecycle.State.READY) {
                    showDeploymentWarning()
                    requestAssetPrewarm()
                    val generation = inputSession
                    if (binding?.let { it.generation == generation && it.needsRime } == true &&
                        !hasUsableBinding(generation)
                    ) begin(generation)
                    finishDeploymentFallback()
                }
                if (Build.VERSION.SDK_INT >= 34 && started) SubtypeManager.syncWith(enabledIme())
            }
        },
        onStopping = {
            assetPrewarmer.invalidate()
            invalidateInputSession()
            keyGate.stop()
            deploymentFallback.value = false
        },
        finalize = {
            cancelDeploymentCaches()
            deployedCache = null
            unregisterMemoryCallbacks()
            statusHints.clear()
            try { if (started) Native.stop() }
            finally {
                started = false
                snapshot = null
                // Wake readers of a cancelled generation even if the engine stops
                // instead of immediately completing another deployment.
                schemeRevision.value = resourceRevision.incrementAndGet()
            }
        },
    )

    override fun start() = runtime.start()
    override fun requestStop() {
        val shutdown = runtime.stopAsync()
        engineScope.launch {
            try { shutdown.await() }
            catch (e: Exception) { Timber.e(e, "Direct Rime shutdown failed") }
        }
    }

    // Backup/restore callers need a completed close before touching Rime's files.
    override fun stop() { runBlocking { runtime.stopAsync().await() } }

    private val shared get() = File(DataManager.dataDir, "usr/share/rime-data")
    private inline fun <T> startupStage(name: String, crossinline block: () -> T): T {
        val start = SystemClock.elapsedRealtime()
        Logx.i(LogTag.RimeLifecycle, "startup phase=$name begin")
        return try { trace("rime.direct.startup.$name") { block() } }
        finally { Logx.i(LogTag.RimeLifecycle, "startup phase=$name duration_ms=${SystemClock.elapsedRealtime() - start}") }
    }
    private suspend fun <T> onOwner(block: () -> T): T = withContext(owner) { block() }
    private fun nativeTiming(values: LongArray = Native.operationTiming()): String =
        "core_us=${values[0] / 1000} read_commit_us=${values[1] / 1000} read_context_us=${values[2] / 1000} read_status_us=${values[3] / 1000} input_tabs_us=${values[4] / 1000} core_cpu_us=${if (values[5] < 0) -1 else values[5] / 1000} core_minflt=${values[6]} core_majflt=${values[7]} core_nvcsw=${values[8]} core_nivcsw=${values[9]} io_open_us=${values[10] / 1000} io_read_us=${values[11] / 1000} io_write_us=${values[12] / 1000} io_sync_us=${values[13] / 1000} io_stat_us=${values[14] / 1000} io_calls=${values[15]} input_priority=${interactivePriority.lastPriority}"
    private fun refreshSchemas() {
        schemas = Native.schemaEntries().toList().chunked(2).map { (id, name) -> RimeSchema(id, name) }
    }
    /**
     * Password fields are a direct-input editor unless the user explicitly allows the input
     * method there (see [allowImeInPasswordFields]); learning, statistics and asset prewarm
     * stay excluded by [CapabilityFlag.PasswordOrSensitive] either way.
     */
    private fun allowImeInPasswordFields(): Boolean =
        AppPrefs.isInitialized() && AppPrefs.getInstance().keyboard.allowImeInPasswordFields.getValue()

    private fun passwordBlocksIme(): Boolean =
        flags.flags and CapabilityFlag.Password.flag != 0UL && !allowImeInPasswordFields()

    private fun forwardsKeysDirectly(): Boolean = directBootMode ||
        flags.flags and CapabilityFlag.Disable.flag != 0UL || passwordBlocksIme()

    private fun bindingUsable(value: Snapshot): Boolean = value.ready ||
        // No Chinese schema is expected before first unlock. Direct input still needs the
        // same generation/ticket/maintenance fences, but does not need a native session.
        (value.gate == 2 && forwardsKeysDirectly())

    private fun hasUsableBinding(generation: Long): Boolean =
        snapshot?.let { it.generation == generation && bindingUsable(it) } == true

    private fun finishDeploymentFallback() {
        if (!deploymentFallback.value) return
        synchronized(bindingLock) {
            if (!maintenance && isReady && keyGate.canProcess()) deploymentFallback.value = false
        }
    }

    private fun begin(generation: Long) {
        if (!started || generation != inputSession) return
        val request = binding?.takeIf { it.generation == generation }
        if (request?.needsRime == false) { clearBinding(generation); return }
        if (request == null) prepareInputSession(generation, program, flags, true)
        val target = binding?.takeIf { it.generation == generation } ?: return
        program = target.program
        flags = target.flags
        val startedAt = SystemClock.elapsedRealtime()
        val noLearning = directBootMode || flags.flags and CapabilityFlag.PasswordOrSensitive.flag != 0UL
        appliedEditorContext = null
        // Native binding restores Rime's schema/options and can do synchronous I/O.
        // Keep it and the first status read at interactive priority, including failure paths.
        val details = interactivePriority.run {
            Native.setCodeChoiceSecondLayer(codeChoiceSecondLayer.getValue())
            val before = Native.sessionStats()
            val beginAt = SystemClock.elapsedRealtimeNanos()
            val result = Native.beginInput(generation, program, noLearning)
            val beginDone = SystemClock.elapsedRealtimeNanos()
            val beginTiming = if (BuildConfig.INPUT_DIAGNOSTICS) Native.operationTiming() else null
            // Rime already applies saved options, schema resets and its schema-selection
            // policy. Replaying an earlier editor's snapshot would override that result.
            if (result.ready) appliedNoLearning = noLearning
            val publishAt = SystemClock.elapsedRealtimeNanos()
            publish(result)
            bindingKeys = 0
            bindingSelections = 0
            val usable = bindingUsable(result)
            keyGate.resolve(generation, usable)
            if (usable) finishDeploymentFallback()
            val publishDone = SystemClock.elapsedRealtimeNanos()
            val after = Native.sessionStats()
            // A few clocks/counters per binding remain enabled in ordinary builds. Per-key
            // CPU/fault/I/O instrumentation is still restricted to INPUT_DIAGNOSTICS builds.
            "ready=${result.ready} usable=$usable direct=${forwardsKeysDirectly()} no_learning=$noLearning" +
                " created=${after[0] - before[0]} reused=${after[1] - before[1]}" +
                " native_begin_us=${(beginDone - beginAt) / 1000}" +
                " publish_us=${(publishDone - publishAt) / 1000}" +
                if (beginTiming != null) " ${nativeTiming(beginTiming)}" else ""
        }
        Logx.i(LogTag.RimeLifecycle, "bind generation=$generation duration_ms=${SystemClock.elapsedRealtime() - startedAt} $details")
    }
    override suspend fun startInputSession(generation: Long, program: String) = onOwner {
        if (generation != inputSession) return@onOwner
        if (binding?.generation != generation) prepareInputSession(generation, program, flags, true)
        if (hasUsableBinding(generation) && binding?.needsRime == true) {
            keyGate.resolve(generation, true)
            finishDeploymentFallback()
            return@onOwner
        }
        forwardedKeys.clear()
        begin(generation)
    }
    private fun clearBinding(generation: Long) {
        snapshot?.let { if (started) Native.end(it.generation) }
        snapshot = null
        appliedNoLearning = null
        appliedEditorContext = null
        forwardedKeys.clear()
        statusHints.clear()
        val batch = publicationState.clearBinding(generation)
        keyGate.resolve(generation, false)
        events.offer(batch)
        Logx.i(LogTag.RimeLifecycle, "binding_inactive generation=$generation native_create=false")
    }
    private fun act(action: Int, index: Int = 0, value: String = "", forceCandidates: Boolean = false,
                    statisticsSource: InputStatisticsSource? = null): Snapshot? {
        val previous = snapshot ?: return null
        if (!started || maintenance || previous.generation != inputSession) return null
        val collectStatistics = shouldCollectStatistics(statisticsSource, previous)
        val wallTime = if (collectStatistics) System.currentTimeMillis() else 0L
        val monotonicTime = if (collectStatistics) SystemClock.elapsedRealtime() else 0L
        return interactivePriority.run {
            Native.action(previous.generation, previous.revision, action, index, value, collectStatistics).also {
                val statistics = if (collectStatistics) statisticsFromResult(statisticsSource!!, previous, it, wallTime, monotonicTime) else null
                publish(it, forceCandidates = forceCandidates, statistics = statistics)
            }
        }
    }

    private fun shouldCollectStatistics(source: InputStatisticsSource?, previous: Snapshot?): Boolean {
        if (source == null || previous == null || !previous.ready || directBootMode || forwardsKeysDirectly() ||
            source.generation != inputSession || previous.generation != inputSession ||
            flags.flags and CapabilityFlag.PasswordOrSensitive.flag != 0UL) return false
        return try { source.stillEnabled() } catch (_: Exception) { false }
    }

    private fun statisticsFromResult(source: InputStatisticsSource, previous: Snapshot, result: Snapshot,
                                     wallTime: Long, monotonicTime: Long): InputOperationStatistics? {
        if (result.rawInputLength < 0) return null
        return InputOperationStatistics(source.epoch, previous.schema, previous.schemaName,
            result.rawInputLength + 1, result.inputWasCommand, result.preedit.isNotEmpty(), wallTime, monotonicTime)
    }
    private fun publish(value: Snapshot, release: Boolean = false, forceCandidates: Boolean = false,
                        statistics: InputOperationStatistics? = null, statisticsKey: Int? = null) {
        if (value.generation != inputSession || value.gate == 3) return
        val previous = snapshot
        snapshot = value
        val directInput = forwardsKeysDirectly()
        // Keep the new revision for subsequent selection, but avoid repacking unchanged UI arrays.
        // A handled release can invalidate lazy candidate tails even if the visible page is equal.
        if (release && value.isUnchangedRelease(previous)) return
        val newSession = publicationState.isNewSession(value.generation)
        val modeChanged = !newSession && previous?.ready == true && value.ready &&
            (previous.schema != value.schema || previous.ascii != value.ascii)
        if (modeChanged && !directInput) {
            statusHints.show(value.generation, if (previous!!.schema != value.schema) value.schemaName.ifEmpty { value.schema } else
                context.getString(if (value.ascii) R.string.direct_rime_ascii_mode else R.string.direct_rime_chinese_mode))
        } else if (newSession || !value.ready || value.preedit.isNotEmpty() || value.commit.isNotEmpty()) {
            statusHints.clear()
        }
        val optionsChanged = value.ready && value.optionsRevision != optionsRevision
        if (value.ready) {
            if (optionsChanged) {
                optionRows = Native.options().toList().chunked(4)
                optionsRevision = value.optionsRevision
            }
        }
        val client = DirectRimePresentation.clientPreedit(value, config.preeditMode)
        val panel = DirectRimePresentation.inputPanel(
            value,
            config.preeditMode,
            directInput,
            bindingUsable(value),
            statusHints.text,
            startupError,
            statusHints.id,
        )
        val batch = publicationState.buildBatch(
            value, previous, client, panel, entry(value), pagingMode, optionsChanged,
            forceCandidates, statistics, statisticsKey,
        )
        if (batch.isNotEmpty()) events.offer(batch)
    }

    // Non-blocking feedback: partial deployment must not hide usable candidates
    // or be mistaken for full success by the user.
    private fun showDeploymentWarning() {
        if (!started || directBootMode || !Native.deploymentDegraded()) return
        engineScope.launch(Dispatchers.Main) {
            Toast.makeText(context, R.string.rime_deployment_partial, Toast.LENGTH_LONG).show()
        }
    }

    private fun requestAssetPrewarm() {
        if (directBootMode) return
        assetPrewarmer.request(target = { cancelled ->
            // If an editor is already waiting, prioritize its real session. Native
            // preparation is owner-serialized; file page reads run on background IO.
            if (!started || maintenance || binding?.needsRime == true ||
                snapshot?.ready == true ||
                flags.flags and CapabilityFlag.PasswordOrSensitive.flag != 0UL) null
            else DirectRimeAssetPrewarmer.Assets(
                config.user, shared, Native.prewarmAssets(codeChoices = true, cancelled = cancelled)
            )
        }, release = {
            if (started && !maintenance) Native.releasePrewarm()
        })
    }

    private fun buildStatusActions(value: Snapshot): Array<Action> = DirectRimeStatusMenu.build(
        DirectRimeStatusMenu.State(value.schema, value.schemaName, value.ascii),
        schemas,
        optionRows,
        DirectRimeStatusMenu.Labels(
            context.getString(R.string.direct_rime_ascii_mode),
            context.getString(R.string.direct_rime_chinese_mode),
        ),
    )

    override suspend fun statusHintPresented(hintId: Long, frameUptimeMillis: Long) {
        onOwner { statusHints.presented(hintId, frameUptimeMillis) }
    }
    private fun entry(value: Snapshot?): InputMethodEntry {
        val ascii = value?.ascii == true || forwardsKeysDirectly()
        return inputMethodEntryCache.get(ascii, value?.schema.orEmpty(), value?.schemaName.orEmpty(),
            context.getString(R.string.direct_rime_ime_name))
    }
    private fun showUnavailable(message: String) {
        events.offer(publicationState.showUnavailable(message))
    }

    override suspend fun sendKey(sym: Int, states: UInt, code: Int, up: Boolean, timestamp: Int) {
        assetPrewarmer.inputStarted()
        val expected = inputSession
        // Rime can commit on a release too (for example a schema's release binding).
        // Only DOWN produces a key counter, but either half may carry commit metadata.
        val statisticsSource = currentCoroutineContext()[InputStatisticsSource]
        val editorContext = currentCoroutineContext()[InputEditorContext]
        val diagnosticTask = if (BuildConfig.INPUT_DIAGNOSTICS)
            currentCoroutineContext()[InputDiagnostics.ServiceTask] else null
        if (maintenance) return
        val queuedAt = if (BuildConfig.INPUT_DIAGNOSTICS) SystemClock.elapsedRealtimeNanos() else 0L
        events.awaitCapacity()
        val admittedAt = if (BuildConfig.INPUT_DIAGNOSTICS) SystemClock.elapsedRealtimeNanos() else 0L
        onOwner {
            if (expected != inputSession || maintenance || !started) return@onOwner
            val ownerAt = if (BuildConfig.INPUT_DIAGNOSTICS) SystemClock.elapsedRealtimeNanos() else 0L
            val bypass = forwardsKeysDirectly()
            if (!up) statusHints.clear()
            val previous = snapshot
            val collectStatistics = !bypass && shouldCollectStatistics(statisticsSource, previous)
            val wallTime = if (collectStatistics) System.currentTimeMillis() else 0L
            val monotonicTime = if (collectStatistics) SystemClock.elapsedRealtime() else 0L
            val result = if (bypass) null else interactivePriority.run {
                if (editorContext != null && editorContext.generation == expected &&
                    appliedEditorContext !== editorContext) {
                    val privateEditor = directBootMode ||
                        flags.flags and CapabilityFlag.PasswordOrSensitive.flag != 0UL
                    if (Native.setEditorContext(
                            expected, editorContext.id,
                            editorContext.before.takeUnless { privateEditor },
                            editorContext.after.takeUnless { privateEditor },
                            editorContext.selection.ordinal,
                        )) {
                        appliedEditorContext = editorContext
                    }
                }
                Native.key(expected, sym, states.toInt(), up, collectStatistics)
            }
            val nativeAt = if (BuildConfig.INPUT_DIAGNOSTICS) SystemClock.elapsedRealtimeNanos() else 0L
            if (result != null) {
                val statistics = if (collectStatistics) statisticsFromResult(statisticsSource!!, previous!!, result, wallTime, monotonicTime) else null
                publish(result, release = up, statistics = statistics, statisticsKey = if (up) null else sym)
            }
            if (!up && result?.ready == true) {
                bindingKeys++
                if (BuildConfig.INPUT_DIAGNOSTICS && (bindingKeys <= 3 || nativeAt - queuedAt >= 100_000_000L))
                    Logx.i(LogTag.RimeInputTiming, "key generation=$expected ordinal=$bindingKeys service_task=${diagnosticTask?.id ?: 0} service_category=${diagnosticTask?.category ?: "none"} admission_wait_us=${(admittedAt - queuedAt) / 1000} owner_wait_us=${(ownerAt - admittedAt) / 1000} native_us=${(nativeAt - ownerAt) / 1000} publish_us=${(SystemClock.elapsedRealtimeNanos() - nativeAt) / 1000} ${nativeTiming()}")
            }
            val keyId = sym to code
            val forward = if (up) forwardedKeys.remove(keyId) else
                (bypass || (result?.ready == true && !result.handled)).also { if (it) forwardedKeys.add(keyId) }
            if (forward) {
                // Preserve hardware down/up pairing and the frontend's virtual key fallback.
                val unicode = KeySym(sym).editorUnicode
                val event = FcitxEvent.KeyEvent(FcitxEvent.KeyEvent.Data(KeySym(sym), KeyStates(states), unicode, up, timestamp))
                event.inputSession = expected
                events.offer(listOf(event))
            }
        }
    }
    override suspend fun sendKey(c: Char, states: UInt, code: Int, up: Boolean, timestamp: Int) =
        sendKey(KeyCodec.fromUnicode(c.code), states, code, up, timestamp)
    override suspend fun sendKey(key: String, states: UInt, code: Int, up: Boolean, timestamp: Int) {
        val parsed = Key.parse(key)
        sendKey(parsed.sym, states or parsed.states.toUInt(), code, up, timestamp)
    }
    override suspend fun sendKey(sym: KeySym, states: KeyStates, code: Int, up: Boolean, timestamp: Int) = sendKey(sym.sym, states.states, code, up, timestamp)
    private suspend fun performAction(
        action: Int,
        index: Int,
        candidateContext: CandidateActionContext? = null,
        tabContext: CandidateTabActionContext? = null,
        /** Resolved on the owner only after the target was revalidated; null rejects the action. */
        value: (() -> String?)? = null,
    ): Snapshot? {
        val expected = snapshot ?: return null
        val statisticsSource = if (action == 1 || action == 11) currentCoroutineContext()[InputStatisticsSource] else null
        val diagnosticTask = if (BuildConfig.INPUT_DIAGNOSTICS)
            currentCoroutineContext()[InputDiagnostics.ServiceTask] else null
        if (!interactionTargets.admitsAction(expected, candidateContext, tabContext)) return null
        val queuedAt = if (BuildConfig.INPUT_DIAGNOSTICS) SystemClock.elapsedRealtimeNanos() else 0L
        events.awaitCapacity()
        val admittedAt = if (BuildConfig.INPUT_DIAGNOSTICS) SystemClock.elapsedRealtimeNanos() else 0L
        return onOwner {
            if (!interactionTargets.actionStillCurrent(expected, candidateContext, tabContext)) {
                if (action == 1 || action == 11)
                    Logx.i(LogTag.RimeInputTiming, "select_rejected generation=${expected.generation} service_task=${diagnosticTask?.id ?: 0} reason=stale_snapshot")
                null
            } else {
                val argument = if (value == null) "" else value() ?: return@onOwner null
                val ownerAt = if (BuildConfig.INPUT_DIAGNOSTICS) SystemClock.elapsedRealtimeNanos() else 0L
                val result = act(action, index, argument, statisticsSource = statisticsSource)
                if (action == 1 || action == 11) {
                    bindingSelections++
                    if (BuildConfig.INPUT_DIAGNOSTICS && (bindingSelections <= 2 || SystemClock.elapsedRealtimeNanos() - ownerAt >= 100_000_000L))
                        Logx.i(LogTag.RimeInputTiming, "select generation=${expected.generation} ordinal=$bindingSelections service_task=${diagnosticTask?.id ?: 0} service_category=${diagnosticTask?.category ?: "none"} admission_wait_us=${(admittedAt - queuedAt) / 1000} owner_wait_us=${(ownerAt - admittedAt) / 1000} native_publish_us=${(SystemClock.elapsedRealtimeNanos() - ownerAt) / 1000} ${nativeTiming()}")
                }
                result
            }
        }
    }
    override suspend fun select(idx: Int) = idx >= 0 && performAction(if (pagingMode == 0) 11 else 1, idx)?.ready == true
    override suspend fun selectGlobal(idx: Int) = idx >= 0 && performAction(11, idx)?.ready == true
    override suspend fun selectCandidateIfCurrent(idx: Int, global: Boolean, expected: CandidateActionContext) =
        idx >= 0 && performAction(if (global) 11 else 1, idx, expected)?.ready == true
    override suspend fun isEmpty() = onOwner { snapshot?.preedit.isNullOrEmpty() }
    override suspend fun reset() { onOwner { act(0) } }
    override suspend fun moveCursor(position: Int) { onOwner { interactionTargets.moveCursor(position, inputSession, null) } }
    override suspend fun moveCursorIfCurrent(position: Int, expectedSession: Long, expectedPreedit: String) =
        onOwner { interactionTargets.moveCursor(position, expectedSession, expectedPreedit) }
    override suspend fun getCandidates(offset: Int, limit: Int): Array<CandidateWord> {
        val expected = snapshot ?: return emptyArray()
        // Snapshot revisions also advance on unhandled key-up. Only cancel a
        // page when a candidate invalidation was actually published, otherwise
        // Paging would lose its load without receiving a replacement refresh.
        val expectedVersion = publicationState.candidateVersion
        val selectionContext = CandidateActionContext(expected.generation, expectedVersion)
        val count = limit.coerceIn(1, 256)
        if (offset < 0 || offset > Int.MAX_VALUE - count) return emptyArray()
        return readCandidatePage(offset, count) { start, size ->
            onOwner {
                if (!interactionTargets.candidatePageStillCurrent(expected, expectedVersion)) return@onOwner null
                trace("rime.direct.candidate_batch") {
                    Native.candidates(expected.generation, start, size).toList().chunked(2)
                        .mapIndexed { index, word ->
                            CandidateWord("", word[0], word[1]).apply {
                                selectionTarget = CandidateSelectionTarget(selectionContext, start + index, global = true)
                            }
                        }
                }
            }
        }.toTypedArray()
    }
    override suspend fun getCandidateActions(
        idx: Int, global: Boolean, expected: CandidateActionContext
    ): Array<CandidateAction> {
        if (idx < 0) return emptyArray()
        val mask = onOwner {
            val current = snapshot ?: return@onOwner 0
            if (!started || maintenance || !current.ready ||
                !interactionTargets.actionStillCurrent(current, expected, null)) return@onOwner 0
            Native.candidateEditMask(current.generation, current.revision, idx, global)
        }
        return DirectRimeCandidateSequence.actions(mask).toTypedArray()
    }
    override suspend fun triggerCandidateAction(idx: Int, actionIdx: Int) { candidateAction(idx, actionIdx, false, null) }
    override suspend fun triggerGlobalCandidateAction(idx: Int, actionIdx: Int) { candidateAction(idx, actionIdx, true, null) }
    override suspend fun triggerCandidateActionIfCurrent(
        idx: Int, actionIdx: Int, global: Boolean, expected: CandidateActionContext
    ): Boolean = candidateAction(idx, actionIdx, global, expected)

    private suspend fun candidateAction(
        idx: Int, actionIdx: Int, global: Boolean, expected: CandidateActionContext?
    ): Boolean {
        if (idx < 0) return false
        val operation = DirectRimeCandidateSequence.operation(actionIdx) ?: return false
        return performAction(if (global) 15 else 14, idx, expected, value = {
            operation.action
        })?.let { it.ready && it.handled } == true
    }

    override suspend fun selectRimeSchema(schemaId: String, expectedInputSession: Long): Boolean = onOwner {
        if (inputSession != expectedInputSession || !started || maintenance ||
            schemas.none { it.id == schemaId }
        ) return@onOwner false
        demandSessionForAction()
        act(3, value = schemaId)?.let { it.ready && it.handled && it.schema == schemaId } == true
    }
    override suspend fun setCandidatePagingMode(mode: Int) { onOwner { pagingMode = mode; refreshPresentation(forceCandidates = true) } }
    private fun refreshPresentation(forceCandidates: Boolean = false) {
        // Read fresh output; never move raw input or replay a commit-bearing cached snapshot.
        act(13, forceCandidates = forceCandidates)
    }
    override suspend fun offsetCandidatePage(delta: Int) { onOwner { repeat(kotlin.math.abs(delta).coerceAtMost(100)) { act(2, delta) } } }
    override suspend fun triggerCandidateListTabAction(id: Int) {
        if (id >= 0) performAction(4, id)
    }
    override suspend fun triggerCandidateListTabActionIfCurrent(target: CandidateTabActionTarget): Boolean =
        target.id >= 0 &&
            performAction(4, target.id, tabContext = target.context)?.let { it.ready && it.handled } == true

    override suspend fun enabledIme() = arrayOf(inputMethodEntryCached)
    override suspend fun currentIme() = inputMethodEntryCached
    private fun demandSessionForAction() {
        if (binding?.generation == inputSession && binding?.needsRime == false && requireInputSession(inputSession))
            begin(inputSession)
    }
    override suspend fun toggleIme() { onOwner { demandSessionForAction(); act(6) } }
    override suspend fun activateIme(ime: String) {
        // Android can bind its manifest/default subtype before syncWith replaces it.
        // This edition has one IM; a stale keyboard-us subtype must not crash the service.
        if (ime != "rime") Timber.d("Ignoring an unavailable input method subtype")
    }
    override suspend fun activate(uid: Int, pkgName: String) { onOwner { activeUid = uid; program = pkgName } }
    override suspend fun deactivate(uid: Int) { onOwner { if (uid == activeUid) {
        synchronized(bindingLock) { binding = null }
        clearBinding(inputSession)
        activeUid = -1
    } } }
    override suspend fun focus(focus: Boolean) { onOwner {
        if (!focus) {
            val generation = inputSession
            synchronized(bindingLock) { if (binding?.generation == generation) binding = null }
            clearBinding(generation)
        } else if (!hasUsableBinding(inputSession)) {
            // A focus/show callback must not override an explicitly inactive
            // binding. Actual keys and schema/mode actions promote it first.
            if (binding?.generation == inputSession && binding?.needsRime == false) return@onOwner
            if (binding?.generation == inputSession && binding?.needsRime == true) begin(inputSession)
            else {
                val generation = invalidateInputSession()
                prepareInputSession(generation, program, flags, true)
                begin(generation)
            }
        }
    } }
    override suspend fun focusOutIn() = reset()
    override suspend fun setCapFlags(flags: CapabilityFlags) { onOwner {
        this.flags = flags
        val noLearning = directBootMode || flags.flags and CapabilityFlag.PasswordOrSensitive.flag != 0UL
        if (noLearning) {
            assetPrewarmer.inputStarted()
            if (started && !maintenance) Native.releasePrewarm()
        }
        if (snapshot?.ready == true && appliedNoLearning != noLearning) {
            if (act(8, if (noLearning) 1 else 0, "_no_learning")?.ready == true) appliedNoLearning = noLearning
        }
    } }
    override suspend fun statusArea() = statusAreaActionsCached
    override suspend fun activateAction(id: Int) {
        when {
            id == DirectRimeStatusMenu.DEPLOY_ID -> redeployRime()
            id == DirectRimeStatusMenu.SYNC_ID -> synchronizeAndReport()
            else -> onOwner {
                demandSessionForAction()
                when (val command = DirectRimeStatusMenu.resolveOwnerCommand(id, optionRows)) {
                    DirectRimeStatusMenu.OwnerCommand.ToggleMode -> act(6)
                    is DirectRimeStatusMenu.OwnerCommand.SetOptions -> {
                        // New core selects a radio group in one operation.
                        val changes = if (started && !maintenance && Native.schemaSwitchSelectionAvailable())
                            command.changes.takeLast(1) else command.changes
                        changes.forEach { change ->
                            act(8, if (change.enabled) 1 else 0, change.name)
                        }
                    }
                    null -> Unit
                }
            }
        }
    }

    override suspend fun supportsSchemaSwitchSelection(): Boolean = onOwner {
        started && !maintenance && Native.schemaSwitchSelectionAvailable()
    }

    override suspend fun setRimeOption(name: String, enabled: Boolean): Boolean = onOwner {
        demandSessionForAction()
        act(8, if (enabled) 1 else 0, name)?.ready == true
    }

    private suspend fun maintain(refreshAfterOperation: Boolean = true, operation: () -> Unit) =
        maintenanceCoordinator.run(refreshAfterOperation, operation = operation)
    override suspend fun redeployRime() = redeployRime(clean = false)

    private suspend fun redeployRime(clean: Boolean) {
        val degraded = maintenanceCoordinator.run(refreshAfterOperation = false) {
            // External targets retain their existing guarded restart and profile binding.
            val deployed = if (clean) {
                cleanCompiledAndRestart()
                true
            } else if (started && engineOperations.activeSelection.kind ==
                org.fcitx.fcitx5.android.core.engine.RimeEngineKind.BUILTIN
            ) {
                markConfigurationChanged()
                Native.deploy()
            } else {
                restartNative()
                true
            }
            refreshSchemas()
            check(deployed) { context.getString(R.string.rime_scheme_deploy_failed) }
            startupError = ""
            Native.deploymentDegraded()
        }
        if (degraded) reportMaintenanceResult(R.string.rime_deployment_partial, Toast.LENGTH_LONG)
        else reportMaintenanceResult(R.string.rime_deployment_succeeded)
    }

    /** Explicit clean deployment, never used by ordinary deploy/start/update. */
    private fun cleanCompiledAndRestart() {
        org.fcitx.fcitx5.android.daemon.FcitxDaemon.requireUserDataAvailable()
        require(!directBootMode) { "首次解锁前不能清空编译产物" }
        val profile = config.current
        val path = config.user.canonicalPath
        engineRepository.profileMutationLease().use {
            config.requireUpdateTarget(profile, path)
            stopNativeForRestart()
            try {
                // External engine restart may rebind its profile; never clear a different one.
                config.requireUpdateTarget(profile, path)
                DirectRimeMaintenanceFiles.clearCompiledResources(config.user, shared)
            } catch (error: Exception) {
                // A partially completed clear must not strand the stopped engine.
                try {
                    restartNative()
                    refreshSchemas()
                } catch (recovery: Exception) {
                    if (recovery !== error) error.addSuppressed(recovery)
                }
                throw error
            }
            restartNative()
        }
    }

    private suspend fun synchronize() = maintenanceCoordinator.run(synchronizing = true) {
        check(Native.sync()) { context.getString(R.string.rime_user_dictionary_sync_failed) }
    }

    private suspend fun synchronizeAndReport() {
        synchronize()
        reportMaintenanceResult(R.string.rime_user_dictionary_sync_succeeded)
    }

    private suspend fun reportMaintenanceResult(@StringRes message: Int, duration: Int = Toast.LENGTH_SHORT) {
        if (directBootMode) return
        withContext(Dispatchers.Main.immediate) { Toast.makeText(context, message, duration).show() }
    }

    /**
     * Apply the selection already committed by [RimeEngineRepository] without restarting Android.
     *
     * Native owns one stopped/started slot per engine identity. Keeping the previous slot stopped
     * until the target has completed its full deployment makes a recoverable load failure an
     * ordinary in-process rollback; the persisted activation guard still handles a native crash or
     * watchdog timeout on the next process start.
     */
    private suspend fun switchEngineVariant() = withContext(NonCancellable) {
        maintain(refreshAfterOperation = false) {
            engineOperations.switchVariantOnOwner()
            showDeploymentWarning()
        }
    }

    /** Native option revisions are local to an Engine slot and can collide across identities. */
    private fun resetEngineSlotPresentationCaches() {
        markConfigurationChanged()
        optionRows = emptyList()
        optionsRevision = Long.MIN_VALUE
        inputMethodEntryCache.clear()
        publicationState.clearStatusActions()
    }
    private fun stopNativeForRestart() {
        markConfigurationChanged()
        engineOperations.stopForRestart()
    }
    private fun restartNative() {
        markConfigurationChanged()
        engineOperations.restart()
        startupError = ""
    }

    override fun setLogRule(verbose: Boolean) {}
    override fun translate(str: String, domain: String) = str
    override fun getAddonReverseDependencies(addon: String) = emptyList<Pair<String, FcitxAPI.AddonDep>>()
    override suspend fun save() {
        // An unavailable engine must not prevent exporting existing user files.
        // When running, sync destroys native sessions and needs the maintenance gate.
        if (onOwner { started }) synchronize()
    }
    override suspend fun userDataSyncDirectory(): String? = onOwner {
        if (started && !directBootMode) Native.syncDir() else null
    }
    override suspend fun userDictionaryState() = onOwner {
        if (started && !directBootMode) readUserDictionaryState() else null
    }

    private fun readUserDictionaryState(): RimeUserDictionaryState {
        val workspace = config.user.canonicalFile
        return RimeUserDictionaryState(workspace, File(Native.syncDir()).canonicalFile,
            Native.syncId(), RimeUserDictionaryFiles.dictionaries(workspace))
    }

    private fun requireUserDictionaryState(expected: RimeUserDictionaryState): RimeUserDictionaryState {
        check(started && !directBootMode) { "Rime engine is unavailable" }
        val current = readUserDictionaryState()
        check(current.workspace == expected.workspace && current.syncRoot == expected.syncRoot &&
            current.syncId == expected.syncId) { "The Rime workspace or sync ID has changed" }
        return current
    }

    override suspend fun userDictionaryOperation(
        state: RimeUserDictionaryState,
        operation: RimeUserDictionaryOperation,
        dictionary: String,
        snapshot: String
    ): Int = maintenanceCoordinator.run(synchronizing = true) {
        check(dictionary in requireUserDictionaryState(state).dictionaries) { "User dictionary is unavailable" }
        if (operation != RimeUserDictionaryOperation.BACKUP)
            check(File(snapshot).name == RimeUserDictionaryFiles.snapshotName(dictionary)) {
                "Snapshot filename does not match the user dictionary"
            }
        Native.userDictionaryOperation(operation.nativeCode, dictionary, snapshot).also {
            check(it >= 0) { "Rime could not complete the user dictionary operation" }
        }
    }

    override suspend fun changeUserDictionarySyncId(state: RimeUserDictionaryState, replacement: String) =
        maintenanceCoordinator.run(synchronizing = true) {
            val current = requireUserDictionaryState(state)
            RimeUserDictionaryFiles.renameLocalDevice(current.syncRoot, current.syncId, replacement) {
                check(Native.changeSyncId(current.syncId, replacement)) { "Rime could not save the sync ID" }
            }
        }

    override suspend fun synchronizeUserDataAndGetDirectory(whenIdle: Boolean): String =
        if (whenIdle) {
            // Check admission and enter the maintenance gate on the native owner, with
            // no intervening input event that could start a fresh composition.
            withContext(owner) { synchronizeUserDictionaries(whenIdle = true) }
        } else {
            synchronizeUserDictionaries(whenIdle = false)
        }

    private suspend fun synchronizeUserDictionaries(whenIdle: Boolean): String =
        maintenanceCoordinator.run(synchronizing = true, checkAdmission = {
            if (whenIdle && !snapshot?.preedit.isNullOrEmpty()) throw RimeUserDataSyncDeferred()
        }) {
            check(started && !directBootMode) { "Rime engine is unavailable" }
            check(Native.sync()) { "用户词典同步失败" }
            Native.syncDir()
        }
    override suspend fun saveNonRimeState() {}
    override suspend fun getGlobalConfig() = getImConfig("rime")
    override suspend fun setGlobalConfig(config: RawConfig) = setImConfig("rime", config)
    override suspend fun getAddonConfig(addon: String) = getImConfig(addon)
    override suspend fun setAddonConfig(addon: String, config: RawConfig) = setImConfig(addon, config)
    override suspend fun getImConfig(key: String) = onOwner { config.describe() }
    override suspend fun setImConfig(key: String, config: RawConfig) { onOwner { this.config.setOptions(config); refreshPresentation() } }
    override suspend fun addons() = arrayOf(AddonInfo("rime", "Rime", "librime 直连引擎", AddonCategory.InputMethod, true, true, true, false))
    override suspend fun setAddonState(name: Array<String>, state: BooleanArray) { require(state.all { it }) { "Rime 引擎不可关闭" } }
    private fun cancelDeploymentCaches() {
        deployedCache?.let {
            it.settings.cancel()
            it.catalog.cancel()
        }
    }

    /** Called on the owner before native deployment or a workspace mutation starts. */
    private fun markConfigurationChanged() {
        if (configurationChanged) return
        configurationChanged = true
        cancelDeploymentCaches()
    }

    /** Install the generation at deployment completion, but do not wait for its UI
     * metadata. Native queries run in small owner-thread batches; filesystem scanning
     * runs on IO. Pages only await the tasks created here, never start another scan. */
    private fun refreshDeploymentSettings() {
        cancelDeploymentCaches()
        val revision = resourceRevision.incrementAndGet()
        deployedCache = null
        if (!started || directBootMode) return
        runCatching {
            val target = RimeResourceCatalogCache.Key(config.current, config.user.canonicalFile,
                shared.canonicalFile, revision)
            val ids = schemas.map { it.id }
            val settings = engineScope.async {
                // Let the maintenance caller return and the input queue run first.
                yield()
                val selection = runCatching { Native.schemaSelection() }
                    .onFailure { Timber.w(it, "Failed to cache deployed scheme selection") }.getOrDefault("")
                val settingsStartedAt = SystemClock.elapsedRealtime()
                val runtime = linkedMapOf<String, Result<List<RimeRuntimeSetting>>>()
                for (id in ids) {
                    yield()
                    runtime[id] = runCatching { loadRuntimeSettings(id, target.user.path, revision) }
                        .onFailure { Timber.w(it, "Failed to cache runtime settings for %s", id) }
                }
                ensureActive()
                Logx.i(LogTag.RimeLifecycle, "runtime_settings_cache revision=$revision schemas=${ids.size} duration_ms=${SystemClock.elapsedRealtime() - settingsStartedAt}")
                DeployedSettings(selection, runtime)
            }
            val catalog = engineScope.async(Dispatchers.IO) {
                val job = currentCoroutineContext()
                resourceCatalog.read(target) {
                    val data = RimeResourceImports.catalog(target.profile, target.user, target.shared) {
                        job.ensureActive()
                    }
                    job.ensureActive()
                    kotlinx.serialization.json.Json.encodeToString(RimeResourceImports.Catalog.serializer(), data)
                }
            }
            deployedCache = DeploymentCache(target, settings, catalog)
        }.onFailure { Timber.w(it, "Failed to schedule deployed settings snapshot") }
    }

    /** Await off the owner, then validate the generation before consuming or modifying it.
     * Superseded tasks are not the caller's cancellation: follow the next published
     * generation instead of killing a settings page's observation coroutine. */
    private suspend fun <T, R : Any> readDeploymentCache(
        select: (DeploymentCache) -> Deferred<T>,
        read: (RimeResourceCatalogCache.Key, T) -> R,
    ): R {
        while (true) {
            val cache = onOwner {
                check(started && !directBootMode) { "输入引擎正在准备或不可用" }
                checkNotNull(deployedCache) { "已部署的配置不可用，请重新部署" }
            }
            val value = try {
                select(cache).await()
            } catch (cancelled: CancellationException) {
                currentCoroutineContext().ensureActive()
                val superseded = onOwner { deployedCache !== cache || configurationChanged || !started }
                if (!superseded) throw IllegalStateException("已部署的配置读取已取消", cancelled)
                schemeRevision.first { it != cache.key.revision }
                continue
            }
            val result = onOwner {
                if (deployedCache !== cache || configurationChanged) null
                else {
                    check(started && !maintenance) { "引擎正在准备或部署" }
                    read(cache.key, value)
                }
            }
            if (result != null) return result
            schemeRevision.first { it != cache.key.revision }
        }
    }

    override suspend fun readRimeRuntimeSettings(schemaId: String): List<RimeRuntimeSetting> =
        readDeploymentCache({ it.settings }) { _, settings ->
            settings.runtime[schemaId]?.getOrThrow().orEmpty()
        }

    private fun loadRuntimeSettings(schemaId: String, path: String, revision: Long): List<RimeRuntimeSetting> =
        Native.runtimeSettings(schemaId).map { row ->
            val group = row.firstOrNull()?.takeIf { it.isNotEmpty() }
                ?: error("Invalid runtime setting group for $schemaId")
            decodeRuntimeSetting(RimeRuntimeSettingTarget(schemaId, group, path, revision),
                row.asList().subList(1, row.size))
        }

    override suspend fun saveRimeRuntimeSetting(
        target: RimeRuntimeSettingTarget,
        values: List<String>,
    ): RimeRuntimeSetting = readDeploymentCache({ it.settings }) { key, snapshot ->
        check(key.user.path == target.workspacePath &&
            key.revision == target.configurationRevision
        ) { "输入方案配置已改变" }
        val settings = snapshot.runtime[target.schemaId]?.getOrThrow().orEmpty()
        val previous = settings.firstOrNull { it.target == target }
            ?: error("输入方案设置已改变")
        check(Native.selectRuntimeSetting(target.schemaId, target.group, values.toTypedArray())) {
            "引擎拒绝设置变更"
        }
        // Read back the runtime selection only; descriptors and labels belong to the deployment.
        val actual = readRimeRuntimeSetting(target).selected.toSet()
        val updated = previous.copy(values = previous.values.map { it.copy(selected = it.value in actual) })
        snapshot.runtime[target.schemaId] =
            Result.success(settings.map { if (it.target == target) updated else it })
        refreshPresentation()
        updated
    }

    private fun readRimeRuntimeSetting(target: RimeRuntimeSettingTarget): RimeRuntimeSetting =
        decodeRuntimeSetting(target, Native.runtimeSetting(target.schemaId, target.group).asList())

    private fun decodeRuntimeSetting(target: RimeRuntimeSettingTarget, runtime: List<String>): RimeRuntimeSetting {
        check(runtime.size >= 6 && (runtime.size - 3) % 3 == 0) {
            "Invalid runtime setting descriptor for ${target.schemaId}/${target.group}"
        }
        val mode = runtime[1].toIntOrNull()?.let(RimeRuntimeSettingMode.entries::getOrNull)
            ?: error("Invalid runtime setting mode for ${target.schemaId}/${target.group}")
        return RimeRuntimeSetting(
            target, runtime[0], mode, runtime[2] == "1",
            runtime.drop(3).chunked(3).map { (value, label, selected) ->
                RimeRuntimeSettingValue(value, label, selected == "1")
            },
        )
    }

    override suspend fun getAddonSubConfig(addon: String, path: String): RawConfig {
        if (path == "bundled-wanxiang-update") {
            val target = onOwner {
                if (!isReady || directBootMode || maintenance) null
                else Triple(config.current, config.user.canonicalFile, resourceRevision.get())
            } ?: return RawConfig()
            // Hashing dictionaries must never block the interactive owner.
            val difference = withContext(Dispatchers.IO) {
                BundledWanxiang.difference(context, target.second)
            } ?: return RawConfig()
            return onOwner {
                if (!isReady || maintenance || config.current != target.first ||
                    config.user.canonicalFile != target.second || resourceRevision.get() != target.third) {
                    RawConfig()
                } else RawConfig(arrayOf(
                    RawConfig("Identity", difference.identity),
                    RawConfig("Profile", target.first),
                    RawConfig("File", difference.path),
                ))
            }
        }
        if (path == "resource-imports" || path == "resource-imports-refresh") {
            onOwner { org.fcitx.fcitx5.android.daemon.FcitxDaemon.requireUserDataAvailable() }
            return readDeploymentCache({ it.catalog }) { target, catalog ->
                org.fcitx.fcitx5.android.daemon.FcitxDaemon.requireUserDataAvailable()
                config.requireUpdateTarget(target.profile, target.user.path)
                RawConfig(arrayOf(RawConfig("Catalog", catalog)))
            }
        }
        if (path == "schema-selector") {
            if (onOwner { !started || directBootMode }) return RawConfig(arrayOf(RawConfig("Items", "")))
            return readDeploymentCache({ it.settings }) { _, settings ->
                RawConfig(arrayOf(RawConfig("Items", settings.selection)))
            }
        }
        if (path.startsWith("wanxiang-settings/")) {
            val file = path.removePrefix("wanxiang-settings/")
            return onOwner {
                org.fcitx.fcitx5.android.daemon.FcitxDaemon.requireUserDataAvailable()
                require(WanxiangAdvancedFiles.source(file))
                config.requireUpdateTarget(config.current, config.user.canonicalPath)
                val snapshot = kotlinx.serialization.json.Json.encodeToString(WanxiangAdvancedFiles.snapshot(config.user, file, shared))
                RawConfig(arrayOf(RawConfig("Snapshot", snapshot)))
            }
        }
        return onOwner { when(path) {
            "profile-manager" -> config.directoryState()
            "restore-bundled-wanxiang" -> RawConfig(arrayOf(
                RawConfig("Profile", config.current),
                RawConfig("Path", config.user.canonicalPath),
            ))
            // The schema a new session would use; settings pages must read the scheme files
            // belonging to it instead of assuming the fixed Wanxiang file names.
            "current-schema" -> RawConfig(arrayOf(RawConfig("Schema", if (started) Native.currentSchema() else "")))
            else -> RawConfig()
        } }
    }
    override suspend fun setAddonSubConfig(addon: String, path: String, config: RawConfig) {
        when(path) {
            "engine-variant-switch" -> switchEngineVariant()
            "wanxiang-settings-repair" -> withContext(NonCancellable) { maintain {
                org.fcitx.fcitx5.android.daemon.FcitxDaemon.requireUserDataAvailable()
                this@DirectRimeBackend.config.requireUpdateTarget(config.findByName("Profile")!!.value, config.findByName("Path")!!.value)
                restartNative()
            } }
            "resource-imports-apply" -> withContext(NonCancellable) { maintain {
                org.fcitx.fcitx5.android.daemon.FcitxDaemon.requireUserDataAvailable()
                val id = java.util.UUID.fromString(config.findByName("RequestId")!!.value)
                val job = RimeResourceImports.job(File(context.noBackupFilesDir, "resource-import-jobs"), id)
                val request = RimeResourceImports.readRequest(job)
                this@DirectRimeBackend.config.requireUpdateTarget(request.target.profile, request.target.path)
                val plan = RimeResourceImports.prepare(this@DirectRimeBackend.config.user, shared, job, request)
                if (plan != null) RimeProfileUpdateInstaller.install(plan, ::stopNativeForRestart, ::restartNative) {
                    check(!Native.deploymentDegraded()) { "部分方案部署失败，导入操作已回滚，请查看实时日志" }
                    RimeResourceImports.verifyDeployment(this@DirectRimeBackend.config.user, shared, request, plan.resourceReference)
                }
            } }
            "wanxiang-settings-save" -> withContext(NonCancellable) { maintain {
                org.fcitx.fcitx5.android.daemon.FcitxDaemon.requireUserDataAvailable()
                val plan = DirectRimeMaintenanceFiles.prepareSettings(
                    context,
                    this@DirectRimeBackend.config,
                    config,
                )
                RimeProfileUpdateInstaller.install(plan, ::stopNativeForRestart, ::restartNative)
            } }
            "rime-custom-update" -> withContext(NonCancellable) { maintain {
                org.fcitx.fcitx5.android.daemon.FcitxDaemon.requireUserDataAvailable()
                DirectRimeMaintenanceFiles.prepareCustomUpdate(
                    context,
                    this@DirectRimeBackend.config,
                    config,
                )?.let { RimeProfileUpdateInstaller.install(it, ::stopNativeForRestart, ::restartNative) {
                    check(!Native.deploymentDegraded()) { "部分方案部署失败，请查看实时日志" }
                } }
            } }
            "wanxiang-update" -> withContext(NonCancellable) { maintain {
                org.fcitx.fcitx5.android.daemon.FcitxDaemon.requireUserDataAvailable()
                DirectRimeMaintenanceFiles.prepareWanxiangUpdate(
                    context,
                    this@DirectRimeBackend.config,
                    config,
                    shared,
                )?.let { plan -> RimeProfileUpdateInstaller.install(plan, ::stopNativeForRestart, ::restartNative) {
                    check(!Native.deploymentDegraded()) { "部分方案部署失败，请查看实时日志" }
                    plan.extraMount?.let { RimeResourceImports.verifyWanxiangExtras(plan.user, shared, it) }
                } }
            } }
            "deploy" -> redeployRime()
            "clean-deploy" -> withContext(NonCancellable) { redeployRime(clean = true) }
            "sync" -> synchronizeAndReport()
            "schema-selector" -> maintain(refreshAfterOperation = false) {
                val command = DirectRimeManagementCommands.schemaSelection(config)
                check(Native.selectSchemas(command.ids.toTypedArray())) { "无法保存输入方案选择" }
                markConfigurationChanged()
                val ok = Native.deploy()
                refreshSchemas()
                check(ok) { "部署失败，请查看实时日志，修正方案后重新部署" }
                startupError = ""
                showDeploymentWarning()
            }
            "profile-manager" -> maintain {
                require(!directBootMode) { "首次解锁前不能管理 Rime 工作目录" }
                val command = DirectRimeManagementCommands.profileManager(config)
                profileOperations.manage(command,
                    { DirectRimeManagementCommands.externalPath(config) },
                    { DirectRimeManagementCommands.newName(config) })
            }
            "restore-bundled-wanxiang" -> withContext(NonCancellable) { maintain {
                require(!directBootMode) { "首次解锁前不能恢复 Rime 方案" }
                org.fcitx.fcitx5.android.daemon.FcitxDaemon.requireUserDataAvailable()
                engineRepository.requireProfileMutationIdle()
                engineRepository.requireBuiltinForProfileSwitch()
                val directConfig = this@DirectRimeBackend.config
                val mode = config.findByName("Mode")?.value
                require(mode == "overwrite" || mode == "new") { "请选择安装方式" }
                val archive = org.fcitx.fcitx5.android.data.BundledWanxiang.copyArchive(context)
                try {
                    if (mode == "overwrite") {
                        engineRepository.profileMutationLease().use {
                            engineRepository.requireBuiltinForProfileSwitch()
                            directConfig.requireUpdateTarget(
                                requireNotNull(config.findByName("Profile")).value,
                                requireNotNull(config.findByName("Path")).value,
                            )
                            val staging = File.createTempFile("bundled-update-", ".stage", archive.parentFile!!.canonicalFile)
                            check(staging.delete())
                            try {
                                val plan = org.fcitx.fcitx5.android.data.BundledWanxiang.prepareUpdate(
                                    archive, staging, directConfig.user,
                                )
                                RimeProfileUpdateInstaller.install(plan, ::stopNativeForRestart, ::restartNative)
                            } finally {
                                staging.deleteRecursively()
                            }
                        }
                    } else {
                        val profiles = directConfig.directoryState().findByName("Profiles")?.value
                            .orEmpty().lineSequence().filter(String::isNotBlank).toSet()
                        val transaction = RimeProfileImportTransaction.prepare(
                            archive.absolutePath,
                            File(context.cacheDir, "rime-import"),
                            directConfig.dataRoot.canonicalFile,
                            profiles,
                            exactName = requireNotNull(config.findByName("Name")).value,
                        )
                        profileOperations.installImported(transaction)
                    }
                } finally {
                    archive.delete()
                }
            } }
            "import-profile" -> maintain {
                require(!directBootMode) { "首次解锁前不能导入 Rime 工作目录" }
                engineRepository.requireProfileMutationIdle()
                engineRepository.requireBuiltinForProfileSwitch()
                val command = DirectRimeManagementCommands.importProfile(config)
                val destinationPath = command.destinationPath
                val parent = if (destinationPath.isBlank()) {
                    this.config.dataRoot.canonicalFile
                } else {
                    File(destinationPath).canonicalFile
                }
                val profiles = this.config.directoryState().findByName("Profiles")?.value
                    .orEmpty().lineSequence().filter(String::isNotBlank).toSet()
                val transaction = RimeProfileImportTransaction.prepare(
                    command.archivePath,
                    File(context.cacheDir, "rime-import"),
                    parent,
                    profiles,
                )
                profileOperations.installImported(transaction)
            }
        }
    }
}
